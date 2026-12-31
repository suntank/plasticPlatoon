/* Verify the actual HUD drawing stays inside the handheld framebuffer. */
#include "../../src/client/cl_screen.c"
#include <assert.h>

client_static_t cls;
client_state_t cl;
viddef_t viddef;
centity_t *cl_entities;
int cl_numentities;
static ss_local_player_t guest;
static int splashes;
static float ui_opacity;

static cvar_t hud_scale, compact_hud;
static int draws, icon_x[4], icon_y[4], last_x, last_y, last_w, last_h;
static int fills, fields, digit_count, graph_columns;
static char digits[64];
static float digit_scale;
static qboolean check_bounds;
static qboolean check_text_bounds, check_range_bounds;
static int text_rows, text_y, text_length;
static char rendered_text[1024];
static int tier_width;
static int badges, meter_fill, meter_color, badge_x, badge_y, meter_right, meter_y;
static char meter_label[32];
static char portrait[MAX_QPATH];
static int tank_icons;
static int bloom_left, bloom_right;
static qboolean measuring_bloom;
static char tank_text[256];
static int range_badges[3];

static int cells[2048][4], cell_count; /* where each letter stands */

/* No two letters may share a pixel, and none may leave the screen. */
static void check_letters(void)
{
    assert(cell_count && cell_count < ARRLEN(cells));
    for (int i = 0; i < cell_count; ++i)
    {
        const int *a = cells[i];
        assert(a[0] >= 0 && a[1] >= 0 && a[0] + a[2] <= viddef.width && a[1] + a[2] <= viddef.height);
        for (int j = 0; j < i; ++j)
        {
            const int *b = cells[j];
            if (a[0] < b[0] + b[2] && b[0] < a[0] + a[2] && a[1] < b[1] + b[2] && b[1] < a[1] + a[2])
            {
                fprintf(stderr, "%c touches %c at %d %d in %dx%d\n", b[3], a[3], a[0], a[1], viddef.width, viddef.height);
                abort();
            }
        }
    }
}

struct sfx_s *S_RegisterSound(const char *name) { (void)name; return NULL; }
void S_StartSound(vec3_t origin, int entnum, int entchannel, struct sfx_s *sfx, float volume, float attenuation, float timeofs)
{ (void)origin; (void)entnum; (void)entchannel; (void)sfx; (void)volume; (void)attenuation; (void)timeofs; }
static qboolean scores_held, scores_released;
qboolean CL_ScoresHeld(void) { return scores_held; }
qboolean CL_ScoresReleased(void) { return scores_released; }
static const char *arrival;
const char *M_ArrivalLine(void) { return arrival; }
void Draw_SetUIOpacity(float opacity)
{
    assert(opacity >= 0.f && opacity <= 1.f);
    ui_opacity = opacity;
}

void Draw_StretchPicBlended(int x, int y, int w, int h, const char *name)
{
    assert(!strncmp(name, "pp_morph_", 9));
    assert(w > 0 && h > 0 && x >= 240 && y >= 135 && x + w <= 480 && y + h <= 270);
    assert(x + w < 350 || x > 370); /* Clear sight line in the middle. */
    ++splashes;
}

void Draw_GetPicSize(int *w, int *h, const char *name)
{
    if (!strcmp(name, "help")) { *w = 256; *h = 192; }
    else if (!strcmp(name, "field_3")) { *w = 50; *h = 24; }
    else if (!strncmp(name, "num_", 4) || !strncmp(name, "anum_", 5)) { *w = 16; *h = 24; }
    else { *w = 32; *h = 32; }
}

void Draw_PicScaled(int x, int y, const char *name, float scale)
{
    int w, h, index = -1;
    Draw_GetPicSize(&w, &h, name);
    w = (int)(w * scale); h = (int)(h * scale);
    ++draws;
    if (!strcmp(name, "field_3")) ++fields;
    if (!strncmp(name, "num_", 4))
    {
        assert(digit_count + 1 < sizeof(digits));
        digits[digit_count++] = name[4] == 'm' ? '-' : name[4];
        digits[digit_count] = '\0';
        digit_scale = scale;
    }
    last_x = x; last_y = y; last_w = w; last_h = h;
    if (check_bounds)
        assert(x >= 0 && y >= 0 && x + w <= viddef.width && y + h <= viddef.height);
    if (!strcmp(name, "i_health")) index = 0;
    if (!strcmp(name, "i_jacketarmor")) index = 1;
    if (!strcmp(name, "a_bullets")) index = 2;
    if (!strcmp(name, "a_grenades") || !strcmp(name, "a_throwable_mine") || !strcmp(name, "a_spores")) index = 3;
    if (index >= 0) { icon_x[index] = x; icon_y[index] = y; }
}

void Draw_Fill(int x, int y, int w, int h, int c)
{
    if (measuring_bloom && c == 254)
    {
        bloom_left = Q_min(bloom_left, x);
        bloom_right = Q_max(bloom_right, x + w - 1);
        assert(x + w <= 117 || x > 123);
    }
    if (graph_columns && w == 1)
    {
        assert(x == --graph_columns);
        assert(c == 4097 + x - (scr_vrect.width - 1));
    }
    ++fills;
    if (h == 4 && c == PP_UI_EDGE) { meter_right = x + w; meter_y = y; }
    if (h == 4 && c != PP_UI_EDGE) { meter_fill = w; meter_color = c; }
    if (c == PP_UI_BRASS && x >= 196 && x <= 202 && y >= 115 && y <= 120)
        tier_width = w;
    if (check_bounds)
        assert(x >= 0 && y >= 0 && x + w <= viddef.width && y + h <= viddef.height);
}

void Draw_StretchPic(int x, int y, int w, int h, const char *name)
{
    for (int i = 0; i < ARRLEN(range_medals); ++i)
        if (!strcmp(name, range_medals[i])) range_badges[i] = y;
    if (!strcmp(name, "a_rockets")) tank_icons |= 1;
    if (!strcmp(name, "a_bullets")) tank_icons |= 2;
    if (!strncmp(name, "pp_perk_", 8) || !strncmp(name, "pp_ult_", 7) ||
        !strncmp(name, "pp_mut_", 7) || !strncmp(name, "pp_zult_", 8))
    {
        if (!badges) { badge_x = x; badge_y = y; }
        badges++;
    }
    if (!strncmp(name, "pp_qm_", 6)) Q_strlcpy(portrait, name, sizeof(portrait));
    if (check_bounds)
        assert(x >= 0 && y >= 0 && x + w <= viddef.width && y + h <= viddef.height);
}

void Draw_CharScaled(int x, int y, int c, float scale)
{
    if (check_range_bounds)
        assert(x >= 0 && x + 8 * scale <= viddef.width && y >= 0 && y + 8 * scale <= viddef.height);
    if (check_text_bounds)
        assert(x >= 24 && x + 8 * scale <= 216 && y >= 36 && y + 8 * scale <= 112);
    if (!text_rows || y != text_y)
    {
        if (text_length) rendered_text[text_length++] = ' ';
        ++text_rows;
        text_y = y;
    }
    if (cell_count < ARRLEN(cells))
    {
        int cell[] = {x, y, (int)(8 * scale), c & 0x7f};
        memcpy(cells[cell_count++], cell, sizeof(cell));
    }
    assert(text_length + 1 < sizeof(rendered_text));
    rendered_text[text_length++] = c & 0x7f;
    rendered_text[text_length] = 0;
}
static qboolean strings_too; /* checked like single letters */
void DrawStringScaled(int x, int y, const char *s, float scale)
{
    Q_strlcpy(meter_label, s, sizeof(meter_label));
    for (int i = 0; strings_too && s[i]; ++i)
        if (s[i] != ' ')
            Draw_CharScaled(x + (int)(i * 8 * scale), y, s[i], scale);
    if (cl.frame.playerstate.pmove.pm_type == PM_VEHICLE ||
        (cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_HELICOPTER_PILOT))
    {
        assert(x >= 0 && x + strlen(s) * 8 * scale <= viddef.width);
        assert(y >= 0 && y + 8 * scale <= viddef.height);
        Q_strlcat(tank_text, s, sizeof(tank_text));
    }
}
const char *CL_UltimateHint(int slot) { return slot == 1 ? "Y" : "L+R"; }
void DrawAltStringScaled(int x, int y, const char *s, float scale) {}
void Com_DPrintf(const char *fmt, ...) {}
void Com_Printf(const char *fmt, ...) {}
/* The vehicle hint names the +use key; the HUD tests run without bindings or local players. */
char *keybindings[K_LAST];
char *Key_KeynumToString(int keynum) { (void)keynum; return "E"; }
qboolean Key_IsGameBirdPad(int pad) { (void)pad; return false; }
char *Key_KeynumToString_Joy(int key, int pad) { (void)key; return "B"; }
qboolean Key_UsingGamepad(void) { return false; }
ss_local_player_t *SS_GetSlot(int slot_index) { return slot_index == 1 ? &guest : NULL; }
const char *SS_PadBindingOverride(const ss_local_player_t *slot, int key) { (void)slot; (void)key; return NULL; }

static void setup(int width, int height)
{
    memset(&cl, 0, sizeof(cl));
    memset(icon_x, -1, sizeof(icon_x));
    draws = fills = fields = digit_count = 0;
    digits[0] = '\0';
    text_rows = text_length = cell_count = 0;
    rendered_text[0] = 0;
    viddef.width = width; viddef.height = height;
    cls.state = ca_active;
    cl.refresh_prepped = true;
    scr_initialized = true;
    r_hudscale = &hud_scale;
    scr_gamebird_hud = &compact_hud;
    hud_scale.value = 1;
    compact_hud.value = 1;
    cl.frame.playerstate.stats[STAT_HEALTH] = -99;
    cl.frame.playerstate.stats[STAT_ARMOR] = 0;
    cl.frame.playerstate.stats[STAT_AMMO] = 999;
    cl.frame.playerstate.stats[STAT_GRENADES] = 999;
    cl.frame.playerstate.stats[STAT_GRENADE_ICON] = 4;
    cl.frame.playerstate.stats[STAT_FLASHES] = 7;
    Q_strlcpy(cl.configstrings[CS_IMAGES + 4], "a_grenades", MAX_QPATH);
}

static void test_center_messages(void)
{
    const char *route = "Follow the green books, then the red books.";
    setup(1280, 960);
    r_consolescale = &hud_scale;
    hud_scale.value = 2;
    Q_strlcpy(scr_centerstring, route, sizeof(scr_centerstring));
    SCR_DrawCenterString();
    assert(text_rows == 2 && !strcmp(rendered_text, route));

    setup(320, 240);
    SCR_DrawCenterStringInRect("Objective\n\nFollow the green books, then the red books.",
        0, 0, 320, 240, 1);
    assert(text_rows == 3 && text_y == 84 + 3 * 8);
    assert(!strcmp(rendered_text, "Objective Follow the green books, then the red books."));

    setup(320, 240);
    SCR_DrawCenterStringInRect("0123456789012345678901234567890123456789X", 0, 0, 320, 240, 1);
    assert(text_rows == 2 && !strcmp(rendered_text, "01234567890123456789012345678901234567 89X"));
}

static void check_purchase_frame(const char *balance, int expected_tier_width)
{
    quartermaster_panel_t panel = {.page = QM_PAGE_UPGRADES, .focus = 0, .balance = "500 Sprues"};
    Q_strlcpy(panel.rows[0].text, "> Reinforced Body", sizeof(panel.rows[0].text));
    text_rows = text_length = tier_width = 0;
    SCR_DrawQuartermasterPanel(&panel, &cl.qm_purchase, 0, 0, 320, 246,
        false, false, "10000", NULL);
    assert(strstr(rendered_text, balance) && tier_width == expected_tier_width);
}

static void test_quartermaster_purchase(void)
{
    setup(320, 246);
    check_bounds = true;
    cls.realtime = 1000;
    SCR_QuartermasterPurchase("quartermaster qmup 10000 qmbuy 0 1 600 500 ", &cl.qm_purchase);
    check_purchase_frame("600 Sprues", 6);
    cls.realtime = 1095;
    check_purchase_frame("595 Sprues", 14);
    cls.realtime = 1350;
    SCR_QuartermasterPurchase("quartermaster qmup 10000 xv 16 qmdm ", &cl.qm_purchase);
    assert(SCR_QMPurchaseBalance(&cl.qm_purchase) == 550 && cl.qm_purchase.start_time == 1000);

    cl_qm_purchase_t rapid = cl.qm_purchase;
    SCR_QuartermasterPurchase("quartermaster qmup 20000 qmbuy 0 2 500 325 ", &rapid);
    assert(rapid.tier == 2 && rapid.from_balance == 550 && rapid.to_balance == 325);

    cls.realtime = 1700;
    check_purchase_frame("500 Sprues", 10);
    SCR_QuartermasterPurchase("scores", &cl.qm_purchase);
    assert(!cl.qm_purchase.tier);
}

static void test_loadout(void)
{
    setup(240, 240);
    check_bounds = true;
    player_state_t *ps = &cl.frame.playerstate;
    ps->stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH;
    ps->stats[STAT_DM_PERKS] = (1 << PERK_CRACKSHOT) | (1 << PERK_ITEM_MAGNET);
    ps->stats[STAT_DM_ULTIMATE] = ULT_MEDIC;
    ps->stats[STAT_DM_CHARGE] = 50;
    badges = 0;
    SCR_DrawStats();
    assert(badges == 3 && meter_fill == 36 && strstr(meter_label, "50%"));
    /* One row, after the weapon and before a three-digit grenade count. */
    assert(badge_y == 4 && badge_x >= 28 && meter_y < 22 && meter_right <= 172);
    ps->stats[STAT_DM_CHARGE] = 100;
    cls.realtime = 0;
    SCR_DrawStats();
    int initial = meter_color;
    cls.realtime = 350;
    SCR_DrawStats();
    assert(meter_color != initial && meter_fill == 72 && strstr(meter_label, "L+R"));
    SCR_DrawLoadoutHUD(ps, 1, 123, 167, .5f);
    assert(strstr(meter_label, "READY Y"));
    ps->stats[STAT_DM_CHARGE] = -15;
    SCR_DrawStats();
    assert(meter_fill == 36 && strstr(meter_label, "15s"));
    ps->stats[STAT_DM_ULTIMATE] = ULT_HARD_SHELL;
    SCR_DrawStats();
    assert(meter_fill == 72 && strstr(meter_label, "15s"));
    ps->stats[STAT_DM_ULTIMATE] = ULT_POWER_SURGE;
    ps->stats[STAT_DM_CHARGE] = -5;
    SCR_DrawStats();
    assert(meter_fill == 23 && strstr(meter_label, "5s"));

    ps->stats[STAT_DM_PERKS] = (1 << PERK_COUNT) - 1;
    badges = 0;
    SCR_DrawStats();
    assert(badges == PERK_COUNT + 1 && strstr(meter_label, "5s"));

    char layout[] = "qmperks xv 16 yv 32 string2 \"100 Sprues\" "
        "yv 141 string2 \"> Crackshot                 300 *\" "
        "yv 169 string \"33% less spread, including vehicles.\" "
        "yv 180 string \"Perks 1/2\" yv 192 string \"  Ready\" qmdm ";
    badges = 0;
    SCR_QMDrawMenu(layout, &cl.qm_purchase, 0, 0, 240, 240, false, true);
    assert(badges == 5 && strstr(rendered_text, "Crackshot"));
    assert(!strcmp(portrait, "pp_qm_perk_crackshot.jpg"));
    assert(strstr(rendered_text, "Perks 1/2") && strstr(rendered_text, "33% less spread"));
    assert(!strcmp(SCR_QMUnlockArt(QM_PAGE_PERKS, 8)->portrait, "pp_qm_perk_grenadier.jpg"));
    assert(!strcmp(SCR_QMUnlockArt(QM_PAGE_PERKS, 9)->portrait, "pp_qm_perk_pistols.jpg"));
    setup(240, 240);
    char hook[] = "qmperks xv 16 yv 32 string2 \"400 Sprues\" "
        "yv 132 string2 \"> Grappling Hook               250\" "
        "yv 180 string \"Perks 0/2\" yv 192 string \"  Ready\" qmdm ";
    SCR_QMDrawMenu(hook, &cl.qm_purchase, 0, 0, 240, 240, false, true);
    assert(!strcmp(portrait, "pp_qm_perk_hook.jpg"));
    assert(strstr(rendered_text, "Mod + B fires or releases the hook."));
    setup(1152, 648);
    char ultimates[] = "qmults xv 16 yv 32 string2 \"500 Sprues\" "
        "yv 87 string2 \"> Shockwave                   50\" "
        "yv 180 string \"Ultimate 0/1\" yv 192 string \"  Ready\" qmdm ";
    badges = 0;
    SCR_QMDrawMenu(ultimates, &cl.qm_purchase, 0, 0, 1152, 648, true, false);
    assert(badges == 5 && !strcmp(portrait, "pp_qm_ult_shockwave.jpg"));
    assert(!strcmp(SCR_QMUnlockArt(QM_PAGE_ULTIMATES, 2)->portrait, "pp_qm_ult_medic.jpg"));
    assert(!strcmp(SCR_QMUnlockArt(QM_PAGE_ULTIMATES, 3)->portrait, "pp_qm_ult_mounted.jpg"));
    assert(!strcmp(SCR_QMUnlockArt(QM_PAGE_ULTIMATES, 6)->portrait, "pp_qm_ult_surge.jpg"));
    assert(!strcmp(SCR_QMUnlockArt(QM_PAGE_ULTIMATES, 7)->portrait, "pp_qm_ult_tank.jpg"));
    setup(1152, 648);
    char training[] = "qmup 00000 xv 16 yv 117 string2 \"> Field Training          0>I     50\" "
        "yv 155 string \"Ultimate charge   +0% -> +5%\" yv 192 string \"  Ready\" qmdm ";
    SCR_QMDrawMenu(training, &cl.qm_purchase, 0, 0, 1152, 648, true, false);
    const char *perks = strstr(rendered_text, "PERKS"), *ults = strstr(rendered_text, "ULTIMATES");
    const char *upgrades = strstr(rendered_text, "UPGRADES");
    assert(perks && ults && upgrades && perks < ults && ults < upgrades);
    assert(strstr(rendered_text, "+75%") && !strcmp(portrait, "pp_qm_ult_speed.jpg"));
    setup(1152, 648);
    char lucky[] = "qmup 00005 xv 16 yv 130 string2 \"> Lucky Soldier              V   MAX\" "
        "yv 155 string \"Sprue earnings   +200%\" yv 192 string \"  Ready\" qmdm ";
    SCR_QMDrawMenu(lucky, &cl.qm_purchase, 0, 0, 1152, 648, true, false);
    assert(strstr(rendered_text, "+100%") && strstr(rendered_text, "+200%") && !strcmp(portrait, "pp_qm_perk_spree.jpg"));
    assert(strstr(rendered_text, "Tier V equipped"));
    setup(240, 240);
    char next[] = "qmup 40000 xv 16 yv 78 string2 \"> Reinforced Body       IV>V   1000 *\" "
        "yv 155 string \"Spawn HP   150 -> 175\" yv 192 string \"  Ready\" qmdm ";
    SCR_QMDrawMenu(next, &cl.qm_purchase, 0, 0, 240, 240, false, true);
    assert(strstr(rendered_text, "1000 *") && strstr(rendered_text, "150 -> 175"));
    setup(1152, 648);
    SCR_QuartermasterPurchase("quartermaster qmup 50000 xv 16 qmdm qmbuy 0 5 1100 100 ", &cl.qm_purchase);
    assert(cl.qm_purchase.tier == 5 && cl.qm_purchase.to_balance == 100);
    char body[] = "qmup 50000 xv 16 yv 78 string2 \"> Reinforced Body             V   MAX\" "
        "yv 155 string \"Spawn HP   175\" yv 192 string \"  Ready\" qmdm ";
    SCR_QMDrawMenu(body, &cl.qm_purchase, 0, 0, 1152, 648, true, false);
    assert(strstr(rendered_text, "Tier V acquired") && strstr(rendered_text, "+75"));
    assert(!strcmp(portrait, "pp_qm_body_4.jpg"));

    /* Custom rules omit disabled rows but retain the server's original icon IDs. */
    setup(240, 240);
    char filtered[] = "qmperks xv 16 yv 132 string2 \"> Grappling Hook    FORCED    0\" "
        "yv 180 string \"Perks 1/3\" yv 192 string \"  Ready\" qmdm qmrules 5 20000 ";
    badges = 0;
    SCR_QMDrawMenu(filtered, &cl.qm_purchase, 0, 0, 240, 240, false, true);
    assert(badges == 1 && strstr(rendered_text, "FORCED"));
    assert(!strcmp(portrait, "pp_qm_perk_hook.jpg"));
    assert(!strstr(rendered_text, "ULTIMATES") && strstr(rendered_text, "UPGRADES"));
    setup(1152, 648);
    char capped[] = "qmup 20000 xv 16 yv 78 string2 \"> Reinforced Body            II   MAX\" "
        "yv 192 string \"  Ready\" qmdm qmrules 4 20000 ";
    SCR_QMDrawMenu(capped, &cl.qm_purchase, 0, 0, 1152, 648, true, false);
    assert(strstr(rendered_text, "Tier II equipped") && !strstr(rendered_text, "+75"));
    assert(!strstr(rendered_text, "PERKS") && !strstr(rendered_text, "ULTIMATES"));
    setup(240, 240);
    char expensive[] = "qmup 00000 xv 16 yv 78 string2 \"> Reinforced Body        0>I   99999*\" "
        "yv 192 string \"  Ready\" qmdm qmrules 4 55555 ";
    SCR_QMDrawMenu(expensive, &cl.qm_purchase, 0, 0, 240, 240, false, true);
    assert(strstr(rendered_text, "99999*"));

    setup(240, 240);
    char mutations[] = "qmmuts xv 16 yv 32 string2 \"150 Sprues\" "
        "yv 150 string2 \"> Tentacles          EQUIPPED  250\" "
        "yv 180 string \"Mutations 2/2\" yv 192 string \"  Ready\" qmdm qmrules 31 55555 ";
    SCR_QMDrawMenu(mutations, &cl.qm_purchase, 0, 0, 240, 240, false, false);
    assert(!strcmp(portrait, "pp_qm_mut_tentacles.jpg"));
    assert(strstr(rendered_text, "Mutations 2/2") && strstr(rendered_text, "Z-ULTS"));
    assert(strstr(rendered_text, "1-5 TABS") && strstr(rendered_text, "MUTATE"));
    assert(!strstr(rendered_text, "PERKS")); /* Only the three tabs around the focus. */
    setup(1152, 648);
    SCR_QuartermasterPurchase("quartermaster qmzup 00010 xv 16 qmdm qmbuy 3 1 60 10 ", &cl.qm_purchase);
    assert(cl.qm_purchase.upgrade == QM_REANIMATION);
    char zombie_gear[] = "qmzup 00000 xv 16 yv 32 string2 \"10 Sprues\" "
        "yv 117 string2 \"> Reanimation             0>I     50\" "
        "yv 155 string \"Respawn reduction   +0% -> +4%\" yv 192 string \"  Ready\" qmdm qmrules 127 55555 ";
    SCR_QMDrawMenu(zombie_gear, &cl.qm_purchase, 0, 0, 1152, 648, true, false);
    assert(strstr(rendered_text, "Z-GEAR") && strstr(rendered_text, "+20%"));
    assert(!strcmp(portrait, "pp_qm_mut_feast.jpg"));
    setup(1152, 648);
    char zombie_ults[] = "qmzults xv 16 yv 32 string2 \"10 Sprues\" "
        "yv 114 string2 \"> Quantum Tunneling           250 *\" "
        "yv 169 string \"Fire a spore. Teleport on impact.\" "
        "yv 180 string \"Ultimate 0/1\" yv 192 string \"  Ready\" qmdm qmrules 24 55555 ";
    SCR_QMDrawMenu(zombie_ults, &cl.qm_purchase, 0, 0, 1152, 648, true, false);
    assert(!strcmp(portrait, "pp_qm_zult_quantum_tunneling.jpg"));
    assert(strstr(rendered_text, "Quantum Tunneling") && strstr(rendered_text, "Teleport on impact"));
    assert(strstr(rendered_text, "ZOMBIE ULTIMATES") && !strstr(rendered_text, "PERKS"));
    assert(!strcmp(SCR_QMUnlockArt(QM_PAGE_ZOMBIE_ULTIMATES, 0)->portrait, "pp_qm_zult_rage.jpg"));
    assert(!strcmp(SCR_QMUnlockArt(QM_PAGE_ZOMBIE_ULTIMATES, 1)->portrait, "pp_qm_zult_vomit.jpg"));
    setup(240, 240);
    ps->stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH;
    ps->stats[STAT_MATCH_MODE] = MATCH_ZOMBIES;
    ps->stats[STAT_OBJECTIVE_A + 1] = 1;
    ps->stats[STAT_DM_PERKS] = (1 << MUT_VOLATILE_SPORES) | (1 << MUT_UNNATURAL_SENSES);
    ps->stats[STAT_DM_ULTIMATE] = ZULT_MONSTROSITY;
    ps->stats[STAT_DM_CHARGE] = -30;
    badges = 0;
    SCR_DrawLoadoutHUD(ps, 0, 4, 32, .75f);
    assert(badges == 3 && meter_fill == 36 && strstr(meter_label, "30s"));
    ps->stats[STAT_DM_ULTIMATE] = ZULT_VOMIT;
    ps->stats[STAT_DM_CHARGE] = -5;
    SCR_DrawLoadoutHUD(ps, 0, 4, 32, .75f);
    assert(meter_fill == 72 && strstr(meter_label, "5s"));
    Q_strlcpy(cl.configstrings[CS_IMAGES + 4], "a_spores", MAX_QPATH);
    ps->stats[STAT_GRENADES] = 2;
    SCR_DrawGrenadeHUD(ps, 236, 4, .75f);
    assert(!strcmp(digits, "2") && icon_x[3] >= 0);
    puts("Handheld perk selection, charge progress, ready flash and per-view hints passed");
}

static void test_campaign_shop(void)
{
    char hint[] = "qmup 00000 xv 16 yv 32 string2 \"100 Sprues\" "
        "yv 78 string2 \"> Reinforced Body        0>I     100\" "
        "yv 206 string \"Select to buy +25 max HP for 100 Sprues\" qmweapons qmkit ";
    check_bounds = check_range_bounds = true;
    for (int pad = 0; pad <= 1; ++pad)
    {
        setup(240, 240);
        SCR_QMDrawMenu(hint, &cl.qm_purchase, 0, 0, 240, 240, false, pad);
        assert(strstr(rendered_text, pad ? "[A]" : "[Enter]"));
        assert(strstr(rendered_text, "buy +25 max HP for 100 Sprues"));
    }
    char perks[] = "qmcapperks xv 16 yv 32 string2 \"175 Sprues\" "
        "yv 61 string2 \"PERKS 2/3       RANK         COST\" "
        "yv 78 string \"  Crackshot      I   EQUIPPED  75\" "
        "yv 88 string \"  Field Medic    I   EQUIPPED  75\" "
        "yv 98 string \"  Salvage        -             50\" "
        "yv 108 string \"  Scavenger      -             50\" "
        "yv 118 string \"  Combat Diver   -             50\" "
        "yv 128 string2 \"> Thermal Vision II  OWNED    125\" "
        "yv 155 string \"Now   Aim to scan 384 units\" "
        "yv 167 string \"Next  Aim to scan 512 units\" qmcard 6 \"Thermal Vision\" "
        "yv 192 string \"  Ready           Squad ready 1/2\" qmweapons qmkit ";
    check_bounds = check_range_bounds = true;
    for (int size = 240; size >= 120; size /= 2)
    {
        setup(size, size);
        SCR_QMDrawMenu(perks, &cl.qm_purchase, 0, 0, size, size, false, false);
        if (size == 120)
        {
            check_letters();
            assert(strstr(rendered_text, "Thermal Vision") && strstr(rendered_text, "OWNED 125"));
            assert(strstr(rendered_text, "scan 512") && strstr(rendered_text, "A/D Tabs Enter"));
            continue;
        }
        assert(strstr(rendered_text, "PERKS 2/3") && strstr(rendered_text, "ULTS"));
        assert(strstr(rendered_text, "1-5 TABS") && strstr(rendered_text, "Squad ready 1/2"));
        assert(strstr(rendered_text, "OWNED    125") && strstr(rendered_text, "scan 512 units"));
        assert(!strcmp(portrait, "pp_qm_perk_thermal.jpg"));
        assert(!strcmp(SCR_CampaignPerkArt(CP_THERMAL)->icon, "pp_perk_thermal.png"));
    }
    setup(1152, 648);
    char ultimate[256];
    Com_sprintf(ultimate, sizeof(ultimate), "qmcapults xv 16 yv 61 string2 \"ULTIMATES    75%% charged\" "
        "yv 78 string2 \"> Hard Shell        EQUIPPED\" qmcard %d \"Hard Shell\" "
        "yv 192 string \"  Close\" qmweapons qmlocker qmkit ", ULT_HARD_SHELL);
    SCR_QMDrawMenu(ultimate, &cl.qm_purchase, 0, 0, 1152, 648, true, false);
    assert(strstr(rendered_text, "GREEN BARRACKS") && strstr(rendered_text, "75% charged"));
    assert(strstr(rendered_text, "EQUIPPED") && !strcmp(portrait, "pp_qm_ult_shell.jpg"));
    setup(240, 240);
    player_state_t *ps = &cl.frame.playerstate;
    ps->stats[STAT_CAMPAIGN_RANKS] = 1 | 2 << (2 * (CP_SALVAGE - 1)) | 3 << (2 * (CP_THERMAL - 1));
    ps->stats[STAT_DM_PERKS] = 1 << PERK_GRAPPLING_HOOK;
    ps->stats[STAT_DM_ULTIMATE] = ULT_HARD_SHELL;
    ps->stats[STAT_DM_CHARGE] = -6;
    badges = 0;
    SCR_DrawLoadoutHUD(ps, -1, 6, 58, .75f);
    assert(badges == 5 && meter_fill == 36 && strstr(meter_label, "6s"));
    badges = 0;
    ps->stats[STAT_DM_CHARGE] = 100;
    SCR_DrawLoadoutHUD(ps, 1, 124, 152, .375f);
    assert(badges == 5 && strstr(meter_label, "READY Y"));
    ps->stats[STAT_LAYOUTS] = LAYOUT_QUARTERMASTER;
    SCR_DrawLoadoutHUD(ps, 1, 124, 152, .375f);
    assert(badges == 5);
    check_bounds = check_range_bounds = false;
    puts("Campaign shop, personal perks and charge meter fit handheld and split-screen views");
}

static void test_respawn_shop(void)
{
    setup(240, 240);
    player_state_t *ps = &cl.frame.playerstate;
    ps->stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH | LAYOUT_RESPAWN_SHOP;
    SCR_DrawRespawnHint(ps, true, 0, 0, 240, 240);
    assert(strstr(rendered_text, "Fire to spawn") && strstr(rendered_text, "Start for Quartermaster"));
    ps->stats[STAT_MATCH_MODE] = MATCH_ZOMBIES;
    ps->stats[STAT_OBJECTIVE_A+1] = 1;
    text_rows = text_length = 0;
    SCR_DrawRespawnHint(ps, false, 0, 0, 240, 240);
    assert(strstr(rendered_text, "Auto respawn") && strstr(rendered_text, "Enter for Quartermaster"));
    ps->stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH | LAYOUT_LOCAL_SHOP | 1;
    text_rows = text_length = 0;
    SCR_DrawRespawnHint(ps, true, 0, 0, 240, 240);
    assert(strstr(rendered_text, "Start > Quartermaster"));
    ps->stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH | LAYOUT_RESPAWN_SHOP | LAYOUT_QUARTERMASTER;
    usercmd_t cmd = {.buttons = BUTTON_ATTACK};
    quartermaster_intro.active = false;
    SCR_QuartermasterInput(1, ps, &cmd);
    assert(cmd.buttons & BUTTON_ATTACK); /* Secondary shop is independent of the host's intro. */
    text_rows = text_length = 0;
    char layout[] = "qmup 00000 xv 16 yv 192 string2 \"> Respawn\" qmdm qmspawn ";
    SCR_QMDrawMenu(layout, &cl.qm_purchase, 0, 0, 240, 240, false, false);
    assert(strstr(rendered_text, "MATCH IN PLAY") && strstr(rendered_text, "Respawn"));
    assert(!strstr(rendered_text, "COMPLETE") && strstr(rendered_text, "ESC BACK"));
}

static void test_bag_navigation(void)
{
    char tab[] = "qmbagtab xv 16 yv 32 string2 \"225 Sprues\" qmdm qmspawn qmrules 39 55555 ";
    char grid[] = "qmbags 1 225 0 0 45 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 "
        "\"\" \"\" \"0000000000000000\" 0 0 0 qmdm ";
    check_bounds = check_range_bounds = true;
    for (int size = 240; size >= 120; size /= 2)
    {
        for (int pad = 0; pad < 2; ++pad)
        {
            setup(size, size);
            SCR_QMDrawMenu(tab, &cl.qm_purchase, 0, 0, size, size, false, pad);
            if (size == 120)
            {
                check_letters();
                assert(strstr(rendered_text, "Bags") && strstr(rendered_text, "225 Sprues"));
            }
            else assert(strstr(rendered_text, "PERKS") && strstr(rendered_text, "BAGS"));
            assert(strstr(rendered_text, pad ? "[A] Visit counter" : "[Enter] Visit counter"));
            setup(size, size);
            SCR_QMDrawMenu(grid, &cl.qm_purchase, 0, 0, size, size, false, pad);
            assert(strstr(rendered_text, pad ? "B Back" : "Esc Back"));
            assert(strstr(rendered_text, pad ? "Y Bags" : "B Bags") && strstr(rendered_text, "45s"));
        }
    }
    check_bounds = check_range_bounds = false;
}

static void test_climbing_claw(void)
{
    setup(240, 240);
    check_bounds = true;
    player_state_t *ps = &cl.frame.playerstate;
    ps->stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH;
    ps->stats[STAT_MATCH_MODE] = MATCH_ZOMBIES;
    ps->stats[STAT_OBJECTIVE] = ROUND_LIVE;
    ps->stats[STAT_OBJECTIVE_A + 1] = 1;
    ps->stats[STAT_HEALTH] = 125;
    ps->pmove.pm_flags = PMF_ON_GROUND;
    keybindings['f'] = "+use";
    /* Only the temporary player tip may describe the claw. No permanent
     * loadout row when idle, winding up, grappling, or cooling down. */
    meter_label[0] = 0;
    SCR_DrawLoadoutHUD(ps, -1, 4, 32, .75f);
    assert(!meter_label[0]);
    ps->stats[STAT_CLIMBING_CLAW] = -7;
    SCR_DrawLoadoutHUD(ps, -1, 4, 32, .75f);
    assert(!meter_label[0]);
    ps->stats[STAT_CLIMBING_CLAW] = 99;
    ps->pmove.pm_flags = PMF_GRAPPLING;
    SCR_DrawLoadoutHUD(ps, 1, 124, 152, .375f);
    assert(!meter_label[0]);
    ps->pmove.pm_flags = 0;
    SCR_DrawLoadoutHUD(ps, 1, 124, 152, .375f);
    assert(!meter_label[0]);
    meter_label[0] = 0;
    ps->stats[STAT_DM_PERKS] = 1 << MUT_TENTACLES;
    SCR_DrawLoadoutHUD(ps, -1, 4, 32, .75f);
    assert(!meter_label[0]);
    ps->stats[STAT_DM_PERKS] = ps->stats[STAT_OBJECTIVE_A + 1] = 0;
    SCR_DrawLoadoutHUD(ps, -1, 4, 32, .75f);
    assert(!meter_label[0]);
    ps->stats[STAT_OBJECTIVE_A + 1] = 1;
    ps->stats[STAT_CLIMBING_CLAW] = 0;
    ps->stats[STAT_DM_PERKS] = (1 << MUT_LUNGE) | (1 << MUT_LEAP);
    ps->stats[STAT_LEAP] = LEAP_READY;
    SCR_DrawLoadoutHUD(ps, 1, 124, 152, .375f);
    assert(!strcmp(meter_label, "Leap READY"));
    ps->stats[STAT_LEAP] = LEAP_ACTIVE;
    SCR_DrawLoadoutHUD(ps, -1, 4, 32, .75f);
    assert(!strcmp(meter_label, "Leap ACTIVE"));
    ps->stats[STAT_DM_PERKS] = 1 << MUT_LUNGE;
    ps->stats[STAT_LUNGE] = -2;
    SCR_DrawLoadoutHUD(ps, -1, 4, 32, .75f);
    assert(!strcmp(meter_label, "Lunge HOLD"));
    ps->stats[STAT_LUNGE] = 12;
    SCR_DrawLoadoutHUD(ps, -1, 4, 32, .75f);
    assert(!strcmp(meter_label, "Lunge 1.2s"));
    ps->stats[STAT_LUNGE] = 0;
    SCR_DrawLoadoutHUD(ps, -1, 4, 32, .75f);
    assert(!strcmp(meter_label, "Lunge READY"));
    keybindings['f'] = NULL;
    puts("No persistent Climbing Claw HUD. Leap and Lunge timers passed");
}

static void test_tank_hud(void)
{
    setup(240, 240);
    check_bounds = true;
    player_state_t *ps = &cl.frame.playerstate;
    ps->pmove.pm_type = PM_VEHICLE;
    ps->stats[STAT_TANK_HUD] = TANK_HUD_HINT;
    ps->stats[STAT_VEHICLE_SECONDS] = 30;
    keybindings[K_MOUSE1] = "+attack";
    keybindings[K_MOUSE2] = "+ads";
    SCR_DrawVehicleHint(ps, -1, 0, 0, 240, 240, 1);
    assert(tank_icons == 3 && strstr(tank_text, "CANNONMouse 1"));
    assert(strstr(tank_text, "REMAINING FUEL 0:30"));
    assert(strstr(tank_text, "MACHINE GUNHold Mouse 2"));
    tank_text[0] = tank_icons = 0;
    ps->stats[STAT_TANK_HUD] = 60;
    ps->stats[STAT_TANK_MG_HEAT] = -70;
    ps->stats[STAT_VEHICLE_SECONDS] = 5;
    SCR_DrawVehicleHint(ps, 1, 120, 120, 120, 120, 1);
    assert(tank_icons == 3 && strstr(tank_text, "RELOADING") && strstr(tank_text, "COOLING"));
    assert(!strstr(tank_text, "Mouse"));
    assert(strstr(tank_text, "REMAINING FUEL 0:05"));
    ps->stats[STAT_LAYOUTS] = LAYOUT_JEEP_DRIVER;
    tank_text[0] = tank_icons = 0;
    SCR_DrawVehicleHint(ps, -1, 0, 0, 240, 240, 1);
    assert(!tank_icons && !strstr(tank_text, "FUEL"));
    ps->pmove.pm_type = PM_NORMAL;
    ps->stats[STAT_LAYOUTS] = LAYOUT_HELICOPTER_PILOT;
    SCR_DrawVehicleHint(ps, 1, 120, 120, 120, 120, 1);
    assert(strstr(tank_text, "REMAINING FUEL 0:05") && strstr(tank_text, "Land to exit"));
    refdef_t view = {.x = 120, .y = 120, .width = 120, .height = 120};
    fills = 0;
    SCR_DrawTankReticle(&view, 60, 60);
    assert(fills > 0);
}

static void test_round_results(void)
{
    check_bounds = true;
    setup(240, 240);
    short *stats = cl.frame.playerstate.stats;
    stats[STAT_MATCH_MODE] = MATCH_ZOMBIES;
    stats[STAT_OBJECTIVE] = ROUND_OVER;
    stats[STAT_OBJECTIVE_TIME] = 4;
    stats[STAT_OBJECTIVE_A+2] = 2;
    stats[STAT_LAYOUTS] = 1; /* scoreboard over the death camera */
    Q_strlcpy(cl.clientinfo[1].name, "FifteenLetters!", sizeof(cl.clientinfo[1].name));
    SCR_DrawRoundResult();
    assert(!strcmp(rendered_text, "ROUND WINNER FifteenLetters! NEXT ROUND IN 4"));
    text_rows = text_length = 0;
    stats[STAT_OBJECTIVE_A+2] = ZOMBIE_WIN_SURVIVORS;
    SCR_DrawRoundResult();
    assert(!strcmp(rendered_text, "ROUND WINNER SURVIVORS NEXT ROUND IN 4"));
    text_rows = text_length = 0;
    stats[STAT_OBJECTIVE_A+2] = ZOMBIE_WIN_INFECTED;
    SCR_DrawRoundResult();
    assert(!strcmp(rendered_text, "ROUND WINNER ZOMBIES NEXT ROUND IN 4"));
    setup(1280, 720);
    stats[STAT_MATCH_MODE] = MATCH_SURVIVAL;
    stats[STAT_OBJECTIVE] = ROUND_OVER;
    stats[STAT_OBJECTIVE_TIME] = 1;
    stats[STAT_LAYOUTS] = LAYOUT_TEAM_DEATHMATCH;
    stats[STAT_OBJECTIVE_A+2] = PP_TEAM_RED;
    SCR_DrawRoundResult();
    assert(!strcmp(rendered_text, "ROUND WINNER RED TEAM NEXT ROUND IN 1"));
    text_rows = text_length = 0;
    stats[STAT_OBJECTIVE_A+2] = 0;
    SCR_DrawRoundResult();
    assert(!strcmp(rendered_text, "ROUND OVER DRAW NEXT ROUND IN 1"));
    fills = text_length = 0;
    stats[STAT_LAYOUTS] |= LAYOUT_DM_AWARDS;
    SCR_DrawRoundResult();
    stats[STAT_LAYOUTS] = 0;
    stats[STAT_MATCH_MODE] = MATCH_CTF;
    SCR_DrawRoundResult();
    stats[STAT_MATCH_MODE] = MATCH_HILL;
    SCR_DrawRoundResult();
    stats[STAT_MATCH_MODE] = MATCH_ZOMBIES;
    stats[STAT_OBJECTIVE] = ROUND_LIVE;
    SCR_DrawRoundResult();
    assert(!fills && !text_length);
    /* The split viewport has no survivor entity. The server point alone
     * must suffice, and only a lone survivor is marked for infected eyes. */
    refdef_t view = {.x = 640, .width = 640, .height = 360, .fov_x = 90, .fov_y = 60};
    stats[STAT_OBJECTIVE_A] = 1;
    stats[STAT_OBJECTIVE_B] = 400;
    SCR_DrawSurvivorMarker(&view, stats, 1);
    assert(!fills);
    stats[STAT_OBJECTIVE_A+1] = 1;
    stats[STAT_OBJECTIVE_A] = 2;
    SCR_DrawSurvivorMarker(&view, stats, 1);
    assert(!fills);
    stats[STAT_OBJECTIVE_A] = 1;
    SCR_DrawSurvivorMarker(&view, stats, 1);
    assert(fills);
    fills = 0;
    stats[STAT_OBJECTIVE_B] = -400;
    SCR_DrawSurvivorMarker(&view, stats, 1);
    assert(!fills);
    stats[STAT_INFECTIONS] = 3;
    SCR_DrawObjective(&cl.frame.playerstate, 640, 0, 640, 1);
    assert(strstr(meter_label, "ZOMBIE +3") && strstr(meter_label, "BEHIND"));
    stats[STAT_OBJECTIVE_A+1] = 0;
    SCR_DrawObjective(&cl.frame.playerstate, 0, 0, 640, 1);
    assert(strstr(meter_label, "MARKED"));
    stats[STAT_MATCH_MODE] = MATCH_CTF;
    stats[STAT_OBJECTIVE] = (PP_TEAM_GREEN << 4) | CTF_CARRYING | FLAG_TAKEN;
    stats[STAT_OBJECTIVE_A] = 400;
    SCR_DrawObjective(&cl.frame.playerstate, 0, 0, 640, 1);
    assert(strstr(meter_label, "RECOVER OURS") && strstr(meter_label, "AHEAD"));
    stats[STAT_OBJECTIVE] |= CTF_HOME_TARGET;
    SCR_DrawObjective(&cl.frame.playerstate, 0, 0, 640, 1);
    assert(strstr(meter_label, "GO HOME") && strstr(meter_label, "BEHIND"));
    check_bounds = false;
    puts("Round result banners, draws and match award priority passed");
}

static void match_setup(int width, int height, const char *goal)
{
    setup(width, height);
    compact_hud.value = 0;
    hud_scale.value = -1;
    cl.playernum = 3;
    cl.frame.playerstate.stats[STAT_HEALTH] = 100;
    cl.frame.playerstate.stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH | 1;
    cl.frame.playerstate.stats[STAT_MATCH_MODE] = MATCH_HILL;
    Q_strlcpy(cl.configstrings[CS_MATCH_GOAL], goal, MAX_QPATH);
    for (int i = 0; i < MAX_CLIENTS; ++i)
        Q_strlcpy(cl.clientinfo[i].name, "WWWWWWWWWWWWWWW", sizeof(cl.clientinfo[i].name));
    Q_strlcpy(cl.clientinfo[3].name, "Mia", sizeof(cl.clientinfo[3].name));
}

/* Above the flag, through walls, and only for someone on the way there. */
static void test_hill_marker(void)
{
    short *stats = cl.frame.playerstate.stats;
    refdef_t view = {.width = 1920, .height = 1080, .fov_x = 90, .fov_y = 90, .viewangles = {0, -90, 0}};
    struct { int stat, value; qboolean drawn; } marker[] = {{STAT_FRAGS, 0, true}, {STAT_OBJECTIVE_B + 1, 1, false},
        {STAT_HEALTH, 0, false}, {STAT_SPECTATOR, 1, false}, {STAT_LAYOUTS, LAYOUT_DEATHMATCH | 1, false},
        {STAT_MATCH_MODE, MATCH_DEATHMATCH, false}, {STAT_OBJECTIVE_A + 1, 400, false}};

    match_setup(1920, 1080, "100 0 1");
    stats[STAT_MATCH_MODE] = MATCH_HILL;
    stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH;
    stats[STAT_OBJECTIVE_A] = 0;
    stats[STAT_OBJECTIVE_A + 1] = -400;
    stats[STAT_OBJECTIVE_A + 2] = 200;
    for (int i = 0; i < ARRLEN(marker); ++i)
    {
        short before = stats[marker[i].stat];
        stats[marker[i].stat] = marker[i].value;
        fills = 0;
        SCR_DrawHillMarker(&view, &cl.frame.playerstate, 3);
        assert(!fills == !marker[i].drawn && ui_opacity == 1);
        stats[marker[i].stat] = before;
    }
    /* A server that says nothing about the match gets no new drawing. */
    Q_strlcpy(cl.configstrings[CS_MATCH_GOAL], "", MAX_QPATH);
    fills = 0;
    SCR_DrawHillMarker(&view, &cl.frame.playerstate, 3);
    assert(!fills);
    puts("Flag marker: drawn on the way, gone at the flag, for the dead and for spectators");
}

static void test_handheld_scores(void)
{
    for (int n = 1; n <= DM_TABLE_ROWS; n++)
    {
        setup(240, 240);
        check_bounds = strings_too = true;
        cl.playernum = 0;
        cl.frame.playerstate.stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH | 1 |
            (n % 2 ? LAYOUT_TEAM_DEATHMATCH : 0);
        Q_strlcpy(cl.layout, "xv 32 yv 32 picn tag1 ", sizeof(cl.layout));
        for (int i = 0; i < n; ++i)
        {
            Q_strlcpy(cl.clientinfo[i].name, i ? "WWWWWWWWWWWWWWW" : "Gamebird",
                sizeof(cl.clientinfo[i].name));
            Q_strlcat(cl.layout, va("client %d %d %d %d 120 35 ", i / 6 * 160,
                32 + i % 6 * 32, i, i ? -99999 : 42), sizeof(cl.layout));
        }
        SCR_DrawLayout();
        check_letters();
        assert(strstr(rendered_text, "PLAYER") && strstr(rendered_text, "42Gamebird"));
        int big = 0, last = 0;
        for (int i = 0; i < cell_count; ++i)
        {
            if (cells[i][2] == 16) big++;
            last = Q_max(last, cells[i][1] + cells[i][2]);
        }
        if (n <= 8) assert(big >= 10);
        assert(last <= 192 && last >= 20 + n * 10);
    }
    setup(240, 240);
    handheld_score_t split[] = {{"Ace", 10, 0, -1, 1}, {"Mia", -2, 45, -1, 2}};
    SCR_DrawHandheldScores(split, 2, 0, 0, 240, 240);
    check_letters();
    assert(strstr(rendered_text, "10P1Ace") && strstr(rendered_text, "-2P2Mia"));
    assert(!SCR_UseHandheldScores(120, 120));
    compact_hud.value = 0;
    assert(!SCR_UseHandheldScores(240, 240));
    check_bounds = strings_too = false;
    puts("Gamebird scores: large type, long names, team totals, local slots and shop clearance passed");
}

static void test_match_table(void)
{
    static const int sizes[][2] = {{1920, 1080}, {3840, 2160}, {1366, 768}, {1280, 1024}, {1280, 720},
        {800, 600}, {640, 480}, {480, 270}, {320, 240}};
    char layout[1024] = "client 0 32 1 7 20 1 " DM_TABLE_LAYOUT "12";
    const char *cut[] = {"", "\n// dmtable 2 1 0 7 1 1 0\n", "\n// dmtable 1 1 0 7 1 1 0", "\n// dmtable 13 1\n",
        "\n// dmtable 0\n", "\n// dmtable 1 1 -4 7 1 1 0\n", "\n// dmtable 1 1 256 7 1 1 0\n", "\n// dmtable x\n"};

    for (int i = 0; i < 12; ++i)
        Q_strlcat(layout, va(" %d %d %d 9999 9999 %d", i + 1, i, -99999, i < 5 ? 0 : 1 + i % 2), sizeof(layout));
    Q_strlcat(layout, "\n", sizeof(layout));
    for (int i = 0; i < ARRLEN(sizes); ++i)
    {
        for (int teams = 0; teams < 2; ++teams)
        {
            match_setup(sizes[i][0], sizes[i][1], "100 0 1");
            cl.frame.playerstate.stats[STAT_LAYOUTS] |= LAYOUT_LOCAL_SHOP | (teams ? LAYOUT_TEAM_DEATHMATCH : 0);
            cl.frame.playerstate.stats[STAT_TEAM_RED_SCORE] = 45;
            Q_strlcpy(cl.layout, layout, sizeof(cl.layout));
            check_bounds = true;
            SCR_DrawLayout();
            check_letters();
            assert(strstr(rendered_text, "KingoftheHill") && strstr(rendered_text, "Mia"));
            if (sizes[i][0] > 480)
                assert(strstr(rendered_text, "FIRSTTO100") && strstr(rendered_text, "ENTER:SHOP"));
            /* The hint would say it twice. */
            int before = text_length;
            SCR_DrawRespawnHint(&cl.frame.playerstate, false, 0, 0, viddef.width, viddef.height);
            assert(text_length == before);
        }
    }
    /* Let go: nothing is drawn while the server's answer is on its way. */
    match_setup(1920, 1080, "100 0 1");
    scores_released = true;
    SCR_DrawLayout();
    assert(!text_length && !fills);
    scores_released = false;
    /* A cut or strange comment leaves the older drawing. */
    for (int i = 0; i < ARRLEN(cut); ++i)
    {
        match_setup(1920, 1080, "100 0 1");
        Q_strlcpy(cl.layout, cut[i], sizeof(cl.layout));
        assert(!SCR_DrawMatchLayout(cl.layout, &cl.frame.playerstate, 0, NULL, 0, 0, 1920, 1080));
    }
    /* So does an older server. */
    match_setup(1920, 1080, "");
    assert(!SCR_DrawMatchLayout(layout, &cl.frame.playerstate, 0, NULL, 0, 0, 1920, 1080));
    check_bounds = false;

    match_goal_t goal;
    match_setup(1920, 1080, "0 7.5 0");
    assert(SCR_MatchGoal(&goal) && !goal.limit && goal.minutes == 7.5f && !goal.kill);
    assert(!strcmp(SCR_MatchGoalWords(&goal), "MOST POINTS"));
    puts("Score table: letters apart at every size, teams, shop, cut comments and older servers passed");
}

static void draw_death(int width, int height, const char *comment, int layouts, int sprues)
{
    match_setup(width, height, "100 0 1");
    cl.frame.playerstate.stats[STAT_HEALTH] = -20;
    cl.frame.playerstate.stats[STAT_LAYOUTS] |= layouts;
    cl.frame.playerstate.stats[STAT_SPRUES_LOW] = sprues;
    Com_sprintf(cl.layout, sizeof(cl.layout), "client 0 32 1 7 20 1 \n// dmdeath %s\n// dmtable 1 1 3 7 1 1 0\n", comment);
    SCR_DrawLayout();
}

static void test_match_death(void)
{
    static const int sizes[][2] = {{1920, 1080}, {3840, 2160}, {1280, 720}, {800, 600}, {640, 480}, {480, 270}, {320, 240}};
    static const char widest[] = "2 0 \"WWWWWWWWWWWWWWW CAUGHT YOU\" \"WITH THE Double Barrel Shotgun\"";

    keybindings[K_MOUSE1] = "+attack";
    check_bounds = true;
    for (int i = 0; i < ARRLEN(sizes); ++i)
    {
        draw_death(sizes[i][0], sizes[i][1], widest, LAYOUT_RESPAWN_SHOP, 30000);
        check_letters();
        assert(strstr(rendered_text, "WWWWWWWWWWWWWWWCAUGHTYOU") && strstr(rendered_text, "WITHTHEDoubleBarrelShotgun"));
        assert(strstr(rendered_text, "LEFTCLICK") && strstr(rendered_text, "JUMPBACKIN"));
        assert(strstr(rendered_text, "ENTER") && strstr(rendered_text, "SPEND30000SPRUES"));
        assert(!strstr(rendered_text, "SCORE")); /* The table waits for its key. */
    }
    check_bounds = false;
    draw_death(1920, 1080, "-1 3 \"YOU FELL TOO FAR\" \"\"", 0, 75);
    assert(strstr(rendered_text, "YOUFELLTOOFAR") && strstr(rendered_text, "BACKIN3S") && !strstr(rendered_text, "SPEND") && !strstr(rendered_text, "CLICK"));
    draw_death(1920, 1080, "-1 -1 \"YOU ARE DOWN\" \"\"", 0, 0);
    assert(strstr(rendered_text, "OUTUNTILTHENEXTROUND"));
    draw_death(1920, 1080, "-1 1 \"YOU ARE DOWN\" \"\"", LAYOUT_LOCAL_SHOP | LAYOUT_RESPAWN_SHOP, 0);
    assert(strstr(rendered_text, "JUMPBACKIN") && strstr(rendered_text, "OPENTHESHOP"));
    /* With the key held the table says how to come back. */
    scores_held = true;
    draw_death(1920, 1080, widest, LAYOUT_RESPAWN_SHOP, 75);
    assert(strstr(rendered_text, "SCORE") && strstr(rendered_text, "LEFTCLICK:JUMPBACKINENTER:SHOP"));
    assert(!strstr(rendered_text, "CAUGHT"));
    scores_held = false;
    /* The menu lies over it: no second set of words, and no older hint either. */
    keydest_t dest = cls.key_dest;
    cls.key_dest = key_menu;
    draw_death(1920, 1080, widest, LAYOUT_RESPAWN_SHOP, 75);
    SCR_DrawRespawnHint(&cl.frame.playerstate, false, 0, 0, 1920, 1080);
    assert(!text_length && !fills);
    cls.key_dest = dest;
    /* A killer who cannot be drawn is nobody; a broken comment is no card. */
    draw_death(1920, 1080, "999 0 \"X GOT YOU\" \"\"", 0, 0);
    assert(strstr(rendered_text, "XGOTYOU"));
    for (int i = 0; i < 3; ++i)
    {
        draw_death(1920, 1080, ((const char *[]){"", "2 0", "2 0 \"\" \"\""})[i], 0, 0);
        assert(strstr(rendered_text, "SCORE"));
    }
    keybindings[K_MOUSE1] = NULL;
    puts("Death card: killer, weapon, wait, shop, held scores and broken comments passed");
}

/* What stands on top of the screen in one mode. */
static const char *strip(int mode, int layouts)
{
    cl.frame.playerstate.stats[STAT_MATCH_MODE] = mode;
    cl.frame.playerstate.stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH | layouts;
    cell_count = text_rows = text_length = fills = 0;
    rendered_text[0] = 0;
    if (!SCR_DrawObjective(&cl.frame.playerstate, 0, 18, 1920, 3))
        assert(!fills && !text_length);
    return rendered_text;
}
#define STRIP(mode, layouts, words) \
    do { if (strcmp(strip(mode, layouts), words)) { fprintf(stderr, "%s: %s\n", words, rendered_text); abort(); } } while (0)

static void test_match_hud(void)
{
    enum { TEAMS = LAYOUT_TEAM_DEATHMATCH };
    static const int sizes[][2] = {{1920, 1080}, {3840, 2160}, {1440, 1080}, {1280, 720}, {800, 600}, {640, 480}};
    short *stats = cl.frame.playerstate.stats;

    check_bounds = strings_too = true;
    match_setup(1920, 1080, "100 0 1");
    stats[STAT_OBJECTIVE_TIME] = 50;
    stats[STAT_OBJECTIVE_A + 1] = stats[STAT_OBJECTIVE_B + 1] = 0;
    stats[STAT_OBJECTIVE_A] = 400;
    /* Nothing where the marker or the score card says enough. */
    STRIP(MATCH_DEATHMATCH, 0, "");
    STRIP(MATCH_DEATHMATCH, TEAMS, "");
    STRIP(MATCH_HILL, 0, "");
    STRIP(MATCH_HILL, TEAMS, "");
    stats[STAT_OBJECTIVE] = PP_TEAM_GREEN << 4 | FLAG_TAKEN << 2;
    stats[STAT_OBJECTIVE_B] = -400;
    STRIP(MATCH_CTF, TEAMS, "GHOMERTAKENBEHIND");
    stats[STAT_OBJECTIVE] = ROUND_LIVE;
    stats[STAT_OBJECTIVE_TIME] = 130;
    stats[STAT_OBJECTIVE_A] = 5;
    STRIP(MATCH_SURVIVAL, 0, "SURVIVAL5ALIVE2:10");
    STRIP(MATCH_ZOMBIES, 0, "SURVIVE5LEFT2:10");
    /* The table and the death card take its place, except for who is out. */
    STRIP(MATCH_ZOMBIES, 1, "");
    stats[STAT_HEALTH] = 0;
    STRIP(MATCH_ZOMBIES, 0, "");
    STRIP(MATCH_SURVIVAL, 1, "OUT5ALIVE2:10");
    scores_held = true;
    STRIP(MATCH_SURVIVAL, 1, "");
    scores_held = false;
    stats[STAT_HEALTH] = 100;
    /* An older server sends no goal, so there is no score card either. */
    Q_strlcpy(cl.configstrings[CS_MATCH_GOAL], "", MAX_QPATH);
    stats[STAT_OBJECTIVE] = HILL_CONTESTED;
    assert(!strncmp(strip(MATCH_HILL, 0), "HILLCONTESTED130s", 17));

    /* Everything on the screen at once, at its widest. */
    for (int i = 0; i < ARRLEN(sizes); ++i)
    {
        for (int teams = 0; teams < 2; ++teams)
        {
            match_setup(sizes[i][0], sizes[i][1], "99999 120 1");
            stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH | (teams ? TEAMS : 0);
            stats[STAT_MATCH_MODE] = MATCH_CTF;
            stats[STAT_OBJECTIVE] = PP_TEAM_GREEN << 4 | CTF_CARRYING | FLAG_TAKEN;
            stats[STAT_OBJECTIVE_A] = -400;
            stats[STAT_OBJECTIVE_A + 2] = -400;
            stats[STAT_FRAGS] = -12345;
            stats[STAT_RIVAL_SCORE] = -9999;
            stats[STAT_RIVAL_PLAYER] = 5;
            Q_strlcpy(cl.configstrings[CS_IMAGES + 1], PP_SPRUES_ICON, MAX_QPATH);
            Q_strlcpy(cl.configstrings[CS_IMAGES + 2], "a_grenades", MAX_QPATH);
            stats[STAT_SPRUES_ICON] = 1;
            stats[STAT_SPRUES_HIGH] = 100;
            stats[STAT_GRENADE_ICON] = stats[STAT_AMMO_ICON] = 2;
            stats[STAT_ARMOR] = stats[STAT_AMMO] = 200;
            stats[STAT_GRENADES] = 50;
            arrival = "YOU OWN EVERYTHING. 2000000000 SPRUES. WWWWWWWWW";
            assert(SCR_DrawMatchHUD(&cl.frame.playerstate, SCR_GetHUDScale()));
            SCR_DrawCornerBar(&cl.frame.playerstate, SCR_GetHUDScale());
            check_letters();
            assert(strstr(rendered_text, "FIRSTTO99999") && strstr(rendered_text, "-12345"));
            assert(strstr(rendered_text, "RECOVEROURSBEHINDDOWN"));
        }
    }
    check_bounds = strings_too = false;
    arrival = NULL;

    /* The longest name never runs into its score, which is drawn before it. */
    for (int i = 0; i < ARRLEN(sizes); ++i)
    {
        match_setup(sizes[i][0], sizes[i][1], "100 0 1");
        stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH;
        stats[STAT_RIVAL_SCORE] = 100;
        stats[STAT_RIVAL_PLAYER] = 5;
        assert(SCR_DrawMatchHUD(&cl.frame.playerstate, SCR_GetHUDScale()));
        int first = 0, run = 0;
        for (int j = 0; j < cell_count && run < 15; ++j)
            if (cells[j][3] != 'W') run = 0;
            else if (!run++) first = j;
        assert(run < 15 || (first >= 3 && cells[first - 3][3] == '1' &&
            cells[first + 14][0] + cells[first + 14][2] + cells[first][2] / 2 <= cells[first - 3][0]));
        if (sizes[i][0] >= 640) assert(run == 15);
    }

    char line[80];
    match_setup(960, 540, "100 0 1");
    stats[STAT_FRAGS] = 12;
    assert(SCR_MatchScoreLine(&cl.frame.playerstate, line, sizeof(line)) && !strcmp(line, "YOU 12  FIRST TO 100"));
    stats[STAT_RIVAL_SCORE] = 37;
    stats[STAT_RIVAL_PLAYER] = 4;
    assert(SCR_MatchScoreLine(&cl.frame.playerstate, line, sizeof(line)) && !strcmp(line, "YOU 12  Mia 37  FIRST TO 100"));
    puts("Match HUD: strip only where it is needed, score card and corner bar apart from it passed");
}

static void test_monstrosity(void)
{
    setup(480, 270);
    centity_t entities[3] = {0};
    guest.entities = entities;
    guest.entity_count = 3;
    guest.playernum = 1;
    guest.frame.serverframe = entities[2].serverframe = 12;
    entities[2].monster_start = 1200;
    short *stats = guest.frame.playerstate.stats;
    stats[STAT_HEALTH] = 600;
    stats[STAT_MATCH_MODE] = MATCH_ZOMBIES;
    stats[STAT_OBJECTIVE_A+1] = 1;
    stats[STAT_DM_ULTIMATE] = ZULT_MONSTROSITY;
    stats[STAT_DM_CHARGE] = -60;
    cl.time = 1400;
    SCR_DrawMonsterChange(0, 0, 0, 240, 135);
    assert(!splashes);
    for (cl.time = 1200; cl.time < 1980; ++cl.time)
        SCR_DrawMonsterChange(1, 240, 135, 240, 135);
    assert(splashes && ui_opacity == 1);
    splashes = 0;
    SCR_DrawMonsterChange(1, 240, 135, 240, 135);
    cl.time = 1400;
    stats[STAT_HEALTH] = 0;
    SCR_DrawMonsterChange(1, 240, 135, 240, 135);
    assert(!splashes);
    guest.entities = NULL;
    puts("Monstrosity splatter stays in its viewport, clears the reticle and expires");
}

static void draw_awards(int width, int height, int before, int after, const char *next, const char *comments)
{
    match_setup(width, height, "100 0 1");
    compact_hud.value = width <= 240;
    Com_sprintf(cl.layout, sizeof(cl.layout), "dmawards %d %d xv 16 yv 16 string2 \"MATCH AWARDS\" ", before, after);
    for (int i = 0; i < DM_AWARD_COUNT; ++i)
        Q_strlcat(cl.layout, va("yv %d string2 \"Most Sprues Found  +250\" yv %d string \"WWWWWWWW & 11 more (100000)\" ",
            42 + i * 25, 52 + i * 25), sizeof(cl.layout));
    Q_strlcat(cl.layout, va("yv 220 string \"%s\" ", next), sizeof(cl.layout));
    Q_strlcat(cl.layout, comments, sizeof(cl.layout));
    cl.frame.playerstate.stats[STAT_DM_INTERMISSION] = 105;
    cl.time = cl.frame.servertime;
    SCR_DrawDeathmatchAwards(cl.layout, &cl.frame, 0, 0, width, height);
}

static void test_match_awards(void)
{
    static const char table[] = "\n// dmtable 6 1 0 99999 9999 9999 0 2 1 -9999 1 1 0 2 2 5 1 1 0 4 4 1 1 1 0 5 5 1 1 1 0 9 3 -10000 9999 9999 0\n";
    static const int sizes[][2] = {{1920, 1080}, {3840, 2160}, {1366, 768}, {1280, 720}, {800, 600}, {640, 480}, {320, 240}};

    check_bounds = true;
    for (int i = 0; i < ARRLEN(sizes); ++i)
    {
        for (int wide = 0; wide < 2; ++wide)
        {
            draw_awards(sizes[i][0], sizes[i][1], 0, 1500, "Quartermaster opens next", wide ? "" : table);
            check_letters();
            assert(strstr(rendered_text, "IN AWARDS"));
            assert(strstr(rendered_text, "WWWWWWWW & 11 more (100000)") || strstr(rendered_text, "WWWWWWWW&11more(100000)"));
            assert(!strstr(rendered_text, "9999KILLS,9999DEATHS") == (wide || sizes[i][0] == 320));
            assert(!strstr(rendered_text, "YOU") == (wide || sizes[i][0] == 320));
        }
    }
    draw_awards(240, 240, 40, 1540, "Quartermaster opens next",
        DM_BEST_LAYOUT "\"YOUR BEST: 10\" \"TO BEAT: 20, SOMEONE\"\n");
    check_letters();
    assert(strstr(rendered_text, "MATCHCOMPLETE") && strstr(rendered_text, "YOURBEST"));
    assert(strstr(rendered_text, "WWWWWWWW+11(100000)") && strstr(rendered_text, "+250"));
    assert(strstr(rendered_text, "1540") && strstr(rendered_text, "+1500INAWARDS"));
    for (int i = 0; i < cell_count; ++i)
        assert(cells[i][2] >= 10);
    draw_awards(240, 240, 40, 40, "Quartermaster opens next",
        DM_WINNER_LAYOUT "2 10 \"Olive\" \"Scout\" 0 1\n");
    check_letters();
    assert(strstr(rendered_text, "MATCHAWARDS") && strstr(rendered_text, "SHOPOPENSNEXT"));
    draw_awards(240, 240, -1, 0, "Next round starting soon", "");
    check_letters();
    assert(!strstr(rendered_text, "NEXTROUND"));
    draw_awards(120, 120, 40, 1540, "Quartermaster opens next", "");
    check_letters();
    assert(strstr(rendered_text, "Sprues") && strstr(rendered_text, "+250"));
    assert(strstr(rendered_text, "(100000)") && strstr(rendered_text, "1540 +1500"));
    for (int i = 0; i < cell_count; ++i)
        assert(cells[i][2] >= 8);
    draw_awards(1920, 1080, 40, 40, "Quartermaster opens next", table);
    assert(strstr(rendered_text, "SHOP OPENS NEXT") && !strstr(rendered_text, "IN AWARDS"));
    assert(strstr(rendered_text, "1KILL,1DEATH"));
    draw_awards(1920, 1080, 40, 40, "Next round starting soon", "");
    assert(strstr(rendered_text, "NEXT ROUND SOON"));
    /* Letters of a broken size would show slivers of their neighbours. */
    for (int i = 0; i < cell_count; ++i)
        assert(cells[i][2] > 0);
    /* The packet with the awards got lost: the scores sent before are not drawn in their place. */
    Com_sprintf(cl.layout, sizeof(cl.layout), "client 0 32 1 0 22 0 %s", table);
    rendered_text[0] = '\0';
    fills = text_length = cell_count = 0;
    SCR_DrawDeathmatchAwards(cl.layout, &cl.frame, 0, 0, 1920, 1080);
    assert(!fills && !text_length && !cell_count);
    check_bounds = false;
    puts("Match awards: final scores beside them, no gain, late awards, and screens too small passed");
}

static void test_small_text(void)
{
    setup(240, 240);
    strings_too = true;
    player_state_t *ps = &cl.frame.playerstate;
    short *s = ps->stats;
    s[STAT_LAYOUTS] = LAYOUT_DEATHMATCH | LAYOUT_TEAM_DEATHMATCH | LAYOUT_HELICOPTER_PILOT;
    s[STAT_MATCH_MODE] = MATCH_CTF;
    s[STAT_OBJECTIVE] = (PP_TEAM_GREEN << 4) | CTF_CARRYING | FLAG_TAKEN;
    s[STAT_OBJECTIVE_A] = -400;
    s[STAT_OBJECTIVE_A+2] = -180;
    s[STAT_TEAM_GREEN_SCORE] = 200;
    s[STAT_TEAM_RED_SCORE] = 113;
    s[STAT_DM_PERKS] = 31;
    s[STAT_DM_ULTIMATE] = ULT_MEDIC;
    s[STAT_DM_CHARGE] = 50;
    s[STAT_VEHICLE_SECONDS] = 30;
    s[STAT_AMMO] = -1;
    SCR_DrawStats();
    check_letters();
    assert(strstr(rendered_text, "RECOVER OURS") && strstr(rendered_text, "BEHIND DOWN"));
    assert(strstr(rendered_text, "REMAININGFUEL") && strstr(rendered_text, "ULT"));
    for (int i = 0; i < cell_count; ++i)
        if (cells[i][1] < 120) assert(cells[i][2] >= 8);
    setup(240, 240);
    s[STAT_MATCH_MODE] = MATCH_CTF;
    s[STAT_OBJECTIVE] = (PP_TEAM_GREEN << 4) | CTF_CARRYING | FLAG_TAKEN;
    s[STAT_OBJECTIVE_A] = -400;
    assert(SCR_DrawObjective(ps, 120, 120, 120, .5f));
    check_letters();
    assert(strstr(rendered_text, "RECOVER OURS") && strstr(rendered_text, "BEHIND"));
    for (int i = 0; i < cell_count; ++i)
        assert(cells[i][0] >= 120 && cells[i][1] >= 120 && cells[i][2] >= 8);
    setup(240, 240);
    SCR_RangeHUD("\"23.4s   2/ 6 HIT   3 FIRED\" \"Bank around cover  /  USE exits\"", 0, 0, 240, 240);
    check_letters();
    for (int i = 0; i < cell_count; ++i)
        assert(cells[i][1] >= 55 && cells[i][2] >= 8);
    setup(240, 240);
    SCR_ExecuteLayoutString("xv 32 yv 8 picn help xv 202 yv 12 string2 \"medium\" "
        "xv 0 yv 24 cstring2 \"Operation Garden Ghost\" xv 0 yv 54 cstring2 \"Stop the convoy\" "
        "xv 0 yv 110 cstring2 \"Take the bridge\" xv 50 yv 164 string2 \"kills goals secrets\" "
        "xv 50 yv 172 string2 \"3/ 20  1/3 0/2\" ");
    check_letters();
    assert(strstr(rendered_text, "Stop the convoy") && strstr(rendered_text, "3/20"));
    for (int i = 0; i < cell_count; ++i) assert(cells[i][2] >= 8);
    strings_too = false;
    puts("Gamebird objectives, vehicle fuel, custom loadouts, range and mission text passed");
}

static void test_hdmi_safe_area(void)
{
    setup(640, 480);
    assert(setenv("GAMEBIRD_TV_MODE", "0", 1) == 0);
    SCR_DrawStats();
    assert(icon_x[3] + 32 == 636 && icon_y[3] == 4);
    assert(icon_y[0] + 32 == 476);

    assert(setenv("GAMEBIRD_TV_MODE", "1", 1) == 0);
    setup(640, 480);
    SCR_DrawStats();
    assert(icon_x[3] + 32 == 604 && icon_y[3] == 28);
    assert(icon_y[0] + 32 == 452);
    assert(icon_x[1] - icon_x[0] == 192 && icon_x[2] - icon_x[1] == 192);

    /* Keep the divider fixed. Only the outer edges need the TV inset. */
    for (int row = 0; row < 2; ++row)
    {
        ss_viewport_t full = {.y = 240 * row, .w = 640, .h = 240, .active = true};
        ss_viewport_t safe = SCR_GameBirdHUDViewport(full);
        assert(safe.x == 32 && safe.w == 576 && safe.h == 216);
        assert(safe.y == (row ? 240 : 24) && safe.active);
        assert(full.y == 240 * row && full.w == 640 && full.h == 240);
        for (int column = 0; column < 2; ++column)
        {
            ss_viewport_t tile = {.x = 320 * column, .y = 240 * row, .w = 320, .h = 240};
            tile = SCR_GameBirdHUDViewport(tile);
            assert(tile.x == (column ? 320 : 32) && tile.w == 288);
            assert(tile.y == safe.y && tile.h == safe.h);
        }
    }
    setup(240, 240);
    SCR_DrawStats();
    assert(icon_y[3] == 4 && icon_x[3] + 24 == 236);
    assert(unsetenv("GAMEBIRD_TV_MODE") == 0);
    puts("HDMI HUD bounds and split dividers passed at 640x480");
}

int main(void)
{
    test_hdmi_safe_area();
    setup(240, 240);
    check_bounds = true;
    player_state_t current = {.gunindex = 1}, previous = current;
    measuring_bloom = true;
    bloom_left = 240;
    SCR_DrawBloom(120, 120, 1, &current, &previous, 1);
    assert(bloom_left == 240);
    current.stats[STAT_WEAPON_BLOOM] = 2000;
    SCR_DrawBloom(120, 120, 1, &current, &previous, .25f);
    int partial = bloom_right;
    assert(partial > 125 && bloom_left + bloom_right == 240);
    SCR_DrawBloom(120, 120, 1, &current, &previous, 1);
    assert(bloom_right > partial && bloom_left + bloom_right == 240);
    bloom_right = 0;
    SCR_DrawBloom(120, 120, 1, &previous, &current, .75f);
    assert(bloom_right == partial);
    bloom_right = 0;
    previous.gunindex = 2;
    SCR_DrawBloom(120, 120, 1, &previous, &current, .25f);
    assert(!bloom_right);
    current.gunindex = previous.gunindex = 0;
    SCR_DrawBloom(120, 120, 1, &current, &previous, 1);
    assert(!bloom_right); /* No handheld weapon or mount. */
    current.stats[STAT_DM_MOUNT] = previous.stats[STAT_DM_MOUNT] = 12;
    SCR_DrawBloom(120, 120, 1, &current, &previous, .25f);
    assert(bloom_right == partial);
    bloom_right = 0;
    previous.stats[STAT_DM_MOUNT] = 13;
    SCR_DrawBloom(120, 120, 1, &previous, &current, .25f);
    assert(!bloom_right); /* Never carry arcs between stations. */
    measuring_bloom = false;
    player_state_t radio = {.gunindex = 1};
    radio.stats[STAT_RADIO_CALLS] = 2;
    radio.stats[PP_STRIKE_STAT(radio.stats)] = STRIKE_NO_PASS;
    SCR_DrawBloom(120, 120, 1, &radio, NULL, 1);
    assert(!strcmp(meter_label, "AIR x2 UNSAFE"));
    radio.stats[PP_STRIKE_STAT(radio.stats)] = STRIKE_AIR;
    SCR_DrawBloom(120, 120, 1, &radio, NULL, 1);
    assert(!strcmp(meter_label, "AIR x2 READY"));
    radio.stats[STAT_LAYOUTS] = LAYOUT_DEATHMATCH;
    radio.stats[PP_STRIKE_STAT(radio.stats)] = STRIKE_AIR;
    meter_label[0] = 0;
    SCR_DrawBloom(120, 120, 1, &radio, NULL, 1);
    assert(!meter_label[0]); /* A match objective may reuse the same stat. */
    setup(240, 240);
    SCR_DrawStats();
    assert(draws > 10);
    assert(icon_x[1] - icon_x[0] == 80 && icon_x[2] - icon_x[1] == 80);
    assert(icon_y[0] == icon_y[1] && icon_y[1] == icon_y[2]);
    assert(icon_y[0] > 200 && icon_y[3] == 4 && icon_x[3] > 200);
    setup(240, 240);
    Q_strlcpy(cl.configstrings[CS_IMAGES + 4], "a_throwable_mine", MAX_QPATH);
    cl.frame.playerstate.stats[STAT_GRENADES] = 2;
    SCR_DrawStats();
    assert(icon_y[3] == 4 && icon_x[3] > 200);
    /* Ammo-less pistol leaves its column empty, without a zero or flash. */
    setup(240, 240);
    cl.frame.playerstate.stats[STAT_AMMO] = -1;
    SCR_DrawStats();
    assert(icon_x[0] >= 0 && icon_x[1] >= 0 && icon_x[2] == -1);
    /* An actually empty ammo-consuming weapon still displays zero ammo. */
    setup(240, 240);
    cl.frame.playerstate.stats[STAT_AMMO] = 0;
    SCR_DrawStats();
    assert(icon_x[2] >= 0);
    hud_scale.value = 0;
    draws = 0;
    SCR_DrawStats();
    assert(draws == 0);

    setup(320, 240);
    SCR_DrawStats();
    assert(icon_x[0] >= 0 && icon_x[2] + 32 <= 320 && icon_y[3] == 4);

    setup(240, 240);
    player_state_t *ps = &cl.frame.playerstate;
    ps->stats[STAT_SPRUES_ICON] = 5;
    ps->stats[STAT_SPRUES_LOW] = -1;
    ps->stats[STAT_SPRUES_HIGH] = -1;
    Q_strlcpy(cl.configstrings[CS_IMAGES + 5], PP_SPRUES_ICON, MAX_QPATH);
    SCR_DrawGrenadeHUD(ps, 236, 4, 0.75f);
    assert(!strcmp(digits, "999") && digit_scale == 0.75f);
    SCR_DrawSpruesHUD(ps, 236, 31, 0.75f, false);
    assert(!strcmp(digits, "9994294967295") && digit_scale == 0.75f);
    assert(last_x == icon_x[3] && last_y == 31);
    SCR_DrawSpruesHUD(ps, 236, 31, 0.75f, true);
    assert(digit_scale == 0.5f);
    SCR_DrawHUDStat(236, 4, 4, "AM", 50, true, 0.75f);
    assert(digit_scale == 0.75f && !strcmp(digits + digit_count - 2, "50"));
    assert(fills == 0 && fields == 0);

    setup(240, 240);
    SCR_ExecuteLayoutString("xv 32 yv 8 picn help");
    assert(last_x == 24 && last_y == 36 && last_w == 192 && last_h == 144);
    check_text_bounds = true;
    SCR_ExecuteLayoutString("xv 0 yv 24 cstring2 \"Mission 01: Operation Sandstorm\" "
        "xv 0 yv 54 cstring2 \"Infiltrate Sandcastle One via the broken wall or drainage pipe. Destroy its communications radio.\"");
    assert(text_rows >= 4 && text_y + 6 <= 112);
    assert(strstr(rendered_text, "Mission 01: Operation Sandstorm"));
    assert(strstr(rendered_text, "Infiltrate Sandcastle One via the broken wall or drainage pipe. Destroy its communications radio."));
    text_rows = text_length = 0;
    SCR_ExecuteLayoutString("xv 0 yv 54 cstring \"ABCDEFGHIJKLMNOPQRSTUVWXYZABCDEFGHIJKLMNOPQRSTUVWXYZABCDEFGHIJKLM\"");
    assert(text_rows == 3);
    check_text_bounds = false;
    compact_hud.value = 0;
    check_bounds = false;
    SCR_ExecuteLayoutString("xv 32 yv 8 picn help");
    assert(last_x == -8 && last_y == 8 && last_w == 256 && last_h == 192);
    text_rows = text_length = 0;
    SCR_ExecuteLayoutString("xv 0 yv 54 cstring2 \"Infiltrate Sandcastle One via the broken wall or drainage pipe. Destroy its communications radio.\"");
    assert(text_rows == 1);
    test_round_results();
    test_center_messages();
    test_quartermaster_purchase();
    test_respawn_shop();
    setup(240, 240);
    check_bounds = check_range_bounds = true;
    char hint[] = "\"Meet the General\" \"Leave the barracks and turn right\" \"Shop with Sprues\"";
    keybindings['f'] = "+use";
    SCR_BaseHint(hint, &cl.frame, 0, 0, 240, 240);
    assert(strstr(rendered_text, "Meet the General") && strstr(rendered_text, "turn right"));
    assert(strstr(rendered_text, "[F] Shop with Sprues"));
    keybindings['f'] = NULL;
    setup(240, 240);
    guest.active = true;
    guest.device_index = 2;
    SCR_BaseHint(hint, &guest.frame, 0, 0, 240, 240);
    assert(strstr(rendered_text, "[Mod] Shop with Sprues"));
    guest.active = false;
    guest.device_index = 0;
    setup(240, 240);
    char range[] = "2 \"Double Barrel Shotgun\" \"Recruit / MEDIUM\" \"GOLD   910 PTS   12.5s\" "
        "\"EASY    Scatter line    4 HIT 32s\" \"MEDIUM  Pop ups    5 HIT 28s\" "
        "\"HARD    Double take    6 HIT 24s\" \"Set the first score\" \"Silver 670   /   Gold 850\" "
        "\"YOUR BEST  NONE      GOLD +25 SPRUES\" 2 1 -1";
    SCR_DrawRange(range, 0, 0, 240, 240, true);
    assert(strstr(rendered_text, "Double Barrel Shotgun") && strstr(rendered_text, "GOLD"));
    assert(strstr(rendered_text, "HARD") && strstr(rendered_text, "A START"));
    assert(strstr(rendered_text, "YOUR BEST  NONE") && strstr(rendered_text, "GOLD +25 SPRUES"));
    assert(range_badges[2] == 91 && range_badges[1] == 111 && !range_badges[0]);
    setup(240, 240);
    char award[] = "rangeaward 2 977 1 25 125 \"Double Barrel Shotgun / MEDIUM\" \"3.6s\" \"100%\" \"4 HITS   0 MISSES\" "
        "\"GOLD CLAIMED\" \"Unlocked Bays 07 to 10\"";
    cls.realtime = 700;
    SCR_QuartermasterPurchase(award, &cl.qm_purchase);
    assert(cl.qm_purchase.start_time == 700);
    SCR_DrawRangeAward(award + strlen(range_award_prefix), SCR_RangeCanvas(0, 0, 240, 240), 1200, true);
    assert(strstr(rendered_text, "TRIAL COMPLETE") && strstr(rendered_text, "GOLD"));
    assert(strstr(rendered_text, "977 PTS") && strstr(rendered_text, "NEW DRILL RECORD"));
    assert(strstr(rendered_text, "100%") && strstr(rendered_text, "+25 SPRUES"));
    assert(strstr(rendered_text, "BALANCE 125") && strstr(rendered_text, "A CONTINUE"));
    assert(strstr(rendered_text, "Unlocked Bays 07 to 10"));
    setup(480, 270);
    char repeat[] = "1 777 0 0 125 \"Shotgun / EASY\" \"5.2s\" \"80%\" \"4 HITS   1 MISS\" \"73 PTS TO GOLD\"";
    SCR_DrawRangeAward(repeat, SCR_RangeCanvas(0, 0, 480, 270), 285, false);
    assert(strstr(rendered_text, "SILVER") && strstr(rendered_text, "73 PTS TO GOLD"));
    assert(strstr(rendered_text, "ENTER CONTINUE") && !strstr(rendered_text, "NEW DRILL RECORD"));
    check_bounds = check_range_bounds = false;
    test_loadout();
    test_campaign_shop();
    test_bag_navigation();
    test_climbing_claw();
    test_small_text();
    test_match_awards();
    test_tank_hud();
    test_monstrosity();
    test_hill_marker();
    test_handheld_scores();
    test_match_table();
    test_match_death();
    test_match_hud();

    /* The debug graph must read consecutive samples after multiple wraps. */
    cvar_t height = {.value = 32}, scale = {.value = 1}, shift = {0};
    scr_graphheight = &height;
    scr_graphscale = &scale;
    scr_graphshift = &shift;
    scr_vrect.width = graph_columns = 160;
    scr_vrect.height = 100;
    for (int i = 1; i <= 4097; i++)
        SCR_DebugGraph(1, i);
    SCR_DrawDebugGraph();
    assert(graph_columns == 0);
    puts("Game Bird HUD bounds, stat columns, grenade placement and word-wrapped mission help passed");
    puts("Quartermaster upgrade pop, balance countdown and consecutive purchases passed");
    return 0;
}
