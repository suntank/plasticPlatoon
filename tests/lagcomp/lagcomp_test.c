/* Lag compensation: where the other players are put, and that they are put back. */
#include "../../src/game/lagcomp.c"
#include <assert.h>

game_import_t gi;
game_export_t globals;
game_locals_t game;
level_locals_t level;
float g_frametime = FRAMETIME;
int g_physframe;
edict_t *g_edicts;
cvar_t *deathmatch;

static edict_t entities[4];
static gclient_t clients[3];
static cvar_t dm, vars[4];
static int var_count, link_calls, lag_frames;
static float traced_x;

static cvar_t *cvar(const char *name, const char *value, int flags)
{
	cvar_t *var = &vars[var_count++];
	assert(var_count <= 4);
	var->value = strtof(value, NULL);
	(void)name; (void)flags;
	return var;
}

static void link_entity(edict_t *ent)
{
	if (!ent->linkcount)
	{
		VectorCopy(ent->s.origin, ent->s.old_origin);
	}
	++ent->linkcount;
	++link_calls;
}
static int get_lag_frames(edict_t *ent) { assert(ent == &entities[1]); return lag_frames; }
static int snapshot_frames = 1;
static int get_snapshot_frames(edict_t *ent) { assert(ent == &entities[1]); return snapshot_frames; }

/* The target is a hit only when it stands at x <= 130 when the trace is made. */
static trace_t trace(vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end, edict_t *pass, int mask)
{
	trace_t result = {0};
	(void)start; (void)mins; (void)maxs; (void)end; (void)pass; (void)mask;
	traced_x = entities[2].s.origin[0];
	result.fraction = traced_x <= 130 ? 0.5f : 1.0f;
	result.ent = traced_x <= 130 ? &entities[2] : &entities[0];
	return result;
}

static void player(int index, qboolean bot)
{
	edict_t *ent = &entities[index];
	ent->inuse = true;
	ent->client = &clients[index - 1];
	ent->health = 100;
	ent->solid = SOLID_BBOX;
	ent->svflags = bot ? SVF_BOT : 0;
	VectorSet(ent->mins, -16, -16, -24);
	VectorSet(ent->maxs, 16, 16, 32);
}

/* The target moves 32 units a frame; the shooter stands still. */
static void run_frames(int last)
{
	for (g_physframe = 1; g_physframe <= last; g_physframe++)
	{
		VectorSet(entities[2].s.origin, 32.0f * g_physframe, 0, 0);
		LagComp_Store();
	}
	g_physframe = last;
}

static void setup(void)
{
	memset(entities, 0, sizeof(entities));
	memset(clients, 0, sizeof(clients));
	memset(vars, 0, sizeof(vars));
	var_count = link_calls = 0;
	sv_lagcomp = NULL;
	lag_frames = 1;
	game.maxclients = 3;
	g_edicts = entities;
	LagComp_Reset();
	player(1, false);
	player(2, false);
	player(3, false);
	VectorSet(entities[3].s.origin, 0, 500, 0);
}

/* A hitscan rewind must not invalidate an entity's cached footing. */
static void test_rewind_preserves_ground_link(void)
{
	edict_t *rider = &entities[1];
	edict_t *ground = &entities[2];
	edict_t *unlinked = &entities[3];

	setup();
	run_frames(5);
	ground->linkcount = 7;
	rider->groundentity = ground;
	rider->groundentity_linkcount = ground->linkcount;
	VectorSet(unlinked->s.old_origin, 10, 20, 30);

	assert(LagComp_Begin(rider, LagComp_Delay(rider)));
	assert(ground->s.origin[0] == 112.0f);
	assert(rider->groundentity->linkcount == rider->groundentity_linkcount);
	assert(unlinked->linkcount == 0);
	assert(unlinked->s.old_origin[1] == 20);

	LagComp_End();
	assert(ground->s.origin[0] == 160.0f);
	assert(rider->groundentity->linkcount == rider->groundentity_linkcount);
	assert(unlinked->linkcount == 0);
	assert(unlinked->s.old_origin[1] == 20);
	assert(link_calls == 4);
}

int main(void)
{
	float back;

	gi.cvar = cvar;
	gi.trace = trace;
	gi.linkentity = link_entity;
	gi.GetClientLagFrames = get_lag_frames;
	gi.GetClientSnapshotFrames = get_snapshot_frames;
	dm.value = 1;
	deathmatch = &dm;

	/* The shooter acked frame 4 of 5: its view is between frames 3 and 4, 1.5 frames back. */
	setup();
	run_frames(5);
	back = LagComp_Delay(&entities[1]);
	assert(back == 1.5f);
	assert(LagComp_Begin(&entities[1], back));
	assert(entities[2].s.origin[0] == 112.0f); /* halfway between 96 and 128 */
	assert(entities[1].s.origin[0] == 0);      /* the shooter is never moved */
	assert(entities[3].s.origin[1] == 500);    /* a player that did not move stays */
	LagComp_End();
	assert(entities[2].s.origin[0] == 160.0f); /* back where it is now */
	assert(entities[2].mins[0] == -16 && entities[2].maxs[2] == 32);
	assert(link_calls >= 4);

	/* A trace sees the rewound target, and only that trace does. */
	{
		trace_t tr = LagComp_Trace(&entities[1], entities[1].s.origin, NULL, NULL,
			entities[2].s.origin, &entities[1], MASK_SHOT);
		int traces, gained, lost, swapped;

		assert(tr.ent == &entities[2] && traced_x == 112.0f);
		assert(entities[2].s.origin[0] == 160.0f);
		LagComp_Stats(&traces, &gained, &lost, &swapped);
		assert(traces == 1 && gained == 1 && lost == 0 && swapped == 0);
	}

	/* A bad connection is capped: 5 frames behind is 200 ms (2 frames), not 500. */
	lag_frames = 5;
	assert(LagComp_Delay(&entities[1]) == 2.0f);
	sv_lagcomp_max->value = 100;
	assert(LagComp_Delay(&entities[1]) == 1.0f);
	sv_lagcomp_max->value = 200;

	/* Nothing to rewind for: unknown lag, bots, the switch, other game modes. */
	lag_frames = -1;
	assert(LagComp_Delay(&entities[1]) == 0);
	lag_frames = 1;
	entities[1].svflags = SVF_BOT;
	assert(LagComp_Delay(&entities[1]) == 0);
	entities[1].svflags = 0;
	sv_lagcomp->value = 0;
	assert(LagComp_Delay(&entities[1]) == 0);
	sv_lagcomp->value = 1;
	dm.value = 0;
	assert(LagComp_Delay(&entities[1]) == 0);
	dm.value = 1;

	/* The dead and spectators are neither rewound nor stored. */
	entities[3].health = 0;
	setup();
	entities[3].health = 0;
	run_frames(5);
	assert(LagComp_Begin(&entities[1], 1.5f));
	assert(entities[3].s.origin[1] == 500);
	LagComp_End();

	/* A respawn between the samples is not blended into a flight across the map. */
	setup();
	g_physframe = 3;
	VectorSet(entities[2].s.origin, 0, 0, 0);
	LagComp_Store();
	g_physframe = 4;
	VectorSet(entities[2].s.origin, 2000, 0, 0);
	LagComp_Store();
	g_physframe = 5;
	LagComp_Store();
	assert(LagComp_Begin(&entities[1], 1.7f)); /* at 3.3: nearer frame 3 */
	assert(entities[2].s.origin[0] == 0);
	LagComp_End();
	assert(entities[2].s.origin[0] == 2000.0f);

	/* A history gap (an intermission) means no rewind, not a wrong one. */
	setup();
	g_physframe = 9;
	LagComp_Store();
	assert(!LagComp_Begin(&entities[1], 6.0f));

	/* The first frames of a map: a rewind to before frame 0 must not read an
	 * empty slot (framenum -1) or samples from the previous map. */
	setup();
	run_frames(LAG_HISTORY); /* every slot, slot 15 included, holds the old map */
	LagComp_Reset();
	g_physframe = 0;
	VectorSet(entities[2].s.origin, 900, 0, 0);
	LagComp_Store();
	assert(LagComp_Begin(&entities[1], 0.5f)); /* at -0.5: only frame 0 is real */
	assert(entities[2].s.origin[0] == 900.0f);
	LagComp_End();
	/* at -1.5: frames -2 and -1, both before the map (-1 was slot 15, last map's 480) */
	assert(!LagComp_Begin(&entities[1], 1.5f));
	assert(entities[2].s.origin[0] == 900.0f);

	test_rewind_preserves_ground_link();

	/* At 40 Hz history is per 25 ms frame. A 40 Hz client one frame behind
	 * sees 1.5 frames back; a 10 Hz one (every 4th frame) whose ack is 4
	 * frames old sees 4 + half its 4-frame snapshot gap; the 200 ms cap is
	 * 8 frames. */
	setup();
	g_frametime = 0.025f;
	run_frames(20);
	lag_frames = 1;
	assert(LagComp_Delay(&entities[1]) == 1.5f);
	lag_frames = 4;
	snapshot_frames = 4;
	assert(LagComp_Delay(&entities[1]) == 6.0f);
	lag_frames = 9;
	assert(LagComp_Delay(&entities[1]) == 8.0f);
	assert(LagComp_Begin(&entities[1], 6.0f)); /* frame 14 */
	assert(entities[2].s.origin[0] == 32.0f * 14);
	LagComp_End();
	g_frametime = FRAMETIME;
	snapshot_frames = 1;

	/* Respawning increments life_id, so samples from an earlier life never rewind the player. */
	setup();
	entities[3].health = 0;
	clients[1].life_id = 1;
	g_physframe = 2;
	VectorSet(entities[2].s.origin, 10, 0, 0);
	LagComp_Store();
	g_physframe = 3;
	VectorSet(entities[2].s.origin, 50, 0, 0);
	LagComp_Store();
	g_physframe = 4;
	clients[1].life_id = 2;
	VectorSet(entities[2].s.origin, 800, 0, 0);
	LagComp_Store();
	assert(!LagComp_Begin(&entities[1], 1.5f)); /* frame 2.5 had life_id 1 != 2 */
	assert(entities[2].s.origin[0] == 800.0f);

	/* Rewinds larger than LAG_HISTORY - 2 clamp instead of reading overwritten circular slots. */
	setup();
	run_frames(LAG_HISTORY);
	assert(LagComp_Begin(&entities[1], (float)LAG_HISTORY + 10.0f));
	assert(entities[2].s.origin[0] == 32.0f * (LAG_HISTORY - (LAG_HISTORY - 2)));
	LagComp_End();

	/* Blending between the previous stored frame and current live state when before + 1 == g_physframe. */
	setup();
	run_frames(4);
	g_physframe = 5;
	VectorSet(entities[2].s.origin, 32.0f * 5, 0, 0);
	assert(LagComp_Begin(&entities[1], 0.5f));
	assert(fabsf(entities[2].s.origin[0] - 32.0f * 4.5f) < 0.01f);
	LagComp_End();

	puts("lagcomp tests passed");
	return 0;
}
