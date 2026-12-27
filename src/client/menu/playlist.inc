/* Competitive match setup. Keep the host's preferences separate from the
 * running server until Begin (or the split-screen host's Start). */
static const struct {
	const char *title, *map;
} playlist_maps[] = {
	{"Sandbox", "pp_sandbox2"},
	{"Tile Tide", "pp_tile_tide"},
	{"Toy Room", "pp_playroom"},
};

enum { PLAYLIST_ORDERED, PLAYLIST_RANDOM, PLAYLIST_REPEAT };
static const char *playlist_modes[] = {"In order", "Random", "Repeat one", NULL};
static menuframework_s playlist_menu;
static menulist_s playlist_mode;
static menuaction_s playlist_action, playlist_done;
static menuaction_s playlist_rows[ARRLEN(playlist_maps)];
static int playlist_order[ARRLEN(playlist_maps)], playlist_count, playlist_repeat;
static qboolean playlist_available[ARRLEN(playlist_maps)];

static int
Playlist_Position(int map)
{
	for (int i = 0; i < playlist_count; ++i)
		if (playlist_order[i] == map) return i;
	return -1;
}

static void
Playlist_MapList(char *list, int size)
{
	list[0] = '\0';
	for (int i = 0; i < playlist_count; ++i)
	{
		if (i) Q_strlcat(list, " ", size);
		Q_strlcat(list, playlist_maps[playlist_order[i]].map, size);
	}
}

static const char *
Playlist_Summary(void *self)
{
	if (!playlist_count) return "<no maps>";
	if (playlist_mode.curvalue == PLAYLIST_REPEAT)
		return va("Repeat %s", playlist_maps[playlist_repeat].title);
	if (playlist_count == 1) return playlist_maps[playlist_order[0]].title;
	return va("%s (%d maps)", playlist_modes[playlist_mode.curvalue], playlist_count);
}

static void
Playlist_DrawSummary(void *self)
{
	menucommon_s *item = self;
	Menu_DrawString(item->parent->x + RCOLUMN_OFFSET * SCR_GetMenuScale(),
		item->parent->y + item->y, Playlist_Summary(self));
}

static void
Playlist_UpdateRows(void)
{
	static char labels[ARRLEN(playlist_maps)][48];
	static const char *hints[] = {
		"Play in numbered order, then loop",
		"Pick a different map each match",
		"Choose one map to play on repeat",
	};
	playlist_mode.generic.statusbar = hints[playlist_mode.curvalue];
	for (int i = 0; i < ARRLEN(playlist_maps); ++i)
	{
		menucommon_s *row = &playlist_rows[i].generic;
		const char *mark;
		int pos = Playlist_Position(i);
		if (!playlist_available[i])
		{
			mark = " - ";
			row->statusbar = "Map not installed";
		}
		else if (playlist_mode.curvalue == PLAYLIST_REPEAT)
		{
			mark = i == playlist_repeat ? "(*)" : "( )";
			row->statusbar = "Select the map to repeat";
		}
		else if (pos < 0)
		{
			mark = "[ ]";
			row->statusbar = "Add to playlist";
		}
		else
		{
			qboolean ordered = playlist_mode.curvalue == PLAYLIST_ORDERED;
			mark = ordered ? va("[%d]", pos + 1) : "[x]";
			row->statusbar = playlist_count == 1 ? "Add another map before removing" :
				ordered ? "Left/right moves, select removes" : "Remove from playlist";
		}
		Com_sprintf(labels[i], sizeof(labels[i]), "%s  %s", mark, playlist_maps[i].title);
		row->name = labels[i];
	}
}

static void
Playlist_Changed(void *self)
{
	char list[MAX_STRING_CHARS];
	if (playlist_count)
	{
		Playlist_MapList(list, sizeof(list));
		Cvar_Set("pp_playlist", list);
		Cvar_SetValue("pp_playlist_mode", playlist_mode.curvalue);
		Cvar_Set("pp_repeat_map", playlist_maps[playlist_repeat].map);
	}
	Playlist_UpdateRows();
}

static void
Playlist_Toggle(void *self)
{
	menucommon_s *row = self;
	int map = row->localdata[0];
	int pos = Playlist_Position(map);
	if (!playlist_available[map]) return;
	if (playlist_mode.curvalue == PLAYLIST_REPEAT)
		playlist_repeat = map;
	else if (pos < 0)
		playlist_order[playlist_count++] = map;
	else if (playlist_count > 1)
	{
		--playlist_count;
		memmove(&playlist_order[pos], &playlist_order[pos + 1],
			(playlist_count - pos) * sizeof(playlist_order[0]));
	}
	Playlist_Changed(NULL);
}

static void
Playlist_Done(void *self)
{
	M_PopMenu();
}

static void
Playlist_Draw(void)
{
	StartServer_DrawMenu(&playlist_menu);
}

static const char *
Playlist_Key(int key)
{
	menucommon_s *row = Menu_ItemAtCursor(&playlist_menu);
	int direction = Key_GetMenuKey(key);
	if (row == &playlist_mode.generic && direction == K_ENTER)
	{
		playlist_mode.curvalue = (playlist_mode.curvalue + 1) % (PLAYLIST_REPEAT + 1);
		Playlist_Changed(NULL);
		return menu_move_sound;
	}
	if (row && row->callback == Playlist_Toggle && playlist_mode.curvalue == PLAYLIST_ORDERED &&
		(direction == K_LEFTARROW || direction == K_RIGHTARROW))
	{
		int map = row->localdata[0];
		int pos = Playlist_Position(map);
		int dest = pos + (direction == K_LEFTARROW ? -1 : 1);
		if (pos >= 0 && dest >= 0 && dest < playlist_count)
		{
			playlist_order[pos] = playlist_order[dest];
			playlist_order[dest] = map;
			Playlist_Changed(NULL);
			return menu_move_sound;
		}
		return NULL;
	}
	return Default_MenuKey(&playlist_menu, key);
}

static void
Playlist_Open(void *self)
{
	playlist_menu = (menuframework_s){
		.x = (int)(viddef.width * 0.42f), .title = "MAP PLAYLIST",
		.subtitle = "MATCH SETTINGS", .draw = Playlist_Draw, .key = Playlist_Key,
	};
	playlist_mode.generic = (menucommon_s){
		.type = MTYPE_SPINCONTROL, .name = "playback", .callback = Playlist_Changed,
	};
	playlist_mode.itemnames = playlist_modes;
	Menu_AddItem(&playlist_menu, &playlist_mode);
	for (int i = 0; i < ARRLEN(playlist_maps); ++i)
	{
		playlist_rows[i].generic = (menucommon_s){
			.type = MTYPE_ACTION, .flags = QMF_LEFT_JUSTIFY | (playlist_available[i] ? 0 : QMF_GRAYED),
			.localdata = {i}, .y = 26 + 18 * i, .callback = Playlist_Toggle,
		};
		Menu_AddItem(&playlist_menu, &playlist_rows[i]);
	}
	playlist_done.generic = (menucommon_s){
		.type = MTYPE_ACTION, .flags = QMF_LEFT_JUSTIFY, .name = "Done",
		.y = 34 + 18 * ARRLEN(playlist_maps), .callback = Playlist_Done,
		.statusbar = "Return to match settings",
	};
	Menu_AddItem(&playlist_menu, &playlist_done);
	Playlist_UpdateRows();
	Menu_Center(&playlist_menu);
	M_PushMenu(&playlist_menu);
}

static void
Playlist_Init(void)
{
	char list[MAX_STRING_CHARS], *save = NULL;
	int first = -1;
	playlist_count = 0;
	playlist_repeat = -1;
	const char *repeat = Cvar_Get("pp_repeat_map", "", CVAR_ARCHIVE)->string;
	for (int i = 0; i < ARRLEN(playlist_maps); ++i)
	{
		playlist_available[i] = FS_LoadFile(va("maps/%s.bsp", playlist_maps[i].map), NULL) > 0;
		if (!playlist_available[i]) continue;
		if (first < 0) first = i;
		if (!Q_stricmp(repeat, playlist_maps[i].map)) playlist_repeat = i;
	}
	/* Only accept installed catalogue entries, even for hand-edited configs. */
	Q_strlcpy(list, Cvar_Get("pp_playlist", "", CVAR_ARCHIVE)->string, sizeof(list));
	for (char *map = Q_strtok(list, " ", &save); map; map = Q_strtok(NULL, " ", &save))
		for (int i = 0; i < ARRLEN(playlist_maps); ++i)
			if (playlist_available[i] && !Q_stricmp(map, playlist_maps[i].map) && Playlist_Position(i) < 0)
				playlist_order[playlist_count++] = i;
	if (!playlist_count && first >= 0) playlist_order[playlist_count++] = first;
	if (playlist_repeat < 0 && playlist_count) playlist_repeat = playlist_order[0];
	int mode = Cvar_Get("pp_playlist_mode", "0", CVAR_ARCHIVE)->value;
	playlist_mode.curvalue = Q_clamp(mode, PLAYLIST_ORDERED, PLAYLIST_REPEAT);
	playlist_action.generic = (menucommon_s){
		.type = MTYPE_ACTION, .name = "playlist", .flags = QMF_GRAYED,
		.callback = Playlist_Open, .statusbar = "Edit maps and playback order",
		.ownerdraw = Playlist_DrawSummary, .compact_value = Playlist_Summary,
	};
}

/* For someone who never chose any: each map in turn. */
static void
Playlist_All(void)
{
	for (int i = 0; i < ARRLEN(playlist_maps); ++i)
		if (playlist_available[i] && Playlist_Position(i) < 0)
			playlist_order[playlist_count++] = i;
}

static qboolean
Playlist_Configure(ss_match_config_t *config)
{
	if (!playlist_count) return false;
	config->random_maps = playlist_mode.curvalue == PLAYLIST_RANDOM;
	config->repeat_map = playlist_mode.curvalue == PLAYLIST_REPEAT;
	int start = config->random_maps ? (randk() + (unsigned)Sys_Milliseconds()) % playlist_count : 0;
	int map = config->repeat_map ? playlist_repeat : playlist_order[start];
	Q_strlcpy(config->startmap, playlist_maps[map].map, sizeof(config->startmap));
	Q_strlcpy(config->map_title, playlist_maps[map].title, sizeof(config->map_title));
	if (config->repeat_map)
		Q_strlcpy(config->maplist, config->startmap, sizeof(config->maplist));
	else
		Playlist_MapList(config->maplist, sizeof(config->maplist));
	return true;
}
