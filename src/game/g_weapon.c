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
 * Weapon support functions.
 *
 * =======================================================================
 */

#include "header/local.h"
#include "header/bot_combat.h"

/*
 * This is a support routine used when a client is firing
 * a non-instant attack weapon.  It checks to see if a
 * monster's dodge function should be called.
 */
void
check_dodge(edict_t *self, vec3_t start, vec3_t dir, int speed)
{
	vec3_t end;
	vec3_t v;
	trace_t tr;
	float eta;

	if (!self)
	{
		return;
	}

	/* easy mode only ducks one quarter the time */
	if (skill->value == SKILL_EASY)
	{
		if (random() > 0.25)
		{
			return;
		}
	}

	VectorMA(start, 8192, dir, end);
	tr = gi.trace(start, NULL, NULL, end, self, MASK_SHOT);

	if ((tr.ent) && (tr.ent->svflags & SVF_MONSTER) && (tr.ent->health > 0) &&
		(tr.ent->monsterinfo.dodge) && infront(tr.ent, self))
	{
		VectorSubtract(tr.endpos, start, v);
		eta = (VectorLength(v) - tr.ent->maxs[0]) / speed;
		tr.ent->monsterinfo.dodge(tr.ent, self, eta);
	}
}

/*
 * Used for all impact (hit/punch/slash) attacks
 */
qboolean
fire_hit(edict_t *self, vec3_t aim, int damage, int kick)
{
	trace_t tr;
	vec3_t forward, right, up;
	vec3_t v;
	vec3_t point;
	float range;
	vec3_t dir;

	if (!self)
	{
		return false;
	}

	/* Lazarus: Paranoia check */
	if (!self->enemy)
	{
		return false;
	}

	/* see if enemy is in range */
	VectorSubtract(self->enemy->s.origin, self->s.origin, dir);
	range = VectorLength(dir);

	if (range > aim[0])
	{
		return false;
	}

	if ((aim[1] > self->mins[0]) && (aim[1] < self->maxs[0]))
	{
		/* the hit is straight on so back the
		   range up to the edge of their bbox */
		range -= self->enemy->maxs[0];
	}
	else
	{
		/* this is a side hit so adjust the "right"
		   value out to the edge of their bbox */
		if (aim[1] < 0)
		{
			aim[1] = self->enemy->mins[0];
		}
		else
		{
			aim[1] = self->enemy->maxs[0];
		}
	}

	VectorMA(self->s.origin, range, dir, point);

	tr = gi.trace(self->s.origin, NULL, NULL, point, self, MASK_SHOT);

	if (tr.fraction < 1)
	{
		if (!tr.ent->takedamage)
		{
			return false;
		}

		/* if it will hit any client/monster
		   then hit the one we wanted to hit */
		if ((tr.ent->svflags & SVF_MONSTER) || (tr.ent->client))
		{
			tr.ent = self->enemy;
		}
	}

	AngleVectors(self->s.angles, forward, right, up);
	VectorMA(self->s.origin, range, forward, point);
	VectorMA(point, aim[1], right, point);
	VectorMA(point, aim[2], up, point);
	VectorSubtract(point, self->enemy->s.origin, dir);

	/* do the damage */
	T_Damage(tr.ent, self, self, dir, point, vec3_origin, damage,
			kick / 2, DAMAGE_NO_KNOCKBACK, MOD_HIT);

	if (!(tr.ent->svflags & SVF_MONSTER) && (!tr.ent->client))
	{
		return false;
	}

	/* do our special form of knockback here */
	VectorMA(self->enemy->absmin, 0.5, self->enemy->size, v);
	VectorSubtract(v, point, v);
	VectorNormalize(v);
	VectorMA(self->enemy->velocity, kick, v, self->enemy->velocity);

	if (self->enemy->velocity[2] > 0)
	{
		self->enemy->groundentity = NULL;
	}

	return true;
}

/*
 * This is an internal support routine
 * used for bullet/pellet based weapons.
 */
static void
fire_lead_from(edict_t *self, edict_t *attacker, vec3_t start, vec3_t aimdir, int damage, int kick,
		int te_impact, int hspread, int vspread, int mod)
{
	trace_t tr;
	vec3_t dir;
	vec3_t forward, right, up;
	vec3_t end;
	float r;
	float u;
	vec3_t water_start;
	qboolean water = false;
	int content_mask = MASK_SHOT | MASK_WATER;

	if (!self)
	{
		return;
	}

	tr = gi.trace(self->s.origin, NULL, NULL, start, self, MASK_SHOT);

	if (!(tr.fraction < 1.0))
	{
		vectoangles(aimdir, dir);
		AngleVectors(dir, forward, right, up);

		r = crandom() * hspread;
		u = crandom() * vspread;
		VectorMA(start, 8192, forward, end);
		VectorMA(end, r, right, end);
		VectorMA(end, u, up, end);

		if (gi.pointcontents(start) & MASK_WATER)
		{
			water = true;
			VectorCopy(start, water_start);
			content_mask &= ~MASK_WATER;
		}

		tr = LagComp_Trace(self, start, NULL, NULL, end, self, content_mask);

		/* see if we hit water */
		if (tr.contents & MASK_WATER)
		{
			int color;

			water = true;
			VectorCopy(tr.endpos, water_start);

			if (!VectorCompare(start, tr.endpos))
			{
				if (tr.contents & CONTENTS_WATER)
				{
					if (strcmp(tr.surface->name, "*brwater") == 0)
					{
						color = SPLASH_BROWN_WATER;
					}
					else
					{
						color = SPLASH_BLUE_WATER;
					}
				}
				else if (tr.contents & CONTENTS_SLIME)
				{
					color = SPLASH_SLIME;
				}
				else if (tr.contents & CONTENTS_LAVA)
				{
					color = SPLASH_LAVA;
				}
				else
				{
					color = SPLASH_UNKNOWN;
				}

				if (color != SPLASH_UNKNOWN)
				{
					gi.WriteByte(svc_temp_entity);
					gi.WriteByte(TE_SPLASH);
					gi.WriteByte(8);
					gi.WritePosition(tr.endpos);
					gi.WriteDir(tr.plane.normal);
					gi.WriteByte(color);
					gi.multicast(tr.endpos, MULTICAST_PVS);
				}

				/* change bullet's course when it enters water */
				VectorSubtract(end, start, dir);
				vectoangles(dir, dir);
				AngleVectors(dir, forward, right, up);
				r = crandom() * hspread * 2;
				u = crandom() * vspread * 2;
				VectorMA(water_start, 8192, forward, end);
				VectorMA(end, r, right, end);
				VectorMA(end, u, up, end);
			}

			/* re-trace ignoring water this time */
			tr = LagComp_Trace(self, water_start, NULL, NULL, end, self, MASK_SHOT);
		}
	}

	if (attacker->svflags & SVF_BOT)
		BotCombat_RecordHitscan(attacker, mod, &tr);

	/* send gun puff / flash */
	if (!((tr.surface) && (tr.surface->flags & SURF_SKY)))
	{
		if (tr.fraction < 1.0)
		{
			if (tr.ent->takedamage)
			{
				T_Damage(tr.ent, self, attacker, aimdir, tr.endpos, tr.plane.normal,
						damage, kick, DAMAGE_BULLET, mod);
			}
			else
			{
				if (tr.surface && strncmp(tr.surface->name, "sky", 3) != 0)
				{
					gi.WriteByte(svc_temp_entity);
					gi.WriteByte(te_impact);
					gi.WritePosition(tr.endpos);
					gi.WriteDir(tr.plane.normal);
					gi.multicast(tr.endpos, MULTICAST_PVS);

					if (attacker->client)
					{
						PlayerNoise(attacker, tr.endpos, PNOISE_IMPACT);
					}
				}
			}
		}
	}

	/* if went through water, determine
	   where the end and make a bubble trail */
	if (water)
	{
		vec3_t pos;

		VectorSubtract(tr.endpos, water_start, dir);
		VectorNormalize(dir);
		VectorMA(tr.endpos, -2, dir, pos);

		if (gi.pointcontents(pos) & MASK_WATER)
		{
			VectorCopy(pos, tr.endpos);
		}
		else
		{
			tr = gi.trace(pos, NULL, NULL, water_start, tr.ent, MASK_WATER);
		}

		VectorAdd(water_start, tr.endpos, pos);
		VectorScale(pos, 0.5, pos);

		gi.WriteByte(svc_temp_entity);
		gi.WriteByte(TE_BUBBLETRAIL);
		gi.WritePosition(water_start);
		gi.WritePosition(tr.endpos);
		gi.multicast(pos, MULTICAST_PVS);
	}
}

void
fire_lead(edict_t *self, vec3_t start, vec3_t aimdir, int damage, int kick,
		int te_impact, int hspread, int vspread, int mod)
{
	fire_lead_from(self, self, start, aimdir, damage, kick, te_impact, hspread, vspread, mod);
}

void
fire_mounted_bullet(edict_t *mount, edict_t *attacker, vec3_t start, vec3_t aimdir,
		int damage, int kick, int hspread, int vspread, int mod)
{
	fire_lead_from(mount, attacker, start, aimdir, damage, kick, TE_GUNSHOT, hspread, vspread, mod);
}

/*
 * Fires a single round.  Used for machinegun and
 * chaingun.  Would be fine for pistols, rifles, etc....
 */
void
fire_bullet(edict_t *self, vec3_t start, vec3_t aimdir, int damage,
		int kick, int hspread, int vspread, int mod)
{
	if (!self)
	{
		return;
	}

	fire_lead(self, start, aimdir, damage, kick, TE_GUNSHOT, hspread,
			vspread, mod);
}

/*
 * Fires a precise hitscan round without angle quantization.
 * Used for sniper rifles where accuracy is critical.
 * Takes pre-computed forward/right/up vectors to avoid vectoangles precision loss.
 */
void
fire_bullet_precise(edict_t *self, vec3_t start, vec3_t forward, vec3_t right,
		vec3_t up, int damage, int kick, int hspread, int vspread, int mod)
{
	trace_t tr;
	vec3_t end;
	vec3_t dir;
	float r, u;
	vec3_t water_start;
	qboolean water = false;
	int content_mask = MASK_SHOT | MASK_WATER;

	if (!self)
	{
		return;
	}

	tr = gi.trace(self->s.origin, NULL, NULL, start, self, MASK_SHOT);

	if (!(tr.fraction < 1.0))
	{
		r = crandom() * hspread;
		u = crandom() * vspread;
		VectorMA(start, 8192, forward, end);
		VectorMA(end, r, right, end);
		VectorMA(end, u, up, end);

		if (gi.pointcontents(start) & MASK_WATER)
		{
			water = true;
			VectorCopy(start, water_start);
			content_mask &= ~MASK_WATER;
		}

		tr = LagComp_Trace(self, start, NULL, NULL, end, self, content_mask);

		/* see if we hit water */
		if (tr.contents & MASK_WATER)
		{
			int color;

			water = true;
			VectorCopy(tr.endpos, water_start);

			if (!VectorCompare(start, tr.endpos))
			{
				if (tr.contents & CONTENTS_WATER)
				{
					if (strcmp(tr.surface->name, "*brwater") == 0)
					{
						color = SPLASH_BROWN_WATER;
					}
					else
					{
						color = SPLASH_BLUE_WATER;
					}
				}
				else if (tr.contents & CONTENTS_SLIME)
				{
					color = SPLASH_SLIME;
				}
				else if (tr.contents & CONTENTS_LAVA)
				{
					color = SPLASH_LAVA;
				}
				else
				{
					color = SPLASH_UNKNOWN;
				}

				if (color != SPLASH_UNKNOWN)
				{
					gi.WriteByte(svc_temp_entity);
					gi.WriteByte(TE_SPLASH);
					gi.WriteByte(8);
					gi.WritePosition(tr.endpos);
					gi.WriteDir(tr.plane.normal);
					gi.WriteByte(color);
					gi.multicast(tr.endpos, MULTICAST_PVS);
				}

				/* change bullet's course when it enters water */
				r = crandom() * hspread * 2;
				u = crandom() * vspread * 2;
				VectorMA(water_start, 8192, forward, end);
				VectorMA(end, r, right, end);
				VectorMA(end, u, up, end);
			}

			/* re-trace ignoring water this time */
			tr = LagComp_Trace(self, water_start, NULL, NULL, end, self, MASK_SHOT);
		}
	}

	if (self->svflags & SVF_BOT)
		BotCombat_RecordHitscan(self, mod, &tr);

	/* send gun puff / flash */
	if (!((tr.surface) && (tr.surface->flags & SURF_SKY)))
	{
		if (tr.fraction < 1.0)
		{
			if (tr.ent->takedamage)
			{
				VectorSubtract(end, start, dir);
				VectorNormalize(dir);
				T_Damage(tr.ent, self, self, dir, tr.endpos, tr.plane.normal,
						damage, kick, DAMAGE_BULLET, mod);
			}
			else
			{
				if (tr.surface && strncmp(tr.surface->name, "sky", 3) != 0)
				{
					gi.WriteByte(svc_temp_entity);
					gi.WriteByte(TE_GUNSHOT);
					gi.WritePosition(tr.endpos);
					gi.WriteDir(tr.plane.normal);
					gi.multicast(tr.endpos, MULTICAST_PVS);

					if (self->client)
					{
						PlayerNoise(self, tr.endpos, PNOISE_IMPACT);
					}
				}
			}
		}
	}

	/* if went through water, determine
	   where the end and make a bubble trail */
	if (water)
	{
		vec3_t pos;

		VectorSubtract(tr.endpos, water_start, dir);
		VectorNormalize(dir);
		VectorMA(tr.endpos, -2, dir, pos);

		if (gi.pointcontents(pos) & MASK_WATER)
		{
			VectorCopy(pos, tr.endpos);
		}
		else
		{
			tr = gi.trace(pos, NULL, NULL, water_start, tr.ent, MASK_WATER);
		}

		VectorAdd(water_start, tr.endpos, pos);
		VectorScale(pos, 0.5, pos);

		gi.WriteByte(svc_temp_entity);
		gi.WriteByte(TE_BUBBLETRAIL);
		gi.WritePosition(water_start);
		gi.WritePosition(tr.endpos);
		gi.multicast(pos, MULTICAST_PVS);
	}
}

/*
 * Shoots shotgun pellets. Used
 * by shotgun and super shotgun.
 */
void
fire_shotgun(edict_t *self, vec3_t start, vec3_t aimdir, int damage,
		int kick, int hspread, int vspread, int count, int mod)
{
	int i;

	if (!self)
	{
		return;
	}

	for (i = 0; i < count; i++)
	{
		fire_lead(self, start, aimdir, damage, kick, TE_SHOTGUN,
				hspread, vspread, mod);
	}
}

/*
 * Fires a single blaster bolt.
 * Used by the blaster and hyper blaster.
 */
void
blaster_touch(edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	int mod;

	if (!self || !other) /* plane and surf can be NULL */
	{
		G_FreeEdict(self);
		return;
	}

	if (other == self->owner)
	{
		return;
	}

	if (surf && (surf->flags & SURF_SKY))
	{
		G_FreeEdict(self);
		return;
	}

	if (self->owner && self->owner->client)
	{
		PlayerNoise(self->owner, self->s.origin, PNOISE_IMPACT);
	}

	if (other->takedamage)
	{
		if (self->spawnflags & 1)
		{
			mod = MOD_HYPERBLASTER;
		}
		else
		{
			mod = MOD_BLASTER;
		}

		if (plane)
		{
			T_Damage(other, self, self->owner, self->velocity, self->s.origin,
					plane->normal, self->dmg, 1, DAMAGE_ENERGY, mod);
		}
		else
		{
			T_Damage(other, self, self->owner, self->velocity, self->s.origin,
					vec3_origin, self->dmg, 1, DAMAGE_ENERGY, mod);
		}
	}
	else
	{
		gi.WriteByte(svc_temp_entity);
		gi.WriteByte(TE_BLASTER);
		gi.WritePosition(self->s.origin);

		if (!plane)
		{
			gi.WriteDir(vec3_origin);
		}
		else
		{
			gi.WriteDir(plane->normal);
		}

		gi.multicast(self->s.origin, MULTICAST_PVS);
	}

	G_FreeEdict(self);
}

void
fire_blaster(edict_t *self, vec3_t start, vec3_t dir, int damage,
		int speed, int effect, qboolean hyper)
{
	edict_t *bolt;
	trace_t tr;

	if (!self)
	{
		return;
	}

	VectorNormalize(dir);

	bolt = G_Spawn();
	bolt->svflags = SVF_DEADMONSTER;

	/* yes, I know it looks weird that projectiles are deadmonsters
	   what this means is that when prediction is used against the object
	   (blaster/hyperblaster shots), the player won't be solid clipped against
	   the object.  Right now trying to run into a firing hyperblaster
	   is very jerky since you are predicted 'against' the shots. */
	VectorCopy(start, bolt->s.origin);
	VectorCopy(start, bolt->s.old_origin);
	vectoangles(dir, bolt->s.angles);
	VectorScale(dir, speed, bolt->velocity);
	bolt->movetype = MOVETYPE_FLYMISSILE;
	bolt->clipmask = MASK_SHOT;
	bolt->solid = SOLID_BBOX;
	bolt->s.effects |= effect;
	bolt->s.renderfx |= RF_NOSHADOW;
	VectorClear(bolt->mins);
	VectorClear(bolt->maxs);
	bolt->s.modelindex = gi.modelindex("models/objects/laser/tris.md2");
	bolt->s.sound = gi.soundindex("misc/lasfly.wav");
	bolt->owner = self;
	bolt->touch = blaster_touch;
	bolt->nextthink = level.time + 2;
	bolt->think = G_FreeEdict;
	bolt->dmg = damage;
	bolt->classname = "bolt";

	if (hyper)
	{
		bolt->spawnflags = 1;
	}

	gi.linkentity(bolt);

	if (self->client)
	{
		check_dodge(self, bolt->s.origin, dir, speed);
	}

	tr = gi.trace(self->s.origin, NULL, NULL, bolt->s.origin, bolt, MASK_SHOT);

	if (tr.fraction < 1.0)
	{
		VectorMA(bolt->s.origin, -10, dir, bolt->s.origin);
		bolt->touch(bolt, tr.ent, NULL, NULL);
	}
}

static void
Grenade_Blast(edict_t *ent, int direct_mod, int splash_mod)
{
	vec3_t origin;
	qboolean surface_blast = ent->groundentity || splash_mod == MOD_PROX_MINE;

	if (ent->owner && ent->owner->client)
	{
		PlayerNoise(ent->owner, ent->s.origin, PNOISE_IMPACT);
	}

	if (ent->enemy)
	{
		float points;
		vec3_t v;
		vec3_t dir;

		VectorAdd(ent->enemy->mins, ent->enemy->maxs, v);
		VectorMA(ent->enemy->s.origin, 0.5, v, v);
		VectorSubtract(ent->s.origin, v, v);
		points = ent->dmg - 0.5 * VectorLength(v);
		VectorSubtract(ent->enemy->s.origin, ent->s.origin, dir);

		T_Damage(ent->enemy, ent, ent->owner, dir, ent->s.origin, vec3_origin,
				(int)points, (int)points, DAMAGE_RADIUS, direct_mod);
	}

	T_RadiusDamage(ent, ent->owner, ent->dmg, ent->enemy, ent->dmg_radius, splash_mod);

	VectorMA(ent->s.origin, -0.02, ent->velocity, origin);
	gi.WriteByte(svc_temp_entity);

	if (ent->waterlevel)
	{
		if (surface_blast)
		{
			gi.WriteByte(TE_GRENADE_EXPLOSION_WATER);
		}
		else
		{
			gi.WriteByte(TE_ROCKET_EXPLOSION_WATER);
		}
	}
	else
	{
		if (surface_blast)
		{
			gi.WriteByte(TE_GRENADE_EXPLOSION);
		}
		else
		{
			gi.WriteByte(TE_ROCKET_EXPLOSION);
		}
	}

	gi.WritePosition(origin);
	gi.multicast(ent->s.origin, MULTICAST_PHS);

	G_FreeEdict(ent);
}

void
Grenade_Explode(edict_t *ent)
{
	if (ent)
	{
		qboolean hand = (ent->spawnflags & 1) != 0;
		Grenade_Blast(ent, hand ? MOD_HANDGRENADE : MOD_GRENADE,
			(ent->spawnflags & 2) ? MOD_HELD_GRENADE : (hand ? MOD_HG_SPLASH : MOD_G_SPLASH));
	}
}

void
Grenade_Touch(edict_t *ent, edict_t *other, cplane_t *plane /* unused */, csurface_t *surf)
{
	if (!ent || !other) /* plane is unused, surf can be NULL */
	{
		G_FreeEdict(ent);
		return;
	}

	if (other == ent->owner)
	{
		return;
	}

	if (surf && (surf->flags & SURF_SKY))
	{
		G_FreeEdict(ent);
		return;
	}

	if (!other->takedamage)
	{
		if (ent->spawnflags & 1)
		{
			if (random() > 0.5)
			{
				gi.sound(ent, CHAN_VOICE, gi.soundindex(
								"weapons/hgrenb1a.wav"), 1, ATTN_NORM, 0);
			}
			else
			{
				gi.sound(ent, CHAN_VOICE, gi.soundindex(
								"weapons/hgrenb2a.wav"), 1, ATTN_NORM, 0);
			}
		}
		else
		{
			gi.sound(ent, CHAN_VOICE, gi.soundindex(
							"weapons/grenlb1b.wav"), 1, ATTN_NORM, 0);
		}

		return;
	}

	ent->enemy = other;
	Grenade_Explode(ent);
}

void
fire_grenade(edict_t *self, vec3_t start, vec3_t aimdir, int damage, int speed,
		float timer, float damage_radius)
{
	edict_t *grenade;
	vec3_t dir;
	vec3_t forward, right, up;

	if (!self)
	{
		return;
	}

	vectoangles(aimdir, dir);
	AngleVectors(dir, forward, right, up);

	grenade = G_Spawn();
	VectorCopy(start, grenade->s.origin);
	VectorScale(aimdir, speed, grenade->velocity);
	VectorMA(grenade->velocity, 200 + crandom() * 10.0, up, grenade->velocity);
	VectorMA(grenade->velocity, crandom() * 10.0, right, grenade->velocity);
	VectorSet(grenade->avelocity, 300, 300, 300);
	grenade->movetype = MOVETYPE_BOUNCE;
	grenade->clipmask = MASK_SHOT;
	grenade->solid = SOLID_BBOX;
	grenade->s.effects |= EF_GRENADE;
	VectorClear(grenade->mins);
	VectorClear(grenade->maxs);
	grenade->s.modelindex = gi.modelindex("models/objects/grenade/tris.md2");
	grenade->owner = self;
	grenade->touch = Grenade_Touch;
	grenade->nextthink = level.time + timer;
	grenade->think = Grenade_Explode;
	grenade->dmg = damage;
	grenade->dmg_radius = damage_radius;
	grenade->classname = "grenade";

	gi.linkentity(grenade);
}

void
fire_grenade2(edict_t *self, vec3_t start, vec3_t aimdir, int damage,
		int speed, float timer, float damage_radius, qboolean held)
{
	edict_t *grenade;
	vec3_t dir;
	vec3_t forward, right, up;

	if (!self)
	{
		return;
	}

	vectoangles(aimdir, dir);
	AngleVectors(dir, forward, right, up);

	grenade = G_Spawn();
	VectorCopy(start, grenade->s.origin);
	VectorScale(aimdir, speed, grenade->velocity);
	VectorMA(grenade->velocity, 200 + crandom() * 10.0, up, grenade->velocity);
	VectorMA(grenade->velocity, crandom() * 10.0, right, grenade->velocity);
	VectorSet(grenade->avelocity, 300, 300, 300);
	grenade->movetype = MOVETYPE_BOUNCE;
	grenade->clipmask = MASK_SHOT;
	grenade->solid = SOLID_BBOX;
	grenade->s.effects |= EF_GRENADE;
	VectorClear(grenade->mins);
	VectorClear(grenade->maxs);
	grenade->s.modelindex = gi.modelindex("models/objects/grenade2/tris.md2");
	grenade->owner = self;
	grenade->touch = Grenade_Touch;
	grenade->nextthink = level.time + timer;
	grenade->think = Grenade_Explode;
	grenade->dmg = damage;
	grenade->dmg_radius = damage_radius;
	grenade->classname = "hgrenade";

	if (held)
	{
		grenade->spawnflags = 3;
	}
	else
	{
		grenade->spawnflags = 1;
	}

	grenade->s.sound = gi.soundindex("weapons/hgrenc1b.wav");

	if (timer <= 0.0)
	{
		Grenade_Explode(grenade);
	}
	else
	{
		gi.sound(self, CHAN_WEAPON, gi.soundindex(
						"weapons/hgrent1a.wav"), 1, ATTN_NORM, 0);
		gi.linkentity(grenade);
	}
}

#define PROX_MINE_TRIGGER_RADIUS 108.0f
/* Any hit sets off a planted mine: a shot, a blast, fire. */
#define PROX_MINE_HEALTH 1
#define PROX_MINE_HALF_SIZE 4.0f

void ProximityMine_Detonate(edict_t *mine);

static qboolean
ProximityMine_Hostile(const edict_t *mine, edict_t *target)
{
	if (!target->inuse || target == mine->owner || target->health <= 0 ||
		!target->takedamage)
	{
		return false;
	}

	if (target->client)
	{
		return deathmatch->value && !target->client->resp.spectator &&
			!OnSameTeam(mine->owner, target);
	}

	if (target->activator && target->activator->client)
	{
		if (target->activator == mine->owner)
		{
			return false;
		}
		return deathmatch->value && !target->activator->client->resp.spectator &&
			!OnSameTeam(mine->owner, target->activator);
	}

	return (target->svflags & SVF_MONSTER) && !(target->monsterinfo.aiflags & AI_GOOD_GUY);
}

static qboolean
ProximityMine_UpdateMount(edict_t *mine)
{
	edict_t *surface = mine->target_ent;
	vec3_t forward, right, up, normal;

	if (!surface)
	{
		return true;
	}
	if (!surface->inuse || surface->solid != SOLID_BSP || surface->s.modelindex != mine->count)
	{
		return false;
	}

	AngleVectors(surface->s.angles, forward, right, up);
	VectorCopy(surface->s.origin, mine->s.origin);
	VectorMA(mine->s.origin, mine->pos1[0], forward, mine->s.origin);
	VectorMA(mine->s.origin, mine->pos1[1], right, mine->s.origin);
	VectorMA(mine->s.origin, mine->pos1[2], up, mine->s.origin);
	VectorScale(forward, mine->pos2[0], normal);
	VectorMA(normal, mine->pos2[1], right, normal);
	VectorMA(normal, mine->pos2[2], up, normal);
	vectoangles(normal, mine->s.angles);
	gi.linkentity(mine);
	return true;
}

void
ProximityMine_Think(edict_t *mine)
{
	edict_t *nearby[MAX_EDICTS];
	vec3_t mins, maxs;
	int count;

	if (!mine->owner || !mine->owner->inuse || !ProximityMine_UpdateMount(mine))
	{
		G_FreeEdict(mine);
		return;
	}

	mine->nextthink = level.time + FRAMETIME;
	if (level.time < mine->delay)
	{
		return;
	}

	/* The second model skin lights the detector when the mine is armed. */
	mine->s.skinnum = 1;
	for (int i = 0; i < 3; i++)
	{
		mins[i] = mine->s.origin[i] - PROX_MINE_TRIGGER_RADIUS;
		maxs[i] = mine->s.origin[i] + PROX_MINE_TRIGGER_RADIUS;
	}
	count = gi.BoxEdicts(mins, maxs, nearby, ARRLEN(nearby), AREA_SOLID);
	for (int i = 0; i < count; i++)
	{
		edict_t *target = nearby[i];
		vec3_t offset;

		if (!ProximityMine_Hostile(mine, target))
		{
			continue;
		}
		VectorAdd(target->mins, target->maxs, offset);
		VectorMA(target->s.origin, 0.5f, offset, offset);
		VectorSubtract(offset, mine->s.origin, offset);
		if (DotProduct(offset, offset) <= PROX_MINE_TRIGGER_RADIUS * PROX_MINE_TRIGGER_RADIUS &&
			CanDamage(target, mine))
		{
			ProximityMine_Detonate(mine);
			return;
		}
	}
}

void
ProximityMine_Detonate(edict_t *mine)
{
	/* Out of its own blast; other mines in range are set off by it. */
	mine->takedamage = DAMAGE_NO;
	mine->enemy = NULL;
	mine->waterlevel = (gi.pointcontents(mine->s.origin) & MASK_WATER) != 0;
	Grenade_Blast(mine, MOD_PROX_MINE, MOD_PROX_MINE);
}

/* Shot or caught in a blast. It goes off a frame later, so a chain of mines
 * goes off one after another and no blast recurses into the next. The
 * player who set it off owns the blast and its kills. */
void
ProximityMine_Die(edict_t *mine, edict_t *inflictor, edict_t *attacker,
		int damage, vec3_t point)
{
	(void)inflictor;
	(void)damage;
	(void)point;

	mine->takedamage = DAMAGE_NO;
	if (attacker && attacker->inuse && attacker->client)
	{
		mine->owner = attacker;
	}
	mine->think = ProximityMine_Detonate;
	mine->nextthink = level.time + FRAMETIME;
}

void
ProximityMine_Touch(edict_t *mine, edict_t *other, cplane_t *plane, csurface_t *surface)
{
	if (surface && (surface->flags & SURF_SKY))
	{
		G_FreeEdict(mine);
		return;
	}
	if (!plane || VectorCompare(plane->normal, vec3_origin) || other == mine->owner)
	{
		return;
	}

	/* The model's mounting face is perpendicular to local X. Leave a little
	 * clearance so the detector and the blast traces start outside the brush. */
	VectorMA(mine->s.origin, 0.5f, plane->normal, mine->s.origin);
	vectoangles(plane->normal, mine->s.angles);
	VectorClear(mine->velocity);
	VectorClear(mine->avelocity);
	mine->movetype = MOVETYPE_NONE;
	/* Shootable, but clipped like a corpse: shots, projectiles and blasts
	 * hit it, players and monsters walk over it, and client prediction never
	 * sees it as solid. */
	mine->solid = SOLID_BBOX;
	mine->svflags |= SVF_DEADMONSTER;
	VectorSet(mine->mins, -PROX_MINE_HALF_SIZE, -PROX_MINE_HALF_SIZE, -PROX_MINE_HALF_SIZE);
	VectorSet(mine->maxs, PROX_MINE_HALF_SIZE, PROX_MINE_HALF_SIZE, PROX_MINE_HALF_SIZE);
	mine->takedamage = DAMAGE_YES;
	mine->health = PROX_MINE_HEALTH;
	mine->die = ProximityMine_Die;
	mine->touch = NULL;
	mine->delay = level.time + mine->wait;
	mine->nextthink = level.time + FRAMETIME;
	mine->think = ProximityMine_Think;

	if (other && other != g_edicts && other->solid == SOLID_BSP)
	{
		vec3_t forward, right, up, offset;

		mine->target_ent = other;
		mine->count = other->s.modelindex;
		AngleVectors(other->s.angles, forward, right, up);
		VectorSubtract(mine->s.origin, other->s.origin, offset);
		VectorSet(mine->pos1, DotProduct(offset, forward), DotProduct(offset, right),
			DotProduct(offset, up));
		VectorSet(mine->pos2, DotProduct(plane->normal, forward), DotProduct(plane->normal, right),
			DotProduct(plane->normal, up));
	}

	gi.linkentity(mine);
	gi.sound(mine, CHAN_VOICE, gi.soundindex("weapons/hgrenb1a.wav"), 1, ATTN_NORM, 0);
}

qboolean
fire_proximity_mine(edict_t *owner, vec3_t start, vec3_t aimdir,
		const pp_throwable_params_t *params, int damage)
{
	vec3_t eye;
	trace_t trace;
	edict_t *mine;

	VectorCopy(owner->s.origin, eye);
	eye[2] += owner->viewheight;
	trace = gi.trace(eye, NULL, NULL, start, owner, MASK_SOLID);
	if (trace.startsolid)
	{
		return false;
	}

	mine = G_SpawnOptional();
	if (!mine)
	{
		return false;
	}

	mine->classname = "proximity_mine";
	mine->owner = owner;
	mine->dmg = damage;
	mine->dmg_radius = params->radius;
	mine->wait = params->arm_delay_sec;
	mine->s.modelindex = gi.modelindex(PP_PROX_MINE_MODEL);
	mine->solid = SOLID_BBOX;
	mine->movetype = MOVETYPE_TOSS;
	mine->clipmask = MASK_SOLID;
	mine->touch = ProximityMine_Touch;
	mine->think = G_FreeEdict;
	mine->nextthink = level.time + 8.0f;
	VectorCopy(trace.endpos, mine->s.origin);
	VectorCopy(trace.endpos, mine->s.old_origin);
	VectorScale(aimdir, params->speed, mine->velocity);
	mine->velocity[2] += 140;
	VectorSet(mine->avelocity, 480, 120, 240);
	gi.sound(owner, CHAN_WEAPON, gi.soundindex("weapons/hgrent1a.wav"), 1, ATTN_NORM, 0);

	if (trace.fraction < 1.0f)
	{
		ProximityMine_Touch(mine, trace.ent, &trace.plane, trace.surface);
	}
	else
	{
		gi.linkentity(mine);
	}
	return true;
}

void
PP_RemoveOwnedMines(edict_t *owner)
{
	edict_t *mine = NULL;

	while ((mine = G_Find(mine, FOFS(classname), "proximity_mine")) != NULL)
	{
		if (mine->owner == owner)
		{
			G_FreeEdict(mine);
		}
	}
}

void
Mortar_Explode(edict_t *ent)
{
	vec3_t origin;

	if (!ent)
	{
		return;
	}

	if (ent->owner && ent->owner->client)
	{
		PlayerNoise(ent->owner, ent->s.origin, PNOISE_IMPACT);
	}

	if (ent->enemy && ent->enemy->takedamage)
	{
		T_Damage(ent->enemy, ent, ent->owner, ent->velocity, ent->s.origin,
				vec3_origin, ent->dmg, 0, 0, MOD_MORTAR);
	}

	T_RadiusDamage(ent, ent->owner, ent->dmg, ent->enemy, ent->dmg_radius,
			MOD_MORTAR);

	VectorMA(ent->s.origin, -0.02, ent->velocity, origin);
	gi.WriteByte(svc_temp_entity);
	gi.WriteByte(TE_MORTAR_EXPLOSION);
	gi.WritePosition(origin);
	gi.multicast(ent->s.origin, MULTICAST_PHS);

	G_FreeEdict(ent);
}

void
Mortar_Touch(edict_t *ent, edict_t *other, cplane_t *plane /* unused */, csurface_t *surf)
{
	if (!ent || !other) /* plane is unused, surf can be NULL */
	{
		G_FreeEdict(ent);
		return;
	}

	if (other == ent->owner)
	{
		return;
	}

	if (surf && (surf->flags & SURF_SKY))
	{
		G_FreeEdict(ent);
		return;
	}

	ent->enemy = other;
	Mortar_Explode(ent);
}

/*
 * The mortar is an indirect-fire strike, not a lobbed grenade. The shell
 * leaves the barrel straight up and vanishes into the sky; a new shell then
 * falls straight down onto the ground under the crosshair, always
 * MORTAR_IMPACT_TIME after the shot, wherever that is. The incoming whistle
 * plays where it will land and ends at impact, which warns whoever stands
 * there.
 *
 * Sky and func_mortar_sky both define the overhead boundary. A roof below
 * that boundary intercepts a launch and shelters targets under it.
 */
#define MORTAR_RANGE 8192.0f
#define MORTAR_RISE_SPEED 1500.0f
#define MORTAR_RISE_TIME 0.3f
#define MORTAR_FALL_SPEED 1200.0f
#define MORTAR_DROP_HEIGHT 1000.0f
#define MORTAR_IMPACT_TIME 1.6f
#define MORTAR_WHISTLE_TIME 1.3f /* length of weapons/mortar_whistle.wav */
#define MORTAR_OVERSHOOT 4.0f /* aim into the ground to touch it on the impact frame */
#define MORTAR_MAX_ROOFS 4

static qboolean
Mortar_TraceUp(vec3_t start, edict_t *ignore, vec3_t hit)
{
	edict_t *volumes[MAX_EDICTS];
	trace_t tr;
	vec3_t top, mins, maxs;
	int count, i;
	qboolean sky;

	VectorCopy(start, top);
	top[2] += MORTAR_RANGE;
	tr = gi.trace(start, NULL, NULL, top, ignore, MASK_SOLID);
	VectorCopy(tr.endpos, hit);
	sky = tr.fraction == 1.0f || (tr.surface && (tr.surface->flags & SURF_SKY));
	if (tr.startsolid || tr.fraction == 0.0f)
	{
		return sky;
	}

	/* Search only the clear vertical segment, so a brush above solid cover
	 * cannot override that cover. BoxEdicts uses padded bounds. */
	count = gi.BoxEdicts(start, hit, volumes, ARRLEN(volumes), AREA_TRIGGERS);
	for (i = 0; i < count; i++)
	{
		edict_t *volume = volumes[i];
		float bottom;

		if (!volume->classname || strcmp(volume->classname, "func_mortar_sky"))
		{
			continue;
		}

		VectorAdd(volume->s.origin, volume->mins, mins);
		VectorAdd(volume->s.origin, volume->maxs, maxs);
		bottom = Q_max(start[2], mins[2]);
		if (start[0] < mins[0] || start[0] > maxs[0] ||
				start[1] < mins[1] || start[1] > maxs[1] ||
				start[2] > maxs[2] || bottom > hit[2])
		{
			continue;
		}

		hit[2] = bottom;
		sky = true;
	}

	return sky;
}

/*
 * Moves point up onto the top of any roofs above it, so it is the spot a shell
 * falling from the sky would hit, and returns the room above that spot.
 */
static float
Mortar_LandOnRoofs(edict_t *ignore, vec3_t point)
{
	trace_t tr;
	vec3_t hit, inside;
	int roof, step;

	for (roof = 0; roof < MORTAR_MAX_ROOFS; roof++)
	{
		if (Mortar_TraceUp(point, ignore, hit))
		{
			return hit[2] - point[2];
		}

		/* Climb through the roof, then come back down onto its top. */
		VectorCopy(hit, inside);
		inside[2] += 2.0f;

		for (step = 0; step < 32 && (gi.pointcontents(inside) & MASK_SOLID); step++)
		{
			inside[2] += 16.0f;
		}

		if (step == 32)
		{
			/* No open space above it: burst under the roof instead. */
			VectorCopy(hit, point);
			return 0;
		}

		tr = gi.trace(inside, NULL, NULL, hit, ignore, MASK_SOLID);
		VectorCopy(tr.endpos, point);
	}

	return 0;
}

/* Ground point under where the shooter is aiming. */
void
Mortar_FindTarget(edict_t *self, vec3_t eye, vec3_t aimdir, vec3_t target)
{
	trace_t tr;
	vec3_t end, from;

	VectorMA(eye, MORTAR_RANGE, aimdir, end);
	tr = gi.trace(eye, NULL, NULL, end, self, MASK_SHOT);
	VectorCopy(tr.endpos, from);

	if (tr.fraction < 1.0f && !(tr.surface && (tr.surface->flags & SURF_SKY)) &&
			tr.plane.normal[2] >= 0.7f && !(tr.ent && tr.ent->client))
	{
		/* Floor or gentle slope: land right there. */
		VectorCopy(tr.endpos, target);
		return;
	}

	if (tr.fraction < 1.0f)
	{
		/* Wall, sky or a body: step back out of it, then drop to the floor. */
		VectorMA(tr.endpos, -8.0f, aimdir, from);
	}

	VectorCopy(from, end);
	end[2] -= MORTAR_RANGE;
	tr = gi.trace(from, NULL, NULL, end, self, MASK_SOLID);
	VectorCopy(tr.endpos, target);
}

/* Shortly before impact: the shell falls in from above the target. */
void
Mortar_Drop(edict_t *ent)
{
	float height;

	if (!ent)
	{
		return;
	}

	/* ent->speed holds the room above the landing spot. Thinks run on whole
	   frames, so fall from just high enough to land at the impact time. The
	   landing spot sits just above the ground; aiming slightly below it makes
	   the shell touch the ground on the impact frame, not the frame after. */
	height = MORTAR_FALL_SPEED * (ent->timestamp - level.time) - MORTAR_OVERSHOOT;

	if (height > ent->speed)
	{
		height = ent->speed;
	}

	if (height < 1.0f)
	{
		Mortar_Explode(ent);
		return;
	}

	ent->s.origin[2] += height;
	VectorCopy(ent->s.origin, ent->s.old_origin);
	VectorSet(ent->velocity, 0, 0, -MORTAR_FALL_SPEED);
	VectorSet(ent->avelocity, 0, 0, 300);
	ent->s.angles[PITCH] = 90; /* nose down */
	ent->movetype = MOVETYPE_FLYMISSILE;
	ent->clipmask = MASK_SHOT;
	ent->solid = SOLID_BBOX;
	ent->s.effects |= EF_GRENADE;
	ent->s.modelindex = gi.modelindex("models/objects/grenade/tris.md2");
	ent->touch = Mortar_Touch;
	/* Fallback in case it never touches anything. */
	ent->think = Mortar_Explode;
	ent->nextthink = ent->timestamp + 0.5f;
	gi.linkentity(ent);
}

/* The incoming whistle where the shell will land, ending at impact. */
void
Mortar_Whistle(edict_t *ent)
{
	if (!ent)
	{
		return;
	}

	gi.positioned_sound(ent->s.origin, ent, CHAN_AUTO,
			gi.soundindex("weapons/mortar_whistle.wav"), 1, ATTN_NORM, 0);

	if (ent->speed < 1.0f)
	{
		/* No room to fall: burst there on time. */
		ent->think = Mortar_Explode;
		ent->nextthink = ent->timestamp;
		return;
	}

	ent->think = Mortar_Drop;
	ent->nextthink = ent->timestamp - ent->speed / MORTAR_FALL_SPEED;

	if (ent->nextthink < level.time + FRAMETIME)
	{
		ent->nextthink = level.time + FRAMETIME;
	}
}

void
fire_mortar(edict_t *self, vec3_t start, vec3_t eye, vec3_t aimdir,
		int damage, float damage_radius)
{
	edict_t *shell, *strike;
	vec3_t hit;
	float rise, room;
	qboolean sky;

	if (!self)
	{
		return;
	}

	/* The visible shot goes straight up. */
	shell = G_Spawn();
	VectorCopy(start, shell->s.origin);
	VectorCopy(start, shell->s.old_origin);
	VectorSet(shell->velocity, 0, 0, MORTAR_RISE_SPEED);
	VectorSet(shell->avelocity, 0, 0, 300);
	shell->s.angles[PITCH] = -90; /* nose up */
	shell->s.effects |= EF_GRENADE;
	shell->s.modelindex = gi.modelindex("models/objects/grenade/tris.md2");
	shell->owner = self;

	sky = Mortar_TraceUp(start, self, hit);
	rise = (hit[2] - start[2]) / MORTAR_RISE_SPEED;

	if (!sky)
	{
		/* Fired under a roof: the shell hits it and explodes there. */
		shell->movetype = MOVETYPE_FLYMISSILE;
		shell->clipmask = MASK_SHOT;
		shell->solid = SOLID_BBOX;
		shell->touch = Mortar_Touch;
		shell->think = Mortar_Explode; /* fallback */
		shell->nextthink = level.time + rise + 0.5f;
		shell->dmg = damage;
		shell->dmg_radius = damage_radius;
		shell->classname = "mortar";
		gi.linkentity(shell);
		return;
	}

	/* Under the sky: up out of sight, through anything in the way. */
	shell->movetype = MOVETYPE_NOCLIP;
	shell->solid = SOLID_NOT;
	shell->classname = "mortar_launch";
	shell->think = G_FreeEdict;
	shell->nextthink = level.time +
		(rise > MORTAR_RISE_TIME ? MORTAR_RISE_TIME :
		 rise > FRAMETIME ? rise : FRAMETIME);
	gi.linkentity(shell);

	/* The strike: an invisible marker where it will land, until it falls. */
	strike = G_Spawn();
	Mortar_FindTarget(self, eye, aimdir, strike->s.origin);
	room = Mortar_LandOnRoofs(self, strike->s.origin);
	strike->speed = (room > MORTAR_DROP_HEIGHT + 8.0f ?
			MORTAR_DROP_HEIGHT + 8.0f : room) - 8.0f;
	strike->movetype = MOVETYPE_NONE;
	strike->solid = SOLID_NOT;
	strike->owner = self;
	strike->dmg = damage;
	strike->dmg_radius = damage_radius;
	strike->classname = "mortar";
	strike->timestamp = level.time + MORTAR_IMPACT_TIME;
	strike->think = Mortar_Whistle;
	strike->nextthink = strike->timestamp - MORTAR_WHISTLE_TIME;
	gi.linkentity(strike);
}

void
PP_ClearOwnedMortars(edict_t *owner)
{
	int i;

	if (!owner || !g_edicts)
	{
		return;
	}

	for (i = 1 + game.maxclients; i < globals.num_edicts; i++)
	{
		edict_t *ent = &g_edicts[i];

		if (!ent->inuse || ent->owner != owner || !ent->classname)
		{
			continue;
		}
		if (strcmp(ent->classname, "mortar") == 0 ||
			strcmp(ent->classname, "mortar_launch") == 0)
		{
			G_FreeEdict(ent);
		}
	}
}

void
rocket_touch(edict_t *ent, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	vec3_t origin;
	edict_t *attacker;
	int n;

	if (!ent || !other) /* plane and surf can be NULL */
	{
		G_FreeEdict(ent);
		return;
	}

	if (other == ent->owner)
	{
		return;
	}

	if (surf && (surf->flags & SURF_SKY))
	{
		G_FreeEdict(ent);
		return;
	}

	attacker = ent->owner;
	if (ent->activator)
	{
		/* The hull is the collision owner. Keep credit with the pilot who fired. */
		edict_t *pilot = ent->activator;
		attacker = (pilot->inuse && pilot->client && pilot->client->pers.connected) ?
			pilot : &g_edicts[0];
	}
	if (attacker && attacker->client)
	{
		PlayerNoise(attacker, ent->s.origin, PNOISE_IMPACT);
	}

	/* calculate position for the explosion entity */
	VectorMA(ent->s.origin, -0.02, ent->velocity, origin);

	if (other->takedamage)
	{
		if (plane)
		{
			T_Damage(other, ent, attacker, ent->velocity, ent->s.origin,
					plane->normal, ent->dmg, 0, 0, MOD_ROCKET);
		}
		else
		{
			T_Damage(other, ent, attacker, ent->velocity, ent->s.origin,
					vec3_origin, ent->dmg, 0, 0, MOD_ROCKET);
		}
	}
	else
	{
		/* don't throw any debris in net games */
		if (!deathmatch->value && !coop->value)
		{
			if ((surf) && !(surf->flags &
				  (SURF_WARP | SURF_TRANS33 | SURF_TRANS66 | SURF_FLOWING)))
			{
				n = randk() % 5;

				while (n--)
				{
					ThrowDebris(ent, "models/objects/debris2/tris.md2",
							2, ent->s.origin);
				}
			}
		}
	}

	T_RadiusDamage(ent, attacker, ent->radius_dmg, other, ent->dmg_radius,
			MOD_R_SPLASH);

	gi.WriteByte(svc_temp_entity);

	if (ent->waterlevel)
	{
		gi.WriteByte(TE_ROCKET_EXPLOSION_WATER);
	}
	else
	{
		gi.WriteByte(TE_ROCKET_EXPLOSION);
	}

	gi.WritePosition(origin);
	gi.multicast(ent->s.origin, MULTICAST_PHS);

	G_FreeEdict(ent);
}

void
fire_mounted_rocket(edict_t *self, edict_t *attacker, vec3_t start, vec3_t dir,
		int damage, int speed, float damage_radius, int radius_damage)
{
	edict_t *rocket;

	if (!self)
	{
		return;
	}

	rocket = G_Spawn();
	VectorCopy(start, rocket->s.origin);
	VectorCopy(dir, rocket->movedir);
	vectoangles(dir, rocket->s.angles);
	VectorScale(dir, speed, rocket->velocity);
	rocket->movetype = MOVETYPE_FLYMISSILE;
	rocket->clipmask = MASK_SHOT;
	rocket->solid = SOLID_BBOX;
	rocket->s.effects |= EF_ROCKET;
	VectorClear(rocket->mins);
	VectorClear(rocket->maxs);
	rocket->s.modelindex = gi.modelindex("models/objects/rocket/tris.md2");
	rocket->owner = self;
	rocket->activator = attacker == self ? NULL : attacker;
	rocket->touch = rocket_touch;
	rocket->nextthink = level.time + 8000 / speed;
	rocket->think = G_FreeEdict;
	rocket->dmg = damage;
	rocket->radius_dmg = radius_damage;
	rocket->dmg_radius = damage_radius;
	rocket->s.sound = gi.soundindex("weapons/rockfly.wav");
	rocket->classname = "rocket";

	if (attacker && attacker->client)
	{
		check_dodge(self, rocket->s.origin, dir, speed);
	}

	gi.linkentity(rocket);
}

void
fire_rocket(edict_t *self, vec3_t start, vec3_t dir, int damage,
		int speed, float damage_radius, int radius_damage)
{
	fire_mounted_rocket(self, self, start, dir, damage, speed, damage_radius, radius_damage);
}

void
PP_ClearMountedRocketCredit(edict_t *pilot)
{
	for (int i = game.maxclients + 1; i < globals.num_edicts; i++)
	{
		edict_t *rocket = &g_edicts[i];
		if (rocket->inuse && rocket->touch == rocket_touch && rocket->activator == pilot)
		{
			rocket->activator = &g_edicts[0];
		}
	}
}

void
fire_rail(edict_t *self, vec3_t start, vec3_t aimdir, int damage, int kick)
{
	vec3_t from;
	vec3_t end;
	trace_t tr;
	edict_t *ignore;
	int mask;
	qboolean water;

	if (!self)
	{
		return;
	}

	VectorMA(start, 8192, aimdir, end);
	VectorCopy(start, from);
	ignore = self;
	water = false;
	mask = MASK_SHOT | CONTENTS_SLIME | CONTENTS_LAVA;

	while (ignore)
	{
		tr = LagComp_Trace(self, from, NULL, NULL, end, ignore, mask);

		if (tr.contents & (CONTENTS_SLIME | CONTENTS_LAVA))
		{
			mask &= ~(CONTENTS_SLIME | CONTENTS_LAVA);
			water = true;
		}
		else
		{
			if ((tr.ent->svflags & SVF_MONSTER) || (tr.ent->client) ||
				(tr.ent->solid == SOLID_BBOX))
			{
				ignore = tr.ent;
			}
			else
			{
				ignore = NULL;
			}

			if ((tr.ent != self) && (tr.ent->takedamage))
			{
				T_Damage(tr.ent, self, self, aimdir, tr.endpos, tr.plane.normal,
						damage, kick, 0, MOD_RAILGUN);
			}
			else
			{
				ignore = NULL;
			}
		}

		VectorCopy(tr.endpos, from);
	}

	/* send gun puff / flash */
	gi.WriteByte(svc_temp_entity);
	gi.WriteByte(TE_RAILTRAIL);
	gi.WritePosition(start);
	gi.WritePosition(tr.endpos);
	gi.multicast(self->s.origin, MULTICAST_PHS);

	if (water)
	{
		gi.WriteByte(svc_temp_entity);
		gi.WriteByte(TE_RAILTRAIL);
		gi.WritePosition(start);
		gi.WritePosition(tr.endpos);
		gi.multicast(tr.endpos, MULTICAST_PHS);
	}

	if (self->client)
	{
		PlayerNoise(self, tr.endpos, PNOISE_IMPACT);
	}
}

void
bfg_explode(edict_t *self)
{
	edict_t *ent;
	float points;
	vec3_t v;
	float dist;

	if (!self)
	{
		return;
	}

	if (self->s.frame == 0)
	{
		/* the BFG effect */
		ent = NULL;

		while ((ent = findradius(ent, self->s.origin, self->dmg_radius)) != NULL)
		{
			if (!ent->takedamage)
			{
				continue;
			}

			if (ent == self->owner)
			{
				continue;
			}

			if (!CanDamage(ent, self))
			{
				continue;
			}

			if (!CanDamage(ent, self->owner))
			{
				continue;
			}

			VectorAdd(ent->mins, ent->maxs, v);
			VectorMA(ent->s.origin, 0.5, v, v);
			VectorSubtract(self->s.origin, v, v);
			dist = VectorLength(v);
			points = self->radius_dmg * (1.0 - sqrt(dist / self->dmg_radius));

			if (ent == self->owner)
			{
				points = points * 0.5;
			}

			gi.WriteByte(svc_temp_entity);
			gi.WriteByte(TE_BFG_EXPLOSION);
			gi.WritePosition(ent->s.origin);
			gi.multicast(ent->s.origin, MULTICAST_PHS);
			T_Damage(ent, self, self->owner, self->velocity, ent->s.origin, vec3_origin,
					(int)points, 0, DAMAGE_ENERGY, MOD_BFG_EFFECT);
		}
	}

	self->nextthink = level.time + FRAMETIME;
	self->s.frame++;

	if (self->s.frame == 5)
	{
		self->think = G_FreeEdict;
	}
}

void
bfg_touch(edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	if (!self || !other) /* plane and surf can be NULL */
	{
		G_FreeEdict(self);
		return;
	}

	if (other == self->owner)
	{
		return;
	}

	if (surf && (surf->flags & SURF_SKY))
	{
		G_FreeEdict(self);
		return;
	}

	if (self->owner && self->owner->client)
	{
		PlayerNoise(self->owner, self->s.origin, PNOISE_IMPACT);
	}

	/* core explosion - prevents firing it into the wall/floor */
	if (other->takedamage)
	{
		T_Damage(other, self, self->owner, self->velocity, self->s.origin,
				(plane) ? plane->normal : vec3_origin,
				200, 0, 0, MOD_BFG_BLAST);
	}

	T_RadiusDamage(self, self->owner, 200, other, 100, MOD_BFG_BLAST);

	gi.sound(self, CHAN_VOICE, gi.soundindex(
					"weapons/bfg__x1b.wav"), 1, ATTN_NORM, 0);

	self->solid = SOLID_NOT;
	self->touch = NULL;

	/* move it back a bit from walls so the effects aren't cut off */
	if (!other->takedamage)
	{
		VectorNormalize(self->velocity);
		VectorMA(self->s.origin, -40.0f, self->velocity, self->s.origin);
	}

	VectorClear(self->velocity);

	self->s.modelindex = gi.modelindex("sprites/s_bfg3.sp2");
	self->s.frame = 0;
	self->s.sound = 0;
	self->s.effects &= ~EF_ANIM_ALLFAST;
	self->think = bfg_explode;
	self->nextthink = level.time + FRAMETIME;
	self->enemy = other;

	gi.linkentity(self);

	gi.WriteByte(svc_temp_entity);
	gi.WriteByte(TE_BFG_BIGEXPLOSION);
	gi.WritePosition(self->s.origin);
	gi.multicast(self->s.origin, MULTICAST_PVS);
}

void
bfg_think(edict_t *self)
{
	edict_t *ent;
	edict_t *ignore;
	vec3_t point;
	vec3_t dir;
	vec3_t start;
	vec3_t end;
	int dmg;
	trace_t tr;

	if (!self)
	{
		return;
	}

	if (deathmatch->value)
	{
		dmg = 5;
	}
	else
	{
		dmg = 10;
	}

	ent = NULL;

	while ((ent = findradius(ent, self->s.origin, 256)) != NULL)
	{
		if (ent == self)
		{
			continue;
		}

		if (ent == self->owner)
		{
			continue;
		}

		if (!ent->takedamage)
		{
			continue;
		}

		if (!(ent->svflags & SVF_MONSTER) && (!ent->client) &&
			(strcmp(ent->classname, "misc_explobox") != 0))
		{
			continue;
		}

		VectorMA(ent->absmin, 0.5, ent->size, point);

		VectorSubtract(point, self->s.origin, dir);
		VectorNormalize(dir);

		ignore = self;
		VectorCopy(self->s.origin, start);
		VectorMA(start, 2048, dir, end);

		while (1)
		{
			tr = gi.trace(start, NULL, NULL, end, ignore,
					CONTENTS_SOLID | CONTENTS_MONSTER | CONTENTS_DEADMONSTER);

			if (!tr.ent)
			{
				break;
			}

			/* hurt it if we can */
			if ((tr.ent->takedamage) && !(tr.ent->flags & FL_IMMUNE_LASER) &&
				(tr.ent != self->owner))
			{
				T_Damage(tr.ent, self, self->owner, dir, tr.endpos, vec3_origin,
						dmg, 1, DAMAGE_ENERGY, MOD_BFG_LASER);
			}

			/* if we hit something that's not a monster or player we're done */
			if (!(tr.ent->svflags & SVF_MONSTER) && (!tr.ent->client))
			{
				gi.WriteByte(svc_temp_entity);
				gi.WriteByte(TE_LASER_SPARKS);
				gi.WriteByte(4);
				gi.WritePosition(tr.endpos);
				gi.WriteDir(tr.plane.normal);
				gi.WriteByte(self->s.skinnum);
				gi.multicast(tr.endpos, MULTICAST_PVS);
				break;
			}

			ignore = tr.ent;
			VectorCopy(tr.endpos, start);
		}

		gi.WriteByte(svc_temp_entity);
		gi.WriteByte(TE_BFG_LASER);
		gi.WritePosition(self->s.origin);
		gi.WritePosition(tr.endpos);
		gi.multicast(self->s.origin, MULTICAST_PHS);
	}

	self->nextthink = level.time + FRAMETIME;
}

void
fire_bfg(edict_t *self, vec3_t start, vec3_t dir, int damage,
		int speed, float damage_radius)
{
	edict_t *bfg;

	if (!self)
	{
		return;
	}

	bfg = G_Spawn();
	VectorCopy(start, bfg->s.origin);
	VectorCopy(dir, bfg->movedir);
	vectoangles(dir, bfg->s.angles);
	VectorScale(dir, speed, bfg->velocity);
	bfg->movetype = MOVETYPE_FLYMISSILE;
	bfg->clipmask = MASK_SHOT;
	bfg->solid = SOLID_BBOX;
	bfg->s.effects |= EF_BFG | EF_ANIM_ALLFAST;
	VectorClear(bfg->mins);
	VectorClear(bfg->maxs);
	bfg->s.modelindex = gi.modelindex("sprites/s_bfg1.sp2");
	bfg->owner = self;
	bfg->touch = bfg_touch;
	bfg->nextthink = level.time + 8000 / speed;
	bfg->think = G_FreeEdict;
	bfg->radius_dmg = damage;
	bfg->dmg_radius = damage_radius;
	bfg->classname = "bfg blast";
	bfg->s.sound = gi.soundindex("weapons/bfg__l1a.wav");

	bfg->think = bfg_think;
	bfg->nextthink = level.time + FRAMETIME;
	bfg->teammaster = bfg;
	bfg->teamchain = NULL;

	if (self->client)
	{
		check_dodge(self, bfg->s.origin, dir, speed);
	}

	gi.linkentity(bfg);
}

/* ====================================================================== */

/* FLAMETHROWER - Enhanced System */

/* Burn damage configuration */
#define BURN_DAMAGE_PER_TICK 2
#define BURN_TICK_INTERVAL 0.5f
#define BURN_DURATION_DIRECT 3.0f      /* Shorter, stronger burn from direct hit */
#define BURN_DURATION_AREA 5.0f        /* Longer, weaker burn from puddles */

/* Fire puddle configuration */
#define FIRE_PUDDLE_HEAT_THRESHOLD 1.0f  /* Heat needed to ignite a puddle */
#define FIRE_PUDDLE_HEAT_PER_FLAME 1.0f  /* Heat added per flame impact */
#define FIRE_PUDDLE_HEAT_DECAY 0.5f      /* Heat decay per second */
#define FIRE_PUDDLE_SPAWN_CHANCE 0.5f    /* Chance to convert hot spot into a puddle */
#define FIRE_PUDDLE_MAX_PER_PLAYER 6     /* Max puddles per player */
#define FIRE_PUDDLE_CHAIN_RANGE 80.0f    /* Range for chain ignition */
#define FIRE_PUDDLE_CHAIN_DELAY 0.3f     /* Delay between chain ignitions */
#define FIRE_PUDDLE_MAX_CHAINS 2         /* Max chain ignitions per second */

/* Puddle tier configuration */
#define PUDDLE_TIER_SMALL 0
#define PUDDLE_TIER_MEDIUM 1
#define PUDDLE_TIER_LARGE 2

/* Tier thresholds (heat accumulated beyond ignition) */
#define PUDDLE_TIER_MEDIUM_HEAT 2.0f
#define PUDDLE_TIER_LARGE_HEAT 4.0f

/* Tier properties: {radius, damage, lifetime, sprite_frame} */
static const float puddle_tier_radius[] = {32.0f, 48.0f, 64.0f};
static const int puddle_tier_damage[] = {2, 3, 4};
static const float puddle_tier_lifetime[] = {4.0f, 5.0f, 6.0f};

/* Surface types */
#define SURFACE_NORMAL 0
#define SURFACE_METAL 1
#define SURFACE_WATER 2

void
Player_ApplyBurn(edict_t *target, edict_t *attacker, float duration)
{
	if (!target || !target->client || target->health <= 0 ||
		target->deadflag || !target->takedamage)
	{
		return;
	}

	if (target->client->invincible_framenum > level.framenum ||
		target->client->spawn_protect_framenum > level.framenum)
	{
		return;
	}

	if (attacker && attacker->client && attacker != target &&
		((int)dmflags->value & DF_NO_FRIENDLY_FIRE) &&
		((coop->value && !deathmatch->value) || OnSameTeam(target, attacker)))
	{
		return;
	}

	/* Only extend burn if new duration would be longer */
	float new_end = level.time + duration;
	if (new_end > target->client->burn_end_time)
	{
		target->client->burn_end_time = new_end;
	}
	
	/* Always update damage tick and attacker */
	if (level.time >= target->client->burn_damage_time)
	{
		target->client->burn_damage_time = level.time + BURN_TICK_INTERVAL;
	}
	target->client->burn_attacker = (attacker && attacker->inuse) ? attacker : world;
}

void
Player_TickBurn(edict_t *ent)
{
	if (!ent || !ent->client)
	{
		return;
	}

	if (ent->health <= 0)
	{
		ent->client->burn_end_time = 0;
		return;
	}

	if (level.time < ent->client->burn_end_time)
	{
		if (level.time >= ent->client->burn_damage_time)
		{
			edict_t *attacker = ent->client->burn_attacker;
			if (!attacker || !attacker->inuse ||
				(attacker->client && !attacker->client->pers.connected))
			{
				attacker = world;
			}

			T_Damage(ent, world, attacker, vec3_origin, ent->s.origin,
					vec3_origin, BURN_DAMAGE_PER_TICK, 0, DAMAGE_NO_ARMOR, MOD_BURNING);

			ent->client->burn_damage_time = level.time + BURN_TICK_INTERVAL;
		}
	}
}

/* Count active fire puddles owned by a player */
static int
count_player_puddles(edict_t *owner)
{
	edict_t *ent = NULL;
	int count = 0;

	while ((ent = G_Find(ent, FOFS(classname), "fire_puddle")) != NULL)
	{
		if (ent->owner == owner)
		{
			count++;
		}
	}

	return count;
}

/* Find oldest puddle owned by player */
static edict_t *
find_oldest_puddle(edict_t *owner)
{
	edict_t *ent = NULL;
	edict_t *oldest = NULL;
	float oldest_time = level.time;

	while ((ent = G_Find(ent, FOFS(classname), "fire_puddle")) != NULL)
	{
		if (ent->owner == owner)
		{
			float spawn_time = ent->timestamp - puddle_tier_lifetime[ent->count];
			if (spawn_time < oldest_time)
			{
				oldest_time = spawn_time;
				oldest = ent;
			}
		}
	}

	return oldest;
}

/* Determine surface type at position */
static int
get_surface_type(vec3_t pos, csurface_t *surf)
{
	int contents = gi.pointcontents(pos);
	
	if (contents & (CONTENTS_WATER | CONTENTS_SLIME))
	{
		return SURFACE_WATER;
	}
	
	/* Check for metal by texture name (starts with "metal" or contains "metal") */
	if (surf && surf->name[0])
	{
		if (Q_strncasecmp(surf->name, "metal", 5) == 0 ||
			strstr(surf->name, "metal") != NULL)
		{
			return SURFACE_METAL;
		}
	}
	
	return SURFACE_NORMAL;
}

void FirePuddle_Think(edict_t *self);
static void spawn_fire_puddle_at(edict_t *owner, vec3_t origin, int tier, int surface_type);

/* Chain ignition - spread fire to nearby puddles */
static void
try_chain_ignition(edict_t *self)
{
	edict_t *ent = NULL;
	int chains_this_frame = 0;
	
	if (level.time < self->pain_debounce_time)
	{
		return;
	}

	while ((ent = G_Find(ent, FOFS(classname), "fire_puddle")) != NULL)
	{
		if (ent == self || !ent->inuse)
		{
			continue;
		}

		/* Check distance */
		vec3_t diff;
		VectorSubtract(ent->s.origin, self->s.origin, diff);
		float dist = VectorLength(diff);

		if (dist < FIRE_PUDDLE_CHAIN_RANGE)
		{
			/* Boost the nearby puddle's tier if possible */
			if (ent->count < PUDDLE_TIER_LARGE && chains_this_frame < FIRE_PUDDLE_MAX_CHAINS)
			{
				ent->count++;
				ent->timestamp = level.time + puddle_tier_lifetime[ent->count];
				chains_this_frame++;
			}
		}
	}

	self->pain_debounce_time = level.time + FIRE_PUDDLE_CHAIN_DELAY;
}

void
FirePuddle_Think(edict_t *self)
{
	edict_t *ent = NULL;
	float radius;
	int tier;
	vec3_t flame_pos;

	if (!self)
	{
		return;
	}

	if (level.time >= self->timestamp)
	{
		G_FreeEdict(self);
		return;
	}

	tier = self->count;
	radius = puddle_tier_radius[tier];

	/* Visual flame tongues rising from puddles */
	if (random() < 0.5f)
	{
		VectorCopy(self->s.origin, flame_pos);
		flame_pos[0] += crandom() * radius * 0.3f;
		flame_pos[1] += crandom() * radius * 0.3f;
		flame_pos[2] += frandk() * 4.0f;

		gi.WriteByte(svc_temp_entity);
		gi.WriteByte(TE_FLAME);
		gi.WritePosition(flame_pos);
		gi.multicast(flame_pos, MULTICAST_PVS);
	}

	/* Try chain ignition */
	try_chain_ignition(self);

	/* Damage nearby entities */
	{
		edict_t *attacker = (self->owner && self->owner->inuse) ? self->owner : world;

		while ((ent = findradius(ent, self->s.origin, radius)) != NULL)
		{
			if (!ent->takedamage)
			{
				continue;
			}

			if (ent == self->owner || !CanDamage(ent, self))
			{
				continue;
			}

			if (ent->client)
			{
				Player_ApplyBurn(ent, attacker, BURN_DURATION_AREA);
			}

			T_Damage(ent, self, attacker, vec3_origin, ent->s.origin,
					vec3_origin, puddle_tier_damage[tier], 0, DAMAGE_NO_ARMOR, MOD_FLAME_SPLASH);
		}
	}

	self->nextthink = level.time + 0.2f;
}

/* Heat spot tracking for ignition system */
typedef struct heat_spot_s
{
	vec3_t origin;
	float heat;
	float last_update;
	edict_t *owner;
	qboolean active;
} heat_spot_t;

#define MAX_HEAT_SPOTS 32
static heat_spot_t heat_spots[MAX_HEAT_SPOTS];

void
G_ClearHeatSpots(void)
{
	memset(heat_spots, 0, sizeof(heat_spots));
}

static heat_spot_t *
find_or_create_heat_spot(vec3_t origin, edict_t *owner)
{
	int i;
	heat_spot_t *oldest = NULL;
	float oldest_time = level.time;
	heat_spot_t *free_spot = NULL;

	/* Find existing spot near this location or find free/oldest spot */
	for (i = 0; i < MAX_HEAT_SPOTS; i++)
	{
		if (heat_spots[i].active)
		{
			vec3_t diff;
			VectorSubtract(heat_spots[i].origin, origin, diff);
			
			if (VectorLength(diff) < 32.0f && heat_spots[i].owner == owner)
			{
				return &heat_spots[i];
			}

			if (heat_spots[i].last_update < oldest_time)
			{
				oldest_time = heat_spots[i].last_update;
				oldest = &heat_spots[i];
			}
		}
		else if (!free_spot)
		{
			free_spot = &heat_spots[i];
		}
	}

	/* Use free spot or recycle oldest */
	heat_spot_t *spot = free_spot ? free_spot : oldest;
	if (spot)
	{
		VectorCopy(origin, spot->origin);
		spot->heat = 0;
		spot->last_update = level.time;
		spot->owner = owner;
		spot->active = true;
	}

	return spot;
}

static void
update_heat_spots(void)
{
	int i;
	float dt = FRAMETIME;

	for (i = 0; i < MAX_HEAT_SPOTS; i++)
	{
		if (heat_spots[i].active)
		{
			/* Decay heat over time */
			heat_spots[i].heat -= FIRE_PUDDLE_HEAT_DECAY * dt;
			
			if (heat_spots[i].heat <= 0)
			{
				heat_spots[i].active = false;
			}
		}
	}
}

static void
spawn_fire_puddle_at(edict_t *owner, vec3_t origin, int tier, int surface_type)
{
	edict_t *puddle;
	trace_t tr;
	vec3_t end;
	int contents;

	/* Don't spawn fire puddles in water/slime */
	contents = gi.pointcontents(origin);
	if (contents & (CONTENTS_WATER | CONTENTS_SLIME | CONTENTS_LAVA))
	{
		/* Create steam effect instead */
		gi.WriteByte(svc_temp_entity);
		gi.WriteByte(TE_STEAM);
		gi.WriteShort(-1);
		gi.WriteByte(20); /* count */
		gi.WritePosition(origin);
		gi.WriteDir(vec3_origin);
		gi.WriteByte(0xe0); /* color */
		gi.WriteShort(300); /* magnitude */
		gi.multicast(origin, MULTICAST_PVS);
		return;
	}

	/* Enforce per-player puddle cap */
	if (count_player_puddles(owner) >= FIRE_PUDDLE_MAX_PER_PLAYER)
	{
		edict_t *oldest = find_oldest_puddle(owner);
		if (oldest)
		{
			G_FreeEdict(oldest);
		}
	}

	/* Find ground */
	VectorCopy(origin, end);
	end[2] -= 64;

	tr = gi.trace(origin, NULL, NULL, end, NULL, MASK_SOLID);

	/* Check if the ground position is in water */
	contents = gi.pointcontents(tr.endpos);
	if (contents & (CONTENTS_WATER | CONTENTS_SLIME | CONTENTS_LAVA))
	{
		return;
	}

	/* Metal surfaces: shorter duration, more intense initial burst */
	if (surface_type == SURFACE_METAL)
	{
		/* Sparks effect for metal */
		gi.WriteByte(svc_temp_entity);
		gi.WriteByte(TE_SPARKS);
		gi.WritePosition(tr.endpos);
		gi.WriteDir(tr.plane.normal);
		gi.multicast(tr.endpos, MULTICAST_PVS);
	}

	puddle = G_Spawn();
	VectorCopy(tr.endpos, puddle->s.origin);
	puddle->s.origin[2] += 1;
	puddle->s.modelindex = gi.modelindex("sprites/flame.sp2");
	puddle->s.effects = EF_HYPERBLASTER;
	puddle->s.renderfx = RF_TRANSLUCENT | RF_FULLBRIGHT;
	puddle->s.frame = tier; /* Use frame to indicate tier for client */
	puddle->solid = SOLID_NOT;
	puddle->movetype = MOVETYPE_NONE;
	
	/* Size based on tier */
	float half_radius = puddle_tier_radius[tier] * 0.5f;
	VectorSet(puddle->mins, -half_radius, -half_radius, 0);
	VectorSet(puddle->maxs, half_radius, half_radius, 8);
	
	puddle->owner = owner;
	puddle->dmg = puddle_tier_damage[tier];
	puddle->count = tier; /* Store tier in count */
	
	/* Metal: shorter lifetime */
	float lifetime = puddle_tier_lifetime[tier];
	if (surface_type == SURFACE_METAL)
	{
		lifetime *= 0.6f;
	}
	
	puddle->timestamp = level.time + lifetime;
	puddle->think = FirePuddle_Think;
	puddle->nextthink = level.time + 0.1f;
	puddle->pain_debounce_time = 0; /* Used for chain ignition timing */
	puddle->classname = "fire_puddle";

	gi.linkentity(puddle);
}

/* Add heat to a location, potentially igniting a fire puddle */
static void
add_heat_at_location(edict_t *owner, vec3_t origin, csurface_t *surf)
{
	heat_spot_t *spot = find_or_create_heat_spot(origin, owner);
	
	if (!spot)
	{
		return;
	}

	spot->heat += FIRE_PUDDLE_HEAT_PER_FLAME;
	spot->last_update = level.time;

	/* Check if we've reached ignition threshold */
	if (spot->heat >= FIRE_PUDDLE_HEAT_THRESHOLD)
	{
		/* Puddle formation is intentionally probabilistic now. */
		if (random() > FIRE_PUDDLE_SPAWN_CHANCE)
		{
			return;
		}

		/* Determine tier based on accumulated heat */
		int tier = PUDDLE_TIER_SMALL;
		float excess_heat = spot->heat - FIRE_PUDDLE_HEAT_THRESHOLD;
		
		if (excess_heat >= PUDDLE_TIER_LARGE_HEAT)
		{
			tier = PUDDLE_TIER_LARGE;
		}
		else if (excess_heat >= PUDDLE_TIER_MEDIUM_HEAT)
		{
			tier = PUDDLE_TIER_MEDIUM;
		}

		int surface_type = get_surface_type(origin, surf);
		spawn_fire_puddle_at(owner, spot->origin, tier, surface_type);
		
		/* Reset heat spot */
		spot->active = false;
	}
}

#define FLAME_GROWTH_TIME 0.45f
#define FLAME_GROWTH_FRAMES 5
#define FLAME_GROWTH_SKIN_MIN 12
#define FLAME_GROWTH_SKIN_MAX 255

void
Flame_Think(edict_t *self)
{
	float age;
	float growth_progress;
	int growth_frame;

	if (!self)
	{
		return;
	}

	/* Flame dies in water */
	if (self->waterlevel)
	{
		/* Steam effect */
		gi.WriteByte(svc_temp_entity);
		gi.WriteByte(TE_STEAM);
		gi.WriteShort(-1);
		gi.WriteByte(10);
		gi.WritePosition(self->s.origin);
		gi.WriteDir(vec3_origin);
		gi.WriteByte(0xe0);
		gi.WriteShort(200);
		gi.multicast(self->s.origin, MULTICAST_PVS);
		
		G_FreeEdict(self);
		return;
	}

	/* Check lifetime */
	if (level.time >= self->timestamp)
	{
		G_FreeEdict(self);
		return;
	}

	/* Calculate age and set frame for growth effect */
	/* delay stores spawn time, timestamp stores death time */
	age = level.time - self->delay;
	growth_progress = age / FLAME_GROWTH_TIME;

	if (growth_progress < 1.0f)
	{
		/* Scale from 0 to FLAME_GROWTH_FRAMES over FLAME_GROWTH_TIME */
		growth_frame = (int)(growth_progress * FLAME_GROWTH_FRAMES);
		if (growth_frame > FLAME_GROWTH_FRAMES - 1)
		{
			growth_frame = FLAME_GROWTH_FRAMES - 1;
		}
	}
	else
	{
		growth_frame = FLAME_GROWTH_FRAMES - 1;
	}
	self->s.frame = growth_frame;
	self->s.skinnum = FLAME_GROWTH_SKIN_MIN +
		(int)(Q_clamp(growth_progress, 0.0f, 1.0f) *
		(float)(FLAME_GROWTH_SKIN_MAX - FLAME_GROWTH_SKIN_MIN));

	self->nextthink = level.time + 0.05f;
}

void
Flame_Touch(edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	qboolean hit_world;
	int surface_type;

	if (!self || !other)
	{
		G_FreeEdict(self);
		return;
	}

	if (other == self->owner)
	{
		return;
	}

	if (surf && (surf->flags & SURF_SKY))
	{
		G_FreeEdict(self);
		return;
	}

	/* Flame dies in water */
	if (self->waterlevel)
	{
		G_FreeEdict(self);
		return;
	}

	hit_world = !other->takedamage;
	surface_type = get_surface_type(self->s.origin, surf);

	if (other->takedamage)
	{
		/* Direct hit: stronger initial damage, shorter burn */
		T_Damage(other, self, self->owner, self->velocity, self->s.origin,
				plane ? plane->normal : vec3_origin, self->dmg, 0, 0, MOD_FLAME);

		if (other->client)
		{
			Player_ApplyBurn(other, self->owner, BURN_DURATION_DIRECT);
		}

		/* Sparks if hitting armored target */
		if (other->client && ArmorIndex(other) > 0)
		{
			gi.WriteByte(svc_temp_entity);
			gi.WriteByte(TE_SPARKS);
			gi.WritePosition(self->s.origin);
			gi.WriteDir(plane ? plane->normal : vec3_origin);
			gi.multicast(self->s.origin, MULTICAST_PVS);
		}
	}

	if (hit_world)
	{
		/* Add heat to this location (heat accumulation system) */
		add_heat_at_location(self->owner, self->s.origin, surf);

		/* Sparks on metal surfaces */
		if (surface_type == SURFACE_METAL)
		{
			gi.WriteByte(svc_temp_entity);
			gi.WriteByte(TE_SPARKS);
			gi.WritePosition(self->s.origin);
			gi.WriteDir(plane ? plane->normal : vec3_origin);
			gi.multicast(self->s.origin, MULTICAST_PVS);
		}
	}

	G_FreeEdict(self);
}

void
fire_flame(edict_t *self, vec3_t start, vec3_t dir, int damage, int speed)
{
	edict_t *flame;
	vec3_t angles;
	vec3_t forward, right, up;
	vec3_t spread_dir;
	float spread = 0.05f;

	if (!self)
	{
		return;
	}

	/* Update heat spot decay */
	update_heat_spots();

	vectoangles(dir, angles);
	AngleVectors(angles, forward, right, up);

	/* Add accuracy variance */
	VectorCopy(dir, spread_dir);
	spread_dir[0] += crandom() * spread;
	spread_dir[1] += crandom() * spread;
	spread_dir[2] += crandom() * spread * 0.5f;
	VectorNormalize(spread_dir);

	flame = G_Spawn();
	VectorCopy(start, flame->s.origin);
	VectorCopy(start, flame->s.old_origin);
	vectoangles(spread_dir, flame->s.angles);
	flame->s.angles[ROLL] = random() * 360.0f;
	
	/* Frame and skin start tiny, then grow to full size over FLAME_GROWTH_TIME */
	flame->s.frame = 0;
	flame->s.skinnum = FLAME_GROWTH_SKIN_MIN;
	
	VectorScale(spread_dir, speed, flame->velocity);
	VectorMA(flame->velocity, 80, up, flame->velocity);
	flame->movetype = MOVETYPE_TOSS;
	flame->clipmask = MASK_SHOT;
	flame->solid = SOLID_BBOX;
	flame->s.effects = EF_HYPERBLASTER;
	flame->s.renderfx = RF_TRANSLUCENT | RF_FULLBRIGHT;
	VectorClear(flame->mins);
	VectorClear(flame->maxs);
	flame->s.modelindex = gi.modelindex("sprites/flame.sp2");
	flame->owner = self;
	flame->touch = Flame_Touch;
	flame->nextthink = level.time + 0.05f;
	flame->think = Flame_Think;
	flame->delay = level.time;           /* Store spawn time for growth calculation */
	flame->timestamp = level.time + 2.0f;
	flame->dmg = damage;
	flame->classname = "flame";

	gi.linkentity(flame);
}
