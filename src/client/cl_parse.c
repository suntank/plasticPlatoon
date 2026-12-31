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
 * This file implements the entity and network protocol parsing
 *
 * =======================================================================
 */

#include "header/client.h"
#include "header/helicopter_rotor.h"
#include "input/header/input.h"
#include "cl_feedback.h"
#include "cl_splitscreen.h"

void CL_DownloadFileName(char *dest, int destlen, char *fn);
void CL_ParseDownload(void);

void
CL_ParseScreenImage(cl_screen_image_t *image, sizebuf_t *msg)
{
	const char *pic = MSG_ReadString(msg);
	int width = MSG_ReadShort(msg);
	int height = MSG_ReadShort(msg);
	int duration = MSG_ReadShort(msg);

	memset(image, 0, sizeof(*image));

	if (msg->readcount > msg->cursize || !pic[0] ||
		strlen(pic) >= sizeof(image->pic) || duration <= 0)
	{
		return;
	}

	Q_strlcpy(image->pic, pic, sizeof(image->pic));
	image->width = width > 0 ? width : 0;
	image->height = height > 0 ? height : 0;
	image->endtime = (unsigned int)cls.realtime + (unsigned int)duration * 1000U;
	Draw_FindPic(image->pic);
}

void
CL_ParsePlayerTip(cl_player_tips_t *tips, sizebuf_t *msg)
{
	int tip = MSG_ReadByte(msg);

	if (tip <= PP_TIP_NONE || tip >= PP_TIP_COUNT || tips->count >= ARRLEN(tips->queue))
	{
		return;
	}
	for (int i = 0; i < tips->count; ++i)
	{
		if (tips->queue[i] == tip)
		{
			return;
		}
	}
	tips->queue[tips->count++] = tip;
}

/* Track each local life on valid snapshots, even while a menu hides the HUD.
 * Landing, closing the shop and finishing a cooldown are not new spawns. */
void
CL_UpdateClawHint(cl_player_tips_t *tips, const player_state_t *ps)
{
	const short *stats = ps->stats;
	qboolean alive = PP_InfectedView(stats) && stats[STAT_OBJECTIVE] == ROUND_LIVE &&
		stats[STAT_HEALTH] > 0 && !stats[STAT_CHASE] && !stats[STAT_SPECTATOR];
	if (alive && !tips->zombie_alive)
	{
		tips->zombie_spawned_at = (unsigned int)cls.realtime;
		tips->claw_hint = true;
	}
	tips->zombie_alive = alive;
	if (!alive || (stats[STAT_DM_PERKS] & (1 << MUT_TENTACLES)) || !CL_HasGrapple(ps) ||
		stats[STAT_CLIMBING_CLAW] || stats[STAT_GRAPPLE_FLIGHT] || (ps->pmove.pm_flags & PMF_GRAPPLING))
		tips->claw_hint = false;
}

static const char *svc_strings[] = {
	"svc_bad",

	"svc_muzzleflash",
	"svc_muzzlflash2",
	"svc_temp_entity",
	"svc_layout",
	"svc_inventory",

	"svc_nop",
	"svc_disconnect",
	"svc_reconnect",
	"svc_sound",
	"svc_print",
	"svc_stufftext",
	"svc_serverdata",
	"svc_configstring",
	"svc_spawnbaseline",
	"svc_centerprint",
	"svc_download",
	"svc_playerinfo",
	"svc_packetentities",
	"svc_deltapacketentities",
	"svc_frame",
	"svc_screen_image",
	"svc_muzzleflash_silent",
	"svc_muzzleflash2_silent",
	"svc_player_tip"
};

void
CL_RegisterSounds(void)
{
	int i;

	S_BeginRegistration();
	CL_RegisterTEntSounds();
	CL_Feedback_RegisterSounds();

	for (i = 1; i < MAX_SOUNDS; i++)
	{
		if (!cl.configstrings[CS_SOUNDS + i][0])
		{
			break;
		}

		cl.sound_precache[i] = S_RegisterSound(cl.configstrings[CS_SOUNDS + i]);
		IN_Update();
	}

	S_EndRegistration();
}

/*
 * Returns the entity number and the header bits
 */
static int
CL_ParseEntityBits(unsigned *bits)
{
	unsigned b, total;
	int number;

	total = MSG_ReadByte(&net_message);

	if (total & U_MOREBITS1)
	{
		b = MSG_ReadByte(&net_message);
		total |= b << 8;
	}

	if (total & U_MOREBITS2)
	{
		b = MSG_ReadByte(&net_message);
		total |= b << 16;
	}

	if (total & U_MOREBITS3)
	{
		b = MSG_ReadByte(&net_message);
		total |= b << 24;
	}

	if (total & U_NUMBER16)
	{
		number = MSG_ReadShort(&net_message);
	}

	else
	{
		number = MSG_ReadByte(&net_message);
	}

	*bits = total;

	return number;
}

/*
 * Can go from either a baseline or a previous packet_entity
 */
static void
CL_ParseDelta(const entity_state_t *from, entity_state_t *to, int number, int bits)
{
	static const entity_state_t es_nullstate = {0};
	entity_state_t dummy;

	if (!from)
	{
		from = &es_nullstate;
	}

	if (!to)
	{
		to = &dummy;
	}

	/* set everything to the state we are delta'ing from */
	*to = *from;

	VectorCopy(from->origin, to->old_origin);
	to->number = number;

	if (bits & U_MODEL)
	{
		to->modelindex = MSG_ReadByte(&net_message);
	}

	if (bits & U_MODEL2)
	{
		to->modelindex2 = MSG_ReadByte(&net_message);
	}

	if (bits & U_MODEL3)
	{
		to->modelindex3 = MSG_ReadByte(&net_message);
	}

	if (bits & U_MODEL4)
	{
		to->modelindex4 = MSG_ReadByte(&net_message);
	}

	if (bits & U_FRAME8)
	{
		to->frame = MSG_ReadByte(&net_message);
	}

	if (bits & U_FRAME16)
	{
		to->frame = MSG_ReadShort(&net_message);
	}

	/* used for laser colors */
	if ((bits & U_SKIN8) && (bits & U_SKIN16))
	{
		to->skinnum = MSG_ReadLong(&net_message);
	}
	else if (bits & U_SKIN8)
	{
		to->skinnum = MSG_ReadByte(&net_message);
	}
	else if (bits & U_SKIN16)
	{
		to->skinnum = MSG_ReadShort(&net_message);
	}

	if ((bits & (U_EFFECTS8 | U_EFFECTS16)) == (U_EFFECTS8 | U_EFFECTS16))
	{
		to->effects = MSG_ReadLong(&net_message);
	}
	else if (bits & U_EFFECTS8)
	{
		to->effects = MSG_ReadByte(&net_message);
	}
	else if (bits & U_EFFECTS16)
	{
		to->effects = MSG_ReadShort(&net_message);
	}

	if ((bits & (U_RENDERFX8 | U_RENDERFX16)) == (U_RENDERFX8 | U_RENDERFX16))
	{
		to->renderfx = MSG_ReadLong(&net_message);
	}
	else if (bits & U_RENDERFX8)
	{
		to->renderfx = MSG_ReadByte(&net_message);
	}
	else if (bits & U_RENDERFX16)
	{
		to->renderfx = MSG_ReadShort(&net_message);
	}

	if (bits & U_ORIGIN1)
	{
		to->origin[0] = MSG_ReadCoord(&net_message);
	}

	if (bits & U_ORIGIN2)
	{
		to->origin[1] = MSG_ReadCoord(&net_message);
	}

	if (bits & U_ORIGIN3)
	{
		to->origin[2] = MSG_ReadCoord(&net_message);
	}

	if (bits & U_ANGLE1)
	{
		to->angles[0] = MSG_ReadAngle(&net_message);
	}

	if (bits & U_ANGLE2)
	{
		to->angles[1] = MSG_ReadAngle(&net_message);
	}

	if (bits & U_ANGLE3)
	{
		to->angles[2] = MSG_ReadAngle(&net_message);
	}

	if (bits & U_OLDORIGIN)
	{
		MSG_ReadPos(&net_message, to->old_origin);
	}

	if (bits & U_SOUND)
	{
		to->sound = MSG_ReadByte(&net_message);
	}

	if (bits & U_EVENT)
	{
		to->event = MSG_ReadByte(&net_message);
	}
	else
	{
		to->event = 0;
	}

	if (bits & U_SOLID)
	{
		to->solid = MSG_ReadShort(&net_message);
	}
}

/*
 * Parses deltas from the given base and adds the resulting entity to
 * the current frame
 */
static void
CL_DeltaEntity(frame_t *frame, int newnum, const entity_state_t *old, int bits)
{
	centity_t dummy, *ent;
	entity_state_t *state;

	ent = CL_AllocEntity(newnum);
	if (!ent)
	{
		memset(&dummy, 0, sizeof(dummy));
		ent = &dummy;
	}

	state = &cl_parse_entities[cl.parse_entities & (MAX_PARSE_ENTITIES - 1)];
	cl.parse_entities++;
	frame->num_entities++;

	CL_ParseDelta(old, state, newnum, bits);

	/* some data changes will force no lerping */
	if ((state->modelindex != ent->current.modelindex) ||
		(state->modelindex2 != ent->current.modelindex2) ||
		(state->modelindex3 != ent->current.modelindex3) ||
		(state->modelindex4 != ent->current.modelindex4) ||
		(state->event == EV_PLAYER_TELEPORT) ||
		(state->event == EV_OTHER_TELEPORT) ||
		(abs((int)(state->origin[0] - ent->current.origin[0])) > 512) ||
		(abs((int)(state->origin[1] - ent->current.origin[1])) > 512) ||
		(abs((int)(state->origin[2] - ent->current.origin[2])) > 512)
		)
	{
		ent->serverframe = -99;
	}

	/* wasn't in last update, so initialize some things */
	if (ent->serverframe != cl.frame.serverframe - 1)
	{
		ent->trailcount = 1024; /* for diminishing rocket / grenade trails */
		ent->anim_from = state->frame;
		ent->anim_time = 0;

		/* duplicate the current state so
		   lerping doesn't hurt anything */
		ent->prev = *state;

		if (state->event == EV_OTHER_TELEPORT)
		{
			VectorCopy(state->origin, ent->prev.origin);
			VectorCopy(state->origin, ent->lerp_origin);
		}
		else
		{
			VectorCopy(state->old_origin, ent->prev.origin);
			VectorCopy(state->old_origin, ent->lerp_origin);
		}
	}
	else
	{
		/* shuffle the last state to previous */
		ent->prev = ent->current;

		if (state->frame != ent->current.frame)
		{
			ent->anim_from = ent->current.frame;
			ent->anim_time = cl.frame.servertime - cl.serverframetime;
		}
	}

	CL_RecordMonsterChange(ent, state, frame->serverframe, cl.time);
	ent->serverframe = cl.frame.serverframe;
	ent->current = *state;
}

/*
 * An svc_packetentities has just been
 * parsed, deal with the rest of the
 * data stream.
 */
static void
CL_ParsePacketEntities(frame_t *oldframe, frame_t *newframe)
{
	unsigned int newnum;
	unsigned bits;
	centity_t *ent;
	entity_state_t *oldstate = NULL;
	int oldindex, oldnum;

	newframe->parse_entities = cl.parse_entities;
	newframe->num_entities = 0;

	/* delta from the entities present in oldframe */
	oldindex = 0;

	if (!oldframe)
	{
		oldnum = 99999;
	}

	else
	{
		if (oldindex >= oldframe->num_entities)
		{
			oldnum = 99999;
		}

		else
		{
			oldstate = &cl_parse_entities[(oldframe->parse_entities +
									oldindex) & (MAX_PARSE_ENTITIES - 1)];
			oldnum = oldstate->number;
		}
	}

	while (1)
	{
		newnum = CL_ParseEntityBits(&bits);

		if (newnum > MAX_CL_ENTNUM)
		{
			Com_Error(ERR_DROP, "%s: bad entity %d > %d\n",
				__func__, newnum, MAX_CL_ENTNUM);
			return;
		}

		if (net_message.readcount > net_message.cursize)
		{
			Com_Error(ERR_DROP, "%s: end of message", __func__);
			return;
		}

		if (!newnum)
		{
			break;
		}

		while (oldnum < newnum)
		{
			/* one or more entities from the old packet are unchanged */
			if (cl_shownet->value == 3)
			{
				Com_Printf("   unchanged: %i\n", oldnum);
			}

			CL_DeltaEntity(newframe, oldnum, oldstate, 0);

			oldindex++;

			if (oldindex >= oldframe->num_entities)
			{
				oldnum = 99999;
			}

			else
			{
				oldstate = &cl_parse_entities[(oldframe->parse_entities +
										oldindex) & (MAX_PARSE_ENTITIES - 1)];
				oldnum = oldstate->number;
			}
		}

		if (bits & U_REMOVE)
		{
			/* the entity present in oldframe is not in the current frame */
			if (!oldframe)
			{
				Com_Error(ERR_DROP, "%s: U_REMOVE without oldframe", __func__);
				return;
			}

			if (cl_shownet->value == 3)
			{
				Com_Printf("   remove: %i\n", newnum);
			}

			if (oldnum != newnum)
			{
				Com_Printf("U_REMOVE: oldnum != newnum: %d %d\n", oldnum, newnum);
			}

			oldindex++;

			if (oldindex >= oldframe->num_entities)
			{
				oldnum = 99999;
			}

			else
			{
				oldstate = &cl_parse_entities[(oldframe->parse_entities +
										oldindex) & (MAX_PARSE_ENTITIES - 1)];
				oldnum = oldstate->number;
			}

			continue;
		}

		if (oldnum == newnum)
		{
			/* delta from previous state */
			if (cl_shownet->value == 3)
			{
				Com_Printf("   delta: %i\n", newnum);
			}

			CL_DeltaEntity(newframe, newnum, oldstate, bits);

			oldindex++;

			if (oldindex >= oldframe->num_entities)
			{
				oldnum = 99999;
			}

			else
			{
				oldstate = &cl_parse_entities[(oldframe->parse_entities +
										oldindex) & (MAX_PARSE_ENTITIES - 1)];
				oldnum = oldstate->number;
			}

			continue;
		}

		if (oldnum > newnum)
		{
			/* delta from baseline */
			if (cl_shownet->value == 3)
			{
				Com_Printf("   baseline: %i\n", newnum);
			}

			ent = CL_AllocEntity(newnum);

			CL_DeltaEntity(newframe, newnum,
					ent ? &ent->baseline : NULL,
					bits);

			continue;
		}
	}

	/* any remaining entities in the old frame are copied over */
	while (oldnum != 99999)
	{
		/* one or more entities from the old packet are unchanged */
		if (cl_shownet->value == 3)
		{
			Com_Printf("   unchanged: %i\n", oldnum);
		}

		CL_DeltaEntity(newframe, oldnum, oldstate, 0);

		oldindex++;

		if (oldindex >= oldframe->num_entities)
		{
			oldnum = 99999;
		}

		else
		{
			oldstate = &cl_parse_entities[(oldframe->parse_entities +
									oldindex) & (MAX_PARSE_ENTITIES - 1)];
			oldnum = oldstate->number;
		}
	}
}

static void
CL_ParsePlayerstate(frame_t *oldframe, frame_t *newframe)
{
	int flags, i;
	uint64_t statbits;
	player_state_t *state;

	state = &newframe->playerstate;

	/* clear to old value before delta parsing */
	if (oldframe)
	{
		*state = oldframe->playerstate;
	}

	else
	{
		memset(state, 0, sizeof(*state));
	}

	flags = MSG_ReadShort(&net_message);

	/* parse the pmove_state_t */
	if (flags & PS_M_TYPE)
	{
		state->pmove.pm_type = MSG_ReadByte(&net_message);
	}

	if (flags & PS_M_ORIGIN)
	{
		state->pmove.origin[0] = MSG_ReadShort(&net_message);
		state->pmove.origin[1] = MSG_ReadShort(&net_message);
		state->pmove.origin[2] = MSG_ReadShort(&net_message);
	}

	if (flags & PS_M_VELOCITY)
	{
		state->pmove.velocity[0] = MSG_ReadShort(&net_message);
		state->pmove.velocity[1] = MSG_ReadShort(&net_message);
		state->pmove.velocity[2] = MSG_ReadShort(&net_message);
	}

	if (flags & PS_M_TIME)
	{
		state->pmove.pm_time = MSG_ReadByte(&net_message);
	}

	if (flags & PS_M_FLAGS)
	{
		state->pmove.pm_flags = (unsigned short)MSG_ReadShort(&net_message);
	}

	if (flags & PS_M_GRAVITY)
	{
		state->pmove.gravity = MSG_ReadShort(&net_message);
	}

	if (flags & PS_M_DELTA_ANGLES)
	{
		state->pmove.delta_angles[0] = MSG_ReadShort(&net_message);
		state->pmove.delta_angles[1] = MSG_ReadShort(&net_message);
		state->pmove.delta_angles[2] = MSG_ReadShort(&net_message);
	}

	if (cl.attractloop)
	{
		state->pmove.pm_type = PM_FREEZE; /* demo playback */
	}

	/* parse the rest of the player_state_t */
	if (flags & PS_VIEWOFFSET)
	{
		state->viewoffset[0] = MSG_ReadChar(&net_message) * 0.25f;
		state->viewoffset[1] = MSG_ReadChar(&net_message) * 0.25f;
		state->viewoffset[2] = MSG_ReadChar(&net_message) * 0.25f;
	}

	if (flags & PS_VIEWANGLES)
	{
		state->viewangles[0] = MSG_ReadAngle16(&net_message);
		state->viewangles[1] = MSG_ReadAngle16(&net_message);
		state->viewangles[2] = MSG_ReadAngle16(&net_message);
	}

	if (flags & PS_KICKANGLES)
	{
		state->kick_angles[0] = MSG_ReadChar(&net_message) * 0.25f;
		state->kick_angles[1] = MSG_ReadChar(&net_message) * 0.25f;
		state->kick_angles[2] = MSG_ReadChar(&net_message) * 0.25f;
	}

	if (flags & PS_WEAPONINDEX)
	{
		state->gunindex = MSG_ReadByte(&net_message);
	}

	if (flags & PS_WEAPONFRAME)
	{
		state->gunframe = MSG_ReadByte(&net_message);
		state->gunoffset[0] = MSG_ReadChar(&net_message) * 0.25f;
		state->gunoffset[1] = MSG_ReadChar(&net_message) * 0.25f;
		state->gunoffset[2] = MSG_ReadChar(&net_message) * 0.25f;
		state->gunangles[0] = MSG_ReadChar(&net_message) * 0.25f;
		state->gunangles[1] = MSG_ReadChar(&net_message) * 0.25f;
		state->gunangles[2] = MSG_ReadChar(&net_message) * 0.25f;
	}

	if (flags & PS_BLEND)
	{
		state->blend[0] = MSG_ReadByte(&net_message) / 255.0f;
		state->blend[1] = MSG_ReadByte(&net_message) / 255.0f;
		state->blend[2] = MSG_ReadByte(&net_message) / 255.0f;
		state->blend[3] = MSG_ReadByte(&net_message) / 255.0f;
	}

	if (flags & PS_FOV)
	{
		state->fov = (float)MSG_ReadByte(&net_message);
	}

	if (flags & PS_RDFLAGS)
	{
		state->rdflags = MSG_ReadByte(&net_message);
	}

	/* parse stats */
	statbits = (uint32_t)MSG_ReadLong(&net_message);
	statbits |= (uint64_t)(uint32_t)MSG_ReadLong(&net_message) << 32;

	for (i = 0; i < MAX_STATS; i++)
	{
		if (statbits & (UINT64_C(1) << i))
		{
			state->stats[i] = MSG_ReadShort(&net_message);
		}
	}
}

static void
CL_FireEntityEvents(frame_t *frame)
{
	int pnum;

	if (SS_IsSessionActive())
	{
		SS_FireEntityEvents(0, frame, cl_parse_entities);
		return;
	}

	for (pnum = 0; pnum < frame->num_entities; pnum++)
	{
		entity_state_t *s1;
		int num;

		num = (frame->parse_entities + pnum) & (MAX_PARSE_ENTITIES - 1);
		s1 = &cl_parse_entities[num];

		if (s1->event)
		{
			CL_EntityEvent(s1);
		}

		if (s1->effects & EF_TELEPORTER)
		{
			CL_TeleporterParticles(s1);
		}
	}
}

static void
SHOWNET(const char *s)
{
	if (cl_shownet->value >= 2)
	{
		Com_Printf("%3i:%s\n", net_message.readcount - 1, s);
	}
}

static void
CL_ShowNetCmd(int cmd)
{
	if (cmd < 0)
	{
		Com_Error(ERR_DROP, "%3i: unexpected message end",
			net_message.readcount - 1);
		return;
	}

	if (cl_shownet->value >= 2)
	{
		if (cmd >= ARRLEN(svc_strings))
		{
			Com_Printf("%3i:BAD CMD %i\n", net_message.readcount - 1, cmd);
			return;
		}

		SHOWNET(svc_strings[cmd]);
	}
}

static int
CL_RiderDeck(void)
{
	const pmove_state_t *pm = &cl.frame.playerstate.pmove;
	if (pm->pm_type != PM_NORMAL || !(pm->pm_flags & PMF_ON_GROUND) ||
		(pm->pm_flags & (PMF_NO_PREDICTION | PMF_TIME_TELEPORT)))
		return 0;

	/* Use the same support test as Pmove once per received snapshot,
	 * including frames where there are no pending inputs to replay. */
	vec3_t point, below, mins = {-16, -16, -24}, maxs = {16, 16, 32};
	if (pm->pm_flags & PMF_DUCKED)
		maxs[2] = 4;
	for (int i = 0; i < 3; ++i)
		point[i] = pm->origin[i] * 0.125f;
	VectorCopy(point, below);
	below[2] -= 0.25f;
	trace_t tr = CL_TraceSnapshot(&cl.frame, cl_parse_entities, cl.playernum + 1,
		MASK_PLAYERSOLID, point, mins, maxs, below);
	if (!tr.ent || tr.ent == (struct edict_s *)1 || tr.plane.normal[2] < 0.7f)
		return 0;
	const entity_state_t *car = (const entity_state_t *)tr.ent;
	return car->solid == 31 && CL_IsRailEntity(car) ? car->number : 0;
}

/* Rotor entity numbers can precede the body after slot reuse. Associate
 * their spin with the body only once the entire snapshot is decoded. */
static void
CL_RecordAircraftMotion(const entity_state_t *body)
{
	remote_pose_t *pose = CL_RecordRemoteAircraft(&cl.remote_motion, body);
	if (!pose)
		return;
	for (int i = 0; i < cl.frame.num_entities; ++i)
	{
		const entity_state_t *part = &cl_parse_entities[(cl.frame.parse_entities + i) & (MAX_PARSE_ENTITIES - 1)];
		if (part->skinnum != body->number || part->modelindex <= 0 || part->modelindex >= MAX_MODELS)
			continue;
		int rotor = PP_HelicopterRotorIndex(cl.configstrings[CS_MODELS + part->modelindex]);
		if (rotor >= 0 && part->frame >= 0 && part->frame < 360)
			pose->rotor_phase[rotor] = part->frame;
		if (pose->rotor_phase[0] >= 0 && pose->rotor_phase[1] >= 0)
			break;
	}
}

static void
CL_ParseFrame(void)
{
	int cmd;
	int len;
	frame_t *old;

	memset(&cl.frame, 0, sizeof(cl.frame));

	cl.frame.serverframe = MSG_ReadLong(&net_message);
	cl.frame.deltaframe = MSG_ReadLong(&net_message);
	cl.frame.servertime = cl.frame.serverframe * cl.serverframetime;
	cl.frame.command_ack = cls.netchan.incoming_acknowledged;

	/* BIG HACK to let old demos continue to work */
	if (cls.serverProtocol != 26)
	{
		cl.surpressCount = MSG_ReadByte(&net_message);
	}

	if (cl_shownet->value == 3)
	{
		Com_Printf("   frame:%i  delta:%i\n", cl.frame.serverframe,
				cl.frame.deltaframe);
	}

	/* If the frame is delta compressed from data that we
	   no longer have available, we must suck up the rest of
	   the frame, but not use it, then ask for a non-compressed
	   message */
	if (cl.frame.deltaframe <= 0)
	{
		cl.frame.valid = true; /* uncompressed frame */
		old = NULL;
		cls.demowaiting = false; /* we can start recording now */
	}
	else
	{
		old = &cl.frames[cl.frame.deltaframe & UPDATE_MASK];

		if (!old->valid)
		{
			/* should never happen */
			Com_Printf("Delta from invalid frame (not supposed to happen!).\n");
		}

		if (old->serverframe != cl.frame.deltaframe)
		{
			/* The frame that the server did the delta from
			   is too old, so we can't reconstruct it properly. */
			Com_Printf("Delta frame too old.\n");
		}
		else if (cl.parse_entities - old->parse_entities > MAX_PARSE_ENTITIES -
				 128)
		{
			Com_Printf("Delta parse_entities too old.\n");
		}
		else
		{
			cl.frame.valid = true; /* valid delta parse */
		}
	}

	/* clamp time */
	if (cl.time > cl.frame.servertime)
	{
		cl.time = cl.frame.servertime;
	}

	else if (cl.time < cl.frame.servertime - cl.serverframetime)
	{
		cl.time = cl.frame.servertime - cl.serverframetime;
	}

	/* read areabits */
	len = MSG_ReadByte(&net_message);
	if (len < 0 || len > (int)sizeof(cl.frame.areabits))
	{
		Com_Error(ERR_DROP, "%s: bad areabits length %d", __func__, len);
		return;
	}
	MSG_ReadData(&net_message, &cl.frame.areabits, len);

	/* read playerinfo */
	cmd = MSG_ReadByte(&net_message);
	CL_ShowNetCmd(cmd);

	if (cmd != svc_playerinfo)
	{
		Com_Error(ERR_DROP, "%s: 0x%X not playerinfo",
			__func__, cmd);
		return;
	}

	CL_ParsePlayerstate(old, &cl.frame);

	/* read packet entities */
	cmd = MSG_ReadByte(&net_message);
	CL_ShowNetCmd(cmd);

	if (cmd != svc_packetentities)
	{
		Com_Error(ERR_DROP, "%s: 0x%X not packetentities",
			__func__, cmd);
		return;
	}

	CL_ParsePacketEntities(old, &cl.frame);

	/* save the frame off in the backup array for later delta comparisons */
	cl.frames[cl.frame.serverframe & UPDATE_MASK] = cl.frame;

	/* Local cosmetic motion follows the render clock between snapshots.
	 * Demo playback keeps the recorded timeline, including during seeks. */
	if (cl.frame.valid)
	{
		const player_state_t *ps = &cl.frame.playerstate;

		CL_UpdateClawHint(&cl.player_tips, ps);
		CL_RecordViewOffsets(&cl.view_offsets, ps, cls.realtime, cl.serverframetime);
		if (!cl.view_offsets.valid || (ps->pmove.pm_flags & PMF_TIME_TELEPORT))
			cl.view_sway.valid = false;

		if (ps->gunindex != cl.gun_anim_index)
		{
			cl.gun_anim_index = ps->gunindex;
			cl.gun_anim_frame = cl.gun_anim_from = ps->gunframe;
			cl.gun_anim_time = 0;
		}
		else if (ps->gunframe != cl.gun_anim_frame)
		{
			cl.gun_anim_from = cl.gun_anim_frame;
			cl.gun_anim_frame = ps->gunframe;
			cl.gun_anim_time = cl.attractloop ?
				(unsigned)(cl.frame.servertime - cl.serverframetime) : cls.realtime;
		}
	}

	if (cl.frame.valid)
	{
		/* getting a valid frame message ends the connection process */
		if (cls.state != ca_active)
		{
			cls.state = ca_active;
			cl.force_refdef = true;
			cl.predicted_origin[0] = cl.frame.playerstate.pmove.origin[0] * 0.125f;
			cl.predicted_origin[1] = cl.frame.playerstate.pmove.origin[1] * 0.125f;
			cl.predicted_origin[2] = cl.frame.playerstate.pmove.origin[2] * 0.125f;
			VectorCopy(cl.frame.playerstate.viewangles, cl.predicted_angles);

			if ((cls.disable_servercount != cl.servercount) && cl.refresh_prepped)
			{
				SCR_EndLoadingPlaque();  /* get rid of loading plaque */
			}

			cl.sound_prepped = true;

			if (paused_at_load)
			{
				if (cl_loadpaused->value == 1)
				{
					Cvar_Set("paused", "0");
				}

				paused_at_load = false;
			}
		}

		/* Keep every valid snapshot, even when several arrive before a
		 * draw. A listen host sees the same uneven remote inputs as any
		 * other client. Split views have separate entity streams. */
		netadrtype_t address = cls.netchan.remote_address.type;
		if (cl_player_smoothing->value && !cl.attractloop && !cl_timedemo->value &&
			!SS_IsSessionActive() && (address == NA_IP || address == NA_IP6 ||
				(address == NA_LOOPBACK && CL_MaxClients() > 1)))
		{
			qboolean has_train = false;
			CL_RemoteSnapshot(&cl.remote_motion, cl.frame.servertime, cl.serverframetime, cls.realtime);
			for (int i = 0; i < cl.frame.num_entities; ++i)
			{
				const entity_state_t *state = &cl_parse_entities[(cl.frame.parse_entities + i) & (MAX_PARSE_ENTITIES - 1)];
				if (state->modelindex == 255 && state->number != cl.playernum + 1)
					CL_RecordRemotePlayer(&cl.remote_motion, state);
				else if (CL_IsRailEntity(state))
				{
					CL_RecordRemoteRail(&cl.remote_motion, state);
					has_train |= state->solid == 31;
				}
				else if ((state->renderfx & RF_PP_PLAYER_COLOR) &&
					state->modelindex > 0 && state->modelindex < MAX_MODELS &&
					PP_IsPlasticHelicopterBody(cl.configstrings[CS_MODELS + state->modelindex]))
					CL_RecordAircraftMotion(state);
			}
			cl.remote_motion.deck = has_train ? CL_RiderDeck() : 0;
		}
		else
		{
			cl.remote_motion.interval = 0;
		}

		/* fire entity events */
		CL_FireEntityEvents(&cl.frame);
		CL_FirePredict_Frame();

		CL_CheckPredictionError();
	}
}

static void
CL_ParseServerData(void)
{
	extern cvar_t *fs_gamedirvar;
	char *str;
	int i;

	/* Clear all key states */
	In_FlushQueue();

	Com_DPrintf("Serverdata packet received.\n");

	/* wipe the client_state_t struct */
	CL_ClearState();
	cls.state = ca_connected;

	/* parse protocol version number */
	i = MSG_ReadLong(&net_message);
	cls.serverProtocol = i;

	/* another demo hack */
	if (Com_ServerState() && (PROTOCOL_VERSION == 34))
	{
	}
	else if ((i != PROTOCOL_VERSION) && (i != PROTOCOL_VERSION_RATE))
	{
		Com_Error(ERR_DROP, "Server returned version %i, not %i",
				i, PROTOCOL_VERSION);
		return;
	}

	cl.servercount = MSG_ReadLong(&net_message);
	cl.attractloop = MSG_ReadByte(&net_message);

	/* game directory */
	str = MSG_ReadString(&net_message);
	Q_strlcpy(cl.gamedir, str, sizeof(cl.gamedir));

	/* set gamedir */
	if ((*str && (!fs_gamedirvar->string || !*fs_gamedirvar->string ||
		  strcmp(fs_gamedirvar->string, str))) ||
		(!*str && (fs_gamedirvar->string && !*fs_gamedirvar->string)))
	{
		Cvar_Set("game", str);
	}

	if (!Com_ServerState() && cls.netchan.remote_address.type != NA_LOOPBACK &&
		!cl.attractloop)
	{
		FS_SetServerDownloadDir(NET_AdrToString(cls.netchan.remote_address));
	}
	else
	{
		FS_ClearServerDownloadPaths();
	}

	/* parse player entity number */
	cl.playernum = MSG_ReadShort(&net_message);

	/* get the full level name */
	str = MSG_ReadString(&net_message);

	/* a server faster than 10 Hz says how often this client gets a frame */
	cl.serverframetime = 100;
	if (i == PROTOCOL_VERSION_RATE)
	{
		int fps = MSG_ReadByte(&net_message);

		if ((fps < 10) || (fps > 100) || (1000 % fps))
		{
			Com_Error(ERR_DROP, "Server sent an invalid snapshot rate %i", fps);
			return;
		}

		cl.serverframetime = 1000 / fps;
	}

	if (cl.playernum == -1)
	{
		/* playing a cinematic or showing a pic, not a level */
		SCR_PlayCinematic(str);
	}
	else
	{
		/* seperate the printfs so the server
		 * message can have a color */
		Com_Printf("\n\n\35\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\37\n\n");
		Com_Printf("%c%s\n", 2, str);

		/* need to prep refresh at next oportunity */
		cl.refresh_prepped = false;
	}
}

static void
CL_ParseBaseline(void)
{
	unsigned bits;
	int newnum;
	centity_t *ent;

	newnum = CL_ParseEntityBits(&bits);
	ent = CL_AllocEntity(newnum);

	CL_ParseDelta(NULL, ent ? &ent->baseline : NULL, newnum, bits);
}

void
CL_LoadClientinfo(clientinfo_t *ci, char *s)
{
	int i;
	char *t;
	char model_name[MAX_QPATH];
	char skin_name[MAX_QPATH];
	char model_filename[MAX_QPATH];
	char pistol_model_filename[MAX_QPATH];
	char skin_filename[MAX_QPATH];
	char weapon_filename[MAX_QPATH];

	CL_SetClientWeaponColor(ci, "green");
	memset(ci->paint, 0, sizeof(ci->paint));
	ci->style = 0;
	ci->weapon_soldier_mask = 0;
	Q_strlcpy(model_name, "soldier", sizeof(model_name));
	Q_strlcpy(skin_name, "green", sizeof(skin_name));

	Q_strlcpy(ci->cinfo, s, sizeof(ci->cinfo));
	s = ci->cinfo;

	/* isolate the player's name */
	Q_strlcpy(ci->name, s, sizeof(ci->name));
	t = strstr(s, "\\");

	if (t)
	{
		ci->name[t - s] = 0;
		s = t + 1;
	}

	if (cl_noskins->value || (*s == 0))
	{
		strcpy(model_filename, "players/soldier/tris.md2");
		strcpy(pistol_model_filename, "players/soldier/tris_pistol.md2");
		strcpy(weapon_filename, "players/soldier/weapon.md2");
		strcpy(skin_filename, "players/soldier/green.pcx");
		strcpy(ci->iconname, "/players/soldier/green_i.pcx");
		ci->model = R_RegisterModel(model_filename);
		ci->model_pistol = R_RegisterModel(pistol_model_filename);

		if (!ci->model_pistol)
		{
			ci->model_pistol = ci->model;
		}

		memset(ci->weaponmodel, 0, sizeof(ci->weaponmodel));
		ci->weaponmodel[0] = R_RegisterModel(weapon_filename);
		if (ci->weaponmodel[0]) ci->weapon_soldier_mask = 1;
		ci->skin = R_RegisterSkin(skin_filename);
		ci->icon = Draw_FindPic(ci->iconname);
	}
	else
	{
		/* isolate the model name */
		Q_strlcpy(model_name, s, sizeof(model_name));
		t = strstr(model_name, "/");

		if (!t)
		{
			t = strstr(model_name, "\\");
		}

		if (!t || t == model_name || !t[1])
		{
			strcpy(model_name, "soldier");
			strcpy(skin_name, "green");
		}
		else
		{
			*t = 0;
			Q_strlcpy(skin_name, s + strlen(model_name) + 1, sizeof(skin_name));
		}

		/* The server prepends slot codes and optional style flags to the base color.
		 * Keep the ordinary skin, icon and team color as fallbacks. */
		const char *base = CL_BaseSkin(model_name, skin_name);
		if (base != skin_name)
		{
			int n = base - skin_name - 3;
			for (int j = 0; j < n && j < BAG_SLOTS + BAG_GUNS; ++j)
				ci->paint[j] = Bag_Decode(skin_name[2 + j]);
			if (n > BAG_SLOTS + BAG_GUNS) ci->style = (unsigned)strtoul(base - 3, NULL, 16);
			memmove(skin_name, base, strlen(base) + 1);
		}

		/* model file */
		Com_sprintf(model_filename, sizeof(model_filename),
				"players/%s/tris.md2", model_name);
		ci->model = R_RegisterModel(model_filename);

		if (!ci->model)
		{
			strcpy(model_name, "soldier");
			strcpy(skin_name, "green");
			Com_sprintf(model_filename, sizeof(model_filename),
					"players/soldier/tris.md2");
			ci->model = R_RegisterModel(model_filename);
		}

		/* skin file */
		Com_sprintf(skin_filename, sizeof(skin_filename),
				"players/%s/%s.pcx", model_name, skin_name);
		ci->skin = R_RegisterSkin(skin_filename);

		/* Unknown skins use the complete project player, including its icon. */
		if (!ci->skin)
		{
			strcpy(model_name, "soldier");
			strcpy(skin_name, "green");
			ci->model = R_RegisterModel("players/soldier/tris.md2");
			ci->skin = R_RegisterSkin("players/soldier/green.pcx");
		}

		/* optional alternate player model for pistol/blaster */
		Com_sprintf(pistol_model_filename, sizeof(pistol_model_filename),
				"players/%s/tris_pistol.md2", model_name);
		ci->model_pistol = R_RegisterModel(pistol_model_filename);

		if (!ci->model_pistol)
		{
			ci->model_pistol = ci->model;
		}

		/* weapon file */
		memset(ci->weaponmodel, 0, sizeof(ci->weaponmodel));
		for (i = 0; i < num_cl_weaponmodels; i++)
		{
			Com_sprintf(weapon_filename, sizeof(weapon_filename),
					"players/%s/%s", model_name, cl_weaponmodels[i]);
			ci->weaponmodel[i] = R_RegisterModel(weapon_filename);
			if (ci->weaponmodel[i] && !Q_stricmp(model_name, "soldier"))
				ci->weapon_soldier_mask |= 1U << i;

			if (!ci->weaponmodel[i] && Q_stricmp(model_name, "soldier"))
			{
				/* use the project weapon when an optional player lacks it */
				Com_sprintf(weapon_filename, sizeof(weapon_filename),
						"players/soldier/%s", cl_weaponmodels[i]);
				ci->weaponmodel[i] = R_RegisterModel(weapon_filename);
				if (ci->weaponmodel[i]) ci->weapon_soldier_mask |= 1U << i;
			}

			if (!cl_vwep->value)
			{
				break; /* only one when vwep is off */
			}
		}

		/* icon file */
		Com_sprintf(ci->iconname, sizeof(ci->iconname),
				"/players/%s/%s_i.pcx", model_name, skin_name);
		ci->icon = Draw_FindPic(ci->iconname);
		if (!ci->icon)
		{
			strcpy(ci->iconname, "/players/soldier/green_i.pcx");
			ci->icon = Draw_FindPic(ci->iconname);
		}
	}

	CL_SetClientWeaponColor(ci, skin_name);
	{
		struct image_s *body_skin = CL_PlayerBodySkin(model_name, ci);
		if (body_skin) ci->skin = body_skin;
	}

	/* must have loaded all data types to be valid */
	if (!ci->skin || !ci->icon || !ci->model || !ci->weaponmodel[0])
	{
		ci->skin = NULL;
		ci->icon = NULL;
		ci->model = NULL;
		ci->weaponmodel[0] = NULL;
		ci->weapon_soldier_mask = 0;
		CL_SetClientWeaponColor(ci, "green");
		return;
	}
}

/*
 * Load the skin, icon, and model for a client
 */
void
CL_ParseClientinfo(int player)
{
	char *s;
	clientinfo_t *ci;

	s = cl.configstrings[player + CS_PLAYERSKINS];

	ci = &cl.clientinfo[player];

	CL_LoadClientinfo(ci, s);
}

static void
CL_ParseConfigString(void)
{
	int i;
	char *s;
	char olds[MAX_QPATH];

	i = MSG_ReadShort(&net_message);

	if ((i < 0) || (i >= MAX_CONFIGSTRINGS))
	{
		Com_Error(ERR_DROP, "%s: configstring > MAX_CONFIGSTRINGS", __func__);
		return;
	}

	s = MSG_ReadString(&net_message);

	/* Only the status bar can span rows. Leave room for its terminator. */
	size_t rows = (i >= CS_STATUSBAR && i < CS_AIRACCEL) ? CS_AIRACCEL - i : 1;
	size_t width = sizeof(cl.configstrings[0]);
	size_t length = strlen(s);
	if (length >= rows * width)
	{
		Com_Error(ERR_DROP, "%s: oversize configstring", __func__);
		return;
	}
	Q_strlcpy(olds, cl.configstrings[i], sizeof(olds));
	memcpy((char *)&cl.configstrings + i * width, s, length + 1);

	/* do something apropriate */
	if ((i >= CS_LIGHTS) && (i < CS_LIGHTS + MAX_LIGHTSTYLES))
	{
		CL_SetLightstyle(i - CS_LIGHTS);
	}
	else if (i == CS_CDTRACK)
	{
		if (cl.refresh_prepped)
		{
			OGG_PlayTrack(cl.configstrings[CS_CDTRACK], true, true);
		}
	}
	else if ((i >= CS_MODELS) && (i < CS_MODELS + MAX_MODELS))
	{
		if (cl.refresh_prepped)
		{
			cl.model_draw[i - CS_MODELS] = R_RegisterModel(cl.configstrings[i]);

			if (cl.configstrings[i][0] == '*')
			{
				cl.model_clip[i - CS_MODELS] = CM_InlineModel(cl.configstrings[i]);
			}

			else
			{
				cl.model_clip[i - CS_MODELS] = NULL;
			}
		}
	}
	else if ((i >= CS_SOUNDS) && (i < CS_SOUNDS + MAX_MODELS))
	{
		if (cl.refresh_prepped)
		{
			cl.sound_precache[i - CS_SOUNDS] =
				S_RegisterSound(cl.configstrings[i]);
		}
	}
	else if ((i >= CS_IMAGES) && (i < CS_IMAGES + MAX_MODELS))
	{
		if (cl.refresh_prepped)
		{
			cl.image_precache[i - CS_IMAGES] = Draw_FindPic(cl.configstrings[i]);
		}
	}
	else if ((i >= CS_PLAYERSKINS) && (i < CS_PLAYERSKINS + MAX_CLIENTS))
	{
		if (cl.refresh_prepped && strcmp(olds, s))
		{
			CL_ParseClientinfo(i - CS_PLAYERSKINS);
		}
	}
}

static void
CL_ParseStartSoundPacket(void)
{
	vec3_t pos_v;
	float *pos;
	int channel, ent;
	int sound_num;
	float volume;
	float attenuation;
	int flags;
	float ofs;

	flags = MSG_ReadByte(&net_message);
	sound_num = MSG_ReadByte(&net_message);
	if (sound_num < 0)
	{
		Com_Error(ERR_DROP, "%s: unexpected message end", __func__);
	}

	if (flags & SND_VOLUME)
	{
		volume = MSG_ReadByte(&net_message) / 255.0f;
	}

	else
	{
		volume = DEFAULT_SOUND_PACKET_VOLUME;
	}

	if (flags & SND_ATTENUATION)
	{
		attenuation = MSG_ReadByte(&net_message) / 64.0f;
	}

	else
	{
		attenuation = DEFAULT_SOUND_PACKET_ATTENUATION;
	}

	if (flags & SND_OFFSET)
	{
		ofs = MSG_ReadByte(&net_message) / 1000.0f;
	}

	else
	{
		ofs = 0;
	}

	if (flags & SND_ENT)
	{
		/* entity reletive */
		channel = MSG_ReadShort(&net_message);
		ent = channel >> 3;
		channel &= 7;
	}
	else
	{
		ent = 0;
		channel = 0;
	}

	if (flags & SND_POS)
	{
		/* positioned in space */
		MSG_ReadPos(&net_message, pos_v);

		pos = pos_v;
	}
	else
	{
		/* use entity number */
		pos = NULL;
	}

	if (sound_num >= MAX_SOUNDS)
	{
		Com_Printf("%s: incorrect sound id %d > MAX_SOUNDS\n",
			__func__, sound_num);
		return;
	}

	CL_StartBriefingSubtitles(sound_num);

	if (!cl.sound_precache[sound_num])
	{
		return;
	}

	S_StartSound(pos, ent, channel, cl.sound_precache[sound_num],
			volume, attenuation, ofs);
}

static qboolean
CL_AllowStuffText(const char *text)
{
	static const char *const allowed[] = {
		"changing", "reconnect", "precache", "cmd",
		"spectator", "skins", "play", "stop", "wait",
#define SERVER_REPLY(name, handler) name,
#include "menu/server_replies.inc"
#undef SERVER_REPLY
	};
	const char *p = text;

	if (!text || strchr(text, '$'))
	{
		return false;
	}

	while (*p)
	{
		char cmd[32];
		size_t len = 0;

		while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ';'))
		{
			p++;
		}
		if (!*p)
		{
			break;
		}
		while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != ';')
		{
			if (len + 1 < sizeof(cmd))
			{
				cmd[len++] = *p;
			}
			p++;
		}
		cmd[len] = '\0';

		qboolean ok = false;
		for (size_t i = 0; i < ARRLEN(allowed); i++)
		{
			if (!Q_stricmp(cmd, allowed[i]))
			{
				ok = true;
				break;
			}
		}
		if (!ok)
		{
			return false;
		}

		while (*p && *p != '\n' && *p != ';')
		{
			p++;
		}
	}

	return true;
}

void
CL_ParseServerMessage(void)
{
	int cmd;
	char *s;
	int i;

	/* if recording demos, copy the message out */
	if (cl_shownet->value == 1)
	{
		Com_Printf("%i ", net_message.cursize);
	}

	else if (cl_shownet->value >= 2)
	{
		Com_Printf("------------------\n");
	}

	/* parse the message */
	while (1)
	{
		if (net_message.readcount > net_message.cursize)
		{
			Com_Error(ERR_DROP, "%s: Bad server message", __func__);
			return;
		}

		cmd = MSG_ReadByte(&net_message);

		if (cmd == -1)
		{
			SHOWNET("END OF MESSAGE");
			break;
		}

		CL_ShowNetCmd(cmd);

		/* other commands */
		switch (cmd)
		{
			default:
				Com_Error(ERR_DROP, "%s: Illegible server message\n",
					__func__);
				return;

			case svc_nop:
				break;

			case svc_disconnect:
				M_ConnectionLost();
				Com_Error(ERR_DISCONNECT, "Server disconnected\n");
				return;

			case svc_reconnect:
				Com_Printf("Server disconnected, reconnecting\n");

				if (cls.download)
				{
					/* close download */
					fclose(cls.download);
					cls.download = NULL;
				}

				FS_ClearServerDownloadPaths();
				cls.state = ca_connecting;
				cls.connect_time = -99999; /* CL_CheckForResend() will fire immediately */
				break;

			case svc_print:
				i = MSG_ReadByte(&net_message);
				if (i < 0)
				{
					SHOWNET("END OF MESSAGE");
					break;
				}

				if (i == PRINT_CHAT)
				{
					S_StartLocalSound("misc/talk.wav");
					con.ormask = 128;
				}

				con_print_level = i;
				Com_Printf("%s", MSG_ReadString(&net_message));
				con_print_level = -1;
				con.ormask = 0;
				break;

			case svc_centerprint:
				SCR_CenterPrint(MSG_ReadString(&net_message));
				break;

			case svc_stufftext:
				s = MSG_ReadString(&net_message);
				Com_DPrintf("stufftext: %s\n", s);
				if (CL_AllowStuffText(s))
				{
					Cbuf_AddText(s);
				}
				else
				{
					Com_Printf("Ignored disallowed stufftext command\n");
				}
				break;

			case svc_serverdata:
				Cbuf_Execute();  /* make sure any stuffed commands are done */
				CL_ParseServerData();
				break;

			case svc_configstring:
				CL_ParseConfigString();
				break;

			case svc_sound:
				CL_ParseStartSoundPacket();
				break;

			case svc_spawnbaseline:
				CL_ParseBaseline();
				break;

			case svc_temp_entity:
				CL_ParseTEnt();
				break;

			case svc_muzzleflash:
			case svc_muzzleflash_silent:
				CL_ParseMuzzleFlash(false, cmd == svc_muzzleflash_silent);
				break;

			case svc_muzzleflash2:
			case svc_muzzleflash2_silent:
				CL_ParseMuzzleFlash(true, cmd == svc_muzzleflash2_silent);
				break;

			case svc_download:
				CL_ParseDownload();
				break;

			case svc_frame:
				CL_ParseFrame();
				break;

			case svc_inventory:
				CL_ParseInventory();
				break;

			case svc_layout:
				s = MSG_ReadString(&net_message);
				Q_strlcpy(cl.layout, s, sizeof(cl.layout));
				SCR_QuartermasterPurchase(cl.layout, &cl.qm_purchase);
				break;

			case svc_screen_image:
				CL_ParseScreenImage(&cl.screen_image, &net_message);
				break;

			case svc_player_tip:
				CL_ParsePlayerTip(&cl.player_tips, &net_message);
				break;

			case svc_playerinfo:
			case svc_packetentities:
			case svc_deltapacketentities:
				Com_Error(ERR_DROP, "Out of place frame data");
				return;
		}
	}

	CL_AddNetgraph();

	/* we don't know if it is ok to save a demo message
	   until after we have parsed the frame */
	if (cls.demorecording && !cls.demowaiting)
	{
		CL_WriteDemoMessage();
	}
}
