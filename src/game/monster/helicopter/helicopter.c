/*
 * Plastic Platoon's attack helicopters.
 * Original game code, licensed under the GNU GPL, version 2 or later.
 */

#include "../../header/local.h"

void plastic_helicopter_stand(edict_t *self);
void plastic_helicopter_walk(edict_t *self);
void plastic_helicopter_run(edict_t *self);
void plastic_helicopter_idle(edict_t *self, float dist);
void plastic_helicopter_hover(edict_t *self, float dist);
void plastic_helicopter_face(edict_t *self, float dist);
void plastic_helicopter_machineguns(edict_t *self);
void plastic_helicopter_rockets(edict_t *self);
void plastic_helicopter_finish_attack(edict_t *self);
void plastic_helicopter_crash_fall_think(edict_t *self);
void plastic_helicopter_crash_burst_think(edict_t *self);
void PP_HelicopterThink(edict_t *self);
void PP_HelicopterDie(edict_t *self, edict_t *inflictor, edict_t *attacker,
		int damage, vec3_t point);

static mframe_t helicopter_frames_stand[] = {
	{plastic_helicopter_idle, 0, NULL},
	{plastic_helicopter_idle, 0, NULL},
	{plastic_helicopter_idle, 0, NULL},
	{plastic_helicopter_idle, 0, NULL}
};
mmove_t plastic_helicopter_move_stand = {
	0, 3, helicopter_frames_stand, NULL
};

static mframe_t helicopter_frames_run[] = {
	{plastic_helicopter_hover, 8, NULL},
	{plastic_helicopter_hover, 8, NULL},
	{plastic_helicopter_hover, 8, NULL},
	{plastic_helicopter_hover, 8, NULL}
};
mmove_t plastic_helicopter_move_run = {
	4, 7, helicopter_frames_run, NULL
};

static mframe_t helicopter_frames_machinegun[] = {
	{plastic_helicopter_face, 0, NULL},
	{plastic_helicopter_face, 0, NULL},
	{plastic_helicopter_face, 0, plastic_helicopter_machineguns},
	{plastic_helicopter_face, 0, plastic_helicopter_machineguns},
	{plastic_helicopter_face, 0, plastic_helicopter_machineguns},
	{plastic_helicopter_face, 0, plastic_helicopter_machineguns},
	{plastic_helicopter_face, 0, NULL},
	{plastic_helicopter_face, 0, NULL}
};
mmove_t plastic_helicopter_move_machinegun = {
	8, 15, helicopter_frames_machinegun, plastic_helicopter_finish_attack
};

static mframe_t helicopter_frames_rocket[] = {
	{plastic_helicopter_face, 0, NULL},
	{plastic_helicopter_face, 0, NULL},
	{plastic_helicopter_face, 0, NULL},
	{plastic_helicopter_face, 0, NULL},
	{plastic_helicopter_face, 0, plastic_helicopter_rockets},
	{plastic_helicopter_face, 0, NULL},
	{plastic_helicopter_face, 0, NULL},
	{plastic_helicopter_face, 0, NULL}
};
mmove_t plastic_helicopter_move_rocket = {
	16, 23, helicopter_frames_rocket, plastic_helicopter_finish_attack
};

static mframe_t helicopter_frames_pain[] = {
	{plastic_helicopter_face, 0, NULL},
	{plastic_helicopter_face, 0, NULL},
	{plastic_helicopter_face, 0, NULL},
	{plastic_helicopter_face, 0, NULL}
};
mmove_t plastic_helicopter_move_pain = {
	24, 27, helicopter_frames_pain, plastic_helicopter_run
};

static qboolean
helicopter_live_enemy(edict_t *self)
{
	return self && self->inuse && self->health > 0 &&
		self->deadflag != DEAD_DEAD && !(self->svflags & SVF_NOCLIENT) &&
		self->enemy && self->enemy->inuse && self->enemy->health > 0;
}

static void
helicopter_project(edict_t *body, const vec3_t local, vec3_t projected)
{
	vec3_t forward, right, up;
	AngleVectors(body->s.angles, forward, right, up);
	VectorMA(body->s.origin, local[0], forward, projected);
	VectorMA(projected, -local[1], right, projected);
	VectorMA(projected, local[2], up, projected);
}

static void
helicopter_transform_direction(edict_t *body, const vec3_t local, vec3_t projected)
{
	vec3_t forward, right, up;
	AngleVectors(body->s.angles, forward, right, up);
	VectorScale(forward, local[0], projected);
	VectorMA(projected, -local[1], right, projected);
	VectorMA(projected, local[2], up, projected);
}

static float
helicopter_angle_delta(float angle, float previous)
{
	float delta = anglemod(angle) - anglemod(previous);
	if (delta > 180)
	{
		delta -= 360;
	}
	if (delta < -180)
	{
		delta += 360;
	}
	return delta;
}

/* Compose the body tilt with the rotor's own axis instead of adding Euler
 * angles. In particular the tail rotor keeps its sideways axle during a crash. */
static void
helicopter_rotor_angles(edict_t *rotor, edict_t *body)
{
	vec3_t local, forward, right, world_forward, world_right, base_right, base_up;
	vec3_t angles, alternate;
	float primary_distance = 0, alternate_distance = 0, delta;
	int i;
	VectorClear(local);
	local[rotor->style ? PITCH : YAW] = rotor->speed;
	AngleVectors(local, forward, right, NULL);
	helicopter_transform_direction(body, forward, world_forward);
	helicopter_transform_direction(body, right, world_right);
	vectoangles(world_forward, angles);
	angles[ROLL] = 0;
	AngleVectors(angles, NULL, base_right, base_up);
	angles[ROLL] = atan2f(-DotProduct(world_right, base_up),
		DotProduct(world_right, base_right)) * (180.0f / M_PI);
	/* vectoangles folds pitch at +/-90 degrees. Select the equivalent Euler
	 * branch nearest the previous snapshot so the tail rotor interpolates
	 * through its sideways rotation instead of flipping yaw and roll by 180. */
	VectorSet(alternate, 180 - angles[PITCH], angles[YAW] + 180, angles[ROLL] + 180);
	for (i = 0; i < 3; i++)
	{
		delta = helicopter_angle_delta(angles[i], rotor->s.angles[i]);
		primary_distance += delta * delta;
		delta = helicopter_angle_delta(alternate[i], rotor->s.angles[i]);
		alternate_distance += delta * delta;
	}
	for (i = 0; i < 3; i++)
	{
		rotor->s.angles[i] = anglemod(alternate_distance < primary_distance ?
			alternate[i] : angles[i]);
	}
}

static edict_t *
helicopter_rotor_body(edict_t *rotor)
{
	edict_t *body = rotor->owner;
	/* The pointer relationship also rejects an owner slot reused by a new enemy. */
	if (!body || !body->inuse || !body->classname ||
		(strcmp(body->classname, "monster_plastic_helicopter") &&
		 strcmp(body->classname, "vehicle_plastic_helicopter")) || !body->chain ||
		(!rotor->style && body->chain != rotor) ||
		(rotor->style && body->chain->chain != rotor))
	{
		G_FreeEdict(rotor);
		return NULL;
	}
	return body;
}

/* Called again after all physics so recycled edict slots and falling bodies
 * cannot leave an attachment one server frame behind its owner. */
void
plastic_helicopter_sync_rotor(edict_t *rotor)
{
	edict_t *body;
	vec3_t pivot;
	if (!rotor || !(body = helicopter_rotor_body(rotor)))
	{
		return;
	}
	rotor->svflags = body->svflags & SVF_NOCLIENT;
	rotor->s.renderfx = (rotor->s.renderfx & ~(RF_PP_FRIENDLY_COLOR | RF_PP_ENEMY_COLOR)) |
		(body->s.renderfx & (RF_PP_FRIENDLY_COLOR | RF_PP_ENEMY_COLOR));
	/* The client uses these fields to attach the static mesh to the
	 * interpolated body and interpolate spin in the rotor's local frame. */
	rotor->s.skinnum = body->s.number;
	rotor->s.frame = (int)anglemod(rotor->speed);
	if (rotor->style)
	{
		VectorSet(pivot, -88, 8, 16);
	}
	else
	{
		VectorSet(pivot, 0, 0, 48);
	}
	helicopter_project(body, pivot, rotor->s.origin);
	helicopter_rotor_angles(rotor, body);
	gi.linkentity(rotor);
}

void
plastic_helicopter_rotor_think(edict_t *rotor)
{
	edict_t *body;
	float power = 1;
	if (!rotor || !(body = helicopter_rotor_body(rotor)))
	{
		return;
	}
	if (body->deadflag == DEAD_DEAD)
	{
		power = Q_clamp(1 - (level.time - body->pain_debounce_time) / 2.5f, .12f, 1);
	}
	else if (body->think == PP_HelicopterThink)
	{
		power = body->accel;
	}
	if (!(body->svflags & SVF_NOCLIENT))
	{
		rotor->speed = anglemod(rotor->speed + (rotor->style ? 114 : 66) * power);
	}
	rotor->nextthink = level.time + FRAMETIME;
	plastic_helicopter_sync_rotor(rotor);
}

static qboolean
helicopter_step(edict_t *self, float yaw, float distance, float dz)
{
	vec3_t target;
	trace_t tr;
	float radians = yaw * (M_PI / 180.0f);
	VectorCopy(self->s.origin, target);
	target[0] += cosf(radians) * distance;
	target[1] += sinf(radians) * distance;
	target[2] += dz;
	tr = gi.trace(self->s.origin, self->mins, self->maxs, target,
		self, MASK_MONSTERSOLID);
	if (tr.startsolid || tr.allsolid || tr.fraction < 1)
	{
		return false;
	}
	/* Keep flying monsters from voluntarily entering water or lava. */
	target[2] += self->mins[2] + 1;
	if (gi.pointcontents(target) & MASK_WATER)
	{
		return false;
	}
	VectorCopy(tr.endpos, self->s.origin);
	self->groundentity = NULL;
	gi.linkentity(self);
	G_TouchTriggers(self);
	return true;
}

void
plastic_helicopter_stand(edict_t *self)
{
	self->monsterinfo.currentmove = &plastic_helicopter_move_stand;
}

void
plastic_helicopter_walk(edict_t *self)
{
	self->monsterinfo.currentmove = &plastic_helicopter_move_run;
}

void
plastic_helicopter_run(edict_t *self)
{
	self->monsterinfo.currentmove = (self->monsterinfo.aiflags & AI_STAND_GROUND) ?
		&plastic_helicopter_move_stand : &plastic_helicopter_move_run;
}

void
plastic_helicopter_idle(edict_t *self, float dist)
{
	float height;
	ai_stand(self, 0);
	if (!self->inuse || self->deadflag == DEAD_DEAD)
	{
		return;
	}
	height = self->pos1[2] + sinf(level.time * 2) * 3;
	helicopter_step(self, 0, 0, Q_clamp(height - self->s.origin[2], -1, 1));
}

void
plastic_helicopter_face(edict_t *self, float dist)
{
	vec3_t direction;
	if (helicopter_live_enemy(self) && visible(self, self->enemy))
	{
		VectorSubtract(self->enemy->s.origin, self->s.origin, direction);
		self->ideal_yaw = vectoyaw(direction);
		M_ChangeYaw(self);
	}
	self->s.angles[PITCH] *= .65f;
	self->s.angles[ROLL] *= .65f;
}

void
plastic_helicopter_hover(edict_t *self, float dist)
{
	vec3_t direction;
	float range, yaw, dz, height;
	qboolean seen;
	if (!self || self->health <= 0 || self->deadflag == DEAD_DEAD ||
		(self->svflags & SVF_NOCLIENT))
	{
		return;
	}
	if ((self->monsterinfo.aiflags & AI_COMBAT_POINT) && self->goalentity)
	{
		M_MoveToGoal(self, dist);
		return;
	}
	if (!helicopter_live_enemy(self))
	{
		if (self->movetarget)
		{
			self->enemy = NULL;
			self->goalentity = self->movetarget;
			ai_walk(self, dist);
		}
		else
		{
			ai_run(self, dist);
		}
		return;
	}
	if (ai_checkattack(self))
	{
		return;
	}
	seen = visible(self, self->enemy);
	if (seen)
	{
		VectorCopy(self->enemy->s.origin, self->monsterinfo.last_sighting);
		self->monsterinfo.aiflags &= ~AI_LOST_SIGHT;
	}
	VectorSubtract(self->monsterinfo.last_sighting, self->s.origin, direction);
	direction[2] = 0;
	range = VectorLength(direction);
	self->ideal_yaw = vectoyaw(direction);
	M_ChangeYaw(self);
	yaw = self->ideal_yaw;
	height = Q_clamp(self->enemy->s.origin[2] + self->enemy->viewheight + 144,
		self->pos1[2] - 48, self->pos1[2] + 160);
	dz = Q_clamp(height + sinf(level.time * 2) * 4 - self->s.origin[2], -5, 5);
	self->s.angles[ROLL] *= .7f;
	self->s.angles[PITCH] *= .7f;
	if (seen && range < 300)
	{
		yaw += 180;
		self->s.angles[PITCH] = -4;
	}
	else if (seen && range < 650)
	{
		yaw += self->monsterinfo.lefty ? 90 : -90;
		self->s.angles[ROLL] = self->monsterinfo.lefty ? -6 : 6;
	}
	else
	{
		self->s.angles[PITCH] = 4;
	}
	if (!helicopter_step(self, yaw, dist, dz))
	{
		self->monsterinfo.lefty = !self->monsterinfo.lefty;
		/* Allow climbing under an obstruction before trying the opposite flank. */
		if (!helicopter_step(self, yaw + 180, dist, dz))
		{
			helicopter_step(self, yaw, 0, dz);
		}
	}
}

/* Trace both the path from the body to the real muzzle and the complete shot.
 * The rotating model's local Y is the opposite of G_ProjectSource's right. */
static qboolean
helicopter_shot(edict_t *self, int side, qboolean rocket,
		vec3_t start, vec3_t direction)
{
	vec3_t local, target, forward;
	trace_t tr;
	float distance;
	if (!helicopter_live_enemy(self) || !visible(self, self->enemy))
	{
		return false;
	}
	VectorSet(local, rocket ? 30 : 64, side * (rocket ? 46 : 24), rocket ? -2 : -10);
	helicopter_project(self, local, start);
	VectorCopy(self->enemy->s.origin, target);
	target[2] += self->enemy->viewheight;
	VectorSubtract(target, start, direction);
	distance = VectorNormalize(direction);
	AngleVectors(self->s.angles, forward, NULL, NULL);
	if (distance < (rocket ? 320 : 48) || distance > 1800 ||
		DotProduct(direction, forward) < (rocket ? .80f : .65f))
	{
		return false;
	}
	tr = gi.trace(self->s.origin, NULL, NULL, start, self, MASK_SHOT);
	if (tr.startsolid || tr.allsolid || tr.fraction < 1)
	{
		return false;
	}
	tr = gi.trace(start, NULL, NULL, target, self, MASK_SHOT);
	return !tr.startsolid && !tr.allsolid && (tr.fraction == 1 || tr.ent == self->enemy ||
		(tr.ent && tr.ent == PP_HelicopterForPilot(self->enemy)));
}

void
plastic_helicopter_machineguns(edict_t *self)
{
	vec3_t start, direction;
	if (helicopter_shot(self, 1, false, start, direction))
	{
		monster_fire_bullet(self, start, direction, 5, 3,
			DEFAULT_BULLET_HSPREAD, DEFAULT_BULLET_VSPREAD,
			MZ2_HELICOPTER_MACHINEGUN_L);
	}
	if (helicopter_shot(self, -1, false, start, direction))
	{
		monster_fire_bullet(self, start, direction, 5, 3,
			DEFAULT_BULLET_HSPREAD, DEFAULT_BULLET_VSPREAD,
			MZ2_HELICOPTER_MACHINEGUN_R);
	}
}

void
plastic_helicopter_rockets(edict_t *self)
{
	vec3_t left, right, left_direction, right_direction;
	/* A defeated salvo stays defeated, including on a held animation frame. */
	if (!self || !self->count)
	{
		return;
	}
	self->count = 0;
	if (!helicopter_shot(self, 1, true, left, left_direction) ||
		!helicopter_shot(self, -1, true, right, right_direction))
	{
		return;
	}
	monster_fire_rocket(self, left, left_direction, 40, 600, MZ2_HELICOPTER_ROCKET_L);
	monster_fire_rocket(self, right, right_direction, 40, 600, MZ2_HELICOPTER_ROCKET_R);
}

void
plastic_helicopter_finish_attack(edict_t *self)
{
	self->monsterinfo.attack_finished = level.time + 1.3f;
	plastic_helicopter_run(self);
}

void
plastic_helicopter_attack(edict_t *self)
{
	vec3_t start, direction;
	qboolean rockets;
	if (!helicopter_live_enemy(self) ||
		level.time < self->monsterinfo.attack_finished ||
		self->monsterinfo.currentmove == &plastic_helicopter_move_machinegun ||
		self->monsterinfo.currentmove == &plastic_helicopter_move_rocket)
	{
		return;
	}
	rockets = level.time >= self->wait &&
		helicopter_shot(self, 1, true, start, direction) &&
		helicopter_shot(self, -1, true, start, direction);
	if (!rockets && !helicopter_shot(self, 1, false, start, direction) &&
		!helicopter_shot(self, -1, false, start, direction))
	{
		return;
	}
	self->monsterinfo.currentmove = rockets ? &plastic_helicopter_move_rocket :
		&plastic_helicopter_move_machinegun;
	self->monsterinfo.attack_state = AS_STRAIGHT;
	self->monsterinfo.attack_finished = level.time + 1;
	self->count = rockets ? 1 : 0;
	if (rockets)
	{
		self->wait = level.time + 4.5f;
	}
	VectorClear(self->velocity);
}

qboolean
plastic_helicopter_checkattack(edict_t *self)
{
	mmove_t *before;
	if (!self)
	{
		return false;
	}
	before = self->monsterinfo.currentmove;
	plastic_helicopter_attack(self);
	return self->monsterinfo.currentmove != before;
}

void
plastic_helicopter_pain(edict_t *self, edict_t *other, float kick, int damage)
{
	if (self->deadflag == DEAD_DEAD || damage < 30 || level.time < self->pain_debounce_time)
	{
		return;
	}
	self->pain_debounce_time = level.time + 2;
	gi.sound(self, CHAN_VOICE, gi.soundindex("bosshovr/bhvpain1.wav"), 1, ATTN_NORM, 0);
	if (skill->value < SKILL_HARDPLUS)
	{
		self->count = 0;
		self->monsterinfo.attack_finished = level.time + 1;
		self->monsterinfo.currentmove = &plastic_helicopter_move_pain;
	}
}

static void
helicopter_crash_explosion(edict_t *self, float x, float y, float z)
{
	vec3_t local, origin;
	VectorSet(local, x + crandom() * 12, y + crandom() * 12, z);
	helicopter_project(self, local, origin);
	gi.WriteByte(svc_temp_entity);
	gi.WriteByte(TE_EXPLOSION1);
	gi.WritePosition(origin);
	gi.multicast(self->s.origin, MULTICAST_PVS);
}

static void
helicopter_free_rotors(edict_t *self)
{
	edict_t *main = self->chain, *tail;
	if (!main || !main->inuse || main->owner != self)
	{
		self->chain = NULL;
		return;
	}
	tail = main->chain;
	if (tail && tail->inuse && tail->owner == self)
	{
		G_FreeEdict(tail);
	}
	G_FreeEdict(main);
	self->chain = NULL;
}

static void
helicopter_begin_crash_burst(edict_t *self)
{
	self->s.sound = 0;
	self->solid = SOLID_NOT;
	self->movetype = MOVETYPE_NONE;
	self->touch = NULL;
	VectorClear(self->velocity);
	VectorClear(self->avelocity);
	self->count = 0;
	self->think = plastic_helicopter_crash_burst_think;
	self->nextthink = level.time + FRAMETIME;
	gi.linkentity(self);
}

void
plastic_helicopter_crash_burst_think(edict_t *self)
{
	helicopter_crash_explosion(self, 14, 20, 12);
	helicopter_crash_explosion(self, -18, -22, 16);
	if (!(self->count & 1))
	{
		helicopter_crash_explosion(self, 0, 0, 28);
	}
	if (++self->count >= 4)
	{
		helicopter_free_rotors(self);
		G_FreeEdict(self);
		return;
	}
	self->nextthink = level.time + FRAMETIME;
}

void
plastic_helicopter_crash_touch(edict_t *self, edict_t *other,
		cplane_t *plane, csurface_t *surface)
{
	/* Contact with any solid ends the fall; a deep void uses the timeout. */
	if (self->deadflag == DEAD_DEAD && other && other->solid != SOLID_TRIGGER)
	{
		helicopter_begin_crash_burst(self);
	}
}

void
plastic_helicopter_crash_fall_think(edict_t *self)
{
	if (level.time >= self->delay)
	{
		helicopter_crash_explosion(self, -12, 0, 24);
		self->delay = level.time + .2f;
	}
	if (self->groundentity || level.time >= self->wait)
	{
		helicopter_begin_crash_burst(self);
		return;
	}
	self->nextthink = level.time + FRAMETIME;
}

void
plastic_helicopter_die(edict_t *self, edict_t *inflictor, edict_t *attacker,
		int damage, vec3_t point)
{
	if (self->deadflag == DEAD_DEAD)
	{
		return;
	}
	self->deadflag = DEAD_DEAD;
	self->takedamage = DAMAGE_NO;
	self->count = 0;
	self->s.sound = 0;
	self->s.frame = 28;
	self->flags &= ~FL_FLY;
	self->svflags |= SVF_DEADMONSTER;
	self->movetype = MOVETYPE_TOSS;
	self->groundentity = NULL;
	self->velocity[2] = -120;
	VectorSet(self->avelocity, 18, 24, 25);
	self->pain_debounce_time = level.time;
	self->delay = level.time;
	self->wait = level.time + 2.5f;
	self->touch = plastic_helicopter_crash_touch;
	self->think = plastic_helicopter_crash_fall_think;
	self->nextthink = level.time + FRAMETIME;
	gi.sound(self, CHAN_VOICE, gi.soundindex("bosshovr/bhvdeth1.wav"), 1, ATTN_NORM, 0);
	gi.linkentity(self);
}

static void
helicopter_spawn_rotors(edict_t *self)
{
	edict_t *main = G_Spawn(), *tail = G_Spawn();
	self->chain = main;
	main->chain = tail;
	main->classname = "plastic_helicopter_main_rotor";
	tail->classname = "plastic_helicopter_tail_rotor";
	main->owner = tail->owner = self;
	tail->style = 1;
	main->movetype = tail->movetype = MOVETYPE_NONE;
	main->solid = tail->solid = SOLID_NOT;
	main->s.modelindex = gi.modelindex("models/monsters/plastic_helicopter/main_rotor.md2");
	tail->s.modelindex = gi.modelindex("models/monsters/plastic_helicopter/tail_rotor.md2");
	main->think = tail->think = plastic_helicopter_rotor_think;
	plastic_helicopter_rotor_think(main);
	plastic_helicopter_rotor_think(tail);
	VectorCopy(main->s.origin, main->s.old_origin);
	VectorCopy(tail->s.origin, tail->s.old_origin);
}

static void
helicopter_precache_weapons(void)
{
	gi.soundindex("weapons/machgf1b.wav");
	gi.soundindex("weapons/rocklf1a.wav");
	gi.soundindex("weapons/rockfly.wav");
	gi.soundindex("weapons/rocklr1b.wav");
	gi.modelindex("models/objects/rocket/tris.md2");
}

/* QUAKED monster_plastic_helicopter (0.76 0.62 0.39) (-72 -56 -32) (72 56 48) Ambush Trigger_Spawn Sight
 * Tan molded toy helicopter, 500 health. Four paired machinegun shots per
 * burst; two rockets per salvo. Place airborne with room for 184-unit rotors.
 * Crashes under gravity, then explodes on contact. Supports normal triggers.
 * Use a combattarget to fly to a point_combat before engaging.
 */
void
SP_monster_plastic_helicopter(edict_t *self)
{
	if (deathmatch->value)
	{
		G_FreeEdict(self);
		return;
	}
	self->movetype = MOVETYPE_STEP;
	self->solid = SOLID_BBOX;
	self->s.modelindex = gi.modelindex("models/monsters/plastic_helicopter/body.md2");
	VectorSet(self->mins, -72, -56, -32);
	VectorSet(self->maxs, 72, 56, 48);
	VectorCopy(self->s.origin, self->pos1);
	VectorCopy(self->s.origin, self->monsterinfo.last_sighting);
	self->health = 500;
	self->gib_health = -200;
	self->mass = 500;
	self->yaw_speed = 7;
	self->viewheight = 16;
	self->flags |= FL_NO_KNOCKBACK;
	self->monsterinfo.scale = 1;
	self->monsterinfo.lefty = randk() & 1;
	self->pain = plastic_helicopter_pain;
	self->die = plastic_helicopter_die;
	self->monsterinfo.stand = plastic_helicopter_stand;
	self->monsterinfo.walk = plastic_helicopter_walk;
	self->monsterinfo.run = plastic_helicopter_run;
	self->monsterinfo.attack = plastic_helicopter_attack;
	self->monsterinfo.checkattack = plastic_helicopter_checkattack;
	self->s.sound = gi.soundindex("bosshovr/bhvengn1.wav");
	gi.soundindex("bosshovr/bhvpain1.wav");
	gi.soundindex("bosshovr/bhvdeth1.wav");
	helicopter_precache_weapons();
	plastic_helicopter_stand(self);
	gi.linkentity(self);
	flymonster_start(self);

	/* Hide all three pieces immediately for trigger-spawned helicopters. */
	if (self->spawnflags & 2)
	{
		self->svflags |= SVF_NOCLIENT;
	}
	helicopter_spawn_rotors(self);
}

qboolean
PP_HelicopterLanded(edict_t *helicopter)
{
	vec3_t below;
	trace_t tr;
	if (helicopter->velocity[2] > 10)
	{
		return false;
	}
	VectorCopy(helicopter->s.origin, below);
	below[2] -= 3;
	tr = gi.trace(helicopter->s.origin, helicopter->mins, helicopter->maxs,
		below, helicopter, MASK_PLAYERSOLID);
	return !tr.startsolid && tr.fraction < 1 && tr.plane.normal[2] > .7f;
}

edict_t *
PP_HelicopterForPilot(const edict_t *pilot)
{
	edict_t *helicopter = pilot->client ? pilot->target_ent : NULL;
	return helicopter && helicopter->inuse && helicopter->think == PP_HelicopterThink &&
		helicopter->activator == pilot ? helicopter : NULL;
}

edict_t *
PP_HelicopterBoardingTarget(edict_t *pilot)
{
	edict_t *nearest = NULL;
	float best = 112 * 112;
	vec3_t eye;

	if (!pilot->inuse || !pilot->client || pilot->client->tank || pilot->client->jeep ||
		(pilot->client->ps.pmove.pm_flags & PMF_ON_LADDER) ||
		pilot->movetype != MOVETYPE_WALK || pilot->health <= 0 || pilot->deadflag ||
		pilot->client->resp.spectator || pilot->client->coop_rescue.bleedout_frame ||
		Coop_IsIncapacitated(pilot) || pilot->client->grenade_time ||
		pilot->client->ps.stats[STAT_COOP_RESCUE] == COOP_RESCUE_IN_REACH ||
		level.intermissiontime || PP_HelicopterForPilot(pilot))
	{
		return NULL;
	}

	VectorCopy(pilot->s.origin, eye);
	eye[2] += pilot->viewheight;
	for (int i = game.maxclients + 1; i < globals.num_edicts; i++)
	{
		edict_t *helicopter = &g_edicts[i];
		vec3_t delta;
		float distance;
		trace_t tr;

		if (!helicopter->inuse || helicopter->think != PP_HelicopterThink || helicopter->activator)
		{
			continue;
		}
		VectorSubtract(helicopter->s.origin, pilot->s.origin, delta);
		distance = DotProduct(delta, delta);
		if (distance >= best || !PP_HelicopterLanded(helicopter))
		{
			continue;
		}
		tr = gi.trace(eye, NULL, NULL, helicopter->s.origin, pilot, MASK_PLAYERSOLID);
		if (!tr.startsolid && (tr.fraction == 1 || tr.ent == helicopter))
		{
			best = distance;
			nearest = helicopter;
		}
	}
	return nearest;
}

qboolean
PP_HelicopterTryBoard(edict_t *pilot)
{
	edict_t *helicopter = PP_HelicopterBoardingTarget(pilot);
	if (!helicopter)
	{
		return false;
	}

	helicopter->activator = pilot;
	pilot->target_ent = helicopter;
	helicopter->s.renderfx |= RF_PP_PLAYER_COLOR;
	helicopter->s.skinnum = pilot - g_edicts - 1;
	VectorCopy(pilot->s.origin, helicopter->pos1);
	VectorCopy(helicopter->s.angles, helicopter->move_angles);
	PP_HelicopterEnterPlayer(pilot, helicopter);
	return true;
}

static qboolean
helicopter_exit_point(edict_t *helicopter, edict_t *pilot, qboolean forced, vec3_t exitpoint)
{
	/* Use standing player bounds even when the pilot was crouched on entry. */
	static const int exit_yaws[] = {90, -90, 135, -135, 45, -45, 180, 0};
	vec3_t mins = {-16, -16, -24}, maxs = {16, 16, 32};
	vec3_t angles = {0, 0, 0}, forward, point, below;
	trace_t tr;
	int i;

	for (i = 0; i < sizeof(exit_yaws) / sizeof(exit_yaws[0]); i++)
	{
		/* Favor the left and right doors, then try the rest of the perimeter. */
		angles[YAW] = helicopter->s.angles[YAW] + exit_yaws[i];
		AngleVectors(angles, forward, NULL, NULL);
		VectorMA(helicopter->s.origin, 124, forward, point);
		tr = gi.trace(helicopter->s.origin, mins, maxs, point, helicopter, MASK_PLAYERSOLID);
		if (tr.startsolid || tr.fraction < 1)
		{
			continue;
		}
		VectorCopy(point, below);
		below[2] -= 40;
		tr = gi.trace(point, mins, maxs, below, pilot, MASK_PLAYERSOLID);
		if (!tr.startsolid && (forced || (tr.fraction < 1 && tr.plane.normal[2] > .7f)))
		{
			VectorCopy(tr.endpos, exitpoint);
			return true;
		}
	}

	if (forced)
	{
		VectorCopy(helicopter->s.origin, point);
		point[2] += helicopter->maxs[2] - mins[2] + 4;
		tr = gi.trace(helicopter->s.origin, mins, maxs, point, helicopter, MASK_PLAYERSOLID);
		if (!tr.startsolid && tr.fraction == 1)
		{
			VectorCopy(point, exitpoint);
			return true;
		}

		VectorCopy(helicopter->s.origin, point);
		point[2] += helicopter->mins[2] - maxs[2] - 4;
		tr = gi.trace(helicopter->s.origin, mins, maxs, point, helicopter, MASK_PLAYERSOLID);
		if (!tr.startsolid && tr.fraction == 1)
		{
			VectorCopy(point, exitpoint);
			return true;
		}

		for (i = 0; i < sizeof(exit_yaws) / sizeof(exit_yaws[0]); i++)
		{
			angles[YAW] = helicopter->s.angles[YAW] + exit_yaws[i];
			AngleVectors(angles, forward, NULL, NULL);
			VectorMA(helicopter->s.origin, 88, forward, point);
			tr = gi.trace(helicopter->s.origin, mins, maxs, point, helicopter, MASK_PLAYERSOLID);
			if (tr.startsolid || tr.fraction < 1)
			{
				continue;
			}
			VectorCopy(point, below);
			below[2] -= 40;
			tr = gi.trace(point, mins, maxs, below, pilot, MASK_PLAYERSOLID);
			if (!tr.startsolid)
			{
				VectorCopy(tr.endpos, exitpoint);
				return true;
			}
		}

		/* An emergency exit in a confined space can use the boarding position. */
		tr = gi.trace(helicopter->pos1, mins, maxs, helicopter->pos1, pilot, MASK_PLAYERSOLID);
		if (!tr.startsolid)
		{
			VectorCopy(helicopter->pos1, exitpoint);
			return true;
		}
	}
	return false;
}

static void
helicopter_clear_pilot(edict_t *helicopter)
{
	helicopter->activator = NULL;
	helicopter->s.renderfx &= ~RF_PP_PLAYER_COLOR;
	helicopter->s.skinnum = 0;
	VectorClear(helicopter->movedir);
}

qboolean
PP_HelicopterExit(edict_t *pilot, qboolean forced)
{
	edict_t *helicopter = PP_HelicopterForPilot(pilot);
	vec3_t exitpoint;
	if (!helicopter)
	{
		return false;
	}
	if (!forced && !PP_HelicopterLanded(helicopter))
	{
		gi.centerprintf(pilot, "Land the helicopter before exiting.\n");
		return false;
	}
	if (!helicopter_exit_point(helicopter, pilot, forced, exitpoint))
	{
		if (!forced)
		{
			gi.centerprintf(pilot, "Land somewhere with room to exit.\n");
			return false;
		}
		VectorCopy(helicopter->s.origin, exitpoint);
	}

	helicopter_clear_pilot(helicopter);
	pilot->target_ent = NULL;
	PP_HelicopterRestorePlayer(pilot, exitpoint);
	return true;
}

static void
helicopter_pilot_fire(edict_t *helicopter, const vec3_t viewangles, qboolean rockets)
{
	vec3_t forward, camera, target, local, muzzle, direction;
	edict_t *pilot = helicopter->activator;
	trace_t tr;
	int side;

	if (fabsf(helicopter_angle_delta(viewangles[YAW], helicopter->s.angles[YAW])) > 65)
	{
		return;
	}

	AngleVectors(viewangles, forward, NULL, NULL);
	PP_HelicopterCamera(helicopter, viewangles, camera);
	VectorMA(camera, 8192, forward, target);
	tr = gi.trace(camera, NULL, NULL, target, helicopter, MASK_SHOT);
	VectorSubtract(tr.endpos, camera, direction);
	VectorMA(camera, fmaxf(224, VectorLength(direction)), forward, target);

	for (side = -1; side <= 1; side += 2)
	{
		int flash;
		VectorSet(local, rockets ? 30 : 64, side * (rockets ? 46 : 24), rockets ? -2 : -10);
		helicopter_project(helicopter, local, muzzle);
		tr = gi.trace(helicopter->s.origin, NULL, NULL, muzzle, helicopter, MASK_SHOT);
		if (tr.startsolid || tr.fraction < 1)
		{
			continue;
		}
		VectorSubtract(target, muzzle, direction);
		VectorNormalize(direction);
		if (rockets)
		{
			fire_mounted_rocket(helicopter, pilot, muzzle, direction, 58, 760, 108, 50);
			flash = side > 0 ? MZ2_HELICOPTER_ROCKET_L : MZ2_HELICOPTER_ROCKET_R;
			helicopter->wait = level.time + 1;
		}
		else
		{
			fire_mounted_bullet(helicopter, pilot, muzzle, direction, 9, 3, 180, 180, MOD_MACHINEGUN);
			flash = side > 0 ? MZ2_HELICOPTER_MACHINEGUN_L : MZ2_HELICOPTER_MACHINEGUN_R;
			helicopter->delay = level.time + FRAMETIME;
		}
		gi.WriteByte(svc_muzzleflash2);
		gi.WriteShort(helicopter - g_edicts);
		gi.WriteByte(flash);
		gi.multicast(muzzle, MULTICAST_PVS);
		if (pilot && pilot->client && pilot->client->spawn_protect_framenum)
		{
			pilot->client->spawn_protect_framenum = 0;
		}
	}
}

void
PP_HelicopterPilotCommand(edict_t *helicopter, const usercmd_t *cmd, const vec3_t viewangles)
{
	VectorSet(helicopter->movedir, Q_clamp(cmd->forwardmove / 200.0f, -1, 1),
		Q_clamp(cmd->sidemove / 200.0f, -1, 1), Q_clamp(cmd->upmove / 200.0f, -1, 1));
	VectorCopy(viewangles, helicopter->move_angles);
	helicopter->last_move_time = level.time;

	if ((cmd->buttons & BUTTON_ATTACK) && level.time >= helicopter->delay)
	{
		helicopter_pilot_fire(helicopter, viewangles, false);
	}
	if ((cmd->buttons & BUTTON_ADS) && level.time >= helicopter->wait)
	{
		helicopter_pilot_fire(helicopter, viewangles, true);
	}
}

static float
helicopter_approach(float current, float target, float rate)
{
	return current + Q_clamp(target - current, -rate * FRAMETIME, rate * FRAMETIME);
}

static void
helicopter_tilt(edict_t *helicopter, int axis, float desired)
{
	/* A damped spring lets the airframe swing through level after a maneuver. */
	helicopter->avelocity[axis] += (desired - helicopter->s.angles[axis]) * 20 * FRAMETIME;
	helicopter->avelocity[axis] *= .72f;
	helicopter->s.angles[axis] += helicopter->avelocity[axis] * FRAMETIME;
}

void
PP_HelicopterThink(edict_t *self)
{
	edict_t *pilot = self->activator;
	qboolean landed = PP_HelicopterLanded(self);
	qboolean powered;
	vec3_t input, yaw, forward, right, desired, horizontal;
	float target_z, pitch = 0, roll = 0, yaw_step = 0;

	self->nextthink = level.time + FRAMETIME;
	if (pilot && PP_HelicopterForPilot(pilot) != self)
	{
		helicopter_clear_pilot(self);
		pilot = NULL;
	}
	if (pilot && (!pilot->inuse || !pilot->client ||
		(!Coop_HasSavedBody(pilot) && (pilot->health <= 0 || pilot->deadflag))))
	{
		if (pilot->inuse && pilot->client)
		{
			PP_HelicopterExit(pilot, true);
		}
		else
		{
			helicopter_clear_pilot(self);
		}
		pilot = NULL;
	}
	/* A saved co-op pilot slot can be reserved while its player reconnects. */
	powered = pilot && pilot->inuse && pilot->client && pilot->client->pers.connected;
	self->accel = helicopter_approach(self->accel, powered ? 1 : 0, powered ? 1.8f : .8f);
	self->s.sound = self->accel > .12f ? gi.soundindex("bosshovr/bhvengn1.wav") : 0;
	VectorClear(input);
	if (powered && level.time - self->last_move_time < .35f)
	{
		VectorCopy(self->movedir, input);
		yaw_step = Q_clamp(helicopter_angle_delta(self->move_angles[YAW], self->s.angles[YAW]) * .35f,
			-110 * FRAMETIME, 110 * FRAMETIME);
		self->s.angles[YAW] = anglemod(self->s.angles[YAW] + yaw_step);
	}

	VectorClear(desired);
	target_z = landed ? 0 : -110;
	if (powered && (!landed || input[2] > 0))
	{
		float phase = level.time * 2.8f + self->s.number;
		VectorSet(yaw, 0, self->s.angles[YAW], 0);
		AngleVectors(yaw, forward, right, NULL);
		VectorScale(forward, input[0] * 380, desired);
		VectorMA(desired, input[1] * 310, right, desired);
		if (VectorLength(desired) > 380)
		{
			VectorNormalize(desired);
			VectorScale(desired, 380, desired);
		}
		target_z = input[2] * (input[2] < 0 ? 155 : 210) + sinf(phase) * 6;
		pitch = 29 * input[0] - DotProduct(self->velocity, forward) * .022f + cosf(phase) * 1.5f;
		roll = 27 * input[1] - DotProduct(self->velocity, right) * .024f - yaw_step * .9f + sinf(phase) * 2;
	}

	VectorSet(horizontal, desired[0] - self->velocity[0], desired[1] - self->velocity[1], 0);
	if (VectorNormalize(horizontal) > 290 * FRAMETIME)
	{
		VectorMA(self->velocity, 290 * FRAMETIME, horizontal, self->velocity);
	}
	else
	{
		self->velocity[0] = desired[0];
		self->velocity[1] = desired[1];
	}
	self->velocity[2] = helicopter_approach(self->velocity[2], target_z, 320);
	helicopter_tilt(self, PITCH, Q_clamp(pitch, -32, 32));
	helicopter_tilt(self, ROLL, Q_clamp(roll, -34, 34));
	if (landed && input[2] <= 0)
	{
		VectorClear(self->velocity);
		return;
	}

	SV_FlyMove(self, FRAMETIME, MASK_PLAYERSOLID);
	if (self->inuse)
	{
		gi.linkentity(self);
	}
}

void
PP_HelicopterDie(edict_t *self, edict_t *inflictor, edict_t *attacker, int damage, vec3_t point)
{
	if (self->activator)
	{
		self->svflags |= SVF_DEADMONSTER;
		gi.linkentity(self);
		PP_HelicopterExit(self->activator, true);
	}
	plastic_helicopter_die(self, inflictor, attacker, damage, point);
}

/* QUAKED vehicle_plastic_helicopter (.3 .6 .3) (-66 -66 -30) (66 66 40)
 * Flyable helicopter. Place on an open pad with room for the rotors and for
 * players to board. Optional health sets hull strength (default 450).
 */
void
SP_vehicle_plastic_helicopter(edict_t *self)
{
	self->movetype = MOVETYPE_NONE;
	self->solid = SOLID_BBOX;
	self->clipmask = MASK_PLAYERSOLID;
	self->s.modelindex = gi.modelindex("models/monsters/plastic_helicopter/body.md2");
	self->s.renderfx = RF_PP_FRIENDLY_COLOR;
	VectorSet(self->mins, -66, -66, -30);
	VectorSet(self->maxs, 66, 66, 40);
	self->health = self->health > 0 ? self->health : 450;
	self->max_health = self->health;
	self->mass = 500;
	self->flags |= FL_NO_KNOCKBACK;
	self->takedamage = DAMAGE_YES;
	self->accel = self->wait = self->delay = 0;
	self->die = PP_HelicopterDie;
	self->think = PP_HelicopterThink;
	self->nextthink = level.time + FRAMETIME;
	gi.soundindex("bosshovr/bhvengn1.wav");
	gi.soundindex("bosshovr/bhvdeth1.wav");
	helicopter_precache_weapons();
	gi.linkentity(self);
	helicopter_spawn_rotors(self);
}
