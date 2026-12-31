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
 * This file implements the 2D stuff. For example the HUD and the
 * networkgraph.
 *
 * =======================================================================
 */

#include <inttypes.h>
#include <limits.h>
#include <stdint.h>

#include "header/client.h"
#include "../common/header/pp_rules.h"
#ifdef PP_VR
#include "vr/vr.h"
#include "vr/vr_vehicle.h"
#endif
#include "header/performance.h"
#include "header/handheld_scores.h"
#include "cl_splitscreen.h"
#include "input/header/aim_assist.h"
#include "sound/header/vorbis.h"
#include "../game/monster/misc/player.h"

static float scr_con_current; /* aproaches scr_conlines at scr_conspeed */
static float scr_conlines; /* 0.0 to 1.0 lines of console to display */

static qboolean scr_initialized; /* ready to draw */

static int scr_draw_loading;
enum
{
	QM_CAMERA_HOLD = 2000,
	QM_CAMERA_FADE = 1000,
	/* Accents from the shipped mission-complete.ogg, in milliseconds. */
	QM_TITLE_OPEN = QM_CAMERA_HOLD + QM_CAMERA_FADE,
	QM_TITLE_SECOND_WORD = QM_TITLE_OPEN + 1000,
	QM_TITLE_HIT = 4200,
	QM_TITLE_SECOND_WORD_FADE = QM_TITLE_HIT - QM_TITLE_SECOND_WORD,
	QM_TITLE_HOLD = 2000,
	QM_TITLE_END = QM_TITLE_HIT + QM_TITLE_HOLD,
	QM_TITLE_OUTRO = 360,
	QM_BACKDROP_FADE = 450,
	QM_BACKDROP_HOLD = 2000,
	QM_MENU_DELAY = QM_BACKDROP_FADE + QM_BACKDROP_HOLD,
	QM_MENU_FADE = 400
};

static struct
{
	int start;
	int server;
	int time;
	int skip_at;
	qboolean active;
	qboolean music;
	qboolean skipped;
} quartermaster_intro;

static struct
{
	qboolean fire;
	qboolean block_fire;
} quartermaster_buttons[SS_MAX_LOCAL_PLAYERS];

vrect_t scr_vrect; /* position of render window on screen */

cvar_t *scr_viewsize;
cvar_t *scr_conspeed;
cvar_t *scr_centertime;
cvar_t *scr_showturtle;
cvar_t *scr_showpause;

cvar_t *scr_netgraph;
cvar_t *scr_timegraph;
cvar_t *scr_debuggraph;
cvar_t *scr_graphheight;
cvar_t *scr_graphscale;
cvar_t *scr_graphshift;
cvar_t *scr_drawall;

cvar_t *r_hudscale; /* named for consistency with R1Q2 */
cvar_t *r_consolescale;
cvar_t *r_menuscale;
static cvar_t *scr_gamebird_hud;

typedef struct
{
	int x1, y1, x2, y2;
} dirty_t;

static dirty_t scr_dirty, scr_old_dirty[2];

static char crosshair_pic[MAX_QPATH];
static int crosshair_width, crosshair_height;

extern cvar_t *cl_showfps;
extern cvar_t *crosshair_scale;
extern cvar_t *cl_showspeed;
extern float GetPlayerSpeed(float *, float *);

static void SCR_TimeRefresh_f(void);
static void SCR_Loading_f(void);

#define CHAR_SIZE 8

/*
 * A new packet was just parsed
 */
void
CL_AddNetgraph(void)
{
	int i;
	int in;
	int ping;

	/* if using the debuggraph for something
	   else, don't add the net lines */
	if (scr_debuggraph->value || scr_timegraph->value)
	{
		return;
	}

	for (i = 0; i < cls.netchan.dropped; i++)
	{
		SCR_DebugGraph(30, 0x40);
	}

	for (i = 0; i < cl.surpressCount; i++)
	{
		SCR_DebugGraph(30, 0xdf);
	}

	/* see what the latency was on this packet */
	in = cls.netchan.incoming_acknowledged & (CMD_BACKUP - 1);
	ping = cls.realtime - cl.cmd_time[in];
	ping /= 30;

	if (ping > 30)
	{
		ping = 30;
	}

	SCR_DebugGraph((float)ping, 0xd0);
}

typedef struct
{
	float value;
	int color;
} graphsamp_t;

static unsigned graph_next;
static graphsamp_t graph_samples[2048];

void
SCR_DebugGraph(float value, int color)
{
	graphsamp_t *sample = &graph_samples[graph_next++ % ARRLEN(graph_samples)];
	sample->value = value;
	sample->color = color;
}

static void
SCR_DrawDebugGraph(void)
{
	int a, x, y, w, i, h;
	float v;
	int color;

	/* draw the graph */
	w = scr_vrect.width;
	if (scr_graphheight->value < 1)
	{
		return;
	}

	x = scr_vrect.x;
	y = scr_vrect.y + scr_vrect.height;
	Draw_Fill(x, y - scr_graphheight->value,
			w, scr_graphheight->value, 8);

	for (a = 0; a < w && a < ARRLEN(graph_samples); a++)
	{
		i = (graph_next - 1 - a) % ARRLEN(graph_samples);
		v = graph_samples[i].value;
		color = graph_samples[i].color;
		v = v * scr_graphscale->value + scr_graphshift->value;

		if (v < 0)
		{
			v += scr_graphheight->value *
				 (1 + (int)(-v / scr_graphheight->value));
		}

		h = (int)v % (int)scr_graphheight->value;
		Draw_Fill(x + w - 1 - a, y - h, 1, h, color);
	}
}

static char scr_centerstring[1024];
static float scr_centertime_off;

/* Preserve explicit line breaks and wrap long objectives at word boundaries.
 * A single word wider than the viewport must still advance by a full row. */
static const char *
SCR_CenterLine(const char *text, int columns, int *length)
{
	int n = 0;
	while (n < columns && text[n] && text[n] != '\n')
	{
		n++;
	}

	const char *next = text + n;
	if (*next && *next != '\n')
	{
		int split = n;
		while (split > 0 && text[split] != ' ')
		{
			split--;
		}
		if (split > 0)
		{
			n = split;
			next = text + n;
			while (*next == ' ')
			{
				next++;
			}
		}
	}
	*length = n;
	return *next == '\n' ? next + 1 : next;
}

/* Use whole bitmap cells on small screens. Return the next free line. */
static int
SCR_PanelText(int x, int y, int w, int glyph, int rows, const char *text, qboolean accent)
{
	int columns = w / glyph;
	if (columns < 1) return y;
	while (rows-- > 0 && *text)
	{
		int len;
		const char *next = SCR_CenterLine(text, columns, &len);
		int left = x + (w - len * glyph) / 2;
		for (int i = 0; i < len; i++)
			Draw_CharScaled(left + i * glyph, y, (unsigned char)text[i] ^ (accent ? 128 : 0), glyph / 8.f);
		text = next;
		y += glyph + 2;
	}
	return y;
}

static qboolean
SCR_SmallPanel(int width)
{
	return scr_gamebird_hud && scr_gamebird_hud->value && width >= 112 && width < 320;
}

/*
 * Called for important messages that should stay
 * in the center of the screen for a few moments
 */
void
SCR_CenterPrint(char *str)
{
	Q_strlcpy(scr_centerstring, str, sizeof(scr_centerstring));
	scr_centertime_off = scr_centertime->value;

	/* Echo the same message to the console. */
	Com_Printf("\n\n\35\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\37\n\n");
	for (const char *line = scr_centerstring; *line; )
	{
		int length;
		const char *next = SCR_CenterLine(line, 40, &length);
		Com_Printf("%*s%.*s\n", (40 - length) / 2, "", length, line);
		line = next;
	}
	Com_Printf("\n\n\35\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\37\n\n");
	Con_ClearNotify();
}

static void
SCR_DrawCenterLines(const char *text, int left, int top, int width, int height,
	float scale, int columns, int long_message_y)
{
	int lines = 0, length;
	for (const char *line = text; *line && lines <= 4; lines++)
	{
		line = SCR_CenterLine(line, columns, &length);
	}

	int y = top + (lines <= 4 ? (int)(height * 0.35f) : long_message_y);
	const float cell = 8 * scale;
	while (*text && y + cell <= top + height)
	{
		const char *next = SCR_CenterLine(text, columns, &length);
		int x = left + (width - (int)(length * cell)) / 2;
		if (SCR_SmallPanel(width) && length)
			Draw_Fill(left, y, width, (int)cell, PP_UI_SURFACE);
		SCR_AddDirtyPoint(x, y);
		for (int j = 0; j < length; j++)
		{
			Draw_CharScaled(x + (int)(j * cell), y, text[j], scale);
		}
		y += (int)cell;
		SCR_AddDirtyPoint(x + (int)(length * cell), y);
		text = next;
	}
}

static void
SCR_DrawCenterString(void)
{
	float scale = SCR_GetConsoleScale();
	int columns = Q_clamp((int)(viddef.width / (8 * scale)), 1, 40);
	SCR_DrawCenterLines(scr_centerstring, 0, 0, viddef.width, viddef.height,
		scale, columns, 48);
}

void
SCR_DrawCenterStringInRect(const char *str, int left, int top, int width, int height, float scale)
{
	if (!str || !str[0] || width <= 0 || height <= 0 || scale <= 0.0f)
	{
		return;
	}

	float char_scale = SCR_SmallPanel(width) ? 1 : fmaxf(0.5f, fminf(scale, width / 320.0f));
	int columns = Q_clamp((int)((width - 16) / (8 * char_scale)), 1, 40);
	SCR_DrawCenterLines(str, left, top, width, height, char_scale, columns, (int)(20 * char_scale));
}

void
SCR_CheckDrawPrimaryCenterStringInRect(int left, int top, int width, int height, float scale)
{
	scr_centertime_off -= cls.rframetime;

	if (scr_centertime_off <= 0)
	{
		return;
	}

	SCR_DrawCenterStringInRect(scr_centerstring, left, top, width, height, scale);
}

/* TV split events share the space between the objective and the vitals.
 * Keep the text at native size and only back the area the words need. */
static int
SCR_TVEvent(const ss_viewport_t *hud, int top, const char *text, int rows, qboolean accent)
{
	int width = Q_min(hud->w, 8 * (int)strlen(text) + 8);
	Draw_Fill(hud->x + (hud->w - width) / 2, top, width, rows * 10 + 2, PP_UI_SURFACE);
	return SCR_PanelText(hud->x + 4, top + 2, hud->w - 8, 8, rows, text, accent);
}

int
SCR_DrawTVSplitEvents(ss_local_player_t *slot, const ss_viewport_t *hud, int top)
{
	if (slot->menu_open) return 0;
	/* Keep even a long briefing above the central sight. */
	int limit = Q_clamp((hud->y + 76 - top) / 10, 1, 4);
	int columns = (hud->w - 8) / 8;
	float *remaining = slot->local_index ? &slot->centertime_off : &scr_centertime_off;
	const char *text = slot->local_index ? slot->centerstring : scr_centerstring;
	if (*remaining > 0) *remaining -= cls.rframetime;
	if (*remaining > 0 && *text)
	{
		int rows = 0, length;
		for (const char *line = text; *line; rows++)
			line = SCR_CenterLine(line, columns, &length);
		/* Long server announcements scroll through the same space. */
		if (rows > limit)
		{
			float duration = scr_centertime && scr_centertime->value > 0 ? scr_centertime->value : 2.5f;
			int skip = Q_clamp((int)((rows - limit + 1) * (1 - *remaining / duration)), 0, rows - limit);
			while (skip-- > 0) text = SCR_CenterLine(text, columns, &length);
			rows = limit;
		}
		return SCR_TVEvent(hud, top, text, rows, false);
	}

	/* The primary client has its own console. Fit the newest guest
	 * notices first and display them in chronological order. */
	if (!slot->local_index || !slot->notify_count) return 0;
	float seconds = Cvar_VariableValue("con_notifytime");
	int lifetime = (int)((seconds > 0 ? seconds : 3) * 1000);
	int rows[SS_NOTIFY_LINES] = {0};
	for (int i = slot->notify_count - 1; i >= 0 && limit > 0; --i)
	{
		const ss_notify_line_t *line = &slot->notify[i];
		if (cls.realtime - line->time > lifetime) continue;
		int length;
		for (const char *p = line->text; *p && limit > 0; --limit)
		{
			p = SCR_CenterLine(p, columns, &length);
			rows[i]++;
		}
	}
	int bottom = 0;
	for (int i = 0; i < slot->notify_count; ++i)
	{
		const ss_notify_line_t *line = &slot->notify[i];
		if (rows[i]) bottom = SCR_TVEvent(hud, bottom ? bottom : top, line->text, rows[i], line->highlight);
	}
	return bottom;
}

static void
SCR_CheckDrawCenterString(void)
{
	scr_centertime_off -= cls.rframetime;

	if (scr_centertime_off <= 0)
	{
		return;
	}

	SCR_DrawCenterString();
}

/*
 * Sets scr_vrect, the coordinates of the rendered window
 */
static void
SCR_CalcVrect(void)
{
	int size;

	/* bound viewsize */
	if (scr_viewsize->value < 40)
	{
		Cvar_Set("viewsize", "40");
	}

	if (scr_viewsize->value > 100)
	{
		Cvar_Set("viewsize", "100");
	}

	size = scr_viewsize->value;

	scr_vrect.width = viddef.width * size / 100;
	scr_vrect.height = viddef.height * size / 100;

	scr_vrect.x = (viddef.width - scr_vrect.width) / 2;
	scr_vrect.y = (viddef.height - scr_vrect.height) / 2;
}

/*
 * Keybinding command
 */
static void
SCR_SizeUp_f(void)
{
	Cvar_SetValue("viewsize", (float)scr_viewsize->value + 10);
}

/*
 * Keybinding command
 */
static void
SCR_SizeDown_f(void)
{
	Cvar_SetValue("viewsize", (float)scr_viewsize->value - 10);
}

/*
 * Set a specific sky and rotation speed
 */
static void
SCR_Sky_f(void)
{
	float rotate = 0;
	vec3_t axis;

	if (Cmd_Argc() < 2)
	{
		Com_Printf("Usage: sky <basename> <rotate> <axis x y z>\n");
		return;
	}

	if (Cmd_Argc() > 2)
	{
		rotate = (float)strtod(Cmd_Argv(2), (char **)NULL);
	}

	else
	{
		rotate = 0;
	}

	if (Cmd_Argc() == 6)
	{
		axis[0] = (float)strtod(Cmd_Argv(3), (char **)NULL);
		axis[1] = (float)strtod(Cmd_Argv(4), (char **)NULL);
		axis[2] = (float)strtod(Cmd_Argv(5), (char **)NULL);
	}
	else
	{
		axis[0] = 0;
		axis[1] = 0;
		axis[2] = 1;
	}

	CL_SetSkyOverride(Cmd_Argv(1), rotate, axis);
}

void
SCR_Init(void)
{
	scr_viewsize = Cvar_Get("viewsize", "100", CVAR_ARCHIVE);
	scr_conspeed = Cvar_Get("scr_conspeed", "3", 0);
	scr_centertime = Cvar_Get("scr_centertime", "2.5", 0);
	scr_showturtle = Cvar_Get("scr_showturtle", "0", 0);
	scr_showpause = Cvar_Get("scr_showpause", "1", 0);
	scr_netgraph = Cvar_Get("netgraph", "0", 0);
	scr_timegraph = Cvar_Get("timegraph", "0", 0);
	scr_debuggraph = Cvar_Get("debuggraph", "0", 0);
	scr_graphheight = Cvar_Get("graphheight", "32", 0);
	scr_graphscale = Cvar_Get("graphscale", "1", 0);
	scr_graphshift = Cvar_Get("graphshift", "0", 0);
	scr_drawall = Cvar_Get("scr_drawall", "0", 0);
	r_hudscale = Cvar_Get("r_hudscale", "-1", CVAR_ARCHIVE);
	r_consolescale = Cvar_Get("r_consolescale", "-1", CVAR_ARCHIVE);
	r_menuscale = Cvar_Get("r_menuscale", "-1", CVAR_ARCHIVE);
	scr_gamebird_hud = Cvar_Get("scr_gamebird_hud", "0", CVAR_ARCHIVE);

	/* register our commands */
	Cmd_AddCommand("timerefresh", SCR_TimeRefresh_f);
	Cmd_AddCommand("loading", SCR_Loading_f);
	Cmd_AddCommand("sizeup", SCR_SizeUp_f);
	Cmd_AddCommand("sizedown", SCR_SizeDown_f);
	Cmd_AddCommand("sky", SCR_Sky_f);

	scr_initialized = true;
}

static void
SCR_DrawNet(void)
{
	float scale = SCR_GetMenuScale();

	if (cls.netchan.outgoing_sequence - cls.netchan.incoming_acknowledged < CMD_BACKUP - 1)
	{
		return;
	}

	Draw_PicScaled(scr_vrect.x + 64 * scale, scr_vrect.y, "net", scale);
}

static void
SCR_DrawPause(void)
{
	int w, h;
	float scale = SCR_GetMenuScale();

	if (!scr_showpause->value) /* turn off for screenshots */
	{
		return;
	}

	if (!cl_paused->value || (cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_QUARTERMASTER))
	{
		return;
	}

	Draw_GetPicSize(&w, &h, "pause");
	Draw_PicScaled((viddef.width - w * scale) / 2, viddef.height / 2 + 8 * scale, "pause", scale);
}

static void
SCR_DrawLoading(void)
{
	int w, h;
	float scale = SCR_GetMenuScale();

	if (!scr_draw_loading)
	{
		return;
	}

	Draw_GetPicSize(&w, &h, "loading");
	Draw_PicScaled((viddef.width - w * scale) / 2, (viddef.height - h * scale) / 2, "loading", scale);
}

/*
 * Scroll it up or down
 */
void
SCR_RunConsole(void)
{
	/* src_conspeed must be a positiv integer,
	   otherwise things go wrong. Clamp it. */
	if (scr_conspeed->value < 0.1f)
	{
		Cvar_Set("scr_conspeed", "0.1");
	}

	/* decide on the height of the console */
	if (cls.key_dest == key_console)
	{
		scr_conlines = 0.5; /* half screen */
	}
	else
	{
		scr_conlines = 0; /* none visible */
	}

	if (scr_conlines < scr_con_current)
	{
		scr_con_current -= scr_conspeed->value * cls.rframetime;

		if (scr_conlines > scr_con_current)
		{
			scr_con_current = scr_conlines;
		}
	}
	else if (scr_conlines > scr_con_current)
	{
		scr_con_current += scr_conspeed->value * cls.rframetime;

		if (scr_conlines < scr_con_current)
		{
			scr_con_current = scr_conlines;
		}
	}
}

static void
SCR_DrawConsole(void)
{
	Con_CheckResize();

	if ((cls.state == ca_disconnected) || (cls.state == ca_connecting))
	{
		/* forced full screen console */
		Con_DrawConsole(1.0);
		return;
	}

	if ((cls.state != ca_active) || !cl.refresh_prepped)
	{
		/* connected, but can't render */
		Con_DrawConsole(0.5);
		Draw_Fill(0, viddef.height / 2, viddef.width, viddef.height / 2, 0);
		return;
	}

	if (scr_con_current)
	{
		Con_DrawConsole(scr_con_current);
	}
	else
	{
		if (cls.key_dest == key_message || (cls.key_dest == key_game &&
			!(cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_QUARTERMASTER)))
		{
			Con_DrawNotify(); /* only draw notify in game */
		}
	}
}

void
SCR_BeginLoadingPlaque(void)
{
	S_StopAllSounds();
	cl.sound_prepped = false; /* don't play ambients */

	OGG_Stop();

	if (cls.disable_screen)
	{
		return;
	}

	if (developer->value)
	{
		/* Hack: When we are returning here (not drawing
		   the loading plaque) we don't reset the palette
		   later on. We might end up with the cinematic
		   palette applied to the world. Enforce the world
		   palette. */
		if (cl.cinematictime > 0)
		{
			R_SetPalette(NULL);
		}

		return;
	}

	if (cls.state == ca_disconnected)
	{
		/* if at console, don't bring up the plaque */
		return;
	}

	if (cls.key_dest == key_console)
	{
		return;
	}

	if (cl.cinematictime > 0)
	{
		scr_draw_loading = 2; /* clear to balack first */
	}
	else
	{
		scr_draw_loading = 1;
	}

	SCR_UpdateScreen();

	scr_draw_loading = false;

	SCR_StopCinematic();
	cls.disable_screen = Sys_Milliseconds();
	cls.disable_servercount = cl.servercount;
}

void
SCR_EndLoadingPlaque(void)
{
	cls.disable_screen = 0;
	Con_ClearNotify();
}

static void
SCR_Loading_f(void)
{
	SCR_BeginLoadingPlaque();
}

static void
SCR_TimeRefresh_f(void)
{
	int i;
	int start, stop;
	float time;

	if (cls.state != ca_active)
	{
		return;
	}

	start = Sys_Milliseconds();

	if (Cmd_Argc() == 2)
	{
		/* run without page flipping */
		int j;

		for (j = 0; j < 1000; j++)
		{
			R_BeginFrame(0);

			for (i = 0; i < 128; i++)
			{
				cl.refdef.viewangles[1] = i / 128.0f * 360.0f;
				R_RenderFrame(&cl.refdef);
			}

			R_EndFrame();
		}
	}
	else
	{
		for (i = 0; i < 128; i++)
		{
			cl.refdef.viewangles[1] = i / 128.0f * 360.0f;

			R_BeginFrame(0);
			R_RenderFrame(&cl.refdef);
			R_EndFrame();
		}
	}

	stop = Sys_Milliseconds();
	time = (stop - start) / 1000.0f;
	Com_Printf("%f seconds (%f fps)\n", time, 128 / time);
}

void
SCR_AddDirtyPoint(int x, int y)
{
	if (x < scr_dirty.x1)
	{
		scr_dirty.x1 = x;
	}

	if (x > scr_dirty.x2)
	{
		scr_dirty.x2 = x;
	}

	if (y < scr_dirty.y1)
	{
		scr_dirty.y1 = y;
	}

	if (y > scr_dirty.y2)
	{
		scr_dirty.y2 = y;
	}
}

void
SCR_DirtyScreen(void)
{
	SCR_AddDirtyPoint(0, 0);
	SCR_AddDirtyPoint(viddef.width - 1, viddef.height - 1);
}

/*
 * Clear any parts of the tiled background that were drawn on last frame
 */
static void
SCR_TileClear(void)
{
	int i;
	int top, bottom, left, right;
	dirty_t clear;

	if (scr_con_current == 1.0)
	{
		return; /* full screen console */
	}

	if (scr_viewsize->value == 100)
	{
		return; /* full screen rendering */
	}

	if (cl.cinematictime > 0)
	{
		return; /* full screen cinematic */
	}


	/* This highly complicated pseudo damage tracking is very effective
	   with the soft render, it gives about 10% speedup. On the GL
	   renderers the speedup is negligible, but in introduce a bug:
	   OpenGL requires to redraw the borders after every glClear(),
	   which the damage tracking doesn't take into account. Fix this
	   by not using the damage tracking when running somethinge else
	   than the soft renderer. Just redraw the borders every frame. */
	if (strcmp(vid_renderer->string, "soft") != 0) {
		// Top
		Draw_TileClear(scr_vrect.x, 0, scr_vrect.width, scr_vrect.y, "backtile");

		// Bottom
		Draw_TileClear(scr_vrect.x, scr_vrect.y + scr_vrect.height, scr_vrect.width, viddef.height, "backtile");

		// Left
		Draw_TileClear(0, 0, scr_vrect.x, viddef.height, "backtile");

		// Right
		Draw_TileClear(scr_vrect.x + scr_vrect.width, 0, viddef.width, viddef.height, "backtile");
	} else {
		/* erase rect will be the union of the past three
		   frames so tripple buffering works properly */
		clear = scr_dirty;

		for (i = 0; i < 2; i++)
		{
			if (scr_old_dirty[i].x1 < clear.x1)
			{
				clear.x1 = scr_old_dirty[i].x1;
			}

			if (scr_old_dirty[i].x2 > clear.x2)
			{
				clear.x2 = scr_old_dirty[i].x2;
			}

			if (scr_old_dirty[i].y1 < clear.y1)
			{
				clear.y1 = scr_old_dirty[i].y1;
			}

			if (scr_old_dirty[i].y2 > clear.y2)
			{
				clear.y2 = scr_old_dirty[i].y2;
			}
		}

		scr_old_dirty[1] = scr_old_dirty[0];
		scr_old_dirty[0] = scr_dirty;

		scr_dirty.x1 = 9999;
		scr_dirty.x2 = -9999;
		scr_dirty.y1 = 9999;
		scr_dirty.y2 = -9999;

		/* don't bother with anything convered by the console */
		top = (int)(scr_con_current * viddef.height);

		if (top >= clear.y1)
		{
			clear.y1 = top;
		}

		if (clear.y2 <= clear.y1)
		{
			return; /* nothing disturbed */
		}

		top = scr_vrect.y;
		bottom = top + scr_vrect.height - 1;
		left = scr_vrect.x;
		right = left + scr_vrect.width - 1;

		if (clear.y1 < top)
		{
			/* clear above view screen */
			i = clear.y2 < top - 1 ? clear.y2 : top - 1;
			Draw_TileClear(clear.x1, clear.y1,
					clear.x2 - clear.x1 + 1, i - clear.y1 + 1, "backtile");
			clear.y1 = top;
		}

		if (clear.y2 > bottom)
		{
			/* clear below view screen */
			i = clear.y1 > bottom + 1 ? clear.y1 : bottom + 1;
			Draw_TileClear(clear.x1, i,
					clear.x2 - clear.x1 + 1, clear.y2 - i + 1, "backtile");
			clear.y2 = bottom;
		}

		if (clear.x1 < left)
		{
			/* clear left of view screen */
			i = clear.x2 < left - 1 ? clear.x2 : left - 1;
			Draw_TileClear(clear.x1, clear.y1,
					i - clear.x1 + 1, clear.y2 - clear.y1 + 1, "backtile");
			clear.x1 = left;
		}

		if (clear.x2 > right)
		{
			/* clear left of view screen */
			i = clear.x1 > right + 1 ? clear.x1 : right + 1;
			Draw_TileClear(i, clear.y1,
					clear.x2 - i + 1, clear.y2 - clear.y1 + 1, "backtile");
			clear.x2 = right;
		}
	}
}

#define STAT_MINUS 10
static char *sb_nums[2][11] = {
	{
		"num_0", "num_1", "num_2", "num_3", "num_4", "num_5",
		"num_6", "num_7", "num_8", "num_9", "num_minus"
	},
	{
		"anum_0", "anum_1", "anum_2", "anum_3", "anum_4", "anum_5",
		"anum_6", "anum_7", "anum_8", "anum_9", "anum_minus"
	}
};

#define ICON_WIDTH 24
#define ICON_HEIGHT 24
#define CHARACTER_WIDTH 16
#define ICON_SPACE 8
#define HUD_DIGIT_HEIGHT 24
#define HUD_STAT_ICON_SIZE 32

/*
 * Allow embedded \n in the string
 */
void
SizeHUDString(char *string, int *w, int *h)
{
	int lines, width, current;

	lines = 1;
	width = 0;

	current = 0;

	while (*string)
	{
		if (*string == '\n')
		{
			lines++;
			current = 0;
		}
		else
		{
			current++;

			if (current > width)
			{
				width = current;
			}
		}

		string++;
	}

	*w = width * 8;
	*h = lines * 8;
}

static void
DrawHUDStringScaled(const char *string, int x, int y, int centerwidth, int xor, float factor)
{
	int margin;
	int i;
	qboolean wrap = scr_gamebird_hud && scr_gamebird_hud->value && centerwidth;
	/* The help panel is 256 virtual pixels wide; leave eight-pixel insets. */
	int maxwidth = wrap ? Q_max(1, Q_min(1023, (centerwidth - 80) / CHAR_SIZE)) : 1023;

	margin = x;

	while (*string)
	{
		/* scan out one line of text from the string */
		int width;
		char line[1024];

		width = 0;

		while (*string && *string != '\n' && width < maxwidth)
		{
			line[width++] = *string++;
		}
		if (wrap && width == maxwidth && *string && *string != '\n' && *string != ' ')
		{
			int split = width;
			while (split > 0 && line[split - 1] != ' ')
			{
				split--;
			}
			if (split > 0)
			{
				string -= width - split;
				width = split - 1;
			}
		}

		line[width] = 0;

		if (centerwidth)
		{
			x = margin + (centerwidth - width * 8)*factor / 2;
		}

		else
		{
			x = margin;
		}

		for (i = 0; i < width; i++)
		{
			Draw_CharScaled(x, y, line[i] ^ xor, factor);
			x += 8*factor;
		}

		if (*string)
		{
			if (wrap)
			{
				while (*string == ' ') string++;
			}
			if (*string == '\n') string++;
			y += CHAR_SIZE * factor;
		}
	}
}

void
DrawHUDString(char *string, int x, int y, int centerwidth, int xor)
{
	DrawHUDStringScaled(string, x, y, centerwidth, xor, 1.0f);
}

static void
SCR_DrawNumberScaled(int x, int y, int color, const char *number, int length, float scale)
{
	for (int i = 0; i < length; i++)
	{
		int digit = number[i] == '-' ? STAT_MINUS : number[i] - '0';

		Draw_PicScaled(x + (int)(i * CHARACTER_WIDTH * scale), y, sb_nums[color][digit], scale);
	}
}

void
SCR_DrawFieldScaled(int x, int y, int color, int width, int value, float factor)
{
	char num[16];
	int l;

	if (width < 1)
	{
		return;
	}

	/* draw number string */
	if (width > 5)
	{
		width = 5;
	}

	SCR_AddDirtyPoint(x, y);
	SCR_AddDirtyPoint(x + (width * CHARACTER_WIDTH + 2) * factor, y + factor * 24);

	Com_sprintf(num, sizeof(num), "%i", value);
	l = (int)strlen(num);

	if (l > width)
	{
		l = width;
	}

	x += (2 + CHARACTER_WIDTH * (width - l)) * factor;
	SCR_DrawNumberScaled(x, y, color, num, l, factor);
}

void
SCR_DrawField(int x, int y, int color, int width, int value)
{
	SCR_DrawFieldScaled(x, y, color, width, value, 1.0f);
}

/*
 * Allows rendering code to cache all needed sbar graphics
 */
void
SCR_TouchPics(void)
{
	int i, j;

	for (i = 0; i < 2; i++)
	{
		for (j = 0; j < 11; j++)
		{
			Draw_FindPic(sb_nums[i][j]);
		}
	}

	Draw_FindPic("tank_heading.png");
	CL_TouchADSOverlayPics();

	if (crosshair->value)
	{
		if ((crosshair->value > 3) || (crosshair->value < 0))
		{
			crosshair->value = 3;
		}

		Com_sprintf(crosshair_pic, sizeof(crosshair_pic), "ch%i",
				(int)(crosshair->value));
		Draw_GetPicSize(&crosshair_width, &crosshair_height, crosshair_pic);

		if (!crosshair_width)
		{
			crosshair_pic[0] = 0;
		}
	}
}

static void SCR_BaseHint(char *layout, const frame_t *frame, int left, int top, int width, int height);

static void
SCR_RangeHUD(char *layout, int left, int top, int width, int height)
{
	if (SCR_SmallPanel(width))
	{
		/* The loadout owns the first rows. Do not cover the crosshair. */
		int y = top + (height < 200 ? 2 : 56);
		for (int i = 0; i < 2; ++i)
		{
			const char *line = COM_Parse(&layout);
			int glyph = width >= 224 && strlen(line) <= 23 ? 10 : 8;
			int rows = ((int)strlen(line) * glyph <= width - 8) ? 1 : 2;
			Draw_Fill(left + 1, y, width - 2, (glyph + 2) * rows + 2, PP_UI_SURFACE);
			y = SCR_PanelText(left + 4, y + 2, width - 8, glyph, rows, line, !i);
		}
		return;
	}
	int glyph = Q_max(1, Q_min(width / 38, height / 28));
	int y = top + glyph;
	for (int i = 0; i < 2; ++i)
	{
		char line[35];
		Q_strlcpy(line, COM_Parse(&layout), sizeof(line));
		int w = (int)strlen(line)*glyph;
		int x = left + (width-w)/2;
		Draw_Fill(x-glyph, y, w+2*glyph, glyph*3/2, PP_UI_SURFACE);
		Draw_Fill(x-glyph, y, Q_max(1,glyph/5), glyph*3/2, PP_UI_BRASS);
		if (i)
			DrawStringScaled(x, y+glyph/4, line, glyph/8.f);
		else
			DrawAltStringScaled(x, y+glyph/4, line, glyph/8.f);
		y += glyph*3/2;
	}
}

/* The corner bar shows these numbers and icons of the status bar already. */
static qboolean corner_bar_drawn;

/* Read the stock help computer layout without scaling its 320-wide text.
 * Other server layouts still use the normal layout interpreter. */
static qboolean
SCR_HandheldHelp(char *layout, int x, int y, int w, int h)
{
	char lines[6][256];
	char *cursor = layout;
	const char *prefix = "xv 32 yv 8 picn help ";
	if (!SCR_SmallPanel(w) || strncmp(cursor, prefix, strlen(prefix))) return false;
	cursor += strlen(prefix);
	for (int i = 0; i < ARRLEN(lines); ++i)
	{
		if (strcmp(COM_Parse(&cursor), "xv")) return false;
		COM_Parse(&cursor);
		if (strcmp(COM_Parse(&cursor), "yv")) return false;
		COM_Parse(&cursor);
		if (strcmp(COM_Parse(&cursor), i >= 1 && i <= 3 ? "cstring2" : "string2")) return false;
		Q_strlcpy(lines[i], COM_Parse(&cursor), sizeof(lines[i]));
	}
	Draw_Fill(x, y, w, h, PP_UI_SURFACE);
	int top = SCR_PanelText(x, y + 4, w, 10, 1, lines[0], true);
	top = SCR_PanelText(x + 4, top, w - 8, w >= 224 ? 12 : 8, 2, lines[1], false);
	Draw_Fill(x + 4, top, w - 8, 1, PP_UI_BRASS);
	int bottom = y + h - 30;
	int glyph = (strlen(lines[2]) + strlen(lines[3]) <= 200 && w >= 224) ? 10 : 8;
	for (int i = 2; i <= 3; ++i)
	{
		top += 5;
		top = SCR_PanelText(x + 5, top, w - 10, glyph, (bottom - top) / (glyph + 2), lines[i], false);
	}
	int kills, monsters, goals, total, secrets, possible;
	if (sscanf(lines[5], "%d/%d %d/%d %d/%d", &kills, &monsters, &goals, &total, &secrets, &possible) == 6)
	{
		const char *names[] = {"KILLS", "GOALS", "SECRETS"};
		int counts[] = {kills, goals, secrets}, totals[] = {monsters, total, possible};
		Draw_Fill(x, bottom, w, 30, PP_UI_ROW);
		for (int i = 0; i < 3; i++)
		{
			int col = x + i * w / 3;
			SCR_PanelText(col, bottom + 3, w / 3, 8, 1, names[i], true);
			SCR_PanelText(col, bottom + 15, w / 3, w >= 224 ? 10 : 8, 1,
				va("%d/%d", counts[i], totals[i]), false);
		}
	}
	return true;
}

static void
SCR_ExecuteViewportLayout(char *s, const frame_t *frame, int playernum,
	int left, int top, int width, int height, float scale)
{
	handheld_score_t scores[DM_TABLE_ROWS];
	int score_count = 0;
	qboolean handheld = SCR_UseHandheldScores(width, height);
	int x, y;

	if ((cls.state != ca_active) || !cl.refresh_prepped)
	{
		return;
	}

	if (!frame)
	{
		frame = &cl.frame;
	}

	if (!s || !s[0])
	{
		return;
	}

	if (SCR_HandheldHelp(s, left, top, width, height)) return;
	if (!strncmp(s, "basehint ", 9))
	{
		SCR_BaseHint(s + 9, frame, left, top, width, height);
		return;
	}
	if (!strncmp(s, "rangehud ", 9))
	{
		SCR_RangeHUD(s + 9, left, top, width, height);
		return;
	}

	x = left;
	y = top;

	while (s)
	{
		const char *token;

		token = COM_Parse(&s);

		if (!strcmp(token, "xl"))
		{
			token = COM_Parse(&s);
			x = left + scale * (int)strtol(token, (char **)NULL, 10);
			continue;
		}

		if (!strcmp(token, "xr"))
		{
			token = COM_Parse(&s);
			x = left + width + scale * (int)strtol(token, (char **)NULL, 10);
			continue;
		}

		if (!strcmp(token, "xv"))
		{
			token = COM_Parse(&s);
			x = left + width / 2 - scale * 160 + scale * (int)strtol(token, (char **)NULL, 10);
			continue;
		}

		if (!strcmp(token, "yt"))
		{
			token = COM_Parse(&s);
			y = top + scale * (int)strtol(token, (char **)NULL, 10);
			continue;
		}

		if (!strcmp(token, "yb"))
		{
			token = COM_Parse(&s);
			y = top + height + scale * (int)strtol(token, (char **)NULL, 10);
			continue;
		}

		if (!strcmp(token, "yv"))
		{
			token = COM_Parse(&s);
			y = top + height / 2 - scale * 120 + scale * (int)strtol(token, (char **)NULL, 10);
			continue;
		}

		if (!strcmp(token, "pic"))
		{
			int index, value;

			/* draw a pic from a stat number */
			token = COM_Parse(&s);
			index = (int)strtol(token, (char **)NULL, 10);

			if (corner_bar_drawn && (index == STAT_HEALTH_ICON || index == STAT_AMMO_ICON ||
				index == STAT_ARMOR_ICON || index == STAT_SELECTED_ICON))
			{
				continue;
			}

			if ((index < 0) || (index >= MAX_STATS))
			{
				Com_DPrintf("%s: bad stats index %d (0x%x) in pic\n",
					__func__, index, index);
				continue;
			}

			value = frame->playerstate.stats[index];

			if (frame->playerstate.pmove.pm_type == PM_VEHICLE && index == STAT_HEALTH_ICON)
			{
				SCR_AddDirtyPoint(x, y);
				SCR_AddDirtyPoint(x + (int)(32 * scale), y + (int)(16 * scale));
				DrawStringScaled(x, y + (int)(8 * scale), "HULL", scale);
				continue;
			}

			if (value < 0 || value >= MAX_IMAGES)
			{
				Com_DPrintf("%s: Pic %d out of range in pic\n",
					__func__, value);
				continue;
			}

			if (cl.configstrings[CS_IMAGES + value][0] != '\0')
			{
				const char *text;
				int w, h;

				text = cl.configstrings[CS_IMAGES + value];
				Draw_GetPicSize(&w, &h, text);
				if (w > 0 && h > 0)
				{
					SCR_AddDirtyPoint(x, y);
					SCR_AddDirtyPoint(x + (w - 1) * scale, y + (h - 1) * scale);
					Draw_PicScaled(x, y, text, scale);
				}
			}

			continue;
		}

		if (!strcmp(token, "client"))
		{
			/* draw a deathmatch client block */
			int score, ping, time, value;
			clientinfo_t *ci;

			token = COM_Parse(&s);
			x = left + width / 2 - scale * 160 + scale * (int)strtol(token, (char **)NULL, 10);
			token = COM_Parse(&s);
			y = top + height / 2 - scale * 120 + scale * (int)strtol(token, (char **)NULL, 10);
			SCR_AddDirtyPoint(x, y);
			SCR_AddDirtyPoint(x + scale * 159, y + scale * 31);

			token = COM_Parse(&s);
			value = (int)strtol(token, (char **)NULL, 10);

			if ((value >= MAX_CLIENTS) || (value < 0))
			{
				Com_DPrintf("%s: client >= MAX_CLIENTS in client\n", __func__);
				continue;
			}

			ci = &cl.clientinfo[value];

			token = COM_Parse(&s);
			score = (int)strtol(token, (char **)NULL, 10);

			token = COM_Parse(&s);
			ping = (int)strtol(token, (char **)NULL, 10);

			token = COM_Parse(&s);
			time = (int)strtol(token, (char **)NULL, 10);

			/* The server sends two columns of 160-pixel player cards. Keep
			 * its sorted order but use the full panel width on Gamebird. */
			if (handheld)
			{
				if (score_count < ARRLEN(scores))
				{
					scores[score_count++] = (handheld_score_t){
						ci->name, score, ping, time, value == playernum ? 0 : -1};
				}
				continue;
			}

			unsigned title = ci->style & BAG_TITLES;
			if (title)
			{
				Draw_Fill(x + scale*32, y, scale*126, scale*31, PP_UI_ROW);
				Draw_Fill(x + scale*32, y, scale*2, scale*31, title == BAG_MARSHAL ? PP_UI_BRASS : 116);
				DrawStringScaled(x + scale*36, y, va("%.15s", ci->name), scale);
				DrawAltStringScaled(x + scale*36, y + scale*8, title == BAG_MARSHAL ? "MARSHAL" : "COLLECTOR", scale);
				DrawAltStringScaled(x + scale*36, y + scale*16, va("Score: %d", score), scale);
				DrawStringScaled(x + scale*36, y + scale*24, va("%dms  %dmin", ping, time), scale);
			}
			else
			{
				DrawAltStringScaled(x + scale * 32, y, ci->name, scale);
				DrawAltStringScaled(x + scale * 32, y + scale * CHAR_SIZE, "Score: ", scale);
				DrawAltStringScaled(x + scale * (32 + 7 * CHAR_SIZE), y + scale * CHAR_SIZE, va("%i", score), scale);
				DrawStringScaled(x + scale * 32, y + scale * 16, va("Ping:  %i", ping), scale);
				DrawStringScaled(x + scale * 32, y + scale * 24, va("Time:  %i", time), scale);
			}

			if (!ci->icon)
			{
				ci = &cl.baseclientinfo;
			}

			Draw_PicScaled(x, y, ci->iconname, scale);
			if (title) Draw_StretchPic(x + scale*16, y + scale*16, scale*16, scale*16,
				title == BAG_MARSHAL ? "bags/badge7.png" : "bags/badge6.png");
			continue;
		}

		if (!strcmp(token, "ctf"))
		{
			/* draw a ctf client block */
			int score, ping, value;
			clientinfo_t *ci;
			char block[80];

			token = COM_Parse(&s);
			x = left + width / 2 - scale * 160 + scale*(int)strtol(token, (char **)NULL, 10);
			token = COM_Parse(&s);
			y = top + height / 2 - scale * 120 + scale*(int)strtol(token, (char **)NULL, 10);
			SCR_AddDirtyPoint(x, y);
			SCR_AddDirtyPoint(x + scale * 159, y + scale * 31);

			token = COM_Parse(&s);
			value = (int)strtol(token, (char **)NULL, 10);

			if ((value >= MAX_CLIENTS) || (value < 0))
			{
				Com_DPrintf("%s: client >= MAX_CLIENTS in client\n", __func__);
				continue;
			}

			ci = &cl.clientinfo[value];

			token = COM_Parse(&s);
			score = (int)strtol(token, (char **)NULL, 10);

			token = COM_Parse(&s);
			ping = (int)strtol(token, (char **)NULL, 10);

			if (ping > 999)
			{
				ping = 999;
			}

			if (ci->style & BAG_TITLES)
			{
				Draw_StretchPic(x + scale*64, y, scale*8, scale*8,
					ci->style & BAG_MARSHAL ? "bags/badge7.png" : "bags/badge6.png");
				sprintf(block, "%3d %3d  %-11.11s", score, ping, ci->name);
			}
			else sprintf(block, "%3d %3d %-12.12s", score, ping, ci->name);

			if (value == playernum)
			{
				DrawAltStringScaled(x, y, block, scale);
			}

			else
			{
				DrawStringScaled(x, y, block, scale);
			}

			continue;
		}

		if (!strcmp(token, "picn"))
		{
			int w, h;

			/* draw a pic from a name */
			token = COM_Parse(&s);
			if (handheld && (!strcmp(token, "tag1") || !strcmp(token, "tag2")))
			{
				continue; /* The table marks the local row itself. */
			}
			Draw_GetPicSize(&w, &h, token);
			if (w > 0 && h > 0)
			{
				SCR_AddDirtyPoint(x, y);
				SCR_AddDirtyPoint(x + scale * (w - 1), y + scale * (h - 1));
			}
			Draw_PicScaled(x, y, token, scale);
			continue;
		}

		if (!strcmp(token, "num"))
		{
			int value, width;

			/* draw a number */
			token = COM_Parse(&s);
			width = (int)strtol(token, (char **)NULL, 10);
			token = COM_Parse(&s);
			if (corner_bar_drawn && (int)strtol(token, (char **)NULL, 10) == STAT_FRAGS)
			{
				continue;
			}
			value = frame->playerstate.stats[(int)strtol(token, (char **)NULL, 10)];
			SCR_DrawFieldScaled(x, y, 0, width, value, scale);
			continue;
		}

		if (corner_bar_drawn && (!strcmp(token, "hnum") || !strcmp(token, "anum") || !strcmp(token, "rnum")))
		{
			continue;
		}

		if (!strcmp(token, "hnum"))
		{
			/* health number */
			int color, value, width;

			width = 3;
			value = frame->playerstate.stats[STAT_HEALTH];

			if (value > 25)
			{
				color = 0;  /* green */
			}
			else if (value > 0)
			{
				color = (frame->serverframe >> 2) & 1; /* flash */
			}
			else
			{
				color = 1;
			}

			if (frame->playerstate.stats[STAT_FLASHES] & 1)
			{
				Draw_PicScaled(x, y, "field_3", scale);
			}

			SCR_DrawFieldScaled(x, y, color, width, value, scale);
			continue;
		}

		if (!strcmp(token, "anum"))
		{
			/* ammo number */
			int color, value, width;

			width = 3;
			value = frame->playerstate.stats[STAT_AMMO];

			if (value > 5)
			{
				color = 0; /* green */
			}
			else if (value >= 0)
			{
				color = (frame->serverframe >> 2) & 1; /* flash */
			}
			else
			{
				continue; /* negative number = don't show */
			}

			if (frame->playerstate.stats[STAT_FLASHES] & 4)
			{
				Draw_PicScaled(x, y, "field_3", scale);
			}

			SCR_DrawFieldScaled(x, y, color, width, value, scale);
			continue;
		}

		if (!strcmp(token, "rnum"))
		{
			/* armor number */
			int color, value, width;

			width = 3;
			value = frame->playerstate.stats[STAT_ARMOR];

			if (value < 1)
			{
				continue;
			}

			color = 0; /* green */

			if (frame->playerstate.stats[STAT_FLASHES] & 2)
			{
				Draw_PicScaled(x, y, "field_3", scale);
			}

			SCR_DrawFieldScaled(x, y, color, width, value, scale);
			continue;
		}

		if (!strcmp(token, "stat_string"))
		{
			int index;

			token = COM_Parse(&s);
			index = (int)strtol(token, (char **)NULL, 10);

			if ((index < 0) || (index >= MAX_STATS))
			{
				Com_DPrintf("%s: bad stats index %d (0x%x) in stat_string\n",
					__func__, index, index);
				continue;
			}

			index = frame->playerstate.stats[index];

			if ((index < 0) || (index >= MAX_CONFIGSTRINGS))
			{
				Com_DPrintf("%s: bad stats index %d (0x%x) in stat_string\n",
					__func__, index, index);
				continue;
			}

			DrawStringScaled(x, y, cl.configstrings[index], scale);
			continue;
		}

		if (!strcmp(token, "cstring"))
		{
			token = COM_Parse(&s);
			DrawHUDStringScaled(token, x, y, 320, 0, scale); // FIXME: or scale 320 here?
			continue;
		}

		if (!strcmp(token, "string"))
		{
			token = COM_Parse(&s);
			DrawStringScaled(x, y, token, scale);
			continue;
		}

		if (!strcmp(token, "cstring2"))
		{
			token = COM_Parse(&s);
			DrawHUDStringScaled(token, x, y, 320, 0x80, scale); // FIXME: or scale 320 here?
			continue;
		}

		if (!strcmp(token, "string2"))
		{
			token = COM_Parse(&s);
			DrawAltStringScaled(x, y, token, scale);
			continue;
		}

		if (!strcmp(token, "if"))
		{
			int index, value;

			/* draw a number */
			token = COM_Parse(&s);
			index = (int)strtol(token, (char **)NULL, 10);

			if ((index < 0) || (index >= MAX_STATS))
			{
				Com_DPrintf("%s: bad stats index %d (0x%x) in if\n",
					__func__, index, index);
				value = 0;
			}
			else
			{
				value = frame->playerstate.stats[index];
			}

			if (!value)
			{
				/* skip to endif */
				while (s && strcmp(token, "endif"))
				{
					token = COM_Parse(&s);
				}
			}

			continue;
		}

		if (!strcmp(token, "endif") || !token[0])
		{
			/* just skip endif and empty line */
			continue;
		}

		Com_DPrintf("%s: Unknown token: %s\n", __func__, token);
	}
	if (score_count)
	{
		SCR_DrawHandheldScores(scores, score_count, left, top, width, height);
	}
}

static const char *
SCR_HUDStatIcon(int index)
{
	return index > 0 && index < MAX_IMAGES ? cl.configstrings[CS_IMAGES + index] : "";
}

static void
SCR_DrawHUDCount(int x, int y, const char *icon, const char *label, const char *count,
	qboolean right_aligned, float scale, float count_scale)
{
	int icon_w = 0, icon_h = 0;
	float icon_scale = scale;
	int digits = strlen(count);
	int count_w = (int)(digits * CHARACTER_WIDTH * count_scale);
	int count_h = (int)(HUD_DIGIT_HEIGHT * count_scale);
	int row_h = (int)(HUD_STAT_ICON_SIZE * scale);
	int label_h = (int)(8 * scale);
	int label_w = 0;
	int gap, width, count_x, icon_x;

	if (scale <= 0)
	{
		return;
	}

	if (icon[0])
	{
		Draw_GetPicSize(&icon_w, &icon_h, icon);
	}
	if (icon_w > 0 && icon_h > 0)
	{
		icon_scale = HUD_STAT_ICON_SIZE * scale / Q_max(icon_w, icon_h);
		icon_w = (int)(icon_w * icon_scale);
		icon_h = (int)(icon_h * icon_scale);
	}
	else
	{
		icon_w = icon_h = 0;
		if (!label)
		{
			return;
		}
		label_w = (int)(strlen(label) * 8 * scale);
	}

	gap = (int)(4 * scale);
	width = count_w + gap + icon_w + label_w;
	if (right_aligned)
	{
		x -= width;
	}
	count_x = right_aligned ? x : x + icon_w + label_w + gap;
	icon_x = right_aligned ? x + count_w + gap : x;
	SCR_AddDirtyPoint(x, y);
	SCR_AddDirtyPoint(x + width - 1, y + row_h - 1);
	SCR_DrawNumberScaled(count_x, y + (row_h - count_h) / 2, 0, count, digits, count_scale);
	if (icon_w > 0)
	{
		Draw_PicScaled(icon_x, y + (row_h - icon_h) / 2, icon, icon_scale);
	}
	else if (label_w > 0)
	{
		DrawStringScaled(icon_x, y + (row_h - label_h) / 2, label, scale);
	}
}

void
SCR_DrawHUDStat(int x, int y, int icon_index, const char *label, int value,
	qboolean right_aligned, float scale)
{
	SCR_DrawHUDCount(x, y, SCR_HUDStatIcon(icon_index), label, va("%d", value),
		right_aligned, scale, scale);
}

/* Pre-filtered thumbnails keep the inventory and HUD legible at 13–24px.
 * The Quartermaster preview uses the full-size catalog photograph. */
typedef struct
{
	const char *icon, *portrait;
} loadout_art_t;

#define LOADOUT_ART(key) {"pp_" key ".png", "pp_qm_" key ".jpg"}
static const loadout_art_t perk_art[PERK_COUNT] = {
	[PERK_ITEM_MAGNET] = LOADOUT_ART("perk_magnet"),
	[PERK_SPRUE_SPREE] = LOADOUT_ART("perk_spree"),
	[PERK_STICKY_BOOTS] = LOADOUT_ART("perk_boots"),
	[PERK_SALVAGE] = LOADOUT_ART("perk_salvage"),
	[PERK_PARACHUTE] = LOADOUT_ART("perk_parachute"),
	[PERK_STRAPPED] = LOADOUT_ART("perk_strapped"),
	[PERK_GRENADIER] = LOADOUT_ART("perk_grenadier"),
	[PERK_GRAPPLING_HOOK] = LOADOUT_ART("perk_hook"),
	[PERK_DUAL_PISTOLS] = LOADOUT_ART("perk_pistols"),
	[PERK_CRACKSHOT] = LOADOUT_ART("perk_crackshot")
};
static const loadout_art_t ultimate_art[ULT_COUNT] = {
	[ULT_RESUPPLY] = LOADOUT_ART("ult_resupply"),
	[ULT_MEDIC] = LOADOUT_ART("ult_medic"),
	[ULT_ULTRASPEED] = LOADOUT_ART("ult_speed"),
	[ULT_MOUNTED] = LOADOUT_ART("ult_mounted"),
	[ULT_HARD_SHELL] = LOADOUT_ART("ult_shell"),
	[ULT_SHOCKWAVE] = LOADOUT_ART("ult_shockwave"),
	[ULT_POWER_SURGE] = LOADOUT_ART("ult_surge"),
	[ULT_AIR_SUPPORT] = LOADOUT_ART("ult_air"),
	[ULT_BATTLE_TANK] = LOADOUT_ART("ult_tank"),
	[ULT_HELICOPTER] = LOADOUT_ART("ult_heli")
};
static const loadout_art_t mutation_art[MUT_COUNT] = {
	[MUT_LUNGE] = LOADOUT_ART("mut_lunge"),
	[MUT_LEAP] = LOADOUT_ART("mut_leap"),
	[MUT_TOXIC_FUMES] = LOADOUT_ART("mut_toxic_fumes"),
	[MUT_FEAST] = LOADOUT_ART("mut_feast"),
	[MUT_BLOAT] = LOADOUT_ART("mut_bloat"),
	[MUT_CLAWED_FEET] = LOADOUT_ART("mut_clawed_feet"),
	[MUT_VOLATILE_SPORES] = LOADOUT_ART("mut_volatile_spores"),
	[MUT_CARAPACE] = LOADOUT_ART("mut_carapace"),
	[MUT_TENTACLES] = LOADOUT_ART("mut_tentacles"),
	[MUT_UNNATURAL_SENSES] = LOADOUT_ART("mut_unnatural_senses")
};
static const loadout_art_t zombie_ultimate_art[ZULT_COUNT] = {
	[ZULT_VOMIT] = LOADOUT_ART("zult_vomit"),
	[ZULT_RAGE] = LOADOUT_ART("zult_rage"),
	[ZULT_INVISIBILITY] = LOADOUT_ART("zult_invisibility"),
	[ZULT_WINGS] = LOADOUT_ART("zult_wings"),
	[ZULT_QUANTUM_TUNNELING] = LOADOUT_ART("zult_quantum_tunneling"),
	[ZULT_MONSTROSITY] = LOADOUT_ART("zult_monstrosity")
};
/* Keep campaign badges and the Quartermaster's inspection panel in sync. */
static const loadout_art_t *
SCR_CampaignPerkArt(int id)
{
	static const loadout_art_t first_aid = {"pp_qm_supply_health.jpg", "pp_qm_supply_health.jpg"};
	static const loadout_art_t diver = {"pp_qm_vest_1.jpg", "pp_qm_vest_1.jpg"};
	static const loadout_art_t thermal = LOADOUT_ART("perk_thermal");
	switch (id)
	{
		case CP_MEDIC: return &first_aid;
		case CP_SALVAGE: return &perk_art[PERK_SALVAGE];
		case CP_SCAVENGER: return &ultimate_art[ULT_RESUPPLY];
		case CP_DIVER: return &diver;
		case CP_THERMAL: return &thermal;
		default: return &perk_art[PERK_CRACKSHOT];
	}
}
#undef LOADOUT_ART

/* Each movement ability has its own status under the badges. The server
 * reports actual takeoff, landing and dash timers for this player. */
static void
SCR_DrawZombieMovement(const player_state_t *ps, int x, int y, int side)
{
	int perks = ps->stats[STAT_DM_PERKS];
	int count = !!(perks & (1 << MUT_LUNGE)) + !!(perks & (1 << MUT_LEAP));
	if (!count) return;

	int glyph = Q_min(Q_max(8, side / 3), (11 * side - 5 * count) / (12 * count));
	int width = 12 * glyph + 4;
	int bar = Q_max(1, glyph / 4);
	int height = glyph + bar + 4;
	for (int i = MUT_LUNGE; i <= MUT_LEAP; ++i)
	{
		if (!(perks & (1 << i))) continue;
		char label[24];
		int percent = 0;
		if (i == MUT_LEAP)
		{
			int state = ps->stats[STAT_LEAP];
			const char *status = state == LEAP_READY ? "READY" : state == LEAP_ACTIVE ? "ACTIVE" :
				state == LEAP_RELEASE ? "RELEASE" : "WAIT";
			Com_sprintf(label, sizeof(label), "Leap %s", status);
			if (state == LEAP_READY || state == LEAP_ACTIVE) percent = 100;
		}
		else
		{
			int ticks = ps->stats[STAT_LUNGE];
			if (ticks >= Z_LUNGE_BLOCKED)
				Q_strlcpy(label, "Lunge WAIT", sizeof(label));
			else if (ticks < 0)
			{
				Q_strlcpy(label, "Lunge HOLD", sizeof(label));
				percent = 100 + ticks * 100 / Z_LUNGE_WINDUP;
			}
			else
			{
				if (ticks) Com_sprintf(label, sizeof(label), "Lunge %d.%ds", ticks / 10, ticks % 10);
				else Q_strlcpy(label, "Lunge READY", sizeof(label));
				percent = 100 - ticks * 100 / Z_LUNGE_RECOVERY;
			}
		}
		Draw_Fill(x, y, width, height, PP_UI_SURFACE);
		DrawStringScaled(x + 2, y + 1, label, glyph / 8.0f);
		Draw_Fill(x + 2, y + glyph + 2, width - 4, bar, PP_UI_EDGE);
		if (percent > 0)
			Draw_Fill(x + 2, y + glyph + 2, (width - 4) * percent / 100, bar, PP_UI_BRASS);
		SCR_AddDirtyPoint(x, y);
		SCR_AddDirtyPoint(x + width - 1, y + height - 1);
		x += width + 1;
	}
}

/* A nonzero dock width keeps a TV split's badges and charge on a single
 * baseline. All other displays retain the original wrapping and scale. */
static void
SCR_DrawLoadout(const player_state_t *ps, int slot, int x, int y, float scale, int dock)
{
	int ultimate = ps->stats[STAT_DM_ULTIMATE];
	int perks = ps->stats[STAT_DM_PERKS];
	qboolean campaign = !(ps->stats[STAT_LAYOUTS] & LAYOUT_DEATHMATCH);
	int ranks = campaign ? ps->stats[STAT_CAMPAIGN_RANKS] : 0;
	if (scale <= 0 || (campaign && ((ps->stats[STAT_LAYOUTS] & LAYOUT_QUARTERMASTER) ||
		ps->stats[STAT_SPECTATOR] || (!ranks && !perks && !ultimate))))
	{
		return;
	}
	int side = Q_max(10, (int)(24 * scale));
	qboolean split_panel = slot >= 0 && SCR_SmallPanel(viddef.width);
	if (split_panel) side = Q_max(side, 11);
	/* Fit custom matches with more than seven perks on the icon row. */
	int equipped = 0;
	for (unsigned bits = (unsigned short)perks; bits; bits &= bits - 1) equipped++;
	if (slot < 0 && SCR_SmallPanel(viddef.width) && equipped > 7)
		side = Q_min(side, Q_max(10, (viddef.width - x - 66) / equipped - 1));
	int gap = Q_max(1, side / 8);
	int left = x;
	int drawn = 0;
	qboolean handheld = slot < 0 && scr_gamebird_hud && scr_gamebird_hud->value;
	/* Leave the right corner free for the throwable and sprue counts. */
	int columns = handheld ? Q_max(1, (viddef.width - left - 4 - (int)(84 * scale)) / (side + gap)) : INT_MAX;
	if (split_panel) columns = 8;
	if (handheld && equipped > 7) columns = equipped;

	int pitch = side + gap;
	if (dock)
	{
		int count = equipped;
		for (unsigned bits = (unsigned short)ranks; bits; bits >>= 2)
			count += !!(bits & 3);
		/* Reserve the ultimate badge and a full twelve-character label,
		 * even when a custom ruleset enables all ten perks. */
		int free_width = dock - (ultimate ? pitch + 96 + 2 * gap : 0);
		if (count) pitch = Q_min(pitch, free_width / count);
	}
	int badge = dock ? pitch - Q_max(1, pitch / 10) : side;

	for (int id = 1; ranks && id < CP_COUNT; id++, ranks >>= 2)
	{
		int rank = ranks & 3;
		if (!rank) continue;
		Draw_StretchPic(x, y + side - badge, badge, badge, SCR_CampaignPerkArt(id)->icon);
		for (int j = 0; j < rank; j++)
			Draw_Fill(x + j * badge / 3, y + side - gap, Q_max(1, badge / 3 - 1), gap, PP_UI_BRASS);
		x += pitch;
		drawn++;
	}
	qboolean zombie = PP_InfectedView(ps->stats);
	for (int i = 0; i < (zombie ? MUT_COUNT : PERK_COUNT); i++)
	{
		if (perks & (1 << i))
		{
			if (drawn && drawn % columns == 0)
			{
				x = left;
				y += side + gap;
			}
			Draw_StretchPic(x, y + side - badge, badge, badge, zombie ? mutation_art[i].icon : perk_art[i].icon);
			x += pitch;
			drawn++;
		}
	}
	/* Larger server loadouts need a separate row for the meter. */
	if (!dock && drawn > DM_MAX_PERKS && ultimate)
	{
		SCR_AddDirtyPoint(left, y);
		SCR_AddDirtyPoint(x, y + side);
		x = left;
		y += side + gap;
		if (handheld && SCR_SmallPanel(viddef.width))
		{
			/* The timer and wallet occupy the ends of the second row. */
			x = 56;
			y = 28;
			side = 18;
			gap = 2;
		}
	}
	if (zombie && ps->stats[STAT_OBJECTIVE] == ROUND_LIVE &&
		!ps->stats[STAT_SPECTATOR] && !ps->stats[STAT_CHASE] && ps->stats[STAT_HEALTH] > 0 &&
		ps->pmove.pm_type == PM_NORMAL && !(ps->stats[STAT_LAYOUTS] & (3 | LAYOUT_QUARTERMASTER)))
	{
		/* In TV splits the bottom row is occupied. Leave the line above
		 * it available to scores, and stack movement timers above that. */
		int next = dock ? y - 56 : y + side + gap;
		if (handheld)
		{
			/* Use the space below the objective strip for ability timers. */
			next = Q_max(next, SCR_SmallPanel(viddef.width) ? 88 : 4 + (int)(72 * scale) + 14);
		}
		SCR_DrawZombieMovement(ps, left, next, side);
	}
	if (!drawn && !ultimate) return;
	if (ultimate > ULT_NONE && ultimate < (zombie ? ZULT_COUNT : ULT_COUNT))
	{
		int duration = campaign ? CP_ULT_SECONDS :
			zombie ? Z_UltimateDuration(ultimate) : DM_UltimateDuration(ultimate);
		int charge = Q_clamp(ps->stats[STAT_DM_CHARGE], -duration, 100);
		int percent = charge < 0 ? -charge * 100 / duration : charge;
		int length = dock ? 96 : side * 4;
		int bar = Q_max(2, side / 4);
		/* Keep the native 8px font intact on a 240px Game Bird screen. */
		int glyph = Q_max(8, side / 3);
		qboolean flash = charge == 100 && (cls.realtime / 350) % 2;
		char label[32];

		Draw_StretchPic(x, y, side, side, zombie ? zombie_ultimate_art[ultimate].icon : ultimate_art[ultimate].icon);
		x += side + gap;
		if (charge < 0)
		{
			Com_sprintf(label, sizeof(label), side < 22 ? "ON  %ds" : "ACTIVE  %ds", -charge);
		}
		else if (charge == 100)
		{
			const char *hint = CL_UltimateHint(slot);
			if (ps->stats[STAT_SPECTATOR] || ps->pmove.pm_type == PM_VEHICLE ||
				(ps->stats[STAT_LAYOUTS] & LAYOUT_HELICOPTER_PILOT))
			{
				Q_strlcpy(label, "READY", sizeof(label));
			}
			else
			{
				Com_sprintf(label, sizeof(label), strlen(hint) > 6 ? "%.12s" : "READY %s", hint);
			}
		}
		else
		{
			Com_sprintf(label, sizeof(label), "ULT  %d%%", charge);
		}
		if (split_panel && side <= 12)
		{
			if (charge < 0) Com_sprintf(label, sizeof(label), "%ds", -charge);
			else if (charge < 100) Com_sprintf(label, sizeof(label), "%d%%", charge);
			else
			{
				if (strlen(label) > 8) Q_strlcpy(label, "READY", sizeof(label));
				length = Q_max(length, 8 * (int)strlen(label));
			}
		}
		int filled = percent * length / 100;
		Draw_Fill(x, y, length + 2 * gap, side, PP_UI_SURFACE);
		x += gap;
		int chars = Q_max(1, (int)strlen(label));
		glyph = Q_min(glyph, Q_min(length / chars, side - bar - gap));
		DrawStringScaled(x + (length - chars * glyph) / 2, y + (side - bar - glyph - gap) / 2,
			label, glyph / 8.0f);
		Draw_Fill(x, y + side - gap - bar, length, bar, PP_UI_EDGE);
		if (filled)
		{
			Draw_Fill(x, y + side - gap - bar, filled, bar,
				flash ? 252 : charge < 0 ? 105 : PP_UI_BRASS);
		}
		x += length + gap;
	}
	SCR_AddDirtyPoint(left, y);
	SCR_AddDirtyPoint(x, y + side);
}

void
SCR_DrawLoadoutHUD(const player_state_t *ps, int slot, int x, int y, float scale)
{
	SCR_DrawLoadout(ps, slot, x, y, scale, 0);
}

enum { TV_BADGE_SIZE = 20, TV_BOTTOM_GAP = 6, TV_WEAPON_SPACE = 48 };

void
SCR_DrawTVLoadout(const player_state_t *ps, int slot, const ss_viewport_t *hud)
{
	SCR_DrawLoadout(ps, slot, hud->x, hud->y + hud->h - TV_BOTTOM_GAP - TV_BADGE_SIZE,
		TV_BADGE_SIZE / 24.f, hud->w - TV_WEAPON_SPACE);
}

void
SCR_DrawGrenadeHUD(const player_state_t *ps, int right, int y, float scale)
{
	const char *icon = SCR_HUDStatIcon(ps->stats[STAT_GRENADE_ICON]);

	/* Other game modules may use this stat slot for a different purpose. */
	if (strcmp(icon, "a_grenades") && strcmp(icon, "a_spores") &&
		strncmp(icon, "a_throwable_", sizeof("a_throwable_") - 1))
	{
		return;
	}

	SCR_DrawHUDCount(right, y, icon, NULL, va("%d", ps->stats[STAT_GRENADES]),
		true, scale, scale);
}

void
SCR_DrawSpruesHUD(const player_state_t *ps, int right, int y, float scale, qboolean compact)
{
	const char *icon = SCR_HUDStatIcon(ps->stats[STAT_SPRUES_ICON]);
	uint32_t balance;

	if (strcmp(icon, PP_SPRUES_ICON))
	{
		return;
	}

	balance = ((uint32_t)(uint16_t)ps->stats[STAT_SPRUES_HIGH] << 16) |
		(uint16_t)ps->stats[STAT_SPRUES_LOW];
	SCR_DrawHUDCount(right, y, icon, NULL, va("%u", (unsigned)balance),
		true, scale, compact ? Q_min(scale, Q_max(0.5f, scale * 0.5f)) : scale);
}

/* Return the actual height, including wrapped directions and trim. */
static int
SCR_DrawStrip(const char *label, int x, int y, int width, float scale)
{
	int len = strlen(label);
	if (SCR_SmallPanel(width))
	{
		int glyph = width < 224 ? 8 : 10;
		const char *newline = strchr(label, '\n');
		if (newline) glyph = Q_clamp((width - 6) / Q_max(1, (int)(newline - label)), 8, glyph);
		while (glyph > 8)
		{
			int n;
			const char *second = SCR_CenterLine(label, (width - 6) / glyph, &n);
			if ((int)strlen(second) * glyph <= width - 6) break;
			glyph--;
		}
		int columns = (width - 6) / glyph;
		int rows = 0;
		for (const char *line = label; *line && rows < 3; rows++)
		{
			int n;
			line = SCR_CenterLine(line, columns, &n);
		}
		if (!rows) return 0;
		int w = Q_min(width, len * glyph + 6);
		x += (width - w) / 2;
		int h = rows * (glyph + 2) + 2;
		Draw_Fill(x, y, w, h, PP_UI_SURFACE);
		Draw_Fill(x, y + h - 1, w, 1, PP_UI_BRASS);
		SCR_PanelText(x + 3, y + 2, w - 6, glyph, rows, label, false);
		return h;
	}
	int glyph = Q_min((width - 8) / (len + 1), Q_max(6, (int)(8 * scale)));
	if (glyph < 4) return 0;
	int w = (len + 1) * glyph;
	x += (width - w) / 2;
	Draw_Fill(x, y, w, glyph * 3 / 2, PP_UI_SURFACE);
	Draw_Fill(x, y + glyph * 3 / 2, w, 1, PP_UI_BRASS);
	DrawStringScaled(x + glyph / 2, y + glyph / 4, label, glyph / 8.0f);
	return glyph * 3 / 2 + 1;
}

static qboolean SCR_MatchStripHidden(const player_state_t *ps);

/* Zero when the view has no objective. */
int
SCR_DrawObjective(const player_state_t *ps, int x, int y, int width, float scale)
{
	const short *stats = ps->stats;
	int mode = stats[STAT_MATCH_MODE], state = stats[STAT_OBJECTIVE];
	qboolean tiny = SCR_SmallPanel(width) && width < 224;
	int seconds = stats[STAT_OBJECTIVE_TIME], target = -1;
	char label[80];
	if (!mode || scale <= 0 || (stats[STAT_LAYOUTS] &
		(LAYOUT_DM_AWARDS | LAYOUT_QUARTERMASTER | LAYOUT_RESPAWN_SHOP)) || SCR_MatchStripHidden(ps)) return 0;
	if (mode == MATCH_HILL)
	{
		static const char *names[] = {"OPEN", "GREEN", "RED", "CONTESTED"};
		const char *status = state == HILL_GREEN && !(stats[STAT_LAYOUTS] & LAYOUT_TEAM_DEATHMATCH) ?
			"HELD" : names[state & 3];
		int item = stats[STAT_OBJECTIVE_B];
		const char *place = item > 0 && item < MAX_ITEMS ? cl.configstrings[CS_ITEMS + item] : "HILL";
		qboolean inside = stats[STAT_OBJECTIVE_B+1];
		if (SCR_SmallPanel(width) && !strcmp(place, "Double Barrel Shotgun"))
			place = "Double Barrel";
		Com_sprintf(label, sizeof(label), "%.16s  %s  %s", inside ? "ON HILL" : place,
			status, seconds ? va("%ds", seconds) : "FIXED");
		if (tiny)
			Com_sprintf(label, sizeof(label), "%s %s", inside ? "IN" : "HILL", (state & 3) == HILL_CONTESTED ? "CONTEST" : status);
		if (!inside)
			target = STAT_OBJECTIVE_A;
	}
	else if (mode == MATCH_CTF)
	{
		static const char *names[] = {"HOME", "DOWN", "TAKEN", "-"};
		int ours = ((state >> 4) & 3) == PP_TEAM_RED;
		int own = (state >> (2*ours)) & 3;
		if (state & CTF_CARRYING)
			Q_strlcpy(label, own == FLAG_HOME || (state & CTF_HOME_TARGET) ?
				"CARRYING / GO HOME" : "CARRYING / RECOVER OURS", sizeof(label));
		else
			Com_sprintf(label, sizeof(label), "G %s  R %s", names[state & 3], names[(state >> 2) & 3]);
		if (tiny && !(state & CTF_CARRYING))
			Com_sprintf(label, sizeof(label), "G%s R%s", names[state & 3], names[(state >> 2) & 3]);
		if (tiny && (state & CTF_CARRYING))
			Q_strlcpy(label, own == FLAG_HOME || (state & CTF_HOME_TARGET) ? "GO HOME" : "RECOVER OURS", sizeof(label));
		int point = (state & CTF_CARRYING) || own != FLAG_HOME ? ours : !ours;
		if (state & CTF_HOME_TARGET) point = !ours;
		target = STAT_OBJECTIVE_A + 3 * point;
	}
	else if (state == ROUND_WAITING)
		Q_strlcpy(label, stats[STAT_LAYOUTS] & LAYOUT_TEAM_DEATHMATCH ? "WAITING FOR BOTH TEAMS" : "WAITING FOR PLAYERS", sizeof(label));
	else if (state == ROUND_OVER)
		return 0; /* One shared result is drawn above all player views. */
	else if (state == ROUND_COUNTDOWN)
		Com_sprintf(label, sizeof(label), "ROUND STARTS IN %ds", seconds);
	else if (mode == MATCH_ZOMBIES)
	{
		char role[32] = "SURVIVE";
		if (PP_InfectedView(stats))
		{
			Com_sprintf(role, sizeof(role), "ZOMBIE +%d", stats[STAT_INFECTIONS]);
			if (stats[STAT_OBJECTIVE_A] == 1) target = STAT_OBJECTIVE_B;
		}
		else if (stats[STAT_OBJECTIVE_A] == 1)
			Q_strlcpy(role, "MARKED", sizeof(role));
		Com_sprintf(label, sizeof(label), "%s  %d LEFT  %d:%02d", role,
			stats[STAT_OBJECTIVE_A], seconds/60, seconds%60);
	}
	else
		Com_sprintf(label, sizeof(label), "%s  %d ALIVE  %d:%02d",
			stats[STAT_HEALTH] <= 0 ? "OUT" : "SURVIVAL", stats[STAT_OBJECTIVE_A], seconds/60, seconds%60);
	if (tiny && state == ROUND_LIVE && mode == MATCH_SURVIVAL)
		Com_sprintf(label, sizeof(label), "%s %d %d:%02d",
			stats[STAT_HEALTH] <= 0 ? "OUT" : "ALIVE", stats[STAT_OBJECTIVE_A], seconds / 60, seconds % 60);
	if (tiny && mode == MATCH_ZOMBIES && state == ROUND_LIVE && target >= 0)
		Q_strlcpy(label, "LAST SURVIVOR", sizeof(label));
	if (target >= 0)
	{
		vec3_t delta;
		for (int i = 0; i < 3; ++i)
			delta[i] = stats[target+i] - ps->pmove.origin[i] * .125f;
		float yaw = anglemod(atan2f(delta[1], delta[0]) * 180/M_PI - ps->viewangles[YAW]);
		int radius = stats[STAT_CTF_RADIUS] > 0 ? stats[STAT_CTF_RADIUS] : 48;
		const char *direction = mode == MATCH_CTF && fabsf(delta[2]) <= 64 &&
			hypotf(delta[0], delta[1]) <= radius ? "HERE" :
			yaw < 25 || yaw > 335 ? "AHEAD" : yaw < 145 ? "LEFT" : yaw > 215 ? "RIGHT" : "BEHIND";
		const char *vertical = delta[2] > 80 ? " UP" : delta[2] < -80 ? " DOWN" : "";
		qboolean separate = tiny || (SCR_SmallPanel(width) &&
			(int)(strlen(label) + strlen(direction) + strlen(vertical) + 2) * 10 > width - 6 &&
			(int)strlen(label) * 8 <= width - 6);
		Q_strlcat(label, va("%s%s%s", separate ? "\n" : "  ", direction, vertical), sizeof(label));
	}
	return SCR_DrawStrip(label, x, y, width, scale);
}

void
SCR_DrawTeamScores(const player_state_t *ps, int x, int y, int width, float scale)
{
	static const int colors[] = {61, 194}; /* Green and red in the Plastic Platoon palette. */
	char labels[2][16];
	int card_widths[2], glyph, padding, gap, height;

	if (!(ps->stats[STAT_LAYOUTS] & LAYOUT_TEAM_DEATHMATCH) || scale <= 0)
	{
		return;
	}
	Com_sprintf(labels[0], sizeof(labels[0]), "GREEN %d", ps->stats[STAT_TEAM_GREEN_SCORE]);
	Com_sprintf(labels[1], sizeof(labels[1]), "RED %d", ps->stats[STAT_TEAM_RED_SCORE]);
	int columns = (int)(strlen(labels[0]) + strlen(labels[1]));
	if (width < (columns + 2) * 8)
	{
		Com_sprintf(labels[0], sizeof(labels[0]), "G %d", ps->stats[STAT_TEAM_GREEN_SCORE]);
		Com_sprintf(labels[1], sizeof(labels[1]), "R %d", ps->stats[STAT_TEAM_RED_SCORE]);
		columns = (int)(strlen(labels[0]) + strlen(labels[1]));
	}
	/* At native size the small bitmap letters keep all their strokes. */
	int fit = width / (columns + 2);
	glyph = fit < 8 ? fit : 8 * Q_min(fit / 8, Q_max(1, (int)scale));
	if (glyph < 4)
	{
		return;
	}
	padding = Q_max(1, glyph * 3 / 8);
	gap = Q_max(1, glyph / 3);
	height = glyph + padding * 2;
	for (int i = 0; i < ARRLEN(labels); ++i)
	{
		card_widths[i] = strlen(labels[i]) * glyph + 2 * padding;
	}
	x += (width - card_widths[0] - card_widths[1] - gap) / 2;
	for (int i = 0; i < ARRLEN(labels); ++i)
	{
		Draw_Fill(x, y, card_widths[i], height, PP_UI_SURFACE);
		Draw_Fill(x, y + height - 1, card_widths[i], 1, colors[i]);
		DrawStringScaled(x + padding, y + padding - 1, labels[i], glyph / 8.0f);
		x += card_widths[i] + gap;
	}
}

static qboolean
SCR_GameBirdPad(const ss_local_player_t *slot, qboolean gamepad)
{
	return gamepad && Key_IsGameBirdPad(slot ? slot->device_index - 2 : -1);
}

static const char *SCR_UseHint(const ss_local_player_t *slot, qboolean pad, qboolean jump);

static qboolean
SCR_UsingGameBirdControls(qboolean gamepad)
{
	return gamepad && scr_gamebird_hud && scr_gamebird_hud->value;
}

void
SCR_DrawRescueHUD(const player_state_t *ps, int local_player,
	int x, int y, int w, int h, float scale)
{
	int state = ps->stats[STAT_COOP_RESCUE];
	int seconds = ps->stats[STAT_COOP_BLEEDOUT];
	int progress = ps->stats[STAT_COOP_REVIVE];
	int teammate = ps->stats[STAT_COOP_TEAMMATE];
	char title[32], name[11];
	const char *hint = "";
	int glyph, pad, columns, width, height, bar;

	if (scale <= 0)
	{
		return;
	}

	switch (state)
	{
		case COOP_RESCUE_DOWNED:
			Com_sprintf(title, sizeof(title), "DOWNED %d", seconds);
			hint = progress ? "BEING REVIVED" : "";
			break;
		case COOP_RESCUE_WAITING:
			Q_strlcpy(title, "REDEPLOY", sizeof(title));
			hint = "AT SAFE POINT";
			break;
		case COOP_RESCUE_TEAMMATE_DOWN:
		case COOP_RESCUE_IN_REACH:
			if (teammate < 1 || teammate > MAX_CLIENTS || seconds < 1)
			{
				return;
			}
			if (w < 160)
			{
				Com_sprintf(name, sizeof(name), "P%d", teammate);
			}
			else
			{
				Q_strlcpy(name, cl.configstrings[CS_PLAYERSKINS + teammate - 1], sizeof(name));
				name[strcspn(name, "\\")] = '\0';
			}
			Com_sprintf(title, sizeof(title), "+ %s %d", name[0] ? name : "ALLY", seconds);
			if (state == COOP_RESCUE_IN_REACH)
			{
				const ss_local_player_t *slot = local_player < 0 ? NULL : SS_GetSlot(local_player);
				qboolean gamepad = slot ? slot->device_index >= 2 : Key_UsingGamepad();
				hint = progress ? "REVIVING" : SCR_GameBirdPad(slot, gamepad) ?
					va("Hold %s", SCR_UseHint(slot, gamepad, false)) :
					(SCR_UsingGameBirdControls(gamepad) ? "HOLD MOD" : "HOLD USE");
			}
			break;
		default:
			return;
	}

	/* Keep the panel readable even in a 120x120 handheld quadrant. */
	columns = Q_max((int)strlen(title), (int)strlen(hint));
	glyph = Q_max(1, Q_min((w - 8) / columns, (int)(8 * Q_max(1.0f, scale))));
	scale = glyph / 8.0f;
	pad = Q_max(2, glyph / 2);
	width = columns * glyph + 2 * pad;
	height = glyph + 2 * pad + (*hint ? glyph + 2 : 0) + (progress ? pad + 3 : 0);
	x += (w - width) / 2;
	y += h * 7 / 10 - height / 2;

	Draw_Fill(x, y, width, height, 0);
	SCR_AddDirtyPoint(x, y);
	SCR_AddDirtyPoint(x + width - 1, y + height - 1);
	DrawStringScaled(x + (width - (int)strlen(title) * glyph) / 2, y + pad, title, scale);
	if (*hint)
	{
		DrawStringScaled(x + (width - (int)strlen(hint) * glyph) / 2,
			y + pad + glyph + 2, hint, scale);
	}
	if (progress)
	{
		bar = width - 2 * pad;
		Draw_Fill(x + pad, y + height - pad - 3, bar, 3, 6);
		Draw_Fill(x + pad, y + height - pad - 3,
			Q_max(1, bar * Q_clamp(progress - 1, 0, 100) / 100), 3, 140);
	}
}

static qboolean
SCR_ProjectMarker(const refdef_t *view, const vec3_t origin, int *x, int *y)
{
	vec3_t delta, forward, right, up;
	float depth, horizontal, vertical;
	VectorSubtract(origin, view->vieworg, delta);
	AngleVectors(view->viewangles, forward, right, up);
	depth = DotProduct(delta, forward);
	if (depth <= 1 || view->fov_x <= 0 || view->fov_y <= 0) return false;
	horizontal = DotProduct(delta, right) / (depth * tanf(view->fov_x * (M_PI / 360)));
	vertical = DotProduct(delta, up) / (depth * tanf(view->fov_y * (M_PI / 360)));
	if (fabsf(horizontal) >= 0.95f || fabsf(vertical) >= 0.95f)
		return false;
	*x = view->x + (1 + horizontal) * view->width / 2;
	*y = view->y + (1 - vertical) * view->height / 2;
	return true;
}

/* Outlined, pointing down at x, y. */
static void
SCR_DrawChevron(int x, int y, int unit)
{
	for (int border = 1; border >= 0; --border)
	{
		int size = (2 + 2 * border) * unit;
		for (int i = -4; i <= 4; ++i)
			Draw_Fill(x + i * unit - size / 2, y - (abs(i) + 2 + border) * unit,
				size, size, border ? 0 : PP_UI_BRASS);
	}
}

/* Draw after the world so the last survivor is marked even outside the
 * viewer's visible map area. Off-screen targets use the HUD bearing. */
void
SCR_DrawSurvivorMarker(const refdef_t *view, const short *stats, float scale)
{
	if (!PP_InfectedView(stats) || stats[STAT_OBJECTIVE] != ROUND_LIVE ||
		stats[STAT_OBJECTIVE_A] != 1 || scale <= 0 ||
		(stats[STAT_LAYOUTS] & (LAYOUT_DM_AWARDS | LAYOUT_QUARTERMASTER))) return;

	const short *point = stats + STAT_OBJECTIVE_B;
	vec3_t origin = {point[0], point[1], point[2] + 40};
	int x, y;
	if (!SCR_ProjectMarker(view, origin, &x, &y)) return;
	int unit = Q_max(1, (int)roundf(scale));
	if (x - 6*unit < view->x || x + 6*unit > view->x + view->width ||
		y - 7*unit < view->y || y + unit > view->y + view->height) return;
	SCR_DrawChevron(x, y, unit);
}

void
SCR_DrawRescueMarker(const refdef_t *view, const centity_t *teammate,
	int serverframe, float lerp, float scale)
{
	vec3_t origin, delta;
	int x, y;
	if (scale <= 0 || teammate->serverframe != serverframe || !teammate->current.modelindex)
		return;
	VectorSubtract(teammate->current.origin, teammate->prev.origin, delta);
	VectorMA(teammate->prev.origin, lerp, delta, origin);
	CL_RemotePose(&cl.remote_motion, teammate->current.number, origin, NULL);
	origin[2] += 18;
	if (!SCR_ProjectMarker(view, origin, &x, &y)) return;
	int glyph = Q_max(8, (int)(8 * scale));
	x -= glyph / 2;
	y -= glyph / 2;
	if (x < view->x || x + glyph > view->x + view->width ||
		y < view->y || y + glyph > view->y + view->height)
	{
		return;
	}
	Draw_Fill(x, y, glyph, glyph, 0);
	DrawStringScaled(x, y, "+", glyph / 8.0f);
}

static qboolean SCR_DrawMatchLayout(char *layout, const player_state_t *ps, int playernum,
	const ss_local_player_t *slot, int x, int y, int w, int h);

static void
SCR_ExecuteLayoutString(char *s)
{
	float scale;

	scale = SCR_GetHUDScale();
	if (scr_gamebird_hud && scr_gamebird_hud->value)
	{
		/* Help/objective layouts use a 320x240 canvas, too. */
		scale = fminf(scale, fminf(viddef.width / 320.0f, viddef.height / 240.0f));
	}

	SCR_ExecuteViewportLayout(s, &cl.frame, cl.playernum, 0, 0, viddef.width, viddef.height, scale);
}

void
SCR_DrawViewportLayout(char *layout, const frame_t *frame, int playernum,
	int left, int top, int width, int height)
{
	float scale;

	if (!layout || !layout[0] || !frame || width <= 0 || height <= 0)
	{
		return;
	}

	const ss_local_player_t *slot = SS_GetSlot(0);
	for (int i = 1; i < SS_MAX_LOCAL_PLAYERS && playernum != cl.playernum; i++)
	{
		const ss_local_player_t *guest = SS_GetSlot(i);
		if (guest && guest->active && guest->playernum == playernum)
		{
			slot = guest;
		}
	}
	if (SCR_DrawMatchLayout(layout, &frame->playerstate, playernum, slot, left, top, width, height))
	{
		return;
	}

	scale = fminf(SCR_GetHUDScale(), fminf(width / 320.0f, height / 240.0f));
	if (scale <= 0.0f)
	{
		return;
	}

	SCR_ExecuteViewportLayout(layout, frame, playernum, left, top, width, height, scale);
}

static void
SCR_DrawLegacyQuartermaster(char *layout, int left, int top, int width, int height)
{
	float scale = fminf(width / 320.0f, height / 240.0f);
	int x = left + width / 2 - (int)(152 * scale);
	int y = top + height / 2 - (int)(112 * scale);

	Draw_Fill(x, y, (int)(304 * scale), (int)(224 * scale), 8);
	Draw_Fill(x + (int)(2 * scale), y + (int)(2 * scale),
		(int)(300 * scale), (int)(220 * scale), 0);
	Draw_Fill(x + (int)(8 * scale), y + (int)(46 * scale),
		(int)(288 * scale), Q_max(1, (int)scale), 8);
	Draw_Fill(x + (int)(8 * scale), y + (int)(182 * scale),
		(int)(288 * scale), Q_max(1, (int)scale), 8);

	SCR_ExecuteViewportLayout(layout, &cl.frame, cl.playernum, left, top, width, height, scale);
}

enum
{
	QM_RESUPPLY_ROWS = 12,
	QM_PURCHASE_MS = 700, /* Audible portion of purchase_upgrade.wav. */
	QM_TIER_POP_MS = 340
};

static const char qm_layout_prefix[] = "quartermaster ";
static const char range_award_prefix[] = "rangeaward ";
/* Upgrade order in the server's qmup layout. */
static const char *const qm_art_keys[] = {"body", "vest", "bandolier", "demolition", "ordnance"};
static const char *const qm_art_tiers[] = {"I", "II", "III", "IV", "V"};

static float
SCR_QMFade(float phase)
{
	float t = Q_clamp(phase, 0.0f, 1.0f);

	return t * t * (3.0f - 2.0f * t);
}

static int
SCR_QMPurchaseBalance(const cl_qm_purchase_t *purchase)
{
	unsigned int age = (unsigned int)cls.realtime - purchase->start_time;
	double fraction = SCR_QMFade(age / (float)QM_PURCHASE_MS);

	return purchase->from_balance - (int)((purchase->from_balance - purchase->to_balance) * fraction);
}

void
SCR_QuartermasterPurchase(const char *layout, cl_qm_purchase_t *purchase)
{
	static const char token[] = " qmbuy ";
	long value[4];

	if (strncmp(layout, qm_layout_prefix, sizeof(qm_layout_prefix) - 1))
	{
		purchase->tier = 0;
		/* Start the reveal on receipt, separately for each local viewport. */
		if (!strncmp(layout, range_award_prefix, sizeof(range_award_prefix) - 1))
			purchase->start_time = cls.realtime;
		return;
	}

	const char *cursor = strstr(layout, token);
	if (!cursor)
	{
		return;
	}
	cursor += sizeof(token) - 1;
	for (int i = 0; i < ARRLEN(value); i++)
	{
		char *end;

		value[i] = strtol(cursor, &end, 10);
		if (end == cursor || *end != ' ' || value[i] < 0 || value[i] > INT_MAX)
		{
			return;
		}
		cursor = end + 1;
	}
	int tier_count = strstr(layout, " qmdm ") ? QM_DM_TIERS : QM_CAMPAIGN_TIERS;
	if (value[0] >= ARRLEN(qm_art_keys) || value[1] < 1 || value[1] > tier_count ||
		value[2] <= value[3])
	{
		return;
	}

	/* A second upgrade can arrive while the first balance is still counting down. */
	int from_balance = purchase->tier && value[2] == purchase->to_balance ?
		SCR_QMPurchaseBalance(purchase) : value[2];
	int page = strstr(layout, " qmzup ") ? QM_PAGE_ZOMBIE_UPGRADES : QM_PAGE_UPGRADES;
	*purchase = (cl_qm_purchase_t){QM_Track(page, value[0]), value[1], from_balance, value[3], cls.realtime};
}

typedef struct
{
	char text[64];
	qboolean selected;
} quartermaster_line_t;

typedef struct
{
	quartermaster_line_t rows[QM_RESUPPLY_ROWS];
	quartermaster_line_t ready;
	char balance[24];
	char earnings[64];
	char preview[2][48];
	char feedback[48];
	char controls[48];
	int focus;
	qm_page_t page;
	qboolean has_weapons;
	qboolean campaign_tabs;
	int card_id;
	char card_name[24];
	qboolean deathmatch;
	qboolean respawn, locker, live;
	int dm_tabs;
	int caps[QM_UPGRADE_COUNT];
	char heading[40];
	char supply_art[16];
} quartermaster_panel_t;

typedef struct
{
	int x, y;
	float scale, y_scale;
	qboolean pixel_text;
} quartermaster_canvas_t;

static void
SCR_QMFill(const quartermaster_canvas_t *canvas, int x, int y, int w, int h, int color)
{
	int sx = (int)(x * canvas->scale);
	int sy = (int)(y * canvas->y_scale);

	Draw_Fill(canvas->x + sx, canvas->y + sy,
		Q_max(1, (int)((x + w) * canvas->scale) - sx),
		Q_max(1, (int)((y + h) * canvas->y_scale) - sy), color);
}

static void
SCR_QMPicture(const quartermaster_canvas_t *canvas, int x, int y, int w, int h,
	const char *picture)
{
	int pic_width, pic_height;

	Draw_GetPicSize(&pic_width, &pic_height, picture);
	if (pic_width > 0 && pic_height > 0)
	{
		Draw_StretchPic(canvas->x + (int)(x * canvas->scale),
			canvas->y + (int)(y * canvas->y_scale), (int)(w * canvas->scale),
			(int)(h * canvas->y_scale), picture);
	}
}

static void
SCR_QMText(const quartermaster_canvas_t *canvas, int x, int y, const char *text,
	int max_chars, float size, qboolean accent)
{
	int sy = canvas->y + (int)(y * canvas->y_scale);
	/* Whole pixels per letter. In between, neighbouring glyphs bleed in. */
	float font_scale = Q_max(1, (int)(size * canvas->scale * 8 + 0.01f)) / 8.0f;
	float advance = 8 * font_scale;

	if (canvas->pixel_text)
	{
		/* Retain the font's one-pixel strokes on a 240x240 display. */
		font_scale = size <= 1.25f ? 1 : 2;
		advance = fmaxf(advance, 6 * font_scale - 1);
	}
	max_chars = Q_min(max_chars, (int)(((312 - x) * canvas->scale -
		8 * font_scale) / advance) + 1);

	for (int i = 0; i < max_chars && text[i]; i++)
	{
		int glyph = (unsigned char)text[i] ^ (accent ? 0x80 : 0);

		Draw_CharScaled(canvas->x + (int)(x * canvas->scale + i * advance), sy, glyph,
			font_scale);
	}
}

static void
SCR_QMTab(const quartermaster_canvas_t *canvas, int x, int width, const char *name,
	qboolean active)
{
	SCR_QMFill(canvas, x, 83, width, 16, active ? PP_UI_FOCUS : PP_UI_ROW);
	if (active)
	{
		SCR_QMFill(canvas, x, 98, width, 1, PP_UI_BRASS);
	}
	if (canvas->pixel_text)
	{
		int left = canvas->x + (int)(x * canvas->scale);
		int pixels = (int)(width * canvas->scale);
		if ((int)strlen(name) * 8 > pixels && !strcmp(name, "ULTS")) name = "ULT";
		SCR_PanelText(left, canvas->y + (int)(87 * canvas->y_scale), pixels, 8, 1, name, active);
		return;
	}
	if (width <= 64)
	{
		/* Compact tabs for the campaign and the larger match shops. */
		int length = (int)strlen(name);
		SCR_QMText(canvas, x + (width - 6 * length) / 2, 88, name, length, .75f, active);
	}
	else SCR_QMText(canvas, x + 8, 87, name, (width - 8) / 8, 1.0f, active);
}

static void
SCR_QMRow(const quartermaster_canvas_t *canvas, int y, int stride, qboolean selected)
{
	SCR_QMFill(canvas, 12, y, 296, stride - 1, selected ? PP_UI_FOCUS : PP_UI_ROW);
	if (selected)
	{
		SCR_QMFill(canvas, 12, y, 2, stride - 1, PP_UI_BRASS);
	}
}

static void
SCR_QMUpgrade(const quartermaster_canvas_t *canvas, int y, const char *line, int tier,
	int tier_count, qboolean selected, int tier_age)
{
	const char *price = strlen(line) >= 30 ? line + 30 : "";

	while (*price == ' ')
	{
		price++;
	}
	SCR_QMRow(canvas, y, 13, selected);
	SCR_QMText(canvas, 20, y + 2, line, 22, 1.0f, selected);
	for (int i = 0; i < tier_count; i++)
	{
		int x = tier_count == QM_DM_TIERS ? 194 + i * 11 : 198 + i * 13;

		if (i == tier - 1 && tier_age < QM_TIER_POP_MS)
		{
			float grow = SCR_QMFade(tier_age / 95.0f);
			float settle = SCR_QMFade((tier_age - 95) / (float)(QM_TIER_POP_MS - 95));
			int w = 6 + (int)(8 * grow - 4 * settle);
			int h = 3 + (int)(5 * grow - 3 * settle);

			SCR_QMFill(canvas, x + (10 - w) / 2, y + 4 + (5 - h) / 2, w, h, PP_UI_BRASS);
			continue;
		}
		SCR_QMFill(canvas, x, y + 4, 10, 5, i < tier ? PP_UI_BRASS : PP_UI_EDGE);
		if (selected && i == tier)
		{
			SCR_QMFill(canvas, x + 1, y + 5, 8, 3, PP_UI_FOCUS);
		}
	}
	SCR_QMText(canvas, 302 - Q_min(6, (int)strlen(price)) * 8, y + 2, price, 6, 1.0f, selected);
}

static qboolean
SCR_QMReadPanel(char *layout, quartermaster_panel_t *panel, qm_page_t page)
{
	const char *end = layout + strlen(layout);
	int unlocks = QM_UnlockRows(page);
	qboolean campaign_kit = page == QM_PAGE_CAMPAIGN_PERKS || page == QM_PAGE_CAMPAIGN_ULTIMATES;
	int stride = (page == QM_PAGE_UPGRADES || page == QM_PAGE_ZOMBIE_UPGRADES) ? 13 : unlocks ? 9 : 10;
	int rows = unlocks ? unlocks : page == QM_PAGE_WEAPONS || campaign_kit ? QM_WEAPON_VISIBLE_ROWS :
		page == QM_PAGE_RESUPPLY ? QM_RESUPPLY_ROWS : ARRLEN(qm_art_keys);

	memset(panel, 0, sizeof(*panel));
	panel->page = page;
	panel->has_weapons = page == QM_PAGE_WEAPONS;
	panel->focus = -1;

	/* The game sends the same positioned strings to older clients. */
	if (strcmp(COM_Parse(&layout), "xv"))
	{
		return false;
	}
	COM_Parse(&layout);
	while (layout && layout < end)
	{
		const char *token = COM_Parse(&layout);
		const char *kind, *line;
		int y;
		qboolean selected;

		if (!strcmp(token, "qmweapons"))
		{
			panel->has_weapons = true;
			continue;
		}
		if (!strcmp(token, "qmkit"))
		{
			panel->campaign_tabs = true;
			continue;
		}
		if (campaign_kit && !strcmp(token, "qmcard"))
		{
			int id = (int)strtol(COM_Parse(&layout), NULL, 10);
			if (page == QM_PAGE_CAMPAIGN_PERKS ? id <= CP_NONE || id >= CP_COUNT :
				id != ULT_HARD_SHELL && id != ULT_MEDIC)
				return false;
			panel->card_id = id;
			Q_strlcpy(panel->card_name, COM_Parse(&layout), sizeof(panel->card_name));
			continue;
		}
		if (!strcmp(token, "qmdm"))
		{
			panel->deathmatch = true;
			continue;
		}
		if (!strcmp(token, "qmlocker"))
		{
			panel->locker = true;
			continue;
		}
		if (!strcmp(token, "qmspawn") || !strcmp(token, "qmlive"))
		{
			panel->live = !strcmp(token, "qmlive");
			panel->respawn = true;
			continue;
		}
		if (!strcmp(token, "qmrules"))
		{
			/* Appended by servers with custom shops. Older layouts keep
			 * their three tabs, fixed icon order and full-length tracks. */
			const char *tabs = COM_Parse(&layout);
			if (!*tabs || strlen(tabs) > 3 || strspn(tabs, "0123456789") != strlen(tabs))
				return false;
			panel->dm_tabs = atoi(tabs);
			if (!panel->dm_tabs || panel->dm_tabs >= (1 << QM_DM_TABS))
				return false;
			const char *caps = COM_Parse(&layout);
			if (strlen(caps) != QM_UPGRADE_COUNT || strspn(caps, "012345") != QM_UPGRADE_COUNT)
				return false;
			for (int i = 0; i < QM_UPGRADE_COUNT; ++i)
				panel->caps[i] = caps[i] - '0';
			continue;
		}
		if (page == QM_PAGE_RESUPPLY && !strcmp(token, "qmsupply"))
		{
			const char *art = COM_Parse(&layout);
			size_t len = strlen(art);

			if (len < sizeof(panel->supply_art) &&
				strspn(art, "abcdefghijklmnopqrstuvwxyz") == len)
			{
				Q_strlcpy(panel->supply_art, art, sizeof(panel->supply_art));
			}
			continue;
		}
		if (strcmp(token, "yv"))
		{
			break;
		}
		y = (int)strtol(COM_Parse(&layout), NULL, 10);
		kind = COM_Parse(&layout);
		selected = !strcmp(kind, "string2");

		if (!selected && strcmp(kind, "string"))
		{
			return false;
		}
		line = COM_Parse(&layout);
		if (y >= 78 && y < 78 + stride * rows && (y - 78) % stride == 0)
		{
			int row = (y - 78) / stride;

			Q_strlcpy(panel->rows[row].text, line, sizeof(panel->rows[row].text));
			panel->rows[row].selected = selected;
			if (selected)
			{
				panel->focus = row;
			}
			continue;
		}
		switch (y)
		{
			case 32:
				Q_strlcpy(panel->balance, line, sizeof(panel->balance));
				break;
			case 44:
				Q_strlcpy(panel->earnings, line, sizeof(panel->earnings));
				break;
			case 61:
				if (page == QM_PAGE_WEAPONS || campaign_kit)
				{
					Q_strlcpy(panel->heading, line, sizeof(panel->heading));
				}
				break;
			case 155:
			case 167:
				if (page != QM_PAGE_RESUPPLY)
				{
					int index = y == 155 ? 0 : 1;

					Q_strlcpy(panel->preview[index], line, sizeof(panel->preview[index]));
				}
				break;
			case 169:
			case 180:
				if (unlocks)
				{
					Q_strlcpy(panel->preview[y == 180], line, sizeof(panel->preview[0]));
				}
				break;
			case 192:
				Q_strlcpy(panel->ready.text, line, sizeof(panel->ready.text));
				panel->ready.selected = selected;
				break;
			case 206:
				Q_strlcpy(panel->feedback, line, sizeof(panel->feedback));
				break;
			case 220:
				Q_strlcpy(panel->controls, line, sizeof(panel->controls));
				break;
		}
	}
	return true;
}

static const char *
SCR_QMArtName(qboolean deathmatch, int upgrade, int tier)
{
	if (deathmatch && upgrade == QM_FIELD_TRAINING)
	{
		return ultimate_art[ULT_ULTRASPEED].portrait;
	}
	if (deathmatch && upgrade == QM_LUCKY_SOLDIER)
	{
		return perk_art[PERK_SPRUE_SPREE].portrait;
	}
	/* The four campaign portraits also illustrate multiplayer tiers IV and V. */
	return va("pp_qm_%s_%d.jpg", qm_art_keys[upgrade], Q_min(tier, QM_CAMPAIGN_TIERS));
}

static int
SCR_QMTierCount(const quartermaster_panel_t *panel, int upgrade)
{
	if (panel->deathmatch && panel->dm_tabs && upgrade >= 0 && panel->caps[upgrade])
		return panel->caps[upgrade];
	return panel->deathmatch ? QM_DM_TIERS : QM_CAMPAIGN_TIERS;
}

static void
SCR_QMInspect(const quartermaster_canvas_t *canvas, const quartermaster_panel_t *panel,
	int upgrade, int equipped, int preview, const char *portrait, const char *tier_label)
{
	int i;

	SCR_QMFill(canvas, 0, 0, 172, 215, PP_UI_EDGE);
	SCR_QMFill(canvas, 1, 1, 170, 213, PP_UI_SURFACE);
	SCR_QMFill(canvas, 1, 35, 170, 1, PP_UI_BRASS);
	SCR_QMText(canvas, 9, 9, panel->rows[upgrade].text + 2, 20, 0.9375f, false);
	SCR_QMText(canvas, 9, 23, tier_label, 20, 0.875f, true);

	SCR_QMFill(canvas, 24, 40, 124, 124, PP_UI_ROW);
	SCR_QMPicture(canvas, 24, 40, 124, 124, portrait);
	SCR_QMFill(canvas, 24, 40, 13, 1, PP_UI_BRASS);
	SCR_QMFill(canvas, 24, 41, 1, 12, PP_UI_BRASS);
	SCR_QMFill(canvas, 135, 163, 13, 1, PP_UI_BRASS);
	SCR_QMFill(canvas, 147, 151, 1, 12, PP_UI_BRASS);

	int count = SCR_QMTierCount(panel, upgrade);
	int stride = 160 / count;
	int width = stride - 4;
	for (i = 0; i < count; i++)
	{
		const char *label = qm_art_tiers[i];
		int x = 8 + i * stride;
		int center = x + width / 2;
		int tier = i + 1;
		qboolean highlight = tier <= equipped || tier == preview;

		SCR_QMFill(canvas, x, 169, width, 42, tier == preview ? PP_UI_FOCUS : PP_UI_ROW);
		if (panel->deathmatch)
		{
			int value = QM_DMUpgradeBonus(QM_Track(panel->page, upgrade), tier);
			const char *bonus = va(upgrade == QM_HEALTH || upgrade == QM_ARMOR ? "+%d" : "+%d%%", value);
			float size = strlen(bonus) > 4 ? 0.625f : 0.8125f;
			SCR_QMText(canvas, center - (int)(strlen(bonus) * 4 * size), 182, bonus, 5, size, highlight);
		}
		else
		{
			SCR_QMPicture(canvas, x + 3, 171, 30, 30, SCR_QMArtName(false, upgrade, tier));
		}
		if (highlight)
		{
			SCR_QMFill(canvas, x, tier <= equipped ? 209 : 169, width, 1, PP_UI_BRASS);
		}
		SCR_QMText(canvas, center - (int)strlen(label) * 3, 203, label, 3, 0.75f, highlight);
	}
}

static void
SCR_QMInspectPickup(const quartermaster_canvas_t *canvas, const char *name, int name_width,
	const char *portrait, const char *subtitle)
{
	SCR_QMFill(canvas, 0, 0, 172, 215, PP_UI_EDGE);
	SCR_QMFill(canvas, 1, 1, 170, 213, PP_UI_SURFACE);
	SCR_QMText(canvas, 9, subtitle ? 9 : 16, name, name_width, 0.875f, false);
	if (subtitle)
	{
		SCR_QMText(canvas, 9, 23, subtitle, 20, 0.875f, true);
	}
	SCR_QMFill(canvas, 1, 35, 170, 1, PP_UI_BRASS);
	SCR_QMFill(canvas, 9, 44, 154, 154, PP_UI_ROW);
	SCR_QMPicture(canvas, 9, 44, 154, 154, portrait);
	SCR_QMFill(canvas, 9, 44, 14, 1, PP_UI_BRASS);
	SCR_QMFill(canvas, 149, 197, 14, 1, PP_UI_BRASS);
}

static void
SCR_QMHeader(const quartermaster_canvas_t *canvas, qboolean wide, const char *portrait,
	const char *tier_label, const quartermaster_panel_t *panel)
{
	qboolean show_portrait = !wide && *portrait;

	SCR_QMFill(canvas, 8, 6, 304, 48, 0);
	if (show_portrait)
	{
		int side = Q_max(1, (int)(44 * canvas->y_scale));
		int x = canvas->x + (int)(306 * canvas->scale) - side;
		int y = canvas->y + (int)(8 * canvas->y_scale);

		Draw_StretchPic(x, y, side, side, portrait);
	}
	else if (!wide)
	{
		SCR_QMPicture(canvas, 8, 6, 304, 48, "pp_quartermaster_banner.jpg");
	}

	SCR_QMFill(canvas, 8, 53, 304, 1, PP_UI_BRASS);
	SCR_QMText(canvas, 20, 13, panel->locker ? "GREEN BARRACKS" :
		panel->respawn ? "MATCH IN PLAY" :
		panel->deathmatch ? "MATCH COMPLETE" : "MISSION COMPLETE", 16, 1.0f, true);
	SCR_QMText(canvas, 20, show_portrait ? 25 : 29, "QUARTERMASTER", 13,
		show_portrait ? 1.625f : 1.75f, false);
	if (show_portrait)
	{
		SCR_QMText(canvas, 20, 44, tier_label, 20, 0.875f, true);
	}
}

static const loadout_art_t *
SCR_QMUnlockArt(qm_page_t page, int row)
{
	if (page == QM_PAGE_MUTATIONS)
		return &mutation_art[row];
	if (page == QM_PAGE_ZOMBIE_ULTIMATES)
		return &zombie_ultimate_art[QM_ZombieUltimateForRow(row)];
	return page == QM_PAGE_PERKS ? &perk_art[QM_PerkForRow(row)] : &ultimate_art[QM_UltimateForRow(row)];
}

/* Center the focus in a scrolling list. Reserve a full line for the
 * description, including in a handheld or split-screen viewport. */
static void
SCR_QMUnlocks(const quartermaster_canvas_t *canvas, const quartermaster_panel_t *panel,
	qboolean gamepad)
{
	int rows[QM_RESUPPLY_ROWS], count = 0, focus = -1;
	int total = QM_UnlockRows(panel->page);
	for (int i = 0; i < total; ++i)
	{
		if (panel->dm_tabs && !panel->rows[i].text[0])
			continue;
		if (i == panel->focus)
			focus = count;
		rows[count++] = i;
	}
	if (!count)
		return;
	int visible = Q_min(count, 5);
	int first = focus < 0 ? count - visible :
		Q_clamp(focus - visible / 2, 0, count - visible);
	int size = Q_max(1, (int)(14 * canvas->y_scale));
	for (int i = first; i < first + visible; i++)
	{
		int y = 103 + (i - first) * 16;
		int id = rows[i];
		const quartermaster_line_t *row = &panel->rows[id];
		SCR_QMRow(canvas, y, 16, row->selected);
		Draw_StretchPic(canvas->x + (int)(18 * canvas->scale),
			canvas->y + (int)(y * canvas->y_scale), size, size, SCR_QMUnlockArt(panel->page, id)->icon);
		SCR_QMText(canvas, 41, y + 4, row->text + 2, 33, 1.0f, row->selected);
	}
	SCR_QMFill(canvas, 305, 103, 3, 79, PP_UI_EDGE);
	SCR_QMFill(canvas, 305, 103 + 79 * first / count, 3, 79 * visible / count, PP_UI_BRASS);
	SCR_QMFill(canvas, 12, 184, 296, 17, PP_UI_ROW);
	SCR_QMFill(canvas, 12, 184, 2, 17, PP_UI_BRASS);
	const char *description = panel->preview[0];
	if (panel->page == QM_PAGE_PERKS && panel->focus >= 0 &&
		QM_PerkForRow(panel->focus) == PERK_GRAPPLING_HOOK &&
		SCR_UsingGameBirdControls(gamepad))
	{
		description = "Mod + B fires or releases the hook.";
	}
	if (canvas->pixel_text)
		SCR_PanelText(canvas->x + 12, canvas->y + (int)(184 * canvas->y_scale),
			(int)(320 * canvas->scale) - 24, 8, 2, description, false);
	else SCR_QMText(canvas, 18, 188, description, 37, 0.9625f, false);
}

/* A split viewport shows the focused entry as a card. Moving the existing
 * server cursor changes the card, including the price and confirmation text. */
static void
SCR_ShopCard(const quartermaster_panel_t *p, int x, int y, int w, int h, qboolean pad)
{
	static const char *const titles[QM_PAGE_COUNT] = {
		"Upgrades", "Resupply", "Weapons", "Perks", "Ultimates", "Mutations",
		"Zombie ults", "Bags", "Zombie gear", "Perks", "Ultimates"
	};
	Draw_Fill(x, y, w, h, PP_UI_SURFACE);
	Draw_Fill(x, y, w, 12, PP_UI_FOCUS);
	SCR_PanelText(x + 2, y + 2, w - 4, 8, 1, titles[p->page], true);
	SCR_PanelText(x + 2, y + 14, w - 4, 8, 1, p->balance, false);
	const char *item = p->focus >= 0 ? p->rows[p->focus].text : p->ready.text;
	if (p->page == QM_PAGE_BAGS) item = pad ? "[A] Visit counter" : "[Enter] Visit counter";
	int top = y + 26;
	for (int i = 0; i < 4 && top < y + h - 20; i++)
	{
		const char *text = i == 0 ? item : i == 1 ? p->feedback : p->preview[i - 2];
		/* The server pads name, tier and price to fixed columns. */
		char line[64];
		int n = 0;
		for (; *text && n < (int)sizeof(line) - 1; ++text)
		{
			if ((!n && *text == '>') || (*text == ' ' && (!n || line[n - 1] == ' '))) continue;
			line[n++] = *text;
		}
		line[n] = 0;
		top = SCR_PanelText(x + 3, top, w - 6, 8, (y + h - 12 - top) / 10, line, i == 0 || i == 1);
	}
	Draw_Fill(x + 1, y + h - 13, w - 2, 1, PP_UI_BRASS);
	SCR_PanelText(x, y + h - 10, w, 8, 1, pad ? "LB/RB Tabs A" : "A/D Tabs Enter", false);
}

#include "cl_tv_shop.inc"

static void
SCR_DrawQuartermasterPanel(const quartermaster_panel_t *panel, const cl_qm_purchase_t *purchase,
	int left, int top, int width, int height, qboolean wide, qboolean gamepad,
	const char *tiers, const char *weapon)
{
	if (!SCR_TVMenu(width, height) && SCR_SmallPanel(width) && (height < 220 || width < 224))
	{
		SCR_ShopCard(panel, left, top, width, height, gamepad);
		return;
	}
	qboolean zombie_gear = panel->page == QM_PAGE_ZOMBIE_UPGRADES;
	int upgrade = (panel->page == QM_PAGE_UPGRADES || zombie_gear) ? panel->focus : -1;
	qboolean campaign_kit = panel->page == QM_PAGE_CAMPAIGN_PERKS || panel->page == QM_PAGE_CAMPAIGN_ULTIMATES;
	qboolean unlocks = QM_UnlockRows(panel->page) != 0;
	int equipped = upgrade >= 0 ? tiers[upgrade] - '0' : 0;
	int tier_count = SCR_QMTierCount(panel, upgrade);
	int preview = Q_min(equipped + 1, tier_count);
	int age = Q_min((unsigned int)cls.realtime - purchase->start_time, QM_PURCHASE_MS);
	qboolean counting = purchase->tier > 0 && age < QM_PURCHASE_MS && panel->balance[0] &&
		strtol(panel->balance, NULL, 10) == purchase->to_balance;
	char animated_balance[sizeof(panel->balance)];
	char portrait[MAX_QPATH] = "";
	char tier_label[24] = "";
	const char *squad = strstr(panel->ready.text, panel->deathmatch ? "Players ready" : "Squad ready");
	int w, h;
	quartermaster_canvas_t canvas;

	if (upgrade >= 0)
	{
		qboolean just_bought = age < QM_PURCHASE_MS && equipped > 0 &&
			QM_Track(panel->page, upgrade) == purchase->upgrade && equipped == purchase->tier;

		if (just_bought)
		{
			preview = equipped;
		}
		static const int zombie_art[QM_UPGRADE_COUNT] = {
			MUT_CARAPACE, MUT_LUNGE, MUT_TOXIC_FUMES, MUT_FEAST, MUT_UNNATURAL_SENSES
		};
		Q_strlcpy(portrait, zombie_gear ? mutation_art[zombie_art[upgrade]].portrait :
			SCR_QMArtName(panel->deathmatch, upgrade, preview), sizeof(portrait));
		Com_sprintf(tier_label, sizeof(tier_label),
			just_bought ? "Tier %s acquired" : equipped == preview ? "Tier %s equipped" : "Next tier %s",
			qm_art_tiers[preview - 1]);
	}
	else if (campaign_kit && panel->card_id)
	{
		const loadout_art_t *art = panel->page == QM_PAGE_CAMPAIGN_PERKS ?
			SCR_CampaignPerkArt(panel->card_id) : &ultimate_art[panel->card_id];
		Q_strlcpy(portrait, art->portrait, sizeof(portrait));
		Q_strlcpy(tier_label, panel->card_name, sizeof(tier_label));
	}
	else if (unlocks && panel->focus >= 0)
	{
		Q_strlcpy(portrait, SCR_QMUnlockArt(panel->page, panel->focus)->portrait, sizeof(portrait));
		const char *line = panel->rows[panel->focus].text;
		Q_strlcpy(tier_label, strstr(line, "FORCED") ? "SERVER EQUIPPED" :
			strstr(line, "EQUIPPED") ? "SELECT TO UNEQUIP" :
			strstr(line, "OWNED") || strstr(line, "FREE") ? "SELECT TO EQUIP" : "UNLOCK AND EQUIP", sizeof(tier_label));
	}
	else if (weapon && panel->focus >= 0)
	{
		Com_sprintf(portrait, sizeof(portrait), "pp_qm_%s.jpg", weapon);
		Q_strlcpy(tier_label, "MISSED PICKUP", sizeof(tier_label));
	}
	else if (panel->page == QM_PAGE_RESUPPLY && panel->focus >= 0 && panel->supply_art[0])
	{
		Com_sprintf(portrait, sizeof(portrait), "pp_qm_supply_%s.jpg", panel->supply_art);
		Com_sprintf(tier_label, sizeof(tier_label), "%.13s", panel->rows[panel->focus].text + 2);
	}
	if (portrait[0])
	{
		int art_width, art_height;

		Draw_GetPicSize(&art_width, &art_height, portrait);
		if (art_width <= 0 || art_height <= 0)
		{
			portrait[0] = '\0';
		}
	}
	if (SCR_TVMenu(width, height))
	{
		if (counting)
			Com_sprintf(animated_balance, sizeof(animated_balance), "%d Sprues", SCR_QMPurchaseBalance(purchase));
		SCR_TVShop(panel, left, top, width, height, gamepad,
			counting ? animated_balance : panel->balance, portrait, tier_label);
		return;
	}
	canvas.scale = fminf(width * (wide ? 0.59f : 1.0f) / 320.0f, height / 246.0f);
	canvas.pixel_text = width >= 224 && width < 320 && height >= 234;
	canvas.y_scale = canvas.pixel_text ? fminf(1.0f, height / 246.0f) : canvas.scale;
	w = (int)(320 * canvas.scale);
	h = (int)(246 * canvas.y_scale);
	canvas.x = left + (wide ? width / 25 : (width - w) / 2);
	canvas.y = top + (height - h) / 2;

	SCR_QMFill(&canvas, 7, 5, 306, 236, PP_UI_EDGE);
	SCR_QMFill(&canvas, 8, 6, 304, 234, PP_UI_SURFACE);
	SCR_QMHeader(&canvas, wide, portrait, tier_label, panel);
	SCR_QMPicture(&canvas, 20, 57, 14, 14, "i_sprues.png");
	if (counting)
	{
		Com_sprintf(animated_balance, sizeof(animated_balance), "%d Sprues", SCR_QMPurchaseBalance(purchase));
	}
	SCR_QMText(&canvas, 40, 58, counting ? animated_balance : panel->balance, 20, 1.25f, counting);
	SCR_QMText(&canvas, 20, 73, panel->earnings, 42, 0.8125f, true);
	if (unlocks)
	{
		SCR_QMText(&canvas, 195, 59, panel->preview[1], 13, 1.0f, true);
	}
	int tab_count = 0;
	if (panel->deathmatch)
	{
		const int tabs = panel->dm_tabs ? panel->dm_tabs : 7;
		for (int i = 0; i < QM_DM_TABS; ++i)
			if (tabs & (1 << i)) ++tab_count;
		int first = 0, visible = tab_count;
		if (canvas.pixel_text && tab_count > 4)
		{
			int focus = 0;
			for (int i = 0; i < QM_DM_TABS && QM_DMPage(i) != panel->page; i++)
				if (tabs & (1 << i)) ++focus;
			visible = 3;
			first = Q_clamp(focus - 1, 0, tab_count - visible);
		}
		int x = 12, stride = 300 / visible, index = 0;
		static const char *const labels[] = {"PERKS", "ULTIMATES", "UPGRADES", "MUTATIONS", "ZOMBIE ULTIMATES", "BAGS", "Z-GEAR"};
		static const char *const compact[] = {"PERKS", "ULTS", "GEAR", "MUTATE", "Z-ULTS", "BAGS", "Z-GEAR"};
		for (int i = 0; i < QM_DM_TABS; ++i)
		{
			if (tabs & (1 << i))
			{
				int position = index++;
				if (position < first || position >= first + visible) continue;
				const char *label = tab_count > 3 || (tab_count == 3 && QM_DMPage(i) == QM_PAGE_ZOMBIE_ULTIMATES) ?
					compact[i] : labels[i];
				if (canvas.pixel_text && (int)strlen(label) * 8 > (stride - 4) * canvas.scale)
					label = compact[i];
				SCR_QMTab(&canvas, x, stride - 4, label, panel->page == QM_DMPage(i));
				x += stride;
			}
		}
	}
	else if (panel->campaign_tabs)
	{
		SCR_QMTab(&canvas, 12, 64, canvas.pixel_text ? "GEAR" : "UPGRADES", panel->page == QM_PAGE_UPGRADES);
		SCR_QMTab(&canvas, 80, 64, canvas.pixel_text ? "STOCK" : "RESUPPLY", panel->page == QM_PAGE_RESUPPLY);
		SCR_QMTab(&canvas, 148, 58, canvas.pixel_text ? "GUNS" : "WEAPONS", panel->page == QM_PAGE_WEAPONS);
		SCR_QMTab(&canvas, 210, 49, canvas.pixel_text ? "KIT" : "PERKS", panel->page == QM_PAGE_CAMPAIGN_PERKS);
		SCR_QMTab(&canvas, 263, 45, "ULTS", panel->page == QM_PAGE_CAMPAIGN_ULTIMATES);
	}
	else if (panel->has_weapons)
	{
		SCR_QMTab(&canvas, 12, 96, "UPGRADES", panel->page == QM_PAGE_UPGRADES);
		SCR_QMTab(&canvas, 112, 96, "RESUPPLY", panel->page == QM_PAGE_RESUPPLY);
		SCR_QMTab(&canvas, 212, 96, "WEAPONS", panel->page == QM_PAGE_WEAPONS);
	}
	else
	{
		SCR_QMTab(&canvas, 12, 87, "UPGRADES", panel->page == QM_PAGE_UPGRADES);
		SCR_QMTab(&canvas, 101, 87, "RESUPPLY", panel->page == QM_PAGE_RESUPPLY);
		SCR_QMFill(&canvas, 190, 98, 118, 1, PP_UI_EDGE);
	}

	if (panel->page == QM_PAGE_BAGS)
	{
		SCR_QMFill(&canvas, 12, 104, 296, 96, PP_UI_ROW);
		SCR_QMPicture(&canvas, 22, 108, 66, 88, "bags/foil.png");
		SCR_QMText(&canvas, 102, 119, "BLIND BAGS", 10, 1.5f, true);
		SCR_QMText(&canvas, 102, 143, "Open bags, browse skins", 24, 1, false);
		SCR_QMText(&canvas, 102, 156, "and customize your kit.", 24, 1, false);
		SCR_QMText(&canvas, 102, 179, gamepad ? "B returns to tabs" : "Esc returns to tabs", 24, .9f, true);
		SCR_QMRow(&canvas, 205, 16, true);
		SCR_QMText(&canvas, 20, 209, gamepad ? "[A] Visit counter" : "[Enter] Visit counter", 26, 1, true);
		SCR_QMText(&canvas, 20, 227, "LEFT / RIGHT   Switch tabs", 26, 1, false);
		return;
	}
	if (campaign_kit)
	{
		SCR_QMText(&canvas, 20, 102, panel->heading, 35, 1, true);
		for (int i = 0; i < QM_WEAPON_VISIBLE_ROWS && panel->rows[i].text[0]; ++i)
		{
			const quartermaster_line_t *row = &panel->rows[i];
			int y = 112 + i * 12;
			SCR_QMRow(&canvas, y, 12, row->selected);
			SCR_QMText(&canvas, 20, y + 1, row->text, 35, 1, row->selected);
		}
		SCR_QMFill(&canvas, 12, 184, 296, 22, PP_UI_ROW);
		SCR_QMFill(&canvas, 12, 184, 2, 22, PP_UI_BRASS);
		SCR_QMText(&canvas, 20, 186, panel->preview[0], 35, 1, false);
		SCR_QMText(&canvas, 20, 196, panel->preview[1], 35, 1, true);
	}
	else if (unlocks)
	{
		SCR_QMUnlocks(&canvas, panel, gamepad);
	}
	else if (panel->page == QM_PAGE_RESUPPLY)
	{
		SCR_QMText(&canvas, 20, 103, "SUPPLY", 6, 1.0f, true);
		SCR_QMText(&canvas, 148, 103, "STOCK", 5, 1.0f, true);
		SCR_QMText(&canvas, 220, 103, "ADD", 3, 1.0f, true);
		SCR_QMText(&canvas, 260, 103, "COST", 4, 1.0f, true);

		for (int i = 0; i < QM_RESUPPLY_ROWS && panel->rows[i].text[0]; i++)
		{
			int y = 111 + i * 8;
			const quartermaster_line_t *row = &panel->rows[i];

			SCR_QMRow(&canvas, y, 8, row->selected);
			SCR_QMText(&canvas, 20, y, row->text, 36, 1.0f, row->selected);
		}
	}
	else if (panel->page == QM_PAGE_WEAPONS)
	{
		int rows = 0;

		SCR_QMText(&canvas, 20, 103, panel->heading, 24, 1.0f, true);
		SCR_QMText(&canvas, 252, 103, "COST", 4, 1.0f, true);

		for (; rows < QM_WEAPON_VISIBLE_ROWS && panel->rows[rows].text[0]; rows++)
		{
			int y = 113 + rows * 9;
			const quartermaster_line_t *row = &panel->rows[rows];

			SCR_QMRow(&canvas, y, 9, row->selected);
			SCR_QMText(&canvas, 20, y, row->text, 36, 1.0f, row->selected);
		}
		if (panel->preview[0][0])
		{
			int y = 116 + rows * 9;

			SCR_QMFill(&canvas, 12, y, 296, 16, PP_UI_ROW);
			SCR_QMText(&canvas, 20, y + 4, panel->preview[0], 36, 1.0f, false);
		}
	}
	else
	{
		SCR_QMText(&canvas, 20, 103, "EQUIPMENT", 9, 1.0f, true);
		SCR_QMText(&canvas, 198, 103, "TIER", 4, 1.0f, true);
		SCR_QMText(&canvas, 272, 103, "COST", 4, 1.0f, true);

		for (int i = 0, active = 0; i < ARRLEN(qm_art_keys); i++)
		{
			const quartermaster_line_t *row = &panel->rows[i];
			if (panel->dm_tabs && !row->text[0])
				continue;
			int tier = tiers[i] - '0';
			int tier_age = QM_Track(panel->page, i) == purchase->upgrade &&
				tier == purchase->tier ? age : QM_TIER_POP_MS;

			SCR_QMUpgrade(&canvas, 113 + active++ * 13, row->text, tier,
				SCR_QMTierCount(panel, i), row->selected, tier_age);
		}
		if (upgrade >= 0)
		{
			SCR_QMFill(&canvas, 12, 179, 296, 22, PP_UI_ROW);
			SCR_QMFill(&canvas, 12, 179, 2, 22, PP_UI_BRASS);
			SCR_QMText(&canvas, 20, 181, panel->preview[0], 35, 1.0f, false);
			SCR_QMText(&canvas, 20, 192, panel->preview[1], 35, 1.0f, false);
		}
	}

	SCR_QMRow(&canvas, 208, 12, panel->ready.selected);
	SCR_QMText(&canvas, 20, 210, panel->ready.text, 16, 1.0f, panel->ready.selected);
	if (squad)
	{
		int ready_width = Q_min(22, (int)strlen(squad));

		SCR_QMText(&canvas, 302 - ready_width * 8, 210, squad, ready_width, 1.0f, true);
	}
	if (panel->campaign_tabs && !strncmp(panel->feedback, QM_SELECT_HINT, sizeof(QM_SELECT_HINT) - 1))
	{
#ifdef PP_VR
		const char *key = "[A]";
#else
		const char *key = gamepad ? "[A]" : "[Enter]";
#endif
		const char *action = panel->feedback + sizeof(QM_SELECT_HINT) - 1;
		SCR_QMFill(&canvas, 12, 220, 296, 11, PP_UI_FOCUS);
		SCR_QMFill(&canvas, 12, 220, 2, 11, PP_UI_BRASS);
		SCR_QMText(&canvas, 20, 222, key, 7, 1.0f, true);
		SCR_QMText(&canvas, 28 + 8 * strlen(key), 222, action, 30, .9375f, false);
	}
	else
		SCR_QMText(&canvas, 20, 222, panel->feedback, 36, 1.0f, true);
#ifdef PP_VR
	const char *controls = panel->locker || panel->live ? "GRIPS TABS  A SELECT B BACK" :
		panel->respawn ? "GRIPS TABS  A SELECT B BACK MENU SPAWN" :
		"GRIPS TABS  A SELECT  MENU READY";
#else
	int tabs = panel->dm_tabs;
	qboolean single = tabs && !(tabs & (tabs - 1));
	const char *controls = gamepad ? panel->controls :
		single ? (panel->respawn ? "UP/DN ROW  ENTER/FIRE SELECT  ESC BACK" :
			"UP/DN ROW  ENTER/FIRE SELECT") :
		(panel->respawn || panel->locker) ? "A/D TABS  ENTER/FIRE SELECT  ESC BACK" :
		va("A/D OR 1-%d TABS  ENTER/FIRE SELECT", panel->deathmatch ? tab_count : panel->campaign_tabs ? 5 : 3);
#endif
	SCR_QMText(&canvas, 20, 232, controls, 38, 0.875f, false);

	if (wide && portrait[0])
	{
		int available = width - w - 2 * (width / 25);
		float scale = fminf(canvas.scale, available / 172.0f);
		quartermaster_canvas_t inspect = {
			.x = canvas.x + w + (available - (int)(172 * scale)) / 2,
			.y = top + (height - (int)(215 * scale)) / 2,
			.scale = scale,
			.y_scale = scale
		};

		if (upgrade >= 0)
		{
			SCR_QMInspect(&inspect, panel, upgrade, equipped, preview, portrait, tier_label);
		}
		else if (campaign_kit)
		{
			SCR_QMInspectPickup(&inspect, panel->card_name, 20, portrait,
				panel->page == QM_PAGE_CAMPAIGN_PERKS ? "CAMPAIGN PERK" : "ULTIMATE");
		}
		else if (unlocks)
		{
			SCR_QMInspectPickup(&inspect, panel->rows[panel->focus].text + 2,
				QM_ZombiePage(panel->page) ? 17 : 16, portrait, tier_label);
		}
		else
		{
			qboolean resupply = panel->page == QM_PAGE_RESUPPLY;

			SCR_QMInspectPickup(&inspect, panel->rows[panel->focus].text + 2,
				resupply ? 13 : 23, portrait, resupply ? NULL : "MISSED PICKUP");
		}
	}
}

/* Body and held rifle layers share a depth pass, so the hands stay in front
 * of the grip for every pairing. Hover previews never change the loadout. */
static void
SCR_QMBagPreview(const quartermaster_canvas_t *c, int x, int y, int size,
	int slot, int paint, const int *equipped, const byte *guns, qboolean reveal)
{
	if (slot >= BAG_TANK || (reveal && slot == BAG_WEAPON))
	{
		SCR_QMPicture(c, x, y, size, size, va("bags/item%d_%d.png", slot, paint));
		return;
	}
	int body = slot == BAG_BODY ? paint : equipped[BAG_BODY];
	int gun = slot == BAG_WEAPON ? paint : Bag_GunPaint(equipped[BAG_WEAPON], guns[BAG_GUN_M16]);
	SCR_QMPicture(c, x, y, size, size, va("bags/body%d.png", body));
	SCR_QMPicture(c, x, y, size, size, va("bags/gun%d.png", gun));
}

static const char *const bag_names[] = {"Original", "Dust Patrol", "Deep Sea", "Tiger Stripe",
	"Alpine", "Bubblegum", "Arcade", "Night Ops", "Gold Rush", "Toy Box", "Sea Glass",
	"Afterglow", "Magma", "Chrome", "Cosmic", "Holographic", "Prestige"};

static void
SCR_QMBagFooter(const quartermaster_canvas_t *c, const char *controls, const char *shortcuts,
	qboolean gamepad, int seconds)
{
	int y = shortcuts ? 309 : 303;
	if (shortcuts) SCR_QMText(c, 8, 297, shortcuts, 31, .8f, false);
	SCR_QMText(c, 8, y, controls, 31, .8f, false);
	SCR_QMText(c, 219, y, gamepad ? "B Back" : "Esc Back", 8, .8f, true);
	if (seconds >= 0) SCR_QMText(c, 278, y, va("%ds", seconds), 5, .8f, false);
}

/* The full server inventory shares the same cursor and actions as the shop.
 * Unknown items keep their art and name hidden until unlocked. */
static const char *const group_names[BAG_GROUPS] = {
	"Soldier", "Weapon", "Tank", "Zombie", "Heli", "Jeep", "Chute", "Mounted",
	"Perks", "Ultimates", "Mutations", "Z-Ults",
	"Body", "Vest", "Ammo", "Training", "Luck"
};

static void
SCR_QMUnlockWall(const quartermaster_canvas_t *c, int row, const int *owned, const int *equipped,
	const char *other, const char *receipt, qboolean gamepad, int seconds)
{
	if (strlen(other) != BAG_OTHER || strspn(other, "0123") != BAG_OTHER) return;
	int collected = 0, possible = 0, cursor = BAG_WALL;
	char picture[MAX_QPATH] = "", caption[48] = "";
	for (int group = 0; group < BAG_GROUPS; ++group)
	{
		int page = Bag_GroupPage(group);
		int y = 33 + 14*group + (group >= BAG_SLOTS ? 3 : 0) + (group >= BAG_GEAR ? 3 : 0);
		int n = Bag_GroupSize(group), available = 0, found = 0;
		qboolean focus = row >= cursor && row < cursor + n;
		if (focus) SCR_QMFill(c, 6, y, 99, 12, PP_UI_FOCUS);
		SCR_QMText(c, 9, y+3, group_names[group], 10, .80f, focus);
		for (int j = 0; j < n; ++j, ++cursor)
		{
			int x = group < BAG_SLOTS ? 109 + j*14 + (j >= BAG_COUNT ? 6 : 0) : 114 + j*19;
			char state;
			if (group < BAG_SLOTS)
				state = equipped[group] == j+1 ? '3' : (owned[group] & (1 << j)) ? '2' : '1';
			else state = *other++;
			const char *art = "bags/locked.png";
			if (state != '0') ++available;
			if (state >= '2')
			{
				++found;
				if (page == QM_PAGE_BAGS) art = va("bags/tile%d_%d.png", group, j+1);
				else if (page == QM_PAGE_UPGRADES) art = SCR_QMArtName(true, group-BAG_GEAR, j+1);
				else art = SCR_QMUnlockArt(page, j)->icon;
			}
			if (cursor == row)
			{
				SCR_QMFill(c, x-2, y-2, 16, 16, PP_UI_BRASS);
				Q_strlcpy(picture, state >= '2' && QM_UnlockRows(page) ?
					SCR_QMUnlockArt(page, j)->portrait : art, sizeof(picture));
				if (state < '2')
					Com_sprintf(caption, sizeof(caption), "%s  %02d   %s", group_names[group], j+1,
						state == '0' ? "Disabled" : "???");
				else if (page == QM_PAGE_BAGS)
					Com_sprintf(caption, sizeof(caption), "%s  %s", group_names[group], bag_names[j+1]);
				else if (page == QM_PAGE_UPGRADES)
					Com_sprintf(caption, sizeof(caption), "%s  Tier %d", pp_upgrades[group-BAG_GEAR].name, j+1);
				else Q_strlcpy(caption, PP_OfferCatalog(page)[Bag_OfferId(page, j)].name, sizeof(caption));
			}
			SCR_QMFill(c, x, y, 12, 12, PP_UI_ROW);
			if (state == '0') SCR_QMFill(c, x+2, y+5, 8, 2, PP_UI_EDGE);
			else SCR_QMPicture(c, x, y, 12, 12, art);
			if (state == '3') SCR_QMPicture(c, x+6, y+6, 7, 7, "bags/check.png");
		}
		SCR_QMText(c, 70, y+3, va("%2d/%d", found, available), 5, .78f, focus || (available && found == available));
		collected += found;
		possible += available;
	}
	SCR_QMText(c, 8, 8, "ALL UNLOCKS", 12, 1.36f, true);
	SCR_QMText(c, 190, 9, va("%d / %d", collected, possible), 9, .96f, false);
	SCR_QMText(c, 268, 8, va("%3d%%", collected*100/possible), 4, 1.25f, true);
	SCR_QMFill(c, 8, 24, 304, 3, PP_UI_EDGE);
	if (collected) SCR_QMFill(c, 8, 24, 304*collected/possible, 3, PP_UI_BRASS);
	SCR_QMPicture(c, 231, 205, 69, 69, picture);
	SCR_QMFill(c, 7, 278, 305, 19, PP_UI_ROW);
	SCR_QMText(c, 11, 284, *receipt ? receipt : caption, 25, .96f, true);
	SCR_QMText(c, 216, 284, gamepad ? "[A] View" : "[Enter] View", 12, .96f, false);
	SCR_QMBagFooter(c, gamepad ? "D-pad Move  X Skins  Y Bags" : "Arrows Move  C Skins  B Bags",
		NULL, gamepad, seconds);
}

static void
SCR_QMCollection(const quartermaster_canvas_t *c, int row, const int *owned, const int *equipped,
	const byte *guns, const int *count, int total, int series, int pellets, const char *receipt, qboolean gamepad, int seconds)
{
	static const char *const slots[] = {
		"Soldier", "Weapon", "Tank", "Zombie", "Helicopter", "Jeep", "Parachute", "Mounted M60"
	};
	static const char *const rarity[] = {"", "Common", "Common", "Uncommon",
		"Uncommon", "Rare", "Rare", "Epic", "Legendary",
		"Common", "Common", "Uncommon", "Uncommon", "Rare", "Legendary", "Collector", "Marshal"};
	int per = series ? BAG_SECOND : BAG_COUNT, maximum = per * BAG_SLOTS;
	int slot = (row-1)/BAG_COUNT, paint = (row-1)%BAG_COUNT+1 + series*BAG_COUNT;
	qboolean reward = paint > BAG_DROPS;
	qboolean locked = !(owned[slot] & (1 << (paint-1)));
	qboolean active = equipped[slot] == paint;

	SCR_QMPicture(c, 0, 0, 320, 41, series ? "bags/header2.png" : "bags/header.png");
	SCR_QMText(c, 204, 9, va("%02d / %d", total, maximum), 8, 1, false);
	SCR_QMText(c, 270, 8, va("%3d%%", total*100/maximum), 4, 1.25f, true);
	SCR_QMText(c, 205, 26, total == maximum ? "SET COMPLETE" :
		va("%d pellets", pellets), 13, .92f, true);
	SCR_QMFill(c, 8, 44, 304, 4, PP_UI_EDGE);
	if (total) SCR_QMFill(c, 8, 44, total*304/maximum, 4, PP_UI_BRASS);

	int first = slot / 4 * 4;
	SCR_QMText(c, 110, 30, first ? "UP   2 / 2" : "DOWN 1 / 2", 10, .84f, false);
	for (int i = first; i < first + 4; ++i)
	{
		int y = 56 + (i-first)*31;
		SCR_QMPicture(c, 7, y, 55, 27, va("bags/label%d.png", i));
		if (i == slot) SCR_QMFill(c, 4, y, 2, 27, PP_UI_BRASS);
		SCR_QMText(c, 11, y+15, va("%d / %d", count[i], per), 5, .91f, i == slot);
		for (int j = 1; j <= BAG_COUNT; ++j)
		{
			int x = 67 + (j-1)*31;
			int id = j + series*BAG_COUNT;
			if (series && j == BAG_SECOND+1) SCR_QMFill(c, x-3, y, 1, 27, PP_UI_BRASS);
			if (slot == i && paint == id)
			{
				SCR_QMFill(c, x-3, y-3, 33, 33, PP_UI_BRASS);
				SCR_QMFill(c, x-1, y-1, 29, 29, PP_UI_SURFACE);
			}
			SCR_QMPicture(c, x, y, 27, 27, owned[i] & (1 << (id-1)) ?
				va("bags/tile%d_%d.png", i, id) : "bags/locked.png");
			if (equipped[i] == id) SCR_QMPicture(c, x+17, y+17, 11, 11, "bags/check.png");
		}
	}

	SCR_QMFill(c, 7, 186, 305, 107, PP_UI_ROW);
	SCR_QMFill(c, 7, 186, 305, 1, PP_UI_EDGE);
	if (locked)
		SCR_QMPicture(c, 20, 199, 81, 81, "bags/locked.png");
	else
		SCR_QMBagPreview(c, 8, 188, 104, slot, paint, equipped, guns, false);
	SCR_QMText(c, 116, 195, va("%s  /  %s", slots[slot], rarity[paint]), 24, .89f, true);
	SCR_QMText(c, 116, 212, locked ? "????????" : bag_names[paint], 14, 1.46f, false);
	const char *status = *receipt ? receipt : locked && reward ? "Milestone reward" : locked ? (pellets >= BAG_CRAFT ? "Ready to craft" : "Find in a Blind Bag") :
		active ? "Equipped" : "Preview";
	SCR_QMText(c, 116, 233, status, 24, .93f, true);
	const char *detail;
	if (locked && reward) detail = paint == BAG_HOLO ? "Finish Series 01" : "Finish original wall";
	else if (locked) detail = va("Pellets  %d / %d", pellets, BAG_CRAFT);
	else if (slot == BAG_TANK) detail = "Hull and turret";
	else if (slot == BAG_ZOMBIE) detail = "Uniform and mutations";
	else if (slot == BAG_HELI) detail = "Airframe and cockpit";
	else if (slot == BAG_JEEP) detail = "Driver's livery";
	else if (slot == BAG_CHUTE) detail = "Parachute canopy";
	else if (slot == BAG_MOUNT) detail = "Gun and tripod";
	else if (slot == BAG_WEAPON) detail = gamepad ? "LT  Customize each gun" : "G  Customize each gun";
	else detail = va("M16  %s", bag_names[Bag_GunPaint(equipped[BAG_WEAPON], guns[BAG_GUN_M16])]);
	SCR_QMText(c, 116, 247, detail, 23, .88f, false);
	SCR_QMFill(c, 115, 264, 190, 22, PP_UI_FOCUS);
	SCR_QMFill(c, 115, 264, 3, 22, PP_UI_BRASS);
	const char *action = locked && reward ? "View milestone" : locked ? (pellets >= BAG_CRAFT ? "Craft for 5" : "Need 5 pellets") :
		active ? "Unequip" : "Equip";
	SCR_QMText(c, 123, 271, va("%s %s", locked && reward ? (gamepad ? "[LS]" : "[V]") : gamepad ? "[A]" : "[Enter]", action), 23, .95f, true);
	SCR_QMBagFooter(c, gamepad ? "X All Unlocks  Y Bags" : "C All Unlocks  B Bags",
		gamepad ? "RS Series  LT Guns  LS Style" : "R Series  G Guns  V Style", gamepad, seconds);
}

/* Weapon colors are unlocked once. The two end columns follow the global
 * setting or keep the original material regardless of that setting. */
static const char *const gun_names[BAG_GUNS] = {
	"M9 Pistol", "M16", "SMG", "Shotgun", "Super Shotgun", "Thunderhead", "M60", "Sniper",
	"Grenade Launcher", "Rocket Launcher", "Flamethrower", "Mortar", "Knife", "Hand Grenade",
	"Proximity Mine", "Grapple"
};

static void
SCR_QMArmory(const quartermaster_canvas_t *c, int row, int owned, int shared, int series,
	const byte *guns, const char *receipt, qboolean gamepad, int seconds)
{
	int gun = (row - BAG_ARMORY) / BAG_GUN_COLS, col = (row - BAG_ARMORY) % BAG_GUN_COLS;
	int choice = Bag_ColumnPaint(series, col);
	int paint = Bag_GunPaint(shared, choice);
	qboolean locked = !Bag_CanEquip(owned, choice);
	int first = gun / 4 * 4;
	SCR_QMText(c, 8, 8, "ARMORY", 6, 1.68f, true);
	SCR_QMText(c, 125, 10, va("Default  %s", bag_names[shared]), 22, .90f, false);
	SCR_QMFill(c, 8, 28, 304, 2, PP_UI_BRASS);
	SCR_QMText(c, 9, 39, va("Page %d / %d", first/4+1, BAG_GUNS/4), 11, .86f, true);
	SCR_QMText(c, 100, 39, "Auto", 4, .75f, false);
	SCR_QMText(c, 155, 39, series ? "Series 02" : "Series 01", 12, .87f, true);
	SCR_QMText(c, 286, 39, "Base", 4, .75f, false);
	for (int i = first; i < first + 4; ++i)
	{
		int y = 55 + (i-first)*30;
		SCR_QMFill(c, 7, y, 305, 26, i == gun ? PP_UI_FOCUS : PP_UI_ROW);
		if (i == gun) SCR_QMFill(c, 7, y, 2, 26, PP_UI_BRASS);
		qboolean other = guns[i] && guns[i] != BAG_ORIGINAL && (guns[i] > BAG_COUNT) != series;
		SCR_QMText(c, 12, y + (other ? 5 : 10), gun_names[i], 16, strlen(gun_names[i]) > 13 ? .66f : .81f, i == gun);
		if (other)
			SCR_QMText(c, 12, y+16, va("S%d %s", series ? 1 : 2, bag_names[guns[i]]), 15, .67f, true);
		for (int j = 0; j < BAG_GUN_COLS; ++j)
		{
			int x = 103 + j*21;
			int id = Bag_ColumnPaint(series, j);
			if (gun == i && j == col) SCR_QMFill(c, x-2, y+2, 22, 22, PP_UI_BRASS);
			SCR_QMFill(c, x, y+4, 18, 18, PP_UI_SURFACE);
			if (!id || id == BAG_ORIGINAL)
				SCR_QMPicture(c, x, y+4, 18, 18, !id && shared ?
					va("bags/armory/t%d_%d.png", i, shared) : va("bags/armory/%d_0.png", i));
			else
				SCR_QMPicture(c, x, y+4, 18, 18, (owned & (1<<(id-1))) ?
					va("bags/armory/t%d_%d.png", i, id) : "bags/locked.png");
			if (guns[i] == id) SCR_QMPicture(c, x+10, y+15, 10, 10, "bags/check.png");
		}
	}
	SCR_QMFill(c, 7, 181, 305, 112, PP_UI_ROW);
	SCR_QMFill(c, 7, 181, 305, 1, PP_UI_EDGE);
	if (locked) SCR_QMPicture(c, 21, 196, 82, 82, "bags/locked.png");
	else SCR_QMPicture(c, 8, 182, 110, 110, va("bags/armory/%d_%d.png", gun, paint));
	SCR_QMText(c, 121, 192, gun_names[gun], 16, 1.03f, true);
	SCR_QMText(c, 121, 210, locked ? "????????" : bag_names[paint], 14, 1.46f, false);
	SCR_QMText(c, 121, 232, *receipt ? receipt : locked ? "Unlock the weapon skin" :
		choice == guns[gun] ? "Equipped" : "Preview", 24, .91f, true);
	SCR_QMText(c, 121, 247, !choice ? "Follows weapon default" :
		choice == BAG_ORIGINAL ? "Always use original" : "Only this weapon", 24, .86f, false);
	SCR_QMFill(c, 118, 264, 187, 22, PP_UI_FOCUS);
	SCR_QMFill(c, 118, 264, 3, 22, PP_UI_BRASS);
	const char *action = locked ? (gamepad ? "[LT] Weapon skins" : "[G] Weapon skins") :
		va("%s %s", gamepad ? "[A]" : "[Enter]", choice && choice != guns[gun] ? "Equip" : "Use default");
	SCR_QMText(c, 126, 271, action, 22, .95f, true);
	SCR_QMBagFooter(c, gamepad ? "LT Skins  Y Bags" : "G Skins  B Bags",
		gamepad ? "RS Series  LS Style" : "R Series  V Style", gamepad, seconds);
}

static const char *const style_names[BAG_STYLES] = {
	"Officer Star", "Shades", "Field Pack", "Tracers", "Kill Burst", "Exhaust", "Collector", "Marshal"
};

static const char *const style_details[BAG_STYLES] = {
	"Gold helmet band", "Mirrored sunglasses", "Canvas backpack", "Match your weapon",
	"Match your soldier", "Match your vehicle", "Title + Holographic", "Title + Prestige"
};

static void
SCR_QMStyle(const quartermaster_canvas_t *c, int row, const int *owned, unsigned available,
	unsigned style, const char *other, const char *receipt, qboolean gamepad, int seconds)
{
	if (strlen(other) != BAG_OTHER || strspn(other, "0123") != BAG_OTHER) return;
	int classic = Bag_SkinCount(owned, BAG_MASK), wall = classic, possible = BAG_TOTAL;
	int skins = Bag_SkinCount(owned, BAG_ALL_DROPS);
	for (int i = 0; i < BAG_OTHER; ++i)
	{
		if (other[i] != '0') ++possible;
		if (other[i] >= '2') ++wall;
	}
	int selected = row - BAG_STYLE;
	SCR_QMText(c, 8, 8, "STYLE LOCKER", 12, 1.43f, true);
	SCR_QMText(c, 200, 11, va("%d/%d SKINS", skins, BAG_SLOTS*BAG_DROPS), 13, .99f, false);
	SCR_QMFill(c, 8, 27, 304, 2, PP_UI_BRASS);
	for (int i = 0; i < BAG_STYLES; ++i)
	{
		int x = 8 + (i/4)*155, y = 37 + (i%4)*36;
		qboolean focus = i == selected, unlocked = available & (1u << i), active = style & (1u << i);
		if (focus) SCR_QMFill(c, x-2, y-2, 153, 35, PP_UI_BRASS);
		SCR_QMFill(c, x, y, 149, 31, focus ? PP_UI_FOCUS : PP_UI_ROW);
		SCR_QMPicture(c, x+2, y+1, 29, 29, unlocked ? va("bags/style%d.png", i) : "bags/locked.png");
		SCR_QMText(c, x+36, y+5, style_names[i], 13, .94f, focus);
		const char *goal = i == 7 ? va("Wall %d/%d", wall, possible) :
			i == 6 ? va("S01 %d/%d", classic, BAG_TOTAL) : va("%d/%d skins", skins, (i+1)*4);
		SCR_QMText(c, x+36, y+18, active ? "Equipped" : unlocked ? "Unlocked" : goal, 13, .83f, active);
		if (active) SCR_QMPicture(c, x+133, y+15, 14, 14, "bags/check.png");
	}
	unsigned flag = 1u << selected;
	qboolean locked = !(available & flag), active = style & flag;
	SCR_QMFill(c, 7, 187, 305, 106, PP_UI_ROW);
	SCR_QMFill(c, 7, 187, 305, 1, PP_UI_EDGE);
	SCR_QMPicture(c, 13, 194, 92, 92, locked ? "bags/locked.png" : va("bags/style%d.png", selected));
	SCR_QMText(c, 115, 196, selected < 3 ? "SOLDIER" : selected < 6 ? "EFFECT" : "SCOREBOARD", 12, .92f, true);
	SCR_QMText(c, 115, 212, style_names[selected], 13, 1.45f, false);
	SCR_QMText(c, 115, 233, style_details[selected], 23, .94f, true);
	const char *hint = selected == 7 ? va("Original wall  %d/%d", wall, possible) :
		selected == 6 ? va("Series 01  %d/%d", classic, BAG_TOTAL) : va("Collect %d skins", (selected+1)*4);
	SCR_QMText(c, 115, 247, *receipt ? receipt : !locked && selected >= 6 ?
		va("Series 02, column %d", selected+1) : hint, 24, .91f, false);
	SCR_QMFill(c, 115, 264, 190, 22, PP_UI_FOCUS);
	SCR_QMFill(c, 115, 264, 3, 22, PP_UI_BRASS);
	SCR_QMText(c, 124, 271, locked ? "Milestone locked" :
		va("%s %s", gamepad ? "[A]" : "[Enter]", active ? "Remove" : "Equip"), 21, .96f, true);
	SCR_QMBagFooter(c, gamepad ? "X All Unlocks  Y Bags" : "C All Unlocks  B Bags",
		gamepad ? "LS Skins  LT Guns" : "V Skins  G Guns", gamepad, seconds);
}

/* The server owns each slot, the wallet and bonus state. */
static void
SCR_BagCard(int x, int y, int w, int h, int row, int series, int balance, int pellets,
	const int *owned, const int *equipped, const byte *guns, unsigned available, unsigned style,
	const char *other, const char *receipt, qboolean pad, int seconds)
{
	char title[40], detail[64] = "", action[32];
	Com_sprintf(title, sizeof(title), "Bags S%d", series + 1);
	Com_sprintf(detail, sizeof(detail), "%d Sprues", balance);
	Q_strlcpy(action, balance < BAG_PRICE ? "Need 25 sprues" : "Open for 25", sizeof(action));
	if (row == BAG_DONE)
		Q_strlcpy(action, seconds == -2 ? "Close" : seconds == -1 ? "Respawn" : "Ready", sizeof(action));
	else if (row >= BAG_STYLE)
	{
		int i = row - BAG_STYLE;
		Q_strlcpy(title, style_names[i], sizeof(title));
		Q_strlcpy(detail, style_details[i], sizeof(detail));
		Q_strlcpy(action, !(available & (1u << i)) ? "Locked" : style & (1u << i) ? "Remove" : "Equip", sizeof(action));
	}
	else if (row >= BAG_ARMORY)
	{
		int gun = (row - BAG_ARMORY) / BAG_GUN_COLS;
		int paint = Bag_ColumnPaint(series, (row - BAG_ARMORY) % BAG_GUN_COLS);
		Q_strlcpy(title, gun_names[gun], sizeof(title));
		Q_strlcpy(detail, !paint ? "Default" : paint == BAG_ORIGINAL ? "Original" : bag_names[paint], sizeof(detail));
		Q_strlcpy(action, !Bag_CanEquip(owned[BAG_WEAPON], paint) ? "Locked" :
			guns[gun] == paint ? "Use default" : "Equip", sizeof(action));
	}
	else if (row >= BAG_WALL)
	{
		int col, group = Bag_Group(row, &col);
		Q_strlcpy(title, group_names[group], sizeof(title));
		Com_sprintf(detail, sizeof(detail), "Unlock %d/%d", col + 1, Bag_GroupSize(group));
		int offset = row - BAG_WALL - BAG_SLOTS * BAG_DROPS;
		char state = group < BAG_SLOTS ? (equipped[group] == col + 1 ? '3' :
			owned[group] & (1 << col) ? '2' : '1') :
			offset < (int)strlen(other) ? other[offset] : '0';
		Q_strlcpy(action, state == '3' ? "Equipped" : state == '2' ? "Owned" :
			state == '1' ? "Locked" : "Disabled", sizeof(action));
	}
	else if (row > 0)
	{
		int slot = ((row - 1) % BAG_TOTAL) / BAG_COUNT;
		int paint = (row - 1) % BAG_COUNT + 1 + series * BAG_COUNT;
		qboolean locked = !(owned[slot] & (1 << (paint - 1)));
		Com_sprintf(title, sizeof(title), "%s %d", group_names[slot], paint);
		if (locked) Com_sprintf(detail, sizeof(detail), "%d pellets", pellets);
		else Q_strlcpy(detail, bag_names[paint], sizeof(detail));
		Q_strlcpy(action, locked ? (paint > BAG_DROPS ? "Milestone" : pellets >= BAG_CRAFT ? "Craft for 5" : "Need 5 pellets") :
			equipped[slot] != paint ? "Equip" : row <= BAG_TOTAL ? "Unequip" : "Collection", sizeof(action));
	}
	Draw_Fill(x, y, w, h, PP_UI_SURFACE);
	int top = SCR_PanelText(x + 2, y + 3, w - 4, 8, 2, title, true);
	top = SCR_PanelText(x + 2, top + 2, w - 4, 8, 2, detail, false);
	SCR_PanelText(x + 2, top + 2, w - 4, 8, (y + h - 46 - top) / 10, receipt, true);
	SCR_PanelText(x + 2, y + h - 43, w - 4, 8, 1, action, true);
	SCR_PanelText(x + 2, y + h - 32, w - 4, 8, 1, pad ? "Y Bags" : "B Bags", false);
	SCR_PanelText(x, y + h - 21, w, 8, 1, pad ? "B Back" : "Esc Back", false);
	if (seconds >= 0) SCR_PanelText(x, y + h - 10, w, 8, 1, va("%ds", seconds), true);
}

#include "cl_tv_bags.inc"

static void
SCR_QMBags(char *data, int left, int top, int width, int height, qboolean gamepad)
{
	int v[5 + 2*BAG_SLOTS];
	for (int i = 0; i < ARRLEN(v); ++i)
	{
		const char *token = COM_Parse(&data);
		char *end;
		long n = strtol(token, &end, 10);
		if (!*token || *end || n < -2 || n > INT_MAX) return;
		v[i] = (int)n;
	}
	int row = v[0], balance = v[1], pellets = v[2], field = v[3], seconds = v[4];
	int *owned = v+5;
	const int *equipped = owned+BAG_SLOTS;
	int count[BAG_SLOTS] = {0}, total = 0;
	if ((unsigned)row > BAG_DONE || balance < 0 || pellets < 0 || (unsigned)field > FIELD_COSMETIC) return;
	char receipt[64], other[BAG_OTHER+2], encoded[BAG_GUNS+2];
	byte guns[BAG_GUNS];
	Q_strlcpy(receipt, COM_Parse(&data), sizeof(receipt));
	Q_strlcpy(other, COM_Parse(&data), sizeof(other));
	Q_strlcpy(encoded, COM_Parse(&data), sizeof(encoded));
	int extras[3];
	for (int i = 0; i < ARRLEN(extras); ++i)
	{
		const char *token = COM_Parse(&data);
		char *end;
		long n = strtol(token, &end, 10);
		if (!*token || *end || n < 0 || n > (i == 1 ? BAG_STYLE_MASK : 1)) return;
		extras[i] = (int)n;
	}
	int series = extras[0], style = extras[1];
	int per = series ? BAG_SECOND : BAG_COUNT, maximum = per * BAG_SLOTS;
	int rewards = Bag_RewardBits(owned, extras[2]);
	unsigned available = Bag_StyleUnlocks(owned, rewards);
	if ((style & ~available) || (style & BAG_TITLES) == BAG_TITLES) return;
	for (int i = 0; i < BAG_SLOTS; ++i)
	{
		if ((unsigned)owned[i] > BAG_ALL_DROPS || (unsigned)equipped[i] > BAG_PRESTIGE) return;
		owned[i] |= rewards;
		if (!Bag_CanEquip(owned[i], equipped[i])) return;
		int bits = (owned[i] >> (series * BAG_COUNT)) & ((1 << per)-1);
		for (; bits; bits &= bits-1) count[i]++;
		total += count[i];
	}
	if (!Bag_ReadArmory(encoded, owned[BAG_WEAPON], guns)) return;
	if (SCR_TVMenu(width, height))
	{
		SCR_TVBags(left, top, width, height, row, series, balance, pellets, owned,
			equipped, guns, available, style, other, receipt, gamepad, seconds, field, total, count);
		return;
	}
	if (SCR_SmallPanel(width) && (width < 224 || height < 220))
	{
		SCR_BagCard(left, top, width, height, row, series, balance, pellets, owned,
			equipped, guns, available, style, other, receipt, gamepad, seconds);
		return;
	}
	float s = fminf(width / 320.f, height / 320.f);
	quartermaster_canvas_t c = {left + (int)((width-320*s)/2), top + (int)((height-320*s)/2), s, s, s >= .75f && s < 1};
	SCR_QMFill(&c, 0, 0, 320, 320, PP_UI_SURFACE);
	if (row >= BAG_STYLE && row < BAG_DONE)
	{
		SCR_QMStyle(&c, row, owned, available, style, other, receipt, gamepad, seconds);
		return;
	}
	if (row >= BAG_ARMORY && row < BAG_STYLE)
	{
		SCR_QMArmory(&c, row, owned[BAG_WEAPON], equipped[BAG_WEAPON], series, guns, receipt, gamepad, seconds);
		return;
	}
	if (row >= BAG_WALL && row < BAG_ARMORY)
	{
		SCR_QMUnlockWall(&c, row, owned, equipped, other, receipt, gamepad, seconds);
		return;
	}
	if (row && row <= BAG_TOTAL)
	{
		SCR_QMCollection(&c, row, owned, equipped, guns, count, total, series, pellets, receipt, gamepad, seconds);
		return;
	}
	SCR_QMText(&c, 10, 9, "QUARTERMASTER", 14, 1.12f, false);
	SCR_QMPicture(&c, 189, 5, 15, 15, "i_sprues.png");
	SCR_QMText(&c, 208, 9, va("%d Sprues", balance), 16, balance < 10000 ? 1.08f : .78f, true);
	const char *action;
	if (!row || row == BAG_DONE)
	{
		SCR_QMPicture(&c, 0, 25, 320, 208, series ? "bags/pack2.jpg" : "bags/pack.jpg");
		int lift = (int)(2 * sinf(cls.realtime * .004f));
		SCR_QMPicture(&c, 23, 37 + lift, 137, 183, "bags/foil.png");
		if (series) SCR_QMPicture(&c, 23, 37 + lift, 137, 183, "bags/foil2.png");
		if (row == BAG_DONE)
			action = seconds == -2 ? "CLOSE" : seconds == -1 ? "RESPAWN" : "READY";
		else
			action = total == maximum && field ? "SERIES COMPLETE" :
				balance < BAG_PRICE ? "NEED 25 SPRUES" : "OPEN BAG   25 SPRUES";
	}
	else
	{
		int slot = (row-BAG_TOTAL-1)/BAG_COUNT, paint = (row-1)%BAG_COUNT+1 + series*BAG_COUNT;
		if (!(owned[slot] & (1 << (paint-1)))) return;
		SCR_QMPicture(&c, 0, 25, 320, 208, va("bags/card%d_%d.jpg", slot, paint));
		SCR_QMBagPreview(&c, 1, 37, 175, slot, paint, equipped, guns, true);
		action = equipped[slot] == paint ? "VIEW COLLECTION" : "EQUIP SKIN";
	}
	SCR_QMFill(&c, 0, 233, 320, 21, PP_UI_ROW);
	SCR_QMText(&c, 10, 239, *receipt ? receipt : field ? "Cosmetic only" : "Bonus included", 23, .94f, true);
	SCR_QMText(&c, 217, 239, va("%d pellets", pellets), 12, .92f, false);
	SCR_QMFill(&c, 8, 260, 304, 22, PP_UI_FOCUS);
	SCR_QMFill(&c, 8, 260, 3, 22, PP_UI_BRASS);
	SCR_QMText(&c, 17, 266, action, 23, 1.12f, true);
	SCR_QMText(&c, 241, 267, gamepad ? "[ A ]" : "[ENTER]", 7, 1, false);
	SCR_QMText(&c, 8, 285, field && field < FIELD_USED ?
		va("Next spawn: %s", Bag_FieldName(field)) : Bag_FieldName(field), 39, .92f, false);
	SCR_QMBagFooter(&c, gamepad ? "LT Guns  LS Style" : "G Guns  V Style",
		va("%s Skins %d/%d  %s Series 0%d", row == BAG_DONE ? "UP" : "DOWN",
			total, maximum, gamepad ? "RS" : "R", series ? 1 : 2), gamepad, seconds);
}

static void
SCR_QMDrawMenu(char *layout, const cl_qm_purchase_t *purchase, int left, int top,
	int width, int height, qboolean wide, qboolean gamepad)
{
	char *data;
	char tiers[ARRLEN(qm_art_keys) + 1];
	const char *page;
	quartermaster_panel_t panel;

	data = layout;
	page = COM_Parse(&data);
	if (!strcmp(page, "qmbags"))
	{
		SCR_QMBags(data, left, top, width, height, gamepad);
		return;
	}
	if (!strcmp(page, "qmbagtab") && SCR_QMReadPanel(data, &panel, QM_PAGE_BAGS))
	{
		SCR_DrawQuartermasterPanel(&panel, purchase, left, top, width, height, wide, gamepad, NULL, NULL);
		return;
	}
	if (!strcmp(page, "qmcapperks") || !strcmp(page, "qmcapults") ||
		!strcmp(page, "qmperks") || !strcmp(page, "qmults") ||
		!strcmp(page, "qmmuts") || !strcmp(page, "qmzults"))
	{
		qm_page_t tab = !strcmp(page, "qmcapperks") ? QM_PAGE_CAMPAIGN_PERKS :
			!strcmp(page, "qmcapults") ? QM_PAGE_CAMPAIGN_ULTIMATES :
			!strcmp(page, "qmperks") ? QM_PAGE_PERKS :
			!strcmp(page, "qmults") ? QM_PAGE_ULTIMATES :
			!strcmp(page, "qmmuts") ? QM_PAGE_MUTATIONS : QM_PAGE_ZOMBIE_ULTIMATES;
		if (SCR_QMReadPanel(data, &panel, tab))
		{
			SCR_DrawQuartermasterPanel(&panel, purchase, left, top, width, height, wide, gamepad, NULL, NULL);
			return;
		}
		SCR_DrawLegacyQuartermaster(layout, left, top, width, height);
		return;
	}
	if (!strcmp(page, "qmres") && SCR_QMReadPanel(data, &panel, QM_PAGE_RESUPPLY))
	{
		SCR_DrawQuartermasterPanel(&panel, purchase, left, top, width, height, wide, gamepad, NULL, NULL);
		return;
	}
	if (!strcmp(page, "qmweap"))
	{
		char weapon[32] = "";
		const char *classname = COM_Parse(&data);
		size_t len = strlen(classname);

		if (len > 7 && len < sizeof(weapon) && !strncmp(classname, "weapon_", 7) &&
			strspn(classname + 7, "abcdefghijklmnopqrstuvwxyz0123456789_") == len - 7)
		{
			Q_strlcpy(weapon, classname, sizeof(weapon));
		}
		if (SCR_QMReadPanel(data, &panel, QM_PAGE_WEAPONS))
		{
			SCR_DrawQuartermasterPanel(&panel, purchase, left, top, width, height, wide, gamepad, NULL,
				weapon[0] ? weapon : NULL);
			return;
		}
	}
	if (!strcmp(page, "qmup") || !strcmp(page, "qmzup"))
	{
		int upgrade_page = !strcmp(page, "qmzup") ? QM_PAGE_ZOMBIE_UPGRADES : QM_PAGE_UPGRADES;
		const char *values = COM_Parse(&data);

		if (strlen(values) == sizeof(tiers) - 1 && strspn(values, "012345") == sizeof(tiers) - 1)
		{
			Q_strlcpy(tiers, values, sizeof(tiers));
			if (SCR_QMReadPanel(data, &panel, upgrade_page) &&
				(panel.deathmatch || !strchr(tiers, '5')))
			{
				SCR_DrawQuartermasterPanel(&panel, purchase, left, top, width, height, wide, gamepad, tiers, NULL);
				return;
			}
		}
	}

	SCR_DrawLegacyQuartermaster(layout, left, top, width, height);
}

enum
{
	DM_WINNER_END = 3650,
	DM_WINNER_FADE = 400,
	DM_WINNER_SALUTE_LOWER = DM_WINNER_END - 1080,
	DM_AWARDS_FIRST = DM_WINNER_END + 350,
	DM_AWARDS_INTERVAL = 820,
	DM_AWARDS_COUNT_DELAY = 140,
	DM_AWARDS_COUNT_DURATION = 570,
	DM_AWARDS_CUE_WINDOW = 220,
	DM_AWARDS_FADE_OUT = 1000,
	DM_AWARDS_BLACK_HOLD = 100,
	DM_DEPOT_FADE = 900,
	DM_SHOP_MENU_DELAY = 220,
	DM_SHOP_MENU_FADE = 760
};

typedef struct
{
	char title[40];
	char winner[36];
	int reward;
	qboolean won;
} dm_award_card_t;

typedef struct
{
	int count;
	int score;
	int playernums[2];
	char names[2][16];
} dm_match_winner_t;

/* Split-screen viewports share the same speakers. Mix each cue once per award. */
static struct
{
	int servercount;
	unsigned int reveals;
	unsigned int payouts;
} dm_award_audio;

static void
SCR_DMAwardCue(unsigned int *played, int row, int age, const char *sound, float volume)
{
	unsigned int bit = 1u << row;

	/* Late snapshots should not play a backlog of cues. */
	if (age < 0 || age >= DM_AWARDS_CUE_WINDOW || (*played & bit))
	{
		return;
	}

	*played |= bit;
	S_StartSound(NULL, -1, 0, S_RegisterSound(sound), volume, ATTN_NONE, 0);
}

static int
SCR_DeathmatchTime(const frame_t *frame)
{
	int tick = frame->playerstate.stats[STAT_DM_INTERMISSION];
	int fraction = Q_clamp(cl.time - frame->servertime, -100, 0);

	return Q_max(0, tick * 100 + fraction);
}

static qboolean
SCR_DMReadWinner(char *layout, dm_match_winner_t *winner)
{
	char *cursor = strstr(layout, DM_WINNER_LAYOUT);
	long count, score;

	if (!cursor)
	{
		return false;
	}
	cursor += sizeof(DM_WINNER_LAYOUT) - 1;
	count = strtol(COM_Parse(&cursor), NULL, 10);
	score = strtol(COM_Parse(&cursor), NULL, 10);
	if (count < 1 || count > MAX_CLIENTS || score < INT_MIN || score > INT_MAX)
	{
		return false;
	}
	winner->count = (int)count;
	winner->score = (int)score;
	Q_strlcpy(winner->names[0], COM_Parse(&cursor), sizeof(winner->names[0]));
	Q_strlcpy(winner->names[1], COM_Parse(&cursor), sizeof(winner->names[1]));
	for (int i = 0; i < ARRLEN(winner->playernums); i++)
	{
		const char *token = COM_Parse(&cursor);
		char *end;
		long playernum = strtol(token, &end, 10);

		winner->playernums[i] = (end != token && !*end && playernum >= 0 && playernum < MAX_CLIENTS) ?
			(int)playernum : -1;
	}
	return winner->names[0][0] && (count == 1 || winner->names[1][0]);
}

/* The server supplies both lines of the best round. */
static qboolean
SCR_DMReadBest(char *layout, char lines[2][24])
{
	char *cursor = strstr(layout, DM_BEST_LAYOUT);

	if (!cursor || !strchr(cursor + 1, '\n'))
	{
		return false;
	}
	cursor += sizeof(DM_BEST_LAYOUT) - 1;
	for (int i = 0; i < 2; i++)
	{
		Q_strlcpy(lines[i], cursor ? COM_Parse(&cursor) : "", sizeof(lines[i]));
	}
	return lines[0][0] != 0;
}

static void
SCR_DMDrawBest(const quartermaster_canvas_t *canvas, char *layout)
{
	char lines[2][24];

	if (!SCR_DMReadBest(layout, lines))
		return;
	SCR_QMFill(canvas, 187, 18, 113, 22, PP_UI_ROW);
	SCR_QMFill(canvas, 187, 18, 1, 22, PP_UI_BRASS);
	SCR_QMText(canvas, 191, 21, lines[0], 19, 0.7f, true);
	SCR_QMText(canvas, 191, 31, lines[1], 22, 0.6f, false);
}

static void
SCR_DMCenterText(const quartermaster_canvas_t *canvas, int center, int y, const char *text, float size,
	qboolean accent)
{
	int length = strlen(text);
	int x = center - (int)(length * 4 * size);

	SCR_QMText(canvas, x, y, text, length, size, accent);
}

/* Round results share the whole display, like the match awards. They must
 * remain legible over death cameras, scoreboards and split-screen dividers. */
static qboolean
SCR_DrawRoundResult(void)
{
	const short *stats = cl.frame.playerstate.stats;
	int mode = stats[STAT_MATCH_MODE];
	if (cls.state != ca_active || !cl.refresh_prepped ||
		(mode != MATCH_ZOMBIES && mode != MATCH_SURVIVAL) ||
		stats[STAT_OBJECTIVE] != ROUND_OVER ||
		(stats[STAT_LAYOUTS] & (LAYOUT_DM_AWARDS | LAYOUT_QUARTERMASTER)))
		return false;

	int winner = stats[STAT_OBJECTIVE_A+2];
	int seconds = stats[STAT_OBJECTIVE_TIME];
	const char *name = NULL;
	int color = PP_UI_BRASS;
	if (mode == MATCH_ZOMBIES && winner == ZOMBIE_WIN_INFECTED)
	{
		name = "ZOMBIES";
		color = 194;
	}
	else if (mode == MATCH_ZOMBIES && winner == ZOMBIE_WIN_SURVIVORS)
	{
		name = "SURVIVORS";
		color = 61;
	}
	else if (stats[STAT_LAYOUTS] & LAYOUT_TEAM_DEATHMATCH)
	{
		if (winner == PP_TEAM_GREEN || winner == PP_TEAM_RED)
		{
			name = winner == PP_TEAM_GREEN ? "GREEN TEAM" : "RED TEAM";
			color = winner == PP_TEAM_GREEN ? 61 : 194;
		}
	}
	else if (winner > 0 && winner <= MAX_CLIENTS)
	{
		name = cl.clientinfo[winner-1].name;
		if (!*name) name = va("PLAYER %d", winner);
	}

	float scale = fminf(viddef.width / 320.0f, viddef.height / 240.0f);
	if (scale <= 0) return false;
	quartermaster_canvas_t canvas = {
		.x = (viddef.width - (int)(320 * scale)) / 2,
		.y = (viddef.height - (int)(240 * scale)) / 2,
		.scale = scale, .y_scale = scale
	};

	if (SCR_UseHandheldScores(viddef.width, viddef.height))
	{
		int w = viddef.width, y = (viddef.height - 98) / 2;
		Draw_Fill(2, y, w - 4, 98, PP_UI_SURFACE);
		Draw_Fill(2, y, w - 4, 3, color);
		SCR_PanelText(4, y + 10, w - 8, 14, 1, name ? "ROUND WINNER" : "ROUND OVER", true);
		const char *result = name ? name : "DRAW";
		int glyph = Q_min(20, (w - 8) / Q_max(1, (int)strlen(result)));
		SCR_PanelText(4, y + 33, w - 8, glyph, 1, result, false);
		SCR_PanelText(4, y + 63, w - 8, 12, 1, va("NEXT ROUND IN %d", seconds), true);
		for (int i = 0; i < 4; ++i)
			Draw_Fill(w / 2 - 42 + 22*i, y + 85, 18, 4, i < seconds ? color : PP_UI_EDGE);
		return true;
	}
	SCR_QMFill(&canvas, 31, 56, 258, 81, 0);
	SCR_QMFill(&canvas, 32, 57, 256, 78, PP_UI_SURFACE);
	SCR_QMFill(&canvas, 32, 57, 256, 2, color);
	SCR_QMFill(&canvas, 44, 71, 55, 1, PP_UI_BRASS);
	SCR_QMFill(&canvas, 221, 71, 55, 1, PP_UI_BRASS);
	SCR_DMCenterText(&canvas, 160, 66, name ? "ROUND WINNER" : "ROUND OVER", 1.125f, true);
	const char *title = name ? name : "DRAW";
	float size = fminf(2.75f, 29.0f / strlen(title));
	SCR_DMCenterText(&canvas, 160, 94 - (int)(4 * size), title, size, false);
	SCR_DMCenterText(&canvas, 160, 114, va("NEXT ROUND IN %d", seconds), 1, true);
	for (int i = 0; i < 4; ++i)
		SCR_QMFill(&canvas, 119 + i * 21, 127, 19, 2, i < seconds ? color : PP_UI_EDGE);
	return true;
}

static const clientinfo_t *
SCR_DMWinnerSoldier(int playernum)
{
	if (playernum < 0 || playernum >= MAX_CLIENTS || !cl.configstrings[CS_PLAYERSKINS + playernum][0])
	{
		return NULL;
	}
	const clientinfo_t *ci = &cl.clientinfo[playernum];
	return ci->model && ci->skin ? ci : NULL;
}

static void
SCR_DMDrawSalute(const quartermaster_canvas_t *canvas, const clientinfo_t *ci,
	int center, int width, float yaw, int time, float opacity)
{
	const int top = 49;
	const int height = 113;
	int x = center - width / 2;
	float pose = FRAME_salute01 + (FRAME_salute06 - FRAME_salute01) * SCR_QMFade((time - 140) / 470.0f) +
		(FRAME_salute11 - FRAME_salute06) * SCR_QMFade((time - DM_WINNER_SALUTE_LOWER) / 540.0f);
	int next_frame = (int)ceilf(pose);
	entity_t body = {
		.model = ci->model, .skin = ci->skin, .flags = RF_FULLBRIGHT,
		.frame = next_frame, .oldframe = (int)pose, .backlerp = next_frame - pose,
		.origin = {84, 0, -3}, .oldorigin = {84, 0, -3}, .angles = {0, yaw, 0}
	};
	refdef_t view = {
		.x = canvas->x + (int)(x * canvas->scale),
		.y = canvas->y + (int)(top * canvas->y_scale),
		.width = (int)(width * canvas->scale), .height = (int)(height * canvas->y_scale),
		.fov_y = 40, .time = time * 0.001f, .rdflags = RDF_NOWORLDMODEL,
		.entities = &body, .num_entities = 1
	};

	if (opacity <= 0 || view.width <= 0 || view.height <= 0)
	{
		return;
	}

	SCR_QMFill(canvas, x - 1, top - 1, width + 2, height + 2, PP_UI_EDGE);
	view.fov_x = CalcFov(view.fov_y, view.height, view.width);
	R_RenderFrame(&view);
	Draw_SetUIOpacity(1 - 0.92f * opacity);
	Draw_Fill(view.x, view.y, view.width, view.height, 0);
	Draw_SetUIOpacity(opacity);
}

#include "cl_matchhud.inc"

static void
SCR_DMHandheldCenter(int x, int y, int width, int size, const char *text, qboolean accent)
{
	int length = strlen(text);
	int glyph = Q_min(size, (width - 8) / Q_max(1, length));
	SCR_MHLetters(x + (width - glyph * length) / 2, y, glyph, text, length, accent);
}

static qboolean
SCR_DrawDeathmatchWinner(void)
{
	dm_match_winner_t winner;
	const short *stats = cl.frame.playerstate.stats;

	if (cls.state != ca_active || !(stats[STAT_LAYOUTS] & LAYOUT_DM_AWARDS))
	{
		return false;
	}

	float scale = fminf(viddef.width / 320.0f, viddef.height / 240.0f);
	int time = SCR_DeathmatchTime(&cl.frame);
	quartermaster_canvas_t canvas = {
		.x = (viddef.width - (int)(320 * scale)) / 2,
		.y = (viddef.height - (int)(240 * scale)) / 2,
		.scale = scale,
		.y_scale = scale
	};
	float arrive, leave, reveal;
	int rule, y;
	const clientinfo_t *first, *second;
	qboolean portraits;

	if (time >= DM_WINNER_END || scale <= 0 || !SCR_DMReadWinner(cl.layout, &winner))
	{
		return false;
	}
	first = SCR_DMWinnerSoldier(winner.playernums[0]);
	second = SCR_DMWinnerSoldier(winner.playernums[1]);
	portraits = first || second;

	arrive = SCR_QMFade(time / 560.0f);
	leave = SCR_QMFade((DM_WINNER_END - time) / (float)DM_WINNER_FADE);
	reveal = SCR_QMFade((time - 160) / 560.0f);
	rule = (int)(244 * reveal);
	y = (int)(8 * (1 - reveal));

	Draw_SetUIOpacity(0.78f * arrive + 0.22f * (1 - leave));
	Draw_Fill(0, 0, viddef.width, viddef.height, 0);
	Draw_SetUIOpacity(arrive * leave);
	int w = viddef.width, h = viddef.height;
	qboolean handheld = SCR_UseHandheldScores(w, h);
	const char *heading = winner.count == 1 ? "MATCH WINNER" : "TIED FOR FIRST";
	if (handheld)
	{
		/* Reserve room below the portraits for two full-width names and the score. */
		canvas.scale = canvas.y_scale = fminf(scale, (h - 140) / 113.0f);
		canvas.x = (w - (int)(320 * canvas.scale)) / 2;
		canvas.y = 36 - (int)(49 * canvas.scale);
		Draw_Fill(0, 0, w, h, PP_UI_SURFACE);
		SCR_DMHandheldCenter(0, 7, w, 16, heading, true);
		Draw_Fill(4, 28, w - 8, 1, PP_UI_BRASS);
		Draw_Fill(4, h - 34, w - 8, 1, PP_UI_BRASS);
	}
	else
	{
		SCR_QMFill(&canvas, 12, portraits ? 12 : 45, 296, portraits ? 216 : 150, PP_UI_EDGE);
		SCR_QMFill(&canvas, 13, portraits ? 13 : 46, 294, portraits ? 214 : 148, PP_UI_SURFACE);
		SCR_DMCenterText(&canvas, 160, portraits ? 24 : 63, heading, 1.1f, true);
		SCR_QMFill(&canvas, 160 - rule / 2, portraits ? 40 : 83, rule, 1, PP_UI_BRASS);
		SCR_QMFill(&canvas, 160 - rule / 2, portraits ? 196 : 154, rule, 1, PP_UI_BRASS);
	}

	Draw_SetUIOpacity(reveal * leave);
	if (first)
	{
		SCR_DMDrawSalute(&canvas, first, winner.count == 1 ? 160 : 89, 108, 163, time, reveal * leave);
	}
	if (second)
	{
		SCR_DMDrawSalute(&canvas, second, 231, 108, 197, time, reveal * leave);
	}
	if (handheld)
	{
		int start = portraits ? 36 + (int)(113 * canvas.scale) : 29;
		int lines = winner.count == 1 ? 1 : winner.count == 2 ? 2 : 3;
		int row = (start + h - 34 - lines * 20) / 2 + y;
		SCR_DMHandheldCenter(0, row, w, 16, winner.names[0], false);
		if (lines > 1)
			SCR_DMHandheldCenter(0, row + 20, w, 16, winner.names[1], false);
		if (lines > 2)
			SCR_DMHandheldCenter(0, row + 40, w, 12, va("+%d MORE", winner.count - 2), false);
		if (stats[STAT_LAYOUTS] & LAYOUT_TEAM_DEATHMATCH)
			SCR_DrawTeamScores(&cl.frame.playerstate, 0, h - 31, w, 2);
		else
			SCR_DMHandheldCenter(0, h - 25, w, 16,
				va("%d %s", winner.score, PP_ScoreUnit(stats[STAT_MATCH_MODE], winner.score)), true);
		Draw_SetUIOpacity(1.0f);
		return true;
	}
	if (winner.count == 1)
	{
		SCR_DMCenterText(&canvas, 160, (portraits ? 170 : 105) + y, winner.names[0], 2.125f, false);
	}
	else
	{
		SCR_DMCenterText(&canvas, portraits ? 89 : 160, (portraits ? 169 : 94) + y,
			winner.names[0], portraits ? 1.0f : 1.5f, false);
		SCR_DMCenterText(&canvas, portraits ? 231 : 160, (portraits ? 169 : 113) + y,
			winner.names[1], portraits ? 1.0f : 1.5f, false);
		if (winner.count > ARRLEN(winner.names))
		{
			SCR_DMCenterText(&canvas, 160, (portraits ? 184 : 137) + y,
				va("+%d MORE", winner.count - (int)ARRLEN(winner.names)), 0.875f, false);
		}
	}
	if (stats[STAT_LAYOUTS] & LAYOUT_TEAM_DEATHMATCH)
	{
		SCR_DrawTeamScores(&cl.frame.playerstate, canvas.x,
			canvas.y + (int)((portraits ? 205 : 165) * canvas.scale),
			(int)(320 * canvas.scale), 1.5f * canvas.scale);
	}
	else
	{
		SCR_DMCenterText(&canvas, 160, portraits ? 205 : 169,
			va("%d %s", winner.score, PP_ScoreUnit(stats[STAT_MATCH_MODE], winner.score)), 1.5f, true);
	}
	Draw_SetUIOpacity(1.0f);
	return true;
}

static qboolean
SCR_DMReadLine(char **cursor, char *line, size_t size, qboolean *highlight)
{
	const char *kind;

	if (strcmp(COM_Parse(cursor), "yv"))
	{
		return false;
	}
	COM_Parse(cursor); /* Legacy layout position. */
	kind = COM_Parse(cursor);
	*highlight = !strcmp(kind, "string2");
	if (!*highlight && strcmp(kind, "string"))
	{
		return false;
	}
	Q_strlcpy(line, COM_Parse(cursor), size);
	return line[0] != '\0';
}

static qboolean
SCR_DMReadAwards(char *layout, dm_award_card_t *cards, int *before, int *balance)
{
	char heading[32];
	qboolean highlight;
	long start, total;

	if (strcmp(COM_Parse(&layout), "dmawards"))
	{
		return false;
	}
	start = strtol(COM_Parse(&layout), NULL, 10);
	total = strtol(COM_Parse(&layout), NULL, 10);
	if (start < -1 || total < Q_max(0, start) || total > INT_MAX || strcmp(COM_Parse(&layout), "xv"))
	{
		return false;
	}
	*before = (int)start;
	*balance = (int)total;
	COM_Parse(&layout);
	if (!SCR_DMReadLine(&layout, heading, sizeof(heading), &highlight))
	{
		return false;
	}
	for (int i = 0; i < DM_AWARD_COUNT; i++)
	{
		dm_award_card_t *card = &cards[i];
		char *points;

		if (!SCR_DMReadLine(&layout, card->title, sizeof(card->title), &card->won) ||
			!SCR_DMReadLine(&layout, card->winner, sizeof(card->winner), &highlight))
		{
			return false;
		}
		points = strstr(card->title, "  +");
		if (!points)
		{
			return false;
		}
		card->reward = Q_clamp(strtol(points + 3, NULL, 10), 0, 999);
		*points = '\0';
	}
	return true;
}

static void
SCR_AwardWinner(const dm_award_card_t *card, char *winner)
{
	/* Shorten the server's "Name & 2 more (7)" without losing the tie
	 * count or the result. Names themselves can contain an ampersand. */
	Q_strlcpy(winner, card->winner, sizeof(card->winner));
	char *tie = strrchr(winner, '&');
	if (tie && tie > winner && tie[-1] == ' ')
	{
		char *end;
		long others = strtol(tie + 1, &end, 10);
		if (others > 0 && others < MAX_CLIENTS && !strncmp(end, " more (", 7))
		{
			char suffix[sizeof(card->winner)];
			Com_sprintf(suffix, sizeof(suffix), "+%ld%s", others, end + 5);
			Q_strlcpy(tie, suffix, sizeof(card->winner) - (tie - winner));
		}
	}
}

/* Each local player sees their own winners, ties and wallet. At 120 lines,
 * six pairs of native-size rows fit between an 8px heading and a balance. */
static void
SCR_SplitAward(int x, int y, int w, int step, const dm_award_card_t *card)
{
	const char *name = card->title;
	if (!strncmp(name, "Most ", 5)) name += 5;
	if (!strcmp(name, "Sprues Found")) name = "Sprues";
	if (!strcmp(name, "Longest Streak")) name = "Streak";
	char winner[sizeof(card->winner)];
	SCR_AwardWinner(card, winner);
	int cols = (w - 8) / 8;
	Draw_Fill(x + 1, y, w - 2, step, card->won ? PP_UI_FOCUS : PP_UI_ROW);
	if (card->won) Draw_Fill(x + 1, y, 2, step - 1, PP_UI_BRASS);
	int title_cols = cols;
	if (strcmp(winner, "No winner"))
	{
		char amount[8];
		Com_sprintf(amount, sizeof(amount), "+%d", card->reward);
		title_cols -= (int)strlen(amount) + 1;
		SCR_MHLetters(x + w - 4 - 8 * strlen(amount), y, 8, amount, 4, true);
	}
	SCR_MHLetters(x + 4, y, 8, name, title_cols, true);
	/* Shorten only the name when the result needs the remaining columns. */
	if ((int)strlen(winner) > cols)
	{
		char *suffix = strrchr(winner, '(');
		char *others = strrchr(winner, '+');
		if (others && suffix && others < suffix && (int)strlen(others) + 2 <= cols)
			suffix = others;
		if (suffix && suffix > winner)
		{
			int keep = cols - (int)strlen(suffix) - 1;
			if (keep > 0)
			{
				winner[keep] = '>';
				memmove(winner + keep + 1, suffix, strlen(suffix) + 1);
			}
		}
	}
	SCR_MHLetters(x + 4, y + 8, 8, winner, cols, card->won);
}

/* Use the full height of the square panel. Keep all six award rows fixed
 * while the winners appear so the player can keep reading earlier rows. */
static void
SCR_DMHandheldCard(int x, int y, int w, int step, const dm_award_card_t *card)
{
	qboolean awarded = strcmp(card->winner, "No winner") != 0;
	int right = x + w - 6, text = x + 8;
	int title = Q_min(12, (step - 3) / 2);
	int length = strlen(card->title);
	char winner[sizeof(card->winner)];

	Draw_Fill(x + 2, y, w - 4, step - 1, card->won ? PP_UI_FOCUS : PP_UI_ROW);
	if (card->won)
		Draw_Fill(x + 2, y, 3, step - 1, PP_UI_BRASS);
	if (awarded)
	{
		char reward[8];
		Com_sprintf(reward, sizeof(reward), "+%d", card->reward);
		/* Give the title, reward and icon the same share per character. */
		title = Q_min(title, (right - text - 6) / (length + (int)strlen(reward) + 1));
		right -= title;
		Draw_StretchPic(right, y + 1, title, title, "i_sprues.png");
		right -= 2 + title * (int)strlen(reward);
		SCR_MHLetters(right, y + 1, title, reward, 4, true);
	}
	else
		title = Q_min(title, (right - text) / Q_max(1, length));
	SCR_MHLetters(text, y + 1, title, card->title, length, card->won);

	SCR_AwardWinner(card, winner);
	int glyph = Q_min(16, Q_min(step - title - 3, (w - 12) / Q_max(1, (int)strlen(winner))));
	SCR_MHLetters(text, y + title + 2, glyph, winner, sizeof(winner), card->won);
}

static void
SCR_DMHandheldBalance(int x, int y, int w, int total, int gain, const char *next)
{
	char amount[16];
	Com_sprintf(amount, sizeof(amount), "%d", total);
	int right = x + w - 6;
	int digits = strlen(amount);
	int length = strlen(next);
	int available = right - (x + 24) - 4;
	int size = Q_min(16, Q_max(available / (digits + length), (available - 10 * length) / digits));
	int glyph = Q_min(12, (available - digits * size) / length);

	Draw_Fill(x + 2, y, w - 4, 1, PP_UI_BRASS);
	Draw_StretchPic(x + 5, y + 3, 16, 16, "i_sprues.png");
	SCR_MHLetters(x + 24, y + 11 - size / 2, size, amount, 10, true);
	SCR_MHLetters(right - glyph * length, y + 11 - glyph / 2, glyph, next, length, gain > 0);
}

static void
SCR_DMDrawAwardCard(const quartermaster_canvas_t *canvas, const match_canvas_t *panels,
	const dm_award_card_t *card, int i, int age, float scene, qboolean narrow)
{
	int y = 51 + i * 22;
	int width = narrow ? 173 : 292;
	float arrival = SCR_QMFade(age / 350.0f);
	float sweep = SCR_QMFade((age - 80) / 540.0f);
	int x = 14 + (int)(10 * (1.0f - arrival));
	qboolean awarded = strcmp(card->winner, "No winner") != 0;

	Draw_SetUIOpacity(scene * arrival * (awarded ? 1.0f : 0.62f));
	SCR_QMFill(canvas, x, y, width, 20, card->won ? PP_UI_FOCUS : PP_UI_ROW);
	if (card->won)
	{
		SCR_QMFill(canvas, x, y, 2, 20, PP_UI_BRASS);
		if (sweep > 0 && sweep < 1)
		{
			SCR_QMFill(canvas, x + 2, y + 19, (int)((width - 6) * sweep), 1, PP_UI_BRASS);
		}
	}
	if (narrow)
	{
		/* The letters of the final scores beside it. */
		float left = 4.5f * x - 720, top = 229.5f + 99 * i;

		SCR_MHText(panels, left + 24, top + 12, 24, card->title, card->won);
		SCR_MHText(panels, left + 24, top + 52, SCR_MHFit(panels, card->winner, 20, 4.5f * width - 48), card->winner, card->won);
		if (awarded)
		{
			SCR_QMPicture(canvas, x + 158, y + 2, 9, 9, "i_sprues.png");
			SCR_MHTextRight(panels, left + 4.5f * 154, top + 12, 24, va("+%d", card->reward), card->won);
		}
		return;
	}
	SCR_QMText(canvas, x + 8, y + 2, card->title, 24, 1.0f, card->won);
	SCR_QMText(canvas, x + 8, y + 11, card->winner, 35, 0.875f, false);
	if (awarded)
	{
		SCR_QMPicture(canvas, x + 269, y + 4, 12, 12, "i_sprues.png");
		SCR_QMText(canvas, x + 231, y + 5, va("+%d", card->reward), 4, 1.125f, card->won);
	}
}

/* The final scores, on the same grid as the awards. */
static void
SCR_DMDrawFinalScore(const match_canvas_t *c, const match_row_t *row, int i, qboolean own)
{
	enum { LEFT = 1102 - 960, WIDE = 514 };
	float top = 229.5f + 99 * i;
	char score[16];

	Com_sprintf(score, sizeof(score), "%d", row->score);
	SCR_MHRow(c, LEFT, top, WIDE, 90, own);
	SCR_MHTextRight(c, LEFT + 46, top + 12, 24, va("%d", row->rank), own);
	SCR_MHText(c, LEFT + 70, top + 12, 24,
		own ? "YOU" : va("%.*s", Q_min(13, 17 - (int)strlen(score)), cl.clientinfo[row->player].name), own);
	SCR_MHTextRight(c, LEFT + WIDE - 18, top + 12, 24, score, own);

	const char *line = va("%d KILL%s, %d DEATH%s", row->kills, row->kills == 1 ? "" : "S",
		row->deaths, row->deaths == 1 ? "" : "S");
	SCR_MHText(c, LEFT + 70, top + 52, SCR_MHFit(c, line, 20, WIDE - 80), line, false);
}

static int
SCR_FramePlayer(const frame_t *frame)
{
	for (int i = 1; i < SS_MAX_LOCAL_PLAYERS && frame != &cl.frame; i++)
	{
		const ss_local_player_t *slot = SS_GetSlot(i);

		if (slot && frame == &slot->frame)
		{
			return slot->playernum;
		}
	}
	return cl.playernum;
}

void
SCR_DrawDeathmatchAwards(char *layout, const frame_t *frame, int left, int top, int width, int height)
{
	dm_award_card_t cards[DM_AWARD_COUNT];
	dm_match_winner_t winner;
	int before, balance;
	int time = SCR_DeathmatchTime(frame);
	int gain = 0;
	float scale = fminf(width / 320.0f, height / 240.0f);
	quartermaster_canvas_t canvas = {
		.x = left + (width - (int)(320 * scale)) / 2,
		.y = top + (height - (int)(240 * scale)) / 2,
		.scale = scale,
		.y_scale = scale
	};
	int fade_start = DM_AWARDS_DURATION * 1000 - DM_AWARDS_FADE_OUT - DM_AWARDS_BLACK_HOLD;
	float fade = SCR_QMFade((time - fade_start) / (float)DM_AWARDS_FADE_OUT);
	float title = SCR_QMFade((time - 600) / 950.0f);
	float backdrop;
	qboolean has_winner;
	float scene;

	/* A lost packet can hold back the awards while the snapshot already asks for
	 * them. Until they arrive, the layout is still the old score list. */
	if (scale <= 0 || strncmp(layout, "dmawards ", 9))
	{
		return;
	}
	if (!SCR_DMReadAwards(layout, cards, &before, &balance))
	{
		SCR_QMFill(&canvas, 0, 0, 320, 240, PP_UI_SURFACE);
		SCR_QMFill(&canvas, 16, 32, 288, 1, PP_UI_BRASS);
		SCR_ExecuteViewportLayout(layout, frame, cl.playernum, left, top, width, height, scale);
		return;
	}
	if (dm_award_audio.servercount != cl.servercount)
	{
		dm_award_audio.servercount = cl.servercount;
		dm_award_audio.reveals = dm_award_audio.payouts = 0;
	}
	if (before < 0)
	{
		fade = 0;
	}
	has_winner = SCR_DMReadWinner(layout, &winner);
	backdrop = 0.72f * SCR_QMFade(time / 900.0f);
	if (has_winner)
	{
		float intro = SCR_QMFade((time - DM_WINNER_END) / (float)(DM_AWARDS_FIRST - DM_WINNER_END));

		backdrop = 1 - 0.28f * intro;
		title *= intro;
	}
	scene = 1.0f - fade;

	Draw_SetUIOpacity(backdrop + (1 - backdrop) * fade);
	Draw_Fill(left, top, width, height, 0);
	Draw_SetUIOpacity(scene * title);
	qboolean handheld = SCR_UseHandheldScores(width, height);
	const char *heading = has_winner ? "MATCH AWARDS" : "MATCH COMPLETE";
	int row_top = top, step = 0;
	qboolean split = !handheld && SCR_SmallPanel(width) && height >= 112;
	if (split)
	{
		Draw_Fill(left, top, width, height, PP_UI_SURFACE);
		if (height >= 116)
		{
			SCR_PanelText(left, top + 1, width, 8, 1, "MATCH AWARDS", false);
			row_top += 10;
		}
		step = (height - (row_top - top) - 10) / DM_AWARD_COUNT;
	}
	else if (handheld)
	{
		char lines[2][24];
		Draw_Fill(left, top, width, height, PP_UI_SURFACE);
		SCR_DMHandheldCenter(left, top + 2, width, 16, heading, false);
		row_top += 20;
		if (SCR_DMReadBest(layout, lines))
		{
			for (int i = 0; i < 2 && lines[i][0]; i++)
			{
				SCR_DMHandheldCenter(left, row_top, width, 10, lines[i], i == 0);
				row_top += 11;
			}
		}
		Draw_Fill(left + 2, row_top, width - 4, 1, PP_UI_BRASS);
		row_top += 2;
		step = (top + height - row_top - (before < 0 ? 0 : 22)) / DM_AWARD_COUNT;
	}
	else
	{
		SCR_QMFill(&canvas, 9, 10, 302, 220, PP_UI_EDGE);
		SCR_QMFill(&canvas, 10, 11, 300, 218, PP_UI_SURFACE);
		SCR_QMText(&canvas, 20, 21 + (int)(5 * (1 - title)), heading,
			14, 1.7f, false);
		SCR_DMDrawBest(&canvas, layout);
		SCR_QMFill(&canvas, 20, 44, (int)(280 * SCR_QMFade((time - 1250) / 1100.0f)), 1, PP_UI_BRASS);
	}

	match_row_t rows[DM_TABLE_ROWS];
	match_canvas_t panels = SCR_MHPanels(left, top, width, height);
	/* Only where its small letters can be read. */
	int scores = !handheld && !split && panels.unit * 20 >= 8 ? Q_min(DM_AWARD_COUNT, SCR_ReadMatchTable(layout, rows)) : 0;

	for (int i = 0; i < DM_AWARD_COUNT; i++)
	{
		int age = time - DM_AWARDS_FIRST - i * DM_AWARDS_INTERVAL;
		if (age < 0)
		{
			break;
		}
		if (i < scores)
		{
			Draw_SetUIOpacity(scene * SCR_QMFade(age / 350.0f));
			SCR_DMDrawFinalScore(&panels, &rows[i], i, rows[i].player == SCR_FramePlayer(frame));
		}
		if (handheld || split)
		{
			Draw_SetUIOpacity(scene * SCR_QMFade(age / 350.0f));
			if (split) SCR_SplitAward(left, row_top + i * step, width, step, &cards[i]);
			else SCR_DMHandheldCard(left, row_top + i * step, width, step, &cards[i]);
		}
		else
			SCR_DMDrawAwardCard(&canvas, &panels, &cards[i], i, age, scene, scores > 0);
		SCR_DMAwardCue(&dm_award_audio.reveals, i, age, "misc/menu2.wav", 0.80f);
		if (cards[i].won && cards[i].reward > 0 && before >= 0 && gain < balance - before)
		{
			int reward = Q_min(cards[i].reward, balance - before - gain);
			int count_time = age - DM_AWARDS_COUNT_DELAY;

			gain += (int)(reward * SCR_QMFade(count_time / (float)DM_AWARDS_COUNT_DURATION));
			SCR_DMAwardCue(&dm_award_audio.payouts, i, count_time - DM_AWARDS_COUNT_DURATION,
				"items/sprue_pickup.wav", 0.65f);
		}
	}

	if (before >= 0)
	{
		Draw_SetUIOpacity(scene * title * SCR_QMFade((time - 1900) / 500.0f));
		char next[32];
		if (balance > before)
			Com_sprintf(next, sizeof(next), "+%d IN AWARDS", gain);
		else
			Q_strlcpy(next, strstr(layout, "\"Quartermaster opens next\"") ?
				"SHOP OPENS NEXT" : "NEXT ROUND SOON", sizeof(next));
		if (split)
			SCR_PanelText(left, top + height - 9, width, 8, 1,
				va("%d +%d", before + gain, gain), true);
		else if (handheld)
			SCR_DMHandheldBalance(left, top + height - 22, width, before + gain, gain, next);
		else
		{
			SCR_QMFill(&canvas, 14, 191, 292, 32, PP_UI_ROW);
			SCR_QMFill(&canvas, 14, 191, 292, 1, PP_UI_BRASS);
			SCR_QMPicture(&canvas, 22, 200, 15, 15, "i_sprues.png");
			SCR_QMText(&canvas, 44, 197, "SPRUES", 6, 0.875f, false);
			SCR_QMText(&canvas, 44, 207, va("%d", before + gain), 10, 1.5f, true);
			SCR_QMText(&canvas, 300 - 8 * (int)strlen(next), 203, next, 16, 1.0f, true);
		}
	}
	Draw_SetUIOpacity(1.0f);
}

static void
SCR_QMUpdateIntro(void)
{
	qboolean active = cls.state == ca_active &&
		(cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_QUARTERMASTER);
	int elapsed, music_time;

	if (!active)
	{
		quartermaster_intro.active = false;
		return;
	}
	if ((cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_LOCAL_SHOP) || strstr(cl.layout, " qmdm "))
	{
		quartermaster_intro.active = true;
		quartermaster_intro.server = cl.servercount;
		quartermaster_intro.time = QM_TITLE_END + QM_MENU_DELAY + QM_MENU_FADE;
		return;
	}

	music_time = OGG_MissionCompleteTime();
	if (!quartermaster_intro.active || quartermaster_intro.server != cl.servercount)
	{
		quartermaster_intro.active = true;
		quartermaster_intro.start = cls.realtime;
		quartermaster_intro.server = cl.servercount;
		quartermaster_intro.music = music_time >= 0 && music_time < 1200;
		quartermaster_intro.skipped = false;
		quartermaster_intro.time = 0;
	}

	elapsed = cls.realtime - quartermaster_intro.start;
	if (quartermaster_intro.skipped)
	{
		elapsed = QM_TITLE_END + cls.realtime - quartermaster_intro.skip_at;
	}
	else if (quartermaster_intro.music && music_time >= 0 &&
		elapsed < QM_TITLE_END + QM_MENU_DELAY + QM_MENU_FADE + 2000)
	{
		elapsed = music_time;
	}

	/* Buffer restarts and music toggles must never replay an earlier phase. */
	quartermaster_intro.time = Q_max(quartermaster_intro.time, elapsed);
}

static qboolean
SCR_QuartermasterCanSelect(void)
{
	return quartermaster_intro.active &&
		quartermaster_intro.time >= QM_TITLE_END + QM_MENU_DELAY + QM_MENU_FADE;
}

qboolean
SCR_QuartermasterConfirm(void)
{
	if (SCR_QuartermasterCanSelect())
	{
		return true;
	}
	if (cls.key_dest == key_game && quartermaster_intro.active &&
		!quartermaster_intro.skipped && quartermaster_intro.time < QM_TITLE_END)
	{
		quartermaster_intro.skipped = true;
		quartermaster_intro.skip_at = cls.realtime;
	}
	return false;
}

void
SCR_QuartermasterInput(int slot, const player_state_t *ps, usercmd_t *cmd)
{
	qboolean fire = (cmd->buttons & BUTTON_ATTACK) != 0;
	qboolean in_shop = (ps->stats[STAT_LAYOUTS] & LAYOUT_QUARTERMASTER) != 0;

	/* A local respawn shop has no shared mission intro, even in a secondary slot. */
	if (!fire || !in_shop || (ps->stats[STAT_LAYOUTS] & (LAYOUT_RESPAWN_SHOP | LAYOUT_LOCAL_SHOP)))
	{
		quartermaster_buttons[slot].block_fire = false;
	}
	else if (!SCR_QuartermasterCanSelect())
	{
		if (!quartermaster_buttons[slot].fire)
		{
			SCR_QuartermasterConfirm();
		}
		quartermaster_buttons[slot].block_fire = true;
	}

	if (quartermaster_buttons[slot].block_fire)
	{
		cmd->buttons &= ~BUTTON_ATTACK;
	}
	quartermaster_buttons[slot].fire = fire;
}

static void
SCR_QMTitleWord(int center, int y, const char *word, float scale, float entrance, float leave)
{
	int advance = (int)(scale * (8 + 1.5f * (1 - entrance)));
	int x = center - ((int)strlen(word) * advance) / 2;

	if (entrance <= 0.0f || leave <= 0.0f)
	{
		return;
	}

	Draw_SetUIOpacity(entrance * leave);
	for (int i = 0; word[i]; i++, x += advance)
	{
		Draw_CharScaled(x, y + (int)(10 * scale * (1 - entrance)), word[i], scale);
	}
	Draw_SetUIOpacity(1.0f);
}

static void
SCR_QMDrawTitle(int left, int top, int width, int height, int time)
{
	float entrance = SCR_QMFade((time - QM_TITLE_OPEN) / 700.0f);
	float second = SCR_QMFade((float)(time - QM_TITLE_SECOND_WORD) / QM_TITLE_SECOND_WORD_FADE);
	float leave = 1.0f - SCR_QMFade((float)(time - QM_TITLE_END) / QM_TITLE_OUTRO);
	float rise = Q_clamp((float)(time - QM_TITLE_OPEN) / (QM_TITLE_HIT - QM_TITLE_OPEN), 0.0f, 1.0f);
	float hit = time >= QM_TITLE_HIT ? 1.0f - SCR_QMFade((time - QM_TITLE_HIT) / 550.0f) : 0.0f;
	float size = fminf(width / 107.0f, height / 63.0f);
	float text_scale = size * (0.94f + rise * 0.06f + hit * 0.085f);
	int center = left + width / 2;
	int baseline = top + height / 2;
	int rule_width = (int)(size * (44 + rise * 32));
	int thickness = Q_max(1, (int)(size / 3));

	if (entrance <= 0.0f)
	{
		return;
	}

	Draw_SetUIOpacity(entrance * leave);
	Draw_Fill(center - rule_width / 2, baseline - (int)(16 * size), rule_width, thickness, PP_UI_EDGE);
	Draw_SetUIOpacity(1.0f);

	SCR_QMTitleWord(center, baseline - (int)(10 * size), "MISSION", text_scale, entrance, leave);
	SCR_QMTitleWord(center, baseline + (int)(1.75f * size), "COMPLETE!", text_scale, second, leave);
}

/* The range uses the same per-viewport input routing as a local shop. */
static quartermaster_canvas_t
SCR_RangeCanvas(int left, int top, int width, int height)
{
	quartermaster_canvas_t c = {0};
	c.scale = fminf(width / 320.f, height / 240.f);
	c.pixel_text = width >= 224 && width < 320 && height >= 234;
	c.y_scale = c.pixel_text ? height / 240.f : c.scale;
	c.x = left + (width - (int)(320*c.scale))/2;
	c.y = top + (height - (int)(240*c.y_scale))/2;
	return c;
}

static void
SCR_QMScores(char *layout, quartermaster_canvas_t c, qboolean gamepad)
{
	SCR_QMFill(&c, 6, 5, 308, 229, PP_UI_EDGE);
	SCR_QMFill(&c, 7, 6, 306, 227, PP_UI_SURFACE);
	SCR_QMFill(&c, 12, 29, 296, 1, PP_UI_BRASS);
	while (layout && *layout)
	{
		if (strcmp(COM_Parse(&layout), "yv")) continue;
		int y = atoi(COM_Parse(&layout));
		if (y < 10 || y > 220) return;
		qboolean accent = !strcmp(COM_Parse(&layout), "string2");
		const char *line = COM_Parse(&layout);
		if (y >= 49 && y < 193)
			SCR_QMFill(&c, 12, y - 2, 296, 11, accent ? PP_UI_FOCUS : PP_UI_ROW);
		if (y == 216 && !gamepad) line = "FIRE   UNREADY";
		SCR_QMText(&c, 16, y, line, 37, .975f, accent);
	}
}

static const char *const range_medals[] = {"pp_range_bronze.png", "pp_range_silver.png", "pp_range_gold.png"};

static void
SCR_DrawRangeAward(char *data, quartermaster_canvas_t c, unsigned int age, qboolean gamepad)
{
	static const char *const names[] = {"BRONZE", "SILVER", "GOLD"};
	static const int colors[] = {157, 173, PP_UI_BRASS};
	int medal = atoi(COM_Parse(&data));
	int score = atoi(COM_Parse(&data));
	int record = atoi(COM_Parse(&data));
	int paid = atoi(COM_Parse(&data));
	int balance = atoi(COM_Parse(&data));
	if (medal < 0 || medal >= ARRLEN(range_medals) || score < 1 || score > 1000 ||
		paid < 0 || paid > 25 || balance < paid)
		return;

	int color = colors[medal];
	float pop = SCR_QMFade(age / 285.f);
	float settle = SCR_QMFade(((float)age - 285) / 165.f);
	float tally = SCR_QMFade(((float)age - 180) / 610.f);
	int size = 74 + (int)(66*pop - 10*settle);
	int h = (int)(size*c.scale/c.y_scale);
	Draw_SetUIOpacity(.88f);
	SCR_QMFill(&c, 6, 6, 308, 228, PP_UI_SURFACE);
	Draw_SetUIOpacity(1.f);
	SCR_QMFill(&c, 6, 6, 308, 2, color);
	SCR_QMFill(&c, 6, 233, 308, 1, color);
	SCR_QMFill(&c, 18, 22, 22, 2, color);
	SCR_QMFill(&c, 280, 22, 22, 2, color);
	SCR_QMText(&c, 48, 15, "TRIAL COMPLETE", 14, 2.f, true);
	const char *title = COM_Parse(&data);
	int len = Q_min(36, (int)strlen(title));
	SCR_QMText(&c, 160 - 4*len, 36, title, len, 1.f, false);

	/* A burst on landing, then a handful of slow glints around the ribbon. */
	SCR_QMPicture(&c, 78-size/2, 112-h/2, size, h, range_medals[medal]);
	for (int i = 0; i < 14; ++i)
	{
		float a = i * (2.f*M_PI / 14.f);
		float flash = SCR_QMFade(((float)age - 230) / 500.f);
		float glow = .5f + .5f*sinf(age*.004f + i*7.7f);
		int radius = 41 + (int)(flash*14) + i%3*3;
		int x = 78 + (int)(radius*cosf(a));
		int y = 112 + (int)(radius*sinf(a));
		if (abs(x-78) < 28 || age < 230)
			continue;
		int r = 1 + (int)(3*(1-flash) + 2*glow);
		Draw_SetUIOpacity((1-flash) + flash*glow);
		SCR_QMFill(&c, x-r, y, 2*r+1, 1, color);
		SCR_QMFill(&c, x, y-r, 1, 2*r+1, color);
		SCR_QMFill(&c, x, y, 1, 1, 254);
	}
	Draw_SetUIOpacity(1.f);
	SCR_QMText(&c, 152, 57, names[medal], 6, 2.f, false);
	SCR_QMText(&c, 152, 80, va("%d PTS", (int)(score*tally)), 8, 1.5f, true);
	SCR_QMFill(&c, 152, 97, 146, 2, PP_UI_EDGE);
	SCR_QMFill(&c, 152, 97, (int)(146*score*tally/1000), 2, color);
	SCR_QMText(&c, 152, 105, record ? "NEW DRILL RECORD" : "FINAL SCORE", 17, .875f, record);
	SCR_QMPicture(&c, 150, 121, 22, c.pixel_text ? 17 : 22, "pp_range_timer.png");
	SCR_QMText(&c, 176, 122, "TIME", 4, .875f, true);
	SCR_QMText(&c, 176, 134, COM_Parse(&data), 5, 1.f, false);
	SCR_QMPicture(&c, 224, 121, 22, c.pixel_text ? 17 : 22, "pp_range_accuracy.png");
	SCR_QMText(&c, 250, 122, "ACCURACY", 8, .875f, true);
	SCR_QMText(&c, 250, 134, COM_Parse(&data), 4, 1.f, false);
	SCR_QMText(&c, 152, 156, COM_Parse(&data), 20, .875f, false);

	float reward = SCR_QMFade(((float)age - 500) / 415.f);
	int credited = (int)(reward*paid);
	SCR_QMFill(&c, 16, 181, 288, 29, PP_UI_ROW);
	SCR_QMFill(&c, 16, 181, 3, 29, color);
	SCR_QMPicture(&c, 25, 185, 21, 21, "i_sprues.png");
	const char *status = COM_Parse(&data);
	if (paid)
	{
		Draw_SetUIOpacity(reward);
		SCR_QMText(&c, 52, 190, va("+%d SPRUES", credited), 10, 1.25f, true);
		Draw_SetUIOpacity(1.f);
	}
	else
		SCR_QMText(&c, 52, 192, status, 16, .875f, true);
	const char *unlock = COM_Parse(&data);
	if (*unlock)
	{
		SCR_QMFill(&c, 16, 167, 288, 12, PP_UI_FOCUS);
		SCR_QMText(&c, 160 - 4 * Q_min(36, (int)strlen(unlock)), 169, unlock, 36, 1, true);
	}
	const char *total = va("BALANCE %d", balance - paid + credited);
	SCR_QMText(&c, 295 - 7*(int)strlen(total), 192, total, 18, .875f, false);
	SCR_QMText(&c, gamepad ? 80 : 56, 218, gamepad ? "A CONTINUE    B EXIT" :
		"ENTER CONTINUE    ESC EXIT", 27, 1.f, false);
}

static void
SCR_DrawRange(char *data, int left, int top, int width, int height, qboolean gamepad)
{
	quartermaster_canvas_t c = SCR_RangeCanvas(left, top, width, height);
	int row = atoi(COM_Parse(&data));
	SCR_QMFill(&c, 6, 4, 308, 232, PP_UI_EDGE);
	SCR_QMFill(&c, 7, 5, 306, 230, PP_UI_SURFACE);
	SCR_QMFill(&c, 12, 10, 296, 34, PP_UI_ROW);
	SCR_QMFill(&c, 12, 10, 3, 34, PP_UI_BRASS);
	SCR_QMText(&c, 21, 15, "GREEN ARMY   /   TRAINING RANGE", 35, .875f, true);
	SCR_QMText(&c, 20, 27, COM_Parse(&data), 25, 1.25f, false);
	SCR_QMText(&c, 20, 51, "WEAPON RECORD", 20, .875f, true);
	SCR_QMText(&c, 20, 63, COM_Parse(&data), 34, 1.f, false);
	SCR_QMText(&c, 20, 75, COM_Parse(&data), 34, 1.f, true);
	for (int i = 0; i < 3; ++i)
	{
		SCR_QMRow(&c, 90 + i*20, 20, i == row);
		SCR_QMText(&c, 42, 96 + i*20, COM_Parse(&data), 33, 1.f, i == row);
	}
	SCR_QMText(&c, 20, 157, "BEST ON SELECTED DRILL", 32, .875f, true);
	SCR_QMText(&c, 20, 169, COM_Parse(&data), 36, 1.f, false);
	SCR_QMFill(&c, 12, 182, 296, 16, PP_UI_ROW);
	SCR_QMText(&c, 20, 186, COM_Parse(&data), 38, .9375f, true);
	SCR_QMText(&c, 20, 205, COM_Parse(&data), 40, .875f, true);
	for (int i = 0; i < 3; ++i)
	{
		const char *token = COM_Parse(&data);
		int medal = token[0] - '0';
		if (medal >= 0 && medal < ARRLEN(range_medals) && !token[1])
		{
			int w = c.pixel_text ? 24 : 18;
			SCR_QMPicture(&c, 28-w/2, 91 + i*20, w, 18, range_medals[medal]);
		}
		else
			SCR_QMFill(&c, 25, 99 + i*20, 6, 1, PP_UI_EDGE);
	}
	SCR_QMText(&c, 20, 222, gamepad ? "UP/DOWN DRILL    A START    B BACK" :
		"UP/DOWN DRILL   ENTER START   ESC BACK", 40, .875f, true);
}

void
SCR_DrawQuartermaster(char *layout, const frame_t *frame, const cl_qm_purchase_t *purchase,
	int left, int top, int width, int height, qboolean gamepad)
{
	qboolean wide = width >= 560 && width >= height * 1.48f;
	const char *depot = wide ? "pp_quartermaster_depot.jpg" : "pp_quartermaster_depot_compact.jpg";
	qboolean respawn = (frame->playerstate.stats[STAT_LAYOUTS] & (LAYOUT_RESPAWN_SHOP | LAYOUT_LOCAL_SHOP)) != 0;
	qboolean dm = !respawn && strstr(layout, " qmdm ") && frame->playerstate.stats[STAT_DM_INTERMISSION] > 0;
	int backdrop_fade = dm ? DM_DEPOT_FADE : QM_BACKDROP_FADE;
	int menu_delay = dm ? DM_SHOP_MENU_DELAY : QM_MENU_DELAY;
	int menu_fade = dm ? DM_SHOP_MENU_FADE : QM_MENU_FADE;
	int elapsed = respawn ? menu_delay + menu_fade :
		dm ? Q_max(0, SCR_DeathmatchTime(frame) - DM_AWARDS_DURATION * 1000) :
		(quartermaster_intro.active ? quartermaster_intro.time - QM_TITLE_END : QM_MENU_DELAY + QM_MENU_FADE);
	float blackout = elapsed < 0 ?
		SCR_QMFade((float)(quartermaster_intro.time - QM_CAMERA_HOLD) / QM_CAMERA_FADE) : 1.0f;
	int pic_width, pic_height;

	if (width <= 0 || height <= 0 || blackout <= 0.0f)
	{
		return;
	}

	Draw_SetUIOpacity(blackout);
	Draw_Fill(left, top, width, height, 0);
	Draw_SetUIOpacity(1.0f);
	SCR_AddDirtyPoint(left, top);
	SCR_AddDirtyPoint(left + width - 1, top + height - 1);
	if (elapsed < 0)
	{
		SCR_QMDrawTitle(left, top, width, height, quartermaster_intro.time);
		return;
	}

	Draw_GetPicSize(&pic_width, &pic_height, depot);
	if (pic_width > 0 && pic_height > 0)
	{
		int art_width = wide ? Q_min(width, height * pic_width * 6 / (pic_height * 5)) : width;

		Draw_SetUIOpacity(SCR_QMFade((float)elapsed / backdrop_fade));
		Draw_StretchPic(left + width - art_width, top, art_width, height, depot);
		Draw_SetUIOpacity(1.0f);
	}
	if (!dm && !quartermaster_intro.skipped && elapsed < QM_TITLE_OUTRO)
	{
		SCR_QMDrawTitle(left, top, width, height, quartermaster_intro.time);
	}
	/* Backdrop and fade cover every pixel. Inset only the menu at physical
	 * screen edges, keeping the inner split boundaries available for text. */
	const ss_viewport_t menu = SCR_GameBirdHUDViewport((ss_viewport_t){
		.x = left, .y = top, .w = width, .h = height});
	left = menu.x;
	top = menu.y;
	width = menu.w;
	height = menu.h;
	if (!strncmp(layout, range_award_prefix, sizeof(range_award_prefix) - 1))
	{
		SCR_DrawRangeAward(layout + sizeof(range_award_prefix) - 1,
			SCR_RangeCanvas(left, top, width, height), (unsigned int)cls.realtime - purchase->start_time, gamepad);
		return;
	}
	if (!strncmp(layout, "range ", 6))
	{
		SCR_DrawRange(layout + 6, left, top, width, height, gamepad);
		return;
	}
	if (elapsed < menu_delay || strncmp(layout, qm_layout_prefix, sizeof(qm_layout_prefix) - 1))
	{
		return;
	}

	Draw_SetUIOpacity(SCR_QMFade((float)(elapsed - menu_delay) / menu_fade));
	char *page = layout + sizeof(qm_layout_prefix) - 1;
	if (!strncmp(page, "qmscores ", 9) && SCR_TVMenu(width, height))
		SCR_TVShopScores(page, left, top, width, height, gamepad);
	else if (!strncmp(page, "qmscores ", 9))
		SCR_QMScores(page, SCR_RangeCanvas(left, top, width, height), gamepad);
	else
		SCR_QMDrawMenu(page, purchase, left, top, width, height, wide, gamepad);
	Draw_SetUIOpacity(1.0f);
}


static const char *
SCR_GameBirdStatIcon(const player_state_t *ps, int stat, const char *fallback)
{
	const char *icon = SCR_HUDStatIcon(ps->stats[stat]);

	return icon[0] ? icon : fallback;
}

/* TVs can crop the outer edges of a 480p image. Reserve five percent
 * of the full display on each exposed edge, never at a split divider. */
ss_viewport_t
SCR_GameBirdHUDViewport(ss_viewport_t view)
{
	const char *tv = getenv("GAMEBIRD_TV_MODE");
	if (!tv || strcmp(tv, "1") || viddef.width < 320)
		return view;

	const int dx = (viddef.width + 19) / 20;
	const int dy = (viddef.height + 19) / 20;
	if (view.x + view.w == viddef.width) view.w -= dx;
	if (view.y + view.h == viddef.height) view.h -= dy;
	if (!view.x) { view.x += dx; view.w -= dx; }
	if (!view.y) { view.y += dy; view.h -= dy; }
	return view;
}

static void
SCR_DrawGameBirdStat(const player_state_t *ps, int column, int stat, int icon_stat,
	const char *fallback, int color, int flash, float scale, int bottom, const ss_viewport_t *hud)
{
	const char *icon = SCR_GameBirdStatIcon(ps, icon_stat, fallback);
	int icon_w, icon_h, field_w, group_w, group_h, x, y;

	Draw_GetPicSize(&icon_w, &icon_h, icon);
	if (icon_w < 0 || icon_h < 0)
	{
		icon_w = icon_h = 0;
	}
	field_w = (int)((3 * CHARACTER_WIDTH + 2) * scale);
	group_w = field_w + (int)((icon_w + 2) * scale);
	group_h = (int)((icon_h > 24 ? icon_h : 24) * scale);
	x = hud->x + (2 * column + 1) * hud->w / 6 - group_w / 2;
	y = bottom - group_h;
	SCR_AddDirtyPoint(x, y);
	SCR_AddDirtyPoint(x + group_w - 1, y + group_h - 1);

	if (ps->stats[STAT_FLASHES] & flash)
	{
		Draw_PicScaled(x, y + (group_h - (int)(24 * scale)) / 2, "field_3", scale);
	}
	SCR_DrawFieldScaled(x, y + (group_h - (int)(24 * scale)) / 2,
		color, 3, ps->stats[stat], scale);
	if (icon_w > 0 && icon_h > 0)
	{
		Draw_PicScaled(x + field_w + (int)(2 * scale), y, icon, scale);
	}
}

static void
SCR_DrawGameBirdStats(const ss_viewport_t *hud)
{
	const player_state_t *ps = &cl.frame.playerstate;
	float scale = fminf(SCR_GetHUDScale(),
		fminf(viddef.width / 320.0f, viddef.height / 240.0f));
	const int left = hud->x + 4, right = hud->x + hud->w - 4;
	const int top = hud->y + 4, bottom = hud->y + hud->h - 4;
	int health_color, ammo_color;
	const char *icon;
	int icon_w, icon_h;

	if (cls.state != ca_active || !cl.refresh_prepped || scale <= 0)
	{
		return;
	}
	/* Keep the three columns stable when armor/ammo are empty. */
	health_color = ps->stats[STAT_HEALTH] > 25 ? 0 :
		(ps->stats[STAT_HEALTH] > 0 ? (cl.frame.serverframe >> 2) & 1 : 1);
	ammo_color = ps->stats[STAT_AMMO] > 5 ? 0 : (cl.frame.serverframe >> 2) & 1;
	if (ps->pmove.pm_type == PM_VEHICLE || (ps->stats[STAT_LAYOUTS] & LAYOUT_HELICOPTER_PILOT))
	{
		SCR_DrawHUDStat(left, bottom - (int)(HUD_STAT_ICON_SIZE * scale), 0,
			"HULL", ps->stats[STAT_HEALTH], false, scale);
	}
	else
	{
		SCR_DrawGameBirdStat(ps, 0, STAT_HEALTH, STAT_HEALTH_ICON, "i_health",
			health_color, 1, scale, bottom, hud);
		SCR_DrawGameBirdStat(ps, 1, STAT_ARMOR, STAT_ARMOR_ICON, "i_jacketarmor",
			0, 2, scale, bottom, hud);
	}
	if (ps->stats[STAT_AMMO] >= 0)
	{
		SCR_DrawGameBirdStat(ps, 2, STAT_AMMO, STAT_AMMO_ICON, "a_bullets",
			ammo_color, 4, scale, bottom, hud);
	}
	SCR_DrawGrenadeHUD(ps, right, top, scale);
	SCR_DrawSpruesHUD(ps, right, top + (int)(SCR_HUD_STAT_ROW_STEP * scale),
		scale, true);

	/* Keep transient status information above the bottom row. */
	if (ps->stats[STAT_TIMER] > 0)
	{
		icon = SCR_GameBirdStatIcon(ps, STAT_TIMER_ICON, "");
		int timer_y = top + (int)(SCR_HUD_STAT_ROW_STEP * scale);
		SCR_DrawFieldScaled(left, timer_y, 0, 2, ps->stats[STAT_TIMER], scale);
		if (icon[0])
		{
			Draw_PicScaled(left + (int)(36 * scale), timer_y, icon, scale);
		}
	}
	if (ps->stats[STAT_PICKUP_STRING] > 0 && ps->stats[STAT_PICKUP_STRING] < MAX_CONFIGSTRINGS)
	{
		char text[64];
		int columns = (hud->w - 8) / (8 * scale);
		Q_strlcpy(text, cl.configstrings[ps->stats[STAT_PICKUP_STRING]],
			(size_t)Q_min(columns + 1, (int)sizeof(text)));
		if (SCR_SmallPanel(viddef.width))
		{
			int glyph = strlen(text) <= 22 ? 10 : 8;
			int rows = (int)strlen(text) * glyph > viddef.width - 8 ? 2 : 1;
			int y = viddef.height - 30 - rows * (glyph + 2);
			Draw_Fill(2, y - 1, viddef.width - 4, rows * (glyph + 2) + 1, PP_UI_SURFACE);
			SCR_PanelText(4, y + 1, viddef.width - 8, glyph, rows, text, false);
		}
		else DrawStringScaled((viddef.width - (int)(strlen(text) * 8 * scale)) / 2,
			bottom - (int)(52 * scale), text, scale);
	}
	icon = SCR_GameBirdStatIcon(ps, STAT_HELPICON, "");
	if (icon[0])
	{
		Draw_GetPicSize(&icon_w, &icon_h, icon);
		if (icon_w > 0 && icon_h > 0)
		{
			Draw_PicScaled((viddef.width - (int)(icon_w * scale)) / 2,
				bottom - (int)((icon_h + 38) * scale), icon, scale);
		}
	}
	icon = SCR_GameBirdStatIcon(ps, STAT_SELECTED_ICON, "");
	if (icon[0])
	{
		Draw_PicScaled(left, top, icon, scale);
	}
	if (!(ps->stats[STAT_SPECTATOR] && (ps->stats[STAT_LAYOUTS] & LAYOUT_DEATHMATCH)) &&
		(ps->stats[STAT_FRAGS] || ps->stats[STAT_SPECTATOR]))
	{
		const char *line = ps->stats[STAT_SPECTATOR] ? "SPECTATOR" :
			va("%d %s", ps->stats[STAT_FRAGS], PP_ScoreUnit(ps->stats[STAT_MATCH_MODE], ps->stats[STAT_FRAGS]));
		if (SCR_SmallPanel(viddef.width))
		{
			int y = viddef.height - 64;
			if (ps->pmove.pm_type == PM_VEHICLE && !(ps->stats[STAT_LAYOUTS] & LAYOUT_JEEP_DRIVER))
				line = va("%d", ps->stats[STAT_FRAGS]);
			Draw_Fill(2, y, 4 + 8 * strlen(line), 12, PP_UI_SURFACE);
			DrawStringScaled(4, y + 2, line, 1);
		}
		else DrawStringScaled(left, bottom - (int)(68 * scale), line, scale);
	}
}

/*
 * The status bar is a small layout program that
 * is based on the stats array
 */
static void
SCR_DrawStats(void)
{
	qboolean panels = false;
	const ss_viewport_t hud = SCR_GameBirdHUDViewport((ss_viewport_t){
		.w = viddef.width, .h = viddef.height});

	if (cls.state == ca_active && cl.refresh_prepped)
	{
		float scale = SCR_GetHUDScale();
		const player_state_t *ps = &cl.frame.playerstate;
		float badges = fminf(scale, fminf(viddef.width / 320.0f, viddef.height / 240.0f));
		int inset = Q_max(4, (int)(8 * badges));
		int badge_y = inset, badge_x = inset;
		int team_y = (int)(6 * scale);
		int objective_y = team_y;
		qboolean teams = ps->stats[STAT_LAYOUTS] & LAYOUT_TEAM_DEATHMATCH;
		if (scr_gamebird_hud && scr_gamebird_hud->value)
		{
			/* Weapon, perks, ultimate and grenade count share the top row.
			 * The second row has the timer and sprues in the corners. */
			int row = (int)(SCR_HUD_STAT_ROW_STEP * badges);
			badge_x = hud.x + 4 + row;
			badge_y = hud.y + 4;
			team_y = badge_y + row;
			objective_y = badge_y + 2 * row;
			if (SCR_SmallPanel(viddef.width))
			{
				/* Keep the entire score strip below both corner counters. */
				team_y = objective_y;
				objective_y += teams ? 16 : 0;
			}
		}
		else if (teams)
		{
			badge_y += SCR_MatchPanelsWork(ps) ? 0 : Q_max(18, (int)(18 * scale));
			objective_y += Q_max(16, (int)(16 * scale));
		}
		SCR_DrawLoadoutHUD(ps, -1, badge_x, badge_y, badges);
		panels = SCR_DrawMatchHUD(ps, scale);
		if (!panels)
		{
			qboolean score_table = SCR_UseHandheldScores(viddef.width, viddef.height) &&
				(ps->stats[STAT_LAYOUTS] & 1) && strstr(cl.layout, "client ");
			if (!score_table)
			{
				SCR_DrawTeamScores(ps, hud.x, team_y, hud.w, scale);
				SCR_DrawObjective(ps, hud.x, objective_y, hud.w, badges);
			}
			const char *arrival = M_ArrivalLine();
			if (arrival && !score_table)
			{
				int strip = Q_max(6, (int)(8 * badges)) * 3 / 2 + Q_max(2, (int)(2 * badges));

				if (SCR_SmallPanel(viddef.width)) strip = 28;
				SCR_DrawStrip(arrival, hud.x, objective_y + (ps->stats[STAT_MATCH_MODE] ? strip : 0),
					hud.w, badges);
			}
		}
		if (ps->stats[STAT_LAYOUTS] & LAYOUT_RESPAWN_SHOP)
		{
			/* Make room for the spawn controls in place of the health and ammo bar. */
			if (!panels)
			{
				SCR_DrawSpruesHUD(ps, hud.x + hud.w - inset, hud.y + inset, badges,
					scr_gamebird_hud && scr_gamebird_hud->value);
			}
			return;
		}
		SCR_DrawRescueHUD(&cl.frame.playerstate, -1, 0, 0, viddef.width, viddef.height,
			scale);
		SCR_DrawVehicleHint(&cl.frame.playerstate, -1, 0, 0, viddef.width, viddef.height,
			scale);
	}
	if (scr_gamebird_hud && scr_gamebird_hud->value)
	{
		SCR_DrawGameBirdStats(&hud);
		return;
	}
	corner_bar_drawn = panels;
	SCR_ExecuteLayoutString(cl.configstrings[CS_STATUSBAR]);
	corner_bar_drawn = false;
	if (panels)
	{
		SCR_DrawCornerBar(&cl.frame.playerstate, SCR_GetHUDScale());
		return;
	}

	/* Saved levels can restore a status bar from before the grenade HUD. */
	if (cls.state == ca_active && cl.refresh_prepped)
	{
		float scale = SCR_GetHUDScale();

		SCR_DrawGrenadeHUD(&cl.frame.playerstate, viddef.width / 2 + (int)(122 * scale),
			viddef.height - (int)(84 * scale), scale);
		SCR_DrawSpruesHUD(&cl.frame.playerstate, viddef.width - (int)(8 * scale),
			(int)(22 * scale), scale, false);
	}
}

static void
SCR_DrawLayout(void)
{
	if (!cl.frame.playerstate.stats[STAT_LAYOUTS])
	{
		return;
	}

	if (!SCR_DrawMatchLayout(cl.layout, &cl.frame.playerstate, cl.playernum, NULL,
		0, 0, viddef.width, viddef.height))
	{
		SCR_ExecuteLayoutString(cl.layout);
	}
}

/* The slime sticks to the outside of this viewport. Loose drops carry on
 * towards the middle and fall as the two sheets recede. */
void
SCR_DrawMonsterChange(int slot_index, int x, int y, int w, int h)
{
	const ss_local_player_t *slot = slot_index > 0 ? SS_GetSlot(slot_index) : NULL;
	const frame_t *frame = slot ? &slot->frame : &cl.frame;
	const short *stats = frame->playerstate.stats;
	int number = (slot ? slot->playernum : cl.playernum) + 1;
	if (!PP_InfectedView(stats) || stats[STAT_HEALTH] <= 0 || stats[STAT_SPECTATOR] ||
		stats[STAT_DM_ULTIMATE] != ZULT_MONSTROSITY || stats[STAT_DM_CHARGE] >= 0 ||
		number <= 0 || number >= (slot ? slot->entity_count : cl_numentities))
		return;
	const centity_t *player = slot ? &slot->entities[number] : &cl_entities[number];
	int age = CL_MonsterChangeAge(player, cl.time);
	if (player->serverframe != frame->serverframe || age <= 0 || age >= 780)
		return;

	float reach = Q_min(.36f * w, .58f * h);
	for (int side = 0; side < 2; ++side)
	{
		int ms = age - side * 35;
		if (ms <= 0) continue;
		float hit = SCR_QMFade(ms / 155.f);
		float fade = SCR_QMFade((670 - ms) / 425.f);
		int width = reach * hit * (.52f + .48f * fade);
		if (width && fade > 0)
		{
			Draw_SetUIOpacity(.90f * hit * fade);
			Draw_StretchPicBlended(side ? x + w - width : x, y, width, h,
				side ? "pp_morph_right.png" : "pp_morph_left.png");
		}
		for (int i = 0; i < 12; ++i)
		{
			int seed = i * 7 + side * 13;
			float t = (ms - 80 - seed % 83) / 580.f;
			if (t <= 0 || t >= 1) continue;
			int size = Q_max(1, (int)(reach * (.02f + .012f * (seed % 5)) * (1 - .6f*t)));
			int dx = reach * (.18f + (.54f + .05f * (seed % 9)) * t * (2 - t));
			int dy = h * (.13f + .06f * (seed % 12) - .33f*t + .62f*t*t);
			if (dy + size > h || dx + size > w) continue;
			Draw_SetUIOpacity(SCR_QMFade(t * 6) * SCR_QMFade((1 - t) * 2));
			Draw_StretchPicBlended(side ? x + w - dx - size : x + dx, y + dy,
				size, size, "pp_morph_drop.png");
		}
	}
	Draw_SetUIOpacity(1);
}

/* The sniper's scope picture: the view is black outside a large circle, with a
 * thin cross through it, the circle closing in as the zoom comes on. Built from
 * strips of fills, so it needs no image. */
void
SCR_DrawScopeMask(int x, int y, int w, int h, float progress)
{
	const float radius = PP_ScopeIrisRadius(progress, w, h, Cvar_VariableValue("cl_scope_size"));
	const int band = Q_max(1, h / 270);
	int row;

	if (radius <= 0.0f)
	{
		return;
	}

	for (row = 0; row < h; row += band)
	{
		const int bh = Q_min(band, h - row);
		const float half = PP_ScopeRowHalfWidth(radius, row + bh * 0.5f - h * 0.5f);

		if (half <= 0.0f)
		{
			Draw_Fill(x, y + row, w, bh, 0);
		}
		else
		{
			const int left = Q_clamp((int)(w * 0.5f - half + 0.5f), 0, w);
			const int right = Q_clamp((int)(w * 0.5f + half + 0.5f), 0, w);

			if (left > 0)
			{
				Draw_Fill(x, y + row, left, bh, 0);
			}
			if (right < w)
			{
				Draw_Fill(x + right, y + row, w - right, bh, 0);
			}
		}
	}

	if (progress >= 0.85f)
	{
		const int thickness = band;
		const int span = Q_min((int)(radius * 2.0f), Q_max(w, h));
		const int cx = x + w / 2;
		const int cy = y + h / 2;

		Draw_Fill(Q_max(x, cx - span / 2), cy - thickness / 2, Q_min(span, w), thickness, 0);
		Draw_Fill(cx - thickness / 2, Q_max(y, cy - span / 2), thickness, Q_min(span, h), 0);
	}

	SCR_AddDirtyPoint(x, y);
	SCR_AddDirtyPoint(x + w - 1, y + h - 1);
}

static void
SCR_DrawADSOverlay(void)
{
	const char *overlay_pic;
	static int ads_last_muzzle_seq = 0;
	static float ads_kick_offset = 0.0f;
	const float ads_kick_impulse = 20.0f;
	const float ads_kick_return_speed = 68.0f;
	const float ads_kick_max = 40.0f;
	qboolean kick_enabled;
	int kick_y = 0;

	if (!CL_IsADSActive())
	{
		ads_kick_offset = 0.0f;
		ads_last_muzzle_seq = pp_viewmodel_muzzle_seq;
		return;
	}

	const char *base_pic = CL_GetADSOverlayPicName();
	overlay_pic = CL_PlayerADSPic(CL_ColorClientinfo(CL_CameraClientNum(&cl.frame.playerstate)), base_pic);
	if (!overlay_pic)
	{
		ads_kick_offset = 0.0f;
		ads_last_muzzle_seq = pp_viewmodel_muzzle_seq;
		return;
	}

	if (!Draw_FindPic(overlay_pic))
	{
		ads_kick_offset = 0.0f;
		ads_last_muzzle_seq = pp_viewmodel_muzzle_seq;
		return;
	}

	kick_enabled = Q_stricmp(base_pic, "ads_railgun.png") != 0;

	if (kick_enabled)
	{
		if (pp_viewmodel_muzzle_seq != ads_last_muzzle_seq)
		{
			ads_kick_offset += ads_kick_impulse;
			if (ads_kick_offset > ads_kick_max)
			{
				ads_kick_offset = ads_kick_max;
			}
		}

		ads_kick_offset -= ads_kick_return_speed * cls.rframetime;
		if (ads_kick_offset < 0.0f)
		{
			ads_kick_offset = 0.0f;
		}

		kick_y = (int)(ads_kick_offset * (viddef.height / 480.0f) + 0.5f);
	}
	else
	{
		ads_kick_offset = 0.0f;
	}

	ads_last_muzzle_seq = pp_viewmodel_muzzle_seq;

	{
		int pic_w = 0;
		int pic_h = 0;

		Draw_GetPicSize(&pic_w, &pic_h, overlay_pic);
		if (pic_w > 0 && pic_h > 0)
		{
			float scale = Q_min(viddef.width / (float)pic_w, viddef.height / (float)pic_h);
			int draw_w = (int)(pic_w * scale + 0.5f);
			int draw_h = (int)(pic_h * scale + 0.5f);
			int draw_x = (viddef.width - draw_w) / 2;
			int draw_y = (viddef.height - draw_h) / 2 + kick_y;

			Draw_StretchPic(draw_x, draw_y, draw_w, draw_h, overlay_pic);
		}
		else
		{
			Draw_StretchPic(0, kick_y, viddef.width, viddef.height, overlay_pic);
		}
	}
	SCR_AddDirtyPoint(0, 0);
	SCR_AddDirtyPoint(viddef.width - 1, viddef.height - 1);
}

void
SCR_DrawScreenImageOverlay(const cl_screen_image_t *image,
	int x, int y, int width, int height)
{
	int pic_w = 0, pic_h = 0;
	int draw_w, draw_h, draw_x, draw_y;
	double w, h, scale;

	if (!image || !image->pic[0] || width <= 0 || height <= 0 ||
		(int)(image->endtime - (unsigned int)cls.realtime) <= 0)
	{
		return;
	}

	if (!Draw_FindPic(image->pic))
	{
		return;
	}

	Draw_GetPicSize(&pic_w, &pic_h, image->pic);
	if (pic_w <= 0 || pic_h <= 0)
	{
		return;
	}

	w = image->width > 0 ? image->width : pic_w;
	h = image->height > 0 ? image->height : pic_h;
	if (image->width <= 0 && image->height > 0)
	{
		w = (double)pic_w * h / pic_h;
	}
	else if (image->height <= 0 && image->width > 0)
	{
		h = (double)pic_h * w / pic_w;
	}

	/* Fit the complete image inside this player's viewport, preserving aspect. */
	scale = fmin(1.0, fmin(width / w, height / h));
	draw_w = (int)(w * scale);
	draw_h = (int)(h * scale);
	if (draw_w <= 0 || draw_h <= 0)
	{
		return;
	}

	draw_x = x + (width - draw_w) / 2;
	draw_y = y + (height - draw_h) / 2;
	Draw_StretchPic(draw_x, draw_y, draw_w, draw_h, image->pic);
	SCR_AddDirtyPoint(draw_x, draw_y);
	SCR_AddDirtyPoint(draw_x + draw_w - 1, draw_y + draw_h - 1);
}

enum { OVERLAY_COLUMNS = 48, OVERLAY_LINES = 8 };

static int
SCR_WrapOverlayText(const char *text, int columns,
	char lines[OVERLAY_LINES][OVERLAY_COLUMNS + 1], int *longest)
{
	int count = 0;

	*longest = 0;
	while (text && *text && count < OVERLAY_LINES)
	{
		int remaining = strlen(text);
		int length = Q_min(remaining, columns);

		if (remaining > columns)
		{
			while (length > 0 && text[length] != ' ')
			{
				--length;
			}
			if (!length)
			{
				length = columns;
			}
		}
		memcpy(lines[count], text, length);
		lines[count++][length] = '\0';
		*longest = Q_max(length, *longest);
		text += length;
		while (*text == ' ')
		{
			++text;
		}
	}
	return count;
}

static int
SCR_TipBindingKey(const ss_local_player_t *slot, qboolean gamepad,
	const char *command, int preferred)
{
	int first = gamepad ? K_JOY_FIRST_BTN : 0;
	int last = gamepad ? K_JOY_FIRST_BTN_ALT : K_JOY_FIRST_BTN;
	int found = -1;
	qboolean builtin = SCR_GameBirdPad(slot, gamepad);

	for (int key = first; key < last; ++key)
	{
		/* The default profile also binds triggers and sticks for external pads. */
		if (builtin && !((key >= K_BTN_SOUTH && key <= K_BTN_BACK) ||
			key == K_BTN_START || (key >= K_SHOULDER_LEFT && key <= K_DPAD_RIGHT)))
			continue;
		const char *override = gamepad ? SS_PadBindingOverride(slot, key) : NULL;
		const char *binding = override ? override : keybindings[key];

		if (binding && command[0] != '+' && !strncmp(binding, "cmd ", 4))
		{
			binding += 4;
		}
		if (!binding || strcmp(binding, command))
		{
			continue;
		}
		if (override)
		{
			return key;
		}
		if (found < 0 || key == preferred)
		{
			found = key;
		}
	}
	return found;
}

static const char *
SCR_TipKeyName(const ss_local_player_t *slot, int key)
{
	static char letter[2];
#ifdef PP_VR
	const char *touch = VR_TouchButtonName(key);
	if (touch) return touch;
#else
	static const char *face_buttons[] = {"South button", "East button", "West button", "North button"};

	if (key >= K_BTN_SOUTH && key <= K_BTN_NORTH)
	{
		const char *name = Key_KeynumToString_Joy(key, slot ? slot->device_index - 2 : -1);
		return strncmp(name, "BTN_", 4) ? name : face_buttons[key - K_BTN_SOUTH];
	}
#endif

	switch (key)
	{
		case K_MOUSE1: return "Mouse 1";
		case K_MOUSE2: return "Mouse 2";
		case K_TRIG_LEFT: return "Left Trigger";
		case K_TRIG_RIGHT: return "Right Trigger";
		case K_SHOULDER_LEFT: return "Left Bumper";
		case K_SHOULDER_RIGHT: return "Right Bumper";
		case K_STICK_LEFT: return "Left Stick";
		case K_STICK_RIGHT: return "Right Stick";
		case K_DPAD_UP: return "D-pad Up";
		case K_DPAD_DOWN: return "D-pad Down";
		case K_DPAD_LEFT: return "D-pad Left";
		case K_DPAD_RIGHT: return "D-pad Right";
		case K_BTN_BACK: return "Select";
		default:
			if (key >= 'a' && key <= 'z')
			{
				letter[0] = key - 'a' + 'A';
				return letter;
			}
			return key >= K_JOY_FIRST_BTN ? Key_KeynumToString_Joy(key, slot ? slot->device_index - 2 : -1) : Key_KeynumToString(key);
	}
}

/* The handheld uses the modifier for Use, or modifier + Jump in a vehicle.
 * Prefer a direct per-player Use binding when someone has assigned one. */
static const char *
SCR_UseHint(const ss_local_player_t *slot, qboolean pad, qboolean jump)
{
	int use = SCR_TipBindingKey(slot, pad, "+use", pad ? K_BTN_WEST : 'e');
	if (SCR_GameBirdPad(slot, pad))
	{
		int mod = SCR_TipBindingKey(slot, pad, "+gb_modifier", K_BTN_NORTH);
		if (mod >= 0 && (use < 0 || !SS_PadBindingOverride(slot, use)))
		{
			if (!jump)
				return SCR_TipKeyName(slot, mod);
			int up = SCR_TipBindingKey(slot, pad, "+moveup", K_BTN_EAST);
			static char combo[48];
			Com_sprintf(combo, sizeof(combo), "%s + %s", SCR_TipKeyName(slot, mod),
				up < 0 ? "Jump" : SCR_TipKeyName(slot, up));
			return combo;
		}
	}
	else if (SCR_UsingGameBirdControls(pad))
		return jump ? "Mod + B" : "Mod";
	return use < 0 ? "Use" : SCR_TipKeyName(slot, use);
}

/* Keep the next destination above the sight line and optional actions
 * below it. Use the binding of the person standing at this station. */
static void
SCR_BasePrompt(char *prompt, size_t size, const frame_t *frame, const char *action)
{
	const ss_local_player_t *slot = NULL;
	for (int i = 0; i < SS_MAX_LOCAL_PLAYERS; ++i)
	{
		const ss_local_player_t *s = SS_GetSlot(i);
		if (s && s->active && frame == (i ? &s->frame : &cl.frame))
		{
			slot = s;
			break;
		}
	}
	qboolean pad = slot ? slot->device_index >= 2 : Key_UsingGamepad();
	const char *use = SCR_UseHint(slot, pad, false);
	Com_sprintf(prompt, size, "[%s] %s", use, action);
}

/* The barracks and firing range send a layout after the normal HUD.
 * Draw their directions first so the vitals start below the last line.
 * Keep interaction prompts clear of the bottom-left meter and weapon. */
int
SCR_DrawTVSplitHeader(char *layout, const frame_t *frame, const ss_viewport_t *hud)
{
	qboolean base = !strncmp(layout, "basehint ", 9);
	if (!base && strncmp(layout, "rangehud ", 9)) return 0;
	layout += 9;
	int x = hud->x + 4, y = hud->y + 4, width = hud->w - 8;
	int columns = (width - 12) / 8;
	for (int i = 0; i < 2; ++i)
	{
		const char *line = COM_Parse(&layout);
		int rows = (int)strlen(line) > columns ? 2 : 1;
		if (!*line) continue;
		int h = rows * 10 + 2;
		Draw_Fill(x, y, width, h, PP_UI_SURFACE);
		Draw_Fill(x, y, 2, h, PP_UI_BRASS);
		SCR_TVWrap(x + 6, y + 2, width - 12, line, 1, rows, !i);
		y += h;
	}
	if (base)
	{
		const char *action = COM_Parse(&layout);
		if (*action)
		{
			char prompt[48];
			SCR_BasePrompt(prompt, sizeof(prompt), frame, action);
			int w = Q_min(width - TV_WEAPON_SPACE, (int)strlen(prompt) * 8 + 10);
			int rows = (int)strlen(prompt) * 8 <= w - 10 ? 1 : 2;
			int h = 10 * rows + 2;
			int bottom = hud->y + hud->h - TV_BOTTOM_GAP - TV_BADGE_SIZE - 4;
			Draw_Fill(x + 4, bottom - h, w, h, PP_UI_SURFACE);
			SCR_TVWrap(x + 9, bottom - h + 2, w - 10, prompt, 1, rows, true);
		}
	}
	return y - hud->y;
}

static void
SCR_BaseHint(char *layout, const frame_t *frame, int left, int top, int width, int height)
{
	quartermaster_canvas_t c = SCR_RangeCanvas(left, top, width, height);
	char title[37], detail[37], prompt[48];
	Q_strlcpy(title, COM_Parse(&layout), sizeof(title));
	Q_strlcpy(detail, COM_Parse(&layout), sizeof(detail));
	const char *action = COM_Parse(&layout);
	int w = 8 * Q_max((int)strlen(title), (int)strlen(detail)) + 16;
	int x = (320 - w) / 2;
	int h = detail[0] ? 30 : 17;
	SCR_QMFill(&c, x, 32, w, h, PP_UI_SURFACE);
	SCR_QMFill(&c, x, 32, 2, h, PP_UI_BRASS);
	SCR_QMText(&c, x + 8, 37, title, 36, 1, true);
	SCR_QMText(&c, x + 8, 50, detail, 36, 1, false);
	if (!*action)
		return;
	SCR_BasePrompt(prompt, sizeof(prompt), frame, action);
	w = Q_min(36, (int)strlen(prompt)) * 8 + 16;
	x = (320 - w) / 2;
	SCR_QMFill(&c, x, 164, w, 17, PP_UI_SURFACE);
	SCR_QMText(&c, x + 8, 169, prompt, 36, 1, true);
}

/* Show a single short prompt in the player's tip area. Keep the regular
 * tip queue intact so the first shop tip can follow it. */
static void
SCR_DrawClawHint(int player, int x, int y, int w, int h, int inset)
{
	const ss_local_player_t *slot = SS_GetSlot(player);
	qboolean pad = slot ? slot->device_index >= 2 : Key_UsingGamepad();
	int key = SCR_TipBindingKey(slot, pad, "+use", pad ? K_BTN_WEST : 'e');
	const char *use = pad && key >= 0 && SS_PadBindingOverride(slot, key) ?
		SCR_TipKeyName(slot, key) : SCR_UseHint(slot, pad, true);
	char text[96], lines[OVERLAY_LINES][OVERLAY_COLUMNS + 1];
	int glyph = w >= 576 && h >= 360 ? 16 : 8;
	int columns = Q_min(OVERLAY_COLUMNS, (w - 8) / glyph), longest;
	if (columns < 8) return;
	Com_sprintf(text, sizeof(text), "Climbing Claw  Hold %s", use);
	int count = SCR_WrapOverlayText(text, columns, lines, &longest);
	int width = longest * glyph + 8, height = count * (glyph + 2) + 2;
	if (height > h) return;
	x += (w - width) / 2;
	y += Q_max(0, h - height - inset - 8);
	Draw_Fill(x, y, width, height, PP_UI_SURFACE);
	for (int i = 0; i < count; ++i)
		DrawStringScaled(x + (width - (int)strlen(lines[i]) * glyph) / 2,
			y + 2 + i * (glyph + 2), lines[i], glyph / 8.f);
	SCR_AddDirtyPoint(x, y);
	SCR_AddDirtyPoint(x + width - 1, y + height - 1);
}

static void
SCR_DrawTankHUD(const player_state_t *ps, const ss_local_player_t *slot, const char *exit_hint,
	int x, int y, int w, int h, float scale)
{
	int state = ps->stats[STAT_TANK_HUD];
	int reload = Q_min(state & 255, 100);
	int heat = ps->stats[STAT_TANK_MG_HEAT];
	qboolean hint = (state & TANK_HUD_HINT) && !ps->stats[STAT_SPECTATOR];
	const char *icons[] = {"a_rockets", "a_bullets"};
	const char *labels[] = {reload ? "RELOADING" : "CANNON", heat < 0 ? "COOLING" : "MG HEAT"};
	int percent[] = {100 - reload, Q_min(abs(heat), 100)};
	char keys[2][24] = {{0}};
	int columns = 9;

	if (hint)
	{
		qboolean pad = slot ? slot->device_index >= 2 : Key_UsingGamepad();
		int fire = SCR_TipBindingKey(slot, pad, "+attack", pad ? K_TRIG_RIGHT : K_MOUSE1);
		int aim = SCR_TipBindingKey(slot, pad, "+ads", pad ? K_TRIG_LEFT : K_MOUSE2);
		Q_strlcpy(keys[0], fire < 0 ? "Fire" : SCR_TipKeyName(slot, fire), sizeof(keys[0]));
		Com_sprintf(keys[1], sizeof(keys[1]), "Hold %s", aim < 0 ? "Aim" : SCR_TipKeyName(slot, aim));
		labels[1] = heat < 0 ? "MG COOLING" : "MACHINE GUN";
		columns = Q_max(11, (int)Q_max(strlen(keys[0]), strlen(keys[1])));
	}

	/* Both rows stay in this player's viewport, including handheld splits. */
	int exit_len = ps->stats[STAT_SPECTATOR] ? 0 : (int)strlen(exit_hint);
	int glyph = Q_min((int)(10 * Q_max(0.75f, scale)), h / (hint ? 25 : 20));
	glyph = Q_min(glyph, w / Q_max(columns + 13, exit_len + 10));
	if (glyph < 3)
		return;
	int pad = Q_max(1, glyph / 2);
	int bar = Q_max(1, glyph / 3);
	int side = hint ? 3 * glyph : 2 * glyph;
	int row = side + 2 * pad;
	int width = Q_max(side + columns * glyph + 3 * pad, exit_len * glyph + 2 * pad);
	int height = 2 * row + (exit_len ? glyph + 2 * pad : 0);
	int left = x + w - glyph - width;
	int top = y + h - glyph - height;
	if (SCR_SmallPanel(w) && h >= 220) top -= 22;

	Draw_Fill(left, top, width, height, PP_UI_SURFACE);
	if (exit_len)
	{
		Draw_Fill(left, top + 2 * row, width, glyph + 2 * pad, PP_UI_FOCUS);
		DrawStringScaled(left + (width - exit_len * glyph) / 2, top + 2 * row + pad, exit_hint, glyph / 8.0f);
	}
	Draw_Fill(left, top + row, width, 1, PP_UI_EDGE);
	for (int i = 0; i < 2; ++i)
	{
		int ty = top + i * row + pad;
		int tx = left + side + 2 * pad;
		int filled = (columns * glyph * percent[i] + 99) / 100;
		Draw_StretchPic(left + pad, ty, side, side, icons[i]);
		DrawStringScaled(tx, ty, labels[i], glyph / 8.0f);
		if (hint)
			DrawStringScaled(tx, ty + glyph + pad, keys[i], glyph / 8.0f);
		Draw_Fill(tx, ty + side - bar, columns * glyph, bar, PP_UI_EDGE);
		if (filled)
			Draw_Fill(tx, ty + side - bar, filled, bar, i && heat < 0 ? 180 : PP_UI_BRASS);
	}
	SCR_AddDirtyPoint(left, top);
	SCR_AddDirtyPoint(left + width - 1, top + height - 1);
}

static void
SCR_DrawSpectatorHUD(void)
{
	const player_state_t *ps = &cl.frame.playerstate;
	int chase = ps->stats[STAT_CHASE];
	qboolean gamepad = Key_UsingGamepad();
	char title[40], follow_hint[40], next_hint[40], view_hint[40];
	const char *lines[4] = {title, follow_hint, next_hint, view_hint};
	int count = 2, width = 0;
	float scale;
	int x, y, row;

	if (cls.state != ca_active || !cl.refresh_prepped || cls.key_dest != key_game ||
		!ps->stats[STAT_SPECTATOR] || !(ps->stats[STAT_LAYOUTS] & LAYOUT_DEATHMATCH) ||
		(ps->stats[STAT_LAYOUTS] & 3))
	{
		return;
	}
	scale = fminf(fmaxf(1.25f, SCR_GetHUDScale()),
		fminf(viddef.width / 248.0f, viddef.height / 240.0f));
	if (scale <= 0)
	{
		return;
	}

	if (chase >= CS_PLAYERSKINS && chase < CS_PLAYERSKINS + MAX_CLIENTS)
	{
		const char *skin = cl.configstrings[chase];
		int length = (int)strcspn(skin, "\\");
		Com_sprintf(title, sizeof(title), "%.*s | %s", Q_min(length, 13), skin,
			ps->stats[STAT_SPECTATOR] == SPECTATOR_STANDARD ? "Third person" : "First person");
		count = 4;
	}
	else
	{
		Q_strlcpy(title, "Free camera", sizeof(title));
	}

	int key = SCR_TipBindingKey(NULL, gamepad, "+attack", gamepad ? K_TRIG_RIGHT : K_MOUSE1);
	Com_sprintf(follow_hint, sizeof(follow_hint), "%s  %s", key < 0 ? "Fire" : SCR_TipKeyName(NULL, key),
		count == 4 ? "Free camera" : "Follow target");
	if (count == 4)
	{
		key = SCR_TipBindingKey(NULL, gamepad, "+moveup", gamepad ? K_BTN_SOUTH : K_SPACE);
		Com_sprintf(next_hint, sizeof(next_hint), "%s  Next target", key < 0 ? "Jump" : SCR_TipKeyName(NULL, key));
		const char *use = SCR_UseHint(NULL, gamepad, false);
		Com_sprintf(view_hint, sizeof(view_hint), "%s  Change view", use);
	}

	for (int i = 0; i < count; i++)
	{
		width = Q_max(width, (int)strlen(lines[i]));
	}
	x = (int)(6 * scale);
	row = (int)(10 * scale);
	y = viddef.height - (int)(96 * scale) - count * row;
	Draw_Fill(x, y, (int)((width * 8 + 12) * scale), count * row + (int)(8 * scale), PP_UI_SURFACE);
	DrawAltStringScaled(x + 6 * scale, y + 4 * scale, title, scale);
	for (int i = 1; i < count; i++)
	{
		DrawStringScaled(x + 6 * scale, y + 4 * scale + i * row, lines[i], scale);
	}
}

void
SCR_DrawRespawnHint(const player_state_t *ps, qboolean gamepad, int x, int y, int w, int h)
{
	int layouts = ps->stats[STAT_LAYOUTS];
	if (match_panel_drawn)
	{
		match_panel_drawn = false;
		return;
	}
	qboolean live = (layouts & 1) && (layouts & LAYOUT_LOCAL_SHOP) && PP_MatchShopAvailable(ps->stats);
	if ((!live && !(layouts & LAYOUT_RESPAWN_SHOP)) || (layouts & LAYOUT_QUARTERMASTER))
	{
		return;
	}

	float scale = fminf(w / 320.0f, h / 240.0f);
	float scores = fminf(scale, SCR_GetHUDScale());
	if (scores <= 0)
	{
		return;
	}
	/* A full six-row scoreboard ends 104 units below the viewport center. */
	quartermaster_canvas_t canvas = {
		.x = x + (w - (int)(320 * scale)) / 2,
		.y = y + Q_max(h * 4 / 5, h / 2 + (int)(105 * scores)),
		.scale = scale, .y_scale = scale, .pixel_text = scale < 1 && w >= 224 && h >= 200
	};
	SCR_QMFill(&canvas, 6, 0, 308, 14, PP_UI_SURFACE);
	SCR_QMFill(&canvas, 6, 0, 308, 1, PP_UI_BRASS);
	if (live)
	{
#ifdef PP_VR
		const char *shortcut = "Menu > Quartermaster";
#else
		const char *shortcut = gamepad ? "Start > Quartermaster" : "Enter for Quartermaster";
#endif
		SCR_QMText(&canvas, 12, 3, shortcut, 30, 0.97f, true);
		return;
	}
	SCR_QMText(&canvas, 12, 3, PP_InfectedView(ps->stats) ? "Auto respawn" : "Fire to spawn",
		13, 0.97f, false);
#ifdef PP_VR
	const char *shop_hint = "Menu for Quartermaster";
#else
	const char *shop_hint = gamepad ? "Start for Quartermaster" : "Enter for Quartermaster";
#endif
	SCR_QMText(&canvas, 128, 3, shop_hint, 23, 0.97f, true);
}

void
SCR_DrawVehicleHint(const player_state_t *ps, int local_player,
	int x, int y, int w, int h, float scale)
{
	SCR_DrawVehicleHintAt(ps, local_player, x, y, w, h, scale, 0, 0);
}

void
SCR_DrawVehicleHintAt(const player_state_t *ps, int local_player,
	int x, int y, int w, int h, float scale, int fuel_right, int fuel_y)
{
	int layouts = ps->stats[STAT_LAYOUTS];
	const ss_local_player_t *slot;
	const char *hint;
	const char *action;
	int glyph, text_width;

	if ((layouts & 3) || scale <= 0)
	{
		return;
	}

	if (((ps->pmove.pm_type == PM_VEHICLE && !(layouts & LAYOUT_JEEP_DRIVER)) ||
		(layouts & LAYOUT_HELICOPTER_PILOT)) && ps->stats[STAT_VEHICLE_SECONDS] > 0)
	{
		int seconds = ps->stats[STAT_VEHICLE_SECONDS];
		char timer[24];
		Com_sprintf(timer, sizeof(timer), "REMAINING FUEL %d:%02d", seconds / 60, seconds % 60);
		qboolean split_timer = fuel_right || (SCR_SmallPanel(w) && h < 220 && ps->stats[STAT_MATCH_MODE]);
		if (split_timer)
			Com_sprintf(timer, sizeof(timer), "FUEL %d:%02d", seconds / 60, seconds % 60);
		int length = (int)strlen(timer);
		glyph = Q_max(1, Q_min(Q_min((w - 8) / length, h / 20), (int)(8 * Q_max(1.0f, scale))));
		if (split_timer) glyph = 8;
		text_width = length * glyph;
		int left = x + (w - text_width) / 2, top = y + h / 4 - glyph / 2;
		if (fuel_right)
		{
			/* In TV splits, share the name row opposite the player. */
			left = fuel_right - text_width - 3;
			top = fuel_y;
		}
		else if (split_timer) top = y + 45;
		else if (SCR_SmallPanel(w) && h >= 220)
		{
			/* The objective may take two lines below the team totals. */
			top = y + 4 + 2 * (int)(SCR_HUD_STAT_ROW_STEP * fminf(w / 320.f, h / 240.f))
				+ ((layouts & LAYOUT_TEAM_DEATHMATCH) ? 16 : 0)
				+ (ps->stats[STAT_MATCH_MODE] ? 28 : 0) + 3;
		}
		Draw_Fill(left - 3, top - 3, text_width + 6, glyph + 6, seconds <= 10 ? 180 : PP_UI_SURFACE);
		DrawStringScaled(left, top, timer, glyph / 8.0f);
		SCR_AddDirtyPoint(left - 3, top - 3);
		SCR_AddDirtyPoint(left + text_width + 2, top + glyph + 2);
	}

	if (ps->pmove.pm_type == PM_VEHICLE)
	{
		action = (layouts & LAYOUT_JEEP_DRIVER) ? "exit jeep" : "exit tank";
	}
	else if (layouts & LAYOUT_JEEP_BOARD)
	{
		action = "board jeep";
	}
	else if (layouts & LAYOUT_TANK_BOARD)
	{
		action = "board tank";
	}
	else if (layouts & LAYOUT_HELICOPTER_BOARD)
	{
		action = "board helicopter";
	}
	else if (layouts & LAYOUT_HELICOPTER_PILOT)
	{
		action = (layouts & LAYOUT_HELICOPTER_LANDED) ? "exit helicopter" : NULL;
	}
	else if (ps->pmove.pm_flags & PMF_ON_LADDER)
	{
		action = "let go";
	}
	else if (layouts & LAYOUT_LADDER_GRAB)
	{
#ifdef PP_VR
		action = "grab ladder";
#else
		action = "climb";
#endif
	}
	else if (!(layouts & LAYOUT_DEATHMATCH) && !ps->stats[STAT_SPECTATOR] &&
		!ps->stats[STAT_CHASE] && CL_HasGrapple(ps) &&
		ps->stats[STAT_COOP_RESCUE] != COOP_RESCUE_IN_REACH)
	{
		action = ((ps->pmove.pm_flags & PMF_GRAPPLING) || ps->stats[STAT_GRAPPLE_FLIGHT]) ?
			"release hook" : "grapple marker";
	}
	else
	{
		return;
	}

	if (!action)
	{
		hint = "Land to exit";
	}
	else
	{
		slot = local_player < 0 ? NULL : SS_GetSlot(local_player);
		qboolean gamepad = slot ? slot->device_index >= 2 : Key_UsingGamepad();
		const char *use = SCR_UseHint(slot, gamepad, CL_GameBirdUseNeedsJump(ps));
#ifdef PP_VR
		if (ps->pmove.pm_flags & PMF_ON_LADDER)
			hint = va("Left Stick to climb   %s to let go", use);
		else
#endif
			hint = va("%s to %s", use, action);
		if (ps->pmove.pm_type == PM_VEHICLE && !(layouts & LAYOUT_JEEP_DRIVER))
		{
			SCR_DrawTankHUD(ps, slot, hint, x, y, w, h, scale);
			return;
		}
	}

	glyph = Q_max(1, Q_min((w - 8) / (int)strlen(hint), (int)(8 * Q_max(1.0f, scale))));
	text_width = (int)strlen(hint) * glyph;
	x += (w - text_width) / 2;
	y += h * 7 / 10 - glyph / 2;
	Draw_Fill(x - 3, y - 3, text_width + 6, glyph + 6, 0);
	SCR_AddDirtyPoint(x - 3, y - 3);
	SCR_AddDirtyPoint(x + text_width + 2, y + glyph + 2);
	DrawStringScaled(x, y, hint, glyph / 8.0f);
}

static const char *
SCR_TipText(pp_tip_t tip, const ss_local_player_t *slot)
{
	qboolean gamepad = slot ? slot->device_index >= 2 : Key_UsingGamepad();
	qboolean builtin = SCR_GameBirdPad(slot, gamepad);
	qboolean handheld = builtin || SCR_UsingGameBirdControls(gamepad);
	int key, quick, modifier;

	switch (tip)
	{
		case PP_TIP_ZOMBIE_SHOP:
#ifdef PP_VR
			return "Open Menu and choose Quartermaster for both loadouts.";
#else
			return gamepad ? "Press Start and choose Quartermaster for both loadouts." :
				"Press Enter to shop for both loadouts.";
#endif
		case PP_TIP_DEPLOY:
			return "Enter the door on the right to deploy.";
		case PP_TIP_AIM:
			key = SCR_TipBindingKey(slot, gamepad, "+ads",
				gamepad ? (handheld ? K_BTN_WEST : K_TRIG_LEFT) : K_MOUSE2);
			return key >= 0 ? va("Hold %s to aim down sights.", SCR_TipKeyName(slot, key)) :
				"Bind Aim Down Sights in Controls.";
		case PP_TIP_QUICK_GRENADE:
			key = SCR_TipBindingKey(slot, gamepad, "quickgrenade",
				gamepad ? K_SHOULDER_RIGHT : 'g');
			quick = SCR_TipBindingKey(slot, gamepad, "+gb_grenade", K_BTN_BACK);
			if (quick >= 0 && (key < 0 ||
				(handheld && (!builtin || !SS_PadBindingOverride(slot, key)))))
			{
				key = quick;
			}
			return key >= 0 ? va("Press %s to quick-throw a grenade.", SCR_TipKeyName(slot, key)) :
				"Bind Quick Grenade in Controls.";
		case PP_TIP_CYCLE_GRENADE:
			key = SCR_TipBindingKey(slot, gamepad, "cyclegrenade", gamepad ? K_STICK_RIGHT : 'h');
			quick = SCR_TipBindingKey(slot, gamepad, "+gb_grenade", K_BTN_BACK);
			modifier = SCR_TipBindingKey(slot, gamepad, "+gb_modifier", K_BTN_NORTH);
			if (quick >= 0 && modifier >= 0 && (handheld || key < 0))
			{
				char modifier_name[32];
				Q_strlcpy(modifier_name, !builtin && handheld && modifier == K_BTN_NORTH ? "MOD" :
					SCR_TipKeyName(slot, modifier), sizeof(modifier_name));
				return va("Hold %s and press %s to switch grenade types.",
					modifier_name, SCR_TipKeyName(slot, quick));
			}
			return key >= 0 ? va("Press %s to switch grenade types.", SCR_TipKeyName(slot, key)) :
				"Bind Cycle Throwables in Controls.";
		default:
			return "";
	}
}

void
SCR_DrawPlayerTip(cl_player_tips_t *tips, int slot_index,
	int left, int top, int width, int height, int hud_inset)
{
	static const char badge[] = "/pics/player_tip.png";
	char lines[OVERLAY_LINES][OVERLAY_COLUMNS + 1];
	int glyph = SCR_SmallPanel(width) && width >= 224 ? 8 : Q_max(5, Q_min(24, Q_min(width / 28, height / 32)));
	int pad = Q_max(3, glyph / 2);
	int badge_size = 3 * glyph;
	int columns = Q_min(OVERLAY_COLUMNS, (width - badge_size - 5 * pad) / glyph);
	int line_height = glyph + glyph / 4;
	unsigned int now = (unsigned int)cls.realtime;
	int count, longest, card_w, card_h, x, y, text_y;

	if (cls.key_dest != key_game) return;
	if (tips->claw_hint)
	{
		if (now - tips->zombie_spawned_at < 3000U)
		{
			SCR_DrawClawHint(slot_index, left, top, width, height, hud_inset);
			return;
		}
		tips->claw_hint = false;
	}
	if (!tips->count || columns < 12)
	{
		return;
	}
	if (tips->visible && now - tips->started_at >= 6000U)
	{
		--tips->count;
		memmove(tips->queue, tips->queue + 1, tips->count * sizeof(tips->queue[0]));
		tips->visible = false;
		if (!tips->count)
		{
			return;
		}
	}
	count = SCR_WrapOverlayText(SCR_TipText(tips->queue[0], SS_GetSlot(slot_index)),
		columns, lines, &longest);
	card_w = badge_size + 3 * pad + longest * glyph;
	card_h = Q_max(badge_size, count * line_height) + 2 * pad;
	if (card_h + 2 * pad > height)
	{
		return;
	}
	if (!tips->visible)
	{
		tips->started_at = now;
		tips->visible = true;
	}

	x = left + (width - card_w) / 2;
	y = top + height - card_h - Q_min(hud_inset + pad, height - card_h - pad);
	Draw_Fill(x, y, card_w, card_h, PP_UI_EDGE);
	Draw_Fill(x + 1, y + 1, card_w - 2, card_h - 2, PP_UI_SURFACE);
	if (Draw_FindPic(badge))
	{
		Draw_StretchPic(x + pad, y + (card_h - badge_size) / 2, badge_size, badge_size, badge);
	}
	else
	{
		Draw_CharScaled(x + pad + glyph / 2, y + (card_h - 2 * glyph) / 2,
			'?', 2.0f * glyph / CHAR_SIZE);
	}

	text_y = y + (card_h - ((count - 1) * line_height + glyph)) / 2;
	for (int i = 0; i < count; ++i)
	{
		DrawStringScaled(x + 2 * pad + badge_size, text_y + i * line_height,
			lines[i], (float)glyph / CHAR_SIZE);
	}
	SCR_AddDirtyPoint(x, y);
	SCR_AddDirtyPoint(x + card_w - 1, y + card_h - 1);
}

void
CL_StartBriefingSubtitles(int sound_num)
{
	/* Portrait times cover the whole recording, including pauses between cues. */
	static const struct
	{
		const char *sound;
		const char *subtitles;
		unsigned int portrait_duration_ms;
	} briefings[] = {
		{"briefing/sandstorm.wav", "sound/briefing/sandstorm.sub", 0},
		{"briefing/general_2.wav", "sound/briefing/general_2.sub", 15440},
		{"briefing/level3_start_alt.wav", "sound/briefing/level3_start_alt.sub", 8438},
		{"briefing/level3_tire_swing_alt.wav", "sound/briefing/level3_tire_swing_alt.sub", 8124},
		{"briefing/level3_ambush.wav", "sound/briefing/level3_ambush.sub", 2351},
	};
	fileHandle_t file;
	char data[4096];
	char *cursor = data;
	const char *token;
	const char *sound = cl.configstrings[CS_SOUNDS + sound_num];
	const char *subtitle_path = NULL;
	unsigned int portrait_duration_ms = 0;
	int size, count = 0;
	long previous_end = 0;

	/* Use the same event that starts the voice, even with audio disabled. */
	for (size_t i = 0; i < sizeof(briefings) / sizeof(briefings[0]); ++i)
	{
		if (!strcmp(sound, briefings[i].sound))
		{
			subtitle_path = briefings[i].subtitles;
			portrait_duration_ms = briefings[i].portrait_duration_ms;
			break;
		}
	}
	if (!subtitle_path)
	{
		return;
	}

	cl.briefing_subtitles.started_at = cls.realtime;
	cl.briefing_subtitles.portrait_duration_ms = portrait_duration_ms;
	cl.briefing_subtitles.count = 0;
	size = FS_FOpenFile(subtitle_path, &file, false);
	if (!file)
	{
		return;
	}
	if (size <= 0 || size >= (int)sizeof(data))
	{
		FS_FCloseFile(file);
		return;
	}
	FS_Read(data, size, file);
	FS_FCloseFile(file);
	data[size] = '\0';

	while ((token = COM_Parse(&cursor))[0])
	{
		cl_subtitle_cue_t *cue;
		char *end;
		long start_ms = strtol(token, &end, 10);
		long end_ms;

		if (*end || start_ms < previous_end || count == MAX_BRIEFING_SUBTITLE_CUES)
		{
			return;
		}
		token = COM_Parse(&cursor);
		end_ms = strtol(token, &end, 10);
		if (*end || end_ms <= start_ms || end_ms > 60000)
		{
			return;
		}
		token = COM_Parse(&cursor);
		if (!token[0] || strlen(token) >= MAX_BRIEFING_SUBTITLE_TEXT)
		{
			return;
		}

		cue = &cl.briefing_subtitles.cues[count++];
		cue->start_ms = start_ms;
		cue->end_ms = end_ms;
		Q_strlcpy(cue->text, token, sizeof(cue->text));
		previous_end = end_ms;
	}

	cl.briefing_subtitles.count = count;
}

static void
SCR_DrawBriefing(qboolean split_screen)
{
	static const char portrait_pic[] = "briefing_general.png";
	char lines[OVERLAY_LINES][OVERLAY_COLUMNS + 1];
	const char *text = NULL;
	unsigned int elapsed = (unsigned int)cls.realtime - cl.briefing_subtitles.started_at;
	int glyph = Q_max(CHAR_SIZE, viddef.height / 40);
	float scale = (float)glyph / CHAR_SIZE;
	int pad = glyph;
	int columns = Q_min(OVERLAY_COLUMNS, (viddef.width - 4 * pad) / glyph);
	int hud_inset, bottom, caption_x = 0, x, y, width, height;
	int portrait_size = 7 * glyph;
	int portrait_columns = Q_min(OVERLAY_COLUMNS, (viddef.width - 5 * pad - portrait_size) / glyph);
	qboolean show_portrait;
	int line_height = glyph + glyph / 4;
	int longest = 0, n = 0, i;

	if (cls.state != ca_active || cls.key_dest != key_game || !cl.refresh_prepped ||
		(cl.frame.playerstate.stats[STAT_LAYOUTS] & 3) || columns < 16)
	{
		return;
	}

	for (i = 0; i < cl.briefing_subtitles.count; ++i)
	{
		const cl_subtitle_cue_t *cue = &cl.briefing_subtitles.cues[i];

		if (elapsed >= cue->start_ms && elapsed < cue->end_ms)
		{
			text = cue->text;
			break;
		}
	}
	show_portrait = elapsed < cl.briefing_subtitles.portrait_duration_ms &&
		portrait_columns >= 16 && Draw_FindPic(portrait_pic);
	if (!text && !show_portrait)
	{
		return;
	}
	if (show_portrait)
	{
		columns = portrait_columns;
	}

	n = SCR_WrapOverlayText(text, columns, lines, &longest);

	/* Clear the bottom status rows, including the solo grenade count and
	 * the item and pickup indicators along the bottom of the split views. */
	if (split_screen)
	{
		hud_inset = 44 * SCR_GetHUDScale();
	}
	else if (scr_gamebird_hud && scr_gamebird_hud->value)
	{
		hud_inset = 4 + 72 * SCR_GetHUDScale();
	}
	else
	{
		hud_inset = 88 * SCR_GetHUDScale();
	}
	bottom = viddef.height - hud_inset - pad;
	if (show_portrait)
	{
		int text_width = columns * glyph + 2 * pad;
		int portrait_x = (viddef.width - (portrait_size + pad + text_width)) / 2;
		int portrait_y = bottom - portrait_size;

		Draw_StretchPic(portrait_x, portrait_y, portrait_size, portrait_size, portrait_pic);
		SCR_AddDirtyPoint(portrait_x, portrait_y);
		SCR_AddDirtyPoint(portrait_x + portrait_size - 1, bottom - 1);
		caption_x = portrait_x + portrait_size + pad;
	}
	if (!n)
	{
		return;
	}

	width = longest * glyph + 2 * pad;
	height = n * line_height + pad;
	x = show_portrait ? caption_x : (viddef.width - width) / 2;
	y = bottom - height;
	if (show_portrait)
	{
		y -= Q_max(0, (portrait_size - height) / 2);
	}
	Draw_Fill(x, y, width, height, 0);
	SCR_AddDirtyPoint(x, y);
	SCR_AddDirtyPoint(x + width - 1, y + height - 1);
	for (i = 0; i < n; ++i)
	{
		int line_x = show_portrait ? x + pad : (viddef.width - (int)strlen(lines[i]) * glyph) / 2;
		DrawStringScaled(line_x, y + (height - ((n - 1) * line_height + glyph)) / 2 +
			i * line_height, lines[i], scale);
	}
}

// ----

static void
SCR_DrawSpeed(void)
{
	if (cl_showspeed->value < 1)  //Disabled, do nothing
		return;

	char spd_str[32];
	float speed, speedxy;
	float scale = SCR_GetConsoleScale();
	int str_len, xPos, yPos = 0;

	GetPlayerSpeed(&speed, &speedxy);
	snprintf(spd_str, sizeof(spd_str), "%6.2f (%6.2f) QU/s", speed, speedxy);
	str_len = scale * (strlen(spd_str) * CHAR_SIZE + 2);

	if (cl_showspeed->value == 1) //Draw speed and xy speed at top right
	{
		xPos = Q_max(0, viddef.width - str_len);

		if (cl_showfps->value == 1 || cl_showfps->value == 2)  // If showfps is enabled, draw it underneath
		{
			yPos = (int)(scale * 10);
		}
		else if (cl_showfps->value > 2)
		{
			yPos = (int)(scale * 20);
		}

		DrawStringScaled(xPos, yPos, spd_str, scale);
		SCR_AddDirtyPoint(xPos, yPos);
		SCR_AddDirtyPoint(viddef.width - 1, yPos);
	}

	else if (cl_showspeed->value > 1) //Draw only xy speed under the crosshair
	{
		if (scale != 1)  // Check if low resolution
		{
			scale -= 1;
		}

		snprintf(spd_str, sizeof(spd_str), "%6.2f", speedxy);
		str_len = scale * (strlen(spd_str) * CHAR_SIZE + 2);
		yPos = scr_vrect.y + (scr_vrect.height / 2) + (scale * 10);
		xPos = scr_vrect.x + (scr_vrect.width / 2) - (str_len / 2);
		
		DrawStringScaled(xPos, yPos, spd_str, scale);
		SCR_AddDirtyPoint(xPos, yPos);
		SCR_AddDirtyPoint(xPos + str_len, yPos);
	}
}

static void
SCR_FormatPerfHUDRow(char *line, size_t size, const char *label,
	const cl_perf_hud_view_t *view)
{
	qboolean supported = view->views && view->views == view->supported_views;

	if (!label)
	{
		if (supported)
			Com_sprintf(line, size, "%6" PRIu64 " %6" PRIu64 " %6" PRIu64 " %5" PRIu64,
				view->world_triangles, view->model_triangles,
				view->world_triangles + view->model_triangles, view->draws);
		else
			Com_sprintf(line, size, "%6s %6s %6s %5s", "--", "--", "--", "--");
		return;
	}

	if (!supported)
	{
		Com_sprintf(line, size, "%-5s %6s %6s %5s", label, "--", "--", "--");
		return;
	}

	Com_sprintf(line, size, "%-5s %6" PRIu64 " %6" PRIu64 " %5" PRIu64,
		label, view->world_triangles, view->model_triangles, view->draws);
}

static void
SCR_DrawPerfHUD(const cl_perf_hud_view_t *views, double fps)
{
	const int margin = 4;
	char rows[SS_MAX_LOCAL_PLAYERS + 2][96];
	char fps_text[32];
	cl_perf_hud_view_t total = {0};
	int players = SS_IsSessionActive() ? SS_GetPlayerCount() : 1;
	qboolean compact_split = players > 1 && viddef.height <= 240;
	int pad = compact_split ? 3 : 4;
	int row_count = 1;
	size_t columns;
	float scale;
	int x, top, width, height, step;

	if (players > 1)
		Com_sprintf(rows[0], sizeof(rows[0]), "%-5s %6s %6s %5s",
			"View", "W Tris", "M Tris", "Draws");
	else
		Com_sprintf(rows[0], sizeof(rows[0]), "%6s %6s %6s %5s",
			"W Tris", "M Tris", "Total", "Draws");
	for (int slot = 0; slot < players; ++slot)
	{
		const cl_perf_hud_view_t *view = &views[slot];
		if (players > 1)
		{
			char label[8];
			Com_sprintf(label, sizeof(label), "P%d", slot + 1);
			SCR_FormatPerfHUDRow(rows[row_count], sizeof(rows[0]), label, view);
			++row_count;
		}
		total.world_triangles += view->world_triangles;
		total.model_triangles += view->model_triangles;
		total.draws += view->draws;
		total.views += view->views;
		total.supported_views += view->supported_views;
	}
	SCR_FormatPerfHUDRow(rows[row_count], sizeof(rows[0]), players > 1 ? "Total" : NULL, &total);
	++row_count;

	if (fps > 0)
		Com_sprintf(fps_text, sizeof(fps_text), "%.1f FPS", fps);
	else
		Q_strlcpy(fps_text, "-- FPS", sizeof(fps_text));

	columns = strlen(fps_text);
	for (int row = 0; row < row_count; ++row)
		columns = Q_max(columns, strlen(rows[row]));

	/* Keep the console font pixel-aligned on the handheld when the rows fit. */
	scale = fminf(compact_split ? 1.0f : SCR_GetConsoleScale(),
		(viddef.width - 2.0f * (margin + pad)) /
		(columns * CHAR_SIZE));
	if (scale <= 0)
		return;

	width = (int)ceilf(columns * CHAR_SIZE * scale) + 2 * pad;
	step = (int)ceilf((compact_split ? CHAR_SIZE : 10) * scale);
	height = (row_count + 1) * step + 2 * pad;
	/* Leave room for the split-screen status icons and the center reticles. */
	top = compact_split ? Q_max(margin, viddef.height / 2 - height - margin) : margin;
	if (!compact_split && players > 2)
		top += (int)(24 * scale);
	if (height + top > viddef.height)
		return;

	x = (viddef.width - width) / 2;
	Draw_Fill(x, top, width, height, 0);
	Draw_Fill(x, top, width, 1, PP_UI_BRASS);
	DrawAltStringScaled(x + width - pad - (int)ceilf(strlen(fps_text) * CHAR_SIZE * scale),
		top + pad, fps_text, scale);
	for (int row = 0; row < row_count; ++row)
	{
		int y = top + pad + (row + 1) * step;
		if (row == row_count - 1)
			DrawAltStringScaled(x + pad, y, rows[row], scale);
		else
			DrawStringScaled(x + pad, y, rows[row], scale);
	}
	SCR_AddDirtyPoint(x, top);
	SCR_AddDirtyPoint(x + width - 1, top + height - 1);
}

static void
SCR_Framecounter(void)
{
	const cl_perf_hud_view_t *views = CL_PerfHUDViews();
	static int frame;
	static long long frametimes[60];
	static long long oldtime;
	long long now, total = 0, shortest = LLONG_MAX, longest = 0;
	int samples = 0;
	double average, fps;
	float scale;
	char str[64];
	int x;

	if (!views && cl_showfps->value < 1)
	{
		oldtime = 0;
		return;
	}

	now = Sys_Microseconds();
	if (!oldtime)
		memset(frametimes, 0, sizeof(frametimes));
	else
	{
		frametimes[frame] = now - oldtime;
		frame = (frame + 1) % 60;
	}
	oldtime = now;

	for (int i = 0; i < 60; ++i)
	{
		if (frametimes[i] <= 0)
			continue;

		total += frametimes[i];
		shortest = Q_min(shortest, frametimes[i]);
		longest = Q_max(longest, frametimes[i]);
		++samples;
	}
	average = samples ? total / (double)samples : 0;
	fps = samples ? 1000000.0 / average : 0;
	if (views)
	{
		SCR_DrawPerfHUD(views, fps);
		return;
	}
	if (!samples)
		return;

	scale = SCR_GetConsoleScale();
	if (cl_showfps->value == 1)
		Com_sprintf(str, sizeof(str), "%3.2ffps", fps);
	else
		Com_sprintf(str, sizeof(str), "Min: %7.2ffps, Max: %7.2ffps, Avg: %7.2ffps",
			1000000.0 / longest, 1000000.0 / shortest, fps);

	x = Q_max(0, viddef.width - scale * (strlen(str) * CHAR_SIZE + 2));
	DrawStringScaled(x, 0, str, scale);
	SCR_AddDirtyPoint(x, 0);
	SCR_AddDirtyPoint(viddef.width - 1, 0);

	if (cl_showfps->value > 2)
	{
		Com_sprintf(str, sizeof(str), "Max: %5.2fms, Min: %5.2fms, Avg: %5.2fms",
			longest / 1000.0, shortest / 1000.0, average / 1000.0);
		x = Q_max(0, viddef.width - scale * (strlen(str) * CHAR_SIZE + 2));
		DrawStringScaled(x, scale * 10, str, scale);
		SCR_AddDirtyPoint(x, scale * 10);
		SCR_AddDirtyPoint(viddef.width - 1, (int)(scale * 10 + 8));
	}
}

// ----
/*
 * This is called every frame, and can also be called
 * explicitly to flush text to the screen.
 */
void
SCR_UpdateScreen(void)
{
	int numframes;
	int i;
	float separation[2] = {0, 0};
	float scale = SCR_GetMenuScale();

	/* if the screen is disabled (loading plaque is
	   up, or vid mode changing) do nothing at all */
	if (cls.disable_screen)
	{
		if (Sys_Milliseconds() - cls.disable_screen > 120000)
		{
			cls.disable_screen = 0;
			Com_Printf("Loading plaque timed out.\n");
		}

		return;
	}

	if (!scr_initialized || !con.initialized)
	{
		return; /* not initialized yet */
	}

#ifdef PP_VR
	if (!VR_BeginScreen()) return;
#endif
	SCR_QMUpdateIntro();

	CL_PerfBeginDisplay();
#ifdef PP_VR
	numframes = 1; /* The HUD and all its UI state advance only once. */
#else
	if (gl1_stereo->value && !SS_IsSessionActive())
	{
		numframes = 2;
		separation[0] = -gl1_stereo_separation->value / 2;
		separation[1] = +gl1_stereo_separation->value / 2;
	}
	else
	{
		separation[0] = 0;
		separation[1] = 0;
		numframes = 1;
	}
#endif

	for (i = 0; i < numframes; i++)
	{
		R_BeginFrame(separation[i]);

		if (scr_draw_loading == 2)
		{
			/* loading plaque over black screen */
			int w, h;

			R_EndWorldRenderpass();
			if(i == 0){
				R_SetPalette(NULL);
			}

			if(i == numframes - 1){
				scr_draw_loading = false;
			}

			Draw_GetPicSize(&w, &h, "loading");
			Draw_PicScaled((viddef.width - w * scale) / 2, (viddef.height - h * scale) / 2, "loading", scale);
		}

		/* if a cinematic is supposed to be running,
		   handle menus and console specially */
		else if (cl.cinematictime > 0)
		{
			if (cls.key_dest == key_menu)
			{
				if (cl.cinematicpalette_active)
				{
					R_SetPalette(NULL);
					cl.cinematicpalette_active = false;
				}

				R_EndWorldRenderpass();
				M_Draw();
			}
			else if (cls.key_dest == key_console)
			{
				if (cl.cinematicpalette_active)
				{
					R_SetPalette(NULL);
					cl.cinematicpalette_active = false;
				}

				R_EndWorldRenderpass();
				SCR_DrawConsole();
			}
			else
			{
				R_EndWorldRenderpass();
				SCR_DrawCinematic();
			}
		}
		else if (cls.key_dest == key_menu &&
			(cls.state == ca_disconnected || cls.state == ca_connecting || M_IsJoining()))
		{
			R_EndWorldRenderpass();
			M_Draw();
		}
		else
		{
			qboolean split_screen;
			qboolean showing_winner;

			/* make sure the game palette is active */
			if (cl.cinematicpalette_active)
			{
				R_SetPalette(NULL);
				cl.cinematicpalette_active = false;
			}

			/* do 3D refresh drawing, and then update the screen */
			SCR_CalcVrect();

			/* clear any dirty part of the background */
#ifndef PP_VR
			SCR_TileClear();
#endif

			split_screen = SS_RenderViews(separation[i]);
			if (!split_screen)
			{
				V_RenderView(separation[i]);
			}
			showing_winner = SCR_DrawDeathmatchWinner();
			if (split_screen)
			{
				if (!showing_winner)
				{
					SS_DrawGameplayHUD();
				}

				SCR_DrawNet();
			}
			else
			{
				if (cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_DM_AWARDS)
				{
					if (!showing_winner)
					{
						SCR_DrawDeathmatchAwards(cl.layout, &cl.frame, 0, 0, viddef.width, viddef.height);
					}
				}
				else if (cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_QUARTERMASTER)
				{
					SCR_DrawQuartermaster(cl.layout, &cl.frame, &cl.qm_purchase, 0, 0, viddef.width, viddef.height,
						Key_UsingGamepad());
				}
				else
				{
#ifndef PP_VR
					SCR_DrawMonsterChange(0, scr_vrect.x, scr_vrect.y, scr_vrect.width, scr_vrect.height);
#else
					/* The flat scope and sights point at the center of the HUD. */
					if (!VR_ControllerAim(NULL) && !VR_ScopeVisible())
#endif
					{
						SCR_DrawScopeMask(scr_vrect.x, scr_vrect.y, scr_vrect.width,
							scr_vrect.height, CL_ScopeMaskProgress());
						SCR_DrawADSOverlay();
					}
					SCR_DrawStats();
					SCR_DrawSpectatorHUD();
					SCR_DrawSpeed();

					if (cl.frame.playerstate.stats[STAT_LAYOUTS] & 1)
					{
						SCR_DrawLayout();
					}

					if (cl.frame.playerstate.stats[STAT_LAYOUTS] & 2)
					{
						CL_DrawInventory();
					}

					SCR_DrawScreenImageOverlay(&cl.screen_image, 0, 0, viddef.width, viddef.height);
					if (cls.state == ca_active && cl.refresh_prepped &&
						!(cl.frame.playerstate.stats[STAT_LAYOUTS] & 3) &&
						!(cl.frame.playerstate.pmove.pm_flags & PMF_COOP_DOWNED) &&
						cl.frame.playerstate.stats[STAT_COOP_RESCUE] != COOP_RESCUE_WAITING)
					{
						float scale = SCR_GetHUDScale();
						int inset = scr_gamebird_hud && scr_gamebird_hud->value ?
							4 + 72 * fminf(scale, viddef.height / 240.0f) : 88 * scale;
						SCR_DrawPlayerTip(&cl.player_tips, -1, 0, 0, viddef.width, viddef.height, inset);
					}
					SCR_CheckDrawCenterString();
					SCR_DrawRespawnHint(&cl.frame.playerstate, Key_UsingGamepad(),
						0, 0, viddef.width, viddef.height);
				}
				SCR_DrawNet();
			}

			/* Give round results the same priority over the held scoreboard
			 * and reconnect notices as the match winner. */
			if (SCR_DrawRoundResult())
				showing_winner = true;

			if (scr_timegraph->value)
			{
				SCR_DebugGraph(cls.rframetime * 300, 0);
			}

			if (scr_debuggraph->value || scr_timegraph->value ||
				scr_netgraph->value)
			{
				SCR_DrawDebugGraph();
			}

			SCR_DrawPause();

			SCR_DrawConsole();

			M_Draw();
			SCR_DrawBriefing(split_screen);
			SS_DrawSessionOverlay(showing_winner);

			SCR_DrawLoading();
		}
	}

	SCR_Framecounter();
#ifdef PP_PLAYTEST
	/* Read the completed game frame before drawing any developer UI or swapping. */
	Playtest_Draw();
#endif
	CL_PerfBeginPresent();
	R_EndFrame();
#ifdef PP_VR
	VR_EndScreen();
#endif
	CL_PerfEndPresent();
	CL_PerfEndDisplay();
}

static float
SCR_ClampScale(float scale)
{
	float f;

	f = viddef.width / 320.0f;
	if (scale > f)
	{
		scale = f;
	}

	f = viddef.height / 240.0f;
	if (scale > f)
	{
		scale = f;
	}

	if (scale < 1)
	{
		scale = 1;
	}

	return scale;
}

static float
SCR_GetDefaultScale(void)
{
	int i = viddef.width / 640;
	int j = viddef.height / 240;

	if (i > j)
	{
		i = j;
	}
	if (i < 1)
	{
		i = 1;
	}

	return i;
}

static float
SCR_CrosshairScale(void)
{
	if (crosshair->modified)
	{
		crosshair->modified = false;
		SCR_TouchPics();
	}
	if (!crosshair_pic[0]) return 0;
	return crosshair_scale->value < 0 ? SCR_GetDefaultScale() : SCR_ClampScale(crosshair_scale->value);
}

/* Keep the aim point fixed. Two outlined arcs grow with the server's
 * accumulated spread, independent of frame rate and the other viewports.
 * A square-root response makes even short bursts readable at 320x240. */
void
SCR_DrawBloom(int x, int y, float scale, const player_state_t *ps,
	const player_state_t *previous, float lerp)
{
	if ((!ps->gunindex && !ps->stats[STAT_DM_MOUNT]) || ps->pmove.pm_type != PM_NORMAL ||
		(ps->pmove.pm_flags & PMF_COOP_DOWNED) || scale <= 0) return;

	/* A blocked muzzle or a missing floor has no visible impact point.
	 * Mark the sight itself in each viewport, even against a nearby wall. */
	int tag = ps->stats[PP_STRIKE_STAT(ps->stats)];
	if (!(ps->stats[STAT_LAYOUTS] & LAYOUT_DEATHMATCH) && ps->stats[STAT_RADIO_CALLS] &&
		(tag == STRIKE_AIR || tag == STRIKE_NO_PASS))
	{
		char label[24];
		int glyph = Q_max(8, (int)lroundf(8 * scale));
		Com_sprintf(label, sizeof(label), "AIR x%d %s", ps->stats[STAT_RADIO_CALLS],
			tag == STRIKE_AIR ? "READY" : "UNSAFE");
		int width = glyph * (int)strlen(label);
		Draw_Fill(x - width / 2 - 2, y + 2 * glyph - 1, width + 4, glyph + 3, PP_UI_SURFACE);
		DrawStringScaled(x - width / 2, y + 2 * glyph, label, glyph / 8.0f);
	}
	if (tag == STRIKE_BLOCKED || tag == STRIKE_NO_PASS)
	{
		int step = Q_max(1, (int)lroundf(scale));
		for (int pass = 0; pass < 2; ++pass)
		{
			int pad = step + !pass;
			for (int i = -7; i <= 7; ++i)
			{
				if (abs(i) < 3) continue;
				for (int side = -1; side <= 1; side += 2)
					Draw_Fill(x + i * step - pad, y + side * i * step - pad,
						2 * pad, 2 * pad, pass ? 180 : 0);
			}
		}
	}
	float bloom = ps->stats[STAT_WEAPON_BLOOM];
	if (previous && previous->gunindex == ps->gunindex &&
		previous->stats[STAT_DM_MOUNT] == ps->stats[STAT_DM_MOUNT])
	{
		float from = previous->stats[STAT_WEAPON_BLOOM];
		bloom = from + (bloom - from) * Q_clamp(lerp, 0.0f, 1.0f);
	}
	if (bloom <= 0) return;

	float growth = sqrtf(Q_min(bloom, 10000.0f) * .001f);
	int unit = Q_max(1, (int)lroundf(scale));
	int radius = (int)lroundf(fmaxf(1, scale) * (6 + 10 * growth));
	int edge = Q_max(1, unit / 2);
	int half = Q_clamp((int)lroundf(.6f * radius / unit), 2, 10);
	/* Bridge adjacent bands and draw the outline first so no seams cut
	 * through the white stroke. Bound the number of fills on handhelds. */
	for (int pass = 0; pass < 2; ++pass)
	{
		int pad = pass ? 0 : edge;
		int last = radius;
		for (int row = 0; row <= half; ++row)
		{
			int dy = row * unit;
			int dx = (int)lroundf(sqrtf(fmaxf(0, radius * radius - dy * dy)));
			int width = last - dx + unit + 2 * pad;
			for (int side = -1; side <= 1; side += 2)
			{
				int left = x + (side > 0 ? dx : -last) - unit / 2 - pad;
				int top = y - unit / 2 - pad;
				Draw_Fill(left, top + dy, width, unit + 2 * pad, pass ? 254 : 0);
				if (row) Draw_Fill(left, top - dy, width, unit + 2 * pad, pass ? 254 : 0);
			}
			last = dx;
		}
	}
}

#ifdef PP_VR
void
SCR_DrawEyeCrosshair(float x, float y, int width)
{
	float scale = SCR_CrosshairScale();
	if (scale > 0)
	{
		/* Keep the one-pixel strokes visible on lower-resolution eyes. */
		scale = fmaxf(1, scale * width / viddef.width);
		SCR_DrawBloom(lroundf(x), lroundf(y), scale, &cl.frame.playerstate,
			CL_PreviousPlayerState(&cl.frame, cl.frames), cl.lerpfrac);
		if (CL_IsADSHeld() && CL_UsesModelADS(&cl.frame.playerstate))
		{
			int size = (int)lroundf(scale);
			int cx = lroundf(x), cy = lroundf(y);
			Draw_Fill(cx - size, cy - size, 2 * size + 1, 2 * size + 1, 0);
			Draw_Fill(cx - size / 2, cy - size / 2, size, size, 254);
			return;
		}
		Draw_PicScaled(lroundf(x - crosshair_width * scale / 2),
			lroundf(y - crosshair_height * scale / 2), crosshair_pic, scale);
	}
}
#endif

/* The vehicle sight is independent of the infantry crosshair setting.
 * Outline each tick so it reads against both sky and dark interiors. */
void
SCR_DrawTankReticle(const refdef_t *view, float dx, float dy)
{
	int unit = Q_max(1, (Q_min(view->width, view->height) + 150) / 300);
	int radius = 8 * unit;
	if (view->width <= 2 * radius || view->height <= 2 * radius)
		return;
	int x = view->x + Q_clamp(view->width / 2 + (int)lroundf(dx), radius, view->width - radius - 1);
	int y = view->y + Q_clamp(view->height / 2 + (int)lroundf(dy), radius, view->height - radius - 1);
	for (int pass = 0; pass < 2; ++pass)
	{
		int edge = pass ? 0 : Q_max(1, unit / 2);
		int t = unit + 2 * edge, len = 4 * unit + 2 * edge;
		int color = pass ? 254 : 0;
		for (int sign = -1; sign <= 1; sign += 2)
		{
			int start = (sign > 0 ? 3 : -7) * unit - edge;
			Draw_Fill(x + start, y - t / 2, len, t, color);
			Draw_Fill(x - t / 2, y + start, t, len, color);
		}
		Draw_Fill(x - t / 2, y - t / 2, t, t, pass ? PP_UI_BRASS : 0);
	}
}

void
SCR_DrawCrosshair(void)
{
	float scale;
	float assist_x, assist_y;

	if ((cl.frame.playerstate.pmove.pm_flags & PMF_COOP_DOWNED) ||
		(cl.frame.playerstate.stats[STAT_SPECTATOR] == SPECTATOR_STANDARD &&
		(cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_DEATHMATCH)) ||
		(cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_JEEP_DRIVER) ||
		cl.frame.playerstate.stats[STAT_COOP_RESCUE] == COOP_RESCUE_WAITING)
	{
		return;
	}

#ifdef PP_VR
	if (VR_ControllerAim(NULL) || VR_ScopeVisible() || VR_TankDriver(&cl.frame.playerstate) ||
		CL_LocalHelicopter(&cl.frame, cl_parse_entities)) return;
#endif
	if (cl.frame.playerstate.pmove.pm_type == PM_VEHICLE)
	{
		const player_state_t *previous = CL_PreviousPlayerState(&cl.frame, cl.frames);
		float lerp = cl_paused->value ? 1.0f : cl.lerpfrac;
		CL_TankReticleOffset(&cl.refdef, &cl.frame, previous, cl_parse_entities, lerp,
			cl.viewangles, &assist_x, &assist_y);
		SCR_DrawTankReticle(&cl.refdef, assist_x, assist_y);
		return;
	}
	if (!crosshair->value) return;
	scale = SCR_CrosshairScale();
	if (!scale) return;
	if (CL_IsADSActive() && CL_UsesModelADS(&cl.frame.playerstate) &&
		!CL_KeepsADSCrosshair(&cl.frame.playerstate))
	{
		/* The model supplies the center mark when sighted. */
		SCR_DrawBloom(scr_vrect.x + scr_vrect.width / 2, scr_vrect.y + scr_vrect.height / 2,
			scale, &cl.frame.playerstate, CL_PreviousPlayerState(&cl.frame, cl.frames), cl.lerpfrac);
		return;
	}

	if (CL_LadderAim()->active)
	{
		PP_LadderAimReticle(CL_LadderAim(), cl.refdef.viewangles, scr_vrect.width,
			scr_vrect.height, cl.refdef.fov_x, cl.refdef.fov_y, &assist_x, &assist_y);
	}
	else
	{
#ifdef PP_VR
		assist_x = assist_y = 0;
#else
		PP_AimAssistReticle(&cl.frame.playerstate, cl.refdef.viewangles, scr_vrect.width, scr_vrect.height,
			cl.refdef.fov_x, cl.refdef.fov_y, Key_UsingGamepad() &&
			!CL_IsKnifeEquipped(&cl.frame.playerstate) && !CL_IsADSActive() &&
			Cvar_VariableValue("cl_aimassist") > 0, &assist_x, &assist_y);
#endif
	}
	SCR_DrawBloom(scr_vrect.x + scr_vrect.width / 2 + (int)assist_x,
		scr_vrect.y + scr_vrect.height / 2 + (int)assist_y, scale,
		&cl.frame.playerstate, CL_PreviousPlayerState(&cl.frame, cl.frames), cl.lerpfrac);
	Draw_PicScaled(scr_vrect.x + (scr_vrect.width - crosshair_width * scale) / 2 + (int)assist_x,
			scr_vrect.y + (scr_vrect.height - crosshair_height * scale) / 2 + (int)assist_y,
			crosshair_pic, scale);
}

float
SCR_GetHUDScale(void)
{
	float scale;

	if (!scr_initialized)
	{
		scale = 1;
	}
	else if (r_hudscale->value < 0)
	{
		scale = SCR_GetDefaultScale();
	}
	else if (r_hudscale->value == 0) /* HACK: allow scale 0 to hide the HUD */
	{
		scale = 0;
	}
	else
	{
		scale = SCR_ClampScale(r_hudscale->value);
	}

	return scale;
}

float
SCR_GetConsoleScale(void)
{
	float scale;

	if (!scr_initialized)
	{
		scale = 1;
	}
	else if (r_consolescale->value < 0)
	{
		scale = SCR_GetDefaultScale();
	}
	else
	{
		scale = SCR_ClampScale(r_consolescale->value);
	}

	return scale;
}

float
SCR_GetMenuScale(void)
{
	float scale;

	if (!scr_initialized)
	{
		scale = 1;
	}
	else if (r_menuscale->value < 0)
	{
		scale = SCR_GetDefaultScale();
	}
	else
	{
		scale = SCR_ClampScale(r_menuscale->value);
	}

	return scale;
}
