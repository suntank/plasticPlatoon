/* Exercise a complete TV split pass. The server sends basehint as an
 * overlay after the HUD, so testing either drawing function alone misses
 * the shop prompt covering the meter and directions covering health. */
#include "../../src/client/cl_screen.c"
#include "../../src/client/cl_splitscreen.c"
#include <assert.h>

client_static_t cls;
client_state_t cl;
viddef_t viddef;
centity_t *cl_entities;
int cl_numentities;
entity_state_t cl_parse_entities[MAX_PARSE_ENTITIES];
char *keybindings[K_LAST];
static cvar_t zero, one = {.value = 1};
cvar_t *crosshair_scale = &one, *crosshair = &one;
cvar_t *cl_paused = &zero, *cl_timedemo = &zero;

static const char *const icons[] = {
	"i_health", "a_bullets", "a_grenades", PP_SPRUES_ICON, "w_blaster", "i_jacketarmor", "p_quad"
};

typedef struct
{
	int stats, badges, bars, hooks, reticles, last_y, used;
	char text[512];
} view_trace_t;

static view_trace_t views[SS_MAX_LOCAL_PLAYERS];
static int players, checked;
static int horizontal, vertical, blank, panel_draws, panel_letters;
static qboolean hud_started, overlay;
static qboolean deathmatch;
static byte pixels[480][640];
enum { PANEL = 1, GLYPH, ICON, BAR };

/* The surface behind a label and the bar behind its progress fill are
 * intentional. A later overlay may never paint over an icon or glyph. */
static int
record_box(int x, int y, int w, int h, int kind)
{
	hud_started = true;
	int seat = (y >= 240 ? (players == 2 ? 1 : 2) : 0) + (players > 2 && x >= 320);
	assert(seat < players && w > 0 && h > 0);
	assert(x >= 24 && x + w <= 616 && y >= 24 && y + h <= 456);
	assert(y + h <= 239 || y >= 241);
	assert(players == 2 || x + w <= 314 || x >= 326);
	for (int j = y; j < y + h; ++j)
		for (int i = x; i < x + w; ++i)
		{
			int old = pixels[j][i];
			if (old && !(old == PANEL && (kind == GLYPH || kind == BAR)))
			{
				fprintf(stderr, "%dp P%d collision at %d,%d, layer %d over %d\n",
					players, seat + 1, i, j, kind, old);
				abort();
			}
			pixels[j][i] = kind;
		}
	return seat;
}

static void
check_bottom(int seat, int y, int height)
{
	int bottom = ss_state.viewports[seat].y == 0 ? 240 : 456;
	int gap = bottom - (y + height);
	assert(gap >= 4 && gap <= 10);
}

void
Draw_Fill(int x, int y, int w, int h, int color)
{
	/* A late clear hides the right half of the result in three-player mode. */
	if (color == 8 && (w == 640 || h == 480))
	{
		assert(!hud_started && !overlay);
		if (w == 640) { assert(x == 0 && y == 239 && h == 2); horizontal++; }
		else { assert(y == 0 && x == 319 && w == 2); vertical++; }
		return;
	}
	if (players == 3 && x == 320 && y == 240 && w == 320 && h == 240)
	{
		assert(!hud_started && !overlay && color == 0);
		blank++;
		return;
	}
	if (overlay) { panel_draws++; return; }
	if (color == PP_UI_SURFACE)
		record_box(x, y, w, h, PANEL);
	else if (color == PP_UI_EDGE)
	{
		int seat = record_box(x, y, w, h, BAR);
		assert(w >= 8 * 8 && h >= 2);
		check_bottom(seat, y, h);
		views[seat].bars++;
	}
	/* Rank marks, panel trim and progress fill deliberately overlap. */
}

void
Draw_GetPicSize(int *w, int *h, const char *name)
{
	if (!strncmp(name, "num_", 4)) { *w = 16; *h = 24; }
	else if (!strcmp(name, "ch1")) *w = *h = 16;
	else *w = *h = 32;
}

void
Draw_StretchPic(int x, int y, int w, int h, const char *name)
{
	int seat = record_box(x, y, w, h, ICON);
	view_trace_t *trace = &views[seat];
	const ss_viewport_t *v = &ss_state.viewports[seat];
	int left = v->x ? 6 : 24;
	int right = v->x + v->w == 640 ? 24 : 6;
	if (!strcmp(name, "i_health") || !strcmp(name, "i_jacketarmor"))
		assert(x - v->x == left);
	if (!strcmp(name, "a_bullets") || !strcmp(name, "a_grenades") ||
		!strcmp(name, PP_SPRUES_ICON) || !strcmp(name, "w_blaster"))
		assert(v->x + v->w - (x + w) == right);
	for (int i = 0; i < ARRLEN(icons); ++i)
		if (!strcmp(name, icons[i])) trace->stats |= 1 << i;
	if (!strcmp(name, "ch1"))
	{
		assert(x + w / 2 == v->x + v->w / 2 && y + h / 2 == v->y + v->h / 2);
		trace->reticles++;
	}
	if (!strncmp(name, "pp_", 3))
	{
		check_bottom(seat, y, h);
		if (!trace->badges) assert(x - v->x == left);
		if (!strcmp(name, "pp_perk_hook.png")) trace->hooks++;
		trace->badges++;
	}
}

void
Draw_PicScaled(int x, int y, const char *name, float scale)
{
	int w, h;
	Draw_GetPicSize(&w, &h, name);
	Draw_StretchPic(x, y, w * scale, h * scale, name);
}

void
Draw_CharScaled(int x, int y, int c, float scale)
{
	if (overlay) { panel_letters++; return; }
	/* Only the match strip can use larger glyphs in these frames. */
	int cell = (int)(8 * scale);
	assert(scale == 1 || (scale == 1.25f && (y <= 42 || (y >= 240 && y <= 258))));
	view_trace_t *trace = &views[record_box(x, y, cell, cell, GLYPH)];
	assert(trace->used + 2 < sizeof(trace->text));
	if (trace->used && trace->last_y != y) trace->text[trace->used++] = ' ';
	trace->last_y = y;
	trace->text[trace->used++] = c & 127;
}

void
DrawStringScaled(int x, int y, const char *text, float scale)
{
	for (; *text; x += 8 * scale, ++text) Draw_CharScaled(x, y, *text, scale);
}

void
DrawAltStringScaled(int x, int y, const char *text, float scale)
{
	DrawStringScaled(x, y, text, scale);
}

enum { BARRACKS, TERMINAL, DEPLOY, PICKUP, TIMED_PICKUP, RADIO, MATCH };

static void
centerprint(char *message)
{
	scr_centertime = &one;
	SCR_CenterPrint(message);
	for (int i = 1; i < players; ++i)
	{
		ss_local_player_t *slot = &ss_state.slots[i];
		Q_strlcpy(slot->centerstring, message, sizeof(slot->centerstring));
		slot->centertime_off = 1;
	}
}

static void
draw_frame(void)
{
	memset(views, 0, sizeof(views));
	memset(pixels, 0, sizeof(pixels));
	hud_started = false;
	horizontal = vertical = blank = 0;
	SS_DrawGameplayHUD();
	assert(horizontal == 1 && vertical == (players > 2) && blank == (players == 3));
}

static void
test_screen(int scenario, int perks, int charge)
{
	qboolean timer = scenario == TIMED_PICKUP || scenario == RADIO;
	const char *title = scenario == DEPLOY ? "Deploy to the garden" :
		timer ? "Operation complete" : "Meet the General";
	const char *directions = scenario == BARRACKS ?
		"Follow the gold line to Briefing" : timer ?
		"Right to finish demo, left to train" : "Leave the barracks and turn right";
	const char *action = scenario == BARRACKS ? "" : "Shop with Sprues";
	qboolean hints = scenario != PICKUP && scenario != MATCH;
	qboolean pickup = scenario == PICKUP || timer;
	deathmatch = scenario == MATCH;
	ss_state.session_active = true;
	ss_state.requested_players = players;
	for (int i = 0; i < players; ++i)
	{
		ss_local_player_t *slot = &ss_state.slots[i];
		slot->active = slot->snapshot_valid = true;
		slot->local_index = slot->playernum = i;
		slot->device_index = i + 2;
		slot->connection_state = ca_active;
		frame_t *f = i ? &slot->frame : &cl.frame;
		f->valid = true;
		short *a = f->playerstate.stats;
		memset(a, 0, sizeof(f->playerstate.stats));
		a[STAT_HEALTH_ICON] = 1; a[STAT_HEALTH] = 100;
		a[STAT_AMMO_ICON] = 2; a[STAT_AMMO] = 50;
		a[STAT_GRENADE_ICON] = 3; a[STAT_GRENADES] = 15;
		a[STAT_SPRUES_ICON] = 4; a[STAT_SPRUES_LOW] = 23456;
		a[STAT_SELECTED_ICON] = 5;
		a[STAT_ARMOR_ICON] = 6; a[STAT_ARMOR] = 100;
		if (timer) { a[STAT_TIMER_ICON] = 7; a[STAT_TIMER] = 12; }
		if (pickup) a[STAT_PICKUP_STRING] = CS_ITEMS + 1;
		a[STAT_DM_ULTIMATE] = ULT_HARD_SHELL;
		a[STAT_DM_CHARGE] = charge;
		if (deathmatch)
		{
			a[STAT_LAYOUTS] = LAYOUT_DEATHMATCH;
			a[STAT_DM_PERKS] = (1 << PERK_COUNT) - 1;
			a[STAT_FRAGS] = 3;
		}
		else
		{
			for (int rank = 1; rank <= perks; ++rank)
				a[STAT_CAMPAIGN_RANKS] |= rank << (2 * (rank - 1));
			a[STAT_DM_PERKS] = 1 << PERK_GRAPPLING_HOOK;
			if (hints)
			{
				a[STAT_LAYOUTS] = 1;
				Com_sprintf(i ? slot->layout : cl.layout, sizeof(cl.layout),
					"basehint \"%s\" \"%s\" \"%s\"", title, directions, action);
			}
		}
	}
	/* Stack a radio event above all three counter rows and pickup text. */
	if (scenario == RADIO) centerprint("Air support x5\nAim at open ground\nFire to call, Use to cancel");
	draw_frame();
	if (scenario == RADIO) centerprint("");
	for (int i = 0; i < players; ++i)
	{
		const view_trace_t *trace = &views[i];
		int stat_count = ARRLEN(icons) - !timer;
		assert(trace->stats == (1 << stat_count) - 1);
		assert(trace->bars == 1 && trace->reticles == 1 && trace->hooks == 1);
		assert(trace->badges == (deathmatch ? PERK_COUNT + 1 : perks + 2));
		if (hints)
		{
			assert(strstr(trace->text, title) && strstr(trace->text, directions));
			if (*action) assert(strstr(trace->text, i < 3 ? "[West] Shop with Sprues" : "[Mod] Shop with Sprues"));
		}
		if (pickup) assert(strstr(trace->text, "Super Shotgun"));
		if (scenario == RADIO)
			assert(strstr(trace->text, "Air support x5 Aim at open ground Fire to call, Use to cancel"));
		if (!charge) assert(strstr(trace->text, "ULT  0%"));
		if (charge == 47) assert(strstr(trace->text, "ULT  47%"));
		if (charge == 100) assert(strstr(trace->text, "READY L+R"));
		if (charge < 0) assert(strstr(trace->text, "ON  5s"));
		checked++;
	}
}

static void
test_events(void)
{
	/* Replay the cooldown as a transient server centerprint, separately
	 * from the spawn hint. Drive primary and guest message clocks together. */
	char cooldown[] = "Climbing Claw ready in 9s";
	cls.rframetime = .125f;
	centerprint(cooldown);
	for (int i = 0; i < players; ++i)
	{
		frame_t *f = i ? &ss_state.slots[i].frame : &cl.frame;
		short *a = f->playerstate.stats;
		a[STAT_MATCH_MODE] = MATCH_ZOMBIES;
		a[STAT_OBJECTIVE] = ROUND_LIVE;
		a[STAT_OBJECTIVE_TIME] = 48;
		a[STAT_OBJECTIVE_A] = 2;
		a[STAT_OBJECTIVE_A + 1] = 1;
		a[STAT_INFECTIONS] = 1;
		a[STAT_DM_PERKS] = a[STAT_DM_ULTIMATE] = 0;
		a[STAT_HEALTH] = 125;
		a[STAT_ARMOR] = a[STAT_GRENADE_ICON] = 0;
		a[STAT_AMMO] = -1;
	}
	draw_frame();
	for (int i = 0; i < players; ++i)
	{
		const view_trace_t *trace = &views[i];
		assert(strstr(trace->text, "ZOMBIE +1  2 LEFT  0:48"));
		assert(strstr(trace->text, cooldown));
		assert(strstr(trace->text, SS_SlotDisplayName(&ss_state.slots[i])));
		assert((trace->stats & 1) && trace->reticles == 1);
		assert((i ? ss_state.slots[i].centertime_off : scr_centertime_off) == .875f);
		checked++;
	}
	/* The last survivor adds a direction to the objective, which can
	 * wrap in a quarter-screen view. */
	for (int i = 0; i < players; ++i)
	{
		frame_t *f = i ? &ss_state.slots[i].frame : &cl.frame;
		f->playerstate.stats[STAT_OBJECTIVE_A] = 1;
		f->playerstate.stats[STAT_OBJECTIVE_B + 2] = -100;
	}
	draw_frame();
	for (int i = 0; i < players; ++i)
	{
		assert(strstr(views[i].text, "AHEAD DOWN"));
		assert(strstr(views[i].text, cooldown));
		checked++;
	}
	char grounded[] = "Stand on the ground to use the Climbing Claw";
	centerprint(grounded);
	draw_frame();
	for (int i = 0; i < players; ++i)
	{
		assert(strstr(views[i].text, "AHEAD DOWN"));
		assert(strstr(views[i].text, grounded));
		checked++;
	}
	/* A long message should scroll to its final line before expiry,
	 * even with a wrapped objective, sprue count and selected item. */
	centerprint("One\nTwo\nThree\nFour\nFive\nSix");
	const int sprues_and_weapon = (1 << 3) | (1 << 4);
	for (int page = 0; page < 2; ++page)
	{
		cls.rframetime = page ? .75f : .125f;
		draw_frame();
		for (int i = 0; i < players; ++i)
		{
			assert(strstr(views[i].text, page ? "Three Four Five Six" : "One Two Three Four"));
			assert((views[i].stats & sprues_and_weapon) == sprues_and_weapon);
			checked++;
		}
	}
	cls.rframetime = .125f;
	/* Verify explicit line breaks, priority over simultaneous guest
	 * notifications and restoring them after the centerprint expires. */
	centerprint("Use field radio\nAir support x2");
	for (int i = 0; i < players; ++i)
	{
		ss_local_player_t *slot = &ss_state.slots[i];
		frame_t *f = i ? &slot->frame : &cl.frame;
		short *a = f->playerstate.stats;
		a[STAT_OBJECTIVE_A] = 2;
		a[STAT_OBJECTIVE_A + 1] = 0;
		a[STAT_AMMO] = 50;
		a[STAT_GRENADE_ICON] = 3;
		if (i) SS_PushSlotNotify(slot, "Picked up ammunition", true);
	}
	draw_frame();
	for (int i = 0; i < players; ++i)
	{
		assert(strstr(views[i].text, "Use field radio Air support x2"));
		assert(!strstr(views[i].text, "Picked up ammunition"));
		checked++;
	}
	cls.rframetime = .875f;
	draw_frame();
	for (int i = 0; i < players; ++i)
	{
		assert(strstr(views[i].text, "SURVIVE") && !strstr(views[i].text, "Use field radio"));
		assert((views[i].stats & 7) == 7 && views[i].reticles == 1);
		if (i) assert(strstr(views[i].text, "Picked up ammunition"));
		ss_state.slots[i].notify_count = 0;
		checked++;
	}
	cls.rframetime = 0;
	/* A vehicle timer used to sit in the path of the notification.
	 * Check a live pilot's fuel, name and the full guest text together. */
	for (int i = 0; i < players; ++i)
	{
		ss_local_player_t *slot = &ss_state.slots[i];
		frame_t *f = i ? &slot->frame : &cl.frame;
		short *a = f->playerstate.stats;
		a[STAT_LAYOUTS] |= LAYOUT_HELICOPTER_PILOT;
		a[STAT_VEHICLE_SECONDS] = 77;
		a[STAT_SPRUES_LOW] = 24;
		a[STAT_AMMO] = -1;
		if (i) SS_PushSlotNotify(slot, "Player 3 has joined the survivors and is ready", false);
	}
	centerprint("Land the helicopter before exiting.");
	draw_frame();
	for (int i = 0; i < players; ++i)
	{
		assert(strstr(views[i].text, "FUEL 1:17"));
		assert(strstr(views[i].text, "Land the helicopter before exiting."));
		checked++;
	}
	cls.rframetime = 1;
	draw_frame();
	for (int i = 0; i < players; ++i)
	{
		if (i) assert(strstr(views[i].text, "Player 3 has joined the survivors and is ready"));
		ss_state.slots[i].notify_count = 0;
		checked++;
	}
	cls.rframetime = 0;
}

static void
test_layers(void)
{
	/* The previous game pass ended with a normal split HUD. Check both
	 * paths through the late session pass, including a held scoreboard. */
	overlay = true;
	panel_draws = panel_letters = 0;
	SS_DrawSessionOverlay(false);
	assert(!panel_draws && !panel_letters);
	short *stats = cl.frame.playerstate.stats;
	stats[STAT_MATCH_MODE] = MATCH_ZOMBIES;
	stats[STAT_OBJECTIVE] = ROUND_OVER;
	stats[STAT_OBJECTIVE_A+2] = ZOMBIE_WIN_SURVIVORS;
	stats[STAT_OBJECTIVE_TIME] = 3;
	qboolean result = SCR_DrawRoundResult();
	assert(result);
	assert(panel_draws && panel_letters);
	panel_draws = panel_letters = 0;
	ss_state.slots[0].scoreboard_down = true;
	SS_DrawSessionOverlay(result);
	assert(!panel_draws && !panel_letters);
	ss_state.slots[0].scoreboard_down = false;
	ss_state.slots[0].menu_open = true;
	SS_DrawSessionOverlay(false);
	assert(panel_draws && panel_letters);
	ss_state.slots[0].menu_open = false;
	overlay = false;
}

int
main(void)
{
	static const int charges[] = {0, 47, 100, -5};
	setenv("GAMEBIRD_TV_MODE", "1", 1);
	viddef.width = 640;
	viddef.height = 480;
	cls.state = ca_active;
	cls.realtime = 1024;
	cl.refresh_prepped = scr_initialized = true;
	r_menuscale = r_hudscale = scr_gamebird_hud = &one;
	cls.key_dest = key_game;
	ss_state.device_count = SS_MAX_INPUT_DEVICES;
	for (int i = 2; i < SS_MAX_INPUT_DEVICES; i++) ss_state.device_connected[i] = true;
	keybindings[K_BTN_NORTH] = "+gb_modifier";
	for (int i = 0; i < ARRLEN(icons); ++i)
		Q_strlcpy(cl.configstrings[CS_IMAGES + i + 1], icons[i], MAX_QPATH);
	Q_strlcpy(cl.configstrings[CS_ITEMS + 1], "Super Shotgun", MAX_QPATH);
	for (players = 2; players <= 4; ++players)
		for (int c = 0; c < ARRLEN(charges); ++c)
		{
			for (int perks = 1; perks <= CP_SLOTS; ++perks)
				for (int scenario = BARRACKS; scenario <= RADIO; ++scenario)
					test_screen(scenario, perks, charges[c]);
			test_screen(MATCH, 0, charges[c]);
			if (!charges[c]) test_events();
			test_layers();
		}
	puts("TV dividers and unused quadrant precede split HUD, results and pause menus");
	puts("TV edge and divider margins, zombie centerprints, guest notifications and expiry passed");
	printf("%d TV split views passed with perks, charge meter, objectives and prompts\n", checked);
	return 0;
}

/* Only drawing is under test. No live input, audio, network or 3D renderer. */
server_static_t svs;
server_t sv;
cvar_t *maxclients = &zero;
int Key_GetMenuKey(int key) { return key; }
int Sys_Milliseconds(void) { return cls.realtime; }
void M_SplitProfile_Draw(const ss_local_player_t *slot, int x, int y, int w, int h) { abort(); }
cvar_t *Cvar_Get(const char *name, const char *value, int flags) { abort(); }
cvar_t *Cvar_Set(const char *name, const char *value) { abort(); }
void Cvar_SetValue(const char *name, float value) { abort(); }
void MSG_WriteByte(sizebuf_t *sb, int c) { abort(); }
void MSG_WriteString(sizebuf_t *sb, const char *s) { abort(); }
void Cbuf_AddText(char *text) { abort(); }
qboolean NET_CompareAdr(netadr_t a, netadr_t b) { abort(); }
void NET_SetLoopbackClientCount(int count) { abort(); }
void NET_SetLoopbackSlot(netsrc_t sock, int slot) { abort(); }
int NET_GetLoopbackSlot(netsrc_t sock) { abort(); }
void Netchan_Transmit(netchan_t *chan, int length, byte *data) { abort(); }
void Com_DPrintf(const char *fmt, ...) {}
void Con_ClearNotify(void) {}
void Com_Printf(const char *fmt, ...) {}
void Com_Error(int code, const char *fmt, ...) { abort(); }
void Draw_SetUIOpacity(float opacity) {}
void Draw_StretchPicBlended(int x, int y, int w, int h, const char *name) { abort(); }
float Cvar_VariableValue(const char *name) { return !strcmp(name, deathmatch ? "deathmatch" : "coop"); }
qboolean Key_UsingGamepad(void) { return true; }
qboolean Key_IsGameBirdPad(int pad) { return pad < 3; }
char *Key_KeynumToString(int key) { return "E"; }
char *Key_KeynumToString_Joy(int key, int pad) { return "West"; }
const char *CL_UltimateHint(int slot) { return "L+R"; }
const char *M_ArrivalLine(void) { return NULL; }
struct sfx_s *S_RegisterSound(const char *name) { return NULL; }
void S_StartSound(vec3_t origin, int entnum, int channel, struct sfx_s *sfx, float vol, float att, float ofs) {}
qboolean CL_ScoresHeld(void) { return false; }
qboolean CL_ScoresReleased(void) { return false; }
const player_state_t *CL_PreviousPlayerState(const frame_t *frame, const frame_t *frames) { return &frame->playerstate; }
float CalcFov(float fov, float w, float h) { return 75; }
float CL_AdaptFov(float fov, float w, float h) { return 95; }
void CL_ApplyMountView(refdef_t *view, const frame_t *frame, const entity_state_t *entities) { abort(); }
void CL_ApplyHelicopterView(refdef_t *view, const frame_t *frame, const entity_state_t *entities,
	const centity_t *bodies, int count, int playernum, float lerp, const vec3_t input) { abort(); }
void CL_ApplyGroundVehicleView(refdef_t *view, const frame_t *frame, const player_state_t *previous,
	const entity_state_t *entities, float lerp, const vec3_t input) { abort(); }
void CL_TankReticleOffset(const refdef_t *view, const frame_t *frame, const player_state_t *previous,
	const entity_state_t *entities, float lerp, const vec3_t input, float *x, float *y) { abort(); }
qboolean CL_IsKnifeEquipped(const player_state_t *ps) { return false; }
qboolean CL_UsesModelADS(const player_state_t *ps) { return false; }
qboolean CL_KeepsADSCrosshair(const player_state_t *ps) { return false; }
qboolean CL_IsSniperEquipped(const player_state_t *ps) { return false; }
const clientinfo_t *CL_ColorClientinfo(int playernum) { return NULL; }
const char *CL_PlayerADSPic(const clientinfo_t *ci, const char *base_pic) { return NULL; }
struct image_s *Draw_FindPic(const char *name) { return NULL; }
float CL_ScopeMaskProgress(void) { return 0; }
const pp_ladder_aim_t *CL_ViewLadderAim(int i) { return NULL; }
void CL_Feedback_Draw(int i, const frame_t *frame, const refdef_t *camera,
	const centity_t *entities, int count, float lerp, float scale) {}
