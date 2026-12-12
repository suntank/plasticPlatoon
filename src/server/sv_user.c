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
 * Server side user (player entity) moving.
 *
 * =======================================================================
 */

#include <limits.h>
#include <stdint.h>
#include "header/server.h"

#define MAX_STRINGCMDS 8

#define CMD_MARGIN 40 /* space in message reserved for command */
#define SAFE_MARGIN 24 /* space reserved for more data added elsewhere */

edict_t *sv_player;

static void
SV_BeginDemoserver(void)
{
	char name[MAX_OSPATH];

	Com_sprintf(name, sizeof(name), "demos/%s", sv.name);
	FS_FOpenFile(name, &sv.demofile, false);

	if (!sv.demofile)
	{
		Com_Error(ERR_DROP, "Couldn't open %s\n", name);
	}
}

/*
 * Sends the first message from the server to a connected client.
 * This will be sent on the initial connection and upon each server load.
 */
static void
SV_New_f(void)
{
	static char *gamedir;
	int playernum;

	Com_DPrintf("New() from %s\n", sv_client->name);

	if (sv_client->state != cs_connected)
	{
		Com_Printf("New not valid -- already spawned\n");
		return;
	}

	/* demo servers just dump the file message */
	if (sv.state == ss_demo)
	{
		SV_BeginDemoserver();
		return;
	}

	/* serverdata needs to go over for all types of servers
	   to make sure the protocol is right, and to set the gamedir */
	gamedir = (char *)Cvar_VariableString("gamedir");

	SV_SetClientSnapshotRate(sv_client);

	/* send the serverdata */
	MSG_WriteByte(&sv_client->netchan.message, svc_serverdata);
	MSG_WriteLong(&sv_client->netchan.message, sv_client->rate_protocol ?
		PROTOCOL_VERSION_RATE : PROTOCOL_VERSION);
	MSG_WriteLong(&sv_client->netchan.message, svs.spawncount);
	MSG_WriteByte(&sv_client->netchan.message, sv.attractloop);
	MSG_WriteString(&sv_client->netchan.message, gamedir);

	if ((sv.state == ss_cinematic) || (sv.state == ss_pic))
	{
		playernum = -1;
	}
	else
	{
		playernum = sv_client - svs.clients;
	}

	MSG_WriteShort(&sv_client->netchan.message, playernum);

	/* send full levelname */
	MSG_WriteString(&sv_client->netchan.message, sv.configstrings[CS_NAME]);

	/* and, to a client that can read it, its snapshots per second */
	if (sv_client->rate_protocol)
	{
		MSG_WriteByte(&sv_client->netchan.message,
			(sv.fps > 0 ? sv.fps : 10) / sv_client->frame_div);
	}

	/* game server */
	if (sv.state == ss_game)
	{
		/* set up the entity for the client */
		CLNUM_EDICT(playernum)->s.number = playernum + 1;
		memset(&sv_client->lastcmd, 0, sizeof(sv_client->lastcmd));

		/* begin fetching configstrings */
		MSG_WriteByte(&sv_client->netchan.message, svc_stufftext);
		MSG_WriteString(&sv_client->netchan.message,
				va("cmd configstrings %i 0\n", svs.spawncount));
	}
}

static void
PrintOverflowConfigstrings(void)
{
	int i, n;

	n = StringList_Len(&sv.configstrings_overflow);

	if (!n)
	{
		return;
	}

	Com_Printf("Failed to load %i resources: configstrings overflowed\n", n);

	for (i = 0; i < n; i++)
	{
		Com_Printf("  %s\n", StringList_Elem(&sv.configstrings_overflow, i));
	}
}

static void
SV_Configstrings_f(void)
{
	int start;
	int max_msgutil;

	Com_DPrintf("Configstrings() from %s\n", sv_client->name);

	if (sv_client->state != cs_connected)
	{
		Com_Printf("configstrings not valid -- already spawned\n");
		return;
	}

	/* handle the case of a level changing while a client was connecting */
	if ((int)strtol(Cmd_Argv(1), (char **)NULL, 10) != svs.spawncount)
	{
		Com_Printf("SV_Configstrings_f from different level\n");
		SV_New_f();
		return;
	}

	start = (int)strtol(Cmd_Argv(2), (char **)NULL, 10);

	if (start < 0)
	{
		start = 0;
	}

	/* 560 is roughly the legacy safety margin */
	max_msgutil = (SV_Optimizations() & OPTIMIZE_MSGUTIL) ?
		SAFE_MARGIN : 560;

	/* write a packet full of data */
	while (start < MAX_CONFIGSTRINGS)
	{
		const char *cs;

		cs = sv.configstrings[start];

		if (*cs != '\0')
		{
			if ((sv_client->netchan.message.cursize + MSG_ConfigString_Size(cs))
				> (MAX_MSGLEN - (CMD_MARGIN + max_msgutil)))
			{
				break;
			}

			MSG_WriteByte(&sv_client->netchan.message, svc_configstring);
			MSG_WriteConfigString(&sv_client->netchan.message, start, cs);
		}

		start++;
	}

	/* send next command */
	if (start == MAX_CONFIGSTRINGS)
	{
		PrintOverflowConfigstrings();

		MSG_WriteByte(&sv_client->netchan.message, svc_stufftext);
		MSG_WriteString(&sv_client->netchan.message,
				va("cmd baselines %i 0\n", svs.spawncount));
	}
	else
	{
		MSG_WriteByte(&sv_client->netchan.message, svc_stufftext);
		MSG_WriteString(&sv_client->netchan.message,
				va("cmd configstrings %i %i\n", svs.spawncount, start));
	}
}

static void
SV_Baselines_f(void)
{
	int start;
	int max_msgutil;
	entity_state_t *base;

	Com_DPrintf("Baselines() from %s\n", sv_client->name);

	if (sv_client->state != cs_connected)
	{
		Com_Printf("baselines not valid -- already spawned\n");
		return;
	}

	/* handle the case of a level changing while a client was connecting */
	if ((int)strtol(Cmd_Argv(1), (char **)NULL, 10) != svs.spawncount)
	{
		Com_Printf("SV_Baselines_f from different level\n");
		SV_New_f();
		return;
	}

	start = (int)strtol(Cmd_Argv(2), (char **)NULL, 10);

	if (start < 0)
	{
		start = 0;
	}

	/* 560 is roughly the legacy safety margin */
	max_msgutil = (SV_Optimizations() & OPTIMIZE_MSGUTIL) ?
		SAFE_MARGIN : 560;

	/* write a packet full of data */
	while (start < sv.numbaselines)
	{
		base = &sv.baselines[start];

		if (base->modelindex || base->sound || base->effects)
		{
			if ((sv_client->netchan.message.cursize + MSG_DeltaEntity_Size(NULL, base, true, true))
				> (MAX_MSGLEN - (CMD_MARGIN + max_msgutil)))
			{
				break;
			}

			MSG_WriteByte(&sv_client->netchan.message, svc_spawnbaseline);
			MSG_WriteDeltaEntity(NULL, base,
					&sv_client->netchan.message,
					true, true);
		}

		start++;
	}

	/* send next command */
	if (start == sv.numbaselines)
	{
		MSG_WriteByte(&sv_client->netchan.message, svc_stufftext);
		MSG_WriteString(&sv_client->netchan.message,
				va("precache %i\n", svs.spawncount));
	}
	else
	{
		MSG_WriteByte(&sv_client->netchan.message, svc_stufftext);
		MSG_WriteString(&sv_client->netchan.message,
				va("cmd baselines %i %i\n", svs.spawncount, start));
	}
}

static void
SV_Begin_f(void)
{
	Com_DPrintf("Begin() from %s\n", sv_client->name);

	if (sv_client->state != cs_connected)
	{
		Com_Printf("begin not valid -- already spawned\n");
		return;
	}

	/* handle the case of a level changing while a client was connecting */
	if ((int)strtol(Cmd_Argv(1), (char **)NULL, 10) != svs.spawncount)
	{
		Com_Printf("SV_Begin_f from different level\n");
		SV_New_f();
		return;
	}

	sv_client->state = cs_spawned;
	sv_client->stringcmd_tokens = STRINGCMD_BURST;

	/* call the game begin function */
	ge->ClientBegin(sv_player);
	sv_client->commandMsec = CMD_CREDIT_MAX; /* a full bank on each map */
	sv_client->msec_clock = 0;

	Cbuf_InsertFromDefer();
}

static void
SV_NextDownload_f(void)
{
	int r;
	int percent;
	int size;

	if (!sv_client->download)
	{
		return;
	}

	r = sv_client->downloadsize - sv_client->downloadcount;

	if (r > 1024)
	{
		r = 1024;
	}

	MSG_WriteByte(&sv_client->netchan.message, svc_download);
	MSG_WriteShort(&sv_client->netchan.message, r);

	sv_client->downloadcount += r;
	size = sv_client->downloadsize;

	if (!size)
	{
		size = 1;
	}

	percent = (int)((int64_t)sv_client->downloadcount * 100 / size);
	MSG_WriteByte(&sv_client->netchan.message, percent);
	SZ_Write(&sv_client->netchan.message,
			sv_client->download + sv_client->downloadcount - r, r);

	if (sv_client->downloadcount != sv_client->downloadsize)
	{
		return;
	}

	FS_FreeFile(sv_client->download);
	sv_client->download = NULL;
}

static void
SV_BeginDownload_f(void)
{
	char *name;
	extern cvar_t *allow_download;
	extern cvar_t *allow_download_players;
	extern cvar_t *allow_download_models;
	extern cvar_t *allow_download_sounds;
	extern cvar_t *allow_download_maps;
	extern qboolean file_from_protected_pak;
	int offset = 0;

	name = Cmd_Argv(1);

	if (Cmd_Argc() > 2)
	{
		char *end = NULL;
		long parsed = strtol(Cmd_Argv(2), &end, 10); /* downloaded offset */
		if (end != Cmd_Argv(2) && parsed > 0)
		{
			offset = parsed > INT_MAX ? INT_MAX : (int)parsed;
		}
	}

	/* hacked by zoid to allow more conrol over download
	   first off, no .. or global allow check */
	if (strstr(name, "..") || strstr(name, "\\") || strstr(name, ":") || !allow_download->value
		/* leading dot is no good */
		|| (*name == '.')
		/* leading slash bad as well, must be in subdir */
		|| (*name == '/')
		/* restrict downloads to known asset subdirectories */
		|| (strncmp(name, "players/", 8) != 0 &&
			strncmp(name, "models/", 7) != 0 &&
			strncmp(name, "sound/", 6) != 0 &&
			strncmp(name, "maps/", 5) != 0 &&
			strncmp(name, "pics/", 5) != 0 &&
			strncmp(name, "env/", 4) != 0 &&
			strncmp(name, "textures/", 9) != 0 &&
			strncmp(name, "sprites/", 8) != 0)
		/* next up, skin check */
		|| ((strncmp(name, "players/", 8) == 0) && !allow_download_players->value)
		/* now models */
		|| ((strncmp(name, "models/", 7) == 0) && !allow_download_models->value)
		/* now sounds */
		|| ((strncmp(name, "sound/", 6) == 0) && !allow_download_sounds->value)
		/* now maps (note special case for maps, must not be in pak) */
		|| ((strncmp(name, "maps/", 5) == 0) && !allow_download_maps->value)
		/* MUST be in a subdirectory */
		|| !strstr(name, "/"))
	{
		MSG_WriteByte(&sv_client->netchan.message, svc_download);
		MSG_WriteShort(&sv_client->netchan.message, -1);
		MSG_WriteByte(&sv_client->netchan.message, 0);
		return;
	}

	if (sv_client->download)
	{
		FS_FreeFile(sv_client->download);
	}

	sv_client->downloadsize = FS_LoadFile(name, (void **)&sv_client->download);
	sv_client->downloadcount = offset;

	if (offset > sv_client->downloadsize)
	{
		sv_client->downloadcount = sv_client->downloadsize;
	}

	if (!sv_client->download || ((strncmp(name, "maps/", 5) == 0) && file_from_protected_pak))
	{
		Com_DPrintf("Couldn't download %s to %s\n", name, sv_client->name);

		if (sv_client->download)
		{
			FS_FreeFile(sv_client->download);
			sv_client->download = NULL;
		}

		MSG_WriteByte(&sv_client->netchan.message, svc_download);
		MSG_WriteShort(&sv_client->netchan.message, -1);
		MSG_WriteByte(&sv_client->netchan.message, 0);
		return;
	}

	SV_NextDownload_f();
	Com_DPrintf("Downloading %s to %s\n", name, sv_client->name);
}

/*
 * The client is going to disconnect, so remove the connection immediately
 */
static void
SV_Disconnect_f(void)
{
	SV_DropClient(sv_client);
}

/*
 * Dumps the serverinfo info string
 */
static void
SV_ShowServerinfo_f(void)
{
	Info_Print(Cvar_Serverinfo());
}

void
SV_Nextserver(void)
{
	const char *v;

	if ((sv.state == ss_game) ||
		((sv.state == ss_pic) &&
		 !Cvar_VariableValue("coop")))
	{
		return; /* can't nextserver while playing a normal game */
	}

	svs.spawncount++; /* make sure another doesn't sneak in */
	v = Cvar_VariableString("nextserver");

	if (!v[0])
	{
		Cbuf_AddText("killserver\n");
	}
	else
	{
		Cbuf_AddText((char *)v);
		Cbuf_AddText("\n");
	}

	Cvar_Set("nextserver", "");
}

/*
 * A cinematic has completed or been aborted by a client, so move
 * to the next server,
 */
static void
SV_Nextserver_f(void)
{
	if ((int)strtol(Cmd_Argv(1), (char **)NULL, 10) != svs.spawncount)
	{
		Com_DPrintf("Nextserver() from wrong level, from %s\n", sv_client->name);
		return; /* leftover from last server */
	}

	Com_DPrintf("Nextserver() from %s\n", sv_client->name);

	SV_Nextserver();
}

typedef struct
{
	char *name;
	void (*func)(void);
} ucmd_t;

ucmd_t ucmds[] = {
	/* auto issued */
	{"new", SV_New_f},
	{"configstrings", SV_Configstrings_f},
	{"baselines", SV_Baselines_f},
	{"begin", SV_Begin_f},
	{"nextserver", SV_Nextserver_f},
	{"disconnect", SV_Disconnect_f},

	/* issued by hand at client consoles */
	{"info", SV_ShowServerinfo_f},

	{"download", SV_BeginDownload_f},
	{"nextdl", SV_NextDownload_f},

	{NULL, NULL}
};

void
SV_ExecuteUserCommand(char *s)
{
	ucmd_t *u;

	/* Security Fix... This is being set to false so that client's can't
	   macro expand variables on the server.  It seems unlikely that a
	   client ever ought to need to be able to do this... */
	Cmd_TokenizeString(s, false);
	sv_player = CL_EDICT(sv_client);

	for (u = ucmds; u->name; u++)
	{
		if (!strcmp(Cmd_Argv(0), u->name))
		{
			u->func();
			break;
		}
	}

	if (!u->name && (sv.state == ss_game) && (sv_client->state == cs_spawned))
	{
		ge->ClientCommand(sv_player);
	}
}

/*
 * With sv_enforcetime a client may run no more usercmd time than real time
 * has passed (SV_SpendCommandTime). A command that costs more than the credit
 * is shortened to it, and one with no credit is dropped; dropping every
 * excess command would stall the player instead of correcting them. The
 * local client is exempt.
 */
static void
SV_ClientThink(client_t *cl, usercmd_t *cmd)
{
	usercmd_t limited;

	if (sv_enforcetime->value && cl->netchan.remote_address.type != NA_LOOPBACK)
	{
		int now = Sys_Milliseconds();
		int cost = cmd->msec > 0 ? cmd->msec : 1;
		int msec = SV_SpendCommandTime(&cl->commandMsec, &cl->msec_clock, now, cost);

		if (msec < cost)
		{
			cl->msec_overage += cost - msec;

			if ((unsigned int)(now - cl->msec_report) > 10000)
			{
				Com_Printf("%s: usercmd time ran %d ms ahead of real time\n", cl->name,
					cl->msec_overage);
				cl->msec_overage = 0;
				cl->msec_report = now;
			}

			if (!msec)
			{
				return;
			}

			if (cmd->msec > 0)
			{
				limited = *cmd;
				limited.msec = (byte)msec;
				cmd = &limited;
			}
		}
	}

	ge->ClientThink(CL_EDICT(cl), cmd);
}

/* Every applied userinfo change runs game code and broadcasts to all clients,
 * and a client can send one in every packet. A spawned client gets one change
 * per second; faster ones are coalesced into the newest and applied once the
 * second is up, so a quick legitimate edit is delayed, never lost. */
#define USERINFO_COOLDOWN 1000

static void
SV_ApplyUserinfo(client_t *cl, const char *userinfo)
{
	Q_strlcpy(cl->userinfo, userinfo, sizeof(cl->userinfo));
	cl->userinfo_time = svs.realtime;
	cl->userinfo_pending = false;
	SV_UserinfoChanged(cl);
}

static void
SV_ReceiveUserinfo(client_t *cl, const char *userinfo)
{
	int elapsed = svs.realtime - cl->userinfo_time;

	/* svs.realtime can be pulled back to the game clock; a negative gap has elapsed */
	if (cl->state >= cs_connected && cl->userinfo_time && elapsed >= 0 &&
		elapsed < USERINFO_COOLDOWN)
	{
		Q_strlcpy(cl->userinfo_new, userinfo, sizeof(cl->userinfo_new));
		cl->userinfo_pending = true;
		cl->net_userinfo_held++;
		return;
	}

	SV_ApplyUserinfo(cl, userinfo);
}

/* Once per server frame: refills the string-command budget and applies a
 * userinfo change held back by the cooldown. */
void
SV_ClientHousekeeping(client_t *cl)
{
	int elapsed = svs.realtime - cl->userinfo_time;

	/* called once per server frame: 60 string commands a second, 60 in a burst */
	cl->stringcmd_tokens = SV_StringCmdTokens(cl->stringcmd_tokens, sv.framenum,
		sv.fps > 0 ? sv.fps : 10);

	if (cl->userinfo_pending && (elapsed >= USERINFO_COOLDOWN || elapsed < 0))
	{
		SV_ApplyUserinfo(cl, cl->userinfo_new);
	}
}

/*
 * The current net_message is parsed for the given client
 */
void
SV_ExecuteClientMessage(client_t *cl)
{
	int c;
	char *s;

	usercmd_t nullcmd;
	usercmd_t oldest, oldcmd, newcmd;
	int net_drop;
	int stringCmdCount;
	int checksum, calculatedChecksum;
	int checksumIndex;
	qboolean move_issued;
	int lastframe;

	sv_client = cl;
	sv_player = CL_EDICT(sv_client);

	/* only allow one move command */
	move_issued = false;
	stringCmdCount = 0;

	while (1)
	{
		if (net_message.readcount > net_message.cursize)
		{
			Com_Printf("SV_ReadClientMessage: badread\n");
			SV_DropClient(cl);
			return;
		}

		c = MSG_ReadByte(&net_message);

		if (c == -1)
		{
			break;
		}

		switch (c)
		{
			default:
				Com_Printf("SV_ReadClientMessage: unknown command char\n");
				SV_DropClient(cl);
				return;

			case clc_nop:
				break;

			case clc_userinfo:
				SV_ReceiveUserinfo(cl, MSG_ReadString(&net_message));
				break;

			case clc_move:

				if (move_issued)
				{
					return; /* someone is trying to cheat... */
				}

				move_issued = true;
				checksumIndex = net_message.readcount;
				checksum = MSG_ReadByte(&net_message);
				lastframe = MSG_ReadLong(&net_message);

				if (lastframe != cl->lastframe)
				{
					cl->lastframe = lastframe;

					if (cl->lastframe > 0)
					{
						cl->frame_latency[cl->lastframe & (LATENCY_COUNTS - 1)] =
							svs.realtime - cl->frames[cl->lastframe & UPDATE_MASK].senttime;
					}
				}

				memset(&nullcmd, 0, sizeof(nullcmd));
				MSG_ReadDeltaUsercmd(&net_message, &nullcmd, &oldest);
				MSG_ReadDeltaUsercmd(&net_message, &oldest, &oldcmd);
				MSG_ReadDeltaUsercmd(&net_message, &oldcmd, &newcmd);

				if (cl->state != cs_spawned)
				{
					cl->lastframe = -1;
					break;
				}

				if (net_message.readcount > net_message.cursize ||
					net_message.readcount - checksumIndex - 1 < 0)
				{
					Com_Printf("SV_ReadClientMessage: truncated move from %s\n", cl->name);
					SV_DropClient(cl);
					return;
				}

				/* if the checksum fails, ignore the rest of the packet */
				calculatedChecksum = COM_BlockSequenceCRCByte(
					net_message.data + checksumIndex + 1,
					net_message.readcount - checksumIndex - 1,
					cl->netchan.incoming_sequence);

				if (calculatedChecksum != checksum)
				{
					Com_DPrintf("Failed command checksum for %s (%d != %d)/%d\n",
							cl->name, calculatedChecksum, checksum,
							cl->netchan.incoming_sequence);
					return;
				}

				if (!sv_paused->value)
				{
					net_drop = cl->netchan.dropped;

					if (net_drop < 20)
					{
						while (net_drop > 2)
						{
							SV_ClientThink(cl, &cl->lastcmd);

							net_drop--;
						}

						if (net_drop > 1)
						{
							SV_ClientThink(cl, &oldest);
						}

						if (net_drop > 0)
						{
							SV_ClientThink(cl, &oldcmd);
						}
					}

					SV_ClientThink(cl, &newcmd);
				}

				cl->lastcmd = newcmd;
				break;

			case clc_stringcmd:
				s = MSG_ReadString(&net_message);

				/* malicious users may try using too many string commands */
				if (cl->state >= cs_connected && --cl->stringcmd_tokens < 0)
				{
					cl->stringcmd_tokens = 0; /* over budget; drop it */
					cl->net_cmds_dropped++;
				}
				else if (++stringCmdCount < MAX_STRINGCMDS)
				{
					SV_ExecuteUserCommand(s);
				}

				if (cl->state == cs_zombie)
				{
					return; /* disconnect command */
				}

				break;
		}
	}
}

