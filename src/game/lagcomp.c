/* Plastic Platoon lag compensation. GPL version 2 or later.
 *
 * A player aims at what the client draws: the world as of the snapshot it was
 * showing, which is the server frame its latest command acknowledged, blended
 * part-way toward the one before it. The server resolves the shot against the
 * players where they are now, so a moving target is hit only by leading it by
 * the whole delay. For each hitscan trace the other players are therefore put
 * back where that snapshot had them, the trace is made, and they are restored
 * before anything else happens: damage, deaths and item drops all see the real
 * positions.
 *
 * History is kept per server frame, so at sv_fps 40 a rewind lands within
 * 25 ms; a client sent fewer snapshots (cl_updaterate) is shown older ones,
 * and the interpolation part of its delay grows with its snapshot interval.
 *
 * Only players (humans and bots) are rewound; doors, platforms, vehicles and
 * projectiles are not. A rewind is capped (sv_lagcomp_max, milliseconds), and
 * bots shoot with what the server knows, so they are never rewound.
 *
 *   sv_lagcomp        1  0 turns it off
 *   sv_lagcomp_max  200  the furthest back a shot is taken, in ms
 *   sv_lagcomp_lerp 0.5  how far the shooter's view had moved from the previous
 *                        snapshot to the acknowledged one (0..1)
 */

#include "header/local.h"

#define LAG_HISTORY 32 /* server frames kept (800 ms at 40 Hz); a power of two */
#define LAG_MAX_PLAYERS 32

typedef struct
{
	qboolean valid;
	vec3_t origin, mins, maxs;
	int life_id;
} lag_sample_t;

typedef struct
{
	int framenum; /* g_physframe these samples belong to; -1 = empty */
	lag_sample_t player[LAG_MAX_PLAYERS];
} lag_frame_t;

typedef struct
{
	edict_t *ent;
	vec3_t origin, mins, maxs;
} lag_saved_t;

static lag_frame_t history[LAG_HISTORY];
static lag_saved_t saved[LAG_MAX_PLAYERS];
static int saved_count;

static cvar_t *sv_lagcomp, *sv_lagcomp_max, *sv_lagcomp_lerp;

/* counters for the match log: shots traced, and what rewinding changed */
static int stat_traces, stat_gained, stat_lost, stat_swapped;

static void
LagComp_Init(void)
{
	if (!sv_lagcomp)
	{
		sv_lagcomp = gi.cvar("sv_lagcomp", "1", 0);
		sv_lagcomp_max = gi.cvar("sv_lagcomp_max", "200", 0);
		sv_lagcomp_lerp = gi.cvar("sv_lagcomp_lerp", "0.5", 0);
	}
}

static int
LagComp_Players(void)
{
	return Q_min((int)game.maxclients, LAG_MAX_PLAYERS);
}

static qboolean
LagComp_Rewindable(const edict_t *ent)
{
	return ent->inuse && ent->client && ent->health > 0 && ent->solid == SOLID_BBOX &&
		!ent->client->resp.spectator;
}

void
LagComp_Reset(void)
{
	int i;

	/* -1 marks a slot empty; the samples go too, so nothing from the last map
	 * can be read back */
	memset(history, 0, sizeof(history));
	for (i = 0; i < LAG_HISTORY; i++)
	{
		history[i].framenum = -1;
	}
	saved_count = 0;
	stat_traces = stat_gained = stat_lost = stat_swapped = 0;
}

/* Called at the end of every game frame: this is what the snapshots show. */
void
LagComp_Store(void)
{
	lag_frame_t *frame = &history[g_physframe & (LAG_HISTORY - 1)];
	int i;

	frame->framenum = g_physframe;
	for (i = 0; i < LagComp_Players(); i++)
	{
		const edict_t *ent = &g_edicts[i + 1];
		lag_sample_t *sample = &frame->player[i];

		sample->valid = LagComp_Rewindable(ent);
		if (sample->valid)
		{
			VectorCopy(ent->s.origin, sample->origin);
			VectorCopy(ent->mins, sample->mins);
			VectorCopy(ent->maxs, sample->maxs);
			sample->life_id = ent->client->life_id;
		}
	}
}

static const lag_frame_t *
LagComp_Frame(int framenum)
{
	const lag_frame_t *frame;

	/* before the map's first frame; -1 would also match an empty slot */
	if (framenum < 0)
	{
		return NULL;
	}

	frame = &history[framenum & (LAG_HISTORY - 1)];
	return frame->framenum == framenum ? frame : NULL;
}

/*
 * How far back, in server frames, the shooter's view was; 0 when nothing
 * should be rewound.
 */
float
LagComp_Delay(const edict_t *shooter)
{
	float lerp, back;
	int lag, snapshot;

	LagComp_Init();
	if (!sv_lagcomp->value || !deathmatch->value || !shooter || !shooter->client ||
		(shooter->svflags & SVF_BOT) || !gi.GetClientLagFrames)
	{
		return 0;
	}

	lag = gi.GetClientLagFrames((edict_t *)shooter);
	if (lag < 0)
	{
		return 0;
	}

	/* the shooter's view sits between its two newest snapshots, which are
	 * `snapshot` server frames apart */
	snapshot = gi.GetClientSnapshotFrames ?
		Q_max(gi.GetClientSnapshotFrames((edict_t *)shooter), 1) : 1;
	lerp = Q_clamp(sv_lagcomp_lerp->value, 0.0f, 1.0f);
	back = lag + (1.0f - lerp) * snapshot;

	return Q_min(back, Q_max(sv_lagcomp_max->value, 0.0f) / (g_frametime * 1000.0f));
}

/* Update the collision links without reporting a move to standing entities. */
static void
LagComp_Relink(edict_t *ent)
{
	const int linkcount = ent->linkcount;
	vec3_t old_origin;

	VectorCopy(ent->s.old_origin, old_origin);
	gi.linkentity(ent);
	ent->linkcount = linkcount;
	VectorCopy(old_origin, ent->s.old_origin);
}

/* Put every other player where the shooter saw them, `back` frames ago. */
qboolean
LagComp_Begin(const edict_t *shooter, float back)
{
	float at, frac;
	int before;
	const lag_frame_t *older;
	const lag_frame_t *newer;
	int i;

	if (back > (float)(LAG_HISTORY - 2))
	{
		back = (float)(LAG_HISTORY - 2);
	}
	at = g_physframe - back;
	before = (int)floorf(at);
	frac = at - before;
	older = LagComp_Frame(before);
	newer = LagComp_Frame(before + 1);

	if (saved_count || back <= 0.01f ||
		(!older && !newer && before + 1 != g_physframe))
	{
		return false;
	}

	for (i = 0; i < LagComp_Players(); i++)
	{
		edict_t *ent = &g_edicts[i + 1];
		lag_sample_t live_sample;
		const lag_sample_t *from = older && older->player[i].valid ? &older->player[i] : NULL;
		const lag_sample_t *to = newer && newer->player[i].valid ? &newer->player[i] : NULL;
		lag_saved_t *keep;
		vec3_t delta;

		if (ent == shooter || !LagComp_Rewindable(ent))
		{
			continue;
		}
		if (!to && before + 1 == g_physframe)
		{
			live_sample.valid = true;
			VectorCopy(ent->s.origin, live_sample.origin);
			VectorCopy(ent->mins, live_sample.mins);
			VectorCopy(ent->maxs, live_sample.maxs);
			live_sample.life_id = ent->client->life_id;
			to = &live_sample;
		}
		if (from && from->life_id != ent->client->life_id)
		{
			from = NULL;
		}
		if (to && to->life_id != ent->client->life_id)
		{
			to = NULL;
		}
		if (!from && !to)
		{
			continue;
		}

		keep = &saved[saved_count++];
		keep->ent = ent;
		VectorCopy(ent->s.origin, keep->origin);
		VectorCopy(ent->mins, keep->mins);
		VectorCopy(ent->maxs, keep->maxs);

		if (from && to)
		{
			VectorSubtract(to->origin, from->origin, delta);
			/* a teleport or respawn between the samples is not a move to blend */
			if (VectorLength(delta) > 256.0f)
			{
				from = frac < 0.5f ? from : to;
				to = from;
				VectorClear(delta);
			}
			VectorMA(from->origin, frac, delta, ent->s.origin);
			{
				const lag_sample_t *box = frac < 0.5f ? from : to;

				VectorCopy(box->mins, ent->mins);
				VectorCopy(box->maxs, ent->maxs);
			}
		}
		else
		{
			const lag_sample_t *only = from ? from : to;

			VectorCopy(only->origin, ent->s.origin);
			VectorCopy(only->mins, ent->mins);
			VectorCopy(only->maxs, ent->maxs);
		}
		LagComp_Relink(ent);
	}

	return saved_count > 0;
}

void
LagComp_End(void)
{
	int i;

	for (i = 0; i < saved_count; i++)
	{
		lag_saved_t *keep = &saved[i];

		VectorCopy(keep->origin, keep->ent->s.origin);
		VectorCopy(keep->mins, keep->ent->mins);
		VectorCopy(keep->maxs, keep->ent->maxs);
		LagComp_Relink(keep->ent);
	}
	saved_count = 0;
}

/* gi.trace as the shooter saw the other players. */
trace_t
LagComp_Trace(const edict_t *shooter, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end,
	edict_t *passent, int contentmask)
{
	float back = LagComp_Delay(shooter);
	trace_t now, then;

	now = gi.trace(start, mins, maxs, end, passent, contentmask);
	if (back <= 0 || !LagComp_Begin(shooter, back))
	{
		return now;
	}

	then = gi.trace(start, mins, maxs, end, passent, contentmask);
	LagComp_End();

	stat_traces++;
	if (now.ent != then.ent)
	{
		const qboolean was_player = now.ent && now.ent->client;
		const qboolean is_player = then.ent && then.ent->client;

		if (!was_player && is_player)
		{
			stat_gained++;
		}
		else if (was_player && !is_player)
		{
			stat_lost++;
		}
		else if (was_player && is_player)
		{
			stat_swapped++;
		}
	}

	return then;
}

void
LagComp_Stats(int *traces, int *gained, int *lost, int *swapped)
{
	*traces = stat_traces;
	*gained = stat_gained;
	*lost = stat_lost;
	*swapped = stat_swapped;
}
