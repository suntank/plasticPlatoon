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
#include "header/performance.h"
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

static int current;
static graphsamp_t values[2024];

void
SCR_DebugGraph(float value, int color)
{
	values[current & 2023].value = value;
	values[current & 2023].color = color;
	current++;
}

static void
SCR_DrawDebugGraph(void)
{
	int a, x, y, w, i, h;
	float v;
	int color;

	/* draw the graph */
	w = scr_vrect.width;

	x = scr_vrect.x;
	y = scr_vrect.y + scr_vrect.height;
	Draw_Fill(x, y - scr_graphheight->value,
			w, scr_graphheight->value, 8);

	for (a = 0; a < w; a++)
	{
		i = (current - 1 - a + 1024) & 1023;
		v = values[i].value;
		color = values[i].color;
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
static float scr_centertime_start; /* for slow victory printing */
static float scr_centertime_off;
static int scr_center_lines;
static int scr_erase_center;

/*
 * Called for important messages that should stay
 * in the center of the screen for a few moments
 */
void
SCR_CenterPrint(char *str)
{
	char *s;

	Q_strlcpy(scr_centerstring, str, sizeof(scr_centerstring));
	scr_centertime_off = scr_centertime->value;
	scr_centertime_start = cl.time;

	/* count the number of lines for centering */
	scr_center_lines = 1;
	s = str;

	while (*s)
	{
		if (*s == '\n')
		{
			scr_center_lines++;
		}

		s++;
	}

	/* echo it to the console */
	Com_Printf("\n\n\35\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\37\n\n");

	s = str;

	do
	{
		char line[64];
		int i, j, l;

		/* scan the width of the line */
		for (l = 0; l < 40; l++)
		{
			if ((s[l] == '\n') || !s[l])
			{
				break;
			}
		}

		for (i = 0; i < (40 - l) / 2; i++)
		{
			line[i] = ' ';
		}

		for (j = 0; j < l; j++)
		{
			line[i++] = s[j];
		}

		line[i] = '\n';
		line[i + 1] = 0;

		Com_Printf("%s", line);

		while (*s && *s != '\n')
		{
			s++;
		}

		if (!*s)
		{
			break;
		}

		s++; /* skip the \n */
	}
	while (1);

	Com_Printf("\n\n\35\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\36\37\n\n");
	Con_ClearNotify();
}

static void
SCR_DrawCenterString(void)
{
	char *start;
	int l;
	int j;
	int x, y;
	int remaining;
	float scale;
    const int char_unscaled_width  = 8;
    const int char_unscaled_height = 8;

	/* the finale prints the characters one at a time */
	remaining = 9999;

	scr_erase_center = 0;
	start = scr_centerstring;
	scale = SCR_GetConsoleScale();

	if (scr_center_lines <= 4)
	{
		y = (viddef.height * 0.35) / scale;
	}

	else
	{
		y = 48 / scale;
	}

	do
	{
		/* scan the width of the line */
		for (l = 0; l < 40; l++)
		{
			if ((start[l] == '\n') || !start[l])
			{
				break;
			}
		}

		x = ((viddef.width / scale) - (l * char_unscaled_width)) / 2;
		SCR_AddDirtyPoint(x, y);

		for (j = 0; j < l; j++, x += char_unscaled_width)
		{
			Draw_CharScaled(x * scale, y * scale, start[j], scale);

			if (!remaining--)
			{
				return;
			}
		}

		SCR_AddDirtyPoint(x, y + char_unscaled_height);

		y += char_unscaled_height;

		while (*start && *start != '\n')
		{
			start++;
		}

		if (!*start)
		{
			break;
		}

		start++; /* skip the \n */
	}
	while (1);
}

void
SCR_DrawCenterStringInRect(const char *str, int left, int top, int width, int height, float scale)
{
	const char *start = str;
	int lines = 1;
	int max_cols;
	int l, j;
	int x, y;
	float char_scale;
	const int char_unscaled = 8;

	if (!str || !str[0] || width <= 0 || height <= 0 || scale <= 0.0f)
	{
		return;
	}

	for (const char *p = str; *p; p++)
	{
		if (*p == '\n')
		{
			lines++;
		}
	}

	char_scale = fmaxf(0.5f, fminf(scale, width / 320.0f));
	max_cols = Q_clamp((int)((width - 16) / (char_unscaled * char_scale)), 12, 40);

	if (lines <= 4)
	{
		y = top + (int)(height * 0.35f);
	}
	else
	{
		y = top + (int)(20 * char_scale);
	}

	while (*start)
	{
		for (l = 0; l < max_cols; l++)
		{
			if ((start[l] == '\n') || !start[l])
			{
				break;
			}
		}

		x = left + (width - (int)(l * char_unscaled * char_scale)) / 2;
		SCR_AddDirtyPoint(x, y);

		for (j = 0; j < l; j++)
		{
			Draw_CharScaled(x + (int)(j * char_unscaled * char_scale), y, start[j], char_scale);
		}

		SCR_AddDirtyPoint(x + (int)(l * char_unscaled * char_scale), y + (int)(char_unscaled * char_scale));
		y += (int)(char_unscaled * char_scale);

		start += l;
		if (*start == '\n')
		{
			start++;
		}
		else
		{
			while (*start && *start != '\n')
			{
				start++;
			}
			if (*start == '\n')
			{
				start++;
			}
		}
	}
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

static void
SCR_ExecuteViewportLayout(char *s, const frame_t *frame, int playernum,
	int left, int top, int width, int height, float scale)
{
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

			DrawAltStringScaled(x + scale * 32, y, ci->name, scale);
			DrawAltStringScaled(x + scale * 32, y + scale * CHAR_SIZE, "Score: ", scale);
			DrawAltStringScaled(x + scale * (32 + 7 * CHAR_SIZE), y + scale * CHAR_SIZE, va("%i", score), scale);
			DrawStringScaled(x + scale * 32, y + scale * 16, va("Ping:  %i", ping), scale);
			DrawStringScaled(x + scale * 32, y + scale * 24, va("Time:  %i", time), scale);

			if (!ci->icon)
			{
				ci = &cl.baseclientinfo;
			}

			Draw_PicScaled(x, y, ci->iconname, scale);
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

			sprintf(block, "%3d %3d %-12.12s", score, ping, ci->name);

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
			value = frame->playerstate.stats[(int)strtol(token, (char **)NULL, 10)];
			SCR_DrawFieldScaled(x, y, 0, width, value, scale);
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

void
SCR_DrawTankHeatHUD(const player_state_t *ps, int x, int y, int w, int h, float scale)
{
	if (ps->pmove.pm_type != PM_VEHICLE || (ps->stats[STAT_LAYOUTS] & LAYOUT_JEEP_DRIVER) || scale <= 0)
	{
		return;
	}

	int glyph = Q_min((w - 4) / 15, (int)(8 * Q_max(0.75f, scale)));
	int pad = Q_max(2, glyph / 2);
	int margin = Q_max(2, glyph);
	int bar_width = 12 * glyph;
	int bar_height = Q_max(3, glyph / 2);
	int width = bar_width + 2 * pad;
	int height = glyph + bar_height + 3 * pad;
	if (glyph < 1 || height + 2 * margin > h)
	{
		return;
	}

	int heat = ps->stats[STAT_TANK_MG_HEAT];
	qboolean cooling = heat < 0;
	int filled = (bar_width * Q_min(abs(heat), 100) + 99) / 100;
	int bar_y;
	x += w - margin - width;
	y += h - margin - height;
	bar_y = y + glyph + 2 * pad;

	Draw_Fill(x, y, width, height, PP_UI_SURFACE);
	DrawStringScaled(x + pad, y + pad, cooling ? "MG COOLING" : "MG HEAT", glyph / 8.0f);
	Draw_Fill(x + pad, bar_y, bar_width, bar_height, PP_UI_EDGE);
	if (filled > 0)
	{
		/* Palette index 180 is red in Plastic Platoon's RGB cube. */
		Draw_Fill(x + pad, bar_y, filled, bar_height, cooling ? 180 : PP_UI_BRASS);
	}
	SCR_AddDirtyPoint(x, y);
	SCR_AddDirtyPoint(x + width - 1, y + height - 1);
}

void
SCR_DrawGrenadeHUD(const player_state_t *ps, int right, int y, float scale)
{
	const char *icon = SCR_HUDStatIcon(ps->stats[STAT_GRENADE_ICON]);

	/* Other game modules may use this stat slot for a different purpose. */
	if (strcmp(icon, "a_grenades") && strncmp(icon, "a_throwable_", sizeof("a_throwable_") - 1))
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
		true, scale, compact ? scale * 0.5f : scale);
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
				hint = progress ? "REVIVING" :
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

void
SCR_DrawRescueMarker(const refdef_t *view, const centity_t *teammate,
	int serverframe, float lerp, float scale)
{
	vec3_t origin, delta, forward, right, up;
	float depth, horizontal, vertical;
	int x, y, glyph;

	if (scale <= 0 || teammate->serverframe != serverframe || !teammate->current.modelindex)
	{
		return;
	}
	VectorSubtract(teammate->current.origin, teammate->prev.origin, delta);
	VectorMA(teammate->prev.origin, lerp, delta, origin);
	origin[2] += 18;
	VectorSubtract(origin, view->vieworg, delta);
	AngleVectors(view->viewangles, forward, right, up);
	depth = DotProduct(delta, forward);
	if (depth <= 1)
	{
		return;
	}
	horizontal = DotProduct(delta, right) / (depth * tanf(view->fov_x * (M_PI / 360)));
	vertical = DotProduct(delta, up) / (depth * tanf(view->fov_y * (M_PI / 360)));
	if (fabsf(horizontal) >= 0.95f || fabsf(vertical) >= 0.95f)
	{
		return;
	}
	glyph = Q_max(8, (int)(8 * scale));
	x = view->x + (1 + horizontal) * view->width / 2 - glyph / 2;
	y = view->y + (1 - vertical) * view->height / 2 - glyph / 2;
	if (x < view->x || x + glyph > view->x + view->width ||
		y < view->y || y + glyph > view->y + view->height)
	{
		return;
	}
	Draw_Fill(x, y, glyph, glyph, 0);
	DrawStringScaled(x, y, "+", glyph / 8.0f);
}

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
	QM_ART_TIERS = 4,
	QM_RESUPPLY_ROWS = 12,
	QM_PURCHASE_MS = 700, /* Audible portion of purchase_upgrade.wav. */
	QM_TIER_POP_MS = 340
};

static const char qm_layout_prefix[] = "quartermaster ";
/* Upgrade order in the server's qmup layout. */
static const char *const qm_art_keys[] = {"body", "vest", "bandolier", "demolition", "ordnance"};
static const char *const qm_art_tiers[] = {"I", "II", "III", "IV"};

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
	if (value[0] >= ARRLEN(qm_art_keys) || value[1] < 1 || value[1] > QM_ART_TIERS ||
		value[2] <= value[3])
	{
		return;
	}

	/* A second upgrade can arrive while the first balance is still counting down. */
	int from_balance = purchase->tier && value[2] == purchase->to_balance ?
		SCR_QMPurchaseBalance(purchase) : value[2];
	*purchase = (cl_qm_purchase_t){value[0], value[1], from_balance, value[3], cls.realtime};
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
	qboolean deathmatch;
	char weapon_heading[24];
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
	float font_scale = size * canvas->scale;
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
	SCR_QMText(canvas, x + 8, 87, name, 9, 1.0f, active);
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
	qboolean selected, int tier_age)
{
	const char *price = strlen(line) >= 30 ? line + 30 : "";

	while (*price == ' ')
	{
		price++;
	}
	SCR_QMRow(canvas, y, 13, selected);
	SCR_QMText(canvas, 20, y + 2, line, 22, 1.0f, selected);
	for (int i = 0; i < QM_ART_TIERS; i++)
	{
		int x = 198 + i * 13;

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
	int stride = page == QM_PAGE_UPGRADES ? 13 : 10;
	int rows = page == QM_PAGE_WEAPONS ? QM_WEAPON_VISIBLE_ROWS :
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
		if (!strcmp(token, "qmdm"))
		{
			panel->deathmatch = true;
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
				if (page == QM_PAGE_WEAPONS)
				{
					Q_strlcpy(panel->weapon_heading, line, sizeof(panel->weapon_heading));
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
SCR_QMArtName(int upgrade, int tier)
{
	return va("pp_qm_%s_%d.jpg", qm_art_keys[upgrade], tier);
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

	for (i = 0; i < QM_ART_TIERS; i++)
	{
		const char *label = qm_art_tiers[i];
		int x = 8 + i * 40;
		int tier = i + 1;

		SCR_QMFill(canvas, x, 169, 36, 42, tier == preview ? PP_UI_FOCUS : PP_UI_ROW);
		SCR_QMPicture(canvas, x + 3, 171, 30, 30, SCR_QMArtName(upgrade, tier));
		if (tier <= equipped || tier == preview)
		{
			SCR_QMFill(canvas, x, tier <= equipped ? 209 : 169, 36, 1, PP_UI_BRASS);
		}
		SCR_QMText(canvas, x + 18 - (int)strlen(label) * 3, 203, label, 3,
			0.75f, tier <= equipped || tier == preview);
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
	const char *tier_label, qboolean deathmatch)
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
	SCR_QMText(canvas, 20, 13, deathmatch ? "MATCH COMPLETE" : "MISSION COMPLETE", 16, 1.0f, true);
	SCR_QMText(canvas, 20, show_portrait ? 25 : 29, "QUARTERMASTER", 13,
		show_portrait ? 1.625f : 1.75f, false);
	if (show_portrait)
	{
		SCR_QMText(canvas, 20, 44, tier_label, 20, 0.875f, true);
	}
}

static void
SCR_DrawQuartermasterPanel(const quartermaster_panel_t *panel, const cl_qm_purchase_t *purchase,
	int left, int top, int width, int height, qboolean wide, qboolean gamepad,
	const char *tiers, const char *weapon)
{
	int upgrade = panel->page == QM_PAGE_UPGRADES ? panel->focus : -1;
	int equipped = upgrade >= 0 ? tiers[upgrade] - '0' : 0;
	int preview = Q_min(equipped + 1, QM_ART_TIERS);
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
			upgrade == purchase->upgrade && equipped == purchase->tier;

		if (just_bought)
		{
			preview = equipped;
		}
		Q_strlcpy(portrait, SCR_QMArtName(upgrade, preview), sizeof(portrait));
		Com_sprintf(tier_label, sizeof(tier_label),
			just_bought ? "Tier %s acquired" : equipped == preview ? "Tier %s equipped" : "Next tier %s",
			qm_art_tiers[preview - 1]);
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
	canvas.scale = fminf(width * (wide ? 0.59f : 1.0f) / 320.0f, height / 246.0f);
	canvas.pixel_text = width >= 224 && width < 320 && height >= 234;
	canvas.y_scale = canvas.pixel_text ? fminf(1.0f, height / 246.0f) : canvas.scale;
	w = (int)(320 * canvas.scale);
	h = (int)(246 * canvas.y_scale);
	canvas.x = left + (wide ? width / 25 : (width - w) / 2);
	canvas.y = top + (height - h) / 2;

	SCR_QMFill(&canvas, 7, 5, 306, 236, PP_UI_EDGE);
	SCR_QMFill(&canvas, 8, 6, 304, 234, PP_UI_SURFACE);
	SCR_QMHeader(&canvas, wide, portrait, tier_label, panel->deathmatch);
	SCR_QMPicture(&canvas, 20, 57, 14, 14, "i_sprues.png");
	if (counting)
	{
		Com_sprintf(animated_balance, sizeof(animated_balance), "%d Sprues", SCR_QMPurchaseBalance(purchase));
	}
	SCR_QMText(&canvas, 40, 58, counting ? animated_balance : panel->balance, 20, 1.25f, counting);
	SCR_QMText(&canvas, 20, 73, panel->earnings, 42, 0.8125f, true);
	if (panel->has_weapons)
	{
		SCR_QMTab(&canvas, 12, 96, "UPGRADES", panel->page == QM_PAGE_UPGRADES);
		SCR_QMTab(&canvas, 112, 96, "RESUPPLY", panel->page == QM_PAGE_RESUPPLY);
		SCR_QMTab(&canvas, 212, 96, "WEAPONS", panel->page == QM_PAGE_WEAPONS);
	}
	else if (!panel->deathmatch)
	{
		SCR_QMTab(&canvas, 12, 87, "UPGRADES", panel->page == QM_PAGE_UPGRADES);
		SCR_QMTab(&canvas, 101, 87, "RESUPPLY", panel->page == QM_PAGE_RESUPPLY);
		SCR_QMFill(&canvas, 190, 98, 118, 1, PP_UI_EDGE);
	}

	if (panel->page == QM_PAGE_RESUPPLY)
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

		SCR_QMText(&canvas, 20, 103, panel->weapon_heading, 24, 1.0f, true);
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

		for (int i = 0; i < ARRLEN(qm_art_keys); i++)
		{
			const quartermaster_line_t *row = &panel->rows[i];
			int tier = tiers[i] - '0';
			int tier_age = i == purchase->upgrade && tier == purchase->tier ? age : QM_TIER_POP_MS;

			SCR_QMUpgrade(&canvas, 113 + i * 13, row->text, tier, row->selected, tier_age);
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
	SCR_QMText(&canvas, 20, 222, panel->feedback, 36, 1.0f, true);
	SCR_QMText(&canvas, 20, 232, gamepad ? panel->controls :
		(panel->deathmatch ? "UP/DN ROW  FIRE SELECT" : "UP/DN ROW  A/D OR 1-3 TAB  FIRE"),
		38, 0.875f, false);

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
		else
		{
			qboolean resupply = panel->page == QM_PAGE_RESUPPLY;

			SCR_QMInspectPickup(&inspect, panel->rows[panel->focus].text + 2,
				resupply ? 13 : 23, portrait, resupply ? NULL : "MISSED PICKUP");
		}
	}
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
	if (!strcmp(page, "qmup"))
	{
		const char *values = COM_Parse(&data);

		if (strlen(values) == sizeof(tiers) - 1 && strspn(values, "01234") == sizeof(tiers) - 1)
		{
			Q_strlcpy(tiers, values, sizeof(tiers));
			if (SCR_QMReadPanel(data, &panel, QM_PAGE_UPGRADES))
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

static void
SCR_DMCenterText(const quartermaster_canvas_t *canvas, int center, int y, const char *text, float size,
	qboolean accent)
{
	int length = strlen(text);
	int x = center - (int)(length * 4 * size);

	SCR_QMText(canvas, x, y, text, length, size, accent);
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
	SCR_QMFill(&canvas, 12, portraits ? 12 : 45, 296, portraits ? 216 : 150, PP_UI_EDGE);
	SCR_QMFill(&canvas, 13, portraits ? 13 : 46, 294, portraits ? 214 : 148, PP_UI_SURFACE);
	SCR_DMCenterText(&canvas, 160, portraits ? 24 : 63,
		winner.count == 1 ? "MATCH WINNER" : "TIED FOR FIRST", 1.1f, true);
	SCR_QMFill(&canvas, 160 - rule / 2, portraits ? 40 : 83, rule, 1, PP_UI_BRASS);
	SCR_QMFill(&canvas, 160 - rule / 2, portraits ? 196 : 154, rule, 1, PP_UI_BRASS);

	Draw_SetUIOpacity(reveal * leave);
	if (first)
	{
		SCR_DMDrawSalute(&canvas, first, winner.count == 1 ? 160 : 89, 108, 163, time, reveal * leave);
	}
	if (second)
	{
		SCR_DMDrawSalute(&canvas, second, 231, 108, 197, time, reveal * leave);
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
			va("%d %s", winner.score, winner.score == 1 ? "FRAG" : "FRAGS"), 1.5f, true);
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
SCR_DMDrawAwardCard(const quartermaster_canvas_t *canvas, const dm_award_card_t *card,
	int y, int age, float scene)
{
	float arrival = SCR_QMFade(age / 350.0f);
	float sweep = SCR_QMFade((age - 80) / 540.0f);
	int x = 14 + (int)(10 * (1.0f - arrival));
	qboolean awarded = strcmp(card->winner, "No winner") != 0;

	Draw_SetUIOpacity(scene * arrival * (awarded ? 1.0f : 0.62f));
	SCR_QMFill(canvas, x, y, 292, 20, card->won ? PP_UI_FOCUS : PP_UI_ROW);
	if (card->won)
	{
		SCR_QMFill(canvas, x, y, 2, 20, PP_UI_BRASS);
		if (sweep > 0 && sweep < 1)
		{
			SCR_QMFill(canvas, x + 2, y + 19, (int)(286 * sweep), 1, PP_UI_BRASS);
		}
	}
	SCR_QMText(canvas, x + 8, y + 2, card->title, 24, 1.0f, card->won);
	SCR_QMText(canvas, x + 8, y + 11, card->winner, 35, 0.875f, false);
	if (awarded)
	{
		SCR_QMPicture(canvas, x + 269, y + 4, 12, 12, "i_sprues.png");
		SCR_QMText(canvas, x + 231, y + 5, va("+%d", card->reward), 4, 1.125f, card->won);
	}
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

	if (scale <= 0)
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
	SCR_QMFill(&canvas, 9, 10, 302, 220, PP_UI_EDGE);
	SCR_QMFill(&canvas, 10, 11, 300, 218, PP_UI_SURFACE);
	SCR_QMText(&canvas, 20, 21 + (int)(5 * (1 - title)), has_winner ? "MATCH AWARDS" : "MATCH COMPLETE",
		14, 1.7f, false);
	SCR_QMFill(&canvas, 20, 44, (int)(280 * SCR_QMFade((time - 1250) / 1100.0f)), 1, PP_UI_BRASS);

	for (int i = 0; i < DM_AWARD_COUNT; i++)
	{
		int age = time - DM_AWARDS_FIRST - i * DM_AWARDS_INTERVAL;
		if (age < 0)
		{
			break;
		}
		SCR_DMDrawAwardCard(&canvas, &cards[i], 51 + i * 22, age, scene);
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
		SCR_QMFill(&canvas, 14, 191, 292, 32, PP_UI_ROW);
		SCR_QMFill(&canvas, 14, 191, 292, 1, PP_UI_BRASS);
		SCR_QMPicture(&canvas, 22, 200, 15, 15, "i_sprues.png");
		SCR_QMText(&canvas, 44, 197, "SPRUES", 6, 0.875f, false);
		SCR_QMText(&canvas, 44, 207, va("%d", before + gain), 10, 1.5f, true);
		SCR_QMText(&canvas, 168, 203, va("+%d IN AWARDS", gain), 16, 1.0f, true);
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
	if (strstr(cl.layout, " qmdm "))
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

	if (!fire || !in_shop)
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

void
SCR_DrawQuartermaster(char *layout, const frame_t *frame, const cl_qm_purchase_t *purchase,
	int left, int top, int width, int height, qboolean gamepad)
{
	qboolean wide = width >= 560 && width >= height * 1.48f;
	const char *depot = wide ? "pp_quartermaster_depot.jpg" : "pp_quartermaster_depot_compact.jpg";
	qboolean dm = strstr(layout, " qmdm ") && frame->playerstate.stats[STAT_DM_INTERMISSION] > 0;
	int backdrop_fade = dm ? DM_DEPOT_FADE : QM_BACKDROP_FADE;
	int menu_delay = dm ? DM_SHOP_MENU_DELAY : QM_MENU_DELAY;
	int menu_fade = dm ? DM_SHOP_MENU_FADE : QM_MENU_FADE;
	int elapsed = dm ? Q_max(0, SCR_DeathmatchTime(frame) - DM_AWARDS_DURATION * 1000) :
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
	if (elapsed < menu_delay || strncmp(layout, qm_layout_prefix, sizeof(qm_layout_prefix) - 1))
	{
		return;
	}

	Draw_SetUIOpacity(SCR_QMFade((float)(elapsed - menu_delay) / menu_fade));
	SCR_QMDrawMenu(layout + sizeof(qm_layout_prefix) - 1, purchase, left, top, width, height, wide, gamepad);
	Draw_SetUIOpacity(1.0f);
}

static const char *
SCR_GameBirdStatIcon(const player_state_t *ps, int stat, const char *fallback)
{
	const char *icon = SCR_HUDStatIcon(ps->stats[stat]);

	return icon[0] ? icon : fallback;
}

static void
SCR_DrawGameBirdStat(const player_state_t *ps, int column, int stat, int icon_stat,
	const char *fallback, int color, int flash, float scale, int margin)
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
	x = (2 * column + 1) * viddef.width / 6 - group_w / 2;
	y = viddef.height - margin - group_h;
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
SCR_DrawGameBirdStats(void)
{
	const player_state_t *ps = &cl.frame.playerstate;
	float scale = fminf(SCR_GetHUDScale(),
		fminf(viddef.width / 320.0f, viddef.height / 240.0f));
	int margin = 4;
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
		SCR_DrawHUDStat(margin, viddef.height - margin - (int)(HUD_STAT_ICON_SIZE * scale), 0,
			"HULL", ps->stats[STAT_HEALTH], false, scale);
	}
	else
	{
		SCR_DrawGameBirdStat(ps, 0, STAT_HEALTH, STAT_HEALTH_ICON, "i_health",
			health_color, 1, scale, margin);
		SCR_DrawGameBirdStat(ps, 1, STAT_ARMOR, STAT_ARMOR_ICON, "i_jacketarmor",
			0, 2, scale, margin);
	}
	if (ps->stats[STAT_AMMO] >= 0)
	{
		SCR_DrawGameBirdStat(ps, 2, STAT_AMMO, STAT_AMMO_ICON, "a_bullets",
			ammo_color, 4, scale, margin);
	}
	SCR_DrawGrenadeHUD(ps, viddef.width - margin, margin, scale);
	SCR_DrawSpruesHUD(ps, viddef.width - margin, margin + (int)(SCR_HUD_STAT_ROW_STEP * scale),
		scale, true);

	/* Keep transient status information above the bottom row. */
	if (ps->stats[STAT_TIMER] > 0)
	{
		icon = SCR_GameBirdStatIcon(ps, STAT_TIMER_ICON, "");
		SCR_DrawFieldScaled(margin, margin, 0, 2, ps->stats[STAT_TIMER], scale);
		if (icon[0])
		{
			Draw_PicScaled(margin + (int)(36 * scale), margin, icon, scale);
		}
	}
	if (ps->stats[STAT_PICKUP_STRING] > 0 && ps->stats[STAT_PICKUP_STRING] < MAX_CONFIGSTRINGS)
	{
		char text[64];
		int columns = (viddef.width - 2 * margin) / (8 * scale);
		Q_strlcpy(text, cl.configstrings[ps->stats[STAT_PICKUP_STRING]],
			(size_t)Q_min(columns + 1, (int)sizeof(text)));
		DrawStringScaled((viddef.width - (int)(strlen(text) * 8 * scale)) / 2,
			viddef.height - margin - (int)(52 * scale), text, scale);
	}
	icon = SCR_GameBirdStatIcon(ps, STAT_HELPICON, "");
	if (icon[0])
	{
		Draw_GetPicSize(&icon_w, &icon_h, icon);
		if (icon_w > 0 && icon_h > 0)
		{
			Draw_PicScaled((viddef.width - (int)(icon_w * scale)) / 2,
				viddef.height - margin - (int)((icon_h + 38) * scale), icon, scale);
		}
	}
	icon = SCR_GameBirdStatIcon(ps, STAT_SELECTED_ICON, "");
	if (icon[0])
	{
		Draw_PicScaled(margin, margin + (int)(36 * scale), icon, scale);
	}
	if (!(ps->stats[STAT_SPECTATOR] && (ps->stats[STAT_LAYOUTS] & LAYOUT_DEATHMATCH)) &&
		(ps->stats[STAT_FRAGS] || ps->stats[STAT_SPECTATOR]))
	{
		DrawStringScaled(margin, viddef.height - margin - (int)(68 * scale),
			ps->stats[STAT_SPECTATOR] ? "SPECTATOR" : va("FRAGS %d", ps->stats[STAT_FRAGS]), scale);
	}
}

/*
 * The status bar is a small layout program that
 * is based on the stats array
 */
static void
SCR_DrawStats(void)
{
	if (cls.state == ca_active && cl.refresh_prepped)
	{
		float scale = SCR_GetHUDScale();
		SCR_DrawTeamScores(&cl.frame.playerstate, 0, (int)(6 * scale), viddef.width, scale);
		SCR_DrawTankHeatHUD(&cl.frame.playerstate, 0, 0, viddef.width, viddef.height, scale);
		SCR_DrawRescueHUD(&cl.frame.playerstate, -1, 0, 0, viddef.width, viddef.height,
			scale);
		SCR_DrawVehicleHint(&cl.frame.playerstate, -1, 0, 0, viddef.width, viddef.height,
			scale);
	}
	if (scr_gamebird_hud && scr_gamebird_hud->value)
	{
		SCR_DrawGameBirdStats();
		return;
	}
	SCR_ExecuteLayoutString(cl.configstrings[CS_STATUSBAR]);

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

	SCR_ExecuteLayoutString(cl.layout);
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

	overlay_pic = CL_PlayerADSPic(CL_ColorClientinfo(CL_CameraClientNum(&cl.frame.playerstate)),
		CL_GetADSOverlayPicName());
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

	kick_enabled = Q_stricmp(CL_GetADSOverlayPicName(), "ads_railgun.png") != 0;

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

	for (int key = first; key < last; ++key)
	{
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
SCR_TipKeyName(int key)
{
	static char letter[2];
	static const char *face_buttons[] = {"South button", "East button", "West button", "North button"};

	if (key >= K_BTN_SOUTH && key <= K_BTN_NORTH)
	{
		const char *name = Key_KeynumToString_Joy(key);
		return strncmp(name, "BTN_", 4) ? name : face_buttons[key - K_BTN_SOUTH];
	}

	switch (key)
	{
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
			return key >= K_JOY_FIRST_BTN ? Key_KeynumToString_Joy(key) : Key_KeynumToString(key);
	}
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
	Com_sprintf(follow_hint, sizeof(follow_hint), "%s  %s", key < 0 ? "Fire" : SCR_TipKeyName(key),
		count == 4 ? "Free camera" : "Follow target");
	if (count == 4)
	{
		key = SCR_TipBindingKey(NULL, gamepad, "+moveup", gamepad ? K_BTN_SOUTH : K_SPACE);
		Com_sprintf(next_hint, sizeof(next_hint), "%s  Next target", key < 0 ? "Jump" : SCR_TipKeyName(key));
		key = SCR_TipBindingKey(NULL, gamepad, "+use", gamepad ? K_BTN_WEST : 'e');
		const char *use = SCR_UsingGameBirdControls(gamepad) ? "Mod" :
			(key < 0 ? "Use" : SCR_TipKeyName(key));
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
SCR_DrawVehicleHint(const player_state_t *ps, int local_player,
	int x, int y, int w, int h, float scale)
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
		action = "climb";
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
		if (SCR_UsingGameBirdControls(gamepad))
		{
			hint = va("%s to %s", CL_GameBirdUseNeedsJump(ps) ? "Mod + B" : "Mod", action);
		}
		else
		{
			int use_key = SCR_TipBindingKey(slot, gamepad, "+use", gamepad ? K_BTN_WEST : 'e');
			const char *use = use_key < 0 ? "Use" : SCR_TipKeyName(use_key);
			hint = va("%s to %s", use, action);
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
	qboolean handheld = SCR_UsingGameBirdControls(gamepad);
	int key, quick, modifier;

	switch (tip)
	{
		case PP_TIP_DEPLOY:
			return "Enter the door on the right to deploy.";
		case PP_TIP_AIM:
			key = SCR_TipBindingKey(slot, gamepad, "+ads",
				gamepad ? (handheld ? K_BTN_WEST : K_TRIG_LEFT) : K_MOUSE2);
			return key >= 0 ? va("Hold %s to aim down sights.", SCR_TipKeyName(key)) :
				"Bind Aim Down Sights in Controls.";
		case PP_TIP_QUICK_GRENADE:
			key = SCR_TipBindingKey(slot, gamepad, "quickgrenade",
				gamepad ? K_SHOULDER_RIGHT : 'g');
			quick = SCR_TipBindingKey(slot, gamepad, "+gb_grenade", K_BTN_BACK);
			if (quick >= 0 && (handheld || key < 0))
			{
				key = quick;
			}
			return key >= 0 ? va("Press %s to quick-throw a grenade.", SCR_TipKeyName(key)) :
				"Bind Quick Grenade in Controls.";
		case PP_TIP_CYCLE_GRENADE:
			key = SCR_TipBindingKey(slot, gamepad, "cyclegrenade", gamepad ? K_STICK_RIGHT : 'h');
			quick = SCR_TipBindingKey(slot, gamepad, "+gb_grenade", K_BTN_BACK);
			modifier = SCR_TipBindingKey(slot, gamepad, "+gb_modifier", K_BTN_NORTH);
			if (quick >= 0 && modifier >= 0 && (handheld || key < 0))
			{
				char modifier_name[32];
				Q_strlcpy(modifier_name, handheld && modifier == K_BTN_NORTH ? "MOD" :
					SCR_TipKeyName(modifier), sizeof(modifier_name));
				return va("Hold %s and press %s to switch grenade types.",
					modifier_name, SCR_TipKeyName(quick));
			}
			return key >= 0 ? va("Press %s to switch grenade types.", SCR_TipKeyName(key)) :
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
	int glyph = Q_max(5, Q_min(24, Q_min(width / 28, height / 32)));
	int pad = Q_max(3, glyph / 2);
	int badge_size = 3 * glyph;
	int columns = Q_min(OVERLAY_COLUMNS, (width - badge_size - 5 * pad) / glyph);
	int line_height = glyph + glyph / 4;
	unsigned int now = (unsigned int)cls.realtime;
	int count, longest, card_w, card_h, x, y, text_y;

	if (cls.key_dest != key_game || !tips->count || columns < 12)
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

	SCR_QMUpdateIntro();

	CL_PerfBeginDisplay();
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
		else if (cls.state == ca_disconnected && cls.key_dest == key_menu)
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
			SCR_TileClear();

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
					SCR_DrawScopeMask(scr_vrect.x, scr_vrect.y, scr_vrect.width,
						scr_vrect.height, CL_ScopeMaskProgress());
					SCR_DrawADSOverlay();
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
				}
				SCR_DrawNet();
			}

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
	CL_PerfBeginPresent();
	R_EndFrame();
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

void
SCR_DrawCrosshair(void)
{
	float scale;
	float assist_x, assist_y;

	if (!crosshair->value || (cl.frame.playerstate.pmove.pm_flags & PMF_COOP_DOWNED) ||
		(cl.frame.playerstate.stats[STAT_SPECTATOR] == SPECTATOR_STANDARD &&
		(cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_DEATHMATCH)) ||
		(cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_JEEP_DRIVER) ||
		cl.frame.playerstate.stats[STAT_COOP_RESCUE] == COOP_RESCUE_WAITING ||
		(CL_IsADSActive() && CL_UsesModelADS(&cl.frame.playerstate) &&
		 !CL_KeepsADSCrosshair(&cl.frame.playerstate)))
	{
		return;
	}

	if (crosshair->modified)
	{
		crosshair->modified = false;
		SCR_TouchPics();
	}

	if (!crosshair_pic[0])
	{
		return;
	}

	if (crosshair_scale->value < 0)
	{
		scale = SCR_GetDefaultScale();
	}
	else
	{
		scale = SCR_ClampScale(crosshair_scale->value);
	}

	if (cl.frame.playerstate.pmove.pm_type == PM_VEHICLE)
	{
		const player_state_t *previous = CL_PreviousPlayerState(&cl.frame, cl.frames);
		float lerp = cl_paused->value ? 1.0f : cl.lerpfrac;
		CL_TankReticleOffset(&cl.refdef, &cl.frame, previous, cl_parse_entities, lerp, &assist_x, &assist_y);
	}
	else if (CL_LadderAim()->active)
	{
		PP_LadderAimReticle(CL_LadderAim(), cl.refdef.viewangles, scr_vrect.width,
			scr_vrect.height, cl.refdef.fov_x, cl.refdef.fov_y, &assist_x, &assist_y);
	}
	else
	{
		PP_AimAssistReticle(&cl.frame.playerstate, cl.refdef.viewangles, scr_vrect.width, scr_vrect.height,
			cl.refdef.fov_x, cl.refdef.fov_y, Key_UsingGamepad() &&
			!CL_IsKnifeEquipped(&cl.frame.playerstate) && !CL_IsADSActive() &&
			Cvar_VariableValue("cl_aimassist") > 0, &assist_x, &assist_y);
	}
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
