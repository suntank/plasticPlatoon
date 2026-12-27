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
 * Jump in into the game.so and support functions.
 *
 * =======================================================================
 */

#include "header/local.h"

game_locals_t game;
level_locals_t level;
game_import_t gi;
game_export_t globals;
spawn_temp_t st;

int sm_meat_index;
int snd_fry;
int snd_rg_hum;
int snd_bfg_hum;
int meansOfDeath;

edict_t *g_edicts;

cvar_t *deathmatch;
cvar_t *coop;
cvar_t *coop_pickup_weapons;
cvar_t *coop_elevator_delay;
cvar_t *dmflags;
cvar_t *skill;
cvar_t *fraglimit;
cvar_t *timelimit;
cvar_t *password;
cvar_t *spectator_password;
cvar_t *needpass;
cvar_t *maxclients;
cvar_t *maxspectators;
cvar_t *maxentities;
cvar_t *g_select_empty;
cvar_t *dedicated;
cvar_t *g_footsteps;
cvar_t *g_monsterfootsteps;
cvar_t *g_jump_volume;
cvar_t *g_jump_interval;
cvar_t *g_fix_triggered;
cvar_t *g_commanderbody_nogod;

cvar_t *filterban;

cvar_t *sv_maxvelocity;
cvar_t *sv_gravity;

cvar_t *sv_rollspeed;
cvar_t *sv_rollangle;
cvar_t *gun_x;
cvar_t *gun_y;
cvar_t *gun_z;

cvar_t *run_pitch;
cvar_t *run_roll;
cvar_t *bob_up;
cvar_t *bob_pitch;
cvar_t *bob_roll;

cvar_t *sv_cheats;

cvar_t *flood_msgs;
cvar_t *flood_persecond;
cvar_t *flood_waitdelay;

cvar_t *sv_maplist;
cvar_t *sv_maprandom;

cvar_t *gib_on;

cvar_t *aimfix;
cvar_t *g_machinegun_norecoil;
cvar_t *g_quick_weap;
cvar_t *g_swap_speed;

static void G_RunFrame(void);
void plastic_helicopter_rotor_think(edict_t *rotor);
void plastic_helicopter_sync_rotor(edict_t *rotor);

/* =================================================================== */

static void
ShutdownGame(void)
{
	gi.dprintf("==== ShutdownGame ====\n");
	Progress_Shutdown();
	BotGraph_Shutdown();

	gi.FreeTags(TAG_LEVEL);
	gi.FreeTags(TAG_GAME);
}

/*
 * convert function declarations to correct one
 * (warning like from incompatible pointer type)
 * little bit better than cast function before set
 */
static void
ReadLevel_f(char *filename)
{
	ReadLevel(filename);
}

static void
WriteLevel_f(char *filename)
{
	WriteLevel(filename);
}

static void
ReadGame_f(char *filename)
{
	ReadGame(filename);
}

static void
WriteGame_f(char *filename, qboolean autosave)
{
	WriteGame(filename, autosave);
}

static void
SpawnEntities_f(char *mapname, char *entities, char *spawnpoint)
{
	SpawnEntities(mapname, entities, spawnpoint);
}

/*
 * Returns a pointer to the structure
 * with all entry points and global
 * variables
 */
Q2_DLL_EXPORTED game_export_t *
GetGameAPI(game_import_t *import)
{
	gi = *import;

	globals.apiversion = GAME_API_VERSION;
	globals.Init = InitGame;
	globals.Shutdown = ShutdownGame;
	globals.SpawnEntities = SpawnEntities_f;

	globals.WriteGame = WriteGame_f;
	globals.ReadGame = ReadGame_f;
	globals.WriteLevel = WriteLevel_f;
	globals.ReadLevel = ReadLevel_f;

	globals.ClientThink = ClientThink;
	globals.ClientConnect = ClientConnect;
	globals.ClientUserinfoChanged = ClientUserinfoChanged;
	globals.ClientDisconnect = ClientDisconnect;
	globals.ClientBegin = ClientBegin;
	globals.ClientCommand = ClientCommand;

	globals.RunFrame = G_RunFrame;

	globals.ServerCommand = ServerCommand;

	globals.edict_size = sizeof(edict_t);

	/* Initalize the PRNG */
	randk_seed();

	return &globals;
}

/*
 * this is only here so the functions
 * in shared source files can link
 */
void
Sys_Error(const char *error, ...)
{
	va_list argptr;
	char text[1024];

	va_start(argptr, error);
	vsnprintf(text, sizeof(text), error, argptr);
	va_end(argptr);

	gi.error("%s", text);
}

void
Com_Printf(const char *msg, ...)
{
	va_list argptr;
	char text[1024];

	va_start(argptr, msg);
	vsnprintf(text, sizeof(text), msg, argptr);
	va_end(argptr);

	gi.dprintf("%s", text);
}

/* ====================================================================== */

static void
ClientEndServerFrames(void)
{
	int i;
	edict_t *ent;

	/* calc the player views now that all
	   pushing and damage has been added */
	for (i = 0; i < maxclients->value; i++)
	{
		ent = g_edicts + 1 + i;

		if (!ent->inuse || !ent->client)
		{
			continue;
		}

		ClientEndServerFrame(ent);
	}

	/* Follow the finished poses and weapon state, independent of slot order. */
	if (deathmatch->value && !level.intermissiontime)
	{
		for (i = 0; i < maxclients->value; i++)
		{
			ent = g_edicts + 1 + i;
			if (ent->inuse && ent->client->resp.spectator && ent->client->chase_target)
			{
				UpdateChaseCam(ent);
			}
		}
	}
}

/*
 * Returns the created target changelevel
 */
static edict_t *
CreateTargetChangeLevel(char *map)
{
	edict_t *ent;

	if (!map)
	{
		return NULL;
	}

	ent = G_Spawn();
	ent->classname = "target_changelevel";
	Com_sprintf(level.nextmap, sizeof(level.nextmap), "%s", map);
	ent->map = level.nextmap;
	return ent;
}

/* Ordered lists wrap after the last map. Random play samples only other
 * entries, so even a two-map playlist never repeats back to back. */
static char *
NextPlaylistMap(char *list)
{
	const char *seps = " ,\n\r";
	char *save = NULL, *first = Q_strtok(list, seps, &save);
	char *choice = NULL;
	int choices = 0;

	for (char *map = first; map; map = Q_strtok(NULL, seps, &save))
	{
		if (!Q_stricmp(map, level.mapname))
		{
			if (!sv_maprandom->value)
			{
				char *next = Q_strtok(NULL, seps, &save);
				return next ? next : first;
			}
			if (!choice) choice = map; /* Only the current map is listed. */
		}
		else if (sv_maprandom->value)
		{
			/* Reservoir sampling gives each candidate an equal chance. */
			++choices;
			if (randk() % choices == 0) choice = map;
		}
	}
	return choice;
}

/*
 * The timelimit or fraglimit has been exceeded
 */
void
EndDMLevel(void)
{
	edict_t *ent;

	/* stay on same level flag */
	if ((int)dmflags->value & DF_SAME_LEVEL)
	{
		BeginIntermission(CreateTargetChangeLevel(level.mapname));
		return;
	}

	/* see if it's in the map list */
	if (*sv_maplist->string)
	{
		char *list = strdup(sv_maplist->string);
		char *next = NextPlaylistMap(list);
		if (next)
		{
			ent = CreateTargetChangeLevel(next);
			free(list);
			BeginIntermission(ent);
			return;
		}
		free(list);
	}

	if (level.nextmap[0]) /* go to a specific map */
	{
		BeginIntermission(CreateTargetChangeLevel(level.nextmap));
	}
	else    /* search for a changelevel */
	{
		ent = G_Find(NULL, FOFS(classname), "target_changelevel");

		if (!ent)
		{
			/* the map designer didn't include a changelevel,
			   so create a fake ent that goes back to the same
			   level */
			BeginIntermission(CreateTargetChangeLevel(level.mapname));
			return;
		}

		BeginIntermission(ent);
	}
}

static void
CheckNeedPass(void)
{
	int need;

	/* if password or spectator_password has
	   changed, update needpass as needed */
	if (password->modified || spectator_password->modified)
	{
		password->modified = spectator_password->modified = false;

		need = 0;

		if (*password->string && Q_stricmp(password->string, "none"))
		{
			need |= 1;
		}

		if (*spectator_password->string &&
			Q_stricmp(spectator_password->string, "none"))
		{
			need |= 2;
		}

		gi.cvar_set("needpass", va("%d", need));
	}
}

qboolean
DM_ScoreLimitHit(void)
{
	if (!fraglimit->value)
		return false;
	if (DM_IsTeamMatch())
		return DM_TeamScore(PP_TEAM_GREEN) >= fraglimit->value ||
			DM_TeamScore(PP_TEAM_RED) >= fraglimit->value;
	for (int i = 0; i < maxclients->value; i++)
	{
		if (g_edicts[i + 1].inuse && game.clients[i].resp.score >= fraglimit->value)
			return true;
	}
	return false;
}

qboolean
DM_TimeLimitHit(void)
{
	return timelimit->value && level.time >= timelimit->value * 60;
}

void
CheckDMRules(void)
{
	if (level.intermissiontime)
	{
		return;
	}

	if (!deathmatch->value)
	{
		return;
	}

	DM_ModeFrame();
	DM_PublishGoal(false);

	if (DM_TimeLimitHit())
	{
		gi.bprintf(PRINT_HIGH, "Timelimit hit.\n");
		EndDMLevel();
		return;
	}

	if (DM_RoundLimitHit())
	{
		gi.bprintf(PRINT_HIGH, "Round limit hit.\n");
		EndDMLevel();
		return;
	}

	if (DM_ScoreLimitHit())
	{
		gi.bprintf(PRINT_HIGH, DM_IsTeamMatch() ? "Team score limit hit.\n" : "Score limit hit.\n");
		EndDMLevel();
	}
}

static void
ExitLevel(void)
{
	int i;
	edict_t *ent;
	const char *nextmap = level.changemap;
	char command[256];

	Com_sprintf(command, sizeof(command), "gamemap \"%s\"\n", nextmap);
	gi.AddCommandString(command);
	level.changemap = NULL;
	level.intermission_state = INTERMISSION_WAITING;
	level.intermissiontime = 0;
	ClientEndServerFrames();

	/* clear some things before going to next level */
	for (i = 0; i < maxclients->value; i++)
	{
		ent = g_edicts + 1 + i;

		if (!ent->inuse)
		{
			continue;
		}

		if (ent->health > ent->max_health)
		{
			ent->health = ent->max_health;
		}
	}

	debristhisframe = 0;
	gibsthisframe = 0;
}

float g_frametime = FRAMETIME;
qboolean g_step_frame = true;
int g_physframe;
static int frame_sub; /* server frames since the last 100 ms step */

/* Server frames per 100 ms game step: 1, 2 or 4. */
int
G_FramesPerStep(void)
{
	int msec = gi.GetFrameMsec ? gi.GetFrameMsec() : 100;

	if ((msec <= 0) || (msec >= 100) || (100 % msec))
	{
		return 1;
	}

	return 100 / msec;
}

/* Keeps the world moving between two 100 ms steps: physics and the things
 * that ride on it, bot movement, players' model angles, and the positions
 * lag compensation rewinds to. Thinks still run when they are due. */
static void
G_RunSubFrame(void)
{
	int i;
	edict_t *ent;

	Bot_RunFrame();
	Roster_Frame();
	Admin_Frame();

	for (i = 0, ent = g_edicts; i < globals.num_edicts; i++, ent++)
	{
		if (!ent->inuse)
		{
			continue;
		}

		level.current_entity = ent;
		VectorCopy(ent->s.origin, ent->s.old_origin);

		/* if the ground entity moved, make sure we are still on it */
		if ((ent->groundentity) &&
			(ent->groundentity->linkcount != ent->groundentity_linkcount))
		{
			ent->groundentity = NULL;

			if (!(ent->flags & (FL_SWIM | FL_FLY)) &&
				(ent->svflags & SVF_MONSTER))
			{
				M_CheckGround(ent);
			}
		}

		if ((i > 0) && (i <= maxclients->value))
		{
			continue;
		}

		G_RunEntity(ent);
	}

	/* Finish player snapshots after physics, just like the full game step.
	 * Otherwise a pilot follows the aircraft's previous position. */
	for (i = 0, ent = g_edicts; i < globals.num_edicts; i++, ent++)
	{
		if (ent->inuse && i > 0 && i <= maxclients->value)
		{
			ClientSubFrame(ent);
		}
		else if (ent->inuse && ent->think == plastic_helicopter_rotor_think)
		{
			plastic_helicopter_sync_rotor(ent);
		}
	}

	LagComp_Store();
}

/*
 * Runs one server frame. Every 100 ms (each frame at 10 Hz) that is a full
 * game step; in between, G_RunSubFrame.
 */
static void
G_RunFrame(void)
{
	int i;
	int steps = G_FramesPerStep();
	edict_t *ent;

	g_frametime = FRAMETIME / steps;
	g_physframe++;
	frame_sub = level.framenum ? (frame_sub + 1) % steps : 0;
	g_step_frame = !frame_sub;

	if (!g_step_frame)
	{
		level.time = level.framenum * FRAMETIME + frame_sub * g_frametime;

		if (!level.intermissiontime && !QM_IsOpen() &&
			(level.intermission_state != INTERMISSION_EXIT))
		{
			G_RunSubFrame();
		}

		return;
	}

	level.framenum++;
	Progress_Frame();
	level.time = level.framenum * FRAMETIME;

	gibsthisframe = 0;
	debristhisframe = 0;

	/* choose a client for monsters to target this frame */
	AI_SetSightClient();

	/* exit intermissions */
	if (level.intermission_state == INTERMISSION_DM_AWARDS)
	{
		if (level.time >= level.intermissiontime + DM_AWARDS_DURATION)
		{
			level.intermission_state = INTERMISSION_QUARTERMASTER;
			for (i = 1; i <= game.maxclients; i++)
			{
				ent = &g_edicts[i];
				if (ent->inuse && !ent->client->resp.spectator)
				{
					QM_Enter(ent);
				}
			}
		}
		else
		{
			ClientEndServerFrames();
			return;
		}
	}
	if (QM_IsOpen())
	{
		if (QM_Frame())
		{
			ExitLevel();
		}
		else
		{
			ClientEndServerFrames();
		}
		return;
	}

	if (level.intermission_state == INTERMISSION_EXIT ||
		(level.intermission_state == INTERMISSION_RETURN_TO_BASE && level.time >= level.intermissiontime))
	{
		ExitLevel();
		return;
	}

	Bot_RunFrame();
	Roster_Frame();
	Admin_Frame();

	/* treat each object in turn
	   even the world gets a chance
	   to think */
	ent = &g_edicts[0];

	for (i = 0; i < globals.num_edicts; i++, ent++)
	{
		if (!ent->inuse)
		{
			continue;
		}

		level.current_entity = ent;
		/* Refresh ownership for old saves and actors whose allegiance changes. */
		if (!ent->client && (ent->svflags & SVF_MONSTER))
		{
			ent->s.renderfx &= ~(RF_PP_FRIENDLY_COLOR | RF_PP_ENEMY_COLOR);
			ent->s.renderfx |= (ent->monsterinfo.aiflags & AI_GOOD_GUY) ?
				RF_PP_FRIENDLY_COLOR : RF_PP_ENEMY_COLOR;
		}

		VectorCopy(ent->s.origin, ent->s.old_origin);

		/* if the ground entity moved, make sure we are still on it */
		if ((ent->groundentity) &&
			(ent->groundentity->linkcount != ent->groundentity_linkcount))
		{
			ent->groundentity = NULL;

			if (!(ent->flags & (FL_SWIM | FL_FLY)) &&
				(ent->svflags & SVF_MONSTER))
			{
				M_CheckGround(ent);
			}
		}

		if ((i > 0) && (i <= maxclients->value))
		{
			ClientBeginServerFrame(ent);
			continue;
		}

		G_RunEntity(ent);
		/* The snapshot builder sees only the shared edict prefix. Never
		 * advertise dead, allied, scripted or waiting reinforcements. */
		if (ent->inuse && (ent->svflags & SVF_MONSTER))
		{
			ent->svflags &= ~SVF_THERMAL_TARGET;
			if (!deathmatch->value && ent->health > 0 && !ent->deadflag &&
				ent->takedamage != DAMAGE_NO && ent->solid != SOLID_NOT &&
				!(ent->monsterinfo.aiflags & AI_GOOD_GUY) && ent->classname &&
				!Q_strncasecmp(ent->classname, "monster_", 8))
				ent->svflags |= SVF_THERMAL_TARGET;
		}
	}

	/* Attachments must follow the final body pose regardless of edict order. */
	for (i = 0, ent = g_edicts; i < globals.num_edicts; i++, ent++)
	{
		if (ent->inuse && ent->think == plastic_helicopter_rotor_think)
		{
			plastic_helicopter_sync_rotor(ent);
		}
	}

	/* see if it is time to end a deathmatch */
	CheckDMRules();

	Coop_RescueFrame();

	/* see if needpass needs updated */
	CheckNeedPass();

	/* build the playerstate_t structures for all players */
	ClientEndServerFrames();

	/* what this frame's snapshots show, for lag compensation */
	LagComp_Store();
}
