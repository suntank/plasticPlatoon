#ifndef CL_SPLITSCREEN_H
#define CL_SPLITSCREEN_H

#include "header/client.h"
#include "input/header/ads.h"
#include "input/header/scope.h"
#include "input/header/input.h"
#include "header/weapon_model_ads.h"

#define SS_MAX_LOCAL_PLAYERS 4
#define SS_MAX_INPUT_DEVICES (SS_MAX_LOCAL_PLAYERS + 2)
#define SS_PAD_BUTTON_COUNT (K_JOY_FIRST_BTN_ALT - K_JOY_FIRST_BTN)

typedef enum
{
	SS_PAD_INHERIT,
	SS_PAD_UNBOUND,
	SS_PAD_FIRE,
	SS_PAD_AIM,
	SS_PAD_USE,
	SS_PAD_JUMP,
	SS_PAD_CROUCH,
	SS_PAD_GRENADE,
	SS_PAD_NEXT_WEAPON,
	SS_PAD_PREV_WEAPON,
	SS_PAD_INVENTORY,
	SS_PAD_WALK,
	SS_PAD_ULTIMATE,
	SS_PAD_ACTIONS
} ss_pad_action_t;

typedef struct
{
	char name[16];
	int invert_y;
	int look_speed;
	int voice;
	byte buttons[SS_PAD_BUTTON_COUNT];
} ss_player_profile_t;

typedef struct
{
	qboolean open;
	qboolean capture;
	qboolean overwrite;
	int page, row, mapping, preset, character, device;
	int notice_until;
	char name[sizeof(((ss_player_profile_t *)0)->name)];
	char notice[48];
} ss_profile_menu_t;

typedef enum
{
	SS_TRANSPORT_SPLITSCREEN = 0,
	SS_TRANSPORT_LOCAL,
	SS_TRANSPORT_INTERNET
} ss_transport_t;

/* Both VR eyes belong to one network client. Keep the shared slot storage
 * and server capacity unchanged, including in builds that host LAN games. */
#ifdef PP_VR
#define SS_SPLITSCREEN_SUPPORTED 0
#else
#define SS_SPLITSCREEN_SUPPORTED 1
#endif
#define SS_FIRST_TRANSPORT (SS_SPLITSCREEN_SUPPORTED ? SS_TRANSPORT_SPLITSCREEN : SS_TRANSPORT_LOCAL)
#define SS_DEFAULT_PLAYERS (SS_SPLITSCREEN_SUPPORTED ? 2 : 1)

typedef enum
{
	SS_AXIS_LEFT_X = 0,
	SS_AXIS_LEFT_Y,
	SS_AXIS_RIGHT_X,
	SS_AXIS_RIGHT_Y
} ss_axis_t;

typedef enum
{
	SS_SLOT_EMPTY = 0,
	SS_SLOT_SETUP,
	SS_SLOT_READY,
	SS_SLOT_CONNECTING,
	SS_SLOT_ACTIVE,
	SS_SLOT_DROPPED
} ss_slot_state_t;

typedef struct
{
	int x;
	int y;
	int w;
	int h;
	qboolean active;
	qboolean black_fill;
} ss_viewport_t;

ss_viewport_t SCR_GameBirdHUDViewport(ss_viewport_t view);
void SCR_DrawTVLoadout(const player_state_t *ps, int slot, const ss_viewport_t *hud);
int SCR_DrawTVSplitHeader(char *layout, const frame_t *frame, const ss_viewport_t *hud);

typedef struct
{
	qboolean valid;
	vec3_t origin;
	vec3_t error;
	float step;
	unsigned int step_time;
	short origins[CMD_BACKUP][3];
	int sequences[CMD_BACKUP];
	unsigned short pm_flags; /* the predicted ladder state */
	byte pm_time;
} ss_prediction_t;

#define SS_NOTIFY_LINES 4

typedef struct
{
	char text[128];
	int time;
	qboolean highlight;
} ss_notify_line_t;

typedef struct
{
	int local_index;
	ss_slot_state_t state;
	qboolean active;
	qboolean ready;
	qboolean menu_open;
	qboolean profile_userinfo_modified;
	qboolean exit_hold_active;
	int loopback_slot;
	connstate_t connection_state;
	int model_index;
	int skin_index;
	int device_index;
	int menu_cursor;
	int connect_time;
	unsigned int exit_hold_start;
	netchan_t netchan;
	usercmd_t cmd;
	usercmd_t cmds[CMD_BACKUP];
	frame_t frame;
	frame_t frames[UPDATE_BACKUP];
	entity_state_t parse_entities[MAX_PARSE_ENTITIES];
	int parse_entities_num;
	centity_t *entities;
	int entity_count;
	int servercount;
	int playernum;
	int inventory[MAX_ITEMS];
	char layout[1024];
	char centerstring[1024];
	float centertime_off;
	ss_notify_line_t notify[SS_NOTIFY_LINES];
	int notify_count;
	cl_screen_image_t screen_image;
	cl_player_tips_t player_tips;
	cl_qm_purchase_t qm_purchase;
	qboolean snapshot_valid;
	ss_prediction_t prediction;
	vec3_t viewangles;
	int axis_left_x;
	int axis_left_y;
	int axis_right_x;
	int axis_right_y;
	gamepad_motion_t gamepad_motion;
	qboolean attack_down;
	qboolean scoreboard_down;
	qboolean use_down;
	qboolean ads_down;
	qboolean ads_key_down; /* the aim key itself, for toggling on its press */
	qboolean speed_down;
	qboolean walk_down;
	int pressed_buttons;
	qboolean jump_down;
	qboolean crouch_down;
	qboolean forward_down;
	qboolean back_down;
	qboolean moveleft_down;
	qboolean moveright_down;
	qboolean turnleft_down;
	qboolean turnright_down;
	qboolean lookup_down;
	qboolean lookdown_down;
	qboolean gb_up_down;
	qboolean gb_down_down;
	qboolean gb_left_down;
	qboolean gb_right_down;
	qboolean gb_modifier_down;
	qboolean gb_grenade_down;
	qboolean gb_crouched;
	pp_ads_level_t gb_autolevel;
	pp_ladder_aim_t ladder_aim;
	qboolean ads_active;
	pp_model_ads_state_t model_ads;
	pp_scope_t scope;
	int scope_level;
	qboolean scope_level_set;
	float scope_fov; /* fov drawn through the sights, 0 until first updated */
	float plain_fov; /* the slot's fov without zoom (PP_ScopePlainFov), 0 = none yet */
	int last_gunindex;
	int muzzle_flash_seq;
	int last_muzzle_flash_seq;
	float viewmodel_recoil;
	int muzzle_flash_rounds;
	int pending_rounds;
	float round_spacing;
	float next_round_time;
	float viewmodel_raise;
	float last_attack_time;
	float ads_kick_offset;
	vec3_t viewmodel_origin;
	vec3_t viewmodel_angles;
	qboolean viewmodel_valid;
	char userinfo[MAX_INFO_STRING];
	char model[MAX_QPATH];
	char skin[MAX_QPATH];
	pp_team_t team;
	ss_player_profile_t profile;
	ss_profile_menu_t profile_menu;
} ss_local_player_t;

int SCR_DrawTVSplitEvents(ss_local_player_t *slot, const ss_viewport_t *hud, int top);
void SCR_DrawVehicleHintAt(const player_state_t *ps, int local_player,
	int x, int y, int w, int h, float scale, int fuel_right, int fuel_y);

typedef struct
{
	char startmap[MAX_QPATH];
	char map_title[MAX_QPATH];
	char maplist[MAX_STRING_CHARS];
	qboolean random_maps, repeat_map;
	char save_slot[MAX_QPATH];
	char save_title[48];
	char spot[MAX_QPATH];
	char hostname[80];
	int maxclients;
	qboolean allow_lan;
	float timelimit;
	float fraglimit;
	int roundlimit, hilltime;
	float capturelimit;
	int deathmatch;
	int coop;
	int difficulty;
	float rescue[3]; /* bleedout seconds, revive seconds, revived health percent */
	int bot_count;
	qboolean bot_roster; /* the soldiers of bots.json, by name */
	int bot_difficulty;
	qboolean team_deathmatch;
	pp_match_t match_mode;
	qboolean friendly_fire;
	pp_team_t host_team;
	qboolean use_spot;
	qboolean has_capturelimit;
	qboolean pending;
} ss_match_config_t;

typedef struct
{
	qboolean enabled;
	qboolean lobby_active;
	qboolean session_active;
	ss_transport_t transport;
	int requested_players;
	int device_count;
	qboolean device_connected[SS_MAX_INPUT_DEVICES];
	int device_instance_ids[SS_MAX_INPUT_DEVICES];
	char device_labels[SS_MAX_INPUT_DEVICES][32];
	ss_viewport_t viewports[SS_MAX_LOCAL_PLAYERS];
	ss_local_player_t slots[SS_MAX_LOCAL_PLAYERS];
	ss_match_config_t match;
} ss_state_t;

void SS_ResetState(void);
void SS_SetTransport(ss_transport_t transport);
ss_transport_t SS_GetTransport(void);
void SS_SetPlayerCount(int player_count);
int SS_GetPlayerCount(void);
qboolean SS_IsSplitScreenSelected(void);
qboolean SS_IsLobbyActive(void);

void SS_SetDetectedGamepadCount(int gamepad_count);
int SS_GetDeviceCount(void);
const char *SS_GetDeviceLabel(int device_index);
void SS_SetDeviceLabel(int device_index, const char *label);
void SS_RefreshDevices(void);
qboolean SS_IsDeviceConnected(int device_index);

void SS_BeginLobby(void);
void SS_BeginJoinLobby(int host_device);
void SS_EndLobby(void);
int SS_ReadyLobbyCount(void);
qboolean SS_AreAllSlotsReady(void);
void SS_PackLobbySlots(void);
qboolean SS_IsDeviceSelectable(int slot_index, int device_index);
int SS_FindLobbySlotForDevice(int device_index);
int SS_JoinLobbyDevice(int device_index);
qboolean SS_LeaveLobbySlot(int slot_index);
qboolean SS_SetSlotReady(int slot_index, qboolean ready);
void SS_CalcViewports(int player_count, int screen_w, int screen_h,
	ss_viewport_t out_rects[SS_MAX_LOCAL_PLAYERS]);
void SS_UpdateViewports(int screen_w, int screen_h);

ss_state_t *SS_GetState(void);
ss_local_player_t *SS_GetSlot(int slot_index);
void SS_AssignSlotModelSkin(int slot_index, int model_index, int skin_index,
	const char *model_name, const char *skin_name);
qboolean SS_AssignSlotDevice(int slot_index, int device_index);
void SS_SetPendingMatch(const ss_match_config_t *config);
const ss_match_config_t *SS_GetPendingMatch(void);
qboolean SS_HasPendingMatch(void);
void SS_ClearPendingMatch(void);
const char *SS_PrimaryUserinfo(void);
void SS_ApplyProfileUserinfo(ss_local_player_t *slot);
float SS_ProfilePitchFactor(const ss_local_player_t *slot, float default_pitch);
float SS_ProfileLookScale(const ss_local_player_t *slot);
const char *SS_PadBindingOverride(const ss_local_player_t *slot, int key);
const char *SS_PadActionName(ss_pad_action_t action);
int SS_PadActionKey(const ss_local_player_t *slot, ss_pad_action_t action);
qboolean SS_ValidPadBindingKey(int key);
void SS_BindPadAction(ss_local_player_t *slot, ss_pad_action_t action, int key);
void SS_BeginSession(qboolean allow_lan);
void SS_EndSession(void);
qboolean SS_IsSessionActive(void);
qboolean SS_LocalEventRecipient(netadr_t address);
qboolean SS_IsMenuInputActiveForDevice(int device_index);
qboolean SS_HandleSessionKey(int key, qboolean down, qboolean text);
qboolean SS_ShouldCaptureGameplayDevice(int device_index);
qboolean SS_HandleGameplayKey(int key, qboolean down);
void SS_SetDeviceAxis(int device_index, ss_axis_t axis, int value);
qboolean SS_AddDeviceMouseMotion(int device_index, float yaw, float pitch);
qboolean SS_RenderViews(float stereo_separation);
void SS_DrawGameplayHUD(void);
void SS_DrawSessionOverlay(qboolean showing_winner);
void SS_UpdateLocalCommands(void);
void SS_PredictLocalViews(void);
void SS_RunLocalClients(qboolean send);
void SS_FireEntityEvents(int observer, frame_t *frame, entity_state_t *stream);
qboolean SS_GetSoundView(int slot_index, refdef_t *refdef, int *entnum);

void M_SplitProfile_Open(ss_local_player_t *slot, int device);
void M_SplitProfile_Draw(const ss_local_player_t *slot, int x, int y, int w, int h);
const char *M_SplitProfile_Key(ss_local_player_t *slot, int device, int key, int menu_key);

#endif
