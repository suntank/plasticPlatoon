/* Authoritative target filtering and real weapon-angle correction. */
#include "../../src/game/player/aim_assist.c"
#include <assert.h>

game_import_t gi;
game_export_t globals;
game_locals_t game;
level_locals_t level;
edict_t *g_edicts;
cvar_t *deathmatch, *dmflags;

static edict_t entities[12];
static gclient_t clients[2];
static cvar_t dm, dm_options, vars[8];
static int var_count, blocked, trace_calls;
static edict_t *trace_target;

void Com_Printf(const char *format, ...)
{
	(void)format;
}

qboolean DM_IsTeamMatch(void)
{
	return false;
}

static cvar_t *cvar(const char *name, const char *value, int flags)
{
	cvar_t *var = &vars[var_count++];
	assert(var_count < 8);
	var->value = strtof(value, NULL);
	return var;
}

static trace_t trace_world(vec3_t start, vec3_t mins, vec3_t maxs,
	vec3_t end, edict_t *pass, int mask)
{
	trace_t result = {0};
	assert(pass == &entities[1] && mask == MASK_SHOT);
	++trace_calls;
	result.fraction = blocked == 1 || (blocked == 2 && end[2] < 15) ? 0.25f : 1;
	result.ent = result.fraction < 1 ? &entities[0] : trace_target;
	return result;
}

static void enemy(int index, float x, float y)
{
	edict_t *ent = &entities[index];
	memset(ent, 0, sizeof(*ent));
	ent->inuse = true;
	ent->svflags = SVF_MONSTER;
	ent->health = 100;
	ent->takedamage = DAMAGE_AIM;
	VectorSet(ent->mins, -16, -16, -24);
	VectorSet(ent->maxs, 16, 16, 32);
	VectorSet(ent->s.origin, x, y, 0);
}

static void ant(int index, float x, float y)
{
	enemy(index, x, y);
	/* Match the actual ant collision bounds, whose 60% body point is z=0. */
	VectorSet(entities[index].mins, -24, -24, -24);
	VectorSet(entities[index].maxs, 24, 24, 16);
}

static void reset(void)
{
	memset(entities, 0, sizeof(entities));
	memset(clients, 0, sizeof(clients));
	memset(&level, 0, sizeof(level));
	memset(&dm, 0, sizeof(dm));
	memset(&dm_options, 0, sizeof(dm_options));
	g_edicts = entities;
	globals.num_edicts = 6;
	game.maxclients = 2;
	deathmatch = &dm;
	dmflags = &dm_options;
	gi.cvar = cvar;
	gi.trace = trace_world;
	entities[1].client = &clients[0];
	entities[1].inuse = true;
	entities[1].health = 100;
	entities[1].viewheight = 22;
	clients[0].ps.pmove.pm_type = PM_NORMAL;
	blocked = trace_calls = 0;
	trace_target = NULL;
	PP_AimAssist_ResetClient(&entities[1]);
	if (assist_enabled)
	{
		assist_enabled->value = 1;
		assist_range->value = 1024;
		assist_ads_cone->value = 8;
		assist_hip_cone->value = 6;
	}
}

static void update(int buttons, int msec)
{
	usercmd_t cmd = {0};
	cmd.buttons = buttons;
	cmd.msec = msec;
	PP_AimAssist_Update(&entities[1], &cmd);
}

static qboolean targeted(void)
{
	return (clients[0].ps.stats[STAT_AIMASSIST_FLAGS] & AIMASSIST_TARGET) != 0;
}

static void test_controller_and_real_shot(void)
{
	vec3_t saved, before;
	reset();
	enemy(2, 512, 32);
	update(0, 16);
	assert(!clients[0].ps.stats[STAT_AIMASSIST_FLAGS] && trace_calls == 0);
	VectorCopy(clients[0].v_angle, before);
	update(BUTTON_GAMEPAD, 16);
	assert(targeted() && clients[0].ps.stats[STAT_AIMASSIST_YAW] > 300);
	assert(clients[0].ps.stats[STAT_AIMASSIST_HIP_YAW] > 0);
	assert(clients[0].ps.stats[STAT_AIMASSIST_HIP_YAW] < clients[0].ps.stats[STAT_AIMASSIST_YAW]);
	assert(VectorCompare(before, clients[0].v_angle));
	assert(PP_AimAssist_BeginShot(&entities[1], saved));
	assert(clients[0].v_angle[YAW] > 0 && clients[0].v_angle[YAW] < 1);
	assert(clients[0].ps.viewangles[YAW] == 0); /* The hip camera stays still. */
	PP_AimAssist_EndShot(&entities[1], saved);
	assert(VectorCompare(before, clients[0].v_angle));
	update(BUTTON_GAMEPAD | BUTTON_ADS, 16);
	assert(targeted() && clients[0].ps.stats[STAT_AIMASSIST_YAW] > 0);
	assert(clients[0].ps.stats[STAT_AIMASSIST_HIP_YAW] == 0);
	assert(!PP_AimAssist_BeginShot(&entities[1], saved)); /* No doubled ADS aim. */
	update(0, 16);
	assert(!clients[0].ps.stats[STAT_AIMASSIST_FLAGS]);
	assert(!PP_AimAssist_BeginShot(&entities[1], saved));
}

static void test_filtering(void)
{
	reset(); enemy(2, 512, 20);
	entities[2].health = 0; update(BUTTON_GAMEPAD, 100); assert(!targeted());
	enemy(2, 512, 20); entities[2].deadflag = DEAD_DEAD; update(BUTTON_GAMEPAD, 100); assert(!targeted());
	enemy(2, 512, 20); entities[2].monsterinfo.aiflags |= AI_GOOD_GUY; update(BUTTON_GAMEPAD, 100); assert(!targeted());
	enemy(2, 512, 20); entities[2].svflags |= SVF_NOCLIENT; update(BUTTON_GAMEPAD, 100); assert(!targeted());
	enemy(2, 512, 20); entities[2].svflags |= SVF_DEADMONSTER; update(BUTTON_GAMEPAD, 100); assert(!targeted());
	enemy(2, 512, 20); entities[2].takedamage = DAMAGE_NO; update(BUTTON_GAMEPAD, 100); assert(!targeted());
	enemy(2, 512, 20); entities[2].client = &clients[1]; update(BUTTON_GAMEPAD, 100); assert(!targeted());
	enemy(2, 2048, 0); update(BUTTON_GAMEPAD, 100); assert(!targeted());
	enemy(2, 512, 100); update(BUTTON_GAMEPAD, 100); assert(!targeted());
	enemy(2, 512, 20); blocked = 1; update(BUTTON_GAMEPAD, 100); assert(!targeted());
	blocked = 2; update(BUTTON_GAMEPAD, 100); assert(!targeted()); /* Head visible, chest behind cover. */
	blocked = 0; dm.value = 1; update(BUTTON_GAMEPAD, 100); assert(!targeted());
	dm.value = 0; clients[0].showhelp = true; update(BUTTON_GAMEPAD, 100); assert(!targeted());
	clients[0].showhelp = false; entities[1].health = 0; update(BUTTON_GAMEPAD, 100); assert(!targeted());
	entities[1].health = 100; assist_enabled->value = 0; update(BUTTON_GAMEPAD, 100); assert(!targeted());
}

static void test_multiplayer(void)
{
	int mode;
	for (mode = 0; mode < 2; ++mode)
	{
		vec3_t saved;
		int buttons = BUTTON_GAMEPAD | (mode ? BUTTON_ADS : 0);
		reset();
		enemy(2, 512, 24);
		entities[2].client = &clients[1];
		entities[2].solid = SOLID_BBOX;
		entities[2].svflags = 0;
		strcpy(clients[0].pers.userinfo, "\\skin\\male/blue");
		strcpy(clients[1].pers.userinfo, "\\skin\\male/blue");

		update(buttons, 100);
		assert(!targeted()); /* Co-op players are allies even with team flags off. */
		dm.value = 1;
		update(buttons & ~BUTTON_GAMEPAD, 100);
		assert(!targeted());
		update(buttons, 100);
		assert(targeted() && clients[0].ps.stats[STAT_AIMASSIST_YAW] > 0);
		if (mode)
		{
			assert(!PP_AimAssist_BeginShot(&entities[1], saved));
		}
		else
		{
			assert(PP_AimAssist_BeginShot(&entities[1], saved));
			assert(clients[0].v_angle[YAW] > 0 && clients[0].ps.viewangles[YAW] == 0);
			PP_AimAssist_EndShot(&entities[1], saved);
		}

		dm_options.value = DF_SKINTEAMS;
		update(buttons, 16);
		assert(!targeted() && !clients[0].ps.stats[STAT_AIMASSIST_HIP_YAW]);
		strcpy(clients[1].pers.userinfo, "\\skin\\male/red");
		update(buttons, 100);
		assert(targeted());
		dm_options.value = DF_MODELTEAMS;
		update(buttons, 16);
		assert(!targeted() && !clients[0].ps.stats[STAT_AIMASSIST_HIP_YAW]);
		strcpy(clients[1].pers.userinfo, "\\skin\\female/red");
		update(buttons, 100);
		assert(targeted());

		clients[1].resp.spectator = true;
		update(buttons, 16);
		assert(!targeted());
		clients[1].resp.spectator = false;
		entities[2].health = 0;
		update(buttons, 16);
		assert(!targeted());
		entities[2].health = 100;
		blocked = 1;
		update(buttons, 16);
		assert(!targeted());
		blocked = 0;
		assist_enabled->value = 0;
		update(buttons, 100);
		assert(!targeted());
	}
}

static void test_multiplayer_hip_fire(void)
{
	vec3_t saved;
	const int hip_fire = BUTTON_GAMEPAD | BUTTON_ATTACK;
	const float pitch = atan2f(22.0f - 9.6f, hypotf(100, 3)) * (180.0f / M_PI);
	reset();
	dm.value = 1;
	enemy(2, 100, 3);
	entities[2].client = &clients[1];
	entities[2].solid = SOLID_BBOX;
	entities[2].svflags = 0;

	/* Opponents at eye level can put their chest just below the hip cone. */
	assert(pitch > 6.0f);
	update(hip_fire, 1);
	assert(targeted());
	assert(PP_AimAssist_BeginShot(&entities[1], saved));
	assert(fabsf(clients[0].v_angle[PITCH] - pitch) < 0.01f);
	assert(fabsf(clients[0].v_angle[PITCH] - clients[0].ps.stats[STAT_AIMASSIST_HIP_PITCH] * 0.01f) < 0.01f);
	PP_AimAssist_EndShot(&entities[1], saved);
	assert(clients[0].v_angle[PITCH] == 0 && clients[0].ps.viewangles[PITCH] == 0);

	/* Pistol fire can reach its shot frame after the trigger is released. */
	VectorSet(entities[2].s.origin, 512, 40, 0);
	clients[0].weaponstate = WEAPON_FIRING;
	update(BUTTON_GAMEPAD, 1);
	assert(targeted());
	assert(clients[0].ps.stats[STAT_AIMASSIST_HIP_YAW] == clients[0].ps.stats[STAT_AIMASSIST_YAW]);
	assert(PP_AimAssist_BeginShot(&entities[1], saved));
	assert(fabsf(clients[0].v_angle[YAW] - atan2f(40, 512) * (180.0f / M_PI)) < 0.01f);
	PP_AimAssist_EndShot(&entities[1], saved);

	VectorSet(entities[2].s.origin, 100, 25, 0);
	update(hip_fire, 1);
	assert(!targeted() && clients[0].ps.stats[STAT_AIMASSIST_HIP_YAW] == 0);
	VectorSet(entities[2].s.origin, 100, 3, 0);
	blocked = 1;
	update(hip_fire, 1);
	assert(!targeted() && clients[0].ps.stats[STAT_AIMASSIST_HIP_PITCH] == 0);
}

static void test_deathmatch_players(void)
{
	reset();
	dm.value = 1;
	enemy(2, 256, 12);
	entities[2].client = &clients[1];
	entities[2].solid = SOLID_BBOX;
	entities[2].svflags = 0;
	Info_SetValueForKey(clients[0].pers.userinfo, "skin", "soldier/green");
	Info_SetValueForKey(clients[1].pers.userinfo, "skin", "soldier/green");
	update(0, 100);
	assert(!targeted());
	update(BUTTON_GAMEPAD, 100);
	assert(targeted() && clients[0].ps.stats[STAT_AIMASSIST_HIP_YAW] > 0);
	dm_options.value = DF_SKINTEAMS;
	update(BUTTON_GAMEPAD, 100);
	assert(!targeted());
	Info_SetValueForKey(clients[1].pers.userinfo, "skin", "soldier/tan");
	update(BUTTON_GAMEPAD | BUTTON_ADS, 100);
	assert(targeted() && clients[0].ps.stats[STAT_AIMASSIST_YAW] > 0);
	assert(!clients[0].ps.stats[STAT_AIMASSIST_HIP_YAW]);
	dm_options.value = DF_MODELTEAMS;
	update(BUTTON_GAMEPAD | BUTTON_ADS, 100);
	assert(!targeted());
	dm_options.value = DF_SKINTEAMS;
	blocked = 1;
	update(BUTTON_GAMEPAD, 100);
	assert(!targeted());
	blocked = 0;
	clients[1].resp.spectator = true;
	update(BUTTON_GAMEPAD, 100);
	assert(!targeted());
	clients[1].resp.spectator = false;
	entities[2].health = 0;
	update(BUTTON_GAMEPAD, 100);
	assert(!targeted());
}

static void test_chest_target_for_both_modes(void)
{
	/* This fixture's chest is z=9.6; its higher/head sample was z=20.8.
	 * Starting directly on that higher point must still settle on the chest. */
	const float chest_pitch = atan2f(22.0f - 9.6f, 512.0f) * (180.0f / M_PI);
	const float head_pitch = atan2f(22.0f - 20.8f, 512.0f) * (180.0f / M_PI);
	int hip_pitch = 0, mode;
	for (mode = 0; mode < 2; ++mode)
	{
		vec3_t saved;
		int buttons = BUTTON_GAMEPAD | (mode ? BUTTON_ADS : 0);
		reset();
		enemy(2, 512, 0);
		clients[0].v_angle[PITCH] = head_pitch;
		update(buttons, 100);
		assert(targeted());
		assert(fabsf(head_pitch + clients[0].ps.stats[STAT_AIMASSIST_PITCH] * 0.01f - chest_pitch) < 0.01f);
		assert(clients[0].ps.stats[STAT_AIMASSIST_PITCH] > 100);
		if (!mode)
		{
			hip_pitch = clients[0].ps.stats[STAT_AIMASSIST_PITCH];
			assert(PP_AimAssist_BeginShot(&entities[1], saved));
			assert(fabsf(clients[0].v_angle[PITCH] - chest_pitch) < 0.01f);
			PP_AimAssist_EndShot(&entities[1], saved);
		}
		else
		{
			assert(clients[0].ps.stats[STAT_AIMASSIST_PITCH] == hip_pitch);
		}

		/* A visible head above cover is insufficient for either mode. */
		blocked = 2;
		update(buttons, 100);
		assert(!targeted());
		blocked = 0;
		update(buttons, 100);
		assert(targeted());
	}
}

static void test_stability_and_time(void)
{
	float one_step;
	reset(); enemy(2, 512, 32);
	update(BUTTON_GAMEPAD, 100);
	one_step = aim_states[0].hip_yaw;
	reset(); enemy(2, 512, 32);
	update(BUTTON_GAMEPAD, 50); update(BUTTON_GAMEPAD, 50);
	assert(fabsf(aim_states[0].hip_yaw - one_step) < 0.0001f);
	enemy(3, 512, 8);
	update(BUTTON_GAMEPAD, 16);
	assert(aim_states[0].target == 2); /* New closer-to-center enemy cannot steal a lock. */
	entities[2].health = 0;
	update(BUTTON_GAMEPAD, 16);
	assert(aim_states[0].target == 3);
	clients[0].v_angle[YAW] = 90;
	update(BUTTON_GAMEPAD, 100);
	assert(!targeted() && aim_states[0].hip_yaw == 0);
	PP_AimAssist_ResetClient(&entities[1]);
	assert(aim_states[0].target == 0 && !aim_states[0].active);
}

static void test_nearby_body_aim(void)
{
	const float distances[] = {40, 64, 150};
	int mode, sample;
	for (mode = 0; mode < 2; ++mode)
	{
		int buttons = BUTTON_GAMEPAD | (mode ? BUTTON_ADS : 0);
		for (sample = 0; sample < 3; ++sample)
		{
			float expected = atan2f(22, distances[sample]) * (180.0f / M_PI);
			vec3_t saved;
			int frame;
			reset();
			ant(2, distances[sample], 0);
			update(buttons, 100);
			assert(targeted());
			assert(clients[0].ps.stats[STAT_AIMASSIST_FLAGS] & AIMASSIST_CLOSE_TARGET);
			assert(fabsf(clients[0].ps.stats[STAT_AIMASSIST_PITCH] * 0.01f - expected) < 0.01f);
			assert(clients[0].ps.stats[STAT_AIMASSIST_YAW] == 0);
			assert(clients[0].v_angle[PITCH] == 0);
			if (mode)
			{
				assert(clients[0].ps.stats[STAT_AIMASSIST_HIP_PITCH] == 0);
				assert(!PP_AimAssist_BeginShot(&entities[1], saved));
			}
			else
			{
				/* The actual hip shot must eventually reach the ant's body too. */
				for (frame = 0; frame < 12; ++frame) update(buttons, 100);
				assert(PP_AimAssist_BeginShot(&entities[1], saved));
				assert(fabsf(clients[0].v_angle[PITCH] - expected) < 0.01f);
				PP_AimAssist_EndShot(&entities[1], saved);
			}
		}
	}
}

static void test_nearby_priority(void)
{
	int mode;
	for (mode = 0; mode < 2; ++mode)
	{
		int buttons = BUTTON_GAMEPAD | (mode ? BUTTON_ADS : 0);
		reset();
		enemy(2, 768, 0);
		enemy(3, 256, 20);
		update(buttons, 100);
		assert(aim_states[0].target == 3); /* A nearby enemy can beat exact alignment. */

		reset();
		enemy(2, 768, 0);
		update(buttons, 100);
		assert(aim_states[0].target == 2);
		ant(3, 64, 0);
		update(buttons, 100);
		assert(aim_states[0].target == 3); /* A close ant can replace a distant lock. */
		assert(clients[0].ps.stats[STAT_AIMASSIST_PITCH] > 1800);
		assert(clients[0].ps.stats[STAT_AIMASSIST_FLAGS] & AIMASSIST_CLOSE_TARGET);
		entities[3].health = 0;
		update(buttons, 100);
		assert(aim_states[0].target == 2);
		assert(!(clients[0].ps.stats[STAT_AIMASSIST_FLAGS] & AIMASSIST_CLOSE_TARGET));
	}
}

static void test_nearby_limits(void)
{
	int buttons = BUTTON_GAMEPAD | BUTTON_ADS;
	reset(); ant(2, 64, 32); update(buttons, 100); assert(!targeted()); /* Off to the side. */
	reset(); ant(2, -64, 0); update(buttons, 100); assert(!targeted()); /* Behind the player. */
	reset(); ant(2, 193, 0); entities[2].s.origin[2] = -30;
	update(buttons, 100); assert(!targeted()); /* Outside close reach and normal cone. */
	reset(); ant(2, 64, 0); entities[2].s.origin[2] = 50;
	update(buttons, 100); assert(!targeted()); /* No extra upward acquisition. */
	reset(); enemy(2, 64, 0); update(buttons, 100); assert(!targeted()); /* Tall target. */
	reset(); ant(2, 40, 0); entities[2].s.origin[2] = -40;
	update(buttons, 100); assert(!targeted()); /* Beyond the downward angle limit. */
	reset(); ant(2, 64, 0); blocked = 1; update(buttons, 100); assert(!targeted());
	reset(); ant(2, 64, 0); entities[2].monsterinfo.aiflags |= AI_GOOD_GUY;
	update(buttons, 100); assert(!targeted());

	reset(); ant(2, 64, 0); assist_range->value = 64;
	update(buttons, 100); assert(!targeted()); /* Actual eye/body distance still obeys range. */
	ant(2, 60, 0); update(buttons, 100); assert(targeted());

	/* Setting either mode's cone to zero disables both acquisition and retention. */
	for (int mode = 0; mode < 2; ++mode)
	{
		buttons = BUTTON_GAMEPAD | (mode ? BUTTON_ADS : 0);
		reset(); ant(2, 64, 0); update(buttons, 100); assert(targeted());
		(mode ? assist_ads_cone : assist_hip_cone)->value = 0;
		update(buttons, 100); assert(!targeted());
		update(buttons, 100); assert(!targeted());
	}
}

static void test_dm_cvar_and_frame_msec_cap(void)
{
	float after_two;

	reset();
	dm.value = 1;
	enemy(2, 256, 12);
	entities[2].client = &clients[1];
	entities[2].solid = SOLID_BBOX;
	entities[2].svflags = 0;
	update(BUTTON_GAMEPAD, 100);
	assert(targeted());
	assist_dm->value = 0;
	update(BUTTON_GAMEPAD, 100);
	assert(!targeted());
	assist_dm->value = 1;

	reset();
	enemy(2, 512, 32);
	assist_hip_speed->value = 10;
	level.framenum = 10;
	update(BUTTON_GAMEPAD, 100);
	update(BUTTON_GAMEPAD, 100);
	after_two = aim_states[0].hip_yaw;
	update(BUTTON_GAMEPAD, 100); /* 3rd cmd in same frame exceeds 200ms cap */
	assert(fabsf(aim_states[0].hip_yaw - after_two) < 0.0001f);
	level.framenum = 11;
	update(BUTTON_GAMEPAD, 100);
	assert(aim_states[0].hip_yaw > after_two);
	assist_hip_speed->value = 40;
}

int main(void)
{
	test_controller_and_real_shot();
	test_chest_target_for_both_modes();
	test_filtering();
	test_deathmatch_players();
	test_multiplayer();
	test_multiplayer_hip_fire();
	test_stability_and_time();
	test_nearby_body_aim();
	test_nearby_priority();
	test_nearby_limits();
	test_dm_cvar_and_frame_msec_cap();
	puts("Server aim assist: multiplayer teams, controller gating, hostility/LOS, body aim, shot alignment, hysteresis and timing passed");
	return 0;
}
