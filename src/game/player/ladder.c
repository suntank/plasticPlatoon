/*
 * Copyright (C) 2026 Plastic Platoon contributors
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
 * =======================================================================
 *
 * Ladders: Use grabs one and lets go of it. The climbing itself is player
 * movement (PMF_ON_LADDER in src/common/pmove.c), so client prediction runs
 * it too.
 *
 * A ladder is a brush with the ladder content flag: either a solid brush (the
 * Quake II kind), grabbed when it is within reach in front of the player, or
 * a volume the player stands in. A volume is a ladder brush that also has the
 * mist content flag, which keeps the BSP compiler from making it solid; give
 * it a nodraw texture. The climber faces the solid surface in front of them
 * (the ladder model, which can be plain detail) and is pulled against it, or
 * to the volume's far side if nothing is in the way.
 *
 * =======================================================================
 */

#include "../header/local.h"

#define LADDER_SURFACE_SEARCH 48.0f /* how far a volume looks for the climbing surface */
#define LADDER_STEP 18.0f
#define LADDER_HOP_SPEED 150.0f
#define LADDER_HOP_UP 200.0f

static qboolean
Ladder_InVolume(const vec3_t origin, const vec3_t mins, const vec3_t maxs)
{
	float heights[3] = {mins[2] + 1, 0, maxs[2] - 1};
	vec3_t point;

	for (int i = 0; i < 3; ++i)
	{
		VectorCopy(origin, point);
		point[2] += heights[i];

		if (gi.pointcontents(point) & CONTENTS_LADDER)
		{
			return true;
		}
	}

	return false;
}

/* Find the surface to climb. A player pressing Use prefers the surface
 * they look at, and solid ladders must be within 67.5 degrees of the view.
 * The bot planner can also look around for a direction to face before Use. */
static qboolean
Ladder_FindSurface(edict_t *ent, vec3_t origin, vec3_t mins, vec3_t maxs,
		float view_yaw, qboolean any_direction, float *facing)
{
	qboolean volume = Ladder_InVolume(origin, mins, maxs);
	float best = 1e9f;
	float reach = volume ? LADDER_SURFACE_SEARCH : PM_LADDER_GRAB_REACH;
	int steps = any_direction ? 8 : volume ? 7 : 3;
	qboolean found = false;

	if (volume && !facing)
	{
		return true;
	}

	/* No CONTENTS_LADDER position test here as a shortcut: the compiler marks
	 * the leaves a solid ladder fills CONTENTS_SOLID alone, so such a test
	 * never finds one. */

	for (int k = 0; k < (any_direction ? 16 : steps * 2 + 1); ++k)
	{
		int i;
		if (!facing && !any_direction)
		{
			i = (k == 0) ? 0 : ((k & 1) ? ((k + 1) / 2) : -(k / 2));
		}
		else
		{
			i = -steps + k;
		}

		float yaw = (view_yaw + i * 22.5f) * (float)(M_PI / 180.0);
		vec3_t dir = {cosf(yaw), sinf(yaw), 0}, end, normal;
		trace_t trace;
		float score;

		VectorMA(origin, reach, dir, end);
		trace = gi.trace(origin, mins, maxs, end, ent, MASK_PLAYERSOLID);

		if (trace.startsolid || (trace.fraction >= 1) ||
			(fabsf(trace.plane.normal[2]) > 0.7f) ||
			(!volume && !(trace.contents & CONTENTS_LADDER)))
		{
			continue;
		}

		normal[0] = -trace.plane.normal[0];
		normal[1] = -trace.plane.normal[1];
		normal[2] = 0;

		if ((VectorNormalize(normal) < 0.1f) || (DotProduct(normal, dir) < 0.5f))
		{
			continue;
		}

		if (!facing)
		{
			return true;
		}

		score = trace.fraction * reach + (any_direction ? 0 : fabsf(i * 22.5f) * 0.5f);

		if (score < best)
		{
			best = score;
			*facing = vectoyaw(normal);
			found = true;
		}
	}

	if (!found && volume && facing)
	{
		*facing = view_yaw;
	}

	return found || volume;
}

static qboolean
Ladder_CanGrab(edict_t *ent, qboolean check_vehicles)
{
	gclient_t *client = ent->client;

	if (!client || !ent->inuse || ent->deadflag || (ent->health <= 0) ||
		(ent->movetype != MOVETYPE_WALK) || client->resp.spectator ||
		client->chase_target || level.intermissiontime ||
		(client->ps.pmove.pm_type != PM_NORMAL) ||
		(client->ps.pmove.pm_flags & (PMF_ON_LADDER | PMF_COOP_DOWNED)) ||
		Coop_IsIncapacitated(ent) || client->tank || client->jeep ||
		PP_HelicopterForPilot(ent))
	{
		return false;
	}

	/* Use boards vehicles and revives teammates before it grabs ladders. */
	if (client->ps.stats[STAT_COOP_RESCUE] == COOP_RESCUE_IN_REACH)
	{
		return false;
	}

	if (check_vehicles &&
		(PP_HelicopterBoardingTarget(ent) || PP_GroundVehicleBoardingHint(ent)))
	{
		return false;
	}

	return true;
}

qboolean
PP_Ladder_CanGrab(edict_t *ent)
{
	return ent && Ladder_CanGrab(ent, true) &&
		Ladder_FindSurface(ent, ent->s.origin, ent->mins, ent->maxs,
			ent->client->v_angle[YAW], false, NULL);
}

qboolean
PP_Ladder_CanGrabHint(edict_t *ent)
{
	return ent && Ladder_CanGrab(ent, false) &&
		Ladder_FindSurface(ent, ent->s.origin, ent->mins, ent->maxs,
			ent->client->v_angle[YAW], false, NULL);
}

static void
Ladder_Grab(pmove_state_t *pmove, vec3_t velocity, float facing)
{
	pmove->pm_flags &= ~(PMF_TIME_WATERJUMP | PMF_TIME_LAND | PMF_TIME_TELEPORT);
	/* a jump held while grabbing doesn't leap straight off */
	pmove->pm_flags |= PMF_ON_LADDER | PMF_JUMP_HELD;
	pmove->pm_time = PM_LadderYawToTime(facing);
	VectorClear(velocity);
}

/* Use while climbing: step onto a floor where the player looks if one is
 * level with their feet, otherwise just let go. */
static void
Ladder_LetGo(edict_t *ent, pmove_state_t *pmove, vec3_t origin,
		vec3_t mins, vec3_t maxs, vec3_t velocity, float aim_yaw)
{
	float yaw = aim_yaw * (float)(M_PI / 180.0);
	vec3_t dir = {cosf(yaw), sinf(yaw), 0}, up, ahead, down;
	trace_t trace;

	pmove->pm_flags &= ~PMF_ON_LADDER;
	pmove->pm_time = 0;
	VectorClear(velocity);

	VectorCopy(origin, up);
	up[2] += LADDER_STEP;
	trace = gi.trace(origin, mins, maxs, up, ent, MASK_PLAYERSOLID);

	if (trace.allsolid)
	{
		return;
	}

	VectorCopy(trace.endpos, up);
	VectorMA(up, 32, dir, ahead);
	trace = gi.trace(up, mins, maxs, ahead, ent, MASK_PLAYERSOLID);

	if (trace.allsolid || (trace.fraction < 0.5f))
	{
		return;
	}

	VectorCopy(trace.endpos, ahead);
	VectorCopy(ahead, down);
	down[2] -= LADDER_STEP * 2 + 8;
	trace = gi.trace(ahead, mins, maxs, down, ent, MASK_PLAYERSOLID);

	if ((trace.fraction == 1) || trace.allsolid || (trace.plane.normal[2] < 0.7f))
	{
		return;
	}

	VectorScale(dir, LADDER_HOP_SPEED, velocity);
	velocity[2] = LADDER_HOP_UP;
}

/* Reconstruct the current hull from Pmove's standing and ducked bounds. */
static void
Ladder_NavBounds(const pmove_state_t *state, vec3_t origin, vec3_t mins, vec3_t maxs)
{
	for (int i = 0; i < 3; i++)
	{
		origin[i] = state->origin[i] * 0.125f;
	}
	VectorSet(mins, -16, -16, -24);
	VectorSet(maxs, 16, 16, state->pm_flags & PMF_DUCKED ? 4 : 32);
}

qboolean
PP_Ladder_NavFacing(edict_t *ent, const pmove_state_t *state, float view_yaw, float *facing)
{
	vec3_t origin, mins, maxs;
	Ladder_NavBounds(state, origin, mins, maxs);
	return Ladder_FindSurface(ent, origin, mins, maxs, view_yaw, true, facing);
}

qboolean
PP_Ladder_NavUse(edict_t *ent, pmove_t *pm)
{
	vec3_t origin, mins, maxs, velocity;
	float aim_yaw = SHORT2ANGLE((short)(pm->cmd.angles[YAW] + pm->s.delta_angles[YAW]));
	float facing;

	Ladder_NavBounds(&pm->s, origin, mins, maxs);
	if (pm->s.pm_flags & PMF_ON_LADDER)
	{
		Ladder_LetGo(ent, &pm->s, origin, mins, maxs, velocity, aim_yaw);
	}
	else if (Ladder_FindSurface(ent, origin, mins, maxs, aim_yaw, false, &facing))
	{
		Ladder_Grab(&pm->s, velocity, facing);
	}
	else
	{
		return false;
	}

	for (int i = 0; i < 3; i++)
	{
		pm->s.velocity[i] = (short)(velocity[i] * 8);
	}
	/* ClientThink also snaps after Use changes the input state. */
	pm->snapinitial = true;
	return true;
}

/* Handles a new press of Use. Returns true when a ladder took it. */
qboolean
PP_Ladder_Use(edict_t *ent, const usercmd_t *ucmd)
{
	gclient_t *client = ent->client;
	float aim_yaw, facing;

	if (!client || !(ucmd->buttons & BUTTON_USE) || (client->buttons & BUTTON_USE))
	{
		return false;
	}

	aim_yaw = SHORT2ANGLE((short)(ucmd->angles[YAW] + client->ps.pmove.delta_angles[YAW]));

	if (client->ps.pmove.pm_flags & PMF_ON_LADDER)
	{
		Ladder_LetGo(ent, &client->ps.pmove, ent->s.origin, ent->mins,
			ent->maxs, ent->velocity, aim_yaw);
		return true;
	}

	if (!Ladder_CanGrab(ent, true) || !Ladder_FindSurface(ent, ent->s.origin, ent->mins,
			ent->maxs, aim_yaw, false, &facing))
	{
		return false;
	}

	Ladder_Grab(&client->ps.pmove, ent->velocity, facing);
	return true;
}
