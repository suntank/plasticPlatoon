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
	[DM_FRAGS] = {"Most Frags", 50},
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

void
DM_ChangeScore(edict_t *player, int delta)
{
	player->client->resp.score += delta;
	if (!DM_IsTeamMatch() || level.intermissiontime || !DM_IsPlayer(player))
	{
		return;
	}

	const char *skin = Info_ValueForKey(player->client->pers.userinfo, "skin");
	const char *color = strchr(skin, '/');
	pp_team_t team = color ? PP_TeamFromColor(color + 1) : PP_TEAM_AUTO;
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
DM_RewardFrag(edict_t *player, const edict_t *victim)
{
	int reward = 5;
	deathmatch_round_t *round = &player->client->deathmatch_round;

	if (level.intermissiontime || !DM_IsPlayer(player))
	{
		return;
	}

	/* A kill from a projectile still in flight earns the base payout after death. */
	if (player->health > 0 && !player->deadflag)
	{
		reward += Q_min(round->streak, INT_MAX - reward);
		DM_AddStat(&round->streak, 1);
		round->stats[DM_STREAK] = Q_max(round->stats[DM_STREAK], round->streak);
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
	DM_AddStat(&round->stats[DM_FRAGS], 1);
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
			DM_AddStat(&client->quartermaster.progress.sprues, awards[award].sprues);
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
			Com_sprintf(winner, sizeof(winner), "%.8s / %d-way tie (%d)",
				won ? "You" : results[i].name, results[i].winners, results[i].best);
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
			awards[i].sprues, 52 + i * 25, winner), sizeof(layout));
	}
	if (!client->resp.spectator)
	{
		Q_strlcat(layout, va("yv 207 string2 \"+%d awards   %d Sprues total\" ",
			balance - start, balance), sizeof(layout));
		Q_strlcat(layout, "yv 220 string \"Quartermaster opens next\" ", sizeof(layout));
	}
	/* A comment keeps the existing positioned strings usable by older clients. */
	if (match_winner.count)
	{
		Q_strlcat(layout, va(DM_WINNER_LAYOUT "%d %d \"%s\" \"%s\" %d %d\n", match_winner.count,
			match_winner.score, match_winner.names[0], match_winner.names[1],
			match_winner.playernums[0], match_winner.playernums[1]), sizeof(layout));
	}
	gi.WriteByte(svc_layout);
	gi.WriteString(layout);
}
