/*
 * Copyright (C) 1997-2001 Id Software, Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or (at
 * your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA
 * 02111-1307, USA.
 *
 * =======================================================================
 *
 * Chase cam. Only used in multiplayer mode.
 *
 * =======================================================================
 */

#include "header/local.h"

static qboolean
CanChase(const edict_t *viewer, const edict_t *target)
{
	if (!target || target == viewer || !target->inuse || !target->client)
	{
		return false;
	}
	if (viewer->client->coop_rescue.awaiting_redeploy)
	{
		return Coop_IsStanding(target);
	}
	return !target->client->resp.spectator;
}

static void
ChaseViewPosition(edict_t *target, vec3_t goal)
{
	vec3_t o, ownerv, angles;
	vec3_t forward, right;
	trace_t trace;

	VectorCopy(target->s.origin, ownerv);
	ownerv[2] += target->viewheight;
	VectorCopy(target->client->v_angle, angles);

	if (angles[PITCH] > 56)
	{
		angles[PITCH] = 56;
	}

	AngleVectors(angles, forward, right, NULL);
	VectorNormalize(forward);
	VectorMA(ownerv, -30, forward, o);

	if (o[2] < target->s.origin[2] + 20)
	{
		o[2] = target->s.origin[2] + 20;
	}

	/* jump animation lifts */
	if (!target->groundentity)
	{
		o[2] += 16;
	}

	trace = gi.trace(ownerv, vec3_origin, vec3_origin, o, target, MASK_SOLID);

	VectorCopy(trace.endpos, goal);

	VectorMA(goal, 2, forward, goal);

	/* pad for floors and ceilings */
	VectorCopy(goal, o);
	o[2] += 6;
	trace = gi.trace(goal, vec3_origin, vec3_origin, o, target, MASK_SOLID);

	if (trace.fraction < 1)
	{
		VectorCopy(trace.endpos, goal);
		goal[2] -= 6;
	}

	VectorCopy(goal, o);
	o[2] -= 6;
	trace = gi.trace(goal, vec3_origin, vec3_origin, o, target, MASK_SOLID);

	if (trace.fraction < 1)
	{
		VectorCopy(trace.endpos, goal);
		goal[2] += 6;
	}
}

void
UpdateChaseCam(edict_t *ent)
{
	vec3_t goal;
	edict_t *targ, *helicopter;
	player_state_t *view;
	qboolean first_person;
	int i;

	if (!ent || !ent->client->chase_target)
	{
		return;
	}

	/* is our chase target gone? */
	if (!CanChase(ent, ent->client->chase_target))
	{
		edict_t *old = ent->client->chase_target;
		ChaseNext(ent);

		if (ent->client->chase_target == old)
		{
			player_state_t *v = &ent->client->ps;
			float base_fov = 90.0f;

			if (!deathmatch->value || !((int)dmflags->value & DF_FIXED_FOV))
			{
				float fov = (float)strtol(Info_ValueForKey(ent->client->pers.userinfo, "fov"), NULL, 10);
				if (fov >= 1.0f)
				{
					base_fov = Q_min(fov, 160.0f);
				}
			}

			ent->client->chase_target = NULL;
			ent->client->chase_first_person = false;
			if (!ent->client->coop_rescue.awaiting_redeploy)
			{
				v->pmove.pm_flags &= ~PMF_NO_PREDICTION;
				v->pmove.pm_type = PM_SPECTATOR;
			}
			if (deathmatch->value)
			{
				VectorClear(v->viewoffset);
				VectorClear(v->kick_angles);
				VectorClear(v->gunoffset);
				VectorClear(v->gunangles);
				memset(v->blend, 0, sizeof(v->blend));
				v->rdflags &= ~(RDF_UNDERWATER | RDF_IRGOGGLES | RDF_UVGOGGLES);
				v->gunindex = 0;
				v->gunframe = 0;
				v->fov = base_fov;
				G_SetSpectatorStats(ent);
			}
			return;
		}
	}

	targ = ent->client->chase_target;
	helicopter = PP_HelicopterForPilot(targ);
	view = &ent->client->ps;
	first_person = deathmatch->value && ent->client->chase_first_person &&
		!targ->deadflag && !helicopter && !targ->client->tank && !targ->client->jeep;
	if (first_person)
	{
		VectorCopy(targ->s.origin, goal);
		if (targ->client->dm_mount)
		{
			PP_MountPivot(targ->client->dm_mount->s.origin, goal);
		}
	}
	else if (helicopter)
	{
		/* Spectators still follow the exterior of the aircraft. */
		vec3_t start, end, look, lift;
		vec3_t mins = {-5, -5, -5}, maxs = {5, 5, 5};
		AngleVectors(targ->client->v_angle, look, NULL, lift);
		VectorCopy(helicopter->s.origin, start);
		start[2] += 24;
		VectorMA(start, -184, look, end);
		VectorMA(end, 40, lift, end);
		trace_t trace = gi.trace(start, mins, maxs, end, helicopter, MASK_SOLID);
		VectorCopy(trace.endpos, goal);
	}
	else
	{
		ChaseViewPosition(targ, goal);
	}

	if (targ->deadflag)
	{
		ent->client->ps.pmove.pm_type = PM_DEAD;
	}
	else
	{
		ent->client->ps.pmove.pm_type = PM_FREEZE;
	}

	VectorCopy(goal, ent->s.origin);

	for (i = 0; i < 3; i++)
	{
		ent->client->ps.pmove.delta_angles[i] = ANGLE2SHORT(
				targ->client->v_angle[i] - ent->client->resp.cmd_angles[i]);
	}

	if (targ->deadflag)
	{
		P_DeathAngles(targ, ent->client->ps.viewangles);
	}
	else
	{
		const float *viewangles = helicopter ? targ->client->ps.viewangles : targ->client->v_angle;
		VectorCopy(viewangles, ent->client->ps.viewangles);
		VectorCopy(targ->client->v_angle, ent->client->v_angle);
	}

	ent->viewheight = 0;
	view->pmove.pm_flags |= PMF_NO_PREDICTION;
	if (deathmatch->value)
	{
		/* End-of-frame target state supplies the actual weapon, eye and zoom. */
		for (i = 0; i < 3; ++i)
		{
			view->pmove.origin[i] = goal[i] * 8;
		}
		memcpy(view->stats, targ->client->ps.stats, sizeof(view->stats));
		G_SetSpectatorStats(ent);
		if (first_person)
		{
			const player_state_t *source = &targ->client->ps;
			VectorCopy(source->viewoffset, view->viewoffset);
			VectorCopy(source->viewangles, view->viewangles);
			VectorCopy(source->kick_angles, view->kick_angles);
			VectorCopy(source->gunoffset, view->gunoffset);
			VectorCopy(source->gunangles, view->gunangles);
			view->gunindex = source->gunindex;
			view->gunframe = source->gunframe;
			view->fov = source->fov;
			memcpy(view->blend, source->blend, sizeof(view->blend));
			view->rdflags = source->rdflags;
			view->stats[STAT_SPECTATOR] = targ->client->weapon_state.ads_active ?
				SPECTATOR_FIRST_PERSON_ADS : SPECTATOR_FIRST_PERSON;
		}
		else
		{
			view->stats[STAT_DM_MOUNT] = 0;
			float base_fov = 90.0f;

			if (!((int)dmflags->value & DF_FIXED_FOV))
			{
				float fov = (float)strtol(Info_ValueForKey(ent->client->pers.userinfo, "fov"), NULL, 10);
				if (fov >= 1.0f)
				{
					base_fov = Q_min(fov, 160.0f);
				}
			}

			VectorClear(view->viewoffset);
			VectorClear(view->kick_angles);
			VectorClear(view->gunoffset);
			VectorClear(view->gunangles);
			memset(view->blend, 0, sizeof(view->blend));
			view->rdflags &= ~(RDF_UNDERWATER | RDF_IRGOGGLES | RDF_UVGOGGLES);
			view->gunindex = 0;
			view->gunframe = 0;
			view->fov = base_fov;
		}
	}
	gi.linkentity(ent);
}

void
ChaseNext(edict_t *ent)
{
	int i;
	edict_t *e;

	if (!ent)
	{
		return;
	}

	if (!ent->client->chase_target)
	{
		return;
	}

	i = ent->client->chase_target - g_edicts;

	do
	{
		i++;

		if (i > maxclients->value)
		{
			i = 1;
		}

		e = g_edicts + i;

		if (CanChase(ent, e))
		{
			break;
		}
	}
	while (e != ent->client->chase_target);

	ent->client->chase_target = e;
	ent->client->update_chase = true;
}

void
ChasePrev(edict_t *ent)
{
	int i;
	edict_t *e;

	if (!ent)
	{
		return;
	}

	if (!ent->client->chase_target)
	{
		return;
	}

	i = ent->client->chase_target - g_edicts;

	do
	{
		i--;

		if (i < 1)
		{
			i = maxclients->value;
		}

		e = g_edicts + i;

		if (CanChase(ent, e))
		{
			break;
		}
	}
	while (e != ent->client->chase_target);

	ent->client->chase_target = e;
	ent->client->update_chase = true;
}

void
GetChaseTarget(edict_t *ent)
{
	int i;
	edict_t *other;

	if (!ent)
	{
		return;
	}

	for (i = 1; i <= maxclients->value; i++)
	{
		other = g_edicts + i;

		if (CanChase(ent, other))
		{
			ent->client->chase_target = other;
			ent->client->update_chase = true;
			if (!deathmatch->value)
			{
				UpdateChaseCam(ent);
			}
			return;
		}
	}

	if (!ent->client->coop_rescue.awaiting_redeploy)
	{
		gi.centerprintf(ent, "No other players to chase.");
	}
}
