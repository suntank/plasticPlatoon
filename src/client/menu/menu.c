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
 * This file implements the non generic part of the menu system, e.g.
 * the menu shown to the player. Beware! This code is very fragile and
 * should only be touched with great care and exessive testing.
 * Otherwise strange things and hard to track down bugs can occure. In a
 * better world someone would rewrite this file to something more like
 * Quake III Team Arena.
 *
 * =======================================================================
 */

#include <ctype.h>
#include "../header/client.h"
#include "../../common/header/pp_rules.h"
#include "../cl_splitscreen.h"
#include "../input/header/input.h"
#include "../input/header/gyro.h"
#include "../sound/header/local.h"
#include "header/qmenu.h"
#ifdef PP_VR
#include "../vr/vr.h"
#endif

/* Signals the file system to start the demo loop. */
qboolean menu_startdemoloop;

static char *menu_in_sound = "misc/menu1.wav";
static char *menu_move_sound = "misc/menu2.wav";
static char *menu_out_sound = "misc/menu3.wav";

static char *m_popup_string;
static int m_popup_endtime;


void M_Menu_Main_f(void);
static void M_Menu_Game_f(void);
static qboolean Campaign_FindSave(void);
static const char *Campaign_SaveTitle(void);
static void Campaign_Continue(void *unused);
static void StartServer_PlayWithBots(void);
static void M_Menu_LoadGame_f(void);
static void M_Menu_SaveGame_f(void);
static void M_Menu_PlayerConfig_f(void);
static void M_Menu_DownloadOptions_f(void);
static void M_Menu_Credits_f(void);
static void M_Menu_Mods_f(void);
static void M_Menu_Multiplayer_f(void);
static void M_Menu_Multiplayer_Keys_f(void);
static void M_Menu_JoinServer_f(void);
static void M_Menu_AddressBook_f(void);
static void M_Menu_StartServer_f(void);
static void M_Menu_SplitScreenLobby_f(void);
static void SplitScreenLobby_Close(void);
static void SplitScreenLobby_MenuDraw(void);
static void M_Menu_DMOptions_f(void);
static void RulesEditor_Open(void);
static void Keyboard_Field(void *item);
static const char *Keyboard_Key(int key);
void M_Menu_Video_f(void);
static void M_Menu_Options_f(void);
static void M_Menu_Keys_f(void);
static void M_Menu_Joy_f(void);
static void M_Menu_ControllerButtons_f(void);
static void M_Menu_ControllerAltButtons_f(void);
static void M_Menu_Quit_f(void);

static void M_Credits_Draw(void);
static char *creditsBuffer;

static void
M_FreeCredits(void)
{
	free(creditsBuffer);
	creditsBuffer = NULL;
}

qboolean m_entersound; /* play after drawing a frame, so caching won't disrupt the sound */

/* Maximal number of submenus */
#define MAX_MENU_DEPTH 8

typedef struct
{
	void (*draw)(void);
	const char *(*key)(int k);
} menulayer_t;

static menulayer_t m_layers[MAX_MENU_DEPTH];
static menulayer_t m_active;		/* active menu layer */
static int m_menudepth;
static int pointer_direction, pointer_x;
static qboolean menu_gamepad, pointer_moved;

static qboolean
M_IsGame(const char *gamename)
{
	cvar_t *game = Cvar_Get("game", "", CVAR_LATCH | CVAR_SERVERINFO);

	if (strcmp(game->string, gamename) == 0
		|| (strcmp(gamename, BASEDIRNAME) == 0 && strcmp(game->string, "") == 0))
	{
		return true;
	}

	return false;
}

static void
M_Banner(const char *name)
{
	int w, h;
	float scale = SCR_GetMenuScale();

	if (Menu_IsCompact())
	{
		return; /* Compact menus draw a text heading in their shared frame. */
	}

	Draw_GetPicSize(&w, &h, name);
	Draw_PicScaled(viddef.width / 2 - (w * scale) / 2, viddef.height / 2 - (110 * scale), name, scale);
}

void
M_ForceMenuOff(void)
{
	M_FreeCredits();
	if (SS_IsLobbyActive())
	{
		SplitScreenLobby_Close();
	}

	m_popup_string = NULL;
	m_popup_endtime = 0;
	cls.key_dest = key_game;
	m_active.draw = NULL;
	m_active.key  = NULL;
	m_menudepth = 0;
	Key_MarkAllUp();
	Cvar_Set("paused", "0");
}

void
M_PopMenu(void)
{
	if (m_active.draw == SplitScreenLobby_MenuDraw && SS_IsLobbyActive())
	{
		SplitScreenLobby_Close();
	}

	m_popup_string = NULL;
	m_popup_endtime = 0;
	S_StartLocalSound(menu_out_sound);

	if (m_menudepth < 1)
	{
		Com_Error(ERR_FATAL, "%s: depth < 1", __func__);
		return;
	}

	if (m_active.draw == M_Credits_Draw)
	{
		M_FreeCredits();
	}
	m_menudepth--;

	m_active.draw = m_layers[m_menudepth].draw;
	m_active.key  = m_layers[m_menudepth].key;

	if (!m_menudepth)
	{
		M_ForceMenuOff();
		/* play music */
		if (Cvar_VariableValue("ogg_pausewithgame") == 1 &&
				OGG_Status() == PAUSE && cl.attractloop == false)
		{
			Cbuf_AddText("ogg toggle\n");
		}
	}
}

// Similar to M_PopMenu but silent and doesn't toggle music or paused state
static void
M_PopMenuSilent(void)
{
	if (m_menudepth < 1)
	{
		Com_Error(ERR_FATAL, "%s: depth < 1", __func__);
		return;
	}

	if (m_active.draw == M_Credits_Draw)
	{
		M_FreeCredits();
	}
	m_menudepth--;

	if (m_menudepth)
	{
		m_active.draw = m_layers[m_menudepth].draw;
		m_active.key  = m_layers[m_menudepth].key;
	}
	else
	{
		m_active.draw = NULL;
		m_active.key  = NULL;
	}
}

/*
 * This crappy function maintaines a stack of opened menus.
 * The steps in this horrible mess are:
 *
 * 1. But the game into pause if a menu is opened
 *
 * 2. If the requested menu is already open, close it.
 *
 * 3. If the requested menu is already open but not
 *    on top, close all menus above it and the menu
 *    itself. This is necessary since an instance of
 *    the reqeuested menu is in flight and will be
 *    displayed.
 *
 * 4. Save the previous menu on top (which was in flight)
 *    to the stack and make the requested menu the menu in
 *    flight.
 */
void
M_PushMenu(menuframework_s* menu)
{
	int i;
	int alreadyPresent = 0;

	if (menu == NULL)
	{
		return;
	}

	if ((Cvar_VariableValue("maxclients") == 1) &&
			Com_ServerState())
	{
		Cvar_Set("paused", "1");
	}

#ifdef USE_OPENAL
	if (cl.cinematic_file && sound_started == SS_OAL)
	{
		AL_UnqueueRawSamples();
	}
#endif

	/* pause music */
	if (cls.state == ca_active && Cvar_VariableValue("ogg_pausewithgame") == 1 &&
		OGG_Status() == PLAY && cl.attractloop == false)
	{
		Cbuf_AddText("ogg toggle\n");
	}

	/* if this menu is already open (and on top),
	   close it => toggling behaviour */
	if ((m_active.draw == menu->draw) && (m_active.key  == menu->key))
	{
		M_PopMenu();
		return;
	}

	/* if this menu is already present, drop back to
	   that level to avoid stacking menus by hotkeys */
	for (i = 0; i < m_menudepth; i++)
	{
		if ((m_layers[i].draw == menu->draw) && (m_layers[i].key  == menu->key))
		{
			alreadyPresent = 1;
			break;
		}
	}

	/* menu was already opened further down the stack */
	while (alreadyPresent && i <= m_menudepth)
	{
		M_PopMenu(); /* decrements m_menudepth */
	}

	if (m_menudepth >= MAX_MENU_DEPTH)
	{
		Com_Printf("Too many open menus!\n");
		return;
	}

	m_layers[m_menudepth].draw = m_active.draw;
	m_layers[m_menudepth].key  = m_active.key;
	m_menudepth++;

	m_active.draw = menu->draw;
	m_active.key  = menu->key;

	m_entersound = true;

	cls.key_dest = key_menu;
}

extern qboolean japanese_confirm;

int
Key_GetMenuKey(int key)
{
	switch (key)
	{
		case K_KP_UPARROW:
			if (IN_NumpadIsOn() == true) { break; }
		case K_UPARROW:
		case K_DPAD_UP:
			return K_UPARROW;

		case K_TAB:
		case K_KP_DOWNARROW:
			if (IN_NumpadIsOn() == true) { break; }
		case K_DOWNARROW:
		case K_DPAD_DOWN:
			return K_DOWNARROW;

		case K_KP_LEFTARROW:
			if (IN_NumpadIsOn() == true) { break; }
		case K_LEFTARROW:
		case K_DPAD_LEFT:
		case K_SHOULDER_LEFT:
			return K_LEFTARROW;

		case K_KP_RIGHTARROW:
			if (IN_NumpadIsOn() == true) { break; }
		case K_RIGHTARROW:
		case K_DPAD_RIGHT:
		case K_SHOULDER_RIGHT:
			return K_RIGHTARROW;

		case K_MOUSE1:
		case K_MOUSE2:
		case K_MOUSE3:
		case K_MOUSE4:
		case K_MOUSE5:

		case K_KP_ENTER:
		case K_ENTER:
			return K_ENTER;

		case K_KP_DEL:
			if (IN_NumpadIsOn() == true) { break; }
		case K_BACKSPACE:
		case K_DEL:
		case K_BTN_NORTH:
			return K_BACKSPACE;

		case K_KP_INS:
			if (IN_NumpadIsOn() == true) { break; }
		case K_INS:
			return K_INS;

		case K_BTN_SOUTH:
			if (japanese_confirm) return K_ESCAPE;
			else return K_ENTER;

		case K_BTN_EAST:
			if (japanese_confirm) return K_ENTER;
			else return K_ESCAPE;
	}

	return key;
}

static bool
Keyboard_Wanted(int key)
{
#ifdef PP_VR
	return true;
#else
	return Key_GetEventGamepadIndex() >= 0 || (key >= K_JOY_FIRST_BTN && key < K_LAST) ||
		Cvar_VariableValue("scr_gamebird_hud") != 0;
#endif
}

static const char *
Default_MenuKey(menuframework_s *m, int key)
{
	const char *sound = NULL;
	int menu_key = Key_GetMenuKey(key);

	if (m)
	{
		menucommon_s *item = Menu_ItemAtCursor(m);

		if (item && item->type == MTYPE_FIELD)
		{
			if (menu_key == K_ENTER && Keyboard_Wanted(key))
			{
				Keyboard_Field(item);
				return NULL;
			}
			if (Field_Key((menufield_s *)item, key))
			{
				return NULL;
			}
		}
	}

	switch (menu_key)
	{
	case K_ESCAPE:
		if (m)
		{
			Field_ResetCursor(m);
		}

		M_PopMenu();
		return menu_out_sound;

	case K_UPARROW:
		if (m)
		{
			Field_ResetCursor(m);

			m->cursor--;
			Menu_AdjustCursor(m, -1);
			sound = menu_move_sound;
		}
		break;

	case K_DOWNARROW:
		if (m)
		{
			Field_ResetCursor(m);

			m->cursor++;
			Menu_AdjustCursor(m, 1);
			sound = menu_move_sound;
		}
		break;

	case K_LEFTARROW:
		if (m)
		{
			Menu_SlideItem(m, -1);
			sound = menu_move_sound;
		}
		break;

	case K_RIGHTARROW:
		if (m)
		{
			Menu_SlideItem(m, 1);
			sound = menu_move_sound;
		}
		break;

	case K_ENTER:
		if (m)
		{
			Menu_SelectItem(m);
		}
		sound = menu_move_sound;
		break;
	}

	return sound;
}

/* Keep system messages legible at one physical pixel per font pixel. */
static int
M_CompactWrapLines(const char *text, char lines[][80], int columns, int maxlines)
{
	int count = 0;

	columns = Q_clamp(columns, 1, 79);
	while (*text && count < maxlines)
	{
		int length = 0, split = -1, take;

		while (text[length] && text[length] != '\n' && length < columns)
		{
			if (text[length] == ' ') split = length;
			length++;
		}
		take = length;
		if (text[length] && text[length] != '\n' && split > 0)
		{
			take = split;
		}
		memcpy(lines[count], text, take);
		lines[count++][take] = '\0';
		text += take;
		while (*text == ' ') text++;
		if (*text == '\n') text++;
	}
	return count;
}

static void Popup_Draw(const char *text);

static void
M_Popup(void)
{
	if (!m_popup_string)
	{
		return;
	}

	if (m_popup_endtime && m_popup_endtime < cls.realtime)
	{
		m_popup_string = NULL;
		return;
	}

	if (!R_EndWorldRenderpass())
	{
		return;
	}

	if (Menu_IsCompact())
	{
		char wrapped[12][80];
		int i, columns = (viddef.width - 36) / 8;
		int count = M_CompactWrapLines(m_popup_string, wrapped, columns,
			Q_clamp((viddef.height - 88) / 14, 1, 12));
		int top = Q_max(48, (viddef.height - count * 14) / 2);

		/* Flush queued glyphs before opaque modal panels cover the old UI. */
		Draw_FadeScreen();
		Menu_DrawCompactFrame("TRANSMISSION", "System message");
		Draw_Fill(8, top - 12, viddef.width - 16, count * 14 + 24, 221);
		Draw_Fill(8, top - 12, 3, count * 14 + 24, 140);
		for (i = 0; i < count; i++)
		{
			Menu_DrawCompactText(18, top + i * 14, wrapped[i], columns, false);
		}
		Menu_DrawCompactFooter(m_popup_endtime ? "Please wait..." : "Press a button to close");
		return;
	}

	Popup_Draw(m_popup_string);
}

static void M_Main_Draw(void);

#include "play_tile.inc"

/*
 * MAIN MENU
 */

static menuframework_s s_main;
static const char *s_main_note; /* Takes the place of the hint until the next key. */

static void
ResumeGameFunc(void *unused)
{
	/* Pop normally so pause-with-game music resumes as well. */
	while (m_menudepth > 0) M_PopMenu();
}


static void
CollectionFunc(void *unused)
{
	ResumeGameFunc(unused);
	Cbuf_AddText("cmd qm_nav collection\n");
}

static void
MatchQuartermasterFunc(void *unused)
{
	ResumeGameFunc(unused);
	Cbuf_AddText("cmd qm_nav open\n");
}

static void
GameFunc(void *unused)
{
	M_Menu_Game_f();
}

static void
MultiplayerFunc(void *unused)
{
	M_Menu_Multiplayer_f();
}

static void
OptionsFunc(void *unused)
{
	M_Menu_Options_f();
}

static void
VideoFunc(void *unused)
{
	M_Menu_Video_f();
}

static void
QuitFunc(void *unused)
{
	M_Menu_Quit_f();
}

static void
SpectatorToggleFunc(void *unused)
{
	Cvar_Set("spectator", cl.frame.playerstate.stats[STAT_SPECTATOR] ? "0" : "1");
	M_ForceMenuOff();
}

static void
MainPlayerFunc(void *unused)
{
	M_Menu_PlayerConfig_f();
	if (m_active.draw == s_main.draw)
	{
		s_main_note = "NO PLAYER MODELS FOUND";
	}
}

static const char *
MainPlayerName(void *unused)
{
	return PlayerName_Shown();
}

static const char *
MainOtherGames(void *unused)
{
	return PlayTile_OtherGames();
}

static void
InitMainMenu(void)
{
	typedef struct
	{
		const char *label;
		const char *help;
		void (*callback)(void *);
	} main_row_t;
	static const main_row_t first_screen[] = {
		{"Play", NULL, PlayFunc},
		{"Multiplayer", "Local & network play", MultiplayerFunc},
		{"Campaign", "Missions, difficulty & saves", GameFunc},
		{"Player", "Name & uniform", MainPlayerFunc},
		{"Options & controls", "Sound, input & aim", OptionsFunc},
		{"Display settings", "Video & performance", VideoFunc},
		{"Quit", "Close Plastic Platoon", QuitFunc}
	};
	static const main_row_t in_game[] = {
		{"Resume mission", "Return to the action", ResumeGameFunc},
		{"Collection", "Skins & all unlocks", CollectionFunc},
		{"Quartermaster", "Gear for your next spawn", MatchQuartermasterFunc},
		{"Spectate match", "Follow players and bots", SpectatorToggleFunc},
		{"Campaign & saves", "Save, load or start over", GameFunc},
		{"Multiplayer", "Local & network play", MultiplayerFunc},
		{"Options & controls", "Sound, input & aim", OptionsFunc},
		{"Display settings", "Video & performance", VideoFunc},
		{"Quit", "Close Plastic Platoon", QuitFunc}
	};
	static menuaction_s s_main_actions[ARRLEN(in_game)];
	const main_row_t *actions = in_game;
	int first = cls.state == ca_active ? 0 : 1, count = ARRLEN(in_game);

	if (cls.state == ca_disconnected)
	{
		actions = first_screen;
		first = 0;
		count = ARRLEN(first_screen);
	}
	memset(&s_main, 0, sizeof(s_main));
	s_main.title = "PLASTIC PLATOON";
	s_main_note = NULL;
	memset(s_main_actions, 0, sizeof(s_main_actions));
	for (int i = first; i < count; i++)
	{
		menucommon_s *item = &s_main_actions[i].generic;
		if (actions[i].callback == CollectionFunc &&
			(cls.state != ca_active || SS_IsSessionActive() || !PP_CollectionAvailable(cl.frame.playerstate.stats)))
			continue;
		if (actions[i].callback == MatchQuartermasterFunc &&
			(cls.state != ca_active || SS_IsSessionActive() || !PP_MatchShopAvailable(cl.frame.playerstate.stats)))
			continue;
		if (actions[i].callback == SpectatorToggleFunc && (cls.state != ca_active ||
			SS_IsSessionActive() || !(cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_DEATHMATCH)))
		{
			continue;
		}

		item->type = MTYPE_ACTION;
		item->name = actions[i].label;
		item->statusbar = actions[i].help;
		if (actions[i].callback == ResumeGameFunc && (cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_DEATHMATCH))
			item->name = "Resume match";
		if (actions[i].callback == SpectatorToggleFunc && cl.frame.playerstate.stats[STAT_SPECTATOR])
		{
			item->name = "Join match";
			item->statusbar = "Return as a player";
		}
		if (actions == first_screen && actions[i].callback == MultiplayerFunc)
		{
			item->compact_value = MainOtherGames;
		}
		if (actions[i].callback == MainPlayerFunc)
		{
			item->compact_value = MainPlayerName;
		}
		item->callback = actions[i].callback;
		Menu_AddItem(&s_main, item);
	}
}

static void
M_Main_Draw(void)
{
	const menucommon_s *focus = Menu_ItemAtCursor(&s_main);
	qboolean compact = Menu_IsCompact();
	qboolean paused = cls.state == ca_active;
	float scale = compact ? 1.0f : fmaxf(1.25f, SCR_GetMenuScale());
	int glyph;
	int x, y, panel, row_height;
	float title_scale;

	int spacing = compact ? (s_main.nitems > 8 ? 16 : s_main.nitems > 7 ? 17 : 19) : 24;
	/* The first row of the first screen is a tile. Its height is part of the
	 * layout, never of what it says, so that no row moves under a finger. */
	const menucommon_s *first = s_main.items[0];
	qboolean has_tile = first->callback == PlayFunc;
	float tile = has_tile ? PlayTile_Height(compact, spacing) : spacing;
	float head = compact ? (has_tile ? 34 : 62) : 70;
	scale = fminf(scale, fminf(viddef.width / (compact ? 238.0f : 400.0f),
		viddef.height / Q_max(224.0f, head + 18 + tile + (s_main.nitems - 1) * spacing)));
	glyph = Q_max(1, (int)(scale * 8));
	scale = glyph / 8.0f;
	title_scale = (compact ? 2.0f : 3.0f) * scale;
	panel = 21 * glyph;
	row_height = spacing * scale;
	x = compact ? 10 * scale : viddef.width / 15;
	y = (viddef.height - (int)((head + 18 + tile) * scale) - (s_main.nitems - 1) * row_height) / 2;

	Draw_Fill(x, y, 22 * scale, Q_max(1, (int)(2 * scale)), PP_UI_BRASS);
	if (paused)
	{
		const char *label = (cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_DEATHMATCH) ?
			"MATCH MENU" : "MISSION PAUSED";
		DrawAltStringScaled(x + 30 * scale, y - 3 * scale, label, scale);
	}
	if (compact && has_tile)
	{
		title_scale = fminf(title_scale, (viddef.width - 2 * x) / (15 * 8.0f));
		DrawStringScaled(x, y + 8 * scale, "PLASTIC PLATOON", title_scale);
	}
	else
	{
		DrawStringScaled(x, y + 12 * scale, "PLASTIC", title_scale);
		DrawStringScaled(x, y + (compact ? 34 : 38) * scale, "PLATOON", title_scale);
	}
	y += head * scale;
	if (has_tile)
	{
		int width = compact ? viddef.width - 2 * x : 31 * glyph;

		M_PointerRow(&s_main, 0, x, y, width, tile * scale);
		PlayTile_Draw(x, y, width, tile * scale - Q_max(1, (int)(2 * scale)), scale, focus == first);
		y += tile * scale;
	}

	for (int i = has_tile; i < s_main.nitems; i++, y += row_height)
	{
		const menucommon_s *item = s_main.items[i];
		qboolean selected = item == focus;
		int row_gap = Q_max(1, (int)(2 * scale));

		M_PointerRow(&s_main, i, x, y, panel, row_height);
		Draw_Fill(x, y, panel, row_height - row_gap, selected ? PP_UI_FOCUS : PP_UI_ROW);
		if (selected)
		{
			Draw_Fill(x, y, Q_max(1, (int)(2 * scale)), row_height - row_gap, PP_UI_BRASS);
			DrawAltStringScaled(x + panel - 12 * scale, y + (row_height - glyph) / 2, ">", scale);
		}
		DrawStringScaled(x + 7 * scale, y + (row_height - glyph) / 2, item->name, scale);
		const char *value = item->compact_value ? item->compact_value((void *)item) : NULL;
		if (value)
		{
			int size = item->callback == MultiplayerFunc ? Q_max(8, glyph * 2 / 3) : glyph;
			int columns = Q_min((int)strlen(value), (panel - (int)(strlen(item->name) + 3) * glyph) / size);

			Page_Text(x + panel - columns * size - (selected ? 2 : 1) * glyph,
				y + (row_height - size) / 2, size, columns, value, true);
		}
	}

	const char *hint = s_main_note ? s_main_note : has_tile && focus == first ? PlayTile_Hint() :
		focus ? focus->statusbar : NULL;
	if (hint)
	{
		DrawAltStringScaled(x, y + (int)(8 * scale), hint, scale);
	}
}

static const char *
M_Main_Key(int key)
{
	s_main_note = NULL;
	if (cls.state == ca_disconnected && Key_GetMenuKey(key) == K_ESCAPE)
	{
		/* Nothing is behind the first screen but the console. */
		s_main.cursor = s_main.nitems - 1;
		return menu_move_sound;
	}
	return Default_MenuKey(&s_main, key);
}

void
M_Menu_Main_f(void)
{
	Progress_FirstScreen();
	InitMainMenu();

	s_main.draw = M_Main_Draw;
	s_main.key  = M_Main_Key;

	M_PushMenu(&s_main);
	if (cls.state == ca_disconnected && cls.key_dest == key_menu)
	{
		OGG_PlayMenuMusic();
	}
}

/*
 * MULTIPLAYER MENU
 */

static menuframework_s s_multiplayer_menu;
static menulist_s s_play_mode_box;
static menulist_s s_split_lan_box = {.curvalue = 1};
static menuaction_s s_join_network_server_action;
static menuaction_s s_start_network_server_action;
static menuaction_s s_player_setup_action;
static menuaction_s s_customize_options_action;

static const char *play_mode_names[] =
{
	"split-screen",
	"local",
	"internet",
	0
};

static void
Multiplayer_UpdateRows(void)
{
	qboolean split = SS_IsSplitScreenSelected();
	s_join_network_server_action.generic.y = split ? 40 : 28;
	s_start_network_server_action.generic.name = split ? " set up split-screen" : " configure session";
	s_multiplayer_menu.nitems = 0;
	Menu_AddItem(&s_multiplayer_menu, &s_play_mode_box);
	Menu_AddItem(&s_multiplayer_menu, &s_start_network_server_action);
	if (split)
	{
		Menu_AddItem(&s_multiplayer_menu, &s_split_lan_box);
	}
	Menu_AddItem(&s_multiplayer_menu, &s_join_network_server_action);
	if (!split)
	{
		Menu_AddItem(&s_multiplayer_menu, &s_player_setup_action);
		Menu_AddItem(&s_multiplayer_menu, &s_customize_options_action);
	}
	Menu_Center(&s_multiplayer_menu);
}

static void
MultiplayerPlayModeCallback(void *unused)
{
	SS_SetTransport((ss_transport_t)(SS_FIRST_TRANSPORT + s_play_mode_box.curvalue));
	Multiplayer_UpdateRows();
}

/* What a row is called, what it is for and what is chosen on the right. */
static void
Multiplayer_RowWords(const void *item, const char **title, const char **what, char *value, size_t size)
{
	static const char *const modes[] = {
		"EVERYONE ON THIS SCREEN", "ON THIS NETWORK", "OVER THE INTERNET"
	};

	value[0] = 0;
	if (item == &s_play_mode_box)
	{
		*title = "PLAY MODE";
		*what = modes[SS_FIRST_TRANSPORT + s_play_mode_box.curvalue];
		Com_sprintf(value, size, "< %s >", s_play_mode_box.itemnames[s_play_mode_box.curvalue]);
	}
	else if (item == &s_start_network_server_action)
	{
		qboolean split = SS_IsSplitScreenSelected();

		*title = split ? "SET UP SPLIT-SCREEN" : "START A GAME HERE";
		*what = split ? "WHO PLAYS, THE MAP AND THE RULES" : "PICK THE MAP, THE RULES AND THE BOTS";
	}
	else if (item == &s_split_lan_box)
	{
		*title = "LET OTHERS JOIN";
		*what = "FROM OTHER DEVICES ON THIS NETWORK";
		Com_sprintf(value, size, "< %s >", s_split_lan_box.itemnames[s_split_lan_box.curvalue]);
	}
	else if (item == &s_join_network_server_action)
	{
		*title = "FIND A GAME";
		*what = "SEE WHO IS PLAYING, AND JOIN";
	}
	else if (item == &s_player_setup_action)
	{
		*title = "YOUR SOLDIER";
		*what = "NAME, UNIFORM AND TEAM";
		Q_strlcpy(value, PlayerName_Shown(), size);
	}
	else
	{
		*title = "CONTROLS";
		*what = "KEYS, MOUSE AND GAMEPAD";
	}
}

static void
Multiplayer_MenuDraw(void)
{
	Menu_AdjustCursor(&s_multiplayer_menu, 1);
	s_multiplayer_menu.title = "MULTIPLAYER";
	if (Menu_IsCompact())
	{
		Menu_Draw(&s_multiplayer_menu);
		return;
	}

	Page_DrawMenu(&s_multiplayer_menu, Multiplayer_RowWords);
}

static void
PlayerSetupFunc(void *unused)
{
	M_Menu_PlayerConfig_f();
}

static void
MultplayerCustomizeControlsFunc(void *unused)
{
	M_Menu_Multiplayer_Keys_f();
}

static void
JoinNetworkServerFunc(void *unused)
{
	M_Menu_JoinServer_f();
}

static void
StartNetworkServerFunc(void *unused)
{
	M_Menu_StartServer_f();
}

static void
M_StartGameHere(void *unused)
{
	/* The multiplayer page may be open below. Keep it in step. */
	SS_SetTransport(SS_TRANSPORT_LOCAL);
	if (s_multiplayer_menu.nitems)
	{
		s_play_mode_box.curvalue = SS_TRANSPORT_LOCAL - SS_FIRST_TRANSPORT;
		Multiplayer_UpdateRows();
	}
	M_Menu_StartServer_f();
}

static void
SplitScreenMenuBlockedMessage(const char *message)
{
	m_popup_string = (char *)message;
	m_popup_endtime = cls.realtime + 2200;
	M_Popup();
}

static void
Multiplayer_MenuInit(void)
{
	float scale = SCR_GetMenuScale();

	s_multiplayer_menu.x = (int)(viddef.width * 0.50f) - 64 * scale;
	s_multiplayer_menu.nitems = 0;

	s_play_mode_box.generic.type = MTYPE_SPINCONTROL;
	s_play_mode_box.generic.x = 0;
	s_play_mode_box.generic.y = 0;
	s_play_mode_box.generic.name = "play mode";
	s_play_mode_box.generic.callback = MultiplayerPlayModeCallback;
	s_play_mode_box.itemnames = play_mode_names + SS_FIRST_TRANSPORT;
	s_play_mode_box.curvalue = (int)SS_GetTransport() - SS_FIRST_TRANSPORT;

	static const char *lan_choices[] = {"no", "yes", NULL};
	s_split_lan_box.generic.type = MTYPE_SPINCONTROL;
	s_split_lan_box.generic.y = 28;
	s_split_lan_box.generic.name = "allow LAN";
	s_split_lan_box.generic.statusbar = "Let other devices join after launch";
	s_split_lan_box.itemnames = lan_choices;

	s_join_network_server_action.generic.type = MTYPE_ACTION;
	s_join_network_server_action.generic.flags = QMF_LEFT_JUSTIFY;
	s_join_network_server_action.generic.x = 0;
	s_join_network_server_action.generic.y = 28;
	s_join_network_server_action.generic.name = " find a game";
	s_join_network_server_action.generic.callback = JoinNetworkServerFunc;

	s_start_network_server_action.generic.type = MTYPE_ACTION;
	s_start_network_server_action.generic.flags = QMF_LEFT_JUSTIFY;
	s_start_network_server_action.generic.x = 0;
	s_start_network_server_action.generic.y = 16;
	s_start_network_server_action.generic.name = " configure session";
	s_start_network_server_action.generic.callback = StartNetworkServerFunc;

	s_player_setup_action.generic.type = MTYPE_ACTION;
	s_player_setup_action.generic.flags = QMF_LEFT_JUSTIFY;
	s_player_setup_action.generic.x = 0;
	s_player_setup_action.generic.y = 40;
	s_player_setup_action.generic.name = " player setup";
	s_player_setup_action.generic.callback = PlayerSetupFunc;

	s_customize_options_action.generic.type = MTYPE_ACTION;
	s_customize_options_action.generic.flags = QMF_LEFT_JUSTIFY;
	s_customize_options_action.generic.x = 0;
	s_customize_options_action.generic.y = 52;
	s_customize_options_action.generic.name = " customize controls";
	s_customize_options_action.generic.callback = MultplayerCustomizeControlsFunc;

	Menu_SetStatusBar(&s_multiplayer_menu, NULL);
	Multiplayer_UpdateRows();
}

static const char *
Multiplayer_MenuKey(int key)
{
	return Default_MenuKey(&s_multiplayer_menu, key);
}

static void
M_Menu_Multiplayer_f(void)
{
	Multiplayer_MenuInit();
	s_multiplayer_menu.draw = Multiplayer_MenuDraw;
	s_multiplayer_menu.key  = Multiplayer_MenuKey;

	M_PushMenu(&s_multiplayer_menu);
}

/*
 * KEYS MENU
 */

char *bindnames[][2] =
{
	{"+attack", "attack"},
	{"+ads", "aim down sights"},
	{"ultimate", "use ultimate"},
	{"quickgrenade", "quick grenade"},
	{"cyclegrenade", "cycle throwables"},
	{"weapnext", "next weapon"},
	{"weapprev", "previous weapon"},
	{"+forward", "walk forward"},
	{"+back", "backpedal"},
	{"+left", "turn left"},
	{"+right", "turn right"},
	{"+speed", "run"},
	{"+moveleft", "step left"},
	{"+moveright", "step right"},
	{"+strafe", "sidestep"},
	{"+lookup", "look up"},
	{"+lookdown", "look down"},
	{"centerview", "center view"},
	{"+mlook", "mouse look"},
	{"+klook", "keyboard look"},
	{"+moveup", "up / jump"},
	{"+movedown", "down / crouch"},
	{"inven", "inventory"},
	{"invuse", "use item"},
	{"+use", "interact / revive"},
	{"invdrop", "drop item"},
	{"invprev", "prev item"},
	{"invnext", "next item"},
	{"cmd help", "help computer"},
	{"screenshot", "screenshot"}
};

int keys_cursor;
static int menukeyitem_bind;

static menuframework_s s_keys_menu;
static menuframework_s s_joy_menu;
static menuaction_s s_keys_actions[ARRLEN(bindnames)];

static void
M_UnbindCommand(char *command, int scope)
{
	int j;
	int begin = 0, end = K_LAST;
	switch (scope)
	{
		case KEYS_KEYBOARD_MOUSE:
			end = K_JOY_FIRST_BTN;
			break;
		case KEYS_CONTROLLER:
			begin = K_JOY_FIRST_BTN;
			end = K_JOY_FIRST_BTN_ALT;
			break;
		case KEYS_CONTROLLER_ALT:
			begin = K_JOY_FIRST_BTN_ALT;
	}

	for (j = begin; j < end; j++)
	{
		const char *b;
		b = keybindings[j];

		if (!b)
		{
			continue;
		}

		if (!strcmp(b, command))
		{
			Key_SetBinding(j, "");
		}
	}
}

static void
M_FindKeysForCommand(const char *command, int *twokeys, int scope)
{
	int count;
	int j;
	int begin = 0, end = K_LAST;
	switch (scope)
	{
		case KEYS_KEYBOARD_MOUSE:
			end = K_JOY_FIRST_BTN;
			break;
		case KEYS_CONTROLLER:
			begin = K_JOY_FIRST_BTN;
			end = K_JOY_FIRST_BTN_ALT;
			break;
		case KEYS_CONTROLLER_ALT:
			begin = K_JOY_FIRST_BTN_ALT;
	}

	twokeys[0] = twokeys[1] = -1;
	count = 0;

	for (j = begin; j < end; j++)
	{
		const char *b;
		b = keybindings[j];

		if (!b)
		{
			continue;
		}

		if (!strcmp(b, command))
		{
			twokeys[count] = j;
			count++;

			if (count == 2)
			{
				break;
			}
		}
	}
}

static void
M_CompactAppendBindingName(char *value, size_t size, int key, qboolean joy_names, int pad)
{
	const char *name = NULL;
	if (key >= K_JOY_FIRST_BTN_ALT)
	{
		Q_strlcat(value, "MOD + ", size);
		key -= K_JOY_FIRST_BTN_ALT - K_JOY_FIRST_BTN;
	}
#ifdef PP_VR
	name = VR_TouchButtonName(key);
	if (name)
	{
		Q_strlcat(value, name, size);
		return;
	}
#endif
	if (key >= K_BTN_SOUTH && key <= K_BTN_NORTH && Key_IsGameBirdPad(pad))
	{
		Q_strlcat(value, Key_KeynumToString_Joy(key, pad), size);
		return;
	}
	switch (key)
	{
		case K_BTN_SOUTH: name = "A"; break;
		case K_BTN_EAST: name = "B"; break;
		case K_BTN_WEST: name = "X"; break;
		case K_BTN_NORTH: name = "Y"; break;
		case K_BTN_BACK: name = "SELECT"; break;
		case K_BTN_START: name = "START"; break;
		case K_BTN_GUIDE: name = "HOME"; break;
		case K_SHOULDER_LEFT: name = "L"; break;
		case K_SHOULDER_RIGHT: name = "R"; break;
		case K_STICK_LEFT: name = "LEFT STICK"; break;
		case K_STICK_RIGHT: name = "RIGHT STICK"; break;
		case K_TRIG_LEFT: name = "LEFT TRIGGER"; break;
		case K_TRIG_RIGHT: name = "RIGHT TRIGGER"; break;
		case K_DPAD_UP: name = "D-PAD UP"; break;
		case K_DPAD_DOWN: name = "D-PAD DOWN"; break;
		case K_DPAD_LEFT: name = "D-PAD LEFT"; break;
		case K_DPAD_RIGHT: name = "D-PAD RIGHT"; break;
		default: name = joy_names ? Key_KeynumToString_Joy(key, pad) : Key_KeynumToString(key); break;
	}
	Q_strlcat(value, name, size);
}

static const char *
M_CompactBinding(const char *command, int group, qboolean joy_names, qboolean binding)
{
	static char value[128];
	int keys[2];

	M_FindKeysForCommand(command, keys, group);
	if (binding)
	{
		return "Press a button...";
	}
	if (keys[0] == -1) return "Unbound";
	value[0] = '\0';
	M_CompactAppendBindingName(value, sizeof(value), keys[0], joy_names, -1);
	if (keys[1] != -1)
	{
		Q_strlcat(value, " / ", sizeof(value));
		M_CompactAppendBindingName(value, sizeof(value), keys[1], joy_names, -1);
	}
	return value;
}

static void
KeyCursorDrawFunc(menuframework_s *menu)
{
	float scale = SCR_GetMenuScale();

	if (menukeyitem_bind)
	{
		Draw_CharScaled(menu->x, (menu->y + menu->cursor * 9) * scale, '=', scale);
	}
	else
	{
		Draw_CharScaled(menu->x, (menu->y + menu->cursor * 9) * scale, 12 +
				  ((int)(Sys_Milliseconds() / 250) & 1), scale);
	}
}

static const char *
DrawKeyBindingFuncCompactValue(void *self)
{
	menuaction_s *a = (menuaction_s *)self;
	return M_CompactBinding(bindnames[a->generic.localdata[0]][0], KEYS_KEYBOARD_MOUSE, false,
		menukeyitem_bind && Menu_ItemAtCursor(a->generic.parent) == a);
}

static void
DrawKeyBindingFunc(void *self)
{
	int keys[2];
	menuaction_s *a = (menuaction_s *)self;
	float scale = SCR_GetMenuScale();

	M_FindKeysForCommand(bindnames[a->generic.localdata[0]][0], keys, KEYS_KEYBOARD_MOUSE);

	if (keys[0] == -1)
	{
		Menu_DrawString(a->generic.x + a->generic.parent->x + RCOLUMN_OFFSET * scale,
						a->generic.y + a->generic.parent->y, "???");
	}
	else
	{
		int x;
		const char *name;

		name = Key_KeynumToString(keys[0]);

		Menu_DrawString(a->generic.x + a->generic.parent->x + RCOLUMN_OFFSET * scale,
						a->generic.y + a->generic.parent->y, name);

		x = strlen(name) * 8;

		if (keys[1] != -1)
		{
			Menu_DrawString(a->generic.x + a->generic.parent->x + 24 * scale + (x * scale),
							a->generic.y + a->generic.parent->y, "or");
			Menu_DrawString(a->generic.x + a->generic.parent->x + 48 * scale + (x * scale),
							a->generic.y + a->generic.parent->y,
							Key_KeynumToString(keys[1]));
		}
	}
}

static void
KeyBindingFunc(void *self)
{
	menuaction_s *a = (menuaction_s *)self;
	int keys[2];

	M_FindKeysForCommand(bindnames[a->generic.localdata[0]][0], keys, KEYS_KEYBOARD_MOUSE);

	if (keys[1] != -1)
	{
		M_UnbindCommand(bindnames[a->generic.localdata[0]][0], KEYS_KEYBOARD_MOUSE);
	}

	menukeyitem_bind = true;

	Menu_SetStatusBar(&s_keys_menu, Menu_IsCompact() ? "PRESS A KEY OR BUTTON" : "press a key or button for this action");
}

static void
Keys_MenuInit(void)
{
	int i;

	s_keys_menu.x = (int)(viddef.width * 0.50f);
	s_keys_menu.nitems = 0;
	s_keys_menu.cursordraw = KeyCursorDrawFunc;

	for (i = 0; i < ARRLEN(bindnames); i++)
	{
		s_keys_actions[i].generic.type = MTYPE_ACTION;
		s_keys_actions[i].generic.flags = QMF_GRAYED;
		s_keys_actions[i].generic.x = 0;
		s_keys_actions[i].generic.y = (i * 9);
		s_keys_actions[i].generic.ownerdraw = DrawKeyBindingFunc;
		s_keys_actions[i].generic.compact_value = DrawKeyBindingFuncCompactValue;
		s_keys_actions[i].generic.localdata[0] = i;
		s_keys_actions[i].generic.name = bindnames[s_keys_actions[i].generic.localdata[0]][1];

		Menu_AddItem(&s_keys_menu, (void *)&s_keys_actions[i]);
	}

	Menu_SetStatusBar(&s_keys_menu, Menu_IsCompact() ? "ENTER: SET  BKSP: CLEAR" : "ENTER to change, BACKSPACE to clear");
	Menu_Center(&s_keys_menu);
}

static void
Keys_MenuDraw(void)
{
	Menu_AdjustCursor(&s_keys_menu, 1);
	s_keys_menu.title = "KEYBOARD CONTROLS";
	Menu_Draw(&s_keys_menu);
}

static const char *
Keys_MenuKey(int key)
{
	menuaction_s *item = (menuaction_s *)Menu_ItemAtCursor(&s_keys_menu);

	if (menukeyitem_bind)
	{
		// Any key/button except from the game controller and escape keys
		if ((key != K_ESCAPE) && (key != '`') && (key < K_JOY_FIRST_BTN))
		{
			char cmd[1024];

			Com_sprintf(cmd, sizeof(cmd), "bind \"%s\" \"%s\"\n",
						Key_KeynumToString(key), bindnames[item->generic.localdata[0]][0]);
			Cbuf_InsertText(cmd);
		}

		Menu_SetStatusBar(&s_keys_menu, Menu_IsCompact() ? "ENTER: SET  BKSP: CLEAR" : "ENTER to change, BACKSPACE to clear");
		menukeyitem_bind = false;
		return menu_out_sound;
	}

	key = Key_GetMenuKey(key);
	switch (key)
	{
	case K_ENTER:
		KeyBindingFunc(item);
		return menu_in_sound;
	case K_BACKSPACE: /* delete bindings */
		M_UnbindCommand(bindnames[item->generic.localdata[0]][0], KEYS_KEYBOARD_MOUSE);
		return menu_out_sound;
	default:
		return Default_MenuKey(&s_keys_menu, key);
	}
}

static void
M_Menu_Keys_f(void)
{
	Keys_MenuInit();
	s_keys_menu.draw = Keys_MenuDraw;
	s_keys_menu.key  = Keys_MenuKey;

	M_PushMenu(&s_keys_menu);
}

/*
 * MULTIPLAYER KEYS MENU
 */

char *multiplayer_key_bindnames[][2] =
{
	{"+scores", "scores (hold)"},
	{"messagemode", "chat"},
	{"messagemode2", "team chat"},
	{"wave 1", "wave 1"},
	{"wave 2", "wave 2"},
	{"wave 3", "wave 3"},
	{"wave 4", "wave 4"},
};

static menuframework_s s_multiplayer_keys_menu;
static menuaction_s s_multiplayer_keys_actions[ARRLEN(multiplayer_key_bindnames)];

static const char *
MultiplayerDrawKeyBindingFuncCompactValue(void *self)
{
	menuaction_s *a = (menuaction_s *)self;
	return M_CompactBinding(multiplayer_key_bindnames[a->generic.localdata[0]][0], KEYS_ALL, false,
		menukeyitem_bind && Menu_ItemAtCursor(a->generic.parent) == a);
}

static void
MultiplayerDrawKeyBindingFunc(void *self)
{
	int keys[2];
	menuaction_s *a = (menuaction_s *)self;
	float scale = SCR_GetMenuScale();

	M_FindKeysForCommand(multiplayer_key_bindnames[a->generic.localdata[0]][0], keys, KEYS_ALL);

	if (keys[0] == -1)
	{
		Menu_DrawString(a->generic.x + a->generic.parent->x + RCOLUMN_OFFSET * scale,
						a->generic.y + a->generic.parent->y, "???");
	}
	else
	{
		int x;
		const char *name;

		name = Key_KeynumToString(keys[0]);

		Menu_DrawString(a->generic.x + a->generic.parent->x + RCOLUMN_OFFSET * scale,
						a->generic.y + a->generic.parent->y, name);

		x = strlen(name) * 8;

		if (keys[1] != -1)
		{
			Menu_DrawString(a->generic.x + a->generic.parent->x + 24 * scale + (x * scale),
							a->generic.y + a->generic.parent->y, "or");
			Menu_DrawString(a->generic.x + a->generic.parent->x + 48 * scale + (x * scale),
							a->generic.y + a->generic.parent->y,
							Key_KeynumToString(keys[1]));
		}
	}
}

static void
MultiplayerKeyBindingFunc(void *self)
{
	menuaction_s *a = (menuaction_s *)self;
	int keys[2];

	M_FindKeysForCommand(multiplayer_key_bindnames[a->generic.localdata[0]][0], keys, KEYS_ALL);

	if (keys[1] != -1)
	{
		M_UnbindCommand(multiplayer_key_bindnames[a->generic.localdata[0]][0], KEYS_ALL);
	}

	menukeyitem_bind = true;

	Menu_SetStatusBar(&s_multiplayer_keys_menu, Menu_IsCompact() ? "PRESS A KEY OR BUTTON" : "press a key or button for this action");
}

static void
MultiplayerKeys_MenuInit(void)
{
	int i;

	s_multiplayer_keys_menu.x = (int)(viddef.width * 0.50f);
	s_multiplayer_keys_menu.nitems = 0;
	s_multiplayer_keys_menu.cursordraw = KeyCursorDrawFunc;

	for (i = 0; i < ARRLEN(multiplayer_key_bindnames); i++)
	{
		s_multiplayer_keys_actions[i].generic.type = MTYPE_ACTION;
		s_multiplayer_keys_actions[i].generic.flags = QMF_GRAYED;
		s_multiplayer_keys_actions[i].generic.x = 0;
		s_multiplayer_keys_actions[i].generic.y = (i * 9);
		s_multiplayer_keys_actions[i].generic.ownerdraw = MultiplayerDrawKeyBindingFunc;
		s_multiplayer_keys_actions[i].generic.compact_value = MultiplayerDrawKeyBindingFuncCompactValue;
		s_multiplayer_keys_actions[i].generic.localdata[0] = i;
		s_multiplayer_keys_actions[i].generic.name = multiplayer_key_bindnames[s_multiplayer_keys_actions[i].generic.localdata[0]][1];

		Menu_AddItem(&s_multiplayer_keys_menu, (void *)&s_multiplayer_keys_actions[i]);
	}

	Menu_SetStatusBar(&s_multiplayer_keys_menu, Menu_IsCompact() ? "ENTER: SET  BKSP: CLEAR" : "ENTER to change, BACKSPACE to clear");
	Menu_Center(&s_multiplayer_keys_menu);
}

static void
MultiplayerKeys_MenuDraw(void)
{
	Menu_AdjustCursor(&s_multiplayer_keys_menu, 1);
	s_multiplayer_keys_menu.title = "MULTIPLAYER CONTROLS";
	Menu_Draw(&s_multiplayer_keys_menu);
}

static const char *
MultiplayerKeys_MenuKey(int key)
{
	menuaction_s *item = (menuaction_s *)Menu_ItemAtCursor(&s_multiplayer_keys_menu);

	if (menukeyitem_bind)
	{
		// Any key/button but the escape ones
		if ((key != K_ESCAPE) && (key != '`'))
		{
			char cmd[1024];

			Com_sprintf(cmd, sizeof(cmd), "bind \"%s\" \"%s\"\n",
						Key_KeynumToString(key), multiplayer_key_bindnames[item->generic.localdata[0]][0]);
			Cbuf_InsertText(cmd);
		}

		Menu_SetStatusBar(&s_multiplayer_keys_menu, Menu_IsCompact() ? "ENTER: SET  BKSP: CLEAR" : "ENTER to change, BACKSPACE to clear");
		menukeyitem_bind = false;
		return menu_out_sound;
	}

	key = Key_GetMenuKey(key);
	switch (key)
	{
	case K_ENTER:
		MultiplayerKeyBindingFunc(item);
		return menu_in_sound;
	case K_BACKSPACE: /* delete bindings */
		M_UnbindCommand(multiplayer_key_bindnames[item->generic.localdata[0]][0], KEYS_ALL);
		return menu_out_sound;
	default:
		return Default_MenuKey(&s_multiplayer_keys_menu, key);
	}
}

static void
M_Menu_Multiplayer_Keys_f(void)
{
	MultiplayerKeys_MenuInit();
	s_multiplayer_keys_menu.draw = MultiplayerKeys_MenuDraw;
	s_multiplayer_keys_menu.key  = MultiplayerKeys_MenuKey;

	M_PushMenu(&s_multiplayer_keys_menu);
}

/*
 * GAME CONTROLLER ( GAMEPAD / JOYSTICK ) BUTTONS MENU
 */

static void
GamepadMenu_StatusPrompt(menuframework_s *m)
{
	static char m_gamepadbind_statusbar[64];
	int btn_confirm, btn_cancel;

	if (Menu_IsCompact())
	{
		if (Key_IsGameBirdPad(-1))
		{
			snprintf(m_gamepadbind_statusbar, sizeof(m_gamepadbind_statusbar), "%s: Assign  %s: Clear",
				Key_KeynumToString_Joy(japanese_confirm ? K_BTN_EAST : K_BTN_SOUTH, -1),
				Key_KeynumToString_Joy(K_BTN_NORTH, -1));
			Menu_SetStatusBar(m, m_gamepadbind_statusbar);
		}
		else
			Menu_SetStatusBar(m, japanese_confirm ? "B: ASSIGN  Y: CLEAR" : "A: ASSIGN  Y: CLEAR");
		return;
	}

	if (japanese_confirm)
	{
		btn_confirm = K_BTN_EAST;
		btn_cancel = K_BTN_SOUTH;
	}
	else
	{
		btn_confirm = K_BTN_SOUTH;
		btn_cancel = K_BTN_EAST;
	}

	snprintf(m_gamepadbind_statusbar, 64, "%s assigns, %s clears, %s exits",
		Key_KeynumToString_Joy(btn_confirm, -1),
#ifdef PP_VR
		"Y",
#else
		Key_KeynumToString_Joy(K_BTN_NORTH, -1),
#endif
		Key_KeynumToString_Joy(btn_cancel, -1));

	Menu_SetStatusBar(m, m_gamepadbind_statusbar);
}

char *controller_bindnames[][2] =
{
	{"+attack", "attack"},
	{"+ads", "aim down sights"},
	{"+walk", "hold to walk"},
	{"ultimate", "use ultimate"},
#ifdef PP_VR
	{"+scores", "scores (hold)"},
#endif
	{"quickgrenade", "quick grenade"},
	{"cyclegrenade", "cycle throwables"},
	{"+moveup", "up / jump"},
	{"+movedown", "down / crouch"},
	{"weapnext", "next weapon"},
	{"weapprev", "previous weapon"},
	{"cycleweap weapon_plasmabeam weapon_boomer weapon_chaingun weapon_etf_rifle"
	 " weapon_machinegun weapon_blaster", "long range: quickswitch 1"},
	{"cycleweap weapon_supershotgun weapon_shotgun weapon_chainfist",
	 "close range: quickswitch 2"},
	{"cycleweap weapon_phalanx weapon_rocketlauncher weapon_proxlauncher"
	 " weapon_grenadelauncher", "explosives: quickswitch 3"},
	{"cycleweap weapon_bfg weapon_disintegrator weapon_railgun weapon_hyperblaster"
	 " ammo_tesla ammo_trap", "special: quickswitch 4"},
	{"prefweap weapon_railgun weapon_plasmabeam weapon_boomer weapon_hyperblaster weapon_chaingun"
	 " weapon_supershotgun weapon_etf_rifle weapon_machinegun weapon_shotgun weapon_blaster",
	 "best safe weapon"},
	{"prefweap weapon_bfg weapon_disintegrator weapon_phalanx weapon_railgun weapon_rocketlauncher"
	 " weapon_plasmabeam weapon_boomer weapon_hyperblaster weapon_grenadelauncher weapon_chaingun"
	 " weapon_proxlauncher ammo_grenades weapon_supershotgun", "best unsafe weapon"},
	{"centerview", "center view"},
	{"inven", "inventory"},
	{"invuse", "use item"},
	{"+use", "interact / revive"},
	{"invdrop", "drop item"},
	{"invprev", "prev item"},
	{"invnext", "next item"},
	{"cmd help", "help computer"},
	{"+gyroaction", "gyro off / on"},
	{"+joyaltselector", "alt buttons modifier"}
};

static menuframework_s s_controller_buttons_menu;
static menuaction_s s_controller_buttons_actions[ARRLEN(controller_bindnames)];

static const char *
DrawControllerButtonBindingFuncCompactValue(void *self)
{
	menuaction_s *a = (menuaction_s *)self;
	return M_CompactBinding(controller_bindnames[a->generic.localdata[0]][0], KEYS_CONTROLLER, true,
		menukeyitem_bind && Menu_ItemAtCursor(a->generic.parent) == a);
}

static void
DrawControllerButtonBindingFunc(void *self)
{
	int keys[2];
	menuaction_s *a = (menuaction_s *)self;
	float scale = SCR_GetMenuScale();

	M_FindKeysForCommand(controller_bindnames[a->generic.localdata[0]][0], keys, KEYS_CONTROLLER);

	if (keys[0] == -1)
	{
		Menu_DrawString(a->generic.x + a->generic.parent->x + RCOLUMN_OFFSET * scale,
				a->generic.y + a->generic.parent->y, "???");
	}
	else
	{
		int x;
		const char *name;

		name = Key_KeynumToString_Joy(keys[0], -1);

		Menu_DrawString(a->generic.x + a->generic.parent->x + RCOLUMN_OFFSET * scale,
			a->generic.y + a->generic.parent->y, name);

		x = strlen(name) * 8;

		if (keys[1] != -1)
		{
			Menu_DrawString(a->generic.x + a->generic.parent->x + 24 * scale + (x * scale),
					a->generic.y + a->generic.parent->y, "or");
			Menu_DrawString(a->generic.x + a->generic.parent->x + 48 * scale + (x * scale),
					a->generic.y + a->generic.parent->y,
					Key_KeynumToString_Joy(keys[1], -1));
		}
	}
}

static void
ControllerButtonBindingFunc(void *self)
{
	menuaction_s *a = (menuaction_s *)self;
	int keys[2];

	M_FindKeysForCommand(controller_bindnames[a->generic.localdata[0]][0], keys, KEYS_CONTROLLER);

	if (keys[1] != -1)
	{
		M_UnbindCommand(controller_bindnames[a->generic.localdata[0]][0], KEYS_CONTROLLER);
	}

	menukeyitem_bind = true;

	Menu_SetStatusBar(&s_controller_buttons_menu, Menu_IsCompact() ? "PRESS A BUTTON TO ASSIGN" : "press a button for this action");
}

static void
ControllerButtons_MenuInit(void)
{
	int i;

	s_controller_buttons_menu.x = (int)(viddef.width * 0.50f);
	s_controller_buttons_menu.nitems = 0;
	s_controller_buttons_menu.cursordraw = KeyCursorDrawFunc;

	for (i = 0; i < ARRLEN(controller_bindnames); i++)
	{
		s_controller_buttons_actions[i].generic.type = MTYPE_ACTION;
		s_controller_buttons_actions[i].generic.flags = QMF_GRAYED;
		s_controller_buttons_actions[i].generic.x = 0;
		s_controller_buttons_actions[i].generic.y = (i * 9);
		s_controller_buttons_actions[i].generic.ownerdraw = DrawControllerButtonBindingFunc;
		s_controller_buttons_actions[i].generic.compact_value = DrawControllerButtonBindingFuncCompactValue;
		s_controller_buttons_actions[i].generic.localdata[0] = i;
		s_controller_buttons_actions[i].generic.name = controller_bindnames[s_controller_buttons_actions[i].generic.localdata[0]][1];

		Menu_AddItem(&s_controller_buttons_menu, (void *)&s_controller_buttons_actions[i]);
	}

	GamepadMenu_StatusPrompt(&s_controller_buttons_menu);
	Menu_Center(&s_controller_buttons_menu);
}

static void
ControllerButtons_MenuDraw(void)
{
	Menu_AdjustCursor(&s_controller_buttons_menu, 1);
	s_controller_buttons_menu.title = "GAMEPAD BUTTONS";
	if (!menukeyitem_bind)
		GamepadMenu_StatusPrompt(&s_controller_buttons_menu);
	Menu_Draw(&s_controller_buttons_menu);
}

static const char *
ControllerButtons_MenuKey(int key)
{
	menuaction_s *item = (menuaction_s *)Menu_ItemAtCursor(&s_controller_buttons_menu);

	if (menukeyitem_bind)
	{
		// Only controller buttons allowed
		if (key >= K_JOY_FIRST_BTN)
		{
			char cmd[1024];

			Com_sprintf(cmd, sizeof(cmd), "bind \"%s\" \"%s\"\n",
					Key_KeynumToString(key), controller_bindnames[item->generic.localdata[0]][0]);
			Cbuf_InsertText(cmd);
		}

		GamepadMenu_StatusPrompt(&s_controller_buttons_menu);
		menukeyitem_bind = false;
		return menu_out_sound;
	}

	key = Key_GetMenuKey(key);
	switch (key)
	{
		case K_ENTER:
			ControllerButtonBindingFunc(item);
			return menu_in_sound;
		case K_BACKSPACE:
			M_UnbindCommand(controller_bindnames[item->generic.localdata[0]][0], KEYS_CONTROLLER);
			return menu_out_sound;
		default:
			return Default_MenuKey(&s_controller_buttons_menu, key);
	}
}

static void
M_Menu_ControllerButtons_f(void)
{
	ControllerButtons_MenuInit();
	s_controller_buttons_menu.draw = ControllerButtons_MenuDraw;
	s_controller_buttons_menu.key  = ControllerButtons_MenuKey;

	M_PushMenu(&s_controller_buttons_menu);
}

/*
 * GAME CONTROLLER ALTERNATE BUTTONS MENU
 */

char *controller_alt_bindnames[][2] =
{
	{"+ads", "aim down sights"},
	{"quickgrenade", "quick grenade"},
	{"cyclegrenade", "cycle throwables"},
	{"weapnext", "next weapon"},
	{"weapprev", "previous weapon"},
	{"cycleweap weapon_plasmabeam weapon_boomer weapon_chaingun weapon_etf_rifle"
	 " weapon_machinegun weapon_blaster", "long range: quickswitch 1"},
	{"cycleweap weapon_supershotgun weapon_shotgun weapon_chainfist",
	 "close range: quickswitch 2"},
	{"cycleweap weapon_phalanx weapon_rocketlauncher weapon_proxlauncher"
	 " weapon_grenadelauncher", "explosives: quickswitch 3"},
	{"cycleweap weapon_bfg weapon_disintegrator weapon_railgun weapon_hyperblaster"
	 " ammo_tesla ammo_trap", "special: quickswitch 4"},
	{"prefweap weapon_railgun weapon_plasmabeam weapon_boomer weapon_hyperblaster weapon_chaingun"
	 " weapon_supershotgun weapon_etf_rifle weapon_machinegun weapon_shotgun weapon_blaster",
	 "best safe weapon"},
	{"prefweap weapon_bfg weapon_disintegrator weapon_phalanx weapon_railgun weapon_rocketlauncher"
	 " weapon_plasmabeam weapon_boomer weapon_hyperblaster weapon_grenadelauncher weapon_chaingun"
	 " weapon_proxlauncher ammo_grenades weapon_supershotgun", "best unsafe weapon"},
	{"centerview", "center view"},
	{"inven", "inventory"},
	{"invuse", "use item"},
	{"invdrop", "drop item"},
	{"invprev", "prev item"},
	{"invnext", "next item"},
	{"cmd help", "help computer"}
};

static menuframework_s s_controller_alt_buttons_menu;
static menuaction_s s_controller_alt_buttons_actions[ARRLEN(controller_alt_bindnames)];

static const char *
DrawControllerAltButtonBindingFuncCompactValue(void *self)
{
	menuaction_s *a = (menuaction_s *)self;
	return M_CompactBinding(controller_alt_bindnames[a->generic.localdata[0]][0], KEYS_CONTROLLER_ALT, true,
		menukeyitem_bind && Menu_ItemAtCursor(a->generic.parent) == a);
}

static void
DrawControllerAltButtonBindingFunc(void *self)
{
	int keys[2];
	menuaction_s *a = (menuaction_s *)self;
	float scale = SCR_GetMenuScale();

	M_FindKeysForCommand(controller_alt_bindnames[a->generic.localdata[0]][0], keys, KEYS_CONTROLLER_ALT);

	if (keys[0] == -1)
	{
		Menu_DrawString(a->generic.x + a->generic.parent->x + RCOLUMN_OFFSET * scale,
				a->generic.y + a->generic.parent->y, "???");
	}
	else
	{
		size_t x;
		const char *name;

		name = Key_KeynumToString_Joy(keys[0], -1);

		Menu_DrawString(a->generic.x + a->generic.parent->x + RCOLUMN_OFFSET * scale,
				a->generic.y + a->generic.parent->y, name);

		x = strlen(name) * 8;

		if (keys[1] != -1)
		{
			Menu_DrawString(a->generic.x + a->generic.parent->x + 24 * scale + (x * scale),
					a->generic.y + a->generic.parent->y, "or");
			Menu_DrawString(a->generic.x + a->generic.parent->x + 48 * scale + (x * scale),
					a->generic.y + a->generic.parent->y,
					Key_KeynumToString_Joy(keys[1], -1));
		}
	}
}

static void
ControllerAltButtonBindingFunc(void *self)
{
	menuaction_s *a = (menuaction_s *)self;
	int keys[2];

	M_FindKeysForCommand(controller_alt_bindnames[a->generic.localdata[0]][0], keys, KEYS_CONTROLLER_ALT);

	if (keys[1] != -1)
	{
		M_UnbindCommand(controller_alt_bindnames[a->generic.localdata[0]][0], KEYS_CONTROLLER_ALT);
	}

	menukeyitem_bind = true;

	Menu_SetStatusBar(&s_controller_alt_buttons_menu, Menu_IsCompact() ? "PRESS A BUTTON TO ASSIGN" : "press a button for this action");
}

static void
ControllerAltButtons_MenuInit(void)
{
	int i;

	s_controller_alt_buttons_menu.x = (int)(viddef.width * 0.50f);
	s_controller_alt_buttons_menu.nitems = 0;
	s_controller_alt_buttons_menu.cursordraw = KeyCursorDrawFunc;

	for (i = 0; i < ARRLEN(controller_alt_bindnames); i++)
	{
		s_controller_alt_buttons_actions[i].generic.type = MTYPE_ACTION;
		s_controller_alt_buttons_actions[i].generic.flags = QMF_GRAYED;
		s_controller_alt_buttons_actions[i].generic.x = 0;
		s_controller_alt_buttons_actions[i].generic.y = (i * 9);
		s_controller_alt_buttons_actions[i].generic.ownerdraw = DrawControllerAltButtonBindingFunc;
		s_controller_alt_buttons_actions[i].generic.compact_value = DrawControllerAltButtonBindingFuncCompactValue;
		s_controller_alt_buttons_actions[i].generic.localdata[0] = i;
		s_controller_alt_buttons_actions[i].generic.name = controller_alt_bindnames[s_controller_alt_buttons_actions[i].generic.localdata[0]][1];

		Menu_AddItem(&s_controller_alt_buttons_menu, (void *)&s_controller_alt_buttons_actions[i]);
	}

	GamepadMenu_StatusPrompt(&s_controller_alt_buttons_menu);
	Menu_Center(&s_controller_alt_buttons_menu);
}

static void
ControllerAltButtons_MenuDraw(void)
{
	Menu_AdjustCursor(&s_controller_alt_buttons_menu, 1);
	s_controller_alt_buttons_menu.title = "MODIFIER BUTTONS";
	if (!menukeyitem_bind)
		GamepadMenu_StatusPrompt(&s_controller_alt_buttons_menu);
	Menu_Draw(&s_controller_alt_buttons_menu);
}

static const char *
ControllerAltButtons_MenuKey(int key)
{
	menuaction_s *item = (menuaction_s *)Menu_ItemAtCursor(&s_controller_alt_buttons_menu);

	if (menukeyitem_bind)
	{
		// Only controller buttons allowed, different from the alt buttons modifier
		if (key >= K_JOY_FIRST_BTN && (keybindings[key] == NULL || strcmp(keybindings[key], "+joyaltselector") != 0))
		{
			char cmd[1024];
			key = key + (K_JOY_FIRST_BTN_ALT - K_JOY_FIRST_BTN);   // change input to its ALT mode

			Com_sprintf(cmd, sizeof(cmd), "bind \"%s\" \"%s\"\n",
					Key_KeynumToString(key), controller_alt_bindnames[item->generic.localdata[0]][0]);
			Cbuf_InsertText(cmd);
		}

		GamepadMenu_StatusPrompt(&s_controller_alt_buttons_menu);
		menukeyitem_bind = false;
		return menu_out_sound;
	}

	key = Key_GetMenuKey(key);
	switch (key)
	{
		case K_ENTER:
			ControllerAltButtonBindingFunc(item);
			return menu_in_sound;
		case K_BACKSPACE:
			M_UnbindCommand(controller_alt_bindnames[item->generic.localdata[0]][0], KEYS_CONTROLLER_ALT);
			return menu_out_sound;
		default:
			return Default_MenuKey(&s_controller_alt_buttons_menu, key);
	}
}

static void
M_Menu_ControllerAltButtons_f(void)
{
	ControllerAltButtons_MenuInit();
	s_controller_alt_buttons_menu.draw = ControllerAltButtons_MenuDraw;
	s_controller_alt_buttons_menu.key  = ControllerAltButtons_MenuKey;

	M_PushMenu(&s_controller_alt_buttons_menu);
}

#ifdef PP_VR
int
M_TouchMenuKey(int game_key, int menu_key)
{
	if (cls.key_dest == key_menu && m_active.key == Keyboard_Key && game_key == K_BTN_BACK)
		return K_BACKSPACE; /* Touch Y, just like a gamepad's top button. */
	if (cls.key_dest != key_menu ||
		(m_active.key != ControllerButtons_MenuKey &&
		m_active.key != ControllerAltButtons_MenuKey &&
		m_active.key != MultiplayerKeys_MenuKey))
		return menu_key;

	if (menukeyitem_bind)
		return game_key;

	return game_key == K_BTN_BACK ? K_BACKSPACE : menu_key;
}
#endif

/*
 * STICKS CONFIGURATION MENU
 */

static menuframework_s s_sticks_config_menu;

static menulist_s s_stk_layout_box;
static menuseparator_s s_stk_title_text[3];
static menuslider_s s_stk_expo_slider[2];
static menuslider_s s_stk_deadzone_slider[4];
static menuslider_s s_stk_threshold_slider;

extern qboolean show_gyro;

static void
StickLayoutFunc(void *unused)
{
	Cvar_SetValue("joy_layout", (int)s_stk_layout_box.curvalue);
}

static void
Stick_MenuInit(void)
{
	static const char *stick_layouts[] =
	{
		"default",
		"southpaw",
		"legacy",
		"legacy southpaw",
		0
	};

	static const char *stick_layouts_fs[] =
	{
		"default",
		"southpaw",
		"legacy",
		"legacy southpaw",
		"flick stick",
		"flick stick spaw",
		0
	};

	unsigned short int y = 0, i;
	float scale = SCR_GetMenuScale();

	s_sticks_config_menu.x = (int)(viddef.width * 0.50f);
	s_sticks_config_menu.nitems = 0;

	s_stk_layout_box.generic.type = MTYPE_SPINCONTROL;
	s_stk_layout_box.generic.x = 0;
	s_stk_layout_box.generic.y = y;
	s_stk_layout_box.generic.name = "layout";
	s_stk_layout_box.generic.callback = StickLayoutFunc;
	if (show_gyro || joy_layout->value > 3)
	{
		s_stk_layout_box.itemnames = stick_layouts_fs;
		s_stk_layout_box.curvalue = ClampCvar(0, 5, joy_layout->value);
	}
	else
	{
		s_stk_layout_box.itemnames = stick_layouts;
		s_stk_layout_box.curvalue = ClampCvar(0, 3, joy_layout->value);
	}

	s_stk_title_text[0].generic.name = "left stick";
	s_stk_title_text[0].generic.y = (y += 22);

	s_stk_expo_slider[0].generic.name = Menu_IsCompact() ? "Left stick response" : "expo";
	s_stk_expo_slider[0].generic.y = (y += 14);
	s_stk_expo_slider[0].cvar = "joy_left_expo";

	s_stk_deadzone_slider[0].generic.name = Menu_IsCompact() ? "Left stick axis snap" : "snap to axis";
	s_stk_deadzone_slider[0].generic.y = (y += 10);
	s_stk_deadzone_slider[0].cvar = "joy_left_snapaxis";

	s_stk_deadzone_slider[1].generic.name = Menu_IsCompact() ? "Left stick deadzone" : "deadzone";
	s_stk_deadzone_slider[1].generic.y = (y += 10);
	s_stk_deadzone_slider[1].cvar = "joy_left_deadzone";

	s_stk_title_text[1].generic.name = "right stick";
	s_stk_title_text[1].generic.y = (y += 22);

	s_stk_expo_slider[1].generic.name = Menu_IsCompact() ? "Right stick response" : "expo";
	s_stk_expo_slider[1].generic.y = (y += 14);
	s_stk_expo_slider[1].cvar = "joy_right_expo";

	s_stk_deadzone_slider[2].generic.name = Menu_IsCompact() ? "Right stick axis snap" : "snap to axis";
	s_stk_deadzone_slider[2].generic.y = (y += 10);
	s_stk_deadzone_slider[2].cvar = "joy_right_snapaxis";

	s_stk_deadzone_slider[3].generic.name = Menu_IsCompact() ? "Right stick deadzone" : "deadzone";
	s_stk_deadzone_slider[3].generic.y = (y += 10);
	s_stk_deadzone_slider[3].cvar = "joy_right_deadzone";

	for (i = 0; i < 2; i++)
	{
		s_stk_title_text[i].generic.type = MTYPE_SEPARATOR;
		s_stk_title_text[i].generic.x = 48 * scale;

		s_stk_expo_slider[i].generic.type = MTYPE_SLIDER;
		s_stk_expo_slider[i].generic.x = 0;
		s_stk_expo_slider[i].minvalue = 1;
		s_stk_expo_slider[i].maxvalue = 5;
	}

	for (i = 0; i < 4; i++)
	{
		s_stk_deadzone_slider[i].generic.type = MTYPE_SLIDER;
		s_stk_deadzone_slider[i].generic.x = 0;
		s_stk_deadzone_slider[i].minvalue = 0.0f;
		s_stk_deadzone_slider[i].maxvalue = 0.50f;
		s_stk_deadzone_slider[i].slidestep = 0.01f;
		s_stk_deadzone_slider[i].printformat = "%.2f";
	}

	s_stk_title_text[2].generic.type = MTYPE_SEPARATOR;
	s_stk_title_text[2].generic.x = 48 * scale;
	s_stk_title_text[2].generic.y = (y += 22);
	s_stk_title_text[2].generic.name = "both sticks";

	s_stk_threshold_slider.generic.name = "outer thresh";
	s_stk_threshold_slider.generic.x = 0;
	s_stk_threshold_slider.generic.y = (y += 14);
	s_stk_threshold_slider.cvar = "joy_outer_threshold";
	s_stk_threshold_slider.minvalue = 0.0f;
	s_stk_threshold_slider.maxvalue = 0.30f;
	s_stk_threshold_slider.slidestep = 0.01f;
	s_stk_threshold_slider.printformat = "%.2f";

	Menu_AddItem(&s_sticks_config_menu, (void *)&s_stk_layout_box);
	Menu_AddItem(&s_sticks_config_menu, (void *)&s_stk_title_text[0]);
	Menu_AddItem(&s_sticks_config_menu, (void *)&s_stk_expo_slider[0]);
	Menu_AddItem(&s_sticks_config_menu, (void *)&s_stk_deadzone_slider[0]);
	Menu_AddItem(&s_sticks_config_menu, (void *)&s_stk_deadzone_slider[1]);
	Menu_AddItem(&s_sticks_config_menu, (void *)&s_stk_title_text[1]);
	Menu_AddItem(&s_sticks_config_menu, (void *)&s_stk_expo_slider[1]);
	Menu_AddItem(&s_sticks_config_menu, (void *)&s_stk_deadzone_slider[2]);
	Menu_AddItem(&s_sticks_config_menu, (void *)&s_stk_deadzone_slider[3]);
	Menu_AddItem(&s_sticks_config_menu, (void *)&s_stk_title_text[2]);
	Menu_AddItem(&s_sticks_config_menu, (void *)&s_stk_threshold_slider);

	Menu_Center(&s_sticks_config_menu);
}

static void
Stick_MenuDraw(void)
{
	Menu_AdjustCursor(&s_sticks_config_menu, 1);
	s_sticks_config_menu.title = "ANALOG STICKS";
	Menu_Draw(&s_sticks_config_menu);
}

static const char *
Stick_MenuKey(int key)
{
	return Default_MenuKey(&s_sticks_config_menu, key);
}

static void
M_Menu_Stick_f(void)
{
	Stick_MenuInit();
	s_sticks_config_menu.draw = Stick_MenuDraw;
	s_sticks_config_menu.key  = Stick_MenuKey;

	M_PushMenu(&s_sticks_config_menu);
}

/*
 * GYRO OPTIONS MENU
 */

static menuframework_s s_gyro_menu;

static menulist_s s_gyro_mode_box;
static menulist_s s_gyro_space_box;
static menulist_s s_gyro_local_roll_box;
static menuslider_s s_gyro_yawsensitivity_slider;
static menuslider_s s_gyro_pitchsensitivity_slider;
static menuslider_s s_gyro_tightening_slider;
static menuslider_s s_gyro_smoothing_slider;
static menulist_s s_gyro_acceleration_box;
static menuslider_s s_gyro_accel_mult_slider;
static menuslider_s s_gyro_accel_lower_thresh_slider;
static menuslider_s s_gyro_accel_upper_thresh_slider;
static menuseparator_s s_calibrating_text[2];
static menuaction_s s_calibrate_gyro;

extern void StartCalibration(void);
extern qboolean IsCalibrationZero(void);

static void M_Menu_Joy_f(void);
static void M_Menu_Gyro_f(void);

static void
CalibrateGyroFunc(void *unused)
{
	if (!show_gyro)
	{
		return;
	}

	m_popup_string = "Calibrating, please wait...";
	m_popup_endtime = cls.realtime + 4650;
	M_Popup();
	R_EndFrame();
	StartCalibration();
}

void
CalibrationFinishedCallback(void)
{
	Menu_SetStatusBar(&s_gyro_menu, NULL);
	m_popup_string = "Calibration complete!";
	m_popup_endtime = cls.realtime + 1900;
	M_Popup();
	R_EndFrame();
}

static void
GyroModeFunc(void *unused)
{
	Cvar_SetValue("gyro_mode", (int)s_gyro_mode_box.curvalue);
}

static void
GyroSpaceFunc(void *unused)
{
	Cvar_SetValue("gyro_space", s_gyro_space_box.curvalue);

	// Force the menu to refresh.
	M_PopMenuSilent();
	M_Menu_Gyro_f();
}

static void
GyroLocalRollFunc(void *unused)
{
	Cvar_SetValue("gyro_local_roll", s_gyro_local_roll_box.curvalue);
}

static void
GyroAccelerationFunc(void *unused)
{
	Cvar_SetValue("gyro_acceleration", s_gyro_acceleration_box.curvalue);

	// Force the menu to refresh.
	M_PopMenuSilent();
	M_Menu_Gyro_f();
}

static void
GyroAcceThreshFunc(void *unused)
{
	// Make sure the accel upper threshold is always greater than or equal to
	// the accel lower threshold.
	const float min_value = Cvar_VariableValue("gyro_accel_lower_thresh");
	float value = Cvar_VariableValue("gyro_accel_upper_thresh");
	value = ClampCvar(min_value, GYRO_MAX_ACCEL_THRESH, value);
	Cvar_SetValue("gyro_accel_upper_thresh", value);
}

static void
Gyro_MenuInit(void)
{
	static const char *gyro_modes[] =
	{
		"always off",
		"off, button enables",
		"on, button disables",
		"always on",
		0
	};

	static const char *gyro_space_choices[] =
	{
		"local",
		"player",
		"world",
		0
	};

	static const char *gyro_local_roll_choices[] =
	{
		"off",
		"on",
		"on, invert",
		0
	};

	static const char *onoff_names[] =
	{
		"off",
		"on",
		0
	};

	unsigned short int y = 0;
	float scale = SCR_GetMenuScale();

	s_gyro_menu.x = (int)(viddef.width * 0.50f);
	s_gyro_menu.nitems = 0;

	s_gyro_mode_box.generic.type = MTYPE_SPINCONTROL;
	s_gyro_mode_box.generic.x = 0;
	s_gyro_mode_box.generic.y = y;
	s_gyro_mode_box.generic.name = "gyro mode";
	s_gyro_mode_box.generic.callback = GyroModeFunc;
	s_gyro_mode_box.itemnames = gyro_modes;
	s_gyro_mode_box.curvalue = ClampCvar(0, 3, gyro_mode->value);

	s_gyro_space_box.generic.type = MTYPE_SPINCONTROL;
	s_gyro_space_box.generic.x = 0;
	s_gyro_space_box.generic.y = (y += 10);
	s_gyro_space_box.generic.name = "gyro space";
	s_gyro_space_box.generic.callback = GyroSpaceFunc;
	s_gyro_space_box.itemnames = gyro_space_choices;
	s_gyro_space_box.curvalue =
		ClampCvar(GYRO_SPACE_LOCAL, GYRO_SPACE_WORLD,
				  Cvar_VariableValue("gyro_space"));

	if (s_gyro_space_box.curvalue == GYRO_SPACE_LOCAL)
	{
		s_gyro_local_roll_box.generic.type = MTYPE_SPINCONTROL;
		s_gyro_local_roll_box.generic.x = 0;
		s_gyro_local_roll_box.generic.y = (y += 10);
		s_gyro_local_roll_box.generic.name = "local roll";
		s_gyro_local_roll_box.generic.callback = GyroLocalRollFunc;
		s_gyro_local_roll_box.itemnames = gyro_local_roll_choices;
		s_gyro_local_roll_box.curvalue =
			ClampCvar(GYRO_LOCAL_ROLL_OFF, GYRO_LOCAL_ROLL_INVERT,
					  Cvar_VariableValue("gyro_local_roll"));
	}

	s_gyro_yawsensitivity_slider.generic.type = MTYPE_SLIDER;
	s_gyro_yawsensitivity_slider.generic.x = 0;
	s_gyro_yawsensitivity_slider.generic.y = (y += 20);
	s_gyro_yawsensitivity_slider.generic.name = "yaw sensitivity";
	s_gyro_yawsensitivity_slider.cvar = "gyro_yawsensitivity";
	s_gyro_yawsensitivity_slider.minvalue = GYRO_MIN_SENS;
	s_gyro_yawsensitivity_slider.maxvalue = GYRO_MAX_SENS;
	s_gyro_yawsensitivity_slider.slidestep = GYRO_STEP_SENS;
	s_gyro_yawsensitivity_slider.abs = true;

	s_gyro_pitchsensitivity_slider.generic.type = MTYPE_SLIDER;
	s_gyro_pitchsensitivity_slider.generic.x = 0;
	s_gyro_pitchsensitivity_slider.generic.y = (y += 10);
	s_gyro_pitchsensitivity_slider.generic.name = "pitch sensitivity";
	s_gyro_pitchsensitivity_slider.cvar = "gyro_pitchsensitivity";
	s_gyro_pitchsensitivity_slider.minvalue = GYRO_MIN_SENS;
	s_gyro_pitchsensitivity_slider.maxvalue = GYRO_MAX_SENS;
	s_gyro_pitchsensitivity_slider.slidestep = GYRO_STEP_SENS;
	s_gyro_pitchsensitivity_slider.abs = true;

	s_gyro_tightening_slider.generic.type = MTYPE_SLIDER;
	s_gyro_tightening_slider.generic.x = 0;
	s_gyro_tightening_slider.generic.y = (y += 20);
	s_gyro_tightening_slider.generic.name = "tightening";
	s_gyro_tightening_slider.cvar = "gyro_tightening";
	s_gyro_tightening_slider.minvalue = GYRO_MIN_TIGHT_THRESH;
	s_gyro_tightening_slider.maxvalue = GYRO_MAX_TIGHT_THRESH;
	s_gyro_tightening_slider.slidestep = GYRO_STEP_TIGHT_THRESH;

	s_gyro_smoothing_slider.generic.type = MTYPE_SLIDER;
	s_gyro_smoothing_slider.generic.x = 0;
	s_gyro_smoothing_slider.generic.y = (y += 10);
	s_gyro_smoothing_slider.generic.name = "smoothing";
	s_gyro_smoothing_slider.cvar = "gyro_smoothing";
	s_gyro_smoothing_slider.minvalue = GYRO_MIN_SMOOTH_THRESH;
	s_gyro_smoothing_slider.maxvalue = GYRO_MAX_SMOOTH_THRESH;
	s_gyro_smoothing_slider.slidestep = GYRO_STEP_SMOOTH_THRESH;

	s_gyro_acceleration_box.generic.type = MTYPE_SPINCONTROL;
	s_gyro_acceleration_box.generic.x = 0;
	s_gyro_acceleration_box.generic.y = (y += 20);
	s_gyro_acceleration_box.generic.name = "acceleration";
	s_gyro_acceleration_box.generic.callback = GyroAccelerationFunc;
	s_gyro_acceleration_box.itemnames = onoff_names;
	s_gyro_acceleration_box.curvalue =
		(Cvar_VariableValue("gyro_acceleration") > 0);

	if (s_gyro_acceleration_box.curvalue)
	{
		s_gyro_accel_mult_slider.generic.type = MTYPE_SLIDER;
		s_gyro_accel_mult_slider.generic.x = 0;
		s_gyro_accel_mult_slider.generic.y = (y += 10);
		s_gyro_accel_mult_slider.generic.name = Menu_IsCompact() ? "Accel multiplier" : "multiplier";
		s_gyro_accel_mult_slider.cvar = "gyro_accel_multiplier";
		s_gyro_accel_mult_slider.minvalue = GYRO_MIN_ACCEL_MULT;
		s_gyro_accel_mult_slider.maxvalue = GYRO_MAX_ACCEL_MULT;
		s_gyro_accel_mult_slider.slidestep = GYRO_STEP_ACCEL_MULT;

		s_gyro_accel_lower_thresh_slider.generic.type = MTYPE_SLIDER;
		s_gyro_accel_lower_thresh_slider.generic.x = 0;
		s_gyro_accel_lower_thresh_slider.generic.y = (y += 10);
		s_gyro_accel_lower_thresh_slider.generic.name = Menu_IsCompact() ? "Accel lower threshold" : "lower thresh";
		s_gyro_accel_lower_thresh_slider.generic.callback = GyroAcceThreshFunc;
		s_gyro_accel_lower_thresh_slider.cvar = "gyro_accel_lower_thresh";
		s_gyro_accel_lower_thresh_slider.minvalue = GYRO_MIN_ACCEL_THRESH;
		s_gyro_accel_lower_thresh_slider.maxvalue = GYRO_MAX_ACCEL_THRESH;
		s_gyro_accel_lower_thresh_slider.slidestep = GYRO_STEP_ACCEL_THRESH;
		s_gyro_accel_lower_thresh_slider.printformat = "%.0f";

		s_gyro_accel_upper_thresh_slider.generic.type = MTYPE_SLIDER;
		s_gyro_accel_upper_thresh_slider.generic.x = 0;
		s_gyro_accel_upper_thresh_slider.generic.y = (y += 10);
		s_gyro_accel_upper_thresh_slider.generic.name = Menu_IsCompact() ? "Accel upper threshold" : "upper thresh";
		s_gyro_accel_upper_thresh_slider.generic.callback = GyroAcceThreshFunc;
		s_gyro_accel_upper_thresh_slider.cvar = "gyro_accel_upper_thresh";
		s_gyro_accel_upper_thresh_slider.minvalue = GYRO_MIN_ACCEL_THRESH;
		s_gyro_accel_upper_thresh_slider.maxvalue = GYRO_MAX_ACCEL_THRESH;
		s_gyro_accel_upper_thresh_slider.slidestep = GYRO_STEP_ACCEL_THRESH;
		s_gyro_accel_upper_thresh_slider.printformat = "%.0f";
	}

	s_calibrating_text[0].generic.type = MTYPE_SEPARATOR;
	s_calibrating_text[0].generic.x = 48 * scale + 32;
	s_calibrating_text[0].generic.y = (y += 20);
	s_calibrating_text[0].generic.name = Menu_IsCompact() ? "Place gamepad on a flat," : "place the gamepad on a flat,";

	s_calibrating_text[1].generic.type = MTYPE_SEPARATOR;
	s_calibrating_text[1].generic.x = 48 * scale + 32;
	s_calibrating_text[1].generic.y = (y += 10);
	s_calibrating_text[1].generic.name = Menu_IsCompact() ? "stable surface, then:" : "stable surface to...";

	s_calibrate_gyro.generic.type = MTYPE_ACTION;
	s_calibrate_gyro.generic.x = 0;
	s_calibrate_gyro.generic.y = (y += 15);
	s_calibrate_gyro.generic.name = "calibrate";
	s_calibrate_gyro.generic.callback = CalibrateGyroFunc;

	Menu_AddItem(&s_gyro_menu, (void *)&s_gyro_mode_box);
	Menu_AddItem(&s_gyro_menu, (void *)&s_gyro_space_box);

	if (s_gyro_space_box.curvalue == GYRO_SPACE_LOCAL)
	{
		Menu_AddItem(&s_gyro_menu, (void *)&s_gyro_local_roll_box);
	}

	Menu_AddItem(&s_gyro_menu, (void *)&s_gyro_yawsensitivity_slider);
	Menu_AddItem(&s_gyro_menu, (void *)&s_gyro_pitchsensitivity_slider);
	Menu_AddItem(&s_gyro_menu, (void *)&s_gyro_tightening_slider);
	Menu_AddItem(&s_gyro_menu, (void *)&s_gyro_smoothing_slider);
	Menu_AddItem(&s_gyro_menu, (void *)&s_gyro_acceleration_box);

	if (s_gyro_acceleration_box.curvalue)
	{
		Menu_AddItem(&s_gyro_menu, (void *)&s_gyro_accel_mult_slider);
		Menu_AddItem(&s_gyro_menu, (void *)&s_gyro_accel_lower_thresh_slider);
		Menu_AddItem(&s_gyro_menu, (void *)&s_gyro_accel_upper_thresh_slider);
	}

	Menu_AddItem(&s_gyro_menu, (void *)&s_calibrating_text[0]);
	Menu_AddItem(&s_gyro_menu, (void *)&s_calibrating_text[1]);
	Menu_AddItem(&s_gyro_menu, (void *)&s_calibrate_gyro);

	if (IsCalibrationZero())
	{
		Menu_SetStatusBar(&s_gyro_menu, "Calibration required");
	}

	Menu_Center(&s_gyro_menu);
}

static void
Gyro_MenuDraw(void)
{
	Menu_AdjustCursor(&s_gyro_menu, 1);
	s_gyro_menu.title = "GYRO AIMING";
	Menu_Draw(&s_gyro_menu);
	M_Popup();
}

static const char *
Gyro_MenuKey(int key)
{
	return Default_MenuKey(&s_gyro_menu, key);
}

static void
M_Menu_Gyro_f(void)
{
	Gyro_MenuInit();
	s_gyro_menu.draw = Gyro_MenuDraw;
	s_gyro_menu.key  = Gyro_MenuKey;

	M_PushMenu(&s_gyro_menu);
}

/*
 * JOY MENU
 */
static menuslider_s s_joy_preset_slider;
static menulist_s s_joy_preset_box;
static menulist_s s_joy_advanced_box;
static menulist_s s_joy_invertpitch_box;
static menuslider_s s_joy_yawspeed_slider;
static menuslider_s s_joy_pitchspeed_slider;
static menuslider_s s_joy_extra_yawspeed_slider;
static menuslider_s s_joy_extra_pitchspeed_slider;
static menuslider_s s_joy_ramp_time_slider;
static menuslider_s s_joy_haptic_slider;
static menuaction_s s_joy_stickcfg_action;
static menuaction_s s_joy_gyro_action;
static menuaction_s s_joy_customize_buttons_action;
static menuaction_s s_joy_customize_alt_buttons_action;

extern void IN_ApplyJoyPreset(void);
extern qboolean IN_MatchJoyPreset(void);

static void
RefreshJoyMenuFunc(void *unused)
{
	M_PopMenuSilent();
	M_Menu_Joy_f();
}

static void
JoyPresetFunc(void *unused)
{
	IN_ApplyJoyPreset();
	RefreshJoyMenuFunc(NULL);
}

static void
JoyAdvancedFunc(void *unused)
{
	Cvar_SetValue("joy_advanced", s_joy_advanced_box.curvalue);
	RefreshJoyMenuFunc(NULL);
}

static void
CustomizeControllerButtonsFunc(void *unused)
{
	M_Menu_ControllerButtons_f();
}

static void
CustomizeControllerAltButtonsFunc(void *unused)
{
	M_Menu_ControllerAltButtons_f();
}

static void
ConfigStickFunc(void *unused)
{
	M_Menu_Stick_f();
}

static void
ConfigGyroFunc(void *unused)
{
	M_Menu_Gyro_f();
}

static void
InvertJoyPitchFunc(void *unused)
{
	Cvar_SetValue("joy_pitchspeed", -Cvar_VariableValue("joy_pitchspeed"));
}

static void
Joy_MenuInit(void)
{
	static const char *yesno_names[] =
	{
		"no",
		"yes",
		0
	};

	static const char *custom_names[] =
	{
		"",
		"custom",
		"",
		0,
	};

	extern qboolean show_haptic;
	unsigned short int y = 0;

	s_joy_menu.x = (int)(viddef.width * 0.50f);
	s_joy_menu.nitems = 0;

	if (IN_MatchJoyPreset())
	{
		s_joy_preset_slider.generic.type = MTYPE_SLIDER;
		s_joy_preset_slider.generic.x = 0;
		s_joy_preset_slider.generic.y = y;
		s_joy_preset_slider.generic.name = "look sensitivity";
		s_joy_preset_slider.generic.callback = JoyPresetFunc;
		s_joy_preset_slider.cvar = "joy_sensitivity";
		s_joy_preset_slider.minvalue = 0.0f;
		s_joy_preset_slider.maxvalue = 8.0f;
		s_joy_preset_slider.slidestep = 1.0f;
		s_joy_preset_slider.printformat = "%.0f";
		Menu_AddItem(&s_joy_menu, (void *)&s_joy_preset_slider);
	}
	else // Display "custom"
	{
		s_joy_preset_box.generic.type = MTYPE_SPINCONTROL;
		s_joy_preset_box.generic.x = 0;
		s_joy_preset_box.generic.y = y;
		s_joy_preset_box.generic.name = "look sensitivity";
		s_joy_preset_box.generic.callback = JoyPresetFunc;
		s_joy_preset_box.itemnames = custom_names;
		s_joy_preset_box.curvalue = 1;
		Menu_AddItem(&s_joy_menu, (void *)&s_joy_preset_box);
	}

	s_joy_advanced_box.generic.type = MTYPE_SPINCONTROL;
	s_joy_advanced_box.generic.x = 0;
	s_joy_advanced_box.generic.y = (y += 10);
	s_joy_advanced_box.generic.name = "show advanced";
	s_joy_advanced_box.generic.callback = JoyAdvancedFunc;
	s_joy_advanced_box.itemnames = yesno_names;
	s_joy_advanced_box.curvalue = (Cvar_VariableValue("joy_advanced") > 0);
	Menu_AddItem(&s_joy_menu, (void *)&s_joy_advanced_box);

	if (s_joy_advanced_box.curvalue)
	{
		s_joy_yawspeed_slider.generic.type = MTYPE_SLIDER;
		s_joy_yawspeed_slider.generic.x = 0;
		s_joy_yawspeed_slider.generic.y = (y += 10);
		s_joy_yawspeed_slider.generic.name = "yaw speed";
		s_joy_yawspeed_slider.generic.callback = RefreshJoyMenuFunc;
		s_joy_yawspeed_slider.cvar = "joy_yawspeed";
		s_joy_yawspeed_slider.minvalue = 0.0f;
		s_joy_yawspeed_slider.maxvalue = 720.0f;
		s_joy_yawspeed_slider.slidestep = 10.0f;
		s_joy_yawspeed_slider.printformat = "%.0f";
		Menu_AddItem(&s_joy_menu, (void *)&s_joy_yawspeed_slider);

		s_joy_pitchspeed_slider.generic.type = MTYPE_SLIDER;
		s_joy_pitchspeed_slider.generic.x = 0;
		s_joy_pitchspeed_slider.generic.y = (y += 10);
		s_joy_pitchspeed_slider.generic.name = "pitch speed";
		s_joy_pitchspeed_slider.generic.callback = RefreshJoyMenuFunc;
		s_joy_pitchspeed_slider.cvar = "joy_pitchspeed";
		s_joy_pitchspeed_slider.minvalue = 0.0f;
		s_joy_pitchspeed_slider.maxvalue = 720.0f;
		s_joy_pitchspeed_slider.slidestep = 10.0f;
		s_joy_pitchspeed_slider.printformat = "%.0f";
		s_joy_pitchspeed_slider.abs = true;
		Menu_AddItem(&s_joy_menu, (void *)&s_joy_pitchspeed_slider);

		s_joy_extra_yawspeed_slider.generic.type = MTYPE_SLIDER;
		s_joy_extra_yawspeed_slider.generic.x = 0;
		s_joy_extra_yawspeed_slider.generic.y = (y += 10);
		s_joy_extra_yawspeed_slider.generic.name = "extra yaw speed";
		s_joy_extra_yawspeed_slider.cvar = "joy_extra_yawspeed";
		s_joy_extra_yawspeed_slider.generic.callback = RefreshJoyMenuFunc;
		s_joy_extra_yawspeed_slider.minvalue = 0.0f;
		s_joy_extra_yawspeed_slider.maxvalue = 720.0f;
		s_joy_extra_yawspeed_slider.slidestep = 10.0f;
		s_joy_extra_yawspeed_slider.printformat = "%.0f";
		Menu_AddItem(&s_joy_menu, (void *)&s_joy_extra_yawspeed_slider);

		s_joy_extra_pitchspeed_slider.generic.type = MTYPE_SLIDER;
		s_joy_extra_pitchspeed_slider.generic.x = 0;
		s_joy_extra_pitchspeed_slider.generic.y = (y += 10);
		s_joy_extra_pitchspeed_slider.generic.name = "extra pitch speed";
		s_joy_extra_pitchspeed_slider.cvar = "joy_extra_pitchspeed";
		s_joy_extra_pitchspeed_slider.generic.callback = RefreshJoyMenuFunc;
		s_joy_extra_pitchspeed_slider.minvalue = 0.0f;
		s_joy_extra_pitchspeed_slider.maxvalue = 720.0f;
		s_joy_extra_pitchspeed_slider.slidestep = 10.0f;
		s_joy_extra_pitchspeed_slider.printformat = "%.0f";
		Menu_AddItem(&s_joy_menu, (void *)&s_joy_extra_pitchspeed_slider);

		s_joy_ramp_time_slider.generic.type = MTYPE_SLIDER;
		s_joy_ramp_time_slider.generic.x = 0;
		s_joy_ramp_time_slider.generic.y = (y += 10);
		s_joy_ramp_time_slider.generic.name = "ramp time";
		s_joy_ramp_time_slider.cvar = "joy_ramp_time";
		s_joy_ramp_time_slider.generic.callback = RefreshJoyMenuFunc;
		s_joy_ramp_time_slider.minvalue = 0.0f;
		s_joy_ramp_time_slider.maxvalue = 1.0f;
		s_joy_ramp_time_slider.slidestep = 0.05f;
		s_joy_ramp_time_slider.printformat = "%.2f";
		Menu_AddItem(&s_joy_menu, (void *)&s_joy_ramp_time_slider);
	}

	s_joy_invertpitch_box.generic.type = MTYPE_SPINCONTROL;
	s_joy_invertpitch_box.generic.x = 0;
	s_joy_invertpitch_box.generic.y = (y += 10);
	s_joy_invertpitch_box.generic.name = "invert pitch";
	s_joy_invertpitch_box.generic.callback = InvertJoyPitchFunc;
	s_joy_invertpitch_box.itemnames = yesno_names;
	s_joy_invertpitch_box.curvalue = (Cvar_VariableValue("joy_pitchspeed") < 0);
	Menu_AddItem(&s_joy_menu, (void *)&s_joy_invertpitch_box);

	if (show_haptic) {
		s_joy_haptic_slider.generic.type = MTYPE_SLIDER;
		s_joy_haptic_slider.generic.x = 0;
		s_joy_haptic_slider.generic.y = (y += 20);
		s_joy_haptic_slider.generic.name = "rumble intensity";
		s_joy_haptic_slider.cvar = "joy_haptic_magnitude";
		s_joy_haptic_slider.minvalue = 0.0f;
		s_joy_haptic_slider.maxvalue = 2.0f;
		Menu_AddItem(&s_joy_menu, (void *)&s_joy_haptic_slider);
	}

	s_joy_stickcfg_action.generic.type = MTYPE_ACTION;
	s_joy_stickcfg_action.generic.x = 0;
	s_joy_stickcfg_action.generic.y = (y += 20);
	s_joy_stickcfg_action.generic.name = Menu_IsCompact() ? "Analog stick settings" : "sticks config";
	s_joy_stickcfg_action.generic.callback = ConfigStickFunc;
	Menu_AddItem(&s_joy_menu, (void *)&s_joy_stickcfg_action);

	if (show_gyro)
	{
		s_joy_gyro_action.generic.type = MTYPE_ACTION;
		s_joy_gyro_action.generic.x = 0;
		s_joy_gyro_action.generic.y = (y += 10);
		s_joy_gyro_action.generic.name = "gyro options";
		s_joy_gyro_action.generic.callback = ConfigGyroFunc;
		Menu_AddItem(&s_joy_menu, (void *)&s_joy_gyro_action);
	}

	s_joy_customize_buttons_action.generic.type = MTYPE_ACTION;
	s_joy_customize_buttons_action.generic.x = 0;
	s_joy_customize_buttons_action.generic.y = (y += 20);
	s_joy_customize_buttons_action.generic.name = "customize buttons";
	s_joy_customize_buttons_action.generic.callback = CustomizeControllerButtonsFunc;
	Menu_AddItem(&s_joy_menu, (void *)&s_joy_customize_buttons_action);

	s_joy_customize_alt_buttons_action.generic.type = MTYPE_ACTION;
	s_joy_customize_alt_buttons_action.generic.x = 0;
	s_joy_customize_alt_buttons_action.generic.y = (y += 10);
	s_joy_customize_alt_buttons_action.generic.name = Menu_IsCompact() ? "Modifier buttons" : "custom. alt buttons";
	s_joy_customize_alt_buttons_action.generic.callback = CustomizeControllerAltButtonsFunc;
	Menu_AddItem(&s_joy_menu, (void *)&s_joy_customize_alt_buttons_action);

	Menu_Center(&s_joy_menu);
}

static void
Joy_MenuDraw(void)
{
	Menu_AdjustCursor(&s_joy_menu, 1);
	s_joy_menu.title = "GAMEPAD SETTINGS";
	Menu_Draw(&s_joy_menu);
}

static const char *
Joy_MenuKey(int key)
{
	return Default_MenuKey(&s_joy_menu, key);
}

static void
M_Menu_Joy_f(void)
{
	Joy_MenuInit();
	s_joy_menu.draw = Joy_MenuDraw;
	s_joy_menu.key  = Joy_MenuKey;

	M_PushMenu(&s_joy_menu);
}

/*
 * CONTROLS MENU
 */

static menuframework_s s_options_menu;
static menuaction_s s_options_defaults_action;
static menuaction_s s_options_hudgameplay_action;
static menuaction_s s_options_customize_options_action;
static menuaction_s s_options_customize_joy_action;
static menuslider_s s_options_sensitivity_slider;
static menuslider_s s_options_zoom_sensitivity_slider;
static menuslider_s s_options_scope_sensitivity_slider;
static menulist_s s_options_freelook_box;
static menulist_s s_options_alwaysrun_box;
static menulist_s s_options_aimmode_box;
static menulist_s s_options_scopezoom_box;
static menulist_s s_options_invertmouse_box;
static menulist_s s_options_lookstrafe_box;
static menulist_s s_options_crosshair_box;
static menuslider_s s_options_sfxvolume_slider;
static menuslider_s s_options_voicevolume_slider;
static menulist_s s_options_oggshuffle_box;
static menuslider_s s_options_oggvolume_slider;
static menulist_s s_options_oggenable_box;
static menulist_s s_options_quality_list;
static menulist_s s_options_console_action;
static menulist_s s_options_pauseonfocus_box;

#ifdef PP_VR
static menulist_s s_options_vr_aim;
static menulist_s s_options_vr_turn;
static menuslider_s s_options_vr_turn_speed;
static menuslider_s s_options_vr_snap;
static menuslider_s s_options_vr_scale;
static qboolean s_options_vr_tight;

static void
VRAimFunc(void *unused)
{
	Cvar_SetValue("vr_aim_hand", s_options_vr_aim.curvalue);
}

static void
VRUpdateTurnSliders(void)
{
	s_options_vr_turn_speed.generic.flags = s_options_vr_turn.curvalue ? QMF_INACTIVE : 0;
	s_options_vr_snap.generic.flags = s_options_vr_turn.curvalue ? 0 : QMF_INACTIVE;
}

static void
VRTurnFunc(void *unused)
{
	Cvar_SetValue("vr_turn_mode", s_options_vr_turn.curvalue);
	VRUpdateTurnSliders();
}
#endif

static void
CrosshairFunc(void *unused)
{
	Cvar_SetValue("crosshair", (float)s_options_crosshair_box.curvalue);
}

static void
PauseFocusFunc(void *unused)
{
	Cvar_SetValue("vid_pauseonfocuslost", (float)s_options_pauseonfocus_box.curvalue);
}

static menuframework_s s_hudgameplay_menu;
static menuseparator_s s_hudgameplay_title;
static menulist_s s_hg_hitmarker_box;
static menulist_s s_hg_damagedir_box;
static menulist_s s_hg_lowcues_box;
static menulist_s s_hg_aimassist_box;
static menulist_s s_hg_predictfire_box;
static menulist_s s_hg_predictgun_box;
static menulist_s s_hg_gamebirdhud_box;
static menulist_s s_hg_showfps_box;
static menulist_s s_hg_showspeed_box;

static void
HudGameplayCallback(void *unused)
{
	Cvar_SetValue("cl_hitmarker", (float)s_hg_hitmarker_box.curvalue);
	Cvar_SetValue("cl_damagedir", (float)s_hg_damagedir_box.curvalue);
	Cvar_SetValue("cl_lowcues", (float)s_hg_lowcues_box.curvalue);
	Cvar_SetValue("cl_aimassist", (float)s_hg_aimassist_box.curvalue);
	Cvar_SetValue("cl_predict_fire", (float)s_hg_predictfire_box.curvalue);
	Cvar_SetValue("cl_predict_gun", (float)s_hg_predictgun_box.curvalue);
	Cvar_SetValue("scr_gamebird_hud", (float)s_hg_gamebirdhud_box.curvalue);
	Cvar_SetValue("cl_showfps", (float)s_hg_showfps_box.curvalue);
	Cvar_SetValue("cl_showspeed", (float)s_hg_showspeed_box.curvalue);
}

static void
HudGameplay_MenuInit(void)
{
	static const char *yes_no_names[] = {"no", "yes", 0};
	static const char *fps_names[] = {"off", "fps", "min/max/avg", "full", 0};
	static const char *speed_names[] = {"off", "top right", "crosshair", 0};
	int y = 0;
	float scale = SCR_GetMenuScale();

	s_hudgameplay_menu.x = (int)(viddef.width * 0.50f);
	s_hudgameplay_menu.nitems = 0;

	s_hudgameplay_title.generic.type = MTYPE_SEPARATOR;
	s_hudgameplay_title.generic.name = "HUD & Gameplay";
	s_hudgameplay_title.generic.x = (int)(48 * scale);
	s_hudgameplay_title.generic.y = y;

	s_hg_hitmarker_box.generic.type = MTYPE_SPINCONTROL;
	s_hg_hitmarker_box.generic.x = 0;
	s_hg_hitmarker_box.generic.y = (y += 20);
	s_hg_hitmarker_box.generic.name = "hit marker";
	s_hg_hitmarker_box.generic.callback = HudGameplayCallback;
	s_hg_hitmarker_box.itemnames = yes_no_names;
	s_hg_hitmarker_box.curvalue = (Cvar_VariableValue("cl_hitmarker") != 0);

	s_hg_damagedir_box.generic.type = MTYPE_SPINCONTROL;
	s_hg_damagedir_box.generic.x = 0;
	s_hg_damagedir_box.generic.y = (y += 10);
	s_hg_damagedir_box.generic.name = "damage direction";
	s_hg_damagedir_box.generic.callback = HudGameplayCallback;
	s_hg_damagedir_box.itemnames = yes_no_names;
	s_hg_damagedir_box.curvalue = (Cvar_VariableValue("cl_damagedir") != 0);

	s_hg_lowcues_box.generic.type = MTYPE_SPINCONTROL;
	s_hg_lowcues_box.generic.x = 0;
	s_hg_lowcues_box.generic.y = (y += 10);
	s_hg_lowcues_box.generic.name = "low health / ammo cues";
	s_hg_lowcues_box.generic.callback = HudGameplayCallback;
	s_hg_lowcues_box.itemnames = yes_no_names;
	s_hg_lowcues_box.curvalue = (Cvar_VariableValue("cl_lowcues") != 0);

	s_hg_aimassist_box.generic.type = MTYPE_SPINCONTROL;
	s_hg_aimassist_box.generic.x = 0;
	s_hg_aimassist_box.generic.y = (y += 10);
	s_hg_aimassist_box.generic.name = "gamepad aim assist";
	s_hg_aimassist_box.generic.callback = HudGameplayCallback;
	s_hg_aimassist_box.itemnames = yes_no_names;
	s_hg_aimassist_box.curvalue = (Cvar_VariableValue("cl_aimassist") != 0);

	s_hg_predictfire_box.generic.type = MTYPE_SPINCONTROL;
	s_hg_predictfire_box.generic.x = 0;
	s_hg_predictfire_box.generic.y = (y += 10);
	s_hg_predictfire_box.generic.name = "predict weapon fire";
	s_hg_predictfire_box.generic.callback = HudGameplayCallback;
	s_hg_predictfire_box.itemnames = yes_no_names;
	s_hg_predictfire_box.curvalue = (Cvar_VariableValue("cl_predict_fire") != 0);

	s_hg_predictgun_box.generic.type = MTYPE_SPINCONTROL;
	s_hg_predictgun_box.generic.x = 0;
	s_hg_predictgun_box.generic.y = (y += 10);
	s_hg_predictgun_box.generic.name = "predict gun animation";
	s_hg_predictgun_box.generic.callback = HudGameplayCallback;
	s_hg_predictgun_box.itemnames = yes_no_names;
	s_hg_predictgun_box.curvalue = (Cvar_VariableValue("cl_predict_gun") != 0);

	s_hg_gamebirdhud_box.generic.type = MTYPE_SPINCONTROL;
	s_hg_gamebirdhud_box.generic.x = 0;
	s_hg_gamebirdhud_box.generic.y = (y += 10);
	s_hg_gamebirdhud_box.generic.name = "compact HUD";
	s_hg_gamebirdhud_box.generic.callback = HudGameplayCallback;
	s_hg_gamebirdhud_box.itemnames = yes_no_names;
	s_hg_gamebirdhud_box.curvalue = (Cvar_VariableValue("scr_gamebird_hud") != 0);

	s_hg_showfps_box.generic.type = MTYPE_SPINCONTROL;
	s_hg_showfps_box.generic.x = 0;
	s_hg_showfps_box.generic.y = (y += 10);
	s_hg_showfps_box.generic.name = "show FPS";
	s_hg_showfps_box.generic.callback = HudGameplayCallback;
	s_hg_showfps_box.itemnames = fps_names;
	s_hg_showfps_box.curvalue = ClampCvar(0, 3, Cvar_VariableValue("cl_showfps"));

	s_hg_showspeed_box.generic.type = MTYPE_SPINCONTROL;
	s_hg_showspeed_box.generic.x = 0;
	s_hg_showspeed_box.generic.y = (y += 10);
	s_hg_showspeed_box.generic.name = "show speed";
	s_hg_showspeed_box.generic.callback = HudGameplayCallback;
	s_hg_showspeed_box.itemnames = speed_names;
	s_hg_showspeed_box.curvalue = ClampCvar(0, 2, Cvar_VariableValue("cl_showspeed"));

	Menu_AddItem(&s_hudgameplay_menu, &s_hudgameplay_title);
	Menu_AddItem(&s_hudgameplay_menu, &s_hg_hitmarker_box);
	Menu_AddItem(&s_hudgameplay_menu, &s_hg_damagedir_box);
	Menu_AddItem(&s_hudgameplay_menu, &s_hg_lowcues_box);
	Menu_AddItem(&s_hudgameplay_menu, &s_hg_aimassist_box);
	Menu_AddItem(&s_hudgameplay_menu, &s_hg_predictfire_box);
	Menu_AddItem(&s_hudgameplay_menu, &s_hg_predictgun_box);
	Menu_AddItem(&s_hudgameplay_menu, &s_hg_gamebirdhud_box);
	Menu_AddItem(&s_hudgameplay_menu, &s_hg_showfps_box);
	Menu_AddItem(&s_hudgameplay_menu, &s_hg_showspeed_box);
	Menu_Center(&s_hudgameplay_menu);
	if (s_hudgameplay_menu.cursor == 0)
	{
		s_hudgameplay_menu.cursor = 1;
	}
}

static void
HudGameplay_MenuDraw(void)
{
	s_hudgameplay_menu.title = "HUD & GAMEPLAY";
	Menu_Draw(&s_hudgameplay_menu);
}

static const char *
HudGameplay_MenuKey(int key)
{
	return Default_MenuKey(&s_hudgameplay_menu, key);
}

static void
HudGameplayFunc(void *unused)
{
	HudGameplay_MenuInit();
	s_hudgameplay_menu.draw = HudGameplay_MenuDraw;
	s_hudgameplay_menu.key = HudGameplay_MenuKey;
	M_PushMenu(&s_hudgameplay_menu);
}

static void
CustomizeControlsFunc(void *unused)
{
	M_Menu_Keys_f();
}

static void
CustomizeJoyFunc(void *unused)
{
	M_Menu_Joy_f();
}

static void
AlwaysRunFunc(void *unused)
{
	Cvar_SetValue("cl_run", (float)s_options_alwaysrun_box.curvalue);
}

static void
AimModeFunc(void *unused)
{
	Cvar_SetValue("cl_ads_toggle", (float)s_options_aimmode_box.curvalue);
}

static void
ScopeZoomFunc(void *unused)
{
	Cvar_SetValue(PP_SCOPE_LEVEL_CVAR, (float)s_options_scopezoom_box.curvalue);
}

static void
FreeLookFunc(void *unused)
{
	Cvar_SetValue("freelook", (float)s_options_freelook_box.curvalue);
}

static void
ControlsSetMenuItemValues(void)
{
#ifdef PP_VR
	float hand = Cvar_VariableValue("vr_aim_hand");
	s_options_vr_aim.curvalue = (hand == 1 || hand == 2) ? (int)hand : 0;
	s_options_vr_turn.curvalue = Cvar_VariableValue("vr_turn_mode") == 1;
	VRUpdateTurnSliders();
#endif
	s_options_oggshuffle_box.curvalue = Cvar_VariableValue("ogg_shuffle");
	s_options_oggenable_box.curvalue = (Cvar_VariableValue("ogg_enable") != 0);
	s_options_quality_list.curvalue = (Cvar_VariableValue("s_openal") == 0);
	s_options_alwaysrun_box.curvalue = (cl_run->value != 0);
	s_options_aimmode_box.curvalue = (Cvar_VariableValue("cl_ads_toggle") != 0);
	s_options_scopezoom_box.curvalue = CL_ScopeLevel();
	s_options_invertmouse_box.curvalue = (m_pitch->value < 0);
	s_options_lookstrafe_box.curvalue = (lookstrafe->value != 0);
	s_options_freelook_box.curvalue = (freelook->value != 0);
	s_options_crosshair_box.curvalue = ClampCvar(0, 3, crosshair->value);
#ifdef PP_VR
	/* Old configs may store 2 for automatic resume, now standard in VR. */
	s_options_pauseonfocus_box.curvalue = Cvar_VariableValue("vid_pauseonfocuslost") == 1;
#else
	s_options_pauseonfocus_box.curvalue = ClampCvar(0, 2, Cvar_VariableValue("vid_pauseonfocuslost"));
#endif
}

static void
ControlsResetDefaultsFunc(void *unused)
{
	Cbuf_AddText("exec default.cfg\n");
	Cbuf_AddText("exec yq2.cfg\n");
#ifdef PP_VR
	Cbuf_AddText("reset vr_aim_hand\nreset vr_turn_mode\nreset vr_turn_speed\n"
		"reset vr_snapturn_angle\nreset vr_render_scale\n"
		"reset vr_scope_level\nreset vr_scope_stabilization\n");
#endif
	Cbuf_Execute();

	ControlsSetMenuItemValues();
	s_options_oggshuffle_box.curvalue = 0;
}

static void
InvertMouseFunc(void *unused)
{
	Cvar_SetValue("m_pitch", -m_pitch->value);
}

static void
LookstrafeFunc(void *unused)
{
	Cvar_SetValue("lookstrafe", (float)!lookstrafe->value);
}

static void
OGGShuffleFunc(void *unused)
{
	Cvar_SetValue("ogg_shuffle", s_options_oggshuffle_box.curvalue);
}

static void
EnableOGGMusic(void *unused)
{
	Cvar_SetValue("ogg_enable", (float)s_options_oggenable_box.curvalue);

	if (s_options_oggenable_box.curvalue)
	{
		OGG_Init();
		OGG_InitTrackList();
		OGG_Stop();

		if (cls.state == ca_active)
		{
			OGG_PlayMapMusic();
		}
		else if (cls.state == ca_disconnected)
		{
			OGG_PlayMenuMusic();
		}
	}
	else
	{
		OGG_Shutdown();
	}
}

extern void Key_ClearTyping(void);

static void
ConsoleFunc(void *unused)
{
	SCR_EndLoadingPlaque(); /* get rid of loading plaque */

	if (cl.attractloop)
	{
		Cbuf_AddText("killserver\n");
		return;
	}

	Key_ClearTyping();
	Con_ClearNotify();

	M_ForceMenuOff();
	cls.key_dest = key_console;
	M_CommandKeyboard(menu_gamepad);

	if ((Cvar_VariableValue("maxclients") == 1) &&
			Com_ServerState())
	{
		Cvar_Set("paused", "1");
	}
}

static void
UpdateSoundBackendFunc(void *unused)
{
	Cvar_Set("s_openal", (s_options_quality_list.curvalue == 0)? "1":"0" );

	m_popup_string = "Restarting the sound system. This\n"
					 "could take up to a minute, so\n"
					 "please be patient.";
	m_popup_endtime = cls.realtime + 2000;
	M_Popup();

	/* the text box won't show up unless we do a buffer swap */
	R_EndFrame();

	CL_Snd_Restart_f();
}

static void
Options_MenuInit(void)
{
	extern qboolean show_gamepad;

	static const char *ogg_shuffle_items[] =
	{
		"default",
		"play once",
		"sequential",
		"random",
		"truly random",
		0
	};

	static const char *able_items[] =
	{
		"disabled",
		"enabled",
		0
	};

	static const char *sound_items[] =
	{
		"openal", "sdl", 0
	};

	static const char *yesno_names[] =
	{
		"no",
		"yes",
		0
	};

	static const char *aimmode_names[] =
	{
		"hold",
		"toggle",
		0
	};

	static const char *scopezoom_names[] =
	{
		"2x",
#ifdef PP_VR
		"3x",
#endif
		"5x",
		0
	};

	static const char* pause_names[] =
	{
		"yes",
		"no",
#ifndef PP_VR
		"unpause on re-focus",
#endif
		0
	};

	static const char *crosshair_names[] =
	{
		"none",
		"cross",
		"dot",
		"angle",
		0
	};

	float scale = SCR_GetMenuScale();
	unsigned short int y = 0;

	/* configure controls menu and menu items */
	s_options_menu.x = viddef.width / 2;
	s_options_menu.y = viddef.height / (2 * scale) - 58;
	s_options_menu.nitems = 0;

#ifdef PP_VR
	static const char *vr_aim_names[] = {"Headset", "Right Touch", "Left Touch", NULL};
	static const char *vr_turn_names[] = {"Smooth", "Snap", NULL};
	s_options_vr_aim.generic.type = MTYPE_SPINCONTROL;
	s_options_vr_aim.generic.name = "VR aim source";
	s_options_vr_aim.generic.y = y;
	s_options_vr_aim.generic.statusbar = "Button mappings stay the same";
	s_options_vr_aim.generic.callback = VRAimFunc;
	s_options_vr_aim.itemnames = vr_aim_names;
	Menu_AddItem(&s_options_menu, &s_options_vr_aim);

	s_options_vr_turn.generic.type = MTYPE_SPINCONTROL;
	s_options_vr_turn.generic.name = "VR turning";
	s_options_vr_turn.generic.y = (y += 10);
	s_options_vr_turn.generic.callback = VRTurnFunc;
	s_options_vr_turn.itemnames = vr_turn_names;
	Menu_AddItem(&s_options_menu, &s_options_vr_turn);

	s_options_vr_turn_speed.generic.type = MTYPE_SLIDER;
	s_options_vr_turn_speed.generic.name = "VR turn speed";
	s_options_vr_turn_speed.generic.y = (y += 10);
	s_options_vr_turn_speed.generic.statusbar = "Degrees per second at full tilt";
	s_options_vr_turn_speed.cvar = "vr_turn_speed";
	s_options_vr_turn_speed.minvalue = VR_TURN_SPEED_MIN;
	s_options_vr_turn_speed.maxvalue = VR_TURN_SPEED_MAX;
	s_options_vr_turn_speed.slidestep = 15;
	s_options_vr_turn_speed.printformat = "%.0f";
	Menu_AddItem(&s_options_menu, &s_options_vr_turn_speed);

	s_options_vr_snap.generic.type = MTYPE_SLIDER;
	s_options_vr_snap.generic.name = "VR snap angle";
	s_options_vr_snap.generic.y = (y += 10);
	s_options_vr_snap.generic.statusbar = "Degrees per turn (0 = off)";
	s_options_vr_snap.cvar = "vr_snapturn_angle";
	s_options_vr_snap.minvalue = 0;
	s_options_vr_snap.maxvalue = 90;
	s_options_vr_snap.slidestep = 5;
	s_options_vr_snap.printformat = "%.0f";
	Menu_AddItem(&s_options_menu, &s_options_vr_snap);

	s_options_vr_scale.generic.type = MTYPE_SLIDER;
	s_options_vr_scale.generic.name = "VR resolution";
	s_options_vr_scale.generic.y = (y += 10);
	s_options_vr_scale.generic.statusbar = "Lower for faster rendering. HUD stays full size.";
	s_options_vr_scale.cvar = "vr_render_scale";
	s_options_vr_scale.minvalue = 60;
	s_options_vr_scale.maxvalue = 100;
	s_options_vr_scale.slidestep = 5;
	s_options_vr_scale.printformat = "%.0f%%";
	Menu_AddItem(&s_options_menu, &s_options_vr_scale);
	y += 20;
#endif

	s_options_sfxvolume_slider.generic.type = MTYPE_SLIDER;
	s_options_sfxvolume_slider.generic.x = 0;
	s_options_sfxvolume_slider.generic.y = y;
	s_options_sfxvolume_slider.generic.name = "effects volume";
	s_options_sfxvolume_slider.cvar = "s_volume";
	s_options_sfxvolume_slider.minvalue = 0.0f;
	s_options_sfxvolume_slider.maxvalue = 1.0f;

	s_options_voicevolume_slider.generic.type = MTYPE_SLIDER;
	s_options_voicevolume_slider.generic.x = 0;
	s_options_voicevolume_slider.generic.y = (y += 10);
	s_options_voicevolume_slider.generic.name = "voice volume";
	s_options_voicevolume_slider.cvar = "s_voice_volume";
	s_options_voicevolume_slider.minvalue = 0.0f;
	s_options_voicevolume_slider.maxvalue = S_MAX_VOICE_VOLUME;

	s_options_oggvolume_slider.generic.type = MTYPE_SLIDER;
	s_options_oggvolume_slider.generic.x = 0;
	s_options_oggvolume_slider.generic.y = (y += 10);
	s_options_oggvolume_slider.generic.name = Menu_IsCompact() ? "Music volume" : "OGG volume";
	s_options_oggvolume_slider.cvar = "ogg_volume";
	s_options_oggvolume_slider.minvalue = 0.0f;
	s_options_oggvolume_slider.maxvalue = 1.0f;

	s_options_oggenable_box.generic.type = MTYPE_SPINCONTROL;
	s_options_oggenable_box.generic.x = 0;
	s_options_oggenable_box.generic.y = (y += 10);
	s_options_oggenable_box.generic.name = Menu_IsCompact() ? "Music playback" : "OGG music";
	s_options_oggenable_box.generic.callback = EnableOGGMusic;
	s_options_oggenable_box.itemnames = able_items;

	s_options_oggshuffle_box.generic.type = MTYPE_SPINCONTROL;
	s_options_oggshuffle_box.generic.x = 0;
	s_options_oggshuffle_box.generic.y = (y += 10);
	s_options_oggshuffle_box.generic.name = Menu_IsCompact() ? "Shuffle music" : "OGG shuffle";
	s_options_oggshuffle_box.generic.callback = OGGShuffleFunc;
	s_options_oggshuffle_box.itemnames = ogg_shuffle_items;

	s_options_quality_list.generic.type = MTYPE_SPINCONTROL;
	s_options_quality_list.generic.x = 0;
	s_options_quality_list.generic.y = (y += 10);
	s_options_quality_list.generic.name = "sound backend";
	s_options_quality_list.generic.callback = UpdateSoundBackendFunc;
	s_options_quality_list.itemnames = sound_items;

	s_options_sensitivity_slider.generic.type = MTYPE_SLIDER;
	s_options_sensitivity_slider.generic.x = 0;
	s_options_sensitivity_slider.generic.y = (y += 20);
	s_options_sensitivity_slider.generic.name = "mouse speed";
	s_options_sensitivity_slider.cvar = "sensitivity";
	s_options_sensitivity_slider.minvalue = 0;
	s_options_sensitivity_slider.maxvalue = 11;
	s_options_sensitivity_slider.slidestep = 0.5f;

	/* 1 = the same mouse movement covers the same distance on screen as
	 * without zoom; see PP_ZoomLookScale. */
	s_options_zoom_sensitivity_slider.generic.type = MTYPE_SLIDER;
	s_options_zoom_sensitivity_slider.generic.x = 0;
	s_options_zoom_sensitivity_slider.generic.y = (y += 10);
	s_options_zoom_sensitivity_slider.generic.name = "sights speed";
	s_options_zoom_sensitivity_slider.cvar = "cl_zoom_sensitivity";
	s_options_zoom_sensitivity_slider.minvalue = 0.1f;
	s_options_zoom_sensitivity_slider.maxvalue = 2;
	s_options_zoom_sensitivity_slider.slidestep = 0.1f;

	s_options_scope_sensitivity_slider.generic.type = MTYPE_SLIDER;
	s_options_scope_sensitivity_slider.generic.x = 0;
	s_options_scope_sensitivity_slider.generic.y = (y += 10);
#ifdef PP_VR
	s_options_scope_sensitivity_slider.generic.name = viddef.width / scale < 384 ?
		"VR scope smoothing" : "VR scope stabilization";
	s_options_scope_sensitivity_slider.generic.statusbar = "Smooth Touch aim at zoom (0 = off)";
	s_options_scope_sensitivity_slider.cvar = "vr_scope_stabilization";
	s_options_scope_sensitivity_slider.minvalue = 0;
	s_options_scope_sensitivity_slider.maxvalue = 100;
	s_options_scope_sensitivity_slider.slidestep = 5;
	s_options_scope_sensitivity_slider.printformat = "%.0f%%";
#else
	s_options_scope_sensitivity_slider.generic.name = "scope speed";
	s_options_scope_sensitivity_slider.cvar = "cl_scope_sensitivity";
	s_options_scope_sensitivity_slider.minvalue = 0.1f;
	s_options_scope_sensitivity_slider.maxvalue = 2;
	s_options_scope_sensitivity_slider.slidestep = 0.1f;
#endif

	s_options_aimmode_box.generic.type = MTYPE_SPINCONTROL;
	s_options_aimmode_box.generic.x = 0;
	s_options_aimmode_box.generic.y = (y += 10);
	s_options_aimmode_box.generic.name = "aim mode";
	s_options_aimmode_box.generic.callback = AimModeFunc;
	s_options_aimmode_box.itemnames = aimmode_names;

	s_options_scopezoom_box.generic.type = MTYPE_SPINCONTROL;
	s_options_scopezoom_box.generic.x = 0;
	s_options_scopezoom_box.generic.y = (y += 10);
	s_options_scopezoom_box.generic.name = "sniper zoom";
	s_options_scopezoom_box.generic.callback = ScopeZoomFunc;
	s_options_scopezoom_box.itemnames = scopezoom_names;

	s_options_alwaysrun_box.generic.type = MTYPE_SPINCONTROL;
	s_options_alwaysrun_box.generic.x = 0;
	s_options_alwaysrun_box.generic.y = (y += 10);
	s_options_alwaysrun_box.generic.name = "always run";
	s_options_alwaysrun_box.generic.callback = AlwaysRunFunc;
	s_options_alwaysrun_box.itemnames = yesno_names;

	s_options_invertmouse_box.generic.type = MTYPE_SPINCONTROL;
	s_options_invertmouse_box.generic.x = 0;
	s_options_invertmouse_box.generic.y = (y += 10);
	s_options_invertmouse_box.generic.name = "invert mouse";
	s_options_invertmouse_box.generic.callback = InvertMouseFunc;
	s_options_invertmouse_box.itemnames = yesno_names;

	s_options_lookstrafe_box.generic.type = MTYPE_SPINCONTROL;
	s_options_lookstrafe_box.generic.x = 0;
	s_options_lookstrafe_box.generic.y = (y += 10);
	s_options_lookstrafe_box.generic.name = "lookstrafe";
	s_options_lookstrafe_box.generic.callback = LookstrafeFunc;
	s_options_lookstrafe_box.itemnames = yesno_names;

	s_options_freelook_box.generic.type = MTYPE_SPINCONTROL;
	s_options_freelook_box.generic.x = 0;
	s_options_freelook_box.generic.y = (y += 10);
	s_options_freelook_box.generic.name = "free look";
	s_options_freelook_box.generic.callback = FreeLookFunc;
	s_options_freelook_box.itemnames = yesno_names;

	s_options_crosshair_box.generic.type = MTYPE_SPINCONTROL;
	s_options_crosshair_box.generic.x = 0;
	s_options_crosshair_box.generic.y = (y += 10);
	s_options_crosshair_box.generic.name = "crosshair";
	s_options_crosshair_box.generic.callback = CrosshairFunc;
	s_options_crosshair_box.itemnames = crosshair_names;

	s_options_pauseonfocus_box.generic.type = MTYPE_SPINCONTROL;
	s_options_pauseonfocus_box.generic.x = 0;
	s_options_pauseonfocus_box.generic.y = (y += 10);
#ifdef PP_VR
	s_options_pauseonfocus_box.generic.name = "pause on headset sleep";
#else
	s_options_pauseonfocus_box.generic.name = "pause on minimized";
#endif
	s_options_pauseonfocus_box.generic.callback = PauseFocusFunc;
	s_options_pauseonfocus_box.itemnames = pause_names;

	y += 10;
	if (show_gamepad)
	{
		s_options_customize_joy_action.generic.type = MTYPE_ACTION;
		s_options_customize_joy_action.generic.x = 0;
		s_options_customize_joy_action.generic.y = (y += 10);
		s_options_customize_joy_action.generic.name = "customize gamepad";
		s_options_customize_joy_action.generic.callback = CustomizeJoyFunc;
	}

	s_options_hudgameplay_action.generic.type = MTYPE_ACTION;
	s_options_hudgameplay_action.generic.x = 0;
	s_options_hudgameplay_action.generic.y = (y += 10);
	s_options_hudgameplay_action.generic.name = "HUD & gameplay";
	s_options_hudgameplay_action.generic.callback = HudGameplayFunc;

	s_options_customize_options_action.generic.type = MTYPE_ACTION;
	s_options_customize_options_action.generic.x = 0;
	s_options_customize_options_action.generic.y = (y += 10);
	s_options_customize_options_action.generic.name = "customize controls";
	s_options_customize_options_action.generic.callback = CustomizeControlsFunc;

	s_options_defaults_action.generic.type = MTYPE_ACTION;
	s_options_defaults_action.generic.x = 0;
	s_options_defaults_action.generic.y = (y += 10);
	s_options_defaults_action.generic.name = "reset defaults";
	s_options_defaults_action.generic.callback = ControlsResetDefaultsFunc;

	s_options_console_action.generic.type = MTYPE_ACTION;
	s_options_console_action.generic.x = 0;
	s_options_console_action.generic.y = (y += 10);
	s_options_console_action.generic.name = "go to console";
	s_options_console_action.generic.callback = ConsoleFunc;

	ControlsSetMenuItemValues();

	Menu_AddItem(&s_options_menu, (void *)&s_options_sfxvolume_slider);
	Menu_AddItem(&s_options_menu, (void *)&s_options_voicevolume_slider);
	Menu_AddItem(&s_options_menu, (void *)&s_options_oggvolume_slider);
	Menu_AddItem(&s_options_menu, (void *)&s_options_oggenable_box);
	Menu_AddItem(&s_options_menu, (void *)&s_options_oggshuffle_box);
	Menu_AddItem(&s_options_menu, (void *)&s_options_quality_list);
	Menu_AddItem(&s_options_menu, (void *)&s_options_sensitivity_slider);
	Menu_AddItem(&s_options_menu, (void *)&s_options_zoom_sensitivity_slider);
	Menu_AddItem(&s_options_menu, (void *)&s_options_scope_sensitivity_slider);
#ifndef PP_VR
	Menu_AddItem(&s_options_menu, (void *)&s_options_aimmode_box);
#endif
	Menu_AddItem(&s_options_menu, (void *)&s_options_scopezoom_box);
	Menu_AddItem(&s_options_menu, (void *)&s_options_alwaysrun_box);
	Menu_AddItem(&s_options_menu, (void *)&s_options_invertmouse_box);
	Menu_AddItem(&s_options_menu, (void *)&s_options_lookstrafe_box);
	Menu_AddItem(&s_options_menu, (void *)&s_options_freelook_box);
	Menu_AddItem(&s_options_menu, (void *)&s_options_crosshair_box);
	Menu_AddItem(&s_options_menu, (void*)&s_options_pauseonfocus_box);

	if (show_gamepad)
	{
		Menu_AddItem(&s_options_menu, (void *)&s_options_customize_joy_action);
	}
	Menu_AddItem(&s_options_menu, (void *)&s_options_hudgameplay_action);
	Menu_AddItem(&s_options_menu, (void *)&s_options_customize_options_action);
	Menu_AddItem(&s_options_menu, (void *)&s_options_defaults_action);
	Menu_AddItem(&s_options_menu, (void *)&s_options_console_action);

#ifdef PP_VR
	/* Leave room for the status bar even at the largest HUD text size. */
	s_options_vr_tight = s_options_menu.y + y + 18 > viddef.height / scale;
	if (s_options_vr_tight)
	{
		for (int i = 0; i < s_options_menu.nitems; i++)
		{
			menucommon_s *item = s_options_menu.items[i];
			item->y = i * 9;
		}
		Menu_Center(&s_options_menu);
	}
#endif
}

static void
Options_MenuDraw(void)
{
#ifdef PP_VR
	if (!s_options_vr_tight)
#endif
	{
		M_Banner("m_banner_options");
	}
	Menu_AdjustCursor(&s_options_menu, 1);
	s_options_menu.title = "OPTIONS";
	Menu_Draw(&s_options_menu);
	M_Popup();
}

static const char *
Options_MenuKey(int key)
{
	if (m_popup_string)
	{
		m_popup_string = NULL;
		return NULL;
	}
	return Default_MenuKey(&s_options_menu, key);
}

static void
M_Menu_Options_f(void)
{
	Options_MenuInit();
	s_options_menu.draw = Options_MenuDraw;
	s_options_menu.key  = Options_MenuKey;

	M_PushMenu(&s_options_menu);
}

/*
 * END GAME MENU
 */

menuframework_s s_credits;

#define CREDITS_SIZE 256
static int credits_start_time;
static const char **credits;
static char *creditsIndex[CREDITS_SIZE];
static const char *platooncredits[] = {
	"+Plastic Platoon",
	"by Austin Morgan",
	"",
	"Thanks for playing",
	"the demo!",
	"",
	"Built on Yamagi Quake II.",
	NULL
};
static const char *idcredits[] = {
	"+QUAKE II BY ID SOFTWARE",
	"",
	"+PROGRAMMING",
	"John Carmack",
	"John Cash",
	"Brian Hook",
	"",
	"+ART",
	"Adrian Carmack",
	"Kevin Cloud",
	"Paul Steed",
	"",
	"+LEVEL DESIGN",
	"Tim Willits",
	"American McGee",
	"Christian Antkow",
	"Jennell Jaquays",
	"Brandon James",
	"",
	"+BIZ",
	"Todd Hollenshead",
	"Barrett (Bear) Alexander",
	"Donna Jackson",
	"",
	"",
	"+SPECIAL THANKS",
	"Ben Donges for beta testing",
	"",
	"",
	"",
	"",
	"",
	"",
	"+ADDITIONAL SUPPORT",
	"",
	"+LINUX PORT AND CTF",
	"Zoid Kirsch",
	"",
	"+CINEMATIC SEQUENCES",
	"Ending Cinematic by Blur Studio - ",
	"Venice, CA",
	"",
	"Environment models for Introduction",
	"Cinematic by Karl Dolgener",
	"",
	"Assistance with environment design",
	"by Cliff Iwai",
	"",
	"+SOUND EFFECTS AND MUSIC",
	"Sound Design by Soundelux Media Labs.",
	"Music Composed and Produced by",
	"Soundelux Media Labs.  Special thanks",
	"to Bill Brown, Tom Ozanich, Brian",
	"Celano, Jeff Eisner, and The Soundelux",
	"Players.",
	"",
	"\"Level Music\" by Sonic Mayhem",
	"www.sonicmayhem.com",
	"",
	"\"Quake II Theme Song\"",
	"(C) 1997 Rob Zombie. All Rights",
	"Reserved.",
	"",
	"Track 10 (\"Climb\") by Jer Sypult",
	"",
	"Voice of computers by",
	"Carly Staehlin-Taylor",
	"",
	"+THANKS TO ACTIVISION",
	"+IN PARTICULAR:",
	"",
	"John Tam",
	"Steve Rosenthal",
	"Marty Stratton",
	"Henk Hartong",
	"",
	"+PATCHES AUTHORS",
	"eliasm",
	"",
	"+YAMAGI QUAKE II BY",
	"Yamagi Burmeister",
	"Daniel Gibson",
	"Sander van Dijk",
	"Denis Pauk",
	"Bjorn Alfredsson",
	"Jaime Moreira",
	"",
	"Quake II(tm) (C)1997 Id Software, Inc.",
	"All Rights Reserved.  Distributed by",
	"Activision, Inc. under license.",
	"Quake II(tm), the Id Software name,",
	"the \"Q II\"(tm) logo and id(tm)",
	"logo are trademarks of Id Software,",
	"Inc. Activision(R) is a registered",
	"trademark of Activision, Inc. All",
	"other trademarks and trade names are",
	"properties of their respective owners.",
	0
};

static const char *xatcredits[] =
{
	"+QUAKE II MISSION PACK: THE RECKONING",
	"+BY",
	"+XATRIX ENTERTAINMENT, INC.",
	"",
	"+DESIGN AND DIRECTION",
	"Drew Markham",
	"",
	"+PRODUCED BY",
	"Greg Goodrich",
	"",
	"+PROGRAMMING",
	"Rafael Paiz",
	"",
	"+LEVEL DESIGN / ADDITIONAL GAME DESIGN",
	"Alex Mayberry",
	"",
	"+LEVEL DESIGN",
	"Mal Blackwell",
	"Dan Koppel",
	"",
	"+ART DIRECTION",
	"Michael \"Maxx\" Kaufman",
	"",
	"+COMPUTER GRAPHICS SUPERVISOR AND",
	"+CHARACTER ANIMATION DIRECTION",
	"Barry Dempsey",
	"",
	"+SENIOR ANIMATOR AND MODELER",
	"Jason Hoover",
	"",
	"+CHARACTER ANIMATION AND",
	"+MOTION CAPTURE SPECIALIST",
	"Amit Doron",
	"",
	"+ART",
	"Claire Praderie-Markham",
	"Viktor Antonov",
	"Corky Lehmkuhl",
	"",
	"+INTRODUCTION ANIMATION",
	"Dominique Drozdz",
	"",
	"+ADDITIONAL LEVEL DESIGN",
	"Aaron Barber",
	"Rhett Baldwin",
	"",
	"+3D CHARACTER ANIMATION TOOLS",
	"Gerry Tyra, SA Technology",
	"",
	"+ADDITIONAL EDITOR TOOL PROGRAMMING",
	"Robert Duffy",
	"",
	"+ADDITIONAL PROGRAMMING",
	"Ryan Feltrin",
	"",
	"+PRODUCTION COORDINATOR",
	"Victoria Sylvester",
	"",
	"+SOUND DESIGN",
	"Gary Bradfield",
	"",
	"+MUSIC BY",
	"Sonic Mayhem",
	"",
	"",
	"",
	"+SPECIAL THANKS",
	"+TO",
	"+OUR FRIENDS AT ID SOFTWARE",
	"",
	"John Carmack",
	"John Cash",
	"Brian Hook",
	"Adrian Carmack",
	"Kevin Cloud",
	"Paul Steed",
	"Tim Willits",
	"Christian Antkow",
	"Jennell Jaquays",
	"Brandon James",
	"Todd Hollenshead",
	"Barrett (Bear) Alexander",
	"Zoid Kirsch",
	"Donna Jackson",
	"",
	"",
	"",
	"+THANKS TO ACTIVISION",
	"+IN PARTICULAR:",
	"",
	"Marty Stratton",
	"Henk \"The Original Ripper\" Hartong",
	"Kevin Kraff",
	"Jamey Gottlieb",
	"Chris Hepburn",
	"",
	"+AND THE GAME TESTERS",
	"",
	"Tim Vanlaw",
	"Doug Jacobs",
	"Steven Rosenthal",
	"David Baker",
	"Chris Campbell",
	"Aaron Casillas",
	"Steve Elwell",
	"Derek Johnstone",
	"Igor Krinitskiy",
	"Samantha Lee",
	"Michael Spann",
	"Chris Toft",
	"Juan Valdes",
	"",
	"+THANKS TO INTERGRAPH COMPUTER SYSTEMS",
	"+IN PARTICULAR:",
	"",
	"Michael T. Nicolaou",
	"",
	"",
	"Quake II Mission Pack: The Reckoning",
	"(tm) (C)1998 Id Software, Inc. All",
	"Rights Reserved. Developed by Xatrix",
	"Entertainment, Inc. for Id Software,",
	"Inc. Distributed by Activision Inc.",
	"under license. Quake(R) is a",
	"registered trademark of Id Software,",
	"Inc. Quake II Mission Pack: The",
	"Reckoning(tm), Quake II(tm), the Id",
	"Software name, the \"Q II\"(tm) logo",
	"and id(tm) logo are trademarks of Id",
	"Software, Inc. Activision(R) is a",
	"registered trademark of Activision,",
	"Inc. Xatrix(R) is a registered",
	"trademark of Xatrix Entertainment,",
	"Inc. All other trademarks and trade",
	"names are properties of their",
	"respective owners.",
	0
};

static const char *roguecredits[] =
{
	"+QUAKE II MISSION PACK 2: GROUND ZERO",
	"+BY",
	"+ROGUE ENTERTAINMENT, INC.",
	"",
	"+PRODUCED BY",
	"Jim Molinets",
	"",
	"+PROGRAMMING",
	"Peter Mack",
	"Patrick Magruder",
	"",
	"+LEVEL DESIGN",
	"Jim Molinets",
	"Cameron Lamprecht",
	"Berenger Fish",
	"Robert Selitto",
	"Steve Tietze",
	"Steve Thoms",
	"",
	"+ART DIRECTION",
	"Rich Fleider",
	"",
	"+ART",
	"Rich Fleider",
	"Steve Maines",
	"Won Choi",
	"",
	"+ANIMATION SEQUENCES",
	"Creat Studios",
	"Steve Maines",
	"",
	"+ADDITIONAL LEVEL DESIGN",
	"Rich Fleider",
	"Steve Maines",
	"Peter Mack",
	"",
	"+SOUND",
	"James Grunke",
	"",
	"+GROUND ZERO THEME",
	"+AND",
	"+MUSIC BY",
	"Sonic Mayhem",
	"",
	"+VWEP MODELS",
	"Brent \"Hentai\" Dill",
	"",
	"",
	"",
	"+SPECIAL THANKS",
	"+TO",
	"+OUR FRIENDS AT ID SOFTWARE",
	"",
	"John Carmack",
	"John Cash",
	"Brian Hook",
	"Adrian Carmack",
	"Kevin Cloud",
	"Paul Steed",
	"Tim Willits",
	"Christian Antkow",
	"Jennell Jaquays",
	"Brandon James",
	"Todd Hollenshead",
	"Barrett (Bear) Alexander",
	"Katherine Anna Kang",
	"Donna Jackson",
	"Zoid Kirsch",
	"",
	"",
	"",
	"+THANKS TO ACTIVISION",
	"+IN PARTICULAR:",
	"",
	"Marty Stratton",
	"Henk Hartong",
	"Mitch Lasky",
	"Steve Rosenthal",
	"Steve Elwell",
	"",
	"+AND THE GAME TESTERS",
	"",
	"The Ranger Clan",
	"Zoid Kirsch",
	"Nihilistic Software",
	"Robert Duffy",
	"",
	"And Countless Others",
	"",
	"",
	"",
	"Quake II Mission Pack 2: Ground Zero",
	"(tm) (C)1998 Id Software, Inc. All",
	"Rights Reserved. Developed by Rogue",
	"Entertainment, Inc. for Id Software,",
	"Inc. Distributed by Activision Inc.",
	"under license. Quake(R) is a",
	"registered trademark of Id Software,",
	"Inc. Quake II Mission Pack 2: Ground",
	"Zero(tm), Quake II(tm), the Id",
	"Software name, the \"Q II\"(tm) logo",
	"and id(tm) logo are trademarks of Id",
	"Software, Inc. Activision(R) is a",
	"registered trademark of Activision,",
	"Inc. Rogue(R) is a registered",
	"trademark of Rogue Entertainment,",
	"Inc. All other trademarks and trade",
	"names are properties of their",
	"respective owners.",
	0
};

static void
M_Credits_Draw(void)
{
	int i, y;
	float scale = SCR_GetMenuScale();

	if (Menu_IsCompact())
	{
		int columns = (viddef.width - 24) / 8;
		y = viddef.height - 28 - (cls.realtime - credits_start_time) / 60;
		Menu_DrawCompactFrame("ROLL OF HONOR", "Plastic Platoon credits");
		for (i = 0; credits[i]; i++)
		{
			char wrapped[8][80];
			int line, count;
			qboolean accent = credits[i][0] == '+';
			const char *text = credits[i] + (accent ? 1 : 0);

			count = *text ? M_CompactWrapLines(text, wrapped, columns, 8) : 1;
			for (line = 0; line < count; line++, y += 16)
			{
				if (*text && y >= 44 && y + 8 < viddef.height - 30)
				{
					int x = (viddef.width - (int)strlen(wrapped[line]) * 8) / 2;
					Menu_DrawCompactText(x, y, wrapped[line], columns, accent);
				}
			}
		}
		if (y < 44) credits_start_time = cls.realtime;
		Menu_DrawCompactFooter("B: Back");
		return;
	}

	/* draw the credits */
	for (
		i = 0,
		y = (int)(viddef.height / scale - ((cls.realtime - credits_start_time) / 40.0F));
		credits[i] && y < viddef.height / scale;
		y += 10, i++
		)
	{
		int j, stringoffset = 0;
		int bold = false;

		if (y <= -8)
		{
			continue;
		}

		if (credits[i][0] == '+')
		{
			bold = true;
			stringoffset = 1;
		}
		else
		{
			bold = false;
			stringoffset = 0;
		}

		for (j = 0; credits[i][j + stringoffset]; j++)
		{
			int x;

			x = (viddef.width / scale- (int)strlen(credits[i]) * 8 - stringoffset *
				 8) / 2 + (j + stringoffset) * 8;

			if (bold)
			{
				Draw_CharScaled(x * scale, y * scale, credits[i][j + stringoffset] + 128, scale);
			}

			else
			{
				Draw_CharScaled(x * scale, y * scale, credits[i][j + stringoffset], scale);
			}
		}
	}

	if (y < 0)
	{
		credits_start_time = cls.realtime;
	}
}

static const char *
M_Credits_Key(int key)
{
	key = Key_GetMenuKey(key);
	if (key == K_ESCAPE)
	{
		M_PopMenu();
	}

	return menu_out_sound;
}

static void
M_Menu_Credits_f(void)
{
	int count;
	char *raw;

	s_credits.draw = M_Credits_Draw;
	s_credits.key = M_Credits_Key;
	M_PushMenu(&s_credits);
	if (m_active.draw != M_Credits_Draw)
	{
		return;
	}

	if (M_IsGame(BASEDIRNAME))
	{
		credits = platooncredits;
	}
	else if ((count = FS_LoadFile("credits", (void **)&raw)) > 0)
	{
		/* FS_LoadFile returns exactly count bytes, even without a final newline. */
		creditsBuffer = malloc((size_t)count + 1);
		YQ2_COM_CHECK_OOM(creditsBuffer, "malloc()", (size_t)count + 1)
		memcpy(creditsBuffer, raw, count);
		FS_FreeFile(raw);
		creditsBuffer[count] = 0;

		char *p = creditsBuffer;
		int n = 0;
		while (*p && n < CREDITS_SIZE - 1)
		{
			creditsIndex[n++] = p;
			p += strcspn(p, "\r\n");
			if (*p == '\r')
				*p++ = 0;
			if (*p == '\n')
				*p++ = 0;
		}
		creditsIndex[n] = NULL;
		credits = (const char **)creditsIndex;
	}
	else
	{
		if (M_IsGame("xatrix")) /* Xatrix - The Reckoning */
		{
			credits = xatcredits;
		}

		else if (M_IsGame("rogue")) /* Rogue - Ground Zero */
		{
			credits = roguecredits;
		}

		else
		{
			credits = idcredits;
		}
	}

	credits_start_time = cls.realtime;
}

/*
 * MODS MENU
 */

static menuframework_s s_mods_menu;
static menulist_s s_mods_list;
static menuaction_s s_mods_apply_action;
static char mods_statusbar[64];

static char **modnames, **displaynames;
static int nummods;

void
Mods_NamesFinish(void)
{
	if (modnames)
	{
		int i;

		for (i = 0; i < nummods; i ++)
		{
			free(modnames[i]);
		}

		free(displaynames);
		displaynames = NULL;
		s_mods_list.itemnames = NULL;
		free(modnames);
		modnames = NULL;
	}
}

static void
Mods_NamesInit(void)
{
	/* initialize list of mods once, reuse it afterwards */
	if (modnames == NULL)
	{
		modnames = FS_ListMods(&nummods);
	}
}

static void
ModsListFunc(void *unused)
{
	if (strcmp(BASEDIRNAME, modnames[s_mods_list.curvalue]) == 0)
	{
		strcpy(mods_statusbar, "Quake II");
	}
	else if (strcmp("ctf", modnames[s_mods_list.curvalue]) == 0)
	{
		strcpy(mods_statusbar, "Quake II Capture The Flag");
	}
	else if (strcmp("rogue", modnames[s_mods_list.curvalue]) == 0)
	{
		strcpy(mods_statusbar, "Quake II Mission Pack: Ground Zero");
	}
	else if (strcmp("xatrix", modnames[s_mods_list.curvalue]) == 0)
	{
		strcpy(mods_statusbar, "Quake II Mission Pack: The Reckoning");
	}
	else
	{
		strcpy(mods_statusbar, "\0");
	}
}

static void
ModsApplyActionFunc(void *unused)
{
	if (!M_IsGame(modnames[s_mods_list.curvalue]))
	{
		if(Com_ServerState())
		{
			// equivalent to "killserver" cmd, but avoids cvar latching below
			SV_Shutdown("Server is changing games.\n", false);
			NET_Config(false);
		}

		// called via command buffer so that any running server has time to shutdown
		Cbuf_AddText(va("game %s\n", modnames[s_mods_list.curvalue]));

		// start the demo cycle in the new game directory
		menu_startdemoloop = true;

		M_ForceMenuOff();
	}
}

static void
Mods_MenuInit(void)
{
	int currentmod, x = 0, y = 0;

	Mods_NamesInit();

	/* The labels have the same lifetime as the cached mod list. */
	if (!displaynames)
	{
		size_t pointers = sizeof(*displaynames) * (nummods + 1);
		size_t size = pointers + 18 * nummods;
		displaynames = malloc(size);
		YQ2_COM_CHECK_OOM(displaynames, "malloc()", size)
		for (int i = 0; i < nummods; ++i)
		{
			displaynames[i] = (char *)displaynames + pointers + 18 * i;
			Com_sprintf(displaynames[i], 18, strlen(modnames[i]) > 15 ? "[%.12s...]" : "[%-15s]", modnames[i]);
		}
		displaynames[nummods] = NULL;
	}

	/* pre-select the current mod for display in the list */
	for (currentmod = 0; currentmod < nummods; currentmod++)
	{
		if (M_IsGame(modnames[currentmod]))
		{
			break;
		}
	}

	s_mods_menu.x = viddef.width * 0.50;
	s_mods_menu.nitems = 0;

	s_mods_list.generic.type = MTYPE_SPINCONTROL;
	s_mods_list.generic.name = "mod";
	s_mods_list.generic.x = x;
	s_mods_list.generic.y = y;
	s_mods_list.generic.callback = ModsListFunc;
	s_mods_list.itemnames = (const char **)displaynames;
	s_mods_list.curvalue = currentmod < nummods ? currentmod : 0;

	y += 20;

	s_mods_apply_action.generic.type = MTYPE_ACTION;
	s_mods_apply_action.generic.name = "apply";
	s_mods_apply_action.generic.x = x;
	s_mods_apply_action.generic.y = y;
	s_mods_apply_action.generic.callback = ModsApplyActionFunc;

	Menu_AddItem(&s_mods_menu, (void *)&s_mods_list);
	Menu_AddItem(&s_mods_menu, (void *)&s_mods_apply_action);

	Menu_Center(&s_mods_menu);

	/* set the original mods statusbar */
	ModsListFunc(0);
	Menu_SetStatusBar(&s_mods_menu, mods_statusbar);
}

static void
Mods_MenuDraw(void)
{
	Menu_AdjustCursor(&s_mods_menu, 1);
	s_mods_menu.title = "GAME PACKS";
	Menu_Draw(&s_mods_menu);
	M_Popup();
}

static const char *
Mods_MenuKey(int key)
{
	return Default_MenuKey(&s_mods_menu, key);
}

static void
M_Menu_Mods_f(void)
{
	Mods_MenuInit();
	s_mods_menu.draw = Mods_MenuDraw;
	s_mods_menu.key  = Mods_MenuKey;

	M_PushMenu(&s_mods_menu);
}

/*
 * GAME MENU
 */


static menuframework_s s_game_menu;
static menuaction_s s_continue_game_action;
static menulist_s s_new_game_box; /* with its difficulty */
static menuaction_s s_load_game_action;
static menuaction_s s_save_game_action;
static menuaction_s s_credits_action;
static menuaction_s s_mods_action;
static char campaign_slot[MAX_QPATH], campaign_title[32];

static const char *M_CompactSaveTitle(const char *comment);

static void
StartGame(void)
{
	if (cls.state != ca_disconnected && cls.state != ca_uninitialized)
	{
		CL_Disconnect();
	}

	/* disable updates and start the cinematic going */
	cl.servercount = -1;
	M_ForceMenuOff();
	Cvar_SetValue("deathmatch", 0);
	Cvar_SetValue("coop", 0);

	Cbuf_AddText("loading ; killserver ; wait ; newgame\n");
	game_starting = cls.realtime;
	cls.key_dest = key_game;
}

/* Looks for the mission someone stopped in. False if there is none. */
static qboolean
Campaign_FindSave(void)
{
	char comment[32];

	campaign_slot[0] = campaign_title[0] = '\0';
	if (!SV_NewestSoloSave(campaign_slot, sizeof(campaign_slot), comment, sizeof(comment)))
	{
		return false;
	}
	Q_strlcpy(campaign_title, M_CompactSaveTitle(comment), sizeof(campaign_title));
	for (char *c = campaign_title; *c; ++c)
	{
		*c = toupper((unsigned char)*c); /* like the rest of the page */
	}
	return true;
}

static const char *
Campaign_SaveTitle(void)
{
	return campaign_title[0] ? campaign_title : "WHERE YOU STOPPED";
}

static void
Campaign_Continue(void *unused)
{
	if (SS_IsSessionActive())
	{
		SplitScreenMenuBlockedMessage("Exit the current split-screen match first.");
		return;
	}
	Cbuf_AddText(va("load %s\n", campaign_slot));
	M_ForceMenuOff();
}

static void
LoadGameFunc(void *unused)
{
	M_Menu_LoadGame_f();
}

static void
SaveGameFunc(void *unused)
{
	M_Menu_SaveGame_f();
}

static void
CreditsFunc(void *unused)
{
	M_Menu_Credits_f();
}

static void
ModsFunc(void *unused)
{
	M_Menu_Mods_f();
}

static void
Game_AddRow(menucommon_s *item, int type, const char *name, void (*callback)(void *))
{
	*item = (menucommon_s){
		.type = type, .name = name, .callback = callback, .y = s_game_menu.nitems * 18,
		.flags = type == MTYPE_ACTION ? QMF_LEFT_JUSTIFY : 0,
	};
	Menu_AddItem(&s_game_menu, item);
}

static void
Game_MenuInit(void)
{
	static const char *difficulties[] = {"Easy", "Medium", "Hard", "Hard+", NULL};

	Mods_NamesInit();
	s_game_menu.x = (int)(viddef.width * 0.50f);
	s_game_menu.nitems = 0;
	s_game_menu.cursor = 0;

	/* Someone who plays right now sees where they are. */
	if (cls.state == ca_disconnected && Campaign_FindSave())
	{
		Game_AddRow(&s_continue_game_action.generic, MTYPE_ACTION, "Continue", Campaign_Continue);
		s_continue_game_action.generic.statusbar = campaign_title;
	}
	Game_AddRow(&s_new_game_box.generic, MTYPE_SPINCONTROL, "New game", NULL);
	s_new_game_box.generic.statusbar = "LEFT/RIGHT: DIFFICULTY";
	s_new_game_box.itemnames = difficulties;
	s_new_game_box.curvalue = Q_clamp((int)Cvar_Get("skill", "1", CVAR_LATCH)->value, 0, 3);
	Game_AddRow(&s_load_game_action.generic, MTYPE_ACTION, "Load a save", LoadGameFunc);
	if (cls.state == ca_active)
	{
		Game_AddRow(&s_save_game_action.generic, MTYPE_ACTION, "Save this game", SaveGameFunc);
	}
	Game_AddRow(&s_credits_action.generic, MTYPE_ACTION, "Credits", CreditsFunc);
	if (nummods > 1)
	{
		Game_AddRow(&s_mods_action.generic, MTYPE_ACTION, "Mods", ModsFunc);
	}
	Menu_Center(&s_game_menu);
}

static void
Game_RowWords(const void *item, const char **title, const char **what, char *value, size_t size)
{
	value[0] = 0;
	if (item == &s_continue_game_action)
	{
		*title = "CONTINUE";
		*what = Campaign_SaveTitle();
	}
	else if (item == &s_new_game_box)
	{
		/* The first mission saves by itself, over the last one. */
		*title = "NEW GAME";
		*what = s_game_menu.items[0] == &s_continue_game_action ? "STARTS OVER AND REPLACES THE AUTOSAVE" :
			"FROM THE ARMY BASE, MISSION BY MISSION";
		Com_sprintf(value, size, "< %s >", s_new_game_box.itemnames[s_new_game_box.curvalue]);
	}
	else if (item == &s_load_game_action)
	{
		*title = "LOAD A SAVE";
		*what = "QUICKSAVE, AUTOSAVE AND YOUR OWN";
	}
	else if (item == &s_save_game_action)
	{
		*title = "SAVE THIS GAME";
		*what = "TO COME BACK TO THIS MOMENT";
	}
	else if (item == &s_credits_action)
	{
		*title = "CREDITS";
		*what = "WHO MADE THIS GAME";
	}
	else
	{
		*title = "MODS";
		*what = "OTHER GAMES ON THIS COMPUTER";
	}
}

static void
Game_MenuDraw(void)
{
	Menu_AdjustCursor(&s_game_menu, 1);
	s_game_menu.title = "CAMPAIGN";
	if (Menu_IsCompact())
	{
		Menu_Draw(&s_game_menu);
		return;
	}
	Page_DrawMenu(&s_game_menu, Game_RowWords);
}

static const char *
Game_MenuKey(int key)
{
	/* Left and right only choose. A callback would start the game on those too. */
	if (Key_GetMenuKey(key) == K_ENTER && Menu_ItemAtCursor(&s_game_menu) == &s_new_game_box)
	{
		Cvar_ForceSet("skill", va("%d", s_new_game_box.curvalue));
		StartGame();
		return menu_move_sound;
	}
	return Default_MenuKey(&s_game_menu, key);
}

static void
M_Menu_Game_f(void)
{
	Game_MenuInit();
	s_game_menu.draw = Game_MenuDraw;
	s_game_menu.key  = Game_MenuKey;

	M_PushMenu(&s_game_menu);
}


/*
 * LOADGAME MENU
 */

#define MAX_SAVESLOTS 14
#define MAX_SAVEPAGES 4

// The magic comment string length of 32 is the same as
// the comment string length set in SV_WriteServerFile()!

static char m_quicksavestring[32];
static qboolean m_quicksavevalid;

static char m_savestrings[MAX_SAVESLOTS][32];
static char m_compact_quicksavestring[64];
static char m_compact_savestrings[MAX_SAVESLOTS][64];
static qboolean m_savevalid[MAX_SAVESLOTS];

static int m_loadsave_page;
static qboolean m_savemenu_coop;
static char m_loadsave_statusbar[32];

static menuframework_s s_loadgame_menu;
static menuaction_s s_loadgame_actions[MAX_SAVESLOTS + 1]; // One for quick

static menuframework_s s_savegame_menu;
static menuaction_s s_savegame_actions[MAX_SAVESLOTS + 1]; // One for quick

/* DELETE SAVEGAME */

static qboolean menukeyitem_delete = false;

static const char *
M_SaveSlotName(int slot)
{
	if (slot < 0)
	{
		return m_savemenu_coop ? "coopquick" : "quick";
	}
	if (slot == 0 && m_savemenu_coop)
	{
		return "coopauto";
	}
	return va("%s%d", m_savemenu_coop ? "coopsave" : "save", slot);
}

static void
PromptDeleteSaveFunc(menuframework_s *m)
{
	const menucommon_s *item = Menu_ItemAtCursor(m);
	if (item == NULL || item->type != MTYPE_ACTION)
	{
		return;
	}

	if (item->localdata[0] == -1)
	{
		if (m_quicksavevalid)
		{
			menukeyitem_delete = true;
		}
	}
	else
	{
		if (m_savevalid[item->localdata[0] - m_loadsave_page * MAX_SAVESLOTS])
		{
			menukeyitem_delete = true;
		}
	}

	if (menukeyitem_delete)
	{
		Menu_SetStatusBar(m, Menu_IsCompact() ? (japanese_confirm ? "B: Delete   A: Keep save" : "A: Delete   B: Keep save") : "are you sure you want to delete? y\\n");
	}
}

static qboolean
ExecDeleteSaveFunc(menuframework_s *m, int menu_key)
{
	menucommon_s *item = Menu_ItemAtCursor(m);
	menukeyitem_delete = false;

	if (menu_key == K_ENTER || menu_key == 'y' || menu_key == 'Y')
	{
		char name[MAX_OSPATH] = {0};
		Com_sprintf(name, sizeof(name), "%s/save/%s/", FS_Gamedir(),
			M_SaveSlotName(item->localdata[0]));
		Sys_RemoveDir(name);
		return true;
	}
	Menu_SetStatusBar( m, m_loadsave_statusbar );
	return false;
}

/* Slot and mission names take priority over timestamps on a 240px panel. */
static const char *
M_CompactSaveTitle(const char *comment)
{
	if (!strncmp(comment, "QUICKSAVE ", 10)) return comment + 10;
	if (!strncmp(comment, "ENTERING ", 9)) return comment + 9;
	if (strlen(comment) > 13 && comment[2] == ':' && comment[8] == '/')
	{
		return comment + 13;
	}
	return comment;
}

static void
Create_Savestrings(void)
{
	int i;
	fileHandle_t f;

	// The quicksave slot...
	FS_FOpenFile(m_savemenu_coop ? "save/coopquick/server.ssv" : "save/quick/server.ssv", &f, true);

	if (!f)
	{
		strcpy(m_quicksavestring, "QUICKSAVE <empty>");
		m_quicksavevalid = false;
	}
	else
	{
		char tmp[32]; // Same length as m_quicksavestring-

		FS_Read(tmp, sizeof(tmp), f);
		FS_FCloseFile(f);
		tmp[sizeof(tmp) - 1] = 0;

		if (strlen(tmp) > 12)
		{
			/* Horrible hack to construct a nice looking 'QUICKSAVE Level Name'
			   comment string matching the 'ENTERING Level Name' comment string
			   of autosaves. The comment field is in format 'HH:MM mm:dd  Level
			   Name'. Remove the date (the first 13) characters and replace it
			   with 'QUICKSAVE'. */
			Com_sprintf(m_quicksavestring, sizeof(m_quicksavestring), "QUICKSAVE %s", tmp + 13);
		}
		else
		{
			Q_strlcpy(m_quicksavestring, tmp, sizeof(m_quicksavestring));
		}
		m_quicksavevalid = true;
	}

	// ... and everything else.
	for (i = 0; i < MAX_SAVESLOTS; i++)
	{
		char name[MAX_OSPATH];

		Com_sprintf(name, sizeof(name), "save/%s/server.ssv",
			M_SaveSlotName(m_loadsave_page * MAX_SAVESLOTS + i));
		FS_FOpenFile(name, &f, true);

		if (!f)
		{
			strcpy(m_savestrings[i], "<empty>");
			m_savevalid[i] = false;
		}
		else
		{
			FS_Read(m_savestrings[i], sizeof(m_savestrings[i]), f);
			m_savestrings[i][sizeof(m_savestrings[i]) - 1] = '\0';
			FS_FCloseFile(f);
			m_savevalid[i] = true;
		}
	}
	Com_sprintf(m_compact_quicksavestring, sizeof(m_compact_quicksavestring),
		"QUICK / %s", m_quicksavevalid ? M_CompactSaveTitle(m_quicksavestring) : "EMPTY");
	for (i = 0; i < MAX_SAVESLOTS; i++)
	{
		int slot = m_loadsave_page * MAX_SAVESLOTS + i;
		const char *mission = m_savevalid[i] ? M_CompactSaveTitle(m_savestrings[i]) : "EMPTY";
		if (slot == 0)
		{
			Com_sprintf(m_compact_savestrings[i], sizeof(m_compact_savestrings[i]), "AUTO / %s", mission);
		}
		else
		{
			Com_sprintf(m_compact_savestrings[i], sizeof(m_compact_savestrings[i]), "%02d / %s", slot, mission);
		}
	}
}

static void
LoadSave_AdjustPage(int dir)
{
	int i;

	m_loadsave_page += dir;

	if (m_loadsave_page >= MAX_SAVEPAGES)
	{
		m_loadsave_page = 0;
	}
	else if (m_loadsave_page < 0)
	{
		m_loadsave_page = MAX_SAVEPAGES - 1;
	}

	strcpy(m_loadsave_statusbar, "pages: ");

	for (i = 0; i < MAX_SAVEPAGES; i++)
	{
		char *str;
		str = va("%c%d%c",
				i == m_loadsave_page ? '[' : ' ',
				i + 1,
				i == m_loadsave_page ? ']' : ' ');

		if (strlen(m_loadsave_statusbar) + strlen(str) >=
			sizeof(m_loadsave_statusbar))
		{
			break;
		}

		Q_strlcat(m_loadsave_statusbar, str, sizeof(m_loadsave_statusbar));
	}
	if (Menu_IsCompact())
	{
		Com_sprintf(m_loadsave_statusbar, sizeof(m_loadsave_statusbar),
			"LEFT/RIGHT: PAGE %d/%d", m_loadsave_page + 1, MAX_SAVEPAGES);
	}
}

static void
LoadGameCallback(void *self)
{
	menuaction_s *a = (menuaction_s *)self;

	if (a->generic.localdata[0] == -1)
	{
		Cbuf_AddText("load quick\n");
	}
	else
	{
		Cbuf_AddText(va("load save%i\n", a->generic.localdata[0]));
	}

	M_ForceMenuOff();
}

static void
LoadGame_MenuInit(void)
{
	int i;
	float scale = SCR_GetMenuScale();

	s_loadgame_menu.x = viddef.width / 2 - (120 * scale);
	s_loadgame_menu.y = viddef.height / (2 * scale) - 58;
	s_loadgame_menu.nitems = 0;

	Create_Savestrings();

	// The quicksave slot...
	s_loadgame_actions[0].generic.type = MTYPE_ACTION;
	s_loadgame_actions[0].generic.name = Menu_IsCompact() ? m_compact_quicksavestring : m_quicksavestring;
	s_loadgame_actions[0].generic.x = 0;
	s_loadgame_actions[0].generic.y = 0;
	s_loadgame_actions[0].generic.localdata[0] = -1;
	s_loadgame_actions[0].generic.flags = QMF_LEFT_JUSTIFY;

	if (!m_quicksavevalid)
	{
		s_loadgame_actions[0].generic.callback = NULL;
	}
	else
	{
		s_loadgame_actions[0].generic.callback = LoadGameCallback;
	}

	Menu_AddItem(&s_loadgame_menu, &s_loadgame_actions[0]);

	// ...and everything else.
	for (i = 0; i < MAX_SAVESLOTS; i++)
	{
		s_loadgame_actions[i + 1].generic.type = MTYPE_ACTION;
		s_loadgame_actions[i + 1].generic.name = Menu_IsCompact() ? m_compact_savestrings[i] : m_savestrings[i];
		s_loadgame_actions[i + 1].generic.x = 0;
		s_loadgame_actions[i + 1].generic.y = i * 10 + 20;
		s_loadgame_actions[i + 1].generic.localdata[0] = i + m_loadsave_page * MAX_SAVESLOTS;
		s_loadgame_actions[i + 1].generic.flags = QMF_LEFT_JUSTIFY;

		if (!m_savevalid[i])
		{
			s_loadgame_actions[i + 1].generic.callback = NULL;
		}
		else
		{
			s_loadgame_actions[i + 1].generic.callback = LoadGameCallback;
		}

		Menu_AddItem(&s_loadgame_menu, &s_loadgame_actions[i + 1]);
	}

	Menu_SetStatusBar(&s_loadgame_menu, m_loadsave_statusbar);
}

static void
LoadGame_MenuDraw(void)
{
	M_Banner("m_banner_load_game");
	Menu_AdjustCursor(&s_loadgame_menu, 1);
	s_loadgame_menu.title = menukeyitem_delete ? "DELETE THIS SAVE?" : "LOAD GAME";
	Menu_Draw(&s_loadgame_menu);
}

static const char *
LoadGame_MenuKey(int key)
{
	static menuframework_s *m = &s_loadgame_menu;
	int menu_key = Key_GetMenuKey(key);

	if (menukeyitem_delete)
	{
		if (ExecDeleteSaveFunc(m, menu_key))
		{
			LoadGame_MenuInit();
		}
		return menu_move_sound;
	}

	switch (menu_key)
	{
	case K_UPARROW:
		if (m->cursor == 0)
		{
			LoadSave_AdjustPage(-1);
			LoadGame_MenuInit();
		}
		break;

	case K_DOWNARROW:
		if (m->cursor == m->nitems - 1)
		{
			LoadSave_AdjustPage(1);
			LoadGame_MenuInit();
		}
		break;

	case K_LEFTARROW:
		LoadSave_AdjustPage(-1);
		LoadGame_MenuInit();
		return menu_move_sound;

	case K_RIGHTARROW:
		LoadSave_AdjustPage(1);
		LoadGame_MenuInit();
		return menu_move_sound;

	case K_BACKSPACE:
		PromptDeleteSaveFunc(m);
		return menu_move_sound;

	default:
		s_savegame_menu.cursor = s_loadgame_menu.cursor;
		break;
	}

	return Default_MenuKey(m, key);
}

static void
M_Menu_LoadGame_f(void)
{
	if (SS_IsSessionActive())
	{
		SplitScreenMenuBlockedMessage("Continue co-op saves from Multiplayer.");
		return;
	}

	m_savemenu_coop = false;
	LoadSave_AdjustPage(0);
	LoadGame_MenuInit();
	s_loadgame_menu.draw = LoadGame_MenuDraw;
	s_loadgame_menu.key  = LoadGame_MenuKey;

	M_PushMenu(&s_loadgame_menu);
}

/*
 * SAVEGAME MENU
 */

static void
SaveGameCallback(void *self)
{
	menuaction_s *a = (menuaction_s *)self;

	if (a->generic.localdata[0] == -1)
	{
		m_popup_string = "This slot is reserved for\n"
						 "quicksaving, so please select\n"
						 "another one.";
		m_popup_endtime = cls.realtime + 2000;
		M_Popup();
		return;
	}
	else if (a->generic.localdata[0] == 0)
	{
		m_popup_string = "This slot is reserved for\n"
						 "autosaving, so please select\n"
						 "another one.";
		m_popup_endtime = cls.realtime + 2000;
		M_Popup();
		return;
	}

	char slot_name[32];
	Q_strlcpy(slot_name, M_SaveSlotName(a->generic.localdata[0]), sizeof(slot_name));
	qboolean saved = SV_SaveGame(slot_name);
	M_ForceMenuOff();
	SCR_CenterPrint(saved ? "Game saved" : "Game save failed");
}

static void
SaveGame_MenuDraw(void)
{
	M_Banner("m_banner_save_game");
	Menu_AdjustCursor(&s_savegame_menu, 1);
	s_savegame_menu.title = menukeyitem_delete ? "DELETE THIS SAVE?" : "SAVE GAME";
	Menu_Draw(&s_savegame_menu);
	M_Popup();
}

static void
SaveGame_MenuInit(void)
{
	int i;
	float scale = SCR_GetMenuScale();

	s_savegame_menu.x = viddef.width / 2 - (120 * scale);
	s_savegame_menu.y = viddef.height / (2 * scale) - 58;
	s_savegame_menu.nitems = 0;

	Create_Savestrings();

	// The quicksave slot...
	s_savegame_actions[0].generic.type = MTYPE_ACTION;
	s_savegame_actions[0].generic.name = Menu_IsCompact() ? m_compact_quicksavestring : m_quicksavestring;
	s_savegame_actions[0].generic.x = 0;
	s_savegame_actions[0].generic.y = 0;
	s_savegame_actions[0].generic.localdata[0] = -1;
	s_savegame_actions[0].generic.flags = QMF_LEFT_JUSTIFY;
	s_savegame_actions[0].generic.callback = SaveGameCallback;

	Menu_AddItem(&s_savegame_menu, &s_savegame_actions[0]);

	// ...and everything else.
	for (i = 0; i < MAX_SAVESLOTS; i++)
	{
		s_savegame_actions[i + 1].generic.type = MTYPE_ACTION;
		s_savegame_actions[i + 1].generic.name = Menu_IsCompact() ? m_compact_savestrings[i] : m_savestrings[i];
		s_savegame_actions[i + 1].generic.x = 0;
		s_savegame_actions[i + 1].generic.y = i * 10 + 20;
		s_savegame_actions[i + 1].generic.localdata[0] = i + m_loadsave_page * MAX_SAVESLOTS;
		s_savegame_actions[i + 1].generic.flags = QMF_LEFT_JUSTIFY;
		s_savegame_actions[i + 1].generic.callback = SaveGameCallback;

		Menu_AddItem(&s_savegame_menu, &s_savegame_actions[i + 1]);
	}

	Menu_SetStatusBar(&s_savegame_menu, m_loadsave_statusbar);
}

static const char *
SaveGame_MenuKey(int key)
{
	static menuframework_s *m = &s_savegame_menu;
	int menu_key = Key_GetMenuKey(key);

	if (m_popup_string)
	{
		m_popup_string = NULL;
		return NULL;
	}

	if (menukeyitem_delete)
	{
		if (ExecDeleteSaveFunc(m, menu_key))
		{
			SaveGame_MenuInit();
		}
		return menu_move_sound;
	}

	switch (menu_key)
	{
	case K_UPARROW:
		if (m->cursor == 0)
		{
			LoadSave_AdjustPage(-1);
			SaveGame_MenuInit();
		}
		break;

	case K_DOWNARROW:
		if (m->cursor == m->nitems - 1)
		{
			LoadSave_AdjustPage(1);
			SaveGame_MenuInit();
		}
		break;

	case K_LEFTARROW:
		LoadSave_AdjustPage(-1);
		SaveGame_MenuInit();
		return menu_move_sound;

	case K_RIGHTARROW:
		LoadSave_AdjustPage(1);
		SaveGame_MenuInit();
		return menu_move_sound;

	case K_BACKSPACE:
		PromptDeleteSaveFunc(m);
		return menu_move_sound;

	default:
		s_loadgame_menu.cursor = s_savegame_menu.cursor;
		break;
	}

	return Default_MenuKey(m, key);
}

static void
M_Menu_SaveGame_f(void)
{
	if (!Com_ServerState())
	{
		return; /* not playing a game */
	}

	m_savemenu_coop = Cvar_VariableValue("coop") != 0;
	LoadSave_AdjustPage(0);
	SaveGame_MenuInit();
	s_savegame_menu.draw = SaveGame_MenuDraw;
	s_savegame_menu.key  = SaveGame_MenuKey;

	M_PushMenu(&s_savegame_menu);
}

#ifdef PP_VR
#include "vr_join.inc"
#endif

/*
 * START SERVER MENU
 */

static menuframework_s s_startserver_menu;
static menuframework_s s_coop_save_menu;
static char **mapnames = NULL;
static int nummaps;
static const char *no_maps[] = {"<no maps>", NULL};

static void
StartServer_DrawMenu(menuframework_s *menu)
{
	const menucommon_s *current = Menu_ItemAtCursor(menu);

	if (Menu_IsCompact())
	{
		Menu_Draw(menu);
		M_Popup();
		return;
	}

	/* A page like Multiplayer and Your soldier. Rows get lower when there are
	 * many of them. */
	float unit = Page_Unit(448, 212);
	int step = (int)(Q_clamp((viddef.height / unit - 60) / Q_max(1, menu->nitems), 11.0f, 24.0f) * unit);
	int glyph = (int)(8 * unit), edge = Q_max(1, (int)unit), head = (int)(30 * unit), tiny = Q_max(8, (int)(20 * unit / 3));
	int width = Q_min((int)(440 * unit), viddef.width - 8), x = Page_Left(width);
	int y = Q_max(2, (viddef.height - head - menu->nitems * step - 2 * glyph) / 2);
	int at = x + (int)(168 * unit), columns = (x + width - at) / glyph - 2;

	Page_Text(x, y, (int)(12 * unit), 24, menu->title, true);
	Draw_Fill(x, y + (int)(20 * unit), width, edge, PP_UI_BRASS);
	y += head;
	for (int i = 0; i < menu->nitems; ++i, y += step)
	{
		menucommon_s *item = menu->items[i];
		const char *name = item->name + strspn(item->name, " "), *value = NULL;
		qboolean selected = menu->cursor == i;
		int text = y + (step - 2 * edge - glyph) / 2;

		Page_Row(menu, i, x, y, width, step - 2 * edge, 2 * edge);
		Page_Text(x + (int)(10 * unit), text, glyph, 48, name, false);
		if (item->type == MTYPE_FIELD)
		{
			const menufield_s *field = (const menufield_s *)item;
			int offset = Q_max(0, field->cursor - columns);

			Page_Text(at, text, glyph, columns, field->buffer + offset, true);
			if (selected && ((Sys_Milliseconds() / 250) & 1))
			{
				Draw_Fill(at + (field->cursor - offset) * glyph, text + glyph, glyph - edge, edge, PP_UI_BRASS);
			}
		}
		else if (item->type == MTYPE_SPINCONTROL)
		{
			const menulist_s *list = (const menulist_s *)item;

			value = list->itemnames ? list->itemnames[list->curvalue] : NULL;
		}
		else if (item->compact_value)
		{
			value = item->compact_value(item);
		}
		if (value)
		{
			Page_Text(at, text, glyph, columns, value, true);
		}
		/* Left and right change it, or a press opens it. */
		if (selected && value && item->type == MTYPE_SPINCONTROL)
		{
			Page_Text(at - 2 * glyph, text, glyph, 1, "<", true);
			Page_Text(at + (Q_min(columns, (int)strlen(value)) + 1) * glyph, text, glyph, 1, ">", true);
		}
		else if (item->type == MTYPE_ACTION && !strchr("[(-", *name)) /* not the maps to tick */
		{
			Page_Text(x + width - 2 * glyph, text, glyph, 1, ">", selected);
		}
	}
	if (current && current->statusbar)
	{
		Page_Text(x + (int)(10 * unit), y + glyph, tiny, width / tiny - 2, current->statusbar, true);
	}
	M_Popup();
}

#include "playlist.inc"

static menuaction_s s_startserver_start_action;
static menuaction_s s_coop_continue_action;
static menuaction_s s_coop_load_action;
static menuaction_s s_startserver_dmoptions_action;
static menufield_s s_timelimit_field;
static menufield_s s_fraglimit_field;
static menufield_s s_roundlimit_field, s_hilltime_field;
static menufield_s s_bot_count_field = {.buffer = "0"};
static menufield_s s_capturelimit_field;
static menufield_s s_maxclients_field;
static menufield_s s_coop_maxclients_field;
static menufield_s s_hostname_field;
static menulist_s s_startmap_list;
static menulist_s s_rules_box;
static menulist_s s_startserver_team_box;
static menulist_s s_coop_difficulty_box;
static menulist_s s_coop_friendlyfire_box;

/* Co-op uses the existing rescue cvars independently of competitive profiles.
 * Leave space for a host's custom console value alongside the menu choices. */
static const struct {
	const char *label, *cvar, *standard, *hint;
	const char *choices[16];
} rescue_settings[] = {
	{"bleedout (sec)", "pp_coop_bleedout_seconds", "25", "Time to rescue a downed teammate",
		{"5", "10", "15", "20", "25", "30", "45", "60", "90", "120", "180", "300"}},
	{"revive (sec)", "pp_coop_revive_seconds", "2", "Time to hold Use for a revive",
		{"0.5", "1", "1.5", "2", "3", "4", "5", "8", "10", "15", "30", "60"}},
	{"revive HP (%)", "pp_coop_revive_health_percent", "30", "Percent of max health after rescue",
		{"1", "10", "20", "25", "30", "40", "50", "60", "75", "90", "100"}}
};
static menulist_s s_rescue_boxes[ARRLEN(rescue_settings)];

static void
StartServer_RescueOptions(void)
{
	static const char *options[ARRLEN(rescue_settings)][18];
	static char custom[ARRLEN(rescue_settings)][24];
	for (int i = 0; i < ARRLEN(rescue_settings); ++i)
	{
		menulist_s *box = &s_rescue_boxes[i];
		box->generic.type = MTYPE_SPINCONTROL;
		box->generic.name = rescue_settings[i].label;
		box->generic.statusbar = rescue_settings[i].hint;
		box->itemnames = options[i];
		float value = Cvar_Get(rescue_settings[i].cvar, rescue_settings[i].standard, CVAR_ARCHIVE)->value;
		int count = 0;
		while (rescue_settings[i].choices[count])
		{
			options[i][count] = rescue_settings[i].choices[count];
			++count;
		}
		int index = 0;
		while (index < count && (float)atof(options[i][index]) != value) ++index;
		if (index == count)
		{
			Com_sprintf(custom[i], sizeof(custom[i]), "%g", value);
			options[i][count++] = custom[i];
		}
		options[i][count] = NULL;
		box->curvalue = index;
	}
}
static menulist_s s_bot_difficulty_box;
static const char *coop_difficulties[] = {"Easy", "Medium", "Hard", "Hard+", NULL};
static const char *coop_yes_no_names[] = {"no", "yes", NULL};
static const char *bot_difficulties[] = {"Easy", "Normal", "Hard", "Brutal", NULL};
static const char *team_names[] = {"Auto", "Green", "Red", NULL};
static menulist_s s_teams_box;
static menufield_s s_mode_limits[MATCH_COUNT];
/* Same positions for shared choices, including co-op. */
enum { MODE_EXCLUSIVE = 3, MODE_COOP };
static const char *solo_modes[] = {"Deathmatch", "King of the Hill", "Survival", "Zombies", "Co-op", NULL};
static const char *team_modes[] = {"Deathmatch", "King of the Hill", "Survival", "Capture the Flag", "Co-op", NULL};

static pp_match_t
StartServer_Mode(void)
{
	if (!M_IsGame(BASEDIRNAME) || s_rules_box.curvalue == MODE_COOP)
		return MATCH_DEATHMATCH;
	if (s_rules_box.curvalue == MODE_EXCLUSIVE)
		return s_teams_box.curvalue ? MATCH_CTF : MATCH_ZOMBIES;
	return s_rules_box.curvalue;
}

static void
DMOptionsFunc(void *self)
{
	if (M_IsGame(BASEDIRNAME))
	{
		RulesEditor_Open();
	}
	else
	{
		M_Menu_DMOptions_f();
	}
}

#define MAX_COOP_CHOICES (MAX_SAVESLOTS * MAX_SAVEPAGES * 2 + 4)

static menulist_s s_coop_save_box;
static char s_coop_save_slots[MAX_COOP_CHOICES][MAX_QPATH];
static char s_coop_save_titles[MAX_COOP_CHOICES][48];
static const char *s_coop_save_names[MAX_COOP_CHOICES + 1];
static int s_coop_save_count;

static void
StartServer_AddCoopSave(const char *slot, const char *label)
{
	char comment[32];
	int i = s_coop_save_count;

	if (i >= MAX_COOP_CHOICES ||
		!SV_CoopSaveInfo(slot, comment, sizeof(comment), SS_IsSplitScreenSelected() ? 2 : 1))
	{
		return;
	}
	for (int j = 0; j < i; ++j)
	{
		if (!strcmp(s_coop_save_slots[j], slot))
		{
			return;
		}
	}
	Q_strlcpy(s_coop_save_slots[i], slot, sizeof(s_coop_save_slots[i]));
	Com_sprintf(s_coop_save_titles[i], sizeof(s_coop_save_titles[i]), "%.14s: %s",
		label, M_CompactSaveTitle(comment));
	s_coop_save_names[i] = s_coop_save_titles[i];
	++s_coop_save_count;
}

static void
StartServer_FindCoopSaves(void)
{
	char pattern[MAX_OSPATH];
	int count = 0;

	s_coop_save_count = 0;
	StartServer_AddCoopSave("coopquick", "Quick");
	StartServer_AddCoopSave("coopauto", "Auto");
	/* Earlier co-op saves used the same slots as solo games. */
	StartServer_AddCoopSave("quick", "Quick");
	StartServer_AddCoopSave("save0", "Auto");
	Com_sprintf(pattern, sizeof(pattern), "%s/save/*", FS_Gamedir());
	char **saves = FS_ListFiles(pattern, &count, SFF_SUBDIR, 0);
	for (int i = 0; saves && saves[i]; ++i)
	{
		char *slot = strrchr(saves[i], '/') + 1;
		char *extension = strchr(slot, '.');
		if (extension && !strcmp(extension, ".previous"))
		{
			*extension = '\0';
		}
		if (strcmp(slot, "current"))
		{
			const char *label = !strncmp(slot, "coopsave", 8) ? slot + 8 : slot;
			StartServer_AddCoopSave(slot, label);
		}
	}
	FS_FreeList(saves, count);
	s_coop_save_names[s_coop_save_count] = NULL;
}

static void
StartServer_AddRow(menucommon_s *item)
{
	item->y = s_startserver_menu.nitems * 18;
	Menu_AddItem(&s_startserver_menu, item);
}

static qboolean
StartServer_IsCoop(void)
{
	return !M_IsGame("ctf") && s_rules_box.curvalue == (M_IsGame(BASEDIRNAME) ? MODE_COOP : 0);
}

static void
RulesChangeFunc(void *self)
{
	qboolean ctf = M_IsGame("ctf");
	qboolean coop = StartServer_IsCoop();
	qboolean split = SS_IsSplitScreenSelected();
	qboolean platoon = M_IsGame(BASEDIRNAME);
	qboolean teams = platoon && !coop && s_teams_box.curvalue;
	if (platoon)
	{
		s_rules_box.itemnames = teams ? team_modes : solo_modes;
		if (self == &s_teams_box && s_rules_box.curvalue == MODE_EXCLUSIVE)
			s_rules_box.curvalue = MATCH_DEATHMATCH;
		static const char *hints[] = {
			"Score points for enemy frags", "Hold the hill to score. Set hill time to 0 for a fixed hill",
			"One life per round. Last side standing wins",
			"Survive the timer or infect everyone",
			"Bring their flag back to your base"
		};
		s_rules_box.generic.statusbar = coop ? NULL : hints[StartServer_Mode()];
	}

	s_startserver_menu.nitems = 0;
	if (!ctf)
	{
		StartServer_AddRow(&s_rules_box.generic);
	}

	if (coop)
	{
		StartServer_AddRow(&s_coop_difficulty_box.generic);
		StartServer_AddRow(&s_coop_friendlyfire_box.generic);
		if (platoon)
			for (int i = 0; i < ARRLEN(s_rescue_boxes); ++i)
				StartServer_AddRow(&s_rescue_boxes[i].generic);
	}
	else
	{
		if (platoon) StartServer_AddRow(&s_teams_box.generic);
		StartServer_AddRow(platoon ? &playlist_action.generic : &s_startmap_list.generic);
		if (ctf)
		{
			StartServer_AddRow(&s_capturelimit_field.generic);
		}
		StartServer_AddRow(&s_timelimit_field.generic);
		s_fraglimit_field.generic.name = teams ? "team frag limit" : "frag limit";
		pp_match_t mode = StartServer_Mode();
		StartServer_AddRow(mode == MATCH_DEATHMATCH ? &s_fraglimit_field.generic :
			&s_mode_limits[mode].generic);
		if (mode == MATCH_SURVIVAL || mode == MATCH_ZOMBIES)
			StartServer_AddRow(&s_roundlimit_field.generic);
		else if (mode == MATCH_HILL)
			StartServer_AddRow(&s_hilltime_field.generic);
		if (M_IsGame(BASEDIRNAME))
		{
			StartServer_AddRow(&s_bot_count_field.generic);
			StartServer_AddRow(&s_bot_difficulty_box.generic);
		}
	}

	if (!split)
	{
		if (teams)
		{
			StartServer_AddRow(&s_startserver_team_box.generic);
		}
		StartServer_AddRow(coop ? &s_coop_maxclients_field.generic : &s_maxclients_field.generic);
		StartServer_AddRow(&s_hostname_field.generic);
	}
	if (!coop)
	{
		StartServer_AddRow(&s_startserver_dmoptions_action.generic);
	}
	s_startserver_start_action.generic.name = coop ? " new game" : (split ? " next" : " begin");
	StartServer_AddRow(&s_startserver_start_action.generic);
	if (coop && s_coop_save_count)
	{
		StartServer_AddRow(&s_coop_continue_action.generic);
	}
	Menu_Center(&s_startserver_menu);
}

static void
StartServer_ExecuteConfig(const ss_match_config_t *config, qboolean activate_split_session)
{
	static qboolean roster_before;

	if (cls.state > ca_disconnected)
	{
		CL_Disconnect();
	}
	if (Com_ServerState())
	{
		SV_Shutdown("Starting a new session.\n", false);
	}

	Cvar_SetValue("public", SS_GetTransport() == SS_TRANSPORT_INTERNET);
	if (config->has_capturelimit)
	{
		Cvar_SetValue("capturelimit", Q_max(0, config->capturelimit));
	}
	Cvar_SetValue("maxclients", config->maxclients);
	Cvar_SetValue("timelimit", Q_max(0, config->timelimit));
	Cvar_SetValue("fraglimit", Q_max(0, config->fraglimit));
	if (config->match_mode == MATCH_SURVIVAL || config->match_mode == MATCH_ZOMBIES)
		Cvar_SetValue("sv_roundlimit", config->roundlimit);
	if (config->match_mode == MATCH_HILL)
		Cvar_SetValue("sv_hilltime", config->hilltime);
	Cvar_Set("hostname", config->hostname);
	Cvar_SetValue("singleplayer", 0);
	Cvar_SetValue("deathmatch", config->deathmatch);
	Cvar_SetValue("coop", config->coop);
	Cvar_SetValue("sv_team_deathmatch", config->team_deathmatch);
	Cvar_SetValue("sv_matchmode", config->match_mode);
	if (config->bot_roster || roster_before)
	{
		/* The server brings them in. The next match picks its own bots. */
		Cvar_SetValue("bot_fill", config->bot_roster);
		Cvar_SetValue("bot_count", config->bot_roster ? config->bot_count : -1);
		roster_before = config->bot_roster;
	}
	if (M_IsGame(BASEDIRNAME))
	{
		/* A fresh GUI-hosted session starts from its selected profile.
		 * In-session admin overrides still follow map rotations. */
		if (config->deathmatch)
			for (int i = 0; i < MR_COUNT; ++i)
				if (*Cvar_VariableString(pp_mode_rules[i].cvar))
					Cvar_Set(pp_mode_rules[i].cvar, "-1");
		int flags = Cvar_VariableValue("dmflags");
		flags &= ~(DF_SKINTEAMS | DF_MODELTEAMS);
		if (config->deathmatch)
		{
			Cvar_Set("sv_maplist", config->maplist);
			Cvar_SetValue("sv_maprandom", config->random_maps);
			flags &= ~DF_SAME_LEVEL;
			if (config->repeat_map) flags |= DF_SAME_LEVEL;
		}
		if (config->coop)
		{
			for (int i = 0; i < ARRLEN(rescue_settings); ++i)
				Cvar_SetValue(rescue_settings[i].cvar, config->rescue[i]);
			if (config->friendly_fire)
			{
				flags &= ~DF_NO_FRIENDLY_FIRE;
			}
			else
			{
				flags |= DF_NO_FRIENDLY_FIRE;
			}
		}
		Cvar_SetValue("dmflags", flags);
	}
	else if (config->coop)
	{
		int flags = Cvar_VariableValue("dmflags");
		if (config->friendly_fire)
		{
			flags &= ~DF_NO_FRIENDLY_FIRE;
		}
		else
		{
			flags |= DF_NO_FRIENDLY_FIRE;
		}
		Cvar_SetValue("dmflags", flags);
	}
	if (config->team_deathmatch && !activate_split_session)
	{
		Cvar_Set("pp_team", PP_TeamColor(config->host_team));
	}
	if (config->coop && !config->save_slot[0])
	{
		Cvar_ForceSet("skill", va("%d", config->difficulty));
	}

	if (activate_split_session)
	{
		SS_BeginSession(config->allow_lan);
	}

	if (config->save_slot[0])
	{
		Cbuf_AddText(va("load %s\n", config->save_slot));
	}
	else if (config->use_spot)
	{
		Cbuf_AddText(va("gamemap \"*%s$%s\"\n", config->startmap, config->spot));
	}
	else if (config->bot_count > 0 || config->bot_roster)
	{
		char difficulty[sizeof("Brutal")];

		Q_strlcpy(difficulty, bot_difficulties[config->bot_difficulty], sizeof(difficulty));
		Cvar_Set("bot_difficulty", Q_strlwr(difficulty));
		Cbuf_AddText(config->bot_roster ? va("map %s\n", config->startmap) :
			va("map %s %d\n", config->startmap, config->bot_count));
	}
	else
	{
		Cbuf_AddText(va("map %s\n", config->startmap));
	}
}

/* The saved profile may have been moved or edited since selection.
 * Show the error while the current session is still intact. */
static qboolean
StartServer_RulesReady(void)
{
	pp_rules_t rules;
	char error[PP_RULE_ERROR];

	if (PP_RulesLoad(&rules, FS_Gamedir(), Cvar_VariableString("sv_ruleset"), error))
	{
		return true;
	}
	RulesEditor_Open();
	return false;
}

/* Someone alone wants a match, not a page of settings. */
static void
StartServer_PlayWithBots(void)
{
	ss_match_config_t config = {.deathmatch = true, .match_mode = MATCH_DEATHMATCH,
		.fraglimit = BOT_MATCH_KILLS, .timelimit = BOT_MATCH_MINUTES, .bot_roster = true, .bot_difficulty = 1};
	const char *difficulty = Cvar_VariableString("bot_difficulty");
	const char *host = Cvar_VariableString("hostname");

	if (!StartServer_RulesReady())
	{
		return;
	}
	Playlist_Init();
	if (!*Cvar_VariableString("pp_playlist"))
	{
		Playlist_All();
	}
	if (!Playlist_Configure(&config))
	{
		SplitScreenMenuBlockedMessage("No deathmatch maps are available.");
		return;
	}
	for (int i = 0; bot_difficulties[i]; ++i)
	{
		if (!Q_stricmp(difficulty, bot_difficulties[i]))
		{
			config.bot_difficulty = i;
		}
	}
	/* Room for others at home. They see the game under PLAY. */
	config.maxclients = Q_min(8, SV_HostPlayerLimit());
	config.bot_count = Q_min(BOT_MATCH_BOTS, Q_min(config.maxclients - 1, SV_HostBotLimit()));
	/* "Plastic Platoon" is what default.cfg calls every server. */
	if (!*host || !strcmp(host, "noname") || !strcmp(host, "Plastic Platoon"))
	{
		Com_sprintf(config.hostname, sizeof(config.hostname), "%s's game", Cvar_VariableString("name"));
	}
	else
	{
		Q_strlcpy(config.hostname, host, sizeof(config.hostname));
	}
	SS_SetTransport(SS_TRANSPORT_LOCAL);
	StartServer_ExecuteConfig(&config, false);
	M_ForceMenuOff();
}

static void
StartServer_Launch(int save_index)
{
	ss_match_config_t config = {0};
	qboolean ctf = M_IsGame("ctf");
	qboolean split = SS_IsSplitScreenSelected();

	if (SS_IsSessionActive() && Com_ServerState())
	{
		SplitScreenMenuBlockedMessage("Exit the current split-screen match first.");
		return;
	}
	if (SS_IsSessionActive())
	{
		SS_EndSession();
	}

	config.coop = StartServer_IsCoop();
	config.deathmatch = !config.coop;
	config.team_deathmatch = M_IsGame(BASEDIRNAME) && !config.coop && s_teams_box.curvalue;
	config.match_mode = StartServer_Mode();
	config.friendly_fire = (s_coop_friendlyfire_box.curvalue != 0);
	config.host_team = s_startserver_team_box.curvalue;
	config.difficulty = s_coop_difficulty_box.curvalue;
	config.allow_lan = split && s_split_lan_box.curvalue;
	Q_strlcpy(config.hostname, s_hostname_field.buffer, sizeof(config.hostname));

	if (config.coop)
	{
		if (M_IsGame(BASEDIRNAME))
			for (int i = 0; i < ARRLEN(s_rescue_boxes); ++i)
				config.rescue[i] = atof(s_rescue_boxes[i].itemnames[s_rescue_boxes[i].curvalue]);
		int slots = atoi(s_coop_maxclients_field.buffer);
		config.maxclients = split ? COOP_MAX_PLAYERS : Q_clamp(slots, 2, COOP_MAX_PLAYERS);
		if (save_index >= 0)
		{
			const char *slot = s_coop_save_slots[save_index];
			if (!SV_CoopSaveInfo(slot, NULL, 0, split ? 2 : 1))
			{
				SplitScreenMenuBlockedMessage("This save is unavailable for the selected squad.");
				return;
			}
			Q_strlcpy(config.save_slot, slot, sizeof(config.save_slot));
			Q_strlcpy(config.save_title, s_coop_save_titles[save_index], sizeof(config.save_title));
		}
		else if (M_IsGame(BASEDIRNAME))
		{
			Q_strlcpy(config.startmap, "pp_sandstorm_briefing", sizeof(config.startmap));
		}
		else if (M_IsGame("rogue") || M_IsGame("xatrix"))
		{
			config.use_spot = true;
			Q_strlcpy(config.startmap, M_IsGame("rogue") ? "rmine1" : "xswamp",
				sizeof(config.startmap));
			Q_strlcpy(config.spot, "start", sizeof(config.spot));
		}
		else
		{
			Q_strlcpy(config.startmap, "base1", sizeof(config.startmap));
		}
	}
	else
	{
		int host_limit = SV_HostPlayerLimit();
		int slots = atoi(s_maxclients_field.buffer);
		config.maxclients = Q_min(slots > 1 ? slots : 8, host_limit);
		if (M_IsGame(BASEDIRNAME))
		{
			if (!StartServer_RulesReady())
			{
				return;
			}
			if (!Playlist_Configure(&config))
			{
				SplitScreenMenuBlockedMessage("No deathmatch maps are available.");
				return;
			}
		}
		else
		{
			const char *level = s_startmap_list.itemnames[s_startmap_list.curvalue];
			const char *map = level ? strchr(level, '\n') : NULL;
			if (!map)
			{
				SplitScreenMenuBlockedMessage("No deathmatch maps are available.");
				return;
			}
			Q_strlcpy(config.map_title, level,
				Q_min(sizeof(config.map_title), (size_t)(map - level) + 1));
			Q_strlcpy(config.startmap, map + 1, sizeof(config.startmap));
		}
		config.timelimit = strtod(s_timelimit_field.buffer, NULL);
		config.roundlimit = atoi(s_roundlimit_field.buffer);
		config.hilltime = atoi(s_hilltime_field.buffer);
		config.fraglimit = strtod(config.match_mode == MATCH_DEATHMATCH ? s_fraglimit_field.buffer :
			s_mode_limits[config.match_mode].buffer, NULL);
		if (M_IsGame(BASEDIRNAME))
		{
			/* The final local headcount is only known at lobby launch. */
			int limit = split ? host_limit - 2 : config.maxclients - 1;
			limit = Q_min(limit, SV_HostBotLimit());
			long count = strtol(s_bot_count_field.buffer, NULL, 10);

			config.bot_count = Q_clamp(count, 0, limit);
			config.bot_difficulty = s_bot_difficulty_box.curvalue;
		}
		if (ctf)
		{
			config.capturelimit = strtod(s_capturelimit_field.buffer, NULL);
			config.has_capturelimit = true;
		}
	}

	if (split)
	{
		SS_SetPendingMatch(&config);
		M_Menu_SplitScreenLobby_f();
		return;
	}

	StartServer_ExecuteConfig(&config, false);
	M_ForceMenuOff();
}

static void
StartServerActionFunc(void *self)
{
	StartServer_Launch(-1);
}

static void
StartServer_LoadCoop(void *self)
{
	StartServer_Launch(s_coop_save_box.curvalue);
}

static void
CoopSave_MenuDraw(void)
{
	StartServer_DrawMenu(&s_coop_save_menu);
}

static const char *
CoopSave_MenuKey(int key)
{
	return Default_MenuKey(&s_coop_save_menu, key);
}

static void
StartServer_ContinueCoop(void *self)
{
	s_coop_save_box.generic = (menucommon_s){
		.type = MTYPE_SPINCONTROL, .name = "save",
	};
	s_coop_save_box.itemnames = s_coop_save_names;
	s_coop_load_action.generic = (menucommon_s){
		.type = MTYPE_ACTION, .name = " continue", .y = 18,
		.flags = QMF_LEFT_JUSTIFY, .callback = StartServer_LoadCoop,
	};
	s_coop_save_menu = (menuframework_s){
		.x = (int)(viddef.width * 0.25f), .title = "CONTINUE CAMPAIGN",
		.draw = CoopSave_MenuDraw, .key = CoopSave_MenuKey,
	};
	Menu_AddItem(&s_coop_save_menu, &s_coop_save_box);
	Menu_AddItem(&s_coop_save_menu, &s_coop_load_action);
	Menu_Center(&s_coop_save_menu);
	M_PushMenu(&s_coop_save_menu);
}

void
CleanCachedMapsList(void)
{
	if (mapnames != NULL)
	{
		size_t i;

		for (i = 0; i < nummaps; i++)
		{
			free(mapnames[i]);
		}

		free(mapnames);
		mapnames = NULL;
		s_startmap_list.itemnames = no_maps;
		s_startmap_list.curvalue = 0;
	}
}

static char**
GetMapsList(int *num)
{
	int length;
	char *buffer;

	/* load the list of map names */
	if ((length = FS_LoadFile("maps.lst", (void **)&buffer)) != -1)
	{
		char **mapnames = NULL;
		size_t nummapslen;
		int i, nummaps = 0;

		char *s;

		s = buffer;
		i = 0;

		while (i < length)
		{
			if (s[i] == '\n')
			{
				nummaps++;
			}

			i++;
		}

		if (nummaps == 0)
		{
			Com_Printf("no maps in maps.lst\n");
			/* unaware about YQ2_ATTR_NORETURN_FUNCPTR? */
			return NULL;
		}

		nummapslen = sizeof(char *) * (nummaps + 1);
		mapnames = malloc(nummapslen);

		YQ2_COM_CHECK_OOM(mapnames, "malloc(sizeof(char *) * (nummaps + 1))", nummapslen)
		if (!mapnames)
		{
			/* unaware about YQ2_ATTR_NORETURN_FUNCPTR? */
			return NULL;
		}

		memset(mapnames, 0, nummapslen);

		s = buffer;

		for (i = 0; i < nummaps; i++)
		{
			char shortname[MAX_TOKEN_CHARS];
			char longname[MAX_TOKEN_CHARS];
			char scratch[200];
			size_t j, l;

			Q_strlcpy(shortname, COM_Parse(&s), sizeof(shortname));
			l = strlen(shortname);

			for (j = 0; j < l; j++)
			{
				shortname[j] = toupper((unsigned char)shortname[j]);
			}

			Q_strlcpy(longname, COM_Parse(&s), sizeof(longname));
			Com_sprintf(scratch, sizeof(scratch), "%s\n%s", longname, shortname);

			mapnames[i] = strdup(scratch);
			YQ2_COM_CHECK_OOM(mapnames[i], "strdup(scratch)", strlen(scratch)+1)
			if (!mapnames[i])
			{
				free(mapnames);
				/* unaware about YQ2_ATTR_NORETURN_FUNCPTR? */
				return NULL;
			}
		}

		mapnames[nummaps] = NULL;
		FS_FreeFile(buffer);

		*num = nummaps;
		return mapnames;
	}

	return NULL;
}

static char**
GetMapsInFolderList(int *nummaps)
{
	/* Generate list by bsp files in maps/ directory */
	size_t nummapslen;
	char **list = NULL, **mapnames = NULL;
	int num = 0, i;

	list = FS_ListFiles2("maps/*.bsp", &num, 0, 0);
	if (!list)
	{
		Com_Printf("couldn't find maps/*.bsp\n");
		/* unaware about YQ2_ATTR_NORETURN_FUNCPTR? */
		return NULL;
	}

	nummapslen = sizeof(char *) * (num);
	mapnames = malloc(nummapslen);
	YQ2_COM_CHECK_OOM(mapnames, "malloc(sizeof(char *) * (num))", nummapslen)
	if (!mapnames)
	{
		FS_FreeList(list, num);
		/* unaware about YQ2_ATTR_NORETURN_FUNCPTR? */
		return NULL;
	}

	memset(mapnames, 0, nummapslen);

	for (i = 0; i < num - 1; i++)
	{
		char scratch[200], shortname[MAX_QPATH];
		int len;

		len = strlen(list[i]);
		if (len > 9 && len < MAX_QPATH)
		{
			/* maps/ + .bsp */
			Q_strlcpy(shortname, list[i] + 5, sizeof(shortname));
			shortname[len - 9]  = 0;

			Com_sprintf(scratch, sizeof(scratch), "%s\n%s", shortname, shortname);

			mapnames[i] = strdup(scratch);
			YQ2_COM_CHECK_OOM(mapnames[i], "strdup(scratch)", strlen(scratch)+1)
			if (!mapnames[i])
			{
				/* unaware about YQ2_ATTR_NORETURN_FUNCPTR? */
				return NULL;
			}
		}
	}

	mapnames[num - 1] = NULL;

	/* sort maps names alphabetically */
	qsort(mapnames, num - 1, sizeof(char*), Q_sort_stricmp);

	/* free file list */
	FS_FreeList(list, num);
	*nummaps = num - 1;

	return mapnames;
}

static char**
GetCombinedMapsList(int *nummaps)
{
	char **mapnames_list = NULL, **mapnames_folder = NULL, **mapnames = NULL;
	int nummaps_list = 0, nummaps_folder = 0;
	size_t nummapslen, currpos;

	mapnames_folder = GetMapsInFolderList(&nummaps_folder);
	if (!mapnames_folder)
	{
		/* no maps at all? */
		return NULL;
	}

	mapnames_list = GetMapsList(&nummaps_list);
	if (!mapnames_list)
	{
		/* no maps in list? */
		*nummaps = nummaps_folder;
		return mapnames_folder;
	}

	/* we have maps in file and in folder */
	nummapslen = sizeof(char *) * (nummaps_list + nummaps_folder + 1);
	mapnames = malloc(nummapslen);
	YQ2_COM_CHECK_OOM(mapnames, "malloc(sizeof(char *) * (num))", nummapslen)
	if (!mapnames)
	{
		size_t i;

		for (i = 0; i < nummaps_list; i++)
		{
			free(mapnames_list[i]);
		}

		free(mapnames_list);
		/* unaware about YQ2_ATTR_NORETURN_FUNCPTR? */
		*nummaps = nummaps_folder;
		return mapnames_folder;
	}

	memset(mapnames, 0, nummapslen);
	memcpy(mapnames, mapnames_list, sizeof(char *) * nummaps_list);
	*nummaps = nummaps_list;
	free(mapnames_list);

	for (currpos = 0; currpos < nummaps_folder; currpos ++)
	{
		qboolean found;
		char *foldername;
		size_t i;

		foldername = strchr(mapnames_folder[currpos], '\n');
		if (!foldername)
		{
			free(mapnames_folder[currpos]);
			continue;
		}
		foldername++;

		found = false;
		for (i = 0; i < *nummaps; i++)
		{
			char *currname;

			currname = strchr(mapnames[i], '\n');
			if (!currname)
			{
				continue;
			}
			currname++;

			if (!Q_stricmp(currname, foldername))
			{
				found = true;
				break;
			}
		}

		if (!found)
		{
			mapnames[*nummaps] = mapnames_folder[currpos];
			(*nummaps) ++;
		}
		else
		{
			free(mapnames_folder[currpos]);
		}
	}

	mapnames[*nummaps] = NULL;

	free(mapnames_folder);
	return mapnames;
}

static void
StartServer_MenuInit(void)
{
	static const char *rules[] = {"Co-op", "Deathmatch", NULL};
	static const char *rogue_rules[] = {"Co-op", "Deathmatch", "Tag", NULL};
	static const char *teams[] = {"No", "Yes", NULL};
	qboolean platoon = M_IsGame(BASEDIRNAME);
	float scale = SCR_GetMenuScale();

	StartServer_FindCoopSaves();

	s_startserver_menu.x = (int)(viddef.width * 0.42f);
	s_startserver_menu.cursor = 0;

	s_rules_box.generic.type = MTYPE_SPINCONTROL;
	s_rules_box.generic.name = platoon ? "mode" : "rules";
	s_rules_box.itemnames = platoon ? solo_modes : M_IsGame("rogue") ? rogue_rules : rules;
	s_rules_box.curvalue = 0;
	s_rules_box.generic.callback = RulesChangeFunc;
	s_teams_box.generic.type = MTYPE_SPINCONTROL;
	s_teams_box.generic.name = "teams";
	s_teams_box.itemnames = teams;
	s_teams_box.curvalue = 0;
	s_teams_box.generic.callback = RulesChangeFunc;
	s_startserver_team_box.generic.type = MTYPE_SPINCONTROL;
	s_startserver_team_box.generic.name = "your team";
	s_startserver_team_box.itemnames = team_names;
	s_startserver_team_box.curvalue = PP_TeamFromColor(Cvar_VariableString("pp_team"));

	s_coop_save_box.curvalue = 0;
	if (platoon) StartServer_RescueOptions();
	s_coop_difficulty_box.generic.type = MTYPE_SPINCONTROL;
	s_coop_difficulty_box.generic.name = "difficulty";
	s_coop_difficulty_box.itemnames = coop_difficulties;
	s_coop_difficulty_box.curvalue = Q_clamp((int)Cvar_Get("skill", "1", CVAR_LATCH)->value, 0, 3);

	s_coop_friendlyfire_box.generic.type = MTYPE_SPINCONTROL;
	s_coop_friendlyfire_box.generic.name = "friendly fire";
	s_coop_friendlyfire_box.itemnames = coop_yes_no_names;
	s_coop_friendlyfire_box.curvalue = ((int)Cvar_VariableValue("dmflags") & DF_NO_FRIENDLY_FIRE) == 0;

	if (platoon)
	{
		Playlist_Init();
	}
	else
	{
		s_startmap_list.generic.type = MTYPE_SPINCONTROL;
		s_startmap_list.generic.name = "level";
		s_startmap_list.generic.flags = QMF_SINGLE_LINE;
		if (!mapnames)
		{
			nummaps = 0;
			s_startmap_list.curvalue = 0;
			mapnames = GetCombinedMapsList(&nummaps);
		}
		s_startmap_list.itemnames = mapnames && nummaps ? (const char **)mapnames : no_maps;
	}

	s_capturelimit_field.generic.type = MTYPE_FIELD;
	s_capturelimit_field.generic.name = "capture limit";
	s_capturelimit_field.generic.flags = QMF_NUMBERSONLY;
	s_capturelimit_field.generic.statusbar = "0 = no limit";
	s_capturelimit_field.length = 4;
	s_capturelimit_field.visible_length = 3;
	Q_strlcpy(s_capturelimit_field.buffer, Cvar_VariableString("capturelimit"),
		sizeof(s_capturelimit_field.buffer));
	s_capturelimit_field.cursor = strlen(s_capturelimit_field.buffer);

	s_timelimit_field.generic.type = MTYPE_FIELD;
	s_timelimit_field.generic.name = "time limit";
	s_timelimit_field.generic.flags = QMF_NUMBERSONLY;
	s_timelimit_field.generic.statusbar = "D-PAD +/-5   0 = NO LIMIT";
	s_timelimit_field.length = 4;
	s_timelimit_field.visible_length = 3;
	Q_strlcpy(s_timelimit_field.buffer, Cvar_VariableString("timelimit"),
		sizeof(s_timelimit_field.buffer));
	s_timelimit_field.cursor = strlen(s_timelimit_field.buffer);

	s_roundlimit_field = s_timelimit_field;
	s_roundlimit_field.generic.name = "round limit";
	s_roundlimit_field.generic.statusbar = "TOTAL ROUNDS INCLUDING DRAWS   0 = NO LIMIT";
	Com_sprintf(s_roundlimit_field.buffer, sizeof(s_roundlimit_field.buffer), "%d",
		(int)Q_clamp(Cvar_VariableValue("sv_roundlimit"), 0, 999));
	s_roundlimit_field.cursor = strlen(s_roundlimit_field.buffer);
	s_hilltime_field = s_timelimit_field;
	s_hilltime_field.generic.name = "hill time (sec)";
	s_hilltime_field.generic.statusbar = "SECONDS BETWEEN MOVES   0 = FIXED HILL";
	Com_sprintf(s_hilltime_field.buffer, sizeof(s_hilltime_field.buffer), "%d",
		(int)Q_clamp(Cvar_Get("sv_hilltime", "60", 0)->value, 0, 999));
	s_hilltime_field.cursor = strlen(s_hilltime_field.buffer);

	s_fraglimit_field.generic.type = MTYPE_FIELD;
	s_fraglimit_field.generic.name = "frag limit";
	s_fraglimit_field.generic.flags = QMF_NUMBERSONLY;
	s_fraglimit_field.generic.statusbar = "D-PAD +/-5   0 = NO LIMIT";
	s_fraglimit_field.length = 4;
	s_fraglimit_field.visible_length = 3;
	Q_strlcpy(s_fraglimit_field.buffer, platoon && Cvar_VariableValue("sv_matchmode") ?
		"0" : Cvar_VariableString("fraglimit"),
		sizeof(s_fraglimit_field.buffer));
	s_fraglimit_field.cursor = strlen(s_fraglimit_field.buffer);
	for (int mode = MATCH_HILL; mode < MATCH_COUNT; ++mode)
	{
		menufield_s *limit = &s_mode_limits[mode];
		qboolean points = mode == MATCH_HILL || mode == MATCH_ZOMBIES;
		*limit = s_fraglimit_field;
		limit->generic.name = points ? "point limit" :
			mode == MATCH_CTF ? "capture limit" : "win limit";
		limit->generic.statusbar = points ? "D-PAD +/-5   0 = NO LIMIT" : "D-PAD +/-1   0 = NO LIMIT";
		Q_strlcpy(limit->buffer, mode == MATCH_HILL ? "100" : mode == MATCH_ZOMBIES ? "25" : "3",
			sizeof(limit->buffer));
		limit->cursor = strlen(limit->buffer);
	}

	s_bot_count_field.generic.type = MTYPE_FIELD;
	s_bot_count_field.generic.name = "bot count";
	s_bot_count_field.generic.flags = QMF_NUMBERSONLY;
	s_bot_count_field.generic.statusbar = "D-PAD +/-1   USES MAX PLAYER SLOTS";
	s_bot_count_field.length = 4;
	s_bot_count_field.visible_length = 3;
	s_bot_count_field.cursor = strlen(s_bot_count_field.buffer);

	s_bot_difficulty_box.generic.type = MTYPE_SPINCONTROL;
	s_bot_difficulty_box.generic.name = "bot difficulty";
	s_bot_difficulty_box.itemnames = bot_difficulties;
	s_bot_difficulty_box.curvalue = 1;
	const char *bot_difficulty = Cvar_VariableString("bot_difficulty");
	for (int i = 0; bot_difficulties[i]; i++)
	{
		if (!Q_stricmp(bot_difficulty, bot_difficulties[i]))
		{
			s_bot_difficulty_box.curvalue = i;
			break;
		}
	}

	s_maxclients_field.generic.type = MTYPE_FIELD;
	s_maxclients_field.generic.name = "max players";
	s_maxclients_field.generic.flags = QMF_NUMBERSONLY;
	s_maxclients_field.generic.statusbar = "LEFT/RIGHT +/-1";
	s_maxclients_field.length = 4;
	s_maxclients_field.visible_length = 3;
	int limit = SV_HostPlayerLimit();
	int slots = (int)Cvar_VariableValue("maxclients");
	if (slots <= 1)
		slots = COOP_MAX_PLAYERS;
	int dm_slots = limit < MAX_CLIENTS ? limit : Q_min(slots, limit);
	Com_sprintf(s_maxclients_field.buffer, sizeof(s_maxclients_field.buffer), "%d", dm_slots);
	s_maxclients_field.cursor = strlen(s_maxclients_field.buffer);
	s_coop_maxclients_field = s_maxclients_field;
	Com_sprintf(s_coop_maxclients_field.buffer, sizeof(s_coop_maxclients_field.buffer),
		"%d", Q_min(slots, COOP_MAX_PLAYERS));
	s_coop_maxclients_field.cursor = strlen(s_coop_maxclients_field.buffer);

	s_hostname_field.generic.type = MTYPE_FIELD;
	s_hostname_field.generic.name = "server name";
	s_hostname_field.length = MAX_INFO_VALUE;
	s_hostname_field.visible_length = 15; /* "Plastic Platoon" */
	Q_strlcpy(s_hostname_field.buffer, Cvar_VariableString("hostname"),
		sizeof(s_hostname_field.buffer));
	s_hostname_field.cursor = strlen(s_hostname_field.buffer);

	s_startserver_dmoptions_action.generic.type = MTYPE_ACTION;
	s_startserver_dmoptions_action.generic.name = platoon ? " custom rules" : " deathmatch flags";
	s_startserver_dmoptions_action.generic.flags = QMF_LEFT_JUSTIFY;
	s_startserver_dmoptions_action.generic.x = 24 * scale;
	s_startserver_dmoptions_action.generic.callback = DMOptionsFunc;

	s_startserver_start_action.generic.type = MTYPE_ACTION;
	s_startserver_start_action.generic.flags = QMF_LEFT_JUSTIFY;
	s_startserver_start_action.generic.x = 24 * scale;
	s_startserver_start_action.generic.callback = StartServerActionFunc;
	s_coop_continue_action.generic = s_startserver_start_action.generic;
	s_coop_continue_action.generic.name = " continue game";
	s_coop_continue_action.generic.callback = StartServer_ContinueCoop;

	RulesChangeFunc(NULL);
}

static void
StartServer_MenuDraw(void)
{
	s_startserver_menu.title = "MATCH SETTINGS";
	if (M_IsGame(BASEDIRNAME))
	{
		static char profile[48];
		Com_sprintf(profile, sizeof(profile), "Ruleset  %.31s", Cvar_VariableString("sv_ruleset"));
		s_startserver_dmoptions_action.generic.statusbar = profile;
	}
	StartServer_DrawMenu(&s_startserver_menu);
}

static const char *
StartServer_MenuKey(int key)
{
	menufield_s *field = Menu_ItemAtCursor(&s_startserver_menu);
	int direction = Key_GetMenuKey(key);
	qboolean max_players = field == &s_maxclients_field || field == &s_coop_maxclients_field;
	qboolean bot_count = field == &s_bot_count_field;

	if ((Key_GetEventGamepadIndex() >= 0 || key == K_MOUSE1) &&
		(max_players || bot_count || field == &s_timelimit_field || field == &s_fraglimit_field ||
		 field == &s_roundlimit_field || field == &s_hilltime_field ||
		 field == &s_mode_limits[StartServer_Mode()]) &&
		(key == K_MOUSE1 || direction == K_LEFTARROW || direction == K_RIGHTARROW))
	{
		long limit = strtol(field->buffer, NULL, 10);
		int step = max_players || bot_count || field == &s_roundlimit_field ||
			field == &s_mode_limits[MATCH_SURVIVAL] || field == &s_mode_limits[MATCH_CTF] ? 1 : 5;
		int min = max_players ? 2 : 0;
		int cap = SV_HostPlayerLimit();
		int max = max_players ? (StartServer_IsCoop() ? COOP_MAX_PLAYERS : cap) : 999;
		if (bot_count)
		{
			int available = cap - (SS_IsSplitScreenSelected() ? 2 : 1);
			max = Q_min(available, SV_HostBotLimit());
		}

		int delta = key == K_MOUSE1 ? pointer_direction : (direction == K_LEFTARROW ? -1 : 1);
		limit = Q_clamp(limit, min, max) + delta * step;
		Com_sprintf(field->buffer, sizeof(field->buffer), "%ld", Q_clamp(limit, min, max));
		field->cursor = strlen(field->buffer);
		return menu_move_sound;
	}

	return Default_MenuKey(&s_startserver_menu, key);
}

static void
M_Menu_StartServer_f(void)
{
	StartServer_MenuInit();
	s_startserver_menu.draw = StartServer_MenuDraw;
	s_startserver_menu.key  = StartServer_MenuKey;

	M_PushMenu(&s_startserver_menu);
}

/*
 * DMOPTIONS BOOK MENU
 */

static char dmoptions_statusbar[128];

static menuframework_s s_dmoptions_menu;

static menulist_s s_friendlyfire_box;
static menulist_s s_falls_box;
static menulist_s s_weapons_stay_box;
static menulist_s s_instant_powerups_box;
static menulist_s s_powerups_box;
static menulist_s s_health_box;
static menulist_s s_spawn_farthest_box;
static menulist_s s_teamplay_box;
static menulist_s s_samelevel_box;
static menulist_s s_force_respawn_box;
static menulist_s s_armor_box;
static menulist_s s_allow_exit_box;
static menulist_s s_infinite_ammo_box;
static menulist_s s_fixed_fov_box;
static menulist_s s_quad_drop_box;
static menulist_s s_no_mines_box;
static menulist_s s_no_nukes_box;
static menulist_s s_stack_double_box;
static menulist_s s_no_spheres_box;

static void
DMFlagCallback(void *self)
{
	const menulist_s *f = (menulist_s *)self;
	int flags;
	int bit = 0;

	flags = Cvar_VariableValue("dmflags");

	if (f == &s_friendlyfire_box)
	{
		if (f->curvalue)
		{
			flags &= ~DF_NO_FRIENDLY_FIRE;
		}

		else
		{
			flags |= DF_NO_FRIENDLY_FIRE;
		}

		goto setvalue;
	}
	else if (f == &s_falls_box)
	{
		if (f->curvalue)
		{
			flags &= ~DF_NO_FALLING;
		}

		else
		{
			flags |= DF_NO_FALLING;
		}

		goto setvalue;
	}
	else if (f == &s_weapons_stay_box)
	{
		bit = DF_WEAPONS_STAY;
	}
	else if (f == &s_instant_powerups_box)
	{
		bit = DF_INSTANT_ITEMS;
	}
	else if (f == &s_allow_exit_box)
	{
		bit = DF_ALLOW_EXIT;
	}
	else if (f == &s_powerups_box)
	{
		if (f->curvalue)
		{
			flags &= ~DF_NO_ITEMS;
		}

		else
		{
			flags |= DF_NO_ITEMS;
		}

		goto setvalue;
	}
	else if (f == &s_health_box)
	{
		if (f->curvalue)
		{
			flags &= ~DF_NO_HEALTH;
		}

		else
		{
			flags |= DF_NO_HEALTH;
		}

		goto setvalue;
	}
	else if (f == &s_spawn_farthest_box)
	{
		bit = DF_SPAWN_FARTHEST;
	}
	else if (f == &s_teamplay_box)
	{
		if (f->curvalue == 1)
		{
			flags |= DF_SKINTEAMS;
			flags &= ~DF_MODELTEAMS;
		}
		else if (f->curvalue == 2)
		{
			flags |= DF_MODELTEAMS;
			flags &= ~DF_SKINTEAMS;
		}
		else
		{
			flags &= ~(DF_MODELTEAMS | DF_SKINTEAMS);
		}

		goto setvalue;
	}
	else if (f == &s_samelevel_box)
	{
		bit = DF_SAME_LEVEL;
	}
	else if (f == &s_force_respawn_box)
	{
		bit = DF_FORCE_RESPAWN;
	}
	else if (f == &s_armor_box)
	{
		if (f->curvalue)
		{
			flags &= ~DF_NO_ARMOR;
		}

		else
		{
			flags |= DF_NO_ARMOR;
		}

		goto setvalue;
	}
	else if (f == &s_infinite_ammo_box)
	{
		bit = DF_INFINITE_AMMO;
	}
	else if (f == &s_fixed_fov_box)
	{
		bit = DF_FIXED_FOV;
	}
	else if (f == &s_quad_drop_box)
	{
		bit = DF_QUAD_DROP;
	}
	else if (M_IsGame("rogue"))
	{
		if (f == &s_no_mines_box)
		{
			bit = DF_NO_MINES;
		}
		else if (f == &s_no_nukes_box)
		{
			bit = DF_NO_NUKES;
		}
		else if (f == &s_stack_double_box)
		{
			bit = DF_NO_STACK_DOUBLE;
		}
		else if (f == &s_no_spheres_box)
		{
			bit = DF_NO_SPHERES;
		}
	}
	else if (M_IsGame("ctf"))
	{
		if (f == &s_no_mines_box)
		{
			bit = DF_NO_MINES;			/* Equivalent to DF_CTF_FORCEJOIN in CTF */
		}
		else if (f == &s_no_nukes_box)
		{
			bit = DF_NO_NUKES;			/* Equivalent to DF_CTF_NO_TECH   in CTF */
		}
		else if (f == &s_stack_double_box)
		{
			bit = DF_NO_STACK_DOUBLE;	/* Equivalent to DF_ARMOR_PROTECT in CTF */
		}
	}

	if (f)
	{
		if (f->curvalue == 0)
		{
			flags &= ~bit;
		}

		else
		{
			flags |= bit;
		}
	}

setvalue:
	Cvar_SetValue("dmflags", (float)flags);

	Com_sprintf(dmoptions_statusbar, sizeof(dmoptions_statusbar),
				"dmflags = %d", flags);
}

static void
DMOptions_MenuInit(void)
{
	static const char *yes_no_names[] =
	{
		"no", "yes", 0
	};
	static const char *teamplay_names[] =
	{
		"disabled", "by skin", "by model", 0
	};
	int dmflags = Cvar_VariableValue("dmflags");
	unsigned short int y = 0;

	s_dmoptions_menu.x = (int)(viddef.width * 0.50f);
	s_dmoptions_menu.nitems = 0;

	s_falls_box.generic.type = MTYPE_SPINCONTROL;
	s_falls_box.generic.x = 0;
	s_falls_box.generic.y = y;
	s_falls_box.generic.name = "falling damage";
	s_falls_box.generic.callback = DMFlagCallback;
	s_falls_box.itemnames = yes_no_names;
	s_falls_box.curvalue = (dmflags & DF_NO_FALLING) == 0;

	s_weapons_stay_box.generic.type = MTYPE_SPINCONTROL;
	s_weapons_stay_box.generic.x = 0;
	s_weapons_stay_box.generic.y = y += 10;
	s_weapons_stay_box.generic.name = "weapons stay";
	s_weapons_stay_box.generic.callback = DMFlagCallback;
	s_weapons_stay_box.itemnames = yes_no_names;
	s_weapons_stay_box.curvalue = (dmflags & DF_WEAPONS_STAY) != 0;

	s_instant_powerups_box.generic.type = MTYPE_SPINCONTROL;
	s_instant_powerups_box.generic.x = 0;
	s_instant_powerups_box.generic.y = y += 10;
	s_instant_powerups_box.generic.name = "instant powerups";
	s_instant_powerups_box.generic.callback = DMFlagCallback;
	s_instant_powerups_box.itemnames = yes_no_names;
	s_instant_powerups_box.curvalue = (dmflags & DF_INSTANT_ITEMS) != 0;

	s_powerups_box.generic.type = MTYPE_SPINCONTROL;
	s_powerups_box.generic.x = 0;
	s_powerups_box.generic.y = y += 10;
	s_powerups_box.generic.name = "allow powerups";
	s_powerups_box.generic.callback = DMFlagCallback;
	s_powerups_box.itemnames = yes_no_names;
	s_powerups_box.curvalue = (dmflags & DF_NO_ITEMS) == 0;

	s_health_box.generic.type = MTYPE_SPINCONTROL;
	s_health_box.generic.x = 0;
	s_health_box.generic.y = y += 10;
	s_health_box.generic.callback = DMFlagCallback;
	s_health_box.generic.name = "allow health";
	s_health_box.itemnames = yes_no_names;
	s_health_box.curvalue = (dmflags & DF_NO_HEALTH) == 0;

	s_armor_box.generic.type = MTYPE_SPINCONTROL;
	s_armor_box.generic.x = 0;
	s_armor_box.generic.y = y += 10;
	s_armor_box.generic.name = "allow armor";
	s_armor_box.generic.callback = DMFlagCallback;
	s_armor_box.itemnames = yes_no_names;
	s_armor_box.curvalue = (dmflags & DF_NO_ARMOR) == 0;

	s_spawn_farthest_box.generic.type = MTYPE_SPINCONTROL;
	s_spawn_farthest_box.generic.x = 0;
	s_spawn_farthest_box.generic.y = y += 10;
	s_spawn_farthest_box.generic.name = "spawn farthest";
	s_spawn_farthest_box.generic.callback = DMFlagCallback;
	s_spawn_farthest_box.itemnames = yes_no_names;
	s_spawn_farthest_box.curvalue = (dmflags & DF_SPAWN_FARTHEST) != 0;

	s_samelevel_box.generic.type = MTYPE_SPINCONTROL;
	s_samelevel_box.generic.x = 0;
	s_samelevel_box.generic.y = y += 10;
	s_samelevel_box.generic.name = "same map";
	s_samelevel_box.generic.callback = DMFlagCallback;
	s_samelevel_box.itemnames = yes_no_names;
	s_samelevel_box.curvalue = (dmflags & DF_SAME_LEVEL) != 0;

	s_force_respawn_box.generic.type = MTYPE_SPINCONTROL;
	s_force_respawn_box.generic.x = 0;
	s_force_respawn_box.generic.y = y += 10;
	s_force_respawn_box.generic.name = "force respawn";
	s_force_respawn_box.generic.callback = DMFlagCallback;
	s_force_respawn_box.itemnames = yes_no_names;
	s_force_respawn_box.curvalue = (dmflags & DF_FORCE_RESPAWN) != 0;

	if (!M_IsGame("ctf") && !M_IsGame(BASEDIRNAME))
	{
		s_teamplay_box.generic.type = MTYPE_SPINCONTROL;
		s_teamplay_box.generic.x = 0;
		s_teamplay_box.generic.y = y += 10;
		s_teamplay_box.generic.name = "teamplay";
		s_teamplay_box.generic.callback = DMFlagCallback;
		s_teamplay_box.itemnames = teamplay_names;
	}

	s_allow_exit_box.generic.type = MTYPE_SPINCONTROL;
	s_allow_exit_box.generic.x = 0;
	s_allow_exit_box.generic.y = y += 10;
	s_allow_exit_box.generic.name = "allow exit";
	s_allow_exit_box.generic.callback = DMFlagCallback;
	s_allow_exit_box.itemnames = yes_no_names;
	s_allow_exit_box.curvalue = (dmflags & DF_ALLOW_EXIT) != 0;

	s_infinite_ammo_box.generic.type = MTYPE_SPINCONTROL;
	s_infinite_ammo_box.generic.x = 0;
	s_infinite_ammo_box.generic.y = y += 10;
	s_infinite_ammo_box.generic.name = "infinite ammo";
	s_infinite_ammo_box.generic.callback = DMFlagCallback;
	s_infinite_ammo_box.itemnames = yes_no_names;
	s_infinite_ammo_box.curvalue = (dmflags & DF_INFINITE_AMMO) != 0;

	s_fixed_fov_box.generic.type = MTYPE_SPINCONTROL;
	s_fixed_fov_box.generic.x = 0;
	s_fixed_fov_box.generic.y = y += 10;
	s_fixed_fov_box.generic.name = "fixed FOV";
	s_fixed_fov_box.generic.callback = DMFlagCallback;
	s_fixed_fov_box.itemnames = yes_no_names;
	s_fixed_fov_box.curvalue = (dmflags & DF_FIXED_FOV) != 0;

	s_quad_drop_box.generic.type = MTYPE_SPINCONTROL;
	s_quad_drop_box.generic.x = 0;
	s_quad_drop_box.generic.y = y += 10;
	s_quad_drop_box.generic.name = "quad drop";
	s_quad_drop_box.generic.callback = DMFlagCallback;
	s_quad_drop_box.itemnames = yes_no_names;
	s_quad_drop_box.curvalue = (dmflags & DF_QUAD_DROP) != 0;

	if (!M_IsGame("ctf"))
	{
		s_friendlyfire_box.generic.type = MTYPE_SPINCONTROL;
		s_friendlyfire_box.generic.x = 0;
		s_friendlyfire_box.generic.y = y += 10;
		s_friendlyfire_box.generic.name = "friendly fire";
		s_friendlyfire_box.generic.callback = DMFlagCallback;
		s_friendlyfire_box.itemnames = yes_no_names;
		s_friendlyfire_box.curvalue = (dmflags & DF_NO_FRIENDLY_FIRE) == 0;
	}

	if (M_IsGame("rogue"))
	{
		s_no_mines_box.generic.type = MTYPE_SPINCONTROL;
		s_no_mines_box.generic.x = 0;
		s_no_mines_box.generic.y = y += 10;
		s_no_mines_box.generic.name = "remove mines";
		s_no_mines_box.generic.callback = DMFlagCallback;
		s_no_mines_box.itemnames = yes_no_names;
		s_no_mines_box.curvalue = (dmflags & DF_NO_MINES) != 0;

		s_no_nukes_box.generic.type = MTYPE_SPINCONTROL;
		s_no_nukes_box.generic.x = 0;
		s_no_nukes_box.generic.y = y += 10;
		s_no_nukes_box.generic.name = "remove nukes";
		s_no_nukes_box.generic.callback = DMFlagCallback;
		s_no_nukes_box.itemnames = yes_no_names;
		s_no_nukes_box.curvalue = (dmflags & DF_NO_NUKES) != 0;

		s_stack_double_box.generic.type = MTYPE_SPINCONTROL;
		s_stack_double_box.generic.x = 0;
		s_stack_double_box.generic.y = y += 10;
		s_stack_double_box.generic.name = "2x/4x stacking off";
		s_stack_double_box.generic.callback = DMFlagCallback;
		s_stack_double_box.itemnames = yes_no_names;
		s_stack_double_box.curvalue = (dmflags & DF_NO_STACK_DOUBLE) != 0;

		s_no_spheres_box.generic.type = MTYPE_SPINCONTROL;
		s_no_spheres_box.generic.x = 0;
		s_no_spheres_box.generic.y = y += 10;
		s_no_spheres_box.generic.name = "remove spheres";
		s_no_spheres_box.generic.callback = DMFlagCallback;
		s_no_spheres_box.itemnames = yes_no_names;
		s_no_spheres_box.curvalue = (dmflags & DF_NO_SPHERES) != 0;
	}
	else if (M_IsGame("ctf"))
	{
		s_no_mines_box.generic.type = MTYPE_SPINCONTROL;
		s_no_mines_box.generic.x = 0;
		s_no_mines_box.generic.y = y += 10;
		s_no_mines_box.generic.name = "force join";
		s_no_mines_box.generic.callback = DMFlagCallback;
		s_no_mines_box.itemnames = yes_no_names;
		s_no_mines_box.curvalue = (dmflags & DF_NO_MINES) != 0;

		s_stack_double_box.generic.type = MTYPE_SPINCONTROL;
		s_stack_double_box.generic.x = 0;
		s_stack_double_box.generic.y = y += 10;
		s_stack_double_box.generic.name = "armor protect";
		s_stack_double_box.generic.callback = DMFlagCallback;
		s_stack_double_box.itemnames = yes_no_names;
		s_stack_double_box.curvalue = (dmflags & DF_NO_STACK_DOUBLE) != 0;

		s_no_nukes_box.generic.type = MTYPE_SPINCONTROL;
		s_no_nukes_box.generic.x = 0;
		s_no_nukes_box.generic.y = y += 10;
		s_no_nukes_box.generic.name = "techs off";
		s_no_nukes_box.generic.callback = DMFlagCallback;
		s_no_nukes_box.itemnames = yes_no_names;
		s_no_nukes_box.curvalue = (dmflags & DF_NO_NUKES) != 0;
	}

	Menu_AddItem(&s_dmoptions_menu, &s_falls_box);
	Menu_AddItem(&s_dmoptions_menu, &s_weapons_stay_box);
	if (!M_IsGame(BASEDIRNAME))
	{
		Menu_AddItem(&s_dmoptions_menu, &s_instant_powerups_box);
		Menu_AddItem(&s_dmoptions_menu, &s_powerups_box);
	}
	Menu_AddItem(&s_dmoptions_menu, &s_health_box);
	Menu_AddItem(&s_dmoptions_menu, &s_armor_box);
	Menu_AddItem(&s_dmoptions_menu, &s_spawn_farthest_box);
	Menu_AddItem(&s_dmoptions_menu, &s_samelevel_box);
	Menu_AddItem(&s_dmoptions_menu, &s_force_respawn_box);

	if (!M_IsGame("ctf") && !M_IsGame(BASEDIRNAME))
	{
		Menu_AddItem(&s_dmoptions_menu, &s_teamplay_box);
	}

	Menu_AddItem(&s_dmoptions_menu, &s_allow_exit_box);
	Menu_AddItem(&s_dmoptions_menu, &s_infinite_ammo_box);
	Menu_AddItem(&s_dmoptions_menu, &s_fixed_fov_box);
	if (!M_IsGame(BASEDIRNAME))
		Menu_AddItem(&s_dmoptions_menu, &s_quad_drop_box);

	if (!M_IsGame("ctf"))
	{
		Menu_AddItem(&s_dmoptions_menu, &s_friendlyfire_box);
	}

	if (M_IsGame("rogue"))
	{
		Menu_AddItem(&s_dmoptions_menu, &s_no_mines_box);
		Menu_AddItem(&s_dmoptions_menu, &s_no_nukes_box);
		Menu_AddItem(&s_dmoptions_menu, &s_stack_double_box);
		Menu_AddItem(&s_dmoptions_menu, &s_no_spheres_box);
	}
	else if (M_IsGame("ctf"))
	{
		Menu_AddItem(&s_dmoptions_menu, &s_no_mines_box);
		Menu_AddItem(&s_dmoptions_menu, &s_stack_double_box);
		Menu_AddItem(&s_dmoptions_menu, &s_no_nukes_box);
	}

	Menu_Center(&s_dmoptions_menu);

	/* set the original dmflags statusbar */
	DMFlagCallback(0);
	Menu_SetStatusBar(&s_dmoptions_menu, dmoptions_statusbar);
}

static void
DMOptions_MenuDraw(void)
{
	s_dmoptions_menu.title = "MATCH RULES";
	Menu_Draw(&s_dmoptions_menu);
}

static const char *
DMOptions_MenuKey(int key)
{
	return Default_MenuKey(&s_dmoptions_menu, key);
}

static void
M_Menu_DMOptions_f(void)
{
	DMOptions_MenuInit();
	s_dmoptions_menu.draw = DMOptions_MenuDraw;
	s_dmoptions_menu.key  = DMOptions_MenuKey;

	M_PushMenu(&s_dmoptions_menu);
}

/*
 * DOWNLOADOPTIONS BOOK MENU
 */

static menuframework_s s_downloadoptions_menu;

static menuseparator_s s_download_title;
static menulist_s s_allow_download_box;

#ifdef USE_CURL
static menulist_s s_allow_download_http_box;
#endif

static menulist_s s_allow_download_maps_box;
static menulist_s s_allow_download_models_box;
static menulist_s s_allow_download_players_box;
static menulist_s s_allow_download_sounds_box;

static void
DownloadCallback(void *self)
{
	const menulist_s *f = (menulist_s *)self;

	if (f == &s_allow_download_box)
	{
		Cvar_SetValue("allow_download", (float)f->curvalue);
	}
#ifdef USE_CURL
	else if (f == &s_allow_download_http_box)
	{
		Cvar_SetValue("cl_http_downloads", f->curvalue);
	}
#endif
	else if (f == &s_allow_download_maps_box)
	{
		Cvar_SetValue("allow_download_maps", (float)f->curvalue);
	}
	else if (f == &s_allow_download_models_box)
	{
		Cvar_SetValue("allow_download_models", (float)f->curvalue);
	}
	else if (f == &s_allow_download_players_box)
	{
		Cvar_SetValue("allow_download_players", (float)f->curvalue);
	}
	else if (f == &s_allow_download_sounds_box)
	{
		Cvar_SetValue("allow_download_sounds", (float)f->curvalue);
	}
}

static void
DownloadOptions_MenuInit(void)
{
	static const char *yes_no_names[] =
	{
		"no", "yes", 0
	};
	unsigned short int y = 0;
	float scale = SCR_GetMenuScale();

	s_downloadoptions_menu.x = (int)(viddef.width * 0.50f);
	s_downloadoptions_menu.nitems = 0;

	s_download_title.generic.type = MTYPE_SEPARATOR;
	s_download_title.generic.name = "Download Options";
	s_download_title.generic.x = 48 * scale;
	s_download_title.generic.y = y;

	s_allow_download_box.generic.type = MTYPE_SPINCONTROL;
	s_allow_download_box.generic.x = 0;
	s_allow_download_box.generic.y = y += 20;
	s_allow_download_box.generic.name = "allow downloading";
	s_allow_download_box.generic.callback = DownloadCallback;
	s_allow_download_box.itemnames = yes_no_names;
	s_allow_download_box.curvalue = (Cvar_VariableValue("allow_download") != 0);

#ifdef USE_CURL
	s_allow_download_http_box.generic.type = MTYPE_SPINCONTROL;
	s_allow_download_http_box.generic.x	= 0;
	s_allow_download_http_box.generic.y	= y += 20;
	s_allow_download_http_box.generic.name	= "http downloading";
	s_allow_download_http_box.generic.callback = DownloadCallback;
	s_allow_download_http_box.itemnames = yes_no_names;
	s_allow_download_http_box.curvalue = (Cvar_VariableValue("cl_http_downloads") != 0);
#else
	y += 10;
#endif

	s_allow_download_maps_box.generic.type = MTYPE_SPINCONTROL;
	s_allow_download_maps_box.generic.x = 0;
	s_allow_download_maps_box.generic.y = y += 10;
	s_allow_download_maps_box.generic.name = "maps";
	s_allow_download_maps_box.generic.callback = DownloadCallback;
	s_allow_download_maps_box.itemnames = yes_no_names;
	s_allow_download_maps_box.curvalue =
		(Cvar_VariableValue("allow_download_maps") != 0);

	s_allow_download_players_box.generic.type = MTYPE_SPINCONTROL;
	s_allow_download_players_box.generic.x = 0;
	s_allow_download_players_box.generic.y = y += 10;
	s_allow_download_players_box.generic.name = "player models/skins";
	s_allow_download_players_box.generic.callback = DownloadCallback;
	s_allow_download_players_box.itemnames = yes_no_names;
	s_allow_download_players_box.curvalue =
		(Cvar_VariableValue("allow_download_players") != 0);

	s_allow_download_models_box.generic.type = MTYPE_SPINCONTROL;
	s_allow_download_models_box.generic.x = 0;
	s_allow_download_models_box.generic.y = y += 10;
	s_allow_download_models_box.generic.name = "models";
	s_allow_download_models_box.generic.callback = DownloadCallback;
	s_allow_download_models_box.itemnames = yes_no_names;
	s_allow_download_models_box.curvalue =
		(Cvar_VariableValue("allow_download_models") != 0);

	s_allow_download_sounds_box.generic.type = MTYPE_SPINCONTROL;
	s_allow_download_sounds_box.generic.x = 0;
	s_allow_download_sounds_box.generic.y = y += 10;
	s_allow_download_sounds_box.generic.name = "sounds";
	s_allow_download_sounds_box.generic.callback = DownloadCallback;
	s_allow_download_sounds_box.itemnames = yes_no_names;
	s_allow_download_sounds_box.curvalue =
		(Cvar_VariableValue("allow_download_sounds") != 0);

	Menu_AddItem(&s_downloadoptions_menu, &s_download_title);
	Menu_AddItem(&s_downloadoptions_menu, &s_allow_download_box);

#ifdef USE_CURL
	Menu_AddItem(&s_downloadoptions_menu, &s_allow_download_http_box);
#endif

	Menu_AddItem(&s_downloadoptions_menu, &s_allow_download_maps_box);
	Menu_AddItem(&s_downloadoptions_menu, &s_allow_download_players_box);
	Menu_AddItem(&s_downloadoptions_menu, &s_allow_download_models_box);
	Menu_AddItem(&s_downloadoptions_menu, &s_allow_download_sounds_box);

	Menu_Center(&s_downloadoptions_menu);

	/* skip over title */
	if (s_downloadoptions_menu.cursor == 0)
	{
		s_downloadoptions_menu.cursor = 1;
	}
}

static void
DownloadOptions_MenuDraw(void)
{
	s_downloadoptions_menu.title = "DOWNLOADS";
	Menu_Draw(&s_downloadoptions_menu);
}

static const char *
DownloadOptions_MenuKey(int key)
{
	return Default_MenuKey(&s_downloadoptions_menu, key);
}

static void
M_Menu_DownloadOptions_f(void)
{
	DownloadOptions_MenuInit();
	s_downloadoptions_menu.draw = DownloadOptions_MenuDraw;
	s_downloadoptions_menu.key  = DownloadOptions_MenuKey;

	M_PushMenu(&s_downloadoptions_menu);
}

/*
 * ADDRESS BOOK MENU
 */

#define NUM_ADDRESSBOOK_ENTRIES 9

static menuframework_s s_addressbook_menu;
static menufield_s s_addressbook_fields[NUM_ADDRESSBOOK_ENTRIES];
static const char *s_addressbook_labels[NUM_ADDRESSBOOK_ENTRIES] = {
	"Server 1", "Server 2", "Server 3", "Server 4", "Server 5",
	"Server 6", "Server 7", "Server 8", "Server 9"
};

static void
AddressBook_SaveField(const menufield_s *field)
{
	char name[20];
	Com_sprintf(name, sizeof(name), "adr%d", field->generic.localdata[0]);
	Cvar_Set(name, field->buffer);
}

#include "address_keyboard.inc"

static void
Play_PromptPassword(void)
{
	Keyboard_Open("Password", "", 32, KB_TEXT, true, Play_PasswordGiven);
	if (!Keyboard_Wanted(0))
	{
		/* Typed on real keys, so Enter has to mean done. */
		keyboard.cursor = KB_ACTION_ROW * KB_COLS + KB_SAVE * Keyboard_Span(KB_ACTION_ROW);
	}
}

#include "rules_editor.inc"

static void
AddressBook_MenuInit(void)
{
	int i;
	float scale = SCR_GetMenuScale();

	s_addressbook_menu.x = viddef.width / 2 - (142 * scale);
	s_addressbook_menu.y = viddef.height / (2 * scale) - 58;
	s_addressbook_menu.nitems = 0;
	Menu_SetStatusBar(&s_addressbook_menu, "Select to open keyboard");

	for (i = 0; i < NUM_ADDRESSBOOK_ENTRIES; i++)
	{
		menufield_s *f;
		const cvar_t *adr;
		char buffer[20];

		Com_sprintf(buffer, sizeof(buffer), "adr%d", i);

		adr = Cvar_Get(buffer, "", CVAR_ARCHIVE);

		f = &s_addressbook_fields[i];

		f->generic.type = MTYPE_FIELD;
		f->generic.name = Menu_IsCompact() ? s_addressbook_labels[i] : NULL;
		f->generic.callback = Keyboard_Field;
		f->generic.x = 0;
		f->generic.y = i * 18 + 0;
		f->generic.localdata[0] = i;

		f->length = 60;
		f->visible_length = 30;

		Q_strlcpy(f->buffer, adr->string, f->length);
		f->cursor = strlen(f->buffer);

		Menu_AddItem(&s_addressbook_menu, f);
	}
}

static const char *
AddressBook_MenuKey(int key)
{
	/* Direct typing in the list also saves on a controller's Back button. */
	if (Key_GetMenuKey(key) == K_ESCAPE)
	{
		for (int index = 0; index < NUM_ADDRESSBOOK_ENTRIES; index++)
		{
			AddressBook_SaveField(&s_addressbook_fields[index]);
		}
	}

	return Default_MenuKey(&s_addressbook_menu, key);
}

static void
AddressBook_MenuDraw(void)
{
	M_Banner("m_banner_addressbook");
	s_addressbook_menu.title = "SERVER ADDRESSES";
	Menu_Draw(&s_addressbook_menu);
}

static void
M_Menu_AddressBook_f(void)
{
	AddressBook_MenuInit();
	s_addressbook_menu.draw = AddressBook_MenuDraw;
	s_addressbook_menu.key  = AddressBook_MenuKey;

	M_PushMenu(&s_addressbook_menu);
}

/*
 * PLAYER CONFIG MENU
 */

static menuframework_s s_player_config_menu;
static menufield_s s_player_name_field;
static menubitmap_s s_player_icon_bitmap;
static menulist_s s_player_model_box;
static menulist_s s_player_skin_box;
static menulist_s s_player_team_box;
static menulist_s s_player_voice_box;
static menuaction_s s_player_preview_voice;
static const char *voice_names[] = { "Auto", "Bright", "Gravelly", "Sharp", "Nasal", NULL };

static void
PreviewVoice(int choice, int playernum)
{
	static int next_take[PP_SOLDIER_VOICES];
	int bank = PP_SoldierVoiceIndex(choice, Q_max(0, playernum));
	char path[MAX_QPATH];
	Com_sprintf(path, sizeof(path), "voices/soldier_%02d_%02d.wav",
		bank + 1, 1 + next_take[bank]);
	next_take[bank] = (next_take[bank] + 1) % 4;
	S_StartLocalSound(path);
}

static void
PlayerConfig_PreviewVoice(void *unused)
{
	PreviewVoice(s_player_voice_box.curvalue, cls.state == ca_active ? cl.playernum : 0);
}

static menulist_s s_player_rate_box;
static menuseparator_s s_player_skin_title;
static menuseparator_s s_player_model_title;
static menuseparator_s s_player_rate_title;
static menuaction_s s_player_download_action;

#define MAX_PLAYERMODELS 1024

typedef struct _strlist
{
	char** data;
	int num;
} strlist_t;

// player model info
static strlist_t s_skinnames[MAX_PLAYERMODELS];
static strlist_t s_modelname;
static strlist_t s_directory;

static int rate_tbl[] = {2500, 3200, 5000, 10000, 25000, 0};
static const char *rate_names[] = {"28.8 Modem", "33.6 Modem", "Single ISDN",
								   "Dual ISDN/Cable", "T1/LAN", "Custom", 0 };

static void
DownloadOptionsFunc(void *self)
{
	M_Menu_DownloadOptions_f();
}

static void
RateCallback(void *unused)
{
	if (s_player_rate_box.curvalue != ARRLEN(rate_tbl) - 1)
	{
		Cvar_SetValue("rate", (float)rate_tbl[s_player_rate_box.curvalue]);
	}
}

static void
ModelCallback(void *unused)
{
	s_player_skin_box.itemnames = (const char **)s_skinnames[s_player_model_box.curvalue].data;
	s_player_skin_box.curvalue = 0;
}

// returns true if icon .pcx exists for skin .pcx
static qboolean
IconOfSkinExists(const char* skin, char** pcxfiles, int npcxfiles,
	const char *ext)
{
	int i;
	char scratch[1024];

	Q_strlcpy(scratch, skin, sizeof(scratch));
	*strrchr(scratch, '.') = 0;
	Q_strlcat(scratch, "_i.", sizeof(scratch));
	Q_strlcat(scratch, ext, sizeof(scratch));

	for (i = 0; i < npcxfiles; i++)
	{
		if (strcmp(pcxfiles[i], scratch) == 0)
		{
			return true;
		}
	}

	return false;
}

// strip file extension
static void
StripExtension(char* path)
{
	size_t length;

	length = strlen(path) - 1;

	while (length > 0 && path[length] != '.')
	{
		length--;

		if (path[length] == '/')
		{
			return;         // no extension
		}
	}

	if (length)
	{
		path[length] = 0;
	}
}

// returns true if file is in path
static qboolean
ContainsFile(char* path, char* file)
{
	int handle = 0;
	qboolean result = false;

	if (path != 0 && file != 0)
	{
		char pathname[MAX_QPATH];
		int length = 0;

		Com_sprintf(pathname, MAX_QPATH, "%s/%s", path, file);

		length = FS_FOpenFile(pathname, &handle, false);

		// verify the existence of file
		if (handle != 0 && length != 0)
		{
			FS_FCloseFile(handle);
			result = true;
		}
	}

	return result;
}

// replace characters in string
static void
ReplaceCharacters(char* s, char r, char c)
{
	char* p = s;

	if (p == 0)
	{
		return;
	}

	while (*p != 0)
	{
		if (*p == r)
		{
			*p = c;
		}

		p++;
	}
}

// qsort directory name compare function
static int
dircmp_func(const void* _a, const void* _b)
{
	const char* a = strrchr(*(const char**)_a, '/') + 1;
	const char* b = strrchr(*(const char**)_b, '/') + 1;

	// sort by the project soldier, female, then other models alphabetically
	if (strcmp(a, "soldier") == 0)
	{
		return -1;
	}
	else if (strcmp(b, "soldier") == 0)
	{
		return 1;
	}

	if (strcmp(a, "female") == 0)
	{
		return -1;
	}
	else if (strcmp(b, "female") == 0)
	{
		return 1;
	}

	return strcmp(a, b);
}

// frees all player model info
static void
PlayerModelFree()
{
	char* s = NULL;

	// there should be no valid skin names if there is no valid model
	if (s_modelname.num != 0)
	{
		while (s_modelname.num-- > 0)
		{
			// skins
			while (s_skinnames[s_modelname.num].num-- > 0)
			{
				s = s_skinnames[s_modelname.num].data[s_skinnames[s_modelname.num].num];
				if (s != NULL)
				{
					free(s);
				}
			}

			s = (char*)s_skinnames[s_modelname.num].data;

			if (s != NULL)
			{
				free(s);
			}

			s_skinnames[s_modelname.num].data = 0;
			s_skinnames[s_modelname.num].num = 0;

			// models
			s = s_modelname.data[s_modelname.num];
			if (s != NULL)
			{
				free(s);
			}
		}
	}

	s = (char*)s_modelname.data;
	if (s != NULL)
	{
		free(s);
	}

	s_modelname.data = 0;
	s_modelname.num = 0;

	// directories
	while (s_directory.num-- > 0)
	{
		s = s_directory.data[s_directory.num];
		if (s != NULL)
		{
			free(s);
		}
	}

	s = (char*)s_directory.data;
	if (s != NULL)
	{
		free(s);
	}

	s_directory.data = 0;
	s_directory.num = 0;
}

// list all player model directories.
// directory names are stored players/<modelname>.
// directory number never exceeds MAX_PLAYERMODELS
static qboolean
PlayerDirectoryList(void)
{
	const char* findname = "players/*";
	char** list = NULL;
	int num = 0, dirnum = 0;
	size_t listoff = strlen(findname);

	/* get a list of "players" subdirectories or files */
	if ((list = FS_ListFiles2(findname, &num, 0, 0)) == NULL)
	{
		return false;
	}

	if (num > MAX_PLAYERMODELS)
	{
		Com_Printf("Too many player models (%d)!\n", num);
		num = MAX_PLAYERMODELS - 1;
	}

	// malloc directories
	char** data = (char**)calloc(num, sizeof(char*));
	YQ2_COM_CHECK_OOM(data, "calloc()", num * sizeof(char*))
	if (!data)
	{
		/* unaware about YQ2_ATTR_NORETURN_FUNCPTR? */
		return false;
	}

	s_directory.data = data;

	for (int i = 0; i < num; ++i)
	{
		char dirname[MAX_QPATH];
		const char *dirsize;
		int j;

		// last element of FS_FileList maybe null
		if (list[i] == 0)
		{
			break;
		}

		ReplaceCharacters(list[i], '\\', '/');

		/*
		 * search slash after "players/" and use only directory name
		 * pak search does not return directory names, only files in
		 * directories
		 */
		dirsize = strchr(list[i] + listoff, '/');
		if (dirsize)
		{
			int dirnamelen = 0;

			dirnamelen = dirsize - list[i];
			memcpy(dirname, list[i], dirnamelen);
			dirname[dirnamelen] = 0;
		}
		else
		{
			Q_strlcpy(dirname, list[i], sizeof(dirname));
		}

		for (j = 0; j < dirnum; j++)
		{
			if (!strcmp(dirname, data[j]))
			{
				break;
			}
		}

		if (j == dirnum)
		{
			char* s = (char*)malloc(MAX_QPATH);

			YQ2_COM_CHECK_OOM(s, "malloc()", MAX_QPATH * sizeof(char))

			Q_strlcpy(s, dirname, MAX_QPATH);
			data[dirnum] = s;
			dirnum ++;
		}
	}

	s_directory.num = dirnum;

	// free file list
	FS_FreeList(list, num);

	/* sort them male, female, alphabetical */
	if (s_directory.num > 2)
	{
		qsort(s_directory.data, s_directory.num - 1, sizeof(char*), dircmp_func);
	}

	return true;
}

static char**
HasSkinInDir(const char *dirname, const char *ext, int *num)
{
	char findname[MAX_QPATH];

	snprintf(findname, sizeof(findname), "%s/*.%s", dirname, ext);

	return FS_ListFiles2(findname, num, 0, 0);
}

static char**
HasSkinsInDir(const char *dirname, int *num)
{
	char **list_png, **list_pcx;
	char **curr = NULL, **list = NULL;
	int num_png, num_pcx;
	size_t dirname_size;

	*num = 0;
	/* dir name size plus one for skip slash */
	dirname_size = strlen(dirname) + 1;

	list_png = HasSkinInDir(dirname, "png", &num_png);
	if (list_png)
	{
		*num += num_png - 1;
	}

	list_pcx = HasSkinInDir(dirname, "pcx", &num_pcx);
	if (list_pcx)
	{
		*num += num_pcx - 1;
	}

	if (*num)
	{
		curr = list = malloc(sizeof(char *) * (*num + 1));
		YQ2_COM_CHECK_OOM(list, "malloc()", (size_t)sizeof(char *) * (*num + 1))
		if (!list)
		{
			/* unaware about YQ2_ATTR_NORETURN_FUNCPTR? */
			return false;
		}

		if (list_png && num_png)
		{
			int j;

			for (j = 0; j < num_png; j ++)
			{
				if (list_png[j])
				{
					if (!strchr(list_png[j] + dirname_size, '/'))
					{
						*curr = list_png[j];
						curr++;
					}
					else
					{
						/* unused in final response */
						free(list_png[j]);
					}
				}
			}
		}

		if (list_pcx && num_pcx)
		{
			int j;

			for (j = 0; j < num_pcx; j ++)
			{
				if (list_pcx[j])
				{
					if (!strchr(list_pcx[j] + dirname_size, '/'))
					{
						*curr = list_pcx[j];
						curr++;
					}
					else
					{
						/* unused in final response */
						free(list_pcx[j]);
					}
				}
			}
		}

		*curr = NULL;
		curr++;
		*num = curr - list;
	}

	if (list_png)
	{
		free(list_png);
	}

	if (list_pcx)
	{
		free(list_pcx);
	}

	return list;
}

/*
 * list all valid player models.
 * call PlayerDirectoryList first.
 * model names is always allocated MAX_PLAYERMODELS
 */
static qboolean
PlayerModelList(void)
{
	char** list = NULL;
	char** data = NULL;
	int i;
	int num = 0;
	int mdl = 0;
	qboolean result = true;

	// malloc models
	data = (char**)calloc(MAX_PLAYERMODELS, sizeof(char*));
	YQ2_COM_CHECK_OOM(data, "calloc()", MAX_PLAYERMODELS * sizeof(char*))
	if (!data)
	{
		/* unaware about YQ2_ATTR_NORETURN_FUNCPTR? */
		return false;
	}

	s_modelname.data = data;
	s_modelname.num = 0;

	/* verify the existence of at least one pcx skin */
	for (i = 0; i < s_directory.num; ++i)
	{
		char* s = NULL;
		char* t = NULL;
		int l;

		if (s_directory.data[i] == 0)
		{
			continue;
		}

		/* contains triangle .md2 model */
		s = s_directory.data[i];

		if (ContainsFile(s, "tris.md2") == false)
		{
			/* invalid player model */
			continue;
		}

		list = HasSkinsInDir(s_directory.data[i], &num);
		/* get a list of pcx files */
		if (!num || !list)
		{
			continue;
		}

		/* count valid skins, which consist of a skin with a matching "_i" icon */
		s_skinnames[mdl].num = 0;

		for (int j = 0; j < num; j++)
		{
			/* last element of FS_FileList maybe null */
			if (list[j] == 0)
			{
				break;
			}

			if (!strstr(list[j], "_i.png") ||
				!strstr(list[j], "_i.pcx"))
			{
				if (IconOfSkinExists(list[j], list, num - 1, "png") ||
					IconOfSkinExists(list[j], list, num - 1, "pcx"))
				{
					s_skinnames[mdl].num++;
				}
			}
		}

		if (s_skinnames[mdl].num == 0)
		{
			FS_FreeList(list, num);

			continue;
		}

		/* malloc skinnames */
		data = (char**)malloc((s_skinnames[mdl].num + 1) * sizeof(char*));
		YQ2_COM_CHECK_OOM(data, "malloc()", (s_skinnames[mdl].num + 1) * sizeof(char*))
		if (!data)
		{
			/* unaware about YQ2_ATTR_NORETURN_FUNCPTR? */
			return false;
		}

		memset(data, 0, (s_skinnames[mdl].num + 1) * sizeof(char*));

		s_skinnames[mdl].data = data;
		s_skinnames[mdl].num = 0;

		/* duplicate strings */
		for (int k = 0; k < num; ++k)
		{
			/* last element of FS_FileList maybe null */
			if (list[k] == 0)
			{
				break;
			}

			if (!strstr(list[k], "_i.png") ||
				!strstr(list[k], "_i.pcx"))
			{
				if (IconOfSkinExists(list[k], list, num - 1, "png") ||
					IconOfSkinExists(list[k], list, num - 1, "pcx"))
				{
					ReplaceCharacters(list[k], '\\', '/');

					t = strrchr(list[k], '/');

					l = strlen(t) + 1;
					s = (char*)malloc(l);

					YQ2_COM_CHECK_OOM(s, "malloc()", l * sizeof(char))
					if (!s)
					{
						/* unaware about YQ2_ATTR_NORETURN_FUNCPTR? */
						return false;
					}

					StripExtension(t);
					Q_strlcpy(s, t + 1, l);

					data[s_skinnames[mdl].num++] = s;
				}
			}
		}

		/* sort skin names alphabetically */
		qsort(s_skinnames[mdl].data, s_skinnames[mdl].num, sizeof(char*), Q_sort_stricmp);

		/* at this point we have a valid player model */
		t = strrchr(s_directory.data[i], '/');
		l = strlen(t) + 1;
		s = (char*)malloc(l);

		YQ2_COM_CHECK_OOM(s, "malloc()", l * sizeof(char))
		if (!s)
		{
			/* unaware about YQ2_ATTR_NORETURN_FUNCPTR? */
			return false;
		}

		Q_strlcpy(s, t + 1, l);

		s_modelname.data[s_modelname.num++] = s;
		mdl = s_modelname.num;

		/* free file list */
		FS_FreeList(list, num);
	}

	if (s_modelname.num == 0)
	{
		PlayerModelFree();
		result = false;
	}

	return result;
}

static qboolean
PlayerConfig_ScanDirectories(void)
{
	qboolean result = false;

	// directory names
	result = PlayerDirectoryList();

	if (result == false)
	{
		Com_Printf("No valid player directories found.\n");
	}

	// valid models
	result = PlayerModelList();

	if (result == false)
	{
		Com_Printf("No valid player models found.\n");
	}

	return result;
}

static void
ListModels_f(void)
{
	PlayerConfig_ScanDirectories();

	for (size_t i = 0; i < s_modelname.num; i++)
	{
		for (size_t j = 0; j < s_skinnames[i].num; j++)
		{
			Com_Printf("%s/%s\n", s_modelname.data[i], s_skinnames[i].data[j]);
		}
	}

	PlayerModelFree();
}

static void
PlayerConfig_GetDefaultSelection(int *mdlindex, int *imgindex)
{
	const extern cvar_t *skin;
	char mdlname[MAX_QPATH];
	char imgname[MAX_QPATH];
	int i = 0;

	Q_strlcpy(mdlname, skin->string, sizeof(mdlname));
	ReplaceCharacters(mdlname, '\\', '/' );

	if (strchr(mdlname, '/'))
	{
		Q_strlcpy(imgname, strchr(mdlname, '/') + 1, sizeof(imgname));
		*strchr(mdlname, '/') = 0;
	}
	else
	{
		strcpy(mdlname, "soldier");
		strcpy(imgname, "green");
	}

	/* Keep an invalid saved model selection on the bundled player. */
	for (i = 0; i < s_modelname.num; i++)
	{
		if (Q_stricmp(s_modelname.data[i], "soldier") == 0)
		{
			*mdlindex = i;
			break;
		}
	}

	for (i = 0; i < s_modelname.num; i++)
	{
		if (Q_stricmp(s_modelname.data[i], mdlname) == 0)
		{
			*mdlindex = i;
			break;
		}
	}

	*imgindex = 0;
	for (i = 0; i < s_skinnames[*mdlindex].num; i++)
	{
		if (Q_stricmp(s_skinnames[*mdlindex].data[i], "green") == 0)
		{
			*imgindex = i;
			break;
		}
	}

	for (i = 0; i < s_skinnames[*mdlindex].num; i++)
	{
		const char* names = s_skinnames[*mdlindex].data[i];
		if (Q_stricmp(names, imgname) == 0)
		{
			*imgindex = i;
			break;
		}
	}
}

static qboolean
PlayerConfig_MenuInit(void)
{
	int mdlindex = 0;
	int imgindex = 0;
	int i;
	float scale = SCR_GetMenuScale();

	if (PlayerConfig_ScanDirectories() == false)
	{
		return false;
	}

	PlayerConfig_GetDefaultSelection(&mdlindex, &imgindex);

	s_player_config_menu.x = viddef.width / 2 - 95 * scale;
	s_player_config_menu.y = viddef.height / (2 * scale) - 97;
	s_player_config_menu.nitems = 0;

	s_player_name_field.generic.type = MTYPE_FIELD;
	s_player_name_field.generic.name = "name";
	s_player_name_field.generic.callback = 0;
	s_player_name_field.generic.x = 0;
	s_player_name_field.generic.y = 0;
	s_player_name_field.length = PLAYER_NAME_SIZE;
	s_player_name_field.visible_length = PLAYER_NAME_SIZE;
	Q_strlcpy(s_player_name_field.buffer, PlayerName_Shown(),
		sizeof(s_player_name_field.buffer));
	s_player_name_field.cursor = strlen(s_player_name_field.buffer);

	s_player_icon_bitmap.generic.type = MTYPE_BITMAP;
	s_player_icon_bitmap.generic.flags = QMF_INACTIVE;
	s_player_icon_bitmap.generic.x = ((viddef.width / scale - 95) / 2) - 87;
	s_player_icon_bitmap.generic.y = ((viddef.height / (2 * scale))) - 72;
	s_player_icon_bitmap.generic.name = 0;
	s_player_icon_bitmap.generic.callback = 0;
	s_player_icon_bitmap.focuspic = 0;

	s_player_model_title.generic.type = MTYPE_SEPARATOR;
	s_player_model_title.generic.name = "model";
	s_player_model_title.generic.x = -8 * scale;
	s_player_model_title.generic.y = 60;

	s_player_model_box.generic.type = MTYPE_SPINCONTROL;
	s_player_model_box.generic.x = -56 * scale;
	s_player_model_box.generic.y = 70;
	s_player_model_box.generic.callback = ModelCallback;
	s_player_model_box.generic.name = Menu_IsCompact() ? "Model" : NULL;
	s_player_model_box.generic.cursor_offset = -48;
	s_player_model_box.curvalue = mdlindex;
	s_player_model_box.itemnames = (const char**)s_modelname.data;

	s_player_skin_title.generic.type = MTYPE_SEPARATOR;
	s_player_skin_title.generic.name = "skin";
	s_player_skin_title.generic.x = -16 * scale;
	s_player_skin_title.generic.y = 84;

	s_player_skin_box.generic.type = MTYPE_SPINCONTROL;
	s_player_skin_box.generic.x = -56 * scale;
	s_player_skin_box.generic.y = 94;
	s_player_skin_box.generic.name = Menu_IsCompact() ? "Color / skin" : NULL;
	s_player_skin_box.generic.callback = 0;
	s_player_skin_box.generic.cursor_offset = -48;
	s_player_skin_box.curvalue = imgindex;
	s_player_skin_box.itemnames = (const char **)s_skinnames[mdlindex].data;

	for (i = 0; i < ARRLEN(rate_tbl) - 1; i++)
	{
		if (Cvar_VariableValue("rate") == rate_tbl[i])
		{
			break;
		}
	}

	s_player_rate_title.generic.type = MTYPE_SEPARATOR;
	s_player_rate_title.generic.name = "connect speed";
	s_player_rate_title.generic.x = 56 * scale;
	s_player_rate_title.generic.y = 156;

	s_player_rate_box.generic.type = MTYPE_SPINCONTROL;
	s_player_rate_box.generic.x = -56 * scale;
	s_player_rate_box.generic.y = 166;
	s_player_rate_box.generic.name = Menu_IsCompact() ? "Connection speed" : NULL;
	s_player_rate_box.generic.cursor_offset = -48;
	s_player_rate_box.generic.callback = RateCallback;
	s_player_rate_box.curvalue = i;
	s_player_rate_box.itemnames = rate_names;

	s_player_download_action.generic.type = MTYPE_ACTION;
	s_player_download_action.generic.name = "download options";
	s_player_download_action.generic.flags = QMF_LEFT_JUSTIFY;
	s_player_download_action.generic.x = -24 * scale;
	s_player_download_action.generic.y = 186;
	s_player_download_action.generic.statusbar = NULL;
	s_player_download_action.generic.callback = DownloadOptionsFunc;

	Menu_AddItem(&s_player_config_menu, &s_player_name_field);
	Menu_AddItem(&s_player_config_menu, &s_player_icon_bitmap);
	if (!Menu_IsCompact()) Menu_AddItem(&s_player_config_menu, &s_player_model_title);
	Menu_AddItem(&s_player_config_menu, &s_player_model_box);

	if (s_player_skin_box.itemnames)
	{
		if (!Menu_IsCompact()) Menu_AddItem(&s_player_config_menu, &s_player_skin_title);
		Menu_AddItem(&s_player_config_menu, &s_player_skin_box);
	}
	if (M_IsGame(BASEDIRNAME))
	{
		s_player_team_box.generic.type = MTYPE_SPINCONTROL;
		s_player_team_box.generic.name = "team";
		s_player_team_box.generic.y = 122;
		s_player_team_box.generic.statusbar = "Team matches only";
		s_player_team_box.curvalue = PP_TeamFromColor(Cvar_VariableString("pp_team"));
		s_player_team_box.itemnames = team_names;
		Menu_AddItem(&s_player_config_menu, &s_player_team_box);

		s_player_voice_box.generic.type = MTYPE_SPINCONTROL;
		s_player_voice_box.generic.name = "Voice";
		s_player_voice_box.generic.y = 134;
		s_player_voice_box.generic.statusbar = "Soldier pain sounds. Auto follows your player slot.";
		s_player_voice_box.curvalue = PP_VoiceChoice(Cvar_VariableString("pp_voice"));
		s_player_voice_box.itemnames = voice_names;
		/* The wide page plays each voice as it is chosen. It has no row for that. */
		s_player_voice_box.generic.callback = Menu_IsCompact() ? NULL : PlayerConfig_PreviewVoice;
		Menu_AddItem(&s_player_config_menu, &s_player_voice_box);

		s_player_preview_voice.generic.type = MTYPE_ACTION;
		s_player_preview_voice.generic.name = "Preview voice";
		s_player_preview_voice.generic.flags = QMF_LEFT_JUSTIFY;
		s_player_preview_voice.generic.x = -24 * scale;
		s_player_preview_voice.generic.y = 146;
		s_player_preview_voice.generic.callback = PlayerConfig_PreviewVoice;
		if (Menu_IsCompact()) Menu_AddItem(&s_player_config_menu, &s_player_preview_voice);
	}

	if (!Menu_IsCompact()) Menu_AddItem(&s_player_config_menu, &s_player_rate_title);
	Menu_AddItem(&s_player_config_menu, &s_player_rate_box);
	Menu_AddItem(&s_player_config_menu, &s_player_download_action);
	/* Compact mode and skin availability can change between visits. */
	Menu_AdjustCursor(&s_player_config_menu, 1);

	return true;
}

extern float CalcFov(float fov_x, float w, float h);

/*
 * Model animation
 */
static void
PlayerConfig_AnimateModel(entity_t *entity, int count, int curTime)
{
	const cvar_t *cl_start_frame, *cl_end_frame;
	int startFrame, endFrame;

	cl_start_frame = Cvar_Get("cl_model_preview_start", "84", CVAR_ARCHIVE);
	cl_end_frame = Cvar_Get("cl_model_preview_end", "94", CVAR_ARCHIVE);
	startFrame = cl_start_frame->value;
	endFrame = cl_end_frame->value;

	if (startFrame >= 0 && endFrame > startFrame)
	{
		int i;

		for (i = 0; i < count; i ++)
		{
			/* salute male 84..94 frame */
			entity[i].frame = (curTime / 100) % (endFrame - startFrame) + startFrame;
		}
	}
}

static void
PlayerConfig_LoadPreviewBody(entity_t *body, clientinfo_t *preview,
	const char *model, const char *skin)
{
	char path[MAX_QPATH];
	struct image_s *body_skin;

	Com_sprintf(path, sizeof(path), "players/%s/tris.md2", model);
	body->model = R_RegisterModel(path);
	Com_sprintf(path, sizeof(path), "players/%s/%s.pcx", model, skin);
	body->skin = R_RegisterSkin(path);
	CL_SetClientWeaponColor(preview, skin);
	body_skin = CL_PlayerBodySkin(model, preview);
	if (body_skin)
	{
		body->skin = body_skin;
	}
}

/* The rows on the left. Returns the unit of the page and where the preview goes. */
static float
PlayerConfig_DrawRows(int *px, int *py, int *pwidth, int *pheight)
{
	menuframework_s *menu = &s_player_config_menu;
	const struct { const void *item; const char *name; const char *const *values; int value; } rows[] = {
		{&s_player_name_field, "NAME", NULL, 0},
		{&s_player_model_box, "MODEL", s_player_model_box.itemnames, s_player_model_box.curvalue},
		{&s_player_skin_box, "UNIFORM", s_player_skin_box.itemnames, s_player_skin_box.curvalue},
		{&s_player_team_box, "TEAM", s_player_team_box.itemnames, s_player_team_box.curvalue},
		{&s_player_voice_box, "VOICE", s_player_voice_box.itemnames, s_player_voice_box.curvalue},
		{&s_player_rate_box, "CONNECTION", s_player_rate_box.itemnames, s_player_rate_box.curvalue},
		{&s_player_download_action, "DOWNLOADS", NULL, 0}
	};
	float unit = Page_Unit(448, 212);
	int glyph = (int)(8 * unit), edge = Q_max(1, (int)unit), step = (int)(26 * unit);
	int width = Q_min((int)(410 * unit), viddef.width - 8), wide = width - (int)(144 * unit);
	int x = Page_Left(width), count = 0;

	for (int i = 0; i < menu->nitems; ++i)
	{
		for (int j = 0; j < ARRLEN(rows); ++j)
		{
			count += menu->items[i] == rows[j].item;
		}
	}
	int head = (int)(30 * unit);
	int y = Q_max(2, (viddef.height - head - count * step) / 2);

	Page_Text(x, y, (int)(12 * unit), 12, "YOUR SOLDIER", true);
	Draw_Fill(x, y + (int)(20 * unit), width, edge, PP_UI_BRASS);
	y += head;
	*px = x + width - (int)(136 * unit);
	*py = y;
	*pwidth = (int)(136 * unit);
	*pheight = count * step - 2 * edge;

	for (int i = 0; i < menu->nitems; ++i)
	{
		for (int j = 0; j < ARRLEN(rows); ++j)
		{
			int text = y + (int)(8 * unit), at = x + (int)(114 * unit);
			int columns = (x + wide - at) / glyph - 1;
			qboolean selected = menu->cursor == i;

			if (menu->items[i] != rows[j].item)
			{
				continue;
			}
			Page_Row(menu, i, x, y, wide, step - 2 * edge, 2 * edge);
			Page_Text(x + (int)(10 * unit), text, glyph, 12, rows[j].name, false);
			if (rows[j].item == &s_player_name_field)
			{
				const menufield_s *field = &s_player_name_field;

				Page_Text(at, text, glyph, columns, field->buffer, true);
				if (selected && ((Sys_Milliseconds() / 250) & 1))
				{
					Draw_Fill(at + field->cursor * glyph, text + glyph, glyph - edge, edge, PP_UI_BRASS);
				}
			}
			else if (rows[j].values && rows[j].values[rows[j].value])
			{
				const char *value = rows[j].values[rows[j].value];

				/* Left and right change it, so say so where they do. */
				Page_Text(at, text, glyph, columns, value, true);
				if (selected)
				{
					Page_Text(at - 2 * glyph, text, glyph, 1, "<", true);
					Page_Text(at + (Q_min(columns, (int)strlen(value)) + 1) * glyph, text, glyph, 1, ">", true);
				}
			}
			if (rows[j].item == &s_player_team_box || rows[j].item == &s_player_voice_box ||
				rows[j].item == &s_player_download_action)
			{
				const char *when = rows[j].item == &s_player_team_box ? "IN TEAM MATCHES" :
					rows[j].item == &s_player_voice_box ? "WHEN HIT" : "MAPS, MODELS, SOUNDS  >";
				int tiny = Q_max(8, (int)(16 * unit / 3));

				Page_Text(x + wide - (int)(10 * unit) - (int)strlen(when) * tiny, text + (glyph - tiny) / 2,
					tiny, 24, when, false);
			}
			y += step;
		}
	}
	if (menu->statusbar)
	{
		Menu_DrawStatusBar(menu->statusbar);
	}
	return unit;
}

static void
PlayerConfig_MenuDraw(void)
{
	refdef_t refdef;

	if (Menu_IsCompact())
	{
		int width, height;
		char icon[MAX_QPATH];

		s_player_config_menu.title = "YOUR SOLDIER";
		s_player_config_menu.subtitle = "Identity & uniform";
		Menu_Draw(&s_player_config_menu);
		if (s_player_model_box.curvalue >= 0 && s_player_model_box.curvalue < s_modelname.num &&
			s_player_skin_box.curvalue >= 0 &&
			s_player_skin_box.curvalue < s_skinnames[s_player_model_box.curvalue].num)
		{
			Com_sprintf(icon, sizeof(icon), "/players/%s/%s_i.pcx",
				s_modelname.data[s_player_model_box.curvalue],
				s_skinnames[s_player_model_box.curvalue].data[s_player_skin_box.curvalue]);
			Draw_GetPicSize(&width, &height, icon);
			if (width > 0 && height > 0)
			{
				float icon_scale = 16.0f / Q_max(width, height);
				Draw_PicScaled(viddef.width - 30, 4, icon, icon_scale);
			}
		}
		return;
	}

	int x, y, width, height;
	float unit;

	s_player_config_menu.title = "YOUR SOLDIER";
	unit = PlayerConfig_DrawRows(&x, &y, &width, &height);
	Draw_Fill(x, y, width, height, PP_UI_EDGE);
	int edge = Q_max(1, (int)unit), corner = (int)(17 * unit);

	memset(&refdef, 0, sizeof(refdef));

	refdef.x = x + edge;
	refdef.y = y + edge;
	refdef.width = width - 2 * edge;
	refdef.height = height - 2 * edge;
	refdef.fov_x = 40; /* room for the raised hand */
	refdef.fov_y = CalcFov(refdef.fov_x, (float)refdef.width, (float)refdef.height);
	refdef.time = cls.realtime * 0.001f;

	// could remove this, there should be a valid set of models
	if ((s_player_model_box.curvalue >= 0 && s_player_model_box.curvalue < s_modelname.num)
		&& (s_player_skin_box.curvalue >= 0
		&& s_player_skin_box.curvalue < s_skinnames[s_player_model_box.curvalue].num))
	{
		entity_t entities[2];
		clientinfo_t preview = {0};
		char scratch[MAX_QPATH];
		char* mdlname = s_modelname.data[s_player_model_box.curvalue];
		char* imgname = s_skinnames[s_player_model_box.curvalue].data[s_player_skin_box.curvalue];
		int i, curTime;

		memset(&entities, 0, sizeof(entities));

		PlayerConfig_LoadPreviewBody(&entities[0], &preview, mdlname, imgname);

		curTime = Sys_Milliseconds();

		/* multiplayer weapons loaded */
		if (num_cl_weaponmodels)
		{
			int weapon_id;

			/* change weapon every 3 rounds */
			weapon_id = curTime / 9000;

			weapon_id = weapon_id % num_cl_weaponmodels;
			/* show weapon also */
			Com_sprintf(scratch, sizeof(scratch),
				"players/%s/%s", mdlname, cl_weaponmodels[weapon_id]);
			entities[1].model = R_RegisterModel(scratch);
			entities[1].skin = CL_PlayerWeaponSkin(&preview, scratch);
		}

		/* no such weapon model */
		if (!entities[1].model)
		{
			/* show weapon also */
			Com_sprintf(scratch, sizeof(scratch),
				"players/%s/weapon.md2", mdlname);
			entities[1].model = R_RegisterModel(scratch);
			entities[1].skin = CL_PlayerWeaponSkin(&preview, scratch);
		}

		curTime = curTime % 3000;
		for (i = 0; i < 2; i++)
		{
			entities[i].flags = RF_FULLBRIGHT;
			entities[i].origin[0] = 80;
			entities[i].origin[1] = 0;
			entities[i].origin[2] = 0;
			VectorCopy(entities[i].origin, entities[i].oldorigin);
			entities[i].frame = 0;
			entities[i].oldframe = 0;
			entities[i].backlerp = 0.0;
			// one full turn is 3s = 3000ms => 3000/360 deg per millisecond
			entities[i].angles[1] = (float)curTime/(3000.0f/360.0f);
		}

		PlayerConfig_AnimateModel(entities, 2, curTime);

		refdef.areabits = 0;
		refdef.num_entities = (entities[1].model) ? 2 : 1;
		refdef.entities = entities;
		refdef.lightstyles = 0;
		refdef.rdflags = RDF_NOWORLDMODEL;

		R_RenderFrame(&refdef);
	}
	else
	{
		Draw_Fill(refdef.x, refdef.y, refdef.width, refdef.height, PP_UI_SURFACE);
	}
	Draw_Fill(x + 2 * corner / 5, y + 2 * corner / 5, corner, edge, PP_UI_BRASS);
	Draw_Fill(x + width - corner - 2 * corner / 5, y + height - 2 * corner / 5 - edge, corner, edge, PP_UI_BRASS);
}

static const char *
PlayerConfig_MenuKey(int key)
{
	if (Key_GetMenuKey(key) == K_ESCAPE)
	{
		char skin[MAX_QPATH];
		char* mdl = NULL;
		char* img = NULL;

		mdl = s_modelname.data[s_player_model_box.curvalue];
		img = s_skinnames[s_player_model_box.curvalue].data[s_player_skin_box.curvalue];

		Com_sprintf(skin, MAX_QPATH, "%s/%s", mdl, img);

		// set <name> and <model dir>/<skin>
		PlayerName_Choose(s_player_name_field.buffer);
		Cvar_Set("skin", skin);
		if (M_IsGame(BASEDIRNAME))
		{
			Cvar_Set("pp_team", PP_TeamColor(s_player_team_box.curvalue));
			Cvar_SetValue("pp_voice", s_player_voice_box.curvalue);
		}

		PlayerModelFree();          // free player skins, models and directories
	}

	return Default_MenuKey(&s_player_config_menu, key);
}

static void
M_Menu_PlayerConfig_f(void)
{
	if (!PlayerConfig_MenuInit())
	{
		Menu_SetStatusBar(&s_multiplayer_menu, "no valid player models found");
		return;
	}

	Menu_SetStatusBar(&s_multiplayer_menu, NULL);
	s_player_config_menu.draw = PlayerConfig_MenuDraw;
	s_player_config_menu.key  = PlayerConfig_MenuKey;

	M_PushMenu(&s_player_config_menu);
}

/* Shares the player-model catalogue and match-launch helpers above. */
#include "splitscreen.inc"
#include "servermenu.inc"

/*
 * QUIT MENU
 */

menuframework_s s_quit_menu;

static const char *
M_Quit_Key(int key)
{
	int menu_key = Key_GetMenuKey(key);
	switch (menu_key)
	{
	case K_ESCAPE:
	case 'n':
	case 'N':
		M_PopMenu();
		break;

	case K_ENTER:
	case 'Y':
	case 'y':
		cls.key_dest = key_console;
		CL_Quit_f();
		break;

	default:
		break;
	}

	return NULL;
}

static void
M_Quit_Draw(void)
{
	int w, h;
	float scale = SCR_GetMenuScale();

	if (Menu_IsCompact())
	{
		Menu_DrawCompactFrame("LEAVE THE MISSION?", "Return to Game Bird");
		Draw_Fill(10, 68, viddef.width - 20, 100, 221);
		Draw_Fill(10, 68, 3, 100, 140);
		Menu_DrawCompactText(22, 86, "Quit Plastic Platoon?", (viddef.width - 36) / 8, false);
		Menu_DrawCompactText(22, 110, "Save your progress", (viddef.width - 36) / 8, false);
		Menu_DrawCompactText(22, 124, "before leaving.", (viddef.width - 36) / 8, false);
		Menu_DrawCompactFooter(japanese_confirm ? "B: Quit   A: Stay" : "A: Quit   B: Stay");
		return;
	}

	Draw_GetPicSize(&w, &h, "quit");
	Draw_PicScaled((viddef.width - w * scale) / 2, (viddef.height - h * scale) / 2, "quit", scale);
}

static void
M_Menu_Quit_f(void)
{
	s_quit_menu.draw = M_Quit_Draw;
	s_quit_menu.key  = M_Quit_Key;

	M_PushMenu(&s_quit_menu);
}

void
M_Init(void)
{
	Cvar_Get("sv_ruleset", "standard", CVAR_ARCHIVE);
	Cvar_Get("name_chosen", "0", CVAR_ARCHIVE);
	Cvar_Get("cl_last_server", "", CVAR_ARCHIVE);
	Cvar_Get("cl_last_server_name", "", CVAR_ARCHIVE);
	Cmd_AddCommand("playermodels", ListModels_f);

	Cmd_AddCommand("menu_main", M_Menu_Main_f);
	SM_RegisterCommands();
	Cmd_AddCommand("menu_game", M_Menu_Game_f);
	Cmd_AddCommand("menu_loadgame", M_Menu_LoadGame_f);
	Cmd_AddCommand("menu_savegame", M_Menu_SaveGame_f);
	Cmd_AddCommand("menu_joinserver", M_Menu_JoinServer_f);
	Cmd_AddCommand("menu_addressbook", M_Menu_AddressBook_f);
	Cmd_AddCommand("menu_startserver", M_Menu_StartServer_f);
	Cmd_AddCommand("menu_dmoptions", M_Menu_DMOptions_f);
	Cmd_AddCommand("menu_playerconfig", M_Menu_PlayerConfig_f);
	Cmd_AddCommand("menu_downloadoptions", M_Menu_DownloadOptions_f);
	Cmd_AddCommand("menu_credits", M_Menu_Credits_f);
	Cmd_AddCommand("menu_mods", M_Menu_Mods_f);
	Cmd_AddCommand("menu_multiplayer", M_Menu_Multiplayer_f);
	Cmd_AddCommand("menu_multiplayer_keys", M_Menu_Multiplayer_Keys_f);
	Cmd_AddCommand("menu_video", M_Menu_Video_f);
	Cmd_AddCommand("menu_options", M_Menu_Options_f);
	Cmd_AddCommand("menu_keys", M_Menu_Keys_f);
	Cmd_AddCommand("menu_joy", M_Menu_Joy_f);
	Cmd_AddCommand("menu_gyro", M_Menu_Gyro_f);
	Cmd_AddCommand("menu_buttons", M_Menu_ControllerButtons_f);
	Cmd_AddCommand("menu_altbuttons", M_Menu_ControllerAltButtons_f);
	Cmd_AddCommand("menu_sticks", M_Menu_Stick_f);
	Cmd_AddCommand("menu_quit", M_Menu_Quit_f);

	/* initialize the server address book cvars (adr0, adr1, ...)
	 * so the entries are not lost if you don't open the address book */
	for (int index = 0; index < NUM_ADDRESSBOOK_ENTRIES; index++)
	{
		char buffer[20];
		Com_sprintf(buffer, sizeof(buffer), "adr%d", index);
		Cvar_Get(buffer, "", CVAR_ARCHIVE);
	}
}

static void
M_DrawMenuBackground(void)
{
	qboolean compact = viddef.width * 3 < viddef.height * 4;
	const char *pic = compact ? "pp_menu_backyard_compact.jpg" : "pp_menu_backyard_wide.jpg";
	int width, height, draw_width, draw_height;

	Draw_GetPicSize(&width, &height, pic);
	if (width <= 0 || height <= 0)
	{
		pic = compact ? "pp_menu_background_square.jpg" : "pp_menu_background.jpg";
		Draw_GetPicSize(&width, &height, pic);
	}
	if (width <= 0 || height <= 0)
	{
		Draw_Fill(0, 0, viddef.width, viddef.height, 0);
		return;
	}

	/* Fit the art inside the screen, including on the software renderer. */
	draw_width = Q_min(viddef.width, viddef.height * width / height);
	draw_height = Q_min(viddef.height, viddef.width * height / width);
	if (draw_width != viddef.width || draw_height != viddef.height)
	{
		Draw_Fill(0, 0, viddef.width, viddef.height, 0);
	}
	Draw_StretchPic((viddef.width - draw_width) / 2, (viddef.height - draw_height) / 2,
		draw_width, draw_height, pic);
}

/* Route clicks only on screens that supply row bounds. Other menus retain
 * their original button bindings, including the control binding prompt. */
typedef struct {
	int x, y, w, h, row;
	menuframework_s *menu;
} pointer_row_t;
static pointer_row_t pointer_rows[MAXMENUITEMS];
static int pointer_count;
static menuframework_s *pointer_menu;

qboolean
M_UsesPointer(void)
{
#ifdef PP_PLAYTEST
	if (Playtest_Active()) return true;
#endif
	return cls.key_dest == key_menu && (m_active.draw == M_Main_Draw ||
		m_active.draw == Multiplayer_MenuDraw || m_active.draw == StartServer_MenuDraw ||
		m_active.draw == Playlist_Draw || m_active.draw == DMOptions_MenuDraw ||
		m_active.draw == RulesEditor_Draw || m_active.draw == NameCard_Draw ||
		m_active.draw == Joining_Draw || m_active.draw == FindGame_Draw ||
		m_active.draw == PlayerConfig_MenuDraw ||
		m_active.draw == Keyboard_Draw);
}

qboolean
M_ShowPointer(void)
{
#ifdef PP_PLAYTEST
	if (Playtest_Active()) return true;
#endif
	return pointer_moved && !menu_gamepad;
}

void
M_PointerRow(menuframework_s *menu, int index, int x, int y, int width, int height)
{
	if (pointer_count >= MAXMENUITEMS || m_active.draw != menu->draw || !M_UsesPointer())
	{
		return;
	}
	pointer_rows[pointer_count++] = (pointer_row_t){x, y, width, height, index, menu};
}

void
M_PointerMove(float x, float y, int width, int height)
{
#ifdef PP_PLAYTEST
	if (Playtest_Active())
	{
		if (width > 0 && height > 0)
		{
			Playtest_Pointer(x * viddef.width / width, y * viddef.height / height);
		}
		return;
	}
#endif
	menu_gamepad = false;
	pointer_moved = true;
	pointer_menu = NULL;
	if (width <= 0 || height <= 0)
	{
		return;
	}
	x *= (float)viddef.width / width;
	y *= (float)viddef.height / height;
	for (int i = 0; i < pointer_count; ++i)
	{
		menuframework_s *menu = pointer_rows[i].menu;
		int left = pointer_rows[i].x, top = pointer_rows[i].y;
		if (menu->draw != m_active.draw || x < left || x >= left + pointer_rows[i].w ||
			y < top || y >= top + pointer_rows[i].h)
		{
			continue;
		}
		pointer_menu = menu;
		pointer_x = x;
		pointer_direction = x < left + pointer_rows[i].w / 2 ? -1 : 1;
		menu->cursor = pointer_rows[i].row;
		break;
	}
}

void
M_Draw(void)
{
	pointer_count = 0;
	if (cls.key_dest != key_menu)
	{
		return;
	}

	/* repaint everything next frame */
	SCR_DirtyScreen();

	if (cl.cinematictime > 0)
	{
		Draw_Fill(0, 0, viddef.width, viddef.height, 0);
	}
	else if (cls.state == ca_disconnected || cls.state == ca_connecting || M_IsJoining())
	{
		M_DrawMenuBackground();
		if (m_active.draw != M_Main_Draw && !Menu_IsCompact())
		{
			Draw_FadeScreen();
		}
	}
	else
	{
		Draw_FadeScreen();
	}

	/* GL1 batches glyphs independently of immediate solid fills. Draw compact
	 * notices as their own screen, so old menu text cannot bleed through. */
	if (Menu_IsCompact() && m_popup_string)
	{
		M_Popup();
	}
	if ((!Menu_IsCompact() || !m_popup_string) && m_active.draw)
	{
		m_active.draw();
	}

	/* delay playing the enter sound until after the
	   menu has been drawn, to avoid delay while
	   caching images */
	if (m_entersound)
	{
		S_StartLocalSound(menu_in_sound);
		m_entersound = false;
	}
}

void
M_Keydown(int key)
{
	if (m_active.key)
	{
		const char *s;
		menu_gamepad = Key_GetEventGamepadIndex() >= 0 || (key >= K_JOY_FIRST_BTN && key < K_LAST);
		if (M_UsesPointer())
		{
			if (key == K_MOUSE1)
			{
				if (!pointer_menu || pointer_menu->draw != m_active.draw)
				{
					return;
				}
				if (pointer_menu != &keyboard)
				{
					menucommon_s *row = Menu_ItemAtCursor(pointer_menu);
					if (row && row->type == MTYPE_SPINCONTROL)
					{
						menulist_s *list = (menulist_s *)row;
						int count = 0;
						while (list->itemnames[count])
							++count;
						if (count)
						{
							list->curvalue = (list->curvalue + count + pointer_direction) % count;
							if (row->callback)
								row->callback(row);
							S_StartLocalSound(menu_move_sound);
						}
						return;
					}
				}
			}
			else if (key == K_MOUSE2 || key == K_MOUSE4)
				key = K_ESCAPE;
			else if (key == K_MWHEELUP)
				key = K_UPARROW;
			else if (key == K_MWHEELDOWN)
				key = K_DOWNARROW;
		}
		if ((s = m_active.key(key)) != 0)
		{
			S_StartLocalSound((char *)s);
		}
	}
}
