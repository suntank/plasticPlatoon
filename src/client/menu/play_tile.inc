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

/* On a wide screen the pages start where the first screen does and leave the
 * painted soldiers in view. */
static int
Page_Left(int width)
{
	int left = viddef.width / 15;

	return viddef.width * 2 >= viddef.height * 3 && left + width <= viddef.width - left ? left :
		(viddef.width - width) / 2;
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

#include <time.h>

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

/* Rows of a page like Multiplayer: what it is, what it is for, and what is
 * chosen on the right. */
static void
Page_DrawRow(menuframework_s *menu, int index, int x, int y, int width, float unit,
	const char *title, const char *what, const char *value)
{
	int big = Q_max(8, (int)(25 * unit / 3)), tiny = Q_max(8, (int)(20 * unit / 3));
	int edge = Q_max(1, (int)unit), inset = (int)(10 * unit);

	Page_Row(menu, index, x, y, width, (int)(34 * unit) - 2 * edge, 2 * edge);
	Page_Text(x + inset, y + (int)(6 * unit), big, 24, title, false);
	Page_Text(x + inset, y + (int)(19 * unit), tiny, (width - 2 * inset) / tiny, what, true);
	if (*value)
	{
		Page_Text(x + width - inset - (int)strlen(value) * tiny, y + (int)(7 * unit), tiny, 24, value, true);
	}
}

static void
Page_DrawMenu(menuframework_s *menu, void (*words)(const void *item, const char **title,
	const char **what, char *value, size_t size))
{
	float unit = Page_Unit(336, Q_max(212, 34 + 34 * menu->nitems));
	int width = Q_min((int)(320 * unit), viddef.width - 8), step = (int)(34 * unit);
	int head = (int)(30 * unit), x = Page_Left(width);
	int y = Q_max(2, (viddef.height - head - menu->nitems * step) / 2);

	Page_Text(x, y, (int)(12 * unit), 11, menu->title, true);
	Draw_Fill(x, y + (int)(20 * unit), width, Q_max(1, (int)unit), PP_UI_BRASS);
	y += head;
	for (int i = 0; i < menu->nitems; ++i, y += step)
	{
		const char *title, *what;
		char value[24];

		words(menu->items[i], &title, &what, value, sizeof(value));
		Page_DrawRow(menu, i, x, y, width, unit, title, what, value);
	}
	if (menu->statusbar)
	{
		Menu_DrawStatusBar(menu->statusbar);
	}
}

/*
 * GAMES THAT ANSWER
 */

#define MAX_PLAY_GAMES 8
#define MAX_PLAY_NAMES 8
#define PLAY_BOOK_ENTRIES 16
#define PLAY_SEARCH_TIME 3000
#define PLAY_UNKNOWN -1

/* The match for someone alone: over in ten minutes at most. */
#define BOT_MATCH_BOTS 5
#define BOT_MATCH_KILLS 20
#define BOT_MATCH_MINUTES 10

/* Also the order of preference between games that are otherwise equal. */
typedef enum { GAME_ON_NETWORK, GAME_IN_BOOK } game_source_t;

typedef struct
{
	netadr_t adr, other;    /* One server may answer over IPv4 and IPv6. */
	qboolean has_other;
	game_source_t source;
	qboolean last;          /* This computer played there last. */
	int missed;             /* Questions since the last answer. */

	/* Everything below comes from the answer. */
	qboolean talks;         /* Says who is on. Older servers do not. */
	qboolean password, other_version;
	unsigned int sid;
	int people, bots, free; /* PLAY_UNKNOWN if the server does not say. */
	int keep;               /* Days until the server forgets a player, 0 = never. */
	int best, seconds;      /* The best round there, 0 without one. */
	char by[PLAYER_NAME_SIZE];
	int named;
	char name[32], map[32];
	char names[MAX_PLAY_NAMES][PLAYER_NAME_SIZE];
} play_game_t;

static struct
{
	play_game_t games[MAX_PLAY_GAMES];
	int count;

	int started, next, ticked, round;
	qboolean asking, lost;

	netadr_t shown;         /* The choice stays until it has a reason to move. */
	qboolean has_shown;
	play_game_t drawn;      /* What a press on PLAY means: the last frame. */
	qboolean has_drawn;
	play_game_t target;

	/* Address book entries. Host names wait for a page that may block. */
	char book_text[PLAY_BOOK_ENTRIES][64];
	netadr_t book[PLAY_BOOK_ENTRIES];
	qboolean book_known[PLAY_BOOK_ENTRIES];
} play;

/* Everything in an answer is somebody else's text. */
static void
Play_Clean(char *out, size_t size, const char *in, size_t length)
{
	size_t count = 0;

	for (size_t i = 0; i < length && in[i] && count + 1 < size; ++i)
	{
		unsigned char ch = in[i];

		if (ch < ' ' || ch > '~' || ch == '\\' || ch == '"' || (ch == ' ' && !count))
		{
			continue;
		}
		out[count++] = ch;
	}
	while (count && out[count - 1] == ' ')
	{
		--count;
	}
	out[count] = '\0';
}

static int
Play_Number(const char *info, const char *key, int max)
{
	const char *value = Info_ValueForKey(info, key);
	size_t length = strlen(value);

	if (!length || length > 9 || strspn(value, "0123456789") != length || atoi(value) > max)
	{
		return PLAY_UNKNOWN;
	}
	return atoi(value);
}

/* The first line is "name map used/most" with free spaces, written for the
 * eye. Take it apart from the right: only the name may contain blanks. */
static void
Play_ParseLine(play_game_t *game, const char *line, size_t length)
{
	static const char wrong[] = ": wrong version";
	char text[128], *cut;

	Play_Clean(text, sizeof(text), line, length);
	length = strlen(text);
	if (length >= sizeof(wrong) - 1 && !strcmp(text + length - (sizeof(wrong) - 1), wrong))
	{
		game->other_version = true;
		text[length - (sizeof(wrong) - 1)] = '\0';
	}
	else if ((cut = strrchr(text, '/')) != NULL)
	{
		const char *most = cut + 1 + strspn(cut + 1, " ");
		char *used = cut;
		size_t digits = strspn(most, "0123456789");

		while (used > text && isdigit((unsigned char)used[-1]))
		{
			--used;
		}
		if (digits && digits <= 3 && !most[digits] && used < cut && cut - used <= 3)
		{
			game->free = Q_max(0, atoi(most) - atoi(used));
			while (used > text && used[-1] == ' ')
			{
				--used;
			}
			*used = '\0';
			if ((cut = strrchr(text, ' ')) != NULL)
			{
				Play_Clean(game->map, sizeof(game->map), cut, strlen(cut));
				*cut = '\0';
			}
		}
	}
	Play_Clean(game->name, sizeof(game->name), text, strlen(text));
}

static qboolean
Play_ParseReply(const char *reply, play_game_t *game)
{
	char info[MAX_INFO_STRING];
	size_t length = strcspn(reply, "\n");

	memset(game, 0, sizeof(*game));
	game->people = game->bots = game->free = PLAY_UNKNOWN;
	Play_ParseLine(game, reply, length);
	if (!game->name[0])
	{
		Q_strlcpy(game->name, "NO NAME", sizeof(game->name));
	}
	if (game->other_version || !reply[length])
	{
		return true;
	}

	reply += length + 1;
	length = strcspn(reply, "\n");
	if (*reply != '\\' || length >= sizeof(info))
	{
		return true;
	}
	memcpy(info, reply, length);
	info[length] = '\0';
	int people = Play_Number(info, "people", MAX_CLIENTS);
	int bots = Play_Number(info, "bots", MAX_CLIENTS);
	int places = Play_Number(info, "free", MAX_CLIENTS);
	if (Play_Number(info, "pp", 999) < 1 || people < 0 || bots < 0 || places < 0)
	{
		return true;
	}
	game->talks = true;
	game->people = people;
	game->bots = bots;
	game->free = places;
	game->keep = Q_max(0, Play_Number(info, "keep", 99999));
	game->best = Q_max(0, Play_Number(info, "best", 99999));
	game->seconds = Q_max(0, Play_Number(info, "time", 359999));
	const char *by = Info_ValueForKey(info, "by");
	Play_Clean(game->by, sizeof(game->by), by, strlen(by));
	if (!game->by[0])
	{
		game->best = 0;
	}
	game->password = Play_Number(info, "pw", 1) == 1;
	const char *sid = Info_ValueForKey(info, "sid");
	if (strlen(sid) == 8 && strspn(sid, "0123456789abcdef") == 8)
	{
		game->sid = (unsigned int)strtoul(sid, NULL, 16);
	}
	const char *map = Info_ValueForKey(info, "map");
	if (*map)
	{
		Play_Clean(game->map, sizeof(game->map), map, strlen(map));
	}
	while (reply[length] && game->named < Q_min(people, MAX_PLAY_NAMES))
	{
		reply += length + 1;
		length = strcspn(reply, "\n");
		Play_Clean(game->names[game->named], sizeof(game->names[0]), reply, length);
		if (game->names[game->named][0])
		{
			++game->named;
		}
	}
	return true;
}

/* A name server lookup can hang the game, so tell apart what needs none. */
static qboolean
Play_NumericAddress(const char *text, netadr_t *adr)
{
	char copy[64];
	const char *host = copy;
	int dots = 0, colons = 0;

	if (strlen(text) >= sizeof(copy))
	{
		return false;
	}
	Q_strlcpy(copy, text, sizeof(copy));
	if (*copy == '[')
	{
		char *end = strchr(copy, ']');

		if (!end || (end[1] && (end[1] != ':' || !end[2] ||
			strspn(end + 2, "0123456789") != strlen(end + 2))))
		{
			return false;
		}
		*end = '\0';
		host = copy + 1;
	}
	for (const char *c = host; *c; ++c)
	{
		dots += *c == '.';
		colons += *c == ':';
	}
	if (*copy != '[' || !colons)
	{
		/* Four decimal parts, with a port only outside brackets. */
		if (dots != 3 || colons > (*copy != '[') || strspn(host, "0123456789.:") != strlen(host))
		{
			return false;
		}
	}
	else if (colons < 2 || strspn(host, "0123456789abcdefABCDEF:.%") != strlen(host))
	{
		return false;
	}
	memset(adr, 0, sizeof(*adr));
	if (!NET_StringToAdr(text, adr))
	{
		return false;
	}
	if (!adr->port)
	{
		adr->port = BigShort(PORT_SERVER);
	}
	return true;
}

static void
Play_Ask(netadr_t adr)
{
	/* "pp1" asks for the people too. Older servers read only the number. */
	Netchan_OutOfBandPrint(NS_CLIENT, adr, "info %i pp1", PROTOCOL_VERSION);
}

static void
Play_AskLastServer(void)
{
	netadr_t adr;

	if (Play_NumericAddress(Cvar_VariableString("cl_last_server"), &adr))
	{
		Play_Ask(adr);
	}
}

static void
Play_AskNetwork(void)
{
	netadr_t adr;

	memset(&adr, 0, sizeof(adr));
	adr.port = BigShort(PORT_SERVER);
	if (!Cvar_Get("noudp", "0", CVAR_NOSET)->value)
	{
		adr.type = NA_BROADCAST;
		Play_Ask(adr);
		adr.type = NA_MULTICAST6;
		Play_Ask(adr);
	}
	if (!Cvar_Get("noipx", "0", CVAR_NOSET)->value)
	{
		adr.type = NA_BROADCAST_IPX;
		Play_Ask(adr);
	}
}

static void
Play_AskAddressBook(void)
{
	for (int i = 0; i < PLAY_BOOK_ENTRIES; ++i)
	{
		const char *text = Cvar_VariableString(va("adr%i", i));

		if (strcmp(text, play.book_text[i]))
		{
			play.book_known[i] = Play_NumericAddress(text, &play.book[i]);
			Q_strlcpy(play.book_text[i], play.book_known[i] ? text : "", sizeof(play.book_text[i]));
		}
		if (play.book_known[i])
		{
			Play_Ask(play.book[i]);
		}
	}
}

/* Host names in the address book. This may block, so only the page that
 * lists the games does it, and only once for each name. */
static void
Play_LookUpAddressBook(void)
{
	for (int i = 0; i < PLAY_BOOK_ENTRIES; ++i)
	{
		const char *text = Cvar_VariableString(va("adr%i", i));

		if (!*text || strlen(text) >= sizeof(play.book_text[i]) || !strcmp(text, play.book_text[i]))
		{
			continue;
		}
		Q_strlcpy(play.book_text[i], text, sizeof(play.book_text[i]));
		memset(&play.book[i], 0, sizeof(play.book[i]));
		play.book_known[i] = NET_StringToAdr(play.book_text[i], &play.book[i]);
		if (play.book_known[i])
		{
			if (!play.book[i].port)
			{
				play.book[i].port = BigShort(PORT_SERVER);
			}
			Play_Ask(play.book[i]);
		}
	}
}

/* Everywhere a game may be. Another place is one more line here. */
static void (*const play_sources[])(void) = {
	Play_AskLastServer,
	Play_AskNetwork,
	Play_AskAddressBook,
};

static void
Play_Discard(int target, char *text)
{
}

void
M_AskForGames(void)
{
	char ignored[1024];

	NET_Config(true); /* allow remote */
	play.asking = true;
	/* Without a network every question fails. The page says it better than
	 * a console message each few seconds. */
	Com_BeginRedirect(1, ignored, sizeof(ignored), Play_Discard);
	for (int i = 0; i < ARRLEN(play_sources); ++i)
	{
		play_sources[i]();
	}
	Com_EndRedirect();
}

static void
Play_StartSearch(void)
{
	play.started = play.next = play.ticked = cls.realtime;
	play.round = 0;
	play.has_shown = play.has_drawn = false;
}

static int
Play_Searched(void)
{
	return cls.realtime - play.started;
}

/* Ask at once, after one and two seconds, then every five. */
static void
Play_Search(void)
{
	if (cls.realtime - play.ticked > 5000)
	{
		/* Back from another page or a match. What was heard is old. */
		play.count = 0;
		Play_StartSearch();
	}
	play.ticked = cls.realtime;
	if (Play_Searched() >= PLAY_SEARCH_TIME)
	{
		play.lost = false;
	}
	if (cls.realtime < play.next)
	{
		return;
	}
	for (int i = play.count - 1; i >= 0; --i)
	{
		if (++play.games[i].missed > 3)
		{
			memmove(&play.games[i], &play.games[i + 1], (--play.count - i) * sizeof(play.games[0]));
		}
	}
	M_AskForGames();
	play.next = cls.realtime + (++play.round < 3 ? 1000 : 5000);
}

/* The player's ID, and with it everything earned there, belongs to one
 * address. Keep the address that has one. */
static int
Play_AddressRank(netadr_t adr)
{
	return CL_KnowsPlayerId(adr) ? 0 : adr.type == NA_IP ? 1 : 2;
}

static qboolean
Play_HasAddress(const play_game_t *game, netadr_t adr)
{
	return NET_CompareAdr(game->adr, adr) || (game->has_other && NET_CompareAdr(game->other, adr));
}

static qboolean
Play_SameServer(const play_game_t *a, const play_game_t *b)
{
	if (a->sid || b->sid)
	{
		return a->sid == b->sid;
	}
	/* Older servers have no ID. Two of them on one computer differ in port. */
	return a->adr.type != b->adr.type && a->adr.port == b->adr.port &&
		!strcmp(a->name, b->name) && !strcmp(a->map, b->map);
}

void
M_AddToServerList(netadr_t adr, char *info)
{
	play_game_t reply, *game = NULL;
	netadr_t last;

	if (!play.asking || cls.state != ca_disconnected || !Play_ParseReply(info, &reply))
	{
		return;
	}
	reply.adr = adr;
	for (int i = 0; i < play.count && !game; ++i)
	{
		if (Play_HasAddress(&play.games[i], adr))
		{
			game = &play.games[i];
		}
	}
	for (int i = 0; i < play.count && !game; ++i)
	{
		if (!play.games[i].has_other && Play_SameServer(&play.games[i], &reply))
		{
			game = &play.games[i];
			game->has_other = true;
			game->other = adr;
			if (Play_AddressRank(adr) < Play_AddressRank(game->adr))
			{
				game->other = game->adr;
				game->adr = adr;
			}
		}
	}
	if (!game)
	{
		if (play.count == MAX_PLAY_GAMES)
		{
			return;
		}
		game = &play.games[play.count++];
		game->adr = adr;
		game->has_other = false;
	}
	reply.adr = game->adr;
	reply.other = game->other;
	reply.has_other = game->has_other;
	for (int i = 0; i < PLAY_BOOK_ENTRIES; ++i)
	{
		if (play.book_known[i] && Play_HasAddress(&reply, play.book[i]))
		{
			reply.source = GAME_IN_BOOK;
		}
	}
	reply.last = Play_NumericAddress(Cvar_VariableString("cl_last_server"), &last) &&
		Play_HasAddress(&reply, last);
	if (reply.last && strcmp(reply.name, Cvar_VariableString("cl_last_server_name")))
	{
		Cvar_Set("cl_last_server_name", reply.name);
	}
	*game = reply;
}

static qboolean
Play_Company(const play_game_t *game)
{
	return game->people > 0 && game->free != 0 && !game->other_version;
}

static qboolean
Play_Better(const play_game_t *a, const play_game_t *b)
{
	if (a->other_version != b->other_version)
	{
		return b->other_version;
	}
	if (a->last != b->last)
	{
		/* Where we were last, unless the people are somewhere else tonight. */
		const play_game_t *last = a->last ? a : b, *other = a->last ? b : a;

		return a->last != (last->people == 0 && Play_Company(other));
	}
	if ((a->free == 0) != (b->free == 0))
	{
		return b->free == 0;
	}
	if (Q_max(a->people, 0) != Q_max(b->people, 0))
	{
		return a->people > b->people;
	}
	return a->source < b->source;
}

static int
Play_Choose(void)
{
	int best = -1, shown = -1;

	for (int i = 0; i < play.count; ++i)
	{
		if (best < 0 || Play_Better(&play.games[i], &play.games[best]))
		{
			best = i;
		}
		if (play.has_shown && Play_HasAddress(&play.games[i], play.shown))
		{
			shown = i;
		}
	}
	if (shown >= 0 && !play.games[shown].other_version &&
		!(play.games[shown].people == 0 && Play_Company(&play.games[best])))
	{
		best = shown;
	}
	else if (shown < 0 && best >= 0 && !play.games[best].last && Play_Searched() < 1000 &&
		*Cvar_VariableString("cl_last_server"))
	{
		return -1; /* The last server gets a moment to answer first. */
	}
	if (best >= 0)
	{
		play.shown = play.games[best].adr;
		play.has_shown = true;
	}
	return best;
}

/*
 * WORDS
 */

typedef struct
{
	char bright[64], tiny[64], hint[64];
	qboolean dim;
} play_words_t;

static qboolean
Play_Fit(char out[64], int columns, const char *format, ...)
{
	va_list args;

	va_start(args, format);
	int length = vsnprintf(out, 64, format, args);
	va_end(args);
	return length <= columns;
}

/* People only. Bots are never counted as somebody to play with. */
static void
Play_Who(const play_game_t *game, char out[64], int columns)
{
	const char (*names)[PLAYER_NAME_SIZE] = game->names;

	if (game->people == 0)
	{
		Play_Fit(out, columns, "NOBODY ON YET");
	}
	else if (!(game->people == 1 && game->named == 1 && Play_Fit(out, columns, "%s IS PLAYING", names[0])) &&
		!(game->people == 2 && game->named == 2 &&
			Play_Fit(out, columns, "%s AND %s ARE PLAYING", names[0], names[1])) &&
		!(game->people > 2 && game->named >= 2 &&
			Play_Fit(out, columns, "%s, %s AND %d MORE", names[0], names[1], game->people - 2)))
	{
		Play_Fit(out, columns, game->people == 1 ? "1 PERSON IS PLAYING" : "%d PEOPLE ARE PLAYING", game->people);
	}
}

static const char *
Play_Bots(const play_game_t *game)
{
	return game->bots > 0 ? va("%d BOT%s", game->bots, game->bots == 1 ? "" : "S") : "";
}

/* Shorten the server's name first, then drop the map. */
static void
Play_Place(const play_game_t *game, char out[64], int columns, const char *map, const char *extra)
{
	int rest = (*map ? (int)strlen(map) + 3 : 0) + (*extra ? (int)strlen(extra) + 3 : 0);
	int room = columns - rest;

	if (*map && room < Q_min(8, (int)strlen(game->name)))
	{
		Play_Place(game, out, columns, "", extra);
		return;
	}
	Play_Fit(out, columns, "%.*s%s%s%s%s", Q_max(room, 4), game->name,
		*map ? " - " : "", map, *extra ? " - " : "", extra);
}

static void
Play_GameWords(const play_game_t *game, play_words_t *words, int wide, int narrow)
{
	char bots[24];

	Q_strlcpy(words->hint, "JOIN THE GAME", sizeof(words->hint));
	Q_strlcpy(bots, Play_Bots(game), sizeof(bots));
	if (game->other_version)
	{
		Play_Fit(words->bright, wide, "%.*s HAS ANOTHER VERSION", Q_max(4, wide - 20), game->name);
		Play_Fit(words->tiny, narrow, "BOTH NEED THE SAME GAME VERSION");
		Play_Fit(words->hint, 21, "SEE WHAT YOU CAN DO");
		return;
	}
	if (!game->talks)
	{
		Play_Fit(words->bright, wide, "A GAME IS RUNNING");
		Play_Fit(words->tiny, narrow, "%.*s DOESN'T SAY WHO IS ON", Q_max(4, narrow - 22), game->name);
	}
	else if (game->people == 0)
	{
		if (!*bots || !Play_Fit(words->bright, wide, "NOBODY ON YET, JUST %s", bots))
		{
			Play_Fit(words->bright, wide, "NOBODY ON YET");
		}
		Play_Place(game, words->tiny, narrow, game->map, "");
		Play_Fit(words->hint, 21, *bots ? "PLAY WITH THE BOTS" : "BE THE FIRST");
	}
	else
	{
		Play_Who(game, words->bright, wide);
		Play_Place(game, words->tiny, narrow, game->map, bots);
		if (!(game->people == 1 && game->named == 1 && Play_Fit(words->hint, 21, "JOIN %s", game->names[0])) &&
			!(game->people == 2 && game->named == 2 &&
				Play_Fit(words->hint, 21, "JOIN %s AND %s", game->names[0], game->names[1])))
		{
			Play_Fit(words->hint, 21, "JOIN THE GAME");
		}
	}
	if (game->free == 0)
	{
		/* Who is on stays in the line above. PLAY tries until someone leaves. */
		if (game->people < 1)
		{
			Play_Fit(words->bright, wide, "FULL RIGHT NOW");
		}
		Play_Place(game, words->tiny, narrow, game->map, game->people < 1 ? "" : "FULL RIGHT NOW");
		Play_Fit(words->hint, 21, "WAIT FOR A PLACE");
	}
	if (game->password)
	{
		Play_Place(game, words->tiny, narrow, "", "ASKS FOR A PASSWORD");
	}
}

/* Nobody to join. PLAY leads to what one can play alone. */
static void
Play_AloneWords(play_words_t *words, int narrow)
{
	if (!M_IsGame(BASEDIRNAME))
	{
		Play_Fit(words->tiny, narrow, "STILL LOOKING...");
		return;
	}
	if (!Play_Fit(words->tiny, narrow, "PLAY THE CAMPAIGN OR AGAINST BOTS"))
	{
		Play_Fit(words->tiny, narrow, "CAMPAIGN OR BOTS");
	}
	Play_Fit(words->hint, 21, "CAMPAIGN OR BOTS");
}

/* "game" is NULL while none has answered. */
static void
Play_Words(const play_game_t *game, play_words_t *words, int wide, int narrow)
{
	const char *last = Cvar_VariableString("cl_last_server_name");

	memset(words, 0, sizeof(*words));
	Play_Fit(words->hint, 21, "SEE WHAT YOU CAN DO");
	if (play.lost)
	{
		Play_Fit(words->bright, wide, "CONNECTION LOST");
		Play_Fit(words->tiny, narrow, "LOOKING AGAIN...");
		Play_Fit(words->hint, 21, "JOIN THE GAME");
	}
	else if (game)
	{
		Play_GameWords(game, words, wide, narrow);
	}
	else if (Play_Searched() < PLAY_SEARCH_TIME)
	{
		Play_Fit(words->bright, wide, "LOOKING FOR GAMES...");
		Play_Fit(words->tiny, narrow, "YOU CAN PRESS PLAY ALREADY");
		Play_Fit(words->hint, 21, "JOIN THE FIRST FOUND");
		words->dim = true;
	}
	else if (*last)
	{
		Play_Fit(words->bright, wide, "%.*s ISN'T ANSWERING", Q_max(4, wide - 16), last);
		Play_AloneWords(words, narrow);
	}
	else
	{
		Play_Fit(words->bright, wide, "NO GAME FOUND YET");
		Play_AloneWords(words, narrow);
	}
}

/*
 * WHAT WE OWN THERE
 */

typedef struct
{
	qboolean valid;
	netadr_t adr;
	double saved;      /* time() of the last word from the server */
	char owned[128];   /* newest first, separated by commas, then "+n" */
	char next[48];
	int sprues, cost, own_best, best, seconds;
	char by[PLAYER_NAME_SIZE];
} play_progress_t;

static struct
{
	play_progress_t now;     /* on the server we are on */
	play_progress_t shown;   /* for the first screen, of the last server */
	qboolean tall;           /* The tile keeps room for it. */
	qboolean dirty, before;  /* not in the file yet; one existed when we came */
	int written;
	int arrival;             /* ms the lines of this visit have been seen, -1 = done */
	int arrival_time;
} progress = {.arrival = -1};

static qboolean
Progress_Number(const char *text, int max, int *value)
{
	size_t length = strlen(text);

	if (!length || length > 10 || strspn(text, "0123456789") != length || strtod(text, NULL) > max)
	{
		return false;
	}
	*value = atoi(text);
	return true;
}

/* The arguments of "pp_progress", from the server or from our own file. */
static qboolean
Progress_Parse(const char *const args[9], play_progress_t *out)
{
	play_progress_t p;
	int own_seconds;

	memset(&p, 0, sizeof(p));
	if (!Progress_Number(args[1], INT_MAX, &p.sprues) || !Progress_Number(args[3], 999999, &p.cost) ||
		!Progress_Number(args[4], 99999, &p.own_best) || !Progress_Number(args[5], 359999, &own_seconds) ||
		!Progress_Number(args[6], 99999, &p.best) || !Progress_Number(args[7], 359999, &p.seconds))
	{
		return false;
	}
	Play_Clean(p.owned, sizeof(p.owned), args[0], strlen(args[0]));
	Play_Clean(p.next, sizeof(p.next), args[2], strlen(args[2]));
	Play_Clean(p.by, sizeof(p.by), args[8], strlen(args[8]));
	if (!p.by[0])
	{
		p.best = 0;
	}
	p.valid = true;
	*out = p;
	return true;
}

void
M_SaveProgress(void)
{
	const play_progress_t *p = &progress.now;

	if (!progress.dirty)
	{
		return;
	}
	progress.dirty = false;
	progress.written = cls.realtime;
	CL_WriteProgress(p->adr, va("1 %.0f \"%s\" %d \"%s\" %d %d 0 %d %d \"%s\"\n", p->saved, p->owned,
		p->sprues, p->next, p->cost, p->own_best, p->best, p->seconds, p->by));
}

static qboolean
Progress_Load(netadr_t adr, play_progress_t *out)
{
	char text[512], words[11][128];
	const char *args[9];
	char *cursor = text, *end;
	double saved;

	memset(out, 0, sizeof(*out));
	if (!CL_ReadProgress(adr, text, sizeof(text)))
	{
		return false;
	}
	for (int i = 0; i < ARRLEN(words); ++i)
	{
		Q_strlcpy(words[i], cursor ? COM_Parse(&cursor) : "", sizeof(words[i]));
	}
	saved = strtod(words[1], &end);
	if (strcmp(words[0], "1") || *end || !(saved > 0 && saved < 1e11))
	{
		return false;
	}
	for (int i = 0; i < ARRLEN(args); ++i)
	{
		args[i] = words[i + 2];
	}
	if (!Progress_Parse(args, out))
	{
		return false;
	}
	out->adr = adr;
	out->saved = saved;
	return true;
}

static void
Play_Cmd_Progress(void)
{
	netadr_t adr = cls.netchan.remote_address;
	play_progress_t p, old;
	const char *args[9];

	if (cls.state < ca_connected || Cmd_Argc() != 10)
	{
		return;
	}
	for (int i = 0; i < ARRLEN(args); ++i)
	{
		args[i] = Cmd_Argv(i + 1);
	}
	if (!Progress_Parse(args, &p))
	{
		return;
	}
	p.adr = adr;
	p.saved = (double)time(NULL);
	if (!progress.now.valid || !NET_CompareAdr(progress.now.adr, adr))
	{
		progress.before = Progress_Load(adr, &old);
		progress.written = cls.realtime - 10000;
	}
	progress.now = p;
	if (adr.type == NA_IP || adr.type == NA_IP6)
	{
		progress.dirty = true;
	}
}

/* When the first screen opens. What it finds decides the height of the tile
 * for as long as the screen stays. */
static void
Progress_FirstScreen(void)
{
	netadr_t adr;

	memset(&progress.shown, 0, sizeof(progress.shown));
	progress.tall = Play_NumericAddress(Cvar_VariableString("cl_last_server"), &adr) &&
		Progress_Load(adr, &progress.shown);
}

/* "ITEM MAGNET, PARACHUTE, +3": as many of the newest as fit. */
static void
Progress_Owned(const play_progress_t *p, char out[64], int columns)
{
	const char *names[4];
	char list[128], tail[16];
	int count = 0, more = 0, total;

	Q_strlcpy(list, p->owned, sizeof(list));
	for (char *cursor = list; *cursor; )
	{
		char *comma = strchr(cursor, ',');

		if (comma)
		{
			*comma = '\0';
		}
		if (*cursor == '+')
		{
			more = Q_clamp(atoi(cursor + 1), 0, 999);
		}
		else if (*cursor && count < ARRLEN(names))
		{
			names[count++] = cursor;
		}
		if (!comma)
		{
			break;
		}
		cursor = comma + 1;
	}
	total = count + more;
	if (!total)
	{
		Play_Fit(out, columns, "NOTHING BOUGHT YET");
		return;
	}
	for (count = Q_min(count, 2); count > 0; --count)
	{
		tail[0] = '\0';
		if (total > count)
		{
			Com_sprintf(tail, sizeof(tail), ", +%d", total - count);
		}
		if (Play_Fit(out, columns, count > 1 ? "YOU HAVE %s, %s%s" : "YOU HAVE %s%s%s",
			names[0], count > 1 ? names[1] : "", tail))
		{
			return;
		}
	}
	Play_Fit(out, columns, total == 1 ? "YOU HAVE 1 ITEM" : "YOU HAVE %d ITEMS", total);
}

static void
Progress_Wallet(const play_progress_t *p, char out[64], int columns)
{
	if (!p->next[0])
	{
		Play_Fit(out, columns, p->owned[0] ? "YOU OWN EVERYTHING. %d SPRUES." : "%d SPRUES.", p->sprues);
	}
	else if (p->sprues >= p->cost)
	{
		if (!Play_Fit(out, columns, "%s IS READY TO BUY", p->next))
		{
			Play_Fit(out, columns, "%d SPRUES. TIME TO SHOP", p->sprues);
		}
	}
	else if (!Play_Fit(out, columns, "%d SPRUES. %s IS %d AWAY", p->sprues, p->next, p->cost - p->sprues))
	{
		Play_Fit(out, columns, "%s IS %d AWAY", p->next, p->cost - p->sprues);
	}
}

static void
Progress_ToBeat(char out[64], int columns, int best, int seconds, const char *by, qboolean compact)
{
	char when[16];

	out[0] = '\0';
	if (!best)
	{
		return;
	}
	Com_sprintf(when, sizeof(when), "%d:%02d", seconds / 60, seconds % 60);
	if (!Play_Fit(out, columns, compact ? "TO BEAT: %d KILLS IN %s, %s" : "TO BEAT: %d KILLS IN %s, BY %s",
			best, when, by) &&
		!Play_Fit(out, columns, "TO BEAT: %d KILLS, %s", best, by))
	{
		Play_Fit(out, columns, "TO BEAT: %d KILLS", best);
	}
}

/* Twice five seconds after the first spawn of a visit. NULL when there is
 * nothing to say, or something more important on the screen. */
const char *
M_ArrivalLine(void)
{
	static char line[64];
	const play_progress_t *p = &progress.now;
	const short *stats = cl.frame.playerstate.stats;
	int passed = cls.realtime - progress.arrival_time;
	qboolean returning = progress.before || p->owned[0] || p->own_best;

	progress.arrival_time = cls.realtime;
	if (progress.arrival < 0 || !p->valid || cls.key_dest != key_game || SS_IsSessionActive() ||
		stats[STAT_HEALTH] <= 0 || stats[STAT_SPECTATOR] || (stats[STAT_LAYOUTS] & (1 | 2 | /* scores, inventory */
			LAYOUT_DM_AWARDS | LAYOUT_QUARTERMASTER | LAYOUT_RESPAWN_SHOP)))
	{
		return NULL;
	}
	progress.arrival += Q_clamp(passed, 0, 200);
	if (progress.arrival < 5000 && !returning)
	{
		progress.arrival = 5000;
	}
	if (progress.arrival < 5000)
	{
		Progress_Wallet(p, line, 48);
		return line;
	}
	if (progress.arrival < 10000 && p->best)
	{
		Play_Fit(line, 48, "TO BEAT: %d KILLS, BY %s", p->best, p->by);
		return line;
	}
	progress.arrival = -1;
	return NULL;
}

/*
 * JOINING
 */

typedef enum { JOIN_LOOKING, JOIN_ASKING, JOIN_FULL, JOIN_REFUSED } join_phase_t;

static menuframework_s s_joining_menu;
static menuaction_s s_joining_action;
static join_phase_t join_phase;
static int join_since;
static char join_name[32], join_reason[128];

static void FindGame_Open(const char *reason);
static void Play_PromptPassword(void);

static void
Joining_Cancel(void *unused)
{
	if (cls.state >= ca_connecting)
	{
		CL_Disconnect(); /* Closes the menus. The first screen comes back. */
	}
	else
	{
		M_PopMenu();
	}
}

static const char *
Joining_Key(int key)
{
	if (Key_GetMenuKey(key) == K_ESCAPE)
	{
		Joining_Cancel(NULL);
		return NULL;
	}
	return Default_MenuKey(&s_joining_menu, key);
}

/* A message over the page behind it. */
static void
Popup_Draw(const char *text)
{
	float unit = Page_Unit(330, 190);
	int glyph = (int)(8 * unit), edge = Q_max(1, (int)unit);
	int width = Q_min((int)(320 * unit), viddef.width - 8);
	int inset = Q_min((int)(20 * unit), width / 16), inner = width - 2 * inset;
	char lines[8][80];
	int count = M_CompactWrapLines(text, lines, inner / glyph, 8);
	int height = (int)((36 + 13 * count) * unit);
	int x = (viddef.width - width) / 2, y = (viddef.height - height) / 2;

	/* Flushes the queued letters of the page, which would end up on top. */
	Draw_FadeScreen();
	Draw_Fill(x, y, width, height, PP_UI_EDGE);
	Draw_Fill(x + edge, y + edge, width - 2 * edge, height - 2 * edge, PP_UI_SURFACE);
	Draw_Fill(x + inset, y + (int)(12 * unit), (int)(24 * unit), edge, PP_UI_BRASS);
	for (int i = 0; i < count; ++i)
	{
		Page_Text(x + inset, y + (int)((21 + 13 * i) * unit), glyph, inner / glyph, lines[i], false);
	}
}

static void
Joining_Draw(void)
{
	float unit = Page_Unit(330, 190);
	int glyph = (int)(8 * unit), edge = Q_max(1, (int)unit);
	int width = Q_min((int)(320 * unit), viddef.width - 8);
	int inset = Q_min((int)(20 * unit), width / 16), inner = width - 2 * inset;
	char text[192], lines[4][80];
	int count, height, x, y;

	switch (join_phase)
	{
		case JOIN_LOOKING:
			Q_strlcpy(text, "LOOKING FOR GAMES...", sizeof(text));
			break;
		case JOIN_ASKING:
			Com_sprintf(text, sizeof(text), cls.state > ca_connecting || cls.realtime - join_since < 6000 ? "JOINING %s..." :
				"%s ISN'T ANSWERING. STILL TRYING...", join_name);
			break;
		case JOIN_FULL:
			Q_strlcpy(text, "FULL RIGHT NOW. TRYING AGAIN...", sizeof(text));
			break;
		default:
			Com_sprintf(text, sizeof(text), "COULDN'T JOIN:\n%s", join_reason);
			break;
	}
	count = M_CompactWrapLines(text, lines, inner / glyph, join_phase == JOIN_REFUSED ? 3 : 2);
	/* The row stays in place when the text changes. */
	height = (int)(108 * unit);
	x = (viddef.width - width) / 2;
	y = (viddef.height - height) / 2;
	Draw_Fill(x, y, width, height, PP_UI_EDGE);
	Draw_Fill(x + edge, y + edge, width - 2 * edge, height - 2 * edge, PP_UI_SURFACE);
	x += inset;
	for (int i = 0; i < count; ++i)
	{
		Page_Text(x, y + (int)((16 + 13 * i) * unit), glyph, inner / glyph, lines[i], false);
	}
	Draw_Fill(x, y + (int)(58 * unit), inner, edge, PP_UI_BRASS);
	y += (int)(69 * unit);
	Page_Row(&s_joining_menu, 0, x, y, inner, (int)(24 * unit), 2 * edge);
	Page_Text(x + glyph, y + (int)(8 * unit), glyph, 8, s_joining_action.generic.name, false);
	Page_Text(x + inner - 2 * glyph, y + (int)(8 * unit), glyph, 1, ">", true);
}

qboolean
M_IsJoining(void)
{
	return cls.key_dest == key_menu && m_active.draw == Joining_Draw;
}

static void
Joining_Open(const char *name, join_phase_t phase)
{
	Play_Clean(join_name, sizeof(join_name), name, strlen(name));
	join_phase = phase;
	join_since = cls.realtime;
	memset(&s_joining_menu, 0, sizeof(s_joining_menu));
	s_joining_menu.title = "JOINING";
	s_joining_action.generic.type = MTYPE_ACTION;
	s_joining_action.generic.name = "CANCEL";
	s_joining_action.generic.callback = Joining_Cancel;
	Menu_AddItem(&s_joining_menu, &s_joining_action);
	s_joining_menu.draw = Joining_Draw;
	s_joining_menu.key = Joining_Key;
	if (m_active.draw != Joining_Draw)
	{
		M_PushMenu(&s_joining_menu);
	}
}

static void
Joining_Refused(const char *reason)
{
	join_phase = JOIN_REFUSED;
	Q_strlcpy(join_reason, reason, sizeof(join_reason));
	s_joining_action.generic.name = "BACK";
}

/* What a server says instead of letting us in. Returns true to stop asking. */
qboolean
M_JoinAnswer(const char *text)
{
	char line[128];

	if (!M_IsJoining())
	{
		return false;
	}
	for (;;)
	{
		size_t length = strcspn(text, "\n");

		Play_Clean(line, sizeof(line), text, length);
		if (line[0] || !text[length])
		{
			break;
		}
		text += length + 1;
	}
	if (!strcmp(line, "Server is full."))
	{
		join_phase = JOIN_FULL;
		return false;
	}
	if (!strcmp(line, "Bad challenge.") || !strcmp(line, "No challenge for address."))
	{
		return false; /* The next try brings a new one. */
	}
	if (!strncmp(line, "Password", 8))
	{
		Cvar_Set("password", ""); /* Ask again next time. */
	}
	Joining_Refused(line[0] ? line : "THE SERVER GAVE NO REASON");
	return true;
}

static void
Play_Connect(void)
{
	Cbuf_AddText(va("connect %s\n", NET_AdrToString(play.target.adr)));
	Joining_Open(play.target.name, JOIN_ASKING);
}

static void
Play_PasswordGiven(const char *value)
{
	Cvar_Set("password", value);
	Play_Connect();
}

static void
Play_JoinTarget(void)
{
	const char *password = Cvar_VariableString("password");

	if (play.target.password && (!*password || !strcmp(password, "none")))
	{
		Play_PromptPassword();
		return;
	}
	Play_Connect();
}

static void
Play_Go(void)
{
	netadr_t adr;

	if (play.has_drawn && !play.drawn.other_version)
	{
		play.target = play.drawn;
		Play_JoinTarget();
	}
	else if (play.lost && Play_NumericAddress(Cvar_VariableString("cl_last_server"), &adr))
	{
		memset(&play.target, 0, sizeof(play.target));
		play.target.adr = adr;
		Q_strlcpy(play.target.name, Cvar_VariableString("cl_last_server_name"), sizeof(play.target.name));
		Play_JoinTarget();
	}
	else if (!play.has_drawn && Play_Searched() < PLAY_SEARCH_TIME)
	{
		Joining_Open("", JOIN_LOOKING);
	}
	else
	{
		play_words_t words;

		Play_Words(play.has_drawn ? &play.drawn : NULL, &words, 48, 48);
		FindGame_Open(play.has_drawn || *Cvar_VariableString("cl_last_server") ? words.bright : "");
	}
}

static void
PlayFunc(void *unused)
{
	/* Without a game to join there are no others who call us anything. */
	if (!play.lost && (play.has_drawn ? play.drawn.other_version : Play_Searched() >= PLAY_SEARCH_TIME))
	{
		Play_Go();
		return;
	}
	NameCard_Ask(Play_Go);
}

static void
Joining_Frame(void)
{
	if (cls.state >= ca_connected)
	{
		if (join_phase == JOIN_FULL)
		{
			join_phase = JOIN_ASKING; /* A place opened up. */
		}
		/* Stay until there is a match to look at, not a console. */
		if (cls.state == ca_active && cl.refresh_prepped)
		{
			M_ForceMenuOff();
		}
	}
	else if (join_phase == JOIN_LOOKING)
	{
		int game;

		Play_Search();
		game = Play_Choose();
		if (game >= 0 && !play.games[game].other_version)
		{
			play.target = play.games[game];
			M_PopMenuSilent();
			Play_JoinTarget();
		}
		else if (cls.realtime - join_since >= PLAY_SEARCH_TIME)
		{
			M_PopMenuSilent();
			play.has_drawn = game >= 0;
			if (game >= 0)
			{
				play.drawn = play.games[game];
			}
			Play_StartSearch();
			play.started -= PLAY_SEARCH_TIME;
			Play_Go();
		}
	}
	else if (join_phase != JOIN_REFUSED && cls.state == ca_disconnected &&
		cls.realtime - join_since > 1000)
	{
		Joining_Refused("THIS ADDRESS DOES NOT WORK");
	}
}

/*
 * THE TILE
 */

/* In the units of the rows below it. */
static float
PlayTile_Height(qboolean compact, int spacing)
{
	if (compact)
	{
		return progress.tall ? 60 : 48;
	}
	return (progress.tall ? 4 : 2.2f) * spacing;
}

/* What we own is worth showing only for the server it is on, and only while
 * that server still remembers us. */
static qboolean
PlayTile_HasProgress(const play_game_t *game)
{
	const play_progress_t *p = &progress.shown;

	return progress.tall && p->valid && (!game || (Play_HasAddress(game, p->adr) &&
		!(game->keep && (double)time(NULL) - p->saved >= game->keep * 86400.0)));
}

static void
PlayTile_Draw(int x, int y, int width, int height, float scale, qboolean selected)
{
	int game = Play_Choose();
	int glyph = Q_max(1, (int)(8 * scale)), edge = Q_max(1, (int)(2 * scale));
	int line = Q_max(8, glyph * 5 / 6), tiny = Q_max(8, glyph * 2 / 3);
	int text = x + (int)(7 * scale), room = x + width - text - edge;
	qboolean compact = Menu_IsCompact();
	const play_progress_t *p = &progress.shown;
	play_words_t words;

	play.has_drawn = game >= 0;
	if (play.has_drawn)
	{
		play.drawn = play.games[game];
	}
	if (compact)
	{
		line = tiny = glyph;
	}
	Play_Words(play.has_drawn ? &play.drawn : NULL, &words, Q_min(room / line, 48), Q_min(room / tiny, 48));
	qboolean owns = PlayTile_HasProgress(play.has_drawn ? &play.drawn : NULL);
	if (compact && owns && play.has_drawn && play.drawn.people > 0 && play.drawn.free && play.drawn.bots > 0)
	{
		/* The line with the bots gives way to what we own. */
		char both[64];

		if (Play_Fit(both, Q_min(room / line, 48), "%s, AND %s", words.bright, Play_Bots(&play.drawn)))
		{
			Q_strlcpy(words.bright, both, sizeof(words.bright));
		}
	}

	Draw_Fill(x, y, width, height, selected ? PP_UI_FOCUS : PP_UI_ROW);
	if (selected)
	{
		Draw_Fill(x, y, edge, height, PP_UI_BRASS);
		Page_Text(x + width - 2 * glyph, y + (int)((compact ? 6 : 9) * scale), glyph, 1, ">", true);
	}
	Page_Text(text, y + (int)((compact ? 3 : 6) * scale), 2 * glyph, 4, "PLAY", false);
	Page_Text(text, y + (int)((compact ? 23 : 28) * scale), line, room / line, words.bright, true);
	if (!(compact && owns))
	{
		if (words.dim)
		{
			Draw_SetUIOpacity(0.6f);
		}
		Page_Text(text, y + (int)((compact ? 35 : 39) * scale), tiny, room / tiny, words.tiny, false);
		Draw_SetUIOpacity(1);
	}
	if (!owns)
	{
		return;
	}

	/* The answer is newer than what we were told on the last visit. */
	qboolean fresh = play.has_drawn && play.drawn.talks;
	int best = fresh ? play.drawn.best : p->best;
	char words_line[64];

	if (compact)
	{
		y += (int)(35 * scale);
	}
	else
	{
		Draw_Fill(text, y + (int)(49 * scale), room - (int)(7 * scale), Q_max(1, (int)(scale / 2)), PP_UI_BRASS);
		y += (int)(54 * scale);
		Progress_Owned(p, words_line, Q_min(room / line, 48));
		Page_Text(text, y, line, room / line, words_line, false);
		y += (int)(12 * scale);
	}
	Progress_Wallet(p, words_line, Q_min(room / line, 48));
	Page_Text(text, y, line, room / line, words_line, !compact);
	y += (int)(12 * scale);
	Progress_ToBeat(words_line, Q_min(room / line, 48), best, fresh ? play.drawn.seconds : p->seconds,
		fresh ? play.drawn.by : p->by, compact);
	Page_Text(text, y, line, room / line, words_line, false);
}

static const char *
PlayTile_Hint(void)
{
	static play_words_t words;

	Play_Words(play.has_drawn ? &play.drawn : NULL, &words, 48, 48);
	return words.hint;
}

static const char *
PlayTile_OtherGames(void)
{
	int others = play.count - 1;

	return others > 0 ? va("+%d GAME%s", others, others == 1 ? "" : "S") : NULL;
}

/*
 * FIND A GAME
 */

static menuframework_s s_find_menu;
static menuframework_s *pointer_menu; /* the page the mouse points into */
static menuaction_s s_find_games[MAX_PLAY_GAMES];
static menuaction_s s_find_campaign, s_find_bots; /* when there is nobody to join */
static menuaction_s s_find_again, s_find_book, s_find_start;
#ifdef PP_VR
static menuaction_s s_find_by_ip;
static void VR_JoinOpen(void *unused);
#endif
static netadr_t find_adr[MAX_PLAY_GAMES];
static char find_reason[64];
static int find_count, find_top, find_drawn;
static int find_offers; /* rows of what one can play alone, after the games */
static qboolean find_touched, find_saved;

static void M_StartGameHere(void *unused);

static play_game_t *
FindGame_ForRow(int row)
{
	for (int i = 0; row < find_count && i < play.count; ++i)
	{
		if (Play_HasAddress(&play.games[i], find_adr[row]))
		{
			return &play.games[i];
		}
	}
	return NULL;
}

static void
FindGame_Join(void *self)
{
	const play_game_t *game = FindGame_ForRow((int)((menuaction_s *)self - s_find_games));

	if (!game)
	{
		return;
	}
	if (game->other_version)
	{
		play_words_t words;

		Play_GameWords(game, &words, 48, 48);
		Q_strlcpy(find_reason, words.bright, sizeof(find_reason));
		return;
	}
	play.target = *game;
	NameCard_Ask(Play_JoinTarget);
}

static void
FindGame_Again(void *unused)
{
	play.count = 0;
	memset(play.book_text, 0, sizeof(play.book_text));
	memset(play.book_known, 0, sizeof(play.book_known));
	find_reason[0] = '\0';
	find_drawn = 0;
	find_touched = false;
	Play_StartSearch();
}

static void
FindGame_Book(void *unused)
{
	M_Menu_AddressBook_f();
}

static void
FindGame_Campaign(void *unused)
{
	if (find_saved)
	{
		Campaign_Continue(NULL);
	}
	else
	{
		M_Menu_Game_f();
	}
}

static void
FindGame_Bots(void *unused)
{
	NameCard_Ask(StartServer_PlayWithBots);
}

/* Once offered, the rows stay for as long as the page is open: a game that
 * answers late must not move away what someone is about to press. */
static qboolean
FindGame_Alone(void)
{
	if (find_offers || !M_IsGame(BASEDIRNAME) || Play_Searched() < PLAY_SEARCH_TIME)
	{
		return find_offers > 0;
	}
	for (int i = 0; i < play.count; ++i)
	{
		if (!play.games[i].other_version)
		{
			return false;
		}
	}
	find_saved = Campaign_FindSave();
	return true;
}

static void
FindGame_Add(menuaction_s *row, const char *name, void (*callback)(void *))
{
	row->generic.type = MTYPE_ACTION;
	row->generic.name = name;
	row->generic.callback = callback;
	Menu_AddItem(&s_find_menu, row);
}

/* Games come and go while the page is open. The focus stays on its game. */
static void
FindGame_Rows(void)
{
	const void *focus = Menu_ItemAtCursor(&s_find_menu);
	netadr_t adr = find_adr[Q_clamp(s_find_menu.cursor, 0, MAX_PLAY_GAMES - 1)];
	qboolean on_game = s_find_menu.cursor < find_count;
	int order[MAX_PLAY_GAMES];
	qboolean alone = FindGame_Alone();

	if (pointer_menu == &s_find_menu)
	{
		find_touched = true;
	}
	for (int i = 0; i < play.count; ++i)
	{
		int at = i;

		for (; at > 0 && Play_Better(&play.games[i], &play.games[order[at - 1]]); --at)
		{
			order[at] = order[at - 1];
		}
		order[at] = i;
	}
	s_find_menu.nitems = 0;
	find_count = play.count;
	for (int i = 0; i < find_count; ++i)
	{
		find_adr[i] = play.games[order[i]].adr;
		FindGame_Add(&s_find_games[i], play.games[order[i]].name, FindGame_Join);
	}
	find_offers = 0;
	if (alone)
	{
		FindGame_Add(&s_find_campaign, "CAMPAIGN", FindGame_Campaign);
		FindGame_Add(&s_find_bots, "BOTS", FindGame_Bots);
		find_offers = 2;
	}
	FindGame_Add(&s_find_again, "LOOK AGAIN", FindGame_Again);
	FindGame_Add(&s_find_book, "ADDRESS BOOK", FindGame_Book);
#ifdef PP_VR
	FindGame_Add(&s_find_by_ip, "JOIN BY IP", VR_JoinOpen);
#endif
	FindGame_Add(&s_find_start, "START A GAME HERE", M_StartGameHere);

	int cursor = find_touched ? find_count : 0;
	for (int i = 0; find_touched && i < s_find_menu.nitems; ++i)
	{
		if (on_game ? i < find_count && NET_CompareAdr(find_adr[i], adr) :
			i >= find_count && s_find_menu.items[i] == focus)
		{
			cursor = i;
		}
	}
	s_find_menu.cursor = cursor;
}

static void
FindGame_Frame(void)
{
	Play_Search();
	if (find_drawn == 2)
	{
		/* The page is on the screen, so a slow lookup looks like a search. */
		find_drawn = 3;
		Play_LookUpAddressBook();
	}
	FindGame_Rows();
}

static void
FindGame_DrawGame(const play_game_t *game, int x, int y, int width, float unit)
{
	int line = Q_max(8, (int)(20 * unit / 3)), tiny = Q_max(8, (int)(16 * unit / 3));
	int inset = (int)(9 * unit);
	int columns = (width - 2 * inset) / line;
	char who[64], right[24];

	if (game->other_version)
	{
		Draw_SetUIOpacity(0.5f);
	}
	Q_strlcpy(right, game->password ? "PASSWORD" : Play_Bots(game), sizeof(right));
	Page_Text(x + inset, y + (int)(7 * unit), line, columns - (int)strlen(right) - 1, game->name, false);
	Page_Text(x + width - inset - (int)strlen(right) * tiny, y + (int)(7 * unit), tiny, 12, right, false);

	columns = (width - 2 * inset) / tiny;
	if (game->other_version)
	{
		Play_Fit(who, columns, columns < 35 ? "NEEDS THE SAME VERSION" : "NEEDS THE SAME GAME VERSION AS YOURS");
	}
	else if (!game->talks)
	{
		Play_Fit(who, columns, "DOESN'T SAY WHO IS ON");
	}
	else if (game->free == 0 && game->people > 0)
	{
		char names[64];

		Play_Who(game, names, columns - 7);
		Play_Fit(who, columns, "%s - FULL", names);
	}
	else
	{
		Play_Who(game, who, columns);
	}
	Page_Text(x + inset, y + (int)(20 * unit), tiny, columns, who, !game->other_version);
	Draw_SetUIOpacity(1);
}

static void
FindGame_Draw(void)
{
	int buttons = s_find_menu.nitems - find_count - find_offers;
	/* The offers say what the longer text says to those who cannot have them. */
	int head_rows = find_reason[0] ? 46 : 30;
	int empty_rows = find_count ? 0 : !find_offers ? 32 : find_reason[0] ? 0 : 16;
	int fixed_rows = head_rows + empty_rows + 34 * find_offers + 6 + 22 * buttons;
	float unit = Page_Unit(336, Q_max(200, fixed_rows + (find_count ? 36 : 2)));
	int glyph = (int)(8 * unit), edge = Q_max(1, (int)unit), tiny = Q_max(8, (int)(16 * unit / 3));
	int width = Q_min((int)(320 * unit), viddef.width - 8);
	int x = Page_Left(width);
	int step = (int)(34 * unit), button = (int)(22 * unit);
	int head = (int)(head_rows * unit), empty = (int)(empty_rows * unit);
	int fixed = head + empty + (int)(6 * unit) + buttons * button + find_offers * step;
	int visible = Q_clamp((viddef.height - fixed) / step, 1, Q_max(1, find_count));
	int y = Q_max(2, (viddef.height - fixed - (find_count ? visible * step : 0)) / 2);

	++find_drawn;
	if (s_find_menu.cursor < find_count)
	{
		find_top = Q_clamp(find_top, s_find_menu.cursor - visible + 1, s_find_menu.cursor);
	}
	find_top = Q_clamp(find_top, 0, Q_max(0, find_count - visible));
	Page_Text(x, y, (int)(12 * unit), 11, "FIND A GAME", true);
	Draw_Fill(x, y + (int)(20 * unit), width, edge, PP_UI_BRASS);
	if (find_reason[0])
	{
		Page_Text(x, y + (int)(28 * unit), Q_max(8, (int)(20 * unit / 3)), width / glyph, find_reason, false);
	}
	if (find_count > visible)
	{
		const char *more = va("%d-%d OF %d", find_top + 1, find_top + visible, find_count);

		Page_Text(x + width - (int)strlen(more) * tiny, y + (int)(5 * unit), tiny, 16, more, false);
	}
	y += head;

	if (empty)
	{
		qboolean looking = Play_Searched() < PLAY_SEARCH_TIME;

		Page_Text(x, y, tiny, width / tiny, looking ? "LOOKING FOR GAMES..." :
			"NO GAME FOUND ON THIS NETWORK.", true);
		if (!looking && !find_offers)
		{
			char lines[2][80];
			int count = M_CompactWrapLines("SOMEONE HAS TO START ONE. YOU CAN DO IT HERE.",
				lines, width / tiny, 2);

			for (int i = 0; i < count; ++i)
			{
				Page_Text(x, y + (int)((9 + 9 * i) * unit), tiny, width / tiny, lines[i], false);
			}
		}
		y += empty;
	}
	for (int i = find_top; i < find_count && i < find_top + visible; ++i, y += step)
	{
		const play_game_t *game = FindGame_ForRow(i);

		Page_Row(&s_find_menu, i, x, y, width, step - 2 * edge, 2 * edge);
		if (game)
		{
			FindGame_DrawGame(game, x, y, width, unit);
		}
	}
	if (find_offers)
	{
		Page_DrawRow(&s_find_menu, find_count, x, y, width, unit,
			find_saved ? "CONTINUE THE CAMPAIGN" : "PLAY THE CAMPAIGN",
			find_saved ? Campaign_SaveTitle() : "TRAINING AND MISSIONS", "");
		Page_DrawRow(&s_find_menu, find_count + 1, x, y + step, width, unit, "PLAY AGAINST BOTS",
			va("%d BOTS, FIRST TO %d KILLS", BOT_MATCH_BOTS, BOT_MATCH_KILLS), "");
		y += find_offers * step;
	}
	y += (int)(6 * unit);
	for (int i = find_count + find_offers; i < s_find_menu.nitems; ++i, y += button)
	{
		const menucommon_s *item = s_find_menu.items[i];

		Page_Row(&s_find_menu, i, x, y, width, button - 2 * edge, 2 * edge);
		Page_Text(x + (int)(9 * unit), y + (int)(7 * unit), Q_max(8, (int)(20 * unit / 3)), 24, item->name, false);
	}
}

static const char *
FindGame_Key(int key)
{
	find_touched = true;
	return Default_MenuKey(&s_find_menu, key);
}

static void
FindGame_Open(const char *reason)
{
	Q_strlcpy(find_reason, reason, sizeof(find_reason));
	memset(&s_find_menu, 0, sizeof(s_find_menu));
	s_find_menu.title = "FIND A GAME";
	find_count = find_top = find_drawn = find_offers = 0;
	find_touched = false;
	if (cls.realtime - play.ticked > 5000)
	{
		play.count = 0;
		Play_StartSearch();
	}
	FindGame_Rows();
	s_find_menu.draw = FindGame_Draw;
	s_find_menu.key = FindGame_Key;
	M_PushMenu(&s_find_menu);
}

static void
M_Menu_JoinServer_f(void)
{
	FindGame_Open("");
}

/*
 * BETWEEN GAMES
 */

void
M_ConnectionLost(void)
{
	play.lost = cls.netchan.remote_address.type != NA_LOOPBACK;
}

/* The way back to the server we have just reached. */
static void
Play_RememberServer(void)
{
	netadr_t adr = cls.netchan.remote_address;
	char address[64];

	if (adr.type != NA_IP && adr.type != NA_IP6)
	{
		return;
	}
	Q_strlcpy(address, NET_AdrToString(adr), sizeof(address));
	if (NET_CompareAdr(play.target.adr, adr) && play.target.name[0])
	{
		Cvar_Set("cl_last_server_name", play.target.name);
	}
	else if (strcmp(address, Cvar_VariableString("cl_last_server")))
	{
		/* It has not told its name yet. It will on the first screen. */
		char name[32];

		Play_Clean(name, sizeof(name), cls.servername, strlen(cls.servername));
		Cvar_Set("cl_last_server_name", name);
	}
	Cvar_Set("cl_last_server", address);
}

/* A new campaign clears the old game away and waits before it loads. That
 * moment without a game is no reason to show the first screen. */
static int game_starting = -10000;

/* Once for each picture, before it is drawn. */
void
M_Frame(void)
{
	static connstate_t before;
	qboolean reached = cls.state == ca_active && before != ca_active;

	if (cls.state < ca_connected)
	{
		progress.now.valid = false;
		progress.arrival = 0; /* The next match is a new visit. */
	}
	else if (cls.realtime - progress.written >= 10000)
	{
		M_SaveProgress();
	}
	before = cls.state;
	if (reached && !cl.attractloop)
	{
		Play_RememberServer();
	}
	if (cls.disable_screen || cl.cinematictime > 0)
	{
		if (cl.cinematictime > 0 && M_IsJoining() && cls.state >= ca_connected)
		{
			M_ForceMenuOff();
		}
		return;
	}
	if (cls.key_dest == key_game && !Com_ServerState())
	{
		/* Without a game there is nothing to go back to. The last menu closed,
		 * the connection dropped or a game failed to start: show the first
		 * screen, not the bare console. The console key still opens that. */
		if (cls.state == ca_disconnected)
		{
			if (cls.realtime - game_starting > 2000)
			{
				M_Menu_Main_f();
			}
		}
		else if (cls.state == ca_connecting)
		{
			const char *name = cls.servername;
			netadr_t adr, last;

			if (Play_NumericAddress(name, &adr) &&
				Play_NumericAddress(Cvar_VariableString("cl_last_server"), &last) &&
				NET_CompareAdr(adr, last))
			{
				name = Cvar_VariableString("cl_last_server_name");
			}
			Joining_Open(name, JOIN_ASKING);
		}
	}
	if (cls.key_dest != key_menu)
	{
		return;
	}
	if (m_active.draw == Joining_Draw)
	{
		Joining_Frame();
	}
	else if (cls.state == ca_disconnected)
	{
		if (m_active.draw == FindGame_Draw)
		{
			FindGame_Frame();
		}
		else if (m_active.draw == M_Main_Draw)
		{
			Play_Search();
		}
	}
}
