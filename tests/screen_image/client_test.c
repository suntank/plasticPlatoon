#include "../../src/client/header/client.h"
#include "../../src/client/cl_splitscreen.h"
#include <assert.h>
#include <limits.h>

client_static_t cls;
static int draws, image_w = 800, image_h = 400;
static int last_x, last_y, last_w, last_h;
static char tip_text[128];
static int card_y, card_h;
static qboolean gamepad_input;
char *keybindings[K_LAST];

struct image_s *Draw_FindPic(const char *name) { return (struct image_s *)1; }
void Draw_GetPicSize(int *w, int *h, const char *name) { *w = image_w; *h = image_h; }
void Draw_StretchPic(int x, int y, int w, int h, const char *name)
{
    draws++; last_x = x; last_y = y; last_w = w; last_h = h;
}
void Com_Printf(const char *fmt, ...) {}
void Com_Error(int code, const char *fmt, ...) { abort(); }
void Draw_Fill(int x, int y, int w, int h, int color) { card_y = y; card_h = h; }
void Draw_CharScaled(int x, int y, int num, float scale) {}
void DrawStringScaled(int x, int y, const char *s, float scale)
{
    if (tip_text[0])
        Q_strlcat(tip_text, " ", sizeof(tip_text));
    Q_strlcat(tip_text, s, sizeof(tip_text));
}
char *Key_KeynumToString(int key) { return "Key"; }
qboolean Key_IsGameBirdPad(int pad) { (void)pad; return false; }
char *Key_KeynumToString_Joy(int key, int pad) { return key == K_BTN_WEST ? "X" : "Button"; }
qboolean Key_UsingGamepad(void) { return gamepad_input; }

static void parse(cl_screen_image_t *image, const char *pic, int w, int h, int duration)
{
    byte data[256] = {0};
    size_t n = strlen(pic) + 1;
    sizebuf_t msg = {0};
    memcpy(data, pic, n);
    data[n++] = w & 255; data[n++] = (w >> 8) & 255;
    data[n++] = h & 255; data[n++] = (h >> 8) & 255;
    data[n++] = duration & 255; data[n++] = (duration >> 8) & 255;
    msg.data = data; msg.cursize = n;
    CL_ParseScreenImage(image, &msg);
    assert(msg.readcount == msg.cursize);
}

static void queue_tip(cl_player_tips_t *tips, byte id)
{
    sizebuf_t msg = {.data = &id, .cursize = 1};
    CL_ParsePlayerTip(tips, &msg);
    assert(msg.readcount == 1);
}

static void test_player_tips(void)
{
    cl_player_tips_t primary = {0}, secondary = {0};
    ss_local_player_t *host = SS_GetSlot(0), *guest = SS_GetSlot(1);
    assert(svc_player_tip == 24);
    cls.key_dest = key_game;
    cls.realtime = 1000;
    host->device_index = 1;
    guest->device_index = 2;
    keybindings[K_MOUSE2] = keybindings[K_TRIG_LEFT] = "+ads";
    keybindings['g'] = "quickgrenade";
    keybindings[K_STICK_RIGHT] = "cyclegrenade";
    gamepad_input = true; /* Guest activity must leave the host's label alone. */

    queue_tip(&primary, PP_TIP_AIM);
    queue_tip(&primary, PP_TIP_AIM);
    queue_tip(&primary, PP_TIP_QUICK_GRENADE);
    queue_tip(&primary, PP_TIP_COUNT);
    assert(primary.count == 2 && secondary.count == 0);
    SCR_DrawPlayerTip(&primary, 0, 0, 0, 320, 180, 28);
    assert(!strcmp(tip_text, "Hold Mouse 2 to aim down sights."));
    assert(card_y > 90 && card_y + card_h <= 180 - 28);
    tip_text[0] = '\0';
    SCR_DrawPlayerTip(&secondary, 1, 0, 180, 320, 180, 28);
    assert(!tip_text[0]);

    queue_tip(&secondary, PP_TIP_AIM);
    queue_tip(&secondary, PP_TIP_CYCLE_GRENADE);
    SCR_DrawPlayerTip(&secondary, 1, 0, 180, 320, 180, 28);
    assert(!strcmp(tip_text, "Hold Left Trigger to aim down sights."));
    assert(card_y > 270 && card_y + card_h <= 360 - 28);
    guest->profile.buttons[K_BTN_WEST - K_JOY_FIRST_BTN] = SS_PAD_AIM;
    tip_text[0] = '\0';
    SCR_DrawPlayerTip(&secondary, 1, 0, 180, 320, 180, 28);
    assert(!strcmp(tip_text, "Hold X to aim down sights."));

    cls.realtime = 7000;
    tip_text[0] = '\0';
    SCR_DrawPlayerTip(&primary, 0, 0, 0, 320, 180, 28);
    assert(!strcmp(tip_text, "Press G to quick-throw a grenade."));
    tip_text[0] = '\0';
    SCR_DrawPlayerTip(&secondary, 1, 0, 180, 320, 180, 28);
    assert(!strcmp(tip_text, "Press Right Stick to switch grenade types."));
    cls.realtime = 13000;
    SCR_DrawPlayerTip(&primary, 0, 0, 0, 320, 180, 28);
    SCR_DrawPlayerTip(&secondary, 1, 0, 180, 320, 180, 28);
    assert(!primary.count && !secondary.count);

    gamepad_input = true;
    queue_tip(&primary, PP_TIP_AIM);
    tip_text[0] = '\0';
    SCR_DrawPlayerTip(&primary, -1, 0, 0, 640, 360, 88);
    assert(!strcmp(tip_text, "Hold Left Trigger to aim down sights."));
    gamepad_input = false;
    tip_text[0] = '\0';
    SCR_DrawPlayerTip(&primary, -1, 0, 0, 640, 360, 88);
    assert(!strcmp(tip_text, "Hold Mouse 2 to aim down sights."));

    keybindings[K_SHOULDER_RIGHT] = "quickgrenade";
    queue_tip(&secondary, PP_TIP_QUICK_GRENADE);
    tip_text[0] = '\0';
    SCR_DrawPlayerTip(&secondary, 1, 0, 180, 320, 180, 28);
    assert(!strcmp(tip_text, "Press Right Bumper to quick-throw a grenade."));
}

static const char *draw_tip(cl_player_tips_t *tips, int player)
{
    tip_text[0] = 0;
    SCR_DrawPlayerTip(tips, player, 320, 240, 288, 216, 42);
    if (tip_text[0]) assert(card_y >= 240 && card_y + card_h <= 456 - 42);
    return tip_text;
}

static void test_claw_spawn(void)
{
    cl_player_tips_t host = {0}, guest = {0};
    player_state_t ps = {0};
    short *stats = ps.stats;
    stats[STAT_MATCH_MODE] = MATCH_ZOMBIES;
    stats[STAT_OBJECTIVE] = ROUND_LIVE;
    stats[STAT_HEALTH] = 100;
    ps.pmove.pm_flags = PMF_ON_GROUND;
    cls.key_dest = key_game;
    cls.realtime = 100;
    keybindings['f'] = "+use";
    SS_GetSlot(0)->device_index = 1;
    SS_GetSlot(1)->device_index = 2;
    SS_GetSlot(1)->profile.buttons[K_BTN_WEST - K_JOY_FIRST_BTN] = SS_PAD_USE;
    CL_UpdateClawHint(&host, &ps);
    assert(!*draw_tip(&host, 0)); /* Survivor */
    stats[STAT_OBJECTIVE_A+1] = 1;
    CL_UpdateClawHint(&host, &ps);
    queue_tip(&host, PP_TIP_ZOMBIE_SHOP);
    assert(!strcmp(draw_tip(&host, 0), "Climbing Claw  Hold F"));
    assert(host.count == 1 && !host.visible);
    cls.realtime = 2100;
    CL_UpdateClawHint(&guest, &ps);
    assert(!strcmp(draw_tip(&guest, 1), "Climbing Claw  Hold X"));
    cls.realtime = 3099;
    ps.pmove.pm_flags = 0;
    CL_UpdateClawHint(&host, &ps);
    assert(strstr(draw_tip(&host, 0), "Hold F"));
    cls.realtime = 3100;
    ps.pmove.pm_flags = PMF_ON_GROUND;
    CL_UpdateClawHint(&host, &ps);
    assert(strstr(draw_tip(&host, 0), "shop for both loadouts"));
    assert(host.visible && host.started_at == 3100);
    assert(strstr(draw_tip(&guest, 1), "Hold X"));
    cls.realtime = 5100;
    assert(!*draw_tip(&guest, 1));
    stats[STAT_LAYOUTS] = LAYOUT_QUARTERMASTER;
    CL_UpdateClawHint(&guest, &ps);
    stats[STAT_LAYOUTS] = 0;
    CL_UpdateClawHint(&guest, &ps);
    assert(!*draw_tip(&guest, 1));

    /* The two snapshots can arrive without a render between them. */
    stats[STAT_HEALTH] = 0;
    CL_UpdateClawHint(&guest, &ps);
    stats[STAT_HEALTH] = 100;
    CL_UpdateClawHint(&guest, &ps);
    assert(strstr(draw_tip(&guest, 1), "Hold X"));
    stats[STAT_CLIMBING_CLAW] = -8;
    CL_UpdateClawHint(&guest, &ps);
    assert(!*draw_tip(&guest, 1));
    stats[STAT_CLIMBING_CLAW] = 0;
    CL_UpdateClawHint(&guest, &ps);
    assert(!*draw_tip(&guest, 1));
    stats[STAT_OBJECTIVE] = ROUND_OVER;
    CL_UpdateClawHint(&guest, &ps);
    stats[STAT_OBJECTIVE] = ROUND_LIVE;
    stats[STAT_DM_PERKS] = 1 << MUT_TENTACLES;
    CL_UpdateClawHint(&guest, &ps);
    assert(!*draw_tip(&guest, 1));
    stats[STAT_DM_PERKS] = 0;
    stats[STAT_SPECTATOR] = 1;
    CL_UpdateClawHint(&guest, &ps);
    assert(!*draw_tip(&guest, 1));
    stats[STAT_SPECTATOR] = 0;
    cls.realtime = INT_MAX - 500;
    CL_UpdateClawHint(&guest, &ps);
    cls.realtime = INT_MIN + 500;
    assert(strstr(draw_tip(&guest, 1), "Hold X"));
    cls.realtime = INT_MIN + 2500;
    assert(!*draw_tip(&guest, 1));
    puts("Claw spawn, 3s expiry, remaps, queue priority and independent zombie lives passed");
}

int main(void)
{
    cl_screen_image_t primary = {0}, secondary = {0};
    assert(svc_nop == 6 && svc_stufftext == 11 && svc_frame == 20);
    assert(svc_screen_image == 21);
    cls.realtime = 1000;
    parse(&primary, "/pics/primary.png", 0, 0, 5);
    parse(&secondary, "/pics/secondary.png", 100, 0, 10);
    assert(!strcmp(primary.pic, "/pics/primary.png"));
    assert(primary.endtime == 6000 && secondary.endtime == 11000);
    SCR_DrawScreenImageOverlay(&primary, 0, 120, 240, 120);
    assert(draws == 1 && last_x == 0 && last_y == 120 && last_w == 240 && last_h == 120);
    SCR_DrawScreenImageOverlay(&secondary, 0, 0, 240, 120);
    assert(draws == 2 && last_x == 70 && last_y == 35 && last_w == 100 && last_h == 50);
    cls.realtime = 6000;
    SCR_DrawScreenImageOverlay(&primary, 0, 0, 240, 120);
    assert(draws == 2);
    parse(&secondary, "", 0, 0, 0);
    assert(!secondary.pic[0] && primary.pic[0]);
    parse(&secondary, "/pics/oversized.png", 32767, 32767, 1);
    SCR_DrawScreenImageOverlay(&secondary, 10, 20, 240, 120);
    assert(last_x == 70 && last_y == 20 && last_w == 120 && last_h == 120);
    cls.realtime = INT_MAX - 500;
    parse(&primary, "/pics/wrap.png", 10, 10, 2);
    cls.realtime = INT_MIN + 500;
    SCR_DrawScreenImageOverlay(&primary, 0, 0, 100, 100);
    assert(draws == 4);
    cls.realtime = INT_MIN + 1500;
    SCR_DrawScreenImageOverlay(&primary, 0, 0, 100, 100);
    assert(draws == 4);
    {
        byte data[] = {'x', 0, 10};
        sizebuf_t msg = {0}; msg.data = data; msg.cursize = sizeof(data);
        CL_ParseScreenImage(&primary, &msg);
        assert(!primary.pic[0]);
    }
    test_player_tips();
    test_claw_spawn();
    puts("Screen image and player tip parsing, viewport isolation, bindings and expiry passed");
    return 0;
}
