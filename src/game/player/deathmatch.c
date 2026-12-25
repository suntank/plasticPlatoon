/* Plastic Platoon deathmatch rewards. GPL version 2 or later. */

#include <limits.h>

#include "../header/local.h"

cvar_t *sv_team_deathmatch;
/* Match totals keep frags with the team that earned them even when a player
 * switches teams or leaves. Deathmatch rounds are never saved. */
static int team_scores[PP_TEAM_COUNT];

static const struct
{
	const char *name;
	int sprues;
} awards[DM_METRIC_COUNT] = {
	[DM_FRAGS] = {"Most Kills", 50},
	[DM_DEATHS] = {"Most Deaths", 25},
	[DM_AMMO] = {"Most Ammo", 25},
	[DM_HEALTH] = {"Most Healthy", 25},
	[DM_STREAK] = {"Longest Streak", 25},
	[DM_SPRUES_FOUND] = {"Most Sprues Found", 25},
};

static struct
{
	int best;
	int winners;
	char name[sizeof(((client_persistant_t *)0)->netname)];
} results[DM_METRIC_COUNT];

static struct
{
	int score;
	int count;
	int playernums[2];
	char names[2][sizeof(((client_persistant_t *)0)->netname)];
} match_winner;

_Static_assert(DM_METRIC_COUNT == DM_AWARD_COUNT, "client and server award count");

static qboolean
DM_IsPlayer(const edict_t *ent)
{
	return ent->inuse && ent->client && ent->client->pers.connected &&
		!ent->client->resp.spectator;
}

/* Frags bank 10% regardless of passive recharge time, including during
 * an effect or after a posthumous kill. */
enum
{
	DM_CHARGE_FRAG = DM_CHARGE_FULL / 10
};

qboolean
DM_HasPerk(const edict_t *player, int perk)
{
	return player && player->client && deathmatch && deathmatch->value &&
		!player->client->resp.spectator && !DM_IsZombie(player) &&
		!player->client->deathmatch_round.verifying_navigation &&
		(DM_LifeLoadout(player->client)->perks & (1u << perk));
}

float
DM_SpreadScale(const edict_t *player)
{
	return DM_HasPerk(player, PERK_CRACKSHOT) ? 0.67f : 1.0f;
}

qboolean
DM_UltimateActive(const edict_t *player, int ultimate)
{
	return player && player->client && deathmatch && deathmatch->value &&
		!DM_IsZombie(player) && !player->client->deathmatch_round.verifying_navigation &&
		DM_LifeLoadout(player->client)->ultimate == ultimate &&
		player->client->deathmatch_round.ultimate_end > level.framenum;
}

static int
EquippedUltimate(const edict_t *player)
{
	const dm_loadout_t *kit = DM_LifeLoadout(player->client);
	if (DM_IsZombie(player))
	{
		if (!DM_ZombieGear(player, false)) return ZULT_NONE;
		return kit->zombie_ultimate;
	}
	return kit->ultimate;
}

static int
DM_RechargeFrames(edict_t *player)
{
	return (DM_IsZombie(player) && pp_rules.zombie_recharge_seconds ?
		pp_rules.zombie_recharge_seconds : pp_rules.recharge_seconds) * 10;
}

static void
DM_Charge(edict_t *player, int amount)
{
	deathmatch_round_t *round = &player->client->deathmatch_round;
	if (!EquippedUltimate(player) || round->ultimate_charge >= DM_CHARGE_FULL)
	{
		return;
	}
	amount = QM_ApplyBonus(player->client, QM_FIELD_TRAINING, amount, &round->charge_remainder);
	round->ultimate_charge = Q_min(round->ultimate_charge + amount, DM_CHARGE_FULL);
	if (round->ultimate_charge == DM_CHARGE_FULL)
	{
		/* Bank the final unit for the first frame after the effect, even
		 * when passive charge alone would add less than one unit. */
		if (round->ultimate_end > level.framenum)
		{
			round->ultimate_charge--;
			round->passive_remainder = DM_RechargeFrames(player);
			return;
		}
		G_PlayerSound(player, DM_ULT_READY_SOUND);
	}
}

void
DM_LoadoutStats(edict_t *player)
{
	gclient_t *client = player->client;
	const deathmatch_round_t *round = &client->deathmatch_round;
	short *stats = client->ps.stats;
	qboolean show = deathmatch->value && !client->resp.spectator && !level.intermissiontime;
	int remaining = round->ultimate_end - level.framenum;

	stats[STAT_DM_PERKS] = !show ? 0 : DM_IsZombie(player) ?
		(DM_ZombieGear(player, true) ? Z_LifeMutations(client) : 0) : DM_LifeLoadout(client)->perks;
	stats[STAT_DM_ULTIMATE] = show ? EquippedUltimate(player) : ULT_NONE;
	stats[STAT_DM_CHARGE] = !stats[STAT_DM_ULTIMATE] ? 0 : remaining > 0 ?
		-((remaining + 9) / 10) : round->ultimate_charge * 100 / DM_CHARGE_FULL;
}

void
DM_LoadoutSpawn(edict_t *player)
{
	gclient_t *client = player->client;
	if (EquippedUltimate(player))
	{
		int percent = DM_IsZombie(player) && pp_rules.zombie_spawn_charge >= 0 ?
			pp_rules.zombie_spawn_charge : pp_rules.spawn_charge;
		int minimum = DM_CHARGE_FULL * percent / 100;
		int *charge = &client->deathmatch_round.ultimate_charge;
		*charge = Q_max(*charge, minimum);
	}
	if (DM_HasPerk(player, PERK_GRENADIER) && pp_rules.items[RI_GRENADES].allowed)
	{
		int *count = &client->pers.inventory[ITEM_INDEX(FindItem("Grenades"))];
		*count = Q_max(*count, 2);
		client->weapon_state.selected_throwable = AMMO_THROWABLE_GRENADE;
	}
	if (DM_HasPerk(player, PERK_DUAL_PISTOLS) && pp_rules.items[RI_PISTOL].allowed)
	{
		client->pers.inventory[ITEM_INDEX(FindItem("Pistol"))] = 2;
	}
	if (DM_HasPerk(player, PERK_GRAPPLING_HOOK))
	{
		client->pers.inventory[ITEM_INDEX(FindItem("Grappling Hook"))] = 1;
	}
}

/* Use normal pickup rules. Animate a short-lived copy so arena items still
 * respawn in their authored positions and full pickups stay put. */
static void
DM_Magnet(edict_t *player)
{
	edict_t *nearby[MAX_EDICTS];
	vec3_t mins, maxs;
	const float radius = 128;
	for (int i = 0; i < 3; i++)
	{
		mins[i] = player->s.origin[i] - radius;
		maxs[i] = player->s.origin[i] + radius;
	}
	int count = gi.BoxEdicts(mins, maxs, nearby, MAX_EDICTS, AREA_TRIGGERS);
	for (int i = 0; i < count && player->health > 0; i++)
	{
		edict_t *item = nearby[i];
		vec3_t delta, origin;
		if (!item->inuse || item->solid != SOLID_TRIGGER || item->touch != Touch_Item ||
			!item->item || !item->item->pickup || (item->item->flags & IT_KEY))
		{
			continue;
		}
		VectorCopy(item->s.origin, origin);
		VectorSubtract(player->s.origin, origin, delta);
		if (VectorLength(delta) > radius ||
			gi.trace(origin, NULL, NULL, player->s.origin, item, MASK_SOLID).fraction < 1)
		{
			continue;
		}
		int model = item->s.modelindex;
		Touch_Item(item, player, NULL, NULL);
		if (model && (!item->inuse || item->solid != SOLID_TRIGGER))
		{
			edict_t *copy = G_SpawnOptional();
			if (!copy)
			{
				continue;
			}
			copy->classname = "magnet_pickup";
			copy->movetype = MOVETYPE_NOCLIP;
			copy->s.modelindex = model;
			copy->s.effects = EF_ROTATE;
			VectorCopy(origin, copy->s.origin);
			VectorCopy(origin, copy->s.old_origin);
			VectorScale(delta, 5, copy->velocity);
			copy->think = G_FreeEdict;
			copy->nextthink = level.time + 0.2f;
			gi.linkentity(copy);
		}
	}
}

qboolean
DM_MedicTarget(edict_t *player, edict_t *ally)
{
	if (!DM_IsPlayer(ally) || ally->deadflag || ally->health <= 0 || ally->health >= ally->max_health)
		return false;
	if (player == ally)
		return true;

	vec3_t delta;
	VectorSubtract(ally->s.origin, player->s.origin, delta);
	return DM_IsTeamMatch() && OnSameTeam(ally, player) && VectorLengthSquared(delta) <= 256 * 256 &&
		gi.trace(player->s.origin, NULL, NULL, ally->s.origin, player, MASK_SOLID).fraction == 1;
}

static void
DM_Medic(edict_t *player)
{
	for (int i = 1; i <= game.maxclients; i++)
	{
		edict_t *ally = &g_edicts[i];
		if (DM_MedicTarget(player, ally))
			ally->health = Q_min(ally->health + 5, ally->max_health);
	}
}

/* Regenerate one full stock over 30 pulses for each owned weapon, including
 * shared ammo only once. A pulse never counts toward the pickup awards. */
static void
DM_Resupply(edict_t *player, int pulse)
{
	gclient_t *client = player->client;
	byte added[MAX_ITEMS] = {0};

	for (int i = 1; i < game.num_items; i++)
	{
		gitem_t *weapon = &itemlist[i];
		if (client->pers.inventory[i] <= 0 || !(weapon->flags & IT_WEAPON) || !weapon->ammo)
		{
			continue;
		}
		gitem_t *ammo = FindItem(weapon->ammo);
		if (ammo && !added[ITEM_INDEX(ammo)])
		{
			int cap = Ammo_Cap(client, ammo);
			int count = cap * pulse / DM_ULT_DURATION - cap * (pulse - 1) / DM_ULT_DURATION;
			if (count)
			{
				Add_Ammo(player, ammo, count);
			}
			added[ITEM_INDEX(ammo)] = 1;
		}
	}
	if (pulse % 10 == 0)
	{
		gitem_t *grenades = FindItem("Grenades");
		if (Add_Ammo(player, grenades, 1))
		{
			PP_SelectPickedUpThrowable(client, grenades);
		}
	}
}

void
DM_LoadoutFrame(edict_t *player)
{
	gclient_t *client = player->client;
	int remaining = client->deathmatch_round.ultimate_end - level.framenum;
	if (!deathmatch->value || !DM_IsPlayer(player) || player->deadflag ||
		player->health <= 0 || level.intermissiontime || client->deathmatch_round.verifying_navigation)
	{
		return;
	}

	if (DM_IsZombie(player)) Z_Frame(player);
	if (DM_HasPerk(player, PERK_ITEM_MAGNET) && !client->tank && !client->jeep &&
		!PP_HelicopterForPilot(player))
	{
		DM_Magnet(player);
	}
	if (remaining <= 0)
	{
		/* Keep fractional frames on slow and non-integral recharge rates.
		 * Frag rewards remain a fixed percentage of the meter. */
		if (EquippedUltimate(player) && client->deathmatch_round.ultimate_charge < DM_CHARGE_FULL)
		{
			int duration = DM_RechargeFrames(player);
			int units = client->deathmatch_round.passive_remainder + DM_CHARGE_FULL;
			client->deathmatch_round.passive_remainder = units % duration;
			DM_Charge(player, units / duration);
		}
	}
	else if (!DM_IsZombie(player) && remaining % 10 == 9)
	{
		if (DM_LifeLoadout(client)->ultimate == ULT_MEDIC)
		{
			DM_Medic(player);
		}
		else if (DM_LifeLoadout(client)->ultimate == ULT_RESUPPLY)
		{
			DM_Resupply(player, DM_ULT_DURATION - remaining / 10);
		}
	}
}

/* Check eligibility before applying either damage or the impulse. */
qboolean
DM_ShockwaveTarget(edict_t *player, edict_t *foe)
{
	if (foe == player || !DM_IsPlayer(foe) || !foe->takedamage || foe->deadflag ||
		foe->health <= 0 || OnSameTeam(player, foe) || DM_SpawnProtected(foe) ||
		foe->client->invincible_framenum > level.framenum || (foe->flags & FL_GODMODE))
		return false;

	vec3_t delta;
	VectorSubtract(foe->s.origin, player->s.origin, delta);
	return VectorLengthSquared(delta) <= DM_SHOCKWAVE_RADIUS * DM_SHOCKWAVE_RADIUS &&
		gi.trace(player->s.origin, NULL, NULL, foe->s.origin, player, MASK_SOLID).fraction == 1;
}

static void
DM_Shockwave(edict_t *player)
{
	vec3_t up = {0, 0, 1};
	gi.sound(player, CHAN_ITEM, gi.soundindex(DM_SHOCKWAVE_SOUND), 1, ATTN_NORM, 0);
	gi.WriteByte(svc_temp_entity);
	gi.WriteByte(TE_SPLASH);
	gi.WriteByte(96);
	gi.WritePosition(player->s.origin);
	gi.WriteDir(up);
	gi.WriteByte(SPLASH_SHOCKWAVE);
	gi.multicast(player->s.origin, MULTICAST_PVS);

	for (int i = 1; i <= game.maxclients; i++)
	{
		edict_t *foe = &g_edicts[i];
		vec3_t dir;
		if (!DM_ShockwaveTarget(player, foe))
			continue;
		VectorSubtract(foe->s.origin, player->s.origin, dir);
		float distance = VectorNormalize(dir);
		float strength = 1.0f - distance / DM_SHOCKWAVE_RADIUS;
		/* Touching players are one hull width apart. Give them the full
		 * hit, then taper damage faster than the knockback. */
		const float contact = 32.0f;
		float proximity = (DM_SHOCKWAVE_RADIUS - Q_max(distance, contact)) /
			(DM_SHOCKWAVE_RADIUS - contact);
		int damage = 25 + (int)roundf((200 - 25) * proximity * proximity);
		dir[2] = Q_max(dir[2], 0.45f);
		T_Damage(foe, player, player, dir, foe->s.origin, up, damage,
			110 + (int)(120 * strength), DAMAGE_RADIUS, MOD_SHOCKWAVE);
	}
}

qboolean
DM_UltimateReady(const edict_t *player)
{
	if (!deathmatch->value || !DM_IsPlayer(player) || player->health <= 0 ||
		player->deadflag || level.intermissiontime || DM_ZombieRoundOver())
	{
		return false;
	}
	const gclient_t *client = player->client;
	return EquippedUltimate(player) && !client->deathmatch_round.verifying_navigation &&
		client->deathmatch_round.ultimate_charge >= DM_CHARGE_FULL &&
		client->deathmatch_round.ultimate_end <= level.framenum &&
		!client->tank && !client->jeep && !client->dm_mount && !PP_HelicopterForPilot(player);
}

void
DM_UseUltimate(edict_t *player)
{
	if (DM_OpeningCountdown() || !DM_UltimateReady(player))
	{
		return;
	}
	gclient_t *client = player->client;
	deathmatch_round_t *round = &client->deathmatch_round;
	int ultimate = EquippedUltimate(player);
	qboolean infected = DM_IsZombie(player);
	if (infected)
	{
		if (!Z_Activate(player, ultimate)) return;
	}
	else switch (ultimate)
	{
		case ULT_RESUPPLY:
		case ULT_MEDIC:
		case ULT_ULTRASPEED:
		case ULT_HARD_SHELL:
		case ULT_POWER_SURGE:
		case ULT_SHOCKWAVE:
			break;
		case ULT_MOUNTED:
		case ULT_AIR_SUPPORT:
		case ULT_BATTLE_TANK:
		case ULT_HELICOPTER:
			if (!DM_DeployUltimate(player, ultimate))
			{
				return; /* Blocked placement keeps the full charge. */
			}
			break;
		default:
			return;
	}
	round->ultimate_charge = 0;
	round->charge_remainder = 0;
	round->passive_remainder = 0;
	int duration = infected ? Z_UltimateDuration(ultimate) : DM_UltimateDuration(ultimate);
	round->ultimate_end = duration ? level.framenum + duration * 10 : 0;
	client->spawn_protect_framenum = 0;
	/* Spend first so instant frags count towards the next charge. */
	if (!infected && ultimate == ULT_SHOCKWAVE)
	{
		DM_Shockwave(player);
	}
	if ((player->svflags & SVF_BOT) && gi.cvar("bot_combat_debug", "0", 0)->value)
	{
		gi.dprintf("bot_ultimate slot=%d name=\"%s\"\n", (int)(player - g_edicts - 1),
			QM_UltimateName(ultimate, infected));
	}
}

static void
DM_CopyAwardName(char *dest, size_t size, const char *name)
{
	Q_strlcpy(dest, name[0] ? name : "Player", size);
	for (char *c = dest; *c; c++)
	{
		if (*c < ' ' || *c > '~' || *c == '"')
		{
			*c = '?';
		}
	}
}

static void
DM_AddStat(int *stat, int amount)
{
	*stat += Q_min(amount, INT_MAX - *stat);
}

qboolean
DM_IsTeamMatch(void)
{
	return deathmatch->value && sv_team_deathmatch && sv_team_deathmatch->value;
}

int
DM_TeamScore(pp_team_t team)
{
	if ((unsigned)team >= PP_TEAM_COUNT)
	{
		return 0;
	}
	return team_scores[team];
}

void
DM_ResetTeamScores(void)
{
	memset(team_scores, 0, sizeof(team_scores));
}

pp_team_t
DM_PlayerTeam(const edict_t *player)
{
	const char *skin = Info_ValueForKey(player->client->pers.userinfo, "skin");
	const char *color = strchr(skin, '/');
	return color ? PP_TeamFromColor(color + 1) : PP_TEAM_AUTO;
}

void
DM_AddTeamPoints(pp_team_t team, int points)
{
	if (team == PP_TEAM_GREEN || team == PP_TEAM_RED)
		team_scores[team] += points;
}

void
DM_AddPoints(edict_t *player, int delta)
{
	player->client->resp.score += delta;
	if (!DM_IsTeamMatch() || level.intermissiontime || !DM_IsPlayer(player))
	{
		return;
	}

	pp_team_t team = DM_PlayerTeam(player);
	if (team != PP_TEAM_AUTO)
	{
		team_scores[team] += delta;
	}
}

void
DM_RecordDeath(edict_t *player)
{
	if (deathmatch->value && !level.intermissiontime && DM_IsPlayer(player))
	{
		deathmatch_round_t *round = &player->client->deathmatch_round;

		if (DM_IsZombie(player) || DM_LifeLoadout(player->client)->ultimate != ULT_MOUNTED)
		{
			round->ultimate_end = 0;
		}
		if (Z_HasMutation(player, MUT_BLOAT)) Z_Bloat(player);
		if (DM_HasPerk(player, PERK_STRAPPED))
		{
			DM_DropFirecracker(player);
		}
		round->ended_streak = round->streak;
		round->streak = 0;
		DM_AddStat(&round->stats[DM_DEATHS], 1);
	}
}

qboolean
DM_SpawnProtected(const edict_t *ent)
{
	return deathmatch->value && ent && ent->client &&
		ent->client->spawn_protect_framenum > level.framenum;
}

void
DM_RewardFrag(edict_t *player, edict_t *victim)
{
	int reward = DM_FragSprues(player, victim);
	deathmatch_round_t *round = &player->client->deathmatch_round;

	if (level.intermissiontime || !DM_IsPlayer(player))
	{
		return;
	}

	/* A kill from a projectile still in flight earns the base payout after death. */
	if (player->health > 0 && !player->deadflag)
	{
		if (victim && victim != player && player->health < player->max_health)
		{
			int heal = dm_match_mode == MATCH_DEATHMATCH ? DM_ModeValue(MR_DM_HEAL) :
				Z_HasMutation(player, MUT_FEAST) ? 50 : 0;
			player->health = Q_min(player->max_health, player->health + heal);
		}
		reward += Q_min(round->streak, INT_MAX - reward);
		DM_AddStat(&round->streak, 1);
		round->stats[DM_STREAK] = Q_max(round->stats[DM_STREAK], round->streak);
		if (DM_HasPerk(player, PERK_SALVAGE) && pp_rules.items[RI_JACKET].allowed)
		{
			/* Repair the player's current vest. Preserve excess shard armor. */
			int index = ArmorIndex(player);
			if (!index)
			{
				index = ITEM_INDEX(FindItem("Jacket Armor"));
			}
			const gitem_armor_t *armor = GetItemByIndex(index)->info;
			int cap = armor->max_count + QM_DeathmatchArmorBonus(player->client);
			int *points = &player->client->pers.inventory[index];
			if (*points < cap)
			{
				*points = Q_min(*points + 15, cap);
			}
		}
	}
	/* Ending someone's streak pays a bounty of sv_streak_bounty per kill in it. */
	if (victim && victim->client && victim != player)
	{
		long long ended = victim->client->deathmatch_round.ended_streak;
		long long per_kill = Q_clamp((int)gi.cvar("sv_streak_bounty", "2", 0)->value, 0, 100);
		long long bonus = ended * per_kill;

		if (bonus > (long long)(INT_MAX - reward))
		{
			reward = INT_MAX;
		}
		else if (bonus > 0)
		{
			reward += (int)bonus;
		}
	}
	/* Check occupancy at frag time, including borrowed vehicles. */
	if (!player->client->tank && !PP_HelicopterForPilot(player))
	{
		DM_Charge(player, DM_CHARGE_FRAG);
	}
	if (victim && victim != player && DM_HasPerk(player, PERK_SPRUE_SPREE))
	{
		DM_DropSprues(victim);
	}
	DM_AddStat(&round->stats[DM_FRAGS], 1);
	Progress_Frag(player);
	QM_CreditSprues(player, reward, false);
}

void
DM_RecordPickup(edict_t *player, int metric, int amount)
{
	if (deathmatch->value && !level.intermissiontime && amount > 0 && DM_IsPlayer(player))
	{
		DM_AddStat(&player->client->deathmatch_round.stats[metric], amount);
	}
}

void
DM_AwardMatchSprues(void)
{
	qboolean teams = DM_IsTeamMatch();

	MatchLog_MatchEnd();
	Progress_MatchEnd();
	memset(results, 0, sizeof(results));
	memset(&match_winner, 0, sizeof(match_winner));
	if (teams)
	{
		int green = DM_TeamScore(PP_TEAM_GREEN), red = DM_TeamScore(PP_TEAM_RED);
		match_winner.count = green == red ? 2 : 1;
		match_winner.score = Q_max(green, red);
		match_winner.playernums[0] = match_winner.playernums[1] = -1;
		Q_strlcpy(match_winner.names[0], green >= red ? "Green Team" : "Red Team", sizeof(match_winner.names[0]));
		if (green == red)
		{
			Q_strlcpy(match_winner.names[1], "Red Team", sizeof(match_winner.names[1]));
		}
	}
	for (int i = 1; i <= game.maxclients; i++)
	{
		edict_t *player = &g_edicts[i];
		gclient_t *client = player->client;
		if (!DM_IsPlayer(player))
		{
			continue;
		}
		client->deathmatch_round.sprues_before_awards = client->quartermaster.progress.sprues;
		if (teams)
		{
			continue;
		}
		if (!match_winner.count || client->resp.score > match_winner.score)
		{
			match_winner.score = client->resp.score;
			match_winner.count = 0;
			match_winner.names[1][0] = '\0';
			match_winner.playernums[1] = -1;
		}
		if (client->resp.score == match_winner.score)
		{
			int place = match_winner.count++;
			if (place < ARRLEN(match_winner.names))
			{
				match_winner.playernums[place] = i - 1;
				DM_CopyAwardName(match_winner.names[place], sizeof(match_winner.names[place]),
					client->pers.netname);
			}
		}
	}
	for (int award = 0; award < DM_METRIC_COUNT; award++)
	{
		for (int i = 1; i <= game.maxclients; i++)
		{
			edict_t *player = &g_edicts[i];

			if (DM_IsPlayer(player))
			{
				results[award].best = Q_max(results[award].best,
					player->client->deathmatch_round.stats[award]);
			}
		}
		if (!results[award].best)
		{
			continue;
		}

		for (int i = 1; i <= game.maxclients; i++)
		{
			edict_t *player = &g_edicts[i];
			gclient_t *client = player->client;

			if (!DM_IsPlayer(player) || client->deathmatch_round.stats[award] != results[award].best)
			{
				continue;
			}
			if (!results[award].winners++)
			{
				DM_CopyAwardName(results[award].name, sizeof(results[award].name), client->pers.netname);
			}
			client->deathmatch_round.awards |= 1u << award;
			int *balance = &client->quartermaster.progress.sprues;
			int before = *balance;
			int reward = QM_SprueReward(client, awards[award].sprues);
			DM_AddStat(balance, reward);
			client->deathmatch_round.award_sprues[award] = *balance - before;
		}
	}
}

qboolean
DM_ShowAwards(const edict_t *player)
{
	return deathmatch->value && level.intermissiontime &&
		(level.intermission_state == INTERMISSION_DM_AWARDS || player->client->resp.spectator);
}

void
DM_SendAwards(const edict_t *player)
{
	const gclient_t *client = player->client;
	int start = client->deathmatch_round.sprues_before_awards;
	int balance = client->quartermaster.progress.sprues;
	char layout[1024];

	Com_sprintf(layout, sizeof(layout), "dmawards %d %d xv 16 yv 16 string2 \"MATCH AWARDS\" ",
		client->resp.spectator ? -1 : start, balance);

	for (int i = 0; i < DM_METRIC_COUNT; i++)
	{
		qboolean won = client->deathmatch_round.awards & (1u << i);
		char winner[36];

		if (results[i].winners > 1)
		{
			Com_sprintf(winner, sizeof(winner), "%s & %d more (%d)",
				won ? "You" : results[i].name, results[i].winners - 1, results[i].best);
		}
		else if (results[i].winners)
		{
			Com_sprintf(winner, sizeof(winner), "%s (%d)",
				won ? "You" : results[i].name, results[i].best);
		}
		else
		{
			Q_strlcpy(winner, "No winner", sizeof(winner));
		}
		Q_strlcat(layout, va("yv %d %s \"%s  +%d\" yv %d string \"%s\" ",
			42 + i * 25, won ? "string2" : "string", awards[i].name,
			won ? client->deathmatch_round.award_sprues[i] : awards[i].sprues * pp_rules.earning_percent / 100,
			52 + i * 25, winner), sizeof(layout));
	}
	if (!client->resp.spectator)
	{
		Q_strlcat(layout, va("yv 207 string2 \"+%d awards   %d Sprues total\" ",
			balance - start, balance), sizeof(layout));
		Q_strlcat(layout, QM_ShopEnabled() ? "yv 220 string \"Quartermaster opens next\" " :
			"yv 220 string \"Next round starting soon\" ", sizeof(layout));
	}
	/* A comment keeps the existing positioned strings usable by older clients. */
	if (match_winner.count)
	{
		Q_strlcat(layout, va(DM_WINNER_LAYOUT "%d %d \"%s\" \"%s\" %d %d\n", match_winner.count,
			match_winner.score, match_winner.names[0], match_winner.names[1],
			match_winner.playernums[0], match_winner.playernums[1]), sizeof(layout));
	}
	char first[32], second[32];
	if (Progress_BestLines(player, first, second))
	{
		/* All or nothing: a cut comment would show half a name. */
		const char *best = va(DM_BEST_LAYOUT "\"%s\" \"%s\"\n", first, second);
		if (strlen(layout) + strlen(best) < sizeof(layout))
		{
			Q_strlcat(layout, best, sizeof(layout));
		}
	}
	DM_AppendTable(layout, sizeof(layout), player, 6);
	gi.WriteByte(svc_layout);
	gi.WriteString(layout);
}
