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
 * Player weapons.
 *
 * =======================================================================
 */

#include "../header/local.h"
#include "../monster/misc/player.h"
#include <limits.h>

#define PLAYER_NOISE_SELF 0
#define PLAYER_NOISE_IMPACT 1

#define FRAME_FIRE_FIRST (FRAME_ACTIVATE_LAST + 1)
#define FRAME_IDLE_FIRST (FRAME_FIRE_LAST + 1)
#define FRAME_DEACTIVATE_FIRST (FRAME_IDLE_LAST + 1)

#define GRENADE_TIMER 3.0
#define GRENADE_MINSPEED 400
#define GRENADE_MAXSPEED 800

static qboolean is_quad;
static byte is_silenced;

#define PP_BLASTER_GF_RAISE_FIRST 1
#define PP_BLASTER_GF_RAISE_LAST 4

#define PP_BLASTER_GF_READY 5

#define PP_BLASTER_GF_FIRE_BASE 10
#define PP_BLASTER_GF_FIRE_LAST 12
#define PP_BLASTER_GF_DROP_BASE 20
#define PP_BLASTER_GF_DROP_LAST 22

enum knife_swing
{
	KNIFE_SWING_DOWN,
	KNIFE_SWING_LEFT,
	KNIFE_SWING_RIGHT,
	KNIFE_SWING_COUNT
};

/* The view model has an idle pose followed by three six-pose blocks. */
#define KNIFE_SWING_FRAMES 6
#define KNIFE_IMPACT_POSE 3
#define KNIFE_DOWN_WINDUP_POSE 2
#define KNIFE_DOWN_FOLLOW_THROUGH_POSE 4
#define KNIFE_DAMAGE 40

void weapon_grenade_fire(edict_t *ent, qboolean held);

void
P_ProjectSource(edict_t *ent, vec3_t distance,
		vec3_t forward, vec3_t right, vec3_t result)
{
	gclient_t *client = ent->client;
	float     *point  = ent->s.origin;
	vec3_t     _distance;

	if (!client)
	{
		return;
	}

	VectorCopy(distance, _distance);

	if (client->weapon_state.ads_active)
	{
		/* ADS always uses centered projectile emission. */
		_distance[1] = 0;
	}
	else if (client->pers.hand == LEFT_HANDED)
	{
		_distance[1] *= -1;
	}
	else if (client->pers.hand == CENTER_HANDED)
	{
		_distance[1] = 0;
	}

	G_ProjectSource(point, _distance, forward, right, result);

	// Berserker: fix - now the projectile hits exactly where the scope is pointing.
	if (aimfix->value)
	{
		vec3_t start, end;
		VectorSet(start, ent->s.origin[0], ent->s.origin[1], ent->s.origin[2] + ent->viewheight);
		VectorMA(start, 8192, forward, end);

		trace_t	tr = gi.trace(start, NULL, NULL, end, ent, MASK_SHOT);
		if (tr.fraction < 1)
		{
			VectorSubtract(tr.endpos, result, forward);
			VectorNormalize(forward);
		}
	}
}

/*
 * Each player can have two noise objects associated with it:
 * a personal noise (jumping, pain, weapon firing), and a weapon
 * target noise (bullet wall impacts)
 *
 * Monsters that don't directly see the player can move
 * to a noise in hopes of seeing the player from there.
 */
static edict_t *
PlayerNoise_Spawn(edict_t *who, int type)
{
	edict_t *noise;

	if (!who)
	{
		return NULL;
	}

	noise = G_SpawnOptional();
	if (!noise)
	{
		return NULL;
	}

	noise->classname = "player_noise";
	noise->spawnflags = type;
	VectorSet (noise->mins, -8, -8, -8);
	VectorSet (noise->maxs, 8, 8, 8);
	noise->owner = who;
	noise->svflags = SVF_NOCLIENT;

	return noise;
}

static void
PlayerNoise_Verify(edict_t *who)
{
	edict_t *e;
	edict_t *n1;
	edict_t *n2;

	if (!who)
	{
		return;
	}

	n1 = who->mynoise;
	n2 = who->mynoise2;

	if (n1 && !n1->inuse)
	{
		n1 = NULL;
	}

	if (n2 && !n2->inuse)
	{
		n2 = NULL;
	}

	if (n1 && n2)
	{
		return;
	}

	for (e = g_edicts + 1 + game.maxclients; e < &g_edicts[globals.num_edicts]; e++)
	{
		if (!e->inuse || strcmp(e->classname, "player_noise") != 0)
		{
			continue;
		}

		if (e->owner && e->owner != who)
		{
			continue;
		}

		e->owner = who;

		if (!n2 && (e->spawnflags == PLAYER_NOISE_IMPACT || n1))
		{
			n2 = e;
		}
		else
		{
			n1 = e;
		}

		if (n1 && n2)
		{
			break;
		}
	}

	if (!n1)
	{
		n1 = PlayerNoise_Spawn(who, PLAYER_NOISE_SELF);
	}

	if (!n2)
	{
		n2 = PlayerNoise_Spawn(who, PLAYER_NOISE_IMPACT);
	}

	who->mynoise = n1;
	who->mynoise2 = n2;
}

void
PlayerNoise(edict_t *who, vec3_t where, int type)
{
	edict_t *noise;

	if (!who || !who->client)
	{
		return;
	}

	if (type == PNOISE_WEAPON)
	{
		if (who->client->silencer_shots)
		{
			who->client->silencer_shots--;
			return;
		}
	}

	if (deathmatch->value)
	{
		return;
	}

	if (who->flags & FL_NOTARGET)
	{
		return;
	}

	PlayerNoise_Verify(who);

	if ((type == PNOISE_SELF) || (type == PNOISE_WEAPON))
	{
		if (level.framenum <= (level.sound_entity_framenum + 3))
		{
			return;
		}

		if (!who->mynoise)
		{
			return;
		}

		noise = who->mynoise;
		level.sound_entity = noise;
		level.sound_entity_framenum = level.framenum;
	}
	else
	{
		if (level.framenum <= (level.sound2_entity_framenum + 3))
		{
			return;
		}

		if (!who->mynoise2)
		{
			return;
		}

		noise = who->mynoise2;
		level.sound2_entity = noise;
		level.sound2_entity_framenum = level.framenum;
	}

	VectorCopy(where, noise->s.origin);
	VectorSubtract(where, noise->maxs, noise->absmin);
	VectorAdd(where, noise->maxs, noise->absmax);
	noise->last_sound_time = level.time;
	gi.linkentity(noise);
}

qboolean
Pickup_Weapon(edict_t *ent, edict_t *other)
{
	int index;
	gitem_t *ammo;

	if (!ent || !other)
	{
		return false;
	}

	index = ITEM_INDEX(ent->item);

	if ((((int)(dmflags->value) & DF_WEAPONS_STAY) || coop->value) &&
		other->client->pers.inventory[index])
	{
		if (!(ent->spawnflags & (DROPPED_ITEM | DROPPED_PLAYER_ITEM)) &&
				(!coop_pickup_weapons->value || (ent->flags & FL_COOP_TAKEN)))
		{
			return false; /* leave the weapon for others to pickup */
		}
	}

	other->client->pers.inventory[index]++;

	if (!(ent->spawnflags & DROPPED_ITEM))
	{
		/* give them some ammo with it */
		ammo = FindItem(ent->item->ammo);

		if (ammo)
		{
			int count = ((int)dmflags->value & DF_INFINITE_AMMO) ? 1000 : ammo->quantity;
			Pickup_AddAmmo(ent, other, ammo, count);
		}

		if (!(ent->spawnflags & DROPPED_PLAYER_ITEM))
		{
			if (deathmatch->value)
			{
				if ((int)(dmflags->value) & DF_WEAPONS_STAY)
				{
					ent->flags |= FL_RESPAWN;
				}
				else
				{
					SetRespawn(ent, 30);
				}
			}

			if (coop->value)
			{
				ent->flags |= FL_RESPAWN;
				ent->flags |= FL_COOP_TAKEN;
			}
		}
	}

	if ((other->client->pers.weapon != ent->item) &&
		(other->client->pers.inventory[index] == 1) &&
		(!deathmatch->value || (other->client->pers.weapon == FindItem("blaster"))))
	{
		other->client->newweapon = ent->item;
	}

	return true;
}

/*
 * The old weapon has been dropped all
 * the way, so make the new one current
 */
void
ChangeWeapon(edict_t *ent)
{
	int i;

	if (!ent)
	{
		return;
	}

	if (ent->client->grenade_time)
	{
		ent->client->grenade_time = level.time;
		ent->client->weapon_sound = 0;
		weapon_grenade_fire(ent, false);
		ent->client->grenade_time = 0;
	}

	ent->client->pers.lastweapon = ent->client->pers.weapon;
	ent->client->pers.weapon = ent->client->newweapon;
	ent->client->newweapon = NULL;
	ent->client->machinegun_shots = 0;
	if ((ent->client->pers.weapon && ent->client->pers.weapon->weapmodel == WEAP_THUNDERHEAD) ||
		(ent->client->pers.lastweapon && ent->client->pers.lastweapon->weapmodel == WEAP_THUNDERHEAD))
	{
		ent->client->weapon_state.current_bloom = 0.0f;
	}

	/* set visible model */
	if (ent->s.modelindex == 255)
	{
		if (ent->client->pers.weapon)
		{
			i = ((ent->client->pers.weapon->weapmodel & PP_PLAYER_SKINNUM_WEAPON_MASK)
				 << PP_PLAYER_SKINNUM_WEAPON_SHIFT);

			if (ent->client->pers.weapon->weapmodel == WEAP_BLASTER ||
				ent->client->pers.weapon->weapmodel == WEAP_KNIFE)
			{
				i |= PP_PLAYER_SKINNUM_PISTOL_FLAG;
			}
		}
		else
		{
			i = 0;
		}

		ent->s.skinnum = (ent - g_edicts - 1) | i;
	}

	if (ent->client->pers.weapon && ent->client->pers.weapon->ammo)
	{
		ent->client->ammo_index =
			ITEM_INDEX(FindItem(ent->client->pers.weapon->ammo));
	}
	else
	{
		ent->client->ammo_index = 0;
	}

	if (!ent->client->pers.weapon)
	{
		/* dead */
		ent->client->ps.gunindex = 0;
		return;
	}

	ent->client->weaponstate = WEAPON_ACTIVATING;
	ent->client->ps.gunframe = 0;
	ent->client->ps.gunindex = gi.modelindex(
			ent->client->pers.weapon->view_model);

	/* Switch the view and the equipped model in the same snapshot. */
	if (ent->client->pers.weapon->weapmodel == WEAP_KNIFE ||
		(ent->client->pers.lastweapon && ent->client->pers.lastweapon->weapmodel == WEAP_KNIFE))
	{
		ClientUpdateWeaponFov(ent->client);
	}

	ent->client->anim_priority = ANIM_PAIN;

	if (ent->client->ps.pmove.pm_flags & PMF_DUCKED)
	{
		ent->s.frame = FRAME_crpain1;
		ent->client->anim_end = FRAME_crpain4;
	}
	else
	{
		ent->s.frame = FRAME_pain301;
		ent->client->anim_end = FRAME_pain304;
	}
}

void
NoAmmoWeaponChange(edict_t *ent)
{
	const qboolean has_light_bullets =
		ent->client->pers.inventory[ITEM_INDEX(FindItem("Light Bullets"))] > 0;

	if (ent->client->pers.inventory[ITEM_INDEX(FindItem("slugs"))] &&
		ent->client->pers.inventory[ITEM_INDEX(FindItem("railgun"))])
	{
		ent->client->newweapon = FindItem("railgun");
		return;
	}

	if (ent->client->pers.inventory[ITEM_INDEX(FindItem("cells"))] &&
		ent->client->pers.inventory[ITEM_INDEX(FindItem("hyperblaster"))])
	{
		ent->client->newweapon = FindItem("hyperblaster");
		return;
	}

	if (ent->client->pers.inventory[ITEM_INDEX(FindItem("Heavy Bullets"))] &&
		ent->client->pers.inventory[ITEM_INDEX(FindItem("chaingun"))])
	{
		ent->client->newweapon = FindItem("chaingun");
		return;
	}

	if (ent->client->pers.inventory[ITEM_INDEX(FindItem("Heavy Bullets"))] &&
		ent->client->pers.inventory[ITEM_INDEX(FindItem("machinegun"))])
	{
		ent->client->newweapon = FindItem("machinegun");
		return;
	}

	if (has_light_bullets &&
		ent->client->pers.inventory[ITEM_INDEX(FindItem("SMG"))])
	{
		ent->client->newweapon = FindItem("SMG");
		return;
	}

	if ((ent->client->pers.inventory[ITEM_INDEX(FindItem("shells"))] > 1) &&
		ent->client->pers.inventory[ITEM_INDEX(FindItem("super shotgun"))])
	{
		ent->client->newweapon = FindItem("super shotgun");
		return;
	}

	if (ent->client->pers.inventory[ITEM_INDEX(FindItem("Shells"))] &&
		ent->client->pers.inventory[ITEM_INDEX(FindItem("Thunderhead"))])
	{
		ent->client->newweapon = FindItem("Thunderhead");
		return;
	}

	if (ent->client->pers.inventory[ITEM_INDEX(FindItem("shells"))] &&
		ent->client->pers.inventory[ITEM_INDEX(FindItem("shotgun"))])
	{
		ent->client->newweapon = FindItem("shotgun");
		return;
	}

	if (has_light_bullets)
	{
		ent->client->newweapon = FindItem("Pistol");
		return;
	}

	gitem_t *knife = FindItem("Knife");
	if (ent->client->pers.inventory[ITEM_INDEX(knife)])
	{
		ent->client->newweapon = knife;
	}
}

/*
 * Called by ClientBeginServerFrame and ClientThink
 */
void
Think_Weapon(edict_t *ent)
{
	if (!ent)
	{
		return;
	}

	/* if just died, put the weapon away */
	if (ent->health < 1)
	{
		ent->client->newweapon = NULL;
		ChangeWeapon(ent);
	}

	/* Older saves may have hand grenades equipped or queued. Resume the
	 * last firearm without requiring the player to switch out manually. */
	if (ent->health > 0)
	{
		gclient_t *client = ent->client;
		if (client->newweapon && client->newweapon->weapmodel == WEAP_GRENADES)
			client->newweapon = NULL;
		if (client->pers.weapon && client->pers.weapon->weapmodel == WEAP_GRENADES &&
			!client->grenade_time)
		{
			gitem_t *previous = client->pers.lastweapon;
			if (!previous || !(previous->flags & IT_WEAPON) ||
				previous->weapmodel == WEAP_GRENADES ||
				client->pers.inventory[ITEM_INDEX(previous)] <= 0)
				previous = FindItem("blaster");
			client->newweapon = previous;
			ChangeWeapon(ent);
		}
		if (client->pers.lastweapon && client->pers.lastweapon->weapmodel == WEAP_GRENADES)
			client->pers.lastweapon = NULL;
	}

	/* call active weapon think routine */
	if (ent->client->pers.weapon && ent->client->pers.weapon->weaponthink)
	{
		vec3_t saved_angles;
		qboolean assisted;
		is_quad = (ent->client->quad_framenum > level.framenum);

		if (ent->client->silencer_shots)
		{
			is_silenced = MZ_SILENCED;
		}
		else
		{
			is_silenced = 0;
		}

		assisted = PP_AimAssist_BeginShot(ent, saved_angles);
		ent->client->pers.weapon->weaponthink(ent);
		if (assisted) PP_AimAssist_EndShot(ent, saved_angles);
	}
}

/*
 * Make the weapon ready if there is ammo
 */
void
Use_Weapon(edict_t *ent, gitem_t *item)
{
	int ammo_index;
	gitem_t *ammo_item;

	if (!ent || !item)
	{
		return;
	}

	/* Hand grenades are thrown with quickgrenade, keeping the gun equipped. */
	if (item->weapmodel == WEAP_GRENADES)
	{
		PP_ThrowQuickGrenade(ent, item);
		return;
	}

	/* see if we're already using it */
	if (item == ent->client->pers.weapon)
	{
		return;
	}

	if (item->ammo && !g_select_empty->value && !(item->flags & IT_AMMO))
	{
		ammo_item = FindItem(item->ammo);
		ammo_index = ITEM_INDEX(ammo_item);

		if (!ent->client->pers.inventory[ammo_index])
		{
			gi.cprintf(ent, PRINT_HIGH, "No %s for %s.\n",
					ammo_item->pickup_name, item->pickup_name);
			return;
		}

		if (ent->client->pers.inventory[ammo_index] < item->quantity)
		{
			gi.cprintf(ent, PRINT_HIGH, "Not enough %s for %s.\n",
					ammo_item->pickup_name, item->pickup_name);
			return;
		}
	}

	/* change to this weapon when down */
	ent->client->newweapon = item;
}

void
Drop_Weapon(edict_t *ent, gitem_t *item)
{
	int index;

	if (!ent || !item)
	{
		return;
	}

	if ((int)(dmflags->value) & DF_WEAPONS_STAY)
	{
		return;
	}

	index = ITEM_INDEX(item);

	/* see if we're already using it */
	if (((item == ent->client->pers.weapon) ||
		 (item == ent->client->newweapon)) &&
		(ent->client->pers.inventory[index] == 1))
	{
		gi.cprintf(ent, PRINT_HIGH, "Can't drop current weapon\n");
		return;
	}

	Drop_Item(ent, item);
	ent->client->pers.inventory[index]--;
}

/*
 * Client (player) animation for changing weapon
 */
static void
Change_Weap_Animation(edict_t *ent)
{
	if (!ent)
	{
		return;
	}

	ent->client->anim_priority = ANIM_REVERSE;

	if (ent->client->ps.pmove.pm_flags & PMF_DUCKED)
	{
		ent->s.frame = FRAME_crpain4 + 1;
		ent->client->anim_end = FRAME_crpain1;
	}
	else
	{
		ent->s.frame = FRAME_pain304 + 1;
		ent->client->anim_end = FRAME_pain301;
	}
}

static void
Weapon_AttackAnimation(edict_t *ent)
{
	ent->client->anim_priority = ANIM_ATTACK;

	if (ent->client->ps.pmove.pm_flags & PMF_DUCKED)
	{
		ent->s.frame = FRAME_crattak1 - 1;
		ent->client->anim_end = FRAME_crattak9;
	}
	else
	{
		ent->s.frame = FRAME_attack1 - 1;
		ent->client->anim_end = FRAME_attack8;
	}
}

/*
 * A generic function to handle
 * the basics of weapon thinking
 */
void
Weapon_Generic(edict_t *ent, int FRAME_ACTIVATE_LAST, int FRAME_FIRE_LAST,
		int FRAME_IDLE_LAST, int FRAME_DEACTIVATE_LAST, int *pause_frames,
		int *fire_frames, void (*fire)(edict_t *ent))
{
	int n;
	const unsigned short int change_speed = (g_swap_speed->value > 1)?
		(g_swap_speed->value < USHRT_MAX)? (unsigned short int)g_swap_speed->value : 1
		: 1;

	if (!ent || !fire_frames || !fire)
	{
		return;
	}

	if (ent->deadflag || (ent->s.modelindex != 255)) /* VWep animations screw up corpses */
	{
		return;
	}

	if (ent->client->weaponstate == WEAPON_DROPPING)
	{
		if (ent->client->ps.gunframe >= FRAME_DEACTIVATE_LAST - change_speed + 1)
		{
			ChangeWeapon(ent);
			return;
		}
		else if ( (FRAME_DEACTIVATE_LAST - FRAME_DEACTIVATE_FIRST) >= (4 * change_speed) )
		{
			unsigned short int remainder = FRAME_DEACTIVATE_LAST - ent->client->ps.gunframe;
			// "if (remainder == 4)" at change_speed == 1
			if ( ( remainder <= (4 * change_speed) )
				&& ( remainder > (3 * change_speed) ) )
			{
				Change_Weap_Animation(ent);
			}
		}

		ent->client->ps.gunframe += change_speed;
		return;
	}

	if (ent->client->weaponstate == WEAPON_ACTIVATING)
	{
		if (ent->client->ps.gunframe >= FRAME_ACTIVATE_LAST - change_speed + 1)
		{
			ent->client->weaponstate = WEAPON_READY;
			ent->client->ps.gunframe = FRAME_IDLE_FIRST;
			return;
		}

		ent->client->ps.gunframe += change_speed;
		return;
	}

	if ((ent->client->newweapon) && (ent->client->weaponstate != WEAPON_FIRING))
	{
		ent->client->weaponstate = WEAPON_DROPPING;
		ent->client->ps.gunframe = FRAME_DEACTIVATE_FIRST;

		if ( (FRAME_DEACTIVATE_LAST - FRAME_DEACTIVATE_FIRST) < (4 * change_speed) )
		{
			Change_Weap_Animation(ent);
		}

		return;
	}

	if (ent->client->weaponstate == WEAPON_READY)
	{
		if (((ent->client->latched_buttons |
			  ent->client->buttons) & BUTTON_ATTACK))
		{
			ent->client->latched_buttons &= ~BUTTON_ATTACK;

			if ((!ent->client->ammo_index) ||
				(ent->client->pers.inventory[ent->client->ammo_index] >=
				 ent->client->pers.weapon->quantity))
			{
				ent->client->ps.gunframe = FRAME_FIRE_FIRST;
				ent->client->weaponstate = WEAPON_FIRING;
				ent->client->spawn_protect_framenum = 0;

				Weapon_AttackAnimation(ent);
			}
			else
			{
				if (level.time >= ent->pain_debounce_time)
				{
					gi.sound(ent, CHAN_VOICE, gi.soundindex(
								"weapons/noammo.wav"), 1, ATTN_NORM, 0);
					ent->pain_debounce_time = level.time + 1;
				}

				NoAmmoWeaponChange(ent);
			}
		}
		else
		{
			if (ent->client->ps.gunframe == FRAME_IDLE_LAST)
			{
				ent->client->ps.gunframe = FRAME_IDLE_FIRST;
				return;
			}

			if (pause_frames)
			{
				for (n = 0; pause_frames[n]; n++)
				{
					if (ent->client->ps.gunframe == pause_frames[n])
					{
						if (randk() & 15)
						{
							return;
						}
					}
				}
			}

			ent->client->ps.gunframe++;
			return;
		}
	}

	if (ent->client->weaponstate == WEAPON_FIRING)
	{
		for (n = 0; fire_frames[n]; n++)
		{
			if (ent->client->ps.gunframe == fire_frames[n])
			{
				if ((ent->svflags & SVF_BOT) && !Bot_CanFire(ent))
				{
					ent->client->weaponstate = WEAPON_READY;
					ent->client->ps.gunframe = FRAME_IDLE_FIRST;
					ent->client->weapon_sound = 0;
					ent->client->machinegun_shots = 0;
					return;
				}
				if (ent->client->quad_framenum > level.framenum)
				{
					gi.sound(ent, CHAN_ITEM, gi.soundindex(
								"items/damage3.wav"), 1, ATTN_NORM, 0);
				}

				fire(ent);
				break;
			}
		}

		if (!fire_frames[n])
		{
			ent->client->ps.gunframe++;
		}

		if (ent->client->ps.gunframe == FRAME_IDLE_FIRST + 1)
		{
			ent->client->weaponstate = WEAPON_READY;
		}
	}
}

/* ====================================================================== */

/* GRENADE */

void
weapon_grenade_fire(edict_t *ent, qboolean held)
{
	vec3_t offset;
	vec3_t forward, right;
	vec3_t start;
	int damage = 125;
	float timer;
	int speed;
	float radius;

	if (!ent)
	{
		return;
	}

	radius = damage + 40;

	if (is_quad)
	{
		damage *= 4;

		gi.sound(ent, CHAN_ITEM, gi.soundindex(
				"items/damage3.wav"), 1, ATTN_NORM, 0);
	}

	VectorSet(offset, 8, 8, ent->viewheight - 8);
	AngleVectors(ent->client->v_angle, forward, right, NULL);
	P_ProjectSource(ent, offset, forward, right, start);

	timer = ent->client->grenade_time - level.time;
	speed = GRENADE_MINSPEED + (GRENADE_TIMER - timer) *
		((GRENADE_MAXSPEED - GRENADE_MINSPEED) / GRENADE_TIMER);
	fire_grenade2(ent, start, forward, damage, speed, timer, radius, held);

	if (!((int)dmflags->value & DF_INFINITE_AMMO))
	{
		ent->client->pers.inventory[ent->client->ammo_index]--;
	}

	ent->client->grenade_time = level.time + 1.0;

	if (ent->deadflag || (ent->s.modelindex != 255)) /* VWep animations screw up corpses */
	{
		return;
	}

	if (ent->health <= 0)
	{
		return;
	}

	if (ent->client->ps.pmove.pm_flags & PMF_DUCKED)
	{
		ent->client->anim_priority = ANIM_ATTACK;
		ent->s.frame = FRAME_crattak1 - 1;
		ent->client->anim_end = FRAME_crattak3;
	}
	else
	{
		ent->client->anim_priority = ANIM_REVERSE;
		ent->s.frame = FRAME_wave08;
		ent->client->anim_end = FRAME_wave01;
	}
}

void
Weapon_Grenade(edict_t *ent)
{
	if (!ent)
	{
		return;
	}

	if ((ent->client->newweapon) && (ent->client->weaponstate == WEAPON_READY))
	{
		ChangeWeapon(ent);
		return;
	}

	if (ent->client->weaponstate == WEAPON_ACTIVATING)
	{
		ent->client->weaponstate = WEAPON_READY;
		ent->client->ps.gunframe = 16;
		return;
	}

	if (ent->client->weaponstate == WEAPON_READY)
	{
		if (((ent->client->latched_buttons |
			  ent->client->buttons) & BUTTON_ATTACK))
		{
			ent->client->latched_buttons &= ~BUTTON_ATTACK;

			if (ent->client->pers.inventory[ent->client->ammo_index])
			{
				ent->client->ps.gunframe = 1;
				ent->client->weaponstate = WEAPON_FIRING;
				ent->client->grenade_time = 0;
			}
			else
			{
				if (level.time >= ent->pain_debounce_time)
				{
					gi.sound(ent, CHAN_VOICE, gi.soundindex(
								"weapons/noammo.wav"), 1, ATTN_NORM, 0);
					ent->pain_debounce_time = level.time + 1;
				}

				NoAmmoWeaponChange(ent);
			}

			return;
		}

		if ((ent->client->ps.gunframe == 29) ||
			(ent->client->ps.gunframe == 34) ||
			(ent->client->ps.gunframe == 39) ||
			(ent->client->ps.gunframe == 48))
		{
			if (randk() & 15)
			{
				return;
			}
		}

		if (++ent->client->ps.gunframe > 48)
		{
			ent->client->ps.gunframe = 16;
		}

		return;
	}

	if (ent->client->weaponstate == WEAPON_FIRING)
	{
		if (ent->client->ps.gunframe == 5)
		{
			gi.sound(ent, CHAN_WEAPON, gi.soundindex(
							"weapons/hgrena1b.wav"), 1, ATTN_NORM, 0);
		}

		if (ent->client->ps.gunframe == 11)
		{
			if (!ent->client->grenade_time)
			{
				ent->client->grenade_time = level.time + GRENADE_TIMER + 0.2;
				ent->client->weapon_sound = gi.soundindex(
						"weapons/hgrenc1b.wav");
			}

			/* they waited too long, detonate it in their hand */
			if (!ent->client->grenade_blew_up &&
				(level.time >= ent->client->grenade_time))
			{
				ent->client->weapon_sound = 0;
				weapon_grenade_fire(ent, true);
				ent->client->grenade_blew_up = true;
			}

			if (ent->client->buttons & BUTTON_ATTACK)
			{
				return;
			}

			if (ent->client->grenade_blew_up)
			{
				if (level.time >= ent->client->grenade_time)
				{
					ent->client->ps.gunframe = 15;
					ent->client->grenade_blew_up = false;
				}
				else
				{
					return;
				}
			}
		}

		if (ent->client->ps.gunframe == 12)
		{
			ent->client->weapon_sound = 0;
			weapon_grenade_fire(ent, false);
		}

		if ((ent->client->ps.gunframe == 15) &&
			(level.time < ent->client->grenade_time))
		{
			return;
		}

		ent->client->ps.gunframe++;

		if (ent->client->ps.gunframe == 16)
		{
			ent->client->grenade_time = 0;
			ent->client->weaponstate = WEAPON_READY;
		}
	}
}

/* ====================================================================== */

/* GRENADE LAUNCHER */

void
weapon_grenadelauncher_fire(edict_t *ent)
{
	vec3_t offset;
	vec3_t forward, right;
	vec3_t start;
	int damage = 120;
	int projectile_speed = 600;
	float radius;

	if (!ent)
	{
		return;
	}

	radius = damage + 40;

	if (is_quad)
	{
		damage *= 4;
	}

	VectorSet(offset, 8, 8, ent->viewheight - 8);
	AngleVectors(ent->client->v_angle, forward, right, NULL);
	P_ProjectSource(ent, offset, forward, right, start);

	VectorScale(forward, -2, ent->client->kick_origin);
	ent->client->kick_angles[0] = -1;

	if (ent->client->weapon_state.ads_active)
	{
		projectile_speed = (int)(projectile_speed * 1.5f);
	}

	fire_grenade(ent, start, forward, damage, projectile_speed, 2.5, radius);

	gi.WriteByte(svc_muzzleflash);
	gi.WriteShort(ent - g_edicts);
	gi.WriteByte(MZ_GRENADE | is_silenced);
	gi.multicast(ent->s.origin, MULTICAST_PVS);

	ent->client->ps.gunframe++;

	PlayerNoise(ent, start, PNOISE_WEAPON);

	if (!((int)dmflags->value & DF_INFINITE_AMMO))
	{
		ent->client->pers.inventory[ent->client->ammo_index]--;
	}
}

void
Weapon_GrenadeLauncher(edict_t *ent)
{
	static int pause_frames[] = {34, 51, 59, 0};
	static int fire_frames[] = {6, 0};

	Weapon_Generic(ent, 5, 16, 59, 64, pause_frames,
			fire_frames, weapon_grenadelauncher_fire);
}

/* ====================================================================== */

/* ROCKET */

void
Weapon_RocketLauncher_Fire(edict_t *ent)
{
	vec3_t offset, start;
	vec3_t forward, right;
	int damage;
	float damage_radius;
	int radius_damage;

	if (!ent)
	{
		return;
	}

	damage = 100 + (int)(random() * 20.0);
	radius_damage = 120;
	damage_radius = 120;

	if (is_quad)
	{
		damage *= 4;
		radius_damage *= 4;
	}

	AngleVectors(ent->client->v_angle, forward, right, NULL);

	VectorScale(forward, -2, ent->client->kick_origin);
	ent->client->kick_angles[0] = -1;

	VectorSet(offset, 8, 8, ent->viewheight - 8);
	P_ProjectSource(ent, offset, forward, right, start);
	fire_rocket(ent, start, forward, damage, 650, damage_radius, radius_damage);

	/* send muzzle flash */
	gi.WriteByte(svc_muzzleflash);
	gi.WriteShort(ent - g_edicts);
	gi.WriteByte(MZ_ROCKET | is_silenced);
	gi.multicast(ent->s.origin, MULTICAST_PVS);

	ent->client->ps.gunframe++;

	PlayerNoise(ent, start, PNOISE_WEAPON);

	if (!((int)dmflags->value & DF_INFINITE_AMMO))
	{
		ent->client->pers.inventory[ent->client->ammo_index]--;
	}
}

void
Weapon_RocketLauncher(edict_t *ent)
{
	static int pause_frames[] = {25, 33, 42, 50, 0};
	static int fire_frames[] = {5, 0};

	Weapon_Generic(ent, 4, 12, 50, 54, pause_frames,
			fire_frames, Weapon_RocketLauncher_Fire);
}

/* ====================================================================== */

/* BLASTER / HYPERBLASTER */

void
Blaster_Fire(edict_t *ent, vec3_t g_offset, int damage,
		qboolean hyper, int effect)
{
	vec3_t forward, right;
	vec3_t start;
	vec3_t offset;

	if (!ent)
	{
		return;
	}

	if (is_quad)
	{
		damage *= 4;
	}

	AngleVectors(ent->client->v_angle, forward, right, NULL);
	VectorSet(offset, 24, 8, ent->viewheight - 8);
	VectorAdd(offset, g_offset, offset);
	P_ProjectSource(ent, offset, forward, right, start);

	VectorScale(forward, -2, ent->client->kick_origin);
	ent->client->kick_angles[0] = -1;

	fire_blaster(ent, start, forward, damage, 1000, effect, hyper);

	/* send muzzle flash */
	gi.WriteByte(svc_muzzleflash);
	gi.WriteShort(ent - g_edicts);

	if (hyper)
	{
		gi.WriteByte(MZ_HYPERBLASTER | is_silenced);
	}
	else
	{
		gi.WriteByte(MZ_BLASTER | is_silenced);
	}

	gi.multicast(ent->s.origin, MULTICAST_PVS);

	PlayerNoise(ent, start, PNOISE_WEAPON);
}

static void
Knife_Hit(edict_t *ent, enum knife_swing swing)
{
	vec3_t start, forward, right, up;
	int damage = KNIFE_DAMAGE;
	const float side = swing == KNIFE_SWING_RIGHT ? 0.32f : -0.32f;
	const float offsets[] = {0, side, -side};
	const float *axis = swing == KNIFE_SWING_DOWN ? up : right;

	VectorCopy(ent->s.origin, start);
	start[2] += ent->viewheight;
	AngleVectors(ent->client->v_angle, forward, right, up);

	if (is_quad)
	{
		damage *= 4;
		gi.sound(ent, CHAN_ITEM, gi.soundindex("items/damage3.wav"), 1, ATTN_NORM, 0);
	}

	/* Check the center first, then the sides of this swing's arc. Each
	 * ray stops at cover and each swing can damage at most one target. */
	for (int i = 0; i < ARRLEN(offsets); i++)
	{
		vec3_t direction, end;
		VectorMA(forward, offsets[i], axis, direction);
		VectorNormalize(direction);
		VectorMA(start, KNIFE_REACH, direction, end);

		trace_t tr = gi.trace(start, NULL, NULL, end, ent, MASK_SHOT);
		if (tr.startsolid || tr.fraction >= 1.0f || !tr.ent || !tr.ent->takedamage)
		{
			continue;
		}

		gi.sound(ent, CHAN_AUTO, gi.soundindex("weapons/knife_hit.wav"), 1, ATTN_NORM, 0);
		T_Damage(tr.ent, ent, ent, direction, tr.endpos, tr.plane.normal,
				damage, 10, 0, MOD_KNIFE);
		return;
	}
}

void
Weapon_Knife(edict_t *ent)
{
	if (!ent || ent->deadflag || ent->s.modelindex != 255)
	{
		return;
	}

	gclient_t *client = ent->client;
	if (client->weaponstate == WEAPON_ACTIVATING)
	{
		client->weaponstate = WEAPON_READY;
		return;
	}

	if (client->weaponstate == WEAPON_READY)
	{
		if (client->newweapon)
		{
			ChangeWeapon(ent);
		}
		else if (((client->buttons | client->latched_buttons) & BUTTON_ATTACK) &&
			(!(ent->svflags & SVF_BOT) || Bot_CanFire(ent)))
		{
			unsigned int swing = (unsigned int)randk() % KNIFE_SWING_COUNT;
			client->latched_buttons &= ~BUTTON_ATTACK;
			client->weaponstate = WEAPON_FIRING;
			client->ps.gunframe = 1 + swing * KNIFE_SWING_FRAMES;
			if (swing == KNIFE_SWING_DOWN)
			{
				client->ps.gunframe = KNIFE_DOWN_WINDUP_POSE;
			}
			Weapon_AttackAnimation(ent);
			gi.sound(ent, CHAN_WEAPON, gi.soundindex("weapons/knife_swing.wav"), 1, ATTN_NORM, 0);
		}
		return;
	}

	if (client->weaponstate == WEAPON_FIRING)
	{
		int swing_frame = client->ps.gunframe - 1;
		enum knife_swing swing = swing_frame / KNIFE_SWING_FRAMES;
		int pose = 1 + swing_frame % KNIFE_SWING_FRAMES;

		if (pose == KNIFE_SWING_FRAMES)
		{
			client->weaponstate = WEAPON_READY;
			client->ps.gunframe = 0;
			return;
		}

		/* The overhead cut skips the extra off-screen recovery pose. */
		int step = swing == KNIFE_SWING_DOWN && pose == KNIFE_DOWN_FOLLOW_THROUGH_POSE ? 2 : 1;
		client->ps.gunframe += step;
		if (pose + step == KNIFE_IMPACT_POSE && (!(ent->svflags & SVF_BOT) || Bot_CanFire(ent)))
		{
			Knife_Hit(ent, swing);
		}
	}
}

void
Weapon_Blaster_Fire(edict_t *ent)
{
	int damage = 10;
	int kick = 2;
	vec3_t start;
	vec3_t forward, right;
	vec3_t angles;
	vec3_t muzzle_forward, muzzle_right;
	vec3_t offset;
	vec3_t view_start, end, aimdir;
	trace_t tr;
	int hspread, vspread;
	float spread_mult;

	if (!ent)
	{
		return;
	}

	if (ent->client->pers.inventory[ent->client->ammo_index] <= 0)
	{
		NoAmmoWeaponChange(ent);
		return;
	}

	if (!((int)dmflags->value & DF_INFINITE_AMMO))
	{
		ent->client->pers.inventory[ent->client->ammo_index]--;
	}

	if (is_quad)
	{
		damage *= 4;
		kick *= 4;
	}

	/* get start / end positions */
	ent->client->kick_angles[0] = -1;
	VectorAdd(ent->client->v_angle, ent->client->kick_angles, angles);
	AngleVectors(angles, forward, right, NULL);

	VectorCopy(forward, muzzle_forward);
	VectorCopy(right, muzzle_right);

	VectorScale(forward, -2, ent->client->kick_origin);
	VectorSet(offset, 0, 8, ent->viewheight - 8);
	P_ProjectSource(ent, offset, muzzle_forward, muzzle_right, start);
	VectorAdd(ent->s.origin, ent->client->ps.viewoffset, view_start);
	VectorMA(view_start, 8192, forward, end);
	tr = LagComp_Trace(ent, view_start, NULL, NULL, end, ent, MASK_SHOT);
	if (tr.fraction < 1.0f)
	{
		VectorCopy(tr.endpos, end);
	}
	VectorSubtract(end, start, aimdir);
	VectorNormalize(aimdir);

	spread_mult = PP_Weapon_GetSpreadMultiplier(ent, WEAP_PP_PISTOL);
	hspread = (int)(DEFAULT_BULLET_HSPREAD * spread_mult);
	vspread = (int)(DEFAULT_BULLET_VSPREAD * spread_mult);
	fire_bullet(ent, start, aimdir, damage, kick, hspread, vspread, MOD_BLASTER);
	PP_Weapon_AddBloom(ent, WEAP_PP_PISTOL);

	/* send muzzle flash */
	gi.WriteByte(svc_muzzleflash);
	gi.WriteShort(ent - g_edicts);
	gi.WriteByte(MZ_BLASTER | is_silenced);
	gi.multicast(ent->s.origin, MULTICAST_PVS);

	PlayerNoise(ent, start, PNOISE_WEAPON);
}

void
Weapon_Blaster(edict_t *ent)
{
	const unsigned short int change_speed = (g_swap_speed->value > 1)?
		(g_swap_speed->value < USHRT_MAX)? (unsigned short int)g_swap_speed->value : 1
		: 1;

	if (!ent)
	{
		return;
	}

	if (ent->deadflag || (ent->s.modelindex != 255)) /* VWep animations screw up corpses */
	{
		return;
	}

	if (ent->client->weaponstate == WEAPON_DROPPING)
	{
		if (ent->client->ps.gunframe >= PP_BLASTER_GF_DROP_LAST - change_speed + 1)
		{
			ChangeWeapon(ent);
			return;
		}

		ent->client->ps.gunframe += change_speed;
		return;
	}

	if (ent->client->weaponstate == WEAPON_ACTIVATING)
	{
		if (ent->client->ps.gunframe == 0)
		{
			ent->client->ps.gunframe = PP_BLASTER_GF_RAISE_FIRST;
			return;
		}

		if (ent->client->ps.gunframe >= PP_BLASTER_GF_RAISE_LAST - change_speed + 1)
		{
			ent->client->weaponstate = WEAPON_READY;
			ent->client->ps.gunframe = PP_BLASTER_GF_READY;
			return;
		}

		ent->client->ps.gunframe += change_speed;
		return;
	}

	if ((ent->client->newweapon) && (ent->client->weaponstate != WEAPON_FIRING))
	{
		ent->client->weaponstate = WEAPON_DROPPING;
		ent->client->ps.gunframe = PP_BLASTER_GF_DROP_BASE;
		Change_Weap_Animation(ent);
		return;
	}

	if (ent->client->weaponstate == WEAPON_READY)
	{
		if (((ent->client->latched_buttons |
				  ent->client->buttons) & BUTTON_ATTACK))
		{
			ent->client->latched_buttons &= ~BUTTON_ATTACK;

			if ((!ent->client->ammo_index) ||
				(ent->client->pers.inventory[ent->client->ammo_index] >=
				 ent->client->pers.weapon->quantity))
			{
				ent->client->ps.gunframe = PP_BLASTER_GF_FIRE_BASE;
				ent->client->weaponstate = WEAPON_FIRING;

				Weapon_AttackAnimation(ent);
			}
			else
			{
				if (level.time >= ent->pain_debounce_time)
				{
					gi.sound(ent, CHAN_VOICE, gi.soundindex(
								"weapons/noammo.wav"), 1, ATTN_NORM, 0);
					ent->pain_debounce_time = level.time + 1;
				}

				NoAmmoWeaponChange(ent);
			}
		}
		else
		{
			ent->client->ps.gunframe = PP_BLASTER_GF_READY;
		}

		return;
	}

	if (ent->client->weaponstate == WEAPON_FIRING)
	{
		if (ent->client->ps.gunframe == PP_BLASTER_GF_FIRE_BASE &&
			(!(ent->svflags & SVF_BOT) || Bot_CanFire(ent)))
		{
			Weapon_Blaster_Fire(ent);
		}

		ent->client->ps.gunframe++;

		if (ent->client->ps.gunframe >= PP_BLASTER_GF_FIRE_LAST)
		{
			ent->client->weaponstate = WEAPON_READY;
			ent->client->ps.gunframe = PP_BLASTER_GF_READY;
		}
	}
}

void
Weapon_HyperBlaster_Fire(edict_t *ent)
{
	vec3_t start, forward, right, offset;
	int damage = 25;
	int flame_speed = 600;

	if (!ent)
	{
		return;
	}

	if (!(ent->client->buttons & BUTTON_ATTACK))
	{
		ent->client->ps.gunframe++;
		ent->client->weapon_sound = 0;
	}
	else
	{
		/* Flamethrower cannot fire underwater */
		if (ent->waterlevel >= 2)
		{
			ent->client->ps.gunframe++;
			ent->client->weapon_sound = 0;
			return;
		}

		if (!ent->client->pers.inventory[ent->client->ammo_index])
		{
			if (level.time >= ent->pain_debounce_time)
			{
				gi.sound(ent, CHAN_VOICE, gi.soundindex(
							"weapons/noammo.wav"), 1, ATTN_NORM, 0);
				ent->pain_debounce_time = level.time + 1;
			}

			NoAmmoWeaponChange(ent);
			ent->client->weapon_sound = 0;
		}
		else
		{
			/* Flamethrower: fire flame projectile */
			AngleVectors(ent->client->v_angle, forward, right, NULL);
			VectorSet(offset, 24, 8, ent->viewheight - 8);
			P_ProjectSource(ent, offset, forward, right, start);

			if (ent->client->weapon_state.ads_active)
			{
				flame_speed = (int)(flame_speed * 1.5f);
			}

			if (is_quad)
			{
				damage *= 4;
			}

			fire_flame(ent, start, forward, damage, flame_speed);

			/* Muzzle flash */
			gi.WriteByte(svc_muzzleflash);
			gi.WriteShort(ent - g_edicts);
			gi.WriteByte(MZ_HYPERBLASTER | is_silenced);
			gi.multicast(ent->s.origin, MULTICAST_PVS);

			/* Flame sound loop */
			ent->client->weapon_sound = gi.soundindex("weapons/bfg__l1a.wav");

			if (!((int)dmflags->value & DF_INFINITE_AMMO))
			{
				ent->client->pers.inventory[ent->client->ammo_index]--;
			}

			ent->client->anim_priority = ANIM_ATTACK;

			if (ent->client->ps.pmove.pm_flags & PMF_DUCKED)
			{
				ent->s.frame = FRAME_crattak1 - 1;
				ent->client->anim_end = FRAME_crattak9;
			}
			else
			{
				ent->s.frame = FRAME_attack1 - 1;
				ent->client->anim_end = FRAME_attack8;
			}
		}

		ent->client->ps.gunframe++;

		if ((ent->client->ps.gunframe == 12) &&
			ent->client->pers.inventory[ent->client->ammo_index])
		{
			ent->client->ps.gunframe = 6;
		}
	}

	if (ent->client->ps.gunframe == 12)
	{
		ent->client->weapon_sound = 0;
	}
}

void
Weapon_HyperBlaster(edict_t *ent)
{
	static int pause_frames[] = {0};
	static int fire_frames[] = {6, 7, 8, 9, 10, 11, 0};

	if (!ent)
	{
		return;
	}

	Weapon_Generic(ent, 5, 20, 49, 53, pause_frames,
			fire_frames, Weapon_HyperBlaster_Fire);
}

/* ====================================================================== */

/* MACHINEGUN / CHAINGUN */

#define AUTOMATIC_SHOT_UNITS 1000

static int
AutomaticShotCount(edict_t *ent, float rate_rps)
{
	int shots;

	/* Carry fractional rounds across the 10 Hz game ticks. */
	ent->client->machinegun_shots += (int)(rate_rps * (FRAMETIME * AUTOMATIC_SHOT_UNITS));
	shots = ent->client->machinegun_shots / AUTOMATIC_SHOT_UNITS;
	ent->client->machinegun_shots -= shots * AUTOMATIC_SHOT_UNITS;

	return Q_min(Q_min(shots, 64), ent->client->pers.inventory[ent->client->ammo_index]);
}

void
Machinegun_Fire(edict_t *ent)
{
	vec3_t start;
	vec3_t forward, right;
	vec3_t angles;
	vec3_t muzzle_forward, muzzle_right;
	vec3_t view_start, end, aimdir;
	trace_t tr;
	int damage;
	int kick = 2;
	vec3_t offset;
	int hspread, vspread;
	int shots;
	float spread_mult;
	qboolean smg;
	pp_weapon_id_t weapon_id;
	const pp_weapon_params_t *params;

	if (!ent)
	{
		return;
	}

	smg = ent->client->pers.weapon->weapmodel == WEAP_SMG;
	weapon_id = smg ? WEAP_PP_SMG : WEAP_PP_M16;

	if (!(ent->client->buttons & BUTTON_ATTACK) || (smg && ent->client->newweapon))
	{
		ent->client->machinegun_shots = 0;
		ent->client->ps.gunframe = smg ? 6 : ent->client->ps.gunframe + 1;
		return;
	}

	if (ent->client->ps.gunframe == 5)
	{
		ent->client->ps.gunframe = 4;
	}
	else
	{
		ent->client->ps.gunframe = 5;
	}

	if (ent->client->pers.inventory[ent->client->ammo_index] < 1)
	{
		ent->client->ps.gunframe = smg ? 7 : 6;
		ent->client->machinegun_shots = 0;

		if (level.time >= ent->pain_debounce_time)
		{
			gi.sound(ent, CHAN_VOICE, gi.soundindex(
						"weapons/noammo.wav"), 1, ATTN_NORM, 0);
			ent->pain_debounce_time = level.time + 1;
		}

		NoAmmoWeaponChange(ent);
		return;
	}

	params = PP_Weapon_GetParams(weapon_id);
	shots = AutomaticShotCount(ent, params->hitscan.rate_rps);
	if (shots <= 0)
	{
		return;
	}
	damage = params->hitscan.damage;

	if (is_quad)
	{
		damage *= 4;
		kick *= 4;
	}

	/* minimal kick - no climbing recoil */
	ent->client->kick_origin[0] = crandom() * 0.35;
	ent->client->kick_origin[1] = crandom() * 0.35;
	ent->client->kick_origin[2] = crandom() * 0.35;
	ent->client->kick_angles[0] = crandom() * 0.5;
	ent->client->kick_angles[1] = crandom() * 0.5;
	ent->client->kick_angles[2] = crandom() * 0.5;

	/* get start / end positions */
	VectorAdd(ent->client->v_angle, ent->client->kick_angles, angles);
	AngleVectors(angles, forward, right, NULL);
	VectorCopy(forward, muzzle_forward);
	VectorCopy(right, muzzle_right);
	VectorSet(offset, 0, 8, ent->viewheight - 8);
	P_ProjectSource(ent, offset, muzzle_forward, muzzle_right, start);
	VectorAdd(ent->s.origin, ent->client->ps.viewoffset, view_start);
	VectorMA(view_start, 8192, forward, end);
	tr = LagComp_Trace(ent, view_start, NULL, NULL, end, ent, MASK_SHOT);
	if (tr.fraction < 1.0f)
	{
		VectorCopy(tr.endpos, end);
	}
	VectorSubtract(end, start, aimdir);
	VectorNormalize(aimdir);
	for (int i = 0; i < shots; i++)
	{
		spread_mult = PP_Weapon_GetSpreadMultiplier(ent, weapon_id);
		hspread = (int)(DEFAULT_BULLET_HSPREAD * spread_mult);
		vspread = (int)(DEFAULT_BULLET_VSPREAD * spread_mult);
		fire_bullet(ent, start, aimdir, damage, kick, hspread, vspread, MOD_MACHINEGUN);
		PP_Weapon_AddBloom(ent, weapon_id);
	}

	gi.WriteByte(svc_muzzleflash);
	gi.WriteShort(ent - g_edicts);
	gi.WriteByte((smg ? (shots > 1 ? MZ_SMG2 : MZ_SMG) : MZ_MACHINEGUN) | is_silenced);
	gi.multicast(ent->s.origin, MULTICAST_PVS);

	PlayerNoise(ent, start, PNOISE_WEAPON);

	if (!((int)dmflags->value & DF_INFINITE_AMMO))
	{
		ent->client->pers.inventory[ent->client->ammo_index] -= shots;
	}

	ent->client->anim_priority = ANIM_ATTACK;

	if (ent->client->ps.pmove.pm_flags & PMF_DUCKED)
	{
		ent->s.frame = FRAME_crattak1 - (int)(random() + 0.25);
		ent->client->anim_end = FRAME_crattak9;
	}
	else
	{
		ent->s.frame = FRAME_attack1 - (int)(random() + 0.25);
		ent->client->anim_end = FRAME_attack8;
	}
}

void
Weapon_Machinegun(edict_t *ent)
{
	static int pause_frames[] = {23, 45, 0};
	static int fire_frames[] = {4, 5, 0};

	if (!ent)
	{
		return;
	}

	Weapon_Generic(ent, 3, 5, 45, 49, pause_frames,
			fire_frames, Machinegun_Fire);
}

void
Weapon_SMG(edict_t *ent)
{
	static int fire_frames[] = {4, 5, 0};

	PP_Weapon_UpdateBloom(ent, WEAP_PP_SMG, FRAMETIME);
	Weapon_Generic(ent, 3, 6, 14, 18, NULL, fire_frames, Machinegun_Fire);
}

void
Chaingun_Fire(edict_t *ent)
{
	int i;
	int shots;
	vec3_t start;
	vec3_t forward, right, up;
	vec3_t angles;
	vec3_t muzzle_forward, muzzle_right;
	vec3_t view_start, end, aimdir;
	trace_t tr;
	float r, u;
	vec3_t offset;
	int damage;
	int kick = 2;
	int hspread, vspread;
	float rate_rps;
	int flash_shots;
	float spread_mult;
	const pp_weapon_params_t *params;

	if (!ent)
	{
		return;
	}

	/* PP: Get tuned damage from M60 params */
	params = PP_Weapon_GetParams(WEAP_PP_M60);
	damage = params ? params->hitscan.damage : 8;

	if (!(ent->client->buttons & BUTTON_ATTACK))
	{
		gi.sound(ent, CHAN_AUTO, gi.soundindex(
					"weapons/m60end.wav"), 1, ATTN_IDLE, 0);
		ent->client->ps.gunframe = 32;
		ent->client->machinegun_shots = 0;
		ent->client->weapon_sound = 0;
		return;
	}

	ent->client->weapon_sound = 0;

	if ((ent->client->ps.gunframe == 21) &&
			 (ent->client->buttons & BUTTON_ATTACK) &&
			 ent->client->pers.inventory[ent->client->ammo_index])
	{
		ent->client->ps.gunframe = 15;
	}
	else
	{
		ent->client->ps.gunframe++;
	}

	ent->client->anim_priority = ANIM_ATTACK;

	if (ent->client->ps.pmove.pm_flags & PMF_DUCKED)
	{
		ent->s.frame = FRAME_crattak1 - (ent->client->ps.gunframe & 1);
		ent->client->anim_end = FRAME_crattak9;
	}
	else
	{
		ent->s.frame = FRAME_attack1 - (ent->client->ps.gunframe & 1);
		ent->client->anim_end = FRAME_attack8;
	}

	if (ent->client->pers.inventory[ent->client->ammo_index] < 1)
	{
		if (level.time >= ent->pain_debounce_time)
		{
			gi.sound(ent, CHAN_VOICE, gi.soundindex(
							"weapons/noammo.wav"), 1, ATTN_NORM, 0);
			ent->pain_debounce_time = level.time + 1;
		}

		ent->client->machinegun_shots = 0;
		NoAmmoWeaponChange(ent);
		return;
	}

	rate_rps = (params && params->hitscan.rate_rps > 0.0f) ? params->hitscan.rate_rps : 9.0f;
	shots = AutomaticShotCount(ent, rate_rps);

	if (shots <= 0)
	{
		return;
	}

	if (is_quad)
	{
		damage *= 4;
		kick *= 4;
	}

	for (i = 0; i < 3; i++)
	{
		ent->client->kick_origin[i] = crandom() * 0.35;
		ent->client->kick_angles[i] = crandom() * 0.7;
	}

	/* PP: Calculate spread with ADS and bloom modifiers */
	spread_mult = PP_Weapon_GetSpreadMultiplier(ent, WEAP_PP_M60);
	hspread = (int)(DEFAULT_BULLET_HSPREAD * spread_mult);
	vspread = (int)(DEFAULT_BULLET_VSPREAD * spread_mult);
	VectorAdd(ent->client->v_angle, ent->client->kick_angles, angles);

	for (i = 0; i < shots; i++)
	{
		/* get start / end positions */
		AngleVectors(angles, forward, right, up);
		VectorCopy(forward, muzzle_forward);
		VectorCopy(right, muzzle_right);
		r = 7 + crandom() * 4;
		u = crandom() * 4;
		VectorSet(offset, 0, r, u + ent->viewheight - 8);
		P_ProjectSource(ent, offset,
				muzzle_forward, muzzle_right, start);
		VectorAdd(ent->s.origin, ent->client->ps.viewoffset, view_start);
		VectorMA(view_start, 8192, forward, end);
		tr = LagComp_Trace(ent, view_start, NULL, NULL, end, ent, MASK_SHOT);
		if (tr.fraction < 1.0f)
		{
			VectorCopy(tr.endpos, end);
		}
		VectorSubtract(end, start, aimdir);
		VectorNormalize(aimdir);

		fire_bullet(ent, start, aimdir, damage, kick, hspread, vspread, MOD_CHAINGUN);

		/* PP: Add bloom after each shot */
		PP_Weapon_AddBloom(ent, WEAP_PP_M60);
	}

	/* send muzzle flash */
	flash_shots = shots;
	if (flash_shots > 3)
	{
		flash_shots = 3;
	}

	gi.WriteByte(svc_muzzleflash);
	gi.WriteShort(ent - g_edicts);
	gi.WriteByte((MZ_CHAINGUN1 + flash_shots - 1) | is_silenced);
	gi.multicast(ent->s.origin, MULTICAST_PVS);

	PlayerNoise(ent, start, PNOISE_WEAPON);

	if (!((int)dmflags->value & DF_INFINITE_AMMO))
	{
		ent->client->pers.inventory[ent->client->ammo_index] -= shots;
	}
}

void
Weapon_Chaingun(edict_t *ent)
{
	static int pause_frames[] = {38, 43, 51, 61, 0};
	static int fire_frames[] = {5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 0};

	if (!ent)
	{
		return;
	}

	Weapon_Generic(ent, 4, 31, 61, 64, pause_frames, fire_frames, Chaingun_Fire);
}

/* ====================================================================== */

/* SHOTGUN / SUPERSHOTGUN */

static void
FireShotgunShell(edict_t *ent, pp_weapon_id_t weapon, int pellets, int kick, int mod, int flash)
{
	vec3_t start;
	vec3_t forward, right;
	vec3_t angles;
	vec3_t muzzle_forward, muzzle_right;
	vec3_t view_start, end, aimdir;
	trace_t tr;
	vec3_t offset;
	int damage;
	int hspread, vspread;
	float spread_mult;
	const pp_hitscan_params_t *params = &PP_Weapon_GetParams(weapon)->hitscan;

	damage = params->damage;

	ent->client->kick_angles[0] = -2;
	VectorAdd(ent->client->v_angle, ent->client->kick_angles, angles);
	AngleVectors(angles, forward, right, NULL);
	VectorCopy(forward, muzzle_forward);
	VectorCopy(right, muzzle_right);
	VectorScale(forward, -2, ent->client->kick_origin);

	VectorSet(offset, 0, 8, ent->viewheight - 8);
	P_ProjectSource(ent, offset, muzzle_forward, muzzle_right, start);
	VectorAdd(ent->s.origin, ent->client->ps.viewoffset, view_start);
	VectorMA(view_start, 8192, forward, end);
	tr = LagComp_Trace(ent, view_start, NULL, NULL, end, ent, MASK_SHOT);
	if (tr.fraction < 1.0f)
	{
		VectorCopy(tr.endpos, end);
	}
	VectorSubtract(end, start, aimdir);
	VectorNormalize(aimdir);

	if (is_quad)
	{
		damage *= 4;
		kick *= 4;
	}

	spread_mult = PP_Weapon_GetSpreadMultiplier(ent, weapon);
	hspread = (int)(params->hspread * spread_mult);
	vspread = (int)(params->vspread * spread_mult);
	fire_shotgun(ent, start, aimdir, damage, kick, hspread, vspread, pellets, mod);

	/* send muzzle flash */
	gi.WriteByte(svc_muzzleflash);
	gi.WriteShort(ent - g_edicts);
	gi.WriteByte(flash | is_silenced);
	gi.multicast(ent->s.origin, MULTICAST_PVS);

	PlayerNoise(ent, start, PNOISE_WEAPON);

	if (!((int)dmflags->value & DF_INFINITE_AMMO))
	{
		ent->client->pers.inventory[ent->client->ammo_index]--;
	}
}

void
weapon_shotgun_fire(edict_t *ent)
{
	if (!ent)
	{
		return;
	}
	if (ent->client->ps.gunframe != 9)
	{
		int pellets = deathmatch->value ? DEFAULT_DEATHMATCH_SHOTGUN_COUNT : DEFAULT_SHOTGUN_COUNT;
		FireShotgunShell(ent, WEAP_PP_SHOTGUN, pellets, 8, MOD_SHOTGUN, MZ_SHOTGUN);
	}
	ent->client->ps.gunframe++;
}

void
Weapon_Shotgun(edict_t *ent)
{
	static int pause_frames[] = {22, 28, 34, 0};
	static int fire_frames[] = {8, 9, 0};

	if (!ent)
	{
		return;
	}

	Weapon_Generic(ent, 7, 18, 36, 39, pause_frames,
			fire_frames, weapon_shotgun_fire);
}

static void
ThunderheadFire(edict_t *ent)
{
	gclient_t *client = ent->client;
	const pp_hitscan_params_t *params = &PP_Weapon_GetParams(WEAP_PP_THUNDERHEAD)->hitscan;
	qboolean first_shot = client->machinegun_shots < 0;

	if (client->newweapon || (!first_shot && !(client->buttons & BUTTON_ATTACK)))
	{
		client->machinegun_shots = 0;
		client->ps.gunframe = 6;
		return;
	}
	if (client->pers.inventory[client->ammo_index] <= 0)
	{
		client->machinegun_shots = 0;
		client->ps.gunframe = 7;
		if (level.time >= ent->pain_debounce_time)
		{
			gi.sound(ent, CHAN_VOICE, gi.soundindex("weapons/noammo.wav"), 1, ATTN_NORM, 0);
			ent->pain_debounce_time = level.time + 1;
		}
		NoAmmoWeaponChange(ent);
		return;
	}

	/* Fire immediately on a new press, then pace the burst on server ticks. */
	if (first_shot)
	{
		client->machinegun_shots = AUTOMATIC_SHOT_UNITS - 1;
	}
	if (!AutomaticShotCount(ent, Q_min(params->rate_rps, 10.0f)))
	{
		client->ps.gunframe = 4;
		return;
	}

	client->ps.gunframe = 5;
	FireShotgunShell(ent, WEAP_PP_THUNDERHEAD, params->pellet_count, 5,
		MOD_THUNDERHEAD, MZ_THUNDERHEAD);
	PP_Weapon_AddBloom(ent, WEAP_PP_THUNDERHEAD);
	Weapon_AttackAnimation(ent);
}

void
Weapon_Thunderhead(edict_t *ent)
{
	static int fire_frames[] = {4, 5, 0};

	if (!ent)
	{
		return;
	}
	if (ent->client->weaponstate == WEAPON_READY)
	{
		ent->client->machinegun_shots = -1;
	}
	PP_Weapon_UpdateBloom(ent, WEAP_PP_THUNDERHEAD, FRAMETIME);
	Weapon_Generic(ent, 3, 6, 14, 18, NULL, fire_frames, ThunderheadFire);
}

void
weapon_supershotgun_fire(edict_t *ent)
{
	vec3_t start;
	vec3_t forward, right;
	vec3_t angles;
	vec3_t muzzle_forward, muzzle_right;
	vec3_t view_start, end, aimdir;
	trace_t tr;
	vec3_t offset;
	vec3_t v;
	int damage = 6;
	int kick = 12;
	int hspread, vspread;
	float spread_mult;

	if (!ent)
	{
		return;
	}

	ent->client->kick_angles[0] = -2;
	VectorAdd(ent->client->v_angle, ent->client->kick_angles, angles);
	AngleVectors(angles, forward, right, NULL);
	VectorScale(forward, -2, ent->client->kick_origin);

	if (is_quad)
	{
		damage *= 4;
		kick *= 4;
	}

	v[PITCH] = angles[PITCH];
	v[YAW] = angles[YAW] - 5;
	v[ROLL] = angles[ROLL];
	AngleVectors(v, forward, right, NULL);
	VectorCopy(forward, muzzle_forward);
	VectorCopy(right, muzzle_right);
	VectorSet(offset, 0, 8, ent->viewheight - 8);
	P_ProjectSource(ent, offset, muzzle_forward, muzzle_right, start);
	VectorAdd(ent->s.origin, ent->client->ps.viewoffset, view_start);
	VectorMA(view_start, 8192, forward, end);
	tr = LagComp_Trace(ent, view_start, NULL, NULL, end, ent, MASK_SHOT);
	if (tr.fraction < 1.0f)
	{
		VectorCopy(tr.endpos, end);
	}
	VectorSubtract(end, start, aimdir);
	VectorNormalize(aimdir);
	
	spread_mult = PP_Weapon_GetSpreadMultiplier(ent, WEAP_PP_DOUBLE_BARREL);
	hspread = (int)(DEFAULT_SHOTGUN_HSPREAD * spread_mult);
	vspread = (int)(DEFAULT_SHOTGUN_VSPREAD * spread_mult);
	
	fire_shotgun(ent, start, aimdir, damage, kick,
			hspread, vspread,
			DEFAULT_SSHOTGUN_COUNT / 2, MOD_SSHOTGUN);
	
	v[YAW] = angles[YAW] + 5;
	AngleVectors(v, forward, right, NULL);
	VectorCopy(forward, muzzle_forward);
	VectorCopy(right, muzzle_right);
	VectorSet(offset, 0, 8, ent->viewheight - 8);
	P_ProjectSource(ent, offset, muzzle_forward, muzzle_right, start);
	VectorAdd(ent->s.origin, ent->client->ps.viewoffset, view_start);
	VectorMA(view_start, 8192, forward, end);
	tr = LagComp_Trace(ent, view_start, NULL, NULL, end, ent, MASK_SHOT);
	if (tr.fraction < 1.0f)
	{
		VectorCopy(tr.endpos, end);
	}
	VectorSubtract(end, start, aimdir);
	VectorNormalize(aimdir);
	
	fire_shotgun(ent, start, aimdir, damage, kick,
			hspread, vspread,
			DEFAULT_SSHOTGUN_COUNT / 2, MOD_SSHOTGUN);

	/* send muzzle flash */
	gi.WriteByte(svc_muzzleflash);
	gi.WriteShort(ent - g_edicts);
	gi.WriteByte(MZ_SSHOTGUN | is_silenced);
	gi.multicast(ent->s.origin, MULTICAST_PVS);

	ent->client->ps.gunframe++;
	PlayerNoise(ent, start, PNOISE_WEAPON);

	if (!((int)dmflags->value & DF_INFINITE_AMMO))
	{
		ent->client->pers.inventory[ent->client->ammo_index] -= 2;
	}
}

void
Weapon_SuperShotgun(edict_t *ent)
{
	static int pause_frames[] = {29, 42, 57, 0};
	static int fire_frames[] = {7, 0};

	if (!ent)
	{
		return;
	}

	Weapon_Generic(ent, 6, 17, 57, 61, pause_frames,
			fire_frames, weapon_supershotgun_fire);
}

/* ====================================================================== */

/* RAILGUN */

void
weapon_railgun_fire(edict_t *ent)
{
	vec3_t start;
	vec3_t forward, right, up;
	int damage;
	int kick;
	int hspread, vspread;
	float spread_mult;

	if (!ent)
	{
		return;
	}

	if (deathmatch->value)
	{
		damage = 100;
		kick = 200;
	}
	else
	{
		damage = 100;
		kick = 250;
	}

	if (is_quad)
	{
		damage *= 4;
		kick *= 4;
	}

	/* Compute aim from raw view angle for pixel-perfect accuracy */
	AngleVectors(ent->client->v_angle, forward, right, up);

	/* Apply visual recoil after computing aim */
	ent->client->kick_angles[0] = -1;
	VectorScale(forward, -2, ent->client->kick_origin);

	/* Fire from eye position for perfect crosshair alignment */
	VectorAdd(ent->s.origin, ent->client->ps.viewoffset, start);

	spread_mult = PP_Weapon_GetSpreadMultiplier(ent, WEAP_PP_SNIPER_RIFLE);
	hspread = (int)(DEFAULT_BULLET_HSPREAD * spread_mult);
	vspread = (int)(DEFAULT_BULLET_VSPREAD * spread_mult);

	/* Use precise firing to avoid vectoangles grid-snap */
	fire_bullet_precise(ent, start, forward, right, up, damage, kick, hspread, vspread, MOD_RAILGUN);
	PP_Weapon_AddBloom(ent, WEAP_PP_SNIPER_RIFLE);


	/* send muzzle flash */
	gi.WriteByte(svc_muzzleflash);
	gi.WriteShort(ent - g_edicts);
	gi.WriteByte(MZ_RAILGUN | is_silenced);
	gi.multicast(ent->s.origin, MULTICAST_PVS);

	ent->client->ps.gunframe++;
	PlayerNoise(ent, start, PNOISE_WEAPON);

	if (!((int)dmflags->value & DF_INFINITE_AMMO))
	{
		ent->client->pers.inventory[ent->client->ammo_index]--;
	}
}

void
Weapon_Railgun(edict_t *ent)
{
	static int pause_frames[] = {56, 0};
	static int fire_frames[] = {4, 0};

	if (!ent)
	{
		return;
	}

	Weapon_Generic(ent, 3, 18, 56, 61, pause_frames,
			fire_frames, weapon_railgun_fire);
}

/* ====================================================================== */

/* Mortar Cannon (formerly BFG10K) */

void
weapon_bfg_fire(edict_t *ent)
{
	vec3_t offset, start, eye, forward, right;
	float damage_radius = 480;
	int damage;

	if (!ent)
	{
		return;
	}

	if (deathmatch->value)
	{
		damage = 200;
	}
	else
	{
		damage = 500;
	}

	/* Check if we have ammo */
	if (ent->client->pers.inventory[ent->client->ammo_index] < 1)
	{
		ent->client->ps.gunframe++;
		return;
	}

	if (is_quad)
	{
		damage *= 4;
	}

	AngleVectors(ent->client->v_angle, forward, right, NULL);

	VectorScale(forward, -2, ent->client->kick_origin);

	/* make a big pitch kick with an inverse fall */
	ent->client->v_dmg_pitch = -40;
	ent->client->v_dmg_roll = crandom() * 8;
	ent->client->v_dmg_time = level.time + DAMAGE_TIME;

	VectorSet(offset, 8, 8, ent->viewheight - 8);
	P_ProjectSource(ent, offset, forward, right, start);

	/* send muzzle flash */
	gi.WriteByte(svc_muzzleflash);
	gi.WriteShort(ent - g_edicts);
	gi.WriteByte(MZ_BFG | is_silenced);
	gi.multicast(ent->s.origin, MULTICAST_PVS);

	/* The strike lands under the crosshair, so aim from the eye. */
	VectorCopy(ent->s.origin, eye);
	eye[2] += ent->viewheight;
	fire_mortar(ent, start, eye, forward, damage, damage_radius);

	ent->client->ps.gunframe++;

	PlayerNoise(ent, start, PNOISE_WEAPON);

	if (!((int)dmflags->value & DF_INFINITE_AMMO))
	{
		ent->client->pers.inventory[ent->client->ammo_index] -= 1;
	}
}

void
Weapon_BFG(edict_t *ent)
{
	static int pause_frames[] = {39, 45, 50, 55, 0};
	static int fire_frames[] = {9, 0};

	if (!ent)
	{
		return;
	}

	Weapon_Generic(ent, 8, 32, 55, 58, pause_frames,
			fire_frames, weapon_bfg_fire);
}
