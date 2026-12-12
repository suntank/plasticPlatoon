/* Match rules on the real game code (deathmatch.c, quartermaster.c, g_combat.c,
 * mission_log.c), one test function per rule. */
#include "../../src/game/header/local.h"
#include <assert.h>
#include <sys/stat.h>
#include <unistd.h>

static cvar_t zero, one = {.value = 1}, empty = {.string = ""};
static cvar_t *Cvar(const char *name, const char *value, int flags)
{
	static cvar_t vars[16];
	static char names[16][32];
	(void)flags;
	for (int i = 0; i < 16; i++)
	{
		if (!names[i][0])
		{
			Q_strlcpy(names[i], name, sizeof(names[i]));
			vars[i].name = names[i];
			vars[i].string = (char *)value;
			vars[i].value = (float)atof(value);
			return &vars[i];
		}
		if (!strcmp(names[i], name)) return &vars[i];
	}
	return &zero;
}
static int image_index(char *name) { (void)name; return 1; }
static int sound_index(char *name) { (void)name; return 1; }
static void config_string(int index, char *value) { (void)index; (void)value; }
static void write_byte(int value) { (void)value; }
static void write_short(int value) { (void)value; }
static void write_string(char *value) { (void)value; }
static void write_position(vec3_t value) { (void)value; }
static void write_dir(vec3_t value) { (void)value; }
static void multicast(vec3_t origin, multicast_t to) { (void)origin; (void)to; }
static void unicast(edict_t *ent, qboolean reliable) { (void)ent; (void)reliable; }
static void sound(edict_t *ent, int channel, int index, float volume, float attenuation, float offset)
{
	(void)ent; (void)channel; (void)index; (void)volume; (void)attenuation; (void)offset;
}
static void cprintf(edict_t *ent, int level, const char *fmt, ...) { (void)ent; (void)level; (void)fmt; }
static int dprintf_calls;
static void dprintf_stub(const char *fmt, ...) { (void)fmt; dprintf_calls++; }
static void pain(edict_t *self, edict_t *other, float kick, int damage)
{
	(void)self; (void)other; (void)kick; (void)damage;
}

static void
Player(edict_t *ent, gclient_t *client)
{
	memset(ent, 0, sizeof(*ent));
	memset(client, 0, sizeof(*client));
	ent->client = client;
	ent->inuse = true;
	ent->takedamage = DAMAGE_AIM;
	ent->health = ent->max_health = 100;
	ent->pain = pain;
	client->pers.connected = true;
}

static void
Shoot(edict_t *attacker, edict_t *target, int damage)
{
	vec3_t dir = {1, 0, 0}, normal = {-1, 0, 0};

	T_Damage(target, attacker, attacker, dir, target->s.origin, normal, damage, 0,
		DAMAGE_NO_KNOCKBACK | DAMAGE_BULLET, MOD_MACHINEGUN);
}

static void
TestBounty(edict_t *killer, edict_t *victim)
{
	quartermaster_progress_t *wallet = &killer->client->quartermaster.progress;

	victim->client->deathmatch_round.streak = 3;
	DM_RecordDeath(victim);
	assert(victim->client->deathmatch_round.streak == 0);
	assert(victim->client->deathmatch_round.ended_streak == 3);

	/* First frag of the killer's life: 5, plus 3 kills x 2 for the bounty. */
	wallet->sprues = 0;
	DM_RewardFrag(killer, victim);
	assert(wallet->sprues == 11);

	/* No streak, no bounty; the killer's own streak still grows the base. */
	DM_RecordDeath(victim);
	DM_RewardFrag(killer, victim);
	assert(wallet->sprues == 11 + 6);

	Cvar("sv_streak_bounty", "", 0)->value = 0;
	victim->client->deathmatch_round.streak = 4;
	DM_RecordDeath(victim);
	DM_RewardFrag(killer, victim);
	assert(wallet->sprues == 17 + 7);
	Cvar("sv_streak_bounty", "", 0)->value = 2;
	puts("Streak bounty passed");
}

static void
TestOneTierPerVisit(edict_t *player)
{
	quartermaster_t *shop = &player->client->quartermaster;
	const usercmd_t release = {0}, buy = {.buttons = BUTTON_ATTACK};

	level.intermission_state = INTERMISSION_QUARTERMASTER;
	shop->progress.sprues = 5000;
	QM_Enter(player);
	QM_Shortcut(player, "1"); /* Upgrades, first row */
	QM_Input(player, &release);
	QM_Input(player, &buy);
	assert(shop->progress.tier[0] == 1);
	QM_Input(player, &release);
	QM_Input(player, &buy);
	assert(shop->progress.tier[0] == 1); /* refused: one tier per visit */
	QM_Shortcut(player, "down");
	QM_Input(player, &release);
	QM_Input(player, &buy);
	assert(shop->progress.tier[1] == 1); /* another track is fine */

	QM_Enter(player); /* next round's visit */
	QM_Shortcut(player, "1");
	QM_Input(player, &release);
	QM_Input(player, &buy);
	assert(shop->progress.tier[0] == 2);
	level.intermission_state = 0;
	puts("One upgrade tier per track per deathmatch shop visit passed");
}

static void
TestSpawnProtection(edict_t *shooter, edict_t *target)
{
	level.framenum = 100;
	target->health = 100;
	target->client->spawn_protect_framenum = 115;
	assert(DM_SpawnProtected(target));
	Shoot(shooter, target, 30);
	assert(target->health == 100);
	Shoot(target, target, 10); /* own splash still hurts */
	assert(target->health == 90);
	level.framenum = 115;
	Shoot(shooter, target, 30);
	assert(target->health == 60);
	puts("Spawn protection passed");
}

/* Deathmatch kills and final scores go to match-events.log with the time
 * to kill and the damage the killer did in that fight. */
static void
TestMatchLog(edict_t *killer, edict_t *victim)
{
	char line[512], kill[512] = "", score[512] = "", team[512] = "";
	FILE *f;

	deathmatch = &one;
	Cvar("fs_writedir", "", 0)->string = ""; /* the game directory */
	Q_strlcpy(level.mapname, "pp_test", sizeof(level.mapname));
	Q_strlcpy(killer->client->pers.netname, "Ace", sizeof(killer->client->pers.netname));
	Q_strlcpy(victim->client->pers.netname, "Bo\"b", sizeof(victim->client->pers.netname));
	killer->client->resp.score = 7;
	level.time = 20.0f;
	MatchLog_Damage(victim, killer, 40);
	level.time = 20.5f;
	MatchLog_Damage(victim, killer, 60);
	MatchLog_Kill(victim, killer, MOD_MACHINEGUN);
	/* a stale fight from an earlier map (a later level.time) is not this one */
	level.time = 30.0f;
	MatchLog_Damage(killer, victim, 10);
	level.time = 2.0f;
	MatchLog_Damage(killer, victim, 25);
	MatchLog_Kill(killer, victim, MOD_MACHINEGUN);
	game.maxclients = 2;
	MatchLog_MatchEnd();
	/* a team match also logs both team totals */
	sv_team_deathmatch = &one;
	Q_strlcpy(killer->client->pers.userinfo, "\\skin\\soldier/red", sizeof(killer->client->pers.userinfo));
	DM_ResetTeamScores();
	DM_ChangeScore(killer, 3);
	MatchLog_MatchEnd();
	sv_team_deathmatch = NULL;
	DM_ResetTeamScores();
	game.maxclients = 0;

	f = fopen("baseq2/match-events.log", "rb");
	assert(f);
	while (fgets(line, sizeof(line), f))
	{
		if (strstr(line, " event=kill ") && strstr(line, "killer=\"Ace\""))
			Q_strlcpy(kill, line, sizeof(kill));
		if (strstr(line, " event=score ") && strstr(line, "player=\"Ace\""))
			Q_strlcpy(score, line, sizeof(score));
		if (strstr(line, " event=team_score "))
			Q_strlcpy(team, line, sizeof(team));
		if (strstr(line, " event=kill ") && strstr(line, "killer=\"Bo?b\""))
			assert(strstr(line, " ttk=0.00 dmg=25 "));
	}
	fclose(f);
	assert(strstr(kill, " map=pp_test ") && strstr(kill, " victim=\"Bo?b\" ") &&
		strstr(kill, " ttk=0.50 dmg=100 "));
	assert(strstr(score, " score=7 ") || strstr(score, " score=10 "));
	assert(strstr(team, " green=0 red=3"));
	puts("Match event log passed");
}

static void
TestMissionLog(edict_t *player)
{
	char line[512];
	FILE *f;

	deathmatch = &zero;
	Q_strlcpy(level.mapname, "pp_test", sizeof(level.mapname));
	Q_strlcpy(player->client->pers.netname, "Sarge", sizeof(player->client->pers.netname));
	MissionLog_Event("checkpoint", player, "checkpoint=gate");
	MissionLog_Death(player, NULL, MOD_FALLING);
	f = fopen("baseq2/mission-events.log", "rb");
	assert(f);
	assert(fgets(line, sizeof(line), f));
	assert(strstr(line, " map=pp_test ") && strstr(line, " event=checkpoint ") &&
		strstr(line, " player=\"Sarge\" ") && strstr(line, " checkpoint=gate\n"));
	assert(fgets(line, sizeof(line), f) && strstr(line, " event=death ") && strstr(line, " by=self"));
	fclose(f);

	deathmatch = &one; /* deathmatch is not logged */
	MissionLog_Event("checkpoint", player, NULL);
	f = fopen("baseq2/mission-events.log", "rb");
	assert(f && fgets(line, sizeof(line), f) && fgets(line, sizeof(line), f) &&
		!fgets(line, sizeof(line), f));
	fclose(f);
	deathmatch = &zero;
	puts("Mission event log passed");
}

/* With the engine's fs_writedir the log lands there, wherever the game was
 * launched from; an unwritable directory warns once instead of failing silently. */
static void
TestMissionLogWriteDir(edict_t *player)
{
	char cwd[MAX_OSPATH], writedir[MAX_OSPATH], path[MAX_OSPATH], line[512];
	cvar_t *var;
	FILE *f;

	assert(getcwd(cwd, sizeof(cwd)));
	snprintf(writedir, sizeof(writedir), "%s/home", cwd);
	snprintf(path, sizeof(path), "%s/mission-events.log", writedir);
	assert(mkdir(writedir, 0700) == 0 && mkdir("elsewhere", 0700) == 0);
	var = Cvar("fs_writedir", "", 0);
	var->string = writedir;

	assert(chdir("elsewhere") == 0); /* launched from outside the game directory */
	MissionLog_Event("checkpoint", player, "checkpoint=bridge");
	assert(chdir(cwd) == 0);
	f = fopen(path, "rb");
	assert(f && fgets(line, sizeof(line), f) && strstr(line, " checkpoint=bridge\n") &&
		!fgets(line, sizeof(line), f));
	fclose(f);
	f = fopen("elsewhere/baseq2/mission-events.log", "rb");
	assert(!f);

	var->string = "/nonexistent/mission-log-test";
	dprintf_calls = 0;
	MissionLog_Event("checkpoint", player, NULL);
	MissionLog_Event("checkpoint", player, NULL);
	assert(dprintf_calls == 1);
	var->string = writedir;
	MissionLog_Event("checkpoint", player, NULL);
	var->string = "/nonexistent/mission-log-test";
	MissionLog_Event("checkpoint", player, NULL); /* warns again after a success */
	assert(dprintf_calls == 2);
	puts("Mission event log in fs_writedir passed");
}

static void
TestCoopFriendlyVehicleOnly(edict_t *shooter, edict_t *driver, edict_t *other)
{
	cvar_t noff = {.value = DF_NO_FRIENDLY_FIRE};
	cvar_t *saved_deathmatch = deathmatch;
	cvar_t *saved_coop = coop;
	cvar_t *saved_dmflags = dmflags;

	deathmatch = &zero;
	coop = &one;
	dmflags = &noff;

	/* Triggered non-vehicle entity with another player as activator still takes damage. */
	memset(other, 0, sizeof(*other));
	other->inuse = true;
	other->takedamage = DAMAGE_YES;
	other->health = other->max_health = 100;
	other->classname = "func_explosive";
	other->activator = driver;
	Shoot(shooter, other, 25);
	assert(other->health == 75);

	/* A player's driven vehicle IS treated as friendly. */
	driver->client->tank = other;
	Shoot(shooter, other, 25);
	assert(other->health == 75);
	driver->client->tank = NULL;

	driver->client->jeep = other;
	Shoot(shooter, other, 25);
	assert(other->health == 75);
	driver->client->jeep = NULL;

	other->classname = "vehicle_plastic_helicopter";
	driver->target_ent = other;
	Shoot(shooter, other, 25);
	assert(other->health == 75);
	driver->target_ent = NULL;

	deathmatch = saved_deathmatch;
	coop = saved_coop;
	dmflags = saved_dmflags;
	puts("Co-op friendly vehicle check passed");
}

int
main(void)
{
	static edict_t edicts[4];
	static gclient_t clients[3];

	g_edicts = edicts;
	deathmatch = &one;
	coop = dmflags = skill = &zero;
	maxclients = &zero;
	(void)empty;
	gi.cvar = Cvar;
	gi.imageindex = image_index;
	gi.soundindex = sound_index;
	gi.configstring = config_string;
	gi.WriteByte = write_byte;
	gi.WriteShort = write_short;
	gi.WriteString = write_string;
	gi.WritePosition = write_position;
	gi.WriteDir = write_dir;
	gi.multicast = multicast;
	gi.unicast = unicast;
	gi.sound = sound;
	gi.cprintf = cprintf;
	gi.dprintf = dprintf_stub;
	InitItems();
	SetItemNames();
	Cvar("sv_streak_bounty", "2", 0);

	Player(&edicts[1], &clients[1]);
	Player(&edicts[2], &clients[2]);
	TestBounty(&edicts[1], &edicts[2]);
	TestOneTierPerVisit(&edicts[1]);
	TestSpawnProtection(&edicts[1], &edicts[2]);
	TestCoopFriendlyVehicleOnly(&edicts[1], &edicts[2], &edicts[3]);
	TestMatchLog(&edicts[1], &edicts[2]);
	TestMissionLog(&edicts[1]);
	TestMissionLogWriteDir(&edicts[1]);
	return 0;
}
