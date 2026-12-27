/* Files come out of a PK3 whole, and without a search through the pack's
 * directory for each of them. Run in the folder with the packs. */
#include "../../src/common/header/common.h"
#include "../../src/common/unzip/unzip.h"
#include <assert.h>
#include <stdarg.h>

static int searches;

static int
CountedLocate(unzFile zip, const char *name, int sensitivity)
{
	searches++;
	return unzLocateFile(zip, name, sensitivity);
}
#define unzLocateFile CountedLocate
#include "../../src/common/filesystem.c"

static cvar_t off = {.name = "", .string = ""};

void
Com_Printf(const char *fmt, ...)
{
	(void)fmt;
}

void
Com_Error(int code, const char *fmt, ...)
{
	va_list args;

	va_start(args, fmt);
	vfprintf(stderr, fmt, args);
	va_end(args);
	(void)code;
	abort();
}

void *
Z_Malloc(int size)
{
	void *memory = calloc(1, size);

	assert(memory);
	return memory;
}

void
Z_Free(void *memory)
{
	free(memory);
}

static void
Expect(const char *asked, const char *stored)
{
	char expected[1024] = "";
	char *text;
	int size = FS_LoadFile(asked, (void **)&text);

	for (int i = 0; i < 20; ++i)
	{
		Q_strlcat(expected, stored, sizeof(expected));
		Q_strlcat(expected, " ", sizeof(expected));
	}
	assert(size == (int)strlen(expected) && !memcmp(text, expected, size));
	FS_FreeFile(text);
}

int
main(void)
{
	fsSearchPath_t search = {0};
	char name[MAX_QPATH];

	fs_debug = fs_gamedirvar = &off;
	search.pack = FS_LoadPK3("one.pk3");
	fs_searchPaths = &search;
	assert(search.pack && search.pack->numFiles == 2000);
	for (int i = 0; i < 2000; i += 37)
	{
		Com_sprintf(name, sizeof(name), "models/thing%04d/Skin.pcx", i);
		Expect(name, name);
	}
	Expect("models/THING1999/skin.PCX", "models/thing1999/Skin.pcx");
	assert(FS_LoadFile("models/thing2000/Skin.pcx", NULL) == -1);
	assert(!searches);

	/* An update replaces the pack while the game runs. */
	assert(!rename("two.pk3", "one.pk3"));
	Expect("models/thing0000/Skin.pcx", "models/thing0000/Skin.pcx");
	Expect("models/thing1998/Skin.pcx", "models/thing1998/Skin.pcx");
	assert(searches == 2);

	unzClose(search.pack->pk3);
	Z_Free(search.pack->files);
	Z_Free(search.pack);
	puts("Files come straight out of a pack");
	return 0;
}
