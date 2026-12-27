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
 * Main header file for the game module.
 *
 * =======================================================================
 */

#ifndef GAME_LOCAL_H
#define GAME_LOCAL_H

#include "../../common/header/shared.h"
#include "pp_weapon_tuning.h"
#include "../../common/header/pp_rules.h"

/* define GAME_INCLUDE so that game.h does not define the
   short, server-visible gclient_t and edict_t structures,
   because we define the full size ones in this file */
#define GAME_INCLUDE
#include "game.h"

/* the "gameversion" client command will print this plus compile date */
#define GAMEVERSION "baseq2"

/* protocol bytes that can be directly added to messages */
#define svc_muzzleflash 1
#define svc_muzzleflash2 2
#define svc_temp_entity 3
#define svc_layout 4
#define svc_inventory 5
#define svc_sound 9
#define svc_screen_image 21
#define svc_player_tip 24
#define svc_stufftext 11
#define svc_configstring 13

/* ================================================================== */

/* view pitching times */
#define DAMAGE_TIME 0.5
#define FALL_TIME 0.3

/* these are set with checkboxes on each entity in the map editor */
#define SPAWNFLAG_NOT_EASY 0x00000100
#define SPAWNFLAG_NOT_MEDIUM 0x00000200
#define SPAWNFLAG_NOT_HARD 0x00000400
#define SPAWNFLAG_NOT_DEATHMATCH 0x00000800
#define SPAWNFLAG_NOT_COOP 0x00001000

#define FL_FLY 0x00000001
#define FL_SWIM 0x00000002 /* implied immunity to drowining */
#define FL_IMMUNE_LASER 0x00000004
#define FL_INWATER 0x00000008
#define FL_GODMODE 0x00000010
#define FL_NOTARGET 0x00000020
#define FL_IMMUNE_SLIME 0x00000040
#define FL_IMMUNE_LAVA 0x00000080
#define FL_PARTIALGROUND 0x00000100 /* not all corners are valid */
#define FL_WATERJUMP 0x00000200 /* player jumping out of water */
#define FL_TEAMSLAVE 0x00000400 /* not the first on the team */
#define FL_NO_KNOCKBACK 0x00000800
#define FL_POWER_ARMOR 0x00001000 /* power armor (if any) is active */
#define FL_COOP_TAKEN 0x00002000 /* Another client has already taken it */
#define FL_FIRE_ONLY 0x00004000
#define FL_NOFALL_CONTACT 0x00008000 /* hit a soft surface during this frame */
#define FL_VEHICLE_EJECTED 0x00010000 /* cushion the first landing after ejection */
#define FL_RESPAWN 0x80000000 /* used for item respawning */

#define FRAMETIME 0.1

/* The server may run its frames faster than 10 Hz (sv_fps 20/40 in
   deathmatch). The game keeps its rules, think schedule (FRAMETIME), weapon
   cadence, timers and animations on 100 ms steps; physics, bot movement and
   lag-compensation history run every server frame. At 10 Hz every frame is
   a step and nothing changes. */
extern float g_frametime;     /* this server frame's length in seconds */
extern qboolean g_step_frame; /* this frame runs the 100 ms step */
extern int g_physframe;       /* server frames run since the game started */
int G_FramesPerStep(void);

/* memory tags to allow dynamic memory to be cleaned up */
#define TAG_GAME 765 /* clear when unloading the dll */
#define TAG_LEVEL 766 /* clear when loading a new level */

#define MELEE_DISTANCE 80
#define BODY_QUEUE_SIZE 8

typedef enum
{
	DAMAGE_NO,
	DAMAGE_YES, /* will take damage if hit */
	DAMAGE_AIM /* auto targeting recognizes this */
} damage_t;

typedef enum
{
	WEAPON_READY,
	WEAPON_ACTIVATING,
	WEAPON_DROPPING,
	WEAPON_FIRING
} weaponstate_t;

typedef enum
{
	AMMO_BULLETS,
	AMMO_SHELLS,
	AMMO_ROCKETS,
	AMMO_GRENADES,
	AMMO_CELLS,
	AMMO_SLUGS,
	AMMO_GL_ROUNDS,
	AMMO_LIGHT_BULLETS,
	AMMO_MORTAR,
	AMMO_PROX_MINES,
	AMMO_TYPE_COUNT
} ammo_t;

#define PP_PROX_MINE_PICKUP "models/items/ammo/prox_mines/tris.md2"
#define PP_PROX_MINE_MODEL "models/objects/prox_mine/tris.md2"

/* Plastic Platoon ammo types are defined in pp_weapon_tuning.h */
/* pp_ammo_id_t provides the new ammo system */

/* Maximum debris / gibs per frame */
#define MAX_GIBS 20
#define MAX_DEBRIS 20

/* deadflag */
#define DEAD_NO 0
#define DEAD_DYING 1
#define DEAD_DEAD 2
#define DEAD_RESPAWNABLE 3

/* range */
#define RANGE_MELEE 0
#define RANGE_NEAR 1
#define RANGE_MID 2
#define RANGE_FAR 3

/* gib types */
#define GIB_ORGANIC 0
#define GIB_METALLIC 1

/* monster ai flags */
#define AI_STAND_GROUND 0x00000001
#define AI_TEMP_STAND_GROUND 0x00000002
#define AI_SOUND_TARGET 0x00000004
#define AI_LOST_SIGHT 0x00000008
#define AI_PURSUIT_LAST_SEEN 0x00000010
#define AI_PURSUE_NEXT 0x00000020
#define AI_PURSUE_TEMP 0x00000040
#define AI_HOLD_FRAME 0x00000080
#define AI_GOOD_GUY 0x00000100
#define AI_BRUTAL 0x00000200
#define AI_NOSTEP 0x00000400
#define AI_DUCKED 0x00000800
#define AI_COMBAT_POINT 0x00001000
#define AI_MEDIC 0x00002000
#define AI_RESURRECTING 0x00004000
#define AI_PARACHUTING 0x00008000

/* monster attack state */
#define AS_STRAIGHT 1
#define AS_SLIDING 2
#define AS_MELEE 3
#define AS_MISSILE 4

/* armor types */
#define ARMOR_NONE 0
#define ARMOR_JACKET 1
#define ARMOR_COMBAT 2
#define ARMOR_BODY 3
#define ARMOR_SHARD 4

/* power armor types */
#define POWER_ARMOR_NONE 0
#define POWER_ARMOR_SCREEN 1
#define POWER_ARMOR_SHIELD 2

/* handedness values */
#define RIGHT_HANDED 0
#define LEFT_HANDED 1
#define CENTER_HANDED 2

/* game.serverflags values */
#define SFL_CROSS_TRIGGER_1 0x00000001
#define SFL_CROSS_TRIGGER_2 0x00000002
#define SFL_CROSS_TRIGGER_3 0x00000004
#define SFL_CROSS_TRIGGER_4 0x00000008
#define SFL_CROSS_TRIGGER_5 0x00000010
#define SFL_CROSS_TRIGGER_6 0x00000020
#define SFL_CROSS_TRIGGER_7 0x00000040
#define SFL_CROSS_TRIGGER_8 0x00000080
#define SFL_CROSS_TRIGGER_MASK 0x000000ff

/* noise types for PlayerNoise */
#define PNOISE_SELF 0
#define PNOISE_WEAPON 1
#define PNOISE_IMPACT 2

/* edict->movetype values */
typedef enum
{
	MOVETYPE_NONE, /* never moves */
	MOVETYPE_NOCLIP, /* origin and angles change with no interaction */
	MOVETYPE_PUSH, /* no clip to world, push on box contact */
	MOVETYPE_STOP, /* no clip to world, stops on box contact */

	MOVETYPE_WALK, /* gravity */
	MOVETYPE_STEP, /* gravity, special edge handling */
	MOVETYPE_FLY,
	MOVETYPE_TOSS, /* gravity */
	MOVETYPE_FLYMISSILE, /* extra size to monsters */
	MOVETYPE_BOUNCE
} movetype_t;

typedef struct
{
	int base_count;
	int max_count;
	float normal_protection;
	float energy_protection;
	int armor;
} gitem_armor_t;

#define HEALTH_IGNORE_MAX 1

#define IT_WEAPON 1  /* use makes active weapon */
#define IT_AMMO 2
#define IT_ARMOR 4
#define IT_STAY_COOP 8
#define IT_KEY 16
#define IT_POWERUP 32
#define IT_INSTANT_USE 64 /* item is insta-used on pickup if dmflag is set */

/* gitem_t->weapmodel for weapons indicates model index */
#define WEAP_BLASTER 1
#define WEAP_SHOTGUN 2
#define WEAP_SUPERSHOTGUN 3
#define WEAP_MACHINEGUN 4
#define WEAP_CHAINGUN 5
#define WEAP_GRENADES 6
#define WEAP_GRENADELAUNCHER 7
#define WEAP_ROCKETLAUNCHER 8
#define WEAP_HYPERBLASTER 9
#define WEAP_RAILGUN 10
#define WEAP_BFG 11
#define WEAP_KNIFE 12
#define WEAP_SMG 13
#define WEAP_THUNDERHEAD 14

typedef struct gitem_s
{
	char *classname; /* spawning name */
	qboolean (*pickup)(struct edict_s *ent, struct edict_s *other);
	void (*use)(struct edict_s *ent, struct gitem_s *item);
	void (*drop)(struct edict_s *ent, struct gitem_s *item);
	void (*weaponthink)(struct edict_s *ent);
	char *pickup_sound;
	char *world_model;
	int world_model_flags;
	char *view_model;

	/* client side info */
	char *icon;
	char *pickup_name; /* for printing on pickup */
	int count_width; /* number of digits to display by icon */

	int quantity; /* for ammo how much, for weapons how much is used per shot */
	char *ammo; /* for weapons */
	int flags; /* IT_* flags */

	int weapmodel; /* weapon model index (for weapons) */

	void *info;
	int tag;

	char *precaches; /* string of all models, sounds, and images this item will use */
	struct gitem_s *ammo_item; /* resolved once in InitItems */
} gitem_t;

/* this structure is left intact through an entire game
   it should be initialized at dll load time, and read/written to
   the server.ssv file for savegames */
typedef struct
{
	char helpmessage1[512];
	char helpmessage2[512];
	int helpchanged; /* flash F1 icon if non 0, play sound
					    and increment only if 1, 2, or 3 */

	gclient_t *clients; /* [maxclients] */

	/* can't store spawnpoint in level, because
	   it would get overwritten by the savegame
	   restore */
	char spawnpoint[512]; /* needed for coop respawns */

	/* store latched cvars here that we want to get at often */
	int maxclients;
	int maxentities;

	/* cross level triggers */
	int serverflags;

	/* items */
	int num_items;

	qboolean autosaved;
} game_locals_t;

enum
{
	INTERMISSION_WAITING,
	INTERMISSION_EXIT,
	INTERMISSION_QUARTERMASTER,
	INTERMISSION_DM_AWARDS,
	INTERMISSION_RETURN_TO_BASE
};

#define DM_SHOP_DURATION 45

/* this structure is cleared as each map is entered
   it is read/written to the level.sav file for savegames */
typedef struct
{
	int framenum;
	float time;

	char level_name[MAX_QPATH]; /* the descriptive name (Outer Base, etc) */
	char mapname[MAX_QPATH]; /* the server name (base1, etc) */
	char nextmap[MAX_QPATH]; /* go here when fraglimit is hit */

	/* intermission state */
	float intermissiontime; /* time the intermission was started */
	float dm_ready_until;
	char *changemap;
	int intermission_state;
	vec3_t intermission_origin;
	vec3_t intermission_angle;

	edict_t *sight_client; /* changed once each frame for coop games */

	edict_t *sight_entity;
	int sight_entity_framenum;
	edict_t *sound_entity;
	int sound_entity_framenum;
	edict_t *sound2_entity;
	int sound2_entity_framenum;

	int pic_health;

	int total_secrets;
	int found_secrets;

	int total_goals;
	int found_goals;

	int total_monsters;
	int killed_monsters;

	edict_t *current_entity; /* entity running from G_RunFrame */
	int body_que; /* dead bodies */

	int power_cubes; /* ugly necessity for coop */
} level_locals_t;

/* spawn_temp_t is only used to hold entity field values that
   can be set from the editor, but aren't actualy present
   in edict_t during gameplay */
typedef struct
{
	/* world vars */
	char *sky;
	float skyrotate;
	vec3_t skyaxis;
	char *nextmap;
	char *music;

	int lip;
	int distance;
	int height;
	char *noise;
	char *rail_whistle;
	char *pic;
	float pausetime;
	char *item;
	char *gravity;

	float minyaw;
	float maxyaw;
	float minpitch;
	float maxpitch;
	vec3_t tip_mins;
	vec3_t tip_maxs;
} spawn_temp_t;

typedef struct
{
	/* fixed data */
	vec3_t start_origin;
	vec3_t start_angles;
	vec3_t end_origin;
	vec3_t end_angles;

	union {
		struct {
			int sound_start;
			int sound_middle;
			int sound_end;
		};
		/* A continuously moving railcar has no start/stop sequence. */
		int rail_whistles[3];
	};

	float accel;
	float speed;
	float decel;
	float distance;

	float wait;

	/* state data */
	int state;
	vec3_t dir;
	float current_speed;
	float move_speed;
	float next_speed;
	float remaining_distance;
	float decel_distance;
	void (*endfunc)(edict_t *);
} moveinfo_t;

typedef struct
{
	void (*aifunc)(edict_t *self, float dist);
	float dist;
	void (*thinkfunc)(edict_t *self);
} mframe_t;

typedef struct
{
	int firstframe;
	int lastframe;
	mframe_t *frame;
	void (*endfunc)(edict_t *self);
} mmove_t;

typedef struct
{
	mmove_t *currentmove;
	int aiflags;
	int nextframe;
	float scale;

	void (*stand)(edict_t *self);
	void (*idle)(edict_t *self);
	void (*search)(edict_t *self);
	void (*walk)(edict_t *self);
	void (*run)(edict_t *self);
	void (*dodge)(edict_t *self, edict_t *other, float eta);
	void (*attack)(edict_t *self);
	void (*melee)(edict_t *self);
	void (*sight)(edict_t *self, edict_t *other);
	qboolean (*checkattack)(edict_t *self);

	float pausetime;
	float attack_finished;

	vec3_t saved_goal;
	float search_time;
	float trail_time;
	vec3_t last_sighting;
	int attack_state;
	int lefty;
	float idle_time;
	int linkcount;

	int power_armor_type;
	int power_armor_power;
} monsterinfo_t;

extern game_locals_t game;
extern level_locals_t level;
extern pp_match_t dm_match_mode;
extern game_import_t gi;
extern game_export_t globals;
extern spawn_temp_t st;

extern int sm_meat_index;
extern int snd_fry;
extern int snd_rg_hum;
extern int snd_bfg_hum;

extern int debristhisframe;
extern int gibsthisframe;

/* means of death */
#define MOD_UNKNOWN 0
#define MOD_BLASTER 1
#define MOD_SHOTGUN 2
#define MOD_SSHOTGUN 3
#define MOD_MACHINEGUN 4
#define MOD_CHAINGUN 5
#define MOD_GRENADE 6
#define MOD_G_SPLASH 7
#define MOD_ROCKET 8
#define MOD_R_SPLASH 9
#define MOD_HYPERBLASTER 10
#define MOD_RAILGUN 11
#define MOD_BFG_LASER 12
#define MOD_BFG_BLAST 13
#define MOD_BFG_EFFECT 14
#define MOD_HANDGRENADE 15
#define MOD_HG_SPLASH 16
#define MOD_WATER 17
#define MOD_SLIME 18
#define MOD_LAVA 19
#define MOD_CRUSH 20
#define MOD_TELEFRAG 21
#define MOD_FALLING 22
#define MOD_SUICIDE 23
#define MOD_HELD_GRENADE 24
#define MOD_EXPLOSIVE 25
#define MOD_BARREL 26
#define MOD_BOMB 27
#define MOD_EXIT 28
#define MOD_SPLASH 29
#define MOD_TARGET_LASER 30
#define MOD_TRIGGER_HURT 31
#define MOD_HIT 32
#define MOD_TARGET_BLASTER 33
#define MOD_FLAME 34
#define MOD_FLAME_SPLASH 35
#define MOD_BURNING 36
#define MOD_KNIFE 37
#define MOD_THUNDERHEAD 38
#define MOD_PROX_MINE 39
#define MOD_TANK_DESTROYED 40
#define MOD_JEEP_DESTROYED 41
#define MOD_MORTAR 42
#define MOD_AIR_SUPPORT 43
#define MOD_SHOCKWAVE 44
#define MOD_RUN_OVER 45
#define MOD_SMG 46
#define MOD_CLAWS 47
#define MOD_LUNGE 48
#define MOD_FUMES 49
#define MOD_BLOAT 50
#define MOD_SPORE 51
#define MOD_VOMIT 52
#define MOD_BOULDER 53
#define MOD_PUNCH 54
#define MOD_LEAP 55
#define MOD_FRIENDLY_FIRE 0x8000000

/* Easier handling of AI skill levels */
#define SKILL_EASY 0
#define SKILL_MEDIUM 1
#define SKILL_HARD 2
#define SKILL_HARDPLUS 3

extern int meansOfDeath;

extern edict_t *g_edicts;

#define FOFS(x) (size_t)&(((edict_t *)NULL)->x)
#define STOFS(x) (size_t)&(((spawn_temp_t *)NULL)->x)
#define LLOFS(x) (size_t)&(((level_locals_t *)NULL)->x)
#define CLOFS(x) (size_t)&(((gclient_t *)NULL)->x)

#define random() ((randk() & 0x7fff) / ((float)0x7fff))
#define crandom() (2.0 * (random() - 0.5))

extern cvar_t *maxentities;
extern cvar_t *deathmatch;
extern cvar_t *coop;
extern cvar_t *coop_pickup_weapons;
extern cvar_t *coop_elevator_delay;
extern cvar_t *dmflags;
extern cvar_t *skill;
extern cvar_t *fraglimit;
extern cvar_t *timelimit;
extern cvar_t *password;
extern cvar_t *spectator_password;
extern cvar_t *needpass;
extern cvar_t *g_select_empty;
extern cvar_t *dedicated;
extern cvar_t *g_footsteps;
extern cvar_t *g_jump_volume;   /* jump grunt volume, 0-1 */
extern cvar_t *g_jump_interval; /* seconds between jump grunts */
extern cvar_t *g_monsterfootsteps;
extern cvar_t *g_fix_triggered;
extern cvar_t *g_commanderbody_nogod;

extern cvar_t *filterban;

extern cvar_t *sv_gravity;
extern cvar_t *sv_maxvelocity;

extern cvar_t *gun_x, *gun_y, *gun_z;
extern cvar_t *sv_rollspeed;
extern cvar_t *sv_rollangle;

extern cvar_t *run_pitch;
extern cvar_t *run_roll;
extern cvar_t *bob_up;
extern cvar_t *bob_pitch;
extern cvar_t *bob_roll;

extern cvar_t *sv_cheats;
extern cvar_t *maxclients;
extern cvar_t *maxspectators;

extern cvar_t *flood_msgs;
extern cvar_t *flood_persecond;
extern cvar_t *flood_waitdelay;

extern cvar_t *sv_maplist;
extern cvar_t *sv_maprandom;
extern cvar_t *sv_team_deathmatch;

extern cvar_t *aimfix;
extern cvar_t *g_machinegun_norecoil;
extern cvar_t *g_quick_weap;
extern cvar_t *g_swap_speed;

#define world (&g_edicts[0])

/* item spawnflags */
#define ITEM_TRIGGER_SPAWN 0x00000001
#define ITEM_NO_TOUCH 0x00000002
/* 6 bits reserved for editor flags */
/* 8 bits used as power cube id bits for coop games */
#define DROPPED_ITEM 0x00010000
#define DROPPED_PLAYER_ITEM 0x00020000
#define ITEM_TARGETS_USED 0x00040000

/* fields are needed for spawning from the entity
   string and saving / loading games */
#define FFL_SPAWNTEMP 1
#define FFL_NOSPAWN 2

typedef enum
{
	F_INT,
	F_FLOAT,
	F_LSTRING, /* string on disk, pointer in memory, TAG_LEVEL */
	F_GSTRING, /* string on disk, pointer in memory, TAG_GAME */
	F_VECTOR,
	F_ANGLEHACK,
	F_EDICT, /* index on disk, pointer in memory */
	F_ITEM, /* index on disk, pointer in memory */
	F_CLIENT, /* index on disk, pointer in memory */
	F_FUNCTION,
	F_MMOVE,
	F_IGNORE
} fieldtype_t;

typedef struct
{
	char *name;
	int ofs;
	fieldtype_t type;
	int flags;
	short save_ver;
} field_t;

extern field_t fields[];
extern gitem_t itemlist[];

/* player/client.c */
void ClientBegin(edict_t *ent);
void ClientDisconnect(edict_t *ent);
void ClientUserinfoChanged(edict_t *ent, char *userinfo);
qboolean ClientConnect(edict_t *ent, char *userinfo);
void ClientThink(edict_t *ent, usercmd_t *cmd);
void Bot_RunFrame(void);
float Bot_MovementSpeed(const edict_t *ent);
qboolean Bot_CanFire(edict_t *ent);
void Bot_ResetLevel(void);
void Bot_ClientRemoved(edict_t *ent);
void Bot_PickupTouch(edict_t *item, edict_t *bot, qboolean taken);
void Bot_CombatDamage(edict_t *bot, edict_t *victim, int mod, int damage);
void Bot_OnDamage(edict_t *self, edict_t *attacker);
void BotCombat_Noise(edict_t *who, int type);
void Brain_Damage(edict_t *targ, edict_t *attacker, int take);
void Brain_Death(edict_t *victim, edict_t *attacker, int mod);
void Admin_LevelReset(void);
void Admin_Frame(void);
void Admin_ClientConnect(edict_t *ent, const char *userinfo);
void Admin_ClientDisconnect(edict_t *ent);
qboolean Admin_IsLocal(const edict_t *ent);
qboolean Admin_ClientCommand(edict_t *ent, const char *cmd);
void Roster_ServerCommand(const char *cmd);
void Roster_Frame(void);
void BotGraph_Disturbed(edict_t *ent);
void BotGraph_LevelStart(const char *map);
void BotGraph_Shutdown(void);
void BotGraph_Report(void);
void BotCombat_ResetSounds(void);
void Bot_ServerCommand(const char *command);

#define KNIFE_REACH 80.0f
void SP_info_bot_vantage(edict_t *ent);
void ClientUpdateWeaponFov(gclient_t *client);
void SP_pp_vehicle_tank(edict_t *tank);
void SP_vehicle_plastic_helicopter(edict_t *helicopter);
edict_t *PP_Tank_BoardingTarget(edict_t *player);
qboolean PP_Tank_ClientThink(edict_t *player, usercmd_t *cmd);
void PP_Tank_DriverView(edict_t *player);
void PP_Tank_Think(edict_t *tank);
void PP_Tank_Physics(edict_t *tank);
void PP_Tank_ReleaseDriver(edict_t *player);
short PP_Tank_MachineGunHeat(const edict_t *tank);
void SP_pp_vehicle_jeep(edict_t *jeep);
edict_t *PP_Jeep_BoardingTarget(edict_t *player);
qboolean PP_Jeep_ClientThink(edict_t *player, usercmd_t *cmd);
void PP_Jeep_DriverView(edict_t *player);
void PP_Jeep_ReleaseDriver(edict_t *player);
void PP_Jeep_Think(edict_t *jeep);
void PP_Jeep_Die(edict_t *jeep, edict_t *inflictor, edict_t *attacker, int damage, vec3_t point);
int PP_GroundVehicleBoardingHint(edict_t *player);
qboolean PP_Ladder_CanGrab(edict_t *ent);
qboolean PP_Ladder_CanGrabHint(edict_t *ent);
qboolean PP_Ladder_Use(edict_t *ent, const usercmd_t *ucmd);
qboolean PP_Ladder_NavFacing(edict_t *ent, const pmove_state_t *state, float view_yaw, float *facing);
qboolean PP_Ladder_NavUse(edict_t *ent, pmove_t *pm);
edict_t *PP_HelicopterForPilot(const edict_t *pilot);
void PP_HelicopterThink(edict_t *self);
edict_t *PP_HelicopterBoardingTarget(edict_t *pilot);
qboolean PP_HelicopterTryBoard(edict_t *pilot);
qboolean PP_HelicopterExit(edict_t *pilot, qboolean forced);
qboolean PP_HelicopterLanded(edict_t *helicopter);
void PP_HelicopterPilotCommand(edict_t *helicopter, const usercmd_t *cmd,
		const vec3_t viewangles);
void PP_HelicopterEnterPlayer(edict_t *pilot, edict_t *helicopter);
void PP_HelicopterRestorePlayer(edict_t *pilot, const vec3_t exitpoint);
void PP_VehicleEject(edict_t *player);
void PP_HelicopterCamera(edict_t *helicopter, vec3_t camera);
void PP_AimAssist_ResetClient(edict_t *ent);
void PP_AimAssist_Update(edict_t *ent, const usercmd_t *cmd);
qboolean PP_AimAssist_BeginShot(edict_t *ent, vec3_t saved_angles);
void PP_AimAssist_EndShot(edict_t *ent, const vec3_t saved_angles);

/* monster/soldier/soldier.c: preserve old saved actors after the height update. */
void Soldier_RefreshDimensions(edict_t *ent);

/* g_cmds.c */
void Cmd_Help_f(edict_t *ent);
void ClientCommand(edict_t *ent);
gitem_t *PP_SelectedThrowable(const gclient_t *client);
void PP_SelectPickedUpThrowable(gclient_t *client, const gitem_t *item);
void PP_ThrowQuickGrenade(edict_t *ent, const gitem_t *item);
void PP_ShowTip(edict_t *player, pp_tip_t tip, qboolean once);

/* g_items.c */
void PrecacheItem(gitem_t *it);
void PrecacheAddedWeapons(void);
void PrecacheSprues(void);
void InitItems(void);
void SetItemNames(void);
gitem_t *FindItem(const char *pickup_name);
gitem_t *FindItemByClassname(const char *classname);

#define ITEM_INDEX(x) ((x) - itemlist)

edict_t *Drop_Item(edict_t *ent, gitem_t *item);
void DropMonsterSprues(edict_t *monster);
void SetRespawn(edict_t *ent, float delay);
void ChangeWeapon(edict_t *ent);
void SpawnItem(edict_t *ent, gitem_t *item);
void Think_Weapon(edict_t *ent);
int ArmorIndex(edict_t *ent);
int PowerArmorType(edict_t *ent);
gitem_t *GetItemByIndex(int index);
qboolean AmmoPackHasRoom(const edict_t *player, qboolean backpack);
qboolean Add_Ammo(edict_t *ent, gitem_t *item, int count);
qboolean Pickup_AddAmmo(edict_t *pickup, edict_t *player, gitem_t *ammo, int amount);
void Touch_Item(edict_t *ent, edict_t *other, cplane_t *plane, csurface_t *surf);

/* g_utils.c */
qboolean KillBox(edict_t *ent);
void P_ProjectSource(edict_t *ent, vec3_t distance, vec3_t forward, vec3_t right, vec3_t result);
void G_ProjectSource(const vec3_t point, const vec3_t distance, const vec3_t forward,
		const vec3_t right, vec3_t result);
edict_t *G_Find(edict_t *from, int fieldofs, const char *match);
edict_t *findradius(edict_t *from, vec3_t org, float rad);
edict_t *G_PickTarget(char *targetname);
void G_UseTargets(edict_t *ent, edict_t *activator);
void G_SetMovedir(vec3_t angles, vec3_t movedir);

void G_InitEdict(edict_t *e);
edict_t *G_SpawnOptional(void);
edict_t *G_Spawn(void);
void G_FreeEdict(edict_t *e);

void G_TouchTriggers(edict_t *ent);
void G_TouchSolids(edict_t *ent);

char *G_CopyString(char *in);

float *tv(float x, float y, float z);
char *vtos(vec3_t v);

float vectoyaw(vec3_t vec);
void vectoangles(vec3_t vec, vec3_t angles);

/* g_combat.c */
qboolean OnSameTeam(edict_t *ent1, edict_t *ent2);
void G_PrecacheVoices(void);
void G_PainVoice(edict_t *actor);
void G_MonstrosityRoar(edict_t *actor);
qboolean CanDamage(edict_t *targ, edict_t *inflictor);
void T_Damage(edict_t *targ, edict_t *inflictor, edict_t *attacker,
		vec3_t dir, vec3_t point, vec3_t normal, int damage,
		int knockback, int dflags, int mod);
void T_RadiusDamage(edict_t *inflictor, edict_t *attacker,
		float damage, edict_t *ignore, float radius,
		int mod);

/* damage flags */
#define DAMAGE_RADIUS 0x00000001 /* damage was indirect */
#define DAMAGE_NO_ARMOR 0x00000002 /* armour does not protect from this damage */
#define DAMAGE_ENERGY 0x00000004 /* damage is from an energy based weapon */
#define DAMAGE_NO_KNOCKBACK 0x00000008 /* do not affect velocity, just view angles */
#define DAMAGE_BULLET 0x00000010 /* damage is from a bullet (used for ricochets) */
#define DAMAGE_NO_PROTECTION 0x00000020 /* armor, shields, invulnerability, and godmode have no effect */

#define DEFAULT_BULLET_HSPREAD 300
#define DEFAULT_BULLET_VSPREAD 500
#define DEFAULT_SHOTGUN_HSPREAD 1000
#define DEFAULT_SHOTGUN_VSPREAD 500
#define DEFAULT_DEATHMATCH_SHOTGUN_COUNT 12
#define DEFAULT_SHOTGUN_COUNT 12
#define DEFAULT_SSHOTGUN_COUNT 20
#define GRENADE_LAUNCHER_SPEED 798

/* g_monster.c */
void monster_fire_bullet(edict_t *self, vec3_t start, vec3_t dir, int damage,
		int kick, int hspread, int vspread, int flashtype);
void monster_fire_shotgun(edict_t *self, vec3_t start, vec3_t aimdir,
		int damage, int kick, int hspread, int vspread, int count,
		int flashtype);
void monster_fire_blaster(edict_t *self, vec3_t start, vec3_t dir,
		int damage, int speed, int flashtype, int effect);
void monster_fire_grenade(edict_t *self, vec3_t start, vec3_t aimdir,
		int damage, int speed, int flashtype);
void monster_fire_rocket(edict_t *self, vec3_t start, vec3_t dir,
		int damage, int speed, int flashtype);
void monster_fire_railgun(edict_t *self, vec3_t start, vec3_t aimdir,
		int damage, int kick, int flashtype);
void monster_fire_bfg(edict_t *self, vec3_t start, vec3_t aimdir,
		int damage, int speed, int kick, float damage_radius,
		int flashtype);
void M_droptofloor(edict_t *ent);
void monster_think(edict_t *self);
void walkmonster_start(edict_t *self);
void swimmonster_start(edict_t *self);
void flymonster_start(edict_t *self);
void AttackFinished(edict_t *self, float time);
void monster_death_use(edict_t *self);
void M_CatagorizePosition(edict_t *ent);
qboolean M_CheckAttack(edict_t *self);
void M_FlyCheck(edict_t *self);
void M_CheckGround(edict_t *ent);
void M_FliesOff(edict_t *self);
void M_FliesOn(edict_t *self);
void M_SetEffects(edict_t *ent);

/* g_misc.c */
void ThrowHead(edict_t *self, char *gibname, int damage, int type);
void ThrowClientHead(edict_t *self, int damage);
void ThrowGib(edict_t *self, char *gibname, int damage, int type);
void BecomeExplosion1(edict_t *self);

/* g_ai.c */
void AI_SetSightClient(void);

void ai_stand(edict_t *self, float dist);
void ai_move(edict_t *self, float dist);
void ai_walk(edict_t *self, float dist);
void ai_turn(edict_t *self, float dist);
void ai_run(edict_t *self, float dist);
void ai_charge(edict_t *self, float dist);
int range(edict_t *self, edict_t *other);

void FoundTarget(edict_t *self);
qboolean FindTarget(edict_t *self);
qboolean infront(edict_t *self, edict_t *other);
qboolean visible(edict_t *self, edict_t *other);
qboolean FacingIdeal(edict_t *self);
qboolean ai_checkattack(edict_t *self);

/* g_weapon.c */
void ThrowDebris(edict_t *self, char *modelname, float speed, vec3_t origin);
qboolean fire_hit(edict_t *self, vec3_t aim, int damage, int kick);
void fire_bullet(edict_t *self, vec3_t start, vec3_t aimdir, int damage,
		int kick, int hspread, int vspread, int mod);
void fire_mounted_bullet(edict_t *mount, edict_t *attacker, vec3_t start, vec3_t aimdir,
		int damage, int kick, int hspread, int vspread, int mod);
void fire_bullet_precise(edict_t *self, vec3_t start, vec3_t forward, vec3_t right,
		vec3_t up, int damage, int kick, int hspread, int vspread, int mod);
void fire_shotgun(edict_t *self, vec3_t start, vec3_t aimdir, int damage,
		int kick, int hspread, int vspread, int count, int mod);
void fire_blaster(edict_t *self, vec3_t start, vec3_t aimdir, int damage,
		int speed, int effect, qboolean hyper);
void fire_grenade(edict_t *self, vec3_t start, vec3_t aimdir, int damage,
		int speed, float timer, float damage_radius);
void fire_grenade2(edict_t *self, vec3_t start, vec3_t aimdir, int damage,
		int speed, float timer, float damage_radius, qboolean held);
qboolean fire_proximity_mine(edict_t *self, vec3_t start, vec3_t aimdir,
		const pp_throwable_params_t *params, int damage);
void PP_RemoveOwnedMines(edict_t *owner);
void PP_ClearOwnedMortars(edict_t *owner);
void G_ClearHeatSpots(void);
void PP_ClearBurnCredit(edict_t *owner);
void fire_mortar(edict_t *self, vec3_t start, vec3_t eye, vec3_t aimdir,
		int damage, float damage_radius);
qboolean Mortar_FindTarget(edict_t *self, vec3_t eye, vec3_t aimdir, vec3_t target);
qboolean Mortar_ClearDrop(edict_t *self, vec3_t ground);
enum { AIR_MAX_BOMBS = 8 };
int DM_AirTargets(edict_t *player, const vec3_t angles, vec3_t center, vec3_t points[AIR_MAX_BOMBS]);
qboolean Mortar_PredictBlast(edict_t *self, vec3_t start, vec3_t eye, vec3_t aimdir, vec3_t blast);
#define MORTAR_DAMAGE_RADIUS 480.0f
#define MORTAR_IMPACT_TIME 1.6f /* from the shot to the strike */
void Mortar_StartStrike(edict_t *strike, edict_t *self, int damage, float radius,
		float delay, qboolean air_support);
void fire_rocket(edict_t *self, vec3_t start, vec3_t dir, int damage,
		int speed, float damage_radius, int radius_damage);
void fire_mounted_rocket(edict_t *mount, edict_t *attacker, vec3_t start, vec3_t dir,
		int damage, int speed, float damage_radius, int radius_damage);
void PP_ClearMountedRocketCredit(edict_t *pilot);
void fire_rail(edict_t *self, vec3_t start, vec3_t aimdir, int damage, int kick);
void fire_bfg(edict_t *self, vec3_t start, vec3_t dir, int damage,
		int speed, float damage_radius);
void fire_flame(edict_t *self, vec3_t start, vec3_t dir, int damage, int speed);

/* Burn DOT helpers */
void Player_ApplyBurn(edict_t *target, edict_t *attacker, float duration);
void Player_TickBurn(edict_t *ent);

/* g_ptrail.c */
void PlayerTrail_Init(void);
void PlayerTrail_Add(vec3_t spot);
void PlayerTrail_New(vec3_t spot);
edict_t *PlayerTrail_PickFirst(edict_t *self);
edict_t *PlayerTrail_PickNext(edict_t *self);
edict_t *PlayerTrail_LastSpot(void);

/* g_client.c */
void respawn(edict_t *ent);
void BeginIntermission(edict_t *targ);
void PutClientInServer(edict_t *ent);
void InitClientPersistant(gclient_t *client);
void InitClientResp(gclient_t *client);
void InitBodyQue(void);
void ClientBeginServerFrame(edict_t *ent);

/* g_player.c */
void player_pain(edict_t *self, edict_t *other, float kick, int damage);
void player_die(edict_t *self, edict_t *inflictor, edict_t *attacker,
		int damage, vec3_t point);

/* g_svcmds.c */
void ServerCommand(void);
qboolean SV_FilterPacket(char *from);

/* p_view.c */
void ClientEndServerFrame(edict_t *ent);
void ClientSubFrame(edict_t *ent);

/* p_hud.c */
void MoveClientToIntermission(edict_t *client);
void G_SetStats(edict_t *ent);
void G_SetSpectatorStats(edict_t *ent);
void G_CheckChaseStats(edict_t *ent);
void ValidateSelectedItem(edict_t *ent);
void DeathmatchScoreboardMessage(edict_t *client, edict_t *killer);
qboolean DM_AppendLayout(char *layout, size_t size, const char *text);
void DM_CopyAwardName(char *dest, size_t size, const char *name);
void DM_SetDeathWords(const edict_t *self, const edict_t *killer, const char *deed, const char *how);
void DM_AppendTable(char *layout, size_t size, const edict_t *viewer, int rows);
void HelpComputerMessage(edict_t *client);
void InventoryMessage(edict_t *client);

void DM_StartingItems(edict_t *player);
qboolean DM_ItemAllowed(const gitem_t *item);
qboolean DM_CanPickup(const edict_t *player, const gitem_t *item);
qboolean DM_DeathDropAllowed(const gitem_t *item);

/* g_progression.c */
void Progress_Init(void);
void Progress_Connect(edict_t *ent, const char *id);
void Progress_Begin(edict_t *ent);
void Progress_Disconnect(edict_t *ent);
void Progress_Frame(void);
void Progress_Stats(edict_t *ent);
void Progress_NewRound(void);
void Progress_Shutdown(void);
void Progress_Frag(const edict_t *player);
void Progress_MatchEnd(void);
qboolean Progress_BestLines(const edict_t *viewer, char first[32], char second[32]);
#define QM_THINGS 192 /* everything the shop can sell, in groups of 32 from 32 on */
int QM_OwnedLevel(const gclient_t *client, int thing);
void QM_ProgressWords(const gclient_t *client, const int recent[2], char *owned, size_t owned_size,
	char *next, size_t next_size, int *cost);
qboolean Progress_BagsEnabled(void);
qboolean Progress_BagPlayer(const edict_t *player);
unsigned Progress_BagStyle(const edict_t *player);
int Progress_ZombiePaint(const edict_t *player);
int Progress_ProjectilePaint(const edict_t *owner, int gun);
const char *Progress_BagSkin(const edict_t *player, const char *skin);
void Progress_BagSpawn(edict_t *player);
const char *Progress_BagSelect(edict_t *player);
void QM_CollectionStatus(const gclient_t *client, char *status);
void Progress_BagLayout(edict_t *player, int seconds);

/* Green Army base */
#define BASE_MAP "pp_sandstorm_briefing"
#define BASE_RETURN "*" BASE_MAP "$debrief"
void Base_Init(void);
void SP_misc_base_station(edict_t *station);
qboolean Base_Input(edict_t *player, usercmd_t *cmd);
void Base_Frame(edict_t *player);
void Base_Navigate(edict_t *player, const char *action);
void Base_Close(edict_t *player);
void Base_CloseAll(void);
void Range_Shot(edict_t *player);
void Range_Hit(edict_t *target, edict_t *player, vec3_t point, int mod);

/* Campaign progression is independent of deathmatch profiles. */
typedef struct
{
	byte rank[CP_COUNT], equipped[CP_SLOTS], slots, ultimate, charge;
} campaign_progress_t;

void Campaign_InitClient(gclient_t *client);
void Campaign_Complete(gclient_t *client);
void Campaign_ResetEffects(gclient_t *client);
int Campaign_Rank(const edict_t *player, int perk);
void Campaign_Kill(edict_t *attacker);
void Campaign_Objective(void);
void Campaign_Frame(edict_t *player);
void Campaign_UseUltimate(edict_t *player);
qboolean Campaign_Active(const edict_t *player, int ultimate);
void Campaign_Stats(edict_t *player);
qboolean Campaign_HookAvailable(edict_t *player);
void Campaign_LinkHooks(void);
qboolean Coop_ReviveInReach(edict_t *player);
void SP_misc_platoon_radio(edict_t *ent);
void Campaign_RadioUse(edict_t *self, edict_t *other, edict_t *activator);
void Campaign_RadioInput(edict_t *player);
qboolean Campaign_RadioSight(edict_t *player, vec3_t start, vec3_t end, short *calls);
void Campaign_RadioTouch(edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf);

/* quartermaster.c */
void QM_OpenLocker(edict_t *player);
void QM_LockerFrame(edict_t *player);
qboolean QM_ShopEnabled(void);
int QM_SprueReward(gclient_t *client, int amount);
qboolean QM_Campaign(void);
void Coop_RescueInit(void);
qboolean Coop_RescueActive(void);
qboolean Coop_IsStanding(const edict_t *ent);
qboolean Coop_IsIncapacitated(const edict_t *ent);
qboolean Coop_DownPlayer(edict_t *ent);
void Coop_RescueInput(edict_t *ent, const usercmd_t *cmd);
void Coop_InterruptRevive(edict_t *ent);
void Coop_RescueFrame(void);
void Coop_RescueStats(edict_t *ent);
void Coop_PrepareTransition(edict_t *ent);
void Coop_RedeployAt(edict_t *ent, edict_t *spot);
void SP_target_platoon_checkpoint(edict_t *ent);
qboolean QM_IsOpen(void);
void QM_Precache(void);
void G_PlayerSound(edict_t *player, char *sound);
#define DM_ULT_READY_SOUND "misc/ultimate_ready.wav"
#define DM_SHOCKWAVE_SOUND "misc/shockwave.wav"
void QM_ClearMapWeapons(void);
void QM_RecordMapWeapon(const gitem_t *item);
void QM_Enter(edict_t *ent);
qboolean QM_CanCollect(const edict_t *ent);
qboolean QM_CanShopDead(const edict_t *ent);
qboolean QM_ShopOffersRespawn(const edict_t *ent);
qboolean QM_CanShopLive(const edict_t *ent);
void QM_RespawnShopFrame(edict_t *ent);
const char *QM_UltimateName(int id, qboolean infected);
void QM_Shortcut(edict_t *ent, const char *action);
void QM_Input(edict_t *ent, const usercmd_t *cmd);
qboolean QM_Frame(void);
qboolean QM_CollectSprue(edict_t *player, qboolean discovery);
void QM_AwardSprues(int amount, qboolean discovery);
void QM_ApplyDeathmatchUpgrades(edict_t *ent);
void QM_ApplyLoadout(gclient_t *client);
qboolean QM_BotZombieShop(edict_t *bot, qboolean spawning);
void QM_TestUltimate(edict_t *ent, int id);
int QM_DeathmatchArmorBonus(const gclient_t *client);
void QM_CreditSprues(edict_t *player, int amount, qboolean discovery);
qboolean DM_SpawnProtected(const edict_t *ent);
qboolean DM_HasPerk(const edict_t *player, int perk);
float DM_SpreadScale(const edict_t *player);
qboolean DM_UltimateActive(const edict_t *player, int ultimate);
#define DM_CHARGE_FULL 1200
void DM_LoadoutSpawn(edict_t *player);
void DM_LoadoutFrame(edict_t *player);
void DM_LoadoutStats(edict_t *player);
qboolean DM_UltimateReady(const edict_t *player);
qboolean DM_MedicTarget(edict_t *player, edict_t *ally);
qboolean DM_ShockwaveTarget(edict_t *player, edict_t *foe);
void DM_UseUltimate(edict_t *player);
void DM_DropSprues(edict_t *victim);
void DM_DropFirecracker(edict_t *player);
void DM_DeployPrecache(void);
qboolean DM_DeployUltimate(edict_t *player, int ultimate);
edict_t *DM_NearbyMount(edict_t *player);
qboolean DM_MountedThink(edict_t *player, usercmd_t *cmd);
void DM_LeaveMount(edict_t *player);
void DM_DeployDisconnect(edict_t *player);
void DM_MountView(edict_t *player);
float DM_MountBloom(const edict_t *mount);
void DM_UseGrapple(edict_t *player, gitem_t *item);
int DM_PreviewGrapple(edict_t *player, const vec3_t angles, short *stats);
int DM_PreviewClawRelease(edict_t *player, const pmove_t *pm, const short *stats);
void DM_MobilityInput(edict_t *player, pmove_t *pm);
void DM_MobilityTraits(const edict_t *player, pmove_t *pm);
void DM_MobilityResult(edict_t *player, pmove_t *pm);

/* lagcomp.c */
void LagComp_Reset(void);
void LagComp_Store(void);
float LagComp_Delay(const edict_t *shooter);
qboolean LagComp_Begin(const edict_t *shooter, float back);
void LagComp_End(void);
trace_t LagComp_Trace(const edict_t *shooter, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end,
	edict_t *passent, int contentmask);

/* player/mission_log.c */
void MissionLog_LevelStart(void);
void MissionLog_LevelEnd(void);
void MissionLog_Death(const edict_t *player, const edict_t *attacker, int mod);
void MissionLog_Event(const char *event, const edict_t *player, const char *detail);
void MatchLog_Damage(const edict_t *victim, const edict_t *attacker, int damage);
void MatchLog_Kill(const edict_t *victim, const edict_t *attacker, int mod);
void MatchLog_MatchEnd(void);
void MatchLog_Reset(void);
void MatchLog_ResetPlayer(const edict_t *ent);
int Ammo_Cap(const gclient_t *client, const gitem_t *item);

/* player/pp_feedback.c */
void PP_Feedback_Hit(edict_t *attacker, const edict_t *target, qboolean armor);
void PP_Feedback_Kill(edict_t *attacker, const edict_t *victim);
void PP_Feedback_DamageSource(edict_t *target, const edict_t *attacker, const vec3_t point);
void PP_Feedback_Sprues(edict_t *player, int amount);
void PP_Feedback_Damage(edict_t *ent, int amount);
void PP_Feedback_SetStats(edict_t *ent);

enum
{
	DM_FRAGS,
	DM_DEATHS,
	DM_AMMO,
	DM_HEALTH,
	DM_STREAK,
	DM_SPRUES_FOUND,
	DM_METRIC_COUNT
};

void DM_RecordDeath(edict_t *player);
qboolean DM_IsTeamMatch(void);
qboolean DM_ScoreLimitHit(void);
qboolean DM_TimeLimitHit(void);
qboolean DM_RoundLimitHit(void);
qboolean DM_OpeningCountdown(void);
qboolean DM_ZombieRoundOver(void);
int DM_TeamScore(pp_team_t team);
void DM_ResetTeamScores(void);
void DM_ChangeScore(edict_t *player, int delta);
void DM_AddPoints(edict_t *player, int points);
void DM_AddTeamPoints(pp_team_t team, int points);
pp_team_t DM_PlayerTeam(const edict_t *player);
void DM_ResetMode(void);
int DM_ModeValue(pp_mode_id_t id);
int DM_PendingRule(pp_mode_id_t id);
int DM_RespawnDelay(void);
int DM_StartingHealth(void);
qboolean DM_IsZombie(const edict_t *player);
qboolean DM_InfectedInPlay(const edict_t *player);
qboolean DM_ZombieGear(const edict_t *player, qboolean mutation);
qboolean Z_HasMutation(const edict_t *player, int mutation);
qboolean Z_Active(const edict_t *player, int ultimate);
qboolean Z_CanGrapple(const edict_t *player);
qboolean Z_Throw(edict_t *player);
void Weapon_Claws(edict_t *player);
void Z_Frame(edict_t *player);
void Z_MoveContacts(edict_t *player, const pmove_t *pm);
void Z_MovementStats(edict_t *player);
void Z_EndUltimate(edict_t *player);
void Z_Bloat(edict_t *player);
qboolean Z_Activate(edict_t *player, int ultimate);
void Z_ClearProjectiles(edict_t *owner);
void DM_ZombieSpawn(edict_t *player);
void DM_ModeFrame(void);
void DM_ModeStats(edict_t *ent);
void DM_PublishGoal(qboolean new_map);
void DM_ModeLeave(edict_t *ent);
void DM_ModeDeath(edict_t *ent, edict_t *attacker);
qboolean DM_WaitForRound(edict_t *ent);
edict_t *DM_TeamSpawn(edict_t *ent);
int DM_FragSprues(const edict_t *player, const edict_t *victim);
void DM_RewardFrag(edict_t *player, edict_t *victim);
void DM_RecordPickup(edict_t *player, int metric, int amount);
void DM_AwardMatchSprues(void);
qboolean DM_ShowAwards(const edict_t *player);
void DM_SendAwards(const edict_t *player);
int QM_ZombieBonus(const gclient_t *client, int track);
int QM_ApplyBonus(const gclient_t *client, int upgrade, int amount, byte *remainder);
int QM_AmmoCap(const gclient_t *client, int ammo_tag);
int QM_ArmorCap(const gclient_t *client);
int QM_ArmorPoints(edict_t *ent);
void QM_AddArmor(edict_t *ent, int amount);
void QM_ClampStock(edict_t *ent);
void QM_SyncCampaignMaxHealth(edict_t *ent, qboolean respawned);
qboolean Coop_WaitPlayer(edict_t *ent);

/* g_pweapon.c */
void PlayerNoise(edict_t *who, vec3_t where, int type);

/* m_move.c */
qboolean M_CheckBottom(edict_t *ent);
qboolean M_walkmove(edict_t *ent, float yaw, float dist);
void M_MoveToGoal(edict_t *ent, float dist);
void M_ChangeYaw(edict_t *ent);

/* g_func.c */
qboolean G_IsRailcar(const edict_t *ent);
float G_RailcarAhead(const edict_t *car, float seconds, vec3_t dest);
float G_PlanRailcars(edict_t *leader);
void G_MoveRailCargo(edict_t *leader);

/* g_phys.c */
void G_RunEntity(edict_t *ent);
void SV_VehicleRefreshGround(edict_t *vehicle);
void SV_VehicleMove(edict_t *vehicle, float seconds, float step);
int SV_FlyMove(edict_t *ent, float time, int mask);

/* g_main.c */
void SaveClientData(void);
qboolean Coop_HasSavedBody(const edict_t *ent);
void Coop_StashBody(edict_t *ent);

/* g_chase.c */
void UpdateChaseCam(edict_t *ent);
void ChaseNext(edict_t *ent);
void ChasePrev(edict_t *ent);
void GetChaseTarget(edict_t *ent);

/* savegame */
void InitGame(void);
void ReadLevel(const char *filename);
void WriteLevel(const char *filename);
void ReadGame(const char *filename);
void WriteGame(const char *filename, qboolean autosave);
void SpawnEntities(const char *mapname, char *entities, const char *spawnpoint);
void Soldier_ResetIdleChatter(void);

/* g_spawn.c */
void ED_CallSpawn(edict_t *ent);
void spawngrow_think(edict_t *self);

/* ============================================================================ */

/* client_t->anim_priority */
#define ANIM_BASIC 0 /* stand / run */
#define ANIM_WAVE 1
#define ANIM_JUMP 2
#define ANIM_PAIN 3
#define ANIM_ATTACK 4
#define ANIM_DEATH 5
#define ANIM_REVERSE 6

/* client data that stays across multiple level loads */
typedef struct
{
	char userinfo[MAX_INFO_STRING];
	char netname[16];
	int hand;

	qboolean connected; /* a loadgame will leave valid entities that
						   just don't have a connection yet */

	/* values saved and restored
	   from edicts when changing levels */
	int health;
	int max_health;
	int savedFlags;

	int selected_item;
	int inventory[MAX_ITEMS];

	/* ammo capacities (legacy Q2) */
	int max_bullets;
	int max_shells;
	int max_rockets;
	int max_grenades;
	int max_cells;
	int max_slugs;
	int max_gl_rounds;

	/* Plastic Platoon ammo capacities */
	int max_ammo_pp[AMMO_PP_MAX];

	gitem_t *weapon;
	gitem_t *lastweapon;

	int power_cubes; /* used for tracking the cubes in coop games */
	int score; /* for calculating total unit score in coop games */

	int game_helpchanged;
	int helpchanged;

	qboolean spectator; /* client is a spectator */
} client_persistant_t;

/* client data that stays across deathmatch respawns */
typedef struct
{
	client_persistant_t coop_respawn; /* what to set client->pers to on a respawn */
	int enterframe; /* level.framenum the client entered the game */
	int score; /* frags, etc */
	vec3_t cmd_angles; /* angles sent over in the last command */

	qboolean spectator; /* client is a spectator */
} client_respawn_t;

typedef struct
{
	int sprues;
	int kills_earned;
	int discoveries_earned;
	byte tier[QM_UPGRADE_COUNT];
} quartermaster_progress_t;

typedef struct
{
	quartermaster_progress_t progress;
	int page;
	int row;
	unsigned int input;
	int ready_count;
	int squad_size;
	int score_page;
	int bag_series;
	qboolean ready;
	qboolean redraw;
	char feedback[40];
} quartermaster_t;

/* Lives as long as the player's deathmatch wallet, outside campaign saves. */
typedef struct
{
	unsigned int owned_perks, owned_ultimates;
	unsigned int perks;
	int ultimate;
	unsigned int preferred_perks;
	int preferred_ultimate;
	/* Zombie choices survive a return to the survivor team. */
	unsigned int owned_mutations, owned_zombie_ultimates;
	unsigned int mutations;
	int zombie_ultimate;
	unsigned int preferred_mutations;
	int preferred_zombie_ultimate;
	byte zombie_tier[QM_TRACK_COUNT - QM_THICK_SKIN];
	qboolean bot_mutations_started, bot_zombie_ultimates_started;
	qboolean initialized;
} dm_loadout_t;

typedef struct
{
	int bleedout_frame;
	qboolean awaiting_redeploy;
	int revive_target; /* client edict number, or zero */
	int revive_start;
	int revive_frames;
	int last_use_frame;
	qboolean require_use_release;
} coop_rescue_t;

typedef struct
{
	int stats[DM_METRIC_COUNT];
	int streak;
	int ended_streak; /* the streak this player's last death ended */
	unsigned int awards;
	int sprues_before_awards;
	int award_sprues[DM_METRIC_COUNT];
	/* Fractional bonuses in hundredths, retained across respawns. */
	byte ammo_remainder[AMMO_TYPE_COUNT];
	byte charge_remainder, sprue_remainder;
	int passive_remainder;
	byte economy_remainder;
	byte next_zombie_swing;
	unsigned int upgrades_bought; /* one tier per track across all visits this round */
	int ultimate_charge; /* units out of DM_CHARGE_FULL, preserved through respawns */
	int ultimate_end;
	int spores;
	int throw_frame;
	int claw_frame;
	int lunge_frame;
	int lunge_hold, lunge_recovery, rage_swing;
	int zombie_active;
	int pre_monster_health;
	int tank_hint_until; /* zero before first boarding, negative after dismount */
	qboolean verifying_navigation; /* sv bot_verify measures unassisted routes */
	qboolean infected, in_round;
	int infections;
} deathmatch_round_t;

/* Events collected during one server frame and published as STAT_FB_* by
 * PP_Feedback_SetStats. */
typedef struct
{
	/* pending for the current frame */
	int hit_flags, kill_victim, sprues;
	pp_fb_kill_kind_t kill_kind;
	qboolean hit, kill;
	vec3_t damage_source;
	qboolean damage_source_valid;
	int damage_attacker;
	/* last sequence numbers sent */
	int hit_seq, damage_seq, kill_seq, sprues_seq;
} pp_feedback_t;

typedef enum { BASE_IDLE, BASE_LOCKER, BASE_MENU, BASE_RUN } base_mode_t;

/* Preserve the v10 save bits for bronze, silver and gold. Gold also marks
 * the one-time reward as claimed for this weapon and difficulty. */
typedef struct
{
	byte earned[MAX_ITEMS][3];
} range_progress_t;

typedef struct
{
	base_mode_t mode;
	qboolean showing_award;
	edict_t *station;
	char hint[192]; /* Last private directions sent to this viewport. */
	gitem_t *item;
	int difficulty, start, limit, goal, wave_start;
	int hits, shots, points, last_points, feedback_until;
	int input;
	char result[80];
	/* Loaned items never enter campaign saves or the next level. */
	int inventory[MAX_ITEMS];
	gitem_t *weapon, *lastweapon;
	pp_client_weapon_state_t weapon_state;
} base_session_t;

/* this structure is cleared on each PutClientInServer(),
   except for 'client->pers' */
struct gclient_s
{
	/* known to server */
	player_state_t ps; /* communicated by server to clients */
	int ping;

	/* private to game */
	client_persistant_t pers;
	client_respawn_t resp;
	pmove_state_t old_pmove; /* for detecting out-of-pmove changes */

	qboolean showscores; /* set layout stat */
	qboolean showinventory; /* set layout stat */
	qboolean showhelp;
	qboolean showhelpicon;

	int ammo_index;

	int buttons;
	int oldbuttons;
	int latched_buttons;

	qboolean weapon_thunk;

	gitem_t *newweapon;

	/* sum up damage over an entire frame, so
	   shotgun blasts give a single big kick */
	int damage_armor; /* damage absorbed by armor */
	int damage_parmor; /* damage absorbed by power armor */
	int damage_blood; /* damage taken out of health */
	int damage_knockback; /* impact damage */
	vec3_t damage_from; /* origin for vector calculation */

	float killer_yaw; /* when dead, look at killer */

	weaponstate_t weaponstate;
	vec3_t kick_angles; /* weapon kicks */
	vec3_t kick_origin;
	float v_dmg_roll, v_dmg_pitch, v_dmg_time; /* damage kicks */
	float fall_time, fall_value; /* for view drop on fall */
	float damage_alpha;
	float bonus_alpha;
	vec3_t damage_blend;
	vec3_t v_angle; /* aiming direction */
	float bobtime; /* so off-ground doesn't change it */
	vec3_t oldviewangles;
	vec3_t oldvelocity;

	float next_drown_time;
	int old_waterlevel;
	int breather_sound;

	int machinegun_shots; /* for weapon raising */

	/* animation vars */
	int anim_end;
	int anim_priority;
	qboolean anim_duck;
	qboolean anim_run;

	/* powerup timers */
	float quad_framenum;
	float invincible_framenum;
	float breather_framenum;
	float enviro_framenum;

	qboolean grenade_blew_up;
	float grenade_time;
	int silencer_shots;
	int weapon_sound;

	float pickup_msg_time;
	float jump_sound_time; /* the next time a jump may be heard */

	float flood_locktill; /* locked from talking */
	float flood_when[10]; /* when messages were said */
	int flood_whenhead; /* head pointer for when said */

	float respawn_time; /* can respawn when time > this */

	edict_t *chase_target; /* player we are chasing */
	qboolean update_chase; /* need to update chase info? */

	/* Plastic Platoon weapon state */
	pp_client_weapon_state_t weapon_state;

	/* Burn damage over time */
	float burn_damage_time;      /* next time to apply burn damage */
	float burn_end_time;         /* when burning stops */
	edict_t *burn_attacker;      /* who set us on fire */

	/* Appended fields have versioned save readers. */
	quartermaster_t quartermaster;
	coop_rescue_t coop_rescue;
	deathmatch_round_t deathmatch_round;
	unsigned int tips_seen;
	edict_t *tank; /* Rebuilt from the reciprocal edict links when loading. */
	edict_t *jeep; /* Rebuilt from the reciprocal edict links when loading. */
	qboolean chase_first_person;

	/* Deathmatch only, never saved. */
	int spawn_protect_framenum; /* damage from others is absorbed until then */
	qboolean respawn_shop; /* Private in-match shop. */
	qboolean collection_only; /* Direct collection shortcut, outside the gear tabs. */
	dm_loadout_t loadout;
	/* Purchases edit the persistent kit. Keep the current life intact
	 * until PutClientInServer clears these transient fields. */
	qboolean gear_deferred;
	dm_loadout_t life_loadout;
	byte life_tier[QM_UPGRADE_COUNT];
	qboolean leaping;
	byte leap_hits[(MAX_CLIENTS + 7) / 8];
	qboolean ultraspeed_half_frame;
	float grapple_ready;
	float grapple_end;
	int claw_windup; /* grounded command milliseconds left before launch */
	int grapple_frame;
	vec3_t grapple_tip, grapple_dir;
	float grapple_remaining;
	int grapple_target, grapple_life; /* tentacle target slot and life, or vehicle */
	vec3_t grapple_offset;

	/* Transient combat feedback (player/pp_feedback.c); never saved. */
	pp_feedback_t feedback;

	/* Temporary deathmatch station. Preserve the handheld animation on exit. */
	edict_t *dm_mount;
	int dm_gunframe;
	int dm_weapon_model;
	int life_id;
	base_session_t base;
	range_progress_t range_progress;
	campaign_progress_t campaign; /* Explicit save block after the range medals. */
	int campaign_ultimate_end;
	int campaign_radio;
	qboolean radio_attack_held;
	int rail_landing_frame; /* transient, skip duplicate carry on touchdown */
	byte qm_perk, qm_rank; /* transient campaign action menu and displayed rank */
};

static inline const dm_loadout_t *DM_LifeLoadout(const gclient_t *client)
{
	return client->gear_deferred ? &client->life_loadout : &client->loadout;
}

static inline unsigned Z_LifeMutations(const gclient_t *client)
{
	return DM_LifeLoadout(client)->mutations;
}

struct edict_s
{
	entity_state_t s;
	struct gclient_s *client; /* NULL if not a player
							     the server expects the first part
							     of gclient_s to be a player_state_t
							     but the rest of it is opaque */

	qboolean inuse;
	int linkcount;

	link_t area; /* linked to a division node or leaf */

	int num_clusters; /* if -1, use headnode instead */
	int clusternums[MAX_ENT_CLUSTERS];
	int headnode; /* unused if num_clusters != -1 */
	int areanum, areanum2;

	/* ================================ */

	int svflags;
	vec3_t mins, maxs;
	vec3_t absmin, absmax, size;
	solid_t solid;
	int clipmask;
	edict_t *owner;

	/* DO NOT MODIFY ANYTHING ABOVE THIS, THE SERVER */
	/* EXPECTS THE FIELDS IN THAT ORDER! */

	/* ================================ */
	int movetype;
	int flags;

	char *model;
	float freetime; /* sv.time when the object was freed */

	/* only used locally in game, not by server */
	char *message;
	char *classname;
	int spawnflags;

	float timestamp;

	float angle; /* set in qe3, -1 = up, -2 = down */
	char *target;
	char *targetname;
	char *killtarget;
	char *team;
	char *pathtarget;
	char *deathtarget;
	char *combattarget;
	edict_t *target_ent;

	float speed, accel, decel;
	vec3_t movedir;
	vec3_t pos1, pos2;

	vec3_t velocity;
	vec3_t avelocity;
	int mass;
	float air_finished;
	float gravity; /* per entity gravity multiplier (1.0 is normal)
				      use for lowgrav artifact, flares */

	edict_t *goalentity;
	edict_t *movetarget;
	float yaw_speed;
	float ideal_yaw;

	float nextthink;
	void (*prethink)(edict_t *ent);
	void (*think)(edict_t *self);
	void (*blocked)(edict_t *self, edict_t *other);
	void (*touch)(edict_t *self, edict_t *other, cplane_t *plane,
			csurface_t *surf);
	void (*use)(edict_t *self, edict_t *other, edict_t *activator);
	void (*pain)(edict_t *self, edict_t *other, float kick, int damage);
	void (*die)(edict_t *self, edict_t *inflictor, edict_t *attacker,
			int damage, vec3_t point);

	float touch_debounce_time;
	float pain_debounce_time;
	float damage_debounce_time;
	float fly_sound_debounce_time;	/* now also used by insane marines to store pain sound timeout */
	float last_move_time;

	int health;
	int max_health;
	int gib_health;
	int deadflag;

	union {
		float show_hostile;
		float vehicle_expires; /* drivable tanks and helicopters have no monster AI */
	};
	float powerarmor_time;

	char *map; /* target_changelevel */

	int viewheight; /* height above origin where eyesight is determined */
	int takedamage;
	int dmg;
	int radius_dmg;
	float dmg_radius;
	int sounds; /* now also used for player death sound aggregation */
	int count;

	edict_t *chain;
	edict_t *enemy;
	edict_t *oldenemy;
	edict_t *activator;
	edict_t *groundentity;
	int groundentity_linkcount;
	edict_t *teamchain;
	edict_t *teammaster;

	edict_t *mynoise; /* can go in client only */
	edict_t *mynoise2;

	int noise_index;
	int noise_index2;
	float volume;
	float attenuation;

	/* timing variables */
	float wait;
	float delay; /* before firing targets */
	union {
		float random;
		float mount_bloom; /* dm_mounted spread after the last firing tick */
	};

	float last_sound_time;

	int watertype;
	int waterlevel;

	vec3_t move_origin;
	vec3_t move_angles;

	/* move this to clientinfo? */
	int light_level;

	int style; /* also used as areaportal number */

	gitem_t *item; /* for bonus items */

	/* common data blocks */
	moveinfo_t moveinfo;
	monsterinfo_t monsterinfo;
};

/* Keep fuel on the hull, including across saves and driver changes. Zero
 * means unclaimed, positive is the active deadline, negative is the
 * remaining seconds parked. An already empty hull still expires on exit. */
#define PP_VEHICLE_FUEL_SECONDS 30.0f

static inline void PP_VehicleStartTimer(edict_t *vehicle)
{
	if (vehicle->vehicle_expires <= 0)
		vehicle->vehicle_expires = level.time + (vehicle->vehicle_expires ?
			-vehicle->vehicle_expires : PP_VEHICLE_FUEL_SECONDS);
	vehicle->activator->flags &= ~FL_VEHICLE_EJECTED;
}

static inline void PP_VehiclePark(edict_t *vehicle)
{
	if (vehicle->vehicle_expires > level.time)
		vehicle->vehicle_expires = -Q_min(PP_VEHICLE_FUEL_SECONDS, vehicle->vehicle_expires - level.time);
	vehicle->activator = NULL;
}

static inline qboolean PP_VehicleExpired(edict_t *vehicle)
{
	/* Older saves can lack a deadline or have the old longer timer. */
	if (vehicle->activator && !vehicle->vehicle_expires)
		PP_VehicleStartTimer(vehicle);
	if (!vehicle->activator && vehicle->vehicle_expires > level.time)
		PP_VehiclePark(vehicle);
	if (vehicle->vehicle_expires > level.time + PP_VEHICLE_FUEL_SECONDS)
		vehicle->vehicle_expires = level.time + PP_VEHICLE_FUEL_SECONDS;
	return vehicle->vehicle_expires > 0 && level.time >= vehicle->vehicle_expires;
}

/* The dead look towards whoever got them. In a match the head stays level, so
 * the place and the killer can be made out behind the card. */
static inline void P_DeathAngles(const edict_t *dead, vec3_t angles)
{
	angles[ROLL] = deathmatch->value ? 0 : 40;
	angles[PITCH] = deathmatch->value ? 0 : -15;
	angles[YAW] = dead->client->killer_yaw;
}

/*
 * Uncomment for check that exported functions declarations are same as in
 * implementation. (-Wmissing-prototypes )
 *
 */
#if 0
#include "../savegame/savegame.h"
#include "../savegame/tables/gamefunc_decs.h"
#endif

#endif /* GAME_LOCAL_H */
