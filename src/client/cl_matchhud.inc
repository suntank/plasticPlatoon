/*
 * What a player reads during a match: scores, goal and what to do next.
 * Included by cl_screen.c, after the Quartermaster's drawing helpers.
 *
 * All sizes are pixels of a 1920x1080 screen. Everything needs a server
 * that publishes the match goal; without one the older drawing remains.
 */

typedef struct
{
	int x, y;    /* where the middle of the top edge is */
	float unit;  /* screen pixels for one pixel at 1080 lines */
} match_canvas_t;

typedef struct
{
	int rank, player, score, kills, deaths, team;
} match_row_t;

typedef struct
{
	int limit;     /* score that ends the match, 0 = none */
	float minutes; /* time that ends the match, 0 = none */
	int kill;      /* points for a kill */
} match_goal_t;

/* Same height as the shop's canvas, so panels match it on every screen. */
static match_canvas_t
SCR_MHPanels(int x, int y, int w, int h)
{
	float scale = fminf(w / 320.0f, h / 240.0f);
	match_canvas_t c = {x + w / 2, y + (h - (int)(240 * scale)) / 2, scale / 4.5f};
	return c;
}

static int
SCR_MHSize(const match_canvas_t *c, float size)
{
	return Q_max(1, (int)(size * c->unit + 0.5f));
}

/* x counts from the middle of the screen. */
static void
SCR_MHFill(const match_canvas_t *c, float x, float y, float w, float h, int color)
{
	int left = c->x + (int)floorf(x * c->unit + 0.5f), top = c->y + (int)floorf(y * c->unit + 0.5f);
	int right = c->x + (int)floorf((x + w) * c->unit + 0.5f), bottom = c->y + (int)floorf((y + h) * c->unit + 0.5f);

	right = Q_max(right, left + 1);
	bottom = Q_max(bottom, top + 1);
	Draw_Fill(left, top, right - left, bottom - top, color);
	SCR_AddDirtyPoint(left, top);
	SCR_AddDirtyPoint(right - 1, bottom - 1);
}

/* Letters are whole pixels wide, or neighbouring glyphs bleed in. */
static void
SCR_MHLetters(int x, int y, int glyph, const char *text, int max_chars, qboolean accent)
{
	for (int i = 0; i < max_chars && text[i]; i++)
	{
		if (text[i] != ' ')
		{
			Draw_CharScaled(x + i * glyph, y, (unsigned char)text[i] ^ (accent ? 0x80 : 0), glyph / 8.0f);
		}
	}
	SCR_AddDirtyPoint(x, y);
	SCR_AddDirtyPoint(x + Q_min(max_chars, (int)strlen(text)) * glyph, y + glyph);
}

qboolean
SCR_UseHandheldScores(int width, int height)
{
	return scr_gamebird_hud && scr_gamebird_hud->value &&
		width >= 224 && width <= 400 && height >= 220;
}

/* The 240px panel has room for eight players at twice the native font
 * size. Leave the team score above and the respawn/shop prompt below. */
void
SCR_DrawHandheldScores(const handheld_score_t *rows, int count, int x, int y, int width, int height)
{
	int bottom = height * 4 / 5;
	int step = Q_min(22, (bottom - 42) / Q_max(count, 1));
	int glyph = Q_min(16, step - 2);
	int top = y + 22 + (bottom - 42 - count * step) / 2;
	int right = x + width - 6, score_x = right - 50;
	int name_x = x + 9;

	if (cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_TEAM_DEATHMATCH)
	{
		Draw_Fill(x, y, width, 22, PP_UI_SURFACE);
		SCR_DrawTeamScores(&cl.frame.playerstate, x, y + 4, width, 1);
	}
	Draw_Fill(x + 2, top, width - 4, 20 + count * step, PP_UI_SURFACE);
	SCR_MHLetters(name_x, top + 3, 12, "PLAYER", 6, true);
	SCR_MHLetters(score_x - 60, top + 3, 12, "SCORE", 5, true);
	SCR_MHLetters(right - 40, top + 4, 10, "PING", 4, true);
	Draw_Fill(x + 2, top + 17, width - 4, 1, PP_UI_BRASS);
	top += 20;
	for (int i = 0; i < count; i++, top += step)
	{
		const handheld_score_t *row = &rows[i];
		qboolean local = row->local >= 0;
		char name[32], score[16];
		int mid = top + (step - 1) / 2;

		Draw_Fill(x + 2, top, width - 4, step - 1, local ? PP_UI_FOCUS : PP_UI_ROW);
		if (local)
			Draw_Fill(x + 2, top, 3, step - 1, PP_UI_BRASS);

		Com_sprintf(score, sizeof(score), "%d", row->score);
		int digits = strlen(score);
		int size = Q_min(glyph, 88 / digits);
		int start = score_x - size * digits;
		SCR_MHLetters(start, mid - size / 2, size, score, digits, local);

		if (row->local > 0)
			Com_sprintf(name, sizeof(name), "P%d %s", row->local, row->name);
		else
			Q_strlcpy(name, row->name, sizeof(name));
		int space = start - name_x - 6;
		int letter = Q_min(glyph, Q_max(12, space / Q_max(1, (int)strlen(name))));
		int columns = space / letter;
		if ((int)strlen(name) > columns)
			name[columns - 1] = '>';
		SCR_MHLetters(name_x, mid - letter / 2, letter, name, columns, local);

		/* Keep minutes beside the score when both lines fit. */
		qboolean time = row->minutes >= 0 && step >= 18;
		const char *ping = va("%d", Q_clamp(row->ping, 0, 9999));
		int px = time ? 8 : Q_min(10, glyph);
		SCR_MHLetters(right - px * (int)strlen(ping), mid - (time ? 8 : px / 2), px, ping, 4, false);
		if (time)
		{
			const char *mins = va("%dm", Q_min(row->minutes, 9999));
			SCR_MHLetters(right - 8 * (int)strlen(mins), mid, 8, mins, 5, false);
		}
	}
	SCR_AddDirtyPoint(x, y);
	SCR_AddDirtyPoint(x + width - 1, y + bottom - 1);
}

static void
SCR_MHText(const match_canvas_t *c, float x, float y, float size, const char *text, qboolean accent)
{
	SCR_MHLetters(c->x + (int)floorf(x * c->unit + 0.5f), c->y + (int)floorf(y * c->unit + 0.5f),
		SCR_MHSize(c, size), text, 64, accent);
}

static void
SCR_MHTextRight(const match_canvas_t *c, float x, float y, float size, const char *text, qboolean accent)
{
	int glyph = SCR_MHSize(c, size);

	SCR_MHLetters(c->x + (int)floorf(x * c->unit + 0.5f) - (int)strlen(text) * glyph,
		c->y + (int)floorf(y * c->unit + 0.5f), glyph, text, 64, accent);
}

/* The biggest letters, up to size, with which the text is no wider than w.
 * They are drawn in whole pixels, and rounding up would eat the space after
 * a long name on a small screen. */
static float
SCR_MHFit(const match_canvas_t *c, const char *text, float size, float w)
{
	return fminf(size, floorf(w * c->unit / Q_max(1, (int)strlen(text)) + 0.01f) / c->unit);
}

static void
SCR_MHPanel(const match_canvas_t *c, float x, float y, float w, float h)
{
	SCR_MHFill(c, x, y, w, h, PP_UI_EDGE);
	SCR_MHFill(c, x + 4, y + 4, w - 8, h - 8, PP_UI_SURFACE);
}

static void
SCR_MHRow(const match_canvas_t *c, float x, float y, float w, float h, qboolean marked)
{
	SCR_MHFill(c, x, y, w, h, marked ? PP_UI_FOCUS : PP_UI_ROW);
	if (marked)
	{
		SCR_MHFill(c, x, y, 9, h, PP_UI_BRASS);
	}
}

/* False with an older server, which says nothing about the goal. */
static qboolean
SCR_MatchGoal(match_goal_t *goal)
{
	const char *text = cl.configstrings[CS_MATCH_GOAL];
	char *end;

	memset(goal, 0, sizeof(*goal));
	if (!text[0])
	{
		return false;
	}
	goal->limit = (int)strtol(text, &end, 10);
	goal->minutes = (float)strtod(end, &end);
	goal->kill = (int)strtol(end, &end, 10);
	return true;
}

static const char *
SCR_MatchGoalWords(const match_goal_t *goal)
{
	return goal->limit ? va("FIRST TO %d", goal->limit) : goal->minutes ? "MOST POINTS" : "MOST POINTS WINS";
}

/* The handheld screen keeps its own, smaller drawing. */
static qboolean
SCR_MatchPanelsWork(const player_state_t *ps)
{
	return (ps->stats[STAT_LAYOUTS] & LAYOUT_DEATHMATCH) && cl.configstrings[CS_MATCH_GOAL][0] &&
		!(scr_gamebird_hud && scr_gamebird_hud->value) && SCR_GetHUDScale() > 0;
}

/* The words behind one comment, up to the end of its line. NULL if there is
 * none, or it was cut. */
static char *
SCR_MatchComment(char *layout, const char *name)
{
	char *cursor = strstr(layout, name);

	if (!cursor || !strchr(cursor + 1, '\n'))
	{
		return NULL;
	}
	return cursor + strlen(name);
}

static int
SCR_ReadMatchTable(char *layout, match_row_t rows[DM_TABLE_ROWS])
{
	char *cursor = SCR_MatchComment(layout, DM_TABLE_LAYOUT);
	char *line = cursor ? strchr(cursor, '\n') : NULL;
	long value;
	int count = 0;

	for (int i = 0; cursor; i++)
	{
		char *end;

		value = strtol(cursor, &end, 10);
		if (end == cursor || end > line)
		{
			return 0; /* Fewer numbers than promised. */
		}
		cursor = end;
		if (!i)
		{
			count = (int)value;
			if (value < 1 || value > DM_TABLE_ROWS)
			{
				return 0;
			}
			continue;
		}
		((int *)&rows[(i - 1) / 6])[(i - 1) % 6] = (int)value;
		if (i == count * 6)
		{
			break;
		}
	}
	for (int i = 0; i < count; i++)
	{
		if (rows[i].player < 0 || rows[i].player >= MAX_CLIENTS)
		{
			return 0;
		}
	}
	return count;
}

/* Small screens: letters at their native size over the whole width. */
static void
SCR_DrawCompactTable(const match_row_t *rows, int count, const char *title, const char *goal,
	int playernum, int x, int y, int w, int h)
{
	int glyph = Q_min(8, (w - 8) / 28);
	int step = Q_min(glyph + 4, (h - 8) / (count + 3));
	int left = x + glyph / 2, width = w - glyph;
	int right = left + width - glyph / 2;
	int top = y + Q_max(0, (h - step * (count + 3)) / 3);

	if (glyph < 4 || step < glyph)
	{
		return;
	}
	Draw_Fill(left, top, width, step * (count + 2) + glyph / 2, PP_UI_SURFACE);
	Draw_Fill(left, top + step - 1, width, 1, PP_UI_BRASS);
	int columns = (width - glyph) / glyph;
	SCR_MHLetters(left + glyph / 2, top + 1, glyph, title, columns, false);
	if (strlen(title) + strlen(goal) + 1 <= columns)
	{
		SCR_MHLetters(right - (int)strlen(goal) * glyph, top + 1, glyph, goal, columns, true);
	}
	top += step;
	SCR_MHLetters(left + glyph / 2, top + 1, glyph, " # NAME", columns, true);
	SCR_MHLetters(right - 13 * glyph, top + 1, glyph, "SCORE   K   D", columns, true);
	for (int i = 0; i < count; i++)
	{
		char line[32];
		qboolean own = rows[i].player == playernum;

		top += step;
		Draw_Fill(left, top, width, step - 1, own ? PP_UI_FOCUS : PP_UI_ROW);
		Com_sprintf(line, sizeof(line), "%2d %s", rows[i].rank, cl.clientinfo[rows[i].player].name);
		SCR_MHLetters(left + glyph / 2, top + 1, glyph, line, columns - 14, own);
		Com_sprintf(line, sizeof(line), "%5d %3d %3d", rows[i].score, Q_min(rows[i].kills, 999), Q_min(rows[i].deaths, 999));
		SCR_MHLetters(right - 13 * glyph, top + 1, glyph, line, 13, own);
	}
}

static qboolean
SCR_DrawMatchTable(char *layout, const player_state_t *ps, int playernum, const char *footer,
	int x, int y, int w, int h)
{
	enum { LEFT = 420 - 960, TOP = 96, WIDE = 1080 };
	match_row_t rows[DM_TABLE_ROWS];
	match_goal_t goal;
	match_canvas_t c = SCR_MHPanels(x, y, w, h);
	int count = SCR_ReadMatchTable(layout, rows);
	qboolean teams = (ps->stats[STAT_LAYOUTS] & LAYOUT_TEAM_DEATHMATCH) != 0;
	char title[40], words[24];

	if (!count || !SCR_MatchGoal(&goal))
	{
		return false;
	}
	Com_sprintf(title, sizeof(title), "%s%s", teams ? "Team " : "", PP_MatchName(ps->stats[STAT_MATCH_MODE]));
	Q_strlcpy(words, SCR_MatchGoalWords(&goal), sizeof(words));
	if (c.unit * 21 < 8)
	{
		SCR_DrawCompactTable(rows, count, title, words, playernum, x, y, w, h);
		return true;
	}

	/* One group, or both teams with the leader first. */
	int order[2] = {0, 0}, groups = 1;
	int step = teams ? 50 : 58, heading = teams ? 44 : 0;
	if (teams)
	{
		qboolean red = ps->stats[STAT_TEAM_RED_SCORE] > ps->stats[STAT_TEAM_GREEN_SCORE];
		order[0] = red ? PP_TEAM_RED : PP_TEAM_GREEN;
		order[1] = red ? PP_TEAM_GREEN : PP_TEAM_RED;
		groups = 2;
	}
	int high = 144 + count * step + groups * heading + (footer[0] ? 54 : 14);

	SCR_MHPanel(&c, LEFT, TOP, WIDE, high);
	float size = SCR_MHFit(&c, title, 36, WIDE - 72 - 24 * strlen(words) - 24);
	SCR_MHText(&c, LEFT + 36, TOP + 30 + (36 - size) / 2, size, title, false);
	SCR_MHTextRight(&c, LEFT + WIDE - 36, TOP + 38, 24, words, true);
	SCR_MHFill(&c, LEFT + 4, TOP + 92, WIDE - 8, 4, PP_UI_BRASS);
	SCR_MHTextRight(&c, LEFT + 94, TOP + 110, 21, "#", true);
	SCR_MHText(&c, LEFT + 120, TOP + 110, 21, "NAME", true);
	SCR_MHTextRight(&c, LEFT + 700, TOP + 110, 21, "SCORE", true);
	SCR_MHTextRight(&c, LEFT + 870, TOP + 110, 21, "KILLS", true);
	SCR_MHTextRight(&c, LEFT + 1044, TOP + 110, 21, "DEATHS", true);

	float top = TOP + 144;
	for (int group = 0; group < groups; group++)
	{
		if (teams)
		{
			qboolean green = order[group] == PP_TEAM_GREEN;

			SCR_MHFill(&c, LEFT + 18, top + 8, 9, 27, green ? 61 : 194);
			SCR_MHText(&c, LEFT + 40, top + 8, 27, va("%s %d", green ? "GREEN" : "RED",
				ps->stats[green ? STAT_TEAM_GREEN_SCORE : STAT_TEAM_RED_SCORE]), false);
			top += heading;
		}
		for (int i = 0; i < count; i++)
		{
			const match_row_t *row = &rows[i];
			const clientinfo_t *who = &cl.clientinfo[row->player];
			qboolean own = row->player == playernum;
			float text = top + (step - 4 - 27) / 2;

			/* Somebody still without a team goes with the second group. */
			if (teams && (row->team == order[0]) != !group)
			{
				continue;
			}
			SCR_MHRow(&c, LEFT + 18, top, WIDE - 36, step - 4, own);
			SCR_MHTextRight(&c, LEFT + 94, text, 27, va("%d", row->rank), own);
			SCR_MHText(&c, LEFT + 120, text, 27, va("%.15s", who->name), own);
			if (who->style & BAG_TITLES)
			{
				int side = SCR_MHSize(&c, 30);

				Draw_StretchPic(c.x + (int)((LEFT + 120 + 27 * (Q_min(15, (int)strlen(who->name)) + 0.25f)) * c.unit),
					c.y + (int)((top + (step - 34) / 2) * c.unit), side, side,
					who->style & BAG_MARSHAL ? "bags/badge7.png" : "bags/badge6.png");
			}
			SCR_MHTextRight(&c, LEFT + 700, text, 27, va("%d", row->score), own);
			SCR_MHTextRight(&c, LEFT + 870, text, 27, va("%d", row->kills), own);
			SCR_MHTextRight(&c, LEFT + 1044, text, 27, va("%d", row->deaths), own);
			top += step;
		}
	}
	if (footer[0])
	{
		size = SCR_MHFit(&c, footer, 21, WIDE - 72);
		SCR_MHText(&c, LEFT + 36, top + 13, size, footer, true);
	}
	return true;
}

static int SCR_TipBindingKey(const ss_local_player_t *slot, qboolean gamepad, const char *command, int preferred);
static const char *SCR_TipKeyName(const ss_local_player_t *slot, int key);

/* The respawn hint is for screens without the panels, which say it themselves. */
static qboolean match_panel_drawn;

typedef struct
{
	int killer, wait; /* -1: nobody, and until the next round */
	char deed[40], how[48];
} match_death_t;

static qboolean
SCR_ReadMatchDeath(char *layout, match_death_t *death)
{
	char line[128];
	char *cursor = SCR_MatchComment(layout, DM_DEATH_LAYOUT);
	char *numbers;

	if (!cursor)
	{
		return false;
	}
	/* COM_Parse would read on into the next line. */
	Q_strlcpy(line, cursor, Q_min(sizeof(line), (size_t)(strchr(cursor, '\n') - cursor) + 1));
	cursor = line;
	numbers = line;
	death->killer = (int)strtol(cursor, &cursor, 10);
	death->wait = (int)strtol(cursor, &cursor, 10);
	if (cursor == numbers || !strchr(cursor, '"'))
	{
		return false;
	}
	Q_strlcpy(death->deed, COM_Parse(&cursor), sizeof(death->deed));
	Q_strlcpy(death->how, cursor ? COM_Parse(&cursor) : "", sizeof(death->how));
	if (death->killer < 0 || death->killer >= MAX_CLIENTS)
	{
		death->killer = -1;
	}
	return death->deed[0] != 0;
}

/* The key to press, if any, and what it does. */
static void
SCR_MatchRespawnRow(const match_death_t *death, const player_state_t *ps, const ss_local_player_t *slot,
	qboolean gamepad, char *key, size_t key_size, char *deed, size_t deed_size)
{
	key[0] = 0;
	if (death->wait < 0)
	{
		Q_strlcpy(deed, "OUT UNTIL THE NEXT ROUND", deed_size);
	}
	else if (death->wait >= 2)
	{
		Com_sprintf(deed, deed_size, "BACK IN %dS", death->wait);
	}
	else if (ps->stats[STAT_MATCH_MODE] == MATCH_ZOMBIES)
	{
		Q_strlcpy(deed, "YOU COME BACK BY YOURSELF", deed_size);
	}
	else
	{
		int fire = SCR_TipBindingKey(slot, gamepad, "+attack", gamepad ? K_TRIG_RIGHT : K_MOUSE1);

		Q_strlcpy(key, fire == K_MOUSE1 ? "LEFT CLICK" : fire == K_MOUSE2 ? "RIGHT CLICK" :
			fire < 0 ? "FIRE" : SCR_TipKeyName(slot, fire), key_size);
		Q_strlcpy(deed, "JUMP BACK IN", deed_size);
	}
}

static const char *
SCR_MatchShopKey(qboolean gamepad)
{
#ifdef PP_VR
	return "MENU";
#else
	return gamepad ? "START" : "ENTER";
#endif
}

static void
SCR_DrawMatchDeath(const match_death_t *death, const player_state_t *ps, const ss_local_player_t *slot,
	qboolean gamepad, int x, int y, int w, int h)
{
	enum { LEFT = 438 - 960, WIDE = 1044, HEAD = 164, ROW = 59 };
	match_canvas_t c = SCR_MHPanels(x, y, w, h);
	char keys[2][24], deeds[2][40];
	int rows = 1, sprues = (int)(((uint32_t)(uint16_t)ps->stats[STAT_SPRUES_HIGH] << 16) |
		(uint16_t)ps->stats[STAT_SPRUES_LOW]);

	SCR_MatchRespawnRow(death, ps, slot, gamepad, keys[0], sizeof(keys[0]), deeds[0], sizeof(deeds[0]));
	if (PP_MatchShopAvailable(ps->stats))
	{
		Q_strlcpy(keys[1], SCR_MatchShopKey(gamepad), sizeof(keys[1]));
		Com_sprintf(deeds[1], sizeof(deeds[1]), sprues > 0 ? "SPEND %d SPRUES" : "OPEN THE SHOP", sprues);
		rows = 2;
	}

	if (c.unit * 21 < 8)
	{
		/* Small screens: letters at their native size over the whole width. */
		int glyph = Q_min(8, (w - 8) / 32), step = glyph + 3, lines = rows + (death->how[0] ? 2 : 1);
		int left = x + glyph / 2, columns = (w - 2 * glyph) / Q_max(1, glyph);
		int top = y + h * 9 / 10 - lines * step;

		if (glyph < 4)
		{
			return;
		}
		Draw_Fill(left, top - 3, w - glyph, lines * step + 3, PP_UI_SURFACE);
		Draw_Fill(left, top - 3, w - glyph, 1, PP_UI_BRASS);
		SCR_MHLetters(left + glyph / 2, top, glyph, death->deed, columns, false);
		if (death->how[0])
		{
			top += step;
			SCR_MHLetters(left + glyph / 2, top, glyph, death->how, columns, true);
		}
		for (int i = 0; i < rows; i++)
		{
			top += step;
			SCR_MHLetters(left + glyph / 2, top, glyph,
				va("%s%s%s", keys[i], keys[i][0] ? ": " : "", deeds[i]), columns, false);
		}
		return;
	}

	float top = 1008 - (HEAD + 20 + rows * ROW + 16), words = LEFT + 36, wide = WIDE - 72;
	SCR_MHPanel(&c, LEFT, top, WIDE, HEAD + 20 + rows * ROW + 16);
	SCR_MHFill(&c, LEFT + 4, top + 4, WIDE - 8, 4, PP_UI_BRASS);
	if (death->killer >= 0)
	{
		const clientinfo_t *who = &cl.clientinfo[death->killer];

		if (!who->icon)
		{
			who = &cl.baseclientinfo;
		}
		Draw_StretchPic(c.x + (int)((LEFT + 28) * c.unit), c.y + (int)((top + 36) * c.unit),
			SCR_MHSize(&c, 113), SCR_MHSize(&c, 113), (char *)who->iconname);
		words += 128;
		wide -= 128;
	}
	float middle = top + (death->how[0] ? 38 : 66);
	float size = SCR_MHFit(&c, death->deed, 36, wide);
	SCR_MHText(&c, words, middle + (36 - size) / 2, size, death->deed, false);
	if (death->how[0])
	{
		size = SCR_MHFit(&c, death->how, 27, wide);
		SCR_MHText(&c, words, top + 100 + (27 - size) / 2, size, death->how, true);
	}
	SCR_MHFill(&c, LEFT + 36, top + HEAD, WIDE - 72, 3, PP_UI_BRASS);
	for (int i = 0; i < rows; i++)
	{
		float row = top + HEAD + 20 + i * ROW;

		SCR_MHRow(&c, LEFT + 22, row, WIDE - 44, 54, !i);
		if (keys[i][0])
		{
			size = SCR_MHFit(&c, keys[i], 27, 330);
			SCR_MHText(&c, LEFT + 48, row + (54 - size) / 2, size, keys[i], true);
		}
		SCR_MHText(&c, LEFT + (keys[i][0] ? 400 : 48), row + 14, 27, deeds[i], false);
	}
}

static qboolean
SCR_DrawMatchLayout(char *layout, const player_state_t *ps, int playernum, const ss_local_player_t *slot,
	int x, int y, int w, int h)
{
	qboolean gamepad = slot ? slot->device_index >= 2 : Key_UsingGamepad();
	qboolean primary = playernum == cl.playernum;
	match_death_t death;
	char footer[96] = "";

	if (!SCR_MatchPanelsWork(ps))
	{
		return false;
	}
	/* Behind the menu only the match itself: two sets of words would mix. */
	if (cls.key_dest == key_menu)
	{
		match_panel_drawn = true;
		return true;
	}
	if (ps->stats[STAT_HEALTH] > 0 && primary && CL_ScoresReleased())
	{
		return true;
	}
	if (ps->stats[STAT_HEALTH] <= 0 && !ps->stats[STAT_SPECTATOR] && SCR_ReadMatchDeath(layout, &death))
	{
		char key[24], deed[40];

		if (!primary || !CL_ScoresHeld())
		{
			SCR_DrawMatchDeath(&death, ps, slot, gamepad, x, y, w, h);
			match_panel_drawn = true;
			return true;
		}
		SCR_MatchRespawnRow(&death, ps, slot, gamepad, key, sizeof(key), deed, sizeof(deed));
		Com_sprintf(footer, sizeof(footer), "%s%s%s", key, key[0] ? ": " : "", deed);
	}
	if (PP_MatchShopAvailable(ps->stats))
	{
		Q_strlcat(footer, va("%s%s: SHOP", footer[0] ? "   " : "", SCR_MatchShopKey(gamepad)), sizeof(footer));
	}
	match_panel_drawn = SCR_DrawMatchTable(layout, ps, playernum, footer, x, y, w, h);
	return match_panel_drawn;
}

/*
 * WHILE PLAYING
 */

static pp_team_t
SCR_MatchTeam(int playernum)
{
	return playernum >= 0 && playernum < MAX_CLIENTS && strstr(cl.clientinfo[playernum].cinfo, "/red") ?
		PP_TEAM_RED : PP_TEAM_GREEN;
}

static const char *
SCR_MatchClock(int seconds)
{
	return va("%d:%02d", seconds / 60, seconds % 60);
}

/* The table is up, so everything it says can go. */
static qboolean
SCR_MatchTableShown(const player_state_t *ps, qboolean primary)
{
	const short *stats = ps->stats;

	if (!(stats[STAT_LAYOUTS] & 1))
	{
		return false;
	}
	if (stats[STAT_HEALTH] <= 0 && !stats[STAT_SPECTATOR])
	{
		return primary && CL_ScoresHeld();
	}
	return !primary || !CL_ScoresReleased();
}

/* The strip on top tells flags, rounds and players left. It is not needed on
 * the hill, which has its marker, nor beside the table or the death card. Who
 * is out in Survival waits long enough to want it. */
static qboolean
SCR_MatchStripHidden(const player_state_t *ps)
{
	const short *stats = ps->stats;

	return SCR_MatchPanelsWork(ps) && (stats[STAT_MATCH_MODE] == MATCH_HILL ||
		SCR_MatchTableShown(ps, ps == &cl.frame.playerstate) ||
		(stats[STAT_HEALTH] <= 0 && !stats[STAT_SPECTATOR] && stats[STAT_MATCH_MODE] != MATCH_SURVIVAL));
}

/* The flag of the hill, seen through walls: a chevron above it, faint near the
 * crosshair. Drawn after the world. Nothing while the viewer stands there. */
void
SCR_DrawHillMarker(const refdef_t *view, const player_state_t *ps, float scale)
{
	const short *stats = ps->stats, *point = stats + STAT_OBJECTIVE_A;
	int unit = Q_max(1, (int)roundf(scale)), x, y;

	if (stats[STAT_MATCH_MODE] != MATCH_HILL || !SCR_MatchPanelsWork(ps) || stats[STAT_HEALTH] <= 0 ||
		stats[STAT_SPECTATOR] || stats[STAT_OBJECTIVE_B + 1] || scale <= 0 ||
		(stats[STAT_LAYOUTS] & (1 | LAYOUT_DM_AWARDS | LAYOUT_QUARTERMASTER)) ||
		!SCR_ProjectMarker(view, (vec3_t){point[0], point[1], point[2] + 100}, &x, &y) ||
		x - 6 * unit < view->x || x + 6 * unit > view->x + view->width ||
		y - 7 * unit < view->y || y + unit > view->y + view->height)
	{
		return;
	}
	float off = hypotf(x - view->x - view->width / 2, y - view->y - view->height / 2);
	Draw_SetUIOpacity(Q_clamp(off / (view->height * 0.12f), 0.3f, 1.0f));
	SCR_DrawChevron(x, y, unit);
	Draw_SetUIOpacity(1);
}

/* Who leads apart from the viewer. False if there is nobody else. */
static qboolean
SCR_MatchRival(const player_state_t *ps, char *name, size_t size, int *score)
{
	int player = ps->stats[STAT_RIVAL_PLAYER] - 1;

	if ((ps->stats[STAT_LAYOUTS] & LAYOUT_TEAM_DEATHMATCH) || player < 0 || player >= MAX_CLIENTS)
	{
		return false;
	}
	Q_strlcpy(name, cl.clientinfo[player].name, size);
	*score = ps->stats[STAT_RIVAL_SCORE];
	return true;
}

/* The same in one line, for a view that has no room for the card. */
qboolean
SCR_MatchScoreLine(const player_state_t *ps, char *text, size_t size)
{
	match_goal_t goal;
	char name[11];
	int score;

	if (!SCR_MatchPanelsWork(ps) || !SCR_MatchGoal(&goal))
	{
		return false;
	}
	text[0] = 0;
	if (!ps->stats[STAT_SPECTATOR])
	{
		Com_sprintf(text, size, "YOU %d  ", ps->stats[STAT_FRAGS]);
	}
	if (SCR_MatchRival(ps, name, sizeof(name), &score))
	{
		Q_strlcat(text, va("%s %d  ", name, score), size);
	}
	Q_strlcat(text, SCR_MatchGoalWords(&goal), size);
	return true;
}

/* Corners of the full-screen view. */
static match_canvas_t
SCR_MHCorner(int x, int y, float scale)
{
	match_canvas_t c = {x, y, fmaxf(scale / 3, 0.5f)};
	return c;
}

/* Your score, the best other one and the goal. */
static void
SCR_DrawScoreCard(const player_state_t *ps, int playernum, int right, int y, float scale)
{
	enum { WIDE = 328 };
	const short *stats = ps->stats;
	qboolean teams = (stats[STAT_LAYOUTS] & LAYOUT_TEAM_DEATHMATCH) != 0;
	match_canvas_t c = SCR_MHCorner(right, y, scale);
	match_goal_t goal;
	float top = 38;

	if (!SCR_MatchTableShown(ps, true) && SCR_MatchGoal(&goal))
	{
		struct { char name[16]; int score; qboolean own; } rows[2];
		int count = 0;
		char words[24];

		SCR_MHFill(&c, -WIDE, 0, WIDE, 36, PP_UI_SURFACE);
		SCR_MHFill(&c, -WIDE, 0, WIDE, 3, PP_UI_BRASS);
		Q_strlcpy(words, SCR_MatchGoalWords(&goal), sizeof(words));
		SCR_MHText(&c, -WIDE + 13, 12, 16, words, true);
		if (goal.minutes)
		{
			const char *left = SCR_MatchClock(Q_max(0, (int)ceilf(goal.minutes * 60 - cl.frame.servertime / 1000.0f)));

			if (strlen(words) + strlen(left) < 20)
			{
				SCR_MHTextRight(&c, -14, 12, 16, left, false);
			}
		}

		if (teams)
		{
			for (; count < 2; count++)
			{
				Q_strlcpy(rows[count].name, count ? "RED" : "GREEN", sizeof(rows[count].name));
				rows[count].score = stats[count ? STAT_TEAM_RED_SCORE : STAT_TEAM_GREEN_SCORE];
				rows[count].own = !stats[STAT_SPECTATOR] && SCR_MatchTeam(playernum) == (count ? PP_TEAM_RED : PP_TEAM_GREEN);
			}
		}
		else
		{
			qboolean rival = SCR_MatchRival(ps, rows[0].name, sizeof(rows[0].name), &rows[0].score);
			int chase = stats[STAT_CHASE] - CS_PLAYERSKINS;

			rows[0].own = false;
			count = rival;
			if (!stats[STAT_SPECTATOR])
			{
				int own = rival && stats[STAT_FRAGS] < rows[0].score;

				if (!own)
				{
					rows[1] = rows[0];
				}
				Q_strlcpy(rows[own].name, "YOU", sizeof(rows[own].name));
				rows[own].score = stats[STAT_FRAGS];
				rows[own].own = true;
				count++;
			}
			else if (chase >= 0 && chase < MAX_CLIENTS && (!rival || stats[STAT_FRAGS] >= rows[0].score))
			{
				/* The numbers are those of the player in view. */
				Q_strlcpy(rows[0].name, cl.clientinfo[chase].name, sizeof(rows[0].name));
				rows[0].score = stats[STAT_FRAGS];
				count = 1;
			}
		}
		for (int i = 0; i < count; i++, top += 34)
		{
			const char *score = va("%d", rows[i].score);

			SCR_MHRow(&c, -WIDE, top, WIDE, 32, rows[i].own);
			if (teams && !rows[i].own)
			{
				SCR_MHFill(&c, -WIDE, top, 5, 32, i ? 194 : 61);
			}
			/* A long name gets smaller letters, not a cut. */
			float size = SCR_MHFit(&c, rows[i].name, 20, WIDE - 28 - 20 * ((int)strlen(score) + 0.5f));
			SCR_MHTextRight(&c, -14, top + 6, 20, score, rows[i].own);
			SCR_MHText(&c, -WIDE + 14, top + 6 + (20 - size) / 2, size, rows[i].name, rows[i].own);
		}
		if (teams && !stats[STAT_SPECTATOR])
		{
			SCR_MHFill(&c, -WIDE, top, WIDE, 28, PP_UI_SURFACE);
			SCR_MHText(&c, -WIDE + 14, top + 6, 16, "YOU", false);
			SCR_MHTextRight(&c, -14, top + 6, 16, va("%d", stats[STAT_FRAGS]), false);
			top += 30;
		}
		top += 4;
	}
	else
	{
		top = 0;
	}

	const char *icon = SCR_HUDStatIcon(stats[STAT_SPRUES_ICON]);
	if (!strcmp(icon, PP_SPRUES_ICON))
	{
		char sprues[16];
		int side = SCR_MHSize(&c, 26);

		Com_sprintf(sprues, sizeof(sprues), "%u", (unsigned)(((uint32_t)(uint16_t)stats[STAT_SPRUES_HIGH] << 16) |
			(uint16_t)stats[STAT_SPRUES_LOW]));
		float wide = 90 + 20 * Q_max(2, (int)strlen(sprues));
		SCR_MHFill(&c, -wide, top, wide, 32, PP_UI_SURFACE);
		SCR_MHTextRight(&c, -76, top + 6, 20, sprues, false);
		Draw_StretchPic(c.x - (int)(44 * c.unit), c.y + (int)((top + 3) * c.unit), side, side, (char *)icon);
	}
}

/* A number of the corner bar with its icon or word. Returns its width. */
static float
SCR_DrawCornerPlate(const match_canvas_t *c, float x, qboolean right, int value, const char *icon,
	const char *word, qboolean icon_first, int color)
{
	enum { DIGIT = 40, PAD = 10, GAP = 9 };
	const char *digits = va("%d", value);
	int count = (int)strlen(digits), w = 0, h = 0;
	float side = icon ? 40 : 20 * strlen(word);
	float wide = 2 * PAD + GAP + side + DIGIT * count;
	qboolean red = color == 1;

	if (right)
	{
		x -= wide;
	}
	SCR_MHFill(c, x, 0, wide, 60, color == 2 ? PP_UI_EDGE : PP_UI_SURFACE);
	SCR_MHFill(c, x, 0, wide, 3, PP_UI_BRASS);
	float at = icon_first ? x + PAD : x + PAD + DIGIT * count + GAP;
	if (icon)
	{
		Draw_GetPicSize(&w, &h, icon);
	}
	if (w > 0 && h > 0)
	{
		float fit = side * c->unit / Q_max(w, h);

		Draw_StretchPic(c->x + (int)(at * c->unit + (side * c->unit - w * fit) / 2),
			c->y + (int)(31.5f * c->unit - h * fit / 2), Q_max(1, (int)(w * fit)), Q_max(1, (int)(h * fit)), (char *)icon);
	}
	else if (word)
	{
		SCR_MHText(c, at, 22, 20, word, false);
	}
	at = icon_first ? x + PAD + side + GAP : x + PAD;
	for (int i = 0; i < count; i++)
	{
		/* The digit is 15 of 16 pixels wide and 21 of 24 high. */
		Draw_PicScaled(c->x + (int)((at + 7 + i * DIGIT) * c->unit + 0.5f), c->y + (int)(14 * c->unit + 0.5f),
			sb_nums[red][digits[i] == '-' ? STAT_MINUS : digits[i] - '0'], c->unit * 5 / 3);
	}
	return wide;
}

static void
SCR_DrawCornerBar(const player_state_t *ps, float scale)
{
	const short *stats = ps->stats;
	match_canvas_t c = SCR_MHCorner(0, 0, scale);
	qboolean vehicle = ps->pmove.pm_type == PM_VEHICLE || (stats[STAT_LAYOUTS] & LAYOUT_HELICOPTER_PILOT);
	const char *grenades = SCR_HUDStatIcon(stats[STAT_GRENADE_ICON]);
	float x = 24, right = -24;

	c.y = viddef.height - (int)(84 * c.unit);
	x += 6 + SCR_DrawCornerPlate(&c, x, false, stats[STAT_HEALTH],
		vehicle || !SCR_HUDStatIcon(stats[STAT_HEALTH_ICON])[0] ? NULL : SCR_HUDStatIcon(stats[STAT_HEALTH_ICON]),
		vehicle ? "HULL" : "HP", true, stats[STAT_HEALTH] <= 25 ? 1 : (stats[STAT_FLASHES] & 1) ? 2 : 0);
	if (stats[STAT_ARMOR] > 0)
	{
		const char *icon = SCR_HUDStatIcon(stats[STAT_ARMOR_ICON]);

		SCR_DrawCornerPlate(&c, x, false, stats[STAT_ARMOR], icon[0] ? icon : NULL, "AR", true,
			(stats[STAT_FLASHES] & 2) ? 2 : 0);
	}
	c.x = viddef.width;
	if (!strcmp(grenades, "a_grenades") || !strcmp(grenades, "a_spores") ||
		!strncmp(grenades, "a_throwable_", sizeof("a_throwable_") - 1))
	{
		right -= 6 + SCR_DrawCornerPlate(&c, right, true, stats[STAT_GRENADES], grenades, "", false, 0);
	}
	if (stats[STAT_AMMO] >= 0 && stats[STAT_AMMO_ICON])
	{
		const char *icon = SCR_HUDStatIcon(stats[STAT_AMMO_ICON]);

		SCR_DrawCornerPlate(&c, right, true, stats[STAT_AMMO], icon[0] ? icon : NULL, "AM", false,
			stats[STAT_AMMO] <= 5 ? 1 : 0);
	}
}

/* Strips, card and corner bar of the full-screen view. False: draw the older ones. */
static qboolean
SCR_DrawMatchHUD(const player_state_t *ps, float scale)
{
	int margin = (int)(6 * scale), line = (int)(16 * scale), y = margin;
	int right = viddef.width - (int)(8 * scale);
	/* As much room on both sides as the card takes, or the card goes below. */
	int width = viddef.width - 2 * (int)(368 * fmaxf(scale / 3, 0.5f));
	qboolean beside = width >= 40 * 8;

	if (!SCR_MatchPanelsWork(ps))
	{
		return false;
	}
	if (!beside)
	{
		width = viddef.width;
	}
	int x = (viddef.width - width) / 2;
	if (SCR_DrawObjective(ps, x, y, width, scale))
	{
		y += line;
	}
	const char *arrival = M_ArrivalLine();
	if (arrival)
	{
		SCR_DrawStrip(arrival, x, y, width, scale);
		y += line;
	}
	SCR_DrawScoreCard(ps, cl.playernum, right, beside ? margin : y, scale);
	return true;
}
