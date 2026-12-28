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
 * This file implements the inventory screen
 *
 * =======================================================================
 */

#include "header/client.h"
#include "header/handheld_scores.h"

void
CL_ParseInventory(void)
{
	int i;

	for (i = 0; i < MAX_ITEMS; i++)
	{
		cl.inventory[i] = MSG_ReadShort(&net_message);
	}
}

static void
Inv_DrawStringScaled(int x, int y, char *string, float factor)
{
	while (*string)
	{
		Draw_CharScaled(x, y, *string, factor);
		x += factor*8;
		string++;
	}
}

static void
SetStringHighBit(char *s)
{
	while (*s)
	{
		*s++ |= 128;
	}
}

#define DISPLAY_ITEMS 17

void
CL_DrawInventory(void)
{
	int i, j;
	int num, selected_num, item;
	char string[1024];
	int x, y;
	char binding[1024];
	const char *bind;
	int selected;
	int top;

	int index[MAX_ITEMS] = {0};

	selected = cl.frame.playerstate.stats[STAT_SELECTED_ITEM];

	num = 0;
	selected_num = 0;

	float scale = SCR_GetHUDScale();
	qboolean handheld = SCR_UseHandheldScores(viddef.width, viddef.height);
	int visible = handheld ? Q_min(DISPLAY_ITEMS, (viddef.height - 32) / 12) : DISPLAY_ITEMS;

	for (i = 0; i < MAX_ITEMS; i++)
	{
		if (i == selected)
		{
			selected_num = num;
		}

		if (cl.inventory[i])
		{
			index[num] = i;
			num++;
		}
	}

	/* determine scroll point */
	top = selected_num - visible / 2;

	if (num - top < visible)
	{
		top = num - visible;
	}

	if (top < 0)
	{
		top = 0;
	}

	x = (viddef.width - scale*256) / 2;
	y = (viddef.height - scale*240) / 2;

	/* repaint everything next frame */
	SCR_DirtyScreen();

	if (handheld)
	{
		if (scale <= 0) return;
		Draw_Fill(0, 0, viddef.width, viddef.height, PP_UI_SURFACE);
		DrawAltStringScaled(4, 6, "KEY QTY ITEM", 1);
		Draw_Fill(4, 19, viddef.width - 8, 1, PP_UI_BRASS);
		y = 25;
	}
	else
	{
		Draw_PicScaled(x, y + scale*8, "inventory", scale);

		y += scale*24;
		x += scale*24;

		Inv_DrawStringScaled(x, y, "hotkey ### item", scale);
		Inv_DrawStringScaled(x, y + scale*8, "------ --- ----", scale);

		y += scale*16;
	}

	for (i = top; i < num && i < top + visible; i++)
	{
		item = index[i];
		/* search for a binding */
		Com_sprintf(binding, sizeof(binding), "use %s",
				cl.configstrings[CS_ITEMS + item]);
		bind = "";

		for (j = 0; j < K_LAST; j++)
		{
			if (keybindings[j] && !Q_stricmp(keybindings[j], binding))
			{
				bind = Key_KeynumToString(j);
				break;
			}
		}

		if (handheld)
		{
			if (item == selected)
				Draw_Fill(1, y - 2, viddef.width - 2, 12, PP_UI_FOCUS);
			int qty = cl.inventory[item];
			if (qty > 999)
				Com_sprintf(string, sizeof(string), "%.2s%5d", bind, qty);
			else
				Com_sprintf(string, sizeof(string), "%-3.3s %3d", bind, qty);
			DrawStringScaled(4, y, string, 1);
			Q_strlcpy(string, cl.configstrings[CS_ITEMS + item], (viddef.width - 68) / 8 + 1);
			if (item == selected) SetStringHighBit(string);
			Inv_DrawStringScaled(68, y, string, 1);
			y += 12;
			continue;
		}
		Com_sprintf(string, sizeof(string), "%6.6s %3i %s", bind,
				cl.inventory[item], cl.configstrings[CS_ITEMS + item]);

		if (item != selected)
		{
			SetStringHighBit(string);
		}
		else
		{
			/* draw a blinky cursor by the selected item */
			if ((int)(cls.realtime * 10) & 1)
			{
				Draw_CharScaled(x - scale*8, y, 15, scale);
			}
		}

		Inv_DrawStringScaled(x, y, string, scale);

		y += scale*8;
	}
}

