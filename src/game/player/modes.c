/* Server-owned objectives and rounds. Time is in 10 Hz game steps, never
 * network subframes. None of this state survives a change of map. */
#include "../header/local.h"
#include "../header/bot_modes.h"

pp_match_t dm_match_mode;

/* Admin restrictions are sampled between rounds. A live grapple, flight or
 * transformation must finish normally even if an admin changes the menu. */
static int mutation_access = 1, ultimate_access = 1;

static void
ZombieAccess(void)
{
	mutation_access = gi.cvar("sv_zombie_mutations", "1", 0)->value;
	ultimate_access = gi.cvar("sv_zombie_ultimates", "1", 0)->value;
}

qboolean
DM_ZombieGear(const edict_t *player, qboolean mutation)
{
	int access = mutation ? mutation_access : ultimate_access;
	if (!access || !(mutation ? pp_rules.mutations_enabled && pp_rules.mutation_slots :
		pp_rules.zombie_ultimates_enabled))
		return false;
	if (player && (player->svflags & SVF_BOT))
		return access != 2 && (mutation ? pp_rules.bot_mutations : pp_rules.bot_zombie_ultimates);
	return true;
}

typedef struct
{
	vec3_t position;
	edict_t *carrier;
	int return_at;
} flag_t;

static struct
{
	edict_t *base[PP_TEAM_COUNT];
	flag_t flags[PP_TEAM_COUNT];
	vec3_t sites[MAX_EDICTS];
	int site_items[MAX_EDICTS];
	int site_count, site, hill_color, control_ticks, controller;
	int phase, deadline, remaining, completed, hill_started;
	qboolean opening, infection_scored;
	qboolean initial_zombie[MAX_CLIENTS];
	cvar_t *roundlimit, *hilltime, *overrides[MR_COUNT];
	int round_rules[MR_COUNT];
	qboolean hill_starts;
	int win_sound, draw_sound, capture_sound;
	int winner; /* side or one-based client number, zero for a draw */
	edict_t *survivor, *last_infected;
} match;

/* -1 inherits the map's profile. Keep overrides separate so an admin
 * can restore that profile without loading a file or restarting the map. */
int
DM_PendingRule(pp_mode_id_t id)
{
	const pp_mode_rule_t *rule = &pp_mode_rules[id];
	cvar_t *var = match.overrides[id];
	if (var && var->value >= rule->min && var->value <= rule->max)
		return (int)var->value;
	return pp_rules.mode_values[id];
}

int
DM_ModeValue(pp_mode_id_t id)
{
	if (match.overrides[id] && (pp_mode_rules[id].mode == MATCH_ZOMBIES ||
		pp_mode_rules[id].mode == MATCH_SURVIVAL))
		return match.round_rules[id];
	return DM_PendingRule(id);
}

static void
RoundRules(void)
{
	for (int i = 0; i < MR_COUNT; ++i)
		if (pp_mode_rules[i].mode == dm_match_mode)
			match.round_rules[i] = DM_PendingRule(i);
	if (dm_match_mode == MATCH_ZOMBIES)
	{
		ZombieAccess();
		gi.configstring(CS_ZOMBIE_SPEED, va("%d", DM_ModeValue(MR_ZOMBIE_SPEED)));
		gi.configstring(CS_ZOMBIE_JUMP, va("%d", DM_ModeValue(MR_ZOMBIE_JUMP)));
	}
}

int
DM_StartingHealth(void)
{
	if (deathmatch->value && dm_match_mode == MATCH_DEATHMATCH)
		return DM_ModeValue(MR_DM_HEALTH);
	if (deathmatch->value && dm_match_mode == MATCH_SURVIVAL)
		return DM_ModeValue(MR_SURVIVAL_HEALTH);
	return 100;
}

int
DM_RespawnDelay(void)
{
	if (!deathmatch->value) return 1;
	switch (dm_match_mode)
	{
	case MATCH_DEATHMATCH: return DM_ModeValue(MR_DM_RESPAWN);
	case MATCH_HILL: return DM_ModeValue(MR_HILL_RESPAWN);
	case MATCH_CTF: return DM_ModeValue(MR_CTF_RESPAWN);
	case MATCH_ZOMBIES: return DM_ModeValue(MR_ZOMBIE_RESPAWN);
	default: return 1;
	}
}

qboolean
DM_IsZombie(const edict_t *player)
{
	return dm_match_mode == MATCH_ZOMBIES && player && player->client &&
		player->client->deathmatch_round.infected;
}

qboolean
DM_InfectedInPlay(const edict_t *player)
{
	return DM_IsZombie(player) && match.phase == ROUND_LIVE &&
		player->client->deathmatch_round.in_round;
}

/* Apply on every infected life. The player's saved human loadout stays intact. */
void
DM_ZombieSpawn(edict_t *player)
{
	gclient_t *client = player->client;
	QM_ApplyLoadout(client);
	client->gear_deferred = false;
	client->leaping = false;
	/* Spend starting Sprues and earnings from previous lives in time for
	 * this spawn's armor, spore inventory and minimum ultimate charge. */
	if ((player->svflags & SVF_BOT) && client->deathmatch_round.in_round &&
		!client->deathmatch_round.verifying_navigation)
		QM_BotZombieShop(player, true);
	int health = DM_ModeValue(MR_ZOMBIE_HEALTH) + QM_ZombieBonus(client, QM_THICK_SKIN);
	player->health = player->max_health = health;
	client->pers.health = client->pers.max_health = health;
	memset(client->pers.inventory, 0, sizeof(client->pers.inventory));
	player->s.modelindex2 = 0;
	client->pers.weapon = FindItem("Claws");
	client->pers.selected_item = ITEM_INDEX(client->pers.weapon);
	client->pers.inventory[client->pers.selected_item] = 1;
	deathmatch_round_t *round = &client->deathmatch_round;
	round->ultimate_end = round->zombie_active = 0;
	round->throw_frame = round->claw_frame = round->lunge_frame = 0;
	round->lunge_hold = round->lunge_recovery = round->rage_swing = 0;
	round->next_zombie_swing = 0;
	round->spores = Z_HasMutation(player, MUT_VOLATILE_SPORES) ? 1 : 0;
	if (Z_HasMutation(player, MUT_CARAPACE))
		client->pers.inventory[ITEM_INDEX(FindItem("Jacket Armor"))] = 50;
	DM_LoadoutSpawn(player);
}

static qboolean
Playing(const edict_t *p)
{
	return p->inuse && p->client && p->client->pers.connected && !p->client->resp.spectator;
}

static qboolean
Alive(const edict_t *p)
{
	return Playing(p) && !p->deadflag && p->health > 0;
}

static float
DistanceSquared(const vec3_t a, const vec3_t b)
{
	vec3_t d;
	VectorSubtract(a, b, d);
	return DotProduct(d, d);
}

static qboolean
Touches(edict_t *p, vec3_t point, int radius, int height)
{
	vec3_t d;
	VectorSubtract(p->s.origin, point, d);
	return fabsf(d[2]) <= height && d[0]*d[0] + d[1]*d[1] <= radius*radius &&
		gi.trace(p->s.origin, vec3_origin, vec3_origin, point, p, MASK_SOLID).fraction == 1;
}

void
DM_ResetMode(void)
{
	memset(&match, 0, sizeof(match));
	BotOrders_Reset();
	int mode = deathmatch->value ? gi.cvar("sv_matchmode", "0", CVAR_SERVERINFO | CVAR_LATCH)->value : 0;
	dm_match_mode = mode >= 0 && mode < MATCH_COUNT ? mode : MATCH_DEATHMATCH;
	match.roundlimit = gi.cvar("sv_roundlimit", "0", 0);
	match.hilltime = gi.cvar("sv_hilltime", "60", 0);
	if (deathmatch->value)
		for (int i = 0; i < MR_COUNT; ++i)
			/* Unsupported objective maps fall back to Deathmatch. */
			if (pp_mode_rules[i].mode == dm_match_mode || pp_mode_rules[i].mode == MATCH_DEATHMATCH)
				match.overrides[i] = gi.cvar(pp_mode_rules[i].cvar, "-1", 0);
	if (dm_match_mode == MATCH_SURVIVAL || dm_match_mode == MATCH_ZOMBIES)
		RoundRules();
	if (dm_match_mode == MATCH_CTF)
		match.capture_sound = gi.soundindex(PP_FLAG_CAPTURE_SOUND);
	else if (dm_match_mode == MATCH_SURVIVAL || dm_match_mode == MATCH_ZOMBIES)
	{
		match.opening = true;
		match.win_sound = gi.soundindex(dm_match_mode == MATCH_ZOMBIES
				? PP_ZOMBIE_WIN_SOUND : PP_ROUND_WIN_SOUND);
		match.draw_sound = gi.soundindex(PP_ROUND_DRAW_SOUND);
	}
}

static void
ReturnFlag(pp_team_t team)
{
	flag_t *flag = &match.flags[team];
	flag->return_at = 0;
	flag->carrier = NULL;
	VectorCopy(match.base[team]->s.origin, flag->position);
}

/* Use the most widely separated starts. Rotate sides between Survival
 * rounds so that the same team doesn't always get the stronger position. */
static void
ChooseBases(void)
{
	float best = 0;
	edict_t *a = NULL, *b;
	while ((a = G_Find(a, FOFS(classname), "info_player_deathmatch")))
	{
		b = a;
		while ((b = G_Find(b, FOFS(classname), "info_player_deathmatch")))
		{
			float distance = DistanceSquared(a->s.origin, b->s.origin);
			if (distance > best)
			{
				best = distance;
				match.base[PP_TEAM_GREEN] = a;
				match.base[PP_TEAM_RED] = b;
			}
		}
	}
	if (best)
	{
		ReturnFlag(PP_TEAM_GREEN);
		ReturnFlag(PP_TEAM_RED);
	}
}

edict_t *
DM_TeamSpawn(edict_t *ent)
{
	if (dm_match_mode == MATCH_CTF || (dm_match_mode == MATCH_SURVIVAL && DM_IsTeamMatch()))
	{
		if (!match.base[PP_TEAM_GREEN]) ChooseBases();
		return match.base[DM_PlayerTeam(ent)];
	}
	return NULL;
}

static void
HillSites(void)
{
	match.site_count = 0;
	match.hill_starts = DM_ModeValue(MR_HILL_STARTS);
	/* Snapshot placed pickups after droptofloor. Ignore death drops, and keep
	 * the position even while the original item is waiting to respawn. */
	for (int i = game.maxclients + 1; !match.hill_starts && i < globals.num_edicts && match.site_count < MAX_EDICTS; ++i)
	{
		edict_t *item = &g_edicts[i];
		if (!item->inuse || !item->item || !(item->item->flags & IT_WEAPON) ||
			!DM_ItemAllowed(item->item) || (item->s.renderfx & RF_PP_RAIL) ||
			(item->spawnflags & (DROPPED_ITEM | DROPPED_PLAYER_ITEM)) ||
			!item->classname || strncmp(item->classname, "weapon_", 7))
			continue;
		match.site_items[match.site_count] = ITEM_INDEX(item->item);
		VectorCopy(item->s.origin, match.sites[match.site_count]);
		match.site_count++;
	}
	if (!match.site_count)
	{
		edict_t *spot = NULL;
		while (match.site_count < MAX_EDICTS && (spot = G_Find(spot, FOFS(classname), "info_player_deathmatch")))
		{
			match.site_items[match.site_count] = 0;
			VectorCopy(spot->s.origin, match.sites[match.site_count]);
			match.site_count++;
		}
	}
	match.site = -1;
}

static void
HillFrame(void)
{
	if (!match.site_count)
		return;
	int duration = match.site_count > 1 ? (int)Q_clamp(match.hilltime->value, 0, 999) * 10 : 0;
	match.deadline = duration ? match.hill_started + duration : 0;
	if (match.site < 0 || (duration && level.framenum >= match.deadline))
	{
		int count = match.site_count;
		int next = (unsigned)randk() % (count > 1 && match.site >= 0 ? count - 1 : count);
		if (match.site >= 0 && count > 1 && next >= match.site) ++next;
		match.site = next;
		match.hill_started = level.framenum;
		match.deadline = duration ? match.hill_started + duration : 0;
		match.control_ticks = match.controller = 0;
		int index = match.site_items[next];
		gi.bprintf(PRINT_HIGH, "New hill at %s. Hold it for points.\n",
			index ? itemlist[index].pickup_name : "a player start");
	}
	qboolean teams = DM_IsTeamMatch();
	int owner = 0, radius = DM_ModeValue(MR_HILL_RADIUS);
	edict_t *holder = NULL;
	for (int i = 1; i <= game.maxclients; ++i)
	{
		edict_t *p = &g_edicts[i];
		if (!Alive(p) || !Touches(p, match.sites[match.site], radius, 80))
			continue;
		int side = teams ? (int)DM_PlayerTeam(p) : i;
		if (!side) continue;
		if (owner && side != owner)
		{
			owner = -1;
			break;
		}
		owner = side;
		holder = p;
	}
	match.hill_color = owner < 0 ? HILL_CONTESTED : !owner ? HILL_OPEN :
		teams && owner == PP_TEAM_RED ? HILL_RED : HILL_GREEN;
	if (match.controller != owner)
		match.control_ticks = 0;
	match.controller = owner;
	if (owner > 0 && ++match.control_ticks >= 10 * DM_ModeValue(MR_HILL_INTERVAL))
	{
		match.control_ticks = 0;
		int points = DM_ModeValue(MR_HILL_POINTS);
		if (!teams)
			DM_AddPoints(holder, points);
		else
		{
			DM_AddTeamPoints(owner, points);
			for (int i = 1; i <= game.maxclients; ++i)
			{
				edict_t *p = &g_edicts[i];
				if (Alive(p) && (int)DM_PlayerTeam(p) == owner &&
					Touches(p, match.sites[match.site], radius, 80))
					p->client->resp.score += points;
			}
		}
	}
}

static void
DropFlag(edict_t *ent)
{
	for (int team = PP_TEAM_GREEN; team <= PP_TEAM_RED; ++team)
	{
		flag_t *flag = &match.flags[team];
		if (flag->carrier != ent) continue;
		flag->carrier = NULL;
		VectorCopy(ent->s.origin, flag->position);
		flag->return_at = level.framenum + 10 * DM_ModeValue(MR_CTF_RETURN);
		gi.bprintf(PRINT_HIGH, "%s dropped the %s flag.\n", ent->client->pers.netname, PP_TeamColor(team));
	}
}

qboolean
DM_RoundLimitHit(void)
{
	if (!match.roundlimit || (dm_match_mode != MATCH_SURVIVAL && dm_match_mode != MATCH_ZOMBIES))
		return false;
	int limit = (int)Q_clamp(match.roundlimit->value, 0, 999);
	return limit && match.completed >= limit;
}

qboolean
DM_ZombieRoundOver(void)
{
	return dm_match_mode == MATCH_ZOMBIES && match.phase == ROUND_OVER;
}

qboolean
DM_OpeningCountdown(void)
{
	return match.opening;
}

/* CheckDMRules starts awards music on this same frame in solo and team games. */
static void
PlayResultSound(int sound)
{
	if (DM_TimeLimitHit() || DM_ScoreLimitHit() || DM_RoundLimitHit())
		return;
	gi.sound(world, CHAN_VOICE | CHAN_RELIABLE, sound, 0.9f, ATTN_NONE, 0);
}

static void
FlagFrame(void)
{
	int radius = DM_ModeValue(MR_CTF_RADIUS);
	for (int team = PP_TEAM_GREEN; team <= PP_TEAM_RED; ++team)
	{
		flag_t *flag = &match.flags[team];
		if (flag->carrier)
		{
			if (!Alive(flag->carrier) || (int)DM_PlayerTeam(flag->carrier) == team)
				DropFlag(flag->carrier);
			else
				VectorCopy(flag->carrier->s.origin, flag->position);
		}
		if (flag->return_at && level.framenum >= flag->return_at)
		{
			ReturnFlag(team);
			gi.bprintf(PRINT_HIGH, "The %s flag returned.\n", PP_TeamColor(team));
		}
	}
	for (int i = 1; i <= game.maxclients; ++i)
	{
		edict_t *p = &g_edicts[i];
		if (!Alive(p)) continue;
		pp_team_t team = DM_PlayerTeam(p);
		if (!team) continue;
		pp_team_t enemy = team == PP_TEAM_GREEN ? PP_TEAM_RED : PP_TEAM_GREEN;
		flag_t *ours = &match.flags[team], *theirs = &match.flags[enemy];
		if (!theirs->carrier && Touches(p, theirs->position, radius, 64))
		{
			theirs->carrier = p;
			theirs->return_at = 0;
			VectorCopy(p->s.origin, theirs->position);
			p->client->spawn_protect_framenum = 0;
			gi.bprintf(PRINT_HIGH, "%s took the %s flag!\n", p->client->pers.netname, PP_TeamColor(enemy));
		}
		if (ours->return_at && Touches(p, ours->position, radius, 64))
		{
			ReturnFlag(team);
			gi.bprintf(PRINT_HIGH, "%s returned the %s flag.\n", p->client->pers.netname, PP_TeamColor(team));
		}
		if (theirs->carrier == p && (DM_ModeValue(MR_CTF_AWAY) || (!ours->carrier && !ours->return_at)) &&
			Touches(p, match.base[team]->s.origin, radius, 64))
		{
			ReturnFlag(enemy);
			DM_AddPoints(p, 1);
			PlayResultSound(match.capture_sound);
			gi.bprintf(PRINT_HIGH, "%s captured for %s!\n", p->client->pers.netname, PP_TeamColor(team));
		}
	}
}

void
DM_ModeLeave(edict_t *ent)
{
	BotOrders_Forget(ent);
	if (dm_match_mode == MATCH_CTF) DropFlag(ent);
	ent->client->deathmatch_round.in_round = false;
	ent->client->deathmatch_round.infected = false;
	if (dm_match_mode == MATCH_ZOMBIES)
		match.initial_zombie[ent - g_edicts - 1] = false;
	if (match.survivor == ent) match.survivor = NULL;
	if (match.last_infected == ent) match.last_infected = NULL;
}

/* Called before the victim changes sides. A hazard can turn a survivor
 * without claiming the first credited infection of the round. */
int
DM_FragSprues(const edict_t *player, const edict_t *victim)
{
	if (!DM_InfectedInPlay(player) || !victim || !victim->client ||
		!victim->client->deathmatch_round.in_round || DM_IsZombie(victim))
		return 5;
	int reward = DM_ModeValue(MR_ZOMBIE_INFECTION_SPRUES);
	if (!match.infection_scored && match.initial_zombie[player - g_edicts - 1])
		reward += DM_ModeValue(MR_ZOMBIE_FIRST_BONUS);
	return reward;
}

/* Score the frag before DM_ModeDeath converts the victim. */
void
DM_ChangeScore(edict_t *player, int delta)
{
	if (dm_match_mode == MATCH_DEATHMATCH)
		DM_AddPoints(player, delta * DM_ModeValue(delta > 0 ? MR_DM_FRAG : MR_DM_PENALTY));
	else if (dm_match_mode == MATCH_HILL && delta > 0)
		DM_AddPoints(player, delta * DM_ModeValue(MR_HILL_FRAG));
	else if (dm_match_mode == MATCH_ZOMBIES && delta > 0 && match.phase == ROUND_LIVE &&
		Playing(player) && player->client->deathmatch_round.in_round)
		DM_AddPoints(player, delta);
}

void
DM_ModeDeath(edict_t *ent, edict_t *attacker)
{
	BotOrders_Forget(ent);
	if (dm_match_mode == MATCH_CTF) DropFlag(ent);
	if (dm_match_mode != MATCH_ZOMBIES || match.phase != ROUND_LIVE) return;
	deathmatch_round_t *r = &ent->client->deathmatch_round;
	if (r->in_round && !r->infected)
	{
		match.last_infected = ent;
		r->infected = true;
		if (attacker && attacker != ent && Playing(attacker) && attacker->client->deathmatch_round.infected)
		{
			match.infection_scored = true;
			attacker->client->deathmatch_round.infections++;
			gi.bprintf(PRINT_HIGH, "%s infected %s!\n", attacker->client->pers.netname, ent->client->pers.netname);
		}
		else
			gi.bprintf(PRINT_HIGH, "%s turned into a zombie.\n", ent->client->pers.netname);
	}
}

qboolean
DM_WaitForRound(edict_t *ent)
{
	if (match.phase != ROUND_LIVE || ent->client->deathmatch_round.in_round ||
		ent->client->pers.spectator) return false;
	if (dm_match_mode == MATCH_ZOMBIES)
	{
		/* Joining mid-round must never create extra survivors. */
		ent->client->deathmatch_round.infected = true;
		ent->client->deathmatch_round.in_round = true;
	}
	return dm_match_mode == MATCH_SURVIVAL;
}

static void
StartRound(int count)
{
	BotOrders_Reset();
	qboolean zombies = dm_match_mode == MATCH_ZOMBIES;
	int previous_health = DM_ModeValue(MR_SURVIVAL_HEALTH);
	RoundRules();
	int initial = zombies ? Q_min(count - 1, DM_ModeValue(MR_ZOMBIE_COUNT)) : 0;
	int needed = initial, left = count;
	match.opening = false;
	match.phase = ROUND_LIVE;
	match.survivor = match.last_infected = NULL;
	match.winner = 0;
	match.deadline = level.framenum + 10 * DM_ModeValue(zombies ? MR_ZOMBIE_SECONDS : MR_SURVIVAL_SECONDS);
	match.remaining = count - initial;
	match.infection_scored = false;
	if (DM_IsTeamMatch())
	{
		if (!match.base[PP_TEAM_GREEN]) ChooseBases();
		else if (match.completed && DM_ModeValue(MR_SURVIVAL_SWAP))
		{
			edict_t *tmp = match.base[PP_TEAM_GREEN];
			match.base[PP_TEAM_GREEN] = match.base[PP_TEAM_RED];
			match.base[PP_TEAM_RED] = tmp;
		}
	}
	/* Vacate the old positions together before placing either side. */
	for (int i = 1; i <= game.maxclients; ++i)
	{
		edict_t *p = &g_edicts[i];
		if (!Playing(p)) continue;
		Z_ClearProjectiles(p);
		if (zombies) PP_ClearBurnCredit(p);
		PP_RemoveOwnedMines(p);
		PP_ClearOwnedMortars(p);
		if (match.completed || !Alive(p) || !p->client->life_id)
		{
			gi.unlinkentity(p);
			p->health = 0;
		}
		p->client->deathmatch_round.streak = 0;
		p->client->deathmatch_round.ultimate_end = 0;
		p->client->deathmatch_round.zombie_active = ZULT_NONE;
		p->client->deathmatch_round.in_round = true;
		/* Sample without replacement, excluding spectators and late joiners. */
		qboolean infected = needed > 0 && (unsigned)randk() % left < (unsigned)needed;
		--left;
		if (infected) --needed;
		else if (zombies && match.remaining == 1) match.survivor = p;
		match.initial_zombie[i - 1] = infected;
		p->client->deathmatch_round.infected = infected;
	}
	for (int i = 1; i <= game.maxclients; ++i)
	{
		edict_t *p = &g_edicts[i];
		if (!Playing(p)) continue;
		if (!p->health)
		{
			PutClientInServer(p);
			if (match.completed) p->s.event = EV_PLAYER_TELEPORT;
		}
		else
		{
			/* Opening spawns already have a full kit and a clear position.
			 * Release them in place, preserving the player's view. */
			gclient_t *client = p->client;
			if (!zombies)
			{
				/* An admin may have changed base health during countdown.
				 * Keep health upgrades already granted at the opening spawn. */
				int change = DM_ModeValue(MR_SURVIVAL_HEALTH) - previous_health;
				client->pers.max_health = p->max_health += change;
				client->pers.health = p->health += change;
			}
			client->ps.pmove.pm_type = PM_NORMAL;
			client->spawn_protect_framenum = level.framenum + (int)(10 *
				Q_clamp(gi.cvar("sv_spawn_protect", "1.5", 0)->value, 0, 10) + .5f);
			if (DM_IsZombie(p))
			{
				char info[MAX_INFO_STRING];
				Q_strlcpy(info, client->pers.userinfo, sizeof(info));
				DM_ZombieSpawn(p);
				ClientUserinfoChanged(p, info);
				client->newweapon = client->pers.weapon;
				ChangeWeapon(p);
			}
		}
		if (p->client->deathmatch_round.infected)
			gi.bprintf(PRINT_HIGH, initial > 1 ? "%s starts infected!\n" : "%s is the first zombie!\n", p->client->pers.netname);
	}
	gi.bprintf(PRINT_HIGH, "%s round %d started.\n", PP_MatchName(dm_match_mode), match.completed + 1);
}

static void
EndRound(int result)
{
	match.phase = ROUND_OVER;
	++match.completed;
	match.winner = result;
	match.deadline = level.framenum + 10 * DM_ModeValue(dm_match_mode == MATCH_ZOMBIES ?
		MR_ZOMBIE_BREAK : MR_SURVIVAL_BREAK);
	match.survivor = NULL;
	PlayResultSound(result ? match.win_sound : match.draw_sound);
}

static void
FinishZombieRound(int side)
{
	if (side == ZOMBIE_WIN_SURVIVORS)
	{
		int points = DM_ModeValue(MR_ZOMBIE_SURVIVAL_POINTS);
		int sprues = DM_ModeValue(MR_ZOMBIE_SURVIVAL_SPRUES);
		for (int i = 1; i <= game.maxclients; ++i)
		{
			edict_t *p = &g_edicts[i];
			if (!Alive(p) || !p->client->deathmatch_round.in_round || DM_IsZombie(p)) continue;
			DM_AddPoints(p, points);
			QM_CreditSprues(p, sprues, false);
		}
	}
	gi.bprintf(PRINT_HIGH, "%s win the round!\n",
		side == ZOMBIE_WIN_INFECTED ? "Zombies" : "Survivors");
	EndRound(side);
}

static void
FinishRound(edict_t *winner)
{
	if (!winner)
		gi.bprintf(PRINT_HIGH, "Round drawn.\n");
	else if (DM_IsTeamMatch())
	{
		pp_team_t side = DM_PlayerTeam(winner);
		DM_AddTeamPoints(side, 1);
		for (int i = 1; i <= game.maxclients; ++i)
		{
			edict_t *p = &g_edicts[i];
			if (Playing(p) && p->client->deathmatch_round.in_round && DM_PlayerTeam(p) == side)
				p->client->resp.score++;
		}
		gi.bprintf(PRINT_HIGH, "The %s team wins the round!\n", PP_TeamColor(side));
	}
	else
	{
		DM_AddPoints(winner, 1);
		gi.bprintf(PRINT_HIGH, "%s wins the round!\n", winner->client->pers.netname);
	}
	EndRound(!winner ? 0 : DM_IsTeamMatch() ? (int)DM_PlayerTeam(winner) : (int)(winner - g_edicts));
}

/* Equal health still draws. In teams the entire living side counts. */
static edict_t *
HealthLeader(void)
{
	int totals[PP_TEAM_COUNT] = {0}, best = 0;
	edict_t *members[PP_TEAM_COUNT] = {0}, *leader = NULL;
	qboolean teams = DM_IsTeamMatch();
	for (int i = 1; i <= game.maxclients; ++i)
	{
		edict_t *p = &g_edicts[i];
		if (!Alive(p) || !p->client->deathmatch_round.in_round) continue;
		if (teams)
		{
			int side = DM_PlayerTeam(p);
			totals[side] += p->health;
			members[side] = p;
		}
		else if (p->health >= best)
		{
			leader = p->health > best ? p : NULL;
			best = p->health;
		}
	}
	if (!teams) return leader;
	if (totals[PP_TEAM_GREEN] == totals[PP_TEAM_RED]) return NULL;
	return members[totals[PP_TEAM_GREEN] > totals[PP_TEAM_RED] ? PP_TEAM_GREEN : PP_TEAM_RED];
}

static void
RoundFrame(void)
{
	qboolean zombies = dm_match_mode == MATCH_ZOMBIES;
	int count = 0, sides = 0, alive = 0, living_sides = 0, infected = 0;
	edict_t *last = NULL;
	for (int i = 1; i <= game.maxclients; ++i)
	{
		edict_t *p = &g_edicts[i];
		if (!Playing(p)) continue;
		count++;
		int side = DM_PlayerTeam(p);
		sides |= 1 << side;
		if (!p->client->deathmatch_round.in_round) continue;
		if (p->client->deathmatch_round.infected)
			infected++;
		else if (Alive(p))
		{
			alive++;
			living_sides |= 1 << side;
			last = p;
		}
	}
	const int both = (1 << PP_TEAM_GREEN) | (1 << PP_TEAM_RED);
	if (match.phase == ROUND_LIVE)
	{
		match.remaining = alive;
		if (zombies)
		{
			match.survivor = alive == 1 ? last : NULL;
			if (count < 2 || !infected || (!alive && !match.last_infected))
				FinishRound(NULL); /* a side left the game */
			else if (!alive)
				FinishZombieRound(ZOMBIE_WIN_INFECTED);
			else if (level.framenum >= match.deadline)
				FinishZombieRound(ZOMBIE_WIN_SURVIVORS);
			match.last_infected = NULL;
			return;
		}
		else if (DM_IsTeamMatch() ? (living_sides & both) != both : alive <= 1)
			FinishRound(last);
		if (match.phase == ROUND_LIVE && level.framenum >= match.deadline)
			FinishRound(DM_ModeValue(MR_SURVIVAL_TIEBREAK) ? HealthLeader() : NULL);
		return;
	}
	if (count < 2 || (DM_IsTeamMatch() && (sides & both) != both))
	{
		match.phase = ROUND_WAITING;
		match.deadline = 0;
	}
	else if (match.phase == ROUND_WAITING)
	{
		match.phase = ROUND_COUNTDOWN;
		match.deadline = level.framenum + 30;
	}
	else if (level.framenum >= match.deadline)
		StartRound(count);
}

void
DM_ModeFrame(void)
{
	if (dm_match_mode == MATCH_DEATHMATCH) return;
	/* Set bases during map setup, before the first player spawns. Wait
	 * for pickup floor traces before collecting hill sites. */
	if (dm_match_mode != MATCH_CTF && level.framenum < 3) return;
	if (dm_match_mode == MATCH_HILL)
	{
		if (!match.site_count || match.hill_starts != DM_ModeValue(MR_HILL_STARTS)) HillSites();
		if (match.site_count) { HillFrame(); return; }
	}
	else if (dm_match_mode == MATCH_CTF)
	{
		if (!match.base[PP_TEAM_GREEN]) ChooseBases();
		if (match.base[PP_TEAM_GREEN]) { FlagFrame(); return; }
	}
	else
	{
		RoundFrame();
		return;
	}
	gi.bprintf(PRINT_HIGH, "Map lacks objective starts. Playing Deathmatch.\n");
	dm_match_mode = MATCH_DEATHMATCH;
}

/* What wins the match, for the words on the players' screens. */
void
DM_PublishGoal(qboolean new_map)
{
	static char published[32];
	int kill = dm_match_mode == MATCH_DEATHMATCH ? DM_ModeValue(MR_DM_FRAG) :
		dm_match_mode == MATCH_HILL ? DM_ModeValue(MR_HILL_FRAG) : 0;
	const char *goal = va("%d %g %d", (int)ceilf(Q_clamp(fraglimit->value, 0, 99999)),
		Q_clamp(timelimit->value, 0, 9999), kill);

	if (new_map || strcmp(goal, published))
	{
		Q_strlcpy(published, goal, sizeof(published));
		gi.configstring(CS_MATCH_GOAL, published);
	}
}

static void
WritePoint(short *dest, const vec3_t point)
{
	for (int i = 0; i < 3; ++i) dest[i] = (short)lroundf(point[i]);
}

void
DM_ModeStats(edict_t *ent)
{
	short *stats = ent->client->ps.stats;
	stats[STAT_MATCH_MODE] = dm_match_mode;
	if (dm_match_mode == MATCH_DEATHMATCH || level.intermissiontime) return;
	stats[STAT_OBJECTIVE_TIME] = Q_max(0, (match.deadline - level.framenum + 9) / 10);
	if (dm_match_mode == MATCH_HILL && match.site_count)
	{
		/* The own side in the same bits as with flags. Older clients mask it. */
		stats[STAT_OBJECTIVE] = match.hill_color | (DM_IsTeamMatch() ? (int)DM_PlayerTeam(ent) << 4 : 0);
		stats[STAT_OBJECTIVE_B] = match.site_items[match.site];
		stats[STAT_OBJECTIVE_B+2] = DM_ModeValue(MR_HILL_RADIUS);
		stats[STAT_OBJECTIVE_B+1] = Alive(ent) &&
			Touches(ent, match.sites[match.site], DM_ModeValue(MR_HILL_RADIUS), 80);
		WritePoint(stats + STAT_OBJECTIVE_A, match.sites[match.site]);
	}
	else if (dm_match_mode == MATCH_CTF)
	{
		pp_team_t team = DM_PlayerTeam(ent);
		int state = team << 4;
		stats[STAT_CTF_RADIUS] = DM_ModeValue(MR_CTF_RADIUS);
		for (int i = 0; i < 2; ++i)
		{
			flag_t *flag = &match.flags[PP_TEAM_GREEN + i];
			int status = flag->carrier ? FLAG_TAKEN : flag->return_at ? FLAG_DROPPED : FLAG_HOME;
			state |= status << (2*i);
			const float *point = flag->position;
			if (flag->carrier == ent)
			{
				state |= CTF_CARRYING;
				if (match.base[team] && DM_ModeValue(MR_CTF_AWAY) &&
					(match.flags[team].carrier || match.flags[team].return_at))
				{
					state |= CTF_HOME_TARGET;
					point = match.base[team]->s.origin;
				}
			}
			WritePoint(stats + STAT_OBJECTIVE_A + 3*i, point);
		}
		stats[STAT_OBJECTIVE] = state;
	}
	else
	{
		stats[STAT_OBJECTIVE] = match.phase;
		stats[STAT_OBJECTIVE_A] = match.remaining;
		stats[STAT_OBJECTIVE_A+1] = ent->client->deathmatch_round.infected;
		stats[STAT_OBJECTIVE_A+2] = match.phase == ROUND_OVER ? match.winner : 0;
		memset(stats + STAT_OBJECTIVE_B, 0, 3 * sizeof(*stats));
		if (dm_match_mode == MATCH_ZOMBIES && match.phase == ROUND_LIVE)
		{
			stats[STAT_INFECTIONS] = ent->client->deathmatch_round.infections;
			/* Publish independently of entity visibility, including across
			 * closed doors and separate map areas. */
			if (match.survivor && DM_IsZombie(ent))
				WritePoint(stats + STAT_OBJECTIVE_B, match.survivor->s.origin);
		}
	}
}

qboolean
DM_BotMatch(bot_match_t *state)
{
	if (dm_match_mode == MATCH_HILL && match.site_count)
	{
		state->hill = match.sites[match.site];
		state->controller = match.controller;
		return true;
	}
	if (dm_match_mode == MATCH_CTF && match.base[PP_TEAM_GREEN])
	{
		for (int i = PP_TEAM_GREEN; i <= PP_TEAM_RED; i++)
		{
			state->base[i] = match.base[i]->s.origin;
			state->flag[i] = match.flags[i].position;
			state->carrier[i] = match.flags[i].carrier;
			state->dropped[i] = match.flags[i].return_at != 0;
		}
		return true;
	}
	return (dm_match_mode == MATCH_SURVIVAL || dm_match_mode == MATCH_ZOMBIES) &&
		match.phase == ROUND_LIVE;
}
