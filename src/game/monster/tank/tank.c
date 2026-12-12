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
 * Tank and Tank Commander.
 *
 * =======================================================================
 */

#include "../../header/local.h"
#include "tank.h"

/* Plastic Platoon's tracked toy tank is implemented below the original tank.
 * Both monsters keep their own models and behavior. */

void tank_refire_rocket(edict_t *self);
void tank_doattack_rocket(edict_t *self);
void tank_reattack_blaster(edict_t *self);

static int sound_thud;
static int sound_pain;
static int sound_idle;
static int sound_die;
static int sound_step;
static int sound_sight;
static int sound_windup;
static int sound_strike;

void
tank_sight(edict_t *self, edict_t *other)
{
	if (!self)
	{
		return;
	}

	gi.sound(self, CHAN_VOICE, sound_sight, 1, ATTN_NORM, 0);
}

void
tank_footstep(edict_t *self)
{
	if (!self)
	{
		return;
	}

	gi.sound(self, CHAN_BODY, sound_step, 1, ATTN_NORM, 0);
}

void
tank_thud(edict_t *self)
{
	if (!self)
	{
		return;
	}

	gi.sound(self, CHAN_BODY, sound_thud, 1, ATTN_NORM, 0);
}

void
tank_windup(edict_t *self)
{
	if (!self)
	{
		return;
	}

	gi.sound(self, CHAN_WEAPON, sound_windup, 1, ATTN_NORM, 0);
}

void
tank_idle(edict_t *self)
{
	if (!self)
	{
		return;
	}

	gi.sound(self, CHAN_VOICE, sound_idle, 1, ATTN_IDLE, 0);
}

static mframe_t tank_frames_stand[] = {
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL},
	{ai_stand, 0, NULL}
};

mmove_t tank_move_stand =
{
	FRAME_stand01,
   	FRAME_stand30,
   	tank_frames_stand,
   	NULL
};

void
tank_stand(edict_t *self)
{
	if (!self)
	{
		return;
	}

	self->monsterinfo.currentmove = &tank_move_stand;
}

void tank_walk(edict_t *self);

static mframe_t tank_frames_start_walk[] = {
	{ai_walk, 0, NULL},
	{ai_walk, 6, NULL},
	{ai_walk, 6, NULL},
	{ai_walk, 11, tank_footstep}
};

mmove_t tank_move_start_walk =
{
	FRAME_walk01,
	FRAME_walk04,
   	tank_frames_start_walk,
   	tank_walk
};

static mframe_t tank_frames_walk[] = {
	{ai_walk, 4, NULL},
	{ai_walk, 5, NULL},
	{ai_walk, 3, NULL},
	{ai_walk, 2, NULL},
	{ai_walk, 5, NULL},
	{ai_walk, 5, NULL},
	{ai_walk, 4, NULL},
	{ai_walk, 4, tank_footstep},
	{ai_walk, 3, NULL},
	{ai_walk, 5, NULL},
	{ai_walk, 4, NULL},
	{ai_walk, 5, NULL},
	{ai_walk, 7, NULL},
	{ai_walk, 7, NULL},
	{ai_walk, 6, NULL},
	{ai_walk, 6, tank_footstep}
};

mmove_t tank_move_walk =
{
	FRAME_walk05,
	FRAME_walk20,
	tank_frames_walk,
   	NULL
};

static mframe_t tank_frames_stop_walk[] = {
	{ai_walk, 3, NULL},
	{ai_walk, 3, NULL},
	{ai_walk, 2, NULL},
	{ai_walk, 2, NULL},
	{ai_walk, 4, tank_footstep}
};

mmove_t tank_move_stop_walk =
{
	FRAME_walk21,
   	FRAME_walk25,
	tank_frames_stop_walk,
   	tank_stand
};

void
tank_walk(edict_t *self)
{
	if (!self)
	{
		return;
	}

	self->monsterinfo.currentmove = &tank_move_walk;
}

void tank_run(edict_t *self);

static mframe_t tank_frames_start_run[] = {
	{ai_run, 0, NULL},
	{ai_run, 6, NULL},
	{ai_run, 6, NULL},
	{ai_run, 11, tank_footstep}
};

mmove_t tank_move_start_run =
{
	FRAME_walk01,
   	FRAME_walk04,
   	tank_frames_start_run,
	tank_run
};

static mframe_t tank_frames_run[] = {
	{ai_run, 4, NULL},
	{ai_run, 5, NULL},
	{ai_run, 3, NULL},
	{ai_run, 2, NULL},
	{ai_run, 5, NULL},
	{ai_run, 5, NULL},
	{ai_run, 4, NULL},
	{ai_run, 4, tank_footstep},
	{ai_run, 3, NULL},
	{ai_run, 5, NULL},
	{ai_run, 4, NULL},
	{ai_run, 5, NULL},
	{ai_run, 7, NULL},
	{ai_run, 7, NULL},
	{ai_run, 6, NULL},
	{ai_run, 6, tank_footstep}
};

mmove_t tank_move_run =
{
	FRAME_walk05,
   	FRAME_walk20,
   	tank_frames_run,
   	NULL
};

static mframe_t tank_frames_stop_run[] = {
	{ai_run, 3, NULL},
	{ai_run, 3, NULL},
	{ai_run, 2, NULL},
	{ai_run, 2, NULL},
	{ai_run, 4, tank_footstep}
};

mmove_t tank_move_stop_run =
{
	FRAME_walk21,
   	FRAME_walk25,
   	tank_frames_stop_run,
   	tank_walk
};

void
tank_run(edict_t *self)
{
	if (!self)
	{
		return;
	}

	if (self->enemy && self->enemy->client)
	{
		self->monsterinfo.aiflags |= AI_BRUTAL;
	}
	else
	{
		self->monsterinfo.aiflags &= ~AI_BRUTAL;
	}

	if (self->monsterinfo.aiflags & AI_STAND_GROUND)
	{
		self->monsterinfo.currentmove = &tank_move_stand;
		return;
	}

	if ((self->monsterinfo.currentmove == &tank_move_walk) ||
		(self->monsterinfo.currentmove == &tank_move_start_run))
	{
		self->monsterinfo.currentmove = &tank_move_run;
	}
	else
	{
		self->monsterinfo.currentmove = &tank_move_start_run;
	}
}

static mframe_t tank_frames_pain1[] = {
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL}
};

mmove_t tank_move_pain1 =
{
	FRAME_pain101,
   	FRAME_pain104,
   	tank_frames_pain1,
   	tank_run
};

static mframe_t tank_frames_pain2[] = {
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL}
};

mmove_t tank_move_pain2 =
{
	FRAME_pain201,
   	FRAME_pain205,
   	tank_frames_pain2,
   	tank_run
};

static mframe_t tank_frames_pain3[] = {
	{ai_move, -7, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 2, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 3, NULL},
	{ai_move, 0, NULL},
	{ai_move, 2, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, tank_footstep}
};

mmove_t tank_move_pain3 =
{
	FRAME_pain301,
	FRAME_pain316,
	tank_frames_pain3,
	tank_run
};

void
tank_pain(edict_t *self, edict_t *other /* other */,
	   	float kick /* other */, int damage)
{
	if (!self)
	{
		return;
	}

	if (self->health < (self->max_health / 2))
	{
		self->s.skinnum |= 1;
	}

	if (damage <= 10)
	{
		return;
	}

	if (level.time < self->pain_debounce_time)
	{
		return;
	}

	if (damage <= 30)
	{
		if (random() > 0.2)
		{
			return;
		}
	}

	/* If hard or nightmare, don't go into pain while attacking */
	if (skill->value >= SKILL_HARD)
	{
		if ((self->s.frame >= FRAME_attak301) &&
			(self->s.frame <= FRAME_attak330))
		{
			return;
		}

		if ((self->s.frame >= FRAME_attak101) &&
			(self->s.frame <= FRAME_attak116))
		{
			return;
		}
	}

	self->pain_debounce_time = level.time + 3;
	gi.sound(self, CHAN_VOICE, sound_pain, 1, ATTN_NORM, 0);

	if (skill->value == SKILL_HARDPLUS)
	{
		return; /* no pain anims in nightmare */
	}

	if (damage <= 30)
	{
		self->monsterinfo.currentmove = &tank_move_pain1;
	}
	else if (damage <= 60)
	{
		self->monsterinfo.currentmove = &tank_move_pain2;
	}
	else
	{
		self->monsterinfo.currentmove = &tank_move_pain3;
	}
}

void
TankBlaster(edict_t *self)
{
	vec3_t forward, right;
	vec3_t start;
	vec3_t end;
	vec3_t dir;
	int flash_number;

	if (!self)
	{
		return;
	}

	if (self->s.frame == FRAME_attak110)
	{
		flash_number = MZ2_TANK_BLASTER_1;
	}
	else if (self->s.frame == FRAME_attak113)
	{
		flash_number = MZ2_TANK_BLASTER_2;
	}
	else
	{
		flash_number = MZ2_TANK_BLASTER_3;
	}

	AngleVectors(self->s.angles, forward, right, NULL);
	G_ProjectSource(self->s.origin, monster_flash_offset[flash_number],
			forward, right, start);

	VectorCopy(self->enemy->s.origin, end);
	end[2] += self->enemy->viewheight;
	VectorSubtract(end, start, dir);

	monster_fire_blaster(self, start, dir, 30, 800, flash_number, EF_BLASTER);
}

void
TankStrike(edict_t *self)
{
	gi.sound(self, CHAN_WEAPON, sound_strike, 1, ATTN_NORM, 0);
}

void
TankRocket(edict_t *self)
{
	vec3_t forward, right;
	vec3_t start;
	vec3_t dir;
	vec3_t vec;
	int flash_number;

	if (!self)
	{
		return;
	}

	if (self->s.frame == FRAME_attak324)
	{
		flash_number = MZ2_TANK_ROCKET_1;
	}
	else if (self->s.frame == FRAME_attak327)
	{
		flash_number = MZ2_TANK_ROCKET_2;
	}
	else
	{
		flash_number = MZ2_TANK_ROCKET_3;
	}

	AngleVectors(self->s.angles, forward, right, NULL);
	G_ProjectSource(self->s.origin, monster_flash_offset[flash_number],
			forward, right, start);

	VectorCopy(self->enemy->s.origin, vec);
	vec[2] += self->enemy->viewheight;
	VectorSubtract(vec, start, dir);
	VectorNormalize(dir);

	monster_fire_rocket(self, start, dir, 50, 550, flash_number);
}

void
TankMachineGun(edict_t *self)
{
	vec3_t dir;
	vec3_t vec;
	vec3_t start;
	vec3_t forward, right;
	int flash_number;

	if (!self)
	{
		return;
	}

	flash_number = MZ2_TANK_MACHINEGUN_1 + (self->s.frame - FRAME_attak406);

	AngleVectors(self->s.angles, forward, right, NULL);
	G_ProjectSource(self->s.origin, monster_flash_offset[flash_number],
			forward, right, start);

	if (self->enemy)
	{
		VectorCopy(self->enemy->s.origin, vec);
		vec[2] += self->enemy->viewheight;
		VectorSubtract(vec, start, vec);
		vectoangles(vec, vec);
		dir[0] = vec[0];
	}
	else
	{
		dir[0] = 0;
	}

	if (self->s.frame <= FRAME_attak415)
	{
		dir[1] = self->s.angles[1] - 8 * (self->s.frame - FRAME_attak411);
	}
	else
	{
		dir[1] = self->s.angles[1] + 8 * (self->s.frame - FRAME_attak419);
	}

	dir[2] = 0;

	AngleVectors(dir, forward, NULL, NULL);

	monster_fire_bullet(self, start, forward, 20, 4,
			DEFAULT_BULLET_HSPREAD, DEFAULT_BULLET_VSPREAD,
			flash_number);
}

static mframe_t tank_frames_attack_blast[] = {
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, -1, NULL},
	{ai_charge, -2, NULL},
	{ai_charge, -1, NULL},
	{ai_charge, -1, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, TankBlaster}, /* 10 */
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, TankBlaster},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, TankBlaster} /* 16 */
};

mmove_t tank_move_attack_blast =
{
	FRAME_attak101,
	FRAME_attak116,
	tank_frames_attack_blast,
	tank_reattack_blaster
};

static mframe_t tank_frames_reattack_blast[] = {
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, TankBlaster},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, TankBlaster} /* 16 */
};

mmove_t tank_move_reattack_blast =
{
	FRAME_attak111,
	FRAME_attak116,
	tank_frames_reattack_blast,
	tank_reattack_blaster
};

static mframe_t tank_frames_attack_post_blast[] = {
	{ai_move, 0, NULL}, /* 17 */
	{ai_move, 0, NULL},
	{ai_move, 2, NULL},
	{ai_move, 3, NULL},
	{ai_move, 2, NULL},
	{ai_move, -2, tank_footstep} /* 22 */
};

mmove_t tank_move_attack_post_blast =
{
	FRAME_attak117,
	FRAME_attak122,
	tank_frames_attack_post_blast,
	tank_run
};

void
tank_reattack_blaster(edict_t *self)
{
	if (!self)
	{
		return;
	}

	if (skill->value >= SKILL_HARD)
	{
		if (visible(self, self->enemy))
		{
			if (self->enemy->health > 0)
			{
				if (random() <= 0.6)
				{
					self->monsterinfo.currentmove = &tank_move_reattack_blast;
					return;
				}
			}
		}
	}

	self->monsterinfo.currentmove = &tank_move_attack_post_blast;
}

void
tank_poststrike(edict_t *self)
{
	if (!self)
	{
		return;
	}

	self->enemy = NULL;
	tank_run(self);
}

static mframe_t tank_frames_attack_strike[] = {
	{ai_move, 3, NULL},
	{ai_move, 2, NULL},
	{ai_move, 2, NULL},
	{ai_move, 1, NULL},
	{ai_move, 6, NULL},
	{ai_move, 7, NULL},
	{ai_move, 9, tank_footstep},
	{ai_move, 2, NULL},
	{ai_move, 1, NULL},
	{ai_move, 2, NULL},
	{ai_move, 2, tank_footstep},
	{ai_move, 2, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, -2, NULL},
	{ai_move, -2, NULL},
	{ai_move, 0, tank_windup},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, TankStrike},
	{ai_move, 0, NULL},
	{ai_move, -1, NULL},
	{ai_move, -1, NULL},
	{ai_move, -1, NULL},
	{ai_move, -1, NULL},
	{ai_move, -1, NULL},
	{ai_move, -3, NULL},
	{ai_move, -10, NULL},
	{ai_move, -10, NULL},
	{ai_move, -2, NULL},
	{ai_move, -3, NULL},
	{ai_move, -2, tank_footstep}
};

mmove_t tank_move_attack_strike =
{
	FRAME_attak201,
   	FRAME_attak238,
   	tank_frames_attack_strike,
   	tank_poststrike
};

static mframe_t tank_frames_attack_pre_rocket[] = {
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL}, /* 10 */

	{ai_charge, 0, NULL},
	{ai_charge, 1, NULL},
	{ai_charge, 2, NULL},
	{ai_charge, 7, NULL},
	{ai_charge, 7, NULL},
	{ai_charge, 7, tank_footstep},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL}, /* 20 */

	{ai_charge, -3, NULL}
};

mmove_t tank_move_attack_pre_rocket =
{
	FRAME_attak301,
	FRAME_attak321,
	tank_frames_attack_pre_rocket,
	tank_doattack_rocket
};

static mframe_t tank_frames_attack_fire_rocket[] = {
	{ai_charge, -3, NULL}, /* Loop Start 22 */
	{ai_charge, 0, NULL},
	{ai_charge, 0, TankRocket}, /* 24 */
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, TankRocket},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, -1, TankRocket} /* 30 Loop End */
};

mmove_t tank_move_attack_fire_rocket =
{
	FRAME_attak322,
	FRAME_attak330,
	tank_frames_attack_fire_rocket,
	tank_refire_rocket
};

static mframe_t tank_frames_attack_post_rocket[] = {
	{ai_charge, 0, NULL}, /* 31 */
	{ai_charge, -1, NULL},
	{ai_charge, -1, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 2, NULL},
	{ai_charge, 3, NULL},
	{ai_charge, 4, NULL},
	{ai_charge, 2, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL}, /* 40 */

	{ai_charge, 0, NULL},
	{ai_charge, -9, NULL},
	{ai_charge, -8, NULL},
	{ai_charge, -7, NULL},
	{ai_charge, -1, NULL},
	{ai_charge, -1, tank_footstep},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL}, /* 50 */

	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL}
};

mmove_t tank_move_attack_post_rocket =
{
	FRAME_attak331,
   	FRAME_attak353,
   	tank_frames_attack_post_rocket,
   	tank_run
};

static mframe_t tank_frames_attack_chain[] = {
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{NULL, 0, TankMachineGun},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL},
	{ai_charge, 0, NULL}
};

mmove_t tank_move_attack_chain =
{
	FRAME_attak401,
   	FRAME_attak429,
	tank_frames_attack_chain,
	tank_run
};

void
tank_refire_rocket(edict_t *self)
{
	if (!self)
	{
		return;
	}

	/* Only on hard or nightmare */
	if (skill->value >= SKILL_HARD)
	{
		if (self->enemy->health > 0)
		{
			if (visible(self, self->enemy))
			{
				if (random() <= 0.4)
				{
					self->monsterinfo.currentmove =
						&tank_move_attack_fire_rocket;
					return;
				}
			}
		}
	}

	self->monsterinfo.currentmove = &tank_move_attack_post_rocket;
}

void
tank_doattack_rocket(edict_t *self)
{
	if (!self)
	{
		return;
	}

	self->monsterinfo.currentmove = &tank_move_attack_fire_rocket;
}

void
tank_attack(edict_t *self)
{
	vec3_t vec;
	float range;
	float r;

	if (!self)
	{
		return;
	}

	if (self->enemy->health < 0)
	{
		self->monsterinfo.currentmove = &tank_move_attack_strike;
		self->monsterinfo.aiflags &= ~AI_BRUTAL;
		return;
	}

	VectorSubtract(self->enemy->s.origin, self->s.origin, vec);
	range = VectorLength(vec);

	r = random();

	if (range <= 125)
	{
		if (r < 0.4)
		{
			self->monsterinfo.currentmove = &tank_move_attack_chain;
		}
		else
		{
			self->monsterinfo.currentmove = &tank_move_attack_blast;
		}
	}
	else if (range <= 250)
	{
		if (r < 0.5)
		{
			self->monsterinfo.currentmove = &tank_move_attack_chain;
		}
		else
		{
			self->monsterinfo.currentmove = &tank_move_attack_blast;
		}
	}
	else
	{
		if (r < 0.33)
		{
			self->monsterinfo.currentmove = &tank_move_attack_chain;
		}
		else if (r < 0.66)
		{
			self->monsterinfo.currentmove = &tank_move_attack_pre_rocket;
			self->pain_debounce_time = level.time + 5.0;    /* no pain for a while */
		}
		else
		{
			self->monsterinfo.currentmove = &tank_move_attack_blast;
		}
	}
}

void
tank_dead(edict_t *self)
{
	if (!self)
	{
		return;
	}

	VectorSet(self->mins, -16, -16, -16);
	VectorSet(self->maxs, 16, 16, -0);
	self->movetype = MOVETYPE_TOSS;
	self->svflags |= SVF_DEADMONSTER;
	self->nextthink = 0;
	gi.linkentity(self);
}

static mframe_t tank_frames_death1[] = {
	{ai_move, -7, NULL},
	{ai_move, -2, NULL},
	{ai_move, -2, NULL},
	{ai_move, 1, NULL},
	{ai_move, 3, NULL},
	{ai_move, 6, NULL},
	{ai_move, 1, NULL},
	{ai_move, 1, NULL},
	{ai_move, 2, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, -2, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, -3, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, -4, NULL},
	{ai_move, -6, NULL},
	{ai_move, -4, NULL},
	{ai_move, -5, NULL},
	{ai_move, -7, NULL},
	{ai_move, -15, tank_thud},
	{ai_move, -5, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL},
	{ai_move, 0, NULL}
};

mmove_t tank_move_death =
{
	FRAME_death101,
   	FRAME_death132,
	tank_frames_death1,
   	tank_dead
};

void
tank_die(edict_t *self, edict_t *inflictor /* unused */,
		edict_t *attacker /* unused */, int damage,
		vec3_t point /* unused */)
{
	int n;

	if (!self)
	{
		return;
	}

	/* check for gib */
	if (self->health <= self->gib_health)
	{
		gi.sound(self, CHAN_VOICE, gi.soundindex("misc/udeath.wav"), 1, ATTN_NORM, 0);

		ThrowGib(self, "models/objects/gibs/sm_meat/tris.md2",
				damage, GIB_ORGANIC);

		for (n = 0; n < 4; n++)
		{
			ThrowGib(self, "models/objects/gibs/sm_metal/tris.md2",
					damage, GIB_METALLIC);
		}

		ThrowGib(self, "models/objects/gibs/chest/tris.md2",
				damage, GIB_ORGANIC);
		ThrowHead(self, "models/objects/gibs/gear/tris.md2",
				damage, GIB_METALLIC);
		self->deadflag = DEAD_DEAD;
		return;
	}

	if (self->deadflag == DEAD_DEAD)
	{
		return;
	}

	/* regular death */
	gi.sound(self, CHAN_VOICE, sound_die, 1, ATTN_NORM, 0);
	self->deadflag = DEAD_DEAD;
	self->takedamage = DAMAGE_YES;

	self->monsterinfo.currentmove = &tank_move_death;
}

/*
 * QUAKED monster_tank (1 .5 0) (-32 -32 -16) (32 32 72) Ambush Trigger_Spawn Sight

 * QUAKED monster_tank_commander (1 .5 0) (-32 -32 -16) (32 32 72) Ambush Trigger_Spawn Sight
 */
void
SP_monster_tank(edict_t *self)
{
	if (!self)
	{
		return;
	}

	if (deathmatch->value)
	{
		G_FreeEdict(self);
		return;
	}

	self->s.modelindex = gi.modelindex("models/monsters/tank/tris.md2");
	VectorSet(self->mins, -32, -32, -16);
	VectorSet(self->maxs, 32, 32, 72);
	self->movetype = MOVETYPE_STEP;
	self->solid = SOLID_BBOX;

	sound_pain = gi.soundindex("tank/tnkpain2.wav");
	sound_thud = gi.soundindex("tank/tnkdeth2.wav");
	sound_idle = gi.soundindex("tank/tnkidle1.wav");
	sound_die = gi.soundindex("tank/death.wav");
	sound_step = gi.soundindex("tank/step.wav");
	sound_windup = gi.soundindex("tank/tnkatck4.wav");
	sound_strike = gi.soundindex("tank/tnkatck5.wav");
	sound_sight = gi.soundindex("tank/sight1.wav");

	gi.soundindex("tank/tnkatck1.wav");
	gi.soundindex("tank/tnkatk2a.wav");
	gi.soundindex("tank/tnkatk2b.wav");
	gi.soundindex("tank/tnkatk2c.wav");
	gi.soundindex("tank/tnkatk2d.wav");
	gi.soundindex("tank/tnkatk2e.wav");
	gi.soundindex("tank/tnkatck3.wav");

	if (strcmp(self->classname, "monster_tank_commander") == 0)
	{
		self->health = 1000;
		self->gib_health = -225;
	}
	else
	{
		self->health = 750;
		self->gib_health = -200;
	}

	self->mass = 500;

	self->pain = tank_pain;
	self->die = tank_die;
	self->monsterinfo.stand = tank_stand;
	self->monsterinfo.walk = tank_walk;
	self->monsterinfo.run = tank_run;
	self->monsterinfo.dodge = NULL;
	self->monsterinfo.attack = tank_attack;
	self->monsterinfo.melee = NULL;
	self->monsterinfo.sight = tank_sight;
	self->monsterinfo.idle = tank_idle;

	gi.linkentity(self);

	self->monsterinfo.currentmove = &tank_move_stand;
	self->monsterinfo.scale = MODEL_SCALE;

	walkmonster_start(self);

	if (strcmp(self->classname, "monster_tank_commander") == 0)
	{
		self->s.skinnum = 2;
	}
}

/* ========================================================================
 * Tan molded-plastic tracked tank. The turret is a separate network entity:
 * modelindex2 attachments inherit hull angles and cannot provide this motion.
 * Existing serialized edict fields hold the attachment and burst state, so no
 * savegame layout or network protocol changes are needed.
 * ======================================================================== */

void plastic_tank_stand(edict_t *self);
void plastic_tank_walk(edict_t *self);
void plastic_tank_run(edict_t *self);
void plastic_tank_attack(edict_t *self);
void plastic_tank_attack_frame(edict_t *self);
void plastic_tank_drive(edict_t *self, float dist);

static mframe_t plastic_tank_frames_stand[] = {{ai_stand, 0, NULL}};
static mframe_t plastic_tank_frames_walk[] = {{ai_walk, 2, NULL}};
static mframe_t plastic_tank_frames_run[] = {{plastic_tank_drive, 3, NULL}};
static mframe_t plastic_tank_frames_attack[] = {{NULL, 0, plastic_tank_attack_frame}};
mmove_t plastic_tank_move_stand = {0, 0, plastic_tank_frames_stand, NULL};
mmove_t plastic_tank_move_walk = {0, 0, plastic_tank_frames_walk, NULL};
mmove_t plastic_tank_move_run = {0, 0, plastic_tank_frames_run, NULL};
mmove_t plastic_tank_move_attack = {0, 0, plastic_tank_frames_attack, NULL};

static qboolean
PP_Tank_IsVehicle(const edict_t *tank)
{
	return tank && tank->inuse && tank->classname &&
		!strcmp(tank->classname, "pp_vehicle_tank");
}

static float
plastic_tank_angle_delta(float target, float current)
{
	float delta = anglemod(target - current);
	return delta > 180 ? delta - 360 : delta;
}

static qboolean
plastic_tank_live_enemy(edict_t *self)
{
	return self->inuse && self->health > 0 && self->deadflag != DEAD_DEAD &&
		self->enemy && self->enemy->inuse && self->enemy->health > 0 &&
		!(self->enemy->flags & FL_NOTARGET);
}

static edict_t *
plastic_tank_turret(edict_t *self)
{
	edict_t *turret = self->chain;
	if (turret && turret->inuse && turret->owner == self &&
		turret->classname && !strcmp(turret->classname, "plastic_tank_turret"))
	{
		return turret;
	}
	return NULL;
}

static void
plastic_tank_sync_turret(edict_t *hull, edict_t *turret)
{
	const int color_flags = RF_PP_FRIENDLY_COLOR | RF_PP_ENEMY_COLOR | RF_PP_PLAYER_COLOR;
	VectorCopy(hull->s.origin, turret->s.origin);
	turret->s.origin[2] += PP_TANK_TURRET_HEIGHT;
	turret->svflags = hull->svflags & SVF_NOCLIENT;
	turret->s.renderfx = (turret->s.renderfx & ~color_flags) | (hull->s.renderfx & color_flags);
	turret->s.skinnum = hull->s.skinnum;
	gi.linkentity(turret);
}

void
plastic_tank_turret_think(edict_t *turret)
{
	edict_t *hull;
	vec3_t target, direction, angles;
	float delta;

	if (!turret)
	{
		return;
	}
	hull = turret->owner;
	/* Also handles a map killtarget, and an owner edict reused for another tank. */
	if (!hull || !hull->inuse || hull->chain != turret || hull->health <= 0 ||
		!hull->classname || (strcmp(hull->classname, "monster_plastic_tank") &&
		!PP_Tank_IsVehicle(hull)))
	{
		G_FreeEdict(turret);
		return;
	}

	turret->nextthink = level.time + FRAMETIME;
	plastic_tank_sync_turret(hull, turret);
	if (PP_Tank_IsVehicle(hull))
	{
		return;
	}

	if (!(hull->svflags & SVF_NOCLIENT) && plastic_tank_live_enemy(hull) &&
		visible(hull, hull->enemy))
	{
		VectorCopy(hull->enemy->s.origin, target);
		target[2] += hull->enemy->viewheight;
		VectorSubtract(target, turret->s.origin, direction);
		direction[2] -= PP_TANK_CANNON_HEIGHT;
		vectoangles(direction, angles);
		angles[PITCH] = plastic_tank_angle_delta(angles[PITCH], 0);
		angles[PITCH] = Q_clamp(angles[PITCH], -10, 10);
	}
	else
	{
		VectorSet(angles, 0, hull->s.angles[YAW], 0);
	}

	/* 90 degrees/second yaw versus the hull's 30: a full independent turn. */
	delta = plastic_tank_angle_delta(angles[YAW], turret->s.angles[YAW]);
	turret->s.angles[YAW] = anglemod(turret->s.angles[YAW] + Q_clamp(delta, -9, 9));
	delta = plastic_tank_angle_delta(angles[PITCH], turret->s.angles[PITCH]);
	turret->s.angles[PITCH] += Q_clamp(delta, -2, 2);
	turret->s.angles[ROLL] = 0;
}

void
plastic_tank_stand(edict_t *self)
{
	self->monsterinfo.currentmove = &plastic_tank_move_stand;
}

void
plastic_tank_walk(edict_t *self)
{
	self->monsterinfo.currentmove = &plastic_tank_move_walk;
}

void
plastic_tank_run(edict_t *self)
{
	self->monsterinfo.currentmove = (self->monsterinfo.aiflags & AI_STAND_GROUND) ?
		&plastic_tank_move_stand : &plastic_tank_move_run;
}

void
plastic_tank_drive(edict_t *self, float dist)
{
	vec3_t offset;
	if (plastic_tank_live_enemy(self))
	{
		VectorSubtract(self->enemy->s.origin, self->s.origin, offset);
		/* Leave room for rockets and let the player slip around the tracks. */
		if (VectorLength(offset) < 288)
		{
			dist = 0;
		}
	}
	ai_run(self, dist);
}

/* Compute the real rotating muzzle, then test the barrel and flight path.
 * No rocket may appear on the far side of cover or turn away from the barrel. */
static qboolean
plastic_tank_shot(edict_t *self, vec3_t start, vec3_t forward)
{
	edict_t *turret = plastic_tank_turret(self);
	vec3_t up, breech, target, direction;
	trace_t tr;
	float distance;

	if (!turret || !plastic_tank_live_enemy(self) || !visible(self, self->enemy))
	{
		return false;
	}
	AngleVectors(turret->s.angles, forward, NULL, up);
	VectorMA(turret->s.origin, PP_TANK_CANNON_HEIGHT, up, breech);
	VectorMA(breech, PP_TANK_CANNON_LENGTH, forward, start);
	VectorCopy(self->enemy->s.origin, target);
	target[2] += self->enemy->viewheight;
	VectorSubtract(target, start, direction);
	distance = VectorNormalize(direction);
	if (distance < 112 || distance > 2200 || DotProduct(direction, forward) < 0.995f)
	{
		return false;
	}
	tr = gi.trace(breech, NULL, NULL, start, self, MASK_SHOT);
	if (tr.startsolid || tr.allsolid || tr.fraction < 1)
	{
		return false;
	}
	tr = gi.trace(start, NULL, NULL, target, self, MASK_SHOT);
	return !tr.startsolid && !tr.allsolid && (tr.fraction == 1 || tr.ent == self->enemy ||
		(self->enemy->client && (tr.ent == self->enemy->client->tank ||
		tr.ent == self->enemy->client->jeep)));
}

void
plastic_tank_attack(edict_t *self)
{
	if (!plastic_tank_live_enemy(self) || !plastic_tank_turret(self) ||
		level.time < self->monsterinfo.attack_finished)
	{
		return;
	}
	self->monsterinfo.currentmove = &plastic_tank_move_attack;
	self->monsterinfo.attack_state = AS_STRAIGHT;
	VectorClear(self->velocity);
	self->count = 2;
	self->timestamp = level.time + .7f; /* brace and turn before the first shot */
	/* Keep delay reserved for map-authored death targets. G_UseTargets reads it
	 * as a relative delay; an absolute combat deadline would postpone the gate
	 * by the elapsed mission time when this tank dies. wait is saved with the
	 * edict and is otherwise unused by this monster. */
	self->wait = level.time + 2.5f; /* give up if cover or a flank defeats aiming */
}

qboolean
plastic_tank_checkattack(edict_t *self)
{
	vec3_t start, forward, distance;
	if (!plastic_tank_live_enemy(self) ||
		level.time < self->monsterinfo.attack_finished)
	{
		return false;
	}
	VectorSubtract(self->enemy->s.origin, self->s.origin, distance);
	if (VectorLength(distance) < 192 || !plastic_tank_shot(self, start, forward))
	{
		return false;
	}
	/* Avoid AS_MISSILE's forced hull-facing gate: only the turret must aim. */
	plastic_tank_attack(self);
	return true;
}

void
plastic_tank_attack_frame(edict_t *self)
{
	vec3_t start, forward;
	if (!plastic_tank_live_enemy(self))
	{
		self->monsterinfo.attack_finished = level.time + 1;
		plastic_tank_run(self);
		return;
	}
	if (level.time < self->timestamp)
	{
		return;
	}
	if (!self->count)
	{
		plastic_tank_run(self);
		return;
	}
	if (level.time > self->wait)
	{
		self->monsterinfo.attack_finished = level.time + 1;
		plastic_tank_run(self);
		return;
	}
	if (!plastic_tank_shot(self, start, forward))
	{
		return;
	}

	/* Reuse the existing green Plastic Platoon rocket, trail and explosion. */
	fire_rocket(self, start, forward, 50, 550, 90, 45);
	gi.sound(self->chain, CHAN_WEAPON, gi.soundindex("weapons/rocklf1a.wav"), 1, ATTN_NORM, 0);
	self->count--;
	self->timestamp = level.time + .5f;
	if (!self->count)
	{
		self->timestamp = level.time + 2;
		self->monsterinfo.attack_finished = self->timestamp + .3f;
	}
}

void
plastic_tank_pain(edict_t *self, edict_t *other, float kick, int damage)
{
	if (level.time < self->pain_debounce_time || damage < 40)
	{
		return;
	}
	self->pain_debounce_time = level.time + 2;
	/* A substantial hit interrupts the salvo and opens a brief flank window. */
	if (skill->value < SKILL_HARDPLUS)
	{
		self->monsterinfo.attack_finished = level.time + 1;
		plastic_tank_run(self);
	}
}

void
plastic_tank_die(edict_t *self, edict_t *inflictor, edict_t *attacker,
		int damage, vec3_t point)
{
	edict_t *turret;
	if (self->deadflag == DEAD_DEAD)
	{
		return;
	}
	self->deadflag = DEAD_DEAD;
	self->takedamage = DAMAGE_NO;
	turret = plastic_tank_turret(self);
	self->chain = NULL;
	if (turret)
	{
		G_FreeEdict(turret);
	}
	BecomeExplosion1(self);
}

static void
plastic_tank_spawn_turret(edict_t *hull)
{
	edict_t *turret = G_Spawn();
	turret->classname = "plastic_tank_turret";
	turret->owner = hull;
	hull->chain = turret;
	turret->movetype = MOVETYPE_NONE;
	turret->solid = SOLID_NOT;
	turret->s.modelindex = gi.modelindex("models/monsters/plastic_tank/turret.md2");
	turret->s.angles[YAW] = hull->s.angles[YAW];
	turret->think = plastic_tank_turret_think;
	turret->nextthink = level.time + FRAMETIME;
	plastic_tank_sync_turret(hull, turret);
	VectorCopy(turret->s.origin, turret->s.old_origin);
	if (hull->spawnflags & 2)
	{
		turret->svflags |= SVF_NOCLIENT;
	}
}

/* QUAKED monster_plastic_tank (0.76 0.62 0.39) (-56 -42 -24) (56 42 48) Ambush Trigger_Spawn Sight
 * Tan tracked toy tank. Independent 360-degree turret; two green rockets per
 * salvo, slow pursuit, 650 health. Use wide routes and substantial cover.
 */
void
SP_monster_plastic_tank(edict_t *self)
{
	if (deathmatch->value)
	{
		G_FreeEdict(self);
		return;
	}
	self->movetype = MOVETYPE_STEP;
	self->solid = SOLID_BBOX;
	self->s.modelindex = gi.modelindex("models/monsters/plastic_tank/hull.md2");
	VectorSet(self->mins, -56, -42, -24);
	VectorSet(self->maxs, 56, 42, 48);
	self->health = 650;
	self->gib_health = -200;
	self->mass = 900;
	self->yaw_speed = 3;
	self->viewheight = 32;
	self->flags |= FL_NO_KNOCKBACK;
	self->pain = plastic_tank_pain;
	self->die = plastic_tank_die;
	self->monsterinfo.stand = plastic_tank_stand;
	self->monsterinfo.walk = plastic_tank_walk;
	self->monsterinfo.run = plastic_tank_run;
	self->monsterinfo.attack = plastic_tank_attack;
	self->monsterinfo.checkattack = plastic_tank_checkattack;
	self->monsterinfo.scale = 1;
	plastic_tank_stand(self);
	gi.modelindex("models/objects/rocket/tris.md2");
	gi.soundindex("weapons/rocklf1a.wav");
	gi.soundindex("weapons/rockfly.wav");
	gi.soundindex("weapons/rocklr1b.wav");
	gi.linkentity(self);
	walkmonster_start(self);
	plastic_tank_spawn_turret(self);
}

#define PP_TANK_USE_RANGE 120.0f
#define PP_TANK_FORWARD_SPEED 176.0f
#define PP_TANK_REVERSE_SPEED 96.0f
#define PP_TANK_MACHINE_GUN "weapons/machgf1b.wav"
#define PP_TANK_MG_HEAT_PER_SHOT 8
#define PP_TANK_MG_COOL_DELAY_FRAMES 4
#define PP_TANK_MG_COOL_PER_FRAME 4
#define PP_TANK_MG_RESTART_HEAT 25

/* The tank uses the saved edict's style for signed heat and count for the
 * next machine-gun firing frame. Negative heat marks the lockout. */
short
PP_Tank_MachineGunHeat(const edict_t *tank)
{
	return tank->style;
}

static void
PP_Tank_SetOwnerColor(edict_t *tank, const edict_t *player)
{
	edict_t *turret = plastic_tank_turret(tank);
	if (player)
	{
		tank->s.renderfx |= RF_PP_PLAYER_COLOR;
		tank->s.skinnum = player - g_edicts - 1;
	}
	else
	{
		tank->s.renderfx &= ~RF_PP_PLAYER_COLOR;
		tank->s.skinnum = 0;
	}
	if (turret)
	{
		plastic_tank_sync_turret(tank, turret);
	}
}

edict_t *
PP_Tank_BoardingTarget(edict_t *player)
{
	gclient_t *client = player->client;
	edict_t *candidate = NULL;
	edict_t *nearest = NULL;
	float nearest_distance = PP_TANK_USE_RANGE;
	vec3_t eye;

	if (client->tank || client->jeep || PP_HelicopterForPilot(player) ||
		(client->ps.pmove.pm_flags & PMF_ON_LADDER) ||
		player->movetype != MOVETYPE_WALK || player->health <= 0 ||
		player->deadflag || client->resp.spectator || Coop_IsIncapacitated(player) ||
		client->grenade_time || client->ps.stats[STAT_COOP_RESCUE] == COOP_RESCUE_IN_REACH)
	{
		return NULL;
	}
	VectorCopy(player->s.origin, eye);
	eye[2] += player->viewheight;
	while ((candidate = G_Find(candidate, FOFS(classname), "pp_vehicle_tank")))
	{
		vec3_t delta, hatch;
		float distance;
		trace_t tr;

		if (candidate->activator || candidate->health <= 0 || candidate->solid != SOLID_BBOX)
		{
			continue;
		}
		VectorSubtract(candidate->s.origin, player->s.origin, delta);
		distance = VectorLength(delta);
		if (distance >= nearest_distance)
		{
			continue;
		}
		VectorCopy(candidate->s.origin, hatch);
		hatch[2] += PP_TANK_TURRET_HEIGHT;
		tr = gi.trace(eye, NULL, NULL, hatch, player, MASK_SHOT);
		if (!tr.startsolid && (tr.fraction == 1 || tr.ent == candidate))
		{
			nearest = candidate;
			nearest_distance = distance;
		}
	}
	return nearest;
}

static qboolean
PP_Tank_FindExit(edict_t *player, edict_t *tank, vec3_t exit)
{
	static const float exits[] = {90, -90, 180, 0, 135, -135, 45, -45};
	vec3_t mins = {-16, -16, -24};
	vec3_t maxs = {16, 16, 32};
	vec3_t start;

	if (player->client->ps.pmove.pm_flags & PMF_DUCKED)
	{
		maxs[2] = 4;
	}
	VectorCopy(tank->s.origin, start);
	start[2] += 8;
	for (size_t i = 0; i < sizeof(exits) / sizeof(exits[0]); i++)
	{
		vec3_t angles = {0, tank->s.angles[YAW] + exits[i], 0};
		vec3_t direction, spot, below;
		float side;
		trace_t tr;

		AngleVectors(angles, direction, NULL, NULL);
		side = Q_max(fabsf(direction[0]), fabsf(direction[1]));
		VectorMA(start, (tank->maxs[0] + maxs[0] + 4) / side, direction, spot);
		/* A seated player owns the hull for collision queries. The exit
		 * trace can start inside it and still reject walls and other actors. */
		tr = gi.trace(start, mins, maxs, spot, player, MASK_PLAYERSOLID);
		if (tr.startsolid || tr.fraction < 1)
		{
			continue;
		}
		VectorCopy(spot, below);
		below[2] -= 64;
		tr = gi.trace(spot, mins, maxs, below, player, MASK_PLAYERSOLID);
		if (!tr.startsolid && tr.fraction < 1 && tr.plane.normal[2] >= 0.7f)
		{
			VectorCopy(tr.endpos, exit);
			return true;
		}
	}
	return false;
}

void
PP_Tank_DriverView(edict_t *player)
{
	gclient_t *client = player->client;
	edict_t *tank = client->tank;
	edict_t *turret;

	if (!PP_Tank_IsVehicle(tank) || tank->activator != player)
	{
		PP_Tank_ReleaseDriver(player);
		return;
	}

	VectorCopy(tank->s.origin, player->s.origin);
	VectorClear(player->velocity);
	for (int i = 0; i < 3; i++)
	{
		client->ps.pmove.origin[i] = player->s.origin[i] * 8;
		client->ps.pmove.velocity[i] = 0;
	}
	client->ps.pmove.pm_type = PM_VEHICLE;
	client->ps.pmove.pm_flags |= PMF_NO_PREDICTION;
	client->ps.gunindex = 0;
	VectorClear(client->ps.viewoffset);
	VectorClear(client->ps.kick_angles);
	VectorClear(client->ps.gunangles);
	VectorClear(client->ps.gunoffset);
	turret = plastic_tank_turret(tank);
	if (turret)
	{
		VectorCopy(turret->s.angles, client->ps.viewangles);
		VectorCopy(turret->s.angles, client->v_angle);
	}
	gi.linkentity(player);
}

static void
PP_Tank_Mount(edict_t *player, edict_t *tank)
{
	gclient_t *client = player->client;
	int buttons = client->buttons;

	client->tank = tank;
	tank->activator = player;
	player->owner = tank;
	player->movetype = MOVETYPE_NONE;
	player->solid = SOLID_NOT;
	player->takedamage = DAMAGE_NO;
	player->svflags |= SVF_NOCLIENT;
	player->groundentity = NULL;
	player->viewheight = PP_TANK_TURRET_HEIGHT + PP_TANK_CANNON_HEIGHT;
	player->waterlevel = 0;
	player->watertype = 0;
	player->s.sound = 0;
	client->weapon_sound = 0;
	client->ps.blend[3] = 0;
	client->ps.pmove.pm_time = 0;
	client->ps.pmove.pm_flags &= PMF_DUCKED;
	client->buttons &= ~BUTTON_ADS;
	ClientUpdateWeaponFov(client);
	client->buttons = buttons;
	Coop_InterruptRevive(player);
	client->coop_rescue.last_use_frame = 0;
	PP_AimAssist_ResetClient(player);
	PP_Tank_SetOwnerColor(tank, player);
}

static void
PP_Tank_Unmount(edict_t *player)
{
	gclient_t *client = player->client;
	edict_t *tank = client->tank;

	if (PP_Tank_IsVehicle(tank) && tank->activator == player)
	{
		tank->activator = NULL;
		tank->moveinfo.current_speed = 0;
		PP_Tank_SetOwnerColor(tank, NULL);
	}
	client->tank = NULL;
	player->owner = NULL;
	player->movetype = MOVETYPE_WALK;
	player->solid = SOLID_BBOX;
	player->takedamage = DAMAGE_AIM;
	player->svflags &= ~SVF_NOCLIENT;
	player->viewheight = (client->ps.pmove.pm_flags & PMF_DUCKED) ? -2 : 22;
	player->air_finished = level.time + 12;
	VectorClear(client->oldvelocity);
	client->ps.pmove.pm_type = PM_NORMAL;
	client->ps.pmove.pm_flags &= ~PMF_NO_PREDICTION;
	client->ps.stats[STAT_TANK_MG_HEAT] = 0;
	client->ps.pmove.delta_angles[PITCH] = ANGLE2SHORT(client->v_angle[PITCH] - client->resp.cmd_angles[PITCH]);
	client->ps.viewoffset[2] = player->viewheight;
	client->ps.gunindex = client->pers.weapon && client->pers.weapon->view_model ?
		gi.modelindex(client->pers.weapon->view_model) : 0;
	client->latched_buttons = 0;
	VectorCopy(player->s.origin, player->s.old_origin);
	gi.linkentity(player);
}

void
PP_Tank_ReleaseDriver(edict_t *player)
{
	edict_t *tank = player->client->tank;
	vec3_t exit;

	if (!tank)
	{
		return;
	}
	if (PP_Tank_IsVehicle(tank) && tank->activator == player)
	{
		if (tank->health > 0 && PP_Tank_FindExit(player, tank, exit))
		{
			VectorCopy(exit, player->s.origin);
		}
		else
		{
			VectorCopy(tank->s.origin, player->s.origin);
			player->s.origin[2] += tank->maxs[2] + 24;
		}
	}
	PP_Tank_Unmount(player);
}

static void
PP_Tank_Drive(edict_t *tank, const usercmd_t *cmd)
{
	float seconds = Q_min(cmd->msec, 100) * 0.001f;
	float throttle = Q_clamp(cmd->forwardmove / 200.0f, -1, 1);
	float steer = Q_clamp(cmd->sidemove / 200.0f, -1, 1);
	float speed = tank->moveinfo.current_speed;
	float target_speed = throttle * (throttle < 0 ? PP_TANK_REVERSE_SPEED : PP_TANK_FORWARD_SPEED);
	float accel = (throttle == 0 || throttle * speed < 0) ? 420.0f : 280.0f;
	float yaw_rate = 76 - 24 * fabsf(speed) / PP_TANK_FORWARD_SPEED;

	tank->s.angles[YAW] = anglemod(tank->s.angles[YAW] - steer * yaw_rate * seconds);
	speed += Q_clamp(target_speed - speed, -accel * seconds, accel * seconds);
	tank->moveinfo.current_speed = speed;
	if (speed && seconds && !M_walkmove(tank, tank->s.angles[YAW], speed * seconds))
	{
		tank->moveinfo.current_speed = 0;
	}
}

static void
PP_Tank_Fire(edict_t *player, edict_t *tank, edict_t *turret, qboolean cannon)
{
	vec3_t forward, right, up, breech, muzzle;
	trace_t tr;

	AngleVectors(turret->s.angles, forward, right, up);
	VectorMA(turret->s.origin, PP_TANK_CANNON_HEIGHT, up, breech);
	if (cannon)
	{
		VectorMA(breech, PP_TANK_CANNON_LENGTH, forward, muzzle);
	}
	else
	{
		VectorMA(breech, 13, right, breech);
		VectorMA(breech, 50, forward, muzzle);
	}
	tr = gi.trace(breech, NULL, NULL, muzzle, tank, MASK_SHOT);
	if (tr.startsolid || tr.fraction < 1)
	{
		return;
	}
	if (cannon)
	{
		fire_mounted_rocket(tank, player, muzzle, forward, 180, 900, 120, 105);
		gi.sound(turret, CHAN_WEAPON, gi.soundindex("weapons/rocklf1a.wav"), 1, ATTN_NORM, 0);
		tank->timestamp = level.time + 1.1f;
	}
	else
	{
		fire_mounted_bullet(tank, player, muzzle, forward, 13, 0, 90, 90, MOD_MACHINEGUN);
		gi.sound(turret, CHAN_AUTO, gi.soundindex(PP_TANK_MACHINE_GUN), 0.75, ATTN_NORM, 0);
		tank->count = level.framenum + 1;
		tank->style += PP_TANK_MG_HEAT_PER_SHOT;
		if (tank->style >= 100)
		{
			tank->style = -100;
		}
	}
	if (player && player->client && player->client->spawn_protect_framenum)
	{
		player->client->spawn_protect_framenum = 0;
	}
	PlayerNoise(player, muzzle, PNOISE_WEAPON);
}

qboolean
PP_Tank_ClientThink(edict_t *player, usercmd_t *cmd)
{
	gclient_t *client = player->client;
	edict_t *tank = client->tank;
	edict_t *turret;
	qboolean use_pressed = (cmd->buttons & BUTTON_USE) && !(client->buttons & BUTTON_USE);
	float pitch;

	if (tank && (!PP_Tank_IsVehicle(tank) || tank->activator != player))
	{
		PP_Tank_ReleaseDriver(player);
		return false;
	}
	if (!tank)
	{
		if (!use_pressed)
		{
			return false;
		}
		tank = PP_Tank_BoardingTarget(player);
		if (!tank)
		{
			return false;
		}
		PP_Tank_Mount(player, tank);
		use_pressed = false;
	}

	client->oldbuttons = client->buttons;
	client->buttons = cmd->buttons;
	client->latched_buttons = 0;
	for (int i = 0; i < 3; i++)
	{
		client->resp.cmd_angles[i] = SHORT2ANGLE(cmd->angles[i]);
	}
	player->light_level = cmd->lightlevel;
	if (use_pressed)
	{
		vec3_t exit;
		if (PP_Tank_FindExit(player, tank, exit))
		{
			VectorCopy(exit, player->s.origin);
			PP_Tank_Unmount(player);
			return true;
		}
		gi.cprintf(player, PRINT_HIGH, "No room to exit the tank.\n");
	}

	PP_Tank_Drive(tank, cmd);
	if (!client->tank)
	{
		return true;
	}
	turret = plastic_tank_turret(tank);
	if (!turret)
	{
		PP_Tank_ReleaseDriver(player);
		return true;
	}
	turret->s.angles[YAW] = SHORT2ANGLE((short)(cmd->angles[YAW] + client->ps.pmove.delta_angles[YAW]));
	pitch = SHORT2ANGLE((short)(cmd->angles[PITCH] + client->ps.pmove.delta_angles[PITCH]));
	turret->s.angles[PITCH] = Q_clamp(plastic_tank_angle_delta(pitch, 0), PP_TANK_PITCH_MIN, PP_TANK_PITCH_MAX);
	plastic_tank_sync_turret(tank, turret);
	PP_Tank_DriverView(player);
	if ((client->buttons & BUTTON_ATTACK) && level.time >= tank->timestamp)
	{
		PP_Tank_Fire(player, tank, turret, true);
	}
	if (client->tank && (client->buttons & BUTTON_ADS) && tank->style >= 0 &&
		level.framenum >= tank->count)
	{
		PP_Tank_Fire(player, tank, turret, false);
	}
	return true;
}

void
PP_Tank_Think(edict_t *tank)
{
	edict_t *player = tank->activator;
	tank->nextthink = level.time + FRAMETIME;
	if (tank->style && level.framenum - tank->count + 1 >= PP_TANK_MG_COOL_DELAY_FRAMES)
	{
		int heat = Q_max(0, abs(tank->style) - PP_TANK_MG_COOL_PER_FRAME);
		tank->style = (tank->style < 0 && heat > PP_TANK_MG_RESTART_HEAT) ? -heat : heat;
	}

	if (!player)
	{
		return;
	}
	if (player->client && player->client->tank == tank && player->owner == tank)
	{
		if (Coop_HasSavedBody(player))
		{
			return;
		}
		if (player->inuse && player->health > 0 && !player->deadflag)
		{
			return;
		}
		PP_Tank_ReleaseDriver(player);
		return;
	}
	tank->activator = NULL;
	tank->moveinfo.current_speed = 0;
	PP_Tank_SetOwnerColor(tank, NULL);
}

void
PP_Tank_Die(edict_t *tank, edict_t *inflictor, edict_t *attacker, int damage, vec3_t point)
{
	edict_t *player = tank->activator;

	tank->solid = SOLID_NOT;
	tank->takedamage = DAMAGE_NO;
	gi.linkentity(tank);
	if (player && player->client && player->client->tank == tank)
	{
		qboolean saved_body = Coop_HasSavedBody(player);
		VectorCopy(tank->s.origin, player->s.origin);
		PP_Tank_Unmount(player);
		if (player->health > 0 && (player->inuse || saved_body))
		{
			/* Easy skill halves damage to players. Keep a lethal hit after scaling. */
			T_Damage(player, tank, attacker, vec3_origin, player->s.origin, vec3_origin,
				2 * (player->health + 1), 0, DAMAGE_NO_PROTECTION | DAMAGE_NO_ARMOR,
				MOD_TANK_DESTROYED);
			if (saved_body)
			{
				player->svflags |= SVF_NOCLIENT;
				gi.unlinkentity(player);
			}
		}
	}
	plastic_tank_die(tank, inflictor, attacker, damage, point);
}

/* QUAKED pp_vehicle_tank (0.46 0.58 0.33) (-56 -56 -24) (56 56 48)
 * Player-operated toy tank. "health" overrides the default hull health.
 */
void
SP_pp_vehicle_tank(edict_t *tank)
{
	tank->movetype = MOVETYPE_STEP;
	tank->solid = SOLID_BBOX;
	tank->s.modelindex = gi.modelindex("models/monsters/plastic_tank/hull.md2");
	tank->s.renderfx |= RF_PP_FRIENDLY_COLOR;
	VectorSet(tank->mins, -56, -56, -24);
	VectorSet(tank->maxs, 56, 56, 48);
	tank->max_health = tank->health = tank->health > 0 ? tank->health : 800;
	tank->mass = 900;
	tank->style = 0;
	tank->flags |= FL_NO_KNOCKBACK;
	tank->takedamage = DAMAGE_YES;
	tank->think = PP_Tank_Think;
	tank->nextthink = level.time + FRAMETIME;
	tank->die = PP_Tank_Die;
	gi.modelindex("models/objects/rocket/tris.md2");
	gi.soundindex("weapons/rocklf1a.wav");
	gi.soundindex("weapons/rockfly.wav");
	gi.soundindex(PP_TANK_MACHINE_GUN);
	/* A map origin may rest exactly on the floor plane. Start the drop
	 * above it so the hull is grounded before accepting track movement. */
	M_droptofloor(tank);
	gi.linkentity(tank);
	plastic_tank_spawn_turret(tank);
}
