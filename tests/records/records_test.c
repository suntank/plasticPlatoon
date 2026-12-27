/* The best round of a progress group, and what a player hears about it and
 * about the own progress. Run in a temporary cwd. */
#include "../../src/game/header/local.h"
#include <assert.h>
#include <stdarg.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

static const char file[] = "progression/main/records.json";
static const char *const ids[] = {
	"0123456789abcdef0123456789abcdef", "1123456789abcdef0123456789abcdef", "2123456789abcdef0123456789abcdef"
};
static cvar_t on = {.value = 1};
static edict_t players[4];
static gclient_t clients[3];
static char published[128], told[1024], layout[2048], notes[4096];
static const char *rules = "league";

static cvar_t *
Var(const char *key, const char *def, int flags)
{
	static cvar_t vars[3];
	int i = !strcmp(key, "fs_writedir") ? 0 : !strcmp(key, "sv_ruleset") ? 1 : 2;
	vars[i].string = (char *)(i == 0 ? "." : i == 1 ? rules : def);
	vars[i].value = strtod(vars[i].string, NULL);
	return &vars[i];
}
static cvar_t *
Force(const char *key, char *value)
{
	if (!strcmp(key, "sv_dm_best"))
		Q_strlcpy(published, value, sizeof(published));
	return Var(key, value, 0);
}
static void
Print(const char *fmt, ...)
{
	va_list ap;
	size_t used = strlen(notes);
	va_start(ap, fmt);
	vsnprintf(notes + used, sizeof(notes) - used, fmt, ap);
	va_end(ap);
}
static void Quiet(edict_t *ent, int level, const char *fmt, ...) {}
static int kind;
static void WriteByte(int c) { kind = c; }
static void
WriteString(char *text)
{
	Q_strlcpy(kind == svc_stufftext ? told : layout, text, kind == svc_stufftext ? sizeof(told) : sizeof(layout));
}
static void Unicast(edict_t *ent, qboolean reliable) {}

static void
Write(const char *path, const char *text)
{
	FILE *fp = fopen(path, "wb");
	assert(fp && fputs(text, fp) >= 0 && !fclose(fp));
}

static const char *
Read(const char *path)
{
	static char text[4096];
	FILE *fp = fopen(path, "rb");
	memset(text, 0, sizeof(text));
	if (fp)
	{
		assert(fread(text, 1, sizeof(text) - 1, fp) >= 0);
		fclose(fp);
	}
	return text;
}

static void
Round(int slot, int frags, int seconds)
{
	gclient_t *cl = &clients[slot - 1];
	cl->resp.enterframe = 100;
	level.framenum = 100 + seconds * 10;
	cl->deathmatch_round.stats[DM_FRAGS] = frags;
	if (frags)
		Progress_Frag(&players[slot]);
}

static void
Join(int slot, const char *name)
{
	gclient_t *cl = &clients[slot - 1];
	memset(cl, 0, sizeof(*cl));
	players[slot].client = cl;
	players[slot].inuse = true;
	cl->pers.connected = true;
	Q_strlcpy(cl->pers.netname, name, sizeof(cl->pers.netname));
	Q_strlcpy(cl->pers.userinfo, "\\pp_play\\1", sizeof(cl->pers.userinfo));
	Progress_Connect(&players[slot], ids[slot - 1]);
	Progress_Begin(&players[slot]);
}

static void
Corner(int slot, const char *first, const char *second)
{
	char a[32] = "", b[32] = "";
	qboolean shown = Progress_BestLines(&players[slot], a, b);
	if (shown != (first != NULL) || (shown && (strcmp(a, first) || strncmp(b, second, strlen(second)))))
	{
		fprintf(stderr, "corner: '%s' '%s', expected '%s' '%s'\n", a, b, first ? first : "nothing", second);
		abort();
	}
	assert(strlen(b) <= 22);
}

static void
NextRound(void)
{
	Progress_NewRound();
	for (int i = 1; i <= 3; ++i)
	{
		memset(&clients[i - 1].deathmatch_round, 0, sizeof(clients[0].deathmatch_round));
		Progress_Begin(&players[i]);
	}
}

static void
TestRounds(void)
{
	Progress_Init();
	assert(!strcmp(published, "30 0 0 "));
	Join(1, "Theo");
	Join(2, "Mia");
	Join(3, "Finn");
	assert(!strcmp(told, "pp_progress \"\" 90 \"Resupply\" 25 0 0 0 0 \"\"\n"));

	/* Two frags are no record. The first real one is. */
	Round(1, 2, 60);
	Progress_MatchEnd();
	Corner(1, NULL, "");
	assert(!*Read(file));
	NextRound();
	Round(1, 9, 380);
	Progress_MatchEnd();
	Corner(1, "BEST SO FAR: 9", "Theo. WHO BEATS IT?");
	Corner(2, "BEST SO FAR: 9", "Theo. WHO BEATS IT?");
	assert(!strcmp(published, "30 9 380 Theo") && strstr(Read(file), "\"frags\": 9"));

	/* Equal and slower: not beaten. Equal and faster: beaten. */
	NextRound();
	Round(2, 9, 381);
	Progress_MatchEnd();
	Corner(1, "TO BEAT: 9 KILLS", "Theo, ");
	Corner(2, "YOUR BEST: 9", "TO BEAT: 9, Theo");
	NextRound();
	Round(2, 9, 302);
	Progress_MatchEnd();
	Corner(1, "NEW BEST: 9 KILLS", "IN 5:02, WAS 6:20");

	/* Two people beat it in one round. The awards look at both. */
	NextRound();
	Round(1, 17, 400);
	Round(2, 17, 390);
	Round(3, 12, 100);
	Progress_MatchEnd();
	Corner(3, "NEW BEST: 17 KILLS", "Mia, WAS 9");
	assert(!strcmp(published, "30 17 390 Mia"));
	NextRound();
	Round(3, 18, 390);
	Progress_MatchEnd();
	Corner(1, "NEW BEST: 18 KILLS", "Finn BEAT Mia (17)");

	/* Leaving early keeps the round. */
	NextRound();
	Round(1, 20, 100);
	Progress_Disconnect(&players[1]);
	assert(!strcmp(published, "30 20 100 Theo"));
	Progress_MatchEnd();
	Corner(2, "TO BEAT: 20 KILLS", "Theo, ");

	/* The awards fit with the longest names, or go without the corner. */
	Join(1, "ABCDEFGHIJKLMNO");
	NextRound();
	Round(1, 99998, 359999);
	for (int i = 0; i < 3; ++i)
	{
		Q_strlcpy(clients[i].pers.netname, "WWWWWWWWWWWWWWW", sizeof(clients[i].pers.netname));
		clients[i].quartermaster.progress.sprues = 2000000000;
	}
	DM_AwardMatchSprues();
	DM_SendAwards(&players[1]);
	assert(strlen(layout) < 1024 && strstr(layout, DM_WINNER_LAYOUT));
	const char *corner = strstr(layout, DM_BEST_LAYOUT);
	assert(corner && strstr(layout, DM_BEST_LAYOUT "\"NEW BEST: 99998 KILLS\" \"BY WWWWWWWWWWWWWWW\"\n"));
	assert(strstr(layout, DM_TABLE_LAYOUT "3 ") && layout[strlen(layout) - 1] == '\n');
	printf("Longest awards: %d of 1023 bytes\n", (int)strlen(layout));

	/* A mode of its own has no best round. */
	NextRound();
	dm_match_mode = MATCH_SURVIVAL;
	Round(2, 99999, 1);
	Progress_MatchEnd();
	Corner(2, NULL, "");
	dm_match_mode = MATCH_DEATHMATCH;
	Progress_Shutdown();
	assert(!strstr(Read(file), "99999"));
	puts("Best rounds: ties, two at once, leaving early and the awards passed");
}

static void
TestFile(void)
{
	/* Another server has the file. Ours waits, then compares again. */
	Write(file, "{\"version\":1,\"frags\":5,\"seconds\":100,\"name\":\"Nora\",\"profile\":\"\",\"date\":1}");
	Progress_Init();
	assert(!strcmp(published, "30 5 100 Nora"));
	Join(1, "Theo");
	Join(2, "Mia");
	Join(3, "Finn");
	FILE *lock = fopen("progression/main/records.lock", "ab");
	assert(lock && !flock(fileno(lock), LOCK_EX | LOCK_NB));
	Round(1, 7, 100);
	Progress_MatchEnd();
	Corner(1, "NEW BEST: 7 KILLS", "Theo BEAT Nora (5)");
	assert(strstr(Read(file), "Nora"));
	fclose(lock);
	level.framenum = 1000;
	Progress_Frame();
	assert(strstr(Read(file), "Theo"));

	NextRound();
	lock = fopen("progression/main/records.lock", "ab");
	assert(lock && !flock(fileno(lock), LOCK_EX | LOCK_NB));
	Round(1, 8, 100);
	Progress_MatchEnd();
	const char better[] = "{\"version\":1,\"frags\":30,\"seconds\":100,\"name\":\"Nora\",\"profile\":\"\",\"date\":1}";
	Write(file, better);
	fclose(lock);
	level.framenum = 1000;
	Progress_Frame();
	assert(!strcmp(Read(file), better) && !strcmp(published, "30 30 100 Nora"));

	/* A write that fails leaves the old file. It is tried again. */
	NextRound();
	assert(!mkdir("progression/main/records.json.tmp", 0700));
	Round(2, 31, 100);
	Progress_MatchEnd();
	assert(!strcmp(Read(file), better) && strstr(notes, "could not save the best round"));
	assert(!rmdir("progression/main/records.json.tmp"));
	level.framenum = 1010;
	Progress_Frame();
	assert(strstr(Read(file), "\"frags\": 31") && access("progression/main/records.json.tmp", F_OK));
	/* A cut temporary file from a killed server is never read. */
	Write("progression/main/records.json.tmp", "{\"version\":1,\"fra");
	Progress_Shutdown();
	Progress_Init();
	assert(!strcmp(published, "30 31 100 Mia"));
	Progress_Shutdown();

	/* Whatever cannot be read stays as it is, without a record. */
	const char *bad[] = {
		"", "{", "[]", "{\"version\":2,\"frags\":5,\"seconds\":1,\"name\":\"A\",\"date\":1}",
		"{\"version\":1,\"frags\":-5,\"seconds\":1,\"name\":\"A\",\"date\":1}",
		"{\"version\":1,\"frags\":5.5,\"seconds\":1,\"name\":\"A\",\"date\":1}",
		"{\"version\":1,\"frags\":5,\"seconds\":1e99,\"name\":\"A\",\"date\":1}",
		"{\"version\":1,\"frags\":5,\"seconds\":1,\"name\":7,\"date\":1}",
		"{\"version\":1,\"frags\":5,\"seconds\":1,\"name\":\"A\",\"date\":1e300}"
	};
	for (int i = 0; i < ARRLEN(bad); ++i)
	{
		Write(file, bad[i]);
		notes[0] = 0;
		Progress_Init();
		Join(1, "Theo");
		Round(1, 50, 10);
		Progress_MatchEnd();
		Corner(1, NULL, "");
		NextRound();
		Progress_Shutdown();
		assert(!strcmp(Read(file), bad[i]) && !strcmp(published, "30 0 0 "));
		const char *note = strstr(notes, "unreadable and stays");
		assert(note && !strstr(note + 1, "unreadable and stays"));
	}
	/* A name in the file is text from outside too. */
	Write(file, "{\"version\":1,\"frags\":5,\"seconds\":1,\"name\":\"a;b$\\\"c\\\\d\\ne%s verylongname\",\"date\":1}");
	Progress_Init();
	assert(!strcmp(published, "30 5 1 abcdes verylong"));
	Progress_Shutdown();
	assert(!remove(file));
	puts("The records file: lock busy, failed write, damaged and hostile contents passed");
}

static void
TestProfile(void)
{
	static const char profile[] = "progression/main/0123456789abcdef0123456789abcdef.json";

	/* The profile of an older game has none of the new fields. */
	char old[1024];
	snprintf(old, sizeof(old), "{\"version\":1,\"last_seen\":%lld,\"name\":\"Theo\",\"sprues\":90,"
		"\"owned_perks\":3,\"owned_ultimates\":0,\"preferred_perks\":1,\"preferred_ultimate\":0,"
		"\"reinforced_body\":0,\"reinforced_vest\":0,\"bandolier\":2,\"field_training\":0,\"lucky_soldier\":0,"
		"\"frags\":10,\"deaths\":1,\"best_streak\":2,\"health\":0,\"ammo\":0,\"sprues_found\":0}", (long long)time(NULL));
	Write(profile, old);
	Progress_Init();
	Join(1, "Theo");
	assert(clients[0].quartermaster.progress.sprues == 90 && clients[0].loadout.owned_perks == 3);
	if (strcmp(told, "pp_progress \"Item Magnet,Sprue Spree,Bandolier II\" 90 \"Resupply\" 25 0 0 0 0 \"\"\n"))
	{
		fprintf(stderr, "told: %s", told);
		abort();
	}

	/* The newest purchase comes first, also after a restart. */
	told[0] = 0;
	level.framenum = 2000;
	Progress_Frame();
	assert(!told[0]); /* nothing new */
	clients[0].quartermaster.progress.sprues = 10;
	clients[0].loadout.owned_perks |= 1 << PERK_SALVAGE;
	Progress_Frame();
	assert(!strncmp(told, "pp_progress \"Salvage,Item Magnet,Sprue Spree,+1\" 10 ", 50));
	clients[0].quartermaster.progress.tier[QM_BANDOLIER] = 3;
	Progress_Frame();
	assert(!strncmp(told, "pp_progress \"Bandolier III,Salvage,Item Magnet,+1\" 10 ", 52));
	Round(1, 6, 33);
	Progress_Disconnect(&players[1]);
	assert(strstr(Read(profile), "\"best_round_frags\": 6") && strstr(Read(profile), "\"best_round_seconds\": 33"));
	Join(1, "Theo");
	assert(strstr(told, "\"Bandolier III,Salvage,Item Magnet,+1\" 10 ") && strstr(told, " 6 33 6 33 \"Theo\"\n"));

	/* An older client hears nothing, a guest neither. */
	Progress_Disconnect(&players[1]);
	told[0] = 0;
	memset(&clients[0], 0, sizeof(clients[0]));
	Progress_Connect(&players[1], ids[0]);
	Progress_Begin(&players[1]);
	Progress_Frame();
	assert(!told[0]);
	Progress_Shutdown();

	rules = "off";
	Progress_Init();
	Join(1, "Theo");
	Round(1, 50, 10);
	Progress_MatchEnd();
	Corner(1, NULL, "");
	assert(!published[0] && !told[0]);
	Progress_Shutdown();
	puts("Profiles: older ones load, purchases keep their order, no persistence no lines");
}

int
main(void)
{
	Write("rulesets/league.json", "{\"progression\":{\"enabled\":true,\"retention_days\":30},"
		"\"economy\":{\"starting_sprues\":90}}");
	Write("rulesets/off.json", "{\"progression\":{\"enabled\":false}}");
	g_edicts = players;
	game.clients = clients;
	game.maxclients = 3;
	gi.cvar = Var;
	gi.cvar_forceset = Force;
	gi.dprintf = Print;
	gi.cprintf = Quiet;
	gi.WriteByte = WriteByte;
	gi.WriteString = WriteString;
	gi.unicast = Unicast;
	deathmatch = &on;
	TestRounds();
	TestFile();
	TestProfile();
	return 0;
}
