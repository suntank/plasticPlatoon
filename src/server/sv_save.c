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
 * Serverside savegame code.
 *
 * =======================================================================
 */

#include <sys/stat.h>

#include "header/server.h"

void CM_ReadPortalState(fileHandle_t f);

#define COOP_SEAT_RECORD "pp_coop_seat_"

static qboolean
SV_ValidSaveSlot(const char *slot)
{
	return slot[0] && strlen(slot) < MAX_QPATH && strspn(slot,
		"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == strlen(slot);
}

static const char *
SV_PublishedSaveSlot(const char *slot, char alternate[MAX_QPATH + 10])
{
	char path[MAX_OSPATH];
	Com_sprintf(path, sizeof(path), "%s/save/%s", FS_Gamedir(), slot);
	if (!Sys_IsDir(path))
	{
		Com_sprintf(alternate, MAX_QPATH + 10, "%s.previous", slot);
		Com_sprintf(path, sizeof(path), "%s/save/%s", FS_Gamedir(), alternate);
		if (Sys_IsDir(path))
		{
			return alternate;
		}
	}
	return slot;
}

static int
SV_CoopSeatRecord(const char *name)
{
	size_t prefix = sizeof(COOP_SEAT_RECORD) - 1;
	if (strncmp(name, COOP_SEAT_RECORD, prefix) || !name[prefix] || name[prefix + 1])
	{
		return -1;
	}
	int seat = name[prefix] - '1';
	return seat >= 0 && seat < COOP_MAX_PLAYERS ? seat : -1;
}

/* When a solo campaign save was written, 0 if there is none in this slot. */
static double
SV_SoloSaveTime(const char *slot, char comment[32])
{
	char path[MAX_OSPATH], mapcmd[MAX_SAVE_TOKEN_CHARS];
	char alternate[MAX_QPATH + 10];
	char name[LATCH_CVAR_SAVELENGTH], value[128];
	double written = 0;

	if (!SV_ValidSaveSlot(slot))
	{
		return 0;
	}
	Com_sprintf(path, sizeof(path), "%s/save/%s/server.ssv", FS_Gamedir(),
		SV_PublishedSaveSlot(slot, alternate));
	FILE *f = Q_fopen(path, "rb");
	if (!f)
	{
		return 0;
	}
	if (fread(comment, 32, 1, f) == 1 && fread(mapcmd, sizeof(mapcmd), 1, f) == 1 && mapcmd[0])
	{
#ifdef _WIN32
		struct _stat64 info;
		written = _fstat64(_fileno(f), &info) ? 1 : (double)info.st_mtime;
#else
		struct stat info;
		written = fstat(fileno(f), &info) ? 1 : (double)info.st_mtime;
#endif
	}
	comment[31] = '\0';
	while (written && fread(name, sizeof(name), 1, f) == 1 && fread(value, sizeof(value), 1, f) == 1)
	{
		name[sizeof(name) - 1] = value[sizeof(value) - 1] = '\0';
		if ((!strcmp(name, "coop") || !strcmp(name, "deathmatch")) && strtod(value, NULL))
		{
			written = 0;
		}
	}
	fclose(f);
	return written;
}

/* Where someone who plays the campaign alone stopped last. */
qboolean
SV_NewestSoloSave(char *slot, size_t slot_size, char *title, size_t title_size)
{
	char pattern[MAX_OSPATH], comment[32];
	double newest = 0;
	int count = 0;

	Com_sprintf(pattern, sizeof(pattern), "%s/save/*", FS_Gamedir());
	char **saves = FS_ListFiles(pattern, &count, SFF_SUBDIR, 0);
	for (int i = 0; saves && saves[i]; ++i)
	{
		char *name = strrchr(saves[i], '/') + 1;
		char *extension = strchr(name, '.');

		if (extension && !strcmp(extension, ".previous"))
		{
			*extension = '\0';
		}
		if (!strcmp(name, "current"))
		{
			continue; /* The working copy. It has no name and no end. */
		}
		double written = SV_SoloSaveTime(name, comment);
		if (written > newest)
		{
			newest = written;
			Q_strlcpy(slot, name, slot_size);
			Q_strlcpy(title, comment, title_size);
		}
	}
	FS_FreeList(saves, count);
	return newest > 0;
}

qboolean
SV_CoopSaveInfo(const char *slot, char *title, size_t title_size, int local_players)
{
	char path[MAX_OSPATH], comment[32], mapcmd[MAX_SAVE_TOKEN_CHARS];
	char alternate[MAX_QPATH + 10];
	char name[LATCH_CVAR_SAVELENGTH], value[128];
	qboolean coop = false;
	int seats = COOP_MAX_PLAYERS;
	int free_seats = 0, returning_seats = 0;
	qboolean occupied[COOP_MAX_PLAYERS] = {false};
	FILE *f;

	if (!SV_ValidSaveSlot(slot))
	{
		return false;
	}
	slot = SV_PublishedSaveSlot(slot, alternate);
	Com_sprintf(path, sizeof(path), "%s/save/%s/server.ssv", FS_Gamedir(), slot);
	f = Q_fopen(path, "rb");
	if (!f)
	{
		return false;
	}
	if (fread(comment, sizeof(comment), 1, f) != 1 ||
		fread(mapcmd, sizeof(mapcmd), 1, f) != 1 || !mapcmd[0])
	{
		fclose(f);
		return false;
	}
	while (fread(name, sizeof(name), 1, f) == 1 && fread(value, sizeof(value), 1, f) == 1)
	{
		name[sizeof(name) - 1] = value[sizeof(value) - 1] = '\0';
		if (!strcmp(name, "coop"))
		{
			coop = strtod(value, NULL) != 0;
		}
		else if (!strcmp(name, "maxclients"))
		{
			seats = atoi(value);
		}
		else
		{
			int seat = SV_CoopSeatRecord(name);
			if (seat >= 0 && value[0])
			{
				occupied[seat] = true;
				if (!strncmp(value, "local", 5) && value[5] >= '1' &&
					value[5] < '1' + local_players && !value[6])
				{
					++returning_seats;
				}
			}
		}
	}
	fclose(f);

	if (!coop || seats < 2 || seats > COOP_MAX_PLAYERS)
	{
		return false;
	}
	for (int i = 0; i < seats; ++i)
	{
		free_seats += !occupied[i];
	}
	if (local_players > returning_seats + free_seats)
	{
		return false;
	}
	Com_sprintf(path, sizeof(path), "%s/save/%s/game.ssv", FS_Gamedir(), slot);
	f = Q_fopen(path, "rb");
	if (!f)
	{
		return false;
	}
	qboolean has_game = fgetc(f) != EOF;
	fclose(f);
	if (has_game && title)
	{
		comment[sizeof(comment) - 1] = '\0';
		Q_strlcpy(title, comment, title_size);
	}
	return has_game;
}

/*
 * Delete save/<XXX>/
 */
void
SV_WipeSavegame(const char *savename)
{
	char name[MAX_OSPATH];
	char *s;

	Com_DPrintf("SV_WipeSaveGame(%s)\n", savename);

	Com_sprintf(name, sizeof(name), "%s/save/%s/server.ssv",
				FS_Gamedir(), savename);

	Sys_Remove(name);

	Com_sprintf(name, sizeof(name), "%s/save/%s/game.ssv",
				FS_Gamedir(), savename);

	Sys_Remove(name);

	Com_sprintf(name, sizeof(name), "%s/save/%s/*.sav", FS_Gamedir(), savename);
	s = Sys_FindFirst(name, 0, 0);

	while (s)
	{
		Sys_Remove(s);
		s = Sys_FindNext(0, 0);
	}

	Sys_FindClose();
	Com_sprintf(name, sizeof(name), "%s/save/%s/*.sv2", FS_Gamedir(), savename);
	s = Sys_FindFirst(name, 0, 0);

	while (s)
	{
		Sys_Remove(s);
		s = Sys_FindNext(0, 0);
	}

	Sys_FindClose();
}

static qboolean
CopyFile(const char *src, const char *dst)
{
	FILE *f1, *f2;
	size_t l;
	byte buffer[65536];

	Com_DPrintf("CopyFile (%s, %s)\n", src, dst);

	f1 = Q_fopen(src, "rb");

	if (!f1)
	{
		return false;
	}

	f2 = Q_fopen(dst, "wb");

	if (!f2)
	{
		fclose(f1);
		return false;
	}

	qboolean ok = true;
	while ((l = fread(buffer, 1, sizeof(buffer), f1)) != 0)
	{
		if (fwrite(buffer, 1, l, f2) != l)
		{
			ok = false;
			break;
		}
	}

	ok = ok && !ferror(f1);
	fclose(f1);
	return fclose(f2) == 0 && ok;
}

static qboolean
SV_CopySaveFiles(const char *src, const char *dst)
{
	char name[MAX_OSPATH], name2[MAX_OSPATH];
	size_t l, len;
	char *found;

	Com_DPrintf("SV_CopySaveGame(%s, %s)\n", src, dst);

	SV_WipeSavegame(dst);

	/* copy the savegame over */
	Com_sprintf(name, sizeof(name), "%s/save/%s/server.ssv", FS_Gamedir(), src);
	Com_sprintf(name2, sizeof(name2), "%s/save/%s/server.ssv", FS_Gamedir(), dst);
	FS_CreatePath(name2);
	if (!CopyFile(name, name2))
	{
		return false;
	}

	Com_sprintf(name, sizeof(name), "%s/save/%s/game.ssv", FS_Gamedir(), src);
	Com_sprintf(name2, sizeof(name2), "%s/save/%s/game.ssv", FS_Gamedir(), dst);
	if (!CopyFile(name, name2))
	{
		return false;
	}

	Com_sprintf(name, sizeof(name), "%s/save/%s/", FS_Gamedir(), src);
	len = strlen(name);
	Com_sprintf(name, sizeof(name), "%s/save/%s/*.sav", FS_Gamedir(), src);
	found = Sys_FindFirst(name, 0, 0);

	qboolean ok = true;
	while (found && ok)
	{
		if (strlen(found + len) + len >= sizeof(name))
		{
			ok = false;
			break;
		}
		Q_strlcpy(name + len, found + len, sizeof(name) - len);

		Com_sprintf(name2, sizeof(name2), "%s/save/%s/%s",
					FS_Gamedir(), dst, found + len);
		ok = CopyFile(name, name2);

		/* change sav to sv2 */
		l = strlen(name);
		if (l < 3)
		{
			ok = false;
			break;
		}
		Q_strlcpy(name + l - 3, "sv2", 4);
		l = strlen(name2);
		if (l < 3)
		{
			ok = false;
			break;
		}
		Q_strlcpy(name2 + l - 3, "sv2", 4);
		ok = ok && CopyFile(name, name2);

		found = Sys_FindNext(0, 0);
	}

	Sys_FindClose();
	return ok;
}

qboolean
SV_CopySaveGame(const char *src, const char *dst)
{
	char pending_slot[MAX_QPATH + 9];
	char alternate[MAX_QPATH + 10];
	char pending[MAX_OSPATH], previous[MAX_OSPATH], destination[MAX_OSPATH];
	qboolean replaced = false;

	Com_sprintf(pending_slot, sizeof(pending_slot), "%s.pending", dst);
	Com_sprintf(pending, sizeof(pending), "%s/save/%s", FS_Gamedir(), pending_slot);
	Com_sprintf(previous, sizeof(previous), "%s/save/%s.previous", FS_Gamedir(), dst);
	Com_sprintf(destination, sizeof(destination), "%s/save/%s", FS_Gamedir(), dst);
	if (!SV_CopySaveFiles(SV_PublishedSaveSlot(src, alternate), pending_slot))
	{
		return false;
	}
	if (Sys_IsDir(destination))
	{
		Sys_RemoveDir(previous);
		if (Sys_Rename(destination, previous) != 0)
		{
			return false;
		}
		replaced = true;
	}
	if (Sys_Rename(pending, destination) != 0)
	{
		if (replaced)
		{
			Sys_Rename(previous, destination);
		}
		return false;
	}
	Sys_RemoveDir(previous);
	return true;
}

qboolean
SV_WriteLevelFile(qboolean include_players)
{
	char name[MAX_OSPATH];
	FILE *f;

	Com_DPrintf("SV_WriteLevelFile()\n");

	Com_sprintf(name, sizeof(name), "%s/save/current/%s.sv2",
				FS_Gamedir(), sv.name);
	FS_CreatePath(name);
	f = Q_fopen(name, "wb");

	if (!f)
	{
		Com_Printf("Failed to open %s\n", name);
		return false;
	}

	qboolean ok = fwrite(sv.configstrings, sizeof(sv.configstrings), 1, f) == 1;
	CM_WritePortalState(f);
	ok = ok && !ferror(f);
	if (fclose(f) != 0 || !ok)
	{
		return false;
	}

	Com_sprintf(name, sizeof(name), "%s/save/current/%s.sav", FS_Gamedir(), sv.name);
	Cvar_SetValue("sv_save_player_bodies", include_players);
	ge->WriteLevel(name);
	Cvar_SetValue("sv_save_player_bodies", 0);

	return true;
}

void
SV_ReadLevelFile(void)
{
	char name[MAX_OSPATH];
	fileHandle_t f;

	Com_DPrintf("SV_ReadLevelFile()\n");

	Com_sprintf(name, sizeof(name), "save/current/%s.sv2", sv.name);
	FS_FOpenFile(name, &f, true);

	if (!f)
	{
		Com_Printf("Failed to open %s\n", name);
		return;
	}

	if (FS_Read(sv.configstrings, sizeof(sv.configstrings), f) != (int)sizeof(sv.configstrings))
	{
		FS_FCloseFile(f);
		Com_Printf("Failed to read %s\n", name);
		return;
	}
	for (int idx = 0; idx < MAX_CONFIGSTRINGS; idx++)
	{
		if (idx < CS_STATUSBAR || idx >= CS_AIRACCEL - 1)
		{
			sv.configstrings[idx][MAX_QPATH - 1] = '\0';
		}
	}
	CM_ReadPortalState(f);
	FS_FCloseFile(f);

	Com_sprintf(name, sizeof(name), "%s/save/current/%s.sav", FS_Gamedir(), sv.name);
	ge->ReadLevel(name);
}

qboolean
SV_WriteServerFile(qboolean autosave)
{
	FILE *f;
	cvar_t *var;
	char name[MAX_OSPATH], string[128];
	char comment[32];
	time_t aclock;
	struct tm *newtime;

	Com_DPrintf("SV_WriteServerFile(%s)\n", autosave ? "true" : "false");

	Com_sprintf(name, sizeof(name), "%s/save/current/server.ssv", FS_Gamedir());
	FS_CreatePath(name);
	f = Q_fopen(name, "wb");

	if (!f)
	{
		Com_Printf("Couldn't write %s\n", name);
		return false;
	}

	/* write the comment field */
	memset(comment, 0, sizeof(comment));

	if (!autosave)
	{
		time(&aclock);
		newtime = localtime(&aclock);
		Com_sprintf(comment, sizeof(comment), "%2i:%i%i %2i/%2i  ",
				newtime->tm_hour, newtime->tm_min / 10,
				newtime->tm_min % 10, newtime->tm_mon + 1,
				newtime->tm_mday);
		Q_strlcat(comment, sv.configstrings[CS_NAME], sizeof(comment));
	}
	else
	{
		/* autosaved */
		Com_sprintf(comment, sizeof(comment), "ENTERING %s",
				sv.configstrings[CS_NAME]);
	}

	fwrite(comment, 1, sizeof(comment), f);

	/* write the mapcmd */
	fwrite(svs.mapcmd, 1, sizeof(svs.mapcmd), f);

	/* write all CVAR_LATCH cvars
	   these will be things like coop,
	   skill, deathmatch, etc */
	for (var = cvar_vars; var; var = var->next)
	{
		char cvarname[LATCH_CVAR_SAVELENGTH] = {0};
		if (!(var->flags & CVAR_LATCH))
		{
			continue;
		}

		if ((strlen(var->name) >= sizeof(cvarname) - 1) ||
			(strlen(var->string) >= sizeof(string) - 1))
		{
			Com_Printf("Cvar too long: %s = %s\n", var->name, var->string);
			continue;
		}

		memset(string, 0, sizeof(string));
		strcpy(cvarname, var->name);
		strcpy(string, var->string);
		fwrite(cvarname, 1, sizeof(cvarname), f);
		fwrite(string, 1, sizeof(string), f);
	}
	if (svs.gamemode == GAMEMODE_COOP)
	{
		for (int i = 0; i < maxclients->value; ++i)
		{
			char name[LATCH_CVAR_SAVELENGTH] = {0};
			if (!svs.coop_players[i][0])
			{
				continue;
			}
			Com_sprintf(name, sizeof(name), COOP_SEAT_RECORD "%d", i + 1);
			memset(string, 0, sizeof(string));
			Q_strlcpy(string, svs.coop_players[i], sizeof(string));
			fwrite(name, 1, sizeof(name), f);
			fwrite(string, 1, sizeof(string), f);
		}
	}

	qboolean ok = !ferror(f);
	if (fclose(f) != 0 || !ok)
	{
		return false;
	}

	/* write game state */
	Com_sprintf(name, sizeof(name), "%s/save/current/game.ssv", FS_Gamedir());
	ge->WriteGame(name, autosave);
	return true;
}

static qboolean
SV_ReadServerFile(void)
{
	fileHandle_t f;
	char name[MAX_OSPATH], string[128];
	char comment[32];
	char mapcmd[MAX_SAVE_TOKEN_CHARS];
	char coop_players[COOP_MAX_PLAYERS][COOP_PLAYER_ID_LENGTH + 1] = {{0}};

	Com_DPrintf("SV_ReadServerFile()\n");

	Com_sprintf(name, sizeof(name), "save/current/server.ssv");
	FS_FOpenFile(name, &f, true);

	if (!f)
	{
		Com_Printf("Couldn't read %s\n", name);
		return false;
	}

	/* read the comment field */
	FS_Read(comment, sizeof(comment), f);

	/* read the mapcmd */
	FS_Read(mapcmd, sizeof(mapcmd), f);
	mapcmd[sizeof(mapcmd) - 1] = '\0';

	/* read all CVAR_LATCH cvars
	   these will be things like
	   coop, skill, deathmatch, etc */
	while (1)
	{
		char cvarname[LATCH_CVAR_SAVELENGTH] = {0};
		if (!FS_FRead(cvarname, 1, sizeof(cvarname), f))
		{
			break;
		}

		FS_Read(string, sizeof(string), f);
		cvarname[sizeof(cvarname) - 1] = string[sizeof(string) - 1] = '\0';
		int seat = SV_CoopSeatRecord(cvarname);
		if (seat >= 0)
		{
			Q_strlcpy(coop_players[seat], string, sizeof(coop_players[seat]));
			continue;
		}
		Com_DPrintf("Set %s = %s\n", cvarname, string);
		Cvar_ForceSet(cvarname, string);
	}

	FS_FCloseFile(f);

	/* start a new game fresh with new cvars */
	SV_InitGame();
	memcpy(svs.coop_players, coop_players, sizeof(coop_players));

	strcpy(svs.mapcmd, mapcmd);

	/* read game state */
	Com_sprintf(name, sizeof(name), "%s/save/current/game.ssv", FS_Gamedir());
	ge->ReadGame(name);
	return true;
}

void
SV_Loadgame_f(void)
{
	char name[MAX_OSPATH];
	char alternate[MAX_QPATH + 10];
	FILE *f;
	const char *dir, *saved;
	qboolean isautosave;

	if (Cmd_Argc() != 2)
	{
		Com_Printf("USAGE: loadgame <directory>\n");
		return;
	}

	Com_Printf("Loading game...\n");

	dir = Cmd_Argv(1);
	if (svs.gamemode == GAMEMODE_COOP && !strcmp(dir, "quick") &&
		(SV_CoopSaveInfo("coopquick", NULL, 0, 0) || !SV_CoopSaveInfo("quick", NULL, 0, 0)))
	{
		dir = "coopquick";
	}

	if (!SV_ValidSaveSlot(dir))
	{
		Com_Printf("Bad savedir.\n");
		return;
	}
	if (Cvar_VariableValue("ss_active") && (svs.initialized ||
		!SV_CoopSaveInfo(dir, NULL, 0, NET_GetLoopbackClientCount())))
	{
		Com_Printf("Continue a compatible co-op save from the Multiplayer menu.\n");
		return;
	}

	/* make sure the server.ssv file exists */
	saved = SV_PublishedSaveSlot(dir, alternate);
	Com_sprintf(name, sizeof(name), "%s/save/%s/server.ssv", FS_Gamedir(), saved);
	f = Q_fopen(name, "rb");

	if (!f)
	{
		Com_Printf("No such savegame: %s\n", name);
		return;
	}

	Com_Printf("Savegame: %s\n", dir);

	isautosave = !strcmp(dir, "save0") || !strcmp(dir, "coopauto") || !strcmp(dir, "current");

	fclose(f);

	if (strcmp(saved, "current") && !SV_CopySaveGame(dir, "current"))
	{
		Com_Printf("Could not prepare the save for loading.\n");
		return;
	}

	if (svs.initialized)
	{
		SV_Shutdown("Loading a saved game.\n", true);
	}
	if (!SV_ReadServerFile())
	{
		return;
	}

	/* go to the map */
	sv.state = ss_dead; /* don't save current level when changing */
	SV_Map(false, svs.mapcmd, true, isautosave);
}

qboolean
SV_SaveGame(const char *dir)
{
	if (sv.state != ss_game)
	{
		Com_Printf("You must be in a game to save.\n");
		return false;
	}

	if (Cvar_VariableValue("deathmatch"))
	{
		Com_Printf("Can't savegame in a deathmatch\n");
		return false;
	}

	if (!strcmp(dir, "current"))
	{
		Com_Printf("Can't save to 'current'\n");
		return false;
	}

	if ((maxclients->value == 1) &&
		(CL_EDICT(&svs.clients[0])->client->ps.stats[STAT_HEALTH] <= 0))
	{
		Com_Printf("\nCan't savegame while dead!\n");
		return false;
	}

	if (svs.gamemode == GAMEMODE_COOP && !strcmp(dir, "quick"))
	{
		dir = "coopquick";
	}

	if (!SV_ValidSaveSlot(dir))
	{
		Com_Printf("Bad savedir.\n");
		return false;
	}

	Com_Printf("Saving game...\n");

	/* archive current level, including all client edicts.
	   when the level is reloaded, they will be shells awaiting
	   a connecting client */
	if (!SV_WriteLevelFile(true) || !SV_WriteServerFile(false) || !SV_CopySaveGame("current", dir))
	{
		Com_Printf("Could not write savegame %s.\n", dir);
		return false;
	}

	Com_Printf("Game saved.\n");
	return true;
}

void
SV_Savegame_f(void)
{
	if (Cmd_Argc() != 2)
	{
		Com_Printf("USAGE: savegame <directory>\n");
		return;
	}
	SV_SaveGame(Cmd_Argv(1));
}
