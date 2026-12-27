/* What a server tells those who look for a game. */
#include "../../src/server/sv_conless.c"
#include <assert.h>
#include <stdarg.h>

void Com_Printf(const char *format, ...) {}
server_static_t svs;
server_t sv;
netadr_t net_from;
static cvar_t players = {.value = 12}, title = {.string = "Treehouse"};
cvar_t *maxclients = &players, *hostname = &title;

static const char *version, *extra, *password = "", *best = "";
static char reply[4096];
char *Cmd_Argv(int arg) { return (char *)(arg == 1 ? version : arg == 2 ? extra : "info"); }
const char *Cvar_VariableString(const char *name)
{
	return !strcmp(name, "password") ? password : !strcmp(name, "sv_dm_best") ? best : "";
}
qboolean Sys_RandomBytes(void *out, size_t size) { memset(out, 0x5a, size); return true; }
void Netchan_OutOfBandPrint(int net_socket, netadr_t adr, char *format, ...)
{
	va_list args;

	va_start(args, format);
	int length = vsnprintf(reply, sizeof(reply), format, args);
	va_end(args);
	assert(length < 1000);
	for (int i = 0; i < length; ++i)
	{
		assert(reply[i] == '\n' || (reply[i] >= ' ' && reply[i] <= '~'));
	}
}

static const char *
Ask(const char *protocol, const char *question)
{
	version = protocol;
	extra = question;
	reply[0] = 0;
	SVC_Info();
	return reply;
}

int
main(void)
{
	static client_t clients[MAX_CLIENTS];
	char now[16], old[1024];

	Com_sprintf(now, sizeof(now), "%d", PROTOCOL_VERSION);
	svs.clients = clients;
	Q_strlcpy(sv.name, "pp_k", sizeof(sv.name));

	/* Whoever asks the old way gets the old answer. */
	assert(!strcmp(Ask(now, ""), "info\n       Treehouse     pp_k  0/12\n"));
	assert(!strcmp(Ask(now, "pp"), "info\n       Treehouse     pp_k  0/12\n"));
	assert(!strcmp(Ask("1", "pp1"), "info\nTreehouse: wrong version\n"));

	Q_strlcpy(sv.configstrings[CS_NAME], "Kitchen \"\\pw\\1\n;", MAX_QPATH);
	clients[0].state = cs_spawned;
	Q_strlcpy(clients[0].name, "Theo\\\"\n\x81", sizeof(clients[0].name));
	clients[1].state = cs_spawned;
	clients[1].bot = true;
	Q_strlcpy(clients[1].name, "Cpl.Bot", sizeof(clients[1].name));
	clients[2].state = cs_connected;
	Q_strlcpy(clients[2].name, "Nora", sizeof(clients[2].name));
	clients[3].state = cs_zombie;
	password = "none";
	Ask(now, "pp1");
	assert(strstr(reply, "/12\n\\pp\\1\\sid\\5a5a5a5a\\people\\2\\bots\\1\\free\\8\\pw\\0\\keep\\0\\map\\"));
	assert(strstr(reply, "\\map\\Kitchen pw1;"));
	assert(strstr(reply, "\nTheo\nNora\n") && !strstr(reply, "Bot") && !strstr(reply, "best"));
	best = "30 14 380 Finn the \\First";
	assert(strstr(Ask(now, "pp1"), "\\keep\\30\\map\\Kitchen pw1;\\best\\14\\time\\380\\by\\Finn the First\nTheo\n"));
	best = "30 0 0 ";
	assert(strstr(Ask(now, "pp1"), "\\keep\\30\\") && !strstr(reply, "best"));
	password = "secret";
	assert(strstr(Ask(now, "pp1"), "\\pw\\1\\") && !strstr(reply, "secret"));

	/* The longest of everything, and a first line that is cut. */
	title.string = "A server with a very long name that never seems to come to an end at all";
	Q_strlcpy(old, Ask(now, ""), sizeof(old));
	assert(strlen(old) == 5 + 63);
	memset(sv.configstrings[CS_NAME], 'W', MAX_QPATH - 1);
	for (int i = 0; i < 12; ++i)
	{
		clients[i].state = cs_spawned;
		clients[i].bot = false;
		memset(clients[i].name, 'M', sizeof(clients[i].name) - 1);
	}
	Ask(now, "pp1");
	assert(!strncmp(reply, old, strlen(old)) && !strncmp(reply + strlen(old), "\n\\pp\\1\\", 7));
	best = "99999 99999 359999 WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW";
	Ask(now, "pp1");
	int lines = 0;
	for (const char *c = reply; *c; ++c)
	{
		lines += *c == '\n';
	}
	assert(lines == 3 + 8);

	players.value = 1;
	assert(!*Ask(now, "pp1")); /* a game for one is nobody's business */
	puts("Servers say who is on, and nothing new to those who don't ask");
	return 0;
}
