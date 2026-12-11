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
	short footing_forward, footing_side;
	int footing_frame;
	unsigned char throw_pitch_idx;
} bot_combat_t;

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
