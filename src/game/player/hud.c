/*
 * Copyright (C) 1997-2001 Id Software, Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or (at
 * your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA
 * 02111-1307, USA.
 *
 * =======================================================================
 *
 * HUD, deathmatch scoreboard, help computer and intermission stuff.
 *
 * =======================================================================
 */

#include <stdint.h>

#include "../header/local.h"

/* Team awards share a layout but each connection gets its own soundtrack.
 * Use the final scores even when the time limit ended the match. */
static void
SendTeamAwardsMusic(edict_t *ent)
{
	pp_team_t side = DM_PlayerTeam(ent);
	int green = DM_TeamScore(PP_TEAM_GREEN), red = DM_TeamScore(PP_TEAM_RED);
	qboolean lost = !ent->client->resp.spectator &&
		((side == PP_TEAM_GREEN && green < red) || (side == PP_TEAM_RED && red < green));

	gi.WriteByte(svc_configstring);
	gi.WriteShort(CS_CDTRACK);
	gi.WriteString(lost ? PP_DM_MUSIC_PREFIX PP_ROUND_LOST_MUSIC :
			PP_DM_MUSIC_PREFIX PP_MISSION_COMPLETE_MUSIC);
	gi.unicast(ent, true);
}

void
MoveClientToIntermission(edict_t *ent)
{
	if (!ent)
	{
		return;
	}

	DM_LeaveMount(ent);
	PP_Tank_ReleaseDriver(ent);
	PP_Jeep_ReleaseDriver(ent);
	PP_HelicopterExit(ent, true);

	if (deathmatch->value || coop->value)
	{
		ent->client->showscores = true;
	}

	VectorCopy(level.intermission_origin, ent->s.origin);
	ent->client->ps.pmove.origin[0] = level.intermission_origin[0] * 8;
	ent->client->ps.pmove.origin[1] = level.intermission_origin[1] * 8;
	ent->client->ps.pmove.origin[2] = level.intermission_origin[2] * 8;
	VectorCopy(level.intermission_angle, ent->client->ps.viewangles);
	ent->client->ps.pmove.pm_type = PM_FREEZE;
	ent->client->ps.gunindex = 0;
	ent->client->ps.blend[3] = 0;
	ent->client->ps.rdflags &= ~RDF_UNDERWATER;

	/* clean up powerup info */
	ent->client->quad_framenum = 0;
	ent->client->invincible_framenum = 0;
	ent->client->breather_framenum = 0;
	ent->client->enviro_framenum = 0;
	ent->client->grenade_blew_up = false;
	ent->client->grenade_time = 0;

	ent->viewheight = 0;
	ent->s.modelindex = 0;
	ent->s.modelindex2 = 0;
	ent->s.modelindex3 = 0;
	ent->s.modelindex = 0;
	ent->s.effects = 0;
	ent->s.sound = 0;
	ent->solid = SOLID_NOT;
	if (deathmatch->value)
	{
		ent->takedamage = DAMAGE_NO;
		ent->client->respawn_shop = false;
		ent->client->showinventory = false;
		ent->client->showscores = false;
	}

	gi.linkentity(ent);

	/* add the layout */
	if (DM_ShowAwards(ent))
	{
		if (!(ent->svflags & SVF_BOT))
		{
			if (DM_IsTeamMatch())
				SendTeamAwardsMusic(ent);
			DM_SendAwards(ent);
			gi.unicast(ent, true);
		}
	}
	else if (level.intermission_state == INTERMISSION_QUARTERMASTER)
	{
		if (QM_Campaign()) Campaign_Complete(ent->client);
		QM_Enter(ent);
	}
	else if (deathmatch->value || (coop->value && level.intermission_state != INTERMISSION_RETURN_TO_BASE))
	{
		DeathmatchScoreboardMessage(ent, NULL);
		gi.unicast(ent, true);
	}
}

void
BeginIntermission(edict_t *targ)
{
	int i;
	edict_t *ent;
	qboolean mission_complete;
	qboolean new_unit;

	if (!targ)
	{
		return;
	}

	if (level.intermissiontime)
	{
		return; /* already activated */
	}

	Base_CloseAll();
	MissionLog_LevelEnd();
	game.autosaved = false;

	/* respawn any dead clients */
	for (i = 0; i < maxclients->value; i++)
	{
		edict_t *client;

		client = g_edicts + 1 + i;

		if (!client->inuse)
		{
			continue;
		}

		if (QM_Campaign()) Campaign_ResetEffects(client->client);
		if (Coop_RescueActive())
		{
			Coop_PrepareTransition(client);
		}
		if (!deathmatch->value && client->health <= 0)
		{
			respawn(client);
		}
	}

	level.intermissiontime = level.time;
	level.changemap = targ->map;
	/* Earlier Swing saves ended at the demo card or looped back to Garden. */
	if (level.changemap && QM_Campaign() && !Q_stricmp(level.mapname, "pp_swing_extraction") &&
		(!Q_stricmp(level.changemap, "*" PP_DEMO_END_CARD) ||
		 !Q_stricmp(level.changemap, "*pp_garden_infiltration")))
		level.changemap = BASE_RETURN;
	new_unit = level.changemap && strchr(level.changemap, '*') != NULL;

	/* Deployment and the Sandbreak debrief already have their own flow. */
	mission_complete = level.changemap && QM_Campaign() &&
		Q_stricmp(level.mapname, BASE_MAP) &&
		Q_stricmp(level.mapname, "pp_sandbreak_end") &&
		Q_stricmp(level.changemap, "pp_sandbreak_end");

	if (new_unit)
	{
		if (coop->value)
		{
			for (i = 0; i < maxclients->value; i++)
			{
				int n;
				edict_t *client;

				client = g_edicts + 1 + i;

				if (!client->inuse)
				{
					continue;
				}

				/* strip players of all keys between units */
				for (n = 0; n < game.num_items; n++)
				{
					if (itemlist[n].flags & IT_KEY)
					{
						client->client->pers.inventory[n] = 0;
					}
				}

				client->client->pers.power_cubes = 0;
			}
		}
	}
	if (!deathmatch->value && !mission_complete &&
		(!new_unit || !Q_stricmp(level.mapname, BASE_MAP)))
	{
		level.intermission_state = INTERMISSION_EXIT; /* go immediately to the next level */
		return;
	}

	level.intermission_state = mission_complete ? INTERMISSION_QUARTERMASTER :
		INTERMISSION_WAITING;
	if (deathmatch->value)
	{
		level.intermission_state = INTERMISSION_DM_AWARDS;
		DM_AwardMatchSprues();
		if (!DM_IsTeamMatch())
			gi.configstring(CS_CDTRACK, PP_DM_MUSIC_PREFIX PP_MISSION_COMPLETE_MUSIC);
	}
	else if (mission_complete)
	{
		/* The footlockers take the place of a second shop after extraction. */
		if (!Q_stricmp(level.changemap, BASE_RETURN))
			level.intermission_state = INTERMISSION_RETURN_TO_BASE;
		gi.configstring(CS_CDTRACK, PP_MISSION_COMPLETE_MUSIC);
	}

	/* find an intermission spot */
	ent = G_Find(NULL, FOFS(classname), "info_player_intermission");

	if (!ent)
	{
		/* the map creator forgot to put in an intermission point... */
		ent = G_Find(NULL, FOFS(classname), "info_player_start");

		if (!ent)
		{
			ent = G_Find(NULL, FOFS(classname), "info_player_deathmatch");
		}
	}
	else
	{
		/* chose one of four spots */
		i = randk() & 3;

		while (i--)
		{
			ent = G_Find(ent, FOFS(classname), "info_player_intermission");

			if (!ent) /* wrap around the list */
			{
				ent = G_Find(ent, FOFS(classname), "info_player_intermission");
			}
		}
	}

	VectorCopy(ent->s.origin, level.intermission_origin);
	VectorCopy(ent->s.angles, level.intermission_angle);

	/* In fact1 the intermission collides
	   with an area portal, resulting in
	   clutterings */
	if (!Q_stricmp(level.mapname, "fact1"))
	{
		level.intermission_origin[0] = 1037.0;
		level.intermission_origin[1] = 1100.0;
		level.intermission_origin[2] = 222.0;
	}

	/* move all clients to the intermission point */
	for (i = 0; i < maxclients->value; i++)
	{
		edict_t *client;

		client = g_edicts + 1 + i;

		if (!client->inuse)
		{
			continue;
		}

		MoveClientToIntermission(client);
	}
}

/* Everyone who plays, best score first. */
static int
DM_SortScores(int *sorted)
{
	int total = 0;

	for (int i = 0; i < game.maxclients; i++)
	{
		int place = total;

		if (!g_edicts[i + 1].inuse || game.clients[i].resp.spectator)
		{
			continue;
		}
		while (place > 0 && game.clients[i].resp.score > game.clients[sorted[place - 1]].resp.score)
		{
			sorted[place] = sorted[place - 1];
			place--;
		}
		sorted[place] = i;
		total++;
	}
	return total;
}

/* Comments behind the positioned words are for newer clients. A cut one
 * would show half a table, so each goes in whole or not at all. */
qboolean
DM_AppendLayout(char *layout, size_t size, const char *text)
{
	if (strlen(layout) + strlen(text) >= size)
	{
		return false;
	}
	Q_strlcat(layout, text, size);
	return true;
}

/* The best rows, and always the viewer: below the last row they take its place. */
void
DM_AppendTable(char *layout, size_t size, const edict_t *viewer, int rows)
{
	char table[1024];
	int sorted[MAX_CLIENTS];
	int total = DM_SortScores(sorted), rank = 0, above = 0;

	rows = Q_min(rows, total);
	if (rows < 1)
	{
		return;
	}
	Com_sprintf(table, sizeof(table), DM_TABLE_LAYOUT "%d", rows);
	for (int i = 0; i < total; i++)
	{
		const gclient_t *cl = &game.clients[sorted[i]];

		if (!i || cl->resp.score != above)
		{
			rank = i + 1;
		}
		above = cl->resp.score;
		if (i >= rows - 1)
		{
			qboolean theirs = false;

			/* The last row waits for the viewer, if they are still to come. */
			for (int j = i + 1; j < total; j++)
			{
				theirs |= &g_edicts[sorted[j] + 1] == viewer;
			}
			if (theirs)
			{
				continue;
			}
		}
		Q_strlcat(table, va(" %d %d %d %d %d %d", rank, sorted[i], cl->resp.score,
			cl->deathmatch_round.stats[DM_FRAGS], cl->deathmatch_round.stats[DM_DEATHS],
			DM_IsTeamMatch() ? (int)DM_PlayerTeam(&g_edicts[sorted[i] + 1]) : 0), sizeof(table));
		if (i >= rows - 1)
		{
			break;
		}
	}
	Q_strlcat(table, "\n", sizeof(table));
	DM_AppendLayout(layout, size, table);
}

/* What the dead read. Not in gclient_t, which savegames hold byte by byte. */
static struct
{
	int killer;
	char deed[40], how[48];
} death_words[MAX_CLIENTS];

/* With a killer the deed starts with their name. */
void
DM_SetDeathWords(const edict_t *self, const edict_t *killer, const char *deed, const char *how)
{
	int i = (int)(self - g_edicts) - 1;
	char name[16] = "";

	if (killer)
	{
		DM_CopyAwardName(name, sizeof(name), killer->client->pers.netname);
	}
	death_words[i].killer = killer ? (int)(killer - g_edicts) - 1 : -1;
	Com_sprintf(death_words[i].deed, sizeof(death_words[i].deed), "%s%s%s", name, name[0] ? " " : "", deed);
	Q_strlcpy(death_words[i].how, how, sizeof(death_words[i].how));
}

static void
DM_AppendDeath(char *layout, size_t size, const edict_t *self)
{
	int i = (int)(self - g_edicts) - 1;
	int wait = dm_match_mode == MATCH_SURVIVAL ? -1 :
		Q_max(0, (int)ceilf(self->client->respawn_time - level.time));

	DM_AppendLayout(layout, size, va(DM_DEATH_LAYOUT "%d %d \"%s\" \"%s\"\n",
		death_words[i].killer, wait, death_words[i].deed, death_words[i].how));
}

void
DeathmatchScoreboardMessage(edict_t *ent, edict_t *killer)
{
	char entry[1024];
	char string[1400];
	size_t stringlength;
	int i;
	int sorted[MAX_CLIENTS];
	int total;

	if (!ent) /* killer can be NULL */
	{
		return;
	}

	total = DM_SortScores(sorted);

	/* print level name and exit rules */
	string[0] = 0;

	stringlength = strlen(string);

	/* add the clients in sorted order */
	if (total > 12)
	{
		total = 12;
	}

	for (i = 0; i < total; i++)
	{
		char *tag;
		int x, y;
		size_t j;
		gclient_t *cl;
		edict_t *cl_ent;

		cl = &game.clients[sorted[i]];
		cl_ent = g_edicts + 1 + sorted[i];

		x = (i >= 6) ? 160 : 0;
		y = 32 + 32 * (i % 6);

		/* add a dogtag */
		if (cl_ent == ent)
		{
			tag = "tag1";
		}
		else if (cl_ent == killer)
		{
			tag = "tag2";
		}
		else
		{
			tag = NULL;
		}

		if (tag)
		{
			Com_sprintf(entry, sizeof(entry),
					"xv %i yv %i picn %s ", x + 32, y, tag);
			j = strlen(entry);

			if (stringlength + j >= 1024)
			{
				break;
			}

			strcpy(string + stringlength, entry);
			stringlength += j;
		}

		/* send the layout */
		Com_sprintf(entry, sizeof(entry),
				"client %i %i %i %i %i %i ",
				x, y, sorted[i], cl->resp.score, cl->ping,
				(level.framenum - cl->resp.enterframe) / 600);
		j = strlen(entry);

		if (stringlength + j >= 1024)
		{
			break;
		}

		strcpy(string + stringlength, entry);
		stringlength += j;
	}

	if (deathmatch->value)
	{
		if (ent->health <= 0 && !ent->client->resp.spectator)
		{
			DM_AppendDeath(string, 1024, ent);
		}
		DM_AppendTable(string, 1024, ent, DM_TABLE_ROWS);
	}

	gi.WriteByte(svc_layout);
	gi.WriteString(string);
}

void
HelpComputerMessage(edict_t *ent)
{
	char string[1024];
	char *sk;

	if (!ent)
	{
		return;
	}

	if (skill->value == SKILL_EASY)
	{
		sk = "easy";
	}
	else if (skill->value == SKILL_MEDIUM)
	{
		sk = "medium";
	}
	else if (skill->value == SKILL_HARD)
	{
		sk = "hard";
	}
	else
	{
		sk = "hard+";
	}

	/* send the layout */
	Com_sprintf(string, sizeof(string),
			"xv 32 yv 8 picn help " /* background */
			"xv 202 yv 12 string2 \"%s\" " /* skill */
			"xv 0 yv 24 cstring2 \"%s\" " /* level name */
			"xv 0 yv 54 cstring2 \"%s\" " /* help 1 */
			"xv 0 yv 110 cstring2 \"%s\" " /* help 2 */
			"xv 50 yv 164 string2 \" kills     goals    secrets\" "
			"xv 50 yv 172 string2 \"%3i/%3i     %i/%i       %i/%i\" ",
			sk,
			level.level_name,
			game.helpmessage1,
			game.helpmessage2,
			level.killed_monsters, level.total_monsters,
			level.found_goals, level.total_goals,
			level.found_secrets, level.total_secrets);

	gi.WriteByte(svc_layout);
	gi.WriteString(string);
}

void
InventoryMessage(edict_t *ent)
{
        int i;

        if (!ent)
        {
                return;
        }

        gi.WriteByte(svc_inventory);

        for (i = 0; i < MAX_ITEMS; i++)
        {
                gi.WriteShort(ent->client->pers.inventory[i]);
        }
}


/* ======================================================================= */

/* True when an attack press arriving now is certain to fire the held weapon
 * (Weapon_Generic weapons in the same frame, the pistol one frame later), so
 * the client may show the shot as soon as the trigger is pressed. */
static qboolean
WeaponReadyToFire(const edict_t *ent)
{
	const gclient_t *client = ent->client;
	const gitem_t *weapon = client->pers.weapon;

	if (!weapon || !weapon->weaponthink || ent->health <= 0 || ent->deadflag ||
		client->resp.spectator || level.intermissiontime || client->newweapon ||
		client->weaponstate != WEAPON_READY ||
		(client->ps.pmove.pm_flags & PMF_COOP_DOWNED) ||
		client->tank || client->jeep || client->dm_mount || PP_HelicopterForPilot(ent))
	{
		return false;
	}

	/* The knife and grenades swing or cook instead of firing at once. */
	if (weapon->weapmodel == WEAP_KNIFE || weapon->weapmodel == WEAP_GRENADES)
	{
		return false;
	}

	return !client->ammo_index ||
		client->pers.inventory[client->ammo_index] >= weapon->quantity;
}

/* The server knows about invisible mortar ceilings and roof geometry.
 * Share the predicted point only with the aiming player and chase views. */
static void
G_StrikeSight(edict_t *ent)
{
	gclient_t *client = ent->client;
	short *stats = client->ps.stats;
	int tag = PP_STRIKE_STAT(stats);
	stats[tag] = 0;
	stats[tag+1] = stats[tag+2] = stats[tag+3] = 0;
	if (ent->health <= 0 || ent->deadflag || client->resp.spectator ||
		client->dm_mount || client->tank || client->jeep || !client->ps.gunindex ||
		(client->ps.pmove.pm_flags & PMF_COOP_DOWNED) || DM_OpeningCountdown())
		return;

	vec3_t target;
	if (client->campaign_radio)
	{
		vec3_t end;
		stats[tag] = Campaign_RadioSight(ent, target, end, &stats[STAT_RADIO_CALLS]) ?
			STRIKE_AIR : STRIKE_NO_PASS;
		if (stats[tag] == STRIKE_AIR)
			for (int i = 0; i < 3; ++i)
				stats[STAT_RADIO_END + i] = (short)lroundf(end[i]);
		stats[STAT_WEAPON_READY] = 0;
	}
	else if (client->pers.weapon && client->pers.weapon->weapmodel == WEAP_BFG)
	{
		vec3_t eye, start, forward, right, offset = {8, 8, ent->viewheight - 8};
		VectorCopy(ent->s.origin, eye);
		eye[2] += ent->viewheight;
		AngleVectors(client->v_angle, forward, right, NULL);
		P_ProjectSource(ent, offset, forward, right, start);
		stats[tag] = Mortar_PredictBlast(ent, start, eye, forward, target) ?
			STRIKE_MORTAR : STRIKE_BLOCKED;
	}
	else if (DM_LifeLoadout(client)->ultimate == ULT_AIR_SUPPORT && DM_UltimateReady(ent))
	{
		vec3_t points[AIR_MAX_BOMBS];
		stats[tag] = DM_AirTargets(ent, client->v_angle, target, points) ?
			STRIKE_AIR : STRIKE_NO_PASS;
	}
	else
		return;
	if (stats[tag] == STRIKE_MORTAR || stats[tag] == STRIKE_AIR)
		for (int i = 0; i < 3; ++i)
			stats[tag+1+i] = (short)lroundf(target[i]);
}

static void
G_SetTeamScores(const edict_t *ent, short *stats)
{
	if (DM_IsTeamMatch())
	{
		stats[STAT_LAYOUTS] |= LAYOUT_TEAM_DEATHMATCH;
		stats[STAT_TEAM_GREEN_SCORE] = Q_clamp(DM_TeamScore(PP_TEAM_GREEN), -32768, 32767);
		stats[STAT_TEAM_RED_SCORE] = Q_clamp(DM_TeamScore(PP_TEAM_RED), -32768, 32767);
	}
	else
	{
		int best = -1;

		for (int i = 0; deathmatch->value && i < game.maxclients; i++)
		{
			if (g_edicts[i + 1].inuse && &g_edicts[i + 1] != ent && !game.clients[i].resp.spectator &&
				(best < 0 || game.clients[i].resp.score > game.clients[best].resp.score))
			{
				best = i;
			}
		}
		stats[STAT_RIVAL_SCORE] = best < 0 ? 0 : Q_clamp(game.clients[best].resp.score, -32768, 32767);
		stats[STAT_RIVAL_PLAYER] = best + 1;
	}
}

void
G_SetStats(edict_t *ent)
{
	gitem_t *item;
	edict_t *helicopter;
	int index, cells = 0;
	int power_armor_type;
	short *stats;

	if (!ent)
	{
		return;
	}

	stats = ent->client->ps.stats;
	stats[STAT_DM_MOUNT] = ent->client->dm_mount && !level.intermissiontime ?
		ent->client->dm_mount - g_edicts : 0;
	DM_LoadoutStats(ent);
	stats[STAT_ADS_MOVE_SCALE] = PP_Weapon_ADSMoveScaleMilli(ent);
	PP_Feedback_SetStats(ent);
	stats[STAT_WEAPON_READY] = WeaponReadyToFire(ent);
	float bloom = PP_Weapon_ActiveBloom(ent);
	stats[STAT_WEAPON_BLOOM] = (short)lroundf(1000.0f * Q_clamp(bloom, 0.0f, 10.0f));
	Coop_RescueStats(ent);
	/* Zombies have no co-op rescue meter or air strike sight. */
	if (DM_InfectedInPlay(ent))
		Z_MovementStats(ent);
	/* Campaign views borrow the clock for the sight. Clear it even while
	 * in a vehicle, in a rescue or otherwise skipping the aiming trace. */
	if (!deathmatch->value)
		stats[STAT_OBJECTIVE_TIME] = 0;
	if ((QM_Campaign() || deathmatch->value) && !ent->client->resp.spectator)
	{
		uint32_t balance = ent->client->quartermaster.progress.sprues;

		stats[STAT_SPRUES_ICON] = gi.imageindex(PP_SPRUES_ICON);
		/* Each player-state stat travels as a 16-bit word. */
		stats[STAT_SPRUES_LOW] = (short)(balance & 0xffffu);
		stats[STAT_SPRUES_HIGH] = (short)(balance >> 16);
	}
	else
	{
		stats[STAT_SPRUES_ICON] = 0;
		stats[STAT_SPRUES_LOW] = 0;
		stats[STAT_SPRUES_HIGH] = 0;
	}

	/* health */
	ent->client->ps.stats[STAT_HEALTH_ICON] = level.pic_health;
	ent->client->ps.stats[STAT_HEALTH] = (ent->health < -99) ? -99 : ent->health;

	/* ammo */
	if (!ent->client->ammo_index || ent->client->dm_mount)
	{
		/* Negative ammo hides the field on stock, compact and split HUDs. */
		ent->client->ps.stats[STAT_AMMO_ICON] = 0;
		ent->client->ps.stats[STAT_AMMO] = -1;
		ent->client->ps.stats[STAT_AMMO_MAX] = 0;
	}
	else
	{
		item = &itemlist[ent->client->ammo_index];
		ent->client->ps.stats[STAT_AMMO_ICON] = gi.imageindex(item->icon);
		ent->client->ps.stats[STAT_AMMO] =
			ent->client->pers.inventory[ent->client->ammo_index];
		ent->client->ps.stats[STAT_AMMO_MAX] = Q_min(Ammo_Cap(ent->client, item), 32767);
	}

	item = DM_IsZombie(ent) ? NULL : PP_SelectedThrowable(ent->client);
	if (Z_Active(ent, ZULT_MONSTROSITY) && !ent->client->resp.spectator)
	{
		stats[STAT_GRENADE_ICON] = gi.imageindex("a_throwable_boulder");
		stats[STAT_GRENADES] = level.framenum >= ent->client->deathmatch_round.throw_frame;
	}
	else if (Z_HasMutation(ent, MUT_VOLATILE_SPORES) && !ent->client->resp.spectator)
	{
		stats[STAT_GRENADE_ICON] = gi.imageindex("a_spores");
		stats[STAT_GRENADES] = ent->client->deathmatch_round.spores;
	}
	else if (item && !ent->client->resp.spectator)
	{
		ent->client->ps.stats[STAT_GRENADE_ICON] = gi.imageindex(item->icon);
		ent->client->ps.stats[STAT_GRENADES] =
			ent->client->pers.inventory[ITEM_INDEX(item)];
	}
	else
	{
		ent->client->ps.stats[STAT_GRENADE_ICON] = 0;
		ent->client->ps.stats[STAT_GRENADES] = 0;
	}

	/* armor */
	power_armor_type = PowerArmorType(ent);

	if (power_armor_type)
	{
		cells = ent->client->pers.inventory[ITEM_INDEX(FindItem("cells"))];

		if (cells == 0)
		{
			/* ran out of cells for power armor */
			ent->flags &= ~FL_POWER_ARMOR;
			gi.sound(ent, CHAN_ITEM, gi.soundindex(
							"misc/power2.wav"), 1, ATTN_NORM, 0);
			power_armor_type = 0;
		}
	}

	index = ArmorIndex(ent);

	if (power_armor_type && (!index || (level.framenum & 8)))
	{
		/* flash between power armor and other armor icon */
		ent->client->ps.stats[STAT_ARMOR_ICON] = gi.imageindex("i_powershield");
		ent->client->ps.stats[STAT_ARMOR] = cells;
	}
	else if (index)
	{
		item = GetItemByIndex(index);
		ent->client->ps.stats[STAT_ARMOR_ICON] = gi.imageindex(item->icon);
		ent->client->ps.stats[STAT_ARMOR] = ent->client->pers.inventory[index];
	}
	else
	{
		ent->client->ps.stats[STAT_ARMOR_ICON] = 0;
		ent->client->ps.stats[STAT_ARMOR] = 0;
	}

	/* pickup message */
	if (level.time > ent->client->pickup_msg_time)
	{
		ent->client->ps.stats[STAT_PICKUP_ICON] = 0;
		ent->client->ps.stats[STAT_PICKUP_STRING] = 0;
	}

	/* timers */
	if (ent->client->quad_framenum > level.framenum)
	{
		ent->client->ps.stats[STAT_TIMER_ICON] = gi.imageindex("p_quad");
		ent->client->ps.stats[STAT_TIMER] =
			(ent->client->quad_framenum - level.framenum) / 10;
	}
	else if (ent->client->invincible_framenum > level.framenum)
	{
		ent->client->ps.stats[STAT_TIMER_ICON] = gi.imageindex(
				"p_invulnerability");
		ent->client->ps.stats[STAT_TIMER] =
			(ent->client->invincible_framenum - level.framenum) / 10;
	}
	else if (ent->client->enviro_framenum > level.framenum)
	{
		ent->client->ps.stats[STAT_TIMER_ICON] = gi.imageindex("p_envirosuit");
		ent->client->ps.stats[STAT_TIMER] =
			(ent->client->enviro_framenum - level.framenum) / 10;
	}
	else if (ent->client->breather_framenum > level.framenum)
	{
		ent->client->ps.stats[STAT_TIMER_ICON] = gi.imageindex("p_rebreather");
		ent->client->ps.stats[STAT_TIMER] =
			(ent->client->breather_framenum - level.framenum) / 10;
	}
	else
	{
		ent->client->ps.stats[STAT_TIMER_ICON] = 0;
		ent->client->ps.stats[STAT_TIMER] = 0;
	}
	if (deathmatch->value && level.intermissiontime)
	{
		stats[STAT_DM_INTERMISSION] = (short)lroundf((level.time - level.intermissiontime) * 10);
	}

	/* selected item */
	if (ent->client->pers.selected_item == -1)
	{
		ent->client->ps.stats[STAT_SELECTED_ICON] = 0;
	}
	else
	{
		ent->client->ps.stats[STAT_SELECTED_ICON] =
			gi.imageindex(itemlist[ent->client->pers.selected_item].icon);
	}

	ent->client->ps.stats[STAT_SELECTED_ITEM] = ent->client->pers.selected_item;

	/* layouts */
	ent->client->ps.stats[STAT_LAYOUTS] = deathmatch->value ? LAYOUT_DEATHMATCH : 0;

	if (QM_IsOpen() && ent->client->quartermaster.squad_size > 0)
	{
		ent->client->ps.stats[STAT_LAYOUTS] = LAYOUT_QUARTERMASTER;
	}
	else if (DM_ShowAwards(ent))
	{
		ent->client->ps.stats[STAT_LAYOUTS] |= 1 | LAYOUT_DM_AWARDS;
	}
	else if (QM_CanShopDead(ent))
	{
		ent->client->ps.stats[STAT_LAYOUTS] |=
			(QM_ShopOffersRespawn(ent) ? LAYOUT_RESPAWN_SHOP : LAYOUT_LOCAL_SHOP) |
			(ent->client->respawn_shop ? LAYOUT_QUARTERMASTER : 1);
	}
	else if (deathmatch->value)
	{
		if ((ent->client->pers.health <= 0) || level.intermissiontime ||
			ent->client->showscores)
		{
			ent->client->ps.stats[STAT_LAYOUTS] |= 1;
		}

		if (ent->client->showinventory && (ent->client->pers.health > 0))
		{
			ent->client->ps.stats[STAT_LAYOUTS] |= 2;
		}
	}
	else
	{
		if (ent->client->showscores || ent->client->showhelp)
		{
			ent->client->ps.stats[STAT_LAYOUTS] |= 1;
		}

		if (ent->client->showinventory && (ent->client->pers.health > 0))
		{
			ent->client->ps.stats[STAT_LAYOUTS] |= 2;
		}
	}

	if (QM_CanCollect(ent) || ((stats[STAT_LAYOUTS] & LAYOUT_QUARTERMASTER) && Progress_BagPlayer(ent)))
	{
		stats[STAT_LAYOUTS] |= LAYOUT_COLLECTION;
		if (ent->client->respawn_shop && !ent->deadflag)
			stats[STAT_LAYOUTS] |= LAYOUT_LOCAL_SHOP | LAYOUT_QUARTERMASTER;
	}
	if (QM_CanShopLive(ent))
	{
		stats[STAT_LAYOUTS] |= LAYOUT_LOCAL_SHOP;
		if (dm_match_mode == MATCH_ZOMBIES && !(ent->client->tips_seen & (1U << PP_TIP_ZOMBIE_SHOP)))
			PP_ShowTip(ent, PP_TIP_ZOMBIE_SHOP, true);
		if (ent->client->respawn_shop)
			stats[STAT_LAYOUTS] |= LAYOUT_QUARTERMASTER;
	}
	if (ent->client->base.mode == BASE_MENU || ent->client->base.mode == BASE_LOCKER)
		stats[STAT_LAYOUTS] = LAYOUT_QUARTERMASTER | LAYOUT_LOCAL_SHOP;
	else if (ent->client->base.mode == BASE_RUN || ent->client->base.hint[0])
		stats[STAT_LAYOUTS] |= 1;

	/* frags */
	ent->client->ps.stats[STAT_FRAGS] = ent->client->resp.score;
	G_SetTeamScores(ent, stats);
	DM_ModeStats(ent);
	if (!deathmatch->value)
	{
		stats[STAT_RADIO_CALLS] = 0;
		stats[STAT_RADIO_END] = stats[STAT_RADIO_END+1] = stats[STAT_RADIO_END+2] = 0;
	}
	if (QM_Campaign()) Campaign_Stats(ent);

	/* help icon / current weapon if not shown */
	if (ent->client->pers.helpchanged && (level.framenum & 8))
	{
		ent->client->ps.stats[STAT_HELPICON] = gi.imageindex("i_help");
	}
	else if (((ent->client->pers.hand == CENTER_HANDED) ||
			  (ent->client->ps.fov > 91)) &&
			 ent->client->pers.weapon)
	{
		cvar_t *gun;
		gun = gi.cvar("cl_gun", "2", 0);

		if (gun->value != 2)
		{
			ent->client->ps.stats[STAT_HELPICON] = gi.imageindex(
					Z_Active(ent, ZULT_MONSTROSITY) ? "pp_zult_monstrosity" : ent->client->pers.weapon->icon);
		}
		else
		{
			ent->client->ps.stats[STAT_HELPICON] = 0;
		}
	}
	else
	{
		ent->client->ps.stats[STAT_HELPICON] = 0;
	}

	ent->client->ps.stats[STAT_SPECTATOR] = 0;
	helicopter = PP_HelicopterForPilot(ent);

	edict_t *ground_vehicle = ent->client->jeep ? ent->client->jeep : ent->client->tank;
	if (helicopter || ground_vehicle)
	{
		edict_t *vehicle = helicopter ? helicopter : ground_vehicle;
		stats[STAT_HEALTH_ICON] = gi.imageindex("i_bodyarmor");
		stats[STAT_HEALTH] = vehicle->health;
		stats[STAT_VEHICLE_ENTITY] = helicopter ? 0 : vehicle - g_edicts;
		stats[STAT_AMMO_ICON] = 0;
		stats[STAT_AMMO] = -1;
		/* Allow the same millisecond of clock rounding as SV_RunThink. */
		stats[STAT_VEHICLE_SECONDS] = (helicopter || ent->client->tank) ?
			(int)ceilf(Q_max(0.0f, vehicle->vehicle_expires - level.time - .001f)) : 0;
		stats[STAT_ARMOR_ICON] = stats[STAT_ARMOR] = 0;
		stats[STAT_GRENADE_ICON] = stats[STAT_GRENADES] = 0;
		stats[STAT_HELPICON] = 0;
	}

	if (ground_vehicle)
	{
		if (ent->client->jeep)
		{
			stats[STAT_LAYOUTS] |= LAYOUT_JEEP_DRIVER;
			stats[STAT_TANK_MG_HEAT] = 0;
		}
		else
		{
			stats[STAT_TANK_MG_HEAT] = PP_Tank_MachineGunHeat(ground_vehicle);
		}
		stats[STAT_SELECTED_ICON] = 0;
		stats[STAT_PICKUP_ICON] = stats[STAT_PICKUP_STRING] = 0;
		stats[STAT_FLASHES] = 0;
	}

	if (helicopter)
	{
		stats[STAT_COOP_RESCUE] = COOP_RESCUE_NONE;
		stats[STAT_COOP_BLEEDOUT] = stats[STAT_COOP_REVIVE] = stats[STAT_COOP_TEAMMATE] = 0;
		stats[STAT_LAYOUTS] |= LAYOUT_HELICOPTER_PILOT;
		if (PP_HelicopterLanded(helicopter))
		{
			stats[STAT_LAYOUTS] |= LAYOUT_HELICOPTER_LANDED;
		}
	}
	else if (!(ent->svflags & SVF_BOT) && !level.intermissiontime && !ground_vehicle &&
		stats[STAT_COOP_RESCUE] != COOP_RESCUE_IN_REACH)
	{
		if (!DM_IsZombie(ent))
		{
			/* The strike coordinates share the Climbing Claw timer word. */
			G_StrikeSight(ent);
			stats[STAT_LAYOUTS] |= PP_HelicopterBoardingTarget(ent) ? LAYOUT_HELICOPTER_BOARD :
				PP_GroundVehicleBoardingHint(ent);
		}

		if (!(stats[STAT_LAYOUTS] & (LAYOUT_HELICOPTER_BOARD | LAYOUT_TANK_BOARD |
			LAYOUT_JEEP_BOARD)) && PP_Ladder_CanGrabHint(ent))
		{
			stats[STAT_LAYOUTS] |= LAYOUT_LADDER_GRAB;
		}
	}
}

void
G_CheckChaseStats(edict_t *ent)
{
	int i;

	if (!ent)
	{
		return;
	}

	for (i = 1; i <= maxclients->value; i++)
	{
		gclient_t *cl;

		cl = g_edicts[i].client;

		if (!g_edicts[i].inuse || (cl->chase_target != ent))
		{
			continue;
		}

		memcpy(cl->ps.stats, ent->client->ps.stats, sizeof(cl->ps.stats));
		G_SetSpectatorStats(g_edicts + i);
	}
}

void
G_SetSpectatorStats(edict_t *ent)
{
	if (!ent)
	{
		return;
	}

	gclient_t *cl = ent->client;

	if (!cl->chase_target)
	{
		G_SetStats(ent);
	}
	else
	{
		Coop_RescueStats(ent);
	}

	cl->ps.stats[STAT_SPECTATOR] = SPECTATOR_STANDARD;
	cl->ps.stats[STAT_SPRUES_ICON] = 0;

	/* layouts are independant in spectator */
	cl->ps.stats[STAT_LAYOUTS] = deathmatch->value ? LAYOUT_DEATHMATCH : 0;
	G_SetTeamScores(ent, cl->ps.stats);
	if (deathmatch->value)
	{
		cl->ps.stats[STAT_AIMASSIST_FLAGS] = 0;
	}

	if ((cl->pers.health <= 0) || level.intermissiontime || cl->showscores)
	{
		cl->ps.stats[STAT_LAYOUTS] |= 1;
	}
	if (DM_ShowAwards(ent))
	{
		cl->ps.stats[STAT_LAYOUTS] |= LAYOUT_DM_AWARDS;
	}

	if (cl->showinventory && (cl->pers.health > 0))
	{
		cl->ps.stats[STAT_LAYOUTS] |= 2;
	}

	if (cl->chase_target && cl->chase_target->inuse)
	{
		cl->ps.stats[STAT_CHASE] = CS_PLAYERSKINS +
								   (cl->chase_target - g_edicts) - 1;
	}
	else
	{
		cl->ps.stats[STAT_CHASE] = 0;
	}
}
