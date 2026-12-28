#include "../../src/client/cl_splitscreen.c"
#include <assert.h>

static int pad_ids[SS_MAX_LOCAL_PLAYERS] = {-1, -1, -1, -1};
static int freed_entities;
static int event_gamepad, loopback_slot, sent_slot, transmitted;
static char sent_command[128];
client_static_t cls;
client_state_t cl;
int pp_viewmodel_muzzle_seq;
int pp_viewmodel_muzzle_rounds = 1;
server_static_t svs;
server_t sv;
char *keybindings[K_LAST];
static cvar_t no_server_clients;
cvar_t *maxclients = &no_server_clients;
static cvar_t move_speed = {.value = 200}, turn_speed = {.value = 140};
static cvar_t pitch_speed = {.value = 150}, run = {.value = 1}, light = {.value = 128};

static cvar_t pad_pitch = {.value = 120}, pad_yaw = {.value = 160}, pad_dead = {.value = 0.16f};
static cvar_t pad_zero, pad_one = {.value = 1};
#define pad_pitch_speed pad_pitch.value
#define pad_yaw_speed pad_yaw.value
#define pad_deadzone pad_dead.value
static cvar_t *joy_yawspeed = &pad_yaw;
static cvar_t *joy_left_deadzone = &pad_dead, *joy_right_deadzone = &pad_dead;
static cvar_t *joy_left_expo = &pad_one, *joy_right_expo = &pad_one;
static cvar_t *joy_left_snapaxis = &pad_zero, *joy_right_snapaxis = &pad_zero;
cvar_t *joy_layout = &pad_zero;
static cvar_t *joy_outer_threshold = &pad_zero;
static cvar_t *joy_ramp_time = &pad_zero, *joy_extra_yawspeed = &pad_zero, *joy_extra_pitchspeed = &pad_zero;
static cvar_t *joy_flick_threshold = &pad_one, *joy_flick_smoothed = &pad_zero;
static cvar_t *joy_forwardsensitivity = &pad_one, *joy_sidesensitivity = &pad_one;
cvar_t *m_forward = &pad_one, *m_side = &pad_one;
#include "../../src/client/input/gamepad_move.inc"

static float auto_level, auto_level_time = 0.25f;
cvar_t *cl_forwardspeed = &move_speed, *cl_sidespeed = &move_speed;
cvar_t *cl_upspeed = &move_speed, *cl_yawspeed = &turn_speed;
cvar_t *cl_pitchspeed = &pitch_speed, *cl_run = &run, *cl_lightlevel = &light;

qboolean IN_IsGamepadConnected(int index) { return pad_ids[index] >= 0; }
int IN_GetDetectedGamepadId(int index) { return pad_ids[index]; }
const char *IN_GetDetectedGamepadName(int index) { return "Same controller model"; }
cvar_t *Cvar_Get(const char *name, const char *value, int flags) { return NULL; }
void Cvar_SetValue(const char *name, float value) {}
cvar_t *Cvar_Set(const char *name, const char *value) { return NULL; }
static float ads_toggle_value; /* hold, unless a test turns the toggle on */
float Cvar_VariableValue(const char *name)
{
	if (!strcmp(name, "cl_ads_toggle")) return ads_toggle_value;
	if (!strcmp(name, "joy_pitchspeed")) return pad_pitch_speed;
	if (!strcmp(name, "joy_yawspeed")) return pad_yaw_speed;
	if (!strcmp(name, "fov")) return 90.0f;
	if (!strcmp(name, "cl_gamebird_autolevel")) return auto_level;
	if (!strcmp(name, "cl_gamebird_autolevel_time")) return auto_level_time;
	if (!strcmp(name, "joy_left_deadzone") || !strcmp(name, "joy_right_deadzone"))
		return pad_deadzone;
	return 1.0f;
}
void Cbuf_AddText(char *text) { Q_strlcpy(sent_command, text, sizeof(sent_command)); }
void M_SplitProfile_Open(ss_local_player_t *slot, int device) { abort(); }
qboolean SV_SaveGame(const char *dir) { abort(); }
void SCR_CenterPrint(char *str) { abort(); }
int Sys_Milliseconds(void) { return 0; }
void Com_Printf(const char *fmt, ...) {}
void Com_Error(int code, const char *fmt, ...) { abort(); }
void Z_Free(void *ptr) { ++freed_entities; free(ptr); }
int Key_GetEventGamepadIndex(void) { return event_gamepad; }
qboolean Key_UsingGamepad(void) { return false; }
const char *Key_QuartermasterCommand(int key, qboolean gamepad, int layouts, const char *layout)
{
	if ((layouts & LAYOUT_QUARTERMASTER) && key == K_BTN_EAST && !strcmp(layout, "quartermaster qmbags 1 "))
		return "qm_nav back";
	return NULL;
}
qboolean Key_GameBirdUltimateChord(int key, int local_player)
{
	return key == K_SHOULDER_RIGHT && local_player == 1 && SS_GetSlot(1)->moveleft_down;
}
void SCR_QuartermasterInput(int slot, const player_state_t *ps, usercmd_t *cmd) {}
void SCR_DrawViewportLayout(char *layout, const frame_t *frame, int playernum, int left, int top, int width, int height) { (void)layout; (void)frame; (void)playernum; (void)left; (void)top; (void)width; (void)height; }
void SCR_DrawCenterStringInRect(const char *str, int left, int top, int width, int height, float scale) { (void)str; (void)left; (void)top; (void)width; (void)height; (void)scale; }
void SCR_CheckDrawPrimaryCenterStringInRect(int left, int top, int width, int height, float scale) { (void)left; (void)top; (void)width; (void)height; (void)scale; }
int CL_UserCommandMsec(void) { return 16; }
void CL_LadderAimInput(pp_ladder_aim_input_t *in, unsigned short pm_flags, int pm_time, const pmove_state_t *frame, float seconds, float fov_x, float fov_y, qboolean ads)
{
	memset(in, 0, sizeof(*in));
	in->on_ladder = frame && (pm_flags & PMF_ON_LADDER);
}
qboolean NET_CompareAdr(netadr_t a, netadr_t b) { return false; }
int NET_GetLoopbackSlot(netsrc_t sock) { return loopback_slot; }
void NET_SetLoopbackSlot(netsrc_t sock, int slot) { loopback_slot = slot; }
void MSG_WriteByte(sizebuf_t *buf, int value) {}
void MSG_WriteString(sizebuf_t *buf, const char *value)
{
	Q_strlcpy(sent_command, value, sizeof(sent_command));
}
void Netchan_Transmit(netchan_t *channel, int length, byte *data)
{
	sent_slot = loopback_slot;
	++transmitted;
}

static void begin(int players, int pad0, int pad1, int pad2, int pad3)
{
	SS_ResetState();
	pad_ids[0] = pad0; pad_ids[1] = pad1;
	pad_ids[2] = pad2; pad_ids[3] = pad3;
	SS_SetPlayerCount(players);
	SS_BeginLobby();
}

static void test_two_gamepads(void)
{
	begin(2, 100, 200, -1, -1);
	assert(SS_GetSlot(0)->device_index == 2);
	assert(SS_GetSlot(1)->device_index == 3);
	assert(SS_FindLobbySlotForDevice(2) == 0);
	assert(SS_FindLobbySlotForDevice(3) == 1);
	assert(strcmp(SS_GetDeviceLabel(2), SS_GetDeviceLabel(3)) != 0);
	assert(!SS_AreAllSlotsReady());
	assert(SS_SetSlotReady(0, true));
	assert(!SS_AreAllSlotsReady());
	assert(SS_SetSlotReady(1, true));
	assert(SS_AreAllSlotsReady());
	SS_EndLobby();
	assert(!SS_AreAllSlotsReady());
}

static void test_assignment_and_join(void)
{
	begin(2, 100, 200, -1, -1);
	assert(SS_AssignSlotDevice(0, 3));
	assert(SS_GetSlot(0)->device_index == 3);
	assert(SS_GetSlot(1)->device_index == 2);
	assert(SS_SetSlotReady(1, true));
	assert(!SS_IsDeviceSelectable(0, 2));
	assert(!SS_AssignSlotDevice(0, 2));
	assert(SS_SetSlotReady(1, false));
	assert(SS_AssignSlotDevice(0, 0));
	assert(!SS_SetSlotReady(0, true));
	assert(SS_JoinLobbyDevice(3) == 0);
	assert(SS_JoinLobbyDevice(3) == 0);
	assert(!SS_IsDeviceSelectable(-1, 1));
	assert(!SS_AssignSlotDevice(3, 1));
	assert(!SS_AssignSlotDevice(0, 4));
	assert(SS_JoinLobbyDevice(4) == -1);
	assert(SS_JoinLobbyDevice(0) == -1);
	assert(SS_AssignSlotDevice(0, 1));
	assert(SS_JoinLobbyDevice(3) == 2);
	assert(SS_GetSlot(0)->device_index == 1);
}

static void test_open_seats(void)
{
	begin(4, 100, 200, 300, 400);
	SS_BeginJoinLobby(4);
	assert(SS_GetSlot(0)->device_index == 4);
	assert(!SS_GetSlot(1)->active && !SS_GetSlot(2)->active && !SS_GetSlot(3)->active);
	assert(SS_SetSlotReady(0, true) && !SS_AreAllSlotsReady());
	assert(SS_JoinLobbyDevice(2) == 1 && SS_GetPlayerCount() == 2);
	assert(!SS_GetSlot(1)->ready && SS_SetSlotReady(1, true));
	assert(SS_AreAllSlotsReady());
	assert(SS_JoinLobbyDevice(3) == 2 && SS_GetPlayerCount() == 3);
	assert(!SS_AreAllSlotsReady());
	assert(SS_JoinLobbyDevice(5) == 3 && SS_GetPlayerCount() == 4);
	assert(SS_JoinLobbyDevice(1) == -1);
	assert(!SS_LeaveLobbySlot(0));
	assert(SS_LeaveLobbySlot(1));
	assert(!SS_AreAllSlotsReady());
	assert(SS_SetSlotReady(2, true) && SS_SetSlotReady(3, true));
	assert(SS_ReadyLobbyCount() == 3);
	assert(SS_JoinLobbyDevice(2) == 1 && !SS_AreAllSlotsReady());
	assert(SS_LeaveLobbySlot(1));
	Q_strlcpy(SS_GetSlot(2)->profile.name, "Scout", sizeof(SS_GetSlot(2)->profile.name));
	SS_PackLobbySlots();
	assert(SS_GetPlayerCount() == 3 && SS_AreAllSlotsReady());
	assert(SS_GetSlot(1)->device_index == 3 && SS_GetSlot(2)->device_index == 5);
	assert(!strcmp(SS_GetSlot(1)->profile.name, "Scout"));
	assert(SS_GetSlot(1)->local_index == 1 && SS_GetSlot(2)->loopback_slot == 2);
	assert(!SS_GetSlot(3)->active);
}

static void test_slot_display_names(void)
{
	begin(2, 100, 200, -1, -1);
	ss_local_player_t *host = SS_GetSlot(0), *guest = SS_GetSlot(1);
	Q_strlcpy(host->profile.name, "Platoon", sizeof(host->profile.name));
	Q_strlcpy(guest->profile.name, "Scout", sizeof(guest->profile.name));
	assert(!strcmp(SS_SlotDisplayName(host), "Platoon"));
	assert(!strcmp(SS_SlotDisplayName(guest), "Scout"));

	guest->profile.name[0] = '\0';
	guest->playernum = 3;
	Q_strlcpy(cl.clientinfo[3].name, "Guest", sizeof(cl.clientinfo[3].name));
	assert(!strcmp(SS_SlotDisplayName(guest), "Player 2"));
	guest->snapshot_valid = true;
	guest->servercount = cl.servercount;
	assert(!strcmp(SS_SlotDisplayName(guest), "Guest"));
	cl.clientinfo[3].name[0] = '\0';
}

static void test_hotplug_and_sparse_registry(void)
{
	ss_local_player_t *p2;
	begin(2, 100, 200, -1, -1);
	p2 = SS_GetSlot(1);
	SS_SetSlotReady(0, true);
	SS_SetSlotReady(1, true);
	p2->attack_down = true;
	p2->jump_down = true;
	p2->axis_left_x = 12000;
	pad_ids[1] = -1;
	SS_RefreshDevices();
	assert(p2->device_index == 3);
	assert(!p2->ready && p2->state == SS_SLOT_SETUP);
	assert(!p2->attack_down && !p2->jump_down && !p2->axis_left_x);
	assert(SS_GetSlot(0)->ready);
	assert(!SS_AreAllSlotsReady());
	assert(!SS_SetSlotReady(1, true));
	pad_ids[1] = 201;
	SS_RefreshDevices();
	assert(!p2->ready);
	assert(SS_SetSlotReady(1, true));
	assert(SS_AreAllSlotsReady());
	/* Replacing a connected device without an observed empty frame must
	 * still require the replacement controller to confirm readiness. */
	pad_ids[1] = 202;
	SS_RefreshDevices();
	assert(!p2->ready && !SS_AreAllSlotsReady());
	begin(2, -1, 200, -1, 400);
	assert(SS_GetSlot(0)->device_index == 3);
	assert(SS_GetSlot(1)->device_index == 5);
	assert(!SS_IsDeviceSelectable(0, 2));
	assert(SS_IsDeviceSelectable(0, 5));
}

static void test_insufficient_controllers(void)
{
	begin(4, -1, 200, -1, -1);
	assert(SS_GetSlot(0)->device_index == 1);
	assert(SS_GetSlot(1)->device_index == 3);
	assert(SS_GetSlot(2)->device_index == 0);
	assert(SS_GetSlot(3)->device_index == 0);
	assert(!SS_SetSlotReady(2, true));
	pad_ids[3] = 400;
	SS_RefreshDevices();
	assert(SS_JoinLobbyDevice(5) == 2);
	pad_ids[1] = -1;
	SS_RefreshDevices();
	pad_ids[2] = 300;
	SS_RefreshDevices();
	assert(SS_JoinLobbyDevice(4) == 1);
	assert(SS_FindLobbySlotForDevice(4) == 1);
	assert(SS_FindLobbySlotForDevice(3) == -1);
}

static void test_state_validation_and_reentry(void)
{
	int before;
	begin(2, 100, 200, -1, -1);
	SS_SetSlotReady(0, true);
	SS_SetSlotReady(1, true);
	SS_GetSlot(1)->device_index = SS_GetSlot(0)->device_index;
	assert(!SS_AreAllSlotsReady());
	SS_GetSlot(1)->entities = malloc(sizeof(centity_t));
	before = freed_entities;
	SS_BeginLobby();
	assert(freed_entities == before + 1);
	assert(!SS_GetSlot(1)->entities);
	assert(!SS_GetSlot(0)->ready && !SS_GetSlot(1)->ready);
}

static void test_secondary_gameplay_bindings(void)
{
	ss_local_player_t *p1, *p2;
	int before;
	begin(2, 100, 200, -1, -1);
	p1 = SS_GetSlot(0);
	p2 = SS_GetSlot(1);
	SS_GetState()->session_active = true;
	SS_EndLobby();
	cls.key_dest = key_game;
	event_gamepad = 1;
	keybindings[K_TRIG_RIGHT] = "+attack";
	keybindings[K_TRIG_LEFT] = "+ads";
	keybindings[K_BTN_SOUTH] = "+moveup";
	keybindings[K_BTN_EAST] = "+movedown";
	keybindings[K_BTN_WEST] = "+use";
	keybindings[K_BTN_NORTH] = "ultimate";
	assert(SS_PadActionKey(p2, SS_PAD_ULTIMATE) == K_BTN_NORTH);
	assert(SS_HandleGameplayKey(K_BTN_NORTH, true));
	assert(SS_HandleGameplayKey(K_BTN_NORTH, false));
	assert(p2->pressed_buttons == BUTTON_ULTIMATE && !p1->pressed_buttons);
	p2->pressed_buttons = 0;
	assert(SS_HandleGameplayKey(K_TRIG_RIGHT, true));
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, true));
	assert(SS_HandleGameplayKey(K_BTN_SOUTH, true));
	assert(SS_HandleGameplayKey(K_BTN_EAST, true));
	assert(SS_HandleGameplayKey(K_BTN_WEST, true));
	assert(p2->attack_down && p2->ads_down && p2->jump_down &&
		p2->crouch_down && p2->use_down);
	assert(!p1->attack_down && !p1->ads_down && !p1->jump_down &&
		!p1->crouch_down && !p1->use_down);
	assert(SS_HandleGameplayKey(K_TRIG_RIGHT, false));
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, false));
	assert(SS_HandleGameplayKey(K_BTN_SOUTH, false));
	assert(SS_HandleGameplayKey(K_BTN_EAST, false));
	assert(SS_HandleGameplayKey(K_BTN_WEST, false));
	assert(!p2->attack_down && !p2->ads_down && !p2->jump_down &&
		!p2->crouch_down && !p2->use_down);
	/* Remaps and intentional unbinds affect the second pad too. */
	keybindings[K_BTN_SOUTH] = "+attack";
	assert(SS_HandleGameplayKey(K_BTN_SOUTH, true));
	assert(p2->attack_down && !p2->jump_down);
	assert(SS_HandleGameplayKey(K_BTN_SOUTH, false));
	keybindings[K_TRIG_RIGHT] = "";
	assert(SS_HandleGameplayKey(K_TRIG_RIGHT, true));
	assert(!p2->attack_down);
	/* Primary buttons remain on the existing primary command path. */
	event_gamepad = 0;
	assert(!SS_HandleGameplayKey(K_BTN_SOUTH, true));
	assert(!p1->attack_down);
	event_gamepad = 1;
	p2->connection_state = ca_connected;
	keybindings[K_SHOULDER_RIGHT] = "quickgrenade";
	before = transmitted;
	assert(SS_HandleGameplayKey(K_SHOULDER_RIGHT, true));
	assert(transmitted == before + 1 && sent_slot == 1 && loopback_slot == 0);
	assert(!strcmp(sent_command, "quickgrenade"));
	assert(SS_HandleGameplayKey(K_SHOULDER_RIGHT, false));
	assert(transmitted == before + 1);
	keybindings[K_SHOULDER_RIGHT] = "weapnext";
	assert(SS_HandleGameplayKey(K_SHOULDER_RIGHT, true));
	assert(!strcmp(sent_command, "weapnext"));
	keybindings[K_BTN_BACK] = "score";
	assert(SS_HandleGameplayKey(K_BTN_BACK, true));
	assert(p2->scoreboard_down && !p1->scoreboard_down);
	assert(SS_HandleGameplayKey(K_BTN_BACK, false));
	keybindings[K_BTN_BACK] = "inven";
	assert(SS_HandleGameplayKey(K_BTN_BACK, true));
	assert(!strcmp(sent_command, "inven") && !p2->scoreboard_down);
	/* The hold-to-see key: a pad always shows the shared scores. */
	keybindings[K_BTN_BACK] = "+scores";
	assert(SS_HandleGameplayKey(K_BTN_BACK, true) && p2->scoreboard_down);
	assert(SS_HandleGameplayKey(K_BTN_BACK, false) && !p2->scoreboard_down);
	/* A keyboard assigned to player 2 uses its movement and inventory binds. */
	assert(SS_AssignSlotDevice(1, 1));
	event_gamepad = -1;
	keybindings['w'] = "+forward";
	keybindings['a'] = "+moveleft";
	keybindings[K_TAB] = "inven";
	assert(SS_HandleGameplayKey('w', true));
	assert(SS_HandleGameplayKey('a', true));
	assert(p2->forward_down && p2->moveleft_down && !p1->forward_down);
	assert(SS_HandleGameplayKey('w', false));
	assert(SS_HandleGameplayKey('a', false));
	assert(!p2->forward_down && !p2->moveleft_down);
	assert(SS_HandleGameplayKey(K_TAB, true));
	assert(!strcmp(sent_command, "inven") && !p2->scoreboard_down);
	/* The same key is the inventory in the campaign and the scores in a match. */
	keybindings[K_TAB] = "+scores";
	sent_command[0] = 0;
	assert(SS_HandleGameplayKey(K_TAB, true));
	assert(!strcmp(sent_command, "inven") && !p2->scoreboard_down);
	assert(SS_HandleGameplayKey(K_TAB, false));
	cl.frame.playerstate.stats[STAT_LAYOUTS] |= LAYOUT_DEATHMATCH;
	sent_command[0] = 0;
	assert(SS_HandleGameplayKey(K_TAB, true) && p2->scoreboard_down && !sent_command[0]);
	assert(SS_HandleGameplayKey(K_TAB, false) && !p2->scoreboard_down);
	cl.frame.playerstate.stats[STAT_LAYOUTS] = 0;
	keybindings['x'] = "custom_alias";
	before = transmitted;
	assert(SS_HandleGameplayKey('x', true));
	assert(transmitted == before);
}

static void test_secondary_motion_and_menu(void)
{
	ss_local_player_t *p1, *p2;
	begin(2, 100, 200, -1, -1);
	p1 = SS_GetSlot(0);
	p2 = SS_GetSlot(1);
	SS_GetState()->session_active = true;
	cls.key_dest = key_game;
	cls.nframetime = 0.1f;
	SS_SetDeviceAxis(3, SS_AXIS_RIGHT_X, 32767);
	SS_SetDeviceAxis(3, SS_AXIS_LEFT_Y, -32768);
	p2->attack_down = p2->ads_down = p2->jump_down = p2->use_down = true;
	p2->snapshot_valid = true;
	p2->frame.playerstate.fov = 90;
	p2->scope_fov = 45; /* the client's 2x sights zoom */
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(fabsf(p2->viewangles[YAW] + 16 * tanf(22.5f * M_PI / 180)) < 0.001f);
	assert(!p2->viewangles[PITCH]);
	assert(p2->cmd.forwardmove == 400 && p2->cmd.upmove == 200);
	assert((p2->cmd.buttons & (BUTTON_ATTACK | BUTTON_ADS | BUTTON_USE)) ==
		(BUTTON_ATTACK | BUTTON_ADS | BUTTON_USE));
	assert(!p1->viewangles[YAW] && !p1->viewangles[PITCH]);
	pad_pitch_speed = -60;
	pad_yaw_speed = 80;
	SS_SetDeviceAxis(3, SS_AXIS_RIGHT_X, 0);
	SS_SetDeviceAxis(3, SS_AXIS_RIGHT_Y, -32768);
	keybindings[K_STICK_LEFT] = "+walk";
	event_gamepad = 1;
	assert(SS_HandleGameplayKey(K_STICK_LEFT, true));
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(fabsf(p2->viewangles[YAW] + 16 * tanf(22.5f * M_PI / 180)) < 0.001f);
	assert(fabsf(p2->viewangles[PITCH] - 6 * tanf(22.5f * M_PI / 180)) < 0.001f);
	assert(p2->cmd.forwardmove == 200 && !p1->walk_down);
	assert(SS_HandleGameplayKey(K_STICK_LEFT, false));
	SS_SetDeviceAxis(3, SS_AXIS_LEFT_Y, 2000);
	SS_SetDeviceAxis(3, SS_AXIS_RIGHT_X, 2000);
	SS_SetDeviceAxis(3, SS_AXIS_RIGHT_Y, 2000);
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(p2->cmd.forwardmove == 0);
	assert(fabsf(p2->viewangles[YAW] + 16 * tanf(22.5f * M_PI / 180)) < 0.001f);
	SS_OpenSlotMenu(p2);
	assert(!p2->attack_down && !p2->ads_down && !p2->jump_down && !p2->use_down);
	assert(!p2->axis_right_x && !p2->axis_right_y);
	SS_CloseSlotMenu(p2);
	p2->scope_fov = 0; /* sights released: back to the plain fov */
	assert(SS_AssignSlotDevice(1, 1));
	assert(SS_AddDeviceMouseMotion(1, 4, -3));
	assert(fabsf(p2->viewangles[YAW] - (4 - 16 * tanf(22.5f * M_PI / 180))) < 0.001f);
	assert(fabsf(p2->viewangles[PITCH] - (6 * tanf(22.5f * M_PI / 180) - 3)) < 0.001f);
	assert(!p1->viewangles[YAW] && !p1->viewangles[PITCH]);
	assert(SS_AddDeviceMouseMotion(1, 0, 1000));
	assert(p2->viewangles[PITCH] == 89);
	SS_OpenSlotMenu(p2);
	assert(SS_AddDeviceMouseMotion(1, 10, -10));
	assert(p2->viewangles[PITCH] == 89 && fabsf(p2->viewangles[YAW] - (4 - 16 * tanf(22.5f * M_PI / 180))) < 0.001f);
}

static void test_secondary_gamebird_controls(void)
{
	ss_local_player_t *p1, *p2;
	float yaw, pitch;
	int before;
	begin(2, 100, 200, -1, -1);
	p1 = SS_GetSlot(0);
	p2 = SS_GetSlot(1);
	SS_GetState()->session_active = true;
	SS_EndLobby();
	cls.key_dest = key_game;
	cls.nframetime = 0.1f;
	event_gamepad = 1;
	p2->connection_state = ca_connected;
	pad_yaw_speed = 160;
	pad_pitch_speed = 120;
	keybindings[K_DPAD_UP] = "+gb_up";
	keybindings[K_DPAD_DOWN] = "+gb_down";
	keybindings[K_DPAD_LEFT] = "+gb_left";
	keybindings[K_DPAD_RIGHT] = "+gb_right";
	keybindings[K_BTN_WEST] = "+gb_modifier";
	keybindings[K_BTN_NORTH] = "+ads";
	keybindings[K_BTN_EAST] = "+moveup";
	keybindings[K_BTN_BACK] = "+gb_grenade";
	keybindings[K_SHOULDER_LEFT] = "+moveleft";
	keybindings[K_SHOULDER_RIGHT] = "+moveright";
	assert(SS_HandleGameplayKey(K_SHOULDER_LEFT, true));
	assert(!p2->pressed_buttons);
	assert(SS_HandleGameplayKey(K_SHOULDER_RIGHT, true));
	assert(p2->pressed_buttons == BUTTON_ULTIMATE && !p1->pressed_buttons);
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(!p2->cmd.sidemove);
	assert(SS_HandleGameplayKey(K_SHOULDER_LEFT, false));
	assert(SS_HandleGameplayKey(K_SHOULDER_RIGHT, false));
	p2->pressed_buttons = 0;
	before = transmitted;
	assert(SS_HandleGameplayKey(K_BTN_BACK, true));
	assert(transmitted == before + 1 && sent_slot == 1 && !strcmp(sent_command, "quickgrenade"));
	assert(SS_HandleGameplayKey(K_BTN_WEST, true));
	assert(SS_HandleGameplayKey(K_BTN_BACK, true) && transmitted == before + 1);
	assert(SS_HandleGameplayKey(K_BTN_BACK, false));
	assert(SS_HandleGameplayKey(K_BTN_BACK, true));
	assert(transmitted == before + 2 && sent_slot == 1 && !strcmp(sent_command, "cyclegrenade"));
	assert(!p1->gb_modifier_down && !p1->gb_grenade_down);
	assert(SS_HandleGameplayKey(K_BTN_BACK, false));
	assert(SS_HandleGameplayKey(K_BTN_WEST, false));
	assert(SS_HandleGameplayKey(K_DPAD_UP, true));
	assert(SS_HandleGameplayKey(K_DPAD_LEFT, true));
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(p2->cmd.forwardmove > 0 && fabsf(p2->viewangles[YAW] - 11.0f) < 0.001f);
	assert(!p2->viewangles[PITCH] && !p1->gb_up_down && !p1->gb_left_down);
	pad_yaw_speed = 80;
	yaw = p2->viewangles[YAW];
	assert(SS_HandleGameplayKey(K_BTN_NORTH, true));
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(!p2->cmd.forwardmove && p2->viewangles[PITCH] < 0);
	assert(fabsf((p2->viewangles[YAW] - yaw) - 5.5f) < 0.001f);
	pad_yaw_speed = 160;
	pitch = p2->viewangles[PITCH];
	pad_pitch_speed = -120;
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(!p2->cmd.forwardmove && p2->viewangles[PITCH] > pitch);
	assert(SS_HandleGameplayKey(K_BTN_NORTH, false));
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(p2->cmd.forwardmove > 0);
	assert(SS_HandleGameplayKey(K_DPAD_UP, false));
	assert(SS_HandleGameplayKey(K_DPAD_LEFT, false));
	assert(SS_HandleGameplayKey(K_DPAD_DOWN, true));
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(p2->cmd.forwardmove < 0);
	/* Holding a direction before the modifier does not trigger a toggle. */
	assert(SS_HandleGameplayKey(K_BTN_WEST, true));
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(!p2->gb_crouched && !p2->cmd.forwardmove);
	assert(SS_HandleGameplayKey(K_DPAD_DOWN, false));
	before = transmitted;
	assert(SS_HandleGameplayKey(K_DPAD_UP, true));
	assert(transmitted == before + 1 && !strcmp(sent_command, "help"));
	assert(sent_slot == 1 && loopback_slot == 0);
	assert(SS_HandleGameplayKey(K_DPAD_UP, true));
	assert(transmitted == before + 1);
	assert(SS_HandleGameplayKey(K_DPAD_UP, false));
	assert(SS_HandleGameplayKey(K_DPAD_UP, true));
	assert(transmitted == before + 2 && !strcmp(sent_command, "help"));
	assert(SS_HandleGameplayKey(K_DPAD_UP, false));
	before = transmitted;
	assert(SS_HandleGameplayKey(K_DPAD_LEFT, true));
	assert(transmitted == before + 1 && !strcmp(sent_command, "weapprev"));
	assert(sent_slot == 1 && loopback_slot == 0);
	assert(SS_HandleGameplayKey(K_DPAD_LEFT, true));
	assert(transmitted == before + 1);
	assert(SS_HandleGameplayKey(K_DPAD_LEFT, false));
	assert(SS_HandleGameplayKey(K_DPAD_RIGHT, true));
	assert(transmitted == before + 2 && !strcmp(sent_command, "weapnext"));
	assert(SS_HandleGameplayKey(K_DPAD_DOWN, true));
	assert(p2->gb_crouched && !p1->gb_crouched);
	assert(SS_HandleGameplayKey(K_DPAD_DOWN, true));
	assert(p2->gb_crouched);
	assert(SS_HandleGameplayKey(K_BTN_NORTH, true));
	yaw = p2->viewangles[YAW];
	pitch = p2->viewangles[PITCH];
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(!p2->cmd.forwardmove && p2->cmd.upmove < 0);
	assert(p2->viewangles[YAW] == yaw && p2->viewangles[PITCH] == pitch);
	/* Releasing the modifier restores the held directions in ADS mode. */
	assert(SS_HandleGameplayKey(K_BTN_WEST, false));
	pad_pitch_speed = 120;
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(!p2->cmd.forwardmove && p2->viewangles[YAW] < yaw);
	assert(p2->viewangles[PITCH] > pitch);
	pitch = p2->viewangles[PITCH];
	pad_pitch_speed = -120;
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(p2->viewangles[PITCH] < pitch);
	SS_OpenSlotMenu(p2);
	assert(!p2->gb_down_down && !p2->gb_right_down && !p2->gb_modifier_down);
	assert(p2->gb_crouched);
	SS_CloseSlotMenu(p2);
	assert(SS_HandleGameplayKey(K_DPAD_DOWN, false));
	assert(SS_HandleGameplayKey(K_DPAD_RIGHT, false));
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(p2->gb_crouched && p2->cmd.upmove < 0 && !p2->cmd.forwardmove);
	assert(SS_HandleGameplayKey(K_BTN_EAST, true));
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(!p2->gb_crouched && p2->cmd.upmove > 0);
	assert(SS_HandleGameplayKey(K_BTN_EAST, false));
	p2->snapshot_valid = true;
	p2->frame.playerstate.stats[STAT_LAYOUTS] = LAYOUT_LADDER_GRAB;
	p2->pressed_buttons = 0;
	assert(SS_HandleGameplayKey(K_BTN_WEST, true));
	assert(SS_HandleGameplayKey(K_BTN_WEST, false));
	assert(p2->pressed_buttons & BUTTON_USE);
	assert(!(p1->pressed_buttons & BUTTON_USE));
	p2->pressed_buttons = 0;
	p2->frame.playerstate.stats[STAT_LAYOUTS] = 0;
	p2->frame.playerstate.stats[STAT_COOP_RESCUE] = COOP_RESCUE_IN_REACH;
	assert(SS_HandleGameplayKey(K_BTN_WEST, true));
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert((p2->cmd.buttons & BUTTON_USE) && p2->cmd.upmove == 0);
	assert(SS_HandleGameplayKey(K_BTN_EAST, true));
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(p2->cmd.upmove > 0);
	assert(!p1->gb_modifier_down && !p1->jump_down);
	assert(SS_HandleGameplayKey(K_BTN_EAST, false));
	assert(SS_HandleGameplayKey(K_BTN_WEST, false));
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(!(p2->cmd.buttons & BUTTON_USE));
	p2->frame.playerstate.stats[STAT_COOP_RESCUE] = COOP_RESCUE_NONE;
	p2->pressed_buttons = 0;
	p2->frame.playerstate.pmove.pm_type = PM_VEHICLE;
	assert(SS_HandleGameplayKey(K_BTN_WEST, true));
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(!((p2->cmd.buttons | p2->pressed_buttons) & BUTTON_USE));
	assert(SS_HandleGameplayKey(K_BTN_EAST, true));
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert((p2->cmd.buttons & BUTTON_USE) && p2->cmd.upmove == 0);
	assert(SS_HandleGameplayKey(K_BTN_EAST, false));
	assert(SS_HandleGameplayKey(K_BTN_WEST, false));
	p2->frame.playerstate.pmove.pm_type = PM_NORMAL;
	assert(SS_HandleGameplayKey(K_BTN_WEST, true));
	assert(SS_HandleGameplayKey(K_DPAD_DOWN, true));
	assert(p2->gb_crouched);
	assert(SS_HandleGameplayKey(K_DPAD_DOWN, false));
	assert(SS_HandleGameplayKey(K_DPAD_DOWN, true));
	assert(!p2->gb_crouched);
	assert(SS_HandleGameplayKey(K_DPAD_DOWN, false));
	assert(SS_HandleGameplayKey(K_DPAD_DOWN, true));
	p2->snapshot_valid = true;
	p2->frame.playerstate.pmove.pm_type = PM_DEAD;
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(!p2->gb_crouched && !p2->cmd.upmove);
	p2->gb_crouched = true;
	SS_ClearSlotSnapshot(p2);
	assert(!p2->gb_crouched);
	/* Primary input is still handled by the ordinary client command path. */
	event_gamepad = 0;
	assert(!SS_HandleGameplayKey(K_DPAD_UP, true));
	assert(!p1->gb_up_down && !p1->viewangles[YAW] && !p1->viewangles[PITCH]);
}

static void test_secondary_ads_level_and_mouse(void)
{
	ss_local_player_t *p2;
	float pitch;
	begin(2, 100, 200, -1, -1);
	p2 = SS_GetSlot(1);
	SS_GetState()->session_active = true;
	SS_EndLobby();
	cls.key_dest = key_game;
	cls.nframetime = 0.1f;
	auto_level = 1;
	p2->viewangles[PITCH] = 30;
	p2->ads_down = true;
	SS_BuildSlotCmd(p2, cls.nframetime);
	p2->ads_down = false;
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(fabsf(p2->viewangles[PITCH] - 18) < 0.001f);
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(fabsf(p2->viewangles[PITCH] - 6) < 0.001f);
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(fabsf(p2->viewangles[PITCH]) < 0.001f);
	/* Releasing ADS on the ladder waits for the actual dismount. */
	p2->snapshot_valid = true;
	p2->frame.playerstate.pmove.pm_flags = PMF_ON_LADDER;
	p2->viewangles[PITCH] = -45;
	p2->ads_down = true;
	SS_BuildSlotCmd(p2, cls.nframetime);
	p2->ads_down = false;
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(p2->viewangles[PITCH] == -45 && !p2->gb_autolevel.active);
	p2->frame.playerstate.pmove.pm_flags = 0;
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(fabsf(p2->viewangles[PITCH] + 27) < 0.001f);
	SS_BuildSlotCmd(p2, cls.nframetime);
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(fabsf(p2->viewangles[PITCH]) < 0.001f);
	assert(SS_AssignSlotDevice(1, 1));
	p2->ads_down = true;
	p2->frame.playerstate.fov = 90;
	p2->scope_fov = 11.25f; /* the sniper scope, 10.2x */
	assert(SS_AddDeviceMouseMotion(1, 20, 10));
	assert(fabsf(p2->viewangles[YAW] - 20 * tanf(5.625f * M_PI / 180)) < 0.001f);
	assert(fabsf(p2->viewangles[PITCH] - 10 * tanf(5.625f * M_PI / 180)) < 0.001f);
	SS_BuildSlotCmd(p2, cls.nframetime);
	p2->frame.playerstate.fov = 90;
	p2->scope_fov = 0;
	/* Mouse pitch on the release frame cancels the spring before it starts. */
	p2->ads_down = false;
	assert(SS_AddDeviceMouseMotion(1, 0, 3));
	pitch = p2->viewangles[PITCH];
	SS_BuildSlotCmd(p2, cls.nframetime);
	assert(!p2->gb_autolevel.active && p2->viewangles[PITCH] == pitch);
	p2->ads_down = true; SS_BuildSlotCmd(p2, cls.nframetime);
	p2->ads_down = false; SS_BuildSlotCmd(p2, cls.nframetime);
	SS_OpenSlotMenu(p2);
	assert(!p2->gb_autolevel.active);
	auto_level = 0;
}

static void test_secondary_ads_toggle(void)
{
	ss_local_player_t *p2;
	player_state_t ps;

	begin(2, 100, 200, -1, -1);
	p2 = SS_GetSlot(1);
	SS_GetState()->session_active = true;
	SS_EndLobby();
	cls.key_dest = key_game;
	event_gamepad = 1;
	keybindings[K_TRIG_LEFT] = "+ads";
	ads_toggle_value = 1;
	/* A press turns the aim on, its release leaves it on, the next press ends it. */
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, true) && p2->ads_down);
	assert(p2->pressed_buttons & BUTTON_ADS);
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, false) && p2->ads_down);
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, true) && !p2->ads_down);
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, false) && !p2->ads_down);
	/* A repeated press event is one press. */
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, true) && p2->ads_down);
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, true) && p2->ads_down);
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, false) && p2->ads_down);
	/* It ends with the weapon and with death. */
	memset(&ps, 0, sizeof(ps));
	ps.gunindex = 3;
	SS_UpdateSlotCombatVisualState(1, &ps, true);
	assert(!p2->ads_down);
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, true) && p2->ads_down);
	SS_HandleGameplayKey(K_TRIG_LEFT, false);
	SS_UpdateSlotCombatVisualState(1, &ps, true);
	assert(p2->ads_down);
	ps.pmove.pm_type = PM_DEAD;
	SS_UpdateSlotCombatVisualState(1, &ps, true);
	assert(!p2->ads_down);
	/* A tank's second trigger must stay held across renders, even in toggle mode. */
	p2->snapshot_valid = true;
	p2->frame.playerstate.pmove.pm_type = PM_VEHICLE;
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, true));
	SS_UpdateSlotCombatVisualState(1, &p2->frame.playerstate, false);
	assert(p2->ads_down);
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, false) && !p2->ads_down);
	p2->frame.playerstate.pmove.pm_type = PM_NORMAL;
	/* Held again: down with the key, up with it. */
	ads_toggle_value = 0;
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, true) && p2->ads_down);
	SS_UpdateSlotCombatVisualState(1, &p2->frame.playerstate, true);
	assert(p2->ads_down && p2->ads_key_down);
	assert(SS_HandleGameplayKey(K_TRIG_LEFT, false) && !p2->ads_down && !p2->ads_key_down);
}

static void test_guest_camera_waits_for_new_level(void)
{
	begin(2, 100, 200, -1, -1);
	ss_local_player_t *guest = SS_GetSlot(1);
	ss_state.session_active = true;
	guest->connection_state = ca_active;
	guest->snapshot_valid = true;
	VectorSet(guest->viewangles, -15, 180, 40);
	guest->forward_down = true;
	cls.key_dest = key_game;

	SS_HandleStuffText(guest, "changing\n");
	assert(!guest->snapshot_valid);
	assert(VectorCompare(guest->viewangles, vec3_origin));

	SS_HandleStuffText(guest, "precache 2\n");
	SS_UpdateLocalCommands();
	assert(!guest->cmd.msec && !guest->cmd.forwardmove);

	guest->snapshot_valid = true;
	SS_UpdateLocalCommands();
	assert(guest->cmd.msec == 16 && guest->cmd.forwardmove > 0);
	assert(!guest->cmd.angles[ROLL]);
}

static void test_viewmodel_recoil_requires_shot(void)
{
	static const char *models[] = {
		"v_blast", "v_shotg", "v_shotg2", "v_machn", "v_smg", "v_thunderhead",
		"v_chain", "v_launch", "v_rocket", "v_hyperb", "v_rail", "v_bfg",
	};
	player_state_t ps = {.gunindex = 2};

	for (size_t i = 0; i < sizeof(models) / sizeof(models[0]); ++i)
	{
		begin(2, 100, 200, -1, -1);
		ss_local_player_t *host = SS_GetSlot(0), *guest = SS_GetSlot(1);
		snprintf(cl.configstrings[CS_MODELS + ps.gunindex], MAX_QPATH,
			"models/weapons/%s/tris.md2", models[i]);
		cls.key_dest = key_game;
		cls.realtime = 1000;
		cls.rframetime = .016f;
		pp_viewmodel_muzzle_seq = 0;

		for (int tap = 0; tap < 4; ++tap)
		{
			cl.cmd.buttons = tap % 2 ? 0 : BUTTON_ATTACK;
			guest->attack_down = !(tap % 2);
			SS_UpdateSlotCombatVisualState(0, &ps, false);
			SS_UpdateSlotCombatVisualState(1, &ps, true);
			assert(host->viewmodel_recoil == 0 && guest->viewmodel_recoil == 0);
			assert(guest->ads_kick_offset == 0);
		}

		++pp_viewmodel_muzzle_seq;
		SS_UpdateSlotCombatVisualState(0, &ps, false);
		SS_UpdateSlotCombatVisualState(1, &ps, true);
		assert(host->viewmodel_recoil > 0 && guest->viewmodel_recoil == 0);
		++guest->muzzle_flash_seq;
		SS_UpdateSlotCombatVisualState(1, &ps, true);
		assert(guest->viewmodel_recoil > 0 && guest->ads_kick_offset > 0);

		float host_recoil = host->viewmodel_recoil, guest_recoil = guest->viewmodel_recoil;
		cls.realtime += 16;
		cl.cmd.buttons = BUTTON_ATTACK;
		guest->attack_down = true;
		SS_UpdateSlotCombatVisualState(0, &ps, false);
		SS_UpdateSlotCombatVisualState(1, &ps, true);
		assert(host->viewmodel_recoil < host_recoil && guest->viewmodel_recoil < guest_recoil);
	}
}

static void test_slot_zero_inventory_open(void)
{
	begin(2, 10, 20, -1, -1);
	ss_state.session_active = true;
	SS_GetSlot(0)->state = SS_SLOT_ACTIVE;
	memset(&cl.frame, 0, sizeof(cl.frame));
	assert(!SS_IsSlotInventoryOpen(0));
	cl.frame.valid = true;
	cl.frame.playerstate.stats[STAT_LAYOUTS] = 2;
	assert(SS_IsSlotInventoryOpen(0));
	SS_ResetState();
}

static void test_notify_centerprint_and_dropout(void)
{
	begin(2, 10, 20, -1, -1);
	ss_local_player_t *guest = SS_GetSlot(1);
	ss_state.session_active = true;
	guest->state = SS_SLOT_ACTIVE;
	guest->connection_state = ca_active;

	cls.realtime = 1000;
	SS_PushSlotNotify(guest, "one\ntwo\nthree\nfour\nfive\n", true);
	assert(guest->notify_count == SS_NOTIFY_LINES);
	assert(!strcmp(guest->notify[0].text, "two"));
	assert(!strcmp(guest->notify[SS_NOTIFY_LINES - 1].text, "five"));
	assert(guest->notify[0].highlight);

	assert(SS_SessionActionCount(guest) == SS_SESSION_ACTION_SPECIAL);
	guest->frame.valid = guest->snapshot_valid = true;
	guest->servercount = cl.servercount;
	short *stats = guest->frame.playerstate.stats;
	stats[STAT_MATCH_MODE] = MATCH_ZOMBIES;
	stats[STAT_OBJECTIVE_A+1] = 1;
	stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH | LAYOUT_LOCAL_SHOP;
	assert(SS_SessionActionCount(guest) == SS_SESSION_ACTION_SPECIAL + 1);
	stats[STAT_LAYOUTS] |= LAYOUT_COLLECTION;
	assert(SS_SessionActionCount(guest) == SS_SESSION_ACTION_COUNT);
	assert(!strcmp(SS_SessionActionLabel(guest, SS_SESSION_ACTION_COLLECTION), "Collection"));
	assert(!strcmp(SS_SessionActionLabel(guest, SS_SESSION_ACTION_SPECIAL), "Quartermaster"));
	for (int mode = 0; mode < MATCH_COUNT; ++mode)
	{
		stats[STAT_MATCH_MODE] = mode;
		assert(SS_SessionActionCount(guest) == SS_SESSION_ACTION_COUNT);
		assert(!strcmp(SS_SessionActionLabel(guest, SS_SESSION_ACTION_SPECIAL), "Quartermaster"));
		guest->menu_open = true;
		guest->menu_cursor = SS_SESSION_ACTION_SPECIAL;
		SS_ActivateMenuSelection(guest);
		assert(!guest->menu_open && sent_slot == 1 && !strcmp(sent_command, "qm_nav open"));
	}
	/* A ruleset with no gear still allows a profile's collection. */
	stats[STAT_LAYOUTS] &= ~LAYOUT_LOCAL_SHOP;
	assert(SS_SessionActionCount(guest) == SS_SESSION_ACTION_SPECIAL + 1);
	assert(!strcmp(SS_SessionActionLabel(guest, SS_SESSION_ACTION_SPECIAL), "Collection"));
	guest->menu_open = true;
	guest->menu_cursor = SS_SESSION_ACTION_SPECIAL;
	SS_ActivateMenuSelection(guest);
	assert(!guest->menu_open && sent_slot == 1 && !strcmp(sent_command, "qm_nav collection"));
	stats[STAT_LAYOUTS] |= LAYOUT_LOCAL_SHOP | LAYOUT_QUARTERMASTER;
	assert(SS_SessionActionCount(guest) == SS_SESSION_ACTION_SPECIAL);
	/* The guest is inside Bags while the host is still on the tab strip. */
	cls.key_dest = key_game;
	event_gamepad = 1;
	strcpy(cl.layout, "quartermaster qmbagtab xv 16 ");
	strcpy(guest->layout, "quartermaster qmbags 1 ");
	assert(SS_HandleGameplayKey(K_BTN_EAST, true));
	assert(sent_slot == 1 && !strcmp(sent_command, "qm_nav back"));
	cl.layout[0] = 0;
	stats[STAT_LAYOUTS] &= ~LAYOUT_QUARTERMASTER;
	stats[STAT_MATCH_MODE] = MATCH_ZOMBIES;
	stats[STAT_SPECTATOR] = 1;
	assert(SS_SessionActionCount(guest) == SS_SESSION_ACTION_SPECIAL);
	assert(!strcmp(SS_SessionActionLabel(guest, SS_SESSION_ACTION_EXIT), "Drop Out"));

	sent_command[0] = '\0';
	SS_DropSlot(guest);
	assert(!strcmp(sent_command, "disconnect"));
	assert(guest->state == SS_SLOT_DROPPED);
	assert(guest->connection_state == ca_disconnected);
	assert(guest->notify_count == 0);
	assert(guest->centertime_off == 0.0f);
	SS_ResetState();
}

int MSG_ReadShort(sizebuf_t *msg) { return CS_CDTRACK; }
char *MSG_ReadString(sizebuf_t *msg) { return PP_DM_MUSIC_PREFIX PP_MISSION_COMPLETE_MUSIC; }
void CL_ParseClientinfo(int player) { assert(0); }

static void test_guest_awards_music(void)
{
	sizebuf_t packet = {0};
	Q_strlcpy(cl.configstrings[CS_CDTRACK], PP_DM_MUSIC_PREFIX PP_ROUND_LOST_MUSIC, MAX_QPATH);
	SS_ParseConfigString(&packet);
	assert(!strcmp(cl.configstrings[CS_CDTRACK], PP_DM_MUSIC_PREFIX PP_ROUND_LOST_MUSIC));
}

int main(void)
{
	test_guest_awards_music();
	test_two_gamepads();
	test_secondary_ads_toggle();
	test_assignment_and_join();
	test_open_seats();
	test_slot_display_names();
	test_hotplug_and_sparse_registry();
	test_insufficient_controllers();
	test_state_validation_and_reentry();
	test_secondary_gameplay_bindings();
	test_secondary_motion_and_menu();
	test_secondary_gamebird_controls();
	test_secondary_ads_level_and_mouse();
	test_guest_camera_waits_for_new_level();
	test_viewmodel_recoil_requires_shot();
	test_slot_zero_inventory_open();
	test_notify_centerprint_and_dropout();
	puts("split-screen state: assignment, readiness, hotplug, bindings, motion, recoil and player isolation passed");
	return 0;
}
