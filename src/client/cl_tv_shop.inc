/* A TV splits a 640x480 mode into short, sometimes narrow views. Keep
 * text on whole 8x8 or 16x16 cells and window the rows around the cursor.
 * Coordinates here are pixels in the player's already inset viewport. */
static qboolean
SCR_TVMenu(int width, int height)
{
	const char *tv = getenv("GAMEBIRD_TV_MODE");
	return tv && !strcmp(tv, "1") && width >= 256 && height >= 190;
}

static void
SCR_TVText(int x, int y, int width, const char *text, int scale, qboolean accent)
{
	int cells = width / (8 * scale), len = (int)strlen(text);
	for (int i = 0; i < cells && i < len; ++i)
	{
		int glyph = len > cells && i >= cells - 2 ? '.' : (unsigned char)text[i];
		Draw_CharScaled(x + i * (8 * scale), y, glyph ^ (accent ? 128 : 0), scale);
	}
}

static int
SCR_TVWrap(int x, int y, int width, const char *text, int scale, int rows, qboolean accent)
{
	int columns = width / (8 * scale);
	while (columns > 0 && rows-- > 0 && *text)
	{
		int length;
		const char *next = SCR_CenterLine(text, columns, &length);
		for (int i = 0; i < length; ++i)
		{
			int glyph = !rows && *next && i >= length - 2 ? '.' : (unsigned char)text[i];
			Draw_CharScaled(x + i * (8 * scale), y, glyph ^ (accent ? 128 : 0), scale);
		}
		text = next;
		y += 8 * scale + 2;
	}
	return y;
}

static void
SCR_TVArt(int x, int y, int w, int h, const char *path)
{
	int pw, ph;
	if (!path || !*path || w <= 0 || h <= 0) return;
	Draw_GetPicSize(&pw, &ph, path);
	if (pw <= 0 || ph <= 0) return;
	float fit = fminf(w / (float)pw, h / (float)ph);
	int dw = Q_clamp((int)(pw * fit + .5f), 1, w);
	int dh = Q_clamp((int)(ph * fit + .5f), 1, h);
	Draw_StretchPic(x + (w - dw) / 2, y + (h - dh) / 2, dw, dh, path);
}

/* Server rows use space padding for fixed columns. Keep prices and tier
 * changes while removing padding and the redundant selection arrow. */
static void
SCR_TVRowText(char *out, int capacity, const char *in)
{
	int i = 0;
	for (; *in && i < capacity - 1; ++in)
	{
		if (!i && *in == '>') continue;
		if (*in == ' ' && (!i || out[i - 1] == ' ' || out[i - 1] == '+')) continue;
		out[i++] = *in;
	}
	if (i && out[i - 1] == ' ') --i;
	out[i] = 0;
}

/* In a split view put the actual item portrait in the highlighted row.
 * QM_SendLayout pads the name to a page-specific column. Keep the complete
 * tier, status, price and affordability mark together on the second line. */
static void
SCR_TVShopOffer(int x, int y, int w, int h, qm_page_t page, const char *row,
	const char *portrait)
{
	static const int name_width[QM_PAGE_COUNT] = {
		[QM_PAGE_UPGRADES] = 20, [QM_PAGE_ZOMBIE_UPGRADES] = 20,
		[QM_PAGE_RESUPPLY] = 13, [QM_PAGE_WEAPONS] = 26,
		[QM_PAGE_PERKS] = 16, [QM_PAGE_ULTIMATES] = 16,
		[QM_PAGE_MUTATIONS] = 17, [QM_PAGE_ZOMBIE_ULTIMATES] = 17,
		[QM_PAGE_CAMPAIGN_PERKS] = 14, [QM_PAGE_CAMPAIGN_ULTIMATES] = 16
	};
	int side = h - 7;
	SCR_TVArt(x + w - side, y + 3, side, side, portrait);
	w -= side + 4;
	char name[64], info[64];
	int split = 2 + name_width[page];
	if (name_width[page] && (int)strlen(row) > split && row[split] == ' ')
	{
		char field[32];
		Q_strlcpy(field, row, split + 1);
		SCR_TVRowText(name, sizeof(name), field);
		SCR_TVRowText(info, sizeof(info), row + split + 1);
		int n = (int)strlen(name), m = (int)strlen(info);
		if (n && m && Q_max(n, m) * 8 <= w)
		{
			int scale = n * 16 <= w ? 2 : 1;
			int detail = m * 16 <= w && scale == 2 ? 2 : 1;
			/* Long upgrade names can use the spare space beside the price.
			 * Keep native letter strokes and shrink the secondary text first. */
			if (scale == 1)
			{
				int chars;
				const char *next = SCR_CenterLine(name, w / 16, &chars);
				if (*next && (int)strlen(next) * 16 + 8 + m * 8 <= w)
				{
					SCR_TVWrap(x, y + 2, w, name, 2, 2, true);
					SCR_TVText(x + w - 8 * m, y + 24, 8 * m, info, 1, false);
					return;
				}
			}
			int top = y + (h - 8 * (scale + detail) - 3) / 2;
			SCR_TVText(x, top, w, name, scale, true);
			SCR_TVText(x, top + 8 * scale + 3, w, info, detail, false);
			return;
		}
	}
	/* Action labels and older unpadded packets are free-form. */
	SCR_TVRowText(name, sizeof(name), row);
	int scale = (int)strlen(name) * 16 <= w ? 2 : 1;
	int lines = (int)strlen(name) * 8 * scale <= w ? 1 : 2;
	int text_h = (8 * scale + 2) * lines - 2;
	SCR_TVWrap(x, y + (h - text_h) / 2, w, name, scale, lines, true);
}

static void
SCR_TVShop(const quartermaster_panel_t *p, int x, int y, int w, int h, qboolean pad,
	const char *balance, const char *portrait, const char *tier)
{
	static const char *const pages[QM_PAGE_COUNT] = {
		"UPGRADES", "RESUPPLY", "WEAPONS", "PERKS", "ULTIMATES", "MUTATIONS",
		"ZOMBIE ULTS", "BLIND BAGS", "ZOMBIE GEAR", "PERKS", "ULTIMATES"
	};
	const char *title = pages[p->page];
	const char *details = p->preview[0];
	if (p->page == QM_PAGE_PERKS && p->focus >= 0 &&
		QM_PerkForRow(p->focus) == PERK_GRAPPLING_HOOK && SCR_UsingGameBirdControls(pad))
		details = "Mod + B fires or releases the hook.";

	const quartermaster_line_t *rows[QM_RESUPPLY_ROWS + 1];
	int count = 0, selected = -1;
	const quartermaster_line_t bags = {"Visit counter", true};
	if (p->page == QM_PAGE_BAGS)
	{
		rows[count++] = &bags;
		selected = p->ready.selected ? -1 : 0;
		portrait = "bags/foil.png";
		details = "Open bags, browse skins and customize your kit.";
	}
	else for (int i = 0; i < QM_RESUPPLY_ROWS; ++i)
	{
		if (!p->rows[i].text[0]) continue;
		if (p->rows[i].selected) selected = count;
		rows[count++] = &p->rows[i];
	}
	if (p->ready.text[0])
	{
		if (p->ready.selected) selected = count;
		rows[count++] = &p->ready;
	}
	qboolean tall = h >= 350;
	int inset = 8, inner = w - 2 * inset;
	int wallet_scale = w >= 480 && (int)(strlen(balance) + strlen(title)) * 16 + 12 <= inner ? 2 : 1;
	int wallet = Q_min(inner - 96, (int)strlen(balance) * 8 * wallet_scale);
	int title_scale = (int)strlen(title) * 16 <= inner - wallet - 6 ? 2 : 1;
	int header = tall ? 55 : 39;
	int footer = tall ? 110 : 74;
	int list_h = h - header - footer;
	int art_w = tall && w >= 480 && *portrait ? Q_min(w / 3, list_h + 16) : 0;
	int list_w = inner - art_w;
	int left = x + inset;
	int bottom = y + h;
	Draw_Fill(x, y, w, h, PP_UI_SURFACE);
	Draw_Fill(x, y, w, 24, PP_UI_ROW);
	Draw_Fill(x, y, 3, 24, PP_UI_BRASS);
	SCR_TVText(left, y + 12 - 4 * title_scale, inner - wallet - 6, title, title_scale, true);
	SCR_TVText(left + inner - wallet, y + 12 - 4 * wallet_scale, wallet, balance, wallet_scale, false);
	const char *notice = p->heading[0] ? p->heading : p->earnings;
	if (!*notice) notice = "Quartermaster";
	SCR_TVText(left, y + (tall ? 31 : 27), inner, notice,
		tall && (int)strlen(notice) * 16 <= inner ? 2 : 1, false);

	int stride = tall ? 24 : w >= 480 ? 21 : 14;
	int focus_h = 40;
	int visible = Q_min(count, 1 + (list_h - focus_h) / stride);
	int first = Q_clamp(selected - visible / 2, 0, count - visible);
	int row_y = y + header;
	for (int i = first; i < first + visible; i++)
	{
		qboolean focus = i == selected;
		int height = focus ? focus_h : stride;
		int text_w = list_w - 16;
		Draw_Fill(left, row_y, list_w - 5, height - 1, focus ? PP_UI_FOCUS : PP_UI_ROW);
		if (focus) Draw_Fill(left, row_y, 3, height - 1, PP_UI_BRASS);
		if (focus && !art_w && *portrait && rows[i] != &p->ready)
		{
			SCR_TVShopOffer(left + 6, row_y, list_w - 12, height - 1, p->page, rows[i]->text, portrait);
			row_y += height;
			continue;
		}
		char line[64];
		SCR_TVRowText(line, sizeof(line), rows[i]->text);
		int scale = (focus || stride >= 20) && (int)strlen(line) * 16 <= text_w ? 2 : 1;
		int lines = 1;
		if (focus && scale == 1)
		{
			/* Prefer two large lines, but never drop the price on a long offer. */
			int chars;
			const char *second = SCR_CenterLine(line, text_w / 16, &chars);
			if ((int)strlen(second) <= text_w / 16) scale = 2;
			if ((int)strlen(line) * scale * 8 > text_w) lines = 2;
		}
		int text_h = (8 * scale + 2) * lines - 2;
		SCR_TVWrap(left + 6, row_y + (height - text_h) / 2, text_w, line, scale, lines, focus);
		row_y += height;
	}
	if (count > visible)
	{
		Draw_Fill(left + list_w - 3, y + header, 3, list_h, PP_UI_EDGE);
		Draw_Fill(left + list_w - 3, y + header + list_h * first / count,
			3, list_h * visible / count, PP_UI_BRASS);
	}
	if (art_w)
	{
		int art_x = left + list_w + 5;
		SCR_TVArt(art_x, y + header, art_w - 5, list_h - 22, portrait);
		SCR_TVWrap(art_x, y + header + list_h - 20, art_w - 5, tier, 1, 2, true);
	}
	int foot = bottom - footer;
	Draw_Fill(left, foot + 2, inner, 1, PP_UI_EDGE);
	int py = foot + 6;
	const char *info[] = { details, p->preview[1], p->feedback };
	for (int i = 0; i < ARRLEN(info); ++i)
	{
		const char *text = info[i];
		if (!*text) continue;
		if (i == 2 && !strncmp(text, QM_SELECT_HINT, sizeof(QM_SELECT_HINT) - 1))
			text += sizeof(QM_SELECT_HINT) - 1;
		int size = (tall || (i < 2 && w >= 480)) && (int)strlen(text) * 16 <= inner ? 2 : 1;
		int limit = (bottom - (tall ? 30 : 16) - py) / (size * 8 + 2);
		py = SCR_TVWrap(left, py, inner, text, size, Q_min(limit, 2), i != 0);
	}
	const char *action = p->locker || p->live ? "Close" : p->respawn ? "Spawn" : "Ready";
	const char *controls = pad ? va("L/R Tabs   A Select   Start %s", action) :
		(p->respawn || p->locker ? "A/D Tabs  Enter Select  Esc Back" : "A/D Tabs   Enter Select");
	Draw_Fill(x, bottom - (tall ? 29 : 16), w, tall ? 29 : 16, PP_UI_ROW);
	int scale = w >= 520 && tall && (int)strlen(controls) * 16 <= inner ? 2 : 1;
	SCR_TVText(left, bottom - (tall ? 15 : 8) - scale * 4, inner, controls, scale, false);
}

/* The intermission table is already paged by the server. Keep all twelve
 * places visible, with consistent columns for score and ready state. */
static void
SCR_TVShopScores(char *layout, int x, int y, int w, int h, qboolean pad)
{
	int scale = h >= 380 && w >= 560 ? 2 : 1;
	int stride = (h - 64 * scale) / 12;
	int width = w - 12;
	Draw_Fill(x, y, w, h, PP_UI_SURFACE);
	while (layout && *layout)
	{
		if (strcmp(COM_Parse(&layout), "yv")) continue;
		int pos = atoi(COM_Parse(&layout));
		qboolean accent = !strcmp(COM_Parse(&layout), "string2");
		const char *text = COM_Parse(&layout);
		int top = y + 4 * scale;
		if (pos == 34) { text = "  # PLAYER            SCORE STATE"; top += 13 * scale; }
		else if (pos >= 49 && pos < 193)
		{
			int row = (pos - 49) / 12;
			top = y + 28 * scale + row * stride;
			Draw_Fill(x + 3, top, w - 6, stride - 1, accent ? PP_UI_FOCUS : PP_UI_ROW);
			top += (stride - 8 * scale) / 2;
		}
		else if (pos == 197) top = y + h - 28 * scale;
		else if (pos == 216)
		{
			top = y + h - 13 * scale;
			text = pad ? "A  UNREADY" : "FIRE  UNREADY";
		}
		else if (pos != 15) continue;
		char compact[64];
		/* QM_SendScores leaves three spaces between score and status.
		 * Keep the fixed-width name and score fields on both ready states. */
		if (pos >= 49 && pos < 193 && strlen(text) >= 34 &&
			!strncmp(text + 27, "   ", 3))
		{
			Com_sprintf(compact, sizeof(compact), "%.27s %s", text, text + 30);
			text = compact;
		}
		else if ((int)strlen(text) * scale * 8 > width)
		{
			SCR_TVRowText(compact, sizeof(compact), text);
			text = compact;
		}
		SCR_TVText(x + 6, top, width, text, scale, accent);
	}
}
