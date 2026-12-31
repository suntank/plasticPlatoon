#include "cl_splitscreen.h"
#include "header/shake.h"
#include "cl_feedback.h"
#include "header/performance.h"
#include "header/handheld_scores.h"
#include "input/header/input.h"
#include "input/header/aim_assist.h"
#define client_state_t server_client_state_t
#include "../server/header/server.h"
#undef client_state_t

extern cvar_t *crosshair_scale;

typedef enum
{
	SS_SESSION_ACTION_RESUME = 0,
	SS_SESSION_ACTION_OPTIONS,
	SS_SESSION_ACTION_EXIT,
	SS_SESSION_ACTION_SPECIAL, /* campaign save or match Quartermaster */
	SS_SESSION_ACTION_COLLECTION,
	SS_SESSION_ACTION_COUNT
} ss_session_action_t;

static const char *ss_session_actions[SS_SESSION_ACTION_COUNT] =
{
	"Resume", "Options", "Exit Match", "Save Campaign", "Collection"
};


static ss_state_t ss_state =
{
	.transport = SS_FIRST_TRANSPORT,
	.requested_players = SS_DEFAULT_PLAYERS
};

/* The field of view each slot last rendered with; the free crosshair on a
 * ladder is measured against it, as the main view's is against cl.refdef. */
static float ss_view_fov[SS_MAX_LOCAL_PLAYERS][2];

typedef struct
{
	int serverframe;
	int servercount;
	qboolean emitted;
} ss_entity_event_frame_t;
static ss_entity_event_frame_t ss_entity_event_frames[SS_MAX_LOCAL_PLAYERS][UPDATE_BACKUP];

static qboolean SS_FindServerClientForSlot(const ss_local_player_t *slot,
	client_t **client_out, int *client_num_out);
static void SS_SendSlotStringCmdNow(ss_local_player_t *slot, const char *cmd);
static void SS_ParseSharedMuzzleFlash(ss_local_player_t *slot, sizebuf_t *msg,
	qboolean monster_flash, qboolean silent);
static void SS_ParseSharedTempEntity(ss_local_player_t *slot, sizebuf_t *msg);
static void SS_ParseLocalSlotMuzzleFlash(ss_local_player_t *slot, int entnum, int weapon,
	qboolean silent);
static float SS_GetSlotViewLerp(const ss_local_player_t *slot);
static const player_state_t *SS_GetPreviousPlayerState(const ss_local_player_t *slot);
static void SS_ApplyPlayerView(refdef_t *refdef, const ss_local_player_t *slot,
	const player_state_t *ps, const byte *areabits, const ss_viewport_t *viewport);
static centity_t *SS_AllocSlotEntity(ss_local_player_t *slot, int entnum);
static void SS_FreeSlotEntities(ss_local_player_t *slot);
static void SS_TriggerSlotViewmodelKick(ss_local_player_t *slot,
	const pp_recoil_config_t *recoil_cfg, qboolean ads_active, float current_time);
static void SS_ClearSlotDeviceInput(ss_local_player_t *slot);
static void SS_ClearSlotSnapshot(ss_local_player_t *slot);

/* How far a slot's scope picture is up (the sniper's), 0 otherwise. */
static float
SS_SlotScopeProgress(int slot_index, const player_state_t *ps)
{
	ss_local_player_t *slot = SS_GetSlot(slot_index);

	if (slot_index == 0)
	{
		return CL_ScopeMaskProgress();
	}

	return slot && ps && CL_IsSniperEquipped(ps) ? PP_ScopeProgress(&slot->scope) : 0.0f;
}

static int
SS_SlotScopeLevel(ss_local_player_t *slot)
{
	if (!slot->scope_level_set)
	{
		slot->scope_level = CL_ScopeLevel();
		slot->scope_level_set = true;
	}
	return PP_ScopeClampLevel(slot->scope_level);
}

static qboolean
SS_SlotADSHeld(const ss_local_player_t *slot)
{
	return slot->ads_down && !slot->menu_open && slot->state != SS_SLOT_DROPPED &&
		(!slot->snapshot_valid || (slot->frame.playerstate.pmove.pm_type == PM_NORMAL &&
		 !CL_IsKnifeEquipped(&slot->frame.playerstate) &&
		 !(slot->frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_HELICOPTER_PILOT)));
}

/* The slot's look scale for the zoom on its screen (see PP_ZoomLookScale). */
static float
SS_SlotZoomLookScale(const ss_local_player_t *slot)
{
	if (!slot->snapshot_valid)
	{
		return 1.0f;
	}

	return PP_ZoomLookScale(slot->scope_fov > 0.0f ? slot->scope_fov : slot->frame.playerstate.fov,
		slot->plain_fov > 0.0f ? slot->plain_fov : slot->frame.playerstate.fov,
		Cvar_VariableValue("cl_zoom_sensitivity"), Cvar_VariableValue("cl_scope_sensitivity"));
}

static float
SS_GetDeltaAngle(const player_state_t *ps, int axis)
{
	float angle;

	if (!ps || axis < 0 || axis >= 3)
	{
		return 0.0f;
	}

	angle = SHORT2ANGLE(ps->pmove.delta_angles[axis]);

	if (angle > 180.0f)
	{
		angle -= 360.0f;
	}

	return angle;
}

static void
SS_ClampSlotPitch(ss_local_player_t *slot, const player_state_t *ps)
{
	float pitch_delta;

	if (!slot)
	{
		return;
	}

	pitch_delta = SS_GetDeltaAngle(ps, PITCH);

	if (slot->viewangles[PITCH] + pitch_delta < -360.0f)
	{
		slot->viewangles[PITCH] += 360.0f;
	}

	if (slot->viewangles[PITCH] + pitch_delta > 360.0f)
	{
		slot->viewangles[PITCH] -= 360.0f;
	}

	if (ps && ps->pmove.pm_type == PM_VEHICLE && !(ps->stats[STAT_LAYOUTS] & LAYOUT_JEEP_DRIVER))
	{
		slot->viewangles[PITCH] = Q_clamp(slot->viewangles[PITCH] + pitch_delta,
			PP_TANK_PITCH_MIN, PP_TANK_PITCH_MAX) - pitch_delta;
		return;
	}

	float limit = ps && PP_HelicopterPilot(ps) ? PP_HELICOPTER_PITCH_LIMIT : 89.0f;
	if (slot->viewangles[PITCH] + pitch_delta > limit)
	{
		slot->viewangles[PITCH] = limit - pitch_delta;
	}

	if (slot->viewangles[PITCH] + pitch_delta < -limit)
	{
		slot->viewangles[PITCH] = -limit - pitch_delta;
	}
}


static float
SS_ViewmodelAngleOffset(float angle, float base)
{
	float delta = angle - base;

	while (delta > 180.0f)
	{
		delta -= 360.0f;
	}

	while (delta < -180.0f)
	{
		delta += 360.0f;
	}

	return delta;
}

static int
SS_ClampPlayerCount(int player_count)
{
	if (!SS_SPLITSCREEN_SUPPORTED)
	{
		return 1;
	}

	if (player_count < 2)
	{
		return 2;
	}

	if (player_count > SS_MAX_LOCAL_PLAYERS)
	{
		return SS_MAX_LOCAL_PLAYERS;
	}

	return player_count;
}

static void
SS_SetSessionCvar(const char *name, int value)
{
	Cvar_Get(name, "0", 0);
	Cvar_SetValue(name, (float)value);
}

static const char *
SS_SlotDisplayName(const ss_local_player_t *slot)
{
	static const char *const fallback[] = {"Player 1", "Player 2", "Player 3", "Player 4"};

	if (slot->profile.name[0])
	{
		return slot->profile.name;
	}
	int playernum = slot->local_index == 0 ? cl.playernum : slot->playernum;
	if ((slot->local_index == 0 || (slot->snapshot_valid && slot->servercount == cl.servercount)) &&
		playernum >= 0 && playernum < MAX_CLIENTS && cl.clientinfo[playernum].name[0])
	{
		return cl.clientinfo[playernum].name;
	}
	return fallback[slot->local_index];
}

static void
SS_DrawString(int x, int y, const char *text, qboolean highlighted, float scale)
{
	size_t i;

	if (!text)
	{
		return;
	}

	for (i = 0; text[i]; ++i)
	{
		Draw_CharScaled(x + (int)(i * 8 * scale), y,
			text[i] + (highlighted ? 128 : 0), scale);
	}
}

/* Handheld overlays use whole font pixels and bounded text, independently of
 * the desktop menu scale and each gameplay viewport's dimensions. */
static void
SS_DrawCompactString(int x, int y, const char *text, int columns, qboolean accent)
{
	int i, length;

	if (!text || columns <= 0)
	{
		return;
	}
	length = strlen(text);
	for (i = 0; i < length && i < columns; ++i)
	{
		int character = (length > columns && i == columns - 1) ? '>' : (unsigned char)text[i];
		Draw_CharScaled(x + i * 8, y, character + (accent ? 128 : 0), 1);
	}
}

/* TV split menus have 288x216 usable pixels in a four-way split. Keep
 * 8x8 font strokes intact even when one long value needs the smaller size. */
static void
SS_DrawTVText(int x, int y, int width, const char *text, qboolean accent)
{
	if ((int)strlen(text) * 16 <= width)
		SS_DrawString(x, y, text, accent, 2);
	else
		SS_DrawCompactString(x, y + 4, text, width / 8, accent);
}

static void
SS_DrawCenteredStringInRect(const ss_viewport_t *viewport, int y, const char *text,
	qboolean highlighted, float scale)
{
	int width;
	int x;

	if (!viewport || !text)
	{
		return;
	}

	width = (int)(strlen(text) * 8 * scale);
	x = viewport->x + (viewport->w - width) / 2;
	SS_DrawString(x, y, text, highlighted, scale);
}

static int
SS_GetSlotCount(void)
{
	return SS_GetPlayerCount();
}

static ss_local_player_t *
SS_FindSlotByDeviceIndex(int device_index)
{
	for (int i = 0; i < SS_GetSlotCount(); ++i)
	{
		ss_local_player_t *slot = &ss_state.slots[i];

		if (slot->active && slot->device_index == device_index)
		{
			return slot;
		}
	}
	return NULL;
}

static qboolean
SS_HasOpenSessionMenu(void)
{
	int i;

	for (i = 0; i < SS_GetSlotCount(); ++i)
	{
		if (ss_state.slots[i].menu_open)
		{
			return true;
		}
	}

	return false;
}

static void
SS_CloseSlotMenu(ss_local_player_t *slot)
{
	if (!slot)
	{
		return;
	}

	slot->menu_open = false;
	slot->profile_menu.open = false;
	slot->exit_hold_active = false;
	slot->exit_hold_start = 0;
}

static void
SS_OpenSlotMenu(ss_local_player_t *slot)
{
	if (!slot || slot->state == SS_SLOT_DROPPED)
	{
		return;
	}

	slot->menu_open = true;
	slot->menu_cursor = SS_SESSION_ACTION_RESUME;
	SS_ClearSlotDeviceInput(slot);
}

static void
SS_ExitToMultiplayerMenu(void)
{
	if (!ss_state.session_active)
	{
		return;
	}

	SS_EndSession();
	Cbuf_AddText("disconnect\nmenu_multiplayer\n");
}

static const frame_t *SS_GetViewFrame(const ss_local_player_t *slot);

static qboolean
SS_MatchShopAvailable(const ss_local_player_t *slot)
{
	const frame_t *frame = SS_GetViewFrame(slot);
	return frame && PP_MatchShopAvailable(frame->playerstate.stats);
}

static qboolean
SS_HasSpecialAction(const ss_local_player_t *slot)
{
	return SS_MatchShopAvailable(slot) || (!slot->local_index && Cvar_VariableValue("coop"));
}

static int
SS_SessionActionCount(const ss_local_player_t *slot)
{
	const frame_t *frame = SS_GetViewFrame(slot);
	return SS_SESSION_ACTION_SPECIAL + SS_HasSpecialAction(slot) +
		(frame && PP_CollectionAvailable(frame->playerstate.stats));
}

static int
SS_SessionAction(const ss_local_player_t *slot, int row)
{
	return row == SS_SESSION_ACTION_SPECIAL && !SS_HasSpecialAction(slot) ?
		SS_SESSION_ACTION_COLLECTION : row;
}

static const char *
SS_SessionActionLabel(const ss_local_player_t *slot, int action)
{
	if (action == SS_SESSION_ACTION_EXIT && slot && slot->local_index > 0)
	{
		return "Drop Out";
	}
	if (action == SS_SESSION_ACTION_SPECIAL && SS_MatchShopAvailable(slot))
		return "Quartermaster";
	return ss_session_actions[SS_SessionAction(slot, action)];
}

static void
SS_DropSlot(ss_local_player_t *slot)
{
	if (!slot || slot->local_index <= 0 || !slot->active || slot->state == SS_SLOT_DROPPED)
	{
		return;
	}

	if (slot->connection_state >= ca_connected)
	{
		SS_SendSlotStringCmdNow(slot, "disconnect");
	}

	SS_CloseSlotMenu(slot);
	SS_ClearSlotDeviceInput(slot);
	SS_ClearSlotSnapshot(slot);
	slot->connection_state = ca_disconnected;
	slot->state = SS_SLOT_DROPPED;
}

static void
SS_AdvanceMenuCursor(ss_local_player_t *slot, int step)
{
	int cursor;

	if (!slot)
	{
		return;
	}

	cursor = slot->menu_cursor + step;

	if (cursor < 0)
	{
		cursor = SS_SessionActionCount(slot) - 1;
	}
	else if (cursor >= SS_SessionActionCount(slot))
	{
		cursor = 0;
	}

	slot->menu_cursor = cursor;
	slot->exit_hold_active = false;
	slot->exit_hold_start = 0;
}

static void
SS_ActivateMenuSelection(ss_local_player_t *slot)
{
	if (!slot || slot->menu_cursor >= SS_SessionActionCount(slot))
	{
		return;
	}

	switch (SS_SessionAction(slot, slot->menu_cursor))
	{
		case SS_SESSION_ACTION_RESUME:
			SS_CloseSlotMenu(slot);
			break;

		case SS_SESSION_ACTION_OPTIONS:
			M_SplitProfile_Open(slot, slot->device_index);
			break;

		case SS_SESSION_ACTION_EXIT:
			if (!slot->exit_hold_active)
			{
				slot->exit_hold_active = true;
				slot->exit_hold_start = Sys_Milliseconds();
			}
			break;

		case SS_SESSION_ACTION_COLLECTION:
			SS_CloseSlotMenu(slot);
			if (slot->local_index == 0)
				Cbuf_AddText("cmd qm_nav collection\n");
			else
				SS_SendSlotStringCmdNow(slot, "qm_nav collection");
			break;

		case SS_SESSION_ACTION_SPECIAL:
			SS_CloseSlotMenu(slot);
			if (SS_MatchShopAvailable(slot))
			{
				if (slot->local_index == 0)
					Cbuf_AddText("cmd qm_nav open\n");
				else
					SS_SendSlotStringCmdNow(slot, "qm_nav open");
			}
			else if (!slot->local_index && Cvar_VariableValue("coop"))
				SCR_CenterPrint(SV_SaveGame("coopquick") ? "Campaign saved" : "Campaign save failed");
			break;
	}
}

static int
SS_GetEventDeviceIndex(void)
{
	int gamepad_index = Key_GetEventGamepadIndex();

	return (gamepad_index >= 0) ? (gamepad_index + 2) : 1;
}

static const char *
SS_GetExitPrompt(const ss_local_player_t *slot)
{
	if (slot && slot->device_index == 1)
	{
		return "Hold Enter for 3 seconds";
	}

	return Key_GetMenuKey(K_BTN_EAST) == K_ENTER ? "Hold B for 3 seconds" : "Hold A for 3 seconds";
}

static void
SS_DrawSessionDividerLines(void)
{
	const int line_color = 8;
	int half_w = viddef.width / 2;
	int half_h = viddef.height / 2;

	if (SS_GetSlotCount() == 2)
	{
		Draw_Fill(0, half_h - 1, viddef.width, 2, line_color);
		return;
	}

	Draw_Fill(half_w - 1, 0, 2, viddef.height, line_color);
	Draw_Fill(0, half_h - 1, viddef.width, 2, line_color);
}

static int
SS_ParseEntityBits(sizebuf_t *msg, unsigned *bits)
{
	unsigned b;
	unsigned total;
	int number;

	total = MSG_ReadByte(msg);

	if (total & U_MOREBITS1)
	{
		b = MSG_ReadByte(msg);
		total |= b << 8;
	}

	if (total & U_MOREBITS2)
	{
		b = MSG_ReadByte(msg);
		total |= b << 16;
	}

	if (total & U_MOREBITS3)
	{
		b = MSG_ReadByte(msg);
		total |= b << 24;
	}

	number = (total & U_NUMBER16) ? MSG_ReadShort(msg) : MSG_ReadByte(msg);
	*bits = total;
	return number;
}

static void
SS_ParseDelta(sizebuf_t *msg, const entity_state_t *from, entity_state_t *to,
	int number, int bits)
{
	static const entity_state_t nullstate = {0};

	if (!from)
	{
		from = &nullstate;
	}

	*to = *from;
	VectorCopy(from->origin, to->old_origin);
	to->number = number;

	if (bits & U_MODEL) to->modelindex = MSG_ReadByte(msg);
	if (bits & U_MODEL2) to->modelindex2 = MSG_ReadByte(msg);
	if (bits & U_MODEL3) to->modelindex3 = MSG_ReadByte(msg);
	if (bits & U_MODEL4) to->modelindex4 = MSG_ReadByte(msg);
	if (bits & U_FRAME8) to->frame = MSG_ReadByte(msg);
	if (bits & U_FRAME16) to->frame = MSG_ReadShort(msg);

	if ((bits & (U_SKIN8 | U_SKIN16)) == (U_SKIN8 | U_SKIN16))
	{
		to->skinnum = MSG_ReadLong(msg);
	}
	else if (bits & U_SKIN8)
	{
		to->skinnum = MSG_ReadByte(msg);
	}
	else if (bits & U_SKIN16)
	{
		to->skinnum = MSG_ReadShort(msg);
	}

	if ((bits & (U_EFFECTS8 | U_EFFECTS16)) == (U_EFFECTS8 | U_EFFECTS16))
	{
		to->effects = MSG_ReadLong(msg);
	}
	else if (bits & U_EFFECTS8)
	{
		to->effects = MSG_ReadByte(msg);
	}
	else if (bits & U_EFFECTS16)
	{
		to->effects = MSG_ReadShort(msg);
	}

	if ((bits & (U_RENDERFX8 | U_RENDERFX16)) == (U_RENDERFX8 | U_RENDERFX16))
	{
		to->renderfx = MSG_ReadLong(msg);
	}
	else if (bits & U_RENDERFX8)
	{
		to->renderfx = MSG_ReadByte(msg);
	}
	else if (bits & U_RENDERFX16)
	{
		to->renderfx = MSG_ReadShort(msg);
	}

	if (bits & U_ORIGIN1) to->origin[0] = MSG_ReadCoord(msg);
	if (bits & U_ORIGIN2) to->origin[1] = MSG_ReadCoord(msg);
	if (bits & U_ORIGIN3) to->origin[2] = MSG_ReadCoord(msg);
	if (bits & U_ANGLE1) to->angles[0] = MSG_ReadAngle(msg);
	if (bits & U_ANGLE2) to->angles[1] = MSG_ReadAngle(msg);
	if (bits & U_ANGLE3) to->angles[2] = MSG_ReadAngle(msg);
	if (bits & U_OLDORIGIN) MSG_ReadPos(msg, to->old_origin);
	if (bits & U_SOUND) to->sound = MSG_ReadByte(msg);
	if (bits & U_EVENT) to->event = MSG_ReadByte(msg);
	else to->event = 0;
	if (bits & U_SOLID) to->solid = MSG_ReadShort(msg);
}

static void
SS_DeltaEntity(ss_local_player_t *slot, frame_t *frame, int newnum,
	const entity_state_t *old, int bits, sizebuf_t *msg)
{
	centity_t dummy;
	centity_t *ent;
	entity_state_t *state;

	state = &slot->parse_entities[slot->parse_entities_num &
		(MAX_PARSE_ENTITIES - 1)];
	slot->parse_entities_num++;
	frame->num_entities++;

	ent = SS_AllocSlotEntity(slot, newnum);

	if (!ent)
	{
		memset(&dummy, 0, sizeof(dummy));
		ent = &dummy;
	}

	SS_ParseDelta(msg, old, state, newnum, bits);

	if ((state->modelindex != ent->current.modelindex) ||
		(state->modelindex2 != ent->current.modelindex2) ||
		(state->modelindex3 != ent->current.modelindex3) ||
		(state->modelindex4 != ent->current.modelindex4) ||
		(state->event == EV_PLAYER_TELEPORT) ||
		(state->event == EV_OTHER_TELEPORT) ||
		(abs((int)(state->origin[0] - ent->current.origin[0])) > 512) ||
		(abs((int)(state->origin[1] - ent->current.origin[1])) > 512) ||
		(abs((int)(state->origin[2] - ent->current.origin[2])) > 512))
	{
		ent->serverframe = -99;
	}

	if (ent->serverframe != frame->serverframe - 1)
	{
		ent->trailcount = 1024;
		ent->prev = *state;

		if (state->event == EV_OTHER_TELEPORT)
		{
			VectorCopy(state->origin, ent->prev.origin);
			VectorCopy(state->origin, ent->lerp_origin);
		}
		else
		{
			VectorCopy(state->old_origin, ent->prev.origin);
			VectorCopy(state->old_origin, ent->lerp_origin);
		}
	}
	else
	{
		ent->prev = ent->current;
	}

	CL_RecordMonsterChange(ent, state, frame->serverframe, cl.time);
	ent->serverframe = frame->serverframe;
	ent->current = *state;
}

static void
SS_ParsePacketEntities(ss_local_player_t *slot, frame_t *oldframe,
	frame_t *newframe, sizebuf_t *msg)
{
	entity_state_t *oldstate = NULL;
	unsigned bits;
	unsigned newnum;
	int oldindex = 0;
	int oldnum;

	newframe->parse_entities = slot->parse_entities_num;
	newframe->num_entities = 0;

	if (!oldframe)
	{
		oldnum = 99999;
	}
	else if (oldframe->num_entities <= 0)
	{
		oldnum = 99999;
	}
	else
	{
		oldstate = &slot->parse_entities[oldframe->parse_entities &
			(MAX_PARSE_ENTITIES - 1)];
		oldnum = oldstate->number;
	}

	while (1)
	{
		newnum = SS_ParseEntityBits(msg, &bits);

		if (newnum > MAX_CL_ENTNUM)
		{
			Com_Printf("%s: bad entity %u > %d\n", __func__, newnum, MAX_CL_ENTNUM);
			return;
		}

		if (!newnum)
		{
			break;
		}

		while (oldnum < (int)newnum)
		{
			SS_DeltaEntity(slot, newframe, oldnum, oldstate, 0, msg);
			oldindex++;

			if (!oldframe || oldindex >= oldframe->num_entities)
			{
				oldnum = 99999;
			}
			else
			{
				oldstate = &slot->parse_entities[(oldframe->parse_entities + oldindex) &
					(MAX_PARSE_ENTITIES - 1)];
				oldnum = oldstate->number;
			}
		}

		if (bits & U_REMOVE)
		{
			oldindex++;

			if (!oldframe || oldindex >= oldframe->num_entities)
			{
				oldnum = 99999;
			}
			else
			{
				oldstate = &slot->parse_entities[(oldframe->parse_entities + oldindex) &
					(MAX_PARSE_ENTITIES - 1)];
				oldnum = oldstate->number;
			}

			continue;
		}

		if (oldnum == (int)newnum)
		{
			SS_DeltaEntity(slot, newframe, (int)newnum, oldstate, bits, msg);
			oldindex++;

			if (!oldframe || oldindex >= oldframe->num_entities)
			{
				oldnum = 99999;
			}
			else
			{
				oldstate = &slot->parse_entities[(oldframe->parse_entities + oldindex) &
					(MAX_PARSE_ENTITIES - 1)];
				oldnum = oldstate->number;
			}

			continue;
		}

		if (oldnum > (int)newnum)
		{
			centity_t *ent = SS_AllocSlotEntity(slot, (int)newnum);
			SS_DeltaEntity(slot, newframe, (int)newnum,
				ent ? &ent->baseline : NULL, bits, msg);
		}
	}

	while (oldnum != 99999)
	{
		SS_DeltaEntity(slot, newframe, oldnum, oldstate, 0, msg);
		oldindex++;

		if (!oldframe || oldindex >= oldframe->num_entities)
		{
			oldnum = 99999;
		}
		else
		{
			oldstate = &slot->parse_entities[(oldframe->parse_entities + oldindex) &
				(MAX_PARSE_ENTITIES - 1)];
			oldnum = oldstate->number;
		}
	}
}

static void
SS_ParsePlayerstate(ss_local_player_t *slot, frame_t *oldframe,
	frame_t *newframe, sizebuf_t *msg)
{
	player_state_t *state = &newframe->playerstate;
	int flags;
	uint64_t statbits;
	int i;

	(void)slot;

	if (oldframe)
	{
		*state = oldframe->playerstate;
	}
	else
	{
		memset(state, 0, sizeof(*state));
		state->fov = 90.0f;
	}

	flags = MSG_ReadShort(msg);

	if (flags & PS_M_TYPE) state->pmove.pm_type = MSG_ReadByte(msg);
	if (flags & PS_M_ORIGIN)
	{
		state->pmove.origin[0] = MSG_ReadShort(msg);
		state->pmove.origin[1] = MSG_ReadShort(msg);
		state->pmove.origin[2] = MSG_ReadShort(msg);
	}
	if (flags & PS_M_VELOCITY)
	{
		state->pmove.velocity[0] = MSG_ReadShort(msg);
		state->pmove.velocity[1] = MSG_ReadShort(msg);
		state->pmove.velocity[2] = MSG_ReadShort(msg);
	}
	if (flags & PS_M_TIME) state->pmove.pm_time = MSG_ReadByte(msg);
	if (flags & PS_M_FLAGS) state->pmove.pm_flags = (unsigned short)MSG_ReadShort(msg);
	if (flags & PS_M_GRAVITY) state->pmove.gravity = MSG_ReadShort(msg);
	if (flags & PS_M_DELTA_ANGLES)
	{
		state->pmove.delta_angles[0] = MSG_ReadShort(msg);
		state->pmove.delta_angles[1] = MSG_ReadShort(msg);
		state->pmove.delta_angles[2] = MSG_ReadShort(msg);
	}

	if (cl.attractloop)
	{
		state->pmove.pm_type = PM_FREEZE;
	}

	if (flags & PS_VIEWOFFSET)
	{
		state->viewoffset[0] = MSG_ReadChar(msg) * 0.25f;
		state->viewoffset[1] = MSG_ReadChar(msg) * 0.25f;
		state->viewoffset[2] = MSG_ReadChar(msg) * 0.25f;
	}
	if (flags & PS_VIEWANGLES)
	{
		state->viewangles[0] = MSG_ReadAngle16(msg);
		state->viewangles[1] = MSG_ReadAngle16(msg);
		state->viewangles[2] = MSG_ReadAngle16(msg);
	}
	if (flags & PS_KICKANGLES)
	{
		state->kick_angles[0] = MSG_ReadChar(msg) * 0.25f;
		state->kick_angles[1] = MSG_ReadChar(msg) * 0.25f;
		state->kick_angles[2] = MSG_ReadChar(msg) * 0.25f;
	}
	if (flags & PS_WEAPONINDEX) state->gunindex = MSG_ReadByte(msg);
	if (flags & PS_WEAPONFRAME)
	{
		state->gunframe = MSG_ReadByte(msg);
		state->gunoffset[0] = MSG_ReadChar(msg) * 0.25f;
		state->gunoffset[1] = MSG_ReadChar(msg) * 0.25f;
		state->gunoffset[2] = MSG_ReadChar(msg) * 0.25f;
		state->gunangles[0] = MSG_ReadChar(msg) * 0.25f;
		state->gunangles[1] = MSG_ReadChar(msg) * 0.25f;
		state->gunangles[2] = MSG_ReadChar(msg) * 0.25f;
	}
	if (flags & PS_BLEND)
	{
		state->blend[0] = MSG_ReadByte(msg) / 255.0f;
		state->blend[1] = MSG_ReadByte(msg) / 255.0f;
		state->blend[2] = MSG_ReadByte(msg) / 255.0f;
		state->blend[3] = MSG_ReadByte(msg) / 255.0f;
	}
	if (flags & PS_FOV) state->fov = (float)MSG_ReadByte(msg);
	if (flags & PS_RDFLAGS) state->rdflags = MSG_ReadByte(msg);

	statbits = (uint32_t)MSG_ReadLong(msg);
	statbits |= (uint64_t)(uint32_t)MSG_ReadLong(msg) << 32;

	for (i = 0; i < MAX_STATS; ++i)
	{
		if (statbits & (UINT64_C(1) << i))
		{
			state->stats[i] = MSG_ReadShort(msg);
		}
	}
}

static void
SS_ParseInventory(ss_local_player_t *slot, sizebuf_t *msg)
{
	int i;

	for (i = 0; i < MAX_ITEMS; ++i)
	{
		slot->inventory[i] = MSG_ReadShort(msg);
	}
}

static void
SS_ParseConfigString(sizebuf_t *msg)
{
	int index;
	char *value;

	index = MSG_ReadShort(msg);

	if (index < 0 || index >= MAX_CONFIGSTRINGS)
	{
		return;
	}

	value = MSG_ReadString(msg);
	/* Only the primary connection owns the shared music stream. A guest
	 * on the other team can receive a different awards track. */
	if (index == CS_CDTRACK)
		return;
	Q_strlcpy(cl.configstrings[index], value, sizeof(cl.configstrings[index]));
	/* Every local connection receives the same reliable broadcast. A
	 * secondary can receive it before the primary, whose parser compares the
	 * shared configstring to detect changes. Refresh against the loaded
	 * clientinfo instead so packet order cannot leave body/weapon colors stale. */
	if (cl.refresh_prepped && index >= CS_PLAYERSKINS && index < CS_PLAYERSKINS + MAX_CLIENTS &&
		strcmp(cl.clientinfo[index - CS_PLAYERSKINS].cinfo, cl.configstrings[index]))
	{
		CL_ParseClientinfo(index - CS_PLAYERSKINS);
	}
}

static void
SS_ParseBaseline(ss_local_player_t *slot, sizebuf_t *msg)
{
	centity_t *ent;
	entity_state_t baseline;
	unsigned bits;
	int newnum;

	newnum = SS_ParseEntityBits(msg, &bits);
	memset(&baseline, 0, sizeof(baseline));
	SS_ParseDelta(msg, NULL, &baseline, newnum, bits);

	ent = SS_AllocSlotEntity(slot, newnum);

	if (ent)
	{
		ent->baseline = baseline;
	}
}

/* Multicast sounds have exactly one local recipient selected by the server.
 * Unicast feedback is a separate occurrence and must still play for its slot. */
static void
SS_ParseSoundPacket(ss_local_player_t *slot, sizebuf_t *msg)
{
	int flags = MSG_ReadByte(msg);
	int sound_num = MSG_ReadByte(msg);
	float volume = (flags & SND_VOLUME) ? MSG_ReadByte(msg) / 255.0f : DEFAULT_SOUND_PACKET_VOLUME;
	float attenuation = (flags & SND_ATTENUATION) ? MSG_ReadByte(msg) / 64.0f : DEFAULT_SOUND_PACKET_ATTENUATION;
	float offset = (flags & SND_OFFSET) ? MSG_ReadByte(msg) / 1000.0f : 0.0f;
	int channel = (flags & SND_ENT) ? MSG_ReadShort(msg) : 0;
	int entnum = channel >> 3;
	vec3_t origin;
	vec_t *position = NULL;
	centity_t *saved_entities;
	int saved_entity_count;

	if (flags & SND_POS)
	{
		MSG_ReadPos(msg, origin);
		position = origin;
	}
	if (msg->readcount > msg->cursize || sound_num < 0 || sound_num >= MAX_SOUNDS)
	{
		return;
	}

	CL_StartBriefingSubtitles(sound_num);

	if (!cl.sound_precache[sound_num])
	{
		return;
	}

	/* Resolve sexed samples and entity validation in the receiving view. The
	 * mixer subsequently follows the freshest entity across all local views. */
	saved_entities = cl_entities;
	saved_entity_count = cl_numentities;
	cl_entities = slot->entities;
	cl_numentities = slot->entity_count;
	S_StartSound(position, entnum, channel & 7, cl.sound_precache[sound_num],
		volume, attenuation, offset);
	cl_entities = saved_entities;
	cl_numentities = saved_entity_count;
}

static void
SS_FreeSlotEntities(ss_local_player_t *slot)
{
	if (!slot || !slot->entities)
	{
		return;
	}

	Z_Free(slot->entities);
	slot->entities = NULL;
	slot->entity_count = 0;
}

static centity_t *
SS_AllocSlotEntity(ss_local_player_t *slot, int entnum)
{
	int nextpow2;

	if (!slot || entnum < 0 || entnum > MAX_CL_ENTNUM)
	{
		return NULL;
	}

	if (entnum >= slot->entity_count)
	{
		nextpow2 = (slot->entity_count || (entnum >= 32)) ?
			(int)NextPow2gt(entnum) : 32;
		slot->entities = Z_Realloc(slot->entities, nextpow2 * sizeof(*slot->entities));
		slot->entity_count = nextpow2;
	}

	return &slot->entities[entnum];
}

static void
SS_ParseSharedMuzzleFlash(ss_local_player_t *slot, sizebuf_t *msg,
	qboolean monster_flash, qboolean silent)
{
	sizebuf_t saved_message;
	int observer_slot_index = slot ? slot->local_index : -1;
	int previous_playernum;
	centity_t *previous_entities;
	frame_t saved_frame;
	int saved_effect_only_slot;
	int saved_effect_exclude_slot;
	int previous_entity_count;
	float previous_lerpfrac;
	qboolean saved_force_unique_dlight_keys;

	if (!msg)
	{
		return;
	}

	/* Each command in this observer's stream is a distinct occurrence.
	 * Payload equality must not discard a second shot in the same tick. */
	saved_message = net_message;
	net_message = *msg;
	previous_playernum = cl.playernum;
	previous_entities = cl_entities;
	previous_entity_count = cl_numentities;
	saved_frame = cl.frame;
	previous_lerpfrac = cl.lerpfrac;
	saved_effect_only_slot = cl_effect_only_slot;
	saved_effect_exclude_slot = cl_effect_exclude_slot;
	saved_force_unique_dlight_keys = cl_effect_force_unique_dlight_keys;

	if (slot)
	{
		cl.frame = slot->frame;
		cl.lerpfrac = SS_GetSlotViewLerp(slot);

		if (slot->local_index > 0)
		{
			cl_entities = slot->entities;
			cl_numentities = slot->entity_count;
		}
	}

	/* Split-screen slots use their own local viewmodel path, so treat these
	 * parsed flashes as third-person effects to avoid disturbing player-one
	 * recoil and ADS feedback state. */
	cl.playernum = -1;
	CL_SetEffectScope(observer_slot_index, -1, true);

	CL_ParseMuzzleFlash(monster_flash, silent);

	cl.playernum = previous_playernum;
	if (slot && slot->local_index > 0)
	{
		slot->entities = cl_entities;
		slot->entity_count = cl_numentities;
	}
	cl_entities = previous_entities;
	cl_numentities = previous_entity_count;
	cl.frame = saved_frame;
	cl.lerpfrac = previous_lerpfrac;
	cl_effect_only_slot = saved_effect_only_slot;
	cl_effect_exclude_slot = saved_effect_exclude_slot;
	cl_effect_force_unique_dlight_keys = saved_force_unique_dlight_keys;
	*msg = net_message;
	net_message = saved_message;
}

static void
SS_ParseLocalSlotMuzzleFlash(ss_local_player_t *slot, int entnum, int weapon,
	qboolean silent)
{
	sizebuf_t saved_message;
	sizebuf_t local_message;
	byte local_data[8];
	refdef_t saved_refdef;
	frame_t saved_frame;
	usercmd_t saved_cmd;
	centity_t saved_entity;
	centity_t *flash_entity;
	centity_t *previous_entities;
	vec3_t saved_viewangles;
	vec3_t entity_origin;
	vec3_t entity_angles;
	const player_state_t *ps;
	const ss_viewport_t *viewport;
	float yaw_delta;
	float saved_lerpfrac;
	int saved_effect_only_slot;
	int saved_effect_exclude_slot;
	int previous_entity_count;
	int saved_playernum;
	int saved_muzzle_seq;
	int i;
	qboolean saved_force_unique_dlight_keys;

	if (!slot || !slot->snapshot_valid)
	{
		return;
	}

	ps = &slot->frame.playerstate;

	for (i = 0; i < 3; ++i)
	{
		entity_origin[i] = ps->pmove.origin[i] * 0.125f;
		entity_angles[i] = slot->viewangles[i] + SS_GetDeltaAngle(ps, i);
	}

	yaw_delta = SHORT2ANGLE(ps->pmove.delta_angles[YAW]);

	if (yaw_delta > 180.0f)
	{
		yaw_delta -= 360.0f;
	}

	SZ_Init(&local_message, local_data, sizeof(local_data));
	MSG_WriteShort(&local_message, entnum);
	MSG_WriteByte(&local_message, weapon);
	MSG_BeginReading(&local_message);

	saved_message = net_message;
	saved_playernum = cl.playernum;
	saved_refdef = cl.refdef;
	saved_frame = cl.frame;
	saved_cmd = cl.cmd;
	previous_entities = cl_entities;
	previous_entity_count = cl_numentities;
	saved_lerpfrac = cl.lerpfrac;
	saved_muzzle_seq = pp_viewmodel_muzzle_seq;
	saved_effect_only_slot = cl_effect_only_slot;
	saved_effect_exclude_slot = cl_effect_exclude_slot;
	saved_force_unique_dlight_keys = cl_effect_force_unique_dlight_keys;
	VectorCopy(cl.viewangles, saved_viewangles);

	if (slot->local_index > 0)
	{
		cl_entities = slot->entities;
		cl_numentities = slot->entity_count;
	}

	flash_entity = CL_AllocEntity(entnum);
	if (!flash_entity)
	{
		cl_entities = previous_entities;
		cl_numentities = previous_entity_count;
		return;
	}

	saved_entity = *flash_entity;

	net_message = local_message;
	cl.playernum = entnum - 1;
	cl.frame = slot->frame;
	cl.lerpfrac = SS_GetSlotViewLerp(slot);
	CL_SetEffectScope(slot->local_index, -1, true);
	cl.cmd.buttons &= ~BUTTON_ADS;

	if (slot->ads_down)
	{
		cl.cmd.buttons |= BUTTON_ADS;
	}

	viewport = &ss_state.viewports[slot->local_index];

	if (slot->local_index > 0 && viewport->active)
	{
		SS_ApplyPlayerView(&cl.refdef, slot, ps, saved_refdef.areabits, viewport);
	}
	else
	{
		for (i = 0; i < 3; ++i)
		{
			cl.refdef.vieworg[i] = ps->pmove.origin[i] * 0.125f + ps->viewoffset[i];
			cl.refdef.viewangles[i] = entity_angles[i] + ps->kick_angles[i];
		}

		/* the camera, as everywhere else; the flash adds a climber's aim back */
		PP_LadderAimCamera(CL_ViewLadderAim(slot->local_index), cl.refdef.viewangles);
	}

	VectorCopy(entity_origin, flash_entity->current.origin);
	VectorCopy(entity_origin, flash_entity->prev.origin);
	VectorCopy(entity_origin, flash_entity->lerp_origin);
	VectorCopy(entity_angles, flash_entity->current.angles);
	VectorCopy(entity_angles, flash_entity->prev.angles);
	flash_entity->current.number = entnum;
	flash_entity->prev.number = entnum;
	flash_entity->serverframe = slot->frame.serverframe;

	/* Match the normal client's delta-adjusted yaw basis before invoking the
	 * stock muzzle-flash parser for this split-screen slot. */
	cl.viewangles[YAW] = entity_angles[YAW] - yaw_delta;

	CL_ParseMuzzleFlash(false, silent);

	if (pp_viewmodel_muzzle_seq != saved_muzzle_seq)
	{
		slot->muzzle_flash_seq++;
		slot->muzzle_flash_rounds = pp_viewmodel_muzzle_rounds;
	}
	pp_viewmodel_muzzle_seq = saved_muzzle_seq;
	cl_effect_only_slot = saved_effect_only_slot;
	cl_effect_exclude_slot = saved_effect_exclude_slot;
	cl_effect_force_unique_dlight_keys = saved_force_unique_dlight_keys;
	*flash_entity = saved_entity;
	if (slot->local_index > 0)
	{
		slot->entities = cl_entities;
		slot->entity_count = cl_numentities;
	}
	cl_entities = previous_entities;
	cl_numentities = previous_entity_count;
	cl.cmd = saved_cmd;
	cl.lerpfrac = saved_lerpfrac;
	cl.frame = saved_frame;
	cl.refdef = saved_refdef;
	VectorCopy(saved_viewangles, cl.viewangles);
	cl.playernum = saved_playernum;
	net_message = saved_message;
}

static float
SS_GetSlotViewLerp(const ss_local_player_t *slot)
{
	float lerp;

	if (!slot)
	{
		return 1.0f;
	}

	if (cl_paused->value)
	{
		return 1.0f;
	}

	if (slot->local_index == 0 || !slot->snapshot_valid)
	{
		return Q_clamp(cl.lerpfrac, 0.0f, 1.0f);
	}

	if (cl.time >= slot->frame.servertime)
	{
		return 1.0f;
	}

	if (cl.time <= slot->frame.servertime - 100)
	{
		return 0.0f;
	}

	lerp = 1.0f - (slot->frame.servertime - cl.time) * 0.01f;

	if (cl_timedemo->value)
	{
		return 1.0f;
	}

	return Q_clamp(lerp, 0.0f, 1.0f);
}

static const player_state_t *
SS_GetPreviousPlayerState(const ss_local_player_t *slot)
{
	return slot->local_index == 0 ? CL_PreviousPlayerState(&cl.frame, cl.frames) :
		CL_PreviousPlayerState(&slot->frame, slot->frames);
}

/* Shared multicast events are routed once at SV_Multicast, where an
 * occurrence is known exactly. Unicast events remain specific commands and
 * are deliberately not deduplicated by payload, server time, or draw frame. */
static void
SS_ParseSharedTempEntity(ss_local_player_t *slot, sizebuf_t *msg)
{
	sizebuf_t saved_message;
	frame_t saved_frame;

	if (!slot || !msg)
	{
		return;
	}

	saved_message = net_message;
	saved_frame = cl.frame;
	net_message = *msg;
	cl.frame = slot->frame;
	CL_ParseTEnt();
	*msg = net_message;
	net_message = saved_message;
	cl.frame = saved_frame;
}

static void
SS_TrimStuffText(char *text)
{
	size_t len;

	if (!text)
	{
		return;
	}

	len = strlen(text);

	while (len > 0 && (text[len - 1] == '\n' || text[len - 1] == '\r' ||
		text[len - 1] == ' ' || text[len - 1] == '\t'))
	{
		text[--len] = '\0';
	}
}

/* Clear the previous level's snapshots and camera angles. The local player's
 * profile, input bindings and held controls still apply. */
static void
SS_ClearSlotSnapshot(ss_local_player_t *slot)
{
	if (!slot)
	{
		return;
	}

	slot->snapshot_valid = false;
	slot->gb_crouched = false;
	memset(&slot->gb_autolevel, 0, sizeof(slot->gb_autolevel));
	slot->scope_level = 0;
	slot->scope_level_set = false;
	memset(&slot->ladder_aim, 0, sizeof(slot->ladder_aim));
	memset(&slot->scope, 0, sizeof(slot->scope));
	slot->scope_fov = 0.0f;
	slot->plain_fov = 0.0f;
	slot->servercount = 0;
	slot->playernum = -1;
	slot->parse_entities_num = 0;
	VectorClear(slot->viewangles);
	memset(&slot->frame, 0, sizeof(slot->frame));
	memset(slot->frames, 0, sizeof(slot->frames));
	memset(slot->parse_entities, 0, sizeof(slot->parse_entities));
	memset(&slot->cmd, 0, sizeof(slot->cmd));
	slot->centerstring[0] = '\0';
	slot->centertime_off = 0.0f;
	memset(slot->notify, 0, sizeof(slot->notify));
	slot->notify_count = 0;
	memset(slot->cmds, 0, sizeof(slot->cmds));
	memset(&slot->prediction, 0, sizeof(slot->prediction));
	memset(slot->inventory, 0, sizeof(slot->inventory));
	slot->layout[0] = '\0';
	memset(&slot->screen_image, 0, sizeof(slot->screen_image));
	memset(&slot->player_tips, 0, sizeof(slot->player_tips));
	memset(&slot->qm_purchase, 0, sizeof(slot->qm_purchase));
	slot->muzzle_flash_seq = slot->last_muzzle_flash_seq = 0;
	slot->ads_active = false;
	memset(&slot->model_ads, 0, sizeof(slot->model_ads));
	slot->last_gunindex = 0;
	slot->viewmodel_recoil = slot->viewmodel_raise = 0.0f;
	slot->last_attack_time = slot->ads_kick_offset = 0.0f;
	slot->viewmodel_valid = false;
	VectorClear(slot->viewmodel_origin);
	VectorClear(slot->viewmodel_angles);

	if (slot->entities && slot->entity_count > 0)
	{
		memset(slot->entities, 0, slot->entity_count * sizeof(*slot->entities));
	}
}

static void
SS_HandleStuffText(ss_local_player_t *slot, const char *text)
{
	char command[1024];

	if (!slot || !text)
	{
		return;
	}

	Q_strlcpy(command, text, sizeof(command));
	SS_TrimStuffText(command);

	if (!strcmp(command, "changing"))
	{
		SS_ClearSlotSnapshot(slot);
		slot->connection_state = ca_connected;
		return;
	}

	if (!strcmp(command, "reconnect"))
	{
		/* The server retains this connection during a level change. Request
		 * fresh serverdata/configstrings/baselines on its existing netchan. */
		SS_ClearSlotSnapshot(slot);
		if (slot->connection_state >= ca_connected)
		{
			slot->connection_state = ca_connected;
			SS_SendSlotStringCmdNow(slot, "new");
		}
		else
		{
			slot->connection_state = ca_connecting;
			slot->connect_time = cls.realtime - 1500;
		}
		return;
	}

	if (!strncmp(command, "cmd ", 4))
	{
		SS_SendSlotStringCmdNow(slot, command + 4);
		return;
	}

	if (!strncmp(command, "precache ", 9))
	{
		slot->servercount = (int)strtol(command + 9, NULL, 10);
		slot->connection_state = ca_active;
		SS_SendSlotStringCmdNow(slot, va("begin %i", slot->servercount));
	}
}

static void
SS_ParseServerData(ss_local_player_t *slot, sizebuf_t *msg)
{
	int protocol;

	if (!slot)
	{
		return;
	}

	protocol = MSG_ReadLong(msg);

	if (protocol != PROTOCOL_VERSION)
	{
		Com_Printf("Split-screen slot %d got protocol %d, expected %d\n",
			slot->local_index + 1, protocol, PROTOCOL_VERSION);
		return;
	}

	SS_ClearSlotSnapshot(slot);
	slot->connection_state = ca_connected;
	slot->servercount = MSG_ReadLong(msg);
	(void)MSG_ReadByte(msg);
	(void)MSG_ReadString(msg);
	slot->playernum = MSG_ReadShort(msg);
	(void)MSG_ReadString(msg);

}

/* Snapshot entity events are transmitted independently to each camera. Match
 * the event's server frame in other views' retained snapshots, so an event
 * visible only to a guest still plays once and delayed packets do not replay it. */
static qboolean
SS_EntityEventAlreadySeen(int observer, const frame_t *frame,
	const entity_state_t *state, qboolean teleporter)
{
	int i;
	for (i = 0; i < SS_GetSlotCount(); ++i)
	{
		const frame_t *other;
		const entity_state_t *stream;
		int parsed, j;
		const ss_entity_event_frame_t *emitted = &ss_entity_event_frames[i][frame->serverframe & UPDATE_MASK];
		if (i == observer || !emitted->emitted || emitted->servercount != cl.servercount ||
			emitted->serverframe != frame->serverframe) continue;
		if (i == 0)
		{
			other = &cl.frames[frame->serverframe & UPDATE_MASK];
			stream = cl_parse_entities;
			parsed = cl.parse_entities;
		}
		else
		{
			const ss_local_player_t *slot = &ss_state.slots[i];
			if (slot->servercount != cl.servercount) continue;
			other = &slot->frames[frame->serverframe & UPDATE_MASK];
			stream = slot->parse_entities;
			parsed = slot->parse_entities_num;
		}
		if (!other->valid || other->serverframe != frame->serverframe ||
			parsed - other->parse_entities > MAX_PARSE_ENTITIES) continue;
		for (j = 0; j < other->num_entities; ++j)
		{
			const entity_state_t *seen = &stream[(other->parse_entities + j) & (MAX_PARSE_ENTITIES - 1)];
			if (seen->number == state->number &&
				(teleporter ? !!(seen->effects & EF_TELEPORTER) : seen->event == state->event))
			{
				return true;
			}
		}
	}
	return false;
}

void
SS_FireEntityEvents(int observer, frame_t *frame, entity_state_t *stream)
{
	ss_entity_event_frame_t *emitted = &ss_entity_event_frames[observer][frame->serverframe & UPDATE_MASK];
	centity_t *saved_entities = cl_entities;
	int saved_entity_count = cl_numentities;
	int i;
	if (emitted->emitted && emitted->servercount == cl.servercount &&
		emitted->serverframe == frame->serverframe) return;
	if (observer > 0)
	{
		cl_entities = ss_state.slots[observer].entities;
		cl_numentities = ss_state.slots[observer].entity_count;
	}
	for (i = 0; i < frame->num_entities; ++i)
	{
		entity_state_t *state = &stream[(frame->parse_entities + i) & (MAX_PARSE_ENTITIES - 1)];
		if (state->event && !SS_EntityEventAlreadySeen(observer, frame, state, false))
		{
			CL_EntityEvent(state);
		}
		if ((state->effects & EF_TELEPORTER) &&
			!SS_EntityEventAlreadySeen(observer, frame, state, true))
		{
			CL_TeleporterParticles(state);
		}
	}
	cl_entities = saved_entities;
	cl_numentities = saved_entity_count;
	emitted->serverframe = frame->serverframe;
	emitted->servercount = cl.servercount;
	emitted->emitted = true;
}

static void
SS_CheckPredictionError(ss_local_player_t *slot)
{
	ss_prediction_t *prediction = &slot->prediction;
	const pmove_state_t *movement = &slot->frame.playerstate.pmove;
	int ack = slot->frame.command_ack;
	int index = ack & (CMD_BACKUP - 1);
	int delta[3];

	if (!slot->frame.valid || (movement->pm_flags & PMF_NO_PREDICTION))
	{
		prediction->valid = false;
		prediction->step = 0;
	}
	if (!prediction->valid || ack <= 0 || prediction->sequences[index] != ack)
	{
		VectorClear(prediction->error);
		return;
	}

	VectorSubtract(movement->origin, prediction->origins[index], delta);
	VectorCopy(movement->origin, prediction->origins[index]);

	/* Snap on teleports instead of interpolating across the map. */
	if (abs(delta[0]) + abs(delta[1]) + abs(delta[2]) > 640)
	{
		VectorClear(prediction->error);
		prediction->step = 0;
		return;
	}
	for (int i = 0; i < 3; ++i)
	{
		prediction->error[i] = delta[i] * 0.125f;
	}
}

static void
SS_ParseFrame(ss_local_player_t *slot, sizebuf_t *msg)
{
	frame_t newframe;
	frame_t *old = NULL;
	int cmd;
	int len;
	int area_len;
	int suppress_count;
	int i;

	if (!slot)
	{
		return;
	}

	memset(&newframe, 0, sizeof(newframe));
	newframe.serverframe = MSG_ReadLong(msg);
	newframe.deltaframe = MSG_ReadLong(msg);
	newframe.servertime = newframe.serverframe * 100;
	newframe.command_ack = slot->netchan.incoming_acknowledged;

	if (cls.serverProtocol != 26)
	{
		suppress_count = MSG_ReadByte(msg);
		(void)suppress_count;
	}

	if (newframe.deltaframe <= 0)
	{
		newframe.valid = true;
		old = NULL;
	}
	else
	{
		old = &slot->frames[newframe.deltaframe & UPDATE_MASK];

		if (old->valid && old->serverframe == newframe.deltaframe &&
			slot->parse_entities_num - old->parse_entities <= MAX_PARSE_ENTITIES - 128)
		{
			newframe.valid = true;
		}
	}

	area_len = MSG_ReadByte(msg);
	len = area_len;

	if (len < 0)
	{
		len = 0;
	}
	else if (len > (int)sizeof(newframe.areabits))
	{
		len = (int)sizeof(newframe.areabits);
	}

	MSG_ReadData(msg, &newframe.areabits, len);

	while (area_len-- > len)
	{
		(void)MSG_ReadByte(msg);
	}

	cmd = MSG_ReadByte(msg);

	if (cmd != svc_playerinfo)
	{
		Com_Printf("Split-screen slot %d got 0x%X instead of playerinfo\n",
			slot->local_index + 1, cmd);
		return;
	}

	SS_ParsePlayerstate(slot, old, &newframe, msg);

	cmd = MSG_ReadByte(msg);

	if (cmd != svc_packetentities)
	{
		Com_Printf("Split-screen slot %d got 0x%X instead of packetentities\n",
			slot->local_index + 1, cmd);
		return;
	}

	SS_ParsePacketEntities(slot, old, &newframe, msg);
	slot->frame = newframe;
	slot->frames[newframe.serverframe & UPDATE_MASK] = newframe;
	SS_CheckPredictionError(slot);

	if (newframe.valid && !slot->snapshot_valid)
	{
		for (i = 0; i < 3; ++i)
		{
			slot->viewangles[i] = newframe.playerstate.viewangles[i] -
				SS_GetDeltaAngle(&newframe.playerstate, i);
		}

		SS_ClampSlotPitch(slot, &newframe.playerstate);
	}

	slot->snapshot_valid = newframe.valid;
	if (newframe.valid && slot->servercount == cl.servercount)
	{
		CL_UpdateClawHint(&slot->player_tips, &slot->frame.playerstate);
		SS_FireEntityEvents(slot->local_index, &slot->frame, slot->parse_entities);
	}
}

static void
SS_PushSlotNotify(ss_local_player_t *slot, const char *text, qboolean highlight)
{
	const char *p = text;

	if (!slot || !text || !text[0])
	{
		return;
	}

	while (*p)
	{
		char line[sizeof(slot->notify[0].text)];
		size_t len = 0;

		while (*p == '\r' || *p == '\n')
		{
			p++;
		}
		if (!*p)
		{
			break;
		}
		while (*p && *p != '\r' && *p != '\n')
		{
			if (len + 1 < sizeof(line))
			{
				line[len++] = *p;
			}
			p++;
		}
		line[len] = '\0';

		if (slot->notify_count >= SS_NOTIFY_LINES)
		{
			memmove(&slot->notify[0], &slot->notify[1],
				(SS_NOTIFY_LINES - 1) * sizeof(slot->notify[0]));
			slot->notify_count = SS_NOTIFY_LINES - 1;
		}

		Q_strlcpy(slot->notify[slot->notify_count].text, line,
			sizeof(slot->notify[slot->notify_count].text));
		slot->notify[slot->notify_count].time = cls.realtime;
		slot->notify[slot->notify_count].highlight = highlight;
		slot->notify_count++;
	}
}

static void
SS_ParseServerMessage(ss_local_player_t *slot, sizebuf_t *msg)
{
	int cmd;

	if (!slot || !msg)
	{
		return;
	}

	while (1)
	{
		if (msg->readcount > msg->cursize)
		{
			Com_Printf("Split-screen slot %d received malformed server message\n",
				slot->local_index + 1);
			return;
		}

		cmd = MSG_ReadByte(msg);

		if (cmd == -1)
		{
			break;
		}

		switch (cmd)
		{
			case svc_nop:
				break;

			case svc_disconnect:
				SS_ClearSlotSnapshot(slot);
				slot->connection_state = ca_disconnected;
				return;

			case svc_reconnect:
				SS_ClearSlotSnapshot(slot);
				slot->connection_state = ca_connecting;
				slot->connect_time = cls.realtime - 1500;
				return;

			case svc_print:
			{
				int level = MSG_ReadByte(msg);
				const char *str = MSG_ReadString(msg);
				SS_PushSlotNotify(slot, str, level >= PRINT_HIGH);
				break;
			}

			case svc_centerprint:
			{
				const char *str = MSG_ReadString(msg);
				float dur = Cvar_VariableValue("scr_centertime");
				Q_strlcpy(slot->centerstring, str, sizeof(slot->centerstring));
				slot->centertime_off = dur > 0.0f ? dur : 2.5f;
				break;
			}

			case svc_stufftext:
				SS_HandleStuffText(slot, MSG_ReadString(msg));
				break;

			case svc_serverdata:
				SS_ParseServerData(slot, msg);
				break;

			case svc_configstring:
				SS_ParseConfigString(msg);
				break;

			case svc_sound:
				SS_ParseSoundPacket(slot, msg);
				break;

			case svc_spawnbaseline:
				SS_ParseBaseline(slot, msg);
				break;

			case svc_temp_entity:
				SS_ParseSharedTempEntity(slot, msg);
				break;

			case svc_muzzleflash:
			case svc_muzzleflash_silent:
			{
				sizebuf_t saved_message;
				sizebuf_t local_message;
				byte local_data[8];
				int entnum;
				int weapon;

				saved_message = net_message;
				net_message = *msg;
				entnum = MSG_ReadShort(&net_message);
				weapon = MSG_ReadByte(&net_message);
				*msg = net_message;
				net_message = saved_message;

				if (slot->snapshot_valid && entnum == slot->playernum + 1)
				{
					SS_ParseLocalSlotMuzzleFlash(slot, entnum, weapon,
						cmd == svc_muzzleflash_silent);
				}
				else
				{
					SZ_Init(&local_message, local_data, sizeof(local_data));
					MSG_WriteShort(&local_message, entnum);
					MSG_WriteByte(&local_message, weapon);
					MSG_BeginReading(&local_message);
					SS_ParseSharedMuzzleFlash(slot, &local_message, false,
						cmd == svc_muzzleflash_silent);
				}
				break;
			}

			case svc_muzzleflash2:
			case svc_muzzleflash2_silent:
				SS_ParseSharedMuzzleFlash(slot, msg, true, cmd == svc_muzzleflash2_silent);
				break;

			case svc_download:
				(void)MSG_ReadShort(msg);
				(void)MSG_ReadByte(msg);
				return;

			case svc_frame:
				/* A changing message can share a packet with the old level's last frame. */
				if (slot->connection_state < ca_active)
				{
					return;
				}
				SS_ParseFrame(slot, msg);
				break;

			case svc_inventory:
				SS_ParseInventory(slot, msg);
				break;

			case svc_layout:
				Q_strlcpy(slot->layout, MSG_ReadString(msg), sizeof(slot->layout));
				SCR_QuartermasterPurchase(slot->layout, &slot->qm_purchase);
				break;

			case svc_screen_image:
				CL_ParseScreenImage(&slot->screen_image, msg);
				break;

			case svc_player_tip:
				CL_ParsePlayerTip(&slot->player_tips, msg);
				break;

			case svc_playerinfo:
			case svc_packetentities:
			case svc_deltapacketentities:
			default:
				Com_DPrintf("Split-screen slot %d got unsupported server cmd %d\n",
					slot->local_index + 1, cmd);
				return;
		}
	}
}

static qboolean
SS_ShouldShowSharedScoreboard(void)
{
	int i;

	if (cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_QUARTERMASTER)
	{
		return false;
	}

	for (i = 0; i < SS_GetSlotCount(); ++i)
	{
		const ss_local_player_t *slot = &ss_state.slots[i];

		if (slot->active && slot->state != SS_SLOT_DROPPED &&
			slot->scoreboard_down)
		{
			return true;
		}
	}

	return false;
}

static int
SS_GetSlotIndexForServerClient(const client_t *server_client)
{
	int i;

	if (!server_client)
	{
		return -1;
	}

	for (i = 0; i < SS_GetSlotCount(); ++i)
	{
		client_t *slot_client;

		if (!SS_FindServerClientForSlot(&ss_state.slots[i], &slot_client, NULL))
		{
			continue;
		}

		if (slot_client == server_client)
		{
			return i;
		}
	}

	return -1;
}

static void
SS_DrawSharedScoreboard(void)
{
	typedef struct
	{
		client_t *server_client;
		int score;
		int local_slot;
	} ss_score_entry_t;

	ss_score_entry_t entries[MAX_CLIENTS];
	float scale;
	int count = 0;
	int i;
	int j;
	int x;
	int y;

	if (!SS_ShouldShowSharedScoreboard())
	{
		return;
	}

	for (i = 0; i < (int)maxclients->value && count < MAX_CLIENTS; ++i)
	{
		client_t *server_client = &svs.clients[i];
		const player_state_t *ps;

		if (server_client->state != cs_spawned)
		{
			continue;
		}

		ps = &server_client->frames[sv.framenum & UPDATE_MASK].ps;
		entries[count].server_client = server_client;
		entries[count].score = ps->stats[STAT_FRAGS];
		entries[count].local_slot = SS_GetSlotIndexForServerClient(server_client);
		++count;
	}

	for (i = 0; i < count; ++i)
	{
		for (j = i + 1; j < count; ++j)
		{
			if (entries[j].score > entries[i].score)
			{
				ss_score_entry_t temp = entries[i];
				entries[i] = entries[j];
				entries[j] = temp;
			}
		}
	}

	if (SCR_UseHandheldScores(viddef.width, viddef.height))
	{
		handheld_score_t rows[DM_TABLE_ROWS];
		int visible = Q_min(count, ARRLEN(rows));

		for (i = 0; i < visible; ++i)
		{
			const client_t *client = entries[i].server_client;
			int slot = entries[i].local_slot;

			rows[i] = (handheld_score_t){client->name, entries[i].score, client->ping,
				-1, slot < 0 ? -1 : slot + 1};
		}
		SCR_DrawHandheldScores(rows, visible, 0, 0, viddef.width, viddef.height);
		return;
	}

	if (viddef.width <= 400 || viddef.height <= 300)
	{
		int score_x = viddef.width - 104;
		int ping_x = viddef.width - 48;
		int name_columns = (score_x - 20) / 8;
		int visible = (viddef.height - 62) / 14;

		Draw_Fill(0, 0, viddef.width, viddef.height, 219);
		Draw_Fill(8, 8, 3, 18, 140);
		SS_DrawCompactString(20, 13, "SCOREBOARD", (viddef.width - 28) / 8, true);
		Draw_Fill(8, 34, viddef.width - 16, 1, 140);
		SS_DrawCompactString(12, 43, "PLAYER", name_columns, false);
		SS_DrawCompactString(score_x, 43, "SCORE", 5, false);
		SS_DrawCompactString(ping_x, 43, "PING", 4, false);
		for (i = 0; i < count && i < visible; ++i)
		{
			char name[48];
			qboolean local = entries[i].local_slot >= 0;
			y = 58 + i * 14;
			if (local)
			{
				Draw_Fill(8, y - 3, viddef.width - 16, 13, 50);
				Com_sprintf(name, sizeof(name), "P%d %s", entries[i].local_slot + 1,
					entries[i].server_client->name);
			}
			else
			{
				Q_strlcpy(name, entries[i].server_client->name, sizeof(name));
			}
			SS_DrawCompactString(12, y, name, name_columns, local);
			SS_DrawCompactString(score_x, y, va("%d", entries[i].score), 5, local);
			SS_DrawCompactString(ping_x, y, va("%d", entries[i].server_client->ping), 4, local);
		}
		return;
	}

	scale = SCR_GetMenuScale();
	Draw_Fill(0, 0, viddef.width, viddef.height, 0);
	Draw_Fill((int)(24 * scale), (int)(18 * scale),
		viddef.width - (int)(48 * scale), viddef.height - (int)(36 * scale), 8);
	Draw_Fill((int)(28 * scale), (int)(22 * scale),
		viddef.width - (int)(56 * scale), viddef.height - (int)(44 * scale), 0);

	SS_DrawString((int)(36 * scale), (int)(32 * scale), "SCOREBOARD", true, scale);
	SS_DrawString((int)(36 * scale), (int)(48 * scale), "NAME", false, scale);
	SS_DrawString((int)(220 * scale), (int)(48 * scale), "SCORE", false, scale);
	SS_DrawString((int)(276 * scale), (int)(48 * scale), "PING", false, scale);

	x = (int)(36 * scale);
	y = (int)(64 * scale);

	for (i = 0; i < count && i < 12; ++i)
	{
		char name[48];
		qboolean highlighted = entries[i].local_slot >= 0;

		if (entries[i].local_slot >= 0)
		{
			Com_sprintf(name, sizeof(name), "P%d %s",
				entries[i].local_slot + 1, entries[i].server_client->name);
		}
		else
		{
			Q_strlcpy(name, entries[i].server_client->name, sizeof(name));
		}

		SS_DrawString(x, y + (int)(i * 12 * scale), name, highlighted, scale);
		SS_DrawString((int)(220 * scale), y + (int)(i * 12 * scale),
			va("%d", entries[i].score), highlighted, scale);
		SS_DrawString((int)(276 * scale), y + (int)(i * 12 * scale),
			va("%d", entries[i].server_client->ping), highlighted, scale);
	}
}

static const frame_t *
SS_GetViewFrame(const ss_local_player_t *slot)
{
	if (!slot || !slot->active || slot->state == SS_SLOT_DROPPED)
	{
		return NULL;
	}
	if (slot->local_index == 0)
	{
		return cl.frame.valid ? &cl.frame : NULL;
	}

	/* A secondary's model indices belong to its own map registration. */
	return slot->connection_state == ca_active && slot->snapshot_valid &&
		slot->frame.valid && slot->servercount == cl.servercount ? &slot->frame : NULL;
}

static qboolean
SS_IsSlotInventoryOpen(int slot_index)
{
	const ss_local_player_t *slot = SS_GetSlot(slot_index);
	const frame_t *frame = SS_GetViewFrame(slot);

	return frame && (frame->playerstate.stats[STAT_LAYOUTS] & 2) != 0;
}

static float
SS_GetViewportScale(const ss_viewport_t *viewport, float base_scale)
{
	float width_scale;
	float height_scale;
	float limit;

	if (!viewport || base_scale <= 0.0f)
	{
		return 0.0f;
	}

	width_scale = viewport->w / 320.0f;
	height_scale = viewport->h / 240.0f;
	limit = width_scale;

	if (height_scale < limit)
	{
		limit = height_scale;
	}

	if (limit < 0.5f)
	{
		limit = 0.5f;
	}

	if (base_scale > limit)
	{
		base_scale = limit;
	}

	return base_scale;
}

static qboolean SS_IsSlotADSActive(int slot_index, const player_state_t *ps);

static void
SS_DrawViewportCrosshair(const ss_viewport_t *viewport, const ss_local_player_t *slot,
	const player_state_t *ps, float scale)
{
	char crosshair_pic[MAX_QPATH];
	int crosshair_width;
	int crosshair_height;
	float assist_x, assist_y;
	refdef_t view = cl.refdef;

	if (!viewport || scale <= 0.0f || (ps->stats[STAT_LAYOUTS] & LAYOUT_JEEP_DRIVER))
		return;

	if (ps->pmove.pm_type == PM_VEHICLE)
	{
		const frame_t *frame = SS_GetViewFrame(slot);
		const entity_state_t *entities = slot->local_index == 0 ? cl_parse_entities : slot->parse_entities;
		SS_ApplyPlayerView(&view, slot, ps, NULL, viewport);
		CL_TankReticleOffset(&view, frame, SS_GetPreviousPlayerState(slot), entities,
			SS_GetSlotViewLerp(slot), slot->viewangles, &assist_x, &assist_y);
		SCR_DrawTankReticle(&view, assist_x, assist_y);
		return;
	}
	if (!crosshair->value)
		return;

	if (crosshair->value < 0)
	{
		Com_sprintf(crosshair_pic, sizeof(crosshair_pic), "ch0");
	}
	else if (crosshair->value > 3)
	{
		Com_sprintf(crosshair_pic, sizeof(crosshair_pic), "ch3");
	}
	else
	{
		Com_sprintf(crosshair_pic, sizeof(crosshair_pic), "ch%i", (int)crosshair->value);
	}
	Draw_GetPicSize(&crosshair_width, &crosshair_height, crosshair_pic);

	if (crosshair_width <= 0 || crosshair_height <= 0)
	{
		return;
	}

	if (crosshair_scale->value > 0)
	{
		scale = crosshair_scale->value;
		scale = SS_GetViewportScale(viewport, scale);
	}

	SS_ApplyPlayerView(&view, slot, ps, NULL, viewport);
	if (CL_ViewLadderAim(slot->local_index) && CL_ViewLadderAim(slot->local_index)->active)
	{
		PP_LadderAimReticle(CL_ViewLadderAim(slot->local_index), view.viewangles, view.width,
			view.height, view.fov_x, view.fov_y, &assist_x, &assist_y);
	}
	else
	{
		PP_AimAssistReticle(ps, view.viewangles, view.width, view.height, view.fov_x, view.fov_y,
			(slot->local_index == 0 ? Key_UsingGamepad() : slot->device_index >= 2) &&
				!CL_IsKnifeEquipped(ps) && !SS_IsSlotADSActive(slot->local_index, ps) &&
				Cvar_VariableValue("cl_aimassist") > 0,
			&assist_x, &assist_y);
	}
	SCR_DrawBloom(viewport->x + viewport->w / 2 + (int)assist_x,
		viewport->y + viewport->h / 2 + (int)assist_y, scale,
		ps, SS_GetPreviousPlayerState(slot), SS_GetSlotViewLerp(slot));
	Draw_PicScaled(viewport->x + (viewport->w - crosshair_width * scale) / 2 + (int)assist_x,
		viewport->y + (viewport->h - crosshair_height * scale) / 2 + (int)assist_y,
		crosshair_pic, scale);
}

static void
SS_DrawViewportStringAtBottom(const ss_viewport_t *viewport, const char *text,
	int line_index, qboolean highlighted, float scale)
{
	int y;

	if (!viewport || !text || !text[0] || scale <= 0.0f)
	{
		return;
	}

	if (SCR_UseHandheldScores(viddef.width, viddef.height))
	{
		int cols = (viewport->w - 8) / 8;
		y = viewport->y + viewport->h - 11 - line_index * 10;
		Draw_Fill(viewport->x + 2, y - 1, Q_min(cols, (int)strlen(text)) * 8 + 4, 10, PP_UI_SURFACE);
		SS_DrawCompactString(viewport->x + 4, y, text, cols, highlighted);
		return;
	}
	y = viewport->y + viewport->h - (int)((12 + line_index * 10) * scale);
	SS_DrawString(viewport->x + (int)(8 * scale), y, text, highlighted, scale);
}

static void
SS_DrawViewportInventory(int slot_index, const ss_viewport_t *viewport, float scale)
{
	const ss_local_player_t *slot = SS_GetSlot(slot_index);
	const frame_t *frame = SS_GetViewFrame(slot);
	const int *inv = (slot_index == 0) ? cl.inventory : (slot ? slot->inventory : NULL);
	int index[MAX_ITEMS];
	int count = 0;
	int selected_num = 0;
	int selected_item;
	int top;
	int i;
	int x;
	int y;
	int display_items = 7;

	if (!viewport || scale <= 0.0f || !inv)
	{
		return;
	}

	if (!frame || !SS_IsSlotInventoryOpen(slot_index))
	{
		return;
	}

	selected_item = frame->playerstate.stats[STAT_SELECTED_ITEM];

	for (i = 0; i < MAX_ITEMS; ++i)
	{
		if (i == selected_item)
		{
			selected_num = count;
		}

		if (inv[i] > 0)
		{
			index[count++] = i;
		}
	}

	if (count <= 0)
	{
		return;
	}

	const ss_viewport_t safe = SCR_GameBirdHUDViewport(*viewport);
	if (safe.w >= 240 && safe.h >= 180 && (safe.w != viewport->w || safe.h != viewport->h))
	{
		Draw_Fill(viewport->x, viewport->y, viewport->w, viewport->h, PP_UI_SURFACE);
		x = safe.x + 8;
		y = safe.y + 6;
		SS_DrawTVText(x, y, safe.w - 16, "INVENTORY", true);
		display_items = Q_min(count, (safe.h - 72) / 22);
		top = Q_clamp(selected_num - display_items / 2, 0, count - display_items);
		for (i = top; i < top + display_items; ++i)
		{
			int item = index[i];
			char line[128];
			int row_y = y + 22 + (i - top) * 22;
			qboolean selected = item == selected_item;
			Com_sprintf(line, sizeof(line), "%3d %s", inv[item], cl.configstrings[CS_ITEMS + item]);
			Draw_Fill(x - 3, row_y - 2, safe.w - 10, 20, selected ? PP_UI_FOCUS : PP_UI_ROW);
			SS_DrawTVText(x, row_y, safe.w - 16, line, selected);
		}
		SS_DrawTVText(x, safe.y + safe.h - 41, safe.w - 16, "LEFT/RIGHT SELECT", false);
		SS_DrawTVText(x, safe.y + safe.h - 21, safe.w - 16, "UP USE  DOWN BACK", false);
		return;
	}

	if (SCR_UseHandheldScores(viddef.width, viddef.height))
	{
		int cols = (viewport->w - 8) / 8;
		x = viewport->x + 4;
		y = viewport->y + 4;
		display_items = Q_min(count, (viewport->h - 40) / 12);
		top = Q_clamp(selected_num - display_items / 2, 0, count - display_items);
		Draw_Fill(viewport->x, viewport->y, viewport->w, viewport->h, PP_UI_SURFACE);
		SS_DrawCompactString(x, y, "QTY  ITEM", cols, true);
		for (i = top; i < top + display_items; ++i)
		{
			char line[96];
			int item = index[i];
			Com_sprintf(line, sizeof(line), "%3d %s", inv[item], cl.configstrings[CS_ITEMS + item]);
			SS_DrawCompactString(x, y + 13 + (i - top) * 12, line, cols, item == selected_item);
		}
		SS_DrawViewportStringAtBottom(viewport, "L/R SELECT", 1, false, 1);
		SS_DrawViewportStringAtBottom(viewport, "UP USE DN BACK", 0, false, 1);
		return;
	}
	if (viewport->h < (int)(200 * scale))
	{
		display_items = 5;
	}

	top = selected_num - display_items / 2;

	if (count - top < display_items)
	{
		top = count - display_items;
	}

	if (top < 0)
	{
		top = 0;
	}

	x = viewport->x + (int)(16 * scale);
	y = viewport->y + (int)(52 * scale);

	Draw_Fill(viewport->x + (int)(12 * scale), viewport->y + (int)(20 * scale),
		viewport->w - (int)(24 * scale), viewport->h - (int)(40 * scale), 8);
	Draw_Fill(viewport->x + (int)(16 * scale), viewport->y + (int)(24 * scale),
		viewport->w - (int)(32 * scale), viewport->h - (int)(48 * scale), 0);

	SS_DrawString(x, viewport->y + (int)(28 * scale), "INVENTORY", true, scale);
	SS_DrawString(x, viewport->y + (int)(40 * scale), "USE  COUNT  ITEM", false, scale);

	for (i = top; i < count && i < top + display_items; ++i)
	{
		int item = index[i];
		char line[128];
		qboolean selected = (item == selected_item);
		const char *item_name = cl.configstrings[CS_ITEMS + item];

		Com_sprintf(line, sizeof(line), "%3d  %5d  %s",
			i + 1, inv[item],
			item_name[0] ? item_name : "unknown");
		SS_DrawString(x, y + (int)((i - top) * 10 * scale), line, selected, scale);
	}

	SS_DrawViewportStringAtBottom(viewport, "DPAD L/R SELECT  DPAD UP USE", 0,
		false, scale);
	SS_DrawViewportStringAtBottom(viewport, "DPAD DOWN CLOSE", 1, false, scale);
}

static const char *
SS_GetADSOverlayPicName(const player_state_t *ps)
{
	const char *gun_model;

	if (!ps || ps->gunindex <= 0 || ps->gunindex >= MAX_MODELS)
	{
		return NULL;
	}

	gun_model = cl.configstrings[CS_MODELS + ps->gunindex];

	if (!gun_model || !gun_model[0])
	{
		return NULL;
	}

	if (strstr(gun_model, "v_blast")) return NULL; /* aligned 3D viewmodel */
	if (strstr(gun_model, "v_shotg2")) return NULL; /* aligned 3D viewmodel */
	if (strstr(gun_model, "v_shotg")) return NULL; /* aligned 3D viewmodel */
	if (strstr(gun_model, "v_thunderhead")) return NULL; /* aligned 3D viewmodel */
	if (strstr(gun_model, "v_machn")) return NULL; /* aligned 3D viewmodel */
	if (strstr(gun_model, "v_smg")) return NULL; /* aligned 3D viewmodel */
	if (strstr(gun_model, "v_chain")) return NULL; /* aligned 3D viewmodel */
	if (strstr(gun_model, "v_handgr")) return "ads_handgrenade.png";
	if (strstr(gun_model, "v_launch")) return NULL; /* aligned 3D viewmodel */
	if (strstr(gun_model, "v_rocket")) return NULL; /* aligned 3D viewmodel */
	if (strstr(gun_model, "v_hyperb")) return NULL; /* aligned 3D viewmodel */
	if (strstr(gun_model, "v_rail")) return NULL; /* aligned 3D scope/viewmodel */
	if (strstr(gun_model, "v_bfg")) return NULL; /* aligned 3D viewmodel */

	return NULL;
}

static qboolean
SS_IsSlotADSActive(int slot_index, const player_state_t *ps)
{
	const ss_local_player_t *slot = SS_GetSlot(slot_index);
	const char *overlay_pic;

	if (!slot || cls.key_dest != key_game)
	{
		return false;
	}

	if (slot_index == 0)
	{
		if (!(cl.cmd.buttons & BUTTON_ADS))
		{
			return false;
		}
	}
	else if (!slot->ads_down || slot->menu_open || slot->state == SS_SLOT_DROPPED)
	{
		return false;
	}

	if (CL_UsesModelADS(ps))
	{
		return true;
	}

	overlay_pic = CL_PlayerADSPic(CL_ColorClientinfo(slot_index == 0 ? cl.playernum : slot->playernum),
		SS_GetADSOverlayPicName(ps));
	return overlay_pic && Draw_FindPic(overlay_pic) != NULL;
}

/* Same per-weapon recoil as the main view, including tuning overrides. */
static const pp_recoil_config_t *
SS_GetViewmodelRecoil(const player_state_t *ps)
{
	return PP_RecoilForPlayerState(ps);
}

static void
SS_TriggerSlotViewmodelKick(ss_local_player_t *slot,
	const pp_recoil_config_t *recoil_cfg, qboolean ads_active, float current_time)
{
	if (!slot || !recoil_cfg)
	{
		return;
	}

	slot->viewmodel_recoil = recoil_cfg->strength;
	slot->last_attack_time = current_time;

	if (ads_active)
	{
		slot->ads_kick_offset += 20.0f;

		if (slot->ads_kick_offset > 40.0f)
		{
			slot->ads_kick_offset = 40.0f;
		}
	}
}

static void
SS_UpdateSlotCombatVisualState(int slot_index, const player_state_t *ps,
	qboolean ads_active)
{
	ss_local_player_t *slot = SS_GetSlot(slot_index);
	const pp_recoil_config_t *recoil_cfg;
	float dt;
	float current_time;
	int muzzle_seq;

	if (!slot || !ps)
	{
		return;
	}

	dt = cls.rframetime;

	if (dt < 0.0f)
	{
		dt = 0.0f;
	}
	else if (dt > 0.1f)
	{
		dt = 0.1f;
	}

	current_time = cls.realtime * 0.001f;
	recoil_cfg = SS_GetViewmodelRecoil(ps);
	muzzle_seq = (slot_index == 0) ? pp_viewmodel_muzzle_seq : slot->muzzle_flash_seq;

	{
		qboolean ads_toggle = Cvar_VariableValue("cl_ads_toggle") != 0.0f;

		if (ps->pmove.pm_type == PM_VEHICLE)
		{
			slot->ads_down = slot->ads_key_down;
		}
		else if ((!ads_toggle && !slot->ads_key_down) ||
			(ads_toggle && (slot->last_gunindex != ps->gunindex ||
			ps->pmove.pm_type != PM_NORMAL)))
		{
			slot->ads_down = false; /* hold mode released or toggled aim ended */
		}
	}

	if (slot->last_gunindex != ps->gunindex)
	{
		slot->viewmodel_raise = 0.0f;
		slot->viewmodel_recoil = 0.0f;
		slot->ads_kick_offset = 0.0f;
		slot->viewmodel_valid = false;
		slot->last_gunindex = ps->gunindex;
		slot->pending_rounds = 0;
	}

	/* Recover the previous kick before applying a newly confirmed shot. */
	slot->viewmodel_recoil = Q_max(0.0f, slot->viewmodel_recoil - dt * recoil_cfg->recovery);
	if (muzzle_seq != slot->last_muzzle_flash_seq && !CL_IsKnifeEquipped(ps))
	{
		int rounds = slot_index == 0 ? pp_viewmodel_muzzle_rounds : slot->muzzle_flash_rounds;

		SS_TriggerSlotViewmodelKick(slot, recoil_cfg, ads_active, current_time);
		/* Kick the rest of this tick's rounds evenly across its 100 ms. */
		slot->pending_rounds = Q_clamp(rounds, 1, 3) - 1;
		slot->round_spacing = 0.1f / (slot->pending_rounds + 1);
		slot->next_round_time = current_time + slot->round_spacing;
	}
	else if (slot->pending_rounds > 0 && current_time >= slot->next_round_time &&
		!CL_IsKnifeEquipped(ps))
	{
		slot->viewmodel_recoil = Q_max(slot->viewmodel_recoil, recoil_cfg->strength);
		slot->pending_rounds--;
		slot->next_round_time += slot->round_spacing;
	}

	slot->last_muzzle_flash_seq = muzzle_seq;
	slot->ads_active = ads_active;
	if (slot_index > 0)
	{
		const qboolean flamethrower = ps->gunindex > 0 && ps->gunindex < MAX_MODELS &&
			strstr(cl.configstrings[CS_MODELS + ps->gunindex], "v_hyperb") != NULL;
		const qboolean aiming = SS_SlotADSHeld(slot) && !slot->menu_open &&
			ps->pmove.pm_type == PM_NORMAL &&
			!CL_IsKnifeEquipped(ps) &&
			!flamethrower;

		slot->scope_fov = PP_ScopeUpdate(&slot->scope, ps->gunindex,
			CL_IsSniperEquipped(ps), aiming, SS_SlotScopeLevel(slot),
			PP_ScopePlainFov(&slot->plain_fov, ps->fov, aiming), dt);
	}
	PP_ModelADSUpdate(&slot->model_ads, CL_UsesModelADS(ps), ads_active,
		ps->gunindex, cl.servercount, current_time, dt);

	slot->viewmodel_raise += dt * 4.0f;

	if (slot->viewmodel_raise > 1.0f)
	{
		slot->viewmodel_raise = 1.0f;
	}

	slot->ads_kick_offset -= dt * 68.0f;

	if (slot->ads_kick_offset < 0.0f || !ads_active)
	{
		slot->ads_kick_offset = 0.0f;
	}
}

static qboolean
SS_DrawViewportADSOverlay(int slot_index, const ss_viewport_t *viewport,
	const player_state_t *ps)
{
	const char *overlay_pic;
	ss_local_player_t *slot = SS_GetSlot(slot_index);
	float scale;
	int pic_w = 0;
	int pic_h = 0;
	int draw_w;
	int draw_h;
	int draw_x;
	int draw_y;
	int max_kick_y;
	int kick_y = 0;

	if (!viewport || !SS_IsSlotADSActive(slot_index, ps))
	{
		return false;
	}
	/* The mortar keeps the crosshair for targeting its overhead strike. */
	if (CL_UsesModelADS(ps))
	{
		return !CL_KeepsADSCrosshair(ps);
	}

	overlay_pic = CL_PlayerADSPic(CL_ColorClientinfo(slot_index == 0 ? cl.playernum : slot->playernum),
		SS_GetADSOverlayPicName(ps));

	if (!overlay_pic)
	{
		return false;
	}

	Draw_GetPicSize(&pic_w, &pic_h, overlay_pic);

	if (pic_w <= 0 || pic_h <= 0)
	{
		return false;
	}

	if (slot)
	{
		kick_y = (int)(slot->ads_kick_offset + 0.5f);
	}

	scale = Q_min(viewport->w / (float)pic_w, viewport->h / (float)pic_h);
	scale *= 0.92f;

	if (scale <= 0.0f)
	{
		return false;
	}

	draw_w = (int)(pic_w * scale + 0.5f);
	draw_h = (int)(pic_h * scale + 0.5f);
	draw_x = viewport->x + (viewport->w - draw_w) / 2;
	draw_y = viewport->y + (viewport->h - draw_h) / 2;
	max_kick_y = Q_max((viewport->h - draw_h) / 2, 0);

	if (kick_y > max_kick_y)
	{
		kick_y = max_kick_y;
	}

	draw_y += kick_y;

	Draw_StretchPic(draw_x, draw_y, draw_w, draw_h, overlay_pic);
	return true;
}

static qboolean
SS_AddSlotViewWeapon(int slot_index, const refdef_t *refdef,
	const player_state_t *ps, entity_t *view_weapon)
{
	entity_t gun = {0};
	ss_local_player_t *slot = SS_GetSlot(slot_index);
	const player_state_t *ops;
	const pp_recoil_config_t *recoil_cfg;
	vec3_t base_origin;
	vec3_t base_angles;
	vec3_t forward;
	vec3_t right;
	vec3_t up;
	float current_time;
	float time_since_fire;
	float bob_scale;
	float bob_up;
	float bob_right;
	float hide;
	float lerp;
	float ads_blend;
	pp_model_ads_config_t ads_config;
	qboolean knife = CL_IsKnifeEquipped(ps);
	qboolean dual = CL_DualPistols(ps);
	qboolean model_ads = CL_UsesModelADS(ps);
	int i;

	if (!refdef || !ps || !cl_gun->value ||
		(SS_IsSlotADSActive(slot_index, ps) && !model_ads))
	{
		return false;
	}

	if (ps->gunindex <= 0 || ps->gunindex >= MAX_MODELS)
	{
		return false;
	}

	if (SS_SlotScopeProgress(slot_index, ps) > PP_SCOPE_MODEL_HIDDEN_PROGRESS)
	{
		return false; /* the scope picture, not a 3D scope tube */
	}

	if (ps->fov > 90.0f && cl_gun->value < 2.0f)
	{
		return false;
	}

	if (gun_model)
	{
		gun.model = gun_model;
	}
	else
	{
		gun.model = cl.model_draw[ps->gunindex];
	}

	if (!gun.model)
	{
		return false;
	}

	ops = SS_GetPreviousPlayerState(slot);
	lerp = SS_GetSlotViewLerp(slot);
	ads_blend = slot && model_ads ? PP_ModelADSAmount(&slot->model_ads) : 0.0f;
	ads_config = CL_GetModelADSConfig(ps);
	AngleVectors(refdef->viewangles, forward, right, up);

	for (i = 0; i < 3; ++i)
	{
		gun.origin[i] = refdef->vieworg[i] + (1.0f - ads_blend) * (ops->gunoffset[i] +
			lerp * (ps->gunoffset[i] - ops->gunoffset[i]));
		gun.oldorigin[i] = gun.origin[i];
		gun.angles[i] = refdef->viewangles[i] + (1.0f - ads_blend) *
			LerpAngle(ops->gunangles[i], ps->gunangles[i], lerp);
	}
	VectorMA(gun.origin, ads_blend * ads_config.forward, forward, gun.origin);
	VectorMA(gun.origin, ads_blend * ads_config.right, right, gun.origin);
	VectorMA(gun.origin, ads_blend * ads_config.up, up, gun.origin);

	VectorCopy(gun.origin, base_origin);
	VectorCopy(gun.angles, base_angles);

	recoil_cfg = SS_GetViewmodelRecoil(ps);
	current_time = cls.realtime * 0.001f;
	time_since_fire = current_time - (slot ? slot->last_attack_time : 0.0f);
	bob_scale = (time_since_fire < 0.25f) ? 0.25f : 1.0f;
	bob_scale *= 1.0f - ads_blend;
	bob_up = sinf(current_time * 2.0f) * 0.45f * bob_scale;
	bob_right = sinf(current_time * 1.5f) * 0.35f * bob_scale;
	hide = 1.0f - (slot ? slot->viewmodel_raise : 1.0f);

	VectorMA(gun.origin, bob_up, up, gun.origin);
	VectorMA(gun.origin, bob_right, right, gun.origin);
	VectorMA(gun.origin, -hide * 18.0f, up, gun.origin);
	VectorMA(gun.origin, -hide * 10.0f, forward, gun.origin);
	gun.angles[PITCH] += hide * 22.0f;
	gun.angles[ROLL] += hide * 8.0f;

	if (slot)
	{
		if (!dual)
		{
			VectorMA(gun.origin, -slot->viewmodel_recoil * recoil_cfg->push_back,
				forward, gun.origin);
			VectorMA(gun.origin, slot->viewmodel_recoil, up, gun.origin);
			gun.angles[PITCH] -= slot->viewmodel_recoil * recoil_cfg->pitch_kick;
		}
		gun.angles[ROLL] += sinf(current_time * 1.5f) * 0.75f * bob_scale;
		gun.angles[YAW] += sinf(current_time) * 0.5f * bob_scale;
	}

	if (slot)
	{
		vec3_t proc_origin;
		vec3_t proc_angles;
		float smooth = Q_clamp(cls.rframetime * 24.0f, 0.0f, 1.0f);

		if (!slot->viewmodel_valid)
		{
			for (i = 0; i < 3; ++i)
			{
				slot->viewmodel_origin[i] = gun.origin[i] - base_origin[i];
				slot->viewmodel_angles[i] =
					SS_ViewmodelAngleOffset(gun.angles[i], base_angles[i]);
			}
			slot->viewmodel_valid = true;
		}
		else
		{
			float max_origin_error = 0.0f;

			for (i = 0; i < 3; ++i)
			{
				proc_origin[i] = gun.origin[i] - base_origin[i];
				proc_angles[i] = SS_ViewmodelAngleOffset(gun.angles[i], base_angles[i]);
			}

			for (i = 0; i < 3; ++i)
			{
				float origin_error = fabsf(proc_origin[i] - slot->viewmodel_origin[i]);

				if (origin_error > max_origin_error)
				{
					max_origin_error = origin_error;
				}
			}

			if (max_origin_error > 4.0f)
			{
				smooth = 1.0f;
			}
			else if (max_origin_error > 1.5f)
			{
				smooth = Q_max(smooth, 0.6f);
			}

			for (i = 0; i < 3; ++i)
			{
				slot->viewmodel_origin[i] +=
					(proc_origin[i] - slot->viewmodel_origin[i]) * smooth;
				slot->viewmodel_angles[i] =
					LerpAngle(slot->viewmodel_angles[i], proc_angles[i], smooth);
			}
		}

		for (i = 0; i < 3; ++i)
		{
			gun.origin[i] = base_origin[i] + slot->viewmodel_origin[i];
			gun.angles[i] = base_angles[i] + slot->viewmodel_angles[i];
		}
	}

	PP_ModelADSConstrainMotion(ads_config, ads_blend, recoil_cfg->push_back,
		forward, right, up, base_origin, base_angles, gun.origin, gun.angles);

	/* Interpolate authored weapon poses in each viewport. */
	gun.frame = model_ads ? PP_ModelADSFrame(ads_config, ps->gunframe) : ps->gunframe;
	gun.oldframe = gun.frame;
	gun.backlerp = 0.0f;
	if ((knife || ads_config.animated) && ps->gunindex == ops->gunindex)
	{
		gun.oldframe = knife ? ops->gunframe :
			PP_ModelADSPreviousFrame(ads_config, ops->gunframe, gun.frame);
		gun.backlerp = 1.0f - lerp;
	}
	if (knife || model_ads)
	{
		/* Interpolation stays in the resolved weapon's local space.
		 * Matching origins also enables the rigid weapons' static cache. */
		VectorCopy(gun.origin, gun.oldorigin);
	}
	gun.flags = RF_MINLIGHT | RF_DEPTHHACK | RF_WEAPONMODEL;
	const clientinfo_t *owner = CL_ColorClientinfo(slot_index == 0 ? cl.playernum : slot->playernum);
	if (PP_InfectedView(ps->stats))
		CL_ZombieHands(&gun, ps, owner);
	else
		gun.skin = CL_PlayerWeaponSkin(owner, cl.configstrings[CS_MODELS + ps->gunindex]);
	if (dual)
	{
		CL_AddDualPistols(&gun, refdef, CL_ViewLadderAim(slot_index), ads_blend,
			slot->viewmodel_recoil * slot->viewmodel_raise, ps);
	}
	else
	{
		CL_AimViewWeapon(&gun, refdef, CL_ViewLadderAim(slot_index), ads_blend);
		V_AddEntity(&gun);
	}
	*view_weapon = gun;
	return true;
}

static void
SS_BuildSlotUserinfo(ss_local_player_t *slot)
{
	char name[64];
	char skin[MAX_QPATH];
	const char *base_name;

	if (!slot)
	{
		return;
	}

	Q_strlcpy(slot->userinfo, Cvar_Userinfo(), sizeof(slot->userinfo));
	/* Split-screen views match events by server frame number, so every slot
	   stays on the 10 Hz stream whatever rate the server runs at. */
	Info_RemoveKey(slot->userinfo, "cl_updaterate");
	if (slot != &ss_state.slots[0])
	{
		/* The first screen and its progress belong to the first player. */
		Info_RemoveKey(slot->userinfo, "pp_play");
	}
	/* Always override the primary player's preference, even for Auto. */
	char voice[2] = { '0' + slot->profile.voice, 0 };
	Info_SetValueForKey(slot->userinfo, "pp_voice", voice);

	if (slot->profile.name[0])
	{
		Info_SetValueForKey(slot->userinfo, "name", slot->profile.name);
	}
	else if (slot->local_index > 0)
	{
		base_name = Info_ValueForKey(slot->userinfo, "name");
		Com_sprintf(name, sizeof(name), "%s P%d", base_name[0] ? base_name : "Player",
			slot->local_index + 1);
		Info_SetValueForKey(slot->userinfo, "name", name);
	}

	if (slot->team != PP_TEAM_AUTO)
	{
		const char *color = PP_TeamColor(slot->team);
		Com_sprintf(skin, sizeof(skin), "soldier/%s", color);
		Info_SetValueForKey(slot->userinfo, "skin", skin);
		Info_SetValueForKey(slot->userinfo, "pp_team", color);
	}
	else if (slot->model[0] && slot->skin[0])
	{
		Com_sprintf(skin, sizeof(skin), "%s/%s", slot->model, slot->skin);
		Info_SetValueForKey(slot->userinfo, "skin", skin);
	}
}

void
SS_ApplyProfileUserinfo(ss_local_player_t *slot)
{
	if (!ss_state.session_active)
	{
		return;
	}

	if (slot->local_index == 0)
	{
		userinfo_modified = true;
	}
	else
	{
		slot->profile_userinfo_modified = true;
	}
}

static void
SS_SendSlotConnect(ss_local_player_t *slot)
{
	netadr_t adr;
	int previous_slot;

	if (!slot)
	{
		return;
	}

	memset(&adr, 0, sizeof(adr));
	NET_StringToAdr("localhost", &adr);
	adr.port = BigShort(PORT_SERVER);

	SS_BuildSlotUserinfo(slot);
	slot->profile_userinfo_modified = false;
	slot->connect_time = cls.realtime;
	slot->connection_state = ca_connecting;

	previous_slot = NET_GetLoopbackSlot(NS_CLIENT);
	NET_SetLoopbackSlot(NS_CLIENT, slot->loopback_slot);
	Netchan_OutOfBandPrint(NS_CLIENT, adr, "connect %i %i %i \"%s\"\n",
		PROTOCOL_VERSION, (int)Cvar_VariableValue("qport"), 0, slot->userinfo);
	NET_SetLoopbackSlot(NS_CLIENT, previous_slot);
}

static void
SS_TransmitSlot(ss_local_player_t *slot, int length, byte *data)
{
	int previous_slot;

	if (!slot || slot->connection_state < ca_connected)
	{
		return;
	}

	previous_slot = NET_GetLoopbackSlot(NS_CLIENT);
	NET_SetLoopbackSlot(NS_CLIENT, slot->loopback_slot);
	Netchan_Transmit(&slot->netchan, length, data);
	NET_SetLoopbackSlot(NS_CLIENT, previous_slot);
}

static void
SS_QueueSlotStringCmd(ss_local_player_t *slot, const char *cmd)
{
	if (!slot || !cmd)
	{
		return;
	}

	MSG_WriteByte(&slot->netchan.message, clc_stringcmd);
	MSG_WriteString(&slot->netchan.message, cmd);
}

static void
SS_SendSlotStringCmdNow(ss_local_player_t *slot, const char *cmd)
{
	if (!slot || !cmd || slot->connection_state < ca_connected)
	{
		return;
	}

	SS_QueueSlotStringCmd(slot, cmd);
	int index = slot->netchan.outgoing_sequence & (CMD_BACKUP - 1);
	memset(&slot->cmds[index], 0, sizeof(slot->cmds[index]));
	slot->prediction.sequences[index] = 0;
	SS_TransmitSlot(slot, 0, NULL);
}

static void
SS_HandleSlotConnectionlessPacket(ss_local_player_t *slot, sizebuf_t *message,
	netadr_t from)
{
	char *command;
	char *line;

	if (!slot || !message || from.type != NA_LOOPBACK ||
		slot->connection_state != ca_connecting)
	{
		return;
	}

	MSG_BeginReading(message);
	MSG_ReadLong(message);
	line = MSG_ReadStringLine(message);

	Cmd_TokenizeString(line, false);
	command = Cmd_Argv(0);

	if (!strcmp(command, "client_connect"))
	{
		Netchan_Setup(NS_CLIENT, &slot->netchan, from,
			(int)Cvar_VariableValue("qport"));
		slot->connection_state = ca_connected;
		SS_QueueSlotStringCmd(slot, "new");

		SS_TransmitSlot(slot, 0, NULL);
	}
}

static void
SS_PollSlotPackets(ss_local_player_t *slot)
{
	byte message_buffer[MAX_MSGLEN];
	sizebuf_t message;
	netadr_t from;
	int previous_slot;

	if (!slot || slot->connection_state == ca_disconnected)
	{
		return;
	}

	SZ_Init(&message, message_buffer, sizeof(message_buffer));
	previous_slot = NET_GetLoopbackSlot(NS_CLIENT);
	NET_SetLoopbackSlot(NS_CLIENT, slot->loopback_slot);

	while (NET_GetPacket(NS_CLIENT, &from, &message))
	{
		if (message.cursize < 4)
		{
			SZ_Clear(&message);
			continue;
		}

		if (*(int *)message.data == -1)
		{
			SS_HandleSlotConnectionlessPacket(slot, &message, from);
			SZ_Clear(&message);
			continue;
		}

		if (slot->connection_state < ca_connected)
		{
			SZ_Clear(&message);
			continue;
		}

		if (!NET_CompareAdr(from, slot->netchan.remote_address))
		{
			SZ_Clear(&message);
			continue;
		}

		if (!Netchan_Process(&slot->netchan, &message))
		{
			SZ_Clear(&message);
			continue;
		}

		SS_ParseServerMessage(slot, &message);
		SZ_Clear(&message);
	}

	NET_SetLoopbackSlot(NS_CLIENT, previous_slot);
}

/* Ladder aiming for a split-screen player, as CL_UpdateLadderAim does for
 * the main one. */
static void
SS_UpdateSlotLadderAim(ss_local_player_t *slot, usercmd_t *cmd,
	const vec3_t devices_from, float input_time, qboolean ads)
{
	const player_state_t *ps = slot->snapshot_valid ? &slot->frame.playerstate : NULL;
	const float *fov = ss_view_fov[slot->local_index];
	qboolean predicted = ps && slot->prediction.valid;
	pp_ladder_aim_input_t in;

	CL_LadderAimInput(&in, ps ? (predicted ? slot->prediction.pm_flags : ps->pmove.pm_flags) : 0,
		ps ? (predicted ? slot->prediction.pm_time : ps->pmove.pm_time) : 0,
		ps ? &ps->pmove : NULL, input_time, fov[0] > 1 ? fov[0] : 90.0f,
		fov[1] > 1 ? fov[1] : 73.74f, ads);
	PP_LadderAimUpdate(&slot->ladder_aim, slot->viewangles, devices_from, cmd, &in);
}

static void
SS_BuildSlotCmd(ss_local_player_t *slot, float input_time)
{
	vec3_t before_look, before_devices;
	float look_scale;
	float flick_yaw = 0.0f;
	float pitch_speed = Cvar_VariableValue("joy_pitchspeed");
	qboolean ads_held;
	qboolean use_needs_jump, use_chord;
	qboolean gamebird_flight;
	qboolean gamebird_rockets;
	qboolean driving_ground_vehicle;
	qboolean driving_jeep;
	int layouts;
	usercmd_t *cmd;

	if (!slot)
	{
		return;
	}
	layouts = slot->snapshot_valid ? slot->frame.playerstate.stats[STAT_LAYOUTS] : 0;
	driving_ground_vehicle = slot->snapshot_valid && slot->frame.playerstate.pmove.pm_type == PM_VEHICLE;
	driving_jeep = (layouts & LAYOUT_JEEP_DRIVER) != 0;
	gamebird_flight = (layouts & LAYOUT_HELICOPTER_PILOT) &&
		Cvar_VariableValue("scr_gamebird_hud") > 0;
	gamebird_rockets = gamebird_flight && slot->gb_modifier_down && slot->attack_down;

	if (slot->snapshot_valid)
	{
		SS_ClampSlotPitch(slot, &slot->frame.playerstate);
	}
	else
	{
		if (slot->viewangles[PITCH] > 89.0f)
		{
			slot->viewangles[PITCH] = 89.0f;
		}
		else if (slot->viewangles[PITCH] < -89.0f)
		{
			slot->viewangles[PITCH] = -89.0f;
		}
	}

	cmd = &slot->cmd;
	memset(cmd, 0, sizeof(*cmd));
	if (slot->menu_open || cls.key_dest != key_game)
	{
		for (int i = 0; i < 3; ++i)
		{
			cmd->angles[i] = ANGLE2SHORT(slot->viewangles[i]);
		}
		return;
	}
	VectorCopy(slot->viewangles, before_look);
	ads_held = SS_SlotADSHeld(slot);
	look_scale = SS_SlotZoomLookScale(slot);
	pitch_speed *= SS_ProfilePitchFactor(slot, pitch_speed);
	float turn_scale = SS_ProfileLookScale(slot);

	slot->viewangles[YAW] += (slot->turnleft_down - slot->turnright_down) *
		cl_yawspeed->value * input_time;
	slot->viewangles[PITCH] += (slot->lookdown_down - slot->lookup_down) *
		cl_pitchspeed->value * input_time;
	if (!driving_jeep && (!slot->gb_modifier_down || driving_ground_vehicle))
	{
		slot->viewangles[YAW] += (slot->gb_left_down - slot->gb_right_down) *
			CL_GameBirdYawSpeed() * input_time * turn_scale;
		if (driving_ground_vehicle ? slot->gb_modifier_down : slot->ads_down)
		{
			slot->viewangles[PITCH] += (slot->gb_down_down - slot->gb_up_down) *
				pitch_speed * input_time * turn_scale;
		}
	}
	cmd->forwardmove = (short)((slot->forward_down - slot->back_down) * cl_forwardspeed->value);
	cmd->sidemove = (short)((slot->moveright_down - slot->moveleft_down) * cl_sidespeed->value);
	if (driving_jeep)
	{
		cmd->forwardmove += (slot->gb_up_down - slot->gb_down_down) * cl_forwardspeed->value;
		cmd->sidemove += (slot->gb_right_down - slot->gb_left_down) * cl_sidespeed->value;
	}
	else if (!slot->gb_modifier_down && (driving_ground_vehicle || !slot->ads_down))
	{
		cmd->forwardmove += (slot->gb_up_down - slot->gb_down_down) *
			cl_forwardspeed->value;
	}

	qboolean base_speed = slot->walk_down || (driving_ground_vehicle && !driving_jeep);
	if (!base_speed && (slot->speed_down ^ (cl_run->value != 0)))
	{
		cmd->forwardmove *= 2;
		cmd->sidemove *= 2;
	}

	VectorCopy(slot->viewangles, before_devices);
	if (slot->device_index >= 2)
	{
		const int axes[] = {slot->axis_left_x, slot->axis_left_y,
			slot->axis_right_x, slot->axis_right_y};
		flick_yaw = IN_GamepadMove(&slot->gamepad_motion, axes, slot->viewangles,
			cmd, input_time, look_scale, base_speed, pitch_speed, turn_scale);
	}
	PP_ScaleADSLook(before_look, slot->viewangles, look_scale);
	slot->viewangles[YAW] += flick_yaw;
	qboolean manual_pitch = fabsf(slot->viewangles[PITCH] - before_look[PITCH]) > 0.0001f;
	PP_AimAssistADS(slot->viewangles, slot->snapshot_valid ? &slot->frame.playerstate : NULL,
		input_time, Cvar_VariableValue("cl_aimassist_strength"),
		Cvar_VariableValue("cl_aimassist_speed"), slot->device_index >= 2 &&
		ads_held && !slot->menu_open && cls.key_dest == key_game &&
		Cvar_VariableValue("cl_aimassist") > 0);
	SS_UpdateSlotLadderAim(slot, cmd, before_devices, input_time, ads_held);
	PP_UpdateGameBirdLevel(&slot->gb_autolevel, slot->viewangles, slot->ads_down,
		slot->ladder_aim.active,
		Cvar_VariableValue("cl_gamebird_autolevel") > 0 &&
		!slot->menu_open && cls.key_dest == key_game &&
		(!slot->snapshot_valid || slot->frame.playerstate.pmove.pm_type < PM_DEAD),
		manual_pitch,
		slot->snapshot_valid ? SS_GetDeltaAngle(&slot->frame.playerstate, PITCH) : 0,
		input_time, Cvar_VariableValue("cl_gamebird_autolevel_time"));
	SS_ClampSlotPitch(slot, slot->snapshot_valid ? &slot->frame.playerstate : NULL);

	cmd->angles[PITCH] = ANGLE2SHORT(slot->viewangles[PITCH]);
	cmd->angles[YAW] = ANGLE2SHORT(slot->viewangles[YAW]);
	cmd->angles[ROLL] = ANGLE2SHORT(slot->viewangles[ROLL]);
	if (slot->device_index >= 2 && !slot->menu_open &&
		Cvar_VariableValue("cl_aimassist") > 0)
	{
		cmd->buttons |= BUTTON_GAMEPAD;
	}

	use_needs_jump = slot->snapshot_valid && CL_GameBirdUseNeedsJump(&slot->frame.playerstate);
	use_chord = use_needs_jump && slot->gb_modifier_down && slot->jump_down;
	if (slot->jump_down && !use_chord)
	{
		cmd->upmove += cl_upspeed->value;
	}

	if (slot->snapshot_valid && slot->frame.playerstate.pmove.pm_type >= PM_DEAD)
	{
		slot->gb_crouched = false;
	}

	if (slot->crouch_down || slot->gb_crouched ||
		((layouts & LAYOUT_HELICOPTER_PILOT) && slot->gb_modifier_down && slot->gb_down_down))
	{
		cmd->upmove -= cl_upspeed->value;
	}

	if (slot->attack_down && !gamebird_rockets)
	{
		cmd->buttons |= BUTTON_ATTACK;
	}

	if (slot->use_down || use_chord || (!use_needs_jump && slot->gb_modifier_down))
	{
		cmd->buttons |= BUTTON_USE;
	}

	if (gamebird_rockets || (!gamebird_flight && slot->ads_down))
	{
		cmd->buttons |= BUTTON_ADS;
	}

	cmd->lightlevel = (byte)cl_lightlevel->value;
}

void
SS_UpdateLocalCommands(void)
{
	if (!ss_state.session_active)
	{
		return;
	}

	for (int i = 1; i < SS_GetSlotCount(); ++i)
	{
		ss_local_player_t *slot = &ss_state.slots[i];
		if (slot->active && slot->state != SS_SLOT_DROPPED &&
			slot->connection_state >= ca_active && slot->snapshot_valid)
		{
			SS_BuildSlotCmd(slot, cls.rframetime);
			slot->cmd.msec = CL_UserCommandMsec();
		}
	}
}

static void
SS_SendSlotMove(ss_local_player_t *slot)
{
	sizebuf_t buf;
	byte data[128];
	usercmd_t nullcmd;
	usercmd_t *cmd;
	usercmd_t *oldcmd;
	int i;
	int checksum_index;

	if (!slot || slot->connection_state < ca_active)
	{
		return;
	}

	usercmd_t current = slot->cmd;
	slot->cmd.msec = 0;
	current.buttons |= slot->pressed_buttons;
	slot->pressed_buttons = 0;
	current.msec = CL_UserCommandMsec();
	SCR_QuartermasterInput(slot->local_index, &slot->frame.playerstate, &current);
	SZ_Init(&buf, data, sizeof(data));

	MSG_WriteByte(&buf, clc_move);
	checksum_index = buf.cursize;
	MSG_WriteByte(&buf, 0);
	MSG_WriteLong(&buf, -1);

	i = (slot->netchan.outgoing_sequence - 2) & (CMD_BACKUP - 1);
	cmd = &slot->cmds[i];
	memset(&nullcmd, 0, sizeof(nullcmd));
	MSG_WriteDeltaUsercmd(&buf, &nullcmd, cmd);
	oldcmd = cmd;

	i = (slot->netchan.outgoing_sequence - 1) & (CMD_BACKUP - 1);
	cmd = &slot->cmds[i];
	MSG_WriteDeltaUsercmd(&buf, oldcmd, cmd);
	oldcmd = cmd;

	i = slot->netchan.outgoing_sequence & (CMD_BACKUP - 1);
	cmd = &slot->cmds[i];
	*cmd = current;
	MSG_WriteDeltaUsercmd(&buf, oldcmd, cmd);

	buf.data[checksum_index] = COM_BlockSequenceCRCByte(
		buf.data + checksum_index + 1, buf.cursize - checksum_index - 1,
		slot->netchan.outgoing_sequence);

	SS_TransmitSlot(slot, buf.cursize, buf.data);

	cmd = &slot->cmds[slot->netchan.outgoing_sequence & (CMD_BACKUP - 1)];
	memset(cmd, 0, sizeof(*cmd));
}

static qboolean
SS_FindServerClientForSlot(const ss_local_player_t *slot, client_t **client_out,
	int *client_num_out)
{
	netadr_t adr;
	int i;

	if (!slot || slot->loopback_slot < 0)
	{
		return false;
	}

	memset(&adr, 0, sizeof(adr));
	adr.type = NA_LOOPBACK;
	adr.port = BigShort(slot->loopback_slot + 1);

	for (i = 0; i < maxclients->value; ++i)
	{
		client_t *server_client = &svs.clients[i];

		if (server_client->state != cs_spawned)
		{
			continue;
		}

		if (!NET_CompareAdr(server_client->netchan.remote_address, adr))
		{
			continue;
		}

		if (client_out)
		{
			*client_out = server_client;
		}

		if (client_num_out)
		{
			*client_num_out = i;
		}

		return true;
	}

	return false;
}

static void
SS_ApplyPlayerView(refdef_t *refdef, const ss_local_player_t *slot,
	const player_state_t *ps,
	const byte *areabits, const ss_viewport_t *viewport)
{
	const player_state_t *ops;
	float lerp;
	int i;

	if (!refdef || !slot || !ps || !viewport)
	{
		return;
	}

	refdef->x = viewport->x;
	refdef->y = viewport->y;
	refdef->width = viewport->w;
	refdef->height = viewport->h;
	refdef->rdflags = ps->rdflags | RDF_SPLITSCREEN;
	refdef->areabits = (byte *)areabits;

	if (slot->local_index == 0)
	{
		refdef->fov_x = Q_clamp(refdef->fov_x, 1.0f, 179.0f);
		refdef->fov_y = CalcFov(refdef->fov_x, (float)refdef->width, (float)refdef->height);
		ss_view_fov[0][0] = refdef->fov_x;
		ss_view_fov[0][1] = refdef->fov_y;
		return;
	}

	ops = SS_GetPreviousPlayerState(slot);
	lerp = SS_GetSlotViewLerp(slot);
	const ss_prediction_t *prediction = &slot->prediction;
	qboolean predicted = prediction->valid && !(ps->pmove.pm_flags & PMF_NO_PREDICTION);

	for (i = 0; i < 3; ++i)
	{
		float offset = ops->viewoffset[i] + lerp * (ps->viewoffset[i] - ops->viewoffset[i]);
		if (predicted)
		{
			refdef->vieworg[i] = prediction->origin[i] + offset - (1.0f - lerp) * prediction->error[i];
		}
		else
		{
			refdef->vieworg[i] = (ops->pmove.origin[i] +
				lerp * (ps->pmove.origin[i] - ops->pmove.origin[i])) * 0.125f + offset;
		}

		if (ps->pmove.pm_type < PM_DEAD)
		{
			refdef->viewangles[i] = slot->viewangles[i] +
				SS_GetDeltaAngle(ps, i) +
				LerpAngle(ops->kick_angles[i], ps->kick_angles[i], lerp);
		}
		else
		{
			refdef->viewangles[i] = LerpAngle(ops->viewangles[i],
				ps->viewangles[i], lerp) +
				LerpAngle(ops->kick_angles[i], ps->kick_angles[i], lerp);
		}
	}

	/* a climber's camera trails the free crosshair */
	if (ps->pmove.pm_type < PM_DEAD)
	{
		PP_LadderAimCamera(&slot->ladder_aim, refdef->viewangles);
	}

	int step_age = cls.realtime - prediction->step_time;
	if (predicted && step_age < 100)
	{
		refdef->vieworg[2] -= prediction->step * (100 - step_age) * 0.01f;
	}

	if (ps->pmove.pm_type == PM_VEHICLE)
	{
		CL_ApplyGroundVehicleView(refdef, &slot->frame, ops, slot->parse_entities, lerp, slot->viewangles);
	}
	else if (PP_HelicopterPilot(ps))
	{
		CL_ApplyHelicopterView(refdef, &slot->frame, slot->parse_entities, slot->entities,
			slot->entity_count, slot->playernum, lerp, slot->viewangles);
	}
	else if (ps->stats[STAT_DM_MOUNT])
	{
		CL_ApplyMountView(refdef, &slot->frame, slot->parse_entities);
	}

	for (i = 0; i < 4; ++i)
	{
		refdef->blend[i] = ps->blend[i];
	}

	float fov = ops->fov + lerp * (ps->fov - ops->fov);
	if (slot->scope_fov > 0.0f)
	{
		fov = slot->scope_fov; /* from the plain fov, also against a server that zooms */
	}
	refdef->fov_x = Q_clamp(CL_AdaptFov(fov, viewport->w, viewport->h), 1.0f, 179.0f);
	refdef->fov_y = CalcFov(refdef->fov_x, (float)refdef->width, (float)refdef->height);
	ss_view_fov[slot->local_index][0] = refdef->fov_x;
	ss_view_fov[slot->local_index][1] = refdef->fov_y;
}

/* Audio uses the same interpolated eye position and orientation as rendering.
 * Invalid secondary snapshots must not survive a disconnect or map change. */
qboolean
SS_GetSoundView(int slot_index, refdef_t *refdef, int *entnum)
{
	ss_local_player_t *slot = SS_GetSlot(slot_index);
	const frame_t *frame = SS_GetViewFrame(slot);

	if (!SS_IsSessionActive() || !refdef || !entnum || !frame)
	{
		return false;
	}

	*refdef = cl.refdef;
	SS_ApplyPlayerView(refdef, slot, &frame->playerstate, frame->areabits,
		&ss_state.viewports[slot_index]);
	*entnum = (slot_index == 0 ? cl.playernum : slot->playernum) + 1;
	return true;
}

/* Prepare the union before drawing any camera. No assumption is made that
 * slot snapshots, interpolation, visibility areas, or first-person exclusions
 * are the same. Only equivalent effect tasks are shared. */
static void
SS_PrepareSharedEffects(void)
{
	centity_t *saved_entities = cl_entities;
	entity_state_t *saved_parse_entities = cl_entity_parse_stream;
	int saved_entity_count = cl_numentities;
	int saved_playernum = cl.playernum;
	int saved_effect_slot = cl_effect_render_slot;
	qboolean saved_skip_weapon = cl_skip_view_weapon;
	refdef_t primary_refdef;
	frame_t primary_frame;
	float primary_lerp;
	vec3_t saved_forward, saved_right, saved_up;
	int i;

	CL_PerfBeginPrepare();
	CL_CalcRenderLerp();
	cl_skip_view_weapon = true;
	cl.refdef.width = ss_state.viewports[0].w;
	cl.refdef.height = ss_state.viewports[0].h;
	CL_CalcViewValues(NULL);
	primary_frame = cl.frame;
	primary_refdef = cl.refdef;
	primary_lerp = cl.lerpfrac;
	VectorCopy(cl.v_forward, saved_forward);
	VectorCopy(cl.v_right, saved_right);
	VectorCopy(cl.v_up, saved_up);
	VectorCopy(cl.viewangles, ss_state.slots[0].viewangles);

	if (CL_BeginSharedEffects())
	{
		for (i = 0; i < SS_GetSlotCount(); ++i)
		{
			ss_local_player_t *slot = &ss_state.slots[i];
			const frame_t *frame = SS_GetViewFrame(slot);
			if (!frame || !ss_state.viewports[i].active)
			{
				continue;
			}
			cl.frame = *frame;
			cl_entities = i == 0 ? saved_entities : slot->entities;
			cl_numentities = i == 0 ? saved_entity_count : slot->entity_count;
			cl_entity_parse_stream = i == 0 ? saved_parse_entities : slot->parse_entities;
			cl.lerpfrac = i == 0 ? primary_lerp : SS_GetSlotViewLerp(slot);
			cl.playernum = i == 0 ? saved_playernum : slot->playernum;
			cl_effect_render_slot = i;
			cl.refdef = primary_refdef;
			SS_ApplyPlayerView(&cl.refdef, slot, &cl.frame.playerstate, cl.frame.areabits,
				&ss_state.viewports[i]);
			AngleVectors(cl.refdef.viewangles, cl.v_forward, cl.v_right, cl.v_up);
			CL_QueueEntityEffects(&cl.frame, i);
			CL_PrepareViewBeamParticles();
		}

		cl.frame = primary_frame;
		cl.refdef = primary_refdef;
		cl_entities = saved_entities;
		cl_numentities = saved_entity_count;
		cl_entity_parse_stream = saved_parse_entities;
		cl.lerpfrac = primary_lerp;
		cl.playernum = saved_playernum;
		cl_effect_render_slot = saved_effect_slot;
		VectorCopy(saved_forward, cl.v_forward);
		VectorCopy(saved_right, cl.v_right);
		VectorCopy(saved_up, cl.v_up);
		CL_EmitQueuedEntityEffects();
		CL_PrepareTEnts();
		CL_PrepareParticles();
	}
	cl_skip_view_weapon = saved_skip_weapon;
	CL_PerfEndPrepare();
}

static int ss_frame_entities, ss_frame_lights, ss_frame_particles;

static void
SS_RenderSlotView(int slot_index, float stereo_separation)
{
	refdef_t refdef;
	const frame_t *frame;
	entity_t view_weapon;
	qboolean has_view_weapon;
	ss_local_player_t *slot;
	const ss_viewport_t *viewport;
	int previous_playernum;
	int slot_playernum;
	centity_t *previous_entities;
	entity_state_t *previous_parse_entities;
	int previous_entity_count;
	float previous_lerpfrac;
	const player_state_t *ps;
	int previous_effect_render_slot;
	frame_t previous_frame;
	refdef_t previous_refdef;
	vec3_t previous_forward, previous_right, previous_up;

	slot = SS_GetSlot(slot_index);

	if (!slot || !slot->active || slot->state == SS_SLOT_DROPPED)
	{
		return;
	}

	viewport = &ss_state.viewports[slot_index];

	if (!viewport->active)
	{
		return;
	}

	frame = SS_GetViewFrame(slot);
	if (!frame)
	{
		Draw_Fill(viewport->x, viewport->y, viewport->w, viewport->h, 0);
		return;
	}

	/* Keep the playerstate stable while cl.frame is swapped for entity submission. */
	ps = &frame->playerstate;
	slot_playernum = slot_index == 0 ? cl.playernum : slot->playernum;
	previous_playernum = cl.playernum;
	cl.playernum = slot_playernum;

	if (slot->local_index == 0)
	{
		VectorCopy(cl.viewangles, slot->viewangles);
	}

	SS_UpdateSlotCombatVisualState(slot_index, ps,
		SS_IsSlotADSActive(slot_index, ps));

	previous_entities = cl_entities;
	previous_entity_count = cl_numentities;
	previous_parse_entities = cl_entity_parse_stream;
	previous_lerpfrac = cl.lerpfrac;
	previous_effect_render_slot = cl_effect_render_slot;
	previous_frame = cl.frame;
	previous_refdef = cl.refdef;
	VectorCopy(cl.v_forward, previous_forward);
	VectorCopy(cl.v_right, previous_right);
	VectorCopy(cl.v_up, previous_up);
	CL_PerfBeginPrepare();

	if (slot->local_index > 0)
	{
		cl_entities = slot->entities;
		cl_numentities = slot->entity_count;
		cl_entity_parse_stream = slot->parse_entities;
		cl.frame = slot->frame;
		cl.lerpfrac = SS_GetSlotViewLerp(slot);
	}

	cl_effect_render_slot = slot_index;
	SS_ApplyPlayerView(&cl.refdef, slot, ps, cl.frame.areabits, viewport);
	AngleVectors(cl.refdef.viewangles, cl.v_forward, cl.v_right, cl.v_up);
	V_ClearScene();
	CL_AddPacketEntities(&cl.frame);
	has_view_weapon = SS_AddSlotViewWeapon(slot_index, &cl.refdef, ps, &view_weapon);
	CL_AddViewTEnts(has_view_weapon ? &view_weapon : NULL);
	CL_AddParticles();
	CL_AddDLights();
	CL_AddLightStyles();

	refdef = cl.refdef;
	refdef.areabits = (byte *)frame->areabits;
	CL_Shake_Apply(slot_index, refdef.vieworg, refdef.viewangles);

	cl_entities = previous_entities;
	cl_numentities = previous_entity_count;
	cl_entity_parse_stream = previous_parse_entities;
	cl.lerpfrac = previous_lerpfrac;
	cl_effect_render_slot = previous_effect_render_slot;
	cl.frame = previous_frame;
	cl.refdef = previous_refdef;
	VectorCopy(previous_forward, cl.v_forward);
	VectorCopy(previous_right, cl.v_right);
	VectorCopy(previous_up, cl.v_up);

	if (stereo_separation != 0)
	{
		vec3_t forward, right, up, tmp;

		AngleVectors(refdef.viewangles, forward, right, up);
		VectorScale(right, stereo_separation, tmp);
		VectorAdd(refdef.vieworg, tmp, refdef.vieworg);
	}

	refdef.vieworg[0] += 1.0f / 16.0f;
	refdef.vieworg[1] += 1.0f / 16.0f;
	refdef.vieworg[2] += 1.0f / 16.0f;
	refdef.time = cl.time * 0.001f;
	V_PopulateRefdef(&refdef);
	CL_PerfEndPrepare();

	CL_PerfBeginView(slot_index);
	R_RenderFrame(&refdef);
	CL_PerfEndView(slot_index, &refdef);
	SCR_DrawSurvivorMarker(&refdef, ps->stats, SS_GetViewportScale(viewport, SCR_GetHUDScale()));
	SCR_DrawHillMarker(&refdef, ps, SS_GetViewportScale(viewport, SCR_GetHUDScale()));
	int rescue_target = ps->stats[STAT_COOP_TEAMMATE];
	if (ps->stats[STAT_COOP_RESCUE] > 0 && rescue_target > 0)
	{
		centity_t *entities = slot_index == 0 ? cl_entities : slot->entities;
		int count = slot_index == 0 ? cl_numentities : slot->entity_count;
		int serverframe = slot_index == 0 ? cl.frame.serverframe : slot->frame.serverframe;

		if (rescue_target < count)
		{
			SCR_DrawRescueMarker(&refdef, &entities[rescue_target],
				serverframe, SS_GetSlotViewLerp(slot), SS_GetViewportScale(viewport, SCR_GetHUDScale()));
		}
	}
	ss_frame_entities += refdef.num_entities;
	ss_frame_lights += refdef.num_dlights;
	ss_frame_particles += refdef.num_particles;
	if (cl_stats->value)
	{
		Com_Printf("view:%d ent:%i lt:%i part:%i\n", slot_index + 1,
			refdef.num_entities, refdef.num_dlights, refdef.num_particles);
	}

	cl.playernum = previous_playernum;
}

static void
SS_DrawViewportHUD(int slot_index)
{
	const ss_viewport_t *viewport = &ss_state.viewports[slot_index];
	ss_local_player_t *slot = &ss_state.slots[slot_index];
	const player_state_t *ps;
	qboolean ads_active;
	qboolean inventory_open;
	float scale;
	int margin;
	int stat_y;
	int row_step;
	int left_x;
	int right_x;

	if (!viewport->active)
	{
		return;
	}

	if (slot->state == SS_SLOT_DROPPED)
	{
		Draw_Fill(viewport->x, viewport->y, viewport->w, viewport->h, 0);
		return;
	}

	const frame_t *frame = SS_GetViewFrame(slot);
	if (!frame)
	{
		return;
	}
	ps = &frame->playerstate;

	if (ps->stats[STAT_LAYOUTS] & LAYOUT_DM_AWARDS)
	{
		SCR_DrawDeathmatchAwards(slot_index == 0 ? cl.layout : slot->layout, frame,
			viewport->x, viewport->y, viewport->w, viewport->h);
		return;
	}
	if (ps->stats[STAT_LAYOUTS] & LAYOUT_QUARTERMASTER)
	{
		char *layout = slot_index == 0 ? cl.layout : slot->layout;
		const cl_qm_purchase_t *purchase = slot_index == 0 ? &cl.qm_purchase : &slot->qm_purchase;
		SCR_DrawQuartermaster(layout, frame, purchase, viewport->x, viewport->y,
			viewport->w, viewport->h, slot->device_index >= 2);
		return;
	}

	SCR_DrawMonsterChange(slot_index, viewport->x, viewport->y, viewport->w, viewport->h);
	SCR_DrawScopeMask(viewport->x, viewport->y, viewport->w, viewport->h,
		SS_SlotScopeProgress(slot_index, ps));
	ads_active = SS_DrawViewportADSOverlay(slot_index, viewport, ps);
	inventory_open = SS_IsSlotInventoryOpen(slot_index);
	scale = SS_GetViewportScale(viewport, SCR_GetHUDScale());

	if (scale <= 0.0f)
	{
		return;
	}

	qboolean handheld = SCR_UseHandheldScores(viddef.width, viddef.height);
	if (handheld && inventory_open)
	{
		SS_DrawViewportInventory(slot_index, viewport, scale);
		return;
	}
	/* Only edge-anchored HUD elements use the safe area. Leave the
	 * view, crosshair, sight overlays and world projections untouched. */
	ss_viewport_t hud = SCR_GameBirdHUDViewport(*viewport);
	qboolean tv = hud.w >= 288 && hud.h >= 210 && (hud.w != viewport->w || hud.h != viewport->h);
	if (tv)
	{
		/* Use one horizontal inset for the whole stat column, including
		 * its badges. At 640x480 leave 24px at the TV and 6px at a seam. */
		int outer = (viddef.width * 3 + 79) / 80;
		int left = viewport->x ? 6 : outer;
		int right = viewport->x + viewport->w == viddef.width ? outer : 6;
		hud.x = viewport->x + left;
		hud.w = viewport->w - left - right;
	}
	char *layout = slot_index == 0 ? cl.layout : slot->layout;
	int header = tv && (ps->stats[STAT_LAYOUTS] & 1) ?
		SCR_DrawTVSplitHeader(layout, frame, &hud) : 0;
	int name_y = hud.y + header;
	viewport = &hud;
	float name_scale = Q_max(1.0f, scale);
	margin = (int)(8 * scale);
	if (tv)
	{
		int objective = header ? 0 : SCR_DrawObjective(ps, hud.x, hud.y + 4, hud.w, scale);
		if (objective) name_y += Q_max(30, objective + 4);
		int top = hud.y + (header ? header + 2 : objective ? objective + 6 : 4);
		int bottom = SCR_DrawTVSplitEvents(slot, &hud, top);
		/* The usual one-line cooldown fits the existing gap exactly. */
		if (bottom) name_y = Q_max(name_y, bottom + 4 - margin);
	}
	stat_y = name_y + margin + (int)(12 * name_scale);
	row_step = (int)(SCR_HUD_STAT_ROW_STEP * scale);
	float stat_scale = scale;
	if (tv)
	{
		/* A multi-line event can leave less room above the pickup and
		 * score lines. Use the gaps between counters before shrinking. */
		int available = hud.y + hud.h - (header ? 62 : 54) - stat_y;
		row_step = Q_min(row_step, (available + 1) / 3);
		stat_scale = fminf(scale, (row_step - 1) / 32.f);
	}
	left_x = viewport->x + (tv ? 0 : margin);
	right_x = viewport->x + viewport->w - (tv ? 0 : margin);

	int name_columns = (int)((right_x - left_x) / (8 * name_scale));
	if (handheld && SCR_DrawObjective(ps, viewport->x, viewport->y + 1, viewport->w, scale))
		stat_y = viewport->y + 25;
	else
		SS_DrawString(left_x, name_y + margin,
			va("%.*s", name_columns, SS_SlotDisplayName(slot)), true, name_scale);
	qboolean in_vehicle = ps->pmove.pm_type == PM_VEHICLE ||
		(ps->stats[STAT_LAYOUTS] & LAYOUT_HELICOPTER_PILOT);
	SCR_DrawHUDStat(left_x, stat_y, in_vehicle ? 0 : ps->stats[STAT_HEALTH_ICON], in_vehicle ? "HULL" : "HP",
		ps->stats[STAT_HEALTH], false, stat_scale);

	if (ps->stats[STAT_ARMOR] > 0)
	{
		SCR_DrawHUDStat(left_x, stat_y + row_step, ps->stats[STAT_ARMOR_ICON], "AR",
			ps->stats[STAT_ARMOR], false, stat_scale);
	}

	if (ps->stats[STAT_AMMO] >= 0)
	{
		SCR_DrawHUDStat(right_x, stat_y, ps->stats[STAT_AMMO_ICON], "AM",
			ps->stats[STAT_AMMO], true, stat_scale);
	}

	SCR_DrawGrenadeHUD(ps, right_x, stat_y + row_step, stat_scale);
	qboolean long_balance = ps->stats[STAT_SPRUES_HIGH] || (unsigned short)ps->stats[STAT_SPRUES_LOW] >= 10000;
	SCR_DrawSpruesHUD(ps, right_x, stat_y + 2 * row_step, stat_scale, tv && hud.w < 320 && long_balance);
	if (tv)
	{
		SCR_DrawTVLoadout(ps, slot_index, viewport);
	}
	else
	{
		int badge_y = stat_y + 2 * row_step;
		if (viewport->w < 320 * scale ||
			(badge_y + 28 * scale >= viewport->y + viewport->h / 2 && viewport->w < 400 * scale))
			badge_y += row_step;
		SCR_DrawLoadoutHUD(ps, slot_index, left_x, badge_y, scale);
	}

	if (ps->stats[STAT_TIMER] > 0)
	{
		SCR_DrawHUDStat(tv ? left_x : right_x, stat_y + (tv ? 2 : 3) * row_step,
			ps->stats[STAT_TIMER_ICON], "TM", ps->stats[STAT_TIMER], !tv, stat_scale);
	}

	if (ps->stats[STAT_SELECTED_ICON] > 0)
	{
		int selected_icon_w = 0;
		int selected_icon_h = 0;

		if (ps->stats[STAT_SELECTED_ICON] < MAX_IMAGES &&
			cl.configstrings[CS_IMAGES + ps->stats[STAT_SELECTED_ICON]][0] != '\0')
		{
			Draw_GetPicSize(&selected_icon_w, &selected_icon_h,
				cl.configstrings[CS_IMAGES + ps->stats[STAT_SELECTED_ICON]]);
			Draw_PicScaled(right_x - (int)(selected_icon_w * scale),
				viewport->y + viewport->h - margin -
				(int)(selected_icon_h * scale),
				cl.configstrings[CS_IMAGES + ps->stats[STAT_SELECTED_ICON]], scale);
		}
	}

	/* Leave a separate bottom row for the TV loadout and selected item. */
	ss_viewport_t messages = *viewport;
	if (tv) messages.h -= header ? 48 : 28;
	if (ps->stats[STAT_PICKUP_STRING] > 0 &&
		ps->stats[STAT_PICKUP_STRING] < MAX_CONFIGSTRINGS &&
		cl.configstrings[ps->stats[STAT_PICKUP_STRING]][0] != '\0')
	{
		const char *pickup = cl.configstrings[ps->stats[STAT_PICKUP_STRING]];
		if (tv)
			SS_DrawCompactString(left_x, messages.y + messages.h - 12, pickup, (hud.w - 56) / 8, false);
		else
			SS_DrawViewportStringAtBottom(&messages, pickup, 0, false, scale);
	}

	if (ps->stats[STAT_FRAGS] || Cvar_VariableValue("deathmatch"))
	{
		char line[80];

		if (!SCR_MatchScoreLine(ps, line, sizeof(line)))
		{
			Com_sprintf(line, sizeof(line), "%d %s", ps->stats[STAT_FRAGS],
				PP_ScoreUnit(ps->stats[STAT_MATCH_MODE], ps->stats[STAT_FRAGS]));
		}
		if (tv)
			SS_DrawCompactString(left_x, messages.y + messages.h - 22, line, (hud.w - 48) / 8, false);
		else
			SS_DrawViewportStringAtBottom(&messages, line, 1, false,
				fminf(scale, (viewport->w - 16 * scale) / (8.0f * strlen(line))));
	}
	if (!handheld && !tv) SCR_DrawObjective(ps, viewport->x, viewport->y + 4, viewport->w, scale);
	SCR_DrawTeamScores(ps, viewport->x, messages.y + messages.h - (handheld ? 38 : Q_max(26, (int)(40 * scale))),
		viewport->w, scale);

	viewport = &ss_state.viewports[slot_index];
	if (!inventory_open &&
		!(ps->pmove.pm_flags & PMF_COOP_DOWNED) &&
		ps->stats[STAT_COOP_RESCUE] != COOP_RESCUE_WAITING)
	{
		if (!ads_active)
			SS_DrawViewportCrosshair(viewport, slot, ps, scale);
		else if (crosshair->value)
			SCR_DrawBloom(viewport->x + viewport->w / 2, viewport->y + viewport->h / 2,
				scale, ps, SS_GetPreviousPlayerState(slot), SS_GetSlotViewLerp(slot));
	}

	{
		refdef_t view = cl.refdef;

		SS_ApplyPlayerView(&view, slot, ps, NULL, viewport);
		CL_Feedback_Draw(slot_index, frame, &view, slot_index == 0 ? cl_entities : slot->entities,
			slot_index == 0 ? cl_numentities : slot->entity_count, SS_GetSlotViewLerp(slot), scale);
	}

	if (inventory_open)
	{
		SS_DrawViewportInventory(slot_index, viewport, scale);
	}

	if (!header && (ps->stats[STAT_LAYOUTS] & 1))
	{
		SCR_DrawViewportLayout(layout,
			frame, slot_index == 0 ? cl.playernum : slot->playernum,
			viewport->x, viewport->y, viewport->w, viewport->h);
	}

	if (!tv && slot_index > 0 && slot->notify_count > 0)
	{
		float notify_sec = Cvar_VariableValue("con_notifytime");
		int notify_ms = (int)((notify_sec > 0.0f ? notify_sec : 3.0f) * 1000.0f);
		float notify_scale = handheld ? 1 : Q_max(0.75f, Q_min(scale, viewport->w / 320.0f));
		int line_step = (int)(10 * notify_scale);
		int max_cols = Q_max(8, (int)((viewport->w - 16) / (8.0f * notify_scale)));
		int ny = viewport->y + margin + (int)(14 * name_scale);

		for (int n = 0; n < slot->notify_count; n++)
		{
			if (cls.realtime - slot->notify[n].time <= notify_ms)
			{
				char clipped[128];
				Q_strlcpy(clipped, slot->notify[n].text,
					Q_min((int)sizeof(clipped), max_cols + 1));
				SS_DrawCenteredStringInRect(viewport, ny, clipped,
					slot->notify[n].highlight, notify_scale);
				ny += line_step;
			}
		}
	}

	if (!tv && !slot->menu_open)
	{
		if (slot_index == 0)
		{
			SCR_CheckDrawPrimaryCenterStringInRect(viewport->x, viewport->y,
				viewport->w, viewport->h, scale);
		}
		else if (slot->centertime_off > 0.0f)
		{
			slot->centertime_off -= cls.rframetime;
			if (slot->centertime_off > 0.0f)
			{
				SCR_DrawCenterStringInRect(slot->centerstring, viewport->x, viewport->y,
					viewport->w, viewport->h, scale);
			}
		}
	}

	SCR_DrawRespawnHint(ps, slot->device_index >= 2, viewport->x, viewport->y, viewport->w, viewport->h);
	SCR_DrawRescueHUD(ps, slot_index, viewport->x, viewport->y, viewport->w, viewport->h, scale);
	SCR_DrawVehicleHintAt(ps, slot_index, viewport->x, viewport->y, viewport->w, viewport->h,
		scale, tv ? right_x : 0, name_y + margin);

	SCR_DrawScreenImageOverlay(slot_index == 0 ? &cl.screen_image : &slot->screen_image,
		viewport->x, viewport->y, viewport->w, viewport->h);
	if (!slot->menu_open && !(ps->stats[STAT_LAYOUTS] & 3) &&
		!(ps->pmove.pm_flags & PMF_COOP_DOWNED) &&
		ps->stats[STAT_COOP_RESCUE] != COOP_RESCUE_WAITING)
	{
		const ss_viewport_t *tips = tv ? &hud : viewport;
		SCR_DrawPlayerTip(slot_index == 0 ? &cl.player_tips : &slot->player_tips, slot_index,
			tips->x, tips->y, tips->w, tips->h, (int)(42 * scale));
	}
}

void
SS_DrawGameplayHUD(void)
{
	int i;

	if (!ss_state.session_active || cls.state != ca_active || !cl.refresh_prepped)
	{
		return;
	}

	SS_UpdateViewports(viddef.width, viddef.height);
	/* The fourth viewport in a three-player session has no player slot.
	 * Clear it before drawing the seams. Neither may be painted again
	 * over the player menus, shared round result or briefing. */
	const ss_viewport_t *unused = &ss_state.viewports[3];
	if (unused->black_fill)
		Draw_Fill(unused->x, unused->y, unused->w, unused->h, 0);
	SS_DrawSessionDividerLines();

	for (i = 0; i < SS_GetSlotCount(); ++i)
	{
		if (ss_state.viewports[i].active)
			SS_DrawViewportHUD(i);
	}
}

void
SS_ResetState(void)
{
	int i;

	memset(ss_entity_event_frames, 0, sizeof(ss_entity_event_frames));
	for (i = 0; i < SS_MAX_LOCAL_PLAYERS; ++i)
	{
		SS_FreeSlotEntities(&ss_state.slots[i]);
	}

	memset(&ss_state, 0, sizeof(ss_state));
	ss_state.transport = SS_FIRST_TRANSPORT;
	ss_state.requested_players = SS_DEFAULT_PLAYERS;
	SS_SetSessionCvar("ss_active", 0);
	SS_SetSessionCvar("ss_lan", 0);
	SS_SetSessionCvar("ss_players", 0);
}

void
SS_SetTransport(ss_transport_t transport)
{
	if (transport < SS_FIRST_TRANSPORT || transport > SS_TRANSPORT_INTERNET)
	{
		transport = SS_FIRST_TRANSPORT;
	}
	ss_state.transport = transport;
	ss_state.enabled = (transport == SS_TRANSPORT_SPLITSCREEN);
}

ss_transport_t
SS_GetTransport(void)
{
	return ss_state.transport;
}

void
SS_SetPlayerCount(int player_count)
{
	ss_state.requested_players = SS_ClampPlayerCount(player_count);
}

int
SS_GetPlayerCount(void)
{
	return SS_ClampPlayerCount(ss_state.requested_players);
}

qboolean
SS_IsSplitScreenSelected(void)
{
	return ss_state.transport == SS_TRANSPORT_SPLITSCREEN;
}

qboolean
SS_IsLobbyActive(void)
{
	return ss_state.lobby_active;
}

void
SS_SetDetectedGamepadCount(int gamepad_count)
{
	int i;
	int max_gamepads = SS_MAX_INPUT_DEVICES - 2;

	if (gamepad_count < 0)
	{
		gamepad_count = 0;
	}
	else if (gamepad_count > max_gamepads)
	{
		gamepad_count = max_gamepads;
	}

	memset(ss_state.device_labels, 0, sizeof(ss_state.device_labels));

	Q_strlcpy(ss_state.device_labels[0], "Unassigned",
		sizeof(ss_state.device_labels[0]));
	Q_strlcpy(ss_state.device_labels[1], "Keyboard+Mouse",
		sizeof(ss_state.device_labels[1]));

	ss_state.device_count = gamepad_count + 2;
	ss_state.device_connected[0] = false;
	ss_state.device_connected[1] = true;

	for (i = 2; i < SS_MAX_INPUT_DEVICES; ++i)
	{
		ss_state.device_connected[i] = (i < ss_state.device_count);
	}

	for (i = 0; i < gamepad_count; ++i)
	{
		Com_sprintf(ss_state.device_labels[i + 2],
			sizeof(ss_state.device_labels[i + 2]), "Gamepad%d", i + 1);
	}
}

int
SS_GetDeviceCount(void)
{
	return ss_state.device_count;
}

const char *
SS_GetDeviceLabel(int device_index)
{
	if (device_index < 0 || device_index >= ss_state.device_count)
	{
		return "Unavailable";
	}

	return ss_state.device_labels[device_index];
}

void
SS_SetDeviceLabel(int device_index, const char *label)
{
	if (device_index < 0 || device_index >= SS_MAX_INPUT_DEVICES)
	{
		return;
	}

	Q_strlcpy(ss_state.device_labels[device_index], label ? label : "Unavailable",
		sizeof(ss_state.device_labels[device_index]));
}

static void
SS_ClearSlotDeviceInput(ss_local_player_t *slot)
{
	memset(&slot->gb_autolevel, 0, sizeof(slot->gb_autolevel));
	slot->axis_left_x = 0;
	slot->axis_left_y = 0;
	slot->axis_right_x = 0;
	slot->axis_right_y = 0;
	slot->attack_down = false;
	slot->scoreboard_down = false;
	slot->use_down = false;
	slot->ads_down = false;
	slot->ads_key_down = false;
	slot->speed_down = false;
	slot->walk_down = false;
	slot->pressed_buttons = 0;
	memset(&slot->gamepad_motion, 0, sizeof(slot->gamepad_motion));
	slot->jump_down = false;
	slot->crouch_down = false;
	slot->forward_down = false;
	slot->back_down = false;
	slot->moveleft_down = false;
	slot->moveright_down = false;
	slot->turnleft_down = false;
	slot->turnright_down = false;
	slot->lookup_down = false;
	slot->lookdown_down = false;
	slot->gb_up_down = false;
	slot->gb_down_down = false;
	slot->gb_left_down = false;
	slot->gb_right_down = false;
	slot->gb_modifier_down = false;
	slot->gb_grenade_down = false;
	slot->exit_hold_active = false;
	slot->exit_hold_start = 0;
}

void
SS_RefreshDevices(void)
{
	int i;

	/* Registry indices stay stable across hotplug and may contain gaps. */
	ss_state.device_count = SS_MAX_INPUT_DEVICES;
	ss_state.device_connected[0] = false;
	ss_state.device_connected[1] = true;
	SS_SetDeviceLabel(0, "Unassigned");
	SS_SetDeviceLabel(1, "Keyboard+Mouse");

	for (i = 2; i < SS_MAX_INPUT_DEVICES; ++i)
	{
		qboolean connected = IN_IsGamepadConnected(i - 2);
		int instance_id = connected ? IN_GetDetectedGamepadId(i - 2) : -1;
		int slot_index;

		if (connected != ss_state.device_connected[i] ||
			instance_id != ss_state.device_instance_ids[i])
		{
			for (slot_index = 0; slot_index < SS_GetPlayerCount(); ++slot_index)
			{
				ss_local_player_t *slot = &ss_state.slots[slot_index];

				if (!slot->active || slot->device_index != i)
				{
					continue;
				}

				slot->ready = false;
				slot->profile_menu.capture = false;
				if (ss_state.lobby_active)
				{
					slot->state = SS_SLOT_SETUP;
					slot->profile_menu.open = false;
				}
				SS_ClearSlotDeviceInput(slot);
			}
		}

		ss_state.device_connected[i] = connected;
		ss_state.device_instance_ids[i] = instance_id;
		Com_sprintf(ss_state.device_labels[i], sizeof(ss_state.device_labels[i]),
			"Pad %d: %.24s", i - 1,
			connected ? IN_GetDetectedGamepadName(i - 2) : "disconnected");
	}
}

qboolean
SS_IsDeviceConnected(int device_index)
{
	return device_index > 0 && device_index < ss_state.device_count &&
		ss_state.device_connected[device_index];
}

static void
SS_ResetLobbySlots(void)
{
	ss_state.enabled = true;
	ss_state.lobby_active = true;

	for (int i = 0; i < SS_MAX_LOCAL_PLAYERS; ++i)
	{
		ss_local_player_t *slot = &ss_state.slots[i];
		ss_player_profile_t profile = slot->profile;
		char skin[MAX_QPATH];

		Q_strlcpy(skin, slot->skin, sizeof(skin));
		SS_FreeSlotEntities(slot);
		memset(slot, 0, sizeof(*slot));
		slot->profile = profile;
		Q_strlcpy(slot->skin, skin, sizeof(slot->skin));
		slot->local_index = i;
		slot->loopback_slot = i;
		slot->connection_state = ca_disconnected;
	}
}

void
SS_BeginJoinLobby(int host_device)
{
	if (!SS_SPLITSCREEN_SUPPORTED)
	{
		return;
	}

	SS_RefreshDevices();
	SS_SetPlayerCount(2);
	SS_ResetLobbySlots();
	ss_state.slots[0].active = true;
	SS_AssignSlotDevice(0, SS_IsDeviceConnected(host_device) ? host_device : 1);
}

void
SS_BeginLobby(void)
{
	int i;
	int next_device = 2;
	int gamepad_count = 0;
	int player_count = SS_GetPlayerCount();

	if (!SS_SPLITSCREEN_SUPPORTED)
	{
		return;
	}

	SS_RefreshDevices();
	for (i = 2; i < SS_GetDeviceCount(); ++i)
	{
		if (SS_IsDeviceConnected(i))
		{
			++gamepad_count;
		}
	}

	SS_ResetLobbySlots();
	for (i = 0; i < player_count; ++i)
	{
		ss_local_player_t *slot = &ss_state.slots[i];

		slot->active = true;
		slot->state = SS_SLOT_SETUP;
		if (i == 0 && gamepad_count < player_count)
		{
			slot->device_index = 1;
			continue;
		}
		while (next_device < SS_GetDeviceCount() && !SS_IsDeviceConnected(next_device))
		{
			++next_device;
		}
		if (next_device < SS_GetDeviceCount())
		{
			slot->device_index = next_device++;
		}
	}
}

void
SS_EndLobby(void)
{
	ss_state.lobby_active = false;
	for (int i = 0; i < SS_MAX_LOCAL_PLAYERS; ++i)
	{
		ss_state.slots[i].profile_menu.open = false;
	}
}

int
SS_ReadyLobbyCount(void)
{
	int i, count = 0;
	int player_count = SS_GetPlayerCount();

	if (!ss_state.lobby_active || !ss_state.slots[0].active)
	{
		return 0;
	}

	for (i = 0; i < player_count; ++i)
	{
		if (!ss_state.slots[i].active)
		{
			continue;
		}
		++count;
		if (!ss_state.slots[i].ready ||
			!SS_IsDeviceConnected(ss_state.slots[i].device_index))
		{
			return 0;
		}
		for (int other = 0; other < i; ++other)
		{
			if (ss_state.slots[other].active &&
				ss_state.slots[other].device_index == ss_state.slots[i].device_index)
			{
				return 0;
			}
		}
	}

	return count >= 2 ? count : 0;
}

qboolean
SS_AreAllSlotsReady(void)
{
	return SS_ReadyLobbyCount() > 0;
}

/* Leave seats stable for rejoining in the lobby. Loopback clients need
 * contiguous indices only once the host has committed to starting. */
void
SS_PackLobbySlots(void)
{
	int next = 1;

	if (!SS_AreAllSlotsReady())
	{
		return;
	}
	for (int i = 1; i < SS_GetPlayerCount(); ++i)
	{
		ss_local_player_t *src = &ss_state.slots[i];
		if (!src->active)
		{
			continue;
		}
		if (next != i)
		{
			ss_local_player_t *dst = &ss_state.slots[next];
			ss_player_profile_t profile = dst->profile;
			char skin[MAX_QPATH];

			Q_strlcpy(skin, dst->skin, sizeof(skin));
			SS_FreeSlotEntities(dst);
			*dst = *src;
			dst->local_index = dst->loopback_slot = next;
			memset(src, 0, sizeof(*src));
			src->local_index = src->loopback_slot = i;
			src->connection_state = ca_disconnected;
			src->profile = profile;
			Q_strlcpy(src->skin, skin, sizeof(src->skin));
		}
		++next;
	}
	SS_SetPlayerCount(next);
}

void
SS_SetPendingMatch(const ss_match_config_t *config)
{
	if (!SS_SPLITSCREEN_SUPPORTED || !config)
	{
		memset(&ss_state.match, 0, sizeof(ss_state.match));
		return;
	}

	ss_state.match = *config;
	ss_state.match.pending = true;
}

const ss_match_config_t *
SS_GetPendingMatch(void)
{
	return &ss_state.match;
}

qboolean
SS_HasPendingMatch(void)
{
	return ss_state.match.pending;
}

void
SS_ClearPendingMatch(void)
{
	memset(&ss_state.match, 0, sizeof(ss_state.match));
}

qboolean
SS_IsDeviceSelectable(int slot_index, int device_index)
{
	int i;
	ss_local_player_t *slot = SS_GetSlot(slot_index);

	if (!slot || !slot->active || device_index < 0 ||
		device_index >= ss_state.device_count)
	{
		return false;
	}

	if (device_index == 0)
	{
		return true;
	}

	if (!SS_IsDeviceConnected(device_index))
	{
		return false;
	}

	for (i = 0; i < SS_GetPlayerCount(); ++i)
	{
		if (i == slot_index)
		{
			continue;
		}

		if (ss_state.slots[i].active && ss_state.slots[i].device_index == device_index)
		{
			return !ss_state.slots[i].ready;
		}
	}

	return true;
}

int
SS_FindLobbySlotForDevice(int device_index)
{
	int i;

	if (!ss_state.lobby_active || !SS_IsDeviceConnected(device_index))
	{
		return -1;
	}

	for (i = 0; i < SS_GetPlayerCount(); ++i)
	{
		if (ss_state.slots[i].active && ss_state.slots[i].device_index == device_index)
		{
			return i;
		}
	}

	return -1;
}

int
SS_JoinLobbyDevice(int device_index)
{
	int i;
	int assigned_slot = SS_FindLobbySlotForDevice(device_index);

	if (assigned_slot >= 0)
	{
		return assigned_slot;
	}
	if (!ss_state.lobby_active || !SS_IsDeviceConnected(device_index))
	{
		return -1;
	}

	for (i = 0; i < SS_GetPlayerCount(); ++i)
	{
		ss_local_player_t *slot = &ss_state.slots[i];

		if (slot->active && !slot->ready && !SS_IsDeviceConnected(slot->device_index) &&
			SS_AssignSlotDevice(i, device_index))
		{
			return i;
		}
	}

	for (i = 1; i < SS_MAX_LOCAL_PLAYERS; ++i)
	{
		ss_local_player_t *slot = &ss_state.slots[i];
		if (!slot->active)
		{
			slot->active = true;
			SS_SetPlayerCount(Q_max(SS_GetPlayerCount(), i + 1));
			SS_AssignSlotDevice(i, device_index);
			return i;
		}
	}

	return -1;
}

qboolean
SS_LeaveLobbySlot(int slot_index)
{
	ss_local_player_t *slot = SS_GetSlot(slot_index);
	int count = 1;

	if (!ss_state.lobby_active || slot_index <= 0 || !slot || !slot->active)
	{
		return false;
	}

	slot->active = false;
	slot->ready = false;
	slot->state = SS_SLOT_EMPTY;
	slot->device_index = 0;
	for (int i = 1; i < SS_MAX_LOCAL_PLAYERS; ++i)
	{
		if (ss_state.slots[i].active)
		{
			count = i + 1;
		}
	}
	SS_SetPlayerCount(count);
	return true;
}

qboolean
SS_SetSlotReady(int slot_index, qboolean ready)
{
	ss_local_player_t *slot = SS_GetSlot(slot_index);

	if (!ss_state.lobby_active || !slot || !slot->active ||
		(ready && !SS_IsDeviceConnected(slot->device_index)))
	{
		return false;
	}

	slot->ready = ready;
	slot->state = ready ? SS_SLOT_READY : SS_SLOT_SETUP;
	return true;
}

void
SS_CalcViewports(int player_count, int screen_w, int screen_h,
	ss_viewport_t out_rects[SS_MAX_LOCAL_PLAYERS])
{
	int half_w = screen_w / 2;
	int half_h = screen_h / 2;
	int i;

	for (i = 0; i < SS_MAX_LOCAL_PLAYERS; ++i)
	{
		memset(&out_rects[i], 0, sizeof(out_rects[i]));
	}

	player_count = SS_ClampPlayerCount(player_count);

	if (player_count == 1)
	{
		out_rects[0].w = screen_w;
		out_rects[0].h = screen_h;
		out_rects[0].active = true;
		return;
	}

	if (player_count == 2)
	{
		out_rects[0].x = 0;
		out_rects[0].y = 0;
		out_rects[0].w = screen_w;
		out_rects[0].h = half_h;
		out_rects[0].active = true;

		out_rects[1].x = 0;
		out_rects[1].y = half_h;
		out_rects[1].w = screen_w;
		out_rects[1].h = screen_h - half_h;
		out_rects[1].active = true;
		return;
	}

	out_rects[0].x = 0;
	out_rects[0].y = 0;
	out_rects[0].w = half_w;
	out_rects[0].h = half_h;
	out_rects[0].active = true;

	out_rects[1].x = half_w;
	out_rects[1].y = 0;
	out_rects[1].w = screen_w - half_w;
	out_rects[1].h = half_h;
	out_rects[1].active = true;

	out_rects[2].x = 0;
	out_rects[2].y = half_h;
	out_rects[2].w = half_w;
	out_rects[2].h = screen_h - half_h;
	out_rects[2].active = true;

	out_rects[3].x = half_w;
	out_rects[3].y = half_h;
	out_rects[3].w = screen_w - half_w;
	out_rects[3].h = screen_h - half_h;
	out_rects[3].active = (player_count == 4);
	out_rects[3].black_fill = (player_count == 3);
}

void
SS_UpdateViewports(int screen_w, int screen_h)
{
	SS_CalcViewports(SS_GetPlayerCount(), screen_w, screen_h, ss_state.viewports);
}

ss_state_t *
SS_GetState(void)
{
	return &ss_state;
}

ss_local_player_t *
SS_GetSlot(int slot_index)
{
	if (slot_index < 0 || slot_index >= SS_MAX_LOCAL_PLAYERS)
	{
		return NULL;
	}

	return &ss_state.slots[slot_index];
}

void
SS_AssignSlotModelSkin(int slot_index, int model_index, int skin_index,
	const char *model_name, const char *skin_name)
{
	ss_local_player_t *slot = SS_GetSlot(slot_index);

	if (!slot)
	{
		return;
	}

	slot->model_index = model_index;
	slot->skin_index = skin_index;
	if (ss_state.lobby_active)
	{
		slot->ready = false;
		slot->state = SS_SLOT_SETUP;
	}
	Q_strlcpy(slot->model, model_name ? model_name : "", sizeof(slot->model));
	Q_strlcpy(slot->skin, skin_name ? skin_name : "", sizeof(slot->skin));
}

qboolean
SS_AssignSlotDevice(int slot_index, int device_index)
{
	ss_local_player_t *slot = SS_GetSlot(slot_index);
	int i;

	if (!slot || !SS_IsDeviceSelectable(slot_index, device_index))
	{
		return false;
	}

	if (slot->device_index == device_index)
	{
		return true;
	}

	for (i = 0; device_index > 0 && i < SS_GetPlayerCount(); ++i)
	{
		ss_local_player_t *other = &ss_state.slots[i];

		if (other == slot || !other->active || other->device_index != device_index)
		{
			continue;
		}

		other->device_index = SS_IsDeviceConnected(slot->device_index) ?
			slot->device_index : 0;
		other->ready = false;
		other->state = SS_SLOT_SETUP;
		other->profile_menu.open = false;
		SS_ClearSlotDeviceInput(other);
		break;
	}

	slot->device_index = device_index;
	slot->ready = false;
	slot->state = SS_SLOT_SETUP;
	slot->profile_menu.open = false;
	SS_ClearSlotDeviceInput(slot);
	return true;
}

const char *
SS_PrimaryUserinfo(void)
{
	if (!ss_state.session_active)
	{
		return Cvar_Userinfo();
	}
	SS_BuildSlotUserinfo(&ss_state.slots[0]);
	return ss_state.slots[0].userinfo;
}

float
SS_ProfilePitchFactor(const ss_local_player_t *slot, float default_pitch)
{
	return slot && slot->profile.invert_y &&
		((default_pitch < 0) != (slot->profile.invert_y == 2)) ? -1.0f : 1.0f;
}

float
SS_ProfileLookScale(const ss_local_player_t *slot)
{
	static const float speeds[] = {1.0f, 0.75f, 1.25f, 1.5f};
	return slot ? speeds[Q_clamp(slot->profile.look_speed, 0, (int)ARRLEN(speeds) - 1)] : 1.0f;
}

static const struct
{
	const char *name;
	const char *command;
} ss_pad_actions[SS_PAD_ACTIONS] = {
	[SS_PAD_UNBOUND] = {NULL, ""},
	[SS_PAD_FIRE] = {"Fire", "+attack"},
	[SS_PAD_AIM] = {"Aim", "+ads"},
	[SS_PAD_USE] = {"Use / Revive", "+use"},
	[SS_PAD_JUMP] = {"Jump", "+moveup"},
	[SS_PAD_CROUCH] = {"Crouch", "+movedown"},
	[SS_PAD_GRENADE] = {"Grenade", "quickgrenade"},
	[SS_PAD_NEXT_WEAPON] = {"Next weapon", "weapnext"},
	[SS_PAD_PREV_WEAPON] = {"Prev weapon", "weapprev"},
	[SS_PAD_INVENTORY] = {"Inventory", "inven"},
	[SS_PAD_WALK] = {"Hold to walk", "+walk"},
	[SS_PAD_ULTIMATE] = {"Ultimate", "ultimate"},
};

qboolean
SS_ValidPadBindingKey(int key)
{
	return key >= K_JOY_FIRST_BTN && key < K_JOY_FIRST_BTN_ALT &&
		key != K_BTN_START && key != K_BTN_BACK && key != K_BTN_GUIDE;
}

const char *
SS_PadBindingOverride(const ss_local_player_t *slot, int key)
{
	if (!slot || !SS_ValidPadBindingKey(key))
	{
		return NULL;
	}
	int action = slot->profile.buttons[key - K_JOY_FIRST_BTN];
	return action < SS_PAD_ACTIONS ? ss_pad_actions[action].command : NULL;
}

static const char *
SS_SlotBinding(const ss_local_player_t *slot, int key)
{
	const char *override = SS_PadBindingOverride(slot, key);
	return override ? override : key >= 0 && key < K_LAST ? keybindings[key] : NULL;
}

const char *
SS_PadActionName(ss_pad_action_t action)
{
	return ss_pad_actions[action].name;
}

int
SS_PadActionKey(const ss_local_player_t *slot, ss_pad_action_t action)
{
	if (action < SS_PAD_FIRE || action >= SS_PAD_ACTIONS)
	{
		return -1;
	}
	/* Show an explicit mapping ahead of an inherited duplicate. */
	int inherited = -1;
	for (int key = K_JOY_FIRST_BTN; key < K_JOY_FIRST_BTN_ALT; ++key)
	{
		if (!SS_ValidPadBindingKey(key))
		{
			continue;
		}
		const char *binding = SS_SlotBinding(slot, key);
		if (binding && !strcmp(binding, ss_pad_actions[action].command))
		{
			if (SS_PadBindingOverride(slot, key))
			{
				return key;
			}
			if (inherited < 0)
			{
				inherited = key;
			}
		}
	}
	return inherited;
}

void
SS_BindPadAction(ss_local_player_t *slot, ss_pad_action_t action, int key)
{
	if (!slot || !SS_ValidPadBindingKey(key) || action < SS_PAD_FIRE || action >= SS_PAD_ACTIONS)
	{
		return;
	}
	int previous = SS_PadActionKey(slot, action);
	const char *displaced = SS_SlotBinding(slot, key);
	for (int button = K_JOY_FIRST_BTN; button < K_JOY_FIRST_BTN_ALT; ++button)
	{
		const char *binding = SS_SlotBinding(slot, button);
		if (SS_ValidPadBindingKey(button) && binding &&
			!strcmp(binding, ss_pad_actions[action].command))
		{
			slot->profile.buttons[button - K_JOY_FIRST_BTN] = SS_PAD_UNBOUND;
		}
	}
	slot->profile.buttons[key - K_JOY_FIRST_BTN] = action;
	if (previous >= 0 && previous != key && displaced)
	{
		for (int other = SS_PAD_FIRE; other < SS_PAD_ACTIONS; ++other)
		{
			if (!strcmp(displaced, ss_pad_actions[other].command) && SS_PadActionKey(slot, other) < 0)
			{
				slot->profile.buttons[previous - K_JOY_FIRST_BTN] = other;
				break;
			}
		}
	}
}

void
SS_BeginSession(qboolean allow_lan)
{
	int i;

	if (!SS_SPLITSCREEN_SUPPORTED)
	{
		return;
	}

	memset(ss_entity_event_frames, 0, sizeof(ss_entity_event_frames));

	ss_state.session_active = true;
	NET_SetLoopbackClientCount(SS_GetSlotCount());
	NET_SetLoopbackSlot(NS_CLIENT, 0);

	for (i = 0; i < SS_GetSlotCount(); ++i)
	{
		ss_local_player_t *slot = &ss_state.slots[i];

		slot->menu_open = false;
		slot->profile_menu.open = false;
		slot->profile_userinfo_modified = false;
		slot->menu_cursor = SS_SESSION_ACTION_RESUME;
		slot->exit_hold_active = false;
		slot->exit_hold_start = 0;
		slot->connect_time = 0;
		slot->centerstring[0] = '\0';
		slot->centertime_off = 0.0f;
		memset(slot->notify, 0, sizeof(slot->notify));
		slot->notify_count = 0;
		memset(&slot->screen_image, 0, sizeof(slot->screen_image));
		memset(&slot->player_tips, 0, sizeof(slot->player_tips));
		slot->parse_entities_num = 0;
		memset(&slot->frame, 0, sizeof(slot->frame));
		memset(slot->frames, 0, sizeof(slot->frames));
		memset(slot->parse_entities, 0, sizeof(slot->parse_entities));
		memset(&slot->prediction, 0, sizeof(slot->prediction));
		VectorCopy(cl.viewangles, slot->viewangles);
		SS_ClearSlotDeviceInput(slot);
		slot->gb_crouched = false;
		slot->ads_active = false;
		memset(&slot->model_ads, 0, sizeof(slot->model_ads));
		slot->last_gunindex = 0;
		slot->muzzle_flash_seq = 0;
		slot->last_muzzle_flash_seq = i == 0 ? pp_viewmodel_muzzle_seq : 0;
		slot->viewmodel_recoil = 0.0f;
		slot->viewmodel_raise = 0.0f;
		slot->last_attack_time = 0.0f;
		slot->ads_kick_offset = 0.0f;
		VectorClear(slot->viewmodel_origin);
		VectorClear(slot->viewmodel_angles);
		slot->viewmodel_valid = false;
		slot->connection_state = (i == 0) ? cls.state : ca_disconnected;
		slot->state = SS_SLOT_ACTIVE;

		if (slot->entities && slot->entity_count > 0)
		{
			memset(slot->entities, 0, slot->entity_count * sizeof(*slot->entities));
		}
	}

	SS_SetSessionCvar("ss_active", 1);
	SS_SetSessionCvar("ss_lan", allow_lan);
	SS_SetSessionCvar("ss_players", SS_GetPlayerCount());
	Cvar_Set("paused", "0");
}

void
SS_EndSession(void)
{
	int i;

	ss_state.session_active = false;
	ss_state.lobby_active = false;
	NET_SetLoopbackClientCount(1);
	NET_SetLoopbackSlot(NS_CLIENT, 0);

	for (i = 0; i < SS_MAX_LOCAL_PLAYERS; ++i)
	{
		ss_state.slots[i].menu_open = false;
		ss_state.slots[i].profile_menu.open = false;
		ss_state.slots[i].profile_userinfo_modified = false;
		ss_state.slots[i].exit_hold_active = false;
		ss_state.slots[i].exit_hold_start = 0;
		ss_state.slots[i].connect_time = 0;
		ss_state.slots[i].centerstring[0] = '\0';
		ss_state.slots[i].centertime_off = 0.0f;
		memset(ss_state.slots[i].notify, 0, sizeof(ss_state.slots[i].notify));
		ss_state.slots[i].notify_count = 0;
		ss_state.slots[i].parse_entities_num = 0;
		ss_state.slots[i].snapshot_valid = false;
		memset(&ss_state.slots[i].frame, 0, sizeof(ss_state.slots[i].frame));
		memset(ss_state.slots[i].frames, 0, sizeof(ss_state.slots[i].frames));
		memset(ss_state.slots[i].parse_entities, 0, sizeof(ss_state.slots[i].parse_entities));
		memset(ss_state.slots[i].cmds, 0, sizeof(ss_state.slots[i].cmds));
		memset(&ss_state.slots[i].cmd, 0, sizeof(ss_state.slots[i].cmd));
		memset(&ss_state.slots[i].prediction, 0, sizeof(ss_state.slots[i].prediction));
		VectorClear(ss_state.slots[i].viewangles);
		SS_ClearSlotDeviceInput(&ss_state.slots[i]);
		ss_state.slots[i].gb_crouched = false;
		ss_state.slots[i].ads_active = false;
		memset(&ss_state.slots[i].model_ads, 0, sizeof(ss_state.slots[i].model_ads));
		ss_state.slots[i].last_gunindex = 0;
		ss_state.slots[i].muzzle_flash_seq = 0;
		ss_state.slots[i].last_muzzle_flash_seq = 0;
		ss_state.slots[i].viewmodel_recoil = 0.0f;
		ss_state.slots[i].viewmodel_raise = 0.0f;
		ss_state.slots[i].last_attack_time = 0.0f;
		ss_state.slots[i].ads_kick_offset = 0.0f;
		VectorClear(ss_state.slots[i].viewmodel_origin);
		VectorClear(ss_state.slots[i].viewmodel_angles);
		ss_state.slots[i].viewmodel_valid = false;
		ss_state.slots[i].connection_state = ca_disconnected;

		if (ss_state.slots[i].entities && ss_state.slots[i].entity_count > 0)
		{
			memset(ss_state.slots[i].entities, 0,
				ss_state.slots[i].entity_count * sizeof(*ss_state.slots[i].entities));
		}
	}

	SS_ClearPendingMatch();
	SS_SetSessionCvar("ss_active", 0);
	SS_SetSessionCvar("ss_lan", 0);
	SS_SetSessionCvar("ss_players", 0);
	Cvar_Set("paused", "0");
}

qboolean
SS_IsSessionActive(void)
{
	return ss_state.session_active;
}

/* The primary connection keeps the host alive even if its viewport drops
 * out. It still parses packets and can own a shared event. Secondary dropped
 * slots stop consuming packets immediately, before the server sees disconnect. */
qboolean
SS_LocalEventRecipient(netadr_t address)
{
	int i;

	if (!ss_state.session_active || address.type != NA_LOOPBACK)
	{
		return false;
	}

	for (i = 0; i < SS_GetSlotCount(); ++i)
	{
		const ss_local_player_t *slot = &ss_state.slots[i];
		if (address.port != (unsigned short)BigShort(slot->loopback_slot + 1))
		{
			continue;
		}
		if (i == 0)
		{
			return cls.state >= ca_connected;
		}
		return slot->active && slot->state != SS_SLOT_DROPPED &&
			slot->connection_state >= ca_connected;
	}
	return false;
}

qboolean
SS_IsMenuInputActiveForDevice(int device_index)
{
	ss_local_player_t *slot;

	if (!ss_state.session_active)
	{
		return false;
	}

	slot = SS_FindSlotByDeviceIndex(device_index);
	return slot && slot->menu_open;
}

qboolean
SS_HandleSessionKey(int key, qboolean down, qboolean text)
{
	if (!ss_state.session_active || cls.key_dest != key_game)
	{
		return false;
	}

	int device = SS_GetEventDeviceIndex();
	ss_local_player_t *slot = SS_FindSlotByDeviceIndex(device);
	if (!slot || slot->state == SS_SLOT_DROPPED)
	{
		return false;
	}

	int menu_key = Key_GetMenuKey(key);
	if (!down)
	{
		if (slot->menu_open && menu_key == K_ENTER)
		{
			slot->exit_hold_active = false;
			slot->exit_hold_start = 0;
		}
		/* The primary client still needs releases from before the menu opened. */
		return false;
	}

	if (slot->menu_open && slot->profile_menu.open)
	{
		/* Keyboard text arrives separately with its layout and modifiers applied. */
		if (!text && device == 1 && key >= ' ' && key <= '~')
		{
			return true;
		}
		const char *sound = M_SplitProfile_Key(slot, device, key, menu_key);
		if (sound)
		{
			S_StartLocalSound((char *)sound);
		}
		return true;
	}

	if (key == K_BTN_START || key == K_ESCAPE)
	{
		const frame_t *frame = SS_GetViewFrame(slot);

		const char *shop = !slot->menu_open && frame ?
			Key_QuartermasterCommand(key, device >= 2, frame->playerstate.stats[STAT_LAYOUTS],
				slot->local_index == 0 ? cl.layout : slot->layout) : NULL;
		if (shop)
		{
			if (shop[0])
			{
				if (slot->local_index == 0)
				{
					Cbuf_AddText(va("cmd %s\n", shop));
				}
				else
				{
					SS_SendSlotStringCmdNow(slot, shop);
				}
			}
			return true;
		}
		if (slot->menu_open)
		{
			SS_CloseSlotMenu(slot);
		}
		else
		{
			SS_OpenSlotMenu(slot);
		}
		return true;
	}

	if (!slot->menu_open)
	{
		return false;
	}

	if (menu_key == K_ESCAPE || key == K_BTN_BACK)
	{
		SS_CloseSlotMenu(slot);
	}
	else if (menu_key == K_UPARROW)
	{
		SS_AdvanceMenuCursor(slot, -1);
	}
	else if (menu_key == K_DOWNARROW)
	{
		SS_AdvanceMenuCursor(slot, 1);
	}
	else if (menu_key == K_ENTER)
	{
		SS_ActivateMenuSelection(slot);
	}
	return true;
}

qboolean
SS_ShouldCaptureGameplayDevice(int device_index)
{
	ss_local_player_t *slot;

	if (!ss_state.session_active)
	{
		return false;
	}

	slot = SS_FindSlotByDeviceIndex(device_index);

	if (!slot || slot->loopback_slot <= 0 || slot->state == SS_SLOT_DROPPED)
	{
		return false;
	}

	return !slot->menu_open;
}

qboolean
SS_HandleGameplayKey(int key, qboolean down)
{
	ss_local_player_t *slot;
	const char *binding;
	int device_index;

	if (!ss_state.session_active || cls.key_dest != key_game)
	{
		return false;
	}

	device_index = SS_GetEventDeviceIndex();
	slot = SS_FindSlotByDeviceIndex(device_index);

	if (!slot || slot->state == SS_SLOT_DROPPED)
	{
		return false;
	}

	binding = SS_SlotBinding(slot, key);
	if (binding && !strcmp(binding, "+scores"))
	{
		/* Outside a match this key is the inventory, on a pad the scores. */
		binding = device_index >= 2 || (cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_DEATHMATCH) ?
			"score" : "inven";
	}
	if (binding && (!strcmp(binding, "score") || !strcmp(binding, "cmd score")))
	{
		slot->scoreboard_down = down;
		return true;
	}

	if (slot->loopback_slot <= 0 || slot->menu_open)
	{
		return false;
	}

	if (down)
	{
		const frame_t *frame = SS_GetViewFrame(slot);

		if (frame)
		{
			const char *shop = Key_QuartermasterCommand(key, device_index >= 2,
				frame->playerstate.stats[STAT_LAYOUTS], slot->layout);
			if (shop)
			{
				if (shop[0])
				{
					SS_SendSlotStringCmdNow(slot, shop);
				}
				return true;
			}
		}
	}

	if (!binding || !binding[0])
	{
		return true;
	}

	if (down && (!strcmp(binding, "ultimate") ||
		Key_GameBirdUltimateChord(key, slot->local_index)))
	{
		slot->pressed_buttons |= BUTTON_ULTIMATE;
		cls.forcePacket = true;
		/* Still process the second shoulder as a strafe so the two cancel. */
		if (!strcmp(binding, "ultimate"))
		{
			return true;
		}
	}

	/* Handheld mode controls remain per player, including their toggle and
	 * one-shot actions. They must never enter the primary command buffer. */
	qboolean in_tank = slot->snapshot_valid && slot->frame.playerstate.pmove.pm_type == PM_VEHICLE;
	if (!strcmp(binding, "+gb_grenade"))
	{
		if (down && !slot->gb_grenade_down)
		{
			SS_SendSlotStringCmdNow(slot, slot->gb_modifier_down ? "cyclegrenade" : "quickgrenade");
		}
		slot->gb_grenade_down = down;
		return true;
	}
	if (!strcmp(binding, "+gb_up"))
	{
		if (down && !slot->gb_up_down && slot->gb_modifier_down && !in_tank)
		{
			SS_SendSlotStringCmdNow(slot, "help");
		}
		slot->gb_up_down = down;
		return true;
	}
	if (!strcmp(binding, "+gb_down"))
	{
		if (down && !slot->gb_down_down && slot->gb_modifier_down && !in_tank &&
			!(slot->snapshot_valid && (slot->frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_HELICOPTER_PILOT)))
		{
			slot->gb_crouched = !slot->gb_crouched;
		}
		slot->gb_down_down = down;
		return true;
	}
	if (!strcmp(binding, "+gb_left") || !strcmp(binding, "+gb_right"))
	{
		qboolean left = !strcmp(binding, "+gb_left");
		qboolean *held = left ? &slot->gb_left_down : &slot->gb_right_down;
		if (down && !*held && slot->gb_modifier_down && !in_tank)
		{
			SS_SendSlotStringCmdNow(slot, left ? "weapprev" : "weapnext");
		}
		*held = down;
		return true;
	}
	if (!strcmp(binding, "+moveup"))
	{
		if (down)
		{
			slot->gb_crouched = false;
		}
		slot->jump_down = down;
		return true;
	}

#define SS_ACTION_BINDING(command, field, bit) \
	if (!strcmp(binding, command)) \
	{ \
		if (down && !slot->field) \
		{ \
			slot->pressed_buttons |= (bit); \
			cls.forcePacket = true; \
		} \
		slot->field = down; \
		return true; \
	}
	SS_ACTION_BINDING("+attack", attack_down, BUTTON_ATTACK)
	if (!strcmp(binding, "+ads") && (in_tank || !Cvar_VariableValue("cl_ads_toggle")))
	{
		slot->ads_key_down = down;
	}
	else if (!strcmp(binding, "+ads"))
	{
		/* Toggled aim: each press flips it, the release does nothing. */
		if (down && !slot->ads_key_down)
		{
			slot->ads_down = !slot->ads_down;
			if (slot->ads_down)
			{
				slot->pressed_buttons |= BUTTON_ADS;
				cls.forcePacket = true;
			}
		}
		slot->ads_key_down = down;
		return true;
	}
	SS_ACTION_BINDING("+ads", ads_down, BUTTON_ADS)
	SS_ACTION_BINDING("+use", use_down, BUTTON_USE)
	SS_ACTION_BINDING("+gb_modifier", gb_modifier_down,
		slot->snapshot_valid && CL_GameBirdUseNeedsJump(&slot->frame.playerstate) ? 0 : BUTTON_USE)
#undef SS_ACTION_BINDING

#define SS_HELD_BINDING(command, field) \
	if (!strcmp(binding, command)) { slot->field = down; return true; }
	SS_HELD_BINDING("+speed", speed_down)
	SS_HELD_BINDING("+walk", walk_down)
	SS_HELD_BINDING("+movedown", crouch_down)
	SS_HELD_BINDING("+forward", forward_down)
	SS_HELD_BINDING("+back", back_down)
	SS_HELD_BINDING("+moveleft", moveleft_down)
	SS_HELD_BINDING("+moveright", moveright_down)
	SS_HELD_BINDING("+left", turnleft_down)
	SS_HELD_BINDING("+right", turnright_down)
	SS_HELD_BINDING("+lookup", lookup_down)
	SS_HELD_BINDING("+lookdown", lookdown_down)
#undef SS_HELD_BINDING

	if (!down)
	{
		return true;
	}

	if (!strcmp(binding, "centerview") || !strcmp(binding, "force_centerview"))
	{
		slot->viewangles[PITCH] = slot->snapshot_valid ?
			-SS_GetDeltaAngle(&slot->frame.playerstate, PITCH) : 0;
		return true;
	}

	if (!strncmp(binding, "cmd ", 4))
	{
		binding += 4;
	}

	if ((!strcmp(binding, "weapprev") || !strcmp(binding, "weapnext")) &&
		Cvar_VariableValue("cl_scope_wheel") && slot->snapshot_valid &&
		!slot->menu_open && slot->frame.playerstate.pmove.pm_type == PM_NORMAL &&
		!slot->frame.playerstate.stats[STAT_SPECTATOR] &&
		SS_SlotADSHeld(slot) && CL_IsSniperEquipped(&slot->frame.playerstate))
	{
		int level = SS_SlotScopeLevel(slot);
		slot->scope_level = PP_ScopeClampLevel(level + (!strcmp(binding, "weapprev") ? 1 : -1));
		return true;
	}

	if (!strcmp(binding, "weapprev") || !strcmp(binding, "weapnext") ||
		!strcmp(binding, "weaplast") || !strcmp(binding, "quickgrenade") ||
		!strcmp(binding, "cyclegrenade") ||
		!strcmp(binding, "inven") || !strcmp(binding, "invuse") ||
		!strcmp(binding, "invdrop") || !strcmp(binding, "invprev") ||
		!strcmp(binding, "invnext") || !strcmp(binding, "help") ||
		!strcmp(binding, "putaway") || !strncmp(binding, "use ", 4) ||
		!strncmp(binding, "drop ", 5))
	{
		SS_SendSlotStringCmdNow(slot, binding);
	}

	/* Unknown/custom aliases must never fall through into player 1's input. */
	return true;
}

qboolean
SS_AddDeviceMouseMotion(int device_index, float yaw, float pitch)
{
	ss_local_player_t *slot;

	if (!ss_state.session_active)
	{
		return false;
	}

	slot = SS_FindSlotByDeviceIndex(device_index);
	if (!slot || slot->loopback_slot <= 0)
	{
		return false;
	}

	if (!slot->menu_open && slot->state != SS_SLOT_DROPPED && cls.key_dest == key_game)
	{
		float look_scale = SS_SlotZoomLookScale(slot) * SS_ProfileLookScale(slot);
		pitch *= SS_ProfilePitchFactor(slot, Cvar_VariableValue("m_pitch"));
		slot->viewangles[YAW] += yaw * look_scale;
		slot->viewangles[PITCH] += pitch * look_scale;
		if (fabsf(pitch) > 0.0001f)
		{
			slot->gb_autolevel.active = false;
			slot->gb_autolevel.manual_pitch_pending = true;
		}
		SS_ClampSlotPitch(slot, slot->snapshot_valid ? &slot->frame.playerstate : NULL);
	}

	return true;
}

void
SS_SetDeviceAxis(int device_index, ss_axis_t axis, int value)
{
	ss_local_player_t *slot = SS_FindSlotByDeviceIndex(device_index);

	if (!slot || slot->loopback_slot <= 0 || slot->menu_open ||
		slot->state == SS_SLOT_DROPPED)
	{
		return;
	}

	switch (axis)
	{
		case SS_AXIS_LEFT_X:
			slot->axis_left_x = value;
			break;

		case SS_AXIS_LEFT_Y:
			slot->axis_left_y = value;
			break;

		case SS_AXIS_RIGHT_X:
			slot->axis_right_x = value;
			break;

		case SS_AXIS_RIGHT_Y:
			slot->axis_right_y = value;
			break;
	}
}

qboolean
SS_RenderViews(float stereo_separation)
{
	int i;

	if (!ss_state.session_active || cls.state != ca_active || !cl.refresh_prepped)
	{
		return false;
	}

	SS_UpdateViewports(viddef.width, viddef.height);
	SS_PrepareSharedEffects();
	ss_frame_entities = ss_frame_lights = ss_frame_particles = 0;

	for (i = 0; i < SS_GetSlotCount(); ++i)
	{
		if (!ss_state.viewports[i].active)
		{
			if (ss_state.viewports[i].black_fill)
			{
				Draw_Fill(ss_state.viewports[i].x, ss_state.viewports[i].y,
					ss_state.viewports[i].w, ss_state.viewports[i].h, 0);
			}

			continue;
		}

		SS_RenderSlotView(i, stereo_separation);
	}

	if (log_stats->value && log_stats_file)
	{
		fprintf(log_stats_file, "%i,%i,%i,", ss_frame_entities,
			ss_frame_lights, ss_frame_particles);
	}
	return true;
}

static void
SS_DrawCompactSessionMenu(const ss_viewport_t *viewport, ss_local_player_t *slot)
{
	int x = viewport->x + 8;
	int columns = (viewport->w - 16) / 8;
	int count = SS_SessionActionCount(slot);
	int row, row_y = viewport->y + 26;
	int row_height = Q_clamp((viewport->h - 49) / count, 8, 22);
	unsigned int elapsed = 0;

	Draw_Fill(viewport->x, viewport->y, viewport->w, viewport->h, 219);
	Draw_Fill(viewport->x + 4, viewport->y + 4, 2, viewport->h - 8, 140);
	SS_DrawCompactString(x, viewport->y + 9, SS_SlotDisplayName(slot), columns, true);
	for (row = 0; row < count; ++row)
	{
		int y = row_y + row * row_height;
		qboolean selected = slot->menu_cursor == row;
		if (selected)
		{
			Draw_Fill(x - 1, y - 3, viewport->w - 15, row_height - 2, 50);
			Draw_Fill(x - 1, y - 3, 2, row_height - 2, 140);
		}
		SS_DrawCompactString(x + 5, y, SS_SessionActionLabel(slot, row), columns - 1, selected);
	}
	if (!SS_IsDeviceConnected(slot->device_index))
	{
		SS_DrawCompactString(x, viewport->y + viewport->h - 26, columns >= 13 ? "Reconnect pad" : "Connect pad", columns, true);
	}
	else if (slot->menu_cursor != SS_SESSION_ACTION_EXIT)
	{
		SS_DrawCompactString(x, viewport->y + viewport->h - 26,
			slot->device_index == 1 ? "Enter: select" :
				Key_GetMenuKey(K_BTN_EAST) == K_ENTER ? "B: select" : "A: select", columns, false);
	}
	if (slot->menu_cursor == SS_SESSION_ACTION_EXIT)
	{
		SS_DrawCompactString(x, viewport->y + viewport->h - 26,
			slot->device_index == 1 ? "Hold Enter 3s" :
				Key_GetMenuKey(K_BTN_EAST) == K_ENTER ? "Hold B 3s" : "Hold A 3s", columns, true);
		if (slot->exit_hold_active)
		{
			elapsed = Sys_Milliseconds() - slot->exit_hold_start;
			if (elapsed >= 3000)
			{
				if (slot->local_index > 0)
				{
					SS_DropSlot(slot);
				}
				else
				{
					SS_ExitToMultiplayerMenu();
				}
				return;
			}
		}
		Draw_Fill(x, viewport->y + viewport->h - 11, viewport->w - 16, 4, 50);
		if (elapsed)
		{
			Draw_Fill(x, viewport->y + viewport->h - 11,
				(int)((viewport->w - 16) * elapsed / 3000.0f), 4, 140);
		}
	}
}

static void
SS_DrawTVSessionMenu(const ss_viewport_t *view, const ss_local_player_t *slot)
{
	int x = view->x + 8, width = view->w - 16;
	int count = SS_SessionActionCount(slot);
	int step = Q_min(30, (view->h - 78) / count);
	SS_DrawTVText(x, view->y + 6, width,
		va("P%d %s", slot->local_index + 1, SS_SlotDisplayName(slot)), true);
	for (int row = 0; row < count; ++row)
	{
		int y = view->y + 30 + row * step;
		qboolean selected = slot->menu_cursor == row;
		Draw_Fill(x - 3, y, width + 6, step - 2, selected ? PP_UI_FOCUS : PP_UI_ROW);
		if (selected) Draw_Fill(x - 3, y, 3, step - 2, PP_UI_BRASS);
		SS_DrawTVText(x + 6, y + (step - 18) / 2, width - 6,
			SS_SessionActionLabel(slot, row), selected);
	}
	int bottom = view->y + view->h;
	SS_DrawTVText(x, bottom - 46, width, SS_GetDeviceLabel(slot->device_index), false);
	qboolean keyboard = slot->device_index == 1;
	qboolean use_b = Key_GetMenuKey(K_BTN_EAST) == K_ENTER;
	qboolean exiting = slot->menu_cursor == SS_SESSION_ACTION_EXIT;
	const char *hint = !SS_IsDeviceConnected(slot->device_index) ? "Reconnect pad" :
		exiting ? (keyboard ? "Hold Enter 3s" : use_b ? "Hold B 3s" : "Hold A 3s") :
		keyboard ? "Enter to select" : use_b ? "B to select" : "A to select";
	SS_DrawTVText(x, bottom - 26, width, hint, exiting);
}

void
SS_DrawSessionOverlay(qboolean showing_winner)
{
	float menu_scale;
	int i;
	int item;
	int y;

	if (!ss_state.session_active || cls.key_dest != key_game)
	{
		return;
	}

	menu_scale = SCR_GetMenuScale();
	SS_UpdateViewports(viddef.width, viddef.height);

	for (i = 0; i < SS_GetSlotCount(); ++i)
	{
		const ss_viewport_t *viewport = &ss_state.viewports[i];
		ss_local_player_t *slot = &ss_state.slots[i];

		if (!viewport->active || (showing_winner && !slot->menu_open))
		{
			continue;
		}

		const ss_viewport_t safe = SCR_GameBirdHUDViewport(*viewport);
		qboolean tv = safe.w >= 240 && safe.h >= 180 &&
			(safe.w != viewport->w || safe.h != viewport->h);
		if (tv)
		{
			if (slot->menu_open || slot->state == SS_SLOT_DROPPED)
				Draw_Fill(viewport->x, viewport->y, viewport->w, viewport->h, PP_UI_SURFACE);
			viewport = &safe;
		}
		float scale = Q_max(1.0f, Q_min(menu_scale,
			Q_min(viewport->w / 200.0f, viewport->h / 180.0f)));
		qboolean compact = viewport->w < 200 || viewport->h < 175;

		if (slot->state == SS_SLOT_DROPPED)
		{
			Draw_Fill(viewport->x, viewport->y, viewport->w, viewport->h, 0);
			const char *status = va("%s DROPPED", SS_SlotDisplayName(slot));
			if (tv)
			{
				SS_DrawTVText(viewport->x + 8, viewport->y + viewport->h / 2 - 8,
					viewport->w - 16, status, true);
			}
			else if (compact)
			{
				SS_DrawCompactString(viewport->x + 8, viewport->y + viewport->h / 2 - 4,
					status, (viewport->w - 16) / 8, true);
			}
			else
			{
				SS_DrawCenteredStringInRect(viewport,
					viewport->y + viewport->h / 2 - (int)(12 * scale),
					status, true, scale);
			}
			continue;
		}

		if (!slot->menu_open)
		{
			if ((compact || tv) &&
				!SS_IsDeviceConnected(slot->device_index))
			{
				Draw_Fill(viewport->x + 4, viewport->y + 4, viewport->w - 8, 28, 221);
				Draw_Fill(viewport->x + 4, viewport->y + 4, 2, 28, 140);
				SS_DrawCompactString(viewport->x + 9, viewport->y + 8,
					SS_SlotDisplayName(slot), (viewport->w - 18) / 8, true);
				SS_DrawCompactString(viewport->x + 9, viewport->y + 20,
					"RECONNECT PAD", (viewport->w - 12) / 8, false);
			}
			continue;
		}

		if (slot->profile_menu.open)
		{
			M_SplitProfile_Draw(slot, viewport->x, viewport->y, viewport->w, viewport->h);
			continue;
		}

		if (compact)
		{
			SS_DrawCompactSessionMenu(viewport, slot);
			if (!ss_state.session_active)
			{
				return;
			}
			continue;
		}

		if (tv)
		{
			SS_DrawTVSessionMenu(viewport, slot);
			scale = 1.0f;
		}
		else
		{
			Draw_Fill(viewport->x, viewport->y, viewport->w, viewport->h, 0);
			Draw_Fill(viewport->x + 12, viewport->y + 12,
				viewport->w - 24, viewport->h - 24, 8);
			Draw_Fill(viewport->x + 16, viewport->y + 16,
				viewport->w - 32, viewport->h - 32, 0);

			SS_DrawCenteredStringInRect(viewport, viewport->y + (int)(28 * scale),
				SS_SlotDisplayName(slot), true, scale);

			for (item = 0; item < SS_SessionActionCount(slot); ++item)
			{
				y = viewport->y + (int)((58 + item * 18) * scale);

				SS_DrawCenteredStringInRect(viewport, y, SS_SessionActionLabel(slot, item),
					slot->menu_cursor == item, scale);
			}

			SS_DrawCenteredStringInRect(viewport,
				viewport->y + viewport->h - (int)(42 * scale),
				SS_GetDeviceLabel(slot->device_index), false, scale);
		}

		if (slot->menu_cursor == SS_SESSION_ACTION_EXIT)
		{
			unsigned int hold_elapsed = 0;

			if (slot->exit_hold_active)
			{
				hold_elapsed = Sys_Milliseconds() - slot->exit_hold_start;

				if (hold_elapsed >= 3000)
				{
					if (slot->local_index > 0)
					{
						SS_DropSlot(slot);
						continue;
					}
					SS_ExitToMultiplayerMenu();
					return;
				}
			}

			if (!tv)
				SS_DrawCenteredStringInRect(viewport,
					viewport->y + viewport->h - (int)(26 * scale),
					SS_GetExitPrompt(slot), false, scale);

			int bar_y = viewport->y + viewport->h - (tv ? 8 : (int)(14 * scale));
			Draw_Fill(viewport->x + 28, bar_y,
				viewport->w - 56, (int)(6 * scale), 8);

			if (slot->exit_hold_active)
			{
				int fill_w = (int)(((viewport->w - 56) * hold_elapsed) / 3000.0f);
				Draw_Fill(viewport->x + 28, bar_y,
					fill_w, (int)(6 * scale), 4);
			}
		}
	}

	if (!showing_winner && !SS_HasOpenSessionMenu())
	{
		SS_DrawSharedScoreboard();
	}
}

void
SS_RunLocalClients(qboolean send)
{
	int i;

	if (!ss_state.session_active || !Com_ServerState() ||
		cls.state < ca_connected || cl.servercount <= 0)
	{
		return;
	}

	if (!send)
	{
		SS_RefreshDevices();
	}
	ss_state.slots[0].connection_state = cls.state;

	for (i = 1; i < SS_GetSlotCount(); ++i)
	{
		ss_local_player_t *slot = &ss_state.slots[i];

		if (!slot->active || slot->state == SS_SLOT_DROPPED)
		{
			continue;
		}

		if (!send)
		{
			SS_PollSlotPackets(slot);
			continue;
		}

		if (slot->connection_state == ca_disconnected)
		{
			SS_SendSlotConnect(slot);
			continue;
		}

		if (slot->connection_state == ca_connecting)
		{
			if (cls.realtime - slot->connect_time >= 3000)
			{
				SS_SendSlotConnect(slot);
			}

			continue;
		}

		if (slot->profile_userinfo_modified && slot->connection_state >= ca_connected)
		{
			SS_BuildSlotUserinfo(slot);
			MSG_WriteByte(&slot->netchan.message, clc_userinfo);
			MSG_WriteString(&slot->netchan.message, slot->userinfo);
			slot->profile_userinfo_modified = false;
		}

		/* The first frame supplies the spawn's view angles and command deltas. */
		if (slot->connection_state >= ca_active && slot->snapshot_valid)
		{
			SS_SendSlotMove(slot);
		}
		else if (slot->connection_state >= ca_connected)
		{
			if (slot->netchan.message.cursize ||
				(cls.realtime - slot->netchan.last_sent > 1000))
			{
				SS_TransmitSlot(slot, 0, NULL);
			}
		}
	}
}
