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
 * Server main function and correspondig stuff
 *
 * =======================================================================
 */

#include "header/server.h"
#ifndef DEDICATED_ONLY
#include "../client/header/performance.h"
#endif

#define HEARTBEAT_SECONDS 300

netadr_t master_adr[MAX_MASTERS]; /* address of group servers */

client_t *sv_client; /* current client */

static cvar_t *sv_optimize_sp_loadtime;
static cvar_t *sv_optimize_mp_loadtime;
static cvar_t *bot_profile;

cvar_t *sv_paused;
cvar_t *sv_fps;
cvar_t *sv_split_fps;
cvar_t *sv_timedemo;
cvar_t *sv_enforcetime;
cvar_t *timeout; /* seconds without any message */
cvar_t *zombietime; /* seconds to sink messages after disconnect */
cvar_t *rcon_password; /* password for remote server commands */
cvar_t *allow_download;
cvar_t *allow_download_players;
cvar_t *allow_download_models;
cvar_t *allow_download_sounds;
cvar_t *allow_download_maps;
cvar_t *sv_airaccelerate;
cvar_t *sv_noreload; /* don't reload level state when reentering */
cvar_t *maxclients; /* rename sv_maxclients */
cvar_t *sv_showclamp;
cvar_t *sv_minrate;
cvar_t *sv_maxrate;
cvar_t *hostname;
cvar_t *public_server; /* should heartbeats be sent */
cvar_t *sv_entfile; /* External entity files. */
cvar_t *sv_downloadserver; /* Download server. */

void SV_ConnectionlessPacket(void);

#define TEAM_HISTORY_SIZE 32

typedef struct
{
	netadr_t adr;
	char name[32];
	pp_team_t team;
	int switch_time;
	int disconnect_time;
	qboolean used;
} sv_team_history_t;

static sv_team_history_t sv_team_history[TEAM_HISTORY_SIZE];
static int sv_team_history_next;

void
SV_ResetTeamHistory(void)
{
	memset(sv_team_history, 0, sizeof(sv_team_history));
	sv_team_history_next = 0;
}

static void
SV_RecordTeamHistory(const client_t *cl, qboolean disconnected)
{
	sv_team_history_t *slot = NULL;
	const char *name;

	if (!cl || cl->bot || cl->netchan.remote_address.type == NA_LOOPBACK ||
		cl->team == PP_TEAM_AUTO)
	{
		return;
	}

	name = Info_ValueForKey(cl->userinfo, "name");
	for (int i = 0; i < TEAM_HISTORY_SIZE; i++)
	{
		if (sv_team_history[i].used &&
			NET_CompareBaseAdr(sv_team_history[i].adr, cl->netchan.remote_address) &&
			!Q_stricmp(sv_team_history[i].name, name))
		{
			slot = &sv_team_history[i];
			break;
		}
	}

	if (!slot)
	{
		slot = &sv_team_history[sv_team_history_next];
		sv_team_history_next = (sv_team_history_next + 1) % TEAM_HISTORY_SIZE;
	}

	slot->used = true;
	slot->adr = cl->netchan.remote_address;
	Q_strlcpy(slot->name, name, sizeof(slot->name));
	slot->team = cl->team;
	slot->switch_time = cl->team_switch_time;
	if (disconnected)
	{
		slot->disconnect_time = svs.realtime ? svs.realtime : 1;
	}
}

void
SV_RestoreTeamHistory(client_t *cl)
{
	const char *name;
	sv_team_history_t *best = NULL;

	if (!cl || cl->bot || cl->netchan.remote_address.type == NA_LOOPBACK ||
		svs.gamemode != GAMEMODE_DM || !Cvar_VariableValue("sv_team_deathmatch"))
	{
		return;
	}

	name = Info_ValueForKey(cl->userinfo, "name");
	for (int i = 0; i < TEAM_HISTORY_SIZE; i++)
	{
		sv_team_history_t *e = &sv_team_history[i];
		int ref_time;

		if (!e->used || !NET_CompareBaseAdr(e->adr, cl->netchan.remote_address))
		{
			continue;
		}

		ref_time = e->disconnect_time ? e->disconnect_time : e->switch_time;
		if (!ref_time || (unsigned int)(svs.realtime - ref_time) >= 10000)
		{
			continue;
		}

		if (!Q_stricmp(e->name, name))
		{
			best = e;
			break;
		}
		if (!best)
		{
			best = e;
		}
	}

	if (best)
	{
		cl->team = best->team;
		cl->team_switch_time = best->switch_time ? best->switch_time :
			(best->disconnect_time ? best->disconnect_time : 1);
	}
}

/*
 * Called when the player is totally leaving the server, either willingly
 * or unwillingly.  This is NOT called if the entire server is quiting
 * or crashing.
 */
void
SV_DropClient(client_t *drop)
{
	if (drop->bot)
	{
		ge->ClientDisconnect(CL_EDICT(drop));
		CL_EDICT(drop)->svflags &= ~SVF_BOT;
		memset(drop, 0, sizeof(*drop));
		return;
	}

	SV_RecordTeamHistory(drop, true);

	/* add the disconnect */
	MSG_WriteByte(&drop->netchan.message, svc_disconnect);

	if (drop->state == cs_spawned)
	{
		/* call the prog function for removing a client
		   this will remove the body, among other things */
		ge->ClientDisconnect(CL_EDICT(drop));
	}

	if (drop->download)
	{
		FS_FreeFile(drop->download);
		drop->download = NULL;
	}

	drop->state = cs_zombie; /* become free in a few seconds */
	drop->name[0] = 0;
}

/*
 * Builds the string that is sent as heartbeats and status replies
 */
char *
SV_StatusString(void)
{
	char player[1024];
	static char status[MAX_MSGLEN - 16];
	int i;
	client_t *cl;
	int statusLength;
	int playerLength;

	strcpy(status, Cvar_Serverinfo());
	Q_strlcat(status, "\n", sizeof(status));
	statusLength = (int)strlen(status);

	for (i = 0; i < maxclients->value; i++)
	{
		cl = &svs.clients[i];

		if ((cl->state == cs_connected) || (cl->state == cs_spawned))
		{
			Com_sprintf(player, sizeof(player), "%i %i \"%s\"\n",
					CL_EDICT(cl)->client->ps.stats[STAT_FRAGS], cl->ping, cl->name);
			playerLength = (int)strlen(player);

			if (statusLength + playerLength >= sizeof(status))
			{
				break; /* can't hold any more */
			}

			strcpy(status + statusLength, player);
			statusLength += playerLength;
		}
	}

	return status;
}

/*
 * Updates the cl->ping variables
 */
static void
SV_CalcPings(void)
{
	int i, j;
	client_t *cl;
	int total, count;

	for (i = 0; i < maxclients->value; i++)
	{
		cl = &svs.clients[i];

		if (cl->state != cs_spawned)
		{
			continue;
		}

		SV_ClientHousekeeping(cl);

		total = 0;
		count = 0;

		for (j = 0; j < LATENCY_COUNTS; j++)
		{
			if (cl->frame_latency[j] > 0)
			{
				count++;
				total += cl->frame_latency[j];
			}
		}

		cl->ping = (!count) ? 0 : (total / count);

		/* let the game dll know about the ping */
		CL_EDICT(cl)->client->ping = cl->ping;
	}
}

static void
SV_ReadPackets(void)
{
	int i;
	client_t *cl;
	int qport;

	while (NET_GetPacket(NS_SERVER, &net_from, &net_message))
	{
		/* check for connectionless packet (0xffffffff) first */
		if (*(int *)net_message.data == -1)
		{
			SV_ConnectionlessPacket();
			continue;
		}

		/* read the qport out of the message so we can fix up
		   stupid address translating routers */
		MSG_BeginReading(&net_message);
		MSG_ReadLong(&net_message); /* sequence number */
		MSG_ReadLong(&net_message); /* sequence number */
		qport = MSG_ReadShort(&net_message) & 0xffff;

		/* check for packets from connected clients */
		for (i = 0, cl = svs.clients; i < maxclients->value; i++, cl++)
		{
			if (cl->state == cs_free || cl->bot)
			{
				continue;
			}

			if (!NET_CompareBaseAdr(net_from, cl->netchan.remote_address))
			{
				continue;
			}

			if (cl->netchan.qport != qport)
			{
				continue;
			}

			if (cl->netchan.remote_address.port != net_from.port)
			{
				Com_Printf("%s: fixing up a translated port\n", __func__);
				cl->netchan.remote_address.port = net_from.port;
			}

			if (Netchan_Process(&cl->netchan, &net_message))
			{
				/* this is a valid, sequenced packet, so process it */
				if (cl->state != cs_zombie)
				{
					cl->lastmessage = svs.realtime; /* don't timeout */

					if (!(sv.demofile && (sv.state == ss_demo)))
					{
						SV_ExecuteClientMessage(cl);
					}
				}
			}

			break;
		}

		if (i != maxclients->value)
		{
			continue;
		}
	}
}

/*
 * If a packet has not been received from a client for timeout->value
 * seconds, drop the conneciton.  Server frames are used instead of
 * realtime to avoid dropping the local client while debugging.
 *
 * When a client is normally dropped, the client_t goes into a zombie state
 * for a few seconds to make sure any final reliable message gets resent
 * if necessary
 */
static void
SV_CheckTimeouts(void)
{
	int i;
	client_t *cl;
	int droppoint;
	int zombiepoint;

	droppoint = svs.realtime - 1000 * timeout->value;
	zombiepoint = svs.realtime - 1000 * zombietime->value;

	for (i = 0, cl = svs.clients; i < maxclients->value; i++, cl++)
	{
		if (cl->bot)
			continue;

		/* message times may be wrong across a changelevel */
		if (cl->lastmessage > svs.realtime)
		{
			cl->lastmessage = svs.realtime;
		}

		if ((cl->state == cs_zombie) &&
			(cl->lastmessage < zombiepoint))
		{
			cl->state = cs_free; /* can now be reused */
			continue;
		}

		if (((cl->state == cs_connected) || (cl->state == cs_spawned)) &&
			(cl->lastmessage < droppoint))
		{
			SV_BroadcastPrintf(PRINT_HIGH, "%s timed out\n", cl->name);
			SV_DropClient(cl);
			cl->state = cs_free; /* don't bother with zombie state */
		}
	}
}

/*
 * This has to be done before the world logic, because
 * player processing happens outside RunWorldFrame
 */
void
SV_PrepWorldFrame(void)
{
	edict_t *ent;
	int i;

	for (i = 0; i < ge->num_edicts; i++, ent++)
	{
		ent = EDICT_NUM(i);

		/* events only last for a single message; remember them for clients
		   that skip this frame */
		if (ent->s.event)
		{
			sv.event_prev_frame[i] = sv.event_frame[i];
			sv.event_frame[i] = sv.framenum;
			sv.event_value[i] = (byte)ent->s.event;
		}

		ent->s.event = 0;
	}
}

static void
SV_RunGameFrame(void)
{
#ifndef DEDICATED_ONLY
	if (host_speeds->value)
	{
		time_before_game = Sys_Milliseconds();
	}
#endif

	/* we always need to bump framenum, even if we
	   don't run the world, otherwise the delta
	   compression can get confused when a client
	   has the "current" frame */
	sv.framenum++;
	sv.time = sv.framenum * sv.frametime;

	/* don't run if paused */
	if (!sv_paused->value || (maxclients->value > 1))
	{
		ge->RunFrame();

		/* never get more than one tic behind */
		if (sv.time < svs.realtime)
		{
			if (sv_showclamp->value)
			{
				Com_Printf("sv highclamp\n");
			}

			svs.realtime = sv.time;
		}
	}

#ifndef DEDICATED_ONLY
	if (host_speeds->value)
	{
		time_after_game = Sys_Milliseconds();
	}
#endif
}

int
SV_Optimizations(void)
{
	cvar_t *cv;

	if (svs.gamemode <= 0 || svs.gamemode > 3)
	{
		return 0;
	}

	cv = (svs.gamemode == GAMEMODE_SP) ?
		sv_optimize_sp_loadtime : sv_optimize_mp_loadtime;

	return cv ? cv->value : 0;
}

void
SV_Frame(int usec)
{
	int opt_sendrate;
	long long frame_start, game_start = 0, game_us = 0;
	static long long last_profile_tick;

#ifndef DEDICATED_ONLY
	time_before_game = time_after_game = 0;
#endif

	/* if server is not active, do nothing */
	if (!svs.initialized)
	{
		return;
	}
	frame_start = bot_profile->value ? Sys_Microseconds() : 0;
	if (!frame_start)
		last_profile_tick = 0;

	svs.realtime += usec / 1000;

	/* keep the random time dependent */
	randk();

	/* check timeouts */
	SV_CheckTimeouts();

	/* get packets from clients */
	SV_ReadPackets();

	/* send messages more often to new clients getting ready for spawning in
	   speeds up the process of sending configstrings, entty deltas, etc.
	*/
	opt_sendrate = SV_Optimizations() & OPTIMIZE_SENDRATE;

	if (opt_sendrate)
	{
		SV_SendPrepClientMessages();
	}

	/* move autonomous things around if enough time has passed */
	if (!sv_timedemo->value && (svs.realtime < sv.time))
	{
		/* never let the time get too far off */
		if (sv.time - svs.realtime > sv.frametime)
		{
			if (sv_showclamp->value)
			{
				Com_Printf("sv lowclamp\n");
			}

			svs.realtime = sv.time - sv.frametime;
		}

		NET_Sleep(sv.time - svs.realtime);
		return;
	}

	/* update ping based on the last known frame from all clients */
	SV_CalcPings();

	/* let everything in the world think and move */
#ifndef DEDICATED_ONLY
	long long perf_begin = CL_PerfEnabled() ? Sys_Microseconds() : 0;
#endif
	if (frame_start)
		game_start = Sys_Microseconds();
	SV_RunGameFrame();
	if (frame_start)
		game_us = Sys_Microseconds() - game_start;
#ifndef DEDICATED_ONLY
	if (perf_begin) CL_PerfAddSimulation(Sys_Microseconds() - perf_begin);
	perf_begin = CL_PerfEnabled() ? Sys_Microseconds() : 0;
#endif

	/* send messages back to the clients that had packets read this frame */
	SV_SendClientMessages();
#ifndef DEDICATED_ONLY
	if (perf_begin) CL_PerfAddSnapshot(Sys_Microseconds() - perf_begin);
#endif

	/* if not optimizing, send all messages here */
	if (!opt_sendrate)
	{
		SV_SendPrepClientMessages();
	}

	/* save the entire world state if recording a serverdemo */
	SV_RecordDemoMessage();

	/* send a heartbeat to the master if needed */
	Master_Heartbeat();

	/* clear teleport flags, etc for next frame */
	SV_PrepWorldFrame();
	if (frame_start)
	{
		Com_Printf("bot_profile server frame=%d work_us=%lld game_us=%lld interval_us=%lld\n",
			sv.framenum, Sys_Microseconds() - frame_start, game_us,
			last_profile_tick && sv.framenum > 1 ? frame_start - last_profile_tick : 0);
		last_profile_tick = frame_start;
	}
}

/*
 * Send a message to the master every few minutes to
 * let it know we are alive, and log information
 */
void
Master_Heartbeat(void)
{
	char *string;
	int i;

	if (!dedicated || !dedicated->value)
	{
		return; /* only dedicated servers send heartbeats */
	}

	if (!public_server || !public_server->value)
	{
		return; /* a private dedicated game */
	}

	/* check for time wraparound */
	if (svs.last_heartbeat > svs.realtime)
	{
		svs.last_heartbeat = svs.realtime;
	}

	if (svs.realtime - svs.last_heartbeat < HEARTBEAT_SECONDS * 1000)
	{
		return; /* not time to send yet */
	}

	svs.last_heartbeat = svs.realtime;

	/* send the same string that we would give for a status OOB command */
	string = SV_StatusString();

	/* send to group master */
	for (i = 0; i < MAX_MASTERS; i++)
	{
		if (master_adr[i].port)
		{
			Com_Printf("Sending heartbeat to %s\n",
					NET_AdrToString(master_adr[i]));
			Netchan_OutOfBandPrint(NS_SERVER, master_adr[i],
					"heartbeat\n%s", string);
		}
	}
}

/*
 * Informs all masters that this server is going down
 */
static void
Master_Shutdown(void)
{
	int i;

	if (!dedicated || !dedicated->value)
	{
		return; /* only dedicated servers send heartbeats */
	}

	if (!public_server || !public_server->value)
	{
		return; /* a private dedicated game */
	}

	/* send to group master */
	for (i = 0; i < MAX_MASTERS; i++)
	{
		if (master_adr[i].port)
		{
			if (i > 0)
			{
				Com_Printf("Sending heartbeat to %s\n",
						NET_AdrToString(master_adr[i]));
			}

			Netchan_OutOfBandPrint(NS_SERVER, master_adr[i], "shutdown");
		}
	}
}

static void
SV_SetTeamSkin(client_t *cl)
{
	if (svs.gamemode != GAMEMODE_DM || !Cvar_VariableValue("sv_team_deathmatch"))
	{
		return;
	}

	if (!cl->bot)
	{
		pp_team_t preference = PP_TeamFromColor(Info_ValueForKey(cl->userinfo, "pp_team"));
		if (preference != PP_TEAM_AUTO && preference != cl->team)
		{
			int counts[PP_TEAM_COUNT] = {0};

			for (int i = 0; i < maxclients->value; ++i)
			{
				const client_t *other = &svs.clients[i];
				if (other == cl || other->state < cs_connected || other->team == PP_TEAM_AUTO)
				{
					continue;
				}
				const char *spectator = Info_ValueForKey(other->userinfo, "spectator");
				if (*spectator && strcmp(spectator, "0"))
				{
					continue;
				}
				++counts[other->team];
			}

			if (cl->team != PP_TEAM_AUTO)
			{
				if (cl->team_switch_time && (unsigned int)(svs.realtime - cl->team_switch_time) < 10000)
				{
					SV_ClientPrintf(cl, PRINT_HIGH, "You cannot switch teams so soon.\n");
					Info_SetValueForKey(cl->userinfo, "pp_team", PP_TeamColor(cl->team));
					Info_SetValueForKey(cl->userinfo, "skin", va("soldier/%s", PP_TeamColor(cl->team)));
					return;
				}
				if (counts[preference] > counts[cl->team])
				{
					SV_ClientPrintf(cl, PRINT_HIGH, "Cannot switch to the larger team.\n");
					Info_SetValueForKey(cl->userinfo, "pp_team", PP_TeamColor(cl->team));
					Info_SetValueForKey(cl->userinfo, "skin", va("soldier/%s", PP_TeamColor(cl->team)));
					return;
				}
				cl->team_switch_time = svs.realtime ? svs.realtime : 1;
				cl->team = preference;
				SV_RecordTeamHistory(cl, false);
			}
			else if (cl->netchan.remote_address.type != NA_LOOPBACK)
			{
				pp_team_t other_team = (preference == PP_TEAM_GREEN) ? PP_TEAM_RED : PP_TEAM_GREEN;
				if (counts[preference] <= counts[other_team])
				{
					cl->team = preference;
				}
			}
			else
			{
				cl->team = preference;
			}
		}
	}
	if (cl->team == PP_TEAM_AUTO)
	{
		int players[PP_TEAM_COUNT] = {0};
		int bots[PP_TEAM_COUNT] = {0};
		for (int i = 0; i < maxclients->value; ++i)
		{
			const client_t *other = &svs.clients[i];
			if (other->state < cs_connected || other->team == PP_TEAM_AUTO)
			{
				continue;
			}
			const char *spectator = Info_ValueForKey(other->userinfo, "spectator");
			if (*spectator && strcmp(spectator, "0"))
			{
				continue;
			}
			++players[other->team];
			bots[other->team] += other->bot;
		}
		if (players[PP_TEAM_GREEN] != players[PP_TEAM_RED])
		{
			cl->team = players[PP_TEAM_GREEN] < players[PP_TEAM_RED] ? PP_TEAM_GREEN : PP_TEAM_RED;
		}
		else
		{
			cl->team = bots[PP_TEAM_GREEN] <= bots[PP_TEAM_RED] ? PP_TEAM_GREEN : PP_TEAM_RED;
		}
		Info_SetValueForKey(cl->userinfo, "pp_team", PP_TeamColor(cl->team));
	}
	Info_SetValueForKey(cl->userinfo, "skin", va("soldier/%s", PP_TeamColor(cl->team)));
}

static void
SV_ApplyClientRate(client_t *cl)
{
	int fps = sv.fps > 0 ? sv.fps : 10;
	int scale = 1;
	int minrate = (int)sv_minrate->value;
	int maxrate = (int)sv_maxrate->value;

	if (cl->frame_div > 0 && fps > 10)
	{
		scale = Q_max(fps / cl->frame_div / 10, 1);
	}

	if (minrate < 100)
	{
		minrate = 100;
	}

	cl->rate = SV_ClientRate(Info_ValueForKey(cl->userinfo, "rate"),
		minrate * scale, maxrate >= 100 ? maxrate * scale : maxrate);
}

int
SV_FPS(void)
{
	return sv.fps > 0 ? sv.fps : 10;
}

/* Pull common fields from the changed userinfo after applying server rules. */
void
SV_UserinfoChanged(client_t *cl)
{
	int i;

	SV_SetTeamSkin(cl);
	/* call prog code to allow overrides */
	ge->ClientUserinfoChanged(CL_EDICT(cl), cl->userinfo);

	/* name for C code */
	Q_strlcpy(cl->name, Info_ValueForKey(cl->userinfo, "name"), sizeof(cl->name));

	/* mask off high bit */
	for (i = 0; i < sizeof(cl->name); i++)
	{
		cl->name[i] &= 127;
	}

	/* rate command: whatever the client asks for, inside the server's limits */
	SV_ApplyClientRate(cl);
}

/*
 * How often a client is sent a snapshot. A client that asked for a rate
 * (userinfo cl_updaterate) gets the fastest one the server can do at or below
 * it; any other client keeps the 10 Hz stream it understands.
 */
void
SV_SetClientSnapshotRate(client_t *cl)
{
	const char *val = Info_ValueForKey(cl->userinfo, "cl_updaterate");
	int fps = sv.fps > 0 ? sv.fps : 10;
	int wanted;

	cl->rate_protocol = val[0] != 0;
	wanted = cl->rate_protocol ? (int)strtol(val, NULL, 10) : 10;
	if (wanted < 10)
	{
		wanted = 10;
	}

	cl->frame_div = 1;
	while (fps / cl->frame_div > wanted && !(fps % (cl->frame_div * 2)))
	{
		cl->frame_div *= 2;
	}

	/* the 10 Hz stream has to be exactly 10 Hz */
	if (!cl->rate_protocol)
	{
		cl->frame_div = fps / 10;
	}

	SV_ApplyClientRate(cl);
}

/*
 * Only called at quake2.exe startup, not for each game
 */
void
SV_Init(void)
{
	SV_InitOperatorCommands();

	sv_optimize_sp_loadtime = Cvar_Get("sv_optimize_sp_loadtime", "7", 0);
	sv_optimize_mp_loadtime = Cvar_Get("sv_optimize_mp_loadtime", "0", 0);
	bot_profile = Cvar_Get("bot_profile", "0", 0);

	rcon_password = Cvar_Get("rcon_password", "", 0);
	Cvar_Get("skill", "1", 0);
	Cvar_Get("singleplayer", "0", CVAR_SERVERINFO | CVAR_LATCH);
	Cvar_Get("deathmatch", "0", CVAR_SERVERINFO | CVAR_LATCH);
	Cvar_Get("sv_team_deathmatch", "0", CVAR_SERVERINFO | CVAR_LATCH);
	Cvar_Get("coop", "0", CVAR_SERVERINFO | CVAR_LATCH);
	Cvar_Get("dmflags", va("%i", DF_INSTANT_ITEMS), CVAR_SERVERINFO);
	Cvar_Get("fraglimit", "0", CVAR_SERVERINFO);
	Cvar_Get("timelimit", "0", CVAR_SERVERINFO);
	Cvar_Get("cheats", "0", CVAR_SERVERINFO | CVAR_LATCH);
	Cvar_Get("protocol", va("%i", PROTOCOL_VERSION), CVAR_SERVERINFO | CVAR_NOSET);
	maxclients = Cvar_Get("maxclients", "1", CVAR_SERVERINFO | CVAR_LATCH);
	hostname = Cvar_Get("hostname", "noname", CVAR_SERVERINFO | CVAR_ARCHIVE);
	timeout = Cvar_Get("timeout", "125", 0);
	zombietime = Cvar_Get("zombietime", "2", 0);
	sv_showclamp = Cvar_Get("showclamp", "0", 0);
	/* One snapshot is at most MAX_MSGLEN (4096) bytes, ten times a second: nothing above
	   ~40000 can be used. Clients are raised to the floor and held to the ceiling. */
	sv_minrate = Cvar_Get("sv_minrate", "20000", CVAR_ARCHIVE);
	sv_maxrate = Cvar_Get("sv_maxrate", "40000", CVAR_ARCHIVE);
	sv_paused = Cvar_Get("paused", "0", 0);
	sv_timedemo = Cvar_Get("timedemo", "0", 0);
	sv_enforcetime = Cvar_Get("sv_enforcetime", "1", 0);
	/* server frames per second in deathmatch: 10, 20 or 40, applied on map load */
	sv_fps = Cvar_Get("sv_fps", "40", CVAR_SERVERINFO | CVAR_ARCHIVE);
	/* A positive override applies only to local split-screen deathmatch. */
	sv_split_fps = Cvar_Get("sv_split_fps", "0", CVAR_ARCHIVE);
	allow_download = Cvar_Get("allow_download", "1", CVAR_ARCHIVE);
	allow_download_players = Cvar_Get("allow_download_players", "0", CVAR_ARCHIVE);
	allow_download_models = Cvar_Get("allow_download_models", "1", CVAR_ARCHIVE);
	allow_download_sounds = Cvar_Get("allow_download_sounds", "1", CVAR_ARCHIVE);
	allow_download_maps = Cvar_Get("allow_download_maps", "1", CVAR_ARCHIVE);
	sv_downloadserver = Cvar_Get ("sv_downloadserver", "", 0);

	sv_noreload = Cvar_Get("sv_noreload", "0", 0);

	sv_airaccelerate = Cvar_Get("sv_airaccelerate", "0", CVAR_LATCH);

	public_server = Cvar_Get("public", "0", 0);

	sv_entfile = Cvar_Get("sv_entfile", "1", CVAR_ARCHIVE);

	SZ_Init(&net_message, net_message_buffer, sizeof(net_message_buffer));
}

/*
 * Used by SV_Shutdown to send a final message to all
 * connected clients before the server goes down. The
 * messages are sent immediately, not just stuck on the
 * outgoing message list, because the server is going
 * to totally exit after returning from this function.
 */
void
SV_FinalMessage(char *message, qboolean reconnect)
{
	int i;
	client_t *cl;

	SZ_Clear(&net_message);
	MSG_WriteByte(&net_message, svc_print);
	MSG_WriteByte(&net_message, PRINT_HIGH);
	MSG_WriteString(&net_message, message);

	if (reconnect)
	{
		MSG_WriteByte(&net_message, svc_reconnect);
	}
	else
	{
		MSG_WriteByte(&net_message, svc_disconnect);
	}

	/* stagger the packets to crutch operating system limited buffers */
	/* DG: we can't just use the maxclients cvar here for the number of clients,
	 *     because this is called by SV_Shutdown() and the shut down server might have
	 *     a different number of clients (e.g. 1 if it's single player), when maxclients
	 *     has already been set to a higher value for multiplayer (e.g. 4 for coop)
	 *     Luckily, svs.num_client_entities = maxclients->value * UPDATE_BACKUP * 64;
	 *     with the maxclients value from when the current server was started (see SV_InitGame())
	 *     so we can just calculate the right number of clients from that
	 */
	int numClients = svs.num_client_entities / ( UPDATE_BACKUP * MAX_PACKET_ENTITIES );
	for (i = 0, cl = svs.clients; i < numClients; i++, cl++)
	{
		if (cl->state >= cs_connected && !cl->bot)
		{
			Netchan_Transmit(&cl->netchan, net_message.cursize,
					net_message.data);
		}
	}

	for (i = 0, cl = svs.clients; i < numClients; i++, cl++)
	{
		if (cl->state >= cs_connected && !cl->bot)
		{
			Netchan_Transmit(&cl->netchan, net_message.cursize,
					net_message.data);
		}
	}
}

/* Also called in SpawnServer just in case */
void
SV_ClearBaselines(void)
{
	if (sv.baselines)
	{
		Z_Free(sv.baselines);
		sv.baselines = NULL;
	}

	sv.numbaselines = 0;
}

/*
 * Called when each game quits,
 * before Sys_Quit or Sys_Error
 */
void
SV_Shutdown(char *finalmsg, qboolean reconnect)
{
	if (svs.clients)
	{
		SV_FinalMessage(finalmsg, reconnect);
	}

	Master_Shutdown();
	SV_ShutdownGameProgs();

	/* free current level */
	if (sv.demofile)
	{
		FS_FCloseFile(sv.demofile);
	}

	StringList_Free(&sv.configstrings_overflow);
	SV_ClearBaselines();
	memset(&sv, 0, sizeof(sv));
	Com_SetServerState(sv.state);

	/* free server static data */
	if (svs.clients)
	{
		Z_Free(svs.clients);
	}

	if (svs.client_entities)
	{
		Z_Free(svs.client_entities);
	}

	if (svs.demofile)
	{
		fclose(svs.demofile);
	}

	SV_ResetTeamHistory();
	memset(&svs, 0, sizeof(svs));
}
