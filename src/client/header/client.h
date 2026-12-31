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
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307,
 * USA.
 *
 * =======================================================================
 *
 * Main header for the client
 *
 * =======================================================================
 */

#ifndef CL_CLIENT_H
#define CL_CLIENT_H

#define MAX_CLIENTWEAPONMODELS 20
#define	CMD_BACKUP 256 /* allow a lot of command backups for very fast systems */

/* the cl_parse_entities must be large enough to hold UPDATE_BACKUP frames of
   entities, so that when a delta compressed message arives from the server
   it can be un-deltad from the original */
#define	MAX_PARSE_ENTITIES	(UPDATE_BACKUP * MAX_PACKET_ENTITIES)

#define MAX_SUSTAINS		128
#define	PARTICLE_GRAVITY 40
#define INSTANT_PARTICLE -10000.0

#include <math.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

#include "../../common/header/common.h"
#include "../../common/header/blind_bags.h"

#include "../curl/header/download.h"
#include "../sound/header/sound.h"
#include "../sound/header/vorbis.h"
#include "../vid/header/ref.h"
#include "../vid/header/vid.h"

#include "screen.h"
#include "remote_motion.h"
#include "view_motion.h"
#include "keyboard.h"
#include "console.h"
#include "weapon_model_ads.h"
#include "../input/header/ladder_aim.h"

#ifdef PP_PLAYTEST
void Playtest_Init(void);
qboolean Playtest_Active(void);
qboolean Playtest_IsOpen(void);
void Playtest_Pointer(int x, int y);
qboolean Playtest_Key(int key, qboolean down, qboolean gamepad);
void Playtest_ClearKeys(void);
void Playtest_Char(int key);
void Playtest_Draw(void);
qboolean Playtest_Capture(int width, int height, int comp, const byte *data);
qboolean VID_WritePlaytestPNG(FILE *file, int width, int height, int comp, const byte *data);
#endif

typedef struct
{
	qboolean		valid; /* cleared if delta parsing was invalid */
	int				serverframe;
	int				servertime; /* server time the message is valid for (in msec) */
	int				deltaframe;
	int				command_ack; /* last local command included in this snapshot */
	byte			areabits[MAX_MAP_AREAS/8]; /* portalarea visibility bits */
	player_state_t	playerstate;
	int				num_entities;
	int				parse_entities; /* non-masked index into cl_parse_entities array */
} frame_t;

typedef struct
{
	entity_state_t	baseline; /* delta from this if not from a previous frame */
	entity_state_t	current;
	entity_state_t	prev; /* will always be valid, but might just be a copy of current */

	int			serverframe; /* if not current, this ent isn't in the frame */

	int			trailcount;	 /* for diminishing grenade trails */
	vec3_t		lerp_origin; /* for trails (variable hz) */

	/* the model frame before the latest change, and the servertime the
	   change is blended from (servers faster than 10 Hz) */
	int			anim_from;
	int			anim_time;
	int			fly_stoptime;
	int			monster_start; /* client time of the zombie-to-Monstrosity change */
} centity_t;

enum { MONSTER_SWAP_MS = 140, MONSTER_RISE_MS = 220, MONSTER_BURST_MS = 540 };

/* Each local connection has its own entity history. Only animate a witnessed
 * change of form, never the first sighting of an already transformed player. */
static inline void
CL_RecordMonsterChange(centity_t *ent, const entity_state_t *state, int frame, int now)
{
	const int monster = RF_PP_INFECTED | RF_PP_MONSTER;
	if (state->modelindex != 255 || (state->renderfx & monster) != monster ||
		ent->serverframe != frame - 1 || !(ent->prev.renderfx & RF_PP_INFECTED))
		ent->monster_start = 0;
	else if (!(ent->prev.renderfx & RF_PP_MONSTER))
		ent->monster_start = now;
}

static inline int
CL_MonsterChangeAge(const centity_t *ent, int now)
{
	return ent->monster_start ? now - ent->monster_start : -1;
}

void SCR_DrawRescueMarker(const refdef_t *view, const centity_t *teammate,
	int serverframe, float lerp, float scale);
void SCR_DrawSurvivorMarker(const refdef_t *view, const short *stats, float scale);
void SCR_DrawHillMarker(const refdef_t *view, const player_state_t *ps, float scale);

typedef struct
{
	char	name[MAX_QPATH];
	char	cinfo[MAX_QPATH];

	struct image_s	*skin;

	struct image_s	*icon;
	char	iconname[MAX_QPATH];

	struct model_s	*model;
	struct model_s	*model_pistol;

	struct model_s	*weaponmodel[MAX_CLIENTWEAPONMODELS];
	char weaponcolor[MAX_QPATH];
	byte paint[BAG_SLOTS + BAG_GUNS];
	unsigned style;
	unsigned int weapon_soldier_mask; /* generated skins require project weapon UVs */
} clientinfo_t;

void CL_ClearColorSkins(void);
/* Player configstrings include slot and weapon IDs before the ordinary color.
 * Only the base skin and icon exist under the downloadable player paths. */
static inline const char *
CL_BaseSkin(const char *model, const char *skin)
{
	if (!strcmp(model, "soldier") && !strncmp(skin, "bb", 2))
	{
		size_t n = strcspn(skin + 2, "_");
		size_t kit = BAG_SLOTS + BAG_GUNS;
		if ((n != 4 && n != kit && n != kit + 2) || skin[n + 2] != '_' || !skin[n + 3]) return skin;
		for (size_t i = 0; i < n && i < kit; ++i)
		{
			int value = Bag_Decode(skin[2 + i]);
			if (value < 0 || (value == BAG_ORIGINAL && i < BAG_SLOTS)) return skin;
		}
		if (n > kit && strspn(skin + 2 + kit, "0123456789ABCDEF") != 2) return skin;
		return skin + 3 + n;
	}
	return skin;
}

void CL_SetClientWeaponColor(clientinfo_t *ci, const char *skin_name);
const clientinfo_t *CL_ColorClientinfo(int playernum);
struct image_s *CL_ProjectileSkin(const char *model_path, int skinnum);
struct image_s *CL_PlayerOwnedModelSkin(const clientinfo_t *ci, const char *model_path);
struct image_s *CL_ZombieGear(const clientinfo_t *ci);
struct image_s *CL_ZombiePaint(const clientinfo_t *ci);
void CL_ZombieHands(entity_t *hands, const player_state_t *ps, const clientinfo_t *owner);
struct image_s *CL_PlayerWeaponSkin(const clientinfo_t *ci, const char *model_path);
struct image_s *CL_PlayerBodySkin(const char *model_name, const clientinfo_t *ci);
struct image_s *CL_HelicopterPilotSkin(int playernum);
struct image_s *CL_PlayerLinkedWeaponSkin(const clientinfo_t *owner,
	const clientinfo_t *source, int weapon);
struct image_s *CL_EnemyModelSkin(const char *model_path, int skinnum, int renderfx);
const char *CL_PlayerADSPic(const clientinfo_t *ci, const char *base_pic);

typedef struct
{
	char pic[MAX_QPATH];
	int width;
	int height;
	unsigned int endtime;
} cl_screen_image_t;

typedef struct
{
	pp_tip_t queue[PP_TIP_COUNT - 1];
	int count;
	qboolean visible;
	unsigned int started_at;
	qboolean zombie_alive, claw_hint;
	unsigned int zombie_spawned_at;
} cl_player_tips_t;

typedef struct
{
	int upgrade, tier;
	int from_balance, to_balance;
	unsigned int start_time;
} cl_qm_purchase_t;

void CL_ParseScreenImage(cl_screen_image_t *image, sizebuf_t *msg);
void SCR_DrawScreenImageOverlay(const cl_screen_image_t *image,
	int x, int y, int width, int height);
void CL_ParsePlayerTip(cl_player_tips_t *tips, sizebuf_t *msg);
void CL_UpdateClawHint(cl_player_tips_t *tips, const player_state_t *ps);
void SCR_DrawPlayerTip(cl_player_tips_t *tips, int slot_index,
	int left, int top, int width, int height, int hud_inset);
void SCR_DrawDeathmatchAwards(char *layout, const frame_t *frame, int left, int top, int width, int height);
void SCR_QuartermasterPurchase(const char *layout, cl_qm_purchase_t *purchase);
void SCR_DrawQuartermaster(char *layout, const frame_t *frame, const cl_qm_purchase_t *purchase,
	int left, int top, int width, int height, qboolean gamepad);
void SCR_DrawViewportLayout(char *layout, const frame_t *frame, int playernum,
	int left, int top, int width, int height);
void SCR_DrawCenterStringInRect(const char *str, int left, int top, int width, int height, float scale);
void SCR_CheckDrawPrimaryCenterStringInRect(int left, int top, int width, int height, float scale);
void SCR_QuartermasterInput(int slot, const player_state_t *ps, usercmd_t *cmd);
qboolean SCR_QuartermasterConfirm(void);

#define MAX_BRIEFING_SUBTITLE_CUES 24
#define MAX_BRIEFING_SUBTITLE_TEXT 128

typedef struct
{
	unsigned int start_ms;
	unsigned int end_ms;
	char text[MAX_BRIEFING_SUBTITLE_TEXT];
} cl_subtitle_cue_t;

void CL_StartBriefingSubtitles(int sound_num);

extern char cl_weaponmodels[MAX_CLIENTWEAPONMODELS][MAX_QPATH];
extern int num_cl_weaponmodels;

/* the client_state_t structure is wiped
   completely at every server map change */
typedef struct
{
	int			timeoutcount;

	int			timedemo_frames;
	int			timedemo_start;

	qboolean	refresh_prepped; /* false if on new level or new ref dll */
	qboolean	sound_prepped; /* ambient sounds can start */
	qboolean	force_refdef; /* vid has changed, so we can't use a paused refdef */

	int			parse_entities; /* index (not anded off) into cl_parse_entities[] */

	usercmd_t	cmd;
	usercmd_t	cmds[CMD_BACKUP]; /* each mesage will send several old cmds */
	int			cmd_time[CMD_BACKUP]; /* time sent, for calculating pings */
	short		predicted_origins[CMD_BACKUP][3];
	int			predicted_sequences[CMD_BACKUP];

	float		predicted_step; /* for stair up smoothing */
	unsigned	predicted_step_time;

	vec3_t		predicted_origin; /* generated by CL_PredictMovement */
	float		predicted_speed; /* horizontal speed for first-person bob */
	vec3_t		predicted_angles;
	vec3_t		prediction_error;
	unsigned	prediction_error_time;
	unsigned short predicted_pm_flags; /* the predicted ladder state */
	byte		predicted_pm_time;

	frame_t		frame; /* received from server */
	int			surpressCount; /* number of messages rate supressed */
	frame_t		frames[UPDATE_BACKUP];

	/* the client maintains its own idea of view angles, which are
	   sent to the server each frame.  It is cleared to 0 upon entering each level.
	   the server sends a delta each frame which is added to the locally
	   tracked view angles to account for standing on rotating objects,
	   and teleport direction changes */
	vec3_t		viewangles;

	int			time; /* this is the time value that the client is rendering at. always <= cls.realtime */
	float		lerpfrac; /* between oldframe and frame */
	int			serverframetime; /* msec between snapshots: 100 unless PROTOCOL_VERSION_RATE */

	view_offsets_t	view_offsets;
	view_sway_t		view_sway;
	/* The last two distinct authored poses and their blend start time. */
	int			gun_anim_index;
	int			gun_anim_frame;
	int			gun_anim_from;
	unsigned	gun_anim_time;

	refdef_t	refdef;

	vec3_t		v_forward, v_right, v_up; /* set when refdef.angles is set */

	/* transient data from server */
	char		layout[1024]; /* general 2D overlay */
	cl_screen_image_t screen_image;
	cl_player_tips_t player_tips;
	cl_qm_purchase_t qm_purchase;
	int			inventory[MAX_ITEMS];

	/* non-gameserver infornamtion */
	fileHandle_t cinematic_file;
	int			cinematictime; /* cls.realtime for first cinematic frame */
	int			cinematicframe;
	unsigned char	cinematicpalette[768];
	qboolean	cinematicpalette_active;

	/* server state information */
	qboolean	attractloop; /* running the attract loop, any key will menu */
	int			servercount; /* server identification for prespawns */
	char		gamedir[MAX_QPATH];
	int			playernum;

	char		configstrings[MAX_CONFIGSTRINGS][MAX_QPATH];

	/* locally derived information from server state */

	struct model_s	*model_draw[MAX_MODELS];
	struct model_s	*helicopter_cockpit, *helicopter_needle;

	struct cmodel_s	*model_clip[MAX_MODELS];

	struct sfx_s	*sound_precache[MAX_SOUNDS];

	struct image_s	*image_precache[MAX_IMAGES];

	clientinfo_t	clientinfo[MAX_CLIENTS];
	clientinfo_t	baseclientinfo;
	struct image_s	*zombie_skin;
	struct model_s *zombie_body, *zombie_monster, *zombie_wings, *zombie_fumes;
	struct model_s *soldier_style[3][2]; /* Helmet, shades, pack. Rifle and pistol poses. */

	/* One briefing overlay per display, including local split-screen. */
	struct
	{
		unsigned int started_at;
		unsigned int portrait_duration_ms;
		int count;
		cl_subtitle_cue_t cues[MAX_BRIEFING_SUBTITLE_CUES];
	} briefing_subtitles;

	remote_motion_t remote_motion;
} client_state_t;

extern	client_state_t	cl;

/* the client_static_t structure is persistant through
   an arbitrary number of server connections */
typedef enum
{
	ca_uninitialized,
	ca_disconnected,  /* not talking to a server */
	ca_connecting, /* sending request packets to the server */
	ca_connected, /* netchan_t established, waiting for svc_serverdata */
	ca_active /* game views should be displayed */
} connstate_t;

typedef enum
{
	dl_none,
	dl_model,
	dl_sound,
	dl_skin,
	dl_single
} dltype_t;

typedef enum {key_game, key_console, key_message, key_menu} keydest_t;

typedef struct
{
	connstate_t	state;
	keydest_t	key_dest;

	int			framecount;
	int			realtime; /* always increasing, no clamping, etc, in MS */
	float		rframetime; /* seconds since last render frame */
	float		nframetime; /* network frame time */
	int			command_usec; /* elapsed since the last send, including fractional ms */

	/* screen rendering information */
	float		disable_screen; /* showing loading plaque between levels */
								/* or changing rendering dlls */

	/* if time gets > 30 seconds ahead, break it */
	int			disable_servercount; /* when we receive a frame and cl.servercount */
									 /* > cls.disable_servercount, clear disable_screen */

	/* connection information */
	char		servername[256]; /* name of server from original connect */
	float		connect_time; /* for connection retransmits */

	int			quakePort; /* a 16 bit value that allows quake servers */
						   /* to work around address translating routers */
	netchan_t	netchan;
	int			serverProtocol; /* in case we are doing some kind of version hack */

	int			challenge; /* from the server to use for connecting */

	qboolean	forcePacket; /* Forces a package to be send at the next frame. */

	FILE		*download; /* file transfer from server */
	char		downloadtempname[MAX_OSPATH];
	char		downloadname[MAX_OSPATH];
	int			downloadnumber;
	dltype_t	downloadtype;
	size_t		downloadposition;
	int			downloadpercent;

	/* demo recording info must be here, so it isn't cleared on level change */
	qboolean	demorecording;
	qboolean	demowaiting; /* don't record until a non-delta message is received */
	FILE		*demofile;

#ifdef USE_CURL
	/* http downloading */
	dlqueue_t  downloadQueue; /* queues with files to download. */
	dlhandle_t HTTPHandles[MAX_HTTP_HANDLES]; /* download handles. */
	char	   downloadServer[512]; /* URL prefix to dowload from .*/
	char	   downloadServerRetry[512]; /* retry count. */
	char	   downloadReferer[32]; /* referer string. */
#endif
} client_static_t;

extern client_static_t	cls;

/* Evil hack against too many power screen and power
   shield impact sounds. For example if the player
   fires his shotgun onto a Brain. */
extern int num_power_sounds;

/* Even more evil hack against spurious cinematic
   aborts caused by an unspeakable evil hack right
   out of the deeps of hell... Aeh... KeyEvent(). */
extern int abort_cinematic;

/* cvars */
extern	cvar_t	*gl1_stereo_separation;
extern	cvar_t	*gl1_stereo_convergence;
extern	cvar_t	*gl1_stereo;
extern	cvar_t	*cl_gun;
extern	cvar_t	*cl_add_blend;
extern	cvar_t	*cl_add_lights;
extern	cvar_t	*cl_add_particles;
extern	cvar_t	*cl_add_entities;
extern	cvar_t	*cl_predict;
extern	cvar_t	*cl_player_smoothing;
extern	cvar_t	*cl_footsteps;
extern	cvar_t	*cl_noskins;
extern	cvar_t	*cl_upspeed;
extern	cvar_t	*cl_forwardspeed;
extern	cvar_t	*cl_sidespeed;
extern	cvar_t	*cl_yawspeed;
extern	cvar_t	*cl_pitchspeed;
extern	cvar_t	*cl_run;
extern	cvar_t	*cl_anglespeedkey;
extern	cvar_t	*cl_shownet;
extern	cvar_t	*cl_showmiss;
extern	cvar_t	*cl_showclamp;
extern	cvar_t	*lookstrafe;
extern	cvar_t	*joy_layout;
extern	cvar_t	*gyro_mode;
extern	cvar_t	*m_pitch;
extern	cvar_t	*m_yaw;
extern	cvar_t	*m_forward;
extern	cvar_t	*m_side;
extern	cvar_t	*freelook;
extern	cvar_t	*cl_lightlevel;
extern	cvar_t	*cl_paused;
extern	cvar_t	*cl_loadpaused;
extern  cvar_t  *cl_audiopaused;
extern  cvar_t  *cl_unpaused_scvis;
extern	cvar_t	*cl_timedemo;
extern	cvar_t	*cl_stats;
extern	cvar_t	*cl_vwep;
extern	cvar_t  *horplus;
extern	cvar_t	*cin_force43;
extern	cvar_t	*vid_fullscreen;
extern  cvar_t  *vid_renderer;
extern	cvar_t	*cl_kickangles;
extern  cvar_t  *cl_r1q2_lightstyle;
extern  cvar_t  *cl_limitsparksounds;
extern	cvar_t	*cl_laseralpha;
extern	cvar_t	*cl_nodownload_list;
extern	cvar_t	*cl_mflash_tune_mode;
extern	cvar_t	*cl_mflash_tune_cam_back;
extern	cvar_t	*cl_mflash_tune_cam_right;
extern	cvar_t	*cl_mflash_tune_cam_up;
extern	cvar_t	*cl_mflash_tune_target_up;
extern	cvar_t	*cl_mflash_tune_lookat;
extern	cvar_t	*cl_mflash_tune_show_viewmodel;

typedef struct
{
	int		key; /* so entities can reuse same entry */
	vec3_t	color;
	vec3_t	origin;
	float	radius;
	float	die; /* stop lighting after this time */
	float	decay; /* drop this each second */
	float	minlight; /* don't add when contributing less */
#ifdef PP_VR
	int		vr_hand, vr_gun;
#endif
	int		effect_only_slot;
	int		effect_exclude_slot;
} cdlight_t;

extern	cdlight_t	cl_dlights[MAX_DLIGHTS];
extern	int			cl_effect_render_slot;
extern	int			cl_effect_only_slot;
extern	int			cl_effect_exclude_slot;
extern	qboolean	cl_effect_force_unique_dlight_keys;

extern	centity_t	*cl_entities;
extern	int			cl_numentities;
extern	entity_state_t	*cl_entity_parse_stream;

/* This limit is due to entnums being sent in signed 16-bit */
#define MAX_CL_ENTNUM SHRT_MAX

centity_t *CL_AllocEntity(int entnum);
void CL_ClearEntities(void);

extern	entity_state_t	cl_parse_entities[MAX_PARSE_ENTITIES];

extern	netadr_t	net_from;
extern	sizebuf_t	net_message;

extern qboolean paused_at_load;

void DrawStringScaled(int x, int y, const char *s, float factor);
void DrawAltStringScaled(int x, int y, const char *s, float factor);	// toggle high bit
qboolean	CL_CheckOrDownloadFile (const char *filename);

void CL_AddNetgraph (void);

typedef struct cl_sustain
{
	int			id;
	int			type;
	int			endtime;
	int			nextthink;
	int			thinkinterval;
	vec3_t		org;
	vec3_t		dir;
	int			color;
	int			count;
	int			magnitude;
	void		(*think)(struct cl_sustain *self);
} cl_sustain_t;

void CL_ParticleSteamEffect2(cl_sustain_t *self);

void CL_TeleporterParticles (entity_state_t *ent);
void CL_ParticleEffect (vec3_t org, vec3_t dir, int color, int count);
void CL_ParticleEffectShades (vec3_t org, vec3_t dir, const byte shades[4], int count);
void CL_ParticleEffect2 (vec3_t org, vec3_t dir, int color, int count);

void CL_ParticleEffect3 (vec3_t org, vec3_t dir, int color, int count);


typedef struct particle_s
{

	struct particle_s	*next;

	float		time;

	vec3_t		org;
	vec3_t		vel;
	vec3_t		accel;
	float		color;
	float		colorvel;
	float		alpha;
	float		alphavel;
	unsigned int view_mask; /* local views allowed to draw this representation */
} cparticle_t;

/* Cumulative diagnostics, sampled once per complete display frame. */
typedef struct
{
	uint64_t particles_created;
	uint64_t particle_updates;
	uint64_t particles_expired;
	uint64_t shared_preparations;
	uint64_t entity_effect_evaluations;
	uint64_t entity_effect_reuses;
	uint64_t temp_events_parsed;
	uint64_t sprite_updates;
	unsigned int active_particles;
	unsigned int prepared_particles;
} cl_effect_stats_t;

extern cl_effect_stats_t cl_effect_stats;
extern unsigned int cl_particle_view_mask;
const cl_effect_stats_t *CL_GetEffectStats(void);
cparticle_t *CL_AllocParticle(void);
qboolean CL_BeginSharedEffects(void);
void CL_PrepareParticles(void);
void CL_CalcRenderLerp(void);
void CL_ResetEntityEffectQueue(void);
void CL_QueueEntityEffects(frame_t *frame, int view_slot);
void CL_EmitQueuedEntityEffects(void);
void CL_PrepareTEnts(void);
void CL_PrepareViewBeamParticles(void);
unsigned int CL_EffectNoise(unsigned int entity, unsigned int sample);

void CL_ClearEffects (void);
void CL_ClearFumeTrails(void);
void CL_ClearTEnts (void);
void CL_ClearTEntModels (void);
void CL_BlasterTrail (vec3_t start, vec3_t end);
void CL_QuadTrail (vec3_t start, vec3_t end);	// unused
void CL_RailTrail (vec3_t start, vec3_t end);
void CL_BubbleTrail (vec3_t start, vec3_t end);
void CL_FlagTrail (vec3_t start, vec3_t end, int color);

void CL_IonripperTrail (vec3_t start, vec3_t end);

void CL_BlasterParticles2 (vec3_t org, vec3_t dir, unsigned int color);
void CL_BlasterTrail2 (vec3_t start, vec3_t end);
void CL_DebugTrail (vec3_t start, vec3_t end);
void CL_SmokeTrail (vec3_t start, vec3_t end, int colorStart, int colorRun, int spacing);	// unused
void CL_Flashlight (int ent, vec3_t pos);
void CL_ForceWall (vec3_t start, vec3_t end, int color);
void CL_GenericParticleEffect (vec3_t org, vec3_t dir, int color, int count, int numcolors, int dirspread, float alphavel);	// unused
void CL_BubbleTrail2 (vec3_t start, vec3_t end, int dist);
void CL_Heatbeam (vec3_t start, vec3_t end);
void CL_ParticleSteamEffect (vec3_t org, vec3_t dir, int color, int count, int magnitude);
void CL_TrackerTrail (vec3_t start, vec3_t end, int particleColor);
void CL_Tracker_Explode(vec3_t origin);	// unused
void CL_TagTrail (vec3_t start, vec3_t end, int color);
void CL_ColorFlash (vec3_t pos, int ent, float intensity, float r, float g, float b);
void CL_Tracker_Shell(vec3_t origin);
void CL_MonsterPlasma_Shell(vec3_t origin);
void CL_ColorExplosionParticles (vec3_t org, int color, int run);
void CL_ParticleSmokeEffect (vec3_t org, vec3_t dir, int color, int count, int magnitude);
void CL_Widowbeamout (cl_sustain_t *self);
void CL_Nukeblast (cl_sustain_t *self);
void CL_WidowSplash (vec3_t org);

void CL_ParseTEnt (void);
void CL_AddMuzzleFlash (void);
void CL_PlayMuzzleFlash(int entnum, int weapon);

/* cl_firepredict.c: shows the local player's shot at the trigger press. */
void CL_FirePredict_Init(void);
void CL_FirePredict_Reset(void);
void CL_FirePredict_Press(void);
qboolean CL_FirePredict_Pending(void);
void CL_FirePredict_Frame(void);
int CL_FirePredict_Confirm(int entnum, int weapon);
/* The view weapon's frames while a predicted shot plays; false otherwise. */
qboolean CL_FirePredict_GunFrame(int gunindex, int *frame, int *oldframe, float *lerp);
void CL_AddMuzzleFlash2 (void);
void CL_ParseMuzzleFlash(qboolean monster_flash, qboolean silent);
void CL_SetEffectScope(int only_slot, int exclude_slot,
	qboolean force_unique_dlight_keys);
qboolean CL_EffectVisibleInRenderSlot(int only_slot, int exclude_slot);
extern int pp_viewmodel_muzzle_seq;
/* Rounds in the local player's last muzzle flash message (2 for MZ_SMG2,
 * 1-3 for the M60), so the viewmodel can kick once per round. */
extern int pp_viewmodel_muzzle_rounds;
float CL_GetADSMuzzleFlashSizeScale(void);

void CL_SetLightstyle (int i);

void CL_RunDLights (void);
void CL_RunLightStyles (void);

void CL_CalcViewValues(entity_t *view_weapon);
float CL_AdaptFov(float fov, float width, float height);
const player_state_t *CL_PreviousPlayerState(const frame_t *frame, const frame_t *frames);
qboolean CL_UseBaseMoveSpeed(void);
int CL_UserCommandMsec(void);
void CL_AddEntities (void);
void CL_AddPacketEntities(frame_t *frame);
extern qboolean cl_skip_view_weapon;
void CL_AddDLights (void);
void CL_AddTEnts (void);
void CL_AddLocalGrapple(refdef_t *scene, const vec3_t start);
void CL_AddViewTEnts(const entity_t *view_weapon);
void CL_AddMonsterBurst(const vec3_t origin, int age);
void CL_AddLightStyles (void);
qboolean CL_IsKnifeEquipped(const player_state_t *ps);
qboolean CL_IsADSActive(void);
int CL_CameraClientNum(const player_state_t *ps);
qboolean CL_UsesModelADS(const player_state_t *ps);
qboolean CL_KeepsADSCrosshair(const player_state_t *ps);
qboolean CL_DualPistols(const player_state_t *ps);
qboolean CL_IsSniperEquipped(const player_state_t *ps);
pp_model_ads_config_t CL_GetModelADSConfig(const player_state_t *ps);
float CL_GetModelADSBlend(int slot_index);
const char *CL_GetADSOverlayPicName(void);
void CL_TouchADSOverlayPics(void);
struct sfx_s *CL_RandomFootstepSfx (void);
struct model_s *CL_PowerScreenModel (void);

void CL_PrepRefresh (void);
void CL_LoadSkyRegion(void);
const char *CL_SkyRegionName(void);
void CL_UpdateSkyForView(const vec3_t origin);
void CL_SetSkyOverride(const char *name, float rotate, vec3_t axis);
void CL_RegisterSounds (void);

void CL_Quit_f (void);

void CL_Init (void);

void CL_FixUpGender(void);
void CL_Disconnect (void);
void CL_Disconnect_f (void);
void CL_Snd_Restart_f (void);
void CL_RequestNextDownload (void);
void CL_ResetPrecacheCheck (void);
void CL_ResetDownloadState (void);

typedef struct
{
	int			down[2]; /* key nums holding it down */
	unsigned	downtime; /* msec timestamp */
	unsigned	msec; /* msec down this frame */
	int			state;
} kbutton_t;

extern 	kbutton_t 	in_strafe;

void CL_InitInput (void);
qboolean CL_IsADSHeld(void);
float CL_ADSLookScale(void);
float CL_ScopedFov(void);
float CL_PlainFov(void);
int CL_ScopeLevel(void);
void CL_ScopeStep(int direction);
qboolean CL_ScopeAvailable(void);
float CL_ScopeMaskProgress(void);
void SCR_DrawScopeMask(int x, int y, int w, int h, float progress);
void SCR_DrawMonsterChange(int slot, int x, int y, int w, int h);
const pp_ladder_aim_t *CL_LadderAim(void);
const pp_ladder_aim_t *CL_ViewLadderAim(int local_index);
void CL_AimViewWeapon(entity_t *gun, const refdef_t *view, const pp_ladder_aim_t *aim, float ads_blend);
void CL_AddDualPistols(entity_t *gun, const refdef_t *view, const pp_ladder_aim_t *aim,
	float ads_blend, float recoil, const player_state_t *ps);
void CL_LadderAimInput(pp_ladder_aim_input_t *in, unsigned short pm_flags, int pm_time,
	const pmove_state_t *frame, float seconds, float fov_x, float fov_y, qboolean ads);
void CL_RefreshCmd(void);
void CL_SendCmd (void);
qboolean CL_ScoresHeld(void);
qboolean CL_ScoresReleased(void);
void CL_RefreshMove(void);

void CL_ClearState (void);
void CL_ResetScopeState(void);
void IN_ResetADSState(void);
void CL_ClearGameBirdInput(void);
void CL_ReleaseGameBirdKeys(void);
const char *CL_UltimateHint(int local_player);

/* Keep the handheld's 110 degrees/s turn rate at the default gamepad yaw of 160. */
static inline float
CL_GameBirdYawSpeed(void)
{
	return Cvar_VariableValue("joy_yawspeed") * (110.0f / 160.0f);
}

static inline qboolean
CL_HasGrapple(const player_state_t *ps)
{
	/* Tentacles replaces the default Climbing Claw on the same Use key. */
	if (PP_InfectedView(ps->stats))
		return !(ps->stats[STAT_DM_ULTIMATE] == ZULT_MONSTROSITY && ps->stats[STAT_DM_CHARGE] < 0);
	return (ps->stats[STAT_DM_PERKS] & (1 << PERK_GRAPPLING_HOOK)) != 0;
}

/* Reserve the modifier for vehicle controls and weapon switching. With a
 * hook equipped, Mod alone would launch it on every modifier shortcut. */
static inline qboolean
CL_GameBirdUseNeedsJump(const player_state_t *ps)
{
	return ps->pmove.pm_type == PM_VEHICLE || (ps->stats[STAT_LAYOUTS] & LAYOUT_HELICOPTER_PILOT) ||
		CL_HasGrapple(ps);
}

void CL_ReadPackets (void);

void IN_CenterView (void);

typedef enum
{
	LBL_SDL = 0,
	LBL_XBOX,
	LBL_PLAYSTATION,
	LBL_SWITCH,
	LBL_MAX_COUNT
} gamepad_labels_t;

char *Key_KeynumToString (int keynum);
/* Pad -1 follows the active input device. Split-screen callers pass the slot's pad. */
qboolean Key_IsGameBirdPad(int pad);
char *Key_KeynumToString_Joy(int key, int pad);

int CL_MaxClients(void);
void CL_WriteDemoMessage (void);
void CL_Stop_f (void);

void CL_ParseServerMessage (void);
void CL_LoadClientinfo (clientinfo_t *ci, char *s);
void CL_ParseClientinfo (int player);
void CL_Download_f (void);

extern	int			gun_frame;

extern	struct model_s	*gun_model;

void V_Init (void);
void V_ClearScene(void);
void V_PopulateRefdef(refdef_t *refdef);
float CalcFov(float fov_x, float width, float height);
void V_RenderView( float stereo_separation );
void V_AddEntity (entity_t *ent);
void V_AddParticle (vec3_t org, unsigned int color, float alpha);
void V_AddLight (vec3_t org, float intensity, float r, float g, float b);
void V_AddLightStyle (int style, float r, float g, float b);

void CL_RegisterTEntSounds (void);
void CL_RegisterTEntModels (void);
void CL_SmokeAndFlash(vec3_t origin);
/* Per-weapon muzzle flash configuration */
typedef struct muzzle_flash_config_s {
	/* Primary cone flash (always present) */
	qboolean enabled;
	float forward;
	float right;
	float up;
	float ads_up; /* first-person ADS-only vertical offset override */
	int scale;
	int duration_ms;
	float velocity_scale;
	char image[64];

	/* Secondary billboard flash (optional, for muzzle brakes) */
	qboolean flash2_enabled;
	float flash2_forward;
	float flash2_right;
	float flash2_up;
	float flash2_ads_up; /* first-person ADS-only vertical offset override */
	int flash2_scale;
	int flash2_duration_ms;
	float flash2_velocity_scale;
	char flash2_image[64];
} muzzle_flash_config_t;

void CL_SpawnMuzzleFlashSprite(vec3_t origin, vec3_t forward, vec3_t right, vec3_t up,
	vec3_t velocity, int weapon, qboolean thirdperson, qboolean ads_active, int entnum);
qboolean CL_GetThirdPersonMuzzle(int entnum, int weapon, vec3_t origin,
	vec3_t forward, vec3_t right, vec3_t up);
void CL_InitMuzzleFlashCvars(void);
struct json_value_s;
void PP_LoadRecoilTuning(struct json_value_s *weapon_overrides);
/* Per-weapon first-person recoil, shared by the main view and split-screen
 * slots; tuning/default.json "recoil" blocks override the defaults. */
typedef struct {
	float strength;     /* recoil kick strength (0-1 scale, multiplied) */
	float recovery;     /* how fast recoil recovers (higher = faster) */
	float interval;     /* shortest time between two kicks, seconds */
	float pitch_kick;   /* pitch angle kick */
	float push_back;    /* how far gun pushes back */
} pp_recoil_config_t;

const pp_recoil_config_t *PP_RecoilForPlayerState(const player_state_t *ps);
muzzle_flash_config_t *CL_GetMuzzleFlashConfig(int weapon, qboolean thirdperson);
void CL_MFlashTune_RegisterCommands(void);

void CL_CheckPredictionError (void);

cdlight_t *CL_AllocDlight (int key);
void CL_BigTeleportParticles (vec3_t org);
void CL_RocketTrail (vec3_t start, vec3_t end, centity_t *old);
void CL_DiminishingTrail (vec3_t start, vec3_t end, centity_t *old, int flags);
void CL_FlyEffect (centity_t *ent, vec3_t origin);
void CL_BfgParticles (entity_t *ent);
void CL_AddParticles (void);
void CL_EntityEvent (entity_state_t *ent);
void CL_TrapParticles (entity_t *ent);
void CL_FlameEffect (vec3_t org);
void CL_FlameTrail (vec3_t start, vec3_t end);

void M_Init (void);
void M_Keydown (int key);
void M_CommandKeyboard(qboolean gamepad);
void M_Draw (void);
void M_Menu_Main_f (void);
void M_Frame (void);
qboolean M_IsJoining (void);
void M_AskForGames (void);
void M_ConnectionLost (void);
qboolean M_JoinAnswer (const char *text);
qboolean CL_KnowsPlayerId (netadr_t adr);
qboolean CL_ReadProgress (netadr_t adr, char *text, int size);
void CL_WriteProgress (netadr_t adr, const char *text);
void M_SaveProgress (void);
const char *M_ArrivalLine (void);
qboolean M_PlayerNameChosen (void);
void M_NameForServer (void);
void CL_WriteConfiguration (void);
void M_ForceMenuOff (void);
void M_AddToServerList (netadr_t adr, char *info);

void CL_ParseInventory (void);
void CL_DrawInventory (void);

void CL_PredictMovement (void);
trace_t CL_PMTrace(vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end);
trace_t CL_TraceSnapshot(const frame_t *frame, const entity_state_t *entities,
	int ignored_entity, int mask, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end);
void CL_ApplyMountView(refdef_t *view, const frame_t *frame, const entity_state_t *entities);
int CL_LocalHelicopter(const frame_t *frame, const entity_state_t *entities);
qboolean CL_HelicopterPart(const entity_state_t *state, int helicopter);
void CL_ApplyHelicopterView(refdef_t *view, const frame_t *frame, const entity_state_t *entities,
		const centity_t *bodies, int count, int playernum, float lerp, const vec3_t input);
void CL_ApplyGroundVehicleView(refdef_t *view, const frame_t *frame, const player_state_t *previous,
	const entity_state_t *entities, float lerp, const vec3_t input);
void CL_TankReticleOffset(const refdef_t *view, const frame_t *frame, const player_state_t *previous,
	const entity_state_t *entities, float lerp, const vec3_t input, float *x, float *y);

#endif
