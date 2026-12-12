/* Server-side deathmatch goals and execution through the normal player code. */
#include "header/local.h"
#include "header/bot_nav.h"
#include "header/bot_combat.h"

#define BOT_RETRY_SECONDS 8
#define BOT_VANTAGE_DWELL 2
#define BOT_SNIPER_DWELL 22
#define BOT_PERCH_DEFENSE_RANGE 180
#define BOT_STALL_MSEC 400
#define BOT_LOCAL_MOVE_BUDGET 144
/* Breadcrumbs back to air: one every 48 units while the head is under water. */
#define BOT_DIVE_POINTS 32
#define BOT_DIVE_SPACING 48
/* Full swimming speed is 150 units/s. Turns and walls make the way back slower. */
#define BOT_SWIM_SPEED 120
#define BOT_AIR_MARGIN 2.0f

/* Up to two useful stops, followed by the destination. */
typedef struct
{
	int stops[3], count;
	float committed_until;
	vec3_t planned_from;
} bot_plan_t;

typedef struct
{
	bot_plan_t plan;
	bot_route_step_t route[BOT_ROUTE_LIMIT + BOT_PATROL_STEPS];
	bot_route_step_t wait_loop[BOT_WAIT_LOOP_STEPS];
	int loop_cursor, loop_length;
	qboolean loop_tried;
	bot_nav_start_t lead_end, route_end;
	bot_combat_t combat;
	float retry[MAX_EDICTS], next_jump_clear;
	byte deferred[MAX_EDICTS];
	int cursor, length, lead_steps, target, hold_target;
	int stall_msec, still_frames, tracked_goal;
	float goal_best_distance, goal_progress_time, next_decision;
	float hold_until, pursue_after, disengage_until, next_direct, next_approach, search_started;
	vec3_t trail[8];
	int trail_count, trail_next;
	vec3_t dive[BOT_DIVE_POINTS], air_origin;
	int dive_count;
	qboolean surfacing;
	vec3_t pursuit_origin, progress_origin, frame_origin;
	qboolean fine, ordered_vantage, pursuing, sniper_hold, perch_logged, recovering, partial, fighting;
	qboolean extendable;
} bot_actor_t;

typedef struct
{
	edict_t *bot;
	unsigned char pickup[MAX_EDICTS]; /* 1 pending, 2 reached, 3 acquired */
	unsigned char attempts[MAX_EDICTS];
	int total, reached, acquired, started, vantage;
	int ladder, swim, water_exit, jump, step_up, deaths;
	float jump_origin;
	qboolean finished, airborne_jump, submerged;
} bot_verification_t;

typedef struct
{
	bot_nav_metrics_t nav;
	int active, alive, waiting, planner_slot, goal, direct, partial, deferred, approach, stationary;
	int patrols, wait_loops, jump_exits, prolonged, lookahead_slices, joined_routes, stationary_combat, stationary_hold;
} bot_frame_profile_t;

typedef struct
{
	int search;
	int local_moves;
} bot_frame_budget_t;

static bot_actor_t *actors[MAX_CLIENTS];
static bot_verification_t verification;
static int next_slot;
static int escapes_started, escapes_completed, escapes_failed;

static qboolean
Bot_CombatLog(void)
{
	static cvar_t *setting;
	if (!setting)
		setting = gi.cvar("bot_combat_debug", "0", 0);
	return setting->value != 0;
}

static bot_actor_t *
Bot_Actor(edict_t *ent)
{
	int slot = ent - g_edicts - 1;
	if (!actors[slot])
		actors[slot] = gi.TagMalloc(sizeof(*actors[slot]), TAG_LEVEL);
	return actors[slot];
}

int
Bot_MovesPerFrame(void)
{
	int moves = (int)(g_frametime * 1000.0f + 0.5f) / BOT_MOVE_MSEC;

	return moves < 1 ? 1 : moves;
}

float
Bot_MovementSpeed(const edict_t *ent)
{
	const bot_actor_t *actor = actors[ent - g_edicts - 1];
	float speed;
	if (!actor)
		return 0;
	speed = hypotf(ent->s.origin[0] - actor->frame_origin[0],
		ent->s.origin[1] - actor->frame_origin[1]) / g_frametime;
	return speed >= 5 ? speed : 0;
}

qboolean
Bot_CanFire(edict_t *ent)
{
	const bot_actor_t *actor = actors[ent - g_edicts - 1];
	return actor && BotCombat_CanFire(ent, &actor->combat);
}

static qboolean
Bot_IsVantage(const edict_t *ent)
{
	return ent->inuse && ent->classname && !strcmp(ent->classname, "info_bot_vantage");
}

static qboolean
Bot_IsPickup(const edict_t *ent)
{
	return ent->inuse && ent->item && ent->item->pickup && ent->solid == SOLID_TRIGGER &&
		!(ent->spawnflags & (DROPPED_ITEM | DROPPED_PLAYER_ITEM));
}

void
SP_info_bot_vantage(edict_t *ent)
{
	if (!deathmatch->value)
	{
		G_FreeEdict(ent);
		return;
	}
	ent->svflags |= SVF_NOCLIENT;
	ent->solid = SOLID_NOT;
}

void
Bot_ResetLevel(void)
{
	memset(actors, 0, sizeof(actors));
	memset(&verification, 0, sizeof(verification));
	next_slot = 0;
	escapes_started = escapes_completed = escapes_failed = 0;
	BotNav_Reset();
}

void
Bot_ClientRemoved(edict_t *ent)
{
	int slot = ent - g_edicts - 1;

	BotNav_Stop(ent);
	if (actors[slot])
	{
		gi.TagFree(actors[slot]);
		actors[slot] = NULL;
	}
	if (verification.bot == ent)
		memset(&verification, 0, sizeof(verification));
}

void
Bot_PickupTouch(edict_t *item, edict_t *bot, qboolean taken)
{
	bot_actor_t *actor = actors[bot - g_edicts - 1];
	int number = item - g_edicts;
	unsigned char previous = verification.pickup[number];

	if (actor)
	{
		actor->retry[number] = level.time + (taken ? 4 : BOT_RETRY_SECONDS);
		actor->deferred[number] = 0;
		if (actor->target == number || (actor->plan.count && actor->plan.stops[actor->plan.count - 1] == number))
			actor->next_decision = 0;
	}
	if (taken && verification.bot != bot && Bot_CombatLog())
		gi.dprintf("bot_item slot=%d item=%s health=%d\n", (int)(bot - g_edicts - 1), item->classname, bot->health);
	if (taken && item->item->weapmodel == WEAP_RAILGUN && verification.bot != bot && Bot_CombatLog())
		gi.dprintf("bot_combat pickup slot=%d weapon=%s\n", (int)(bot - g_edicts - 1), item->classname);
	if (verification.bot != bot || verification.finished || !previous)
		return;
	if (previous == 1 || (taken && previous == 2))
	{
		if (previous == 1)
			verification.reached++;
		if (taken)
			verification.acquired++;
		verification.pickup[number] = taken ? 3 : 2;
		gi.dprintf("bot_verify pickup %d %s %s %.1f %.1f %.1f\n", number,
			taken ? "acquired" : "reached", item->classname,
			item->s.origin[0], item->s.origin[1], item->s.origin[2]);
	}
}

static void
Bot_FinishVerification(qboolean passed)
{
	int i;

	for (i = 1; i < globals.num_edicts; i++)
	{
		if (verification.pickup[i] == 1)
		{
			const edict_t *item = &g_edicts[i];
			gi.dprintf("bot_verify missing %d %s %.1f %.1f %.1f\n", i,
				item->classname, item->s.origin[0], item->s.origin[1], item->s.origin[2]);
		}
	}
	gi.dprintf("bot_verify %s total=%d reached=%d acquired=%d perch=%d "
		"ladder=%d swim=%d water_exit=%d jump=%d step_up=%d deaths=%d frames=%d\n",
		passed ? "PASS" : "FAIL", verification.total, verification.reached,
		verification.acquired, verification.vantage, verification.ladder, verification.swim,
		verification.water_exit, verification.jump, verification.step_up, verification.deaths,
		level.framenum - verification.started);
	verification.finished = true;
}

typedef struct
{
	byte uses_ammo[MAX_ITEMS];
	float best_gun;
	qboolean close_gun;
} bot_loadout_t;

static qboolean
Bot_CloseDefenseGun(const gitem_t *weapon)
{
	switch (weapon->weapmodel)
	{
		case WEAP_SHOTGUN:
		case WEAP_SUPERSHOTGUN:
		case WEAP_MACHINEGUN:
		case WEAP_CHAINGUN:
		case WEAP_HYPERBLASTER:
		case WEAP_SMG:
		case WEAP_THUNDERHEAD:
			return true;
		default:
			return false;
	}
}

static void
Bot_ReadLoadout(edict_t *ent, bot_loadout_t *loadout)
{
	for (int i = 1; i < game.num_items; i++)
	{
		gitem_t *weapon = GetItemByIndex(i);
		if (!weapon || !(weapon->flags & IT_WEAPON) || (weapon->flags & IT_AMMO) ||
			!ent->client->pers.inventory[i] || !weapon->ammo)
			continue;
		gitem_t *ammo = FindItem(weapon->ammo);
		if (!ammo)
			continue;
		loadout->uses_ammo[ITEM_INDEX(ammo)] = true;
		if (ent->client->pers.inventory[ITEM_INDEX(ammo)] >= weapon->quantity)
		{
			float preference = BotCombat_WeaponPreference(ent, weapon);
			loadout->best_gun = Q_max(loadout->best_gun, preference);
			if (Bot_CloseDefenseGun(weapon))
				loadout->close_gun = true;
		}
	}
}

static float
Bot_AmmoValue(edict_t *ent, const gitem_t *ammo, const bot_loadout_t *loadout)
{
	int index = ITEM_INDEX(ammo);
	int have = ent->client->pers.inventory[index];
	int cap = QM_AmmoCap(ent->client, ammo->tag);
	if (have >= cap || (((int)dmflags->value & DF_INFINITE_AMMO) && have > 0))
		return 0;
	float missing = (float)(cap - have) / cap;
	if (ammo->tag == AMMO_GRENADES || ammo->tag == AMMO_PROX_MINES)
		return missing * (have ? 1.2f : 3.0f);
	if (!loadout->uses_ammo[index])
		return 0;
	return missing * (have < ammo->quantity ? 7.0f : 2.0f);
}

static float
Bot_ItemValue(edict_t *ent, const edict_t *item, const bot_loadout_t *loadout)
{
	const gitem_t *type = item->item;
	if (!strcmp(item->classname, "item_pack"))
		return AmmoPackHasRoom(ent, true) ? 2 : 0;
	if (!strcmp(item->classname, "item_bandolier"))
		return AmmoPackHasRoom(ent, false) ? 1.5f : 0;
	if (type->flags & IT_AMMO)
		return Bot_AmmoValue(ent, type, loadout);
	if (type->flags & IT_WEAPON)
	{
		if (ent->client->pers.inventory[ITEM_INDEX(type)])
		{
			if ((int)dmflags->value & DF_WEAPONS_STAY)
				return 0;
			gitem_t *ammo = type->ammo ? FindItem(type->ammo) : NULL;
			return ammo ? Bot_AmmoValue(ent, ammo, loadout) : 0;
		}
		float quality = BotCombat_WeaponPreference(ent, type);
		if (quality <= 0)
			return 0;
		float value = loadout->best_gun <= 1.2f ? 7 + 2 * quality :
			2 + 5 * Q_max(0, quality - loadout->best_gun);
		switch (type->weapmodel)
		{
			case WEAP_BFG: return value + 15;
			case WEAP_RAILGUN: return value + 14;
			case WEAP_ROCKETLAUNCHER: return value + 8;
			default: return value;
		}
	}
	if (!strcmp(item->classname, "item_health_mega"))
	{
		/* Overhealth is valuable even with only a scratch. Diminishing
		 * returns keep a well-stocked bot interested in its next weapon. */
		float value = Q_clamp(25.0f + 0.12f * (ent->max_health - ent->health), 4.0f, 35.0f);
		return ent->health <= ent->max_health / 3 ? value + 18 : value;
	}
	if (!strncmp(item->classname, "item_health", 11))
	{
		int missing = ent->max_health - ent->health;
		if (missing <= 0)
			return (item->style & HEALTH_IGNORE_MAX) ? Q_min(item->count, 100) * 0.05f : 0;
		return (ent->health <= ent->max_health / 3 ? 10.0f : 0.6f) +
			Q_min(item->count, missing) * (ent->health <= ent->max_health / 3 ? 1.0f : 0.2f);
	}
	if (type->flags & IT_ARMOR)
	{
		const gitem_armor_t *info = type->info;
		int current = ArmorIndex(ent);
		if (type->tag == ARMOR_SHARD || !info)
			return 0.8f;
		const gitem_armor_t *worn = current ? GetItemByIndex(current)->info : NULL;
		if (worn && worn->normal_protection >= info->normal_protection &&
			ent->client->pers.inventory[current] >= worn->max_count + QM_DeathmatchArmorBonus(ent->client))
			return 0;
		return 2 + info->base_count * info->normal_protection * (current ? 0.07f : 0.12f);
	}
	return 0.8f;
}

static int
Bot_VerificationGoal(edict_t *ent, bot_actor_t *actor)
{
	int best = 0;
	float best_cost = 0;
	for (int i = game.maxclients + 1; i < globals.num_edicts; i++)
	{
		edict_t *candidate = &g_edicts[i];
		if (actor->retry[i] > level.time || verification.attempts[i] >= 3)
			continue;
		qboolean vantage = Bot_IsVantage(candidate);
		if (vantage ? verification.reached != verification.total :
			(!Bot_IsPickup(candidate) || verification.pickup[i] != 1))
			continue;
		vec3_t delta;
		VectorSubtract(candidate->s.origin, ent->s.origin, delta);
		delta[2] *= 1.6f;
		float cost = (48 + VectorLength(delta)) / (vantage ? 1000 : 1);
		if (!best || cost < best_cost)
		{
			best = i;
			best_cost = cost;
		}
	}
	return best;
}

static float
Bot_TravelDistance(const vec3_t from, const vec3_t to)
{
	vec3_t delta;
	VectorSubtract(to, from, delta);
	delta[2] *= 1.6f;
	return VectorLength(delta);
}

/* Estimate travel here. Only the selected leg gets a Pmove search. */
static int
Bot_Destination(edict_t *ent, bot_actor_t *actor, const bot_loadout_t *loadout, int incumbent)
{
	int best = 0;
	float best_score = 0;
	qboolean sniper = BotCombat_Sniper(ent) != NULL;
	qboolean hurt = ent->health <= ent->max_health / 3;
	for (int i = game.maxclients + 1; i < globals.num_edicts; i++)
	{
		edict_t *item = &g_edicts[i];
		if (actor->retry[i] > level.time)
			continue;
		float value;
		if (Bot_IsPickup(item))
			value = Bot_ItemValue(ent, item, loadout);
		else if (sniper && Bot_IsVantage(item))
			value = hurt ? 8 : 110;
		else
			continue;
		if (value <= 0)
			continue;
		float distance = Bot_TravelDistance(ent->s.origin, item->s.origin);
		/* Urgent errands favor the nearest effective aid. A longer trip
		 * is worthwhile for a first mortar or a reserve of overhealth. */
		float score = value / ((hurt ? 80 : 320) + distance);
		if (incumbent == i)
			score *= 1.45f;
		if (score <= best_score)
			continue;
		if (distance < 400)
		{
			trace_t tr = gi.trace(ent->s.origin, NULL, NULL, item->s.origin, ent, MASK_SOLID);
			if (tr.fraction < 1)
				score *= 0.65f;
		}
		if (score > best_score)
		{
			best = i;
			best_score = score;
		}
	}
	return best;
}

typedef enum { BOT_STOP_NONE, BOT_STOP_GUN, BOT_STOP_ARMOR, BOT_STOP_SUPPLY } bot_stop_kind_t;

static bot_stop_kind_t
Bot_StopKind(edict_t *ent, const edict_t *item, const bot_loadout_t *loadout)
{
	const gitem_t *type = item->item;
	if (type->flags & IT_AMMO)
		return BOT_STOP_SUPPLY;
	if (type->flags & IT_WEAPON)
	{
		/* A rocket launcher or mortar alone cannot cover a close fight. */
		if (!loadout->close_gun && !ent->client->pers.inventory[ITEM_INDEX(type)] &&
			Bot_CloseDefenseGun(type))
			return BOT_STOP_GUN;
		return BOT_STOP_NONE;
	}
	if (type->flags & IT_ARMOR)
		return type->tag == ARMOR_SHARD ? BOT_STOP_NONE : BOT_STOP_ARMOR;
	if (ent->health < ent->max_health && !strncmp(item->classname, "item_health", 11))
		return BOT_STOP_SUPPLY;
	return BOT_STOP_NONE;
}

static void
Bot_BuildPlan(edict_t *ent, bot_actor_t *actor, const bot_loadout_t *loadout, int destination)
{
	bot_plan_t *plan = &actor->plan;
	plan->count = 0;
	if (!destination)
		return;

	const float *end = g_edicts[destination].s.origin;
	float *from = ent->s.origin;
	int used = 0;
	float allowance = Q_min(128, Bot_TravelDistance(from, end) * 0.25f);
	while (plan->count < ARRLEN(plan->stops) - 1 && ent->health > ent->max_health / 3)
	{
		float remaining = Bot_TravelDistance(from, end);
		if (remaining < 140)
			break;
		int best = 0;
		float best_score = 0, best_extra = 0;
		bot_stop_kind_t best_kind = BOT_STOP_NONE;
		for (int i = game.maxclients + 1; i < globals.num_edicts; i++)
		{
			edict_t *item = &g_edicts[i];
			if (i == destination || actor->retry[i] > level.time || !Bot_IsPickup(item))
				continue;
			bot_stop_kind_t kind = Bot_StopKind(ent, item, loadout);
			if (!kind || (used & (1 << kind)))
				continue;
			float leg = Bot_TravelDistance(from, item->s.origin);
			float onward = Bot_TravelDistance(item->s.origin, end);
			float extra = Q_max(0, leg + onward - remaining);
			if (leg > 300 || onward > remaining - 24 || extra > allowance ||
				fabsf(item->s.origin[2] - from[2]) > 60)
				continue;
			float value = Bot_ItemValue(ent, item, loadout);
			if (value < 2)
				continue;
			float score = (value + (kind == BOT_STOP_GUN ? 12 : 0)) / (100 + leg + 3 * extra);
			if (score <= best_score)
				continue;
			trace_t tr = gi.trace(from, NULL, NULL, item->s.origin, ent, MASK_SOLID);
			if (tr.fraction < 1)
				continue;
			best = i;
			best_score = score;
			best_extra = extra;
			best_kind = kind;
		}
		if (!best)
			break;
		plan->stops[plan->count++] = best;
		used |= 1 << best_kind;
		from = g_edicts[best].s.origin;
		allowance -= best_extra;
	}
	plan->stops[plan->count++] = destination;
	plan->committed_until = level.time + 4;
	VectorCopy(ent->s.origin, plan->planned_from);
}

static int
Bot_FindVantage(const edict_t *ent, const bot_actor_t *actor)
{
	int i, best = 0;
	float best_distance = 0;

	for (i = game.maxclients + 1; i < globals.num_edicts; i++)
	{
		const edict_t *target = &g_edicts[i];
		vec3_t delta;
		float distance;

		if (!Bot_IsVantage(target) || actor->retry[i] > level.time)
			continue;
		VectorSubtract(target->s.origin, ent->s.origin, delta);
		delta[2] *= 1.6f;
		distance = DotProduct(delta, delta);
		if (!best || distance < best_distance)
		{
			best = i;
			best_distance = distance;
		}
	}
	return best;
}

static void
Bot_SetGoal(edict_t *ent, bot_actor_t *actor)
{
	bot_nav_goal_t goal = {0};
	edict_t *target = &g_edicts[actor->target];

	if (actor->pursuing)
	{
		goal.kind = BOT_NAV_PURSUIT;
		VectorCopy(actor->pursuit_origin, goal.origin);
	}
	else
	{
		goal.kind = Bot_IsVantage(target) ? BOT_NAV_VANTAGE : BOT_NAV_PICKUP;
		VectorCopy(target->s.origin, goal.origin);
		VectorCopy(target->absmin, goal.mins);
		VectorCopy(target->absmax, goal.maxs);
		if (goal.kind == BOT_NAV_VANTAGE && !actor->fine && !actor->ordered_vantage &&
			verification.bot != ent && Bot_CombatLog())
		{
			gitem_t *sniper = BotCombat_Sniper(ent);
			if (sniper)
				gi.dprintf("bot_combat choose_perch slot=%d id=%d weapon=%s\n",
					(int)(ent - g_edicts - 1), actor->target, sniper->classname);
		}
	}
	BotNav_Begin(ent, &goal, actor->fine, actor->lead_steps ? &actor->lead_end : NULL);
	actor->search_started = level.time;
}

static void
Bot_ClearRoute(edict_t *ent, bot_actor_t *actor)
{
	BotNav_Stop(ent);
	actor->target = actor->cursor = actor->length = actor->lead_steps = 0;
	actor->loop_length = 0;
	actor->loop_tried = false;
	actor->stall_msec = 0;
	actor->fine = actor->pursuing = actor->partial = actor->extendable = false;
	actor->tracked_goal = 0;
}

static void
Bot_EndGoal(edict_t *ent, bot_actor_t *actor, qboolean arrived)
{
	int number = actor->target;
	const edict_t *target = &g_edicts[number];
	qboolean verify = verification.bot == ent && !verification.finished;

	actor->next_decision = 0;
	if (actor->pursuing)
		actor->pursue_after = level.time + (arrived ? 1 : 3);
	if (number)
		actor->retry[number] = level.time + (Bot_IsVantage(target) ? 25 : BOT_RETRY_SECONDS);
	if (arrived)
		actor->deferred[number] = 0;
	if (arrived && Bot_IsVantage(target))
	{
		actor->sniper_hold = !verify && BotCombat_Sniper(ent);
		actor->perch_logged = false;
		actor->hold_until = level.time + (actor->sniper_hold ? BOT_SNIPER_DWELL : BOT_VANTAGE_DWELL);
		actor->hold_target = number;
	}
	if (!arrived && verify && number &&
		(verification.pickup[number] == 1 || Bot_IsVantage(target)))
	{
		verification.attempts[number]++;
		gi.dprintf("bot_verify retry %d %s attempt=%d from=%.1f %.1f %.1f\n",
			number, target->classname, verification.attempts[number],
			ent->s.origin[0], ent->s.origin[1], ent->s.origin[2]);
	}
	Bot_ClearRoute(ent, actor);
}

static void
Bot_Idle(edict_t *ent, float yaw, byte buttons)
{
	usercmd_t cmd = {0};
	short *delta = ent->client->ps.pmove.delta_angles;
	cmd.msec = BOT_MOVE_MSEC;
	cmd.angles[YAW] = (short)(ANGLE2SHORT(yaw) - delta[YAW]);
	cmd.angles[PITCH] = (short)-delta[PITCH];
	cmd.angles[ROLL] = (short)-delta[ROLL];
	cmd.buttons = buttons;
	ClientThink(ent, &cmd);
}

static void
Bot_Fall(edict_t *ent)
{
	float yaw = ent->client->v_angle[YAW];
	if (ent->client->ps.pmove.pm_flags & PMF_ON_LADDER)
		yaw = PM_LadderTimeToYaw(ent->client->ps.pmove.pm_time) + 180;

	/* A search rooted in the old position is stale once gravity moves us. */
	BotNav_Stop(ent);
	for (int i = 0; i < BOT_MOVES_PER_FRAME && !ent->deadflag; i++)
	{
		byte buttons = 0;
		if ((ent->client->ps.pmove.pm_flags & PMF_ON_LADDER) && !(ent->client->buttons & BUTTON_USE))
			buttons = BUTTON_USE;
		Bot_Idle(ent, yaw, buttons);
	}
}

static void
Bot_TrackTraversal(edict_t *ent, const bot_route_step_t *step, int old_water,
		qboolean was_grounded, float old_z)
{
	if (verification.bot != ent || verification.finished)
		return;
	if (ent->waterlevel >= 2 && old_water < 2)
		verification.swim++;
	if (ent->waterlevel >= 2)
		verification.submerged = true;
	if (ent->waterlevel == 0 && ent->groundentity && verification.submerged)
	{
		verification.water_exit++;
		verification.submerged = false;
	}
	if (step->kind == BOT_MOVE_LADDER && ent->waterlevel < 2
		&& (ent->client->ps.pmove.pm_flags & PMF_ON_LADDER) && ent->s.origin[2] - old_z > 3)
		verification.ladder++;
	if (step->kind == BOT_MOVE_JUMP && step->cmd.upmove && was_grounded
		&& !ent->groundentity && ent->waterlevel == 0 && ent->s.origin[2] - old_z > 3)
	{
		verification.jump++;
		verification.airborne_jump = true;
		verification.jump_origin = old_z;
	}
	if (verification.airborne_jump && (ent->groundentity || ent->waterlevel))
	{
		if (ent->groundentity && ent->s.origin[2] - verification.jump_origin > 18)
			verification.step_up++;
		verification.airborne_jump = false;
	}
}

static qboolean
Bot_AtVantage(const edict_t *ent, const edict_t *target)
{
	vec3_t delta;
	VectorSubtract(ent->s.origin, target->s.origin, delta);
	return ent->groundentity && fabsf(delta[2]) <= 7 &&
		delta[0] * delta[0] + delta[1] * delta[1] <= 24 * 24;
}

void
Bot_CombatDamage(edict_t *bot, edict_t *victim, int mod, int damage)
{
	bot_actor_t *actor;
	vec3_t delta;
	int perch = 0;

	if (bot == victim || !Bot_CombatLog())
		return;
	actor = actors[bot - g_edicts - 1];
	if ((mod & ~MOD_FRIENDLY_FIRE) == MOD_RAILGUN && actor && actor->sniper_hold &&
		actor->hold_target && Bot_AtVantage(bot, &g_edicts[actor->hold_target]))
		perch = actor->hold_target;
	VectorSubtract(victim->s.origin, bot->s.origin, delta);
	gi.dprintf("bot_combat hit slot=%d enemy=%d mod=%d damage=%d kill=%d perch=%d range=%.0f\n",
		(int)(bot - g_edicts - 1), (int)(victim - g_edicts - 1), mod, damage,
		victim->health <= 0, perch, VectorLength(delta));
}

static void
Bot_HoldVantage(edict_t *ent, bot_actor_t *actor)
{
	int number = actor->hold_target;
	edict_t *target = &g_edicts[number];
	gitem_t *sniper;
	int i;

	if (!Bot_IsVantage(target) || !Bot_AtVantage(ent, target))
	{
		actor->hold_target = 0;
		actor->target = number;
		Bot_EndGoal(ent, actor, false);
		return;
	}
	sniper = actor->sniper_hold ? BotCombat_Sniper(ent) : NULL;
	if (level.time < actor->hold_until && (!actor->sniper_hold || sniper))
	{
		if (sniper)
		{
			BotCombat_Equip(ent, &actor->combat, sniper);
			if (!actor->perch_logged && ent->client->pers.weapon == sniper)
			{
				actor->perch_logged = true;
				if (Bot_CombatLog())
					gi.dprintf("bot_combat perch slot=%d id=%d name=%s weapon=%s %.1f %.1f %.1f\n",
						(int)(ent - g_edicts - 1), number, target->targetname ? target->targetname : "unnamed",
						sniper->classname, ent->s.origin[0], ent->s.origin[1], ent->s.origin[2]);
			}
			BotCombat_Observe(ent, &actor->combat);
			BotCombat_Run(ent, &actor->combat, target);
		}
		else
		{
			for (i = 0; i < BOT_MOVES_PER_FRAME; i++)
				Bot_Idle(ent, target->s.angles[YAW], 0);
		}
		return;
	}
	actor->hold_target = 0;
	actor->ordered_vantage = false;
	if (verification.bot == ent && !verification.finished)
	{
		verification.vantage = number;
		gi.dprintf("bot_verify vantage %s %.1f %.1f %.1f\n",
			target->targetname ? target->targetname : "unnamed",
			ent->s.origin[0], ent->s.origin[1], ent->s.origin[2]);
		Bot_FinishVerification(verification.reached == verification.total);
	}
}

static qboolean
Bot_Diverged(const edict_t *ent, const bot_route_step_t *step)
{
	int axis;
	for (axis = 0; axis < 3; axis++)
	{
		if (fabsf(ent->s.origin[axis] - step->end[axis] * 0.125f) > 8)
			return true;
	}
	return false;
}

static void
Bot_StartEscape(edict_t *ent, bot_actor_t *actor, const bot_route_step_t *step)
{
	bot_route_step_t blocked = *step;
	Bot_EndGoal(ent, actor, false);
	escapes_started++;
	actor->length = BotNav_Escape(ent, &blocked, actor->route);
	actor->recovering = actor->length > 0;
	VectorCopy(ent->s.origin, actor->progress_origin);
	if (!actor->recovering)
		escapes_failed++;
}

static void
Bot_RunEscape(edict_t *ent, bot_actor_t *actor)
{
	int i;
	for (i = 0; i < BOT_MOVES_PER_FRAME && !ent->deadflag; i++)
	{
		bot_route_step_t *step = &actor->route[actor->cursor++];
		ClientThink(ent, &step->cmd);
		if (ent->deadflag || Bot_Diverged(ent, step))
		{
			escapes_failed++;
			break;
		}
		if (actor->cursor == actor->length)
		{
			vec3_t movement;
			VectorSubtract(ent->s.origin, actor->progress_origin, movement);
			if (DotProduct(movement, movement) >= 10 * 10)
				escapes_completed++;
			else
				escapes_failed++;
			break;
		}
	}
	if (ent->deadflag || i < BOT_MOVES_PER_FRAME)
	{
		actor->recovering = false;
		Bot_ClearRoute(ent, actor);
	}
}

static void
Bot_DropLead(edict_t *ent, bot_actor_t *actor)
{
	BotNav_Stop(ent);
	actor->lead_steps = actor->loop_length = 0;
	actor->loop_tried = false;
	actor->partial = true;
	actor->extendable = false;
	/* Allow the current short move to finish if it is still usable. */
	if (actor->cursor == actor->length)
		actor->cursor = actor->length = 0;
}

static void
Bot_Move(edict_t *ent, bot_actor_t *actor)
{
	const edict_t *target = &g_edicts[actor->target];
	qboolean vantage = !actor->pursuing && Bot_IsVantage(target);
	int i;

	for (i = 0; i < BOT_MOVES_PER_FRAME; i++)
	{
		if (ent->deadflag)
			return;
		if (actor->cursor < actor->length)
		{
			bot_route_step_t *step = &actor->route[actor->cursor++];
			int old_water = ent->waterlevel;
			qboolean grounded = ent->groundentity != NULL;
			qboolean wants_move = step->cmd.forwardmove || step->cmd.sidemove || step->cmd.upmove;
			float old_z = ent->s.origin[2];
			vec3_t before, movement;
			VectorCopy(ent->s.origin, before);
			ClientThink(ent, &step->cmd);
			Bot_TrackTraversal(ent, step, old_water, grounded, old_z);
			if (ent->deadflag)
				return;
			if (Bot_Diverged(ent, step))
			{
				vec3_t expected;
				int axis;

				VectorSubtract(ent->s.origin, before, movement);
				for (axis = 0; axis < 3; axis++)
					expected[axis] = step->end[axis] * 0.125f - before[axis];
				if (actor->target && !vantage && actor->retry[actor->target] > level.time)
					Bot_EndGoal(ent, actor, true);
				else if (wants_move && (DotProduct(movement, movement) < 4 * 4 ||
					DotProduct(movement, expected) < 0.5f * DotProduct(expected, expected)))
					Bot_StartEscape(ent, actor, step);
				else if (!actor->fine)
				{
					/* We moved, but a collision or landing changed where we ended up. */
					BotNav_Stop(ent);
					actor->cursor = actor->length = actor->lead_steps = 0;
					actor->partial = actor->extendable = false;
					actor->fine = true;
				}
				else
					Bot_EndGoal(ent, actor, false);
				return;
			}
			VectorSubtract(ent->s.origin, actor->progress_origin, movement);
			if (DotProduct(movement, movement) >= 10 * 10)
			{
				VectorCopy(ent->s.origin, actor->progress_origin);
				actor->stall_msec = 0;
			}
			else if (wants_move)
			{
				actor->stall_msec += step->cmd.msec;
				if (actor->stall_msec >= BOT_STALL_MSEC)
				{
					Bot_StartEscape(ent, actor, step);
					return;
				}
			}
			if (actor->lead_steps && actor->cursor == actor->lead_steps)
			{
				if ((vantage && Bot_AtVantage(ent, target)) ||
					(actor->target && !vantage && actor->retry[actor->target] > level.time))
				{
					Bot_EndGoal(ent, actor, true);
					return;
				}
				if (!BotNav_MatchesStart(ent, &actor->lead_end))
				{
					actor->length = actor->cursor;
					Bot_DropLead(ent, actor);
					return;
				}
				if (actor->length == actor->lead_steps)
					return;
				actor->lead_steps = 0;
			}
		}
		else if (vantage)
			Bot_Idle(ent, target->s.angles[YAW], 0);
	}
	if (actor->cursor == actor->length)
	{
		qboolean arrived = actor->retry[actor->target] > level.time;
		if (vantage)
			arrived = Bot_AtVantage(ent, target);
		else if (actor->pursuing)
			arrived = !actor->partial;
		if (actor->partial && !arrived)
		{
			actor->cursor = actor->length = 0;
			actor->partial = actor->fine = actor->extendable = false;
			return;
		}
		Bot_EndGoal(ent, actor, arrived);
	}
}

static qboolean
Bot_FightOrChoosePerch(edict_t *ent, bot_actor_t *actor, qboolean was_fighting)
{
	gitem_t *weapon, *sniper = BotCombat_Sniper(ent);
	qboolean going_to_perch = actor->target && Bot_IsVantage(&g_edicts[actor->target]);

	/* Bots see on 100 ms steps whatever the server rate, so a faster
	 * server leaves their reactions and aim as they were. */
	if (g_step_frame)
		BotCombat_Observe(ent, &actor->combat);
	/* Preserve movement inputs until we can leave a special traversal link. */
	if (!ent->groundentity || ent->waterlevel >= 2 || (actor->cursor < actor->length &&
		actor->route[actor->cursor].kind != BOT_MOVE_WALK))
		return false;

	qboolean healing = Bot_IsPickup(&g_edicts[actor->target]) && ent->health <= ent->max_health / 3 &&
		!strncmp(g_edicts[actor->target].classname, "item_health", 11);
	if (healing && (!actor->combat.visible || actor->combat.distance > BOT_PERCH_DEFENSE_RANGE))
		return false;
	if (!going_to_perch && actor->ordered_vantage)
	{
		int perch = Bot_FindVantage(ent, actor);
		if (perch)
		{
			Bot_ClearRoute(ent, actor);
			actor->target = perch;
			going_to_perch = true;
		}
	}
	else if (going_to_perch && !sniper && !actor->ordered_vantage)
	{
		Bot_ClearRoute(ent, actor);
		going_to_perch = false;
	}

	if (level.time < actor->disengage_until)
		return false;
	weapon = BotCombat_Select(ent, &actor->combat);
	if ((!going_to_perch || actor->combat.distance < BOT_PERCH_DEFENSE_RANGE) &&
		(BotCombat_PrepareThrow(ent, &actor->combat) || weapon))
	{
		int resume = actor->target;
		if (!going_to_perch && was_fighting && actor->still_frames >= 12 &&
			actor->combat.distance > KNIFE_REACH)
		{
			actor->disengage_until = level.time + 1.5f;
			actor->pursue_after = actor->disengage_until;
			return false;
		}
		Bot_ClearRoute(ent, actor);
		actor->target = resume;
		BotCombat_Equip(ent, &actor->combat, weapon);
		BotCombat_Run(ent, &actor->combat, NULL);
		return true;
	}
	if (going_to_perch)
		BotCombat_Equip(ent, &actor->combat, sniper);
	return false;
}

static void
Bot_StartPursuit(edict_t *ent, bot_actor_t *actor)
{
	vec3_t delta;

	if (!actor->combat.enemy || level.framenum < actor->combat.react_frame || actor->pursue_after > level.time)
		return;
	VectorSubtract(actor->combat.last_seen, ent->s.origin, delta);
	if (DotProduct(delta, delta) <= 72 * 72)
		return;
	VectorCopy(actor->combat.last_seen, actor->pursuit_origin);
	actor->pursuing = true;
}

static void
Bot_StartRoute(edict_t *ent, bot_actor_t *actor, int length)
{
	actor->length = length;
	actor->stall_msec = 0;
	VectorCopy(ent->s.origin, actor->progress_origin);
	Bot_Move(ent, actor);
}

static qboolean
Bot_FinishNearbyPickup(edict_t *ent, bot_actor_t *actor, bot_frame_budget_t *budget, bot_frame_profile_t *profile)
{
	if (!actor->target || actor->pursuing || !Bot_IsPickup(&g_edicts[actor->target]) ||
		!ent->groundentity || ent->waterlevel >= 2 || level.time < actor->next_direct || !budget->local_moves)
		return false;
	if (actor->cursor < actor->length && ((!actor->partial && !actor->lead_steps) ||
		actor->route[actor->cursor].kind != BOT_MOVE_WALK))
		return false;

	/* A patrol may cross the approach to its own pickup. Keep the pending
	 * route until normal player movement proves we can actually touch it. */
	bot_route_step_t direct[BOT_APPROACH_STEPS];
	actor->next_direct = level.time + 0.4f;
	int length = BotNav_DirectPickup(ent, &g_edicts[actor->target], &budget->local_moves, direct);
	if (!length)
		return false;
	int target = actor->target;
	Bot_ClearRoute(ent, actor);
	actor->target = target;
	memcpy(actor->route, direct, length * sizeof(*direct));
	if (profile)
		profile->direct++;
	Bot_StartRoute(ent, actor, length);
	return true;
}

static int
Bot_PlanRoute(edict_t *ent, bot_actor_t *actor, bot_frame_budget_t *budget,
		bot_frame_profile_t *profile, qboolean verify, qboolean *partial)
{
	static cvar_t *nav_msec;
	if (!nav_msec)
		nav_msec = gi.cvar("bot_nav_msec", "8", 0);
	float msec = isfinite(nav_msec->value) ? nav_msec->value : 8;
	long long deadline = BotNav_TimeUS() + (long long)(1000 * Q_clamp(msec, 1, 20));
	if (!BotNav_Searching(ent))
		Bot_SetGoal(ent, actor);
	if (profile)
	{
		profile->planner_slot = ent - g_edicts - 1;
		profile->goal = actor->target;
		if (actor->lead_steps && actor->cursor < actor->lead_steps)
			profile->lookahead_slices++;
	}

	/* Important retries can explore farther from the goal before giving up. */
	int deferrals = actor->deferred[actor->target];
	float retry_time = 0;
	if (deferrals)
	{
		qboolean important = Bot_IsVantage(&g_edicts[actor->target]) ||
			(g_edicts[actor->target].item && (g_edicts[actor->target].item->flags & IT_WEAPON));
		retry_time = important ? (deferrals >= 2 ? -1 : 6) : 3;
	}
	int result = BotNav_Search(ent, budget->search, deadline, verify ? 0 : level.time - actor->search_started,
		retry_time, actor->route + actor->lead_steps, partial, &actor->route_end, profile ? &profile->nav : NULL);
	budget->search = 0;
	return result;
}

static void
Bot_PlanFailed(edict_t *ent, bot_actor_t *actor, bot_frame_profile_t *profile, int result)
{
	if (result == BOT_NAV_DEFERRED)
	{
		if (actor->target && actor->deferred[actor->target] < 4)
			actor->deferred[actor->target]++;
		if (profile)
			profile->deferred++;
		Bot_EndGoal(ent, actor, false);
	}
	else if (!actor->fine)
	{
		actor->fine = true;
		BotNav_Stop(ent);
	}
	else
		Bot_EndGoal(ent, actor, false);
}

static void
Bot_RunLead(edict_t *ent, bot_actor_t *actor, bot_frame_budget_t *budget, bot_frame_profile_t *profile)
{
	if (!actor->loop_length && actor->cursor == actor->lead_steps && !BotNav_MatchesStart(ent, &actor->lead_end))
	{
		actor->length = actor->cursor;
		Bot_DropLead(ent, actor);
		return;
	}

	if (actor->length == actor->lead_steps && budget->search && BotNav_CanSearch(ent))
	{
		qboolean partial;
		int result = Bot_PlanRoute(ent, actor, budget, profile, false, &partial);
		if (result > 0)
		{
			BotNav_Stop(ent);
			actor->length += result;
			actor->partial = partial;
			actor->extendable = partial;
			if (profile)
			{
				profile->joined_routes++;
				if (partial)
					profile->partial++;
			}
		}
		else if (result < 0)
		{
			Bot_DropLead(ent, actor);
			actor->next_approach = level.time + 0.6f;
			if (!actor->length || result == BOT_NAV_DEFERRED)
			{
				Bot_PlanFailed(ent, actor, profile, result);
				return;
			}
		}
	}
	if (actor->cursor == actor->length && actor->lead_steps && !actor->loop_length &&
		!actor->loop_tried && budget->local_moves >= BOT_WAIT_LOOP_STEPS)
	{
		actor->loop_length = BotNav_WaitLoop(ent, &actor->route[actor->cursor - 1],
			&actor->lead_end, &budget->local_moves, actor->wait_loop);
		actor->loop_cursor = 0;
		actor->loop_tried = !actor->loop_length;
		if (actor->loop_length && profile)
			profile->wait_loops++;
	}
	if (actor->loop_length)
	{
		for (int i = 0; i < BOT_MOVES_PER_FRAME; i++)
		{
			bot_route_step_t *step = &actor->wait_loop[actor->loop_cursor++];
			ClientThink(ent, &step->cmd);
			if (ent->deadflag || Bot_Diverged(ent, step))
			{
				actor->length = actor->cursor;
				Bot_DropLead(ent, actor);
				return;
			}
			if (actor->loop_cursor == actor->loop_length)
			{
				actor->loop_length = 0;
				break;
			}
		}
		return;
	}
	if (actor->cursor < actor->length)
	{
		if (actor->cursor == actor->lead_steps)
			actor->lead_steps = 0;
		Bot_Move(ent, actor);
	}
	else if (profile)
		profile->waiting++;
}

static void
Bot_StartLocalRoute(edict_t *ent, bot_actor_t *actor, int length,
		bot_frame_budget_t *budget, bot_frame_profile_t *profile, qboolean clear_walk)
{
	actor->partial = true;
	actor->cursor = 0;
	actor->loop_tried = false;
	if (clear_walk || (!actor->target && !actor->pursuing))
	{
		actor->lead_steps = 0;
		actor->extendable = false;
		Bot_StartRoute(ent, actor, length);
		return;
	}
	actor->lead_steps = actor->length = length;
	actor->stall_msec = 0;
	VectorCopy(ent->s.origin, actor->progress_origin);
	Bot_RunLead(ent, actor, budget, profile);
}

/* Remember grounded positions for short detours. A teleport or respawn
 * invalidates the trail, and every retrace is checked against current solids. */
static void
Bot_RecordTrail(edict_t *ent, bot_actor_t *actor)
{
	if (!ent->groundentity || ent->waterlevel >= 2)
		return;
	if (actor->trail_count)
	{
		int last = (actor->trail_next + ARRLEN(actor->trail) - 1) % ARRLEN(actor->trail);
		vec3_t delta;
		VectorSubtract(ent->s.origin, actor->trail[last], delta);
		float distance = VectorLength(delta);
		if (distance < 64)
			return;
		if (distance > 320)
			actor->trail_count = 0;
	}
	VectorCopy(ent->s.origin, actor->trail[actor->trail_next]);
	actor->trail_next = (actor->trail_next + 1) % ARRLEN(actor->trail);
	if (actor->trail_count < ARRLEN(actor->trail))
		actor->trail_count++;
}

static int
Bot_Patrol(edict_t *ent, bot_actor_t *actor, const vec3_t goal, bot_frame_budget_t *budget, bot_frame_profile_t *profile)
{
	const float *previous = NULL;
	for (int i = 1; i <= actor->trail_count; i++)
	{
		int index = (actor->trail_next + ARRLEN(actor->trail) - i) % ARRLEN(actor->trail);
		const float *point = actor->trail[index];
		float distance = hypotf(point[0] - ent->s.origin[0], point[1] - ent->s.origin[1]);
		if (distance >= 72 && distance <= 192 && fabsf(point[2] - ent->s.origin[2]) <= 20)
		{
			previous = point;
			break;
		}
	}
	int length = BotNav_Patrol(ent, goal, previous, &budget->local_moves, actor->route, &actor->lead_end);
	if (length && profile)
		profile->patrols++;
	return length;
}

static int
Bot_LocalMove(edict_t *ent, bot_actor_t *actor, const vec3_t goal,
		bot_frame_budget_t *budget, bot_frame_profile_t *profile, qboolean *clear_walk)
{
	int length = 0;
	if (budget->local_moves > 0 && level.time >= actor->next_approach)
	{
		actor->next_approach = level.time + 0.4f;
		length = BotNav_Approach(ent, goal, &budget->local_moves, actor->route, &actor->lead_end);
		/* A long, verified walk on the goal's floor can continue
		 * without reserving a search slot at the end of this segment. */
		if (clear_walk && length >= 16 && ent->groundentity && ent->waterlevel < 2 &&
			actor->lead_end.water < 2 && (actor->lead_end.state.pm_flags & PMF_ON_GROUND) &&
			fabsf(goal[2] - ent->s.origin[2]) <= 24)
		{
			const short *end = actor->lead_end.state.origin;
			float before = hypotf(goal[0] - ent->s.origin[0], goal[1] - ent->s.origin[1]);
			float after = hypotf(goal[0] - end[0] * 0.125f, goal[1] - end[1] * 0.125f);
			if (before - after >= 64 && fabsf(goal[2] - end[2] * 0.125f) <= 24)
			{
				vec3_t target;
				VectorCopy(goal, target);
				trace_t tr = gi.trace(ent->s.origin, NULL, NULL, target, ent, MASK_SOLID);
				*clear_walk = !tr.startsolid && tr.fraction == 1;
			}
		}
	}
	if (!length && budget->local_moves > 0)
		length = Bot_Patrol(ent, actor, goal, budget, profile);
	return length;
}

static void
Bot_LogGoal(const edict_t *ent, int target)
{
	if (target && Bot_CombatLog())
		gi.dprintf("bot_goal slot=%d target=%s id=%d health=%d\n",
			(int)(ent - g_edicts - 1), g_edicts[target].classname, target, ent->health);
}

/* Availability can change between decisions: another player may take an
 * objective, or an incidental pickup may fill this bot's inventory. */
static qboolean
Bot_PlanStopAvailable(edict_t *ent, bot_actor_t *actor, int number, const bot_loadout_t *loadout)
{
	edict_t *item = &g_edicts[number];
	if (actor->retry[number] > level.time)
		return false;
	if (Bot_IsVantage(item))
		return BotCombat_Sniper(ent) != NULL;
	return Bot_IsPickup(item) && Bot_ItemValue(ent, item, loadout) > 0;
}

static void
Bot_ReviewGoal(edict_t *ent, bot_actor_t *actor)
{
	bot_plan_t *plan = &actor->plan;
	qboolean hurt = ent->health <= ent->max_health / 3;
	if (actor->ordered_vantage || (actor->hold_target && !hurt) || level.time < actor->next_decision)
		return;
	actor->next_decision = level.time + 0.8f;
	if (actor->target)
	{
		float timeout = Bot_IsVantage(&g_edicts[actor->target]) ? 12 : 4;
		float distance = Bot_TravelDistance(ent->s.origin, g_edicts[actor->target].s.origin);
		if (actor->tracked_goal != actor->target || distance < actor->goal_best_distance - 24)
		{
			actor->tracked_goal = actor->target;
			actor->goal_best_distance = distance;
			actor->goal_progress_time = level.time;
		}
		else if (level.time - actor->goal_progress_time > timeout &&
			(actor->partial || actor->cursor == actor->length) && !actor->extendable)
		{
			int blocked = actor->target;
			Bot_EndGoal(ent, actor, false);
			actor->retry[blocked] = level.time + 16;
		}
	}

	bot_loadout_t loadout = {0};
	Bot_ReadLoadout(ent, &loadout);
	int old_destination = plan->count ? plan->stops[plan->count - 1] : 0;
	int destination = old_destination;
	if (destination && !Bot_PlanStopAvailable(ent, actor, destination, &loadout))
	{
		plan->count = 0;
		destination = 0;
	}
	if (!destination || hurt || level.time >= plan->committed_until)
	{
		int best = Bot_Destination(ent, actor, &loadout, hurt ? 0 : destination);
		if (actor->hold_target && (!best || strncmp(g_edicts[best].classname, "item_health", 11)))
			return;
		qboolean advanced = plan->count == 1 && !hurt &&
			Bot_TravelDistance(plan->planned_from, ent->s.origin) >= 180;
		if (best != destination || advanced)
		{
			destination = best;
			Bot_BuildPlan(ent, actor, &loadout, destination);
		}
	}

	int keep = 0;
	for (int i = 0; i < plan->count; i++)
	{
		int number = plan->stops[i];
		if (number != destination && (hurt || !Bot_PlanStopAvailable(ent, actor, number, &loadout) ||
			!Bot_StopKind(ent, &g_edicts[number], &loadout)))
			continue;
		plan->stops[keep++] = number;
	}
	plan->count = keep;
	int next = keep ? plan->stops[0] : 0;
	if (next && (destination != old_destination || next != actor->target) && Bot_CombatLog())
	{
		gi.dprintf("bot_plan slot=%d destination=%s next=%s objectives=%d\n", (int)(ent - g_edicts - 1),
			g_edicts[destination].classname, g_edicts[next].classname, keep);
		for (int i = 0; i < keep; i++)
		{
			edict_t *item = &g_edicts[plan->stops[i]];
			gi.dprintf("bot_objective slot=%d order=%d item=%s id=%d\n",
				(int)(ent - g_edicts - 1), i + 1, item->classname, plan->stops[i]);
		}
	}
	if (next != actor->target)
	{
		Bot_ClearRoute(ent, actor);
		actor->target = next;
		actor->hold_target = 0;
		Bot_LogGoal(ent, next);
	}
}

/* Remember the way back to air while the head is under water. */
static void
Bot_TrackDive(edict_t *ent, bot_actor_t *actor)
{
	if (ent->waterlevel < 3)
	{
		if (actor->surfacing && Bot_CombatLog())
			gi.dprintf("bot_air breathe slot=%d air=%.1f\n", (int)(ent - g_edicts - 1),
				ent->air_finished - level.time);
		VectorCopy(ent->s.origin, actor->air_origin);
		actor->dive_count = 0;
		actor->surfacing = false;
		return;
	}
	if (actor->dive_count)
	{
		vec3_t delta;
		VectorSubtract(ent->s.origin, actor->dive[actor->dive_count - 1], delta);
		if (VectorLength(delta) < BOT_DIVE_SPACING)
			return;
	}
	if (actor->dive_count == BOT_DIVE_POINTS)
	{
		/* Planned routes surface well within this distance. */
		memmove(actor->dive, actor->dive + 1, (BOT_DIVE_POINTS - 1) * sizeof(*actor->dive));
		actor->dive_count--;
	}
	VectorCopy(ent->s.origin, actor->dive[actor->dive_count]);
	actor->dive_count++;
}

/* Seconds needed to swim back along the breadcrumbs to the last breath. */
static float
Bot_DiveSeconds(const edict_t *ent, const bot_actor_t *actor)
{
	const float *from = ent->s.origin;
	float distance = 0;
	vec3_t delta;
	for (int i = actor->dive_count - 1; i >= 0; i--)
	{
		VectorSubtract(actor->dive[i], from, delta);
		distance += VectorLength(delta);
		from = actor->dive[i];
	}
	VectorSubtract(actor->air_origin, from, delta);
	distance += VectorLength(delta);
	return distance / BOT_SWIM_SPEED;
}

/* Whether the route being followed brings the head out of the water in time. */
static qboolean
Bot_RouteBreathes(const edict_t *ent, const bot_actor_t *actor, float seconds)
{
	int last = actor->cursor + (int)(seconds * 1000 / BOT_MOVE_MSEC);
	if (last > actor->length)
		last = actor->length;
	for (int i = actor->cursor; i < last; i++)
	{
		vec3_t head;
		for (int axis = 0; axis < 3; axis++)
			head[axis] = actor->route[i].end[axis] * 0.125f;
		head[2] += ent->viewheight;
		if (!(gi.pointcontents(head) & MASK_WATER))
			return true;
	}
	return false;
}

static qboolean
Bot_NeedsAir(edict_t *ent, const bot_actor_t *actor)
{
	if (ent->waterlevel < 3)
		return false;
	if (actor->surfacing)
		return true;
	float air = ent->air_finished - level.time;
	return air <= Bot_DiveSeconds(ent, actor) + BOT_AIR_MARGIN &&
		!Bot_RouteBreathes(ent, actor, air - 1);
}

/* Swim back toward the last breath: straight to the earliest point in clear
 * view, otherwise to the breadcrumb we passed last. Waiting for the planner
 * with the head under water would drown the bot. */
static void
Bot_Surface(edict_t *ent, bot_actor_t *actor)
{
	if (!actor->surfacing)
	{
		if (Bot_CombatLog())
			gi.dprintf("bot_air surface slot=%d air=%.1f back=%.1f crumbs=%d at %.0f %.0f %.0f breath %.0f %.0f %.0f\n",
				(int)(ent - g_edicts - 1), ent->air_finished - level.time, Bot_DiveSeconds(ent, actor),
				actor->dive_count, ent->s.origin[0], ent->s.origin[1], ent->s.origin[2],
				actor->air_origin[0], actor->air_origin[1], actor->air_origin[2]);
		actor->recovering = false;
		actor->hold_target = 0;
		if (actor->target || actor->pursuing || actor->length)
			Bot_EndGoal(ent, actor, false);
		else
			BotNav_Stop(ent);
		actor->surfacing = true;
	}

	for (int i = 0; i < BOT_MOVES_PER_FRAME && !ent->deadflag && ent->waterlevel >= 3; i++)
	{
		const float *goal = actor->dive_count ? actor->dive[actor->dive_count - 1] : actor->air_origin;
		for (int j = -1; j < actor->dive_count - 1; j++)
		{
			const float *point = j < 0 ? actor->air_origin : actor->dive[j];
			vec3_t end;
			VectorCopy(point, end);
			trace_t tr = gi.trace(ent->s.origin, ent->mins, ent->maxs, end, ent, MASK_PLAYERSOLID);
			if (!tr.startsolid && tr.fraction == 1)
			{
				actor->dive_count = j + 1;
				goal = point;
				break;
			}
		}

		vec3_t delta, angles;
		usercmd_t cmd = {0};
		short *base = ent->client->ps.pmove.delta_angles;
		VectorSubtract(goal, ent->s.origin, delta);
		if (VectorLength(delta) < 24)
		{
			/* At the breadcrumb, or where we last breathed: go straight up. */
			if (actor->dive_count)
				actor->dive_count--;
			else
				cmd.upmove = 300;
		}
		vectoangles(delta, angles);
		cmd.msec = BOT_MOVE_MSEC;
		cmd.angles[YAW] = (short)(ANGLE2SHORT(angles[YAW]) - base[YAW]);
		cmd.angles[PITCH] = (short)(ANGLE2SHORT(angles[PITCH]) - base[PITCH]);
		cmd.angles[ROLL] = (short)-base[ROLL];
		if (!cmd.upmove)
			cmd.forwardmove = 300;
		ClientThink(ent, &cmd);
	}
}

static void
Bot_Think(edict_t *ent, bot_frame_budget_t *budget, bot_frame_profile_t *profile)
{
	bot_actor_t *actor = Bot_Actor(ent);
	qboolean verify = verification.bot == ent && !verification.finished;
	int result, i;

	VectorCopy(ent->s.origin, actor->frame_origin);
	actor->combat.fire_frame = 0;
	qboolean was_fighting = actor->fighting;
	actor->fighting = false;

	if (ent->deadflag)
	{
		if (actor->recovering)
		{
			actor->recovering = false;
			escapes_failed++;
			Bot_ClearRoute(ent, actor);
		}
		actor->plan.count = 0;
		actor->next_decision = 0;
		actor->hold_target = actor->trail_count = 0;
		actor->dive_count = 0;
		actor->surfacing = false;
		memset(&actor->combat, 0, sizeof(actor->combat));
		if (actor->target || actor->pursuing || actor->length)
		{
			if (verify)
			{
				verification.deaths++;
				verification.airborne_jump = verification.submerged = false;
			}
			Bot_EndGoal(ent, actor, false);
		}
		Bot_Idle(ent, ent->s.angles[YAW], level.time > ent->client->respawn_time ? BUTTON_ATTACK : 0);
		return;
	}
	if (!verify)
		Bot_RecordTrail(ent, actor);
	Bot_TrackDive(ent, actor);
	if (Bot_NeedsAir(ent, actor))
	{
		Bot_Surface(ent, actor);
		return;
	}
	if (actor->recovering)
	{
		Bot_RunEscape(ent, actor);
		return;
	}

	if (!verify && actor->hold_target && ent->health <= ent->max_health / 3)
		Bot_ReviewGoal(ent, actor);
	if (actor->hold_target)
	{
		Bot_HoldVantage(ent, actor);
		return;
	}
	if (verification.bot == ent && verification.finished)
		return;
	if (actor->cursor == actor->length && ((ent->client->ps.pmove.pm_flags & PMF_ON_LADDER) ||
		(!actor->length && !ent->groundentity && ent->waterlevel < 2)))
	{
		Bot_Fall(ent);
		return;
	}
	if (!verify && ent->groundentity && (actor->cursor == actor->length ||
		actor->route[actor->cursor].kind == BOT_MOVE_WALK))
		Bot_ReviewGoal(ent, actor);
	if (!verify && Bot_FightOrChoosePerch(ent, actor, was_fighting))
	{
		actor->fighting = true;
		return;
	}

	if (actor->target && !Bot_IsVantage(&g_edicts[actor->target])
		&& !Bot_IsPickup(&g_edicts[actor->target]))
	{
		Bot_EndGoal(ent, actor, actor->retry[actor->target] > level.time);
	}
	if (!verify && Bot_FinishNearbyPickup(ent, actor, budget, profile))
		return;
	if (!verify && actor->still_frames >= 12 && actor->cursor == actor->length &&
		!actor->loop_length && ent->groundentity && ent->waterlevel < 2 &&
		level.time >= actor->next_jump_clear && budget->local_moves >= BOT_JUMP_PROBE_STEPS)
	{
		/* Probe separately so a failed exit never invalidates a pending route. */
		bot_route_step_t jump[BOT_JUMP_PROBE_STEPS];
		bot_nav_start_t landing;
		const float *goal = actor->pursuing ? actor->pursuit_origin : g_edicts[actor->target].s.origin;
		float yaw = actor->target || actor->pursuing ?
			atan2f(goal[1] - ent->s.origin[1], goal[0] - ent->s.origin[0]) * 180 / M_PI :
			ent->client->v_angle[YAW];
		result = BotNav_JumpClear(ent, yaw, &budget->local_moves, jump, &landing);
		actor->next_jump_clear = level.time + (result ? 4.0f : 0.7f);
		if (result)
		{
			Bot_DropLead(ent, actor);
			memcpy(actor->route, jump, result * sizeof(*jump));
			actor->lead_end = landing;
			if (profile)
				profile->jump_exits++;
			Bot_StartLocalRoute(ent, actor, result, budget, profile, false);
			return;
		}
	}
	if (!verify && actor->extendable && !actor->lead_steps &&
		actor->length - actor->cursor <= BOT_APPROACH_STEPS)
	{
		/* Keep walking the known tail while finding the next leg. */
		int remaining = actor->length - actor->cursor;
		memmove(actor->route, actor->route + actor->cursor, remaining * sizeof(*actor->route));
		actor->cursor = 0;
		actor->lead_steps = actor->length = remaining;
		actor->loop_tried = false;
		actor->lead_end = actor->route_end;
		actor->extendable = false;
	}
	if (actor->lead_steps)
	{
		if (actor->loop_length || actor->cursor < actor->length || BotNav_Searching(ent))
		{
			Bot_RunLead(ent, actor, budget, profile);
			return;
		}
		/* No search started on this leg. Take another safe step while queued. */
		Bot_DropLead(ent, actor);
	}
	if (actor->length)
	{
		Bot_Move(ent, actor);
		return;
	}
	if (!actor->target && !actor->pursuing && !verify)
	{
		if (actor->ordered_vantage)
			actor->target = Bot_FindVantage(ent, actor);
		else
			Bot_ReviewGoal(ent, actor);
		if (!actor->target && !actor->ordered_vantage)
			Bot_StartPursuit(ent, actor);
	}
	if (verify && !actor->target)
		actor->target = Bot_VerificationGoal(ent, actor);
	if (!verify && !actor->target && !actor->pursuing)
	{
		/* Sweep the nearby floor until a pickup or opponent gives us a goal. */
		float yaw = ent->client->v_angle[YAW] * (M_PI / 180);
		vec3_t goal;
		VectorSet(goal, ent->s.origin[0] + 160 * cosf(yaw),
			ent->s.origin[1] + 160 * sinf(yaw), ent->s.origin[2]);
		result = Bot_LocalMove(ent, actor, goal, budget, profile, NULL);
		if (result > 0)
		{
			if (profile)
				profile->approach++;
			Bot_StartLocalRoute(ent, actor, result, budget, profile, false);
		}
		else
		{
			for (i = 0; i < BOT_MOVES_PER_FRAME; i++)
				Bot_Idle(ent, ent->s.angles[YAW], 0);
		}
		return;
	}
	if (!verify && !BotNav_Searching(ent))
	{
		const float *goal = actor->pursuing ? actor->pursuit_origin : g_edicts[actor->target].s.origin;
		qboolean clear_walk = false;
		result = Bot_LocalMove(ent, actor, goal, budget, profile, &clear_walk);
		if (result > 0)
		{
			if (profile)
				profile->approach++;
			Bot_StartLocalRoute(ent, actor, result, budget, profile, clear_walk);
			return;
		}
	}
	if (!budget->search || !BotNav_CanSearch(ent))
	{
		if (profile && (actor->target || actor->pursuing))
			profile->waiting++;
		return;
	}
	if (!actor->target && !actor->pursuing)
	{
		for (i = game.maxclients + 1; i < globals.num_edicts; i++)
		{
			if ((verification.pickup[i] == 1 || Bot_IsVantage(&g_edicts[i])) &&
				verification.attempts[i] < 3 && actor->retry[i] > level.time)
				return;
		}
		Bot_FinishVerification(false);
		return;
	}

	result = Bot_PlanRoute(ent, actor, budget, profile, verify, &actor->partial);
	if (result > 0)
	{
		BotNav_Stop(ent);
		actor->extendable = !verify && actor->partial;
		if (profile && actor->partial)
			profile->partial++;
		Bot_StartRoute(ent, actor, result);
	}
	else if (result < 0)
		Bot_PlanFailed(ent, actor, profile, result);
}

void
Bot_RunFrame(void)
{
	int i;
	bot_frame_budget_t budget = {.search = -1, .local_moves = BOT_LOCAL_MOVE_BUDGET};
	static cvar_t *profile_cvar;
	bot_frame_profile_t stats = {.planner_slot = -1};
	long long started;

	if (!deathmatch->value || level.intermissiontime)
		return;
	if (!profile_cvar)
		profile_cvar = gi.cvar("bot_profile", "0", 0);
	started = profile_cvar->value ? BotNav_TimeUS() : 0;
	/* Share one frame budget even when two bots have searches in progress. */
	for (i = 0; i < game.maxclients; i++)
	{
		edict_t *ent = &g_edicts[1 + (next_slot + i) % game.maxclients];
		if (!ent->inuse || !(ent->svflags & SVF_BOT))
			continue;
		stats.active++;
		if (budget.search < 0)
		{
			/* the budget is per 100 ms, shared by that step's frames */
			float setting = gi.cvar("bot_nav_budget", "96", 0)->value / G_FramesPerStep();
			budget.search = (int)Q_min(2048, Q_max(1, setting));
		}
		Bot_Think(ent, &budget, started ? &stats : NULL);
		stats.alive += !ent->deadflag;
		if (!ent->deadflag && actors[ent - g_edicts - 1]->combat.fire_frame != level.framenum)
		{
			/* A search can wait without sending movement commands. Release the last trigger. */
			ent->client->latched_buttons &= ~BUTTON_ATTACK;
			if (ent->client->buttons & (BUTTON_ATTACK | BUTTON_ADS))
			{
				ent->client->buttons &= ~(BUTTON_ATTACK | BUTTON_ADS);
				ClientUpdateWeaponFov(ent->client);
			}
		}
		bot_actor_t *actor = actors[ent - g_edicts - 1];
		if (!g_step_frame)
			continue; /* still_frames counts 100 ms steps */
		if (!ent->deadflag && Bot_MovementSpeed(ent) < 5 &&
			fabsf(ent->s.origin[2] - actor->frame_origin[2]) < 0.5f)
		{
			actor->still_frames = actor->hold_target ? 0 : actor->still_frames + 1;
			if (started)
			{
				stats.stationary++;
				stats.stationary_combat += actor->fighting;
				stats.stationary_hold += actor->hold_target != 0;
				stats.prolonged += actor->still_frames >= 10;
			}
		}
		else
			actor->still_frames = 0;
	}
	next_slot = (next_slot + 1) % game.maxclients;
	if (started)
		gi.dprintf("bot_profile bots frame=%d active=%d alive=%d work_us=%lld search_us=%lld rebuild_us=%lld "
			"expanded=%d pmoves=%d traces=%d trace_hits=%d waiting=%d planner=%d goal=%d direct=%d partial=%d deferred=%d "
			"approach=%d patrols=%d wait_loops=%d jump_exits=%d lookahead=%d joined=%d stationary=%d station_combat=%d station_hold=%d prolonged=%d "
			"escapes=%d escaped=%d escape_failed=%d\n",
			level.framenum, stats.active, stats.alive, BotNav_TimeUS() - started, stats.nav.search_us,
			stats.nav.rebuild_us, stats.nav.expanded, stats.nav.pmoves, stats.nav.traces, stats.nav.trace_hits,
			stats.waiting, stats.planner_slot, stats.goal, stats.direct, stats.partial, stats.deferred,
			stats.approach, stats.patrols, stats.wait_loops, stats.jump_exits, stats.lookahead_slices, stats.joined_routes, stats.stationary,
			stats.stationary_combat, stats.stationary_hold, stats.prolonged, escapes_started, escapes_completed, escapes_failed);
}

void
Bot_ServerCommand(const char *command)
{
	edict_t *ent = NULL;
	bot_actor_t *actor;
	qboolean verify = !Q_stricmp(command, "bot_verify");
	int i, bots = 0, slot = -1;

	if (!deathmatch->value || level.intermissiontime)
	{
		gi.dprintf("Bot commands require an active deathmatch round.\n");
		return;
	}
	if (gi.argc() > 2)
	{
		const char *arg = gi.argv(2);
		char *end;
		long value = strtol(arg, &end, 10);
		if (verify || gi.argc() != 3 || end == arg || *end || value < 0 || value >= game.maxclients)
		{
			gi.dprintf("Usage: sv bot_verify or sv bot_vantage [slot]\n");
			return;
		}
		slot = (int)value;
	}
	for (i = 1; i <= game.maxclients; i++)
	{
		if (g_edicts[i].inuse && (g_edicts[i].svflags & SVF_BOT))
		{
			bots++;
			if (!ent && (slot < 0 || i - 1 == slot))
				ent = &g_edicts[i];
		}
	}
	if (!ent || (verify && bots != 1))
	{
		gi.dprintf("Add %sbot before using %s.\n", verify ? "exactly one " : "a ", command);
		return;
	}
	if (!verify && verification.bot == ent)
	{
		if (!verification.finished)
		{
			gi.dprintf("That bot is running coverage verification.\n");
			return;
		}
		memset(&verification, 0, sizeof(verification));
	}
	actor = Bot_Actor(ent);
	Bot_EndGoal(ent, actor, false);
	actor->recovering = false;
	memset(actor->retry, 0, sizeof(actor->retry));
	actor->hold_target = 0;
	actor->plan.count = 0;
	actor->ordered_vantage = !verify;
	if (!verify)
	{
		actor->target = Bot_FindVantage(ent, actor);
		if (!actor->target)
		{
			actor->ordered_vantage = false;
			gi.dprintf("This map has no bot vantage points.\n");
		}
		return;
	}

	memset(&verification, 0, sizeof(verification));
	verification.bot = ent;
	verification.started = level.framenum;
	for (i = game.maxclients + 1; i < globals.num_edicts; i++)
	{
		if (Bot_IsPickup(&g_edicts[i]))
		{
			verification.pickup[i] = 1;
			verification.total++;
		}
	}
	gi.dprintf("bot_verify start %s total=%d spawn=%.1f %.1f %.1f\n",
		level.mapname, verification.total, ent->s.origin[0], ent->s.origin[1], ent->s.origin[2]);
}
