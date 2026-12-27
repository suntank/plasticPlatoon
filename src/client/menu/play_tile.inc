/* SPDX-License-Identifier: GPL-2.0-or-later
 * The way into a match from the first screen. Included by menu.c. */

/* Lengths are in glyphs. Text sizes follow one unit, an eighth of a glyph, so
 * the pages keep their proportions on every screen. */
static float
Page_Unit(float columns, float rows)
{
	float unit = fmaxf(1.25f, SCR_GetMenuScale());

	unit = fminf(unit, fminf(viddef.width / columns, viddef.height / rows));
	/* Whole pixels per glyph. Never shrink the 8x8 letters. */
	return Q_max(1, (int)(unit * 8) / 8.0f);
}

/* Draws at most the given number of characters and returns the pixel width. */
static int
Page_Text(int x, int y, int glyph, int columns, const char *text, qboolean bright)
{
	char line[96];

	Q_strlcpy(line, text, Q_clamp(columns + 1, 1, (int)sizeof(line)));
	if (bright)
	{
		DrawAltStringScaled(x, y, line, glyph / 8.0f);
	}
	else
	{
		DrawStringScaled(x, y, line, glyph / 8.0f);
	}
	return (int)strlen(line) * glyph;
}

static void
Page_Row(menuframework_s *menu, int index, int x, int y, int width, int height, int edge)
{
	qboolean selected = menu->cursor == index;

	M_PointerRow(menu, index, x, y, width, height);
	Draw_Fill(x, y, width, height, selected ? PP_UI_FOCUS : PP_UI_ROW);
	if (selected)
	{
		Draw_Fill(x, y, edge, height, PP_UI_BRASS);
	}
}

/*
 * THE PLAYER'S NAME
 */

#define PLAYER_NAME_SIZE 16 /* The server keeps 15 characters. */

static menuframework_s s_name_card;
static menuaction_s s_name_play_action;
static menufield_s s_name_field;
static void (*name_card_next)(void);

/* The first word of a computer account's name, written so that everybody can
 * read it in the game's font. False if it says nothing about the person. */
static qboolean
PlayerName_FromAccount(const char *account, char *out)
{
	static const char *const nobody[] = {
		"user", "admin", "administrator", "owner", "guest", "player", "pc",
		"home", "family", "gamer", "deck", "root", "test"
	};
	size_t length = 0, plain;

	account += strspn(account, " ");
	for (; *account && !strchr(" ._@+,", *account); ++account)
	{
		unsigned char ch = *account;

		if (ch >= 128)
		{
			return false; /* The font has no such letter. */
		}
		if (isalnum(ch) && length < PLAYER_NAME_SIZE - 1)
		{
			out[length++] = ch;
		}
	}
	out[length] = '\0';

	/* "user2" says as little as "user", and "4711" says nothing at all. */
	for (plain = length; plain && isdigit((unsigned char)out[plain - 1]); --plain)
	{
	}
	if (length < 2 || !plain)
	{
		return false;
	}
	for (size_t i = 0; i < ARRLEN(nobody); ++i)
	{
		if (plain == strlen(nobody[i]) && !Q_strncasecmp(out, nobody[i], (int)plain))
		{
			return false;
		}
	}
	out[0] = toupper((unsigned char)out[0]);
	return true;
}

static qboolean
PlayerName_IsRecruit(const char *name)
{
	return !strncmp(name, "Recruit ", 8) && isdigit((unsigned char)name[8]) &&
		isdigit((unsigned char)name[9]) && !name[10];
}

qboolean
M_PlayerNameChosen(void)
{
	const char *name = Cvar_VariableString("name");

	return Cvar_VariableValue("name_chosen") || (*name && Q_stricmp(name, "Platoon") &&
		Q_stricmp(name, "unnamed") && !PlayerName_IsRecruit(name));
}

/* A name nobody mistakes for a bot, which carry ranks. */
static const char *
PlayerName_Recruit(void)
{
	static char recruit[PLAYER_NAME_SIZE];

	if (PlayerName_IsRecruit(Cvar_VariableString("name")))
	{
		return Cvar_VariableString("name");
	}
	if (!recruit[0])
	{
		/* randk() starts from the same seed on every computer. */
		unsigned int number;
		if (!Sys_RandomBytes(&number, sizeof(number)))
		{
			number = (unsigned int)Sys_Milliseconds();
		}
		Com_sprintf(recruit, sizeof(recruit), "Recruit %u", 10 + number % 90);
	}
	return recruit;
}

/* Shown on this computer only, until the player agrees to it. */
static const char *
PlayerName_Proposal(void)
{
	static char proposal[PLAYER_NAME_SIZE];
	char account[128];

	for (int kind = 0; !proposal[0] && kind < USERNAME_COUNT; ++kind)
	{
		if (!Sys_GetUserName(kind, account, sizeof(account)) ||
			!PlayerName_FromAccount(account, proposal))
		{
			proposal[0] = '\0';
		}
	}
	return proposal[0] ? proposal : PlayerName_Recruit();
}

static const char *
PlayerName_Shown(void)
{
	return M_PlayerNameChosen() ? Cvar_VariableString("name") : PlayerName_Proposal();
}

/* Player information cannot hold these, and the console would read them. */
static qboolean
PlayerName_Char(int ch)
{
	return ch >= ' ' && ch <= '~' && !strchr("\\\";$%", ch);
}

static void
PlayerName_Choose(const char *text)
{
	char name[PLAYER_NAME_SIZE];
	size_t length = 0;

	text += strspn(text, " ");
	for (; *text && length < sizeof(name) - 1; ++text)
	{
		if (PlayerName_Char((unsigned char)*text))
		{
			name[length++] = *text;
		}
	}
	while (length && name[length - 1] == ' ')
	{
		--length;
	}
	name[length] = '\0';
	Cvar_Set("name", length ? name : PlayerName_Proposal());
	Cvar_Set("name_chosen", "1");
}

/* Someone who connects around the first screen has not agreed to a name yet.
 * The others see a recruit, never the name of the computer's account. */
void
M_NameForServer(void)
{
	if (!M_PlayerNameChosen())
	{
		Cvar_Set("name", PlayerName_Recruit());
	}
}

static void
NameCard_Accept(void *unused)
{
	void (*next)(void) = name_card_next;

	PlayerName_Choose(s_name_field.buffer);
	CL_WriteConfiguration();
	M_PopMenuSilent();
	next();
}

static void
NameCard_Draw(void)
{
	const char *typed = s_name_field.buffer;
	const char *name = typed[strspn(typed, " ")] ? typed : PlayerName_Proposal();
	float unit = Page_Unit(330, 190);
	int glyph = (int)(8 * unit), edge = Q_max(1, (int)unit);
	int width = Q_min((int)(320 * unit), viddef.width - 8), height = (int)(158 * unit);
	int x = (viddef.width - width) / 2, y = (viddef.height - height) / 2;
	int inset = Q_min((int)(20 * unit), width / 16), inner = width - 2 * inset;
	int title = Q_min((int)(12 * unit), inner / 18), tiny = Q_max(8, (int)(20 * unit / 3));
	qboolean field = s_name_card.cursor == 1;

	Draw_Fill(x, y, width, height, PP_UI_EDGE);
	Draw_Fill(x + edge, y + edge, width - 2 * edge, height - 2 * edge, PP_UI_SURFACE);
	x += inset;
	Page_Text(x, y + (int)(16 * unit), title, 18, "WHAT DO THE OTHERS", false);
	Page_Text(x, y + (int)(32 * unit), title, 18, "CALL YOU?", false);
	Draw_Fill(x, y + (int)(52 * unit), inner, edge, PP_UI_BRASS);

	y += (int)(63 * unit);
	Page_Row(&s_name_card, 0, x, y, inner, (int)(28 * unit), 2 * edge);
	Page_Text(x + glyph, y + (int)(10 * unit), glyph, inner / glyph - 3, va("PLAY AS %s", name), false);
	if (!field)
	{
		Page_Text(x + inner - 2 * glyph, y + (int)(10 * unit), glyph, 1, ">", true);
	}
	y += (int)(31 * unit);
	Page_Row(&s_name_card, 1, x, y, inner, (int)(22 * unit), 2 * edge);
	Page_Text(x + glyph, y + (int)(7 * unit), glyph, 4, "NAME", false);
	Page_Text(x + 7 * glyph, y + (int)(7 * unit), glyph, PLAYER_NAME_SIZE - 1, typed, true);
	if (field && ((Sys_Milliseconds() / 400) & 1))
	{
		Draw_Fill(x + (7 + s_name_field.cursor) * glyph, y + (int)(16 * unit), glyph - edge, edge, PP_UI_BRASS);
	}
	Page_Text(x, y + (int)(35 * unit), tiny, inner / tiny, "CHANGE IT ANY TIME UNDER PLAYER", true);
}

static const char *
NameCard_Key(int key)
{
	qboolean letter = PlayerName_Char(key);

	if (key == K_MOUSE1 && s_name_card.cursor == 1)
	{
		return menu_move_sound; /* The click has moved the focus here. */
	}
	if (letter && s_name_card.cursor == 0 && key != ' ' && !keydown[K_CTRL])
	{
		/* Typing is clear enough. Nobody has to pick the field first. */
		s_name_card.cursor = 1;
		s_name_field.buffer[0] = '\0';
		s_name_field.cursor = 0;
	}
	else if (key >= ' ' && key < 127 && !letter && !keydown[K_CTRL])
	{
		return menu_out_sound;
	}
	return Default_MenuKey(&s_name_card, key);
}

/* Asks once for each player. "next" runs when the name is settled. */
static void
NameCard_Ask(void (*next)(void))
{
	if (M_PlayerNameChosen())
	{
		next();
		return;
	}
	name_card_next = next;
	memset(&s_name_card, 0, sizeof(s_name_card));
	s_name_card.title = "YOUR NAME";
	s_name_play_action.generic.type = MTYPE_ACTION;
	s_name_play_action.generic.name = "play";
	s_name_play_action.generic.callback = NameCard_Accept;
	s_name_field.generic.type = MTYPE_FIELD;
	s_name_field.generic.name = "Your name";
	s_name_field.generic.callback = NameCard_Accept;
	s_name_field.length = PLAYER_NAME_SIZE;
	s_name_field.visible_length = PLAYER_NAME_SIZE;
	Q_strlcpy(s_name_field.buffer, PlayerName_Proposal(), PLAYER_NAME_SIZE);
	s_name_field.cursor = strlen(s_name_field.buffer);
	Menu_AddItem(&s_name_card, &s_name_play_action);
	Menu_AddItem(&s_name_card, &s_name_field);
	s_name_card.draw = NameCard_Draw;
	s_name_card.key = NameCard_Key;
	M_PushMenu(&s_name_card);
}
