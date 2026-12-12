/* Plastic Platoon mission event log. GPL version 2 or later.
 *
 * One line per campaign event (level start and end, deaths, downs, revives,
 * squad retries, checkpoints) appended to mission-events.log in the engine's
 * write directory (fs_writedir: where configs and saves go), so
 * difficulty spikes can be found from real play. Nothing is shown on screen.
 * Deathmatch goes to match-events.log instead (see the end of this file).
 * sv_mission_log 0 turns the mission log off.
 *
 * Line format, space separated key=value after a UTC timestamp:
 *   2026-12-02T14:03:11Z map=pp_garden t=123.4 event=death player="Sarge"
 *     pos=-1437,-332,-847 mod=3 by=monster_soldier
 */

#include <stdarg.h>
#include <time.h>

#include "../header/local.h"

static cvar_t *sv_mission_log;
static qboolean open_failed;

static qboolean
MissionLog_Enabled(void)
{
	if (!sv_mission_log)
	{
		sv_mission_log = gi.cvar("sv_mission_log", "1", 0);
	}

	return sv_mission_log->value != 0 && !deathmatch->value;
}

static void
MissionLog_Write(const char *event, const edict_t *ent, const char *format, ...)
{
	char path[MAX_OSPATH], stamp[32], extra[256] = "";
	cvar_t *game, *writedir;
	time_t now;
	struct tm *utc;
	FILE *f;

	if (!MissionLog_Enabled())
	{
		return;
	}

	if (format)
	{
		va_list args;

		va_start(args, format);
		vsnprintf(extra, sizeof(extra), format, args);
		va_end(args);
	}

	/* The engine's write directory (where configs and saves go); older
	 * engines without fs_writedir keep the cwd-relative game directory. */
	writedir = gi.cvar("fs_writedir", "", 0);
	if (writedir->string[0])
	{
		Com_sprintf(path, sizeof(path), "%s/mission-events.log", writedir->string);
	}
	else
	{
		game = gi.cvar("game", "", 0);
		Com_sprintf(path, sizeof(path), "%s/mission-events.log",
			game->string[0] ? game->string : GAMEVERSION);
	}

	f = Q_fopen(path, "ab");
	if (!f)
	{
		if (!open_failed)
		{
			gi.dprintf("Mission log: can't open %s, not logging.\n", path);
			open_failed = true;
		}

		return;
	}

	open_failed = false;

	now = time(NULL);
	utc = gmtime(&now);
	if (!utc || !strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%SZ", utc))
	{
		Q_strlcpy(stamp, "-", sizeof(stamp));
	}

	fprintf(f, "%s map=%s t=%.1f event=%s", stamp, level.mapname, level.time, event);
	if (ent && ent->client)
	{
		char safe_name[sizeof(ent->client->pers.netname)];
		const char *in = ent->client->pers.netname;
		size_t i;

		for (i = 0; *in && i < sizeof(safe_name) - 1; in++)
		{
			unsigned char c = (unsigned char)*in;
			safe_name[i++] = (c < ' ' || c > 0x7E || c == '"' || c == '\\') ? '?' : (char)c;
		}
		safe_name[i] = '\0';
		fprintf(f, " player=\"%s\" pos=%d,%d,%d", safe_name,
			(int)ent->s.origin[0], (int)ent->s.origin[1], (int)ent->s.origin[2]);
	}
	if (extra[0])
	{
		fprintf(f, " %s", extra);
	}
	fputc('\n', f);
	fclose(f);
}

void
MissionLog_LevelStart(void)
{
	MissionLog_Write("level_start", NULL, "skill=%d coop=%d", (int)skill->value,
		coop->value ? 1 : 0);
}

void
MissionLog_LevelEnd(void)
{
	MissionLog_Write("level_end", NULL, "kills=%d/%d secrets=%d/%d", level.killed_monsters,
		level.total_monsters, level.found_secrets, level.total_secrets);
}

void
MissionLog_Death(const edict_t *player, const edict_t *attacker, int mod)
{
	MissionLog_Write("death", player, "mod=%d by=%s", mod,
		attacker && attacker != player && attacker->classname ? attacker->classname : "self");
}

void
MissionLog_Event(const char *event, const edict_t *player, const char *detail)
{
	MissionLog_Write(event, player, detail ? "%s" : NULL, detail);
}

/*
 * Deathmatch match log: match-events.log in the write directory's logs/
 * (or the write directory itself when logs/ cannot be opened), one line per kill and per
 * player at the end of a match, so weapon balance can be read from real play
 * (time to kill by weapon, range, who wins) instead of guessed. sv_match_log 0
 * turns it off. Same line format as the mission log.
 *
 *   2026-12-06T20:11:03Z map=pp_sandbox2 t=312.4 event=kill killer="Sam" victim="A1"
 *     killer_bot=0 victim_bot=1 mod=4 weapon="SMG" range=412 ttk=1.40 dmg=104 killer_hp=63 victim_maxhp=100
 *   ... event=score player="Sam" bot=0 score=25 deaths=11 sprues=380
 *
 * ttk is the time from the first damage the killer did to this victim to the
 * death, restarting when the fight went quiet for 3 s or another player took over.
 * weapon is what the killer held when the victim died; mod is what dealt the blow
 * (a rocket fired before a weapon switch still reads as the new weapon).
 */

static cvar_t *sv_match_log;

typedef struct
{
	int attacker; /* playernum + 1 of whoever is hurting this player; 0 = nobody */
	float first, last;
	int total;
} match_fire_t;

static match_fire_t match_fire[MAX_CLIENTS];

static qboolean
MatchLog_Enabled(void)
{
	if (!sv_match_log)
	{
		sv_match_log = gi.cvar("sv_match_log", "1", 0);
	}

	return sv_match_log->value != 0 && deathmatch->value;
}

static int match_log_dir; /* which place worked: 1 = <dir>/logs, 2 = <dir>, 0 = not tried */

static void
MatchLog_Write(const char *event, const char *format, ...)
{
	char path[MAX_OSPATH], stamp[32], extra[384] = "";
	const char *dir;
	cvar_t *game;
	time_t now;
	struct tm *utc;
	FILE *f;
	va_list args;

	if (!MatchLog_Enabled())
	{
		return;
	}

	va_start(args, format);
	vsnprintf(extra, sizeof(extra), format, args);
	va_end(args);

	/* The engine's write directory when it has one, else the game directory
	 * relative to the cwd. A hardened server may only be allowed to write
	 * <dir>/logs, so that is tried first. */
	game = gi.cvar("fs_writedir", "", 0);
	if (!game->string[0])
	{
		game = gi.cvar("game", "", 0);
	}
	dir = game->string[0] ? game->string : GAMEVERSION;

	f = NULL;
	if (match_log_dir != 2)
	{
		Com_sprintf(path, sizeof(path), "%s/logs/match-events.log", dir);
		f = Q_fopen(path, "ab");
		if (f)
		{
			match_log_dir = 1;
		}
	}
	if (!f && match_log_dir != 1)
	{
		Com_sprintf(path, sizeof(path), "%s/match-events.log", dir);
		f = Q_fopen(path, "ab");
		if (f)
		{
			match_log_dir = 2;
		}
	}
	if (!f)
	{
		return;
	}

	now = time(NULL);
	utc = gmtime(&now);
	if (!utc || !strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%SZ", utc))
	{
		Q_strlcpy(stamp, "-", sizeof(stamp));
	}

	fprintf(f, "%s map=%s t=%.1f event=%s %s\n", stamp, level.mapname, level.time, event, extra);
	fclose(f);
}

/* A name goes into a quoted field: no quote or control characters. */
static const char *
MatchLog_Name(const edict_t *ent)
{
	static char names[2][32];
	static int next;
	char *out = names[next++ & 1];
	const char *in = ent && ent->client ? ent->client->pers.netname : "";
	size_t i;

	for (i = 0; *in && i < sizeof(names[0]) - 1; in++)
	{
		unsigned char c = (unsigned char)*in;
		out[i++] = (c < ' ' || c > 0x7E || c == '"' || c == '\\') ? '?' : (char)c;
	}
	out[i] = '\0';

	return out;
}

void
MatchLog_Damage(const edict_t *victim, const edict_t *attacker, int damage)
{
	match_fire_t *fire;
	int index = (int)(victim - g_edicts) - 1;

	if (!MatchLog_Enabled() || !attacker || !attacker->client || victim == attacker ||
		index < 0 || index >= MAX_CLIENTS || damage <= 0)
	{
		return;
	}

	fire = &match_fire[index];
	/* a new attacker, a fight gone quiet, or one from before a map change */
	if (fire->attacker != (int)(attacker - g_edicts) || level.time - fire->last > 3.0f ||
		level.time < fire->last)
	{
		fire->attacker = (int)(attacker - g_edicts);
		fire->first = level.time;
		fire->total = 0;
	}
	fire->last = level.time;
	fire->total += damage;
}

void
MatchLog_Kill(const edict_t *victim, const edict_t *attacker, int mod)
{
	match_fire_t *fire;
	int index = (int)(victim - g_edicts) - 1;
	const gitem_t *weapon;
	vec3_t delta;

	if (!MatchLog_Enabled() || index < 0 || index >= MAX_CLIENTS)
	{
		return;
	}

	fire = &match_fire[index];
	if (level.time < fire->first)
	{
		memset(fire, 0, sizeof(*fire)); /* from before a map change */
	}
	if (!attacker || !attacker->client || attacker == victim)
	{
		MatchLog_Write("death", "victim=\"%s\" victim_bot=%d mod=%d by=%s", MatchLog_Name(victim),
			(victim->svflags & SVF_BOT) ? 1 : 0, mod,
			attacker && attacker != victim && attacker->classname ? attacker->classname : "self");
		memset(fire, 0, sizeof(*fire));
		return;
	}

	VectorSubtract(attacker->s.origin, victim->s.origin, delta);
	weapon = attacker->client->pers.weapon;
	MatchLog_Write("kill",
		"killer=\"%s\" victim=\"%s\" killer_bot=%d victim_bot=%d mod=%d weapon=\"%s\" "
		"range=%d ttk=%.2f dmg=%d killer_hp=%d victim_maxhp=%d",
		MatchLog_Name(attacker), MatchLog_Name(victim), (attacker->svflags & SVF_BOT) ? 1 : 0,
		(victim->svflags & SVF_BOT) ? 1 : 0, mod, weapon && weapon->pickup_name ? weapon->pickup_name : "-",
		(int)VectorLength(delta),
		fire->attacker == (int)(attacker - g_edicts) ? level.time - fire->first : 0.0f,
		fire->attacker == (int)(attacker - g_edicts) ? fire->total : 0, attacker->health,
		victim->max_health);
	memset(fire, 0, sizeof(*fire));
}

void
MatchLog_MatchEnd(void)
{
	int i;

	for (i = 1; i <= game.maxclients; i++)
	{
		const edict_t *ent = &g_edicts[i];

		if (ent->inuse && ent->client && ent->client->pers.connected && !ent->client->resp.spectator)
		{
			MatchLog_Write("score", "player=\"%s\" bot=%d score=%d deaths=%d sprues=%d", MatchLog_Name(ent),
				(ent->svflags & SVF_BOT) ? 1 : 0, ent->client->resp.score,
				ent->client->deathmatch_round.stats[DM_DEATHS], ent->client->quartermaster.progress.sprues);
		}
	}
	if (DM_IsTeamMatch())
	{
		MatchLog_Write("team_score", "green=%d red=%d", DM_TeamScore(PP_TEAM_GREEN), DM_TeamScore(PP_TEAM_RED));
	}
	memset(match_fire, 0, sizeof(match_fire));
}

void
MatchLog_Reset(void)
{
	memset(match_fire, 0, sizeof(match_fire));
}

void
MatchLog_ResetPlayer(const edict_t *ent)
{
	int index;

	if (!ent || !g_edicts)
	{
		return;
	}

	index = (int)(ent - g_edicts) - 1;
	if (index >= 0 && index < MAX_CLIENTS)
	{
		memset(&match_fire[index], 0, sizeof(match_fire[index]));
	}
}
