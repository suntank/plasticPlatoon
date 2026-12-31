/* Profile files are shared between seats and independent of campaign saves. */
enum
{
	SPLIT_PROFILE_NAME,
	SPLIT_PROFILE_INVERT,
	SPLIT_PROFILE_SPEED,
	SPLIT_PROFILE_MAPPINGS,
	SPLIT_PROFILE_COLOR,
	SPLIT_PROFILE_VOICE,
	SPLIT_PROFILE_PREVIEW,
	SPLIT_PROFILE_PRESET,
	SPLIT_PROFILE_SAVE,
	SPLIT_PROFILE_LOAD,
	SPLIT_PROFILE_BACK,
	SPLIT_PROFILE_ROWS
};

enum
{
	SPLIT_MAPPINGS_RESET = SS_PAD_ACTIONS - SS_PAD_FIRE,
	SPLIT_MAPPINGS_BACK,
	SPLIT_MAPPINGS_ROWS
};

enum { SPLIT_OPTIONS_PAGE, SPLIT_MAPPINGS_PAGE, SPLIT_NAME_PAGE };

typedef struct
{
	ss_player_profile_t settings;
	char skin[MAX_QPATH];
} split_profile_save_t;

static char s_split_presets[SS_MAX_LOCAL_PLAYERS][sizeof(((ss_player_profile_t *)0)->name)];

static const char *split_option_labels[] = {
	"Name", "Invert Y", "Look speed", "Button map", "Color", "Voice", "Preview voice",
	"Profile slot", "Save profile", "Load profile", "Back"
};
static const char *split_pitch_names[] = {"Default", "Off", "On"};
static const char *split_speed_names[] = {"Default", "Slow", "Fast", "Very fast"};
static const char split_profile_header[] = "PP_SPLIT_PROFILE 1";
static const char split_profile_hex[] = "0123456789abcdef";
static const char split_name_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_.";
#define SPLIT_NAME_COLUMNS 8
#define SPLIT_NAME_ROWS ((int)(sizeof(split_name_chars) - 1) / SPLIT_NAME_COLUMNS)

static void
SplitProfile_Path(char *path, size_t size, int preset, const char *suffix)
{
	Com_sprintf(path, size, "%s/splitprofiles/profile%d.txt%s", FS_Gamedir(), preset + 1, suffix);
}

static qboolean
SplitProfile_ReadLine(FILE *file, char *line, int size)
{
	if (!fgets(line, size, file))
	{
		return false;
	}
	size_t end = strcspn(line, "\r\n");
	if (!line[end])
	{
		return false;
	}
	line[end] = '\0';
	return true;
}

static qboolean
SplitProfile_ReadFile(const char *path, split_profile_save_t *saved)
{
	FILE *file = Q_fopen(path, "r");
	char line[MAX_QPATH + 2];
	char settings[8];
	char buttons[SS_PAD_BUTTON_COUNT + 3];
	split_profile_save_t loaded = {0};

	if (!file)
	{
		return false;
	}
	qboolean valid = SplitProfile_ReadLine(file, line, sizeof(line)) &&
		!strcmp(line, split_profile_header) &&
		SplitProfile_ReadLine(file, line, sizeof(line)) &&
		strlen(line) < sizeof(loaded.settings.name) && line[strspn(line, " ")];
	if (valid)
	{
		for (const char *c = line; *c; ++c)
		{
			valid &= SplitScreenLobby_NameChar((unsigned char)*c);
		}
		Q_strlcpy(loaded.settings.name, line, sizeof(loaded.settings.name));
	}
	valid = valid && SplitProfile_ReadLine(file, line, sizeof(line)) &&
		strlen(line) < sizeof(loaded.skin) &&
		SplitProfile_ReadLine(file, settings, sizeof(settings)) && /* Older profiles store only pitch and speed. */
		(strlen(settings) == 3 || (strlen(settings) == 5 && settings[3] == ' ' &&
			settings[4] >= '0' && settings[4] <= '0' + PP_SOLDIER_VOICES)) &&
		settings[0] >= '0' && settings[0] < '0' + ARRLEN(split_pitch_names) &&
		settings[1] == ' ' && settings[2] >= '0' && settings[2] < '0' + ARRLEN(split_speed_names) &&
		SplitProfile_ReadLine(file, buttons, sizeof(buttons)) &&
		strlen(buttons) == SS_PAD_BUTTON_COUNT;
	fclose(file);
	if (!valid)
	{
		return false;
	}
	Q_strlcpy(loaded.skin, line, sizeof(loaded.skin));
	loaded.settings.invert_y = settings[0] - '0';
	loaded.settings.look_speed = settings[2] - '0';
	loaded.settings.voice = strlen(settings) == 5 ? settings[4] - '0' : 0;
	for (int i = 0; i < SS_PAD_BUTTON_COUNT; ++i)
	{
		const char *digit = strchr(split_profile_hex, buttons[i]);
		if (!digit || digit - split_profile_hex >= SS_PAD_ACTIONS ||
			(*digit != '0' && !SS_ValidPadBindingKey(K_JOY_FIRST_BTN + i)))
		{
			return false;
		}
		loaded.settings.buttons[i] = digit - split_profile_hex;
	}
	*saved = loaded;
	return true;
}

static qboolean
SplitProfile_Load(int preset, split_profile_save_t *saved)
{
	char path[MAX_OSPATH];
	SplitProfile_Path(path, sizeof(path), preset, "");
	if (SplitProfile_ReadFile(path, saved))
	{
		return true;
	}
	SplitProfile_Path(path, sizeof(path), preset, ".previous");
	return SplitProfile_ReadFile(path, saved);
}

static qboolean
SplitProfile_Save(int preset, const ss_local_player_t *slot)
{
	char path[MAX_OSPATH], previous[MAX_OSPATH], pending[MAX_OSPATH];
	char buttons[SS_PAD_BUTTON_COUNT + 1];
	unsigned int nonce;
	if (!Sys_RandomBytes(&nonce, sizeof(nonce)))
	{
		return false;
	}
	SplitProfile_Path(path, sizeof(path), preset, "");
	SplitProfile_Path(previous, sizeof(previous), preset, ".previous");
	SplitProfile_Path(pending, sizeof(pending), preset, va(".%08x.new", nonce));
	FS_CreatePath(pending);
	FILE *file = Q_fopen(pending, "w");
	if (!file)
	{
		return false;
	}
	for (int i = 0; i < SS_PAD_BUTTON_COUNT; ++i)
	{
		buttons[i] = split_profile_hex[slot->profile.buttons[i]];
	}
	buttons[SS_PAD_BUTTON_COUNT] = '\0';
	int written = fprintf(file, "%s\n%s\n%s\n%d %d %d\n%s\n", split_profile_header,
		slot->profile.name, slot->skin, slot->profile.invert_y, slot->profile.look_speed,
		slot->profile.voice, buttons);
	int closed = fclose(file);
	if (written >= 0 && !closed)
	{
		if (!Sys_Rename(pending, path))
		{
			Sys_Remove(previous);
			return true;
		}
		/* The Windows rename cannot replace an existing file. Publish the
		 * replacement after moving the current profile to a recovery path. */
		#ifdef _WIN32
		Sys_Remove(previous);
		if (!Sys_Rename(path, previous))
		{
			if (!Sys_Rename(pending, path))
			{
				Sys_Remove(previous);
				return true;
			}
			Sys_Rename(previous, path);
		}
		#endif
	}
	Sys_Remove(pending);
	return false;
}

static void
SplitProfile_Notice(ss_local_player_t *slot, const char *message)
{
	ss_profile_menu_t *menu = &slot->profile_menu;

	Q_strlcpy(menu->notice, message, sizeof(menu->notice));
	menu->notice_until = cls.realtime + 3500;
}

void
M_SplitProfile_Open(ss_local_player_t *slot, int device)
{
	ss_profile_menu_t *menu = &slot->profile_menu;

	memset(menu, 0, sizeof(*menu));
	menu->open = true;
	menu->device = device;
	menu->preset = slot->local_index;
	for (int i = 0; i < SS_MAX_LOCAL_PLAYERS; ++i)
	{
		split_profile_save_t saved;
		Q_strlcpy(s_split_presets[i], SplitProfile_Load(i, &saved) ? saved.settings.name : "",
			sizeof(s_split_presets[i]));
	}
}

/* The lobby already has a model catalog. Reopen it on demand during play. */
static void
SplitProfile_SelectColor(ss_local_player_t *slot, const char *skin, int direction)
{
	qboolean in_session = SS_IsSessionActive();

	if (in_session && !SplitScreenLobby_ScanSoldier())
	{
		return;
	}
	int count = s_skinnames[s_splitscreen_soldier].num;
	int index = SplitScreenLobby_FindSoldierSkin(skin ? skin : slot->skin);
	if (!skin && count > 0)
	{
		index = (Q_max(0, index) + direction + count) % count;
	}
	if (index >= 0)
	{
		slot->model_index = s_splitscreen_soldier;
		slot->skin_index = index;
		SplitScreenLobby_SyncSlotModelSkin(slot->local_index);
	}
	if (in_session)
	{
		PlayerModelFree();
	}
}

static const char *
SplitProfile_RowValue(const ss_local_player_t *slot, int row)
{
	switch (row)
	{
		case SPLIT_PROFILE_NAME: return slot->profile.name;
		case SPLIT_PROFILE_INVERT: return split_pitch_names[slot->profile.invert_y];
		case SPLIT_PROFILE_SPEED: return split_speed_names[slot->profile.look_speed];
		case SPLIT_PROFILE_VOICE: return voice_names[slot->profile.voice];
		case SPLIT_PROFILE_COLOR: return slot->team != PP_TEAM_AUTO ? "Team locked" : slot->skin;
		case SPLIT_PROFILE_PRESET:
		{
			int preset = slot->profile_menu.preset;
			return va("%d  %s", preset + 1, s_split_presets[preset][0] ?
				s_split_presets[preset] : "Empty");
		}
		default: return NULL;
	}
}

void
M_SplitProfile_Draw(const ss_local_player_t *slot, int x, int y, int w, int h)
{
	const ss_profile_menu_t *menu = &slot->profile_menu;
	const char *tv = getenv("GAMEBIRD_TV_MODE");
	qboolean tv_pixels = tv && !strcmp(tv, "1") && w >= 240 && h >= 180;
	float scale = tv_pixels ? 2.0f : Q_max(1.0f, Q_min(w / 245.0f, h / 155.0f));
	int glyph = (int)ceilf(8 * scale);
	int inset = Q_max(4, glyph / 2);
	int content_width = Q_min(w, 44 * glyph);
	int left = x + (w - content_width) / 2 + inset;
	int width = content_width - 2 * inset;
	int top = y + inset + glyph + 2;
	int footer = y + h - inset - glyph;
	qboolean mappings = menu->page == SPLIT_MAPPINGS_PAGE;
	qboolean editing_name = menu->page == SPLIT_NAME_PAGE;
	qboolean connected = SS_IsDeviceConnected(slot->device_index);
	const char *heading = editing_name ? "Name" : mappings ? "Buttons" : "Options";
	const char *hint = NULL;

	Draw_Fill(x, y, w, h, PP_UI_EDGE);
	if (width < 8 * glyph || footer - top < glyph + 2)
	{
		return;
	}
	Draw_Fill(x + 1, y + 1, w - 2, h - 2, PP_UI_SURFACE);
	SplitScreenLobby_DrawText(left, y + inset, width, va("P%d %s", slot->local_index + 1, heading),
		scale, true);

	if (editing_name)
	{
		const char *done = menu->device == 1 ? "Enter: Done" : "Start: Done";
		const char *edit = menu->device == 1 ? "Esc: Back" : "Y: Delete";
		int cell = width / SPLIT_NAME_COLUMNS;
		int row_top = top + glyph;
		int grid_bottom = footer;
		qboolean wide_hint = width >= 23 * glyph;

		if (!wide_hint && footer - row_top >= 2 * glyph)
		{
			grid_bottom -= glyph;
			SplitScreenLobby_DrawText(left, grid_bottom, width,
				split_name_chars[menu->character] == ' ' ? "Space" : edit, scale, false);
		}
		int hidden = Q_max(0, (int)strlen(menu->name) - width / glyph);
		SplitScreenLobby_DrawText(left, top, width, menu->name + hidden, scale, false);
		int row_height = Q_clamp((grid_bottom - row_top) / SPLIT_NAME_ROWS, glyph, 3 * glyph);
		int visible = Q_min(SPLIT_NAME_ROWS, (grid_bottom - row_top) / row_height);
		int first = Q_clamp(menu->character / SPLIT_NAME_COLUMNS - visible / 2,
			0, SPLIT_NAME_ROWS - visible);
		for (int i = first * SPLIT_NAME_COLUMNS; i < (first + visible) * SPLIT_NAME_COLUMNS; ++i)
		{
			char character[] = {split_name_chars[i], '\0'};
			const char *label = character[0] == ' ' ? (cell >= 2 * glyph ? "SP" : "+") : character;
			int cell_x = left + i % SPLIT_NAME_COLUMNS * cell;
			int cell_y = row_top + (i / SPLIT_NAME_COLUMNS - first) * row_height;
			qboolean selected = i == menu->character;
			Draw_Fill(cell_x, cell_y, cell - 1, row_height - 1, selected ? PP_UI_FOCUS : PP_UI_ROW);
			SplitScreenLobby_DrawText(cell_x + (cell - (int)strlen(label) * glyph) / 2,
				cell_y + (row_height - glyph) / 2, cell, label, scale, selected);
		}
		hint = wide_hint ? va("%s / %s", done, edit) : done;
	}
	else
	{
		int row = mappings ? menu->mapping : menu->row;
		int rows = mappings ? SPLIT_MAPPINGS_ROWS : SPLIT_PROFILE_ROWS;
		int row_height = Q_clamp((footer - top) / rows, glyph + (tv_pixels ? 6 : 1), 2 * glyph);
		int visible = Q_min(rows, (footer - top) / row_height);
		int first = Q_clamp(row - visible / 2, 0, rows - visible);
		qboolean two_columns = width >= 25 * glyph;
		int text_width = width - 4 - glyph;

		for (int i = first; i < first + visible; ++i)
		{
			int row_y = top + (i - first) * row_height;
			int text_y = row_y + (row_height - glyph) / 2;
			const char *label, *value = NULL;
			char button[32] = "";
			if (mappings)
			{
				label = i == SPLIT_MAPPINGS_BACK ? "Back" :
					i == SPLIT_MAPPINGS_RESET ? "Reset map" : SS_PadActionName(SS_PAD_FIRE + i);
				if (i < SPLIT_MAPPINGS_RESET)
				{
					int key = SS_PadActionKey(slot, SS_PAD_FIRE + i);
					if (key >= 0)
					{
						M_CompactAppendBindingName(button, sizeof(button), key, true, slot->device_index - 2);
					}
					value = button[0] ? button : "--";
				}
			}
			else
			{
				label = split_option_labels[i];
				value = SplitProfile_RowValue(slot, i);
				if (!two_columns)
				{
					switch (i)
					{
						case SPLIT_PROFILE_PRESET: label = "Preset"; break;
						case SPLIT_PROFILE_SAVE: label = "Save"; break;
						case SPLIT_PROFILE_LOAD: label = "Load"; break;
					}
				}
			}
			Draw_Fill(left, row_y, width, row_height - 1, row == i ? PP_UI_FOCUS : PP_UI_ROW);
			int label_width = two_columns && value ? text_width * 56 / 100 : text_width;
			SplitScreenLobby_DrawText(left + 2, text_y, label_width, label, scale, row == i);
			if (value && two_columns)
			{
				SplitScreenLobby_DrawText(left + 2 + label_width, text_y, text_width - label_width,
					value, scale, false);
			}
			else if (value && row == i && connected && !menu->capture &&
				cls.realtime >= menu->notice_until)
			{
				SplitScreenLobby_DrawText(left, footer, width, value,
					tv_pixels && strlen(value) * glyph > (size_t)width ? 1 : scale, false);
			}
			if (i == first && first > 0)
			{
				SplitScreenLobby_DrawText(left + width - glyph, text_y, glyph, "^", scale, true);
			}
			if (i == first + visible - 1 && i < rows - 1)
			{
				SplitScreenLobby_DrawText(left + width - glyph, text_y, glyph, "v", scale, true);
			}
		}
		if (menu->capture)
		{
			hint = width >= 28 * glyph ? "Press button / Start cancels" :
				tv_pixels ? "Start to cancel" : "Press button";
		}
	}

	if (cls.realtime < menu->notice_until)
	{
		hint = menu->notice;
	}
	if (!connected)
	{
		hint = "Reconnect";
	}
	if (hint)
	{
		SplitScreenLobby_DrawText(left, footer, width, hint,
			tv_pixels && strlen(hint) * glyph > (size_t)width ? 1 : scale, true);
	}
}

static const char *
SplitProfile_EditName(ss_local_player_t *slot, int device, int key, int menu_key)
{
	ss_profile_menu_t *menu = &slot->profile_menu;
	size_t length = strlen(menu->name);
	int character = 0;
	switch (menu_key)
	{
		case K_BTN_BACK:
		case K_ESCAPE:
			menu->page = SPLIT_OPTIONS_PAGE;
			menu->notice_until = 0;
			return menu_out_sound;
		case K_UPARROW: menu->character -= SPLIT_NAME_COLUMNS; break;
		case K_DOWNARROW: menu->character += SPLIT_NAME_COLUMNS; break;
		case K_LEFTARROW: menu->character--; break;
		case K_RIGHTARROW: menu->character++; break;
		case K_BACKSPACE:
			if (length)
			{
				menu->name[length - 1] = '\0';
			}
			return menu_move_sound;
		case K_ENTER:
			if (device != 1 && key != K_BTN_START)
			{
				character = split_name_chars[menu->character];
				break;
			}
			/* Enter on the keyboard and Start on a pad commit the draft. */
			/* fall through */
		case K_BTN_START:
			if (strspn(menu->name, " ") == length)
			{
				SplitProfile_Notice(slot, "Enter a name");
				return menu_move_sound;
			}
			Q_strlcpy(slot->profile.name, menu->name, sizeof(slot->profile.name));
			SS_ApplyProfileUserinfo(slot);
			menu->page = SPLIT_OPTIONS_PAGE;
			menu->notice_until = 0;
			return menu_in_sound;
		default:
			if (device == 1 && SplitScreenLobby_NameChar(key))
			{
				character = key;
			}
			break;
	}
	int cells = SPLIT_NAME_ROWS * SPLIT_NAME_COLUMNS;
	menu->character = (menu->character + cells) % cells;
	if (character && length < sizeof(menu->name) - 1)
	{
		menu->name[length] = character;
		menu->name[length + 1] = '\0';
	}
	return menu_move_sound;
}

const char *
M_SplitProfile_Key(ss_local_player_t *slot, int device, int key, int menu_key)
{
	ss_profile_menu_t *menu = &slot->profile_menu;
	if (device != slot->device_index && device != menu->device)
	{
		return NULL;
	}
	if (menu->page == SPLIT_NAME_PAGE)
	{
		return SplitProfile_EditName(slot, device, key, menu_key);
	}
	if (menu->capture)
	{
		if (key == K_BTN_START || key == K_BTN_BACK || key == K_ESCAPE)
		{
			menu->capture = false;
			return menu_out_sound;
		}
		if (device == slot->device_index && SS_ValidPadBindingKey(key))
		{
			SS_BindPadAction(slot, SS_PAD_FIRE + menu->mapping, key);
			menu->capture = false;
			return menu_in_sound;
		}
		return NULL;
	}

	qboolean confirm = menu_key == K_ENTER;
	int direction = menu_key == K_LEFTARROW ? -1 : 1;
	if (menu->page == SPLIT_MAPPINGS_PAGE)
	{
		if (menu_key == K_ESCAPE || key == K_BTN_BACK ||
			(confirm && menu->mapping == SPLIT_MAPPINGS_BACK))
		{
			menu->page = SPLIT_OPTIONS_PAGE;
			return menu_out_sound;
		}
		if (menu_key == K_UPARROW || menu_key == K_DOWNARROW)
		{
			menu->mapping = (menu->mapping + SPLIT_MAPPINGS_ROWS +
				(menu_key == K_UPARROW ? -1 : 1)) % SPLIT_MAPPINGS_ROWS;
		}
		else if (confirm && menu->mapping == SPLIT_MAPPINGS_RESET)
		{
			memset(slot->profile.buttons, 0, sizeof(slot->profile.buttons));
		}
		else if (confirm)
		{
			menu->capture = true;
			menu->notice_until = 0;
		}
		return menu_move_sound;
	}

	if (menu_key == K_ESCAPE || key == K_BTN_BACK ||
		(confirm && menu->row == SPLIT_PROFILE_BACK))
	{
		menu->open = false;
		return menu_out_sound;
	}
	if (menu_key == K_UPARROW || menu_key == K_DOWNARROW)
	{
		int step = (menu_key == K_UPARROW ? -1 : 1);
		menu->row = (menu->row + SPLIT_PROFILE_ROWS + step) % SPLIT_PROFILE_ROWS;
		if (slot->team != PP_TEAM_AUTO && menu->row == SPLIT_PROFILE_COLOR)
		{
			menu->row = (menu->row + SPLIT_PROFILE_ROWS + step) % SPLIT_PROFILE_ROWS;
		}
		menu->overwrite = false;
		return menu_move_sound;
	}
	if (!confirm && menu_key != K_LEFTARROW && menu_key != K_RIGHTARROW)
	{
		return NULL;
	}
	int preset = menu->preset;
	switch (menu->row)
	{
		case SPLIT_PROFILE_NAME:
			if (confirm)
			{
				menu->page = SPLIT_NAME_PAGE;
				menu->character = 0;
				menu->notice_until = 0;
				Q_strlcpy(menu->name, slot->profile.name, sizeof(menu->name));
			}
			break;
		case SPLIT_PROFILE_INVERT:
			slot->profile.invert_y = (slot->profile.invert_y + direction + 3) % 3;
			break;
		case SPLIT_PROFILE_SPEED:
			slot->profile.look_speed = (slot->profile.look_speed + direction + 4) % 4;
			break;
		case SPLIT_PROFILE_MAPPINGS:
			if (confirm && slot->device_index >= 2)
			{
				menu->page = SPLIT_MAPPINGS_PAGE;
				menu->mapping = 0;
			}
			else if (confirm)
			{
				SplitProfile_Notice(slot, "Pad required");
			}
			break;
		case SPLIT_PROFILE_COLOR:
			if (slot->team != PP_TEAM_AUTO)
			{
				SplitProfile_Notice(slot, "Team locked");
				break;
			}
			SplitProfile_SelectColor(slot, NULL, direction);
			SS_ApplyProfileUserinfo(slot);
			break;
		case SPLIT_PROFILE_VOICE:
			slot->profile.voice = (slot->profile.voice + direction + PP_SOLDIER_VOICES + 1) %
				(PP_SOLDIER_VOICES + 1);
			SS_ApplyProfileUserinfo(slot);
			break;
		case SPLIT_PROFILE_PREVIEW:
			if (confirm)
			{
				int playernum = slot->local_index ? slot->playernum : cl.playernum;
				PreviewVoice(slot->profile.voice, cls.state == ca_active && playernum >= 0 ?
					playernum : slot->local_index);
				return NULL;
			}
			break;
		case SPLIT_PROFILE_PRESET:
			menu->preset = (preset + direction + SS_MAX_LOCAL_PLAYERS) % SS_MAX_LOCAL_PLAYERS;
			break;
		case SPLIT_PROFILE_SAVE:
			if (!confirm)
			{
				break;
			}
			if (s_split_presets[preset][0] && !menu->overwrite)
			{
				menu->overwrite = true;
				SplitProfile_Notice(slot, "Again: save");
			}
			else if (SplitProfile_Save(preset, slot))
			{
				/* Invalidate another seat's pending confirmation of the old file. */
				for (int i = 0; i < SS_GetPlayerCount(); ++i)
				{
					ss_profile_menu_t *other = &SS_GetSlot(i)->profile_menu;
					if (other->preset == preset)
					{
						other->overwrite = false;
					}
				}
				Q_strlcpy(s_split_presets[preset], slot->profile.name,
					sizeof(s_split_presets[preset]));
				SplitProfile_Notice(slot, "Profile saved");
			}
			else
			{
				SplitProfile_Notice(slot, "Save failed");
			}
			break;
		case SPLIT_PROFILE_LOAD:
			if (confirm)
			{
				split_profile_save_t saved;
				if (SplitProfile_Load(preset, &saved))
				{
					slot->profile = saved.settings;
					SplitProfile_SelectColor(slot, saved.skin, 0);
					SS_ApplyProfileUserinfo(slot);
					SplitProfile_Notice(slot, "Profile loaded");
				}
				else
				{
					SplitProfile_Notice(slot, "No profile");
				}
			}
			break;
	}
	return menu_move_sound;
}
