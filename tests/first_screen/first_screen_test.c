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
static struct { char name[32], text[256]; cvar_t var; } cvars[64];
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
		M_KeepFirstScreen();
		assert(cls.key_dest == key_menu && m_active.draw == M_Main_Draw && s_main.cursor == 0);
		M_Draw();
		for (int press = 0; press < 4; ++press)
		{
			M_Keydown(keys[i]);
			M_KeepFirstScreen();
			assert(cls.key_dest == key_menu && m_active.draw == M_Main_Draw && m_menudepth == 1);
			assert(!strcmp(((menucommon_s *)Menu_ItemAtCursor(&s_main))->name, "Quit"));
		}
	}
	/* Closing the last page lands here too, and so does a dropped game. */
	M_PopMenu();
	assert(m_menudepth == 0 && cls.key_dest == key_game);
	M_KeepFirstScreen();
	assert(m_active.draw == M_Main_Draw);
	ResumeGameFunc(NULL); /* ends, and does not reopen by itself */
	assert(m_menudepth == 0);

	/* Never over the console, a match, a local game that starts or a film. */
	cls.key_dest = key_console;
	M_KeepFirstScreen();
	assert(cls.key_dest == key_console);
	cls.key_dest = key_game;
	server_state = 1;
	M_KeepFirstScreen();
	assert(cls.key_dest == key_game);
	server_state = 0;
	cl.cinematictime = 1;
	M_KeepFirstScreen();
	assert(cls.key_dest == key_game);
	cl.cinematictime = 0;
	cls.state = ca_active;
	M_KeepFirstScreen();
	assert(cls.key_dest == key_game);

	/* In a match Esc still closes the menu. */
	M_Menu_Main_f();
	assert(!strcmp(s_main.items[0] ? ((menucommon_s *)s_main.items[0])->name : "", "Resume mission"));
	M_Keydown(K_ESCAPE);
	assert(cls.key_dest == key_game && m_menudepth == 0);
	cls.state = ca_disconnected;
	puts("Esc on the first screen stays on the first screen");
}

int
main(int argc, char **argv)
{
	assert(argc == 2);
	NameTest();
	EscapeTest();
	return 0;
}
