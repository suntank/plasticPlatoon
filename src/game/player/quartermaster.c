/*
 * Plastic Platoon campaign progression and Mission Complete shop.
 * Distributed under the GNU General Public License, version 2 or later.
 */

#include <limits.h>
#include "../../common/header/blind_bags.h"

#include "../header/local.h"
#include "../header/bot_combat.h"

#define QM_STAT_STEP 25
#define QM_STAT_BASE 100
#define QM_UPGRADE_SOUND "misc/purchase_upgrade.wav"

static const int upgrade_prices[QM_CAMPAIGN_TIERS] = {100, 175, 250, 325};
static const int dm_capacity_percent[QM_DM_TIERS + 1] = {0, 10, 25, 50, 100, 150};
static const int dm_throwable_cap[QM_DM_TIERS + 1] = {4, 5, 6, 8, 10, 14};

static const char *const tier_names[] = {"0", "I", "II", "III", "IV", "V"};
static const char *const upgrade_names[QM_UPGRADE_COUNT] = {
	"Reinforced Body", "Reinforced Vest", "Bandolier",
	"Demolition Pouch", "Heavy Ordnance Pack"
};

static const struct
{
	const char *label;
	const char *detail;
} dm_upgrades[QM_TRACK_COUNT] = {
	[QM_HEALTH] = {"Spawn HP", NULL},
	[QM_ARMOR] = {"Spawn armor", NULL},
	[QM_BANDOLIER] = {"Ammo pickups", NULL},
	[QM_FIELD_TRAINING] = {"Ultimate charge", "Faster over time and from frags"},
	[QM_LUCKY_SOLDIER] = {"Sprue earnings", "Frags, pickups and match awards"},
	[QM_THICK_SKIN] = {"Zombie HP", NULL},
	[QM_SHARP_CLAWS] = {"Claw damage", NULL},
	[QM_PUTREFACTION] = {"Z-Ult charge", "Faster over time and from frags"},
	[QM_REANIMATION] = {"Respawn reduction", "Shorter wait after zombie death"},
	[QM_SCAVENGER] = {"Sprue earnings", "Bonus while infected"}
};

static const char *
QM_UpgradeName(int upgrade)
{
	return deathmatch->value ? pp_upgrades[upgrade].name : upgrade_names[upgrade];
}

static const char *const perk_description[PERK_COUNT] = {
	[PERK_ITEM_MAGNET] = "Pull nearby pickups within sight.",
	[PERK_PARACHUTE] = "Jump while falling to open or close.",
	[PERK_SALVAGE] = "Gain 15 armor per frag while alive.",
	[PERK_DUAL_PISTOLS] = "Two pistols. Twice the fire rate.",
	[PERK_GRENADIER] = "Spawn with 2 grenades.",
	[PERK_STICKY_BOOTS] = "Hold Jump to wall-run, let go to leap",
	[PERK_STRAPPED] = "Drop a lit M60 firecracker on death.",
	[PERK_SPRUE_SPREE] = "Kills drop 3 loose Sprues.",
	[PERK_GRAPPLING_HOOK] = "Tap Use to fire or release the hook.",
	[PERK_CRACKSHOT] = "33% less spread, including vehicles."
};

static const char *const ultimate_description[ULT_COUNT] = {
	[ULT_RESUPPLY] = "Regenerate ammo for 30 seconds.",
	[ULT_SHOCKWAVE] = "Blast foes back. 200 damage up close.",
	[ULT_MOUNTED] = "Deploy M60 for 30s. Use to operate.",
	[ULT_MEDIC] = "Heal self and nearby allies for 30s.",
	[ULT_HARD_SHELL] = "Take 40% less enemy damage for 15s.",
	[ULT_ULTRASPEED] = "+50% run/fire rate, steady aim (30s)",
	[ULT_BATTLE_TANK] = "Deploy a drivable tank.",
	[ULT_POWER_SURGE] = "Deal 50% more damage to foes for 15s.",
	[ULT_AIR_SUPPORT] = "Sweep left to right across your aim.",
	[ULT_HELICOPTER] = "Deploy a flyable helicopter."
};

static const char *const mutation_description[MUT_COUNT] = {
	[MUT_LUNGE] = "Hold Attack 0.3s. Dash into a human.",
	[MUT_LEAP] = "Jump 3x as high. Hit on contact.",
	[MUT_TOXIC_FUMES] = "Poison nearby survivors over time.",
	[MUT_FEAST] = "Heal up to 50 HP per kill.",
	[MUT_BLOAT] = "Explode on death.",
	[MUT_CLAWED_FEET] = "Climb and wall-run without a limit.",
	[MUT_VOLATILE_SPORES] = "Spawn with 1 splatter grenade.",
	[MUT_CARAPACE] = "Spawn with 50 armor.",
	[MUT_TENTACLES] = "Grapple, pull foes or ride vehicles.",
	[MUT_UNNATURAL_SENSES] = "See survivors through walls."
};

static const char *const zombie_ultimate_description[ZULT_COUNT] = {
	[ZULT_VOMIT] = "Spew green fire for 5 seconds.",
	[ZULT_RAGE] = "Faster run, 175% attack speed for 30s.",
	[ZULT_INVISIBILITY] = "Fade from sight for 30 seconds.",
	[ZULT_WINGS] = "Fly for 30 seconds.",
	[ZULT_QUANTUM_TUNNELING] = "Fire a spore. Teleport on impact.",
	[ZULT_MONSTROSITY] = "600 HP, leap, punch, throw rocks. 60s"
};

const char *
QM_UltimateName(int id, qboolean infected)
{
	if (infected)
		return id > ZULT_NONE && id < ZULT_COUNT ? pp_zombie_ultimates[id].name : "None";
	return id > ULT_NONE && id < ULT_COUNT ? pp_ultimates[id].name : "None";
}

static int
QM_CountBits(unsigned int mask)
{
	int count = 0;
	for (; mask; mask &= mask - 1)
	{
		count++;
	}
	return count;
}

static int
QM_MaxTier(int upgrade)
{
	if (upgrade >= QM_THICK_SKIN && (!deathmatch->value || dm_match_mode != MATCH_ZOMBIES ||
		(upgrade == QM_SCAVENGER && !pp_rules.earning_percent) ||
		(upgrade == QM_PUTREFACTION && !DM_ZombieGear(NULL, false)) ||
		(upgrade == QM_REANIMATION && !DM_ModeValue(MR_ZOMBIE_RESPAWN))))
		return 0;
	if (!deathmatch->value)
		return QM_CAMPAIGN_TIERS;
	if (!pp_rules.upgrades_enabled ||
		(upgrade == QM_ARMOR && !pp_rules.items[RI_JACKET].allowed) ||
		(upgrade == QM_LUCKY_SOLDIER && !pp_rules.earning_percent))
		return 0;
	if (upgrade == QM_FIELD_TRAINING)
	{
		int i = 1;
		while (i < ULT_COUNT && !pp_rules.ultimates[i].state)
			i++;
		if ((!pp_rules.ultimates_enabled || i == ULT_COUNT) &&
			!(dm_match_mode == MATCH_ZOMBIES && DM_ZombieGear(NULL, false)))
			return 0;
	}
	return pp_rules.upgrades[upgrade].max_tier;
}

static int
QM_UpgradePrice(int upgrade, int tier)
{
	return deathmatch->value ? pp_rules.upgrades[upgrade].costs[tier] : upgrade_prices[tier];
}

static int
QM_OfferState(qboolean perk, int id)
{
	if (perk)
	{
		if (!pp_rules.perks_enabled ||
			(id == PERK_DUAL_PISTOLS && !pp_rules.items[RI_PISTOL].allowed) ||
			(id == PERK_GRENADIER && !pp_rules.items[RI_GRENADES].allowed) ||
			(id == PERK_SALVAGE && !pp_rules.items[RI_JACKET].allowed) ||
			(id == PERK_SPRUE_SPREE && (!pp_rules.items[RI_SPRUE].allowed || !pp_rules.items[RI_SPRUE].drop)))
			return RULE_DISABLED;
		return pp_rules.perks[id].state;
	}
	if (!pp_rules.ultimates_enabled || id <= ULT_NONE || id >= ULT_COUNT)
		return RULE_DISABLED;
	for (int i = 1; i < ULT_COUNT; ++i)
		if (i != id && pp_rules.ultimates[i].state == RULE_FORCED)
			return RULE_DISABLED;
	return pp_rules.ultimates[id].state;
}

static int
QM_Price(qboolean perk, int id)
{
	return perk ? pp_rules.perks[id].cost : pp_rules.ultimates[id].cost;
}

static unsigned int
QM_ForcedPerks(void)
{
	unsigned int forced = 0;
	for (int i = 0; i < PERK_COUNT; ++i)
		if (QM_OfferState(true, i) == RULE_FORCED)
			forced |= 1u << i;
	return forced;
}

static int
QM_PerkLimit(void)
{
	int extra = pp_rules.forced_consumes_slot ? 0 : QM_CountBits(QM_ForcedPerks());
	return Q_min(pp_rules.perk_slots + extra, PERK_COUNT);
}

static int
QM_ZombieState(qboolean mutation, int id)
{
	if (mutation)
		return pp_rules.mutations_enabled && pp_rules.mutation_slots ?
			pp_rules.mutations[id].state : RULE_DISABLED;
	if (!pp_rules.zombie_ultimates_enabled)
		return RULE_DISABLED;
	for (int i = 1; i < ZULT_COUNT; ++i)
		if (i != id && pp_rules.zombie_ultimates[i].state == RULE_FORCED)
			return RULE_DISABLED;
	return pp_rules.zombie_ultimates[id].state;
}

/* One character per non-cosmetic tile. Disabled entries are excluded from
 * the goal. Free server grants count, but never modify the saved loadout. */
void
QM_CollectionStatus(const gclient_t *client, char *status)
{
	const dm_loadout_t *kit = &client->loadout;
	const unsigned owned[] = {kit->owned_perks, kit->owned_ultimates,
		kit->owned_mutations, kit->owned_zombie_ultimates};
	const unsigned active[] = {kit->perks, 1u << kit->ultimate,
		kit->mutations, 1u << kit->zombie_ultimate};
	for (int i = 0; i < BAG_OFFERS; ++i)
	{
		int page = Bag_GroupPage(BAG_SLOTS + i);
		for (int j = 0; j < QM_UnlockRows(page); ++j)
		{
			int id = Bag_OfferId(page, j);
			int state = QM_ZombiePage(page) ? QM_ZombieState(page == QM_PAGE_MUTATIONS, id) :
				QM_OfferState(page == QM_PAGE_PERKS, id);
			unsigned bit = 1u << id;
			*status++ = !state ? '0' : active[i] & bit ? '3' :
				(state >= RULE_UNLOCKED || (owned[i] & bit)) ? '2' : '1';
		}
	}
	for (int i = 0; i < QM_UPGRADE_COUNT; ++i)
	{
		int max = QM_MaxTier(i);
		for (int tier = 1; tier <= QM_DM_TIERS; ++tier)
			*status++ = tier > max ? '0' : tier <= client->quartermaster.progress.tier[i] ? '2' : '1';
	}
	*status = 0;
}

static unsigned
QM_ForcedMutations(void)
{
	unsigned forced = 0;
	for (int i = 0; i < MUT_COUNT; ++i)
		if (QM_ZombieState(true, i) == RULE_FORCED)
			forced |= 1u << i;
	return forced;
}

/* Build the active kit just once per join. Persist purchases and player
 * choices separately so a server's grants never replace them. */
void
QM_ApplyLoadout(gclient_t *client)
{
	dm_loadout_t *kit = &client->loadout;
	if (kit->initialized)
		return;
	kit->initialized = true;
	kit->perks = QM_ForcedPerks();
	int limit = QM_PerkLimit();
	/* Required perks and server defaults have priority over saved choices. */
	for (int id = 0; id < PERK_COUNT; ++id)
		if (QM_OfferState(true, id) == RULE_EQUIPPED)
			kit->perks |= 1u << id;
	for (int row = 0; row < PERK_COUNT && QM_CountBits(kit->perks) < limit; ++row)
	{
		int id = QM_PerkForRow(row);
		unsigned int bit = 1u << id;
		if ((kit->preferred_perks & kit->owned_perks & bit) && QM_OfferState(true, id))
			kit->perks |= bit;
	}
	kit->ultimate = ULT_NONE;
	for (int id = 1; id < ULT_COUNT; ++id)
	{
		int state = QM_OfferState(false, id);
		if (state == RULE_FORCED || state == RULE_EQUIPPED)
		{
			kit->ultimate = id;
			break;
		}
		if (state && id == kit->preferred_ultimate && (kit->owned_ultimates & (1u << id)))
			kit->ultimate = id;
	}
	kit->mutations = QM_ForcedMutations();
	for (int i = 0; i < MUT_COUNT; ++i)
		if (QM_ZombieState(true, i) == RULE_EQUIPPED)
			kit->mutations |= 1u << i;
	for (int i = 0; i < MUT_COUNT && QM_CountBits(kit->mutations) < pp_rules.mutation_slots; ++i)
		if (QM_ZombieState(true, i) && (kit->preferred_mutations & kit->owned_mutations & (1u << i)))
			kit->mutations |= 1u << i;
	kit->zombie_ultimate = ZULT_NONE;
	for (int i = 1; i < ZULT_COUNT; ++i)
	{
		int state = QM_ZombieState(false, i);
		if (state == RULE_FORCED || state == RULE_EQUIPPED)
		{
			kit->zombie_ultimate = i;
			break;
		}
		if (state && i == kit->preferred_zombie_ultimate && (kit->owned_zombie_ultimates & (1u << i)))
			kit->zombie_ultimate = i;
	}
}

/* Preserve the stable row numbers used by the client for icons and receipts.
 * Disabled rows are absent from the layout and skipped during navigation. */
static qboolean
QM_RowEnabled(int page, int row)
{
	if (!deathmatch->value || page == QM_PAGE_BAGS)
		return true;
	if (QM_ZombiePage(page))
	{
		qboolean mutation = page == QM_PAGE_MUTATIONS;
		int id = mutation ? row : QM_ZombieUltimateForRow(row);
		return QM_ZombieState(mutation, id) != RULE_DISABLED;
	}
	if (page == QM_PAGE_UPGRADES || page == QM_PAGE_ZOMBIE_UPGRADES)
		return QM_MaxTier(QM_Track(page, row)) > 0;
	if (page == QM_PAGE_PERKS)
		return QM_OfferState(true, QM_PerkForRow(row)) != RULE_DISABLED;
	return QM_OfferState(false, QM_UltimateForRow(row)) != RULE_DISABLED;
}

static qboolean
QM_PageEnabled(int page)
{
	if (page == QM_PAGE_BAGS) return false; /* Cosmetic access alone never adds an intermission. */
	if (QM_ZombiePage(page))
	{
		qboolean mutation = page == QM_PAGE_MUTATIONS;
		if (dm_match_mode != MATCH_ZOMBIES || !DM_ZombieGear(NULL, mutation) ||
			(mutation && QM_CountBits(QM_ForcedMutations()) >= pp_rules.mutation_slots))
			return false;
		for (int i = mutation ? 0 : 1; i < (mutation ? MUT_COUNT : ZULT_COUNT); ++i)
		{
			int state = QM_ZombieState(mutation, i);
			if (state && state != RULE_FORCED) return true;
		}
		return false;
	}
	if (page == QM_PAGE_UPGRADES || page == QM_PAGE_ZOMBIE_UPGRADES)
	{
		for (int i = 0; i < QM_UPGRADE_COUNT; ++i)
			if (QM_MaxTier(QM_Track(page, i)))
				return true;
		return false;
	}
	qboolean perk = page == QM_PAGE_PERKS;
	if (perk && QM_CountBits(QM_ForcedPerks()) >= QM_PerkLimit())
		return false;
	for (int i = perk ? 0 : 1; i < (perk ? PERK_COUNT : ULT_COUNT); ++i)
	{
		int state = QM_OfferState(perk, i);
		if (state != RULE_DISABLED && state != RULE_FORCED)
			return true;
	}
	return false;
}

/* Both sides prepare both kits. Shortcuts follow the visible tab order. */
static qboolean
QM_TabAvailable(const edict_t *player, int page)
{
	if (page == QM_PAGE_BAGS) return Progress_BagPlayer(player);
	/* Keep the standalone Collection shortcut separate from the full shop. */
	if (player->client->collection_only && !player->deadflag)
		return false;
	if (QM_ZombiePage(page) && !DM_ZombieGear(player, page == QM_PAGE_MUTATIONS))
		return false;
	return QM_PageEnabled(page);
}

qboolean
QM_ShopEnabled(void)
{
	if (!deathmatch->value)
		return true;
	for (int i = 0; i < QM_DM_TABS; ++i)
		if (QM_PageEnabled(QM_DMPage(i)))
			return true;
	return false;
}

/* Everything a player can own has one number, so that a profile can remember
 * the newest purchases. Never change the order: it is in saved files. */
enum { THING_NONE, THING_PERK, THING_ULTIMATE, THING_MUTATION, THING_ZOMBIE_ULTIMATE, THING_UPGRADE };

int
QM_OwnedLevel(const gclient_t *client, int thing)
{
	const dm_loadout_t *kit = &client->loadout;
	int id = thing % 32;
	switch (thing / 32)
	{
		case THING_NONE: return 0;
		case THING_PERK: return id < PERK_COUNT && (kit->owned_perks & (1u << id));
		case THING_ULTIMATE: return id > ULT_NONE && id < ULT_COUNT && (kit->owned_ultimates & (1u << id));
		case THING_MUTATION: return id < MUT_COUNT && (kit->owned_mutations & (1u << id));
		case THING_ZOMBIE_ULTIMATE:
			return id > ZULT_NONE && id < ZULT_COUNT && (kit->owned_zombie_ultimates & (1u << id));
	}
	return id < QM_UPGRADE_COUNT ? client->quartermaster.progress.tier[id] :
		id < QM_TRACK_COUNT ? kit->zombie_tier[id - QM_THICK_SKIN] : 0;
}

static void
QM_ThingName(int thing, int level, char out[48])
{
	const pp_offer_def_t *const offers[] = {NULL, pp_perks, pp_ultimates, pp_mutations, pp_zombie_ultimates};
	int id = thing % 32;
	if (thing / 32 < THING_UPGRADE)
		Q_strlcpy(out, offers[thing / 32][id].name, 48);
	else
		Com_sprintf(out, 48, "%s %s", pp_upgrades[id].name, tier_names[Q_clamp(level, 0, QM_DM_TIERS)]);
}

/* What the shop asks for the next level, or -1 if it does not sell it. */
static int
QM_ThingCost(const gclient_t *client, int thing)
{
	int id = thing % 32, state = RULE_DISABLED, cost = 0;
	int level = QM_OwnedLevel(client, thing);
	switch (thing / 32)
	{
		case THING_NONE:
			return -1;
		case THING_PERK:
			if (id >= PERK_COUNT || !QM_PageEnabled(QM_PAGE_PERKS)) return -1;
			state = QM_OfferState(true, id);
			cost = QM_Price(true, id);
			break;
		case THING_ULTIMATE:
			if (id <= ULT_NONE || id >= ULT_COUNT || !QM_PageEnabled(QM_PAGE_ULTIMATES)) return -1;
			state = QM_OfferState(false, id);
			cost = QM_Price(false, id);
			break;
		case THING_MUTATION:
			if (id >= MUT_COUNT || !QM_PageEnabled(QM_PAGE_MUTATIONS)) return -1;
			state = QM_ZombieState(true, id);
			cost = pp_rules.mutations[id].cost;
			break;
		case THING_ZOMBIE_ULTIMATE:
			if (id <= ZULT_NONE || id >= ZULT_COUNT || !QM_PageEnabled(QM_PAGE_ZOMBIE_ULTIMATES)) return -1;
			state = QM_ZombieState(false, id);
			cost = pp_rules.zombie_ultimates[id].cost;
			break;
		default:
			return id < QM_TRACK_COUNT && level < QM_MaxTier(id) ? QM_UpgradePrice(id, level) : -1;
	}
	return state == RULE_PURCHASABLE && !level ? cost : -1;
}

/* The newest things owned, at most three and then "+n", and the cheapest one
 * still for sale. */
void
QM_ProgressWords(const gclient_t *client, const int recent[2], char *owned, size_t owned_size,
	char *next, size_t next_size, int *cost)
{
	int named = 0, more = 0, cheapest = -1;
	char name[48];
	owned[0] = next[0] = 0;
	*cost = 0;
	for (int i = -2; i < QM_THINGS; ++i)
	{
		int thing = i < 0 ? recent[i + 2] : i;
		int level = QM_OwnedLevel(client, thing);
		if (i < 0 ? i == -1 && thing == recent[0] : thing == recent[0] || thing == recent[1])
			continue;
		if (level && named < 3)
		{
			QM_ThingName(thing, level, name);
			Q_strlcat(owned, va("%s%s", named++ ? "," : "", name), owned_size);
		}
		else if (level)
			more++;
	}
	if (more)
		Q_strlcat(owned, va(",+%d", more), owned_size);
	for (int i = 0; i < QM_THINGS; ++i)
	{
		int price = QM_ThingCost(client, i);
		if (price >= 0 && (cheapest < 0 || price < *cost))
		{
			cheapest = i;
			*cost = price;
		}
	}
	if (cheapest >= 0)
	{
		QM_ThingName(cheapest, QM_OwnedLevel(client, cheapest) + 1, name);
		Q_strlcpy(next, name, next_size);
	}
}

typedef struct
{
	const char *name;
	const char *label;
	const char *portrait;
	int tag;
	int upgrade;
	int base;
	int step;
	int price;
} quartermaster_ammo_t;

/* Ammo sizes come from the same items that are picked up in the field. */
static const quartermaster_ammo_t ammo_stock[] = {
	{"Light Bullets", "Light", "light", AMMO_LIGHT_BULLETS, QM_BANDOLIER, 150, 50, 10},
	{"Heavy Bullets", "Heavy", "heavy", AMMO_BULLETS, QM_BANDOLIER, 200, 50, 25},
	{"Shells", "Shells", "shells", AMMO_SHELLS, QM_BANDOLIER, 50, 10, 40},
	{"Sniper Rounds", "Sniper", "sniper", AMMO_SLUGS, QM_BANDOLIER, 15, 5, 65},
	{"GL Ammo", "40mm", "gl", AMMO_GL_ROUNDS, QM_ORDNANCE, 30, 5, 90},
	{"Grenades", "Grenades", "grenades", AMMO_GRENADES, QM_DEMOLITION, 4, 2, 110},
	{"Proximity Mines", "Mines", "mines", AMMO_PROX_MINES, QM_DEMOLITION, 4, 2, 125},
	{"Rockets", "Rockets", "rockets", AMMO_ROCKETS, QM_ORDNANCE, 30, 3, 180},
	{"Napalm", "Napalm", "napalm", AMMO_CELLS, QM_ORDNANCE, 100, 0, 225},
	{"Mortar Rounds", "Mortar", "mortar", AMMO_MORTAR, QM_ORDNANCE, 6, 1, 300}
};

enum
{
	QM_RESUPPLY_COUNT = 2 + ARRLEN(ammo_stock),
	/* The tab strip has focus. Row zero is already a purchase. */
	QM_BAG_TAB = -1,
	QM_INPUT_UP = 1,
	QM_INPUT_DOWN = 2,
	QM_INPUT_TAB = 4,
	QM_INPUT_SELECT = 8
};

typedef struct
{
	const char *name;
	gitem_t *ammo;
	int current;
	int cap;
	int amount;
	int price;
} quartermaster_refill_t;

qboolean
QM_Campaign(void)
{
	return !deathmatch->value && !Q_strncasecmp(level.mapname, "pp_", 3);
}

qboolean
QM_IsOpen(void)
{
	return level.intermission_state == INTERMISSION_QUARTERMASTER &&
		level.time >= level.intermissiontime;
}

static qboolean
QM_IsPlayer(const edict_t *ent)
{
	if (deathmatch->value)
	{
		return ent->inuse && ent->client && ent->client->pers.connected &&
			!ent->client->resp.spectator;
	}
	return ent->inuse && ent->client && ent->client->pers.connected &&
		(!ent->client->resp.spectator || ent->client->coop_rescue.awaiting_redeploy);
}

static qboolean
QM_InMatchPlayer(const edict_t *ent)
{
	return deathmatch->value && !level.intermissiontime && level.intermission_state == INTERMISSION_WAITING &&
		!(ent->svflags & SVF_BOT) && QM_IsPlayer(ent) && !ent->client->pers.spectator;
}

static qboolean
QM_InMatchShop(const edict_t *ent)
{
	return QM_InMatchPlayer(ent) && QM_ShopEnabled();
}

qboolean
QM_ShopOffersRespawn(const edict_t *ent)
{
	/* Survival always respawns everyone together at the next round. */
	return ent->deadflag && dm_match_mode != MATCH_SURVIVAL;
}

qboolean
QM_CanShopDead(const edict_t *ent)
{
	return ent->deadflag && QM_InMatchShop(ent) &&
		(!QM_ShopOffersRespawn(ent) || !((int)dmflags->value & DF_FORCE_RESPAWN));
}

qboolean
QM_CanShopLive(const edict_t *ent)
{
	return !ent->deadflag && ent->health > 0 && QM_InMatchShop(ent);
}

qboolean
QM_CanCollect(const edict_t *ent)
{
	if (!Progress_BagPlayer(ent)) return false;
	/* Respect the same death-screen restrictions as the gear shop. */
	return ent->deadflag ? QM_CanShopDead(ent) : ent->health > 0 && QM_InMatchPlayer(ent);
}

static qboolean
QM_CanBrowse(const edict_t *ent)
{
	return QM_CanShopDead(ent) || QM_CanShopLive(ent) ||
		(ent->client->quartermaster.page == QM_PAGE_BAGS && QM_CanCollect(ent));
}

int
QM_SprueReward(gclient_t *client, int amount)
{
	if (!deathmatch->value || amount <= 0)
		return amount;

	deathmatch_round_t *round = &client->deathmatch_round;
	int64_t scaled = (int64_t)amount * pp_rules.earning_percent + round->economy_remainder;
	round->economy_remainder = scaled % 100;
	return QM_ApplyBonus(client, QM_LUCKY_SOLDIER, (int)Q_min(scaled / 100, INT_MAX),
		&round->sprue_remainder);
}

void
QM_CreditSprues(edict_t *player, int amount, qboolean discovery)
{
	quartermaster_progress_t *progress = &player->client->quartermaster.progress;
	int *earned = discovery ? &progress->discoveries_earned : &progress->kills_earned;

	amount = QM_SprueReward(player->client, amount);
	if (amount <= 0)
		return;
	amount = Q_min(amount, INT_MAX - progress->sprues);
	progress->sprues += amount;
	*earned += Q_min(amount, INT_MAX - *earned);
	if (player->client->respawn_shop)
	{
		player->client->quartermaster.redraw = true; /* Posthumous frag. */
	}
	PP_Feedback_Sprues(player, amount);
}

qboolean
QM_CollectSprue(edict_t *player, qboolean discovery)
{
	if (!QM_Campaign() || level.intermissiontime || !Coop_IsStanding(player))
	{
		return false;
	}

	QM_CreditSprues(player, 1, discovery);
	return true;
}

void
QM_AwardSprues(int amount, qboolean discovery)
{
	int i;

	if (!QM_Campaign() || level.intermissiontime || amount <= 0)
	{
		return;
	}

	for (i = 1; i <= game.maxclients; ++i)
	{
		edict_t *player = &g_edicts[i];

		if (!QM_IsPlayer(player))
		{
			continue;
		}

		QM_CreditSprues(player, amount, discovery);
		if (discovery)
		{
			gi.cprintf(player, PRINT_HIGH, "Squad found %d Sprues.\n", amount);
		}
	}
}

static int
QM_Tier(const gclient_t *client, int upgrade)
{
	int tier = upgrade >= QM_THICK_SKIN ? client->loadout.zombie_tier[upgrade - QM_THICK_SKIN] :
		client->quartermaster.progress.tier[upgrade];
	return Q_min(tier, QM_MaxTier(upgrade));
}

static int
QM_LifeTier(const gclient_t *client, int upgrade)
{
	return client->gear_deferred ? client->life_tier[upgrade] : QM_Tier(client, upgrade);
}

int
QM_ZombieBonus(const gclient_t *client, int track)
{
	if (dm_match_mode != MATCH_ZOMBIES || !client->deathmatch_round.infected) return 0;
	int tier = DM_LifeLoadout(client)->zombie_tier[track - QM_THICK_SKIN];
	return QM_DMUpgradeBonus(track, Q_min(tier, QM_MaxTier(track)));
}

int
QM_ApplyBonus(const gclient_t *client, int upgrade, int amount, byte *remainder)
{
	if (!deathmatch->value || amount <= 0)
	{
		return amount;
	}

	/* A single grenade or charge tick must benefit even at tier I. */
	int percent = QM_DMUpgradeBonus(upgrade, QM_LifeTier(client, upgrade));
	if (upgrade == QM_FIELD_TRAINING) percent += QM_ZombieBonus(client, QM_PUTREFACTION);
	if (upgrade == QM_LUCKY_SOLDIER) percent += QM_ZombieBonus(client, QM_SCAVENGER);
	int64_t bonus = (int64_t)amount * percent + *remainder;
	*remainder = bonus % 100;
	return (int)Q_min(amount + bonus / 100, INT_MAX);
}

static int
QM_StockCap(const quartermaster_ammo_t *stock, int tier)
{
	return stock->base + tier * stock->step;
}

int
QM_AmmoCap(const gclient_t *client, int ammo_tag)
{
	int i;

	for (i = 0; i < ARRLEN(ammo_stock); ++i)
	{
		const quartermaster_ammo_t *stock = &ammo_stock[i];
		if (stock->tag == ammo_tag)
		{
			if (deathmatch->value)
			{
				int tier = QM_LifeTier(client, QM_BANDOLIER);
				if (ammo_tag == AMMO_GRENADES || ammo_tag == AMMO_PROX_MINES)
				{
					return dm_throwable_cap[tier];
				}
				/* Round to the nearest whole round, including small ammo pools. */
				return stock->base + (stock->base * dm_capacity_percent[tier] + 50) / 100;
			}
			return QM_StockCap(stock, QM_Tier(client, stock->upgrade));
		}
	}

	return 0;
}

int
QM_ArmorCap(const gclient_t *client)
{
	if (!QM_Campaign())
	{
		return 0;
	}

	return QM_STAT_BASE + QM_Tier(client, QM_ARMOR) * QM_STAT_STEP;
}

int
QM_DeathmatchArmorBonus(const gclient_t *client)
{
	return deathmatch->value ? QM_DMUpgradeBonus(QM_ARMOR, QM_LifeTier(client, QM_ARMOR)) : 0;
}

static qboolean
QM_TestLoadoutEnabled(const edict_t *ent)
{
	return deathmatch->value && !(ent->svflags & SVF_BOT) && !ent->client->pers.spectator &&
		Admin_IsLocal(ent) && gi.cvar("sv_test_loadout", "0", CVAR_LATCH)->value &&
		!gi.cvar("sv_dm_profiles", "0", CVAR_NOSET)->value &&
		!strcmp(gi.cvar("sv_ruleset", "standard", 0)->string, "standard");
}

/* Selecting an ultimate cancels the current timed effect and refills the meter.
 * Deployed entities retain their normal lifetime and placement rules. */
void
QM_TestUltimate(edict_t *ent, int id)
{
	qboolean infected = DM_IsZombie(ent);
	int count = infected ? ZULT_COUNT : ULT_COUNT;
	if (!QM_TestLoadoutEnabled(ent) || id < ULT_NONE || id >= count)
	{
		return;
	}
	if (id == ULT_NONE)
	{
		char list[512] = "Select and recharge, then press Q\n";
		for (int i = 1; i < count; i++)
		{
			Q_strlcat(list, va("\nF%d  %s", i,
				QM_UltimateName(i, infected)), sizeof(list));
		}
		gi.centerprintf(ent, "%s", list);
		return;
	}
	gclient_t *client = ent->client;
	if (infected)
	{
		Z_EndUltimate(ent);
		client->loadout.zombie_ultimate = id;
		if (client->gear_deferred) client->life_loadout.zombie_ultimate = id;
	}
	else
	{
		client->loadout.ultimate = id;
		if (client->gear_deferred) client->life_loadout.ultimate = id;
	}
	client->deathmatch_round.ultimate_end = 0;
	client->deathmatch_round.ultimate_charge = DM_CHARGE_FULL;
	gi.centerprintf(ent, "%s ready", QM_UltimateName(id, infected));
}

static void QM_BotHumanShop(edict_t *bot);
static void QM_BotShop(edict_t *bot);

void
QM_ApplyDeathmatchUpgrades(edict_t *ent)
{
	gclient_t *client = ent->client;
	/* A retained bot has just shopped at intermission. In Zombies keep
	 * the opening balance intact until the first infection is decided. */
	qboolean opening = client->resp.enterframe == level.framenum && client->loadout.initialized;
	QM_ApplyLoadout(client);
	if ((ent->svflags & SVF_BOT) && !opening && !level.intermissiontime &&
		!client->deathmatch_round.verifying_navigation && !client->pers.spectator &&
		!client->resp.spectator && (dm_match_mode != MATCH_ZOMBIES || client->deathmatch_round.in_round))
	{
		/* After playing infected, keep saving across survivor spawns.
		 * Before the first infection the human loadout has priority. */
		if (dm_match_mode == MATCH_ZOMBIES &&
			(client->loadout.bot_mutations_started || client->loadout.bot_zombie_ultimates_started))
			QM_BotShop(ent);
		else
			QM_BotHumanShop(ent);
	}
	if (QM_TestLoadoutEnabled(ent))
	{
		dm_loadout_t *kit = &client->loadout;
		kit->owned_perks = kit->perks = (1u << PERK_COUNT) - 1;
		kit->owned_ultimates = (1u << ULT_COUNT) - 2; /* Exclude ULT_NONE. */
		for (int i = 0; i < QM_UPGRADE_COUNT; i++)
		{
			client->quartermaster.progress.tier[i] = QM_DM_TIERS;
		}
		if (dm_match_mode == MATCH_ZOMBIES)
			memset(kit->zombie_tier, QM_DM_TIERS, sizeof(kit->zombie_tier));
		if (kit->ultimate == ULT_NONE)
		{
			kit->ultimate = ULT_RESUPPLY;
			gi.cprintf(ent, PRINT_HIGH, "All perks and upgrades active. "
				"F1-F10 select and recharge. Q activates. F11 lists ultimates.\n");
		}
		client->deathmatch_round.ultimate_charge = DM_CHARGE_FULL;
	}

	int health_bonus = QM_DMUpgradeBonus(QM_HEALTH, QM_Tier(client, QM_HEALTH));
	int armor_bonus = QM_DeathmatchArmorBonus(client);

	ent->max_health = client->pers.max_health += health_bonus;
	ent->health = client->pers.health += health_bonus;
	if (armor_bonus)
		client->pers.inventory[ITEM_INDEX(FindItem("Jacket Armor"))] = armor_bonus;
}

void
QM_SyncCampaignMaxHealth(edict_t *ent, qboolean respawned)
{
	gclient_t *client = ent->client;
	int expected;

	if (!client || deathmatch->value)
	{
		return;
	}

	expected = QM_STAT_BASE + QM_Tier(client, QM_HEALTH) * QM_STAT_STEP;
	if (client->pers.max_health < expected)
	{
		client->pers.max_health = expected;
	}
	if (ent->max_health < expected)
	{
		ent->max_health = expected;
	}
	if (respawned && ent->health < expected)
	{
		ent->health = client->pers.health = expected;
	}
}

void
QM_ClampStock(edict_t *ent)
{
	int i;
	int *inventory = ent->client->pers.inventory;
	int armor;

	if (!QM_Campaign())
	{
		return;
	}

	for (i = 0; i < ARRLEN(ammo_stock); ++i)
	{
		const quartermaster_ammo_t *stock = &ammo_stock[i];
		gitem_t *item = FindItem(stock->name);
		int index = ITEM_INDEX(item);

		inventory[index] = Q_min(inventory[index],
			QM_StockCap(stock, QM_Tier(ent->client, stock->upgrade)));
	}

	armor = ArmorIndex(ent);
	if (armor)
	{
		inventory[armor] = Q_min(inventory[armor], QM_ArmorCap(ent->client));
	}
}

static quartermaster_refill_t
QM_Refill(edict_t *ent, int row)
{
	quartermaster_refill_t refill = {0};
	int bundle = QM_STAT_STEP;
	int price = 15;

	if (row == QM_HEALTH)
	{
		refill.name = "Health";
		refill.current = ent->health;
		refill.cap = ent->max_health;
	}
	else if (row == QM_ARMOR)
	{
		refill.name = "Armor";
		refill.current = QM_ArmorPoints(ent);
		refill.cap = QM_ArmorCap(ent->client);
	}
	else
	{
		const quartermaster_ammo_t *stock = &ammo_stock[row - 2];
		refill.name = stock->name;
		refill.ammo = FindItem(stock->name);
		refill.current = ent->client->pers.inventory[ITEM_INDEX(refill.ammo)];
		refill.cap = QM_AmmoCap(ent->client, stock->tag);
		bundle = refill.ammo->quantity;
		price = stock->price;
	}

	refill.amount = Q_max(0, Q_min(bundle, refill.cap - refill.current));
	refill.price = (price * refill.amount + bundle - 1) / bundle;
	return refill;
}

void
QM_Precache(void)
{
	if (deathmatch->value || QM_Campaign())
		gi.soundindex(DM_ULT_READY_SOUND);
	if (deathmatch->value)
	{
		gi.soundindex(DM_SHOCKWAVE_SOUND);
		PrecacheItem(FindItem("Grenades"));
		PrecacheItem(FindItem("Grappling Hook"));
		gi.modelindex(PP_FIRECRACKER_MODEL);
		gi.modelindex(PP_PARACHUTE_MODEL);
		DM_DeployPrecache();
	}
	if (deathmatch->value || QM_Campaign())
	{
		gi.soundindex(QM_UPGRADE_SOUND);
	}
}

void
G_PlayerSound(edict_t *player, char *sound)
{
	if (!sound || (player->svflags & SVF_BOT))
	{
		return;
	}

	int index = gi.soundindex(sound);

	/* Deliver the cue only to this player, even in split-screen. */
	gi.WriteByte(svc_sound);
	gi.WriteByte(SND_ATTENUATION);
	gi.WriteByte(index);
	gi.WriteByte(ATTN_NONE);
	gi.unicast(player, true);
}

static const char *
QM_SelectUnlock(edict_t *ent, qboolean perk, int id)
{
	quartermaster_t *shop = &ent->client->quartermaster;
	dm_loadout_t *loadout = &ent->client->loadout;
	int state = QM_OfferState(perk, id);
	int cost = QM_Price(perk, id);
	unsigned int *owned = perk ? &loadout->owned_perks : &loadout->owned_ultimates;
	unsigned int bit = 1u << id;

	if (!deathmatch->value || !state)
		return "Unavailable on this server";
	if (state == RULE_FORCED)
		return "Required on this server";
	if (perk ? (loadout->perks & bit) != 0 : loadout->ultimate == id)
	{
		if (perk)
		{
			loadout->perks &= ~bit;
			loadout->preferred_perks &= ~bit;
		}
		else
		{
			loadout->ultimate = ULT_NONE;
			if (loadout->preferred_ultimate == id)
				loadout->preferred_ultimate = ULT_NONE;
			if (!DM_IsZombie(ent) && !ent->client->gear_deferred)
				ent->client->deathmatch_round.ultimate_end = 0;
		}
		return "Unequipped";
	}
	if (perk && QM_CountBits(loadout->perks) >= QM_PerkLimit())
	{
		return "Unequip a perk first";
	}
	qboolean buying = state == RULE_PURCHASABLE && !(*owned & bit);
	if (buying)
	{
		if (shop->progress.sprues < cost)
		{
			return "You need more Sprues";
		}
		shop->progress.sprues -= cost;
		*owned |= bit;
		G_PlayerSound(ent, QM_UPGRADE_SOUND);
	}
	if (perk)
	{
		loadout->perks |= bit;
		if (*owned & bit)
			loadout->preferred_perks |= bit;
	}
	else
	{
		/* A deployed Mounted timer can outlive the player. Do not transfer it. */
		if (!DM_IsZombie(ent) && !ent->client->gear_deferred)
			ent->client->deathmatch_round.ultimate_end = 0;
		loadout->ultimate = id;
		if (*owned & bit)
			loadout->preferred_ultimate = id;
	}
	return buying ? "Unlocked and equipped" : "Equipped";
}

static const char *
QM_SelectZombie(edict_t *player, int page, int id)
{
	if (!deathmatch->value || !QM_TabAvailable(player, page))
		return "Unavailable on this server";

	gclient_t *client = player->client;
	dm_loadout_t *kit = &client->loadout;
	qboolean mutation = page == QM_PAGE_MUTATIONS;
	unsigned bit = 1u << id;
	unsigned *owned = mutation ? &kit->owned_mutations : &kit->owned_zombie_ultimates;
	int state = QM_ZombieState(mutation, id);
	if (!state) return "Unavailable on this server";
	if (state == RULE_FORCED) return "Required on this server";
	int price = PP_OfferRules(&pp_rules, page)[id].cost;
	qboolean buying = state == RULE_PURCHASABLE && !(*owned & bit);
	if (mutation)
	{
		if (kit->mutations & bit)
		{
			kit->mutations &= ~bit;
			kit->preferred_mutations &= ~bit;
			return "Unequipped";
		}
		if (QM_CountBits(kit->mutations) >= pp_rules.mutation_slots)
			return "Unequip a mutation first";
	}
	if (buying)
	{
		int *balance = &client->quartermaster.progress.sprues;
		if (*balance < price)
			return "You need more Sprues";
		*balance -= price;
		*owned |= bit;
		G_PlayerSound(player, QM_UPGRADE_SOUND);
	}
	if (mutation)
	{
		kit->mutations |= bit;
		if (*owned & bit)
		{
			/* A smaller server limit can leave a paid choice inactive.
			 * Only displace it if the permanent loadout is already full. */
			if (QM_CountBits(kit->preferred_mutations | bit) > QM_MUTATION_SLOTS)
				kit->preferred_mutations &= kit->mutations;
			kit->preferred_mutations |= bit;
		}
	}
	else
	{
		if (DM_IsZombie(player) && !client->gear_deferred)
			client->deathmatch_round.ultimate_end = 0;
		if (kit->zombie_ultimate == id)
		{
			kit->zombie_ultimate = ZULT_NONE;
			if (kit->preferred_zombie_ultimate == id) kit->preferred_zombie_ultimate = ZULT_NONE;
			return "Unequipped";
		}
		kit->zombie_ultimate = id;
		if (*owned & bit) kit->preferred_zombie_ultimate = id;
	}
	return buying ? "Unlocked and equipped" : "Equipped";
}

static const char *
QM_BuyUpgrade(edict_t *ent, int upgrade, int *spent)
{
	quartermaster_progress_t *progress = &ent->client->quartermaster.progress;
	int tier = QM_Tier(ent->client, upgrade);

	if (!QM_MaxTier(upgrade))
		return "Unavailable on this server";
	if (tier == QM_MaxTier(upgrade))
	{
		return va("Already at Tier %s", tier_names[tier]);
	}
	if (deathmatch->value && (ent->client->deathmatch_round.upgrades_bought & (1u << upgrade)))
	{
		return upgrade >= QM_THICK_SKIN ? "One tier per match" : "One tier per round";
	}
	if (progress->sprues < QM_UpgradePrice(upgrade, tier))
	{
		return "You need more Sprues";
	}

	*spent = QM_UpgradePrice(upgrade, tier);
	progress->sprues -= *spent;
	if (upgrade >= QM_THICK_SKIN)
		ent->client->loadout.zombie_tier[upgrade - QM_THICK_SKIN]++;
	else
		progress->tier[upgrade]++;
	if (deathmatch->value)
	{
		ent->client->deathmatch_round.upgrades_bought |= 1u << upgrade;
		return ent->client->respawn_shop ? "Equipped next spawn" : "Equipped next round";
	}
	if (upgrade == QM_HEALTH)
	{
		ent->max_health += QM_STAT_STEP;
		ent->health += QM_STAT_STEP;
	}
	else if (upgrade == QM_ARMOR)
	{
		QM_AddArmor(ent, QM_STAT_STEP);
	}
	return "Upgrade equipped";
}

static void
QM_LogBotPurchase(edict_t *bot, const char *name, int cost)
{
	if (gi.cvar("bot_combat_debug", "0", 0)->value)
	{
		gi.dprintf("bot_shop slot=%d purchase=\"%s\" cost=%d balance=%d\n",
			(int)(bot - g_edicts - 1), name, cost, bot->client->quartermaster.progress.sprues);
	}
}

static int
QM_WeakestPerk(unsigned choices)
{
	int weakest = -1;
	for (int i = 0; i < PERK_COUNT; ++i)
		if ((choices & (1u << i)) && (weakest < 0 || pp_perks[i].cost < pp_perks[weakest].cost))
			weakest = i;
	return weakest;
}

/* The interactive shop toggles equipped items. Keep an existing choice
 * and only free a slot once the replacement is within budget. */
static qboolean
QM_BotEquip(edict_t *bot, qboolean perk, int id, unsigned int keep)
{
	dm_loadout_t *kit = &bot->client->loadout;
	int state = QM_OfferState(perk, id);
	if (!state)
		return false;
	unsigned int bit = 1u << id;
	qboolean buying = state == RULE_PURCHASABLE && !((perk ? kit->owned_perks : kit->owned_ultimates) & bit);

	if (perk ? (kit->perks & bit) != 0 : kit->ultimate == id)
	{
		return true;
	}
	if (buying && bot->client->quartermaster.progress.sprues < QM_Price(perk, id))
	{
		return false;
	}
	if (perk && QM_CountBits(kit->perks) >= QM_PerkLimit())
	{
		/* Keep the other favorite and replace the cheapest remaining perk. */
		int replace = QM_WeakestPerk(kit->perks & ~keep & ~QM_ForcedPerks());
		if (replace < 0)
		{
			return false;
		}
		QM_SelectUnlock(bot, true, replace);
	}
	QM_SelectUnlock(bot, perk, id);
	if (buying)
	{
		QM_LogBotPurchase(bot, perk ? pp_perks[id].name : pp_ultimates[id].name, QM_Price(perk, id));
	}
	return true;
}

/* Keep the regular bot's original slot order. Also use it for extra
 * slots and disabled favorites. A temporarily low balance never changes
 * the target. Required offers have already been applied by the server. */
static int
QM_BotSlotChoice(int slot, qboolean perk, unsigned skip)
{
	int count = perk ? PERK_COUNT : ULT_COUNT - 1;
	int start = slot * (perk ? 7 : 3) % count;
	for (int i = 0; i < count; ++i)
	{
		int id = (start + count - i) % count + (perk ? 0 : 1);
		int state = QM_OfferState(perk, id);
		if (state && state != RULE_FORCED && !(skip & (1u << id)))
			return id;
	}
	return -1;
}

static qboolean
QM_BotUpgrade(edict_t *bot, const bot_personality_t *style, qboolean zombie)
{
	gclient_t *client = bot->client;
	qboolean regular = zombie || style->shop.ultimate == ULT_NONE;
	int slot = bot - g_edicts - 1;
	int best = -1, best_rank = INT_MAX, spent = 0;

	/* Regulars level evenly, breaking ties by slot. Specialists favor
	 * their earlier tracks, with each tier costing two priority positions. */
	for (int i = 0; i < QM_UPGRADE_COUNT; ++i)
	{
		int track = regular ? (slot + i) % QM_UPGRADE_COUNT : style->shop.upgrades[i];
		if (zombie)
		{
			track += QM_THICK_SKIN;
			if (track == QM_PUTREFACTION && !DM_ZombieGear(bot, false)) continue;
		}
		int tier = QM_Tier(client, track);
		if (tier == QM_MaxTier(track) || (client->deathmatch_round.upgrades_bought & (1u << track)))
		{
			continue;
		}
		int rank = regular ? tier : 2 * tier + i;
		if (rank < best_rank)
		{
			best = track;
			best_rank = rank;
		}
	}
	if (best >= 0)
	{
		int before = QM_Tier(client, best);
		QM_BuyUpgrade(bot, best, &spent);
		if (QM_Tier(client, best) > before)
		{
			QM_LogBotPurchase(bot, QM_UpgradeName(best), spent);
			return true;
		}
	}
	return false;
}

static void
QM_BotHumanShop(edict_t *bot)
{
	gclient_t *client = bot->client;
	const bot_personality_t *style = BotCombat_Personality(bot);
	const bot_shop_t *plan = &style->shop;
	int slot = bot - g_edicts - 1;
	unsigned keep = QM_ForcedPerks();
	int slots = QM_PerkLimit() - QM_CountBits(keep);
	int perks[PERK_COUNT], count = 0;

	/* Rebuild the desired kit on each visit so a roster change can
	 * replace old gear, even if the new favorites cost less. */
	if (plan->ultimate)
	{
		for (int i = 0; i < DM_MAX_PERKS && count < slots; ++i)
		{
			int id = plan->perks[i];
			if (!QM_OfferState(true, id) || (keep & (1u << id)))
				continue;
			perks[count++] = id;
			keep |= 1u << id;
		}
	}
	while (count < slots)
	{
		int id = QM_BotSlotChoice(slot, true, keep);
		if (id < 0) break;
		perks[count++] = id;
		keep |= 1u << id;
	}
	int ult = QM_OfferState(false, plan->ultimate) ? plan->ultimate :
		QM_BotSlotChoice(slot, false, 0);

	/* Get a useful perk first. The second favorite may be cheaper.
	 * Save for the target ultimate without buying interim replacements. */
	qboolean primary = !count || QM_BotEquip(bot, true, perks[0], keep);
	if (!primary && count > 1)
		QM_BotEquip(bot, true, perks[1], keep);
	qboolean ultimate = ult < 0 || QM_BotEquip(bot, false, ult, 0);

	/* Allow one early tier while saving, even if a preferred track is
	 * disabled. Further tiers wait until the kit is complete. */
	int track = 0;
	while (track < QM_UPGRADE_COUNT && !QM_Tier(client, track))
		track++;
	if (track == QM_UPGRADE_COUNT)
		QM_BotUpgrade(bot, style, false);
	if (!primary || !ultimate) return;
	for (int i = 1; i < count; ++i)
		if (!QM_BotEquip(bot, true, perks[i], keep)) return;

	while (QM_BotUpgrade(bot, style, false))
	{
		/* One tier per track per round, including previous lives. */
	}
}

/* Specialists inherit their base personality's favorites. Regulars and
 * bots with a disabled favorite choose by slot, independent of the wallet. */
static int
QM_BotZombieChoice(edict_t *bot, int page, unsigned mask, int favorite)
{
	if (!QM_TabAvailable(bot, page)) return -1;
	qboolean mutation = page == QM_PAGE_MUTATIONS;
	int ids[MUT_COUNT + ZULT_COUNT], count = 0;
	for (int i = mutation ? 0 : 1; i < (mutation ? MUT_COUNT : ZULT_COUNT); ++i)
	{
		int state = QM_ZombieState(mutation, i);
		if (!state || state == RULE_FORCED || !(mask & (1u << i))) continue;
		if (i == favorite) return i;
		ids[count++] = i;
	}
	return count ? ids[(bot - g_edicts - 1) % count] : -1;
}

/* Keep the current item until its replacement is affordable. The shop
 * toggles owned items, so never select an already equipped favorite. */
static qboolean
QM_BotZombieEquip(edict_t *bot, int page, int id, unsigned keep, int budget)
{
	if (id < 0) return true;
	dm_loadout_t *kit = &bot->client->loadout;
	qboolean mutation = page == QM_PAGE_MUTATIONS;
	unsigned bit = 1u << id;
	if (mutation ? (kit->mutations & bit) != 0 : kit->zombie_ultimate == id)
		return true;
	unsigned owned = mutation ? kit->owned_mutations : kit->owned_zombie_ultimates;
	const pp_offer_t *offer = &PP_OfferRules(&pp_rules, page)[id];
	qboolean buying = offer->state == RULE_PURCHASABLE && !(owned & bit);
	if (buying && offer->cost > budget) return false;
	if (mutation && QM_CountBits(kit->mutations) >= pp_rules.mutation_slots)
	{
		unsigned replace = kit->mutations & ~keep;
		if (!replace) return false;
		for (int i = 0; i < MUT_COUNT; ++i)
			if (replace & (1u << i))
			{
				QM_SelectZombie(bot, page, i);
				break;
			}
	}
	QM_SelectZombie(bot, page, id);
	if (mutation ? !(kit->mutations & bit) : kit->zombie_ultimate != id)
		return false;
	if (buying)
		QM_LogBotPurchase(bot, PP_OfferCatalog(page)[id].name, offer->cost);
	return true;
}

qboolean
QM_BotZombieShop(edict_t *bot, qboolean spawning)
{
	const unsigned mobility = (1u << MUT_LEAP) | (1u << MUT_CLAWED_FEET) | (1u << MUT_TENTACLES);
	dm_loadout_t *kit = &bot->client->loadout;
	const bot_personality_t *style = BotCombat_Personality(bot);
	const bot_shop_t *plan = &style->shop;
	unsigned keep = QM_ForcedMutations();
	qboolean opening_ult = false, opening_mutation = false;

	/* Honor server grants through the first eligible infected spawn,
	 * including any shopping visits made as a survivor beforehand. */
	if (!kit->bot_mutations_started && DM_ZombieGear(bot, true))
	{
		kit->bot_mutations_started = spawning;
		for (int i = 0; i < MUT_COUNT; ++i)
			if ((kit->mutations & (1u << i)) && QM_ZombieState(true, i) == RULE_EQUIPPED)
			{
				keep |= 1u << i;
				opening_mutation = true;
			}
	}
	if (!kit->bot_zombie_ultimates_started && DM_ZombieGear(bot, false))
	{
		kit->bot_zombie_ultimates_started = spawning;
		opening_ult = kit->zombie_ultimate && QM_ZombieState(false, kit->zombie_ultimate) == RULE_EQUIPPED;
	}

	int ult = opening_ult ? -1 :
		QM_BotZombieChoice(bot, QM_PAGE_ZOMBIE_ULTIMATES, ~0u, plan->zombie_ultimate);
	int *wallet = &bot->client->quartermaster.progress.sprues;
	qboolean ready = QM_BotZombieEquip(bot, QM_PAGE_ZOMBIE_ULTIMATES, ult, 0, *wallet);
	int targets[QM_MUTATION_SLOTS], count = 0;
	while (QM_CountBits(keep) < pp_rules.mutation_slots)
	{
		/* Pair movement with a second ability. If a host only offers one
		 * category, use any remaining choice to fill the open slot. */
		int category = (keep & mobility) ? 1 : 0;
		int favorite = plan->zombie_ultimate ? plan->mutations[category] : -1;
		unsigned choices = category ? ~mobility : mobility;
		int id = QM_BotZombieChoice(bot, QM_PAGE_MUTATIONS, choices & ~keep, favorite);
		if (id < 0)
			id = QM_BotZombieChoice(bot, QM_PAGE_MUTATIONS, ~keep,
				plan->zombie_ultimate ? plan->mutations[1 - category] : -1);
		if (id < 0) break;
		targets[count++] = id;
		keep |= 1u << id;
	}

	/* Allow one inexpensive favorite while saving for the ultimate.
	 * Free and previously owned options never need a reservation. */
	qboolean complete = ready;
	for (int i = 0; i < count; ++i)
	{
		int budget = ready ? *wallet : kit->mutations ? 0 : Q_min(*wallet, 50);
		if (!QM_BotZombieEquip(bot, QM_PAGE_MUTATIONS, targets[i], keep, budget))
			complete = false;
	}
	/* Leave funds for the preferred kit when a server grant temporarily
	 * fills a slot. Only spend the surplus on infected spawns. */
	if (complete && spawning && !opening_ult && !opening_mutation && DM_ZombieGear(bot, true))
	{
		while (QM_BotUpgrade(bot, style, true))
		{
			/* The per-track purchase limit also applies to free tiers. */
		}
	}
	return complete;
}

static void
QM_BotShop(edict_t *bot)
{
	if (dm_match_mode == MATCH_ZOMBIES && (!QM_BotZombieShop(bot, false) || DM_IsZombie(bot)))
		return;
	QM_BotHumanShop(bot);
}

static const char *
QM_BuyRefill(edict_t *ent, int row)
{
	quartermaster_progress_t *progress = &ent->client->quartermaster.progress;
	quartermaster_refill_t refill = QM_Refill(ent, row);

	if (!refill.amount)
	{
		return "Already full";
	}
	if (progress->sprues < refill.price)
	{
		return "You need more Sprues";
	}

	if (refill.ammo)
	{
		if (!Add_Ammo(ent, refill.ammo, refill.amount))
		{
			return "Already full";
		}
	}
	else if (row == QM_HEALTH)
	{
		ent->health += refill.amount;
	}
	else
	{
		QM_AddArmor(ent, refill.amount);
	}

	progress->sprues -= refill.price;
	if (refill.ammo)
	{
		G_PlayerSound(ent, refill.ammo->pickup_sound);
	}
	return "Resupply received";
}

/* SpawnEntities rebuilds this catalog from the mission even on a save load. */
static byte mission_weapons[MAX_ITEMS];

void
QM_ClearMapWeapons(void)
{
	memset(mission_weapons, 0, sizeof(mission_weapons));
}

void
QM_RecordMapWeapon(const gitem_t *item)
{
	if (QM_Campaign() && (item->flags & IT_WEAPON) && item->pickup)
	{
		mission_weapons[ITEM_INDEX(item)] = true;
	}
}

static int
QM_WeaponOffers(const edict_t *ent, gitem_t **offers)
{
	int count = 0;

	for (int i = 1; i < game.num_items; i++)
	{
		if (mission_weapons[i] && ent->client->pers.inventory[i] <= 0)
		{
			offers[count++] = GetItemByIndex(i);
		}
	}
	return count;
}

static int
QM_WeaponPrice(const gitem_t *weapon)
{
	switch (weapon->weapmodel)
	{
		case WEAP_SHOTGUN:
		case WEAP_SMG:
		case WEAP_KNIFE:
			return 175;
		case WEAP_SUPERSHOTGUN:
		case WEAP_MACHINEGUN:
			return 200;
		case WEAP_GRENADELAUNCHER:
		case WEAP_ROCKETLAUNCHER:
		case WEAP_HYPERBLASTER:
		case WEAP_BFG:
			return 250;
		default:
			return 225;
	}
}

static int
QM_WeaponAmmo(const edict_t *ent, const gitem_t *ammo)
{
	if (!ammo)
	{
		return 0;
	}
	return Q_clamp(QM_AmmoCap(ent->client, ammo->tag) -
		ent->client->pers.inventory[ITEM_INDEX(ammo)], 0, ammo->quantity);
}

static const char *
QM_BuyWeapon(edict_t *ent, gitem_t *weapon)
{
	quartermaster_progress_t *progress = &ent->client->quartermaster.progress;
	int price = QM_WeaponPrice(weapon);
	gitem_t *ammo = FindItem(weapon->ammo);
	int amount = QM_WeaponAmmo(ent, ammo);

	if (progress->sprues < price)
	{
		return "Need more Sprues";
	}

	ent->client->pers.inventory[ITEM_INDEX(weapon)] = 1;
	progress->sprues -= price;
	if (amount)
	{
		Add_Ammo(ent, ammo, amount);
	}
	G_PlayerSound(ent, weapon->pickup_sound);
	return va("%s acquired", weapon->pickup_name);
}

static int
QM_ResupplyRows(const edict_t *ent, int *refills)
{
	qboolean available[ARRLEN(ammo_stock)] = {0};
	int rows = 2;

	refills[0] = QM_HEALTH;
	refills[1] = QM_ARMOR;

	for (int i = 1; i < game.num_items; i++)
	{
		if (ent->client->pers.inventory[i] > 0)
		{
			const gitem_t *weapon = GetItemByIndex(i);

			if ((weapon->flags & IT_WEAPON) && weapon->ammo)
			{
				for (int n = 0; n < ARRLEN(ammo_stock); n++)
				{
					if (!Q_stricmp(weapon->ammo, ammo_stock[n].name))
					{
						available[n] = true;
						break;
					}
				}
			}
		}
	}

	for (int i = 0; i < ARRLEN(ammo_stock); i++)
	{
		/* Throwables can be used with any loadout. */
		if (available[i] || ammo_stock[i].upgrade == QM_DEMOLITION)
		{
			refills[rows++] = i + 2;
		}
	}
	return rows;
}

/* A shop row is never a persistent ID. A player may browse or buy a rank
 * with full slots, then explicitly select which perk to replace. */
static const byte campaign_perks[] = {
	CP_CRACKSHOT, CP_MEDIC, CP_SALVAGE, CP_SCAVENGER, CP_DIVER, CP_THERMAL
};
static const byte campaign_ultimates[] = {ULT_HARD_SHELL, ULT_MEDIC};
static const int campaign_prices[] = {50, 75, 125};
static const struct {
	const char *name, *effect[4];
} campaign_perk[CP_COUNT] = {
	[CP_CRACKSHOT] = {"Crackshot", {"Base spread", "-10% gun spread", "-20% gun spread", "-30% gun spread"}},
	[CP_MEDIC] = {"Field Medic", {"Base healing", "+20% health pickups", "+40% health pickups", "+60% health pickups"}},
	[CP_SALVAGE] = {"Salvage", {"No armor per kill", "+1 armor per kill", "+2 armor per kill", "+3 armor per kill"}},
	[CP_SCAVENGER] = {"Scavenger", {"Base ammo", "+20% bullets and shells", "+40% bullets and shells", "+60% bullets and shells"}},
	[CP_DIVER] = {"Combat Diver", {"12s underwater", "24s underwater", "36s underwater", "Unlimited air underwater"}},
	[CP_THERMAL] = {"Thermal Vision", {"No thermal sight", "Aim to scan 256 units", "Aim to scan 384 units", "Aim to scan 512 units"}}
};

static int
QM_PerkSlot(const campaign_progress_t *kit, int id)
{
	for (int i = 0; i < kit->slots; ++i)
		if (kit->equipped[i] == id)
			return i;
	return -1;
}

/* Negative values are menu actions. Nonnegative values identify the exact
 * equipped slot. Both the preview and the transaction use this list. */
enum { QM_BUY_RANK = -2, QM_BACK = -1, QM_ACTIONS = CP_SLOTS + 2 };

static int
QM_PerkActions(const gclient_t *client, int *actions)
{
	const campaign_progress_t *kit = &client->campaign;
	int id = client->qm_perk, count = 0;
	if (kit->rank[id])
	{
		int slot = QM_PerkSlot(kit, id);
		if (slot < 0) slot = QM_PerkSlot(kit, CP_NONE);
		if (slot >= 0)
			actions[count++] = slot;
		else
			for (int i = 0; i < kit->slots; ++i)
				actions[count++] = i;
	}
	if (kit->rank[id] < ARRLEN(campaign_prices))
		actions[count++] = QM_BUY_RANK;
	actions[count++] = QM_BACK;
	return count;
}

static void
QM_BackToPerks(gclient_t *client)
{
	for (int i = 0; i < ARRLEN(campaign_perks); ++i)
		if (campaign_perks[i] == client->qm_perk)
			client->quartermaster.row = i;
	client->qm_perk = CP_NONE;
	client->quartermaster.redraw = true;
}

static const char *
QM_SelectCampaign(edict_t *ent)
{
	gclient_t *client = ent->client;
	quartermaster_t *shop = &client->quartermaster;
	campaign_progress_t *kit = &client->campaign;
	int row = shop->row;
	if (!QM_Campaign() || !QM_IsPlayer(ent) || !kit->slots || kit->slots > CP_SLOTS)
		return "Unavailable";
	if (shop->page == QM_PAGE_CAMPAIGN_ULTIMATES)
	{
		int id = campaign_ultimates[row];
		kit->ultimate = kit->ultimate == id ? ULT_NONE : id;
		return kit->ultimate == id ? "Ultimate equipped" : "Ultimate removed";
	}
	if (!client->qm_perk)
	{
		client->qm_perk = campaign_perks[row];
		client->qm_rank = kit->rank[client->qm_perk];
		shop->row = 0;
		return "";
	}
	int id = client->qm_perk, rank = kit->rank[id], actions[QM_ACTIONS];
	if (rank != client->qm_rank || row >= QM_PerkActions(client, actions))
	{
		QM_BackToPerks(client);
		return "Rank changed. Select again.";
	}
	int action = actions[row];
	if (action == QM_BUY_RANK)
	{
		int cost = campaign_prices[rank];
		if (shop->progress.sprues < cost)
			return "Need more Sprues";
		shop->progress.sprues -= cost;
		kit->rank[id]++;
		G_PlayerSound(ent, QM_UPGRADE_SOUND);
		QM_BackToPerks(client);
		return va("%s %s acquired", campaign_perk[id].name, tier_names[rank + 1]);
	}
	QM_BackToPerks(client);
	if (action == QM_BACK) return "";
	kit->equipped[action] = kit->equipped[action] == id ? CP_NONE : id;
	return kit->equipped[action] == id ? "Perk equipped" : "Perk removed";
}

static int
QM_ShopRows(const edict_t *ent, gitem_t **offers, int *refills)
{
	qm_page_t page = ent->client->quartermaster.page;
	int unlocks = QM_UnlockRows(page);
	if (unlocks)
		return unlocks;
	switch (page)
	{
		case QM_PAGE_CAMPAIGN_PERKS:
		{
			int actions[QM_ACTIONS];
			return ent->client->qm_perk ? QM_PerkActions(ent->client, actions) : ARRLEN(campaign_perks);
		}
		case QM_PAGE_CAMPAIGN_ULTIMATES:
			return ARRLEN(campaign_ultimates);
		case QM_PAGE_BAGS:
			return BAG_DONE;
		case QM_PAGE_WEAPONS:
			return QM_WeaponOffers(ent, offers);
		case QM_PAGE_RESUPPLY:
			return QM_ResupplyRows(ent, refills);
		default:
			return QM_UPGRADE_COUNT;
	}
}

static void
QM_LayoutLine(char *layout, int y, const char *line, qboolean highlight)
{
	char command[96];

	Com_sprintf(command, sizeof(command), "yv %d %s \"%s\" ",
		y, highlight ? "string2" : "string", line);
	Q_strlcat(layout, command, 1024);
}

static void
QM_CampaignLayout(const gclient_t *client, char *layout, int focus, int rows)
{
	const campaign_progress_t *kit = &client->campaign;
	const quartermaster_t *shop = &client->quartermaster;
	qboolean ultimate = shop->page == QM_PAGE_CAMPAIGN_ULTIMATES;
	int actions[QM_ACTIONS], selected = client->qm_perk;
	if (ultimate)
		QM_LayoutLine(layout, 61, va("ULTIMATES       %d%% charged", kit->charge), true);
	else if (selected)
	{
		QM_PerkActions(client, actions);
		QM_LayoutLine(layout, 61, campaign_perk[selected].name, true);
	}
	else
	{
		int used = 0;
		for (int i = 0; i < kit->slots; ++i)
			used += kit->equipped[i] != CP_NONE;
		QM_LayoutLine(layout, 61, va("PERKS %d/%d       RANK         COST", used, kit->slots), true);
	}
	for (int i = 0; i < rows; ++i)
	{
		char line[42];
		char marker = focus == i ? '>' : ' ';
		if (ultimate)
		{
			int id = campaign_ultimates[i];
			Com_sprintf(line, sizeof(line), "%c %-16s %s", marker,
				QM_UltimateName(id, false), kit->ultimate == id ? "EQUIPPED" : "FREE");
		}
		else if (selected)
		{
			int action = actions[i], rank = kit->rank[selected];
			const char *label;
			if (action == QM_BACK)
				label = "Back";
			else if (action == QM_BUY_RANK)
				label = va("%s rank %s   %d Sprues", rank ? "Upgrade to" : "Buy",
					tier_names[rank + 1], campaign_prices[rank]);
			else if (kit->equipped[action] == selected)
				label = "Remove";
			else if (!kit->equipped[action])
				label = "Equip";
			else
				label = va("Replace %s", campaign_perk[kit->equipped[action]].name);
			Com_sprintf(line, sizeof(line), "%c %s", marker, label);
		}
		else
		{
			int id = campaign_perks[i], rank = kit->rank[id];
			const char *price = rank == ARRLEN(campaign_prices) ? "MAX" :
				va("%d", campaign_prices[rank]);
			Com_sprintf(line, sizeof(line), "%c %-14s %-3s %-8s %3s", marker,
				campaign_perk[id].name, rank ? tier_names[rank] : "-",
				QM_PerkSlot(kit, id) >= 0 ? "EQUIPPED" : rank ? "OWNED" : "", price);
		}
		QM_LayoutLine(layout, 78 + i * 10, line, focus == i);
	}
	if (focus >= rows) return;
	if (ultimate)
	{
		int id = campaign_ultimates[focus];
		QM_LayoutLine(layout, 155, id == ULT_HARD_SHELL ? "40% less enemy damage for 12s" :
			"Heal squad in sight 5 HP/s for 12s", false);
		QM_LayoutLine(layout, 167, kit->ultimate == id ? "Select to remove" : "Select to equip", false);
		Q_strlcat(layout, va("qmcard %d \"%s\" ", id, QM_UltimateName(id, false)), 1024);
	}
	else
	{
		int id = selected ? selected : campaign_perks[focus], rank = kit->rank[id];
		QM_LayoutLine(layout, 155, va("Now   %s", campaign_perk[id].effect[rank]), false);
		QM_LayoutLine(layout, 167, rank == ARRLEN(campaign_prices) ? "Maximum rank" :
			va("Next  %s", campaign_perk[id].effect[rank + 1]), false);
		Q_strlcat(layout, va("qmcard %d \"%s\" ", id, campaign_perk[id].name), 1024);
	}
}

static void
QM_UpgradePreview(edict_t *ent, char *layout, int upgrade)
{
	int tier = QM_Tier(ent->client, upgrade);
	qboolean maxed = tier == QM_MaxTier(upgrade);
	int i, shown = 0;
	char line[40] = "";

	if (deathmatch->value)
	{
		const char *label = dm_upgrades[upgrade].label;
		const char *detail = dm_upgrades[upgrade].detail;
		int base = upgrade == QM_HEALTH ? DM_StartingHealth() :
			upgrade == QM_THICK_SKIN ? DM_ModeValue(MR_ZOMBIE_HEALTH) :
			upgrade == QM_SHARP_CLAWS ? DM_ModeValue(MR_ZOMBIE_CLAWS) : 0;
		int next_tier = maxed ? tier : tier + 1;
		int value = base + QM_DMUpgradeBonus(upgrade, tier);
		int next = base + QM_DMUpgradeBonus(upgrade, next_tier);

		if (upgrade == QM_BANDOLIER)
		{
			Com_sprintf(line, sizeof(line), "Ammo cap +%d%%  Grenades/mines %d", dm_capacity_percent[next_tier],
				dm_throwable_cap[next_tier]);
			detail = line;
		}
		if (detail)
		{
			QM_LayoutLine(layout, 155, maxed ? va("%s   +%d%%", label, value) :
				va("%s   +%d%% -> +%d%%", label, value, next), false);
			QM_LayoutLine(layout, 167, detail, false);
		}
		else
		{
			QM_LayoutLine(layout, 155, maxed ? va("%s   %d", label, value) :
				va("%s   %d -> %d", label, value, next), false);
		}
		return;
	}

	if (upgrade == QM_HEALTH || upgrade == QM_ARMOR)
	{
		int cap = upgrade == QM_HEALTH ? ent->max_health : QM_ArmorCap(ent->client);
		if (maxed)
		{
			QM_LayoutLine(layout, 155, va("Capacity   %d", cap), false);
		}
		else
		{
			QM_LayoutLine(layout, 155, va("Capacity   %d -> %d", cap, cap + QM_STAT_STEP),
				false);
			QM_LayoutLine(layout, 167, va("+%d %s on purchase", QM_STAT_STEP,
				upgrade == QM_HEALTH ? "health" : "armor"), false);
		}
		return;
	}

	for (i = 0; i < ARRLEN(ammo_stock); ++i)
	{
		const quartermaster_ammo_t *stock = &ammo_stock[i];
		char change[24];

		if (stock->upgrade != upgrade || !stock->step)
		{
			continue;
		}

		if (maxed)
		{
			Com_sprintf(change, sizeof(change), "%s %d", stock->label, QM_StockCap(stock, tier));
		}
		else
		{
			Com_sprintf(change, sizeof(change), "%s %d>%d", stock->label,
				QM_StockCap(stock, tier), QM_StockCap(stock, tier + 1));
		}
		if (shown % 2)
		{
			Q_strlcat(line, "   ", sizeof(line));
		}
		Q_strlcat(line, change, sizeof(line));
		if (shown++ % 2)
		{
			QM_LayoutLine(layout, 155 + (shown - 2) / 2 * 12, line, false);
			line[0] = '\0';
		}
	}

	if (line[0])
	{
		QM_LayoutLine(layout, 155 + shown / 2 * 12, line, false);
	}
}

enum { QM_SCORE_ROWS = 12 };

static void
QM_SendScores(edict_t *ent)
{
	quartermaster_t *shop = &ent->client->quartermaster;
	edict_t *sorted[MAX_CLIENTS];
	int count = 0;
	for (int i = 1; i <= game.maxclients; ++i)
	{
		edict_t *p = &g_edicts[i];
		if (!QM_IsPlayer(p)) continue;
		int j = count++;
		while (j && sorted[j-1]->client->resp.score < p->client->resp.score)
		{
			sorted[j] = sorted[j-1];
			--j;
		}
		sorted[j] = p;
	}
	int pages = Q_max(1, (count + QM_SCORE_ROWS - 1) / QM_SCORE_ROWS);
	shop->score_page %= pages;
	int first = shop->score_page * QM_SCORE_ROWS;
	char layout[1024];
	Q_strlcpy(layout, "quartermaster qmscores xv 16 ", sizeof(layout));
	QM_LayoutLine(layout, 15, va("SCORES   %d/%d READY   %d Sprues",
		shop->ready_count, count, shop->progress.sprues), true);
	QM_LayoutLine(layout, 34, " #  PLAYER             SCORE  STATUS", false);
	for (int i = first; i < count && i < first + QM_SCORE_ROWS; ++i)
	{
		edict_t *p = sorted[i];
		char name[16];
		Q_strlcpy(name, p->client->pers.netname, sizeof(name));
		for (char *c = name; *c; ++c)
			if (*c < ' ' || *c > '~' || *c == '"') *c = '?';
		qboolean ready = (p->svflags & SVF_BOT) || p->client->quartermaster.ready;
		QM_LayoutLine(layout, 49 + 12 * (i - first), va("%3d %-15s %7d   %s",
			i + 1, name, p->client->resp.score, ready ? "READY" : "SHOP"), p == ent);
	}
	if (pages > 1)
		QM_LayoutLine(layout, 197, va("UP/DOWN   PAGE %d OF %d", shop->score_page + 1, pages), false);
	else if (deathmatch->value)
	{
		float end = level.intermissiontime + DM_AWARDS_DURATION + DM_SHOP_DURATION;
		if (level.dm_ready_until) end = Q_min(end, level.dm_ready_until);
		QM_LayoutLine(layout, 197, va("Next match in %ds", (int)ceilf(end - level.time)), false);
	}
	QM_LayoutLine(layout, 216, "A/RT SELECT   UNREADY", true);
	if (deathmatch->value) Q_strlcat(layout, "qmdm ", sizeof(layout));
	gi.WriteByte(svc_layout);
	gi.WriteString(layout);
	gi.unicast(ent, true);
}

static void
QM_SendLayout(edict_t *ent, int upgrade_cost)
{
	const quartermaster_t *shop = &ent->client->quartermaster;
	if (shop->ready && QM_IsOpen() && !ent->client->respawn_shop)
	{
		QM_SendScores(ent);
		return;
	}
	qboolean bag_tab = shop->page == QM_PAGE_BAGS;
	if (bag_tab && shop->row != QM_BAG_TAB)
	{
		Progress_BagLayout(ent, (int)ceilf(level.intermissiontime + DM_AWARDS_DURATION +
			DM_SHOP_DURATION - level.time));
		return;
	}
	const quartermaster_progress_t *progress = &shop->progress;
	char layout[1024];
	gitem_t *offers[MAX_ITEMS];
	int refills[QM_RESUPPLY_COUNT];
	int rows = QM_ShopRows(ent, offers, refills);
	qboolean locker = ent->client->base.mode == BASE_LOCKER;
	qboolean respawning = ent->client->respawn_shop;
	qboolean live = respawning && !QM_ShopOffersRespawn(ent);
	qboolean weapons = shop->page == QM_PAGE_WEAPONS;
	qboolean resupply = shop->page == QM_PAGE_RESUPPLY;
	qboolean campaign_kit = shop->page == QM_PAGE_CAMPAIGN_PERKS ||
		shop->page == QM_PAGE_CAMPAIGN_ULTIMATES;
	qboolean perk = shop->page == QM_PAGE_PERKS;
	qboolean zombie = QM_ZombiePage(shop->page);
	qboolean mutation = shop->page == QM_PAGE_MUTATIONS;
	qboolean unlocks = QM_UnlockRows(shop->page) != 0;
	const dm_loadout_t *loadout = &ent->client->loadout;
	int focus = Q_clamp(shop->row, 0, rows);
	int first = weapons ? Q_clamp(focus - QM_WEAPON_VISIBLE_ROWS + 1, 0,
		Q_max(0, rows - QM_WEAPON_VISIBLE_ROWS)) : 0;
	int last = weapons ? Q_min(rows, first + QM_WEAPON_VISIBLE_ROWS) : rows;
	qboolean has_unaffordable = false;
	int page_mask = 0;
	int i;

	/* The themed client uses the page and equipped tiers to decorate the
	 * standard layout. Older clients skip these tokens and draw the strings. */
	if (bag_tab)
	{
		Q_strlcpy(layout, "quartermaster qmbagtab xv 16 ", sizeof(layout));
	}
	else if (campaign_kit)
	{
		Com_sprintf(layout, sizeof(layout), "quartermaster %s xv 16 ",
			shop->page == QM_PAGE_CAMPAIGN_PERKS ? "qmcapperks" : "qmcapults");
	}
	else if (unlocks)
	{
		Com_sprintf(layout, sizeof(layout), "quartermaster %s xv 16 ",
			zombie ? (mutation ? "qmmuts" : "qmzults") : perk ? "qmperks" : "qmults");
	}
	else if (weapons)
	{
		Com_sprintf(layout, sizeof(layout), "quartermaster qmweap %s xv 16 ",
			focus < rows ? offers[focus]->classname : "-");
	}
	else if (resupply)
	{
		Q_strlcpy(layout, "quartermaster qmres xv 16 ", sizeof(layout));
	}
	else
	{
		char tiers[QM_UPGRADE_COUNT + 1];

		for (i = 0; i < QM_UPGRADE_COUNT; i++)
		{
			tiers[i] = '0' + QM_Tier(ent->client, QM_Track(shop->page, i));
		}
		tiers[i] = '\0';
		Com_sprintf(layout, sizeof(layout), "quartermaster %s %s xv 16 ",
			shop->page == QM_PAGE_ZOMBIE_UPGRADES ? "qmzup" : "qmup", tiers);
	}

	QM_LayoutLine(layout, 16, locker ? "BARRACKS / QUARTERMASTER" :
		live ? (dm_match_mode == MATCH_ZOMBIES ? "ZOMBIES / QUARTERMASTER" : "FIELD / QUARTERMASTER") :
		respawning ? "RESPAWN / QUARTERMASTER" :
		deathmatch->value ? "MATCH COMPLETE / QUARTERMASTER" :
		"MISSION COMPLETE / QUARTERMASTER", true);
	QM_LayoutLine(layout, 32, va("%d Sprues", progress->sprues), true);
	if (deathmatch->value)
	{
		int seconds = (int)ceilf(level.intermissiontime + DM_AWARDS_DURATION +
			DM_SHOP_DURATION - level.time);
		static const char *const labels[] = {"PERKS", "ULTIMATES", "UPGRADES", "MUTATIONS", "Z-ULTS", "BAGS", "Z-GEAR"};
		static const char *const short_labels[] = {"PERKS", "ULTS", "GEAR", "MUTATE", "Z-ULTS", "BAGS", "Z-GEAR"};
		char tabs[48] = "";
		for (i = 0; i < QM_DM_TABS; ++i)
		{
			if (!QM_TabAvailable(ent, QM_DMPage(i)))
				continue;
			page_mask |= 1 << i;
			if (*tabs)
				Q_strlcat(tabs, " ", sizeof(tabs));
			const char *label = dm_match_mode == MATCH_ZOMBIES ? short_labels[i] : labels[i];
			Q_strlcat(tabs, shop->page == QM_DMPage(i) ? va("[%s]", label) : label, sizeof(tabs));
		}

		const char *notice = "Changes apply on your next spawn";
		if (bag_tab)
			notice = "Browse your collection";
		else if (shop->page == QM_PAGE_ZOMBIE_UPGRADES)
			notice = "Applies on your next zombie spawn";
		else if (dm_match_mode == MATCH_ZOMBIES && unlocks)
			notice = zombie ? "Applies on your next zombie spawn" : "Applies on your next human spawn";
		QM_LayoutLine(layout, 44, respawning ? notice : va("Next round in %ds", seconds), false);
		QM_LayoutLine(layout, 61, tabs, true);
	}
	else if (campaign_kit)
	{
		QM_CampaignLayout(ent->client, layout, focus, rows);
	}
	else if (weapons)
	{
		QM_LayoutLine(layout, 61, rows > QM_WEAPON_VISIBLE_ROWS ?
			va("WEAPONS %d-%d/%d", first + 1, last, rows) : "WEAPONS", true);
	}
	else
	{
		QM_LayoutLine(layout, 61, resupply ? "Upgrades [RESUPPLY] Weapons" :
			"[UPGRADES] Resupply Weapons", true);
	}
	if (!deathmatch->value)
	{
		QM_LayoutLine(layout, 44, va("Earned %d combat + %d found",
			progress->kills_earned, progress->discoveries_earned), false);
	}

	for (i = first; !campaign_kit && !bag_tab && i < last; ++i)
	{
		char line[42];
		char marker = focus == i ? '>' : ' ';
		int price = 0;
		if (!QM_RowEnabled(shop->page, i))
			continue;

		if (zombie)
		{
			int id = mutation ? i : QM_ZombieUltimateForRow(i);
			const char *name = PP_OfferCatalog(shop->page)[id].name;
			int state = QM_ZombieState(mutation, id);
			int cost = state == RULE_PURCHASABLE ? PP_OfferRules(&pp_rules, shop->page)[id].cost : 0;
			unsigned bit = 1u << id;
			qboolean owned = ((mutation ? loadout->owned_mutations : loadout->owned_zombie_ultimates) & bit) != 0;
			qboolean equipped = mutation ? (loadout->mutations & bit) != 0 : loadout->zombie_ultimate == id;
			price = owned ? 0 : cost;
			Com_sprintf(line, sizeof(line), "%c %-17s %8s %4d", marker, name,
				state == RULE_FORCED ? "FORCED" : equipped ? "EQUIPPED" : owned ? "OWNED" :
				state >= RULE_UNLOCKED ? "FREE" : "", cost);
		}
		else if (unlocks)
		{
			int id = perk ? QM_PerkForRow(i) : QM_UltimateForRow(i);
			int state = QM_OfferState(perk, id);
			int cost = state == RULE_PURCHASABLE ? QM_Price(perk, id) : 0;
			const char *name = perk ? pp_perks[id].name : pp_ultimates[id].name;
			unsigned int bit = 1u << id;
			qboolean owned = ((perk ? loadout->owned_perks : loadout->owned_ultimates) & bit) != 0;
			qboolean equipped = perk ? (loadout->perks & bit) != 0 : loadout->ultimate == id;

			price = owned ? 0 : cost;
			Com_sprintf(line, sizeof(line), "%c %-16s %8s %4d", marker, name,
				state == RULE_FORCED ? "FORCED" : equipped ? "EQUIPPED" : owned ? "OWNED" :
				state >= RULE_UNLOCKED ? "FREE" : "", cost);
		}
		else if (weapons)
		{
			price = QM_WeaponPrice(offers[i]);
			Com_sprintf(line, sizeof(line), "%c %-26.26s %4d", marker,
				offers[i]->pickup_name, price);
		}
		else if (resupply)
		{
			quartermaster_refill_t refill = QM_Refill(ent, refills[i]);

			if (refill.amount)
			{
				price = refill.price;
				Com_sprintf(line, sizeof(line), "%c %-13s %4d/%-3d +%3d %4d",
					marker, refill.name, refill.current, refill.cap, refill.amount,
					price);
			}
			else
			{
				Com_sprintf(line, sizeof(line), "%c %-13s %4d/%-3d   FULL",
					marker, refill.name, refill.current, refill.cap);
			}
		}
		else
		{
			int track = QM_Track(shop->page, i);
			int tier = QM_Tier(ent->client, track);

			if (tier == QM_MaxTier(track))
			{
				Com_sprintf(line, sizeof(line), "%c %-20s    %2s   MAX", marker,
					QM_UpgradeName(track), tier_names[tier]);
			}
			else
			{
				price = QM_UpgradePrice(track, tier);
				Com_sprintf(line, sizeof(line), "%c %-20s %3s>%-3s %4d", marker,
					QM_UpgradeName(track), tier_names[tier], tier_names[tier + 1],
					price);
			}
		}

		if (price > progress->sprues)
		{
			/* The HUD price column is six characters wide. */
			Q_strlcat(line, price >= 10000 ? "*" : " *", sizeof(line));
			has_unaffordable = true;
		}

		QM_LayoutLine(layout, 78 + (i - first) * (unlocks ? 9 : resupply || weapons ? 10 : 13), line,
			focus == i);
	}

	if (bag_tab)
	{
		QM_LayoutLine(layout, 78, "> Enter Blind Bags", true);
	}
	else if (zombie)
	{
		if (focus < rows)
			QM_LayoutLine(layout, 169, mutation ? mutation_description[focus] :
				zombie_ultimate_description[QM_ZombieUltimateForRow(focus)], false);
		QM_LayoutLine(layout, 180, mutation ?
			va("Mutations %d/%d", QM_CountBits(loadout->mutations), pp_rules.mutation_slots) :
			va("Ultimate %d/1", loadout->zombie_ultimate != ZULT_NONE), false);
	}
	else if (unlocks)
	{
		if (focus < rows)
		{
			QM_LayoutLine(layout, 169, perk ? perk_description[QM_PerkForRow(focus)] :
				ultimate_description[QM_UltimateForRow(focus)], false);
		}
		int extras = pp_rules.forced_consumes_slot ? 0 : QM_CountBits(QM_ForcedPerks());
		QM_LayoutLine(layout, 180, perk ? va(extras ? "Perks %d/%d +%d" : "Perks %d/%d",
			QM_CountBits(loadout->perks) - extras, QM_PerkLimit() - extras, extras) :
			va("Ultimate %d/1", loadout->ultimate != ULT_NONE), false);
	}
	else if (weapons)
	{
		if (!rows)
		{
			QM_LayoutLine(layout, 155, "No missed weapons this mission", false);
		}
		else if (focus < rows)
		{
			gitem_t *ammo = FindItem(offers[focus]->ammo);
			int amount = QM_WeaponAmmo(ent, ammo);

			if (amount)
			{
				QM_LayoutLine(layout, 155, va("Includes %d %s", amount, ammo->pickup_name), false);
			}
			else if (ammo)
			{
				QM_LayoutLine(layout, 155, va("%s stock full", ammo->pickup_name), false);
			}
		}
	}
	else if (!campaign_kit && !resupply && focus < rows)
	{
		QM_UpgradePreview(ent, layout, QM_Track(shop->page, focus));
	}

	QM_LayoutLine(layout, 192, locker || live ? (focus == rows ? "> Close" : "  Close") :
		respawning ? (focus == rows ? "> Respawn" : "  Respawn") :
		va("%c %-15s %s %d/%d",
		focus == rows ? '>' : ' ', shop->ready ? "Unready" : "Ready",
		deathmatch->value ? "Players ready" : "Squad ready",
		shop->ready_count, shop->squad_size), focus == rows);
	if (shop->feedback[0] || has_unaffordable)
	{
		QM_LayoutLine(layout, 206, shop->feedback[0] ? shop->feedback :
			"* Need more Sprues", false);
	}
	if (deathmatch->value)
	{
		const char *tabs = (page_mask & (page_mask - 1)) ? "LB/RB TABS  " : "";
		QM_LayoutLine(layout, 220, va("%sA/RT SELECT  START %s", tabs,
			live ? "CLOSE" : respawning ? "RESPAWN" : "READY"), false);
	}
	else if (locker)
		QM_LayoutLine(layout, 220, "LB/RB TABS  A/RT SELECT  B BACK", false);
	else
		QM_LayoutLine(layout, 220, "LB/LT RB TABS  A/RT SELECT  START READY", false);
	Q_strlcat(layout, live ? "qmdm qmlive " : respawning ? "qmdm qmspawn " :
		deathmatch->value ? "qmdm " : locker ? "qmweapons qmlocker " : "qmweapons ", sizeof(layout));
	if (deathmatch->value)
	{
		char caps[QM_UPGRADE_COUNT + 1] = {0};
		for (i = 0; i < QM_UPGRADE_COUNT; ++i)
			caps[i] = '0' + QM_MaxTier(QM_Track(shop->page, i));
		Q_strlcat(layout, va("qmrules %d %s ", page_mask, caps), sizeof(layout));
	}
	if (resupply && focus < rows)
	{
		int supply = refills[focus];
		const char *portrait = supply == QM_HEALTH ? "health" :
			supply == QM_ARMOR ? "armor" : ammo_stock[supply - 2].portrait;

		Q_strlcat(layout, va("qmsupply %s ", portrait), sizeof(layout));
	}
	if (QM_Campaign())
		Q_strlcat(layout, "qmkit ", sizeof(layout));
	if (upgrade_cost)
	{
		Q_strlcat(layout, va("qmbuy %d %d %d %d ", focus, QM_Tier(ent->client, QM_Track(shop->page, focus)),
			progress->sprues + upgrade_cost, progress->sprues), sizeof(layout));
	}

	gi.WriteByte(svc_layout);
	gi.WriteString(layout);
	gi.unicast(ent, true);
}

static void QM_Move(quartermaster_t *shop, int rows, int direction, int page);
static void QM_Tab(edict_t *ent, int index, int direction);

/* Prefer a lasting upgrade. A small wallet can still cover a partial refill.
 * Use ordinary shop feedback so browsing or selecting dismisses the hint. */
static void
QM_SuggestPurchase(edict_t *ent)
{
	gclient_t *client = ent->client;
	quartermaster_t *shop = &client->quartermaster;
	int balance = shop->progress.sprues;
	unsigned int seen = 1u << PP_TIP_CAMPAIGN_SHOP;
	if (balance <= 0 || (client->tips_seen & seen) || !QM_IsPlayer(ent))
		return;

	for (int i = 0; i < QM_UPGRADE_COUNT; ++i)
	{
		int tier = QM_Tier(client, i);
		if (tier == QM_MaxTier(i) || QM_UpgradePrice(i, tier) > balance)
			continue;
		shop->row = i;
		Com_sprintf(shop->feedback, sizeof(shop->feedback), QM_SELECT_HINT "buy %s for %d Sprues",
			i == QM_HEALTH ? va("+%d max HP", QM_STAT_STEP) : "a tier", QM_UpgradePrice(i, tier));
		client->tips_seen |= seen;
		return;
	}

	int refills[QM_RESUPPLY_COUNT];
	int rows = QM_ResupplyRows(ent, refills);
	for (int i = 0; i < rows; ++i)
	{
		quartermaster_refill_t refill = QM_Refill(ent, refills[i]);
		if (!refill.amount || refill.price > balance)
			continue;
		shop->page = QM_PAGE_RESUPPLY;
		shop->row = i;
		Com_sprintf(shop->feedback, sizeof(shop->feedback), QM_SELECT_HINT "buy +%d %s for %d Sprue%s",
			refill.amount, refill.ammo ? "ammo" : refill.name, refill.price, refill.price == 1 ? "" : "s");
		client->tips_seen |= seen;
		return;
	}

	/* With full supplies a perk may be the only affordable purchase.
	 * Selecting its row opens the actions menu without buying anything. */
	for (int i = 0; i < ARRLEN(campaign_perks); ++i)
	{
		int rank = client->campaign.rank[campaign_perks[i]];
		if (rank >= ARRLEN(campaign_prices) || campaign_prices[rank] > balance)
			continue;
		shop->page = QM_PAGE_CAMPAIGN_PERKS;
		shop->row = i;
		Com_sprintf(shop->feedback, sizeof(shop->feedback), QM_SELECT_HINT "view a %d-Sprue perk",
			campaign_prices[rank]);
		client->tips_seen |= seen;
		return;
	}
}

static void
QM_ResetShop(edict_t *ent)
{
	quartermaster_t *shop = &ent->client->quartermaster;
	quartermaster_progress_t progress = shop->progress;
	int series = shop->bag_series;

	ent->client->collection_only = false;
	memset(shop, 0, sizeof(*shop));
	shop->bag_series = series == 1;
	shop->progress = progress;
	if (deathmatch->value)
		QM_ApplyLoadout(ent->client);
	else if (QM_Campaign())
		Campaign_InitClient(ent->client);
	QM_Tab(ent, 0, 0);
	if (QM_Campaign())
		QM_SuggestPurchase(ent);
	/* Start on the current side without changing the numbered shortcuts. */
	if (DM_IsZombie(ent))
	{
		if (QM_TabAvailable(ent, QM_PAGE_MUTATIONS))
			QM_Move(shop, 0, 0, QM_PAGE_MUTATIONS);
		else if (QM_TabAvailable(ent, QM_PAGE_ZOMBIE_ULTIMATES))
			QM_Move(shop, 0, 0, QM_PAGE_ZOMBIE_ULTIMATES);
	}
	shop->input = ~0u;
	shop->redraw = true;
	ent->client->showscores = false;
	ent->client->showinventory = false;
	ent->client->showhelp = false;
}

void
QM_LockerFrame(edict_t *ent)
{
	if (ent->client->quartermaster.redraw)
	{
		ent->client->quartermaster.redraw = false;
		QM_SendLayout(ent, 0);
	}
}

void
QM_OpenLocker(edict_t *ent)
{
	QM_ResetShop(ent);
	ent->client->base.mode = BASE_LOCKER;
	QM_LockerFrame(ent);
}

void
QM_Enter(edict_t *ent)
{
	ent->client->respawn_shop = false;
	QM_ResetShop(ent);
	ent->takedamage = DAMAGE_NO;
	if (deathmatch->value && (ent->svflags & SVF_BOT) && QM_IsPlayer(ent) && QM_ShopEnabled())
	{
		QM_BotShop(ent);
		ent->client->quartermaster.ready = true;
	}
}

static void
QM_LeaveRespawnShop(edict_t *ent, qboolean spawn)
{
	gclient_t *client = ent->client;

	client->respawn_shop = false;
	if (!ent->deadflag)
	{
		client->latched_buttons = 0;
		return;
	}
	client->showscores = true;
	DeathmatchScoreboardMessage(ent, ent->enemy);
	gi.unicast(ent, true);
	/* The normal respawn path still enforces the delay after death. */
	client->latched_buttons = spawn && QM_ShopOffersRespawn(ent) ? BUTTON_ATTACK : 0;
}

void
QM_RespawnShopFrame(edict_t *ent)
{
	quartermaster_t *shop = &ent->client->quartermaster;

	if (!QM_CanBrowse(ent))
	{
		QM_LeaveRespawnShop(ent, false);
	}
	else if (shop->redraw)
	{
		shop->redraw = false;
		QM_SendLayout(ent, 0);
	}
}

static void
QM_Move(quartermaster_t *shop, int rows, int direction, int page)
{
	if (shop->ready)
	{
		int pages = (shop->squad_size + QM_SCORE_ROWS - 1) / QM_SCORE_ROWS;
		if (direction && pages > 1)
		{
			shop->score_page = (shop->score_page + pages + direction) % pages;
			shop->redraw = true;
		}
		return;
	}

	shop->feedback[0] = '\0';
	if (page >= 0)
	{
		shop->page = page;
		shop->row = 0;
		/* Only enabled tabs with at least one selectable row reach here. */
		while (!QM_RowEnabled(page, shop->row))
			shop->row++;
	}
	else if (shop->page == QM_PAGE_BAGS)
	{
		if (shop->row == QM_BAG_TAB) return;
		shop->row = Bag_Move(shop->row, 0, direction);
	}
	else
	{
		do
		{
			shop->row = (Q_clamp(shop->row, 0, rows) + direction + rows + 1) % (rows + 1);
		}
		while (shop->row != rows && !QM_RowEnabled(shop->page, shop->row));
	}
	shop->redraw = true;
}

static int
QM_MatchTabs(const edict_t *ent, int *pages)
{
	int count = 0;
	for (int i = 0; i < QM_DM_TABS; ++i)
		if (QM_TabAvailable(ent, QM_DMPage(i)))
			pages[count++] = QM_DMPage(i);
	return count;
}

static void
QM_Tab(edict_t *ent, int index, int direction)
{
	quartermaster_t *shop = &ent->client->quartermaster;
	int pages[QM_PAGE_COUNT] = {QM_PAGE_UPGRADES, QM_PAGE_RESUPPLY, QM_PAGE_WEAPONS};
	int count = 3;
	if (deathmatch->value)
		count = QM_MatchTabs(ent, pages);
	else if (QM_Campaign())
	{
		pages[count++] = QM_PAGE_CAMPAIGN_PERKS;
		pages[count++] = QM_PAGE_CAMPAIGN_ULTIMATES;
	}
	if (index >= count)
		return;
	if (count == 1 && direction && pages[0] == QM_PAGE_BAGS && !shop->ready)
	{
		const int screens[] = {0, 1, BAG_WALL, BAG_ARMORY, BAG_STYLE};
		int current = !shop->row ? 0 : shop->row < BAG_WALL ? 1 : shop->row < BAG_ARMORY ? 2 : shop->row < BAG_STYLE ? 3 : 4;
		QM_Move(shop, 0, 0, QM_PAGE_BAGS);
		shop->row = screens[(current + direction + 5) % 5];
		return;
	}
	if (direction)
	{
		while (index < count && shop->page != pages[index])
			index++;
		index = (index + count + direction) % count;
	}
	if (!shop->ready)
		ent->client->qm_perk = CP_NONE;
	QM_Move(shop, 0, 0, pages[index]);
	if (!shop->ready && count > 1 && shop->page == QM_PAGE_BAGS)
		shop->row = QM_BAG_TAB;
}

static void
QM_Select(edict_t *ent, gitem_t *offers[], int refills[], int rows)
{
	quartermaster_t *shop = &ent->client->quartermaster;
	int upgrade_cost = 0;

	if (shop->page == QM_PAGE_BAGS && shop->row == QM_BAG_TAB)
	{
		QM_Move(shop, 0, 0, QM_PAGE_BAGS);
		return;
	}
	shop->row = Q_clamp(shop->row, 0, rows);
	if (shop->row == rows)
	{
		if (ent->client->base.mode == BASE_LOCKER)
		{
			Base_Close(ent);
			return;
		}
		if (ent->client->respawn_shop)
		{
			QM_LeaveRespawnShop(ent, true);
			return;
		}
		shop->ready = !shop->ready;
		shop->score_page = 0;
		Q_strlcpy(shop->feedback, shop->ready ?
			(deathmatch->value ? "Waiting for players" : "Waiting for the squad") : "",
			sizeof(shop->feedback));
	}
	else if (!shop->ready)
	{
		const char *result;
		gclient_t *client = ent->client;
		/* A shop can stay open through the opening infection. Snapshot
		 * the life being edited on the first selection after each spawn. */
		if (shop->page != QM_PAGE_BAGS && client->respawn_shop && !ent->deadflag && !client->gear_deferred)
		{
			client->life_loadout = client->loadout;
			for (int i = 0; i < QM_UPGRADE_COUNT; ++i)
				client->life_tier[i] = QM_Tier(client, i);
			client->gear_deferred = true;
		}

		switch (shop->page)
		{
			case QM_PAGE_CAMPAIGN_PERKS:
			case QM_PAGE_CAMPAIGN_ULTIMATES:
				result = QM_SelectCampaign(ent);
				break;
			case QM_PAGE_BAGS:
				if (shop->row >= BAG_WALL && shop->row < BAG_ARMORY)
				{
					/* Inspect a tile without spending currency on this press. */
					int col, group = Bag_Group(shop->row, &col);
					int page = Bag_GroupPage(group);
					int target = page == QM_PAGE_UPGRADES ? group - BAG_GEAR :
						page == QM_PAGE_BAGS ? group * BAG_COUNT + col % BAG_COUNT + 1 : col;
					if (!QM_TabAvailable(ent, page) || !QM_RowEnabled(page, target))
						result = QM_ZombiePage(page) ? "Visit the Zombies shop" :
							client->respawn_shop && !ent->deadflag ? "Visit the Quartermaster" : "Unavailable";
					else
					{
						QM_Move(shop, 0, 0, page);
						if (page == QM_PAGE_BAGS) shop->bag_series = col / BAG_COUNT;
						shop->row = target;
						result = "";
					}
					break;
				}
				result = Progress_BagSelect(ent);
				if (!strcmp(result, "New finish") || !strcmp(result, "Crafted") ||
					!strncmp(result, "Duplicate", 9) || strstr(result, "unlocked!"))
					G_PlayerSound(ent, QM_UPGRADE_SOUND);
				break;
			case QM_PAGE_MUTATIONS:
			case QM_PAGE_ZOMBIE_ULTIMATES:
				result = QM_SelectZombie(ent, shop->page, shop->page == QM_PAGE_MUTATIONS ?
					shop->row : QM_ZombieUltimateForRow(shop->row));
				break;
			case QM_PAGE_PERKS:
				result = QM_SelectUnlock(ent, true, QM_PerkForRow(shop->row));
				break;
			case QM_PAGE_ULTIMATES:
				result = QM_SelectUnlock(ent, false, QM_UltimateForRow(shop->row));
				break;
			case QM_PAGE_WEAPONS:
			{
				gitem_t *weapon = offers[shop->row];

				result = QM_BuyWeapon(ent, weapon);
				if (ent->client->pers.inventory[ITEM_INDEX(weapon)])
				{
					shop->row = Q_min(shop->row, Q_max(0, rows - 2));
				}
				break;
			}
			case QM_PAGE_RESUPPLY:
				result = QM_BuyRefill(ent, refills[shop->row]);
				break;
			default:
				result = QM_BuyUpgrade(ent, QM_Track(shop->page, shop->row), &upgrade_cost);
				break;
		}
		Q_strlcpy(shop->feedback, result, sizeof(shop->feedback));
	}
	shop->redraw = !upgrade_cost;
	if (upgrade_cost)
	{
		/* Keep the purchase receipt and its cue together in the reliable stream. */
		QM_SendLayout(ent, upgrade_cost);
		G_PlayerSound(ent, QM_UPGRADE_SOUND);
	}
}

static qboolean
QM_CanNavigate(const edict_t *ent)
{
	if (ent->client->base.mode == BASE_LOCKER)
		return true;
	if (ent->client->respawn_shop)
	{
		return QM_CanBrowse(ent);
	}
	return QM_IsOpen() && QM_IsPlayer(ent) && !(ent->svflags & SVF_BOT);
}

void
QM_Shortcut(edict_t *ent, const char *action)
{
	gclient_t *client = ent->client;
	quartermaster_t *shop = &client->quartermaster;

	qboolean armory = !strcmp(action, "armory");
	qboolean series = !strcmp(action, "series"), style = !strcmp(action, "style");
	qboolean collection = armory || style || series || !strcmp(action, "collection") || !strcmp(action, "unlocks") ||
		!strcmp(action, "bags") || !strcmp(action, "browse");
	if (collection && !Progress_BagPlayer(ent)) return;
	if (!client->respawn_shop && (collection ? QM_CanCollect(ent) :
		!strcmp(action, "open") && (QM_CanShopDead(ent) || QM_CanShopLive(ent))))
	{
		QM_ResetShop(ent);
		client->buttons = 0;
		client->latched_buttons = 0;
		client->respawn_shop = true;
		/* Zombies already links both kits from its live Collection shortcut. */
		client->collection_only = collection && !ent->deadflag && dm_match_mode != MATCH_ZOMBIES;
		if (collection) QM_Move(shop, 0, 0, QM_PAGE_BAGS);
	}
	if (!strcmp(action, "open")) return;
	if (!QM_CanNavigate(ent))
	{
		return;
	}
	if (!strcmp(action, "back"))
	{
		if (shop->ready || shop->page != QM_PAGE_BAGS || shop->row == QM_BAG_TAB)
			return;
		int pages[QM_DM_TABS];
		if (QM_MatchTabs(ent, pages) > 1)
		{
			shop->row = QM_BAG_TAB;
			shop->feedback[0] = 0;
			shop->redraw = true;
		}
		else if (client->respawn_shop)
			QM_LeaveRespawnShop(ent, false);
		return;
	}
	if (client->base.mode == BASE_LOCKER && (!strcmp(action, "close") ||
		!strcmp(action, "spawn") || !strcmp(action, "ready")))
	{
		if (client->qm_perk && !strcmp(action, "close"))
			QM_BackToPerks(client);
		else
			Base_Close(ent);
		return;
	}
	if (client->respawn_shop && (!strcmp(action, "close") || !strcmp(action, "spawn")))
	{
		QM_LeaveRespawnShop(ent, !strcmp(action, "spawn"));
		return;
	}

	qboolean ready = !client->respawn_shop && !strcmp(action, "ready");
	if (!strcmp(action, "select") || ready)
	{
		if (ready && shop->ready)
		{
			return;
		}
		gitem_t *offers[MAX_ITEMS];
		int refills[QM_RESUPPLY_COUNT];
		int rows = QM_ShopRows(ent, offers, refills);

		if (ready)
		{
			shop->row = rows;
		}
		QM_Select(ent, offers, refills, rows);
	}
	else if (collection && !shop->ready)
	{
		if (series)
		{
			if (shop->page != QM_PAGE_BAGS || shop->row == QM_BAG_TAB || shop->row >= BAG_STYLE ||
				(shop->row >= BAG_WALL && shop->row < BAG_ARMORY))
			{
				QM_Move(shop, 0, 0, QM_PAGE_BAGS);
				shop->row = 1;
			}
			if (shop->row > BAG_TOTAL && shop->row < BAG_WALL) shop->row -= BAG_TOTAL;
			shop->bag_series = !shop->bag_series;
			shop->feedback[0] = 0;
			shop->redraw = true;
			return;
		}
		qboolean wall = !strcmp(action, "unlocks") || (!strcmp(action, "browse") &&
			shop->page == QM_PAGE_BAGS && shop->row > 0 && shop->row < BAG_WALL);
		qboolean guns = shop->page == QM_PAGE_BAGS && shop->row >= BAG_ARMORY && shop->row < BAG_STYLE;
		qboolean styling = shop->page == QM_PAGE_BAGS && shop->row >= BAG_STYLE && shop->row < BAG_DONE;
		int choice = guns ? (shop->row - BAG_ARMORY) % BAG_GUN_COLS : 0;
		QM_Move(shop, 0, 0, QM_PAGE_BAGS);
		if (style) shop->row = styling ? 1 : BAG_STYLE;
		else if (armory) shop->row = guns ? BAG_WEAPON * BAG_COUNT +
			(choice && choice <= BAG_COUNT ? choice : 1) : BAG_ARMORY;
		else shop->row = wall ? BAG_WALL : !strcmp(action, "bags") ? 0 : 1;
	}
	else if (!strcmp(action, "left") || !strcmp(action, "right"))
	{
		int dx = !strcmp(action, "left") ? -1 : 1;
		if (shop->page == QM_PAGE_BAGS && shop->row != QM_BAG_TAB && !shop->ready)
		{
			shop->row = Bag_Move(shop->row, dx, 0);
			shop->feedback[0] = 0;
			shop->redraw = true;
		}
		else QM_Tab(ent, 0, dx);
	}
	else if (!strcmp(action, "prev") || !strcmp(action, "next"))
	{
		QM_Tab(ent, 0, !strcmp(action, "prev") ? -1 : 1);
	}
	else if (action[0] >= '1' && action[0] < '1' + QM_DM_TABS && !action[1])
	{
		QM_Tab(ent, action[0] - '1', 0);
	}
	else if (!strcmp(action, "up") || !strcmp(action, "down"))
	{
		gitem_t *offers[MAX_ITEMS];
		int refills[QM_RESUPPLY_COUNT];
		int rows = QM_ShopRows(ent, offers, refills);

		QM_Move(shop, rows, !strcmp(action, "up") ? -1 : 1, -1);
	}
}

void
QM_Input(edict_t *ent, const usercmd_t *cmd)
{
	quartermaster_t *shop = &ent->client->quartermaster;
	gitem_t *offers[MAX_ITEMS];
	int refills[QM_RESUPPLY_COUNT];
	int rows;
	unsigned int input = 0;
	unsigned int pressed;

	if (!QM_CanNavigate(ent))
	{
		return;
	}

	if (cmd->forwardmove > 80)
	{
		input |= QM_INPUT_UP;
	}
	else if (cmd->forwardmove < -80)
	{
		input |= QM_INPUT_DOWN;
	}
	if (cmd->upmove > 80)
	{
		input |= QM_INPUT_TAB;
	}
	if (cmd->buttons & BUTTON_ATTACK)
	{
		input |= QM_INPUT_SELECT;
	}

	pressed = input & ~shop->input;
	shop->input = input;
	if (!pressed)
	{
		return;
	}

	rows = QM_ShopRows(ent, offers, refills);
	if (pressed & QM_INPUT_SELECT)
	{
		QM_Select(ent, offers, refills, rows);
	}
	else if (pressed & QM_INPUT_TAB)
	{
		QM_Tab(ent, 0, 1);
	}
	else
	{
		QM_Move(shop, rows, (pressed & QM_INPUT_UP) ? -1 : 1, -1);
	}
}

qboolean
QM_Frame(void)
{
	int i, ready = 0, players = 0, humans = 0;
	qboolean shop_timeout = deathmatch->value && level.time >=
		level.intermissiontime + DM_AWARDS_DURATION + DM_SHOP_DURATION;

	for (i = 1; i <= game.maxclients; ++i)
	{
		edict_t *player = &g_edicts[i];

		if (QM_IsPlayer(player))
		{
			++players;
			if (!(player->svflags & SVF_BOT)) ++humans;
			ready += (player->svflags & SVF_BOT) || player->client->quartermaster.ready;
		}
	}

	if (!QM_ShopEnabled() || shop_timeout)
	{
		return true;
	}
	if (players > 0 && ready == players)
	{
		/* Let the last human see the standings too, even in a bot match. */
		if (!deathmatch->value || !humans) return true;
		if (!level.dm_ready_until) level.dm_ready_until = level.time + 3;
		if (level.time >= level.dm_ready_until) return true;
	}
	else
		level.dm_ready_until = 0;

	for (i = 1; i <= game.maxclients; ++i)
	{
		edict_t *player = &g_edicts[i];
		quartermaster_t *shop;

		if (!QM_IsPlayer(player) || (player->svflags & SVF_BOT))
		{
			continue;
		}

		shop = &player->client->quartermaster;
		if (shop->redraw || shop->ready_count != ready || shop->squad_size != players ||
			(deathmatch->value && level.framenum % 10 == 0))
		{
			shop->redraw = false;
			shop->ready_count = ready;
			shop->squad_size = players;
			QM_SendLayout(player, 0);
		}
	}

	return false;
}
