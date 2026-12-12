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
 * Main header file for the client
 *
 * =======================================================================
 */

#ifndef SV_SERVER_H
#define SV_SERVER_H

#include "../../common/header/common.h"
#include "../../game/header/game.h"

#define MAX_MASTERS 8
#define LATENCY_COUNTS 16
#define RATE_MESSAGES 40 /* one second of snapshots at the highest rate */
#define SV_MAX_FPS 40

/* String commands each run game code: a refilling budget per client */
#include "sv_budget.h"

/* MAX_CHALLENGES is made large to prevent a denial
   of service attack that could cycle all of them
   out before legitimate users connected */
#define MAX_CHALLENGES 1024

/* usercmd time a client may run (sv_enforcetime) */
#include "sv_cmdtime.h"

/* MAX_TOKEN_CHARS was 128. YQ2 bumped it to 1024, since we
 * need to support some very long cvars like gl_nolerp_list.
 * Keep structs used in savegames at 128, otherwise older
 * savegames would be broken. */
#define MAX_SAVE_TOKEN_CHARS 128

/* the rate a client is held to */
#include "sv_rate.h"


#define SV_OUTPUTBUF_LENGTH (MAX_MSGLEN - 16)
#define EDICT_NUM(n) ((edict_t *)((byte *)ge->edicts + ge->edict_size * (n)))
#define CL_EDICT(cl) EDICT_NUM(1 + ((cl) - svs.clients))
#define CLNUM_EDICT(i) EDICT_NUM(i + 1)
#define NUM_FOR_EDICT(e) (((byte *)(e) - (byte *)ge->edicts) / ge->edict_size)

typedef enum
{
	ss_dead,            /* no map loaded */
	ss_loading,         /* spawning level edicts */
	ss_game,            /* actively running */
	ss_cinematic,
	ss_demo,
	ss_pic
} server_state_t;

typedef struct
{
	server_state_t state;           /* precache commands are only valid during load */

	qboolean attractloop;           /* running cinematics and demos for the local system only */
	qboolean loadgame;              /* client begins should reuse existing entity */

	unsigned time;                  /* always sv.framenum * sv.frametime msec */
	int framenum;
	int fps;                        /* server frames per second: 10, 20 or 40 (sv_fps) */
	int frametime;                  /* msec per server frame */

	/* The last entity event of each edict and the frame it happened in, so a
	   client sent every Nth frame still gets events from the frames between. */
	int event_frame[MAX_EDICTS];
	int event_prev_frame[MAX_EDICTS];   /* the one before, to count events a slow client loses */
	byte event_value[MAX_EDICTS];

	char name[MAX_QPATH];           /* map name, or cinematic name */
	struct cmodel_s *models[MAX_MODELS];

	stringlist_t configstrings_overflow;
	char configstrings[MAX_CONFIGSTRINGS][MAX_QPATH];
	entity_state_t *baselines;
	int numbaselines;

	/* the multicast buffer is used to send a message to a set of clients
	   it is only used to marshall data until SV_Multicast is called */
	sizebuf_t multicast;
	byte multicast_buf[MAX_MSGLEN];

	/* demo server information */
	fileHandle_t demofile;
	qboolean timedemo; /* don't time sync */
} server_t;

typedef enum
{
	cs_free,        /* can be reused for a new connection */
	cs_zombie,      /* client has been disconnected, but don't reuse
					   connection for a couple seconds */
	cs_connected,   /* has been assigned to a client_t, but not in game yet */
	cs_spawned      /* client is fully in game */
} client_state_t;

typedef struct
{
	int areabytes;
	byte areabits[MAX_MAP_AREAS / 8];       /* portalarea visibility bits */
	player_state_t ps;
	int num_entities;
	int first_entity;                       /* into the circular sv_packet_entities[] */
	int senttime;                           /* for ping calculations */
} client_frame_t;

typedef struct client_s
{
	client_state_t state;
	qboolean bot;
	pp_team_t team;
	int team_switch_time;

	char userinfo[MAX_INFO_STRING];     /* name, etc */

	int lastframe;                      /* for delta compression, in this client's frame numbers */
	int frame_div;                      /* the client gets every frame_div'th server frame; its */
										/* frame numbers are sv.framenum / frame_div */
	qboolean rate_protocol;             /* it asked for a snapshot rate (PROTOCOL_VERSION_RATE) */
	usercmd_t lastcmd;                  /* for filling in big drops */

	int commandMsec;                    /* usercmd time the client may still run: it earns real */
										/* time as it passes (SV_ClientThink), up to CMD_CREDIT_MAX */
	int msec_clock;                     /* Sys_Milliseconds() when it last earned */
	int msec_overage;                   /* usercmd msec refused since the last report */
	int msec_report;                    /* Sys_Milliseconds() of the last report */

	int frame_latency[LATENCY_COUNTS];
	int ping;

	int userinfo_time;                  /* svs.realtime of the last applied userinfo */
	qboolean userinfo_pending;          /* a change arrived inside the cooldown */
	char userinfo_new[MAX_INFO_STRING]; /* the newest such change; it replaces older ones */
	int stringcmd_tokens;               /* string commands a spawned client may still send */

	int message_size[RATE_MESSAGES];    /* used to rate drop packets */
	int rate;
	int surpressCount;                  /* number of messages rate supressed */

	/* Counters since the client connected, shown by "netstats". */
	int net_snapshots;                  /* snapshots sent */
	int net_bytes;                      /* their total size, before the packet header */
	int net_max_bytes;                  /* the biggest one */
	int net_rate_dropped;               /* snapshots skipped for being over rate */
	int net_truncated;                  /* snapshots that ran out of room for entities */
	int net_overflowed;                 /* snapshots thrown away because they overflowed */
	int net_cmds_dropped;               /* string commands refused for being over budget */
	int net_userinfo_held;              /* userinfo changes held back by the cooldown */
	int net_events;                     /* entity events (footsteps, landings, teleports) sent */
	int net_events_lost;                /* events of a skipped frame replaced by a later one */

	char name[32];                      /* extracted from userinfo, high bits masked */

	/* The datagram is written to by sound calls, prints,
	   temp ents, etc. It can be harmlessly overflowed. */
	sizebuf_t datagram;
	byte datagram_buf[MAX_MSGLEN];

	client_frame_t frames[UPDATE_BACKUP];     /* updates can be delta'd from here */

	byte *download;                     /* file being downloaded */
	int downloadsize;                   /* total bytes (can't use EOF because of paks) */
	int downloadcount;                  /* bytes sent */

	int lastmessage;                    /* sv.framenum when packet was last received */
	int lastconnect;

	int challenge;                      /* challenge of this user, randomly generated */

	netchan_t netchan;
} client_t;

typedef struct
{
	netadr_t adr;
	int challenge;
	int time;
} challenge_t;

typedef struct
{
	qboolean initialized;               /* sv_init has completed */
	int realtime;                       /* always increasing, no clamping, etc */

	char mapcmd[MAX_SAVE_TOKEN_CHARS];  /* ie: *intro.cin+base */

	int spawncount;                     /* incremented each server start */
										/* used to check late spawns */

	client_t *clients;                  /* [maxclients->value]; */
	int num_client_entities;            /* maxclients->value*UPDATE_BACKUP*MAX_PACKET_ENTITIES */
	int next_client_entities;           /* next client_entity to use */
	entity_state_t *client_entities;    /* [num_client_entities] */

	int last_heartbeat;

	challenge_t challenges[MAX_CHALLENGES];    /* to prevent invalid IPs from connecting */

	/* serverrecord values */
	FILE *demofile;
	sizebuf_t demo_multicast;
	byte demo_multicast_buf[MAX_MSGLEN];

	int gamemode;
	char coop_players[COOP_MAX_PLAYERS][COOP_PLAYER_ID_LENGTH + 1];
} server_static_t;

#define GAMEMODE_SP 1
#define GAMEMODE_COOP 2
#define GAMEMODE_DM 3

extern netadr_t net_from;
extern sizebuf_t net_message;

extern netadr_t master_adr[MAX_MASTERS];    /* address of the master server */

extern server_static_t svs;                 /* persistant server info */
extern server_t sv;                         /* local server */

extern cvar_t *sv_paused;
extern cvar_t *sv_fps;
extern cvar_t *sv_split_fps;

void SV_SetClientSnapshotRate(client_t *cl);

/* A client's own frame numbering: one frame per snapshot it is sent. */
static inline int
SV_ClientFrame(const client_t *cl)
{
	return sv.framenum / (cl->frame_div > 0 ? cl->frame_div : 1);
}

static inline int
SV_ClientSnapshotsPerSecond(const client_t *cl)
{
	int n = (sv.fps > 0 ? sv.fps : 10) / (cl->frame_div > 0 ? cl->frame_div : 1);

	return n < 1 ? 1 : (n > RATE_MESSAGES ? RATE_MESSAGES : n);
}

static inline qboolean
SV_ClientSnapshotDue(const client_t *cl)
{
	return !(sv.framenum % (cl->frame_div > 0 ? cl->frame_div : 1));
}
extern cvar_t *maxclients;
extern cvar_t *sv_noreload;                 /* don't reload level state when reentering */
extern cvar_t *sv_airaccelerate;            /* don't reload level state when reentering */
											/* development tool */
extern cvar_t *sv_enforcetime;
extern cvar_t *sv_minrate;
extern cvar_t *sv_maxrate;
extern cvar_t *sv_downloadserver;			/* Download server. */

extern client_t *sv_client;
extern edict_t *sv_player;

void SV_FinalMessage(char *message, qboolean reconnect);
void SV_DropClient(client_t *drop);

int SV_ModelIndex(char *name);
int SV_SoundIndex(char *name);
int SV_ImageIndex(char *name);

void SV_WriteClientdataToMessage(client_t *client, sizebuf_t *msg);

void SV_ExecuteUserCommand(char *s);
void SV_InitOperatorCommands(void);
void SV_RemoveBots(void);
void SV_BeginBots(void);

void SV_SendServerinfo(client_t *client);
void SV_UserinfoChanged(client_t *cl);
void SV_ResetTeamHistory(void);
void SV_RestoreTeamHistory(client_t *cl);

void Master_Heartbeat(void);
void Master_Packet(void);

void SV_InitGame(void);
void SV_Map(qboolean attractloop, char *levelstring, qboolean loadgame, qboolean isautosave);
void SV_RestartCoop_f(void);

void SV_PrepWorldFrame(void);

typedef enum {RD_NONE, RD_CLIENT, RD_PACKET} redirect_t;

extern char sv_outputbuf[SV_OUTPUTBUF_LENGTH];

void SV_FlushRedirect(int sv_redirected, char *outputbuf);

void SV_SendClientMessages(void);
void SV_SendPrepClientMessages(void);

void SV_Multicast(vec3_t origin, multicast_t to);
void SV_StartSound(vec3_t origin, edict_t *entity, int channel,
		int soundindex, float volume, float attenuation,
		float timeofs);
void SV_ClientPrintf(client_t *cl, int level, const char *fmt, ...);
void SV_BroadcastPrintf(int level, const char *fmt, ...);
void SV_BroadcastCommand(const char *fmt, ...);

void SV_Nextserver(void);
void SV_ExecuteClientMessage(client_t *cl);
void SV_ClientHousekeeping(client_t *cl);

void SV_ReadLevelFile(void);

/* set by SV_EmitPacketEntities when a snapshot left entities out; cleared by the sender */
extern qboolean sv_snapshot_truncated;

void SV_WriteFrameToClient(client_t *client, sizebuf_t *msg);
void SV_RecordDemoMessage(void);
void SV_BuildClientFrame(client_t *client);

extern game_export_t *ge;

void SV_InitGameProgs(void);
void SV_ShutdownGameProgs(void);
void SV_InitEdict(edict_t *e);

/* server side savegame stuff */
void SV_WipeSavegame(const char *savename);
qboolean SV_CopySaveGame(const char *src, const char *dst);
qboolean SV_WriteLevelFile(qboolean include_players);
qboolean SV_WriteServerFile(qboolean autosave);
void SV_Loadgame_f(void);
void SV_Savegame_f(void);

/* high level object sorting to reduce interaction tests */
void SV_ClearWorld(void);

/* called after the world model has been loaded, before linking any entities */
void SV_UnlinkEdict(edict_t *ent);

/* call before removing an entity, and before trying to move one,
 * so it doesn't clip against itself */
void SV_LinkEdict(edict_t *ent);

/* Needs to be called any time an entity changes origin, mins, maxs,
   or solid. Automatically unlinks if needed. sets ent->v.absmin and
   ent->v.absmax sets ent->leafnums[] for pvs determination even if
   the entity is not solid */
int SV_AreaEdicts(vec3_t mins, vec3_t maxs, edict_t **list,
		int maxcount, int areatype);

int SV_PointContents(vec3_t p);

trace_t SV_Trace(vec3_t start, vec3_t mins, vec3_t maxs,
		vec3_t end, edict_t *passedict, int contentmask);

/* loadtime optimizations */

#define OPTIMIZE_MSGUTIL 1
#define OPTIMIZE_SENDRATE 2
#define OPTIMIZE_RECONNECT 4

int SV_Optimizations(void);

#endif

