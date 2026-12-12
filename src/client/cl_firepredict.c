/*
 * Copyright (C) 2026 Plastic Platoon contributors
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
 * =======================================================================
 *
 * Shows the local player's shot when the trigger is pressed instead of when
 * the server's muzzle flash arrives, which is a round trip plus up to one
 * 100 ms server frame later. A press is shown only when the last server
 * frame says the weapon will fire (STAT_WEAPON_READY) and the muzzle flash
 * this weapon sends is already known; the server's flash for that shot is
 * then not shown again.
 *
 * The view weapon's frame animation (a pump, a drum, an SMG bolt) starts at
 * the press as well. The frames each weapon steps through after a shot are
 * learned from the server the first time it fires, played locally from the
 * press, and held on the last one until the server's own copy has gone by,
 * so the animation neither plays twice nor jumps back.
 *
 * =======================================================================
 */

#include "header/client.h"
#include "cl_splitscreen.h"

static cvar_t *cl_predict_fire;
static cvar_t *cl_predict_gun;

/* The gun frames of a shot, from the server frame that starts it to the
 * first ready one: each new frame and when it arrived, in ms from the start.
 * Times rather than frame counts, so it reads the same at any server rate. */
#define GUN_SEQ_MAX 32
#define GUN_STEP_MS 100 /* a weapon steps its frames at 10 Hz */

typedef struct
{
	int len;
	unsigned char frames[GUN_SEQ_MAX];
	short times[GUN_SEQ_MAX];
} gun_seq_t;

/* Per view weapon model; len 0 = not seen yet. */
static gun_seq_t learned_seq[MAX_MODELS];

/* A shot's frames being recorded from the server. */
static struct
{
	qboolean active;
	qboolean flash; /* the server fired in this sequence */
	int gun;
	int start_time; /* servertime of the first frame */
	gun_seq_t seq;
} rec;

/* A shot's frames being played locally. */
static struct
{
	qboolean active;
	qboolean server_started; /* the server has left ready for this shot */
	qboolean has_server_done;
	int server_done_time;    /* servertime when ready returned */
	int gun;
	int start_time;
	int idle_frame;          /* gun frame shown before the press */
	int press_sequence;
	qboolean acked;
	int ack_time;            /* servertime of the frame that acknowledged it */
	gun_seq_t seq;
} play;

static struct
{
	qboolean valid;
	qboolean ready;
	int gun;
	int serverframe;
} last;

static struct
{
	qboolean pending;   /* shot shown, server flash not seen yet */
	int press_sequence; /* outgoing command that carried the press */
	qboolean acked;
	int ack_time;       /* servertime of the frame that acknowledged it */
	int press_time;
	int weapon;         /* muzzle flash shown, one round */
	int confirm_frame;  /* server frame of the last local flash */
} fire;

/* One-round muzzle flash per view weapon model, plus one; 0 = not seen yet. */
static short learned_flash[MAX_MODELS];

static qboolean
IsWeaponFlash(int weapon)
{
	switch (weapon & ~MZ_SILENCED)
	{
		case MZ_BLASTER:
		case MZ_MACHINEGUN:
		case MZ_SMG:
		case MZ_SMG2:
		case MZ_CHAINGUN1:
		case MZ_CHAINGUN2:
		case MZ_CHAINGUN3:
		case MZ_SHOTGUN:
		case MZ_SSHOTGUN:
		case MZ_THUNDERHEAD:
		case MZ_ROCKET:
		case MZ_GRENADE:
		case MZ_HYPERBLASTER:
		case MZ_RAILGUN:
		case MZ_BFG:
		case MZ_ETF_RIFLE:
			return true;
		default:
			return false;
	}
}

/* Automatic weapons send several rounds per server frame in one flash. */
static int
OneRound(int weapon)
{
	int silenced = weapon & MZ_SILENCED;

	switch (weapon & ~MZ_SILENCED)
	{
		case MZ_SMG2:
			return MZ_SMG | silenced;
		case MZ_CHAINGUN2:
		case MZ_CHAINGUN3:
			return MZ_CHAINGUN1 | silenced;
		default:
			return weapon;
	}
}

/* The same flash minus the round already shown; -1 when nothing is left. */
static int
RoundsAfterFirst(int weapon)
{
	int silenced = weapon & MZ_SILENCED;

	switch (weapon & ~MZ_SILENCED)
	{
		case MZ_SMG2:
			return MZ_SMG | silenced;
		case MZ_CHAINGUN3:
			return MZ_CHAINGUN2 | silenced;
		case MZ_CHAINGUN2:
			return MZ_CHAINGUN1 | silenced;
		default:
			return -1;
	}
}

void
CL_FirePredict_Init(void)
{
	cl_predict_fire = Cvar_Get("cl_predict_fire", "1", CVAR_ARCHIVE);
	cl_predict_gun = Cvar_Get("cl_predict_gun", "1", CVAR_ARCHIVE);
	CL_FirePredict_Reset();
}

void
CL_FirePredict_Reset(void)
{
	memset(&fire, 0, sizeof(fire));
	memset(learned_flash, 0, sizeof(learned_flash));
	memset(learned_seq, 0, sizeof(learned_seq));
	memset(&rec, 0, sizeof(rec));
	memset(&play, 0, sizeof(play));
	memset(&last, 0, sizeof(last));
}

static qboolean
ValidGun(int gun)
{
	return gun > 0 && gun < MAX_MODELS;
}

/* Records the frames the server steps through from a shot until the weapon
 * is ready again. A missed server frame, a weapon change or an endless
 * sequence (automatic fire held down) is not learned. */
static void
LearnGunFrames(const player_state_t *ps, qboolean ready)
{
	int gun = ps->gunindex;
	qboolean consecutive = last.valid &&
		cl.frame.serverframe == last.serverframe + 1;

	if (rec.active)
	{
		int offset = cl.frame.servertime - rec.start_time;

		if (!consecutive || gun != rec.gun || offset < 0 || offset > 3000)
		{
			rec.active = false;
		}
		else if (ps->gunframe != rec.seq.frames[rec.seq.len - 1] &&
			rec.seq.len >= GUN_SEQ_MAX)
		{
			rec.active = false;
		}
		else
		{
			if (ps->gunframe != rec.seq.frames[rec.seq.len - 1])
			{
				rec.seq.frames[rec.seq.len] = (unsigned char)ps->gunframe;
				rec.seq.times[rec.seq.len++] = (short)offset;
			}

			if (ready)
			{
				if (rec.flash && rec.seq.len >= 2)
				{
					learned_seq[gun] = rec.seq;
				}

				rec.active = false;
			}
		}
	}
	else if (consecutive && last.ready && !ready && gun == last.gun && ValidGun(gun))
	{
		memset(&rec, 0, sizeof(rec));
		rec.active = true;
		rec.gun = gun;
		rec.start_time = cl.frame.servertime;
		rec.seq.frames[rec.seq.len++] = (unsigned char)ps->gunframe;
	}
}

/* Follows the server's copy of a locally played shot. */
static void
FollowGunPlay(const player_state_t *ps, qboolean ready)
{
	if (!play.active)
	{
		return;
	}

	if (ps->gunindex != play.gun || cls.realtime - play.start_time > 3000)
	{
		play.active = false;
		return;
	}

	if (!play.acked && cls.netchan.incoming_acknowledged >= play.press_sequence)
	{
		play.acked = true;
		play.ack_time = cl.frame.servertime;
	}

	if (!play.server_started)
	{
		if (play.acked && !ready)
		{
			play.server_started = true;
		}
		else if (play.acked && cl.frame.servertime > play.ack_time + 200)
		{
			/* The server never fired this press. */
			play.active = false;
		}
	}
	else if (ready && !play.has_server_done)
	{
		play.has_server_done = true;
		play.server_done_time = cl.frame.servertime;
	}
}

/* Called after every server frame: gives up on a shot the server never
 * confirmed. The pistol fires one 100 ms weapon step after the press, other
 * weapons in the step that receives it, so 200 ms past the acknowledgement
 * is enough at any server frame rate. */
void
CL_FirePredict_Frame(void)
{
	const player_state_t *ps = &cl.frame.playerstate;
	qboolean ready = ps->stats[STAT_WEAPON_READY] != 0;

	LearnGunFrames(ps, ready);
	FollowGunPlay(ps, ready);
	last.valid = true;
	last.ready = ready;
	last.gun = ps->gunindex;
	last.serverframe = cl.frame.serverframe;

	if (!fire.pending)
	{
		return;
	}

	if (!fire.acked && cls.netchan.incoming_acknowledged >= fire.press_sequence)
	{
		fire.acked = true;
		fire.ack_time = cl.frame.servertime;
	}

	if ((fire.acked && cl.frame.servertime > fire.ack_time + 200) ||
		(cls.realtime - fire.press_time > 1000))
	{
		fire.pending = false;
	}
}

void
CL_FirePredict_Press(void)
{
	const player_state_t *ps = &cl.frame.playerstate;
	int gun = ps->gunindex;

	if (!cl_predict_fire || !cl_predict_fire->value || cls.state != ca_active ||
		!cl.frame.valid || cls.key_dest != key_game || SS_IsSessionActive())
	{
		return;
	}

	/* One shot in flight at a time, and only on a frame newer than the last
	 * confirmed one, so its STAT_WEAPON_READY already counts that shot. */
	if (fire.pending || cl.frame.serverframe <= fire.confirm_frame ||
		!ps->stats[STAT_WEAPON_READY] || gun <= 0 || gun >= MAX_MODELS ||
		!learned_flash[gun])
	{
		return;
	}

	fire.pending = true;
	fire.press_sequence = cls.netchan.outgoing_sequence;
	fire.acked = false;
	fire.press_time = cls.realtime;
	fire.weapon = learned_flash[gun] - 1;
	CL_PlayMuzzleFlash(cl.playernum + 1, fire.weapon);

	if (cl_predict_gun && cl_predict_gun->value && learned_seq[gun].len)
	{
		int prev_idle = (play.active && play.gun == gun) ? play.idle_frame : ps->gunframe;

		memset(&play, 0, sizeof(play));
		play.active = true;
		play.gun = gun;
		play.start_time = cls.realtime;
		play.idle_frame = prev_idle;
		play.press_sequence = cls.netchan.outgoing_sequence;
		play.seq = learned_seq[gun];
	}
}

qboolean
CL_FirePredict_GunFrame(int gunindex, int *frame, int *oldframe, float *lerp)
{
	int elapsed, step, last_step;
	const usercmd_t *cmd;

	if (!play.active || gunindex != play.gun || !cl_predict_gun || !cl_predict_gun->value)
	{
		return false;
	}

	elapsed = cls.realtime - play.start_time;
	if (elapsed < 0)
	{
		play.active = false;
		return false;
	}

	/* The newest frame the server would be showing by now, blended in over
	 * one weapon step as the server's own frames are. */
	last_step = play.seq.len - 1;
	for (step = 0; step < last_step && play.seq.times[step + 1] <= elapsed; step++)
	{
	}

	if (step < last_step || elapsed - play.seq.times[step] < GUN_STEP_MS)
	{
		*frame = play.seq.frames[step];
		*oldframe = step ? play.seq.frames[step - 1] : play.idle_frame;
		*lerp = Q_min((float)(elapsed - play.seq.times[step]) / GUN_STEP_MS, 1.0f);
		return true;
	}

	/* Played out. Fire still held: the server is cycling the weapon and its
	 * frames are the right ones. Otherwise hold the last frame until the
	 * server's copy has finished and one more frame (the lerp source) has
	 * arrived. */
	cmd = &cl.cmds[(cls.netchan.outgoing_sequence - 1) & (CMD_BACKUP - 1)];
	if ((cmd->buttons & BUTTON_ATTACK) ||
		(play.has_server_done && cl.frame.servertime >= play.server_done_time + GUN_STEP_MS))
	{
		play.active = false;
		return false;
	}

	*frame = *oldframe = play.seq.frames[play.seq.len - 1];
	*lerp = 1.0f;
	return true;
}

int
CL_FirePredict_Confirm(int entnum, int weapon)
{
	int gun = cl.frame.playerstate.gunindex;
	qboolean was_pending = fire.pending;

	if (entnum != cl.playernum + 1 || SS_IsSessionActive() || !IsWeaponFlash(weapon))
	{
		return weapon;
	}

	if (gun > 0 && gun < MAX_MODELS)
	{
		learned_flash[gun] = (short)(OneRound(weapon) + 1);
	}

	if (rec.active && rec.gun == gun)
	{
		rec.flash = true;
	}

	fire.pending = false;
	fire.confirm_frame = cl.frame.serverframe;

	if (!was_pending || OneRound(weapon) != fire.weapon)
	{
		return weapon;
	}

	return RoundsAfterFirst(weapon);
}
