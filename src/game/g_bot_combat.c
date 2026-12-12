/* Deathmatch opponents use the same weapon selection and usercmds as players. */
#include "header/local.h"
#include "header/bot_nav.h"
#include "header/bot_combat.h"

typedef struct
{
	const char *name;
	int reaction_min, reaction_max;
	float yaw_rate, pitch_rate;
	float tracking, hip_error, scoped_error;
} bot_difficulty_t;

/* Reaction in server frames, turning in degrees per second, error in degrees. */
static const bot_difficulty_t difficulties[] = {
	{"easy",   7, 10, 150, 120, 0.30f, 15.0f, 5.8f},
	{"normal", 4,  6, 250, 210, 0.51f,  8.0f, 3.2f},
	{"hard",   3,  4, 350, 290, 0.68f,  4.8f, 1.9f},
	{"brutal", 2,  2, 470, 390, 0.84f,  2.85f, 1.3f},
};

static const bot_personality_t personalities[] = {
	/* name, skill, slot favourite, favourites, bonus, range, view, memory, chases, hurt,
	   health, armor, weapons, ammo, throws, strafe, perches, dwell */
	{"regular", 0, true, {0}, 1.1f, 1.0f, 0.35f, 4, true, 1 / 3.0f,
		1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true, 22},
	/* Closes in with shotguns and the flamethrower, chases, fights on while hurt. */
	{"rusher", 0, false, {WEAP_SUPERSHOTGUN, WEAP_HYPERBLASTER, WEAP_SHOTGUN}, 1.6f, 0.5f, 0.35f, 6, true, 0.2f,
		0.7f, 0.6f, 1.0f, 1.0f, 1.0f, 0.6f, false, 0},
	/* Wants the rifle and the perch, keeps its distance, never chases. */
	{"sniper", 0, false, {WEAP_RAILGUN, WEAP_MACHINEGUN}, 2.0f, 1.6f, 0.2f, 2, false, 0.4f,
		1.0f, 1.0f, 1.0f, 1.2f, 0.5f, 0.8f, true, 40},
	/* Rockets, grenade launcher and mortar; throws grenades and mines often. */
	{"grenadier", 0, false, {WEAP_ROCKETLAUNCHER, WEAP_GRENADELAUNCHER, WEAP_BFG}, 1.6f, 1.2f, 0.35f, 4, true, 1 / 3.0f,
		1.0f, 1.0f, 1.0f, 1.5f, 2.5f, 1.0f, false, 0},
	/* Collects health and armor, breaks off early to heal, does not chase. */
	{"cautious", 0, false, {WEAP_MACHINEGUN, WEAP_CHAINGUN}, 1.1f, 1.3f, 0.25f, 3, false, 0.6f,
		2.0f, 2.0f, 0.8f, 1.0f, 1.0f, 1.3f, true, 22},
	/* A notch harder: sees almost all around, remembers and chases for long. */
	{"hunter", 1, false, {WEAP_CHAINGUN, WEAP_MACHINEGUN, WEAP_SMG}, 1.4f, 0.9f, -0.2f, 8, true, 0.25f,
		0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.2f, false, 0},
	/* A notch easier: narrow view, short memory, no grenades, barely dodges. */
	{"recruit", -1, false, {0}, 0, 1.0f, 0.6f, 2, true, 1 / 3.0f,
		1.2f, 1.0f, 0.7f, 1.0f, 0, 0.3f, false, 0},
};

const bot_personality_t *
BotCombat_Personality(const edict_t *ent)
{
	const char *name = ent->client ? Info_ValueForKey(ent->client->pers.userinfo, "personality") : "";
	for (int i = 1; i < ARRLEN(personalities); i++)
	{
		if (!Q_stricmp(name, personalities[i].name))
			return &personalities[i];
	}
	return &personalities[0];
}

void
BotCombat_CheckPersonality(const edict_t *ent)
{
	const char *name = Info_ValueForKey(ent->client->pers.userinfo, "personality");
	if (*name && BotCombat_Personality(ent) == &personalities[0] && Q_stricmp(name, "regular"))
		gi.dprintf("Unknown bot personality \"%s\" for %s, using regular. Use regular, rusher, sniper, "
			"grenadier, cautious, hunter or recruit.\n", name, ent->client->pers.netname);
}

static int
BotCombat_Difficulty(void)
{
	static cvar_t *setting;
	static int current = 1;
	int i;

	if (!setting)
		setting = gi.cvar("bot_difficulty", "normal", CVAR_SERVERINFO);
	if (!setting->modified)
		return current;
	setting->modified = false;
	for (i = 0; i < (int)(sizeof(difficulties) / sizeof(difficulties[0])); i++)
	{
		if (!Q_stricmp(setting->string, difficulties[i].name))
		{
			current = i;
			return current;
		}
	}
	gi.dprintf("Use easy, normal, hard, or brutal for bot_difficulty. Using normal.\n");
	current = 1;
	gi.cvar_set("bot_difficulty", "normal");
	return current;
}

static unsigned int
BotCombat_Random(edict_t *ent, bot_combat_t *combat)
{
	/* Separate from the game's weapon spread, spawn, and item RNG. */
	unsigned int value = combat->random_state;
	if (!value)
		value = 0x9e3779b9u ^ ((unsigned)(ent - g_edicts) << 16) ^ (unsigned)level.framenum;
	value ^= value << 13;
	value ^= value >> 17;
	value ^= value << 5;
	combat->random_state = value;
	return value;
}

static void
BotCombat_Track(edict_t *ent, bot_combat_t *combat, int difficulty, qboolean new_contact)
{
	const bot_difficulty_t *settings = &difficulties[difficulty];
	int i;

	if (new_contact)
	{
		unsigned int choices = settings->reaction_max - settings->reaction_min + 1;
		combat->contact_frame = level.framenum;
		combat->react_frame = level.framenum + settings->reaction_min + BotCombat_Random(ent, combat) % choices;
		combat->attacked = false;
		combat->aim_sample_frame = level.framenum;
		VectorCopy(combat->aim, combat->tracked_aim);
	}
	else
	{
		vec3_t correction;
		VectorSubtract(combat->aim, combat->tracked_aim, correction);
		VectorMA(combat->tracked_aim, settings->tracking, correction, combat->tracked_aim);
	}
	if (level.framenum >= combat->aim_sample_frame)
	{
		for (i = 0; i < 2; i++)
			combat->aim_sample[i] = (BotCombat_Random(ent, combat) & 0xffff) / 32768.0f - 1.0f;
		combat->aim_sample_frame = level.framenum + 3;
	}
	for (i = 0; i < 2; i++)
		combat->aim_bias[i] += (combat->aim_sample[i] - combat->aim_bias[i]) * 0.7f;
	combat->difficulty = difficulty;
}

typedef struct
{
	float min_range, preferred, max_range;
	float value, projectile_speed;
} bot_weapon_t;

static const bot_weapon_t weapons[] = {
	[WEAP_KNIFE]        = {   0,  42,   76, 0.95f,    0 },
	[WEAP_BLASTER]      = {   0, 250,  950, 1.15f,    0 },
	[WEAP_SHOTGUN]      = {   0, 150,  480, 2.05f,    0 },
	[WEAP_SUPERSHOTGUN] = {   0, 100,  440, 2.55f,    0 },
	[WEAP_MACHINEGUN]   = {   0, 470, 1550, 2.35f,    0 },
	[WEAP_CHAINGUN]     = {   0, 370, 1200, 2.45f,    0 },
	[WEAP_GRENADELAUNCHER] = {220, 390, 700, 2.0f, 600},
	[WEAP_BFG]          = {540, 800, 1200, 2.4f, 650},
	[WEAP_ROCKETLAUNCHER] = {210, 500, 1050, 1.95f,  650 },
	[WEAP_HYPERBLASTER] = {   0, 330, 1050, 1.85f, 1000 },
	[WEAP_RAILGUN]      = {   0, 850, 2450, 2.75f,    0 },
	[WEAP_SMG]          = {   0, 235,  690, 1.85f,    0 },
	[WEAP_THUNDERHEAD]  = {   0, 110,  450, 2.50f,    0 },
};

static const bot_weapon_t *
BotCombat_Profile(const gitem_t *item)
{
	if (!item || item->weapmodel <= 0 || item->weapmodel >= sizeof(weapons) / sizeof(weapons[0]))
		return NULL;
	return weapons[item->weapmodel].value > 0 ? &weapons[item->weapmodel] : NULL;
}

float
BotCombat_WeaponPreference(const edict_t *ent, const gitem_t *weapon)
{
	static const int favorites[] = {WEAP_RAILGUN, WEAP_ROCKETLAUNCHER, WEAP_MACHINEGUN, WEAP_HYPERBLASTER};
	const bot_weapon_t *profile = BotCombat_Profile(weapon);
	const bot_personality_t *style = BotCombat_Personality(ent);
	if (!profile)
		return 0;
	if (style->slot_favorite)
		return profile->value + (weapon->weapmodel == favorites[(ent - g_edicts) % ARRLEN(favorites)] ?
			style->favorite_bonus : 0);
	for (int i = 0; i < ARRLEN(style->favorites) && style->favorites[i]; i++)
	{
		if (weapon->weapmodel == style->favorites[i])
			return profile->value + style->favorite_bonus;
	}
	return profile->value;
}

/* The match's bot_difficulty, moved by the bot's personality. */
static int
BotCombat_Skill(const edict_t *ent)
{
	int skill = BotCombat_Difficulty() + BotCombat_Personality(ent)->skill;
	return Q_clamp(skill, 0, (int)ARRLEN(difficulties) - 1);
}

static qboolean
BotCombat_Loaded(const edict_t *ent, const gitem_t *weapon)
{
	gitem_t *ammo;

	if (!weapon || !weapon->weaponthink || !ent->client->pers.inventory[ITEM_INDEX(weapon)])
		return false;
	if (!weapon->ammo)
		return true;
	ammo = FindItem(weapon->ammo);
	return ammo && ent->client->pers.inventory[ITEM_INDEX(ammo)] >= weapon->quantity;
}

gitem_t *
BotCombat_Sniper(const edict_t *ent)
{
	gitem_t *sniper = FindItemByClassname("weapon_railgun");
	return BotCombat_Loaded(ent, sniper) ? sniper : NULL;
}

static void
BotCombat_Eye(const edict_t *ent, vec3_t eye)
{
	VectorCopy(ent->s.origin, eye);
	eye[2] += ent->viewheight;
}

static qboolean
BotCombat_Hostile(edict_t *ent, edict_t *other)
{
	return other != ent && other->inuse && other->health > 0 && !other->deadflag &&
		other->client && other->takedamage && other->solid != SOLID_NOT && !other->client->resp.spectator &&
		!(other->flags & FL_NOTARGET) && !OnSameTeam(ent, other);
}

static qboolean
BotCombat_Sight(edict_t *ent, edict_t *other, vec3_t eye, vec3_t aim)
{
	trace_t trace;

	VectorCopy(other->s.origin, aim);
	aim[2] += Q_min(10, other->viewheight);
	trace = gi.trace(eye, NULL, NULL, aim, ent, MASK_SHOT);
	if (trace.ent == other)
		return true;

	BotCombat_Eye(other, aim);
	trace = gi.trace(eye, NULL, NULL, aim, ent, MASK_SHOT);
	return trace.ent == other;
}

static qboolean
BotCombat_KnifeReach(edict_t *ent, const edict_t *target, vec3_t eye, const vec3_t direction)
{
	vec3_t end;
	VectorMA(eye, KNIFE_REACH, direction, end);
	trace_t trace = gi.trace(eye, NULL, NULL, end, ent, MASK_SHOT);
	return !trace.startsolid && trace.fraction < 1.0f && trace.ent == target;
}

static edict_t *
BotCombat_ConfirmTarget(edict_t *ent, const bot_combat_t *combat, vec3_t eye, float *distance)
{
	vec3_t point, delta;
	edict_t *enemy = &g_edicts[combat->enemy];

	if (!combat->visible || level.framenum < combat->react_frame ||
		!BotCombat_Hostile(ent, enemy) || !BotCombat_Sight(ent, enemy, eye, point))
		return NULL;
	VectorSubtract(enemy->s.origin, eye, delta);
	*distance = VectorLength(delta);
	return enemy;
}

qboolean
BotCombat_CanFire(edict_t *ent, const bot_combat_t *combat)
{
	const gitem_t *weapon = ent->client->pers.weapon;
	const bot_weapon_t *profile = BotCombat_Profile(weapon);
	vec3_t eye, forward;
	float distance;
	edict_t *enemy;

	if (combat->fire_frame != level.framenum || !profile)
		return false;
	BotCombat_Eye(ent, eye);
	enemy = BotCombat_ConfirmTarget(ent, combat, eye, &distance);
	if (!enemy || distance < profile->min_range || distance > profile->max_range)
		return false;
	if (weapon->weapmodel != WEAP_KNIFE)
		return true;
	AngleVectors(ent->client->v_angle, forward, NULL, NULL);
	return BotCombat_KnifeReach(ent, enemy, eye, forward);
}

void
BotCombat_Observe(edict_t *ent, bot_combat_t *combat)
{
	edict_t *best = NULL;
	vec3_t eye, forward, center;
	float best_score = 0, best_distance = 0;
	int i, difficulty = BotCombat_Skill(ent);
	const bot_personality_t *style = BotCombat_Personality(ent);
	qboolean was_visible = combat->visible;

	combat->visible = false;
	if (combat->enemy &&
		(level.time > combat->seen_until || !BotCombat_Hostile(ent, &g_edicts[combat->enemy])))
		combat->enemy = 0;

	BotCombat_Eye(ent, eye);
	AngleVectors(ent->client->v_angle, forward, NULL, NULL);
	for (i = 1; i <= game.maxclients; i++)
	{
		edict_t *other = &g_edicts[i];
		vec3_t delta;
		float distance, score;

		if (!BotCombat_Hostile(ent, other))
			continue;
		VectorSubtract(other->s.origin, eye, delta);
		distance = VectorNormalize(delta);
		if (distance > 2500 || (i != combat->enemy && distance > 160 &&
			DotProduct(forward, delta) < style->view))
			continue;
		score = distance * (i == combat->enemy ? 0.7f : 1);
		if ((best && score >= best_score) || !gi.inPVS(eye, other->s.origin) ||
			!BotCombat_Sight(ent, other, eye, center))
			continue;
		best = other;
		best_score = score;
		best_distance = distance;
		VectorCopy(center, combat->aim);
	}
	if (!best)
	{
		combat->difficulty = difficulty;
		return;
	}
	BotCombat_Track(ent, combat, difficulty, !was_visible || best != &g_edicts[combat->enemy] ||
		difficulty != combat->difficulty);
	combat->enemy = best - g_edicts;
	combat->seen_until = level.time + style->memory;
	combat->visible = true;
	combat->distance = best_distance;
	VectorCopy(best->s.origin, combat->last_seen);
}

gitem_t *
BotCombat_Select(edict_t *ent, const bot_combat_t *combat)
{
	gitem_t *best = NULL, *melee = NULL;
	float best_score = 0;
	int i;

	if (!combat->visible || level.framenum < combat->react_frame)
		return NULL;
	for (i = 1; i < game.num_items; i++)
	{
		gitem_t *item = GetItemByIndex(i);
		const bot_weapon_t *profile = BotCombat_Profile(item);
		float score;

		if (!profile || combat->distance < profile->min_range ||
			combat->distance > profile->max_range || !BotCombat_Loaded(ent, item))
			continue;
		if (item->weapmodel == WEAP_HYPERBLASTER && ent->waterlevel >= 2)
			continue;
		if (item->weapmodel == WEAP_KNIFE)
		{
			vec3_t eye, direction;
			BotCombat_Eye(ent, eye);
			VectorSubtract(combat->aim, eye, direction);
			VectorNormalize(direction);
			/* Leave room for the draw animation if the opponent is retreating. */
			if (ent->client->pers.weapon != item && combat->distance > KNIFE_REACH)
				continue;
			if (BotCombat_KnifeReach(ent, &g_edicts[combat->enemy], eye, direction))
				melee = item;
			continue;
		}
		score = BotCombat_WeaponPreference(ent, item) / (1 + fabsf(combat->distance - profile->preferred) / 420);
		if (item == ent->client->pers.weapon || item == ent->client->newweapon)
			score *= 1.15f;
		if (score > best_score)
		{
			best_score = score;
			best = item;
		}
	}
	return best ? best : melee;
}

void
BotCombat_Equip(edict_t *ent, bot_combat_t *combat, gitem_t *weapon)
{
	if (weapon && weapon->use && weapon != ent->client->pers.weapon &&
		!ent->client->newweapon && level.time >= combat->switch_after)
	{
		weapon->use(ent, weapon);
		combat->switch_after = level.time + 0.7f;
	}
}

static float
BotCombat_Turn(float current, float desired, float speed)
{
	float delta = remainderf(desired - current, 360);
	return current + Q_max(-speed, Q_min(speed, delta));
}

static void
BotCombat_Direction(const vec3_t eye, const vec3_t aim, vec3_t angles)
{
	vec3_t direction;
	VectorSubtract(aim, eye, direction);
	angles[YAW] = atan2f(direction[1], direction[0]) * 180 / M_PI;
	angles[PITCH] = -atan2f(direction[2], hypotf(direction[0], direction[1])) * 180 / M_PI;
	angles[ROLL] = 0;
}

static qboolean
BotCombat_ClearBlast(edict_t *ent, const vec3_t landing, int radius)
{
	for (int slot = 1; slot <= game.maxclients; slot++)
	{
		edict_t *other = &g_edicts[slot];
		vec3_t delta;
		if (!other->inuse || !other->client || other->deadflag ||
			(other != ent && !OnSameTeam(ent, other)))
			continue;
		VectorSubtract(landing, other->s.origin, delta);
		if (VectorLength(delta) <= radius + 48)
			return false;
	}
	return true;
}

/* Test the quick-throw input against the same map collision and tick gravity
 * as a tossed game entity. Mines need a mounting surface near the opponent. */
static qboolean
BotCombat_ThrowPath(edict_t *ent, edict_t *enemy, const pp_throwable_params_t *params,
		qboolean mine, vec3_t angles, vec3_t landing)
{
	vec3_t forward, right, up, pos, velocity, offset;
	AngleVectors(angles, forward, right, up);
	VectorSet(offset, 8, 8, ent->viewheight - 8);
	G_ProjectSource(ent->s.origin, offset, forward, right, pos);
	VectorScale(forward, params->speed, velocity);
	if (mine)
		velocity[2] += 140;
	else
		VectorMA(velocity, 200, up, velocity);

	for (int tick = 1; tick <= 14; tick++)
	{
		vec3_t next, delta, prediction;
		velocity[2] -= sv_gravity->value * FRAMETIME;
		VectorMA(pos, FRAMETIME, velocity, next);
		trace_t tr = gi.trace(pos, NULL, NULL, next, ent, mine ? MASK_SOLID : MASK_SHOT);
		if (tr.startsolid || tr.allsolid || (tr.surface && (tr.surface->flags & SURF_SKY)))
			return false;
		if (tr.fraction < 1)
		{
			if (tr.ent != enemy && (!tr.ent || tr.ent->solid != SOLID_BSP))
				return false;
			VectorMA(enemy->s.origin, Q_min(tick * FRAMETIME, 0.5f), enemy->velocity, prediction);
			VectorSubtract(tr.endpos, prediction, delta);
			if (tr.ent != enemy && VectorLength(delta) > (mine ? 84 : params->radius * 0.55f))
				return false;
			VectorCopy(tr.endpos, landing);
			return BotCombat_ClearBlast(ent, landing, params->radius);
		}
		VectorCopy(next, pos);
	}
	return false;
}

qboolean
BotCombat_PrepareThrow(edict_t *ent, bot_combat_t *combat)
{
	edict_t *enemy = &g_edicts[combat->enemy];
	if (!combat->visible || level.framenum < combat->react_frame || !ent->groundentity ||
		!BotCombat_Personality(ent)->throws)
	{
		combat->throw_item = NULL;
		return false;
	}
	if (combat->throw_item)
	{
		vec3_t delta;
		VectorSubtract(enemy->s.origin, combat->throw_target, delta);
		if (combat->enemy == combat->throw_enemy && level.time < combat->throw_after &&
			VectorLength(delta) < 64)
			return true;
		combat->throw_item = NULL;
	}
	if (level.time < combat->throw_after)
		return false;
	combat->throw_after = level.time + 0.8f;
	if (combat->distance < 220 || combat->distance > 680 || !enemy->groundentity)
		return false;

	gitem_t *frag = FindItemByClassname("ammo_grenades");
	gitem_t *mine_item = FindItemByClassname("ammo_prox_mines");
	/* A mine can arm beside a lingering opponent. Use a frag for a moving one. */
	qboolean lingering = VectorLength(enemy->velocity) < 85 &&
		level.framenum >= combat->contact_frame + 7;
	gitem_t *item = lingering && ent->client->pers.inventory[ITEM_INDEX(mine_item)] ? mine_item : frag;
	if (!ent->client->pers.inventory[ITEM_INDEX(item)])
		return false;
	qboolean mine = item == mine_item;
	const pp_throwable_params_t *params = PP_Throwable_GetParams(mine ? AMMO_THROWABLE_MINE : AMMO_THROWABLE_GRENADE);
	vec3_t eye, target, direct, landing;
	BotCombat_Eye(ent, eye);
	VectorMA(enemy->s.origin, Q_min(0.4f, combat->distance / params->speed), enemy->velocity, target);
	target[2] += mine ? enemy->mins[2] : 4;
	BotCombat_Direction(eye, target, direct);
	static const float pitches[] = {0, 10, -10, -20, -30, -40};
	for (int i = 0; i < ARRLEN(pitches); i++)
	{
		VectorCopy(direct, combat->throw_angles);
		combat->throw_angles[PITCH] += pitches[i];
		if (!BotCombat_ThrowPath(ent, enemy, params, mine, combat->throw_angles, landing))
			continue;

		if (mine)
		{
			edict_t *placed = NULL;
			while ((placed = G_Find(placed, FOFS(classname), "proximity_mine")))
			{
				vec3_t delta;
				VectorSubtract(landing, placed->s.origin, delta);
				if (placed->owner == ent && VectorLength(delta) < 128)
					return false;
			}
		}
		combat->throw_item = item;
		combat->throw_enemy = combat->enemy;
		VectorCopy(enemy->s.origin, combat->throw_target);
		return true;
	}
	return false;
}

static void
BotCombat_Aim(edict_t *ent, const bot_combat_t *combat, const bot_weapon_t *profile,
		vec3_t eye, float error, vec3_t desired)
{
	vec3_t aim;

	VectorCopy(combat->tracked_aim, aim);
	if (profile && profile->projectile_speed)
	{
		edict_t *enemy = &g_edicts[combat->enemy];
		vec3_t lead;
		int model = ent->client->pers.weapon->weapmodel;
		float lift = model == WEAP_HYPERBLASTER ? 80 : model == WEAP_GRENADELAUNCHER ? 200 :
			model == WEAP_BFG ? 650 : 0;
		float speed = profile->projectile_speed;
		if (lift && combat->distance >= 140)
			speed *= 1.5f;
		float travel = Q_min(1.1f, combat->distance / speed);
		trace_t trace;

		VectorMA(aim, travel, enemy->velocity, lead);
		trace = gi.trace(eye, NULL, NULL, lead, ent, MASK_SHOT);
		if (trace.fraction == 1 || trace.ent == enemy)
			VectorCopy(lead, aim);
		if (lift)
			aim[2] += 8 + 0.5f * sv_gravity->value * travel * (travel + FRAMETIME) - lift * travel;
	}
	BotCombat_Direction(eye, aim, desired);
	desired[YAW] += error * combat->aim_bias[0];
	desired[PITCH] = Q_clamp(desired[PITCH] + error * 0.75f * combat->aim_bias[1], -89, 89);
}

static qboolean
BotCombat_DetailedLog(void)
{
	static cvar_t *debug;
	if (!debug)
		debug = gi.cvar("bot_combat_debug", "0", 0);
	return debug->value >= 2;
}

void
BotCombat_RecordHitscan(edict_t *ent, int mod, const trace_t *trace)
{
	if (BotCombat_DetailedLog())
	{
		qboolean hit = trace->fraction < 1 && trace->ent && trace->ent != ent &&
			trace->ent->client && trace->ent->takedamage && trace->ent->health > 0;
		gi.dprintf("bot_combat hitscan slot=%d mod=%d hit=%d\n", (int)(ent - g_edicts - 1), mod, hit);
	}
}

static void
BotCombat_ReportAttack(edict_t *ent, const bot_combat_t *combat, const bot_difficulty_t *settings,
		const gitem_t *weapon, const vec3_t eye, const vec3_t angles)
{
	if (BotCombat_DetailedLog())
	{
		vec3_t exact;
		BotCombat_Direction(eye, combat->aim, exact);
		gi.dprintf("bot_combat aim slot=%d enemy=%d difficulty=%s weapon=%s delay_ms=%d elapsed_ms=%d "
			"error_deg=%.3f range=%.0f\n", (int)(ent - g_edicts - 1), combat->enemy - 1,
			settings->name, weapon->classname, 100 * (combat->react_frame - combat->contact_frame),
			100 * (level.framenum - combat->contact_frame),
			hypotf(remainderf(angles[YAW] - exact[YAW], 360), remainderf(angles[PITCH] - exact[PITCH], 360)),
			combat->distance);
	}
}

static qboolean
BotCombat_Footing(edict_t *ent, vec3_t angles, const usercmd_t *cmd)
{
	vec3_t flat, forward, right, end, down;
	trace_t trace;

	VectorSet(flat, 0, angles[YAW], 0);
	AngleVectors(flat, forward, right, NULL);
	VectorMA(ent->s.origin, cmd->forwardmove * 0.22f, forward, end);
	VectorMA(end, cmd->sidemove * 0.22f, right, end);
	trace = gi.trace(ent->s.origin, ent->mins, ent->maxs, end, ent, MASK_PLAYERSOLID);
	VectorCopy(end, down);
	down[2] -= 38;
	if (trace.fraction < 1 || trace.startsolid)
	{
		/* The player hull can step over shallow lips when strafing. */
		vec3_t raised;
		VectorCopy(ent->s.origin, raised);
		raised[2] += 18;
		trace = gi.trace(ent->s.origin, ent->mins, ent->maxs, raised, ent, MASK_PLAYERSOLID);
		if (trace.fraction < 1 || trace.startsolid)
			return false;
		end[2] += 18;
		trace = gi.trace(raised, ent->mins, ent->maxs, end, ent, MASK_PLAYERSOLID);
		if (trace.fraction < 1 || trace.startsolid)
			return false;
	}
	trace = gi.trace(end, ent->mins, ent->maxs, down, ent, MASK_PLAYERSOLID);
	return trace.fraction < 1 && trace.plane.normal[2] >= 0.7f &&
		!(gi.pointcontents(down) & (CONTENTS_LAVA | CONTENTS_SLIME));
}

static void
BotCombat_FindFooting(edict_t *ent, vec3_t angles, usercmd_t *cmd)
{
	short forward = cmd->forwardmove;
	short side = cmd->sidemove;
	if (BotCombat_Footing(ent, angles, cmd))
		return;
	if (!side)
		side = ((level.framenum / 7 + (ent - g_edicts)) & 1) ? 100 : -100;
	const short candidates[][2] = {{0, side}, {0, -side}, {forward, 0}, {-125, side}, {-125, -side}, {-125, 0}};
	for (int i = 0; i < ARRLEN(candidates); i++)
	{
		if (!candidates[i][0] && !candidates[i][1])
			continue;
		cmd->forwardmove = candidates[i][0];
		cmd->sidemove = candidates[i][1];
		if (BotCombat_Footing(ent, angles, cmd))
			return;
	}
	cmd->forwardmove = cmd->sidemove = 0;
}

void
BotCombat_Run(edict_t *ent, bot_combat_t *combat, edict_t *perch)
{
	const bot_difficulty_t *settings = &difficulties[combat->difficulty];
	const bot_personality_t *style = BotCombat_Personality(ent);
	int i;

	for (i = 0; i < BOT_MOVES_PER_FRAME && ent->health > 0; i++)
	{
		const gitem_t *weapon = ent->client->pers.weapon;
		const bot_weapon_t *profile = BotCombat_Profile(weapon);
		edict_t *opponent;
		qboolean scoped = weapon && weapon->weapmodel == WEAP_RAILGUN;
		qboolean in_range;
		float tolerance = scoped ? 1 : 4;
		float distance = 0;
		usercmd_t cmd = {0};
		vec3_t eye, desired, angles;

		BotCombat_Eye(ent, eye);
		opponent = BotCombat_ConfirmTarget(ent, combat, eye, &distance);
		qboolean throwing = !perch && opponent && combat->throw_item && combat->throw_enemy == combat->enemy;
		in_range = !throwing && opponent && profile && distance >= profile->min_range && distance <= profile->max_range;
		combat->fire_frame = in_range ? level.framenum : 0;
		if (!opponent && !perch)
			return;
		cmd.msec = BOT_MOVE_MSEC;
		if (throwing)
			VectorCopy(combat->throw_angles, desired);
		else if (opponent)
			BotCombat_Aim(ent, combat, profile, eye, scoped ? settings->scoped_error : settings->hip_error, desired);
		else
			VectorSet(desired, 12, perch->s.angles[YAW] + level.time * 85, 0);
		angles[YAW] = BotCombat_Turn(ent->client->v_angle[YAW], desired[YAW], settings->yaw_rate * BOT_MOVE_MSEC / 1000);
		angles[PITCH] = BotCombat_Turn(ent->client->v_angle[PITCH], desired[PITCH], settings->pitch_rate * BOT_MOVE_MSEC / 1000);
		angles[ROLL] = 0;
		cmd.angles[YAW] = (short)(ANGLE2SHORT(angles[YAW]) - ent->client->ps.pmove.delta_angles[YAW]);
		cmd.angles[PITCH] = (short)(ANGLE2SHORT(angles[PITCH]) - ent->client->ps.pmove.delta_angles[PITCH]);
		cmd.angles[ROLL] = (short)-ent->client->ps.pmove.delta_angles[ROLL];

		if (!throwing && opponent && weapon && weapon->weapmodel != WEAP_KNIFE && distance >= 140)
			cmd.buttons |= BUTTON_ADS;
		if (in_range && BotCombat_Loaded(ent, weapon) &&
			!ent->client->newweapon &&
			fabsf(remainderf(angles[YAW] - desired[YAW], 360)) < tolerance &&
			fabsf(remainderf(angles[PITCH] - desired[PITCH], 360)) < tolerance)
		{
			cmd.buttons |= BUTTON_ATTACK;
			if (weapon->weapmodel == WEAP_KNIFE)
			{
				vec3_t forward;
				AngleVectors(angles, forward, NULL, NULL);
				if (!BotCombat_KnifeReach(ent, opponent, eye, forward))
					cmd.buttons &= ~BUTTON_ATTACK;
			}
			if ((cmd.buttons & BUTTON_ATTACK) && !combat->attacked)
			{
				BotCombat_ReportAttack(ent, combat, settings, weapon, eye, angles);
				combat->attacked = true;
			}
		}

		if (opponent && !perch && ent->groundentity)
		{
			float weapon_range = profile ? Q_min(310, profile->preferred) : 220;
			float preferred = weapon_range * style->range;
			cmd.forwardmove = distance > preferred + 50 ? 175 :
				distance < preferred - 55 ? -125 : 0;
			if (weapon && weapon->weapmodel == WEAP_KNIFE)
				cmd.forwardmove = distance > 36 ? 210 : 0;
			if (distance < 550 && weapon_range > 76)
				cmd.sidemove = (short)(((level.framenum / 7 + (ent - g_edicts)) & 1) ? 125 * style->strafe :
					-125 * style->strafe);
			if (cmd.forwardmove || cmd.sidemove)
				BotCombat_FindFooting(ent, angles, &cmd);
		}
		ClientThink(ent, &cmd);
		if (throwing && !ent->deadflag && fabsf(remainderf(angles[YAW] - desired[YAW], 360)) < 2 &&
			fabsf(angles[PITCH] - desired[PITCH]) < 2)
		{
			gitem_t *item = combat->throw_item;
			qboolean mine = item->tag == AMMO_PROX_MINES;
			vec3_t landing;
			const pp_throwable_params_t *params = PP_Throwable_GetParams(mine ? AMMO_THROWABLE_MINE : AMMO_THROWABLE_GRENADE);
			combat->throw_item = NULL;
			BotCombat_Eye(ent, eye);
			if (BotCombat_ConfirmTarget(ent, combat, eye, &distance) &&
				BotCombat_ThrowPath(ent, opponent, params, mine, ent->client->v_angle, landing))
			{
				PP_ThrowQuickGrenade(ent, item);
				combat->throw_after = level.time + (mine ? 7 : 4) / style->throws;
			}
			return;
		}
	}
}
