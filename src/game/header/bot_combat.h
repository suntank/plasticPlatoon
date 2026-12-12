#ifndef PP_BOT_COMBAT_H
#define PP_BOT_COMBAT_H

typedef struct
{
	int enemy;
	int difficulty, contact_frame, react_frame, aim_sample_frame, fire_frame;
	unsigned int random_state;
	float seen_until, switch_after, throw_after;
	int throw_enemy;
	gitem_t *throw_item;
	vec3_t throw_angles, throw_target;
	qboolean visible, attacked;
	vec3_t last_seen, aim, tracked_aim;
	float aim_bias[2], aim_sample[2];
	float distance;
} bot_combat_t;

/* How one bot plays. "regular" is every bot's behaviour without a personality. */
typedef struct
{
	const char *name;
	int skill; /* steps from bot_difficulty: -1 easier, +1 harder */
	qboolean slot_favorite; /* the regular rule: one favourite weapon by player slot */
	int favorites[3]; /* weapmodels it prefers, 0 ends the list */
	float favorite_bonus;
	float range; /* scales the distance it keeps in a fight */
	float view; /* cosine of the half-angle in which it notices opponents */
	float memory; /* seconds it remembers an opponent out of sight */
	qboolean chases; /* goes to where it last saw an opponent */
	float hurt; /* health fraction at which it breaks off to heal */
	float health, armor, weapons, ammo; /* how much it wants each kind of pickup */
	float throws; /* how often it throws grenades and mines, 0 never */
	float strafe; /* how far it sidesteps in a fight */
	qboolean perches; /* climbs to a sniper perch while it holds the rifle */
	float dwell; /* seconds it holds that perch */
} bot_personality_t;

const bot_personality_t *BotCombat_Personality(const edict_t *ent);
void BotCombat_CheckPersonality(const edict_t *ent);
float BotCombat_WeaponPreference(const edict_t *ent, const gitem_t *weapon);
qboolean BotCombat_PrepareThrow(edict_t *ent, bot_combat_t *combat);
gitem_t *BotCombat_Sniper(const edict_t *ent);
void BotCombat_Observe(edict_t *ent, bot_combat_t *combat);
gitem_t *BotCombat_Select(edict_t *ent, const bot_combat_t *combat);
void BotCombat_Equip(edict_t *ent, bot_combat_t *combat, gitem_t *weapon);
void BotCombat_Run(edict_t *ent, bot_combat_t *combat, edict_t *perch);
qboolean BotCombat_CanFire(edict_t *ent, const bot_combat_t *combat);
void BotCombat_RecordHitscan(edict_t *ent, int mod, const trace_t *trace);

#endif
