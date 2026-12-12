/* Player names and the name\skin configstring, on the real client.c:
 * readable, unique among connected players, and never longer than one
 * configstring slot. */
#include "../../src/game/header/local.h"
#include <assert.h>

static cvar_t zero, one = {.value = 1};
static cvar_t *Cvar(const char *name, const char *value, int flags)
{
	(void)name; (void)value; (void)flags;
	return &zero;
}

static char configstrings[MAX_CONFIGSTRINGS][MAX_QPATH + 64];
static int configstring_writes;

static void
config_string(int index, char *value)
{
	assert(index >= 0 && index < MAX_CONFIGSTRINGS);
	/* the engine copies a player slot into MAX_QPATH bytes */
	assert(strlen(value) < MAX_QPATH || index < CS_PLAYERSKINS ||
		index >= CS_PLAYERSKINS + MAX_CLIENTS);
	Q_strlcpy(configstrings[index], value, sizeof(configstrings[index]));
	configstring_writes++;
}

static void dprintf_stub(const char *fmt, ...) { (void)fmt; }

static edict_t edicts[4];
static gclient_t clients[3];

static void
Connect(int slot, const char *userinfo)
{
	char info[MAX_INFO_STRING];
	edict_t *ent = &edicts[slot];

	ent->inuse = true;
	ent->client = &clients[slot - 1];
	ent->client->pers.connected = true;
	Q_strlcpy(info, userinfo, sizeof(info));
	ClientUserinfoChanged(ent, info);
}

static const char *
Name(int slot)
{
	return edicts[slot].client->pers.netname;
}

int
main(void)
{
	g_edicts = edicts;
	game.maxclients = 2;
	deathmatch = &one;
	coop = dmflags = skill = maxclients = &zero;
	gi.cvar = Cvar;
	gi.configstring = config_string;
	gi.dprintf = dprintf_stub;

	/* two players asking for the same name */
	Connect(1, "\\name\\Sam\\skin\\soldier/green");
	Connect(2, "\\name\\Sam\\skin\\soldier/blue");
	assert(!strcmp(Name(1), "Sam"));
	assert(!strcmp(Name(2), "Sam (2)"));
	/* case does not make a different name */
	Connect(2, "\\name\\sAM\\skin\\soldier/blue");
	assert(!strcmp(Name(2), "sAM (2)"));
	/* once the first renames, the second gets the plain name back */
	Connect(1, "\\name\\Alex\\skin\\soldier/green");
	Connect(2, "\\name\\Sam\\skin\\soldier/blue");
	assert(!strcmp(Name(2), "Sam"));
	/* a full-length duplicate keeps its suffix inside the 15 characters */
	Connect(1, "\\name\\ABCDEFGHIJKLMNO\\skin\\soldier/green");
	Connect(2, "\\name\\ABCDEFGHIJKLMNO\\skin\\soldier/blue");
	assert(!strcmp(Name(2), "ABCDEFGHIJK (2)"));
	puts("Duplicate names get a suffix");

	/* control characters go, surrounding blanks go, nothing left is "Player" */
	Connect(1, "\\name\\ \x01" "Bo\x7f\x80\xff" "b \\skin\\soldier/green");
	assert(!strcmp(Name(1), "Bob"));
	assert(!strcmp(Info_ValueForKey(edicts[1].client->pers.userinfo, "name"), "Bob"));
	Connect(1, "\\name\\\x02\x03\\skin\\soldier/green");
	assert(!strcmp(Name(1), "Player"));
	assert(!strcmp(Info_ValueForKey(edicts[1].client->pers.userinfo, "name"), "Player"));
	puts("Names are printable and never empty");

	/* a 63-character skin must not run into the next player's slot */
	Connect(1, "\\name\\ABCDEFGHIJKLMNO\\skin\\"
		"soldier/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
	assert(strlen(configstrings[CS_PLAYERSKINS]) == MAX_QPATH - 1);
	assert(!strncmp(configstrings[CS_PLAYERSKINS], "ABCDEFGHIJKLMNO\\soldier/", 24));
	puts("The name\\skin configstring fits its slot");
	return 0;
}
