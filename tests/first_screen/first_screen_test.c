/* The way into a match from the first screen, on the real menu code: the
 * player's name, Esc, the games that answer and the choice among them. */
#include "../../src/client/menu/menu.c"
#include <assert.h>

client_static_t cls;
client_state_t cl;
viddef_t viddef = {.width = 1920, .height = 1080};
qboolean keydown[K_LAST], japanese_confirm;
int num_cl_weaponmodels;
char cl_weaponmodels[MAX_CLIENTWEAPONMODELS][MAX_QPATH];

/* A few variables are enough. */
static struct { char name[32], text[256]; cvar_t var; } cvars[128];
static cvar_t *
Var(const char *name)
{
	for (int i = 0; i < ARRLEN(cvars); ++i)
	{
		if (!cvars[i].name[0])
		{
			Q_strlcpy(cvars[i].name, name, sizeof(cvars[i].name));
		}
		if (!strcmp(cvars[i].name, name))
		{
			cvars[i].var.name = cvars[i].name;
			cvars[i].var.string = cvars[i].text;
			cvars[i].var.value = strtod(cvars[i].text, NULL);
			return &cvars[i].var;
		}
	}
	abort();
}
cvar_t *Cvar_Set(const char *name, const char *value)
{
	cvar_t *var = Var(name);
	Q_strlcpy(var->string, value, sizeof(cvars[0].text));
	return Var(name);
}
cvar_t *Cvar_Get(const char *name, const char *value, int flags)
{
	return Var(name)->string[0] || !value ? Var(name) : Cvar_Set(name, value);
}
const char *Cvar_VariableString(const char *name) { return Var(name)->string; }
float Cvar_VariableValue(const char *name) { return Var(name)->value; }

static char command[256];
void Cbuf_AddText(char *text) { Q_strlcpy(command, text, sizeof(command)); }
void Com_Printf(const char *format, ...) {}
void Com_DPrintf(const char *format, ...) {}
static int server_state;
int Com_ServerState(void) { return server_state; }
float SCR_GetMenuScale(void) { return Q_max(1, Q_min(viddef.width / 640, viddef.height / 240)); }
void Draw_Fill(int x, int y, int w, int h, int color)
{
	assert(x >= 0 && y >= 0 && w >= 0 && h >= 0 && x + w <= viddef.width && y + h <= viddef.height);
}
static char drawn[8192];
void DrawStringScaled(int x, int y, const char *s, float factor)
{
	assert(factor >= 1 && x >= 0 && y >= 0 && x + strlen(s) * (int)(8 * factor) <= viddef.width);
	assert(y + (int)(8 * factor) <= viddef.height);
	Q_strlcat(drawn, s, sizeof(drawn));
	Q_strlcat(drawn, "|", sizeof(drawn));
}
void DrawAltStringScaled(int x, int y, const char *s, float factor) { DrawStringScaled(x, y, s, factor); }
void SCR_DirtyScreen(void) {}
void Draw_FadeScreen(void) {}
void Draw_SetUIOpacity(float opacity) {}
void Draw_GetPicSize(int *w, int *h, const char *name) { *w = *h = 0; }
void Draw_CharScaled(int x, int y, int num, float scale) {}
int Sys_Milliseconds(void) { return cls.realtime; }
void S_StartLocalSound(char *s) {}
void Key_MarkAllUp(void) {}
int Key_GetEventGamepadIndex(void) { return -1; }
qboolean IN_NumpadIsOn(void) { return false; }
void OGG_PlayMenuMusic(void) {}
int OGG_Status(void) { return STOP; }
qboolean SS_IsLobbyActive(void) { return false; }
qboolean SS_IsSessionActive(void) { return false; }
static int configs_written;
void CL_WriteConfiguration(void) { ++configs_written; }

/* Addresses are "10.1.1.<n>:<port>" here, or "[fe80::<n>]:<port>". */
static int lookups, questions;
static netadr_t asked[64];
void Netchan_OutOfBandPrint(int net_socket, netadr_t adr, char *format, ...)
{
	assert(!strcmp(format, "info %i pp1"));
	asked[questions++ % 64] = adr;
}
void NET_Config(qboolean multiplayer) { assert(multiplayer); }
void Com_BeginRedirect(int target, char *buffer, int size, void (*flush)(int, char *)) {}
void Com_EndRedirect(void) {}
qboolean NET_StringToAdr(const char *s, netadr_t *a)
{
	int n, port = 0;

	++lookups;
	memset(a, 0, sizeof(*a));
	if (sscanf(s, "10.1.1.%d:%d", &n, &port) >= 1) { a->type = NA_IP; }
	else if (sscanf(s, "[fe80::%d]:%d", &n, &port) >= 1) { a->type = NA_IP6; }
	else if (!strcmp(s, "toys.example")) { a->type = NA_IP; n = 77; }
	else { return false; }
	a->ip[3] = n;
	a->port = BigShort(port);
	return true;
}
char *NET_AdrToString(netadr_t a)
{
	static char text[64];
	Com_sprintf(text, sizeof(text), a.type == NA_IP ? "10.1.1.%d:%d" : "[fe80::%d]:%d",
		a.ip[3], (unsigned short)BigShort(a.port));
	return text;
}
qboolean NET_CompareAdr(netadr_t a, netadr_t b)
{
	return a.type == b.type && a.ip[3] == b.ip[3] && a.port == b.port;
}
static netadr_t known_id;
static char noted[1024];
static int writes;
qboolean CL_ReadProgress(netadr_t adr, char *text, int size)
{
	Q_strlcpy(text, adr.ip[3] == 1 ? noted : "", size);
	return *text != 0;
}
void CL_WriteProgress(netadr_t adr, const char *text)
{
	assert(adr.ip[3] == 1);
	++writes;
	Q_strlcpy(noted, text, sizeof(noted));
}
static const char *arguments[12];
static int argument_count;
int Cmd_Argc(void) { return argument_count; }
char *Cmd_Argv(int arg) { return (char *)(arg < argument_count ? arguments[arg] : ""); }
qboolean CL_KnowsPlayerId(netadr_t adr) { return NET_CompareAdr(adr, known_id); }
void CL_Disconnect(void) { cls.state = ca_disconnected; M_ForceMenuOff(); }

/* What a match with bots needs from the rest of the game. */
cvar_t *Cvar_ForceSet(const char *name, char *value) { return Cvar_Set(name, value); }
void Cvar_SetValue(const char *name, float value) { Cvar_Set(name, va("%g", value)); }
static ss_transport_t transport;
void SS_SetTransport(ss_transport_t wanted) { transport = wanted; }
ss_transport_t SS_GetTransport(void) { return transport; }
static int player_limit = 256, bot_limit = 16;
int SV_HostPlayerLimit(void) { return player_limit; }
int SV_HostBotLimit(void) { return bot_limit; }
static const char *installed;
int FS_LoadFile(const char *name, void **buffer) { return strstr(installed, name) ? 1 : -1; }
const char *FS_Gamedir(void) { return "/nowhere"; }
qboolean R_EndWorldRenderpass(void) { return true; }
void R_EndFrame(void) {}
char **FS_ListMods(int *count) { static char *mods[] = {"baseq2"}; *count = 1; return mods; }
void SV_Shutdown(char *finalmsg, qboolean reconnect) { abort(); /* nothing runs here */ }
static const char *saved_slot, *saved_comment;
qboolean SV_NewestSoloSave(char *slot, size_t slot_size, char *title, size_t title_size)
{
	if (!saved_slot)
	{
		return false;
	}
	Q_strlcpy(slot, saved_slot, slot_size);
	Q_strlcpy(title, saved_comment, title_size);
	return true;
}

static const char *account_full, *account_login;
qboolean
Sys_RandomBytes(void *buffer, size_t size)
{
	unsigned int number = 5 * 90 + 32;

	assert(size == sizeof(number));
	memcpy(buffer, &number, size);
	return true;
}

qboolean Sys_GetUserName(username_t kind, char *name, size_t size)
{
	const char *text = kind == USERNAME_FULL ? account_full : account_login;
	Q_strlcpy(name, text ? text : "", size);
	return text != NULL;
}

static void
Expect(const char *account, const char *name)
{
	char out[PLAYER_NAME_SIZE];
	qboolean found = PlayerName_FromAccount(account, out);
	if (found != (name != NULL) || (found && strcmp(out, name)))
	{
		fprintf(stderr, "account '%s': %s\n", account, found ? out : "nothing");
		abort();
	}
}

static int next_calls;
static void Next(void) { ++next_calls; }

static void
NameTest(void)
{
	Expect("mia", "Mia");
	Expect("Mia Berg", "Mia");
	Expect("  theo.k", "Theo");
	Expect("O'Neil Jones", "ONeil");
	Expect("abcdefghijklmnopqrst", "Abcdefghijklmno");
	Expect("jo", "Jo");
	Expect("max2", "Max2");
	Expect("j", NULL);
	Expect("", NULL);
	Expect("   ", NULL);
	Expect("4711", NULL);
	Expect("User", NULL);
	Expect("user2", NULL);
	Expect("ADMINISTRATOR", NULL);
	Expect("guest account", NULL);
	Expect("test", NULL);
	Expect("Testa", "Testa");
	Expect("J\xc3\xbcrgen", NULL);
	Expect("\";quit\n", "Quit");

	/* A full name that says nothing leaves the login. Neither: a recruit. */
	account_full = "Family";
	account_login = "\xe5\xbc\xa0";
	Cvar_Set("name", "Platoon");
	assert(!M_PlayerNameChosen());
	/* The number is the system's choice. The game's own would be the same on every computer. */
	assert(!strcmp(PlayerName_Proposal(), "Recruit 42"));

	/* No account name leaves this computer before the player agrees. */
	M_NameForServer();
	assert(PlayerName_IsRecruit(Cvar_VariableString("name")) && !M_PlayerNameChosen());
	char recruit[PLAYER_NAME_SIZE];
	Q_strlcpy(recruit, Cvar_VariableString("name"), sizeof(recruit));
	M_NameForServer();
	assert(!strcmp(recruit, Cvar_VariableString("name")));

	account_login = "mia";
	assert(!strcmp(PlayerName_Proposal(), "Mia") && !strcmp(PlayerName_Shown(), "Mia"));
	assert(!strcmp(Cvar_VariableString("name"), recruit));

	/* The card: Esc saves nothing, Enter takes the proposal. */
	cls.state = ca_disconnected;
	M_Menu_Main_f();
	NameCard_Ask(Next);
	drawn[0] = 0;
	M_Draw();
	assert(strstr(drawn, "PLAY AS Mia|") && strstr(drawn, "NAME|Mia|"));
	M_Keydown(K_ESCAPE);
	assert(m_active.draw == M_Main_Draw && !next_calls && !M_PlayerNameChosen());
	NameCard_Ask(Next);
	M_Keydown(K_ENTER);
	assert(next_calls == 1 && configs_written == 1 && M_PlayerNameChosen());
	assert(!strcmp(Cvar_VariableString("name"), "Mia") && m_active.draw == M_Main_Draw);
	NameCard_Ask(Next); /* never again */
	assert(next_calls == 2 && m_active.draw == M_Main_Draw);

	/* Typing replaces the proposal; an empty field brings it back. */
	Cvar_Set("name", "unnamed");
	Cvar_Set("name_chosen", "0");
	NameCard_Ask(Next);
	for (const char *key = "z\\\";$%oe 1234567890123"; *key; ++key)
	{
		M_Keydown(*key);
	}
	M_Draw();
	M_Keydown(K_ENTER);
	assert(!strcmp(Cvar_VariableString("name"), "zoe 12345678901"));
	Cvar_Set("name", "unnamed");
	Cvar_Set("name_chosen", "0");
	NameCard_Ask(Next);
	M_Keydown('x');
	M_Keydown(K_BACKSPACE);
	drawn[0] = 0;
	M_Draw();
	assert(strstr(drawn, "PLAY AS Mia|"));
	M_Keydown(K_UPARROW);
	M_Keydown(K_ENTER);
	assert(!strcmp(Cvar_VariableString("name"), "Mia"));

	/* Someone who set a name long ago is not asked. */
	Cvar_Set("name_chosen", "0");
	Cvar_Set("name", "Old Timer");
	assert(M_PlayerNameChosen());
	M_NameForServer();
	assert(!strcmp(Cvar_VariableString("name"), "Old Timer"));
	M_ForceMenuOff();
	puts("The name is proposed, asked once and never sent unasked");
}

static void
EscapeTest(void)
{
	int keys[] = {K_ESCAPE, K_BTN_EAST, K_MOUSE2};

	for (int i = 0; i < ARRLEN(keys); ++i)
	{
		M_ForceMenuOff();
		M_Frame();
		assert(cls.key_dest == key_menu && m_active.draw == M_Main_Draw && s_main.cursor == 0);
		M_Draw();
		for (int press = 0; press < 4; ++press)
		{
			M_Keydown(keys[i]);
			M_Frame();
			assert(cls.key_dest == key_menu && m_active.draw == M_Main_Draw && m_menudepth == 1);
			assert(!strcmp(((menucommon_s *)Menu_ItemAtCursor(&s_main))->name, "Quit"));
		}
	}
	/* Closing the last page lands here too, and so does a dropped game. */
	M_PopMenu();
	assert(m_menudepth == 0 && cls.key_dest == key_game);
	M_Frame();
	assert(m_active.draw == M_Main_Draw);
	ResumeGameFunc(NULL); /* ends, and does not reopen by itself */
	assert(m_menudepth == 0);

	/* Never over the console, a match, a local game that starts or a film. */
	cls.key_dest = key_console;
	M_Frame();
	assert(cls.key_dest == key_console);
	cls.key_dest = key_game;
	server_state = 1;
	M_Frame();
	assert(cls.key_dest == key_game);
	server_state = 0;
	cl.cinematictime = 1;
	M_Frame();
	assert(cls.key_dest == key_game);
	cl.cinematictime = 0;
	cls.state = ca_active;
	M_Frame();
	assert(cls.key_dest == key_game);

	/* In a match Esc still closes the menu. */
	M_Menu_Main_f();
	assert(!strcmp(s_main.items[0] ? ((menucommon_s *)s_main.items[0])->name : "", "Resume mission"));
	M_Keydown(K_ESCAPE);
	assert(cls.key_dest == key_game && m_menudepth == 0);
	cls.state = ca_disconnected;
	/* A message is a box of its own, no pattern of frame characters. */
	drawn[0] = 0;
	Popup_Draw("This slot is reserved for\nquicksaving, so please select\nanother one.");
	assert(!strcmp(drawn, "This slot is reserved for|quicksaving, so please select|another one.|"));
	puts("Esc on the first screen stays on the first screen");
}

static netadr_t
Address(const char *text)
{
	netadr_t adr;
	assert(NET_StringToAdr(text, &adr));
	return adr;
}

static void
Answer(const char *from, const char *text)
{
	char copy[2048];
	Q_strlcpy(copy, text, sizeof(copy));
	M_AddToServerList(Address(from), copy);
}

static void
People(const char *from, unsigned int sid, const char *name, int people, int places)
{
	static const char *names[] = {"Theo", "Nora", "Finn", "Mia"};
	char text[1024];

	Com_sprintf(text, sizeof(text), "%16s %8s %2i/%2i\n"
		"\\pp\\1\\sid\\%08x\\people\\%d\\bots\\6\\free\\%d\\pw\\0\\keep\\0\\map\\Kitchen\n",
		name, "pp_k", people, 12, sid, people, places);
	for (int i = 0; i < people && i < 4; ++i)
	{
		Q_strlcat(text, names[i], sizeof(text));
		Q_strlcat(text, "\n", sizeof(text));
	}
	Answer(from, text);
}

static void
Fresh(const char *last)
{
	M_ForceMenuOff();
	cls.state = ca_disconnected;
	Cvar_Set("name_chosen", "1");
	Cvar_Set("cl_last_server", last);
	Cvar_Set("cl_last_server_name", *last ? "Treehouse" : "");
	memset(&play, 0, sizeof(play));
	memset(&known_id, 0, sizeof(known_id));
	cls.realtime += 10000;
	command[0] = 0;
	M_Frame();
}

static const char *
Screen(void)
{
	drawn[0] = 0;
	M_Draw();
	return drawn;
}

static void
Wait(int time)
{
	for (int end = cls.realtime + time; cls.realtime < end; )
	{
		cls.realtime += 100;
		M_Frame();
	}
}

static void
Expect_Reply(const char *text, const char *name, const char *map, int people, int places)
{
	play_game_t game;

	assert(Play_ParseReply(text, &game));
	if (strcmp(game.name, name) || strcmp(game.map, map) || game.people != people || game.free != places)
	{
		fprintf(stderr, "'%s': '%s' '%s' %d %d\n", text, game.name, game.map, game.people, game.free);
		abort();
	}
}

static void
ReplyTest(void)
{
	play_game_t game;

	/* What servers have always sent. */
	Expect_Reply("       Treehouse     pp_k  3/12\n", "Treehouse", "pp_k", PLAY_UNKNOWN, 9);
	Expect_Reply("   The Tree House pp_toy_room 12/12\n", "The Tree House", "pp_toy_room", PLAY_UNKNOWN, 0);
	Expect_Reply("A very long name of a server that says a lot pp_toy_room  3/1", "A very long name of a server th",
		"pp_toy_room", PLAY_UNKNOWN, 0);
	Expect_Reply("A very long name of a server that says a lot of things at once ", "A very long name of a server th",
		"", PLAY_UNKNOWN, PLAY_UNKNOWN);
	Expect_Reply("either/or", "either/or", "", PLAY_UNKNOWN, PLAY_UNKNOWN);
	Expect_Reply("", "NO NAME", "", PLAY_UNKNOWN, PLAY_UNKNOWN);
	Expect_Reply("\n\n\n", "NO NAME", "", PLAY_UNKNOWN, PLAY_UNKNOWN);
	assert(Play_ParseReply("Treehouse: wrong version\n", &game) && game.other_version);
	assert(!strcmp(game.name, "Treehouse"));

	/* What they send when asked for more, and what they must not. */
#define LINE "Treehouse pp_k 3/12\n"
	Expect_Reply(LINE "\\pp\\1\\people\\2\\bots\\1\\free\\9\\map\\Kitchen\\future\\x\nTheo\nNora\n",
		"Treehouse", "Kitchen", 2, 9);
	const char *bad[] = {
		LINE "\\pp\\1\\people\\-1\\bots\\1\\free\\9\n", LINE "\\pp\\1\\people\\257\\bots\\1\\free\\9\n",
		LINE "\\pp\\1\\people\\99999999999999\\bots\\1\\free\\9\n", LINE "\\pp\\1\\people\\2x\\bots\\1\\free\\9\n",
		LINE "\\pp\\1\\people\\2\\bots\\1\n", LINE "\\pp\\0\\people\\2\\bots\\1\\free\\9\n",
		LINE "\\people", LINE "\\", LINE "\\\\\\\\\\", LINE "people 2", LINE "\\pp\\1\\people\\2\\bots\\\\free\\9",
	};
	for (int i = 0; i < ARRLEN(bad); ++i)
	{
		Expect_Reply(bad[i], "Treehouse", "pp_k", PLAY_UNKNOWN, 9);
	}
	assert(Play_ParseReply(LINE "\\pp\\1\\people\\20\\bots\\0\\free\\0\\sid\\zz\n"
		"\x81T\xc3\xa9h\"e\\o\nAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n\n \nc\nd\ne\nf\ng\nh\ni\nj\n", &game));
	assert(game.named == MAX_PLAY_NAMES && !strcmp(game.names[0], "Theo") && !game.sid);
	assert(strlen(game.names[1]) == PLAYER_NAME_SIZE - 1 && !strcmp(game.names[2], "c"));
	/* More names than people: not believed. */
	assert(Play_ParseReply(LINE "\\pp\\1\\people\\1\\bots\\0\\free\\0\nA\nB\n", &game) && game.named == 1);

	/* Noise of every kind, at every size, also drawn. */
	unsigned int seed = 1;
	static const char noise[] = "\\\\\\\n\n/ 019aZ%s\"\x01\xff:pp\\1\\people\\bots\\free\\sid\\map\\";
	Fresh("");
	for (int run = 0; run < 20000; ++run)
	{
		char text[1400];
		int size = 0, length = (seed = seed * 1103515245 + 12345) >> 16 & 1023;

		if (run & 1)
		{
			size = snprintf(text, sizeof(text), LINE "\\pp\\1\\people\\3\\bots\\2\\free\\1\\map\\");
		}
		while (size < length)
		{
			seed = seed * 1103515245 + 12345;
			text[size++] = noise[(seed >> 16) % (sizeof(noise) - 1)];
		}
		text[size] = 0;
		assert(Play_ParseReply(text, &game));
		if (run % 50 == 0)
		{
			play.count = 0;
			play.has_shown = false;
			Answer("10.1.1.9:27910", text);
			M_Draw();
		}
	}

	/* Nobody asked. */
	memset(&play, 0, sizeof(play));
	People("10.1.1.1:27910", 1, "Treehouse", 1, 5);
	assert(play.count == 0);
	puts("Answers are read, whatever is in them");
}

static void
ChoiceTest(void)
{
	/* Nothing yet, then nobody. */
	Fresh("");
	assert(strstr(Screen(), "LOOKING FOR GAMES...|YOU CAN PRESS PLAY ALREADY|") && strstr(drawn, "JOIN THE FIRST FOUND|"));
	Wait(3000);
	assert(strstr(Screen(), "NO GAME FOUND YET|PLAY THE CAMPAIGN OR AGAINST BOTS|") && strstr(drawn, "CAMPAIGN OR BOTS|"));
	People("10.1.1.1:27910", 1, "Treehouse", 0, 6);
	assert(strstr(Screen(), "NOBODY ON YET, JUST 6 BOTS|Treehouse - Kitchen|") && strstr(drawn, "PLAY WITH THE BOTS|"));
	People("10.1.1.1:27910", 1, "Treehouse", 1, 6);
	assert(strstr(Screen(), "Theo IS PLAYING|Treehouse - Kitchen - 6 BOTS|") && strstr(drawn, "JOIN Theo|"));
	People("10.1.1.1:27910", 1, "Treehouse", 2, 6);
	assert(strstr(Screen(), "Theo AND Nora ARE PLAYING|") && strstr(drawn, "JOIN Theo AND Nora|"));
	People("10.1.1.1:27910", 1, "Treehouse", 4, 6);
	assert(strstr(Screen(), "Theo, Nora AND 2 MORE|") && strstr(drawn, "JOIN THE GAME|"));
	People("10.1.1.1:27910", 1, "Treehouse", 4, 0);
	assert(strstr(Screen(), "Theo, Nora AND 2 MORE|Treehouse - Kitchen - FULL RIGHT NOW|") && strstr(drawn, "WAIT FOR A PLACE|"));
	Answer("10.1.1.1:27910", "Treehouse pp_k 1/12\n");
	assert(strstr(Screen(), "A GAME IS RUNNING|Treehouse DOESN'T SAY WHO IS ON|"));
	Answer("10.1.1.1:27910", "Treehouse: wrong version\n");
	assert(strstr(Screen(), "Treehouse HAS ANOTHER VERSION|BOTH NEED THE SAME GAME VERSION|"));

	/* The last server, also when others are fuller. */
	Fresh("10.1.1.1:27910");
	People("10.1.1.2:27910", 2, "Attic", 3, 6);
	assert(strstr(Screen(), "LOOKING")); /* it gets a moment */
	People("10.1.1.1:27910", 1, "Treehouse", 1, 6);
	assert(strstr(Screen(), "Treehouse") && strstr(drawn, "+1 GAME|"));
	People("10.1.1.1:27910", 1, "Treehouse", 0, 6);
	assert(strstr(Screen(), "Attic")); /* unless nobody is there */
	People("10.1.1.1:27910", 1, "Treehouse", 0, 6);
	assert(strstr(Screen(), "Attic"));
	/* Silent: it is dropped after three questions, then named. */
	Fresh("10.1.1.1:27910");
	People("10.1.1.1:27910", 1, "Treehouse", 1, 6);
	assert(strstr(Screen(), "Theo"));
	Wait(18000);
	assert(play.count == 0 && strstr(Screen(), "Treehouse ISN'T ANSWERING|"));

	/* Most people, room before no room; and the choice does not jump. */
	Fresh("");
	People("10.1.1.1:27910", 1, "Treehouse", 1, 6);
	People("10.1.1.2:27910", 2, "Attic", 3, 6);
	People("10.1.1.3:27910", 3, "Cellar", 4, 0);
	assert(strstr(Screen(), "Attic") && strstr(drawn, "+2 GAMES|"));
	People("10.1.1.1:27910", 1, "Treehouse", 4, 6);
	assert(strstr(Screen(), "Attic"));
	People("10.1.1.2:27910", 2, "Attic", 0, 6);
	assert(strstr(Screen(), "Treehouse"));

	/* One server on two addresses is one game, on the address that knows us. */
	Fresh("");
	known_id = Address("[fe80::1]:27910");
	People("10.1.1.1:27910", 7, "Treehouse", 1, 6);
	People("[fe80::1]:27910", 7, "Treehouse", 1, 6);
	People("10.1.1.1:27910", 7, "Treehouse", 1, 6);
	assert(play.count == 1 && play.games[0].adr.type == NA_IP6);
	Fresh("");
	Answer("[fe80::1]:27910", "Treehouse pp_k 1/12\n");
	Answer("10.1.1.1:27910", "Treehouse pp_k 1/12\n");
	Answer("10.1.1.2:27910", "Treehouse pp_k 1/12\n");
	assert(play.count == 2 && play.games[0].adr.type == NA_IP);
	for (int i = 1; i < 20; ++i)
	{
		Answer(va("10.1.1.%d:27911", i), "Many pp_k 1/12\n");
	}
	assert(play.count == MAX_PLAY_GAMES);

	/* The first screen never looks up a name. FIND A GAME does, once. */
	Cvar_Set("adr0", "toys.example");
	Cvar_Set("adr1", "10.1.1.8");
	Cvar_Set("adr2", "10.1.1.8.example");
	Cvar_Set("adr3", "[fe80::8");
	lookups = questions = 0;
	Fresh("");
	Wait(9000);
	assert(lookups == 1 && questions == 4 * 4); /* 3 on the network, 1 address */
	for (int i = 0; i < questions; ++i)
	{
		assert(asked[i].type != NA_IP || asked[i].ip[3] == 8);
	}
	FindGame_Open("");
	Screen();
	Wait(200);
	Screen();
	Wait(200);
	assert(play.book_known[0]);
	lookups = 0;
	Wait(9000);
	assert(!lookups);
	Cvar_Set("adr0", "");
	Cvar_Set("adr1", "");
	Cvar_Set("adr2", "");
	Cvar_Set("adr3", "");
	puts("The first screen shows the right game");
}

static const char *own_best = "0";

static void
Tell(const char *owned, const char *sprues, const char *next, const char *cost, const char *best, const char *by)
{
	const char *args[] = {"pp_progress", owned, sprues, next, cost, own_best, "60", best, "380", by};

	memcpy(arguments, args, sizeof(args));
	argument_count = ARRLEN(args);
	Play_Cmd_Progress();
}

static void
Arrive(void)
{
	Fresh("10.1.1.1:27910");
	cls.netchan.remote_address = Address("10.1.1.1:27910");
	cls.state = ca_connected;
	M_ForceMenuOff();
	M_Frame();
	memset(&cl.frame.playerstate, 0, sizeof(cl.frame.playerstate));
	cl.frame.playerstate.stats[STAT_HEALTH] = 100;
}

static void
See(const char *line, int time)
{
	for (int i = 0; i < time; i += 100)
	{
		const char *shown = M_ArrivalLine();

		if (line ? !shown || strcmp(line, shown) : shown != NULL)
		{
			fprintf(stderr, "arrival at %d: %s\n", i, shown ? shown : "nothing");
			abort();
		}
		cls.realtime += 100;
	}
}

static void
ProgressTest(void)
{
	/* A new player only hears what there is to beat. */
	noted[0] = 0;
	Arrive();
	Tell("", "50", "Item Magnet", "50", "14", "Theo");
	See("TO BEAT: 14 KILLS, BY Theo", 4700);
	for (int i = 0; i < 5; ++i)
	{
		cls.realtime += 200;
		M_ArrivalLine();
	}
	See(NULL, 1000);

	own_best = "5";
	/* Written now and then, and when the match ends. */
	writes = 0;
	cls.state = ca_active;
	M_Frame();
	assert(writes == 1);
	Tell("Parachute,Item Magnet,Salvage,+2", "90", "Bandolier I", "125", "14", "Theo");
	M_Frame();
	assert(writes == 1);
	M_SaveProgress();
	assert(writes == 2);

	/* The next evening, before and after joining. */
	Fresh("10.1.1.1:27910");
	assert(progress.tall);
	People("10.1.1.1:27910", 1, "Treehouse", 1, 6);
	assert(strstr(Screen(), "YOU HAVE Parachute, Item Magnet, +3|"));
	assert(strstr(drawn, "90 SPRUES. Bandolier I IS 35 AWAY|") && !strstr(drawn, "TO BEAT"));
	Answer("10.1.1.1:27910", "Treehouse pp_k 1/12\n\\pp\\1\\people\\1\\bots\\6\\free\\5\\keep\\30\\map\\Kitchen"
		"\\best\\17\\time\\62\\by\\Mia\nTheo\n");
	assert(strstr(Screen(), "TO BEAT: 17 KILLS IN 1:02, BY Mia|"));
	viddef.width = 320;
	viddef.height = 240;
	assert(strstr(Screen(), "Theo IS PLAYING, AND 6 BOTS|90 SPRUES. Bandolier I IS 35 AWAY|TO BEAT: 17 KILLS IN 1:02, Mia|"));
	viddef.width = 1920;
	viddef.height = 1080;
	/* Not for another server, and not once the server has forgotten us. */
	progress.shown.saved -= 31 * 86400.0;
	assert(!strstr(Screen(), "YOU HAVE"));
	Fresh("10.1.1.1:27910");
	Wait(1100);
	People("10.1.1.2:27910", 2, "Attic", 1, 6);
	assert(strstr(Screen(), "Attic") && !strstr(drawn, "YOU HAVE"));
	Arrive();
	Tell("Parachute", "130", "Bandolier I", "125", "0", "");
	See("Bandolier I IS READY TO BUY", 4700);
	for (int i = 0; i < 5; ++i)
	{
		cls.realtime += 200;
		M_ArrivalLine();
	}
	See(NULL, 1000);
	Arrive();
	Tell("Parachute", "130", "", "0", "3", "Theo");
	cl.frame.playerstate.stats[STAT_LAYOUTS] = LAYOUT_QUARTERMASTER;
	See(NULL, 9000); /* waits behind the shop */
	cl.frame.playerstate.stats[STAT_LAYOUTS] = 0;
	See("YOU OWN EVERYTHING. 130 SPRUES.", 4000);

	/* Not believed: from the server, then from a damaged file. */
	play_progress_t before = progress.now;
	Tell("x", "-1", "y", "1", "1", "z");
	Tell("x", "1", "y", "1e3", "1", "z");
	Tell("x", "99999999999", "y", "1", "1", "z");
	Tell("x", "1", "y", "1", "100000", "z");
	Tell("x", "", "y", "1", "1", "z");
	argument_count = 9;
	Play_Cmd_Progress();
	assert(!memcmp(&before, &progress.now, sizeof(before)));
	Tell("\x01\"\\,,,,++,+99999999999999,a,b,c,d,e,f,g,h,i,j,k,l,m,n,o,p,q", "1", "", "1", "1", "\n");
	assert(!progress.now.best);
	char line[64];
	for (int columns = 0; columns < 64; ++columns)
	{
		Progress_Owned(&progress.now, line, columns);
	}
	static const char *const bad[] = {"1", "2 5 \"a\" 1 \"b\" 1 1 1 1 1 \"c\"\n", "1 nan \"a\" 1 \"b\" 1 1 1 1 1 \"c\"",
		"1 5 \"a\" 1 \"b\" 1 1 1 1", "1 5 \"a", "\"\"\"\"\"\"\"", "1 5 \"a\" x \"b\" 1 1 1 1 1 \"c\""};
	for (int i = 0; i < ARRLEN(bad); ++i)
	{
		Q_strlcpy(noted, bad[i], sizeof(noted));
		Fresh("10.1.1.1:27910");
		assert(!progress.tall);
		Screen();
	}
	puts("What we own and what there is to beat greet a returning player");
}

static void
JoinTest(void)
{
	/* PLAY means the game in the picture. */
	Fresh("");
	People("10.1.1.1:27910", 1, "Treehouse", 1, 6);
	Screen();
	People("10.1.1.1:27910", 1, "Treehouse", 0, 6);
	People("10.1.1.2:27910", 2, "Attic", 3, 6);
	M_Keydown(K_ENTER);
	assert(!strcmp(command, "connect 10.1.1.1:27910\n") && M_IsJoining());
	cls.state = ca_connecting;
	Wait(500);
	assert(strstr(Screen(), "JOINING Treehouse...|") && strstr(drawn, "CANCEL|"));
	Wait(7000);
	assert(strstr(Screen(), "Treehouse ISN'T ANSWERING."));
	assert(!M_JoinAnswer("Server is full.\n") && strstr(Screen(), "FULL RIGHT NOW. TRYING AGAIN...|"));
	assert(!M_JoinAnswer("Bad challenge.\n"));
	assert(M_JoinAnswer("\n\nYou are \x01\"banned\" here. %s%n And here is a very long story about it, "
		"with many words that nobody can read on this small page.\n"));
	cls.state = ca_disconnected;
	Wait(3000);
	assert(strstr(Screen(), "COULDN'T JOIN:|You are banned here.") && strstr(drawn, "BACK|"));
	M_Keydown(K_ENTER);
	M_Frame();
	assert(m_active.draw == M_Main_Draw && m_menudepth == 1);

	/* Esc gives up a connection. A match closes the page. */
	Joining_Open("Treehouse", JOIN_ASKING);
	cls.state = ca_connecting;
	M_Keydown(K_ESCAPE);
	assert(cls.state == ca_disconnected);
	M_Frame();
	Joining_Open("Treehouse", JOIN_ASKING);
	cls.state = ca_connected;
	M_Frame();
	assert(M_IsJoining());
	cls.state = ca_active;
	cls.netchan.remote_address = Address("10.1.1.5:27911");
	Q_strlcpy(cls.servername, "10.1.1.5:27911", sizeof(cls.servername));
	cl.refresh_prepped = true;
	M_Frame();
	assert(cls.key_dest == key_game && !strcmp(Cvar_VariableString("cl_last_server"), "10.1.1.5:27911"));

	/* Thrown out. */
	Fresh("10.1.1.5:27911");
	M_ConnectionLost();
	assert(strstr(Screen(), "CONNECTION LOST|LOOKING AGAIN...|"));
	Wait(3100);
	assert(!strstr(Screen(), "CONNECTION LOST|"));

	/* Pressed too early: the first answer wins, or the page says why not. */
	Fresh("");
	M_Keydown(K_ENTER);
	assert(M_IsJoining() && strstr(Screen(), "LOOKING FOR GAMES...|"));
	Wait(500);
	People("10.1.1.4:27910", 4, "Treehouse", 0, 6);
	Wait(100);
	assert(!strcmp(command, "connect 10.1.1.4:27910\n"));
	Fresh("");
	M_Keydown(K_ENTER);
	Wait(3500);
	assert(m_active.draw == FindGame_Draw && strstr(Screen(), "NO GAME FOUND ON THIS NETWORK.|"));
	assert(strstr(drawn, "LOOK AGAIN|ADDRESS BOOK|START A GAME HERE|"));

	/* The list keeps the focus on its game while others come and go. */
	People("10.1.1.1:27910", 1, "Treehouse", 1, 6);
	M_Frame();
	M_Keydown(K_UPARROW);
	M_Keydown(K_DOWNARROW);
	int before = s_find_menu.cursor;
	People("10.1.1.2:27910", 2, "Attic", 3, 6);
	M_Frame();
	assert(s_find_menu.cursor == before + 1);
	for (int i = 3; i < 20; ++i)
	{
		People(va("10.1.1.%d:27910", i), i, "Another long server name", 3, 0);
	}
	const int sizes[][2] = {{1920, 1080}, {320, 240}, {640, 480}, {800, 1280}, {3840, 2160}, {1280, 720}};
	for (int i = 0; i < ARRLEN(sizes); ++i)
	{
		viddef.width = sizes[i][0];
		viddef.height = sizes[i][1];
		for (int row = 0; row < 12; ++row)
		{
			M_Keydown(K_DOWNARROW);
			M_Frame();
			Screen();
		}
	}
	/* Every state of the first screen fits every size as well. */
	for (int i = 0; i < ARRLEN(sizes); ++i)
	{
		viddef.width = sizes[i][0];
		viddef.height = sizes[i][1];
		Fresh("");
		Screen();
		for (int people = 0; people < 5; ++people)
		{
			People("10.1.1.1:27910", 1, "Fifteen letters", people, people % 2);
			Screen();
		}
	}
	viddef.width = 1920;
	viddef.height = 1080;

	/* A password is the one thing that must be typed. */
	Fresh("");
	Answer("10.1.1.1:27910", "Treehouse pp_k 1/12\n\\pp\\1\\people\\0\\bots\\0\\free\\11\\pw\\1\\map\\Kitchen\n");
	assert(strstr(Screen(), "Treehouse - ASKS FOR A PASSWORD|"));
	M_Keydown(K_ENTER);
	assert(m_active.draw == Keyboard_Draw && !command[0]);
	M_Keydown('a');
	M_Keydown('b');
	M_Keydown(K_ENTER);
	assert(!strcmp(Cvar_VariableString("password"), "ab") && !strcmp(command, "connect 10.1.1.1:27910\n"));
	assert(M_IsJoining());
	assert(M_JoinAnswer("Password required or incorrect.\n") && !*Cvar_VariableString("password"));
	M_ForceMenuOff();
	puts("PLAY joins the game in the picture");
}

static void
AloneTest(void)
{
	installed = "maps/pp_sandbox2.bsp maps/pp_tile_tide.bsp maps/pp_playroom.bsp";
	Cvar_Set("sv_ruleset", "standard");
	Cvar_Set("hostname", "Plastic Platoon");
	Cvar_Set("name", "Mia");

	/* A new player with nobody to join is asked for no name. */
	Fresh("");
	Cvar_Set("name_chosen", "0");
	Cvar_Set("name", "Platoon");
	Wait(3000);
	Screen();
	M_Keydown(K_ENTER);
	assert(m_active.draw == FindGame_Draw && s_find_menu.cursor == 0 && find_offers == 2);
	assert(strstr(Screen(), "FIND A GAME|NO GAME FOUND ON THIS NETWORK.|PLAY THE CAMPAIGN|TRAINING AND MISSIONS|"));
	assert(strstr(drawn, "PLAY AGAINST BOTS|5 BOTS, FIRST TO 20 KILLS|") && strstr(drawn, "LOOK AGAIN|ADDRESS BOOK|START A GAME HERE|"));

	/* The campaign asks how hard. Left and right only choose. */
	M_Keydown(K_ENTER);
	assert(m_active.draw == Game_MenuDraw && !command[0]);
	assert(strstr(Screen(), "CAMPAIGN|NEW GAME|FROM THE ARMY BASE, MISSION BY MISSION|< Medium >|LOAD A SAVE|"));
	assert(!strstr(drawn, "CONTINUE|") && !strstr(drawn, "SAVE THIS GAME|"));
	M_Keydown(K_LEFTARROW);
	assert(!command[0] && strstr(Screen(), "< Easy >|"));
	M_Keydown(K_ENTER);
	assert(strstr(command, "newgame") && !strcmp(Cvar_VariableString("skill"), "0"));
	/* No menu over the mission while it loads, but one if it never does. */
	Wait(1000);
	assert(cls.key_dest == key_game && !m_menudepth);
	Wait(1500);
	assert(m_active.draw == M_Main_Draw);
	Cvar_Set("skill", "");

	/* Whoever stopped somewhere goes on there, and still can start over. */
	saved_slot = "save0";
	saved_comment = "ENTERING Garden Infiltration";
	Fresh("10.1.1.1:27910");
	Wait(3000);
	assert(strstr(Screen(), "Treehouse ISN'T ANSWERING|PLAY THE CAMPAIGN OR AGAINST BOTS|"));
	M_Keydown(K_ENTER);
	assert(strstr(Screen(), "FIND A GAME|Treehouse ISN'T ANSWERING|CONTINUE THE CAMPAIGN|GARDEN INFILTRATION|"));
	M_Keydown(K_ENTER);
	assert(!strcmp(command, "load save0\n"));
	saved_slot = "quick";
	saved_comment = "19:05 12/25  Sandbox Assault";
	Fresh("");
	GameFunc(NULL);
	assert(strstr(Screen(), "CAMPAIGN|CONTINUE|SANDBOX ASSAULT|NEW GAME|STARTS OVER AND REPLACES THE AUTOSAVE|"));
	M_Keydown(K_ENTER);
	assert(!strcmp(command, "load quick\n"));

	/* The bots: a name first, then a match with an end. */
	Fresh("");
	Cvar_Set("name_chosen", "0");
	Cvar_Set("name", "Platoon");
	account_full = "Mia Berg";
	Wait(3000);
	Screen();
	M_Keydown(K_ENTER);
	M_Keydown(K_DOWNARROW);
	M_Keydown(K_ENTER);
	assert(m_active.draw == NameCard_Draw && !command[0]);
	M_Keydown(K_ENTER);
	assert(!strcmp(command, "map pp_sandbox2\n") && transport == SS_TRANSPORT_LOCAL);
	assert(Cvar_VariableValue("bot_fill") == 1 && Cvar_VariableValue("bot_count") == 5);
	assert(!strcmp(Cvar_VariableString("sv_maplist"), "pp_sandbox2 pp_tile_tide pp_playroom"));
	assert(Cvar_VariableValue("fraglimit") == 20 && Cvar_VariableValue("timelimit") == 10);
	assert(Cvar_VariableValue("deathmatch") == 1 && !Cvar_VariableValue("coop") && !Cvar_VariableValue("public"));
	assert(Cvar_VariableValue("maxclients") == 8 && !strcmp(Cvar_VariableString("bot_difficulty"), "normal"));
	assert(!strcmp(Cvar_VariableString("hostname"), "Mia's game"));
	/* What the player chose before stays: maps, difficulty, the server's name. */
	Cvar_Set("pp_playlist", "pp_playroom");
	Cvar_Set("bot_difficulty", "brutal");
	Cvar_Set("hostname", "Treehouse");
	player_limit = 4;
	command[0] = 0;
	StartServer_PlayWithBots();
	assert(!strcmp(command, "map pp_playroom\n") && Cvar_VariableValue("bot_count") == 3 && !strcmp(Cvar_VariableString("sv_maplist"), "pp_playroom"));
	assert(!strcmp(Cvar_VariableString("bot_difficulty"), "brutal") && !strcmp(Cvar_VariableString("hostname"), "Treehouse"));
	player_limit = 256;
	/* They stay out of the next match that someone sets up. */
	ss_match_config_t own = {.deathmatch = true, .startmap = "pp_tile_tide", .maxclients = 8, .bot_count = 2};
	StartServer_ExecuteConfig(&own, false);
	assert(!strcmp(command, "map pp_tile_tide 2\n") && !Cvar_VariableValue("bot_fill") && Cvar_VariableValue("bot_count") == -1);
	installed = "";
	command[0] = 0;
	StartServer_PlayWithBots();
	assert(!command[0] && m_popup_string);
	m_popup_string = NULL;

	/* A game that answers late moves nothing away. One to join needs no offers. */
	Fresh("");
	Wait(3000);
	Screen();
	M_Keydown(K_ENTER);
	M_Keydown(K_DOWNARROW);
	assert(Menu_ItemAtCursor(&s_find_menu) == &s_find_bots);
	People("10.1.1.1:27910", 1, "Attic", 1, 6);
	M_Frame();
	assert(find_count == 1 && find_offers == 2 && Menu_ItemAtCursor(&s_find_menu) == &s_find_bots);
	assert(strstr(Screen(), "Attic|") && strstr(drawn, "PLAY AGAINST BOTS|"));
	Fresh("");
	People("10.1.1.1:27910", 1, "Attic", 1, 6);
	Wait(3000);
	FindGame_Open("");
	assert(strstr(Screen(), "Attic|") && !find_offers && !strstr(drawn, "BOTS, FIRST"));
	/* Another version cannot be joined, so there it helps. */
	Fresh("");
	Answer("10.1.1.1:27910", "Treehouse: wrong version\n");
	Wait(3000);
	Answer("10.1.1.1:27910", "Treehouse: wrong version\n");
	Screen();
	M_Keydown(K_ENTER);
	assert(find_count == 1 && find_offers == 2 && strstr(Screen(), "PLAY AGAINST BOTS|"));

	/* Both pages fit every screen, with and without a reason, games and a save. */
	const int sizes[][2] = {{1920, 1080}, {320, 240}, {240, 240}, {640, 480}, {800, 1280}, {3840, 2160}, {1280, 720}};
	for (int i = 0; i < ARRLEN(sizes); ++i)
	{
		viddef.width = sizes[i][0];
		viddef.height = sizes[i][1];
		for (int kind = 0; kind < 12; ++kind)
		{
			saved_slot = kind & 1 ? "save0" : NULL;
			saved_comment = "ENTERING A mission with a name th";
			Fresh(kind & 2 ? "10.1.1.1:27910" : "");
			Wait(3000);
			Screen();
			PlayFunc(NULL);
			assert(m_active.draw == FindGame_Draw && find_offers == 2);
			/* Nothing is cut off on the smallest screen. */
			assert(saved_slot || strstr(Screen(), "TRAINING AND MISSIONS|"));
			assert(strstr(Screen(), va("%d BOTS, FIRST TO %d KILLS|", BOT_MATCH_BOTS, BOT_MATCH_KILLS)));
			for (int games = 0; games < kind / 4 * 3; ++games)
			{
				People(va("10.1.1.%d:27910", games + 2), games + 2, "Another long server name", 3, 0);
			}
			M_Frame();
			for (int row = 0; row < 12; ++row)
			{
				M_Keydown(K_DOWNARROW);
				Screen();
			}
			M_ForceMenuOff();
			M_Frame();
			GameFunc(NULL);
			for (int row = 0; row < 6; ++row)
			{
				M_Keydown(K_DOWNARROW);
				Screen();
			}
		}
	}
	viddef.width = 1920;
	viddef.height = 1080;
	saved_slot = NULL;
	Cvar_Set("name_chosen", "1");
	M_ForceMenuOff();
	puts("Someone alone gets the campaign or a match with bots");
}

int
main(int argc, char **argv)
{
	assert(argc == 2);
	Swap_Init();
	NameTest();
	EscapeTest();
	ReplyTest();
	ChoiceTest();
	ProgressTest();
	JoinTest();
	AloneTest();
	return 0;
}
