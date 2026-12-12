/*
 * Copyright (C) 1997-2001 Id Software, Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or (at
 * your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA
 * 02111-1307, USA.
 *
 * =======================================================================
 *
 * This file implements the input handling like mouse events and
 * keyboard strokes.
 *
 * =======================================================================
 */

#include "header/client.h"
#include "cl_splitscreen.h"
#include "input/header/input.h"
#include "input/header/aim_assist.h"
#include "input/header/ads.h"

static cvar_t *cl_nodelta;
static cvar_t *cl_centertime;
extern cvar_t *fov;
static cvar_t *cl_zoom_sensitivity;
static cvar_t *cl_scope_sensitivity;
static cvar_t *cl_scope_level;
static cvar_t *cl_scope_wheel;
static cvar_t *cl_ads_toggle;
static qboolean ads_latched;  /* aim is on by toggle, not by a key held */
static int ads_latched_gun;   /* the weapon it was switched on for */
static int ads_release_key = -1; /* key code toggling off, ignores repeats until released */
static cvar_t *cl_gamebird_autolevel;
static cvar_t *cl_gamebird_autolevel_time;
static cvar_t *cl_ladder_tilt;
static cvar_t *cl_ladder_aim_box;
static pp_ladder_aim_t cl_ladder_aim;
static pp_ads_level_t gb_autolevel;

static unsigned frame_msec;
static unsigned old_sys_frame_time;

/*
 * KEY BUTTONS
 *
 * Continuous button event tracking is complicated by the fact that two different
 * input sources (say, mouse button 1 and the control key) can both press the
 * same button, but the button should only be released when both of the
 * pressing key have been released.
 *
 * When a key event issues a button command (+forward, +attack, etc), it appends
 * its key number as a parameter to the command so it can be matched up with
 * the release.
 *
 * state bit 0 is the current state of the key
 * state bit 1 is edge triggered on the up to down transition
 * state bit 2 is edge triggered on the down to up transition
 *
 *
 * Key_Event (int key, qboolean down, unsigned time);
 *
 *   +mlook src time
 */

static kbutton_t in_left, in_right, in_forward, in_back;
static kbutton_t in_lookup, in_lookdown, in_moveleft, in_moveright;
static kbutton_t in_up, in_down;
static kbutton_t in_klook, in_speed, in_use, in_attack, in_ads;
static kbutton_t in_walk;
kbutton_t in_strafe;

/* Separate buttons let a held D-pad change modes without rebinding keys or
 * losing the release that belongs to its original press. */
static kbutton_t in_gb_up, in_gb_down, in_gb_left, in_gb_right, in_gb_modifier;
static kbutton_t in_gb_grenade;
static qboolean gb_crouched;

static int in_impulse;

// New centerview
static float center_target;	// total rotation needed to achieve a centered view
static float center_progress = 1.0f;	// from 0.0 to 1.0
static int center_start;	// time of centering start

static void
KeyDown(kbutton_t *b)
{
	int k;
	char *c;

	c = Cmd_Argv(1);

	if (c[0])
	{
		k = (int)strtol(c, (char **)NULL, 10);
	}
	else
	{
		k = -1; /* typed manually at the console for continuous down */
	}

	if ((k == b->down[0]) || (k == b->down[1]))
	{
		return; /* repeating key */
	}

	if (!b->down[0])
	{
		b->down[0] = k;
	}
	else if (!b->down[1])
	{
		b->down[1] = k;
	}
	else
	{
		Com_Printf("Three keys down for a button!\n");
		return;
	}

	if (b->state & 1)
	{
		return; /* still down */
	}

	/* save timestamp */
	c = Cmd_Argv(2);
	b->downtime = (int)strtol(c, (char **)NULL, 10);

	if (!b->downtime)
	{
		b->downtime = sys_frame_time - 100;
	}

	b->state |= 1 + 2; /* down + impulse down */
}

static void
KeyUp(kbutton_t *b)
{
	int k;
	char *c;
	unsigned uptime;

	c = Cmd_Argv(1);

	if (c[0])
	{
		k = (int)strtol(c, (char **)NULL, 10);
	}
	else
	{
		/* typed manually at the console, assume for unsticking, so clear all */
		b->down[0] = b->down[1] = 0;
		b->state = 4; /* impulse up */
		return;
	}

	if (b->down[0] == k)
	{
		b->down[0] = 0;
	}
	else if (b->down[1] == k)
	{
		b->down[1] = 0;
	}
	else
	{
		return; /* key up without coresponding down (menu pass through) */
	}

	if (b->down[0] || b->down[1])
	{
		return; /* some other key is still holding it down */
	}

	if (!(b->state & 1))
	{
		return; /* still up (this should not happen) */
	}

	/* save timestamp */
	c = Cmd_Argv(2);
	uptime = (int)strtol(c, (char **)NULL, 10);

	if (uptime)
	{
		b->msec += uptime - b->downtime;
	}
	else
	{
		b->msec += 10;
	}

	b->state &= ~1; /* now up */
	b->state |= 4; /* impulse up */
}

static void
IN_KLookDown(void)
{
	KeyDown(&in_klook);
}

static void
IN_KLookUp(void)
{
	KeyUp(&in_klook);
}

static void
IN_UpDown(void)
{
	gb_crouched = false;
	KeyDown(&in_up);
}

static void
IN_UpUp(void)
{
	KeyUp(&in_up);
}

static void
IN_DownDown(void)
{
	KeyDown(&in_down);
}

static void
IN_DownUp(void)
{
	KeyUp(&in_down);
}

static void
IN_LeftDown(void)
{
	KeyDown(&in_left);
}

static void
IN_LeftUp(void)
{
	KeyUp(&in_left);
}

static void
IN_RightDown(void)
{
	KeyDown(&in_right);
}

static void
IN_RightUp(void)
{
	KeyUp(&in_right);
}

static void
IN_ForwardDown(void)
{
	KeyDown(&in_forward);
}

static void
IN_ForwardUp(void)
{
	KeyUp(&in_forward);
}

static void
IN_BackDown(void)
{
	KeyDown(&in_back);
}

static void
IN_BackUp(void)
{
	KeyUp(&in_back);
}

static void
IN_LookupDown(void)
{
	KeyDown(&in_lookup);
}

static void
IN_LookupUp(void)
{
	KeyUp(&in_lookup);
}

static void
IN_LookdownDown(void)
{
	KeyDown(&in_lookdown);
}

static void
IN_LookdownUp(void)
{
	KeyUp(&in_lookdown);
}

static void
IN_MoveleftDown(void)
{
	KeyDown(&in_moveleft);
}

static void
IN_MoveleftUp(void)
{
	KeyUp(&in_moveleft);
}

static void
IN_MoverightDown(void)
{
	KeyDown(&in_moveright);
}

static void
IN_MoverightUp(void)
{
	KeyUp(&in_moveright);
}

static void
IN_SpeedDown(void)
{
	KeyDown(&in_speed);
}

static void
IN_SpeedUp(void)
{
	KeyUp(&in_speed);
}

static void
IN_WalkDown(void)
{
	KeyDown(&in_walk);
}

static void
IN_WalkUp(void)
{
	KeyUp(&in_walk);
}

qboolean
CL_WalkHeld(void)
{
	return (in_walk.state & 1) != 0;
}

static void
IN_StrafeDown(void)
{
	KeyDown(&in_strafe);
}

static void
IN_StrafeUp(void)
{
	KeyUp(&in_strafe);
}

static void
IN_AttackDown(void)
{
	KeyDown(&in_attack);
}

static void
IN_AttackUp(void)
{
	KeyUp(&in_attack);
}

/* Aim is a toggle (the default) or held, by cl_ads_toggle. A toggle keeps
 * the button down until the next press, so everything that reads the button
 * (the command, ADS look scale, Game Bird's pitch modifier) sees no
 * difference. */
static qboolean
IN_ADSToggleMode(void)
{
	return cl_ads_toggle && cl_ads_toggle->value;
}

static void
IN_ADSRelease(void)
{
	in_ads.down[0] = in_ads.down[1] = 0;
	if (in_ads.state & 1)
	{
		in_ads.msec += 10;
		in_ads.state &= ~1;
		in_ads.state |= 4;
	}
	ads_latched = false;
}

static void
IN_ADSDown(void)
{
	char *c;
	int k;

	if (!IN_ADSToggleMode())
	{
		ads_latched = false; /* a latch from before the setting changed is held now */
		ads_release_key = -1;
		KeyDown(&in_ads);
		return;
	}

	c = Cmd_Argv(1);
	k = c[0] ? (int)strtol(c, (char **)NULL, 10) : -1;
	if (k == in_ads.down[0] || k == in_ads.down[1] ||
		(k != -1 && k == ads_release_key))
	{
		return; /* repeating key */
	}

	if (ads_latched)
	{
		ads_release_key = k;
		IN_ADSRelease();
		return;
	}

	ads_release_key = -1;
	KeyDown(&in_ads);
	if (in_ads.state & 1)
	{
		ads_latched = true;
		ads_latched_gun = cl.frame.playerstate.gunindex;
	}
}

static void
IN_ADSUp(void)
{
	const char *c = Cmd_Argv(1);
	int k = c[0] ? (int)strtol(c, (char **)NULL, 10) : -1;

	if (k == -1 || k == ads_release_key)
	{
		ads_release_key = -1;
	}

	if (ads_latched && IN_ADSToggleMode())
	{
		/* The release only ends the key; the aim stays on. */
		in_ads.down[0] = in_ads.down[1] = 0;
		return;
	}

	KeyUp(&in_ads);
	if ((in_ads.state & 1) && !in_ads.down[0] && !in_ads.down[1])
	{
		IN_ADSRelease(); /* left on when the setting changed while it was */
	}
}

void
IN_ResetADSState(void)
{
	IN_ADSRelease();
	ads_release_key = -1;
}

/* Once a frame: a toggled aim does not outlive what it was for. */
static void
CL_ADSToggleCheck(void)
{
	if (!ads_latched)
	{
		return;
	}

	if (!IN_ADSToggleMode() || cls.state != ca_active || cls.key_dest != key_game ||
		!CL_IsADSHeld() || cl.frame.playerstate.pmove.pm_type != PM_NORMAL ||
		cl.frame.playerstate.gunindex != ads_latched_gun)
	{
		IN_ADSRelease();
	}
}

/* Through the sniper's scope the weapon keys (the mouse wheel) step the zoom
 * as in Urban Terror; otherwise they switch weapons on the server as before. */
static void
IN_WeapPrevDown(void)
{
	if (cl_scope_wheel && cl_scope_wheel->value && CL_ScopeAvailable())
	{
		CL_ScopeStep(1);
		return;
	}
	Cmd_ForwardToServer();
}

static void
IN_WeapNextDown(void)
{
	if (cl_scope_wheel && cl_scope_wheel->value && CL_ScopeAvailable())
	{
		CL_ScopeStep(-1);
		return;
	}
	Cmd_ForwardToServer();
}

qboolean
CL_IsADSHeld(void)
{
	return (in_ads.state & 1) && !CL_IsKnifeEquipped(&cl.frame.playerstate) &&
		cl.frame.playerstate.pmove.pm_type != PM_VEHICLE &&
		!(cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_HELICOPTER_PILOT);
}

float
CL_ADSLookScale(void)
{
	return PP_ZoomLookScale(CL_ScopedFov(), CL_PlainFov(),
		cl_zoom_sensitivity ? cl_zoom_sensitivity->value : 1.0f,
		cl_scope_sensitivity ? cl_scope_sensitivity->value : 1.0f);
}

void
CL_ReleaseGameBirdKeys(void)
{
	memset(&gb_autolevel, 0, sizeof(gb_autolevel));
	memset(&in_gb_up, 0, sizeof(in_gb_up));
	memset(&in_gb_down, 0, sizeof(in_gb_down));
	memset(&in_gb_left, 0, sizeof(in_gb_left));
	memset(&in_gb_right, 0, sizeof(in_gb_right));
	memset(&in_gb_modifier, 0, sizeof(in_gb_modifier));
	memset(&in_gb_grenade, 0, sizeof(in_gb_grenade));
}

void
CL_ClearGameBirdInput(void)
{
	CL_ReleaseGameBirdKeys();
	gb_crouched = false;
}

static void
CL_ReleasePrimaryMenuInput(void)
{
	kbutton_t *buttons[] = {
		&in_left, &in_right, &in_forward, &in_back, &in_lookup, &in_lookdown,
		&in_moveleft, &in_moveright, &in_up, &in_down, &in_klook, &in_speed,
		&in_use, &in_attack, &in_ads, &in_walk, &in_strafe
	};

	for (size_t i = 0; i < ARRLEN(buttons); ++i)
	{
		memset(buttons[i], 0, sizeof(*buttons[i]));
	}
	CL_ReleaseGameBirdKeys();
	in_impulse = 0;
}

static void IN_GameBirdUpUp(void) { KeyUp(&in_gb_up); }
static void IN_GameBirdDownUp(void) { KeyUp(&in_gb_down); }
static void IN_GameBirdLeftUp(void) { KeyUp(&in_gb_left); }
static void IN_GameBirdRightUp(void) { KeyUp(&in_gb_right); }
static void IN_GameBirdModifierDown(void) { KeyDown(&in_gb_modifier); }
static void IN_GameBirdModifierUp(void) { KeyUp(&in_gb_modifier); }
static void IN_GameBirdGrenadeUp(void) { KeyUp(&in_gb_grenade); }

static void
IN_GameBirdGrenadeDown(void)
{
	qboolean held = (in_gb_grenade.state & 1) != 0;
	KeyDown(&in_gb_grenade);
	if (!held)
	{
		Cbuf_AddText((in_gb_modifier.state & 1) ? "cyclegrenade\n" : "quickgrenade\n");
	}
}

static void
IN_GameBirdUpDown(void)
{
	qboolean held = (in_gb_up.state & 1) != 0;
	KeyDown(&in_gb_up);
	if (!held && (in_gb_modifier.state & 1) && cl.frame.playerstate.pmove.pm_type != PM_VEHICLE)
	{
		Cbuf_AddText("help\n");
	}
}

static void
IN_GameBirdDownDown(void)
{
	qboolean held = (in_gb_down.state & 1) != 0;
	KeyDown(&in_gb_down);
	if (!held && (in_gb_modifier.state & 1) &&
		cl.frame.playerstate.pmove.pm_type != PM_VEHICLE &&
		!(cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_HELICOPTER_PILOT))
	{
		gb_crouched = !gb_crouched;
	}
}

static void
IN_GameBirdLeftDown(void)
{
	qboolean held = (in_gb_left.state & 1) != 0;
	KeyDown(&in_gb_left);
	if (!held && (in_gb_modifier.state & 1) && cl.frame.playerstate.pmove.pm_type != PM_VEHICLE)
	{
		Cbuf_AddText("weapprev\n");
	}
}

static void
IN_GameBirdRightDown(void)
{
	qboolean held = (in_gb_right.state & 1) != 0;
	KeyDown(&in_gb_right);
	if (!held && (in_gb_modifier.state & 1) && cl.frame.playerstate.pmove.pm_type != PM_VEHICLE)
	{
		Cbuf_AddText("weapnext\n");
	}
}

static void
IN_UseDown(void)
{
	KeyDown(&in_use);
}

static void
IN_UseUp(void)
{
	KeyUp(&in_use);
}

static void
IN_Impulse(void)
{
	in_impulse = (int)strtol(Cmd_Argv(1), (char **)NULL, 10);
}

/*
 * Returns the fraction of the
 * frame that the key was down
 */
static float
CL_KeyState(kbutton_t *key)
{
	float val;
	int msec;

	key->state &= 1; /* clear impulses */

	msec = key->msec;
	key->msec = 0;

	if (key->state)
	{
		/* still down */
		msec += sys_frame_time - key->downtime;
		key->downtime = sys_frame_time;
	}

	val = (float)msec / frame_msec;

	if (val < 0)
	{
		val = 0;
	}

	if (val > 1)
	{
		val = 1;
	}

	return val;
}

cvar_t *cl_upspeed;
cvar_t *cl_forwardspeed;
cvar_t *cl_sidespeed;
cvar_t *cl_yawspeed;
cvar_t *cl_pitchspeed;
cvar_t *cl_run;
cvar_t *cl_anglespeedkey;

/*
 * Moves the local angle positions
 */
static void
CL_AdjustAngles(void)
{
	float speed;
	float up, down;

	if (in_speed.state & 1)
	{
		speed = (frame_msec * 0.001f) * cl_anglespeedkey->value;
	}
	else
	{
		speed = frame_msec * 0.001f;
	}
	speed *= CL_ADSLookScale();

	if (!(in_strafe.state & 1))
	{
		cl.viewangles[YAW] -= speed * cl_yawspeed->value * CL_KeyState(&in_right);
		cl.viewangles[YAW] += speed * cl_yawspeed->value * CL_KeyState(&in_left);
	}

	if (in_klook.state & 1)
	{
		cl.viewangles[PITCH] -= speed * cl_pitchspeed->value * CL_KeyState(&in_forward);
		cl.viewangles[PITCH] += speed * cl_pitchspeed->value * CL_KeyState(&in_back);
	}

	up = CL_KeyState(&in_lookup);
	down = CL_KeyState(&in_lookdown);

	cl.viewangles[PITCH] -= speed * cl_pitchspeed->value * up;
	cl.viewangles[PITCH] += speed * cl_pitchspeed->value * down;

	// centerview progression
	if (center_progress < 1.0f && cl_centertime->value > 0)
	{
		float cur_progress =
			(float)(sys_frame_time - center_start) / cl_centertime->value;

		if (cur_progress >= 1.0f)
		{
			cur_progress = 1.0f;
		}
		else
		{
			// "Ease out" processing: f(x) = 1-(1-x)^2 , 0 <= x <= 1
			cur_progress = 1.0f - cur_progress;
			cur_progress *= cur_progress;
			cur_progress = 1.0f - cur_progress;
		}

		cl.viewangles[PITCH] -= (cur_progress - center_progress) * center_target;
		center_progress = cur_progress;
	}
}

static void
CL_GameBirdMove(usercmd_t *cmd)
{
	const ss_local_player_t *slot = SS_IsSessionActive() ? SS_GetSlot(0) : NULL;
	float look_scale = CL_ADSLookScale() * SS_ProfileLookScale(slot);
	float up = CL_KeyState(&in_gb_up);
	float down = CL_KeyState(&in_gb_down);
	float left = CL_KeyState(&in_gb_left);
	float right = CL_KeyState(&in_gb_right);
	qboolean driving_jeep = (cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_JEEP_DRIVER) != 0;
	qboolean in_tank = cl.frame.playerstate.pmove.pm_type == PM_VEHICLE && !driving_jeep;
	qboolean modifier = (in_gb_modifier.state & 1) != 0;
	qboolean pitch_held = in_tank ? modifier : (in_ads.state & 1) != 0;

	if (cl.frame.playerstate.pmove.pm_type >= PM_DEAD)
	{
		gb_crouched = false;
	}

	if (driving_jeep)
	{
		cmd->forwardmove += cl_forwardspeed->value * (up - down);
		cmd->sidemove += cl_sidespeed->value * (right - left);
	}
	else if (!modifier || in_tank)
	{
		cl.viewangles[YAW] += look_scale * (frame_msec * 0.001f) * CL_GameBirdYawSpeed() * (left - right);
		if (pitch_held)
		{
			float pitch_speed = Cvar_VariableValue("joy_pitchspeed");
			cl.viewangles[PITCH] += look_scale * (frame_msec * 0.001f) *
				pitch_speed * SS_ProfilePitchFactor(slot, pitch_speed) * (down - up);
		}
		else
		{
			cmd->forwardmove += cl_forwardspeed->value * (up - down);
		}
	}
	else if (cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_HELICOPTER_PILOT)
	{
		cmd->upmove -= cl_upspeed->value * down;
	}

	if (gb_crouched)
	{
		cmd->upmove -= cl_upspeed->value;
	}
}

const pp_ladder_aim_t *
CL_LadderAim(void)
{
	return &cl_ladder_aim;
}

/* The ladder aim of a local player: split-screen slot `local_index`, or the
 * main player for 0 and below. */
const pp_ladder_aim_t *
CL_ViewLadderAim(int local_index)
{
	const ss_local_player_t *slot;

	if ((local_index <= 0) || !SS_IsSessionActive())
	{
		return &cl_ladder_aim;
	}

	slot = SS_GetSlot(local_index);
	return slot ? &slot->ladder_aim : NULL;
}

/* Fills the ladder aim settings for one local player from their predicted
 * pmove flags and time and their last snapshot. */
void
CL_LadderAimInput(pp_ladder_aim_input_t *in, unsigned short pm_flags, int pm_time,
	const pmove_state_t *frame, float seconds, float fov_x, float fov_y, qboolean ads)
{
	memset(in, 0, sizeof(*in));
	in->on_ladder = (pm_flags & PMF_ON_LADDER) && frame && (frame->pm_type == PM_NORMAL);
	in->ladder_yaw = PM_LadderTimeToYaw(pm_time);
	in->delta_pitch = frame ? SHORT2ANGLE(frame->delta_angles[PITCH]) : 0;
	in->delta_yaw = frame ? SHORT2ANGLE(frame->delta_angles[YAW]) : 0;
	in->seconds = seconds;
	in->fov_x = fov_x;
	in->fov_y = fov_y;
	in->box = cl_ladder_aim_box ? cl_ladder_aim_box->value : 0.6f;
	in->tilt = cl_ladder_tilt ? Q_clamp(cl_ladder_tilt->value, 0.0f, 89.0f) : 60.0f;
	in->yaw_speed = cl_yawspeed->value;
	in->pitch_speed = cl_pitchspeed->value;
	in->side_speed = cl_sidespeed->value;
	in->ads = ads;
}

static void
CL_UpdateLadderAim(usercmd_t *cmd, const vec3_t devices_from)
{
	pp_ladder_aim_input_t in;

	if ((cls.state != ca_active) || (cls.key_dest != key_game))
	{
		return;
	}

	CL_LadderAimInput(&in, cl.predicted_pm_flags, cl.predicted_pm_time,
		&cl.frame.playerstate.pmove, frame_msec * 0.001f, cl.refdef.fov_x,
		cl.refdef.fov_y, CL_IsADSHeld());
	PP_LadderAimUpdate(&cl_ladder_aim, cl.viewangles, devices_from, cmd, &in);
}

static void
CL_UpdateGameBirdLevel(const vec3_t before)
{
	/* The button still enables manual pitch on the GameBird D-pad. */
	PP_UpdateADSLevel(&gb_autolevel, cl.viewangles, (in_ads.state & 1) != 0,
		cl_gamebird_autolevel && cl_gamebird_autolevel->value > 0 &&
		cls.state == ca_active && cls.key_dest == key_game &&
		cl.frame.playerstate.pmove.pm_type < PM_DEAD && !cl_ladder_aim.active,
		fabsf(cl.viewangles[PITCH] - before[PITCH]) > 0.0001f,
		SHORT2ANGLE(cl.frame.playerstate.pmove.delta_angles[PITCH]),
		frame_msec * 0.001f,
		cl_gamebird_autolevel_time ? cl_gamebird_autolevel_time->value : 0.25f);
}

/*
 * Send the intended movement message to the server
 */
static void
CL_BaseMove(usercmd_t *cmd)
{
	CL_AdjustAngles();

	memset(cmd, 0, sizeof(*cmd));

	VectorCopy(cl.viewangles, cmd->angles);

	if (in_strafe.state & 1)
	{
		cmd->sidemove += cl_sidespeed->value * CL_KeyState(&in_right);
		cmd->sidemove -= cl_sidespeed->value * CL_KeyState(&in_left);
	}

	cmd->sidemove += cl_sidespeed->value * CL_KeyState(&in_moveright);
	cmd->sidemove -= cl_sidespeed->value * CL_KeyState(&in_moveleft);

	cmd->upmove += cl_upspeed->value * CL_KeyState(&in_up);
	cmd->upmove -= cl_upspeed->value * CL_KeyState(&in_down);

	if (!(in_klook.state & 1))
	{
		cmd->forwardmove += cl_forwardspeed->value * CL_KeyState(&in_forward);
		cmd->forwardmove -= cl_forwardspeed->value * CL_KeyState(&in_back);
	}

	CL_GameBirdMove(cmd);

	/* adjust for speed key / running */
	if (!CL_WalkHeld() && ((in_speed.state & 1) ^ (cl_run->value != 0)))
	{
		cmd->forwardmove *= 2;
		cmd->sidemove *= 2;
		cmd->upmove *= 2;
	}
}

static void
CL_ClampPitch(void)
{
	float pitch;

	pitch = SHORT2ANGLE(cl.frame.playerstate.pmove.delta_angles[PITCH]);

	if (pitch > 180)
	{
		pitch -= 360;
	}

	if (cl.viewangles[PITCH] + pitch < -360)
	{
		cl.viewangles[PITCH] += 360; /* wrapped */
	}

	if (cl.viewangles[PITCH] + pitch > 360)
	{
		cl.viewangles[PITCH] -= 360; /* wrapped */
	}

	if (cl.frame.playerstate.pmove.pm_type == PM_VEHICLE &&
		!(cl.frame.playerstate.stats[STAT_LAYOUTS] & LAYOUT_JEEP_DRIVER))
	{
		cl.viewangles[PITCH] = Q_clamp(cl.viewangles[PITCH] + pitch,
			PP_TANK_PITCH_MIN, PP_TANK_PITCH_MAX) - pitch;
		return;
	}

	if (cl.viewangles[PITCH] + pitch > 89)
	{
		cl.viewangles[PITCH] = 89 - pitch;
	}

	if (cl.viewangles[PITCH] + pitch < -89)
	{
		cl.viewangles[PITCH] = -89 - pitch;
	}
}

void
IN_CenterView(void)
{
	if (cl_centertime->value <= 0)	// vanilla
	{
		cl.viewangles[PITCH] = -SHORT2ANGLE(cl.frame.playerstate.pmove.delta_angles[PITCH]);
	}
	else	// start centering the view
	{
		center_target = cl.viewangles[PITCH] - SHORT2ANGLE(cl.frame.playerstate.pmove.delta_angles[PITCH]);
		center_progress = 0.0f;
		center_start = sys_frame_time;
	}
}

/*
 * Centers the view
 */
static void
IN_ForceCenterView(void)
{
	cl.viewangles[PITCH] = 0;
}

void
CL_InitInput(void)
{
	Cmd_AddCommand("centerview", IN_CenterView);
	Cmd_AddCommand("force_centerview", IN_ForceCenterView);

	Cmd_AddCommand("+moveup", IN_UpDown);
	Cmd_AddCommand("-moveup", IN_UpUp);
	Cmd_AddCommand("+movedown", IN_DownDown);
	Cmd_AddCommand("-movedown", IN_DownUp);
	Cmd_AddCommand("+left", IN_LeftDown);
	Cmd_AddCommand("-left", IN_LeftUp);
	Cmd_AddCommand("+right", IN_RightDown);
	Cmd_AddCommand("-right", IN_RightUp);
	Cmd_AddCommand("+forward", IN_ForwardDown);
	Cmd_AddCommand("-forward", IN_ForwardUp);
	Cmd_AddCommand("+back", IN_BackDown);
	Cmd_AddCommand("-back", IN_BackUp);
	Cmd_AddCommand("+lookup", IN_LookupDown);
	Cmd_AddCommand("-lookup", IN_LookupUp);
	Cmd_AddCommand("+lookdown", IN_LookdownDown);
	Cmd_AddCommand("-lookdown", IN_LookdownUp);
	Cmd_AddCommand("+strafe", IN_StrafeDown);
	Cmd_AddCommand("-strafe", IN_StrafeUp);
	Cmd_AddCommand("+moveleft", IN_MoveleftDown);
	Cmd_AddCommand("-moveleft", IN_MoveleftUp);
	Cmd_AddCommand("+moveright", IN_MoverightDown);
	Cmd_AddCommand("-moveright", IN_MoverightUp);
	Cmd_AddCommand("+speed", IN_SpeedDown);
	Cmd_AddCommand("-speed", IN_SpeedUp);
	Cmd_AddCommand("+walk", IN_WalkDown);
	Cmd_AddCommand("-walk", IN_WalkUp);
	Cmd_AddCommand("+attack", IN_AttackDown);
	Cmd_AddCommand("-attack", IN_AttackUp);
	Cmd_AddCommand("weapprev", IN_WeapPrevDown);
	Cmd_AddCommand("weapnext", IN_WeapNextDown);
	Cmd_AddCommand("+ads", IN_ADSDown);
	Cmd_AddCommand("-ads", IN_ADSUp);
	Cmd_AddCommand("+use", IN_UseDown);
	Cmd_AddCommand("-use", IN_UseUp);
	Cmd_AddCommand("impulse", IN_Impulse);
	Cmd_AddCommand("+klook", IN_KLookDown);
	Cmd_AddCommand("-klook", IN_KLookUp);
	Cmd_AddCommand("+gb_up", IN_GameBirdUpDown);
	Cmd_AddCommand("-gb_up", IN_GameBirdUpUp);
	Cmd_AddCommand("+gb_down", IN_GameBirdDownDown);
	Cmd_AddCommand("-gb_down", IN_GameBirdDownUp);
	Cmd_AddCommand("+gb_left", IN_GameBirdLeftDown);
	Cmd_AddCommand("-gb_left", IN_GameBirdLeftUp);
	Cmd_AddCommand("+gb_right", IN_GameBirdRightDown);
	Cmd_AddCommand("-gb_right", IN_GameBirdRightUp);
	Cmd_AddCommand("+gb_modifier", IN_GameBirdModifierDown);
	Cmd_AddCommand("-gb_modifier", IN_GameBirdModifierUp);
	Cmd_AddCommand("+gb_grenade", IN_GameBirdGrenadeDown);
	Cmd_AddCommand("-gb_grenade", IN_GameBirdGrenadeUp);
	CL_MFlashTune_RegisterCommands();

	cl_nodelta = Cvar_Get("cl_nodelta", "0", 0);
	cl_centertime = Cvar_Get("cl_centertime", "180", CVAR_ARCHIVE);
	Cvar_Get("cl_aimassist", "1", CVAR_ARCHIVE);
	Cvar_Get("cl_aimassist_strength", "8", CVAR_ARCHIVE);
	Cvar_Get("cl_aimassist_speed", "30", CVAR_ARCHIVE);
	cl_zoom_sensitivity = Cvar_Get("cl_zoom_sensitivity", "1", CVAR_ARCHIVE);
	cl_scope_sensitivity = Cvar_Get("cl_scope_sensitivity", "1", CVAR_ARCHIVE);
	cl_scope_level = Cvar_Get("cl_scope_level", "1", CVAR_ARCHIVE);
	cl_scope_wheel = Cvar_Get("cl_scope_wheel", "1", CVAR_ARCHIVE);
	cl_ads_toggle = Cvar_Get("cl_ads_toggle", "1", CVAR_ARCHIVE);
	Cvar_Get("cl_scope_size", "65", CVAR_ARCHIVE); /* scope circle, % of the view's shorter side */
	cl_gamebird_autolevel = Cvar_Get("cl_gamebird_autolevel", "0", CVAR_ARCHIVE);
	cl_gamebird_autolevel_time = Cvar_Get("cl_gamebird_autolevel_time", "0.25", CVAR_ARCHIVE);
	/* Ladders: how far climbing tilts the camera (0: never) and the size of
	   the free-aim box as a fraction of the view (0: crosshair centred). */
	cl_ladder_tilt = Cvar_Get("cl_ladder_tilt", "60", CVAR_ARCHIVE);
	cl_ladder_aim_box = Cvar_Get("cl_ladder_aim_box", "0.6", CVAR_ARCHIVE);

	if (!keybindings[K_MOUSE2] || !keybindings[K_MOUSE2][0])
	{
		Key_SetBinding(K_MOUSE2, (char *)"+ads");
	}

	if (!keybindings[(int)'g'] || !keybindings[(int)'g'][0])
	{
		Key_SetBinding((int)'g', (char *)"quickgrenade");
	}

	if (!keybindings[(int)'e'] || !keybindings[(int)'e'][0])
	{
		Key_SetBinding((int)'e', (char *)"+use");
	}

	/* Saved configs unbind everything before restoring their old bindings.
	 * Upgrade the stock controller layout once, after those configs load.
	 * Archive the version so later user remaps (including unbinds) survive. */
	if (Cvar_Get("pp_controller_bindings", "0", CVAR_ARCHIVE)->value < 1)
	{
		if (!keybindings[K_TRIG_LEFT] || !keybindings[K_TRIG_LEFT][0])
		{
			Key_SetBinding(K_TRIG_LEFT, (char *)"+ads");
		}

		if (!keybindings[K_SHOULDER_RIGHT] || !keybindings[K_SHOULDER_RIGHT][0] ||
			!strcmp(keybindings[K_SHOULDER_RIGHT], "weapnext"))
		{
			Key_SetBinding(K_SHOULDER_RIGHT, (char *)"quickgrenade");
		}

		Cvar_Set("pp_controller_bindings", "1");
	}

	if (Cvar_Get("pp_controller_bindings", "0", CVAR_ARCHIVE)->value < 2)
	{
		/* The original standalone default.cfg omitted the rest of the pad.
		 * Add missing controls once, preserving every existing customization.
		 * Leave the v1 ADS/grenade keys alone so deliberate unbinds survive. */
		static const struct
		{
			int key;
			const char *command;
		} defaults[] = {
			{K_TRIG_RIGHT, "+attack"},
			{K_BTN_SOUTH, "+moveup"},
			{K_BTN_EAST, "+movedown"},
			{K_BTN_WEST, "+use"},
			{K_BTN_NORTH, "quickgrenade"},
			{K_SHOULDER_LEFT, "weapprev"},
			{K_STICK_LEFT, "+walk"},
			{K_DPAD_UP, "invuse"},
			{K_DPAD_DOWN, "inven"},
			{K_DPAD_LEFT, "weapprev"},
			{K_DPAD_RIGHT, "weapnext"},
			{K_BTN_BACK, "score"}
		};
		int i;

		for (i = 0; i < sizeof(defaults) / sizeof(defaults[0]); ++i)
		{
			int key = defaults[i].key;
			if (!keybindings[key] || !keybindings[key][0])
			{
				Key_SetBinding(key, (char *)defaults[i].command);
			}
		}
		Cvar_Set("pp_controller_bindings", "2");
	}

	if (Cvar_Get("pp_controller_bindings", "0", CVAR_ARCHIVE)->value < 3)
	{
		if (!keybindings[K_STICK_RIGHT] || !keybindings[K_STICK_RIGHT][0])
		{
			Key_SetBinding(K_STICK_RIGHT, (char *)"cyclegrenade");
		}
		if (!keybindings[(int)'h'] || !keybindings[(int)'h'][0])
		{
			Key_SetBinding((int)'h', (char *)"cyclegrenade");
		}
		Cvar_Set("pp_controller_bindings", "3");
	}
	if (Cvar_Get("pp_controller_bindings", "0", CVAR_ARCHIVE)->value < 4)
	{
		if (keybindings[K_STICK_LEFT] && !strcmp(keybindings[K_STICK_LEFT], "+speed"))
		{
			Key_SetBinding(K_STICK_LEFT, (char *)"+walk");
		}
		Cvar_Set("pp_controller_bindings", "4");
	}
}

int
CL_UserCommandMsec(void)
{
	int ms = (int)(cls.nframetime * 1000.0f);
	return ms > 250 ? 100 : ms;
}

void
CL_RefreshCmd(void)
{
	usercmd_t *cmd;
	vec3_t before_look, before_devices;
	const ss_local_player_t *primary = SS_IsSessionActive() ? SS_GetSlot(0) : NULL;
	qboolean menu_open = primary && primary->menu_open;

	CL_ADSToggleCheck();

	// CMD to fill
	cmd = &cl.cmds[cls.netchan.outgoing_sequence & (CMD_BACKUP - 1)];

	// Calculate delta
	frame_msec = sys_frame_time - old_sys_frame_time;

	// Check bounds
	if (frame_msec < 1)
	{
		return;
	}
	else if (frame_msec > 200)
	{
		frame_msec = 200;
	}

	// Add movement
	VectorCopy(cl.viewangles, before_look);
	if (menu_open)
	{
		CL_ReleasePrimaryMenuInput();
		memset(cmd, 0, sizeof(*cmd));
	}
	else
	{
		CL_BaseMove(cmd);
	}
	VectorCopy(cl.viewangles, before_devices);
	IN_Move(cmd);
	if (!menu_open)
	{
		CL_UpdateGameBirdLevel(before_look);
		PP_AimAssistADS(cl.viewangles, &cl.frame.playerstate, frame_msec * 0.001f,
			Cvar_VariableValue("cl_aimassist_strength"), Cvar_VariableValue("cl_aimassist_speed"),
			cls.state == ca_active && cls.key_dest == key_game && CL_IsADSHeld() &&
			Key_UsingGamepad() && Cvar_VariableValue("cl_aimassist") > 0);
		CL_UpdateLadderAim(cmd, before_devices);
	}

	// Clamp angels for prediction
	CL_ClampPitch();

	cmd->angles[0] = ANGLE2SHORT(cl.viewangles[0]);
	cmd->angles[1] = ANGLE2SHORT(cl.viewangles[1]);
	cmd->angles[2] = ANGLE2SHORT(cl.viewangles[2]);

	// Update time for prediction
	cmd->msec = CL_UserCommandMsec();

	// Update frame time for the next call
	old_sys_frame_time = sys_frame_time;

	// Important events are send immediately
	if ((in_attack.state & 2) || (in_use.state & 2) || (in_ads.state & 2) ||
		((in_gb_modifier.state & 2) && !CL_GameBirdUseNeedsJump(&cl.frame.playerstate)))
	{
		cls.forcePacket = true;
	}
}

void
CL_RefreshMove(void)
{
	usercmd_t *cmd;
	vec3_t before_look;

	// CMD to fill
	cmd = &cl.cmds[cls.netchan.outgoing_sequence & (CMD_BACKUP - 1)];

	// Calculate delta
	frame_msec = sys_frame_time - old_sys_frame_time;

	// Check bounds
	if (frame_msec < 1)
	{
		return;
	}
	else if (frame_msec > 200)
	{
		frame_msec = 200;
	}

	// Add movement
	VectorCopy(cl.viewangles, before_look);
	CL_BaseMove(cmd);
	IN_Move(cmd);
	CL_UpdateGameBirdLevel(before_look);
	PP_AimAssistADS(cl.viewangles, &cl.frame.playerstate, frame_msec * 0.001f,
		Cvar_VariableValue("cl_aimassist_strength"), Cvar_VariableValue("cl_aimassist_speed"),
		cls.state == ca_active && cls.key_dest == key_game && CL_IsADSHeld() &&
		Key_UsingGamepad() && Cvar_VariableValue("cl_aimassist") > 0);

	old_sys_frame_time = sys_frame_time;
}

static void
CL_FinalizeCmd(void)
{
	usercmd_t *cmd;
	const player_state_t *ps = &cl.frame.playerstate;
	int layouts = ps->stats[STAT_LAYOUTS];
	qboolean use_needs_jump = CL_GameBirdUseNeedsJump(ps);
	qboolean vehicle_exit = use_needs_jump && (in_gb_modifier.state & 1) && (in_up.state & 1);
	qboolean gamebird_flight = (layouts & LAYOUT_HELICOPTER_PILOT) &&
		Cvar_VariableValue("scr_gamebird_hud") > 0;
	qboolean gamebird_rockets = gamebird_flight && (in_gb_modifier.state & 1) &&
		(in_attack.state & 3);

	// CMD to fill
	cmd = &cl.cmds[cls.netchan.outgoing_sequence & (CMD_BACKUP - 1)];
	if (SS_IsSessionActive() && SS_GetSlot(0)->menu_open)
	{
		cmd->forwardmove = cmd->sidemove = cmd->upmove = 0;
		cmd->buttons = cmd->impulse = 0;
		return;
	}

	// Mouse button events
	cmd->buttons &= ~BUTTON_GAMEPAD;
	if (Key_UsingGamepad() && cls.key_dest == key_game &&
		Cvar_VariableValue("cl_aimassist") > 0)
	{
		cmd->buttons |= BUTTON_GAMEPAD;
	}
	if ((in_attack.state & 3) && !gamebird_rockets)
	{
		cmd->buttons |= BUTTON_ATTACK;

		if (in_attack.state & 2)
		{
			CL_FirePredict_Press();
		}
	}

	in_attack.state &= ~2;

	if ((in_use.state & 3) || vehicle_exit || (!use_needs_jump && (in_gb_modifier.state & 3)))
	{
		cmd->buttons |= BUTTON_USE;
	}

	in_use.state &= ~2;
	in_gb_modifier.state &= 1;
	in_gb_modifier.msec = 0;

	if (vehicle_exit)
	{
		cmd->upmove = Q_min(0, cmd->upmove);
	}

	if (gamebird_rockets || (!gamebird_flight && (in_ads.state & 3)))
	{
		cmd->buttons |= BUTTON_ADS;
	}

	in_ads.state &= ~2;

	// Keyboard events
	if (anykeydown && cls.key_dest == key_game)
	{
		cmd->buttons |= BUTTON_ANY;
	}

	cmd->impulse = in_impulse;
	in_impulse = 0;

	// Set light level for muzzle flash
	cmd->lightlevel = (byte)cl_lightlevel->value;
	SCR_QuartermasterInput(0, &cl.frame.playerstate, cmd);
}

void
CL_SendCmd(void)
{
	sizebuf_t buf;
	byte data[128];
	int i;
	usercmd_t *cmd, *oldcmd;
	usercmd_t nullcmd;
	int checksumIndex;

	memset(&buf, 0, sizeof(buf));

	/* save this command off for prediction */
	i = cls.netchan.outgoing_sequence & (CMD_BACKUP - 1);
	cmd = &cl.cmds[i];
	cl.cmd_time[i] = cls.realtime; /* for netgraph ping calculation */

	CL_FinalizeCmd();

	cl.cmd = *cmd;

	if ((cls.state == ca_disconnected) || (cls.state == ca_connecting))
	{
		return;
	}

	if (cls.state == ca_connected)
	{
		if (cls.netchan.message.cursize || (curtime - cls.netchan.last_sent > 1000))
		{
			Netchan_Transmit(&cls.netchan, 0, buf.data);
		}

		return;
	}

	/* send a userinfo update if needed */
	if (userinfo_modified)
	{
		CL_FixUpGender();
		userinfo_modified = false;
		MSG_WriteByte(&cls.netchan.message, clc_userinfo);
		MSG_WriteString(&cls.netchan.message, SS_PrimaryUserinfo());
	}

	SZ_Init(&buf, data, sizeof(data));

	if ((cls.realtime > abort_cinematic) && (cl.cinematictime > 0) &&
			!cl.attractloop && (cls.realtime - cl.cinematictime > 1000) &&
			(cls.key_dest == key_game))
	{
		/* skip the rest of the cinematic */
		SCR_FinishCinematic();
	}

	/* begin a client move command */
	MSG_WriteByte(&buf, clc_move);

	/* save the position for a checksum byte */
	checksumIndex = buf.cursize;
	MSG_WriteByte(&buf, 0);

	/* let the server know what the last frame we
	   got was, so the next message can be delta
	   compressed */
	if (cl_nodelta->value || !cl.frame.valid || cls.demowaiting)
	{
		MSG_WriteLong(&buf, -1); /* no compression */
	}
	else
	{
		MSG_WriteLong(&buf, cl.frame.serverframe);
	}

	/* send this and the previous cmds in the message, so
	   if the last packet was dropped, it can be recovered */
	i = (cls.netchan.outgoing_sequence - 2) & (CMD_BACKUP - 1);
	cmd = &cl.cmds[i];
	memset(&nullcmd, 0, sizeof(nullcmd));
	MSG_WriteDeltaUsercmd(&buf, &nullcmd, cmd);
	oldcmd = cmd;

	i = (cls.netchan.outgoing_sequence - 1) & (CMD_BACKUP - 1);
	cmd = &cl.cmds[i];
	MSG_WriteDeltaUsercmd(&buf, oldcmd, cmd);
	oldcmd = cmd;

	i = (cls.netchan.outgoing_sequence) & (CMD_BACKUP - 1);
	cmd = &cl.cmds[i];
	MSG_WriteDeltaUsercmd(&buf, oldcmd, cmd);

	/* calculate a checksum over the move commands */
	buf.data[checksumIndex] = COM_BlockSequenceCRCByte(
			buf.data + checksumIndex + 1, buf.cursize - checksumIndex - 1,
			cls.netchan.outgoing_sequence);

	/* deliver the message */
	Netchan_Transmit(&cls.netchan, buf.cursize, buf.data);

	/* Reinit the current cmd buffer */
	cmd = &cl.cmds[cls.netchan.outgoing_sequence & (CMD_BACKUP - 1)];
	memset(cmd, 0, sizeof(*cmd));

	SS_RunLocalClients(true);
}
