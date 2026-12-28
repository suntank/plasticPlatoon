/* Exercise the production input path with deterministic frame/key timing. */
#include "../../src/client/cl_input.c"
#include <assert.h>

client_static_t cls;
client_state_t cl;
int sys_frame_time;
int anykeydown;

static char key_arg[24], time_arg[24];
static char commands[1024];
static float joy_yaw = 160.0f;
static float joy_pitch = 120.0f;
static cvar_t forward_speed, side_speed, up_speed, yaw_speed, pitch_speed;
static cvar_t run, angle_speed, center_time;
static cvar_t ads_toggle_setting, zoom_sensitivity, scope_sensitivity, fov_setting, autolevel, autolevel_time;
static cvar_t lightlevel = {.value = 128};
cvar_t *fov;
cvar_t *cl_lightlevel = &lightlevel;

char *Cmd_Argv(int index)
{
    return index == 1 ? key_arg : index == 2 ? time_arg : "";
}

float Cvar_VariableValue(const char *name)
{
    if (!strcmp(name, "scr_gamebird_hud")) return 1;
    if (!strcmp(name, "joy_yawspeed")) return joy_yaw;
    assert(!strcmp(name, "joy_pitchspeed"));
    return joy_pitch;
}

void CL_FirePredict_Press(void)
{
}

void Cbuf_AddText(char *text)
{
    assert(strlen(commands) + strlen(text) < sizeof(commands));
    strcat(commands, text);
}

void Com_Printf(const char *fmt, ...) {}

qboolean CL_IsKnifeEquipped(const player_state_t *ps) { return false; }
/* The zoom on screen; the playerstate holds the player's plain fov. */
static float scoped_fov;
float CL_ScopedFov(void) { return scoped_fov > 0 ? scoped_fov : cl.frame.playerstate.fov; }
float CL_PlainFov(void) { return cl.frame.playerstate.fov; }
qboolean CL_ScopeAvailable(void) { return false; }
void CL_ScopeStep(int direction) { (void)direction; }
void Cmd_ForwardToServer(void) {}
qboolean Key_UsingGamepad(void) { return false; }
void SCR_QuartermasterInput(int slot, const player_state_t *ps, usercmd_t *cmd) {}

qboolean SS_IsSessionActive(void) { return false; }
ss_local_player_t *SS_GetSlot(int index) { (void)index; return NULL; }
float SS_ProfileLookScale(const ss_local_player_t *slot) { (void)slot; return 1; }
float SS_ProfilePitchFactor(const ss_local_player_t *slot, float default_pitch)
{
    (void)slot;
    (void)default_pitch;
    return 1;
}

static void key(void (*handler)(void), int number)
{
    snprintf(key_arg, sizeof(key_arg), "%d", number);
    snprintf(time_arg, sizeof(time_arg), "%d", sys_frame_time);
    handler();
}

static usercmd_t frame(void)
{
    usercmd_t cmd;
    vec3_t before;
    VectorCopy(cl.viewangles, before);
    sys_frame_time += 100;
    frame_msec = 100;
    cls.nframetime = 0.1f;
    CL_BaseMove(&cmd);
    qboolean manual_pitch = fabsf(cl.viewangles[PITCH] - before[PITCH]) > 0.0001f;
    vec3_t before_devices;
    VectorCopy(cl.viewangles, before_devices);
    CL_UpdateLadderAim(&cmd, before_devices);
    CL_UpdateGameBirdLevel(manual_pitch);
    return cmd;
}

static usercmd_t command_frame(void)
{
    usercmd_t *cmd = &cl.cmds[cls.netchan.outgoing_sequence & (CMD_BACKUP - 1)];
    *cmd = frame();
    CL_FinalizeCmd();
    return *cmd;
}

static void reset(void)
{
    CL_ClearGameBirdInput();
    memset(&cl_ladder_aim, 0, sizeof(cl_ladder_aim));
    memset(&cl, 0, sizeof(cl));
    memset(&cls, 0, sizeof(cls));
    memset(&in_ads, 0, sizeof(in_ads));
    memset(&in_up, 0, sizeof(in_up));
    memset(&in_down, 0, sizeof(in_down));
    memset(&in_forward, 0, sizeof(in_forward));
    commands[0] = '\0';
    sys_frame_time = 1000;
    joy_yaw = 160.0f;
    joy_pitch = 120.0f;
    forward_speed.value = side_speed.value = up_speed.value = 200;
    yaw_speed.value = 110;
    pitch_speed.value = 150;
    run.value = 0;
    angle_speed.value = 1.5f;
    center_time.value = 0;
    zoom_sensitivity.value = scope_sensitivity.value = 1.0f;
    fov_setting.value = 90.0f;
    autolevel.value = 0;
    autolevel_time.value = 0.25f;
    cl_forwardspeed = &forward_speed;
    cl_sidespeed = &side_speed;
    cl_upspeed = &up_speed;
    cl_yawspeed = &yaw_speed;
    cl_pitchspeed = &pitch_speed;
    cl_run = &run;
    cl_anglespeedkey = &angle_speed;
    cl_centertime = &center_time;
    cl_ads_toggle = NULL; /* held, unless a test turns the toggle on */
    ads_latched = false;
    in_ads = (kbutton_t){0};
    cl_zoom_sensitivity = &zoom_sensitivity;
    cl_scope_sensitivity = &scope_sensitivity;
    fov = &fov_setting;
    cl_gamebird_autolevel = &autolevel;
    cl_gamebird_autolevel_time = &autolevel_time;
    cls.state = ca_active;
    cls.key_dest = key_game;
}

static void test_ultimate(void)
{
    reset();
    IN_Ultimate();
    assert(cls.forcePacket);
    assert(command_frame().buttons == BUTTON_ULTIMATE);
    assert(!(command_frame().buttons & BUTTON_ULTIMATE));
    IN_Ultimate();
    CL_ReleasePrimaryMenuInput();
    assert(!(command_frame().buttons & BUTTON_ULTIMATE));
}

static void test_throwable_chord(void)
{
    reset();
    key(IN_GameBirdGrenadeDown, 121);
    key(IN_GameBirdModifierDown, 120);
    key(IN_GameBirdGrenadeDown, 121);
    assert(!strcmp(commands, "quickgrenade\n"));

    key(IN_GameBirdGrenadeUp, 121);
    key(IN_GameBirdGrenadeDown, 121);
    key(IN_GameBirdModifierUp, 120);
    key(IN_GameBirdGrenadeDown, 121);
    assert(!strcmp(commands, "quickgrenade\ncyclegrenade\n"));

    CL_ReleaseGameBirdKeys();
    key(IN_GameBirdGrenadeDown, 121);
    assert(!strcmp(commands, "quickgrenade\ncyclegrenade\nquickgrenade\n"));
}

static void test_modifier_use(void)
{
    usercmd_t cmd;
    reset();
    cl.frame.playerstate.stats[STAT_LAYOUTS] = LAYOUT_LADDER_GRAB;
    key(IN_GameBirdModifierDown, 120);
    key(IN_GameBirdModifierUp, 120);
    cmd = command_frame();
    assert((cmd.buttons & BUTTON_USE) && cmd.upmove == 0);
    assert(!(command_frame().buttons & BUTTON_USE));

    cl.frame.playerstate.stats[STAT_LAYOUTS] = 0;
    cl.frame.playerstate.pmove.pm_flags = PMF_ON_LADDER;
    key(IN_GameBirdModifierDown, 120);
    assert(command_frame().buttons & BUTTON_USE);
    assert(command_frame().buttons & BUTTON_USE);
    key(IN_GameBirdModifierUp, 120);
    assert(!(command_frame().buttons & BUTTON_USE));
    key(IN_UpDown, 130);
    cmd = command_frame();
    assert(!(cmd.buttons & BUTTON_USE) && cmd.upmove > 0);

    reset();
    cl.frame.playerstate.stats[STAT_DM_PERKS] = 1 << PERK_GRAPPLING_HOOK;
    key(IN_GameBirdModifierDown, 120);
    key(IN_GameBirdRightDown, 103);
    assert(!(command_frame().buttons & BUTTON_USE));
    key(IN_GameBirdRightUp, 103);
    key(IN_UpDown, 130);
    cmd = command_frame();
    assert((cmd.buttons & BUTTON_USE) && cmd.upmove == 0);

    /* A modifier shortcut must not start a Climbing Claw windup. */
    for (int tentacles = 0; tentacles <= 1; ++tentacles)
    {
        reset();
        cl.frame.playerstate.stats[STAT_MATCH_MODE] = MATCH_ZOMBIES;
        assert(!CL_HasGrapple(&cl.frame.playerstate));
        cl.frame.playerstate.stats[STAT_OBJECTIVE_A + 1] = 1;
        cl.frame.playerstate.stats[STAT_DM_PERKS] = tentacles << MUT_TENTACLES;
        assert(CL_HasGrapple(&cl.frame.playerstate));
        cl.frame.playerstate.stats[STAT_DM_ULTIMATE] = ZULT_MONSTROSITY;
        cl.frame.playerstate.stats[STAT_DM_CHARGE] = -60;
        assert(!CL_HasGrapple(&cl.frame.playerstate));
        cl.frame.playerstate.stats[STAT_DM_CHARGE] = 100;
        assert(CL_HasGrapple(&cl.frame.playerstate));
        key(IN_GameBirdModifierDown, 120);
        assert(!(command_frame().buttons & BUTTON_USE));
        key(IN_UpDown, 130);
        cmd = command_frame();
        assert((cmd.buttons & BUTTON_USE) && cmd.upmove == 0);
    }

    reset();
    cl.frame.playerstate.pmove.pm_type = PM_VEHICLE;
    key(IN_GameBirdModifierDown, 120);
    assert(!(command_frame().buttons & BUTTON_USE));
    key(IN_UpDown, 130);
    cmd = command_frame();
    assert((cmd.buttons & BUTTON_USE) && cmd.upmove == 0);

    reset();
    cl.frame.playerstate.stats[STAT_LAYOUTS] = LAYOUT_HELICOPTER_PILOT;
    cl.frame.playerstate.pmove.pm_type = PM_FREEZE;
    cl.viewangles[PITCH] = 90;
    CL_ClampPitch();
    assert(cl.viewangles[PITCH] == PP_HELICOPTER_PITCH_LIMIT);
    key(IN_GameBirdModifierDown, 120);
    key(IN_AttackDown, 140);
    cmd = command_frame();
    assert((cmd.buttons & (BUTTON_ADS | BUTTON_ATTACK | BUTTON_USE)) == BUTTON_ADS);
    key(IN_AttackUp, 140);
}

static void test_movement_and_aim(void)
{
    usercmd_t cmd;
    float yaw, pitch;

    reset();
    run.value = 1;
    key(IN_GameBirdUpDown, 100);
    assert(frame().forwardmove == 400);
    cl.frame.playerstate.pmove.pm_type = PM_VEHICLE;
    assert(frame().forwardmove == 200);
    cl.frame.playerstate.stats[STAT_LAYOUTS] = LAYOUT_JEEP_DRIVER;
    assert(frame().forwardmove == 400);

    reset();
    key(IN_GameBirdUpDown, 100);
    key(IN_GameBirdLeftDown, 102);
    cmd = frame();
    assert(cmd.forwardmove > 0 && cmd.sidemove == 0);
    assert(fabsf(cl.viewangles[YAW] - 11.0f) < 0.001f && cl.viewangles[PITCH] == 0);

    /* Apply a lower sensitivity preset while the D-pad remains held. */
    joy_yaw = 80.0f;
    joy_pitch = 50.0f;
    yaw = cl.viewangles[YAW];
    cmd = frame();
    assert(cmd.forwardmove > 0 && cl.viewangles[PITCH] == 0);
    assert(fabsf((cl.viewangles[YAW] - yaw) - 5.5f) < 0.001f);

    /* Changing ADS with Up still held changes its action immediately. */
    key(IN_ADSDown, 110);
    yaw = cl.viewangles[YAW];
    cmd = frame();
    assert(cmd.forwardmove == 0 && fabsf(cl.viewangles[PITCH] + 5.0f) < 0.001f);
    assert(fabsf((cl.viewangles[YAW] - yaw) - 5.5f) < 0.001f);
    pitch = cl.viewangles[PITCH];
    joy_pitch = -50.0f;
    cmd = frame();
    assert(cmd.forwardmove == 0 && cl.viewangles[PITCH] > pitch);

    key(IN_ADSUp, 110);
    pitch = cl.viewangles[PITCH];
    cmd = frame();
    assert(cmd.forwardmove > 0 && cl.viewangles[PITCH] == pitch);
    key(IN_GameBirdUpUp, 100);
    key(IN_GameBirdLeftUp, 102);
    yaw = cl.viewangles[YAW];
    cmd = frame();
    assert(cmd.forwardmove == 0 && cl.viewangles[YAW] == yaw);

    reset();
    key(IN_GameBirdDownDown, 101);
    key(IN_GameBirdRightDown, 103);
    cmd = frame();
    assert(cmd.forwardmove < 0 && cl.viewangles[YAW] < 0);
    key(IN_ADSDown, 110);
    cmd = frame();
    assert(cmd.forwardmove == 0 && cl.viewangles[PITCH] > 0);
    pitch = cl.viewangles[PITCH];
    joy_pitch = -120;
    cmd = frame();
    assert(cmd.forwardmove == 0 && cl.viewangles[PITCH] < pitch);
    key(IN_GameBirdDownUp, 101);
    key(IN_GameBirdRightUp, 103);
    pitch = cl.viewangles[PITCH];
    yaw = cl.viewangles[YAW];
    cmd = frame();
    assert(cmd.forwardmove == 0 && cl.viewangles[PITCH] == pitch);
    assert(cl.viewangles[YAW] == yaw);
}

static void test_modifier_and_crouch(void)
{
    usercmd_t cmd;
    float yaw, pitch;

    reset();
    key(IN_GameBirdModifierDown, 120);
    key(IN_GameBirdUpDown, 100);
    assert(!strcmp(commands, "help\n"));
    key(IN_GameBirdUpDown, 100);
    assert(!strcmp(commands, "help\n"));
    key(IN_GameBirdUpUp, 100);
    key(IN_GameBirdUpDown, 100);
    assert(!strcmp(commands, "help\nhelp\n"));
    key(IN_GameBirdUpUp, 100);
    commands[0] = '\0';
    key(IN_GameBirdLeftDown, 102);
    key(IN_GameBirdRightDown, 103);
    cmd = frame();
    assert(strstr(commands, "weapprev\n") && strstr(commands, "weapnext\n"));
    assert(cmd.forwardmove == 0 && cmd.sidemove == 0);
    assert(cl.viewangles[YAW] == 0 && cl.viewangles[PITCH] == 0);
    /* Neither a repeat nor a held direction repeatedly changes weapons. */
    commands[0] = '\0';
    key(IN_GameBirdLeftDown, 102);
    key(IN_GameBirdRightDown, 103);
    frame();
    assert(commands[0] == '\0');
    key(IN_GameBirdLeftUp, 102);
    key(IN_GameBirdRightUp, 103);

    key(IN_GameBirdDownDown, 101);
    cmd = frame();
    assert(gb_crouched && cmd.upmove < 0 && cmd.forwardmove == 0);
    key(IN_GameBirdDownDown, 101);
    frame();
    assert(gb_crouched);
    key(IN_GameBirdDownUp, 101);
    key(IN_GameBirdModifierUp, 120);
    cmd = frame();
    assert(gb_crouched && cmd.upmove < 0);

    key(IN_UpDown, 130);
    cmd = frame();
    assert(!gb_crouched && cmd.upmove > 0);
    key(IN_UpUp, 130);
    cmd = frame();
    assert(cmd.upmove == 0);

    key(IN_GameBirdModifierDown, 120);
    key(IN_GameBirdDownDown, 101);
    frame();
    key(IN_GameBirdDownUp, 101);
    assert(gb_crouched);
    key(IN_GameBirdDownDown, 101);
    frame();
    assert(!gb_crouched);
    key(IN_GameBirdDownUp, 101);

    /* ADS + modifier uses weapon/crouch actions, without moving the view. */
    key(IN_ADSDown, 110);
    key(IN_GameBirdUpDown, 100);
    key(IN_GameBirdRightDown, 103);
    yaw = cl.viewangles[YAW];
    pitch = cl.viewangles[PITCH];
    cmd = frame();
    assert(cmd.forwardmove == 0 && cl.viewangles[YAW] == yaw);
    assert(cl.viewangles[PITCH] == pitch);
    key(IN_GameBirdModifierUp, 120);
    cmd = frame();
    assert(cmd.forwardmove == 0 && cl.viewangles[YAW] < yaw);
    assert(cl.viewangles[PITCH] < pitch);
    key(IN_GameBirdUpUp, 100);
    key(IN_GameBirdRightUp, 103);
    yaw = cl.viewangles[YAW];
    pitch = cl.viewangles[PITCH];
    frame();
    assert(cl.viewangles[YAW] == yaw && cl.viewangles[PITCH] == pitch);
}

static void test_held_direction_and_reset(void)
{
    usercmd_t cmd;

    reset();
    key(IN_GameBirdDownDown, 101);
    frame();
    key(IN_GameBirdModifierDown, 120);
    cmd = frame();
    assert(!gb_crouched && cmd.forwardmove == 0);
    /* A direction held before the modifier does not trigger a toggle. */
    key(IN_GameBirdModifierUp, 120);
    cmd = frame();
    assert(!gb_crouched && cmd.forwardmove < 0);
    key(IN_GameBirdDownUp, 101);

    key(IN_GameBirdModifierDown, 120);
    key(IN_GameBirdDownDown, 101);
    frame();
    assert(gb_crouched);
    CL_ReleaseGameBirdKeys();
    cmd = frame();
    assert(gb_crouched && cmd.forwardmove == 0 && cmd.upmove < 0);
    assert(!(in_gb_modifier.state & 1));
    /* Pausing/options release the held controls, retaining the crouch toggle. */
    CL_ClearGameBirdInput();
    cmd = frame();
    assert(!gb_crouched && cmd.forwardmove == 0 && cmd.upmove == 0);
    assert(!(in_gb_modifier.state & 1));
    /* Late releases after a level reset are harmless. */
    key(IN_GameBirdDownUp, 101);
    key(IN_GameBirdModifierUp, 120);
    cmd = frame();
    assert(cmd.forwardmove == 0 && cmd.upmove == 0);
}

static void test_death_and_keyboard(void)
{
    usercmd_t cmd;

    reset();
    key(IN_GameBirdModifierDown, 120);
    key(IN_GameBirdDownDown, 101);
    frame();
    assert(gb_crouched);
    cl.frame.playerstate.pmove.pm_type = PM_DEAD;
    cmd = frame();
    assert(!gb_crouched && cmd.upmove == 0);
    cl.frame.playerstate.pmove.pm_type = PM_NORMAL;
    cmd = frame();
    assert(!gb_crouched && cmd.upmove == 0);

    reset();
    key(IN_ADSDown, 110);
    key(IN_ForwardDown, 140);
    cmd = frame();
    assert(cmd.forwardmove > 0 && cl.viewangles[PITCH] == 0);
    /* ADS only changes the handheld D-pad, preserving keyboard movement. */
    key(IN_GameBirdModifierDown, 120);
    cmd = frame();
    assert(cmd.forwardmove > 0 && cl.viewangles[PITCH] == 0);
    key(IN_ForwardUp, 140);
    cmd = frame();
    assert(cmd.forwardmove == 0);
}

static void test_ads_slowdown_and_linear_return(void)
{
    float normal_yaw, before_yaw, pitched;
    vec3_t before = {20, 350, 0}, angles = {30, 370, 0};
    reset();
    key(IN_GameBirdLeftDown, 102);
    frame();
    normal_yaw = cl.viewangles[YAW];
    key(IN_ADSDown, 110);
    frame();
    /* Held before the client's zoom has started: the view is not magnified yet. */
    assert(fabsf((cl.viewangles[YAW] - normal_yaw) - normal_yaw) < 0.001f);
    normal_yaw = cl.viewangles[YAW] - normal_yaw;
    cl.frame.playerstate.fov = 90;
    scoped_fov = 45;
    before_yaw = cl.viewangles[YAW];
    frame();
    assert(fabsf((cl.viewangles[YAW] - before_yaw) - normal_yaw * tanf(22.5f * M_PI / 180)) < 0.001f);
    key(IN_GameBirdUpDown, 100);
    frame();
    assert(fabsf(cl.viewangles[PITCH] + 12 * tanf(22.5f * M_PI / 180)) < 0.001f);
    /* The backend's boundary scales mouse/stick/gyro deltas, including yaw
     * crossing 360 degrees, while preserving the angle before input. */
    cl.frame.playerstate.fov = 90;
    scoped_fov = 45;
    scope_sensitivity.value = 0.25f; /* not a scope: no effect at 2.4x */
    PP_ScaleADSLook(before, angles, CL_ADSLookScale());
    assert(fabsf(angles[PITCH] - (20 + 10 * tanf(22.5f * M_PI / 180))) < 0.001f);
    assert(fabsf(angles[YAW] - (350 + 20 * tanf(22.5f * M_PI / 180))) < 0.001f);
    scope_sensitivity.value = 1.0f;

    reset();
    autolevel.value = 1;
    cl.viewangles[PITCH] = 30;
    key(IN_ADSDown, 110);
    frame();
    key(IN_ADSUp, 110);
    frame();
    assert(fabsf(cl.viewangles[PITCH] - 18) < 0.001f);
    frame();
    assert(fabsf(cl.viewangles[PITCH] - 6) < 0.001f);
    frame();
    assert(fabsf(cl.viewangles[PITCH]) < 0.001f && !gb_autolevel.active);

    /* Level is relative to the server's delta angle, not local pitch zero. */
    cl.frame.playerstate.pmove.delta_angles[PITCH] = ANGLE2SHORT(20);
    cl.viewangles[PITCH] = 10;
    key(IN_ADSDown, 110); frame();
    key(IN_ADSUp, 110); frame(); frame(); frame();
    assert(fabsf(cl.viewangles[PITCH] + SHORT2ANGLE(cl.frame.playerstate.pmove.delta_angles[PITCH])) < 0.001f);

    cl.frame.playerstate.pmove.delta_angles[PITCH] = 0;
    cl.viewangles[PITCH] = -30;
    key(IN_ADSDown, 110); frame();
    key(IN_ADSUp, 110); frame();
    assert(cl.viewangles[PITCH] < 0 && cl.viewangles[PITCH] > -30);
    key(IN_LookdownDown, 141); frame();
    assert(!gb_autolevel.active);
    key(IN_LookdownUp, 141);
    pitched = cl.viewangles[PITCH]; frame();
    assert(cl.viewangles[PITCH] == pitched);

    cl.viewangles[PITCH] = 30;
    key(IN_ADSDown, 110); frame();
    key(IN_ADSUp, 110); frame();
    key(IN_ADSDown, 110); frame();
    assert(!gb_autolevel.active);
    key(IN_ADSUp, 110);
    CL_ReleaseGameBirdKeys();
    pitched = cl.viewangles[PITCH]; frame();
    assert(cl.viewangles[PITCH] == pitched);

    /* Desktop is unchanged on release unless the handheld option is enabled. */
    reset();
    cl.viewangles[PITCH] = 30;
    key(IN_ADSDown, 110); frame();
    key(IN_ADSUp, 110); frame(); frame(); frame();
    assert(cl.viewangles[PITCH] == 30);
}

static void test_ladder_return(void)
{
    /* Holding Up past the top should keep moving and level from the climb. */
    reset();
    autolevel.value = 1;
    cl.predicted_pm_flags = PMF_ON_LADDER;
    cl.viewangles[YAW] = 35;
    key(IN_GameBirdUpDown, 100);
    for (int i = 0; i < 6; ++i) frame();
    assert(cl.viewangles[PITCH] == -60 && !gb_autolevel.active);
    cl.predicted_pm_flags = PMF_ON_GROUND;
    assert(frame().forwardmove > 0);
    assert(fabsf(cl.viewangles[PITCH] + 36) < 0.001f);
    frame(); frame();
    assert(cl.viewangles[PITCH] == 0 && cl.viewangles[YAW] == 35);
    key(IN_GameBirdUpUp, 100);

    /* Let go after looking down. The free crosshair offset is removed
     * before computing the spring, even with a server pitch offset. */
    cl.frame.playerstate.pmove.delta_angles[PITCH] = ANGLE2SHORT(15);
    float delta = SHORT2ANGLE(cl.frame.playerstate.pmove.delta_angles[PITCH]);
    cl.predicted_pm_flags = PMF_ON_LADDER;
    frame();
    cl.viewangles[PITCH] = 40 - delta;
    cl_ladder_aim.offset[PITCH] = 10;
    cl.predicted_pm_flags = 0;
    frame();
    assert(fabsf(cl.viewangles[PITCH] + delta - 18) < 0.001f);
    frame(); frame();
    assert(fabsf(cl.viewangles[PITCH] + delta) < 0.001f);

    /* A fresh look command on the exit frame wins over auto-centering. */
    reset();
    autolevel.value = 1;
    cl.predicted_pm_flags = PMF_ON_LADDER;
    cl.viewangles[PITCH] = 30;
    frame();
    cl.predicted_pm_flags = 0;
    key(IN_LookdownDown, 141); frame();
    key(IN_LookdownUp, 141);
    assert(!gb_autolevel.active && cl.viewangles[PITCH] > 30);

    reset();
    cl.predicted_pm_flags = PMF_ON_LADDER;
    cl.viewangles[PITCH] = -30;
    frame();
    cl.predicted_pm_flags = 0;
    frame(); frame(); frame();
    assert(cl.viewangles[PITCH] == -30);
    puts("Ladder exit: climb, free aim, manual override and disabled auto-level passed");
}

/* Same input, same on-screen distance: scale x magnification == multiplier. */
static void test_zoom_look_scale(void)
{
    static const float fovs[] = {80, 45, 22.5f, 11.25f, 5};
    const float sniper = tanf(11.25f * M_PI / 360);
    size_t i;

    assert(PP_ZoomLookScale(90, 90, 0.5f, 0.5f) == 1.0f);
    assert(PP_ZoomLookScale(100, 90, 0.5f, 0.5f) == 1.0f);
    assert(PP_ZoomLookScale(0, 90, 0.5f, 0.5f) == 1.0f);
    assert(PP_ZoomLookScale(NAN, 90, 0.5f, 0.5f) == 1.0f);
    for (i = 0; i < sizeof(fovs) / sizeof(fovs[0]); ++i)
    {
        float magnification = 1.0f / tanf(fovs[i] * M_PI / 360);
        assert(fabsf(PP_ZoomLookScale(fovs[i], 90, 1, 1) * magnification - 1) < 0.0001f);
    }
    /* Sights (2.4x) and the sniper scope (10.2x) take their own multiplier. */
    assert(fabsf(PP_ZoomLookScale(45, 90, 0.5f, 2) - 0.5f * tanf(22.5f * M_PI / 180)) < 0.0001f);
    assert(fabsf(PP_ZoomLookScale(11.25f, 90, 2, 0.5f) - 0.5f * sniper) < 0.0001f);
    /* The base is the player's fov as the game limits it (1..160, else 90). */
    assert(fabsf(PP_ZoomLookScale(60, 120, 1, 1) - tanf(30 * M_PI / 180) / tanf(60 * M_PI / 180)) < 0.0001f);
    assert(PP_ZoomLookScale(45, 0, 1, 1) == PP_ZoomLookScale(45, 90, 1, 1));
    assert(PP_ZoomLookScale(45, 200, 1, 1) == PP_ZoomLookScale(45, 160, 1, 1));
    /* Multipliers are limited to 0.1..3, and a broken value means matched. */
    assert(PP_ZoomLookScale(45, 90, 10, 1) == PP_ZoomLookScale(45, 90, 3, 1));
    assert(PP_ZoomLookScale(45, 90, 0, 1) == PP_ZoomLookScale(45, 90, 0.1f, 1));
    assert(PP_ZoomLookScale(45, 90, NAN, 1) == PP_ZoomLookScale(45, 90, 1, 1));
}

/* The aim key as a toggle (the default setting) or held. */
static void test_ads_toggle(void)
{
    reset();
    cl.frame.playerstate.gunindex = 7;
    cl.frame.playerstate.pmove.pm_type = PM_NORMAL;

    /* Held: down while the key is down, up with it. */
    key(IN_ADSDown, 110);
    assert(in_ads.state & 1);
    key(IN_ADSUp, 110);
    assert(!(in_ads.state & 1));

    /* Toggle: the press turns it on and the release leaves it on. */
    ads_toggle_setting.value = 1;
    cl_ads_toggle = &ads_toggle_setting;
    key(IN_ADSDown, 110);
    assert((in_ads.state & 1) && ads_latched);
    key(IN_ADSDown, 110); /* key repeat */
    assert(in_ads.state & 1);
    key(IN_ADSUp, 110);
    assert(in_ads.state & 1);
    frame();
    assert(in_ads.state & 1);
    /* The next press turns it off, and its release does not turn it on. */
    key(IN_ADSDown, 110);
    assert(!(in_ads.state & 1) && !ads_latched);
    key(IN_ADSUp, 110);
    assert(!(in_ads.state & 1));
    /* Either of two keys toggles it. */
    key(IN_ADSDown, 110);
    key(IN_ADSUp, 110);
    key(IN_ADSDown, 111);
    assert(!(in_ads.state & 1));
    key(IN_ADSUp, 111);

    /* It does not outlive the weapon, a menu, the vehicle or death. */
    key(IN_ADSDown, 110);
    key(IN_ADSUp, 110);
    cl.frame.playerstate.gunindex = 8;
    CL_ADSToggleCheck();
    assert(!(in_ads.state & 1) && !ads_latched);
    key(IN_ADSDown, 110);
    key(IN_ADSUp, 110);
    cls.key_dest = key_menu;
    CL_ADSToggleCheck();
    assert(!(in_ads.state & 1));
    cls.key_dest = key_game;
    key(IN_ADSDown, 110);
    key(IN_ADSUp, 110);
    cl.frame.playerstate.pmove.pm_type = PM_DEAD;
    CL_ADSToggleCheck();
    assert(!(in_ads.state & 1));
    cl.frame.playerstate.pmove.pm_type = PM_NORMAL;
    key(IN_ADSDown, 110);
    key(IN_ADSUp, 110);
    cl.frame.playerstate.pmove.pm_type = PM_VEHICLE;
    CL_ADSToggleCheck();
    assert(!(in_ads.state & 1));
    key(IN_ADSDown, 110);
    CL_ADSToggleCheck();
    assert((in_ads.state & 1) && !ads_latched);
    key(IN_ADSUp, 110);
    assert(!(in_ads.state & 1));
    cl.frame.playerstate.pmove.pm_type = PM_NORMAL;

    /* Turning the toggle off while aim is on leaves nothing stuck. */
    key(IN_ADSDown, 110);
    key(IN_ADSUp, 110);
    assert(in_ads.state & 1);
    ads_toggle_setting.value = 0;
    key(IN_ADSDown, 110);
    key(IN_ADSUp, 110);
    assert(!(in_ads.state & 1) && !ads_latched);
    cl_ads_toggle = NULL;
}

int main(void)
{
    test_ultimate();
    test_ads_toggle();
    test_zoom_look_scale();
    test_movement_and_aim();
    test_modifier_and_crouch();
    test_modifier_use();
    test_throwable_chord();
    test_held_direction_and_reset();
    test_death_and_keyboard();
    test_ads_slowdown_and_linear_return();
    test_ladder_return();
    puts("Game Bird movement, ADS inversion, modifier Use, throwable chord, crouch, jump and reset passed");
    return 0;
}
