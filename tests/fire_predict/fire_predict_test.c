/* Rules for showing the local player's shot at the trigger press
 * (src/client/cl_firepredict.c). */
#include "../../src/client/cl_firepredict.c"
#include <assert.h>

client_state_t cl;
client_static_t cls;
static cvar_t predict_cvar = {.value = 1};
static void FrameAt(qboolean ready, int gunframe);
static int frame_msec = 100;
static int played, played_weapon;

static cvar_t gun_cvar = {.value = 1};

cvar_t *Cvar_Get(const char *name, const char *value, int flags)
{
	(void)value; (void)flags;
	return strcmp(name, "cl_predict_gun") ? &predict_cvar : &gun_cvar;
}

qboolean SS_IsSessionActive(void) { return false; }

void CL_PlayMuzzleFlash(int entnum, int weapon)
{
	assert(entnum == cl.playernum + 1);
	played++;
	played_weapon = weapon;
}

/* A server frame arrives; the server has seen every command sent so far. */
static void
Frame(qboolean ready)
{
	FrameAt(ready, cl.frame.playerstate.gunframe);
}

static void
FrameSkip(qboolean ready, int gunframe)
{
	cl.frame.serverframe++;
	FrameAt(ready, gunframe);
}

static void
FrameAt(qboolean ready, int gunframe)
{
	cl.frame.playerstate.gunframe = gunframe;
	cl.frame.serverframe++;
	cl.frame.servertime = cl.frame.serverframe * frame_msec;
	cl.frame.playerstate.stats[STAT_WEAPON_READY] = ready;
	cls.netchan.incoming_acknowledged = cls.netchan.outgoing_sequence;
	cls.realtime += frame_msec;
	CL_FirePredict_Frame();
}

static void
Press(void)
{
	CL_FirePredict_Press();
	cls.netchan.outgoing_sequence++;
}

int
main(void)
{
	const int local = 1, other = 2;

	cls.state = ca_active;
	cls.key_dest = key_game;
	cl.frame.valid = true;
	cl.playernum = 0;
	cl.frame.playerstate.gunindex = 7;
	CL_FirePredict_Init();

	/* Nothing is shown before this weapon's flash has been seen once. */
	Frame(true);
	Press();
	assert(played == 0);
	assert(CL_FirePredict_Confirm(local, MZ_MACHINEGUN) == MZ_MACHINEGUN);

	/* Ready on a newer frame: shown at the press, the server's copy is not. */
	Frame(true);
	Press();
	assert(played == 1 && played_weapon == MZ_MACHINEGUN);
	Press(); /* a second press while the first is in flight */
	assert(played == 1);
	Frame(false);
	assert(CL_FirePredict_Confirm(local, MZ_MACHINEGUN) == -1);
	Press(); /* the confirming frame itself predates the shot */
	assert(played == 1);
	Frame(false); /* weapon still cycling */
	Press();
	assert(played == 1);
	puts("Press shown once, server flash skipped, weapon cycle respected");

	/* Other players' flashes pass through untouched. */
	assert(CL_FirePredict_Confirm(other, MZ_ROCKET) == MZ_ROCKET);
	assert(CL_FirePredict_Confirm(local, MZ_LOGIN) == MZ_LOGIN);

	/* Automatic fire: one round shown at the press, the rest by the server. */
	cl.frame.playerstate.gunindex = 9;
	assert(CL_FirePredict_Confirm(local, MZ_SMG2) == MZ_SMG2);
	Frame(true);
	Press();
	assert(played == 2 && played_weapon == MZ_SMG);
	Frame(false);
	assert(CL_FirePredict_Confirm(local, MZ_SMG2) == MZ_SMG);
	cl.frame.playerstate.gunindex = 11;
	assert(CL_FirePredict_Confirm(local, MZ_CHAINGUN3) == MZ_CHAINGUN3);
	Frame(true);
	Press();
	assert(played == 3 && played_weapon == MZ_CHAINGUN1);
	Frame(false);
	assert(CL_FirePredict_Confirm(local, MZ_CHAINGUN3) == MZ_CHAINGUN2);
	puts("Automatic weapons show one round early and the rest on time");

	/* A shot the server never fired is given up after two frames. */
	cl.frame.playerstate.gunindex = 7;
	Frame(true);
	Press();
	assert(played == 4);
	Frame(true);
	Frame(true);
	Frame(true);
	Frame(true);
	assert(CL_FirePredict_Confirm(local, MZ_MACHINEGUN) == MZ_MACHINEGUN);
	puts("Unconfirmed shots expire");

	/* Turned off, and after a reset (new map), nothing is predicted. */
	predict_cvar.value = 0;
	Frame(true);
	Press();
	assert(played == 4);
	predict_cvar.value = 1;
	CL_FirePredict_Reset();
	Frame(true);
	Press();
	assert(played == 4);
	puts("cl_predict_fire 0 and a reset stop prediction");

	{
		const int shotgun = 20;
		int frame, oldframe, last_step = -1;
		float lerp;

		cl.frame.playerstate.gunindex = shotgun;
		/* Learn the flash and the frames: 8, 9, 10, then ready on 11. */
		FrameAt(true, 12);
		Press();
		assert(!CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));
		cls.netchan.outgoing_sequence++;
		FrameAt(false, 8);
		assert(CL_FirePredict_Confirm(local, MZ_SHOTGUN) == MZ_SHOTGUN);
		FrameAt(false, 9);
		FrameAt(false, 10);
		FrameAt(true, 11);
		assert(learned_seq[shotgun].len == 4);
		puts("A shot's gun frames are learned from the server");

		/* Played from the press, lerped like the server's frames. */
		FrameAt(true, 12);
		FrameAt(true, 12);
		Press();
		assert(played == 5);
		assert(CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));
		assert(frame == 8 && oldframe == 12 && lerp == 0.0f);
		cls.realtime += 50;
		assert(CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));
		assert(frame == 8 && oldframe == 12 && lerp == 0.5f);
		cls.realtime -= 50;
		/* The server plays its copy a round trip later; the local frames
		 * only move forward and hold the last one until it is done. */
		{
			static const int server[] = {8, 9, 10, 11};
			int n;

			for (n = 0; n < 4; n++)
			{
				FrameAt(n == 3, server[n]);
				if (n == 0)
				{
					assert(CL_FirePredict_Confirm(local, MZ_SHOTGUN) == -1);
				}
				assert(CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));
				assert(frame >= last_step);
				last_step = frame;
			}
		}
		assert(frame == 11 && oldframe == 11);
		FrameAt(true, 12);
		assert(!CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));
		puts("Gun frames play from the press, never twice, never backwards");

		/* A press the server never fires stops the local frames. */
		FrameAt(true, 12);
		Press();
		assert(CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));
		FrameAt(true, 12);
		FrameAt(true, 12);
		FrameAt(true, 12);
		FrameAt(true, 12);
		assert(!CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));
		puts("Unfired presses stop the gun frames");

		/* Fire held when the frames run out: the server's cycle takes over. */
		FrameAt(true, 12);
		FrameAt(true, 12);
		Press();
		cls.realtime += 400;
		assert(CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp) && frame == 11);
		cl.cmds[(cls.netchan.outgoing_sequence - 1) & (CMD_BACKUP - 1)].buttons = BUTTON_ATTACK;
		assert(!CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));
		cl.cmds[(cls.netchan.outgoing_sequence - 1) & (CMD_BACKUP - 1)].buttons = 0;
		FrameAt(false, 8);
		assert(CL_FirePredict_Confirm(local, MZ_SHOTGUN) == -1);
		FrameAt(false, 9);
		FrameAt(false, 10);
		FrameAt(true, 11);
		FrameAt(true, 12);

		/* A weapon change stops it; so does cl_predict_gun 0. */
		FrameAt(true, 12);
		Press();
		assert(CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));
		cl.frame.playerstate.gunindex = 7;
		FrameAt(false, 0);
		assert(!CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));
		cl.frame.playerstate.gunindex = shotgun;
		FrameAt(true, 12);
		FrameAt(true, 12);
		gun_cvar.value = 0;
		Press();
		assert(!CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));
		gun_cvar.value = 1;
		puts("Weapon changes and cl_predict_gun 0 stop the gun frames");

		/* A dropped server frame mid-shot is not learned. */
		CL_FirePredict_Reset();
		assert(CL_FirePredict_Confirm(local, MZ_SHOTGUN) == MZ_SHOTGUN);
		FrameAt(true, 12);
		FrameAt(false, 8);
		assert(CL_FirePredict_Confirm(local, MZ_SHOTGUN) == MZ_SHOTGUN);
		FrameSkip(false, 10);
		FrameAt(true, 11);
		assert(learned_seq[shotgun].len == 0);
		puts("Sequences with a missing server frame are not learned");

		/* At 40 Hz the weapon still steps every 100 ms: four server frames
		 * per gun frame, learned and played with the same timing. */
		frame_msec = 25;
		{
			static const int steps[] = {8, 9, 10, 11};
			int n, k;

			FrameAt(true, 12);
			for (n = 0; n < 4; n++)
			{
				for (k = 0; k < 4; k++)
				{
					FrameAt(n == 3, steps[n]);
					if (n == 0 && k == 0)
					{
						CL_FirePredict_Confirm(local, MZ_SHOTGUN);
					}
				}
			}
			assert(learned_seq[shotgun].len == 4);
			assert(learned_seq[shotgun].times[1] == 100 && learned_seq[shotgun].times[3] == 300);
			FrameAt(true, 12);
			FrameAt(true, 12);
			Press();
			cls.realtime += 150;
			assert(CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));
			assert(frame == 9 && oldframe == 8 && lerp == 0.5f);
		}
		puts("At 40 Hz the frames are learned and played at the weapon's own pace");

		/* Ready returned at 40 Hz holds prediction until server_done_time + GUN_STEP_MS,
		 * and negative servertime offsets do not corrupt learned sequences. */
		{
			int prev_idle;

			assert(CL_FirePredict_Confirm(local, MZ_SHOTGUN) == -1);
			play.active = false;
			FrameAt(true, 12);
			Press();
			cls.realtime += 50;
			prev_idle = play.idle_frame;
			Press(); /* active re-fire keeps idle_frame */
			assert(play.active && play.idle_frame == prev_idle);
			FrameAt(false, 8);
			FrameAt(true, 12); /* ready returns at servertime T */
			cls.realtime += 500;
			FrameAt(true, 12); /* +25ms: still within GUN_STEP_MS */
			FrameAt(true, 12); /* +50ms */
			FrameAt(true, 12); /* +75ms */
			assert(CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));
			FrameAt(true, 12); /* +100ms >= server_done_time + GUN_STEP_MS: released */
			assert(!CL_FirePredict_GunFrame(shotgun, &frame, &oldframe, &lerp));

			/* Negative servertime delta drops active recording safely. */
			FrameAt(false, 8);
			cl.frame.servertime -= 200;
			cl.frame.serverframe++;
			CL_FirePredict_Frame();
			assert(!rec.active);
		}
	}
	return 0;
}
