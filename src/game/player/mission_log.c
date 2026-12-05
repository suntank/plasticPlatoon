/* Plastic Platoon mission event log. GPL version 2 or later.
 *
 * One line per campaign event (level start and end, deaths, downs, revives,
 * squad retries, checkpoints) appended to mission-events.log in the engine's
 * write directory (fs_writedir: where configs and saves go), so
 * difficulty spikes can be found from real play. Nothing is shown on screen.
 * Deathmatch is not logged. sv_mission_log 0 turns it off.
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
		fprintf(f, " player=\"%s\" pos=%d,%d,%d", ent->client->pers.netname,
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
