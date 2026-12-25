/* "Continue" opens the solo save written last, on the real save code. */
#include "../../src/server/sv_save.c"
#include <assert.h>
#include <dirent.h>
#include <unistd.h>
#include <utime.h>

server_static_t svs;
server_t sv;
static const char *folder;

const char *FS_Gamedir(void) { return folder; }
qboolean Sys_IsDir(const char *path)
{
	struct stat info;
	return !stat(path, &info) && S_ISDIR(info.st_mode);
}
void FS_FreeList(char **list, int count)
{
	for (int i = 0; list && i < count; ++i) { free(list[i]); }
	free(list);
}
char **FS_ListFiles(const char *pattern, int *count, unsigned must, unsigned cannot)
{
	char path[MAX_OSPATH];
	char **list = calloc(64, sizeof(char *));
	int n = 0;

	assert(must == SFF_SUBDIR && !cannot);
	Q_strlcpy(path, pattern, sizeof(path) - 1);
	path[strlen(path) - 2] = 0; /* without the star */
	DIR *dir = opendir(path);
	for (struct dirent *entry; dir && (entry = readdir(dir)); )
	{
		char *full = malloc(MAX_OSPATH);
		Com_sprintf(full, MAX_OSPATH, "%s/%s", path, entry->d_name);
		if (entry->d_name[0] != '.' && Sys_IsDir(full)) { list[n++] = full; }
		else { free(full); }
	}
	if (dir) { closedir(dir); }
	*count = n + 1; /* the closing NULL is counted, as in the game */
	if (!n) { free(list); list = NULL; }
	return list;
}

/* The start of a server.ssv: comment, map command, then the variables. */
static void
Write(const char *slot, const char *title, const char *map, const char *mode, int age)
{
	char path[MAX_OSPATH], comment[32] = "", command[MAX_SAVE_TOKEN_CHARS] = "";
	char name[LATCH_CVAR_SAVELENGTH] = "skill", value[128] = "1";
	struct utimbuf when = {time(NULL) - age, time(NULL) - age};

	Com_sprintf(path, sizeof(path), "%s/save/%s", folder, slot);
	mkdir(path, 0700);
	Q_strlcat(path, "/server.ssv", sizeof(path));
	FILE *f = fopen(path, "wb");
	assert(f);
	Q_strlcpy(comment, title, sizeof(comment));
	Q_strlcpy(command, map, sizeof(command));
	fwrite(comment, sizeof(comment), 1, f);
	fwrite(command, sizeof(command), 1, f);
	fwrite(name, sizeof(name), 1, f);
	fwrite(value, sizeof(value), 1, f);
	if (mode)
	{
		memset(name, 0, sizeof(name));
		Q_strlcpy(name, mode, sizeof(name));
		fwrite(name, sizeof(name), 1, f);
		fwrite(value, sizeof(value), 1, f);
	}
	fclose(f);
	assert(!utime(path, &when));
}

static void
Expect(const char *slot, const char *title)
{
	char found[MAX_QPATH] = "", comment[32] = "";
	qboolean any = SV_NewestSoloSave(found, sizeof(found), comment, sizeof(comment));

	if (any != (slot != NULL) || (any && (strcmp(found, slot) || strcmp(comment, title))))
	{
		fprintf(stderr, "expected %s, found %s '%s'\n", slot ? slot : "nothing", any ? found : "nothing", comment);
		abort();
	}
}

int
main(int argc, char **argv)
{
	char path[MAX_OSPATH];

	assert(argc == 2);
	folder = argv[1];
	Expect(NULL, NULL); /* no folder at all */
	Com_sprintf(path, sizeof(path), "%s/save", folder);
	assert(!mkdir(path, 0700));
	Expect(NULL, NULL);

	/* Not ours: the working copy, co-op, a match, and what is broken. */
	Write("current", "ENTERING Nowhere", "pp_a", NULL, 0);
	Write("coopauto", "ENTERING Together", "pp_a", "coop", 0);
	Write("save9", "ENTERING Old co-op", "pp_a", "coop", 0);
	Write("save8", "ENTERING Match", "pp_a", "deathmatch", 0);
	Write("save7", "ENTERING No map", "", NULL, 0);
	Write("bad name", "ENTERING Bad", "pp_a", NULL, 0);
	Com_sprintf(path, sizeof(path), "%s/save/save6", folder);
	mkdir(path, 0700);
	Q_strlcat(path, "/server.ssv", sizeof(path));
	fclose(fopen(path, "wb"));
	Expect(NULL, NULL);

	/* The one written last, whichever kind it is. */
	Write("save0", "ENTERING Green Army Base", "pp_a", NULL, 500);
	Expect("save0", "ENTERING Green Army Base");
	Write("save12", "19:05 12/25  Garden", "pp_b", NULL, 300);
	Expect("save12", "19:05 12/25  Garden");
	Write("quick", "19:09 12/25  Sandbox Assault", "pp_c", NULL, 100);
	Expect("quick", "19:09 12/25  Sandbox Assault");
	Write("save0", "ENTERING Swing Extraction", "pp_d", NULL, 50);
	Expect("save0", "ENTERING Swing Extraction");

	/* A save cut off while it was replaced is still there under another name. */
	char other[MAX_OSPATH];
	Com_sprintf(path, sizeof(path), "%s/save/save0", folder);
	Com_sprintf(other, sizeof(other), "%s/save/save0.previous", folder);
	assert(!rename(path, other));
	Expect("save0", "ENTERING Swing Extraction");
	puts("Continue finds the solo save written last");
	return 0;
}
