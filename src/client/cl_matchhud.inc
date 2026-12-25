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
static const char *SCR_TipKeyName(int key);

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
			fire < 0 ? "FIRE" : SCR_TipKeyName(fire), key_size);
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
