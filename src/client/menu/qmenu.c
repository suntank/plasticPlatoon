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
 * This file implements the generic part of the menu
 *
 * =======================================================================
 */

#include <string.h>
#include <ctype.h>
#include "../header/client.h"
#include "header/qmenu.h"

void IN_GetClipboardText(char *out, size_t n);
int IN_SetClipboardText(const char *s);

static void Action_Draw(menuaction_s *a);
static void MenuList_Draw(menulist_s *l);
static void Separator_Draw(menuseparator_s *s);
static void Slider_DoSlide(menuslider_s *s, int dir);
static void Slider_Draw(menuslider_s *s);
static void SpinControl_Draw(menulist_s *s);
static void SpinControl_DoSlide(menulist_s *s, int dir);

extern viddef_t viddef;

#define VID_WIDTH viddef.width
#define VID_HEIGHT viddef.height

// "Wrapper" for Q_clamp to evaluate parameters just once (TODO: delete?)
float
ClampCvar(float min, float max, float value)
{
	return Q_clamp(value, min, max);
}

/* A native pixel layout, rather than a downscaled desktop menu. The original
 * conchars are 5x7 in 8x8 cells; never shrink these on the handheld panel. */
qboolean
Menu_IsCompact(void)
{
	return VID_WIDTH <= 400 || VID_HEIGHT <= 300;
}

void
Menu_DrawCompactText(int x, int y, const char *text, int maxchars, qboolean accent)
{
	int i, length;

	if (!text || maxchars <= 0)
	{
		return;
	}
	maxchars = Q_min(maxchars, (VID_WIDTH - x) / 8);
	length = strcspn(text, "\n");
	for (i = 0; i < length && i < maxchars; ++i)
	{
		int ch = (unsigned char)text[i] & 127;
		if (length > maxchars && i >= maxchars - 2)
		{
			ch = '.';
		}
		Draw_CharScaled(x + i * 8, y, ch + (accent ? 128 : 0), 1);
	}
}

static void
Menu_DrawCompactHeader(const char *title, const char *subtitle)
{
	Draw_Fill(0, 0, VID_WIDTH, 36, PP_UI_ROW);
	Draw_Fill(8, 8, 2, 20, PP_UI_BRASS);
	if (title && !strcmp(title, "PLASTIC PLATOON"))
	{
		int i;
		for (i = 0; title[i] && 16 + (i + 1) * 12 <= VID_WIDTH - 8; ++i)
		{
			Draw_CharScaled(16 + i * 12, 6, title[i], 1.5f);
		}
	}
	else
	{
		Menu_DrawCompactText(16, 8, title ? title : "PLASTIC PLATOON", (VID_WIDTH - 28) / 8, false);
	}
	Menu_DrawCompactText(16, 23, subtitle ? subtitle : "FIELD SETTINGS", (VID_WIDTH - 28) / 8, true);
	Draw_Fill(8, 35, VID_WIDTH - 16, 1, PP_UI_EDGE);
}

void
Menu_DrawCompactFrame(const char *title, const char *subtitle)
{
	Draw_Fill(0, 0, VID_WIDTH, VID_HEIGHT, PP_UI_SURFACE);
	Menu_DrawCompactHeader(title, subtitle);
}

/* Keep the controls visible while long match rules wrap above them. */
static int
Menu_CompactHelp(const char *help, qboolean draw)
{
	int columns = Q_clamp((VID_WIDTH - 16) / 8, 1, 80);
	const char *lines[3];
	int lengths[3], count = 0;
	if (!help || !*help) help = "D-PAD: MOVE / CHANGE";
	while (*help && count < ARRLEN(lines))
	{
		int n = Q_min((int)strcspn(help, "\n"), columns);
		if (count < ARRLEN(lines) - 1 && help[n] && help[n] != '\n')
		{
			int split = n;
			while (split && help[split] != ' ') split--;
			if (split) n = split;
		}
		lines[count] = help;
		lengths[count++] = n;
		help += n;
		while (*help == ' ' || *help == '\n') help++;
	}
	int height = 30 + 10 * (count - 1);
	if (draw)
	{
		int y = VID_HEIGHT - height;
		Draw_Fill(0, y, VID_WIDTH, height, PP_UI_ROW);
		Draw_Fill(8, y, VID_WIDTH - 16, 1, PP_UI_EDGE);
		for (int i = 0; i < count; i++)
		{
			char line[81];
			Q_strlcpy(line, lines[i], lengths[i] + 1);
			Menu_DrawCompactText(8, y + 5 + i * 10, line, columns, true);
		}
	}
	return height;
}

void
Menu_DrawCompactFooter(const char *help)
{
	extern qboolean japanese_confirm;
	Menu_CompactHelp(help, true);
	Menu_DrawCompactText(8, VID_HEIGHT - 12, japanese_confirm ? "B: SELECT   A: BACK" : "A: SELECT   B: BACK",
		(VID_WIDTH - 16) / 8, false);
}

static int
Menu_CompactRowHeight(const menucommon_s *item)
{
	if (item->type == MTYPE_BITMAP || (item->flags & QMF_INACTIVE))
	{
		return 0;
	}
	if (item->type == MTYPE_SEPARATOR)
	{
		return item->name ? 18 : 6;
	}
	return item->type == MTYPE_SLIDER || item->type == MTYPE_SPINCONTROL ||
		item->type == MTYPE_FIELD || item->type == MTYPE_LIST || item->compact_value ? 32 : 26;
}

static void
Menu_DrawCompact(menuframework_s *menu)
{
	menucommon_s *focus = Menu_ItemAtCursor(menu);
	int i, y, total = 0, position = 0;
	int ordinal = 0, choices = 0;
	int panel_width = VID_WIDTH;
	int row_width = VID_WIDTH - 20;
	int columns = (VID_WIDTH - 40) / 8;
	qboolean full = false;
	const char *help = focus && focus->statusbar ? focus->statusbar : menu->statusbar;
	int bottom = VID_HEIGHT - Menu_CompactHelp(help, false) - 4;
	char value[128], count[24];

	if (menu->compact_panel_width > 0)
	{
		panel_width = menu->compact_panel_width;
		columns = (panel_width - 24) / 8;
		row_width = panel_width - 12;
		Draw_Fill(0, 36, panel_width, VID_HEIGHT - 36, PP_UI_SURFACE);
		Menu_DrawCompactHeader(menu->title, menu->subtitle);
	}
	else
	{
		Menu_DrawCompactFrame(menu->title, menu->subtitle);
	}
	if (menu->nitems == 0)
	{
		Menu_DrawCompactFooter(help);
		return;
	}
	menu->compact_top = Q_clamp(menu->compact_top, 0, menu->nitems - 1);
	if (menu->cursor < menu->compact_top)
	{
		menu->compact_top = Q_max(0, menu->cursor);
	}
	/* Scroll by complete rows, keeping the focused control wholly visible. */
	for (;;)
	{
		y = 40;
		for (i = menu->compact_top; i <= menu->cursor && i < menu->nitems; ++i)
		{
			y += Menu_CompactRowHeight(menu->items[i]);
		}
		if (y <= bottom || menu->compact_top >= menu->cursor)
		{
			break;
		}
		menu->compact_top++;
	}

	y = 40;
	for (i = 0; i < menu->nitems; ++i)
	{
		menucommon_s *item = menu->items[i];
		int height = Menu_CompactRowHeight(item);
		qboolean selected = item == focus;
		total += height;
		if (height == 0)
		{
			continue;
		}
		if (item->type != MTYPE_SEPARATOR)
		{
			choices++;
			if (i <= menu->cursor)
			{
				ordinal++;
			}
		}
		if (i < menu->compact_top)
		{
			position += height;
			continue;
		}
		if (full || y + height > bottom)
		{
			full = true;
			continue;
		}
		if (item->type == MTYPE_SEPARATOR)
		{
			Menu_DrawCompactText(16, y + 5, item->name, columns, true);
			y += height;
			continue;
		}
		Draw_Fill(8, y, row_width, height - 2, selected ? PP_UI_FOCUS : PP_UI_ROW);
		M_PointerRow(menu, i, 8, y, row_width, height);
		if (selected)
		{
			Draw_Fill(8, y, 3, height - 2, PP_UI_BRASS);
		}
		Menu_DrawCompactText(16, y + (height == 26 ? 8 : 4),
			item->name, columns, selected);
		value[0] = '\0';
		if (item->compact_value)
		{
			Q_strlcpy(value, item->compact_value(item), sizeof(value));
		}
		else if (item->type == MTYPE_SLIDER)
		{
			menuslider_s *slider = (menuslider_s *)item;
			float number = Cvar_VariableValue(slider->cvar);
			float fraction;
			if (slider->abs)
			{
				number = fabsf(number);
			}
			fraction = (slider->maxvalue > slider->minvalue) ?
				(number - slider->minvalue) / (slider->maxvalue - slider->minvalue) : 0;
			fraction = Q_clamp(fraction, 0, 1);
			Draw_Fill(24, y + 22, 80, 4, PP_UI_ROW);
			if (fraction > 0)
			{
				Draw_Fill(24, y + 22, Q_max(1, (int)(80 * fraction)), 4, PP_UI_BRASS);
			}
			snprintf(value, sizeof(value), slider->printformat ? slider->printformat : "%.1f", number);
			Menu_DrawCompactText(120, y + 19, value, columns - 13, false);
			value[0] = '\0';
		}
		else if (item->type == MTYPE_SPINCONTROL || item->type == MTYPE_LIST)
		{
			menulist_s *list = (menulist_s *)item;
			if (list->itemnames && list->curvalue >= 0 && list->itemnames[list->curvalue])
			{
				Q_strlcpy(value, list->itemnames[list->curvalue], sizeof(value));
			}
		}
		else if (item->type == MTYPE_FIELD)
		{
			menufield_s *field = (menufield_s *)item;
			int visible = Q_max(1, columns - 2);
			int offset = Q_max(0, field->cursor - visible + 1);
			Q_strlcpy(value, field->buffer + offset, Q_min(sizeof(value), (size_t)visible + 1));
			if (selected && ((Sys_Milliseconds() / 400) & 1))
			{
				Draw_Fill(24 + (field->cursor - offset) * 8, y + 28, 6, 1, PP_UI_BRASS);
			}
		}
		if (value[0])
		{
			Menu_DrawCompactText(24, y + 19, value, columns - 2, false);
		}
		if (selected && (item->type == MTYPE_SLIDER || item->type == MTYPE_SPINCONTROL))
		{
			Menu_DrawCompactText(panel_width - 32, y + 19, "<>", 2, true);
		}
		y += height;
	}
	if (total > bottom - 40)
	{
		int track = bottom - 40;
		int thumb = Q_max(8, track * track / total);
		Draw_Fill(panel_width - 6, 40, 2, track, PP_UI_EDGE);
		Draw_Fill(panel_width - 6, 40 + (track - thumb) * Q_min(position, total - track) /
			Q_max(1, total - track), 2, thumb, PP_UI_BRASS);
	}
	if (!menu->compact_panel_width || total > bottom - 40)
	{
		/* Position is useful on long settings/save lists and doesn't consume a row. */
		Com_sprintf(count, sizeof(count), "%d/%d", ordinal, choices);
		Draw_Fill(VID_WIDTH - 64, 22, 56, 10, PP_UI_ROW);
		Menu_DrawCompactText(VID_WIDTH - 64, 23, count, 7, false);
	}
	Menu_DrawCompactFooter(help);
}

/*
=================
Bitmap_Draw
=================
*/
static void
Bitmap_Draw(menubitmap_s * item)
{
	float scale = SCR_GetMenuScale();
	int x = 0;
	int y = 0;

	x = item->generic.x;
	y = item->generic.y;

	if (((item->generic.flags & QMF_HIGHLIGHT_IF_FOCUS) &&
		(Menu_ItemAtCursor(item->generic.parent) == item)))
	{
		Draw_PicScaled(x * scale, y * scale, item->focuspic, scale);
	}
	else if (item->generic.name)
	{
		Draw_PicScaled(x * scale, y * scale, ( char * )item->generic.name, scale);
	}
}

void
Action_Draw(menuaction_s *a)
{
	float scale = SCR_GetMenuScale();
	int x = 0;
	int y = 0;

	x = a->generic.parent->x + a->generic.x;
	y = a->generic.parent->y + a->generic.y;

	if (a->generic.flags & QMF_LEFT_JUSTIFY)
	{
		if (a->generic.flags & QMF_GRAYED)
		{
			Menu_DrawStringDark(x + (LCOLUMN_OFFSET * scale),
				y, a->generic.name);
		}

		else
		{
			Menu_DrawString(x + (LCOLUMN_OFFSET * scale),
				y, a->generic.name);
		}
	}
	else
	{
		if (a->generic.flags & QMF_GRAYED)
		{
			Menu_DrawStringR2LDark(x + (LCOLUMN_OFFSET * scale),
				y, a->generic.name);
		}

		else
		{
			Menu_DrawStringR2L(x + (LCOLUMN_OFFSET * scale),
				y, a->generic.name);
		}
	}

	if (a->generic.ownerdraw)
	{
		a->generic.ownerdraw(a);
	}
}

static void
Field_Draw(menufield_s *f)
{
	float scale = SCR_GetMenuScale();
	int x = f->generic.parent->x + f->generic.x;
	int y = f->generic.parent->y + f->generic.y;
	int text_x = x + RCOLUMN_OFFSET * scale;
	int offset = Q_max(0, f->cursor - f->visible_length);
	qboolean selected = Menu_ItemAtCursor(f->generic.parent) == f;
	char text[sizeof(f->buffer)];

	if (f->generic.name)
	{
		Menu_DrawStringR2LDark(x + LCOLUMN_OFFSET * scale,
			y, f->generic.name);
	}

	Q_strlcpy(text, f->buffer + offset, Q_min(sizeof(text), (size_t)f->visible_length + 1));
	Draw_Fill(text_x - 4 * scale, (y - 2) * scale, (f->visible_length * 8 + 12) * scale,
		12 * scale, selected ? PP_UI_FOCUS : PP_UI_ROW);
	Menu_DrawString(text_x, y, text);

	if (selected && ((Sys_Milliseconds() / 250) & 1))
	{
		Draw_Fill(text_x + (f->cursor - offset) * 8 * scale, (y + 8) * scale,
			6 * scale, scale, PP_UI_BRASS);
	}
}

void
Field_ResetCursor(menuframework_s *m)
{
	menucommon_s *item = Menu_ItemAtCursor(m);

	if (item && item->type == MTYPE_FIELD)
	{
		menufield_s *f = (menufield_s *)item;

		f->cursor = strlen(f->buffer);
	}
}

qboolean
Field_Key(menufield_s *f, int key)
{
	char txt[256];

	if (keydown[K_CTRL])
	{
		if (key == 'l')
		{
			*f->buffer = '\0';
			f->cursor = 0;

			return true;
		}

		if (key == 'c' || key == 'x')
		{
			if (*f->buffer != '\0')
			{
				if (IN_SetClipboardText(f->buffer))
				{
					Com_Printf("Copying menu field to clipboard failed.\n");
				}
				else if (key == 'x')
				{
					*f->buffer = '\0';
					f->cursor = 0;
				}
			}

			return true;
		}

		if (key == 'v')
		{
			IN_GetClipboardText(txt, sizeof(txt));

			if (*txt != '\0')
			{
				if ((f->generic.flags & QMF_NUMBERSONLY) && !Q_strisnum(txt))
				{
					return false;
				}

				f->cursor += Q_strins(f->buffer, txt, f->cursor, f->length);
			}
		}

		return true;
	}

	switch (key)
	{
		case K_KP_LEFTARROW:
		case K_LEFTARROW:
			if (f->cursor > 0)
			{
				f->cursor--;
			}
			break;

		case K_KP_RIGHTARROW:
		case K_RIGHTARROW:
			if (f->buffer[f->cursor] != '\0')
			{
				f->cursor++;
			}
			break;

		case K_BACKSPACE:
			if (f->cursor > 0)
			{
				Q_strdel(f->buffer, f->cursor - 1, 1);
				f->cursor--;
			}
			break;

		case K_END:
			if (f->buffer[f->cursor] == '\0')
			{
				f->cursor = 0;
			}
			else
			{
				f->cursor = strlen(f->buffer);
			}
			break;

		case K_KP_DEL:
		case K_DEL:
			if (f->buffer[f->cursor] != '\0')
			{
				Q_strdel(f->buffer, f->cursor, 1);
			}
			break;

		case K_KP_ENTER:
		case K_ENTER:
		case K_ESCAPE:
		case K_TAB:
			return false;

		default:
			if (key > 127)
			{
				return false;
			}

			if (!isdigit(key) && (f->generic.flags & QMF_NUMBERSONLY))
			{
				return false;
			}

			*txt = key;
			*(txt + 1) = '\0';

			f->cursor += Q_strins(f->buffer, txt, f->cursor, f->length);
	}

	return true;
}

void
Menu_AddItem(menuframework_s *menu, void *item)
{
	if (menu->nitems < MAXMENUITEMS)
	{
		menu->items[menu->nitems] = item;
		((menucommon_s *)menu->items[menu->nitems])->parent = menu;
		menu->nitems++;
	}
}

/*
 * This function takes the given menu, the direction, and attempts
 * to adjust the menu's cursor so that it's at the next available
 * slot.
 */
void
Menu_AdjustCursor(menuframework_s *m, int dir)
{
	menucommon_s *citem = NULL;

	/* see if it's in a valid spot */
	if ((m->cursor >= 0) && (m->cursor < m->nitems))
	{
		if ((citem = Menu_ItemAtCursor(m)) != 0)
		{
			if (citem->type != MTYPE_SEPARATOR &&
				(citem->flags & QMF_INACTIVE) != QMF_INACTIVE)
			{
				return;
			}
		}
	}

	/* it's not in a valid spot, so crawl in the direction
	   indicated until we find a valid spot */
    int cursor = m->nitems;

    while (cursor-- > 0)
    {
		citem = Menu_ItemAtCursor(m);

		if (citem)
		{
			if (citem->type != MTYPE_SEPARATOR &&
			(citem->flags & QMF_INACTIVE) != QMF_INACTIVE)
			{
				break;
			}
		}

		m->cursor += dir;

		if (m->cursor >= m->nitems)
		{
			m->cursor = 0;
		}

		if (m->cursor < 0)
		{
			m->cursor = m->nitems - 1;
		}
	}
}

void
Menu_Center(menuframework_s *menu)
{
	int height;
	float scale = SCR_GetMenuScale();

	height = ((menucommon_s *)menu->items[menu->nitems - 1])->y;
	height += 10;

	menu->y = (VID_HEIGHT / scale - height) / 2;
}

void
Menu_Draw(menuframework_s *menu)
{
	int i;
	menucommon_s *item;
	float scale = SCR_GetMenuScale();

	if (Menu_IsCompact())
	{
		Menu_DrawCompact(menu);
		return;
	}

	/* draw contents */
	for (i = 0; i < menu->nitems; i++)
	{
		menucommon_s *row = menu->items[i];
		int height = i + 1 < menu->nitems ?
			((menucommon_s *)menu->items[i + 1])->y - row->y : 12;
		if (row->type != MTYPE_SEPARATOR && !(row->flags & QMF_INACTIVE))
		{
			M_PointerRow(menu, i, 0, (menu->y + row->y - 2) * scale, VID_WIDTH,
				Q_max(height, 8) * scale);
		}
		switch (((menucommon_s *)menu->items[i])->type)
		{
			case MTYPE_FIELD:
				Field_Draw((menufield_s *)menu->items[i]);
				break;
			case MTYPE_SLIDER:
				Slider_Draw((menuslider_s *)menu->items[i]);
				break;
			case MTYPE_LIST:
				MenuList_Draw((menulist_s *)menu->items[i]);
				break;
			case MTYPE_SPINCONTROL:
				SpinControl_Draw((menulist_s *)menu->items[i]);
				break;
			case MTYPE_BITMAP:
				Bitmap_Draw(( menubitmap_s * )menu->items[i]);
				break;
			case MTYPE_ACTION:
				Action_Draw((menuaction_s *)menu->items[i]);
				break;
			case MTYPE_SEPARATOR:
				Separator_Draw((menuseparator_s *)menu->items[i]);
				break;
		}
	}

	item = Menu_ItemAtCursor(menu);

	if (item && item->cursordraw)
	{
		item->cursordraw(item);
	}
	else if (menu->cursordraw)
	{
		menu->cursordraw(menu);
	}
	else if (item && (item->type != MTYPE_FIELD) && item->type != MTYPE_BITMAP)
	{
		if (item->flags & QMF_LEFT_JUSTIFY)
		{
			Draw_CharScaled(menu->x + (item->x / scale - 24 + item->cursor_offset) * scale,
					(menu->y + item->y) * scale,
					12 + ((int)(Sys_Milliseconds() / 250) & 1), scale);
		}
		else
		{
			// FIXME:: menu->x + (item->x / scale + 24 + item->cursor_offset) * scale
			Draw_CharScaled(menu->x + (item->cursor_offset) * scale,
					(menu->y + item->y) * scale,
					12 + ((int)(Sys_Milliseconds() / 250) & 1), scale);
		}
	}

	if (item)
	{
		if (item->statusbarfunc)
		{
			item->statusbarfunc((void *)item);
		}

		else if (item->statusbar)
		{
			Menu_DrawStatusBar(item->statusbar);
		}

		else
		{
			Menu_DrawStatusBar(menu->statusbar);
		}
	}
	else
	{
		Menu_DrawStatusBar(menu->statusbar);
	}
}

void
Menu_DrawStatusBar(const char *string)
{
	float scale = SCR_GetMenuScale();

	if (string)
	{
		int l = (int)strlen(string);
		int col = (VID_WIDTH / 2) - (l*8 / 2) * scale;

		Draw_Fill(0, VID_HEIGHT - 8 * scale, VID_WIDTH, 8 * scale, PP_UI_ROW);
		Menu_DrawString(col, VID_HEIGHT / scale - 8, string);
	}
	else
	{
		Draw_Fill(0, VID_HEIGHT - 8 * scale, VID_WIDTH, 8 * scale, 0);
	}
}

void
Menu_DrawString(int x, int y, const char *string)
{
	size_t i, length = strlen(string);
	float scale = SCR_GetMenuScale();

	for (i = 0; i < length; i++)
	{
		Draw_CharScaled(x + i * 8 * scale, y * scale, string[i], scale);
	}
}

void
Menu_DrawStringDark(int x, int y, const char *string)
{
	size_t i, length = strlen(string);
	float scale = SCR_GetMenuScale();

	for (i = 0; i < length; i++)
	{
		Draw_CharScaled(x + i * 8 * scale, y * scale, string[i] + 128, scale);
	}
}

void
Menu_DrawStringR2L(int x, int y, const char *string)
{
	size_t i, length = strlen(string);
	float scale = SCR_GetMenuScale();

	for (i = 0; i < length; i++)
	{
		Draw_CharScaled(x - i * 8 * scale, y * scale, string[length - i - 1], scale);
	}
}

void
Menu_DrawStringR2LDark(int x, int y, const char *string)
{
	size_t i, length = strlen(string);
	float scale = SCR_GetMenuScale();

	for (i = 0; i < length; i++)
	{
		Draw_CharScaled(x - i * 8 * scale, y * scale, string[length - i - 1] + 128, scale);
	}
}

void *
Menu_ItemAtCursor(menuframework_s *m)
{
	if ((m->cursor < 0) || (m->cursor >= m->nitems))
	{
		return 0;
	}

	return m->items[m->cursor];
}

qboolean
Menu_SelectItem(menuframework_s *s)
{
	menucommon_s * item = ( menucommon_s * )Menu_ItemAtCursor(s);

	if (item && item->callback) {

		item->callback(item);

		return true;
	}

	return false;
}

void
Menu_SetStatusBar(menuframework_s *m, const char *string)
{
	m->statusbar = string;
}

void
Menu_SlideItem(menuframework_s *s, int dir)
{
	menucommon_s *item = (menucommon_s *)Menu_ItemAtCursor(s);

	if (item)
	{
		switch (item->type)
		{
			case MTYPE_SLIDER:
				Slider_DoSlide((menuslider_s *)item, dir);
				break;
			case MTYPE_SPINCONTROL:
				SpinControl_DoSlide((menulist_s *)item, dir);
				break;
		}
	}
}

void
MenuList_Draw(menulist_s *l)
{
	const char **n;
	float scale = SCR_GetMenuScale();
	int x = 0;
	int y = 0;

	x = l->generic.parent->x + l->generic.x;
	y = l->generic.parent->y + l->generic.y;

	Menu_DrawStringR2LDark(x + (LCOLUMN_OFFSET * scale),
		y, l->generic.name);

	n = l->itemnames;

	Draw_Fill(x - 112,
		y + l->curvalue * 10 * scale + 10 * scale, 128, 10, 16);

	while (*n)
	{
		Menu_DrawStringR2LDark(x + (LCOLUMN_OFFSET * scale),
			y, *n);

		n++;
		y += 10 * scale;
	}
}

void
Separator_Draw(menuseparator_s *s)
{
	int x = 0;
	int y = 0;

	x = s->generic.parent->x + s->generic.x;
	y = s->generic.parent->y + s->generic.y;

	if (s->generic.name)
	{
		Menu_DrawStringR2LDark(x,
			y, s->generic.name);
	}
}

void
Slider_DoSlide(menuslider_s *s, int dir)
{
	const float step = (s->slidestep)? s->slidestep : 0.1f;
	float value = Cvar_VariableValue(s->cvar);
	float sign = 1.0f;

	if (s->abs && value < 0)	// absolute value treatment
	{
		value = -value;
		sign = -1.0f;
	}

	value += dir * step;
	Cvar_SetValue(s->cvar, ClampCvar(s->minvalue, s->maxvalue, value) * sign);

	if (s->generic.callback)
	{
		s->generic.callback(s);
	}
}

#define SLIDER_RANGE 10

void
Slider_Draw(menuslider_s *s)
{
	const float scale = SCR_GetMenuScale();
	const int x = s->generic.parent->x + s->generic.x;
	const int y = s->generic.parent->y + s->generic.y;
	const int x_rcol = x + (RCOLUMN_OFFSET * scale);
	int i;
	char buffer[5];

	float value = Cvar_VariableValue(s->cvar);
	if (s->abs && value < 0)	// absolute value
	{
		value = -value;
	}
	const float range = (ClampCvar(s->minvalue, s->maxvalue, value) - s->minvalue) /
			(s->maxvalue - s->minvalue);

	Menu_DrawStringR2LDark(x + (LCOLUMN_OFFSET * scale),
		y, s->generic.name);

	Draw_CharScaled(x_rcol,
		y * scale, 128, scale);

	for (i = 0; i < SLIDER_RANGE * scale; i++)
	{
		Draw_CharScaled(x_rcol + (i * 8) + 8,
			y * scale, 129, scale);
	}

	Draw_CharScaled(x_rcol + (i * 8) + 8,
		y * scale, 130, scale);
	Draw_CharScaled(x_rcol + (int)((SLIDER_RANGE * scale - 1) * 8 * range) + 8,
		y * scale, 131, scale);

	snprintf(buffer, 5, (s->printformat)? s->printformat : "%.1f", value);
	Menu_DrawString(x_rcol + ((SLIDER_RANGE + 2) * scale * 8),
		y, buffer);
}

void
SpinControl_DoSlide(menulist_s *s, int dir)
{
	s->curvalue += dir;

	if (s->curvalue < 0)
	{
		s->curvalue = 0;
		return;
	}
	else if (s->itemnames[s->curvalue] == 0)
	{
		s->curvalue--;
		return;
	}

	if (s->generic.callback)
	{
		s->generic.callback(s);
	}
}

void
SpinControl_Draw(menulist_s *s)
{
	float scale = SCR_GetMenuScale();
	int x = s->generic.parent->x + s->generic.x;
	int y = s->generic.parent->y + s->generic.y;
	int value_x = x + RCOLUMN_OFFSET * scale;
	const char *value = s->itemnames[s->curvalue];
	const char *newline = strchr(value, '\n');
	char line[100];

	if (s->generic.name)
	{
		Menu_DrawStringR2LDark(x + (LCOLUMN_OFFSET * scale),
			y, s->generic.name);
	}

	if (s->generic.flags & QMF_SINGLE_LINE)
	{
		int length = newline ? newline - value : strlen(value);
		int columns = (VID_WIDTH - value_x) / (8 * scale) - 1;
		columns = Q_clamp(columns, 0, (int)sizeof(line) - 1);
		Com_sprintf(line, sizeof(line), "%.*s", Q_min(length, columns), value);
		if (length > columns && columns >= 3)
		{
			memcpy(line + columns - 3, "...", 3);
		}
		Menu_DrawString(value_x, y, line);
	}
	else if (newline)
	{
		Com_sprintf(line, sizeof(line), "%.*s", (int)(newline - value), value);
		Menu_DrawString(value_x, y, line);
		Menu_DrawString(value_x, y + 10, newline + 1);
	}
	else
	{
		Menu_DrawString(value_x, y, value);
	}
}

