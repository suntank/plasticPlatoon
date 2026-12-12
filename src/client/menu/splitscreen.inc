/*
 * Local multiplayer setup. Kept separate from the single-cursor menus, while
 * reusing their model catalogue and match launcher. All drawing uses physical
 * pixels and one fitted scale; gameplay viewport geometry is independent.
 */

enum
{
	SS_LOBBY_DEVICE,
	SS_LOBBY_OPTIONS,
	SS_LOBBY_COLOR,
	SS_LOBBY_READY,
	SS_LOBBY_ROWS
};

static menuframework_s s_splitscreen_lobby_menu;
static int s_splitscreen_lobby_cursor[SS_MAX_LOCAL_PLAYERS];
static int s_splitscreen_keyboard_slot;
static int s_splitscreen_soldier;
static char s_splitscreen_notice[96];
static int s_splitscreen_notice_until;
static void SplitProfile_Notice(ss_local_player_t *slot, const char *message);

static void
SplitScreenLobby_Notice(const char *message)
{
	Q_strlcpy(s_splitscreen_notice, message, sizeof(s_splitscreen_notice));
	s_splitscreen_notice_until = cls.realtime + 3500;
}

static void
SplitScreenLobby_Close(void)
{
	PlayerModelFree();
	SS_EndLobby();
	SS_ClearPendingMatch();
}

static const char *
SplitScreenLobby_MatchTitle(const ss_match_config_t *match)
{
	if (match->save_slot[0])
	{
		return match->save_title;
	}
	if (match->coop)
	{
		return "New campaign";
	}
	return match->map_title[0] ? match->map_title : match->startmap;
}

static void
SplitScreenLobby_SyncSlotModelSkin(int slot_index)
{
	ss_local_player_t *slot = SS_GetSlot(slot_index);

	if (!slot || slot->model_index < 0 || slot->model_index >= s_modelname.num)
	{
		return;
	}

	if (slot->skin_index < 0 || slot->skin_index >= s_skinnames[slot->model_index].num)
	{
		slot->skin_index = 0;
	}

	SS_AssignSlotModelSkin(slot_index, slot->model_index, slot->skin_index,
		s_modelname.data[slot->model_index],
		s_skinnames[slot->model_index].data[slot->skin_index]);
}

static int
SplitScreenLobby_FindSoldierSkin(const char *skin_name)
{
	for (int i = 0; i < s_skinnames[s_splitscreen_soldier].num; ++i)
	{
		if (!Q_stricmp(s_skinnames[s_splitscreen_soldier].data[i], skin_name))
		{
			return i;
		}
	}
	return -1;
}

static qboolean
SplitScreenLobby_NameChar(int character)
{
	return character >= 32 && character <= 126 && !strchr("\\\";", character);
}

static void
SplitScreenLobby_CycleChoice(int slot_index, int direction)
{
	ss_local_player_t *slot = SS_GetSlot(slot_index);
	int row = s_splitscreen_lobby_cursor[slot_index];
	int count, device, attempt;

	if (slot->ready)
	{
		SplitProfile_Notice(slot, "Unready to edit");
		return;
	}

	switch (row)
	{
		case SS_LOBBY_DEVICE:
			count = SS_GetDeviceCount();
			device = slot->device_index;
			for (attempt = 0; attempt < count; ++attempt)
			{
				device = (device + direction + count) % count;
				/* Never cycle onto an unreachable or empty device. */
				if (SS_IsDeviceConnected(device) &&
					SS_IsDeviceSelectable(slot_index, device) &&
					SS_AssignSlotDevice(slot_index, device))
				{
					return;
				}
			}
			SplitProfile_Notice(slot, "No other input");
			break;
		case SS_LOBBY_COLOR:
			if (slot->team != PP_TEAM_AUTO)
			{
				slot->team = slot->team == PP_TEAM_GREEN ? PP_TEAM_RED : PP_TEAM_GREEN;
				break;
			}
			count = s_skinnames[slot->model_index].num;
			if (count > 0)
			{
				slot->skin_index = (slot->skin_index + direction + count) % count;
				SplitScreenLobby_SyncSlotModelSkin(slot_index);
			}
			break;
	}
}

static void
SplitScreenLobby_InitPlayer(int slot_index)
{
	ss_local_player_t *slot = SS_GetSlot(slot_index);
	int skin_index = SplitScreenLobby_FindSoldierSkin(slot->skin);

	if (SS_GetPendingMatch()->team_deathmatch && slot->team == PP_TEAM_AUTO)
	{
		int teams[PP_TEAM_COUNT] = {0};
		for (int i = 0; i < SS_GetPlayerCount(); ++i)
		{
			const ss_local_player_t *other = SS_GetSlot(i);
			if (other->active)
			{
				++teams[other->team];
			}
		}
		slot->team = teams[PP_TEAM_GREEN] <= teams[PP_TEAM_RED] ? PP_TEAM_GREEN : PP_TEAM_RED;
	}
	s_splitscreen_lobby_cursor[slot_index] = slot->team != PP_TEAM_AUTO ? SS_LOBBY_COLOR : SS_LOBBY_READY;
	if (skin_index < 0)
	{
		int model = s_splitscreen_soldier;
		PlayerConfig_GetDefaultSelection(&model, &skin_index);
		if (model != s_splitscreen_soldier)
		{
			skin_index = Q_max(0, SplitScreenLobby_FindSoldierSkin("green"));
		}
	}
	if (!slot->profile.name[0])
	{
		const char *name = slot_index == 0 ? Cvar_VariableString("name") : "";
		for (size_t i = 0, j = 0; name[i] && j < sizeof(slot->profile.name) - 1; ++i)
		{
			if (SplitScreenLobby_NameChar((unsigned char)name[i]))
			{
				slot->profile.name[j++] = name[i];
			}
		}
		if (!Q_stricmp(slot->profile.name, "unnamed") ||
			strspn(slot->profile.name, " ") == strlen(slot->profile.name))
		{
			Com_sprintf(slot->profile.name, sizeof(slot->profile.name), "Player %d", slot_index + 1);
		}
	}
	slot->model_index = s_splitscreen_soldier;
	slot->skin_index = skin_index;
	SplitScreenLobby_SyncSlotModelSkin(slot_index);
}

static qboolean
SplitScreenLobby_ScanSoldier(void)
{
	PlayerModelFree();
	if (!PlayerConfig_ScanDirectories())
	{
		PlayerModelFree();
		return false;
	}

	for (s_splitscreen_soldier = 0; s_splitscreen_soldier < s_modelname.num; ++s_splitscreen_soldier)
	{
		if (!Q_stricmp(s_modelname.data[s_splitscreen_soldier], "soldier"))
		{
			break;
		}
	}
	if (s_splitscreen_soldier == s_modelname.num)
	{
		PlayerModelFree();
		return false;
	}
	return true;
}

static qboolean
SplitScreenLobby_MenuInit(void)
{
	int pad = Key_GetEventGamepadIndex();
	if (!SplitScreenLobby_ScanSoldier())
	{
		return false;
	}
	SS_BeginJoinLobby(pad >= 0 ? pad + 2 : 1);
	s_splitscreen_keyboard_slot = SS_GetSlot(0)->device_index == 1 ? 0 : -1;
	s_splitscreen_notice_until = 0;
	SplitScreenLobby_InitPlayer(0);
	return true;
}

/* Bounded strings prevent long device/model/map names from crossing cards. */
static void
SplitScreenLobby_DrawText(int x, int y, int width, const char *text,
	float scale, qboolean highlight)
{
	int i, columns = (int)(width / (8 * scale));
	int length = strlen(text);

	for (i = 0; i < columns && i < length; ++i)
	{
		int character = (unsigned char)text[i];
		if (length > columns && i >= columns - 3)
		{
			character = '.';
		}
		Draw_CharScaled(x + (int)(i * 8 * scale), y,
			character + (highlight ? 128 : 0), scale);
	}
}

#include "splitprofile.inc"

static void
SplitScreenLobby_DrawPreview(const ss_local_player_t *slot, int x, int y, int w, int h)
{
	entity_t body = {.flags = RF_FULLBRIGHT};
	clientinfo_t preview = {0};
	int time = cls.realtime + slot->local_index * 230;
	refdef_t view = {
		.x = x, .y = y, .width = w, .height = h,
		.fov_y = 42, .time = cls.realtime * 0.001f, .rdflags = RDF_NOWORLDMODEL,
		.entities = &body, .num_entities = 1,
	};

	PlayerConfig_LoadPreviewBody(&body, &preview, slot->model,
		slot->team == PP_TEAM_AUTO ? slot->skin : PP_TeamColor(slot->team));
	if (!body.model)
	{
		return;
	}

	view.fov_x = CalcFov(view.fov_y, h, w);
	VectorSet(body.origin, 98, 0, -6);
	VectorCopy(body.origin, body.oldorigin);
	body.angles[YAW] = 155 + 28 * sinf(time * 0.0015f);
	PlayerConfig_AnimateModel(&body, 1, time);
	body.oldframe = body.frame;
	R_RenderFrame(&view);
}

static void
SplitScreenLobby_DrawPanel(int slot_index, int x, int y, int w, int h,
	float scale, float vertical)
{
	const ss_local_player_t *slot = SS_GetSlot(slot_index);
	int inset = (int)(7 * scale);
	int border = Q_max(1, (int)scale);
	int preview_width = (int)(54 * scale);
	int text_width = w - inset * 3 - preview_width;
	float text_scale = Q_max(1.0f, scale);
	const char *name = slot->profile.name;

	if (slot->active && slot->profile_menu.open)
	{
		M_SplitProfile_Draw(slot, x, y, w, h);
		return;
	}

	Draw_Fill(x, y, w, h, slot->ready ? PP_UI_BRASS : PP_UI_EDGE);
	Draw_Fill(x + border, y + border, w - border * 2, h - border * 2,
		slot->active ? PP_UI_ROW : PP_UI_SURFACE);

	if (!slot->active)
	{
		const char *join = japanese_confirm ? "Press B to join" : "Press A to join";
		int label_width = (int)(strlen(join) * 8 * text_scale);
		if (label_width > w - inset * 2)
		{
			SplitScreenLobby_DrawText(x + (w - 56) / 2, y + h / 2 - 10, w,
				japanese_confirm ? "Press B" : "Press A", text_scale, false);
			SplitScreenLobby_DrawText(x + (w - 56) / 2, y + h / 2 + 2, w,
				"to join", text_scale, false);
		}
		else
		{
			SplitScreenLobby_DrawText(x + (w - label_width) / 2, y + (h - (int)(8 * text_scale)) / 2,
				w, join, text_scale, false);
		}
		return;
	}

	if (scale < 1.0f && !strcmp(name, va("Player %d", slot_index + 1)))
	{
		name = va("P%d", slot_index + 1);
	}
	SplitScreenLobby_DrawText(x + inset, y + (int)(7 * vertical), text_width, name, text_scale, true);
	for (int row = 0; row < SS_LOBBY_ROWS; ++row)
	{
		int row_y = y + (int)((21 + 12 * row) * vertical);
		qboolean selected = s_splitscreen_lobby_cursor[slot_index] == row;
		const char *label;

		switch (row)
		{
			case SS_LOBBY_DEVICE:
				if (!SS_IsDeviceConnected(slot->device_index))
				{
					label = scale < 1.0f ? "Offline" : "Reconnect";
				}
				else if (slot->device_index == 1)
				{
					label = scale < 1.0f ? "Keys" : "Keyboard";
				}
				else
				{
					label = va("Pad %d", slot->device_index - 1);
				}
				break;
			case SS_LOBBY_OPTIONS: label = "Options"; break;
			case SS_LOBBY_COLOR:
				if (slot->team != PP_TEAM_AUTO)
				{
					label = selected && !slot->ready ? va("<%s>", team_names[slot->team]) : team_names[slot->team];
				}
				else
				{
					label = slot->skin;
				}
				break;
			default: label = slot->ready ? "[Ready]" : "Ready"; break;
		}

		if (selected)
		{
			Draw_Fill(x + border, row_y - border, text_width + inset * 2,
				(int)(10 * vertical), PP_UI_FOCUS);
			Draw_Fill(x + border, row_y - border, border, (int)(10 * vertical), PP_UI_BRASS);
		}
		SplitScreenLobby_DrawText(x + inset, row_y, text_width, label, text_scale, selected);
	}

	SplitScreenLobby_DrawPreview(slot, x + w - inset - preview_width, y + inset,
		preview_width, h - inset * 2);
	if (cls.realtime < slot->profile_menu.notice_until)
	{
		SplitScreenLobby_DrawText(x + inset, y + (int)(68 * vertical), text_width,
			slot->profile_menu.notice, text_scale, true);
	}
}

static void
SplitScreenLobby_MenuDraw(void)
{
	float scale = Q_min(viddef.width / 320.0f, viddef.height / 224.0f);
	float vertical = Q_max(scale, Q_min(1.0f, viddef.height / 224.0f));
	float text_scale = Q_max(1.0f, scale);
	int x = (viddef.width - (int)(320 * scale)) / 2;
	int y = (viddef.height - (int)(224 * vertical)) / 2;
	int w = (int)(304 * scale);
	const ss_match_config_t *match = SS_GetPendingMatch();
	const char *status;

	SS_RefreshDevices();
	Draw_Fill(0, 0, viddef.width, viddef.height, PP_UI_SURFACE);
	SplitScreenLobby_DrawText(x + (int)(8 * scale), y + (int)(8 * vertical), w,
		"SPLIT-SCREEN", text_scale, true);

	const char *title = SplitScreenLobby_MatchTitle(match);
	const char *summary = match->coop && !match->save_slot[0] ?
		va(scale < 1.0f ? "Co-op  |  %s" : "Co-op  |  New campaign  |  %s",
			coop_difficulties[match->difficulty]) :
		va("%s  |  %s", match->coop ? "Co-op" : match->team_deathmatch ? "Team Deathmatch" : "Deathmatch", title);
	SplitScreenLobby_DrawText(x + (int)(8 * scale), y + (int)(22 * vertical), w,
		summary, text_scale, false);

	for (int i = 0; i < SS_MAX_LOCAL_PLAYERS; ++i)
	{
		SplitScreenLobby_DrawPanel(i, x + (int)((8 + (i % 2) * 155) * scale),
			y + (int)((33 + (i / 2) * 86) * vertical), (int)(149 * scale),
			(int)(82 * vertical), scale, vertical);
	}

	const ss_local_player_t *host = SS_GetSlot(0);
	status = SS_AreAllSlotsReady() ?
		(host->device_index == 1 ? "F10: Start  |  Tab: Switch slot" : "Player 1: Start") :
		(match->team_deathmatch ? "Left/Right: Team  |  Tab: Switch slot" :
		 "Enter: Ready  |  Tab: Switch slot");
	if (cls.realtime < s_splitscreen_notice_until)
	{
		status = s_splitscreen_notice;
	}
	SplitScreenLobby_DrawText(x + (int)(8 * scale), y + (int)(208 * vertical), w,
		status, text_scale, true);
}

static const char *
SplitScreenLobby_Start(int source_device)
{
	ss_match_config_t config;
	ss_local_player_t *host = SS_GetSlot(0);

	if (source_device != host->device_index &&
		(source_device != 1 || SS_FindLobbySlotForDevice(1) > 0))
	{
		ss_local_player_t *slot = SS_GetSlot(SS_FindLobbySlotForDevice(source_device));
		if (slot)
		{
			SplitProfile_Notice(slot, "P1 starts");
		}
		return menu_move_sound;
	}
	if (!SS_AreAllSlotsReady())
	{
		return menu_move_sound;
	}
	if (!SS_HasPendingMatch())
	{
		SplitScreenLobby_Notice("Choose match settings first");
		return menu_move_sound;
	}
	/* Close frees the pending config, so launch from our own copy. */
	config = *SS_GetPendingMatch();
	if (config.save_slot[0] &&
		!SV_CoopSaveInfo(config.save_slot, NULL, 0, SS_GetPlayerCount()))
	{
		SplitScreenLobby_Notice("Save unavailable for this squad");
		return menu_move_sound;
	}
	if (config.deathmatch)
	{
		config.maxclients = SS_GetPlayerCount() + config.bot_count;
	}
	SplitScreenLobby_Close();
	StartServer_ExecuteConfig(&config, true);
	M_ForceMenuOff();
	return menu_in_sound;
}

static const char *
SplitScreenLobby_MenuKey(int key)
{
	int gamepad = Key_GetEventGamepadIndex();
	int device = gamepad >= 0 ? gamepad + 2 : 1;
	int menu_key = Key_GetMenuKey(key);
	int slot_index;
	ss_local_player_t *slot;

	SS_RefreshDevices();
	/* Keyboard remains a setup fallback even when every player uses a pad. */
	if (gamepad < 0 && key == K_TAB)
	{
		for (int step = 1; step <= SS_MAX_LOCAL_PLAYERS; ++step)
		{
			int next = (s_splitscreen_keyboard_slot + step) % SS_MAX_LOCAL_PLAYERS;
			if (SS_GetSlot(next)->active)
			{
				s_splitscreen_keyboard_slot = next;
				return menu_move_sound;
			}
		}
		return menu_move_sound;
	}
	slot_index = gamepad < 0 && s_splitscreen_keyboard_slot >= 0 ?
		s_splitscreen_keyboard_slot : SS_FindLobbySlotForDevice(device);
	slot = SS_GetSlot(slot_index);
	if (slot && slot->active && slot->profile_menu.open)
	{
		return M_SplitProfile_Key(slot, device, key, menu_key);
	}
	if ((gamepad >= 0 && key == K_BTN_START) || (gamepad < 0 && key == K_F10))
	{
		if (gamepad >= 0 && slot && slot->active && !slot->ready)
		{
			if (!SS_SetSlotReady(slot_index, true))
			{
				SplitProfile_Notice(slot, "Reconnect");
				return menu_move_sound;
			}
			s_splitscreen_lobby_cursor[slot_index] = SS_LOBBY_READY;
			return menu_in_sound;
		}
		return SplitScreenLobby_Start(device);
	}
	if (slot_index < 0)
	{
		if (menu_key == K_ENTER)
		{
			slot_index = SS_JoinLobbyDevice(device);
			if (slot_index >= 0)
			{
				SplitScreenLobby_InitPlayer(slot_index);
				if (device == 1)
				{
					s_splitscreen_keyboard_slot = slot_index;
				}
				return menu_in_sound;
			}
			SplitScreenLobby_Notice("Lobby is full");
		}
		return NULL;
	}
	if (!slot || !slot->active)
	{
		return NULL;
	}
	if (menu_key == K_ESCAPE || menu_key == K_BACKSPACE || key == K_BTN_BACK)
	{
		if (slot_index == 0 && !slot->ready &&
			(device == slot->device_index || gamepad < 0))
		{
			M_PopMenu();
			return NULL;
		}
		if (slot_index > 0 && !slot->ready &&
			(device == slot->device_index ||
			 (gamepad < 0 && slot_index == s_splitscreen_keyboard_slot)))
		{
			SS_LeaveLobbySlot(slot_index);
			if (gamepad < 0)
			{
				s_splitscreen_keyboard_slot = 0;
			}
			return menu_out_sound;
		}
		SS_SetSlotReady(slot_index, false);
		s_splitscreen_lobby_cursor[slot_index] = SS_LOBBY_READY;
		return menu_out_sound;
	}

	switch (menu_key)
	{
		case K_UPARROW:
		case 'w':
		case 'W':
			s_splitscreen_lobby_cursor[slot_index] =
				(s_splitscreen_lobby_cursor[slot_index] + SS_LOBBY_ROWS - 1) % SS_LOBBY_ROWS;
			return menu_move_sound;
		case K_DOWNARROW:
		case 's':
		case 'S':
			s_splitscreen_lobby_cursor[slot_index] =
				(s_splitscreen_lobby_cursor[slot_index] + 1) % SS_LOBBY_ROWS;
			return menu_move_sound;
		case K_LEFTARROW:
		case 'a':
		case 'A':
			SplitScreenLobby_CycleChoice(slot_index, -1);
			return menu_move_sound;
		case K_RIGHTARROW:
		case 'd':
		case 'D':
			SplitScreenLobby_CycleChoice(slot_index, 1);
			return menu_move_sound;
		case K_ENTER:
		case K_SPACE:
			if (s_splitscreen_lobby_cursor[slot_index] == SS_LOBBY_OPTIONS)
			{
				if (slot->ready)
				{
					SplitProfile_Notice(slot, "Unready to edit");
					return menu_move_sound;
				}
				M_SplitProfile_Open(slot, device);
				return menu_in_sound;
			}
			if (s_splitscreen_lobby_cursor[slot_index] != SS_LOBBY_READY)
			{
				SplitScreenLobby_CycleChoice(slot_index, 1);
				return menu_move_sound;
			}
			if (!slot->ready && slot->device_index != device)
			{
				SplitProfile_Notice(slot, "Use own input");
				return menu_move_sound;
			}
			if (!SS_SetSlotReady(slot_index, !slot->ready))
			{
				SplitProfile_Notice(slot, "Reconnect");
				return menu_move_sound;
			}
			return slot->ready ? menu_in_sound : menu_out_sound;
	}
	return NULL;
}

static void
M_Menu_SplitScreenLobby_f(void)
{
	if (!SplitScreenLobby_MenuInit())
	{
		SplitScreenMenuBlockedMessage("Soldier model not found");
		return;
	}
	s_splitscreen_lobby_menu.draw = SplitScreenLobby_MenuDraw;
	s_splitscreen_lobby_menu.key = SplitScreenLobby_MenuKey;
	M_PushMenu(&s_splitscreen_lobby_menu);
}
