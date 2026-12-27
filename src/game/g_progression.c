/* Deathmatch progress is independent of edict slots and campaign saves.
 * Each player has one writer per group. Keep the lock on a separate inode
 * so replacing the JSON file never releases it. */
#include "header/local.h"
#include "../common/header/pp_json.h"
#include "../common/header/pp_localfile.h"
#include "../common/header/blind_bags.h"
#include <limits.h>
#ifdef _WIN32
#include <share.h>
#include <io.h>
#else
#include <sys/file.h>
#include <dirent.h>
#endif

typedef struct
{
	int owned[BAG_SLOTS], equipped[BAG_SLOTS], pellets;
	byte guns[BAG_GUNS];
	int style, prestige;
} collection_t;

static const char *const bag_keys[BAG_SLOTS] = {
	"soldier", "weapon", "tank", "zombie", "helicopter", "jeep", "parachute", "mounted"
};

static void
ArmoryString(const collection_t *c, char *out)
{
	for (int i = 0; i < BAG_GUNS; ++i) out[i] = Bag_Encode(c->guns[i]);
	out[BAG_GUNS] = 0;
}
static qboolean bags_enabled;

typedef struct
{
	collection_t collection;
	char id[33];
	FILE *lock;
	qboolean warned;
	int totals[DM_METRIC_COUNT];
	int accounted[DM_METRIC_COUNT];
	int best_frags, best_seconds; /* own best round, zero before the first */
	int last_frag;                /* level.framenum of this round's newest frag */
	qboolean improved;            /* own best beaten in this round */
	int recent[2];                /* newest purchases, see QM_ProgressWords */
	byte levels[QM_THINGS];
	char told[512];
} profile_t;

/* The best round of the group: most frags by one person, the faster one if
 * equal. A frag limit therefore never makes it unbeatable. */
typedef struct
{
	int frags, seconds;
	char name[16], id[33];
	long long date;
} best_round_t;

#define BEST_MIN_FRAGS 3
#define BEST_MAX_FRAGS 99999
#define BEST_MAX_SECONDS 359999 /* 99:59:59 */

static struct
{
	best_round_t best, before; /* now, and before the awards */
	qboolean usable;           /* the file was readable */
	qboolean beaten;           /* at these awards */
	qboolean pending, warned;  /* not in the file yet */
} records;

static profile_t profiles[MAX_CLIENTS];
static char directory[MAX_OSPATH + 64];
static const char *const metrics[DM_METRIC_COUNT] = {
	[DM_FRAGS] = "frags", [DM_DEATHS] = "deaths", [DM_STREAK] = "best_streak",
	[DM_HEALTH] = "health", [DM_AMMO] = "ammo", [DM_SPRUES_FOUND] = "sprues_found"
};

/* These limits belong to this match only. A player can move to another
 * server and back, so never write a round's restrictions into shared data. */
static struct
{
	char id[33];
	unsigned int bought;
	int field, next_field;
} purchases[MAX_CLIENTS];
static int purchase_count;
static time_t next_cleanup;

static qboolean
ValidId(const char *id)
{
	return id && ((strlen(id) == 32 && strspn(id, "0123456789abcdef") == 32) ||
		(!strncmp(id, "local", 5) && strlen(id) == 6 && id[5] >= '1' && id[5] <= '4'));
}

static FILE *
LockProfile(const char *id)
{
	char path[MAX_OSPATH + 128];
	snprintf(path, sizeof(path), "%s/%s.lock", directory, id);
#ifdef _WIN32
	return _fsopen(path, "ab", _SH_DENYRW);
#else
	FILE *file = fopen(path, "ab");
	if (file && flock(fileno(file), LOCK_EX | LOCK_NB))
	{
		fclose(file);
		return NULL;
	}
	return file;
#endif
}

static qboolean
Number(json_value_t *obj, const char *key, int max, int *value)
{
	double n = JSON_GetNumber(JSON_GetMember(obj, key), -1);
	if (!(n >= 0 && n <= max) || (int)n != n)
		return false;
	*value = (int)n;
	return true;
}

/* Fields that older profiles lack. */
static int
OptionalNumber(json_value_t *obj, const char *key, int max)
{
	int value;
	return Number(obj, key, max, &value) ? value : 0;
}

static qboolean
ReadZombieLoadout(json_value_t *profile, dm_loadout_t *kit)
{
	/* Version 1 records written before the zombie shop have no such object. */
	json_value_t *obj = JSON_GetMember(profile, "zombie");
	if (!obj)
		return true;
	int mutations, ultimates, equipped, ultimate;
	if (!Number(obj, "owned_mutations", (1 << MUT_COUNT) - 1, &mutations) ||
		!Number(obj, "owned_ultimates", (1 << ZULT_COUNT) - 1, &ultimates) ||
		!Number(obj, "mutations", (1 << MUT_COUNT) - 1, &equipped) ||
		!Number(obj, "ultimate", ZULT_COUNT - 1, &ultimate) ||
		(equipped & ~mutations) || (ultimates & 1) || (ultimate && !(ultimates & (1 << ultimate))))
		return false;
	int slots = 0;
	for (int bits = equipped; bits; bits &= bits - 1)
		++slots;
	if (slots > QM_MUTATION_SLOTS)
		return false;
	kit->owned_mutations = mutations;
	kit->owned_zombie_ultimates = ultimates;
	kit->preferred_mutations = equipped;
	kit->preferred_zombie_ultimate = ultimate;
	/* Older version 1 loadouts have no zombie tiers. */
	for (int i = QM_THICK_SKIN; i < QM_TRACK_COUNT; ++i)
	{
		const char *key = pp_upgrades[i].key;
		if (!JSON_GetMember(obj, key)) continue;
		int tier;
		if (!Number(obj, key, QM_DM_TIERS, &tier)) return false;
		kit->zombie_tier[i - QM_THICK_SKIN] = tier;
	}
	return true;
}

static qboolean
ReadPaint(json_value_t *obj, int *owned, int *equipped)
{
	return Number(obj, "owned", BAG_ALL_DROPS, owned) && Number(obj, "equipped", BAG_PRESTIGE, equipped);
}

static qboolean
ReadCollection(json_value_t *bags, collection_t *c)
{
	if (!bags) return true;
	if (!Number(bags, "pellets", INT_MAX, &c->pellets)) return false;
	if (JSON_GetMember(bags, "owned"))
	{
		/* The first experiment sold pairs. Preserve both halves and their selection. */
		if (!ReadPaint(bags, &c->owned[BAG_BODY], &c->equipped[BAG_BODY]) ||
			c->owned[BAG_BODY] > BAG_MASK ||
			!Bag_CanEquip(c->owned[BAG_BODY], c->equipped[BAG_BODY])) return false;
		c->owned[BAG_WEAPON] = c->owned[BAG_BODY];
		c->equipped[BAG_WEAPON] = c->equipped[BAG_BODY];
		return true;
	}
	/* Original split profiles have only the first four slots. */
	json_value_t *armory = JSON_GetMember(bags, "armory");
	for (int i = 0; i < BAG_SLOTS; ++i)
	{
		json_value_t *slot = JSON_GetMember(bags, bag_keys[i]);
		if (i >= BAG_HELI && !armory && !slot) continue;
		if (!ReadPaint(slot, &c->owned[i], &c->equipped[i])) return false;
	}
	if ((JSON_GetMember(bags, "prestige") && !Number(bags, "prestige", 1, &c->prestige)) ||
		(JSON_GetMember(bags, "style") && !Number(bags, "style", BAG_STYLE_MASK, &c->style))) return false;
	int rewards = Bag_RewardBits(c->owned, c->prestige);
	if ((c->prestige && !rewards) || (c->style & BAG_TITLES) == BAG_TITLES ||
		(c->style & ~Bag_StyleUnlocks(c->owned, rewards))) return false;
	for (int i = 0; i < BAG_SLOTS; ++i)
		if (!Bag_CanEquip(c->owned[i] | rewards, c->equipped[i])) return false;
	return !armory || Bag_ReadArmory(JSON_GetString(armory, ""), c->owned[BAG_WEAPON] | rewards, c->guns);
}

static qboolean
ReadProfile(profile_t *p, gclient_t *cl)
{
	char path[MAX_OSPATH + 128], text[4096];
	snprintf(path, sizeof(path), "%s/%s.json", directory, p->id);
	FILE *file = fopen(path, "rb");
	if (!file)
		return errno == ENOENT;
	size_t size = fread(text, 1, sizeof(text), file);
	int failed = ferror(file);
	fclose(file);
	if (failed || size == sizeof(text) || memchr(text, 0, size))
		return false;
	text[size] = 0;
	json_value_t *obj = JSON_Parse(text, NULL, 0);
	if (!obj)
		return false;
	int best_frags = OptionalNumber(obj, "best_round_frags", BEST_MAX_FRAGS);
	int best_seconds = OptionalNumber(obj, "best_round_seconds", BEST_MAX_SECONDS);
	int recent[2] = {OptionalNumber(obj, "newest_purchase", QM_THINGS - 1),
		OptionalNumber(obj, "older_purchase", QM_THINGS - 1)};

	quartermaster_progress_t wallet = {0};
	dm_loadout_t kit = {0};
	collection_t collection = {0};
	int perks, ultimates, selected, ultimate, tier;
	int totals[DM_METRIC_COUNT];
	double seen = JSON_GetNumber(JSON_GetMember(obj, "last_seen"), -1);
	qboolean valid = JSON_GetNumber(JSON_GetMember(obj, "version"), 0) == 1 &&
		seen > 0 && Number(obj, "sprues", INT_MAX, &wallet.sprues) &&
		Number(obj, "owned_perks", (1 << PERK_COUNT) - 1, &perks) &&
		Number(obj, "owned_ultimates", (1 << ULT_COUNT) - 1, &ultimates) &&
		Number(obj, "preferred_perks", (1 << PERK_COUNT) - 1, &selected) &&
		Number(obj, "preferred_ultimate", ULT_COUNT - 1, &ultimate) &&
		ReadZombieLoadout(obj, &kit) && ReadCollection(JSON_GetMember(obj, "blind_bags"), &collection);
	for (int i = 0; valid && i < QM_UPGRADE_COUNT; i++)
	{
		valid = Number(obj, pp_upgrades[i].key, QM_DM_TIERS, &tier);
		if (valid)
			wallet.tier[i] = tier;
	}
	for (int i = 0; valid && i < DM_METRIC_COUNT; i++)
		valid = Number(obj, metrics[i], INT_MAX, &totals[i]);
	JSON_Free(obj);
	if (!valid)
		return false;
	if (pp_rules.retention_days && time(NULL) - seen >= pp_rules.retention_days * 86400.0)
	{
		if (!cl && remove(path))
			gi.dprintf("Progression: could not expire an inactive record.\n");
		return true;
	}
	if (!cl)
		return true;

	p->collection = collection;
	cl->quartermaster.progress = wallet;
	kit.owned_perks = perks;
	kit.owned_ultimates = ultimates;
	kit.preferred_perks = selected;
	kit.preferred_ultimate = ultimate;
	cl->loadout = kit;
	memcpy(p->totals, totals, sizeof(totals));
	p->best_frags = best_frags;
	p->best_seconds = best_seconds;
	memcpy(p->recent, recent, sizeof(recent));
	return true;
}

/* Never remove unrecognized files, unreadable records or active profiles.
 * Keep the empty lock file to avoid racing another process opening it. */
static void
CheckInactive(const char *filename)
{
	const char *ext = strrchr(filename, '.');
	profile_t profile = {0};
	if (!ext || strcmp(ext, ".json") || ext - filename >= (int)sizeof(profile.id))
		return;
	memcpy(profile.id, filename, ext - filename);
	if (ValidId(profile.id) && (profile.lock = LockProfile(profile.id)) != NULL)
	{
		ReadProfile(&profile, NULL);
		fclose(profile.lock);
	}
}

static void
ExpireInactive(void)
{
	if (!pp_rules.retention_days || time(NULL) < next_cleanup)
		return;
	next_cleanup = time(NULL) + 86400;
#ifdef _WIN32
	char pattern[MAX_OSPATH + 80];
	struct _finddata_t entry;
	snprintf(pattern, sizeof(pattern), "%s/*.json", directory);
	intptr_t handle = _findfirst(pattern, &entry);
	if (handle != -1)
	{
		do
			CheckInactive(entry.name);
		while (!_findnext(handle, &entry));
		_findclose(handle);
	}
#else
	DIR *dir = opendir(directory);
	if (dir)
	{
		struct dirent *entry;
		while ((entry = readdir(dir)) != NULL)
			CheckInactive(entry->d_name);
		closedir(dir);
	}
#endif
}

static void
Collect(profile_t *p, const gclient_t *cl)
{
	for (int i = 0; i < DM_METRIC_COUNT; i++)
	{
		int n = cl->deathmatch_round.stats[i];
		if (i == DM_STREAK)
			p->totals[i] = Q_max(p->totals[i], n);
		else if (n > p->accounted[i])
			p->totals[i] += Q_min(n - p->accounted[i], INT_MAX - p->totals[i]);
		p->accounted[i] = n;
	}
}

/* A completed original wall grants the rank permanently for this profile.
 * Later ruleset changes and additional series cannot take it away. */
static qboolean
EarnedPrestige(const collection_t *c, const gclient_t *cl)
{
	if (c->prestige) return true;
	if (!bags_enabled || !Bag_RewardBits(c->owned, false)) return false;
	char status[BAG_OTHER + 1];
	QM_CollectionStatus(cl, status);
	return !strchr(status, '1');
}

static qboolean
WriteProfile(profile_t *p, const gclient_t *cl)
{
	char path[MAX_OSPATH + 128], tmp[MAX_OSPATH + 144];
	snprintf(path, sizeof(path), "%s/%s.json", directory, p->id);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	FILE *file = fopen(tmp, "wb");
	if (!file)
		return false;
	const dm_loadout_t *kit = &cl->loadout;
	const quartermaster_progress_t *wallet = &cl->quartermaster.progress;
	fprintf(file, "{\n  \"version\": 1,\n  \"last_seen\": %lld,\n  \"name\": \"", (long long)time(NULL));
	for (const unsigned char *s = (const unsigned char *)cl->pers.netname; *s; ++s)
	{
		if (*s == '"' || *s == '\\')
			fputc('\\', file);
		fputc(*s >= 32 && *s < 127 ? *s : '?', file);
	}
	fprintf(file, "\",\n  \"sprues\": %d,\n  \"owned_perks\": %u,\n  \"owned_ultimates\": %u,"
		"\n  \"preferred_perks\": %u,\n  \"preferred_ultimate\": %d",
		wallet->sprues, kit->owned_perks, kit->owned_ultimates, kit->preferred_perks, kit->preferred_ultimate);
	fprintf(file, ",\n  \"zombie\": {\"owned_mutations\": %u, \"owned_ultimates\": %u, "
		"\"mutations\": %u, \"ultimate\": %d", kit->owned_mutations, kit->owned_zombie_ultimates,
		kit->preferred_mutations, kit->preferred_zombie_ultimate);
	for (int i = QM_THICK_SKIN; i < QM_TRACK_COUNT; ++i)
		fprintf(file, ", \"%s\": %d", pp_upgrades[i].key, kit->zombie_tier[i - QM_THICK_SKIN]);
	fputc('}', file);
	for (int i = 0; i < QM_UPGRADE_COUNT; i++)
		fprintf(file, ",\n  \"%s\": %d", pp_upgrades[i].key, wallet->tier[i]);
	for (int i = 0; i < DM_METRIC_COUNT; i++)
		fprintf(file, ",\n  \"%s\": %d", metrics[i], p->totals[i]);
	if (p->best_frags)
		fprintf(file, ",\n  \"best_round_frags\": %d,\n  \"best_round_seconds\": %d", p->best_frags, p->best_seconds);
	if (p->recent[0])
		fprintf(file, ",\n  \"newest_purchase\": %d,\n  \"older_purchase\": %d", p->recent[0], p->recent[1]);
	collection_t *c = &p->collection;
	int prestige = EarnedPrestige(c, cl);
	qboolean has_collection = c->pellets > 0;
	for (int i = 0; i < BAG_SLOTS; ++i) if (c->owned[i]) has_collection = true;
	for (int i = 0; i < BAG_GUNS; ++i) if (c->guns[i]) has_collection = true;
	if (has_collection)
	{
		char guns[BAG_GUNS + 1];
		ArmoryString(c, guns);
		fprintf(file, ",\n  \"blind_bags\": {\"pellets\": %d", c->pellets);
		for (int i = 0; i < BAG_SLOTS; ++i)
			fprintf(file, ",\n    \"%s\": {\"owned\": %d, \"equipped\": %d}",
				bag_keys[i], c->owned[i], c->equipped[i]);
		fprintf(file, ",\n    \"armory\": \"%s\", \"style\": %d, \"prestige\": %d}",
			guns, c->style, prestige);
	}
	fputs("\n}\n", file);
	if (!PP_CommitFile(file, tmp, path)) return false;
	c->prestige = prestige;
	return true;
}

/*
 * BEST ROUND
 */

/* The name goes into a cvar, a stuffed command and a layout. */
static void
CopyBestName(char *out, size_t size, const char *in)
{
	size_t count = 0;
	for (; *in && count + 1 < size; ++in)
		if (*in > ' ' ? *in <= '~' && !strchr("\\\";$%", *in) : *in == ' ' && count)
			out[count++] = *in;
	out[count] = 0;
	if (!count)
		Q_strlcpy(out, "Someone", size);
}

static qboolean
BetterRound(int frags, int seconds, int than_frags, int than_seconds)
{
	return frags > than_frags || (frags == than_frags && seconds < than_seconds);
}

static qboolean
ReadBest(best_round_t *best)
{
	char path[MAX_OSPATH + 128], text[1024];
	memset(best, 0, sizeof(*best));
	snprintf(path, sizeof(path), "%s/records.json", directory);
	FILE *file = fopen(path, "rb");
	if (!file)
		return errno == ENOENT;
	size_t size = fread(text, 1, sizeof(text), file);
	int failed = ferror(file);
	fclose(file);
	if (failed || size == sizeof(text) || memchr(text, 0, size))
		return false;
	text[size] = 0;
	json_value_t *obj = JSON_Parse(text, NULL, 0);
	if (!obj)
		return false;
	best_round_t found = {0};
	const char *name = JSON_GetString(JSON_GetMember(obj, "name"), "");
	const char *id = JSON_GetString(JSON_GetMember(obj, "profile"), "");
	double date = JSON_GetNumber(JSON_GetMember(obj, "date"), -1);
	qboolean valid = JSON_GetNumber(JSON_GetMember(obj, "version"), 0) == 1 &&
		Number(obj, "frags", BEST_MAX_FRAGS, &found.frags) && found.frags > 0 &&
		Number(obj, "seconds", BEST_MAX_SECONDS, &found.seconds) && *name &&
		date >= 0 && date < 1e11;
	if (valid)
	{
		CopyBestName(found.name, sizeof(found.name), name);
		if (ValidId(id))
			Q_strlcpy(found.id, id, sizeof(found.id));
		found.date = (long long)date;
		*best = found;
	}
	JSON_Free(obj);
	return valid;
}

static qboolean
WriteBest(const best_round_t *best)
{
	char path[MAX_OSPATH + 128], tmp[MAX_OSPATH + 144];
	snprintf(path, sizeof(path), "%s/records.json", directory);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	FILE *file = fopen(tmp, "wb");
	if (!file)
		return false;
	fprintf(file, "{\n  \"version\": 1,\n  \"frags\": %d,\n  \"seconds\": %d,\n  \"name\": \"%s\","
		"\n  \"profile\": \"%s\",\n  \"date\": %lld\n}\n",
		best->frags, best->seconds, best->name, best->id, best->date);
	return PP_CommitFile(file, tmp, path);
}

/* The engine tells it to those who look for a game. */
static void
PublishBest(void)
{
	char text[64] = "";
	if (!gi.cvar_forceset)
		return;
	if (directory[0])
		Com_sprintf(text, sizeof(text), "%d %d %d %s", pp_rules.retention_days,
			records.best.frags, records.best.seconds, records.best.name);
	gi.cvar_forceset("sv_dm_best", text);
}

static void
LoadBest(void)
{
	best_round_t best;
	if (records.pending)
		return; /* ours is newer */
	records.usable = ReadBest(&best);
	if (records.usable)
		records.best = best;
	else
	{
		memset(&records.best, 0, sizeof(records.best));
		gi.dprintf("Progression: records.json is unreadable and stays as it is. No best round this session.\n");
	}
	PublishBest();
}

/* Two servers may share a group: compare with the file, not with memory. */
static void
SaveBest(void)
{
	best_round_t best;
	FILE *lock = LockProfile("records");
	records.pending = true;
	if (!lock)
		return;
	if (!ReadBest(&best))
	{
		records.usable = records.pending = false;
		memset(&records.best, 0, sizeof(records.best));
		gi.dprintf("Progression: records.json became unreadable. No best round this session.\n");
	}
	else if (!BetterRound(records.best.frags, records.best.seconds, best.frags, best.seconds))
	{
		records.best = best;
		records.pending = false;
	}
	else if (WriteBest(&records.best))
		records.pending = records.warned = false;
	else if (!records.warned)
	{
		records.warned = true;
		gi.dprintf("Progression: could not save the best round. Check %s\n", directory);
	}
	fclose(lock);
	PublishBest();
}

void
Progress_Frag(const edict_t *player)
{
	int slot = player - g_edicts - 1;
	if (slot >= 0 && slot < game.maxclients)
		profiles[slot].last_frag = level.framenum;
}

/* Returns true if this round is the best one of the group now. */
static qboolean
FinishRound(int slot)
{
	profile_t *p = &profiles[slot];
	const gclient_t *cl = game.clients + slot;
	int frags = Q_min(cl->deathmatch_round.stats[DM_FRAGS], BEST_MAX_FRAGS);
	if (!p->lock || !p->last_frag || frags < BEST_MIN_FRAGS ||
		dm_match_mode == MATCH_SURVIVAL || dm_match_mode == MATCH_ZOMBIES)
		return false;
	int seconds = Q_clamp((p->last_frag - cl->resp.enterframe) / 10, 1, BEST_MAX_SECONDS);
	if (BetterRound(frags, seconds, p->best_frags, p->best_seconds))
	{
		p->best_frags = frags;
		p->best_seconds = seconds;
		p->improved = true;
	}
	if (!records.usable || !BetterRound(frags, seconds, records.best.frags, records.best.seconds))
		return false;
	records.best.frags = frags;
	records.best.seconds = seconds;
	records.best.date = time(NULL);
	CopyBestName(records.best.name, sizeof(records.best.name), cl->pers.netname);
	Q_strlcpy(records.best.id, p->id, sizeof(records.best.id));
	return true;
}

void
Progress_MatchEnd(void)
{
	qboolean beaten = false;
	if (!directory[0])
		return;
	if (records.usable)
		LoadBest();
	records.before = records.best;
	for (int i = 0; i < game.maxclients; ++i)
		if (FinishRound(i))
			beaten = true;
	if (beaten)
	{
		best_round_t ours = records.best;
		SaveBest();
		beaten = records.best.frags == ours.frags && records.best.seconds == ours.seconds &&
			!strcmp(records.best.id, ours.id);
	}
	records.beaten = beaten;
}

static void
RoundTime(int seconds, char out[16])
{
	if (seconds >= 3600)
		Com_sprintf(out, 16, "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
	else
		Com_sprintf(out, 16, "%d:%02d", seconds / 60, seconds % 60);
}

/* Two short lines for the corner of the awards. The second one shrinks to
 * what fits there next to a long name. */
#define BEST_LINE 22
qboolean
Progress_BestLines(const edict_t *viewer, char first[32], char second[32])
{
	const best_round_t *best = &records.best, *before = &records.before;
	const profile_t *p = &profiles[viewer - g_edicts - 1];
	char date[16] = "", text[96] = "", shorter[96] = "";
	if (!directory[0] || dm_match_mode == MATCH_SURVIVAL || dm_match_mode == MATCH_ZOMBIES)
		return false;
	if (records.beaten && !before->frags)
	{
		Com_sprintf(first, 32, "BEST SO FAR: %d", best->frags);
		Com_sprintf(text, sizeof(text), "%s. WHO BEATS IT?", best->name);
		Com_sprintf(shorter, sizeof(shorter), "BY %s", best->name);
	}
	else if (records.beaten)
	{
		Com_sprintf(first, 32, "NEW BEST: %d KILLS", best->frags);
		if (best->frags == before->frags)
		{
			char now[16], was[16];
			RoundTime(best->seconds, now);
			RoundTime(before->seconds, was);
			Com_sprintf(text, sizeof(text), "IN %s, WAS %s", now, was);
		}
		else if (best->id[0] && !strcmp(best->id, before->id))
			Com_sprintf(text, sizeof(text), "%s, WAS %d", best->name, before->frags);
		else
			Com_sprintf(text, sizeof(text), "%s BEAT %s (%d)", best->name, before->name, before->frags);
		Com_sprintf(shorter, sizeof(shorter), "BY %s", best->name);
	}
	else if (p->improved)
	{
		Com_sprintf(first, 32, "YOUR BEST: %d", p->best_frags);
		if (best->frags)
		{
			Com_sprintf(text, sizeof(text), "TO BEAT: %d, %s", best->frags, best->name);
			Com_sprintf(shorter, sizeof(shorter), "TO BEAT: %d", best->frags);
		}
	}
	else if (best->frags)
	{
		time_t when = (time_t)best->date;
		const struct tm *day = localtime(&when);
		if (day)
			strftime(date, sizeof(date), "%b %d", day);
		Com_sprintf(first, 32, "TO BEAT: %d KILLS", best->frags);
		Com_sprintf(text, sizeof(text), "%s, %s", best->name, date);
		Q_strlcpy(shorter, best->name, sizeof(shorter));
	}
	else
		return false;
	Q_strlcpy(second, strlen(text) <= BEST_LINE ? text : shorter, 32);
	return true;
}

/* What a returning player sees before and after the first spawn. */
static void
Tell(int slot)
{
	profile_t *p = &profiles[slot];
	edict_t *ent = g_edicts + slot + 1;
	gclient_t *cl = game.clients + slot;
	char owned[128], next[48], text[sizeof(p->told)];
	int cost;
	if (!p->lock)
		return;
	/* Remember the order of purchases, whichever page they came from. */
	for (int i = 0; i < QM_THINGS; ++i)
	{
		int now = QM_OwnedLevel(cl, i);
		if (now > p->levels[i] && p->told[0] && p->recent[0] != i)
		{
			p->recent[1] = p->recent[0];
			p->recent[0] = i;
		}
		p->levels[i] = now;
	}
	QM_ProgressWords(cl, p->recent, owned, sizeof(owned), next, sizeof(next), &cost);
	Com_sprintf(text, sizeof(text), "pp_progress \"%s\" %d \"%s\" %d %d %d %d %d \"%s\"\n", owned,
		cl->quartermaster.progress.sprues, next, cost, p->best_frags, p->best_seconds,
		records.best.frags, records.best.seconds, records.best.name);
	if (!strcmp(text, p->told))
		return;
	Q_strlcpy(p->told, text, sizeof(p->told));
	/* Old clients would print it as an unknown command. */
	if (strcmp(Info_ValueForKey(cl->pers.userinfo, "pp_play"), "1"))
		return;
	gi.WriteByte(svc_stufftext);
	gi.WriteString(text);
	gi.unicast(ent, true);
}

static void
Save(int slot)
{
	profile_t *p = &profiles[slot];
	if (!p->lock)
		return;
	gclient_t *cl = game.clients + slot;
	Collect(p, cl);
	if (WriteProfile(p, cl))
		p->warned = false;
	else if (!p->warned)
	{
		gi.dprintf("Progression: save failed for slot %d. Check %s\n", slot + 1, directory);
		p->warned = true;
	}
}

static void
Close(int slot)
{
	profile_t *p = &profiles[slot];
	if (p->lock)
	{
		Save(slot);
		fclose(p->lock);
	}
	memset(p, 0, sizeof(*p));
}

void
Progress_Connect(edict_t *ent, const char *id)
{
	int slot = ent - g_edicts - 1;
	if (slot < 0 || slot >= game.maxclients)
		return;
	Close(slot);
	ent->client->quartermaster.progress.sprues = pp_rules.starting_sprues;
	if (directory[0] && !(ent->svflags & SVF_BOT) && ValidId(id))
		Q_strlcpy(profiles[slot].id, id, sizeof(profiles[slot].id));
}

void
Progress_Begin(edict_t *ent)
{
	if (!directory[0] || (ent->svflags & SVF_BOT))
		return;
	int slot = ent - g_edicts - 1;
	profile_t *p = &profiles[slot];
	if (p->lock)
		return;
	if (!p->id[0])
	{
		gi.cprintf(ent, PRINT_HIGH, "Guest player. No persistent player ID.\n");
		return;
	}
	p->lock = LockProfile(p->id);
	if (!p->lock || !ReadProfile(p, ent->client))
	{
		if (p->lock)
			fclose(p->lock);
		memset(p, 0, sizeof(*p));
		gi.cprintf(ent, PRINT_HIGH, "Profile busy or unreadable. Guest session only, reconnect to retry.\n");
		gi.dprintf("Progression: busy or unreadable profile for slot %d\n", slot + 1);
		return;
	}
	for (int i = 0; i < purchase_count; i++)
		if (!strcmp(purchases[i].id, p->id))
			ent->client->deathmatch_round.upgrades_bought = purchases[i].bought;
	gi.cprintf(ent, PRINT_HIGH, "Progress group %s. %d Sprues. Type mystats for totals.\n",
		pp_rules.group, ent->client->quartermaster.progress.sprues);
	Save(slot);
	Tell(slot);
}

void
Progress_Stats(edict_t *ent)
{
	profile_t *p = &profiles[ent - g_edicts - 1];
	if (!p->lock)
	{
		gi.cprintf(ent, PRINT_HIGH, "No persistent profile for this session.\n");
		return;
	}
	Collect(p, ent->client);
	gi.cprintf(ent, PRINT_HIGH, "%s | %d Sprues\n%d frags, %d deaths, best streak %d\n"
		"%d ammo, %d health, %d Sprues found\n",
		pp_rules.group, ent->client->quartermaster.progress.sprues, p->totals[DM_FRAGS],
		p->totals[DM_DEATHS], p->totals[DM_STREAK], p->totals[DM_AMMO],
		p->totals[DM_HEALTH], p->totals[DM_SPRUES_FOUND]);
}

static int
PurchaseIndex(const profile_t *p, qboolean create)
{
	int i = 0;
	while (i < purchase_count && strcmp(purchases[i].id, p->id))
		i++;
	if (i < purchase_count) return i;
	if (!create || i == MAX_CLIENTS) return -1;
	memset(&purchases[i], 0, sizeof(purchases[i]));
	Q_strlcpy(purchases[i].id, p->id, sizeof(purchases[i].id));
	return purchase_count++;
}

void
Progress_Disconnect(edict_t *ent)
{
	int slot = ent - g_edicts - 1;
	if (slot < 0 || slot >= game.maxclients)
		return;
	profile_t *p = &profiles[slot];
	unsigned int bought = ent->client->deathmatch_round.upgrades_bought;
	if (p->lock && bought)
	{
		int i = PurchaseIndex(p, true);
		if (i >= 0) purchases[i].bought = bought;
	}
	/* Being called to dinner does not cost the round. */
	if (FinishRound(slot))
		SaveBest();
	Close(slot);
}

void
Progress_NewRound(void)
{
	/* Only a bonus issued at the previous awards screen follows the player. */
	int kept = 0;
	for (int i = 0; i < purchase_count; ++i)
	{
		if (!purchases[i].next_field) continue;
		purchases[kept] = purchases[i];
		purchases[kept].bought = 0;
		purchases[kept].field = purchases[kept].next_field;
		purchases[kept].next_field = FIELD_NONE;
		kept++;
	}
	purchase_count = kept;
	if (!directory[0])
		return;
	for (int i = 0; i < game.maxclients; i++)
	{
		profile_t *p = &profiles[i];
		if (!p->lock)
			continue;
		/* A client that times out during the next map download never
		 * receives ClientDisconnect. Reacquire on ClientBegin instead. */
		Save(i);
		fclose(p->lock);
		p->lock = NULL;
		memset(p->accounted, 0, sizeof(p->accounted));
	}
	for (int i = 0; i < MAX_CLIENTS; i++)
	{
		profiles[i].last_frag = 0;
		profiles[i].improved = false;
	}
	records.beaten = false;
	if (records.usable)
		LoadBest(); /* another server may share the group */
	ExpireInactive();
}

void
Progress_Frame(void)
{
	if (!directory[0])
		return;
	/* Stagger checkpoints across ten seconds of simulation. */
	for (int i = level.framenum % 100; i < game.maxclients; i += 100)
		Save(i);
	for (int i = level.framenum % 20; i < game.maxclients; i += 20)
		Tell(i);
	if (records.pending && level.framenum % 10 == 0)
		SaveBest();
}

void
Progress_Shutdown(void)
{
	bags_enabled = false;
	for (int i = 0; i < MAX_CLIENTS; i++)
		Close(i);
	if (records.pending)
		SaveBest();
	memset(&records, 0, sizeof(records));
	directory[0] = 0;
	next_cleanup = 0;
	purchase_count = 0;
}

void
Progress_Init(void)
{
	bags_enabled = false;
	char error[PP_RULE_ERROR], base[MAX_OSPATH + 16];
	const char *dir = gi.cvar("fs_writedir", "", CVAR_NOSET)->string;
	if (!*dir)
		dir = "baseq2";
	const char *name = gi.cvar("sv_ruleset", "standard", 0)->string;
	directory[0] = 0;
	PP_RulesDefault(&pp_rules);
	gi.cvar("sv_dm_profiles", "0", CVAR_NOSET);
	gi.cvar("sv_dm_best", "", CVAR_NOSET);
	if (gi.cvar_forceset)
		gi.cvar_forceset("sv_dm_profiles", "0");
	PublishBest();
	if (!deathmatch->value)
		return;
	if (!PP_RulesLoad(&pp_rules, dir, name, error))
	{
		gi.error("Cannot load ruleset '%s': %s", name, error);
		return;
	}
	gi.dprintf("Deathmatch ruleset: %s\n", name);
	if (!gi.cvar_forceset || !pp_rules.persistence || gi.cvar("sv_test_loadout", "0", CVAR_LATCH)->value)
		return;

	const char *path = gi.cvar("sv_progression_path", "", 0)->string;
	if (strlen(*path ? path : dir) >= MAX_OSPATH)
	{
		gi.error("Progression path is too long");
		return;
	}
	if (*path)
		Q_strlcpy(base, path, sizeof(base));
	else
		snprintf(base, sizeof(base), "%s/progression", dir);
	snprintf(directory, sizeof(directory), "%s/%s", base, pp_rules.group);
	if (!PP_MakeDir(base) || !PP_MakeDir(directory))
	{
		gi.error("Cannot create progression group at %s", directory);
		return;
	}
	gi.cvar_forceset("sv_dm_profiles", "1");
	bags_enabled = gi.cvar("sv_blind_bags", "1", CVAR_LATCH)->value != 0;
	LoadBest();
	ExpireInactive();
	gi.dprintf("Progression group: %s (retention %d days, 0 = forever)\n", directory, pp_rules.retention_days);
}

/* Profiles share cosmetics across modes. Only FFA awards a spawn bonus. */
qboolean
Progress_BagsEnabled(void)
{
	return bags_enabled;
}

static qboolean
BagFieldBonus(void)
{
	return dm_match_mode == MATCH_DEATHMATCH && !DM_IsTeamMatch();
}

qboolean
Progress_BagPlayer(const edict_t *player)
{
	if (!Progress_BagsEnabled() || !player || (player->svflags & SVF_BOT)) return false;
	int slot = player - g_edicts - 1;
	return slot >= 0 && slot < game.maxclients && profiles[slot].lock != NULL;
}

unsigned
Progress_BagStyle(const edict_t *player)
{
	return Progress_BagPlayer(player) ? profiles[player - g_edicts - 1].collection.style : 0;
}

int
Progress_ZombiePaint(const edict_t *player)
{
	return Progress_BagPlayer(player) ? profiles[player - g_edicts - 1].collection.equipped[BAG_ZOMBIE] : 0;
}

int
Progress_ProjectilePaint(const edict_t *owner, int gun)
{
	if ((unsigned)gun >= BAG_GUNS || !Progress_BagPlayer(owner) || DM_IsZombie(owner)) return 0;
	const collection_t *c = &profiles[owner - g_edicts - 1].collection;
	return Bag_GunPaint(c->equipped[BAG_WEAPON], c->guns[gun]);
}

const char *
Progress_BagSkin(const edict_t *player, const char *skin)
{
	/* Reserve the synthetic color names. Never trust client-supplied paint IDs. */
	const char *slash = strpbrk(skin, "/\\");
	if (slash && (!Q_strncasecmp(slash + 1, "bb", 2) || !Q_strncasecmp(slash + 1, "bag", 3)))
		skin = "soldier/green";
	if (DM_IsZombie(player)) skin = "soldier/gray";
	if (!Progress_BagPlayer(player)) return skin;
	const collection_t *c = &profiles[player - g_edicts - 1].collection;
	const int *e = c->equipped;
	qboolean infected = DM_IsZombie(player), team = DM_IsTeamMatch() || dm_match_mode == MATCH_CTF;
	const char *base = !Q_strncasecmp(skin, "soldier/", 8) && skin[8] ? skin + 8 : "green";
	char ids[BAG_SLOTS + BAG_GUNS + 3];
	for (int i = 0; i < BAG_SLOTS; ++i)
	{
		qboolean uniform = i == BAG_BODY || i == BAG_TANK || i == BAG_HELI || i == BAG_JEEP;
		int paint = infected ? (i == BAG_ZOMBIE ? e[i] : 0) :
			(i == BAG_ZOMBIE || (team && uniform) ? 0 : e[i]);
		ids[i] = Bag_Encode(paint);
	}
	if (infected) memset(ids + BAG_SLOTS, '0', BAG_GUNS);
	else ArmoryString(c, ids + BAG_SLOTS);
	ids[BAG_SLOTS + BAG_GUNS] = 0;
	if (c->style)
	{
		Com_sprintf(ids + BAG_SLOTS + BAG_GUNS, 3, "%02X", (unsigned)c->style);
		/* Leave space for 15 nickname characters, separator and terminator. */
		return va("soldier/bb%s_%.10s", ids, base);
	}
	if (strspn(ids + 4, "0") != BAG_SLOTS + BAG_GUNS - 4)
		return va("soldier/bb%s_%.12s", ids, base);
	ids[4] = 0;
	return !strcmp(ids, "0000") ? skin : va("soldier/bb%s_%.20s", ids, base);
}

void
Progress_BagSpawn(edict_t *player)
{
	if (!BagFieldBonus() || !Progress_BagPlayer(player) || level.intermissiontime || player->client->pers.spectator)
		return;
	int i = PurchaseIndex(&profiles[player - g_edicts - 1], false);
	if (i < 0) return;
	gclient_t *cl = player->client;
	int field = purchases[i].field;
	switch (field)
	{
		case FIELD_RATIONS:
			player->health = cl->pers.health += 10;
			break;
		case FIELD_VEST:
			cl->pers.inventory[ITEM_INDEX(FindItem("Jacket Armor"))] += 25;
			break;
		case FIELD_CHARGE:
			cl->deathmatch_round.ultimate_charge = Q_min(DM_CHARGE_FULL,
				cl->deathmatch_round.ultimate_charge + DM_CHARGE_FULL / 5);
			break;
		default:
			return;
	}
	purchases[i].field = FIELD_USED;
	gi.cprintf(player, PRINT_HIGH, "Blind Bag bonus: %s\n", Bag_FieldName(field));
}

static void
UpdatePlayerPaint(edict_t *player)
{
	const char *skin = Progress_BagSkin(player, Info_ValueForKey(player->client->pers.userinfo, "skin"));
	char info[MAX_QPATH];
	Com_sprintf(info, sizeof(info), "%s\\%s", player->client->pers.netname, skin);
	gi.configstring(CS_PLAYERSKINS + (player - g_edicts - 1), info);
}

const char *
Progress_BagSelect(edict_t *player)
{
	if (!Progress_BagPlayer(player)) return "No saved profile";
	profile_t *p = &profiles[player - g_edicts - 1];
	quartermaster_t *shop = &player->client->quartermaster;
	int row = shop->row;
	collection_t *c = &p->collection;
	collection_t previous = *c;
	int rewards = Bag_RewardBits(c->owned, c->prestige);
	int series = shop->bag_series;
	if (row >= BAG_ARMORY && row < BAG_DONE)
	{
		const char *message;
		if (row >= BAG_STYLE)
		{
			unsigned flag = 1u << (row - BAG_STYLE);
			if (!(Bag_StyleUnlocks(c->owned, rewards) & flag)) return "Milestone locked";
			unsigned next = c->style ^ flag;
			if (flag & BAG_TITLES) next &= (~BAG_TITLES | flag);
			c->style = next;
			message = next & flag ? "Equipped" : "Removed";
		}
		else
		{
			int gun = (row - BAG_ARMORY) / BAG_GUN_COLS;
			int choice = Bag_ColumnPaint(series, (row - BAG_ARMORY) % BAG_GUN_COLS);
			if (!Bag_CanEquip(c->owned[BAG_WEAPON] | rewards, choice)) return "Unlock the weapon skin";
			if (c->guns[gun] == choice)
			{
				if (!choice) return "Using weapon default";
				choice = 0;
			}
			c->guns[gun] = choice;
			message = !choice ? "Using weapon default" : choice == BAG_ORIGINAL ? "Original restored" : "Equipped";
		}
		Collect(p, player->client);
		if (!WriteProfile(p, player->client))
		{
			*c = previous;
			return "Save failed";
		}
		UpdatePlayerPaint(player);
		return message;
	}
	if (row < 0 || row >= BAG_WALL) return "";
	qboolean reveal = row > BAG_TOTAL;
	if (reveal) row -= BAG_TOTAL;
	int cost = 0, *field = NULL;
	const char *message = "Equipped";
	if (!row)
	{
		if (shop->progress.sprues < BAG_PRICE) return "Need 25 Sprues";
		if (BagFieldBonus())
		{
			int i = PurchaseIndex(p, true);
			if (i < 0) return "Counter full this match";
			field = level.intermissiontime ? &purchases[i].next_field : &purchases[i].field;
		}
		int mask = series ? BAG_ALL_DROPS ^ BAG_MASK : BAG_MASK;
		qboolean complete = Bag_SkinCount(c->owned, mask) == BAG_SLOTS * (series ? BAG_SECOND : BAG_COUNT);
		if (complete && (!field || *field)) return "Series complete";
		/* A single roll chooses a slot uniformly, then its rarity. */
		unsigned roll = (unsigned)randk() % (100 * BAG_SLOTS);
		row = (roll / 100) * BAG_COUNT + (series ? Bag_SecondFinish(roll % 100) : Bag_Finish(roll % 100));
		cost = BAG_PRICE;
	}
	int slot = (row - 1) / BAG_COUNT, paint = (row - 1) % BAG_COUNT + 1 + series * BAG_COUNT;
	int bit = 1 << (paint - 1);
	if (!((c->owned[slot] | rewards) & bit))
	{
		if (paint > BAG_DROPS) return paint == BAG_HOLO ? "Finish Series 01" : "Finish original wall";
		if (!cost)
		{
			if (c->pellets < BAG_CRAFT) return "Need 5 pellets";
			c->pellets -= BAG_CRAFT;
		}
		c->owned[slot] |= bit;
		message = cost ? "New finish" : "Crafted";
		row += BAG_TOTAL;
	}
	else if (cost)
	{
		if (c->pellets < INT_MAX) c->pellets++;
		message = "Duplicate  +1 pellet";
		row += BAG_TOTAL;
	}
	else if (c->equipped[slot] == paint)
	{
		if (reveal)
		{
			shop->row = row;
			return "Equipped";
		}
		c->equipped[slot] = 0;
		message = "Original restored";
	}
	else
		c->equipped[slot] = paint;

	/* Commit payment and reward together before revealing the result. */
	shop->progress.sprues -= cost;
	Collect(p, player->client);
	if (!WriteProfile(p, player->client))
	{
		shop->progress.sprues += cost;
		*c = previous;
		return "Save failed - no charge";
	}
	if (field && !*field)
	{
		int choices[3] = {FIELD_RATIONS};
		int n = 1;
		if (pp_rules.items[RI_JACKET].allowed) choices[n++] = FIELD_VEST;
		if (player->client->loadout.ultimate) choices[n++] = FIELD_CHARGE;
		*field = choices[(unsigned)randk() % n];
	}
	if (!rewards && Bag_RewardBits(c->owned, false))
		message = c->prestige ? "Prestige unlocked!" : "Holographic unlocked!";
	shop->row = row;
	if (previous.equipped[slot] != c->equipped[slot])
	{
		UpdatePlayerPaint(player);
		if (c->equipped[slot] && (slot == BAG_BODY || slot == BAG_TANK || slot == BAG_HELI || slot == BAG_JEEP) &&
			(DM_IsTeamMatch() || dm_match_mode == MATCH_CTF))
			return "Saved - team colors on";
	}
	return message;
}

void
Progress_BagLayout(edict_t *player, int seconds)
{
	if (!Progress_BagPlayer(player)) return;
	profile_t *p = &profiles[player - g_edicts - 1];
	int i = PurchaseIndex(p, false);
	int field = i < 0 ? FIELD_NONE : level.intermissiontime ? purchases[i].next_field : purchases[i].field;
	if (!BagFieldBonus()) field = FIELD_COSMETIC;
	quartermaster_t *shop = &player->client->quartermaster;
	const collection_t *c = &p->collection;
	char layout[384], status[BAG_OTHER + 1] = "", guns[BAG_GUNS + 1], slots[10 * BAG_SLOTS + 1] = "";
	if (!c->prestige && EarnedPrestige(c, player->client)) Save(player - g_edicts - 1);
	if ((shop->row >= BAG_WALL && shop->row < BAG_ARMORY) ||
		(shop->row >= BAG_STYLE && shop->row < BAG_DONE)) QM_CollectionStatus(player->client, status);
	ArmoryString(c, guns);
	for (int j = 0; j < BAG_SLOTS; ++j) Q_strlcat(slots, va(" %d", c->owned[j]), sizeof(slots));
	for (int j = 0; j < BAG_SLOTS; ++j) Q_strlcat(slots, va(" %d", c->equipped[j]), sizeof(slots));
	Com_sprintf(layout, sizeof(layout),
		"quartermaster qmbags %d %d %d %d %d%s \"%s\" \"%s\" \"%s\" %d %d %d qmdm ",
		shop->row, shop->progress.sprues, c->pellets, field,
		level.intermissiontime ? Q_max(0, seconds) : QM_ShopOffersRespawn(player) ? -1 : -2,
		slots, shop->feedback, status, guns, shop->bag_series, c->style, c->prestige);
	gi.WriteByte(svc_layout);
	gi.WriteString(layout);
	gi.unicast(player, true);
}
