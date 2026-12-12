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
 * Connectionless server commands.
 *
 * =======================================================================
 */

#include "header/server.h"

extern cvar_t *hostname;
extern cvar_t *rcon_password;
char *SV_StatusString(void);

/*
 * Responds with all the info that qplug or qspy can see
 */
static void
SVC_Status(void)
{
	Netchan_OutOfBandPrint(NS_SERVER, net_from, "print\n%s", SV_StatusString());
}

static void
SVC_Ack(void)
{
	Com_Printf("Ping acknowledge from %s\n", NET_AdrToString(net_from));
}

/*
 * Responds with short info for broadcast scans
 * The second parameter should be the current protocol version number.
 */
static void
SVC_Info(void)
{
	char string[64];
	int i, count;
	int version;

	if (maxclients->value == 1)
	{
		return; /* ignore in single player */
	}

	version = (int)strtol(Cmd_Argv(1), (char **)NULL, 10);

	if (version != PROTOCOL_VERSION)
	{
		Com_sprintf(string, sizeof(string), "%s: wrong version\n",
				hostname->string, sizeof(string));
	}
	else
	{
		count = 0;

		for (i = 0; i < maxclients->value; i++)
		{
			if (svs.clients[i].state >= cs_connected)
			{
				count++;
			}
		}

		Com_sprintf(string, sizeof(string), "%16s %8s %2i/%2i\n",
				hostname->string, sv.name, count,
				(int)maxclients->value);
	}

	Netchan_OutOfBandPrint(NS_SERVER, net_from, "info\n%s", string);
}

/*
 * SVC_Ping
 */
static void
SVC_Ping(void)
{
	Netchan_OutOfBandPrint(NS_SERVER, net_from, "ack");
}

/*
 * Returns a challenge number that can be used
 * in a subsequent client_connect command.
 * We do this to prevent denial of service attacks that
 * flood the server with invalid connection IPs.  With a
 * challenge, they must give a valid IP address.
 */
static void
SVC_GetChallenge(void)
{
	int i;
	int oldest;
	int oldestTime;

	oldest = 0;
	oldestTime = 0x7fffffff;

	/* see if we already have a challenge for this ip */
	for (i = 0; i < MAX_CHALLENGES; i++)
	{
		if (NET_CompareBaseAdr(net_from, svs.challenges[i].adr))
		{
			break;
		}

		if (svs.challenges[i].time < oldestTime)
		{
			oldestTime = svs.challenges[i].time;
			oldest = i;
		}
	}

	if (i == MAX_CHALLENGES)
	{
		/* overwrite the oldest */
		svs.challenges[oldest].challenge = randk() & 0x7fff;
		svs.challenges[oldest].adr = net_from;
		svs.challenges[oldest].time = curtime;
		i = oldest;
	}

	/* send it back */
	Netchan_OutOfBandPrint(NS_SERVER, net_from, "challenge %i p=34%s",
			svs.challenges[i].challenge,
			svs.gamemode == GAMEMODE_COOP ? " coop-profile" : "");
}

static int
SV_CoopClientSlot(netadr_t address, const char *id)
{
	int first = dedicated->value ? 0 : 1;
	int preferred = address.type == NA_LOOPBACK ? BigShort(address.port) - 1 : -1;
	int i;

	for (i = 0; i < maxclients->value; ++i)
	{
		if (!strcmp(svs.coop_players[i], id))
		{
			return svs.clients[i].state == cs_free ? i : -1;
		}
	}

	if (preferred >= 0 && preferred < maxclients->value &&
		!svs.coop_players[preferred][0] && svs.clients[preferred].state == cs_free)
	{
		return preferred;
	}
	for (i = first; i < maxclients->value; ++i)
	{
		if (!svs.coop_players[i][0] && svs.clients[i].state == cs_free)
		{
			return i;
		}
	}
	return -1;
}

/*
 * A connection request that did not come from the master
 */
static void
SVC_DirectConnect(void)
{
	char userinfo[MAX_INFO_STRING];
	char local_id[COOP_PLAYER_ID_LENGTH + 1];
	const char *coop_id = NULL;
	netadr_t adr;
	int i;
	client_t *cl, *newcl;
	client_t temp;
	edict_t *ent;
	int version;
	int qport;
	int challenge;

	adr = net_from;
	if (Cvar_VariableValue("ss_active") && adr.type != NA_LOOPBACK)
	{
		return;
	}

	Com_DPrintf("SVC_DirectConnect ()\n");

	version = (int)strtol(Cmd_Argv(1), (char **)NULL, 10);

	if (version != PROTOCOL_VERSION)
	{
		Netchan_OutOfBandPrint(NS_SERVER, adr, "print\nServer is protocol version %i.\n",
				PROTOCOL_VERSION);
		Com_DPrintf("    rejected connect from version %i\n", version);
		return;
	}

	qport = (int)strtol(Cmd_Argv(2), (char **)NULL, 10);

	challenge = (int)strtol(Cmd_Argv(3), (char **)NULL, 10);

	Q_strlcpy(userinfo, Cmd_Argv(4), sizeof(userinfo));

	/* force the IP key/value pair so the game can filter based on ip */
	Info_SetValueForKey(userinfo, "ip", NET_AdrToString(net_from));

	/* attractloop servers are ONLY for local clients */
	if (sv.attractloop)
	{
		if (!NET_IsLocalAddress(adr))
		{
			Com_Printf("Remote connect in attract loop.  Ignored.\n");
			Netchan_OutOfBandPrint(NS_SERVER, adr,
					"print\nConnection refused.\n");
			return;
		}
	}

	/* see if the challenge is valid */
	if (!NET_IsLocalAddress(adr))
	{
		for (i = 0; i < MAX_CHALLENGES; i++)
		{
			if (NET_CompareBaseAdr(net_from, svs.challenges[i].adr))
			{
				if (challenge == svs.challenges[i].challenge)
				{
					break; /* good */
				}

				Netchan_OutOfBandPrint(NS_SERVER, adr,
						"print\nBad challenge.\n");
				return;
			}
		}

		if (i == MAX_CHALLENGES)
		{
			Netchan_OutOfBandPrint(NS_SERVER, adr,
					"print\nNo challenge for address.\n");
			return;
		}
	}
	if (svs.gamemode == GAMEMODE_COOP)
	{
		if (adr.type == NA_LOOPBACK)
		{
			Com_sprintf(local_id, sizeof(local_id), "local%d", BigShort(adr.port));
			coop_id = local_id;
		}
		else
		{
			coop_id = Cmd_Argv(5);
			if (strlen(coop_id) != COOP_PLAYER_ID_LENGTH ||
				strspn(coop_id, "0123456789abcdef") != COOP_PLAYER_ID_LENGTH)
			{
				Netchan_OutOfBandPrint(NS_SERVER, adr,
					"print\nCo-op requires a current Plastic Platoon client.\n");
				return;
			}
		}
	}

	newcl = &temp;
	memset(newcl, 0, sizeof(client_t));

	/* if there is already a slot for this ip, reuse it */
	for (i = 0, cl = svs.clients; i < maxclients->value; i++, cl++)
	{
		if (cl->state < cs_connected || cl->bot)
		{
			continue;
		}

		if (NET_CompareBaseAdr(adr, cl->netchan.remote_address) &&
			((cl->netchan.qport == qport) ||
			 (adr.port == cl->netchan.remote_address.port)))
		{
			if (!NET_IsLocalAddress(adr))
			{
				Com_DPrintf("%s:reconnect rejected : too soon\n",
						NET_AdrToString(adr));
				return;
			}
			if (coop_id && strcmp(svs.coop_players[i], coop_id))
			{
				return;
			}

			Com_Printf("%s:reconnect\n", NET_AdrToString(adr));
			newcl = cl;
			goto gotnewcl;
		}
	}

	/* find a client slot */
	newcl = NULL;

	if (coop_id)
	{
		i = SV_CoopClientSlot(adr, coop_id);
		if (i >= 0)
		{
			newcl = &svs.clients[i];
		}
	}
	else
	{
		for (i = 0, cl = svs.clients; i < maxclients->value; i++, cl++)
		{
			if (cl->state == cs_free)
			{
				newcl = cl;
				break;
			}
		}
	}

	if (!newcl)
	{
		Netchan_OutOfBandPrint(NS_SERVER, adr, coop_id ?
			"print\nThis co-op squad is full or your player is still connected.\n" :
			"print\nServer is full.\n");
		Com_DPrintf("Rejected a connection.\n");
		return;
	}

gotnewcl:

	/* build a new connection  accept the new client this
	   is the only place a client_t is ever initialized */
	sv_client = newcl;
	ent = CL_EDICT(newcl);

	/* get the game a chance to reject this connection or modify the userinfo */
	if (!(ge->ClientConnect(ent, userinfo)))
	{
		if (*Info_ValueForKey(userinfo, "rejmsg"))
		{
			Netchan_OutOfBandPrint(NS_SERVER, adr,
					"print\n%s\nConnection refused.\n",
					Info_ValueForKey(userinfo, "rejmsg"));
		}
		else
		{
			Netchan_OutOfBandPrint(NS_SERVER, adr,
					"print\nConnection refused.\n");
		}

		Com_DPrintf("Game rejected a connection.\n");
		return;
	}

	if (coop_id)
	{
		Q_strlcpy(svs.coop_players[newcl - svs.clients], coop_id, sizeof(svs.coop_players[0]));
	}
	*newcl = temp;
	newcl->challenge = challenge; /* save challenge for checksumming */

	/* parse some info from the info strings */
	Q_strlcpy(newcl->userinfo, userinfo, sizeof(newcl->userinfo));
	Netchan_Setup(NS_SERVER, &newcl->netchan, adr, qport);
	SV_RestoreTeamHistory(newcl);
	SV_UserinfoChanged(newcl);

	/* send the connect packet to the client */
	if (sv_downloadserver->string[0])
	{
		Netchan_OutOfBandPrint(NS_SERVER, adr, "client_connect dlserver=%s", sv_downloadserver->string);
	}
	else
	{
		Netchan_OutOfBandPrint(NS_SERVER, adr, "client_connect");
	}

	newcl->state = cs_connected;

	SZ_Init(&newcl->datagram, newcl->datagram_buf, sizeof(newcl->datagram_buf));
	newcl->datagram.allowoverflow = true;
	newcl->lastmessage = svs.realtime;  /* don't timeout */
	newcl->lastconnect = svs.realtime;
}

static int
Rcon_Validate(void)
{
	if (!strlen(rcon_password->string))
	{
		return 0;
	}

	if (strcmp(Cmd_Argv(1), rcon_password->string))
	{
		return 0;
	}

	return 1;
}

/*
 * A client issued an rcon command.
 * Shift down the remaining args
 * Redirect all printfs
 */
static void
SVC_RemoteCommand(void)
{
	int i;
	char remaining[1024];

	i = Rcon_Validate();

	if (i == 0)
	{
		Com_Printf("Bad rcon from %s:\n%s\n", NET_AdrToString(
						net_from), net_message.data + 4);
	}
	else
	{
		Com_Printf("Rcon from %s:\n%s\n", NET_AdrToString(
						net_from), net_message.data + 4);
	}

	Com_BeginRedirect(RD_PACKET, sv_outputbuf,
			SV_OUTPUTBUF_LENGTH, SV_FlushRedirect);

	if (!Rcon_Validate())
	{
		Com_Printf("Bad rcon_password.\n");
	}
	else
	{
		remaining[0] = 0;

		for (i = 2; i < Cmd_Argc(); i++)
		{
			Q_strlcat(remaining, Cmd_Argv(i), sizeof(remaining));
			Q_strlcat(remaining, " ", sizeof(remaining));
		}

		Cmd_ExecuteString(remaining);
	}

	Com_EndRedirect();
}

/*
 * Per-source token bucket for connectionless packets to mitigate
 * reflection/amplification, challenge/connect floods, and log spam.
 */
#define CONLESS_BUCKET_COUNT 32
#define CONLESS_BUCKET_CAP 4000

typedef struct
{
	netadr_t adr;
	int last_ms;
	int tokens;
	qboolean used;
} conless_bucket_t;

static qboolean
SV_AllowConnectionless(netadr_t from, int cost)
{
	static conless_bucket_t buckets[CONLESS_BUCKET_COUNT];
	int now;
	int free_slot = -1;
	int oldest = 0;
	unsigned int oldest_age = 0;
	conless_bucket_t *slot = NULL;

	if (from.type == NA_LOOPBACK)
	{
		return true;
	}

	now = Sys_Milliseconds();

	for (int i = 0; i < CONLESS_BUCKET_COUNT; i++)
	{
		if (buckets[i].used && NET_CompareBaseAdr(buckets[i].adr, from))
		{
			slot = &buckets[i];
			break;
		}
		if (!buckets[i].used)
		{
			if (free_slot < 0)
			{
				free_slot = i;
			}
		}
		else
		{
			unsigned int age = (unsigned int)(now - buckets[i].last_ms);
			if (age >= oldest_age)
			{
				oldest_age = age;
				oldest = i;
			}
		}
	}

	if (!slot)
	{
		slot = &buckets[free_slot >= 0 ? free_slot : oldest];
		slot->used = true;
		slot->adr = from;
		slot->last_ms = now;
		slot->tokens = CONLESS_BUCKET_CAP;
	}
	else
	{
		unsigned int elapsed = (unsigned int)(now - slot->last_ms);
		if (elapsed > (unsigned int)CONLESS_BUCKET_CAP)
		{
			slot->tokens = CONLESS_BUCKET_CAP;
		}
		else
		{
			slot->tokens = Q_min(CONLESS_BUCKET_CAP, slot->tokens + (int)elapsed);
		}
		slot->last_ms = now;
	}

	if (slot->tokens < cost)
	{
		return false;
	}

	slot->tokens -= cost;
	return true;
}

/*
 * A connectionless packet has four leading 0xff
 * characters to distinguish it from a game channel.
 * Clients that are in the game can still send
 * connectionless packets.
 */
void
SV_ConnectionlessPacket(void)
{
	char *s;
	char *c;

	MSG_BeginReading(&net_message);
	MSG_ReadLong(&net_message); /* skip the -1 marker */

	s = MSG_ReadStringLine(&net_message);

	Cmd_TokenizeString(s, false);

	c = Cmd_Argv(0);
	Com_DPrintf("Packet %s : %s\n", NET_AdrToString(net_from), c);

	if (!strcmp(c, "ping"))
	{
		if (SV_AllowConnectionless(net_from, 250))
		{
			SVC_Ping();
		}
	}
	else if (!strcmp(c, "ack"))
	{
		if (SV_AllowConnectionless(net_from, 250))
		{
			SVC_Ack();
		}
	}
	else if (!strcmp(c, "status"))
	{
		if (SV_AllowConnectionless(net_from, 1000))
		{
			SVC_Status();
		}
	}
	else if (!strcmp(c, "info"))
	{
		if (SV_AllowConnectionless(net_from, 1000))
		{
			SVC_Info();
		}
	}
	else if (!strcmp(c, "getchallenge"))
	{
		if (SV_AllowConnectionless(net_from, 250))
		{
			SVC_GetChallenge();
		}
	}
	else if (!strcmp(c, "connect"))
	{
		if (SV_AllowConnectionless(net_from, 250))
		{
			SVC_DirectConnect();
		}
	}
	else if (!strcmp(c, "rcon"))
	{
		SVC_RemoteCommand();
	}
	else
	{
		if (SV_AllowConnectionless(net_from, 1000))
		{
			Com_Printf("bad connectionless packet from %s:\n%s\n",
					NET_AdrToString(net_from), s);
		}
	}
}

