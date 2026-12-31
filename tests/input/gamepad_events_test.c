#include "../../src/client/header/client.h"
#include "../../src/client/cl_splitscreen.h"
#include "../../src/client/input/header/controller_registry.h"
#include <assert.h>

client_static_t cls;
client_state_t cl;
console_t con;
qboolean joy_altselector_pressed;
int abort_cinematic;
extern qboolean menubound[K_LAST];

static qboolean lobby, session, secondary_attack;
static qboolean shop_visible;
static qboolean profile_override;
static qboolean gamebird;
gamepad_labels_t joy_current_lbls = LBL_XBOX;
static ss_local_player_t primary;
static int menu_events[SS_MAX_LOCAL_PLAYERS + 1], last_menu_key;
static int starts[SS_MAX_LOCAL_PLAYERS], commands;
static char command_text[2048];

const char *IN_GetDetectedGamepadName(int pad) { return pad == 3 ? "GameBird Controls" : "Gamepad"; }
int Sys_Milliseconds(void) { return 1; }
void Cbuf_AddText(char *text)
{
    ++commands;
    Q_strlcat(command_text, text, sizeof(command_text));
}
void Com_Printf(const char *fmt, ...) {}
void M_Keydown(int key)
{
    ++menu_events[Key_GetEventGamepadIndex() + 1];
    last_menu_key = key;
}
qboolean SS_IsLobbyActive(void) { return lobby; }
qboolean SS_IsSessionActive(void) { return session; }
ss_local_player_t *SS_GetSlot(int index) { return index == 0 ? &primary : NULL; }
const char *SS_PadBindingOverride(const ss_local_player_t *slot, int key)
{
    return profile_override && slot == &primary && key == K_BTN_WEST ? "+attack" : NULL;
}
int SS_PadActionKey(const ss_local_player_t *slot, ss_pad_action_t action)
{
    assert(action == SS_PAD_ULTIMATE);
    return slot ? K_BTN_WEST : K_BTN_NORTH;
}
float Cvar_VariableValue(const char *name)
{
    assert(!strcmp(name, "scr_gamebird_hud"));
    return gamebird;
}
qboolean SS_HandleSessionKey(int key, qboolean down, qboolean text)
{
    if (!session) return false;
    if (key == K_BTN_START || key == K_ESCAPE)
    {
        if (down && Key_GetEventGamepadIndex() >= 0)
            ++starts[Key_GetEventGamepadIndex()];
        return true;
    }
    /* Confirm release is consumed by the menu as well as stopping a jump. */
    return primary.menu_open && key == K_BTN_SOUTH;
}
qboolean SS_HandleGameplayKey(int key, qboolean down)
{
    if (session && Key_GetEventGamepadIndex() == 1 && key == K_TRIG_RIGHT)
    {
        secondary_attack = down;
        return true;
    }
    return false;
}
int IN_SetClipboardText(const char *text) { return 0; }
void IN_GetClipboardText(char *out, size_t size) { if (size) *out = 0; }
const char *Cmd_CompleteCommand(const char *partial) { return NULL; }
const char *Cmd_CompleteMapCommand(const char *partial) { return NULL; }
qboolean Cmd_IsComplete(const char *partial) { return false; }
void Key_ClearTyping(void) {}
void SCR_UpdateScreen(void) {}
qboolean SCR_QuartermasterConfirm(void) { return shop_visible; }
cvar_t *Cvar_Get(const char *name, const char *value, int flags)
{
    static cvar_t var;
    return &var;
}
cvar_t *Cvar_Set(const char *name, const char *value) { return Cvar_Get(name, value, 0); }
void Con_ToggleConsole_f(void) {}
void M_Menu_Main_f(void) {}
void CL_ReleaseGameBirdKeys(void) {}

static void event(int pad, int key, qboolean down)
{
    Key_SetEventGamepadIndex(pad);
    Key_Event(key, down, true);
    Key_SetEventGamepadIndex(-1);
}

static void test_lobby(void)
{
    lobby = true;
    cls.key_dest = key_menu;
    event(0, K_BTN_SOUTH, true);
    event(1, K_BTN_SOUTH, true);
    assert(menu_events[1] == 1 && menu_events[2] == 1);
    assert(!keydown[K_BTN_SOUTH]);
    event(0, K_BTN_SOUTH, true); /* only the same device's repeat is ignored */
    assert(menu_events[1] == 1);
    event(0, K_BTN_SOUTH, false);
    event(0, K_BTN_SOUTH, true);
    assert(menu_events[1] == 2);
    event(1, K_DOWNARROW, true); /* virtual stick arrows retain pad identity */
    assert(menu_events[2] == 2 && last_menu_key == K_DOWNARROW);
    event(0, K_BTN_START, true);
    event(1, K_BTN_START, true);
    assert(menu_events[1] == 3 && menu_events[2] == 3);

    keybindings[K_F10] = "menu_quit";
    keybindings[K_F12] = "screenshot";
    menubound[K_F10] = menubound[K_F12] = true;
    event(-1, K_F10, true);
    assert(menu_events[0] == 1 && last_menu_key == K_F10 && commands == 0);
    event(-1, K_F12, true);
    assert(strstr(command_text, "screenshot") && !strstr(command_text, "menu_quit"));
    Key_MarkAllUp();
}

static void test_session(void)
{
    int before;
    lobby = false;
    session = true;
    cls.key_dest = key_game;
    cls.state = ca_active;
    primary.active = true;
    primary.device_index = 2;
    primary.state = SS_SLOT_ACTIVE;
    commands = 0;
    command_text[0] = 0;
    keybindings[K_TRIG_RIGHT] = "+attack";
    event(0, K_TRIG_RIGHT, true);
    assert(Key_UsingGamepad());
    event(1, K_TRIG_RIGHT, true);
    assert(secondary_attack && keydown[K_TRIG_RIGHT]);
    assert(commands == 1 && strstr(command_text, "+attack"));
    event(1, K_TRIG_RIGHT, false);
    assert(!secondary_attack && keydown[K_TRIG_RIGHT] && commands == 1);
    event(1, K_TRIG_RIGHT, true);
    Key_ClearGamepadStates(0);
    assert(secondary_attack && !keydown[K_TRIG_RIGHT] && commands == 2);
    assert(strstr(command_text, "-attack"));
    Key_ClearGamepadStates(1);
    assert(!secondary_attack);

    event(0, K_ESCAPE, true);
    event(1, K_ESCAPE, true);
    assert(starts[0] == 1 && starts[1] == 1);

    keybindings[K_BTN_NORTH] = "quickgrenade";
    before = commands;
    event(2, K_BTN_NORTH, true); /* unassigned controller cannot fire for P1 */
    keybindings['w'] = "+forward";
    event(-1, 'w', true); /* unassigned keyboard cannot move P1 */
    assert(commands == before);
    keybindings[K_F12] = "screenshot";
    event(-1, K_F12, true); /* screenshots still work with a pad host */
    event(-1, K_F12, true);
    event(-1, K_F12, false);
    assert(commands == before + 1 && strstr(command_text, "screenshot\n"));
    keybindings[K_F12] = "+attack";
    event(-1, K_F12, true);
    event(-1, K_F12, false);
    assert(commands == before + 1);

    keybindings[K_BTN_SOUTH] = "+moveup";
    event(0, K_BTN_SOUTH, true);
    primary.menu_open = true;
    event(0, K_BTN_SOUTH, false);
    assert(!keydown[K_BTN_SOUTH] && strstr(command_text, "-moveup"));
    primary.menu_open = false;
    Key_MarkAllUp();

    /* The primary controller is chosen by assignment, not registry index 0. */
    primary.device_index = 3;
    before = commands;
    event(1, K_BTN_NORTH, true);
    assert(commands == before + 2); /* command plus trailing newline */
    event(0, K_BTN_NORTH, true);
    assert(commands == before + 2);
}

static void test_lobby_confirm_boundary(void)
{
    int before;
    session = lobby = false;
    cls.key_dest = key_menu;
    Key_MarkAllUp();
    event(0, K_BTN_SOUTH, true); /* ordinary menu confirm opens the lobby */
    assert(keydown[K_BTN_SOUTH]);
    lobby = true;
    event(1, K_BTN_SOUTH, true); /* another player's independent held confirm */
    event(0, K_BTN_SOUTH, false);
    assert(!keydown[K_BTN_SOUTH]);
    before = menu_events[2];
    event(1, K_BTN_SOUTH, true);
    assert(menu_events[2] == before); /* other pad's held repeat stays owned */
    lobby = false; /* cancel returns to ordinary menu handling */
    before = menu_events[1];
    event(0, K_BTN_SOUTH, true);
    assert(menu_events[1] == before + 1); /* first new press is accepted */
    event(0, K_BTN_SOUTH, false);
    event(1, K_BTN_SOUTH, false);
    Key_MarkAllUp();
}

static void test_registry(void)
{
    int old[4] = {10, 20, 30, 40}, devices[4] = {20, 30, 40, 50}, slots[4];
    IN_MapControllerSlots(old, devices, 4, slots);
    assert(slots[0] == 1 && slots[1] == 2 && slots[2] == 3 && slots[3] == 0);
    devices[0] = 50; devices[1] = 20;
    IN_MapControllerSlots(old, devices, 2, slots);
    assert(slots[0] == 0 && slots[1] == 1); /* newcomer cannot take survivor's index */
    devices[0] = 40;
    IN_MapControllerSlots(old, devices, 1, slots);
    assert(slots[0] == 3); /* last connected pad remains pad 4 */
}

static void test_input_source(void)
{
    session = lobby = false;
    cls.key_dest = key_game;
    cls.state = ca_active;
    Key_MarkAllUp();
    keybindings[K_TRIG_RIGHT] = "+attack";
    event(0, K_TRIG_RIGHT, true);
    assert(Key_UsingGamepad());
    event(-1, 'w', true);
    assert(!Key_UsingGamepad());
    event(0, K_TRIG_RIGHT, false); /* release cannot steal mouse/keyboard mode */
    assert(!Key_UsingGamepad());
    Key_SetInputGamepad(2); /* analog motion on primary pad 3 */
    assert(Key_UsingGamepad());
    Key_ClearGamepadStates(1);
    assert(Key_UsingGamepad());
    Key_ClearGamepadStates(2);
    assert(!Key_UsingGamepad());
}

static void test_quartermaster_controls(void)
{
    session = true;
    primary.device_index = 2;
    cls.state = ca_active;
    cls.key_dest = key_game;
    cl.frame.playerstate.stats[STAT_LAYOUTS] = LAYOUT_QUARTERMASTER;
    Key_MarkAllUp();
    command_text[0] = '\0';

    event(0, K_BTN_SOUTH, true);
    assert(command_text[0] == '\0');
    event(0, K_BTN_SOUTH, false);
    shop_visible = true;
    command_text[0] = '\0';
    event(0, K_TRIG_LEFT, true);
    event(0, K_SHOULDER_LEFT, true);
    event(0, K_SHOULDER_RIGHT, true);
    event(0, K_BTN_SOUTH, true);
    event(0, K_BTN_SOUTH, true);
    event(0, K_TRIG_RIGHT, true);
    assert(!strcmp(command_text, "cmd qm_nav prev\ncmd qm_nav prev\ncmd qm_nav next\n"
        "cmd qm_nav select\ncmd qm_nav select\n"));
    assert(!strcmp(Key_QuartermasterCommand(K_DPAD_LEFT, true, LAYOUT_QUARTERMASTER, ""), "qm_nav prev"));
    short collection = (short)(LAYOUT_QUARTERMASTER | LAYOUT_COLLECTION);
    assert(!strcmp(Key_QuartermasterCommand(K_DPAD_LEFT, true, collection, ""), "qm_nav left"));
    assert(!strcmp(Key_QuartermasterCommand(K_RIGHTARROW, false, collection, ""), "qm_nav right"));
    assert(!strcmp(Key_QuartermasterCommand(K_BTN_WEST, true, collection, ""), "qm_nav browse"));
    assert(!strcmp(Key_QuartermasterCommand(K_BTN_NORTH, true, collection, ""), "qm_nav bags"));
    assert(!strcmp(Key_QuartermasterCommand('g', false, collection, ""), "qm_nav armory"));
    assert(!strcmp(Key_QuartermasterCommand(K_TRIG_LEFT, true, collection, ""), "qm_nav armory"));
    assert(!strcmp(Key_QuartermasterCommand('r', false, collection, ""), "qm_nav series"));
    assert(!strcmp(Key_QuartermasterCommand('v', false, collection, ""), "qm_nav style"));
    assert(!Key_QuartermasterCommand('r', false, LAYOUT_QUARTERMASTER, ""));
    assert(!Key_QuartermasterCommand('v', false, LAYOUT_QUARTERMASTER, ""));
    assert(!Key_QuartermasterCommand(K_STICK_LEFT, true, LAYOUT_QUARTERMASTER, ""));
    assert(!Key_QuartermasterCommand(K_STICK_RIGHT, true, LAYOUT_QUARTERMASTER, ""));
    const char *bags = "quartermaster qmbags 1 ";
    const char *tab = "quartermaster qmbagtab xv 16 ";
    assert(!strcmp(Key_QuartermasterCommand(K_ESCAPE, false, collection, bags), "qm_nav back"));
    assert(!strcmp(Key_QuartermasterCommand(K_BTN_EAST, true, collection, bags), "qm_nav back"));
    assert(!Key_QuartermasterCommand(K_ESCAPE, false, collection, tab));
    assert(!strcmp(Key_QuartermasterCommand(K_ESCAPE, false, collection | LAYOUT_RESPAWN_SHOP, tab), "qm_nav close"));
    assert(!strcmp(Key_QuartermasterCommand(K_BTN_EAST, true, collection | LAYOUT_LOCAL_SHOP, bags), "qm_nav back"));
    cl.frame.playerstate.stats[STAT_LAYOUTS] = collection;
    command_text[0] = '\0';
    event(0, K_STICK_LEFT, true);
    event(0, K_STICK_LEFT, false);
    event(0, K_STICK_RIGHT, true);
    event(0, K_STICK_RIGHT, false);
    assert(!strcmp(command_text, "cmd qm_nav style\ncmd qm_nav series\n"));
    assert(!strcmp(Key_QuartermasterCommand('c', false, collection, ""), "qm_nav browse"));
    assert(!strcmp(Key_QuartermasterCommand('b', false, collection, ""), "qm_nav bags"));
    assert(!strcmp(Key_QuartermasterCommand('6', false, collection, ""), "qm_nav 6"));
    assert(!Key_QuartermasterCommand('b', false, LAYOUT_QUARTERMASTER, ""));
    assert(!strcmp(Key_QuartermasterCommand('3', false, LAYOUT_QUARTERMASTER, ""), "qm_nav 3"));
    assert(!strcmp(Key_QuartermasterCommand('4', false, LAYOUT_QUARTERMASTER, ""), "qm_nav 4"));
    assert(!strcmp(Key_QuartermasterCommand('5', false, LAYOUT_QUARTERMASTER, ""), "qm_nav 5"));
    assert(!strcmp(Key_QuartermasterCommand('6', false, LAYOUT_QUARTERMASTER, ""), "qm_nav 6"));
    assert(!strcmp(Key_QuartermasterCommand('7', false, collection, ""), "qm_nav 7"));
    assert(!strcmp(Key_QuartermasterCommand(K_ENTER, false, LAYOUT_QUARTERMASTER, ""), "qm_nav select"));
}

static void test_respawn_shop_controls(void)
{
    session = lobby = shop_visible = false;
    cls.state = ca_active;
    cls.key_dest = key_game;
    Key_MarkAllUp();
    command_text[0] = 0;
    int base = LAYOUT_QUARTERMASTER | LAYOUT_LOCAL_SHOP;
    assert(!strcmp(Key_QuartermasterCommand(K_ENTER, false, base, ""), "qm_nav select"));
    assert(!strcmp(Key_QuartermasterCommand(K_ESCAPE, false, base, ""), "qm_nav close"));
    assert(!strcmp(Key_QuartermasterCommand(K_BTN_SOUTH, true, base, ""), "qm_nav select"));
    assert(!strcmp(Key_QuartermasterCommand(K_BTN_EAST, true, base, ""), "qm_nav close"));
    int live = LAYOUT_DEATHMATCH | LAYOUT_LOCAL_SHOP;
    assert(!strcmp(Key_QuartermasterCommand(K_ENTER, false, live, ""), "qm_nav open"));
    assert(!Key_QuartermasterCommand(K_BTN_START, true, live, "")); /* Preserve the pause menu. */
    assert(!Key_QuartermasterCommand(K_ESCAPE, true, live, ""));
    assert(!strcmp(Key_QuartermasterCommand(K_BTN_START, true, live | LAYOUT_QUARTERMASTER, ""), "qm_nav close"));
    int layouts = LAYOUT_DEATHMATCH | LAYOUT_RESPAWN_SHOP;
    cl.frame.playerstate.stats[STAT_LAYOUTS] = layouts | 1;
    assert(!Key_UseGamepadEscape(K_BTN_START, true, 0));
    event(0, K_BTN_START, true);
    event(0, K_BTN_START, false);
    event(-1, K_ENTER, true);
    cl.frame.playerstate.stats[STAT_LAYOUTS] = layouts | LAYOUT_QUARTERMASTER;
    event(-1, K_ENTER, true); /* Holding the opener must not buy anything. */
    event(-1, K_ENTER, false);
    assert(!strcmp(command_text, "cmd qm_nav open\ncmd qm_nav open\n"));
    command_text[0] = 0;
    event(-1, K_ENTER, true);
    event(-1, K_ENTER, false);
    event(0, K_TRIG_RIGHT, true);
    event(-1, K_ESCAPE, true);
    event(0, K_BTN_START, true);
    assert(!strcmp(command_text, "cmd qm_nav select\ncmd qm_nav select\ncmd qm_nav close\ncmd qm_nav spawn\n"));
    cl.frame.playerstate.stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH;
    assert(Key_UseGamepadEscape(K_BTN_START, true, 0));
    assert(!Key_QuartermasterCommand(K_ENTER, false, LAYOUT_DEATHMATCH, ""));
    Key_MarkAllUp();
}

static void test_ultimate_chord(void)
{
    session = lobby = false;
    cls.key_dest = key_game;
    cls.state = ca_active;
    cl.frame.playerstate.stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH;
    keybindings['q'] = "ultimate";
    keybindings[K_SHOULDER_LEFT] = "+moveleft";
    keybindings[K_SHOULDER_RIGHT] = "+moveright";
    Key_MarkAllUp();
    command_text[0] = '\0';
    Key_SetInputGamepad(-1);
    assert(!strcmp(CL_UltimateHint(-1), "Q"));
    event(0, K_SHOULDER_LEFT, true);
    assert(!strcmp(CL_UltimateHint(-1), "Y"));
    primary.device_index = 2;
    assert(!strcmp(CL_UltimateHint(0), "X"));
    event(0, K_SHOULDER_RIGHT, true);
    assert(!strstr(command_text, "ultimate")); /* no handheld profile */
    Key_MarkAllUp();
    gamebird = true;
    command_text[0] = '\0';
    event(0, K_SHOULDER_LEFT, true);
    assert(!strcmp(CL_UltimateHint(-1), "L+R"));
    event(1, K_SHOULDER_RIGHT, true);
    assert(!strstr(command_text, "ultimate")); /* two different pads */
    event(1, K_SHOULDER_RIGHT, false);
    event(0, K_SHOULDER_RIGHT, true);
    assert(strstr(command_text, "ultimate\n"));
    command_text[0] = '\0';
    event(0, K_SHOULDER_RIGHT, true);
    assert(!command_text[0]); /* no repeat */
    event(0, K_SHOULDER_LEFT, false);
    event(0, K_SHOULDER_LEFT, true);
    assert(strstr(command_text, "ultimate\n"));
    Key_MarkAllUp();
    command_text[0] = '\0';
    cl.frame.playerstate.stats[STAT_LAYOUTS] = LAYOUT_QUARTERMASTER;
    event(0, K_SHOULDER_LEFT, true);
    event(0, K_SHOULDER_RIGHT, true);
    assert(!strcmp(command_text, "cmd qm_nav prev\ncmd qm_nav next\n"));
    Key_MarkAllUp();
    gamebird = false;
}

static void test_primary_profile_binding(void)
{
    session = true;
    primary.device_index = 2;
    profile_override = true;
    cls.key_dest = key_game;
    cl.frame.playerstate.stats[STAT_LAYOUTS] = 0;
    keybindings[K_BTN_WEST] = "+use";
    Key_MarkAllUp();
    command_text[0] = '\0';
    event(1, K_BTN_WEST, true);
    event(1, K_BTN_WEST, false);
    assert(!command_text[0]);
    event(0, K_BTN_WEST, true);
    cls.key_dest = key_console;
    event(0, K_BTN_WEST, false);
    assert(strstr(command_text, "+attack ") && strstr(command_text, "-attack "));
    assert(!strstr(command_text, "use"));
    profile_override = false;
}

int main(void)
{
    cls.key_dest = key_menu;
    event(3, K_BTN_SOUTH, true);
    event(3, K_BTN_SOUTH, false);
    assert(!strcmp(Key_KeynumToString_Joy(K_BTN_WEST, -1), "North"));
    event(2, K_BTN_SOUTH, true);
    event(2, K_BTN_SOUTH, false);
    assert(!strcmp(Key_KeynumToString_Joy(K_BTN_WEST, -1), "X"));
    memset(menu_events, 0, sizeof(menu_events));
    test_lobby();
    test_lobby_confirm_boundary();
    test_session();
    test_registry();
    test_input_source();
    test_quartermaster_controls();
    test_respawn_shop_controls();
    test_ultimate_chord();
    test_primary_profile_binding();
    puts("gamepad event isolation, launch shortcut, releases, ownership and hotplug slots passed");
    return 0;
}
