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
 * Interface between client <-> game and client calculations.
 *
 * =======================================================================
 */

#include "../header/local.h"
#include "../header/pp_jump_sound.h"
#include "../monster/misc/player.h"

void ClientUserinfoChanged(edict_t *ent, char *userinfo);
void Touch_Item(edict_t *ent, edict_t *other, cplane_t *plane, csurface_t *surf);

/*
 * The ugly as hell coop spawnpoint fixup function.
 * While coop was planed by id, it wasn't part of
 * the initial release and added later with patch
 * to version 2.00. The spawnpoints in some maps
 * were SNAFU, some have wrong targets and some
 * no name at all. Fix this by matching the coop
 * spawnpoint target names to the nearest named
 * single player spot.
 */
void
SP_FixCoopSpots(edict_t *self)
{
	edict_t *spot;
	vec3_t d;

	if (!self)
	{
		return;
	}

	spot = NULL;

	while (1)
	{
		spot = G_Find(spot, FOFS(classname), "info_player_start");

		if (!spot)
		{
			return;
		}

		if (!spot->targetname)
		{
			continue;
		}

		VectorSubtract(self->s.origin, spot->s.origin, d);

		if (VectorLength(d) < 550)
		{
			if ((!self->targetname) || (Q_stricmp(self->targetname, spot->targetname) != 0))
			{
				self->targetname = spot->targetname;
			}

			return;
		}
	}
}

/*
 * Some maps have no coop spawnpoints at
 * all. Add these by injecting entities
 * into the map where they should have
 * been
 */
void
SP_CreateCoopSpots(edict_t *self)
{
	edict_t *spot;

	if (!self)
	{
		return;
	}

	if (Q_stricmp(level.mapname, "security") == 0)
	{
		spot = G_Spawn();
		spot->classname = "info_player_coop";
		spot->s.origin[0] = 188 - 64;
		spot->s.origin[1] = -164;
		spot->s.origin[2] = 80;
		spot->targetname = "jail3";
		spot->s.angles[1] = 90;

		spot = G_Spawn();
		spot->classname = "info_player_coop";
		spot->s.origin[0] = 188 + 64;
		spot->s.origin[1] = -164;
		spot->s.origin[2] = 80;
		spot->targetname = "jail3";
		spot->s.angles[1] = 90;

		spot = G_Spawn();
		spot->classname = "info_player_coop";
		spot->s.origin[0] = 188 + 128;
		spot->s.origin[1] = -164;
		spot->s.origin[2] = 80;
		spot->targetname = "jail3";
		spot->s.angles[1] = 90;

		return;
	}
}

/*
 * Some maps have no unnamed (e.g. generic)
 * info_player_start. This is no problem in
 * normal gameplay, but if the map is loaded
 * via console there is a huge chance that
 * the player will spawn in the wrong point.
 * Therefore create an unnamed info_player_start
 * at the correct point.
 */
static void
CreateUnnamedSpawnpoint(const edict_t *self, const char *mapname, const char *spotname)
{
	edict_t *spot;

	if (Q_stricmp(level.mapname, mapname) != 0)
	{
		return;
	}

	if (!self->targetname || Q_stricmp(self->targetname, spotname) != 0)
	{
		return;
	}

	spot = G_SpawnOptional();

	if (!spot)
	{
		return;
	}

	spot->classname = "info_player_start";

	VectorCopy(self->s.origin, spot->s.origin);
	spot->s.angles[1] = self->s.angles[1];
}

void
SP_CreateUnnamedSpawn(edict_t *self)
{
	if (!self)
	{
		return;
	}

	CreateUnnamedSpawnpoint(self, "mine1",  "mintro");
	CreateUnnamedSpawnpoint(self, "mine2",  "mine1");
	CreateUnnamedSpawnpoint(self, "mine3",  "mine2a");
	CreateUnnamedSpawnpoint(self, "mine4",  "mine3");
	CreateUnnamedSpawnpoint(self, "power2", "power1");
	CreateUnnamedSpawnpoint(self, "waste1", "power2");
	CreateUnnamedSpawnpoint(self, "waste2", "waste1");
	CreateUnnamedSpawnpoint(self, "city2",  "city2NL");
}

/*
 * QUAKED info_player_start (1 0 0) (-16 -16 -24) (16 16 32)
 *
 * The normal starting point for a level.
 */
void
SP_info_player_start(edict_t *self)
{
	if (!self)
	{
		return;
	}

	/* Call function to hack unnamed spawn points */
	self->think = SP_CreateUnnamedSpawn;
	self->nextthink = level.time + FRAMETIME;

	if (coop->value &&
		Q_stricmp(level.mapname, "security") == 0)
	{
		/* invoke one of our gross, ugly, disgusting hacks */
		self->think = SP_CreateCoopSpots;
		self->nextthink = level.time + FRAMETIME;
	}
}

/*
 * QUAKED info_player_deathmatch (1 0 1) (-16 -16 -24) (16 16 32)
 *
 * potential spawning position for deathmatch games
 */
void
SP_info_player_deathmatch(edict_t *self)
{
	if (!self)
	{
		return;
	}

	if (!deathmatch->value)
	{
		G_FreeEdict(self);
		return;
	}

	self->svflags |= SVF_NOCLIENT;
}

/*
 * QUAKED info_player_coop (1 0 1) (-16 -16 -24) (16 16 32)
 * potential spawning position for coop games
 */
void
SP_info_player_coop(edict_t *self)
{
	if (!self)
	{
		return;
	}

	if (!coop->value)
	{
		G_FreeEdict(self);
		return;
	}

	if ((Q_stricmp(level.mapname, "jail2") == 0) ||
		(Q_stricmp(level.mapname, "jail4") == 0) ||
		(Q_stricmp(level.mapname, "mintro") == 0) ||
		(Q_stricmp(level.mapname, "mine1") == 0) ||
		(Q_stricmp(level.mapname, "mine2") == 0) ||
		(Q_stricmp(level.mapname, "mine3") == 0) ||
		(Q_stricmp(level.mapname, "mine4") == 0) ||
		(Q_stricmp(level.mapname, "lab") == 0) ||
		(Q_stricmp(level.mapname, "boss1") == 0) ||
		(Q_stricmp(level.mapname, "fact1") == 0) ||
		(Q_stricmp(level.mapname, "fact3") == 0) ||
		(Q_stricmp(level.mapname, "waste1") == 0) || /* really? */
		(Q_stricmp(level.mapname, "biggun") == 0) ||
		(Q_stricmp(level.mapname, "space") == 0) ||
		(Q_stricmp(level.mapname, "command") == 0) ||
		(Q_stricmp(level.mapname, "power2") == 0) ||
		(Q_stricmp(level.mapname, "strike") == 0) ||
		(Q_stricmp(level.mapname, "city2") == 0))
	{
		/* invoke one of our gross, ugly, disgusting hacks */
		self->think = SP_FixCoopSpots;
		self->nextthink = level.time + FRAMETIME;
	}
}

/*
 * QUAKED info_player_intermission (1 0 1) (-16 -16 -24) (16 16 32)
 * The deathmatch intermission point will be at one of these
 * Use 'angles' instead of 'angle', so you can set pitch or
 * roll as well as yaw.  'pitch yaw roll'
 */
void
SP_info_player_intermission(edict_t *self)
{
	/* This function cannot be removed
	 * since the info_player_intermission
	 * needs a callback function. Like
	 * every entity. */
}

/* ======================================================================= */

void
player_pain(edict_t *self /* unused */, edict_t *other /* unused */,
		float kick /* unused */, int damage /* unused */)
{
	/* Player pain is handled at the end
	 * of the frame in P_DamageFeedback.
	 * This function is still here since
	 * the player is an entity and needs
	 * a pain callback */
}

void
ClientObituary(edict_t *self, edict_t *inflictor,
		edict_t *attacker)
{
	int mod;
	char *message;
	const char *message2;
	const char *deed = "YOU ARE DOWN";
	qboolean ff;

	if (!self || !inflictor)
	{
		return;
	}

	if (coop->value && attacker && attacker->client)
	{
		meansOfDeath |= MOD_FRIENDLY_FIRE;
	}

	if (deathmatch->value || coop->value)
	{
		ff = meansOfDeath & MOD_FRIENDLY_FIRE;
		mod = meansOfDeath & ~MOD_FRIENDLY_FIRE;
		message = NULL;
		message2 = "";

		switch (mod)
		{
			case MOD_SUICIDE:
				message = "suicides";
				break;
			case MOD_FALLING:
				message = "cratered";
				deed = "YOU FELL TOO FAR";
				break;
			case MOD_CRUSH:
				message = "was squished";
				deed = "YOU GOT SQUASHED";
				break;
			case MOD_RUN_OVER:
				if (!attacker || !attacker->client)
					message = "was run over";
				break;
			case MOD_WATER:
				message = "sank like a rock";
				deed = "YOU RAN OUT OF AIR";
				break;
			case MOD_SLIME:
				message = "melted";
				deed = "YOU FELL IN";
				break;
			case MOD_LAVA:
				message = "does a back flip into the lava";
				deed = "YOU FELL IN";
				break;
			case MOD_EXPLOSIVE:
			case MOD_BARREL:
				message = "blew up";
				break;
			case MOD_EXIT:
				message = "found a way out";
				break;
			case MOD_TARGET_LASER:
				message = "saw the light";
				break;
			case MOD_TARGET_BLASTER:
				message = "got blasted";
				break;
			case MOD_BOMB:
			case MOD_SPLASH:
			case MOD_TRIGGER_HURT:
				message = "was in the wrong place";
				break;
			case MOD_TANK_DESTROYED:
			case MOD_JEEP_DESTROYED:
				if (!attacker || !attacker->client)
				{
					message = mod == MOD_JEEP_DESTROYED ?
						"went down with their jeep" : "went down with their tank";
				}
				break;
		}

		if (attacker == self)
		{
			if (mod != MOD_SUICIDE)
			{
				deed = "YOU GOT YOURSELF";
			}
			switch (mod)
			{
				case MOD_HELD_GRENADE:
					message = "held a Hand Grenade too long";
					message2 = "Hand Grenade";
					break;
				case MOD_PROX_MINE:
					message = "triggered their own Proximity Mine";
					message2 = "Proximity Mine";
					break;
				case MOD_MORTAR:
					message = "hit their own position with the Mortar Cannon";
					message2 = "Mortar Cannon";
					break;
				case MOD_AIR_SUPPORT:
					message = "ran into their own Air Support strike";
					message2 = "Air Support strike";
					break;
				case MOD_HANDGRENADE:
				case MOD_HG_SPLASH:
					message = inflictor->classname && !strcmp(inflictor->classname, "dm_firecracker") ?
						"stepped on their own M60 Firecracker" : "stepped on their own Hand Grenade";
					message2 = message + strlen("stepped on their own ");
					break;
				case MOD_GRENADE:
				case MOD_G_SPLASH:
					message = "got too close to their own Grenade Launcher blast";
					message2 = "Grenade Launcher";
					break;
				case MOD_ROCKET:
				case MOD_R_SPLASH:
					message = inflictor->activator ? "was hit by their own vehicle rocket" :
						"got too close to their own Rocket Launcher blast";
					message2 = inflictor->activator ? "vehicle rocket" : "Rocket Launcher";
					break;
				case MOD_FLAME:
				case MOD_FLAME_SPLASH:
				case MOD_BURNING:
					message = "caught fire from their own M1 Flamethrower";
					message2 = "M1 Flamethrower";
					break;
				case MOD_BFG_BLAST:
					message = "hit their own position with the Mortar Cannon";
					message2 = "Mortar Cannon";
					break;
				case MOD_TANK_DESTROYED:
					message = "went down with their tank";
					break;
				case MOD_JEEP_DESTROYED:
					message = "went down with their jeep";
					break;
				default:
					message = "took their own life";
					break;
			}
		}

		if (message)
		{
			gi.bprintf(PRINT_MEDIUM, "%s %s.\n",
					self->client->pers.netname,
					message);

			if (deathmatch->value)
			{
				DM_SetDeathWords(self, NULL, deed, message2[0] ? va("WITH YOUR OWN %s", message2) : "");
				DM_ChangeScore(self, -1);
			}

			self->enemy = NULL;
			return;
		}

		self->enemy = attacker;

		if (attacker && attacker->client)
		{
			switch (mod)
			{
				case MOD_BLASTER:
					message = "was shot by";
					message2 = DM_HasPerk(attacker, PERK_DUAL_PISTOLS) ? "'s Dual Pistols" : "'s Pistol";
					break;
				case MOD_CLAWS: case MOD_LUNGE: case MOD_FUMES: case MOD_BLOAT:
				case MOD_SPORE: case MOD_VOMIT: case MOD_BOULDER: case MOD_PUNCH: case MOD_LEAP:
				{
					static const char *const names[] = {
						"'s Claws", "'s Lunge", "'s Toxic Fumes", "'s Bloat",
						"'s Volatile Spores", "'s Vomit", "'s Boulder", "'s Monstrous Punch", "'s Leap"
					};
					message = "fell to";
					message2 = names[mod - MOD_CLAWS];
					break;
				}
				case MOD_KNIFE:
					message = "was slashed by";
					message2 = "'s Knife";
					break;
				case MOD_SHOTGUN:
					message = "was gunned down by";
					message2 = "'s Shotgun";
					break;
				case MOD_SSHOTGUN:
					message = "was blown away by";
					message2 = "'s Double Barrel Shotgun";
					break;
				case MOD_THUNDERHEAD:
					message = "was blasted by";
					message2 = "'s Thunderhead";
					break;
				case MOD_TANK_DESTROYED:
					message = "lost their tank to";
					break;
				case MOD_JEEP_DESTROYED:
					message = "lost their jeep to";
					break;
				case MOD_MACHINEGUN:
					message = "was shot by";
					message2 = attacker->client->tank ? "'s tank machine gun" :
						PP_HelicopterForPilot(attacker) ? "'s helicopter machine gun" : "'s Rifle";
					break;
				case MOD_SMG:
					message = "was shot by";
					message2 = "'s SMG";
					break;
				case MOD_CHAINGUN:
					message = "was cut down by";
					message2 = attacker->client->dm_mount ? "'s Mounted M60" : "'s Heavy Machinegun";
					break;
				case MOD_GRENADE:
				case MOD_G_SPLASH:
					message = "was hit by";
					message2 = "'s Grenade Launcher";
					break;
				case MOD_ROCKET:
				case MOD_R_SPLASH:
					message = "was hit by";
					message2 = "'s Rocket Launcher";
					if (inflictor->activator && inflictor->owner && inflictor->owner->classname)
						message2 = !strcmp(inflictor->owner->classname, "monster_plastic_helicopter") ?
							"'s helicopter rockets" : "'s tank cannon";
					break;
				case MOD_RAILGUN:
					message = "was picked off by";
					message2 = "'s Sniper Rifle";
					break;
				case MOD_BFG_LASER:
				case MOD_BFG_BLAST:
				case MOD_BFG_EFFECT:
				case MOD_MORTAR:
					message = "was shelled by";
					message2 = "'s Mortar Cannon";
					break;
				case MOD_HANDGRENADE:
				case MOD_HELD_GRENADE:
				case MOD_HG_SPLASH:
					message = "didn't see";
					message2 = inflictor->classname && !strcmp(inflictor->classname, "dm_firecracker") ?
						"'s M60 Firecracker" : "'s Hand Grenade";
					break;
				case MOD_PROX_MINE:
					message = "triggered";
					message2 = "'s Proximity Mine";
					break;
				case MOD_AIR_SUPPORT:
					message = "was caught in";
					message2 = "'s Air Support strike";
					break;
				case MOD_SHOCKWAVE:
					message = "was swept away by";
					message2 = "'s Shockwave";
					break;
				case MOD_RUN_OVER:
					message = "was run over by";
					break;
				case MOD_TELEFRAG:
					message = "tried to invade";
					message2 = "'s personal space";
					break;
				case MOD_HYPERBLASTER:
				case MOD_FLAME:
				case MOD_FLAME_SPLASH:
				case MOD_BURNING:
					message = "was torched by";
					message2 = "'s M1 Flamethrower";
					break;
			}

			if (message)
			{
				gi.bprintf(PRINT_MEDIUM, "%s %s %s%s\n",
						self->client->pers.netname,
						message, attacker->client->pers.netname,
						message2);

				if (deathmatch->value)
				{
					const char *weapon = message2[0] ? message2 + strlen("'s ") : "";

					if (ff || (DM_IsTeamMatch() && OnSameTeam(self, attacker)))
					{
						weapon = weapon[0] ? va("OOPS, SAME TEAM: %s", weapon) : "OOPS, SAME TEAM";
					}
					else switch (mod)
					{
						case MOD_RUN_OVER: weapon = "RUN OVER"; break;
						case MOD_TELEFRAG: weapon = "STANDING IN THE SAME SPOT"; break;
						case MOD_TANK_DESTROYED: weapon = "IN YOUR TANK"; break;
						case MOD_JEEP_DESTROYED: weapon = "IN YOUR JEEP"; break;
						default: weapon = va("WITH THE %s", weapon); break;
					}
					DM_SetDeathWords(self, attacker, "GOT YOU", weapon);

					if (ff || (DM_IsTeamMatch() && OnSameTeam(self, attacker)))
					{
						DM_ChangeScore(attacker, -1);
					}
					else
					{
						DM_ChangeScore(attacker, 1);
						DM_RewardFrag(attacker, self);
					}
				}

				return;
			}
		}
	}

	gi.bprintf(PRINT_MEDIUM, "%s died.\n", self->client->pers.netname);

	if (deathmatch->value)
	{
		DM_SetDeathWords(self, NULL, deed, "");
		DM_ChangeScore(self, -1);
	}
}

void
TossClientWeapon(edict_t *self)
{
	gitem_t *item;
	edict_t *drop;
	qboolean quad;
	float spread;

	if (!self)
	{
		return;
	}

	if (!deathmatch->value)
	{
		return;
	}

	item = self->client->pers.weapon;

	if (self->client->ammo_index &&
		!self->client->pers.inventory[self->client->ammo_index])
	{
		item = NULL;
	}

	if (item && !DM_DeathDropAllowed(item))
	{
		item = NULL;
	}

	if (!((int)(dmflags->value) & DF_QUAD_DROP) ||
		!DM_DeathDropAllowed(FindItemByClassname("item_quad")))
	{
		quad = false;
	}
	else
	{
		quad = (self->client->quad_framenum > (level.framenum + 10));
	}

	if (item && quad)
	{
		spread = 22.5;
	}
	else
	{
		spread = 0.0;
	}

	if (item)
	{
		self->client->v_angle[YAW] -= spread;
		drop = Drop_Item(self, item);
		self->client->v_angle[YAW] += spread;
		drop->spawnflags = DROPPED_PLAYER_ITEM;
	}

	if (quad)
	{
		self->client->v_angle[YAW] += spread;
		drop = Drop_Item(self, FindItemByClassname("item_quad"));
		self->client->v_angle[YAW] -= spread;
		drop->spawnflags |= DROPPED_PLAYER_ITEM;

		drop->touch = Touch_Item;
		drop->nextthink = level.time +
						  (self->client->quad_framenum -
						   level.framenum) * FRAMETIME;
		drop->think = G_FreeEdict;
	}
}

void
LookAtKiller(edict_t *self, edict_t *inflictor, edict_t *attacker)
{
	vec3_t dir;

	if (!self)
	{
		return;
	}

	if (attacker && (attacker != world) && (attacker != self))
	{
		VectorSubtract(attacker->s.origin, self->s.origin, dir);
	}
	else if (inflictor && (inflictor != world) && (inflictor != self))
	{
		VectorSubtract(inflictor->s.origin, self->s.origin, dir);
	}
	else
	{
		self->client->killer_yaw = self->s.angles[YAW];
		return;
	}

	if (dir[0])
	{
		self->client->killer_yaw = 180 / M_PI *atan2(dir[1], dir[0]);
	}
	else
	{
		self->client->killer_yaw = 0;

		if (dir[1] > 0)
		{
			self->client->killer_yaw = 90;
		}
		else if (dir[1] < 0)
		{
			self->client->killer_yaw = -90;
		}
	}

	if (self->client->killer_yaw < 0)
	{
		self->client->killer_yaw += 360;
	}
}

void
player_die(edict_t *self, edict_t *inflictor, edict_t *attacker,
		int damage, vec3_t point /* unused */)
{
	int n;

	if (!self || !inflictor || !attacker)
	{
		return;
	}

	PP_Tank_ReleaseDriver(self);
	DM_LeaveMount(self);
	PP_Jeep_ReleaseDriver(self);
	PP_HelicopterExit(self, true);
	self->client->ps.pmove.pm_flags &= ~(PMF_ON_LADDER | PMF_GRAPPLING | PMF_CHUTE_OPEN | PMF_WALL_RUN);
	self->client->ps.stats[STAT_GRAPPLE_FLIGHT] = 0;
	self->client->claw_windup = 0;
	int mod = meansOfDeath & ~MOD_FRIENDLY_FIRE;
	qboolean instant = mod == MOD_TANK_DESTROYED || mod == MOD_JEEP_DESTROYED || mod == MOD_RUN_OVER;
	if (instant ? Coop_WaitPlayer(self) : Coop_DownPlayer(self))
	{
		return;
	}

	VectorClear(self->avelocity);

	self->takedamage = DAMAGE_YES;
	self->movetype = MOVETYPE_TOSS;

	self->s.modelindex2 = 0; /* remove linked weapon model */
	self->s.modelindex3 = 0; /* fold the parachute before copying the body */

	self->s.angles[0] = 0;
	self->s.angles[2] = 0;

	self->s.sound = 0;
	self->client->weapon_sound = 0;

	self->svflags |= SVF_DEADMONSTER;

	if (!self->deadflag)
	{
		self->client->respawn_time = level.time + DM_RespawnDelay() *
			(100 - QM_ZombieBonus(self->client, QM_REANIMATION)) / 100.0f;
		LookAtKiller(self, inflictor, attacker);
		self->client->ps.pmove.pm_type = PM_DEAD;
		/* Capture the body before DM_RecordDeath ends the ultimate, even
		 * if the form changed since the last snapshot. */
		if (DM_IsZombie(self))
		{
			self->s.renderfx = RF_IR_VISIBLE | RF_PP_INFECTED;
			if (Z_Active(self, ZULT_MONSTROSITY))
				self->s.renderfx |= RF_PP_MONSTER;
		}
		DM_RecordDeath(self);
		MissionLog_Death(self, attacker, meansOfDeath & ~MOD_FRIENDLY_FIRE);
		MatchLog_Kill(self, attacker, meansOfDeath & ~MOD_FRIENDLY_FIRE);
		qboolean infected = self->client->deathmatch_round.infected;
		ClientObituary(self, inflictor, attacker);
		DM_ModeDeath(self, attacker);
		if (deathmatch->value && self->client->deathmatch_round.infected && !infected)
		{
			qboolean caught = attacker->client && attacker != self && attacker->client->deathmatch_round.infected;
			DM_SetDeathWords(self, caught ? attacker : NULL, caught ? "CAUGHT YOU" : "YOU ARE DOWN",
				"YOU ARE A ZOMBIE NOW");
		}
		if (deathmatch->value)
			Brain_Death(self, attacker, meansOfDeath);
		TossClientWeapon(self);

		if (deathmatch->value)
		{
			if (self->client->respawn_shop)
				self->client->quartermaster.redraw = true;
			else
			{
				self->client->showinventory = self->client->showhelp = false;
				self->client->showscores = true;
				DeathmatchScoreboardMessage(self, self->enemy);
				gi.unicast(self, true);
			}
		}

		/* clear inventory: this is kind of ugly, but
		   it's how we want to handle keys in coop */
		for (n = 0; n < game.num_items; n++)
		{
			if (coop->value && itemlist[n].flags & IT_KEY)
			{
				self->client->resp.coop_respawn.inventory[n] =
					self->client->pers.inventory[n];
			}

			self->client->pers.inventory[n] = 0;
		}
	}

	/* remove powerups */
	self->client->quad_framenum = 0;
	self->client->invincible_framenum = 0;
	self->client->breather_framenum = 0;
	self->client->enviro_framenum = 0;
	self->flags &= ~FL_POWER_ARMOR;

	if (self->health < -40)
	{
		/* gib (sound is played at end of server frame) */
		self->sounds = gi.soundindex("misc/udeath.wav");

		for (n = 0; n < 4; n++)
		{
			ThrowGib(self, "models/objects/gibs/sm_meat/tris.md2",
					damage, GIB_ORGANIC);
		}

		ThrowClientHead(self, damage);

		self->takedamage = DAMAGE_NO;
	}
	else
	{
		/* normal death */
		PM_DeadBounds(PM_DEAD, self->mins, self->maxs);
		if (!self->deadflag)
		{
			static int i;

			i = (i + 1) % 3;

			/* start a death animation */
			self->client->anim_priority = ANIM_DEATH;

			if (self->client->ps.pmove.pm_flags & PMF_DUCKED)
			{
				self->s.frame = FRAME_crdeath1 - 1;
				self->client->anim_end = FRAME_crdeath5;
			}
			else
			{
				switch (i)
				{
					case 0:
						self->s.frame = FRAME_death101 - 1;
						self->client->anim_end = FRAME_death106;
						break;
					case 1:
						self->s.frame = FRAME_death201 - 1;
						self->client->anim_end = FRAME_death206;
						break;
					case 2:
						self->s.frame = FRAME_death301 - 1;
						self->client->anim_end = FRAME_death308;
						break;
				}
			}

			/* sound is played at end of server frame */
			if (!self->sounds)
			{
				self->sounds = gi.soundindex(va("*death%i.wav",
								(randk() % 4) + 1));
			}
		}
	}

	self->deadflag = DEAD_DEAD;

	gi.linkentity(self);
}

/* ======================================================================= */

/*
 * This is only called when the game first
 * initializes in single player, but is called
 * after each death and level change in deathmatch
 */
void
InitClientPersistant(gclient_t *client)
{
	gitem_t *item;

	if (!client)
	{
		return;
	}

	memset(&client->pers, 0, sizeof(client->pers));
	memset(&client->quartermaster, 0, sizeof(client->quartermaster));
	memset(&client->range_progress, 0, sizeof(client->range_progress));
	memset(&client->campaign, 0, sizeof(client->campaign));
	memset(&client->loadout, 0, sizeof(client->loadout));
	client->weapon_state.selected_throwable = AMMO_THROWABLE_GRENADE;

	item = FindItem("Blaster");
	client->pers.selected_item = ITEM_INDEX(item);
	client->pers.inventory[client->pers.selected_item] = 1;

	client->pers.weapon = item;

	item = FindItem("Knife");
	client->pers.inventory[ITEM_INDEX(item)] = 1;

	item = FindItem("Light Bullets");
	client->pers.inventory[ITEM_INDEX(item)] = item->quantity;

	client->pers.health = client->pers.max_health = DM_StartingHealth();

	client->pers.max_bullets = 999;
	client->pers.max_shells = 999;
	client->pers.max_rockets = 999;
	client->pers.max_grenades = 999;
	client->pers.max_cells = 999;
	client->pers.max_slugs = 999;
	client->pers.max_gl_rounds = 100;

	client->pers.connected = true;
}

void
InitClientResp(gclient_t *client)
{
	if (!client)
	{
		return;
	}

	memset(&client->resp, 0, sizeof(client->resp));
	memset(&client->deathmatch_round, 0, sizeof(client->deathmatch_round));
	client->resp.enterframe = level.framenum;
	client->resp.coop_respawn = client->pers;
}

/*
 * Some information that should be persistant, like health,
 * is still stored in the edict structure, so it needs to
 * be mirrored out to the client structure before all the
 * edicts are wiped.
 */
static void
SavePlayerData(edict_t *ent)
{
	gclient_t *client = ent->client;
	client->pers.health = Coop_IsIncapacitated(ent) ? ent->max_health : ent->health;
	client->pers.max_health = ent->max_health;
	client->pers.savedFlags = ent->flags & (FL_GODMODE | FL_NOTARGET | FL_POWER_ARMOR);
	if (coop->value)
	{
		client->pers.score = client->resp.score;
	}
}

void
SaveClientData(void)
{
	int i;
	edict_t *ent;

	for (i = 0; i < game.maxclients; i++)
	{
		ent = &g_edicts[1 + i];

		if (!ent->inuse)
		{
			continue;
		}

		SavePlayerData(ent);
	}
}

static void
FetchClientEntData(edict_t *ent)
{
	if (!ent)
	{
		return;
	}

	ent->health = ent->client->pers.health;
	ent->max_health = ent->client->pers.max_health;
	ent->flags |= ent->client->pers.savedFlags;

	if (coop->value)
	{
		ent->client->resp.score = ent->client->pers.score;
	}
}

/* ======================================================================= */

/*
 * Returns the distance to the
 * nearest player from the given spot
 */
float
PlayersRangeFromSpot(edict_t *spot)
{
	edict_t *player;
	float bestplayerdistance;
	vec3_t v;
	int n;
	float playerdistance;

	if (!spot)
	{
		return 0.0;
	}

	bestplayerdistance = 9999999;

	for (n = 1; n <= maxclients->value; n++)
	{
		player = &g_edicts[n];

		if (!player->inuse)
		{
			continue;
		}

		if (player->health <= 0)
		{
			continue;
		}

		VectorSubtract(spot->s.origin, player->s.origin, v);
		playerdistance = VectorLength(v);

		if (playerdistance < bestplayerdistance)
		{
			bestplayerdistance = playerdistance;
		}
	}

	return bestplayerdistance;
}

/*
 * go to a random point, but NOT the two
 * points closest to other players
 */
edict_t *
SelectRandomDeathmatchSpawnPoint(void)
{
	edict_t *spot, *spot1, *spot2;
	int count = 0;
	int selection;
	float range, range1, range2;

	spot = NULL;
	range1 = range2 = 99999;
	spot1 = spot2 = NULL;

	while ((spot = G_Find(spot, FOFS(classname),
					"info_player_deathmatch")) != NULL)
	{
		count++;
		range = PlayersRangeFromSpot(spot);

		if (range < range1)
		{
			range1 = range;
			spot1 = spot;
		}
		else if (range < range2)
		{
			range2 = range;
			spot2 = spot;
		}
	}

	if (!count)
	{
		return NULL;
	}

	if (count <= 2)
	{
		spot1 = spot2 = NULL;
	}
	else
	{
		if (spot1)
		{
			count--;
		}

		if (spot2)
		{
			count--;
		}
	}

	selection = randk() % count;

	spot = NULL;

	do
	{
		spot = G_Find(spot, FOFS(classname), "info_player_deathmatch");

		if ((spot == spot1) || (spot == spot2))
		{
			selection++;
		}
	}
	while (selection--);

	return spot;
}

edict_t *
SelectFarthestDeathmatchSpawnPoint(void)
{
	edict_t *bestspot;
	float bestdistance, bestplayerdistance;
	edict_t *spot;

	spot = NULL;
	bestspot = NULL;
	bestdistance = 0;

	while ((spot = G_Find(spot, FOFS(classname),
					"info_player_deathmatch")) != NULL)
	{
		bestplayerdistance = PlayersRangeFromSpot(spot);

		if (bestplayerdistance > bestdistance)
		{
			bestspot = spot;
			bestdistance = bestplayerdistance;
		}
	}

	if (bestspot)
	{
		return bestspot;
	}

	/* if there is a player just spawned on each and every start spot/
	   we have no choice to turn one into a telefrag meltdown */
	spot = G_Find(NULL, FOFS(classname), "info_player_deathmatch");

	return spot;
}

/* True when a living, playing client could see someone standing on the spot. */
static qboolean
SpawnSpotSeen(const edict_t *spot)
{
	vec3_t eye, target;
	int n;

	VectorCopy(spot->s.origin, target);
	target[2] += 16;

	for (n = 1; n <= maxclients->value; n++)
	{
		edict_t *player = &g_edicts[n];
		trace_t tr;

		if (!player->inuse || !player->client || player->health <= 0 ||
			player->client->resp.spectator)
		{
			continue;
		}

		VectorCopy(player->s.origin, eye);
		eye[2] += player->viewheight;
		tr = gi.trace(eye, vec3_origin, vec3_origin, target, player, MASK_OPAQUE);
		if (tr.fraction == 1.0f)
		{
			return true;
		}
	}

	return false;
}

/* A random spot that no opponent can see and that is not right next to one;
 * the farthest spot when every spot is seen. Farthest-only spawning sends a
 * player to the same few spots of a small arena, where they are easy to camp. */
static edict_t *
SelectSafeDeathmatchSpawnPoint(void)
{
	edict_t *spots[64], *spot = NULL;
	int count = 0;

	while ((spot = G_Find(spot, FOFS(classname), "info_player_deathmatch")) != NULL)
	{
		if (count < (int)ARRLEN(spots) && PlayersRangeFromSpot(spot) >= 384.0f &&
			!SpawnSpotSeen(spot))
		{
			spots[count++] = spot;
		}
	}

	if (count)
	{
		return spots[randk() % count];
	}

	return SelectFarthestDeathmatchSpawnPoint();
}

static edict_t *
SelectDeathmatchSpawnPoint(void)
{
	if (gi.cvar("sv_spawn_safe", "1", 0)->value)
	{
		return SelectSafeDeathmatchSpawnPoint();
	}

	if ((int)(dmflags->value) & DF_SPAWN_FARTHEST)
	{
		return SelectFarthestDeathmatchSpawnPoint();
	}
	else
	{
		return SelectRandomDeathmatchSpawnPoint();
	}
}

static edict_t *
SelectCoopSpawnPoint(edict_t *ent)
{
	int index;
	edict_t *spot = NULL;
	char *target;

	if (!ent)
	{
		return NULL;
	}

	index = ent->client - game.clients;

	/* player 0 starts in normal player spawn point */
	if (!index)
	{
		return NULL;
	}

	spot = NULL;

	/* assume there are four coop spots at each spawnpoint */
	while (1)
	{
		spot = G_Find(spot, FOFS(classname), "info_player_coop");

		if (!spot)
		{
			return NULL; /* we didn't have enough... */
		}

		target = spot->targetname;

		if (!target)
		{
			target = "";
		}

		if (Q_stricmp(game.spawnpoint, target) == 0)
		{
			/* this is a coop spawn point
			   for one of the clients here */
			index--;

			if (!index)
			{
				return spot; /* this is it */
			}
		}
	}

	return spot;
}

/*
 * Chooses a player start, deathmatch start, coop start, etc
 */
void
SelectSpawnPoint(edict_t *ent, vec3_t origin, vec3_t angles)
{
	edict_t *spot = NULL;
	edict_t *coopspot = NULL;
	int index;
	int counter = 0;
	vec3_t d;

	if (!ent)
	{
		return;
	}

	if (deathmatch->value)
	{
		spot = DM_TeamSpawn(ent);
		if (!spot)
			spot = SelectDeathmatchSpawnPoint();
	}
	else if (coop->value)
	{
		spot = SelectCoopSpawnPoint(ent);
	}

	/* find a single player start spot */
	if (!spot)
	{
		while ((spot = G_Find(spot, FOFS(classname), "info_player_start")) != NULL)
		{
			if (!game.spawnpoint[0] && !spot->targetname)
			{
				break;
			}

			if (!game.spawnpoint[0] || !spot->targetname)
			{
				continue;
			}

			if (Q_stricmp(game.spawnpoint, spot->targetname) == 0)
			{
				break;
			}
		}

		if (!spot)
		{
			if (!game.spawnpoint[0])
			{
				/* there wasn't a spawnpoint without a target, so use any */
				spot = G_Find(spot, FOFS(classname), "info_player_start");
			}

			if (!spot)
			{
				gi.error("Couldn't find spawn point %s\n", game.spawnpoint);
				return;
			}
		}
	}

	/* If we are in coop and we didn't find a coop
	   spawnpoint due to map bugs (not correctly
	   connected or the map was loaded via console
	   and thus no previously map is known to the
	   client) use one in 550 units radius. */
	if (coop->value)
	{
		index = ent->client - game.clients;

		if (Q_stricmp(spot->classname, "info_player_start") == 0 && index != 0)
		{
			while(counter < 3)
			{
				coopspot = G_Find(coopspot, FOFS(classname), "info_player_coop");

				if (!coopspot)
				{
					break;
				}

				VectorSubtract(coopspot->s.origin, spot->s.origin, d);

				if ((VectorLength(d) < 550))
				{
					if (index == counter)
					{
						spot = coopspot;
						break;
					}
					else
					{
						counter++;
					}
				}
			}
		}
	}

	VectorCopy(spot->s.origin, origin);
	origin[2] += 9;
	VectorCopy(spot->s.angles, angles);
}

/* ====================================================================== */

void
InitBodyQue(void)
{
	if (deathmatch->value || coop->value)
	{
		int i;
		edict_t *ent;

		level.body_que = 0;

		for (i = 0; i < BODY_QUEUE_SIZE; i++)
		{
			ent = G_Spawn();
			ent->classname = "bodyque";
		}
	}
}

void
body_die(edict_t *self, edict_t *inflictor /* unused */,
		edict_t *attacker /* unused */, int damage,
		vec3_t point /* unused */)
{
	int n;

	if (!self)
	{
		return;
	}

	if (self->health < -40)
	{
		gi.sound(self, CHAN_BODY, gi.soundindex(
						"misc/udeath.wav"), 1, ATTN_NORM, 0);

		for (n = 0; n < 4; n++)
		{
			ThrowGib(self, "models/objects/gibs/sm_meat/tris.md2",
					damage, GIB_ORGANIC);
		}

		ThrowClientHead(self, damage);
		self->takedamage = DAMAGE_NO;
	}
}

void
CopyToBodyQue(edict_t *ent)
{
	edict_t *body;

	if (!ent)
	{
		return;
	}

	/* grab a body que and cycle to the next one */
	body = &g_edicts[(int)maxclients->value + level.body_que + 1];
	level.body_que = (level.body_que + 1) % BODY_QUEUE_SIZE;

	gi.unlinkentity(ent);
	gi.unlinkentity(body);
	/* A recycled slot may still be resting on the world, with a valid
	 * link count, even when this death happened high above the floor. */
	memset(body, 0, sizeof(*body));
	G_InitEdict(body);
	body->classname = "bodyque";
	body->s = ent->s;
	body->s.number = body - g_edicts;
	if (body->s.modelindex == 255 && ent->client->anim_priority == ANIM_DEATH)
		body->s.frame = ent->client->anim_end;
	VectorCopy(ent->velocity, body->velocity);
	VectorCopy(ent->avelocity, body->avelocity);

	body->svflags = ent->svflags & ~SVF_BOT;
	PM_DeadBounds(body->s.modelindex == 255 ? PM_DEAD : PM_GIB, body->mins, body->maxs);
	body->solid = ent->solid;
	body->clipmask = MASK_SOLID;
	body->owner = ent->owner;
	/* Client effects may already have been cleared on the dead player. */
	body->movetype = ent->movetype == MOVETYPE_BOUNCE ? MOVETYPE_BOUNCE : MOVETYPE_TOSS;

	body->die = body_die;
	body->takedamage = ent->takedamage;

	gi.linkentity(body);
}

void
respawn(edict_t *self)
{
	if (!self)
	{
		return;
	}

	if (deathmatch->value || coop->value)
	{
		/* spectator's don't leave bodies */
		if (self->movetype != MOVETYPE_NOCLIP)
		{
			CopyToBodyQue(self);
		}

		self->svflags &= ~SVF_NOCLIENT;
		PutClientInServer(self);

		/* add a teleportation effect */
		self->s.event = EV_PLAYER_TELEPORT;

		/* hold in place briefly */
		self->client->ps.pmove.pm_flags = PMF_TIME_TELEPORT;
		self->client->ps.pmove.pm_time = 14;

		self->client->respawn_time = level.time;

		return;
	}

	/* restart the entire server */
	gi.AddCommandString("menu_loadgame\n");
}

/*
 * only called when pers.spectator changes
 * note that resp.spectator should be the
 * opposite of pers.spectator here
 */
void
spectator_respawn(edict_t *ent)
{
	int i, numspec;

	if (!ent)
	{
		return;
	}

	/* if the user wants to become a spectator,
	   make sure he doesn't exceed max_spectators */
	if (ent->client->pers.spectator)
	{
		char *value = Info_ValueForKey(ent->client->pers.userinfo, "spectator");

		if (*spectator_password->string &&
			strcmp(spectator_password->string, "none") &&
			strcmp(spectator_password->string, value))
		{
			gi.cprintf(ent, PRINT_HIGH, "Spectator password incorrect.\n");
			ent->client->pers.spectator = false;
			gi.WriteByte(svc_stufftext);
			gi.WriteString("spectator 0\n");
			gi.unicast(ent, true);
			return;
		}

		/* count spectators */
		for (i = 1, numspec = 0; i <= maxclients->value; i++)
		{
			if (&g_edicts[i] != ent && g_edicts[i].inuse && g_edicts[i].client->pers.spectator)
			{
				numspec++;
			}
		}

		if (numspec >= maxspectators->value)
		{
			gi.cprintf(ent, PRINT_HIGH, "Server spectator limit is full.");
			ent->client->pers.spectator = false;

			/* reset his spectator var */
			gi.WriteByte(svc_stufftext);
			gi.WriteString("spectator 0\n");
			gi.unicast(ent, true);
			return;
		}
	}
	else
	{
		/* he was a spectator and wants to join the
		   game he must have the right password */
		char *value = Info_ValueForKey(ent->client->pers.userinfo, "password");

		if (*password->string && strcmp(password->string, "none") &&
			strcmp(password->string, value))
		{
			gi.cprintf(ent, PRINT_HIGH, "Password incorrect.\n");
			ent->client->pers.spectator = true;
			gi.WriteByte(svc_stufftext);
			gi.WriteString("spectator 1\n");
			gi.unicast(ent, true);
			return;
		}
	}

	DM_ModeLeave(ent);
	/* clear client on respawn */
	ent->client->resp.score = ent->client->pers.score = 0;
	ent->client->deathmatch_round.streak = 0;

	ent->svflags &= ~SVF_NOCLIENT;
	PP_RemoveOwnedMines(ent);
	PP_ClearOwnedMortars(ent);
	PutClientInServer(ent);

	/* add a teleportation effect */
	if (!ent->client->pers.spectator)
	{
		/* send effect */
		gi.WriteByte(svc_muzzleflash);
		gi.WriteShort(ent - g_edicts);
		gi.WriteByte(MZ_LOGIN);
		gi.multicast(ent->s.origin, MULTICAST_PVS);

		/* hold in place briefly */
		ent->client->ps.pmove.pm_flags = PMF_TIME_TELEPORT;
		ent->client->ps.pmove.pm_time = 14;
	}

	ent->client->respawn_time = level.time;

	if (ent->client->pers.spectator)
	{
		gi.bprintf(PRINT_HIGH, "%s has moved to the sidelines\n",
				ent->client->pers.netname);
		GetChaseTarget(ent);
	}
	else
	{
		gi.bprintf(PRINT_HIGH, "%s joined the game\n",
				ent->client->pers.netname);
	}
}

/* ============================================================== */

static qboolean
SpawnSpaceClear(edict_t *ent, vec3_t origin, vec3_t mins, vec3_t maxs)
{
	vec3_t point;
	trace_t trace;

	VectorCopy(origin, point);
	point[2] += 1; /* Same origin used by the standing player hull. */
	trace = gi.trace(point, mins, maxs, point, ent, MASK_PLAYERSOLID);
	return !trace.startsolid && !trace.allsolid;
}

static void
FindRetrySpace(edict_t *ent, vec3_t origin, vec3_t mins, vec3_t maxs)
{
	static const int offsets[][2] = {
		{1, 0}, {0, 1}, {-1, 0}, {0, -1},
		{1, 1}, {-1, 1}, {-1, -1}, {1, -1}
	};
	int distance, i;

	if (SpawnSpaceClear(ent, origin, mins, maxs))
	{
		return;
	}
	/* Some maps have fewer co-op starts than players. Spread out at
	 * the mission start instead of downing the teammate who spawned first. */
	for (distance = 48; distance <= 144; distance += 48)
	{
		for (i = 0; i < ARRLEN(offsets); ++i)
		{
			vec3_t point, floor;
			trace_t trace;

			VectorCopy(origin, point);
			point[0] += distance * offsets[i][0];
			point[1] += distance * offsets[i][1];
			if (!SpawnSpaceClear(ent, point, mins, maxs))
			{
				continue;
			}
			VectorCopy(point, floor);
			floor[2] -= deathmatch->value ? 96 : 40;
			trace = gi.trace(point, mins, maxs, floor, ent, MASK_PLAYERSOLID);
			if (!trace.startsolid && trace.fraction < 1 && trace.plane.normal[2] >= 0.7f &&
				!(gi.pointcontents(trace.endpos) & (CONTENTS_LAVA | CONTENTS_SLIME)))
			{
				VectorCopy(point, origin);
				return;
			}
		}
	}
}

static void
PutClientAtSpawn(edict_t *ent, const vec3_t origin, const vec3_t angles)
{
	char userinfo[MAX_INFO_STRING];

	if (!ent)
	{
		return;
	}

	vec3_t mins = {-16, -16, -24};
	vec3_t maxs = {16, 16, 32};
	int index;
	vec3_t spawn_origin, spawn_angles;
	gclient_t *client;
	int i;
	client_persistant_t saved;
	client_respawn_t resp;
	quartermaster_progress_t progress;
	dm_loadout_t loadout;
	deathmatch_round_t deathmatch_round;
	pp_ammo_id_t selected_throwable;
	unsigned int tips_seen;
	int life_id;
	qboolean waiting = DM_WaitForRound(ent);
	qboolean recovering = Coop_IsIncapacitated(ent);
	qboolean reset_pers;

	DM_LeaveMount(ent);
	PP_Tank_ReleaseDriver(ent);
	PP_Jeep_ReleaseDriver(ent);
	PP_HelicopterExit(ent, true);

	/* Choose the spawn before restoring health. */
	if (origin)
	{
		VectorCopy(origin, spawn_origin);
		VectorCopy(angles, spawn_angles);
	}
	else
	{
		SelectSpawnPoint(ent, spawn_origin, spawn_angles);
		if (recovering || coop->value || DM_TeamSpawn(ent))
		{
			FindRetrySpace(ent, spawn_origin, mins, maxs);
			/* A narrow ledge may have no room for a whole squad. Use a
			 * normal start instead of telefragging the teammate on it. */
			if (deathmatch->value && !SpawnSpaceClear(ent, spawn_origin, mins, maxs))
			{
				edict_t *spot = SelectFarthestDeathmatchSpawnPoint();
				if (spot)
				{
					VectorCopy(spot->s.origin, spawn_origin);
					spawn_origin[2] += 9;
					VectorCopy(spot->s.angles, spawn_angles);
				}
			}
		}
	}

	index = ent - g_edicts - 1;
	client = ent->client;
	life_id = client->life_id + 1;
	progress = client->quartermaster.progress;
	range_progress_t range_progress = client->range_progress;
	campaign_progress_t campaign = client->campaign;
	loadout = client->loadout;
	deathmatch_round = client->deathmatch_round;

	/* deathmatch wipes most client data every spawn */
	if (deathmatch->value)
	{
		resp = client->resp;
		memcpy(userinfo, client->pers.userinfo, sizeof(userinfo));
		InitClientPersistant(client);
		ClientUserinfoChanged(ent, userinfo);
	}
	else if (coop->value)
	{
		resp = client->resp;
		memcpy(userinfo, client->pers.userinfo, sizeof(userinfo));
		if (recovering)
		{
			client->pers.health = ent->max_health;
			client->pers.max_health = ent->max_health;
		}
		else
		{
			resp.coop_respawn.game_helpchanged = client->pers.game_helpchanged;
			resp.coop_respawn.helpchanged = client->pers.helpchanged;
			client->pers = resp.coop_respawn;
		}
		ClientUserinfoChanged(ent, userinfo);

		if (resp.score > client->pers.score)
		{
			client->pers.score = resp.score;
		}
	}
	else
	{
		memset(&resp, 0, sizeof(resp));
	}

	memcpy(userinfo, client->pers.userinfo, sizeof(userinfo));
	ClientUserinfoChanged(ent, userinfo);

	/* clear everything but the persistant data */
	saved = client->pers;
	selected_throwable = client->weapon_state.selected_throwable;
	tips_seen = client->tips_seen;
	int prev_buttons = client->buttons;
	memset(client, 0, sizeof(*client));
	client->pers = saved;
	client->weapon_state.selected_throwable = selected_throwable;
	client->tips_seen = tips_seen;
	client->life_id = life_id;
	client->buttons = prev_buttons;

	reset_pers = (client->pers.health <= 0);
	if (reset_pers)
	{
		InitClientPersistant(client);
	}
	client->quartermaster.progress = progress;
	client->range_progress = range_progress;
	client->campaign = campaign;
	if (QM_Campaign()) Campaign_InitClient(client);
	client->loadout = loadout;
	client->deathmatch_round = deathmatch_round;

	client->resp = resp;

	/* copy some data from the client to the entity */
	FetchClientEntData(ent);
	if (DM_IsZombie(ent))
	{
		DM_ZombieSpawn(ent);
	}
	else if (deathmatch->value)
	{
		DM_StartingItems(ent);
		QM_ApplyDeathmatchUpgrades(ent);
		Progress_BagSpawn(ent);
	}
	else
	{
		QM_SyncCampaignMaxHealth(ent, reset_pers);
	}

	/* clear entity values */
	ent->groundentity = NULL;
	if (recovering)
	{
		ent->enemy = NULL;
	}
	ent->client = &game.clients[index];
	ent->takedamage = DAMAGE_AIM;
	ent->movetype = MOVETYPE_WALK;
	ent->viewheight = 22;
	ent->inuse = true;
	ent->classname = "player";
	ent->mass = 200;
	ent->solid = SOLID_BBOX;
	ent->deadflag = DEAD_NO;
	ent->air_finished = level.time + 12;
	ent->clipmask = MASK_PLAYERSOLID;
	ent->model = "players/soldier/tris.md2";
	ent->pain = player_pain;
	ent->die = player_die;
	ent->waterlevel = 0;
	ent->watertype = 0;
	ent->flags &= ~(FL_NO_KNOCKBACK | FL_VEHICLE_EJECTED);
	ent->svflags &= SVF_BOT;

	VectorCopy(mins, ent->mins);
	VectorCopy(maxs, ent->maxs);
	VectorClear(ent->velocity);

	/* clear playerstate values */
	memset(&ent->client->ps, 0, sizeof(client->ps));
	PP_AimAssist_ResetClient(ent);

	client->ps.pmove.origin[0] = spawn_origin[0] * 8;
	client->ps.pmove.origin[1] = spawn_origin[1] * 8;
	client->ps.pmove.origin[2] = spawn_origin[2] * 8;

	if (deathmatch->value && ((int)dmflags->value & DF_FIXED_FOV))
	{
		client->ps.fov = 90;
	}
	else
	{
		client->ps.fov = (int)strtol(Info_ValueForKey(client->pers.userinfo, "fov"), (char **)NULL, 10);

		if (client->ps.fov < 1)
		{
			client->ps.fov = 90;
		}
		else if (client->ps.fov > 160)
		{
			client->ps.fov = 160;
		}
	}

	client->ps.gunindex = gi.modelindex(client->pers.weapon->view_model);

	/* clear entity state values */
	ent->s.effects = 0;
	ent->s.modelindex = 255; /* will use the skin specified model */
	ent->s.modelindex2 = DM_IsZombie(ent) ? 0 : 255; /* custom gun model */
	ent->s.modelindex3 = 0;

	/* sknum is player num and weapon number
	   weapon number will be added in changeweapon */
	ent->s.skinnum = ent - g_edicts - 1;

	ent->s.frame = 0;
	VectorCopy(spawn_origin, ent->s.origin);
	ent->s.origin[2] += 1;  /* make sure off ground */
	VectorCopy(ent->s.origin, ent->s.old_origin);

	/* set the delta angle */
	for (i = 0; i < 3; i++)
	{
		client->ps.pmove.delta_angles[i] = ANGLE2SHORT(
				spawn_angles[i] - client->resp.cmd_angles[i]);
	}

	ent->s.angles[PITCH] = 0;
	ent->s.angles[YAW] = spawn_angles[YAW];
	ent->s.angles[ROLL] = 0;
	VectorCopy(ent->s.angles, client->ps.viewangles);
	VectorCopy(ent->s.angles, client->v_angle);

	/* spawn a spectator */
	if (client->pers.spectator)
	{
		client->chase_target = NULL;

		client->resp.spectator = true;

		ent->movetype = MOVETYPE_NOCLIP;
		ent->solid = SOLID_NOT;
		ent->svflags |= SVF_NOCLIENT;
		ent->client->ps.gunindex = 0;
		gi.linkentity(ent);
		return;
	}
	else
	{
		client->resp.spectator = false;
	}

	/* Late arrivals and team switches sit out a live Survival round.
	 * Do this before KillBox so they cannot displace a survivor. */
	if (waiting)
	{
		ent->solid = SOLID_NOT;
		ent->svflags |= SVF_NOCLIENT;
		ent->movetype = MOVETYPE_NONE;
		ent->deadflag = DEAD_DEAD;
		ent->takedamage = DAMAGE_NO;
		ent->health = client->ps.gunindex = 0;
		client->ps.pmove.pm_type = PM_DEAD;
		gi.linkentity(ent);
		return;
	}

	if (DM_OpeningCountdown())
	{
		/* Normal spawns begin a little above their floor. Settle before
		 * showing the countdown so release doesn't drop the camera. */
		vec3_t end;
		VectorCopy(ent->s.origin, end);
		end[2] -= 64;
		trace_t floor = gi.trace(ent->s.origin, mins, maxs, end, ent, MASK_PLAYERSOLID);
		if (!floor.startsolid && !floor.allsolid && floor.fraction < 1 &&
			floor.plane.normal[2] >= .7f && floor.ent && !floor.ent->client)
		{
			ent->s.origin[2] = ent->s.old_origin[2] = floor.endpos[2];
			ent->groundentity = floor.ent;
			ent->groundentity_linkcount = floor.ent->linkcount;
		}
		client->ps.pmove.origin[2] = (short)ceilf(ent->s.origin[2] * 8);
		client->ps.pmove.pm_type = PM_FREEZE;
	}

	if (!origin && !recovering && !KillBox(ent))
	{
		/* could't spawn in? */
	}

	gi.linkentity(ent);

	/* A short grace period against spawn kills; firing ends it. */
	client->spawn_protect_framenum = 0;
	if (deathmatch->value)
	{
		float seconds = Q_clamp(gi.cvar("sv_spawn_protect", "1.5", 0)->value, 0.0f, 10.0f);

		client->spawn_protect_framenum = level.framenum + (int)(seconds / FRAMETIME + 0.5f);
		if (!DM_IsZombie(ent)) DM_LoadoutSpawn(ent);
	}

	/* force the current weapon up */
	client->newweapon = client->pers.weapon;
	ChangeWeapon(ent);
}

void
PutClientInServer(edict_t *ent)
{
	PutClientAtSpawn(ent, NULL, NULL);
}

void
Coop_RedeployAt(edict_t *ent, edict_t *spot)
{
	vec3_t mins = {-16, -16, -24}, maxs = {16, 16, 32}, origin;

	VectorCopy(spot->s.origin, origin);
	origin[2] += 9; /* Same offset as SelectSpawnPoint. */
	if (!SpawnSpaceClear(ent, origin, mins, maxs))
	{
		return;
	}
	PutClientAtSpawn(ent, origin, spot->s.angles);
	ent->s.event = EV_PLAYER_TELEPORT;
}

/*
 * A client has just connected to the server in
 * deathmatch mode, so clear everything out before
 * starting them.
 */
void
ClientBeginDeathmatch(edict_t *ent)
{
	if (!ent)
	{
		return;
	}

	G_InitEdict(ent);

	InitClientResp(ent->client);
	Progress_Begin(ent);

	/* locate ent at a spawn point */
	PutClientInServer(ent);

	if (level.intermissiontime)
	{
		MoveClientToIntermission(ent);
	}
	else
	{
		/* send effect */
		gi.WriteByte(svc_muzzleflash);
		gi.WriteShort(ent - g_edicts);
		gi.WriteByte(MZ_LOGIN);
		gi.multicast(ent->s.origin, MULTICAST_PVS);
	}

	gi.bprintf(PRINT_HIGH, "%s entered the game\n", ent->client->pers.netname);

	/* make sure all view stuff is valid */
	ClientEndServerFrame(ent);
}

void
Coop_StashBody(edict_t *ent)
{
	coop_rescue_t *rescue = &ent->client->coop_rescue;
	ent->inuse = false;
	ent->svflags |= SVF_NOCLIENT;
	if (rescue->bleedout_frame)
	{
		rescue->bleedout_frame = Q_max(1, rescue->bleedout_frame - level.framenum);
	}
	rescue->revive_target = 0;
	rescue->last_use_frame = 0;
	rescue->require_use_release = false;
}

qboolean
Coop_HasSavedBody(const edict_t *ent)
{
	return coop->value && !ent->inuse && ent->classname && !strcmp(ent->classname, "player");
}

/* Called when a client is ready to be placed in the game, including level changes. */
void
ClientBegin(edict_t *ent)
{
	int i;

	if (!ent)
	{
		return;
	}

	ent->client = game.clients + (ent - g_edicts - 1);
	ent->client->pers.connected = true;
	PP_AimAssist_ResetClient(ent);

	if (deathmatch->value)
	{
		ClientBeginDeathmatch(ent);
		return;
	}

	if (QM_Campaign())
	{
		Campaign_InitClient(ent->client);
		Campaign_ResetEffects(ent->client);
	}

	if (Coop_HasSavedBody(ent))
	{
		ent->inuse = true;
		if (!ent->client->coop_rescue.awaiting_redeploy && !ent->client->tank && !ent->client->jeep &&
			!PP_HelicopterForPilot(ent))
		{
			ent->svflags &= ~SVF_NOCLIENT;
			FindRetrySpace(ent, ent->s.origin, ent->mins, ent->maxs);
			VectorCopy(ent->s.origin, ent->s.old_origin);
		}
		if (ent->client->coop_rescue.bleedout_frame)
		{
			ent->client->coop_rescue.bleedout_frame += level.framenum;
		}
		gi.linkentity(ent);
	}

	/* if there is already a body waiting for us (a loadgame),
	   just take it, otherwise spawn one from scratch */
	if (ent->inuse == true)
	{
		/* the client has cleared the client side viewangles upon
		   connecting to the server, which is different than the
		   state when the game is saved, so we need to compensate
		   with deltaangles */
		for (i = 0; i < 3; i++)
		{
			ent->client->ps.pmove.delta_angles[i] = ANGLE2SHORT(
					ent->client->ps.viewangles[i]);
		}
	}
	else
	{
		/* a spawn point will completely reinitialize the entity
		   except for the persistant data that was initialized at
		   ClientConnect() time */
		if (!coop->value && !QM_Campaign())
		{
			gitem_t *light_bullets = FindItem("Light Bullets");
			ent->client->pers.inventory[ITEM_INDEX(light_bullets)] = light_bullets->quantity;
		}
		G_InitEdict(ent);
		ent->classname = "player";
		InitClientResp(ent->client);
		PutClientInServer(ent);
	}

	QM_ClampStock(ent);

	if (level.intermissiontime)
	{
		MoveClientToIntermission(ent);
	}
	else
	{
		/* send effect if in a multiplayer game */
		if (game.maxclients > 1)
		{
			gi.WriteByte(svc_muzzleflash);
			gi.WriteShort(ent - g_edicts);
			gi.WriteByte(MZ_LOGIN);
			gi.multicast(ent->s.origin, MULTICAST_PVS);

			gi.bprintf(PRINT_HIGH, "%s entered the game\n",
					ent->client->pers.netname);
		}
	}

	/* make sure all view stuff is valid */
	ClientEndServerFrame(ent);
}

/*
 * Called whenever the player updates a userinfo variable.
 * The game can override any of the settings in place
 * (forcing skins or names, etc) before copying it off.
 */
/*
 * A player's name appears in chat, kill messages, the scoreboard and the
 * match awards, so it must be readable and tell players apart: control
 * characters are dropped, an empty name becomes "Player", and a name another
 * connected client already uses gets " (2)", " (3)", ... Bots keep the name
 * they were added with (the bot service finds them by it), so a human never
 * shares a bot's name.
 */
static void
PP_MakeNameUnique(edict_t *ent)
{
	char *name = ent->client->pers.netname;
	char base[sizeof(ent->client->pers.netname)];
	char *src, *dst;
	int suffix = 1;
	int i;

	for (src = dst = name; *src; src++)
	{
		if ((unsigned char)*src >= ' ' && (unsigned char)*src < 127)
		{
			*dst++ = *src;
		}
	}
	*dst = '\0';

	while (name[0] == ' ')
	{
		memmove(name, name + 1, strlen(name));
	}
	for (i = (int)strlen(name); i > 0 && name[i - 1] == ' '; i--)
	{
		name[i - 1] = '\0';
	}
	if (!name[0])
	{
		Q_strlcpy(name, "Player", sizeof(ent->client->pers.netname));
	}
	Q_strlcpy(base, name, sizeof(base));

	for (;;)
	{
		qboolean taken = false;

		for (i = 1; i <= game.maxclients; i++)
		{
			const edict_t *other = &g_edicts[i];

			if (other != ent && other->client && other->client->pers.connected &&
				!Q_stricmp(other->client->pers.netname, name))
			{
				taken = true;
				break;
			}
		}
		if (!taken || ++suffix > 99)
		{
			return;
		}

		{
			char tail[8];
			size_t keep;

			Com_sprintf(tail, sizeof(tail), " (%d)", suffix);
			keep = sizeof(ent->client->pers.netname) - 1 - strlen(tail);
			Q_strlcpy(name, base, (int)keep + 1);
			Q_strlcat(name, tail, sizeof(ent->client->pers.netname));
		}
	}
}

void
ClientUserinfoChanged(edict_t *ent, char *userinfo)
{
	char *s;
	int playernum;

	if (!ent || !userinfo)
	{
		return;
	}

	/* check for malformed or illegal info strings */
	if (!Info_Validate(userinfo))
	{
		strcpy(userinfo, "\\name\\badinfo\\skin\\soldier/green");
	}

	/* set name */
	s = Info_ValueForKey(userinfo, "name");
	Q_strlcpy(ent->client->pers.netname, s, sizeof(ent->client->pers.netname));
	if (!(ent->svflags & SVF_BOT))
	{
		PP_MakeNameUnique(ent);
		Info_SetValueForKey(userinfo, "name", ent->client->pers.netname);
	}

	/* set spectator */
	s = Info_ValueForKey(userinfo, "spectator");

	/* spectators are only supported in deathmatch */
	if (deathmatch->value && *s && strcmp(s, "0"))
	{
		ent->client->pers.spectator = true;
	}
	else
	{
		ent->client->pers.spectator = false;
	}

	/* set skin */
	s = Info_ValueForKey(userinfo, "skin");

	playernum = ent - g_edicts - 1;

	/* combine name and skin into a configstring; a player slot is only
	 * MAX_QPATH bytes, so a long skin value must not run into the next one */
	{
		char skinstring[MAX_QPATH];

		/* Force the soldier mesh and gray accessories without overwriting
		 * the human's saved skin. RF_PP_INFECTED selects the body paint. */
		Com_sprintf(skinstring, sizeof(skinstring), "%s\\%s",
				ent->client->pers.netname,
				Progress_BagSkin(ent, s));
		gi.configstring(CS_PLAYERSKINS + playernum, skinstring);
	}

	/* fov */
	if (deathmatch->value && ((int)dmflags->value & DF_FIXED_FOV))
	{
		ent->client->ps.fov = 90;
	}
	else
	{
		ent->client->ps.fov = (int)strtol(Info_ValueForKey(userinfo, "fov"), (char **)NULL, 10);

		if (ent->client->ps.fov < 1)
		{
			ent->client->ps.fov = 90;
		}
		else if (ent->client->ps.fov > 160)
		{
			ent->client->ps.fov = 160;
		}
	}

	/* Handedness is locked to right-handed for Plastic Platoon. */
	Info_SetValueForKey(userinfo, "hand", "0");
	ent->client->pers.hand = RIGHT_HANDED;

	/* save off the userinfo in case we want to check something later */
	{
		pp_team_t old_team = PP_TEAM_AUTO;
		pp_team_t new_team = PP_TEAM_AUTO;
		qboolean live_team_switch = false;

		if (ent->client->pers.connected && DM_IsTeamMatch() &&
			!ent->client->pers.spectator && !ent->client->resp.spectator &&
			!(ent->svflags & SVF_BOT) &&
			ent->inuse && ent->health > 0 && !ent->deadflag && ent->solid != SOLID_NOT)
		{
			const char *old_skin = Info_ValueForKey(ent->client->pers.userinfo, "skin");
			const char *old_color = old_skin ? strchr(old_skin, '/') : NULL;
			const char *new_color = s ? strchr(s, '/') : NULL;

			if (old_color)
			{
				old_team = PP_TeamFromColor(old_color + 1);
			}
			if (new_color)
			{
				new_team = PP_TeamFromColor(new_color + 1);
			}
			live_team_switch = (old_team != PP_TEAM_AUTO && new_team != PP_TEAM_AUTO &&
				old_team != new_team);
		}

		Q_strlcpy(ent->client->pers.userinfo, userinfo, sizeof(ent->client->pers.userinfo));

		if (live_team_switch)
		{
			DM_ModeLeave(ent);
			gi.bprintf(PRINT_HIGH, "%s switched teams and respawned\n",
				ent->client->pers.netname);
			Z_ClearProjectiles(ent);
			PP_RemoveOwnedMines(ent);
			PP_ClearOwnedMortars(ent);
			PutClientInServer(ent);
		}
	}
}

/*
 * Called when a player begins connecting to the server.
 * The game can refuse entrance to a client by returning false.
 * If the client is allowed, the connection process will continue
 * and eventually get to ClientBegin(). Changing levels will NOT
 * cause this to be called again, but loadgames will.
 */
qboolean
ClientConnect(edict_t *ent, char *userinfo)
{
	char *value;
	qboolean bot;

	if (!ent || !userinfo)
	{
		return false;
	}
	bot = (ent->svflags & SVF_BOT) != 0;

	/* check to see if they are on the banned IP list */
	value = Info_ValueForKey(userinfo, "ip");

	if (!bot && SV_FilterPacket(value))
	{
		Info_SetValueForKey(userinfo, "rejmsg", "Banned.");
		return false;
	}
	Admin_ClientConnect(ent, userinfo);

	/* check for a spectator */
	value = Info_ValueForKey(userinfo, "spectator");

	if (!bot && deathmatch->value && *value && strcmp(value, "0"))
	{
		int i, numspec;

		if (*spectator_password->string &&
			strcmp(spectator_password->string, "none") &&
			strcmp(spectator_password->string, value))
		{
			Info_SetValueForKey(userinfo, "rejmsg",
					"Spectator password required or incorrect.");
			return false;
		}

		/* count spectators */
		for (i = numspec = 0; i < maxclients->value; i++)
		{
			if (g_edicts[i + 1].inuse && g_edicts[i + 1].client->pers.spectator)
			{
				numspec++;
			}
		}

		if (numspec >= maxspectators->value)
		{
			Info_SetValueForKey(userinfo, "rejmsg",
					"Server spectator limit is full.");
			return false;
		}
	}
	else if (!bot)
	{
		/* check for a password */
		value = Info_ValueForKey(userinfo, "password");

		if (*password->string && strcmp(password->string, "none") &&
			strcmp(password->string, value))
		{
			Info_SetValueForKey(userinfo, "rejmsg",
					"Password required or incorrect.");
			return false;
		}
	}

	/* they can connect */
	ent->client = game.clients + (ent - g_edicts - 1);

	/* if there is already a body waiting for us (a loadgame),
	   just take it, otherwise spawn one from scratch */
	if (!ent->inuse && !Coop_HasSavedBody(ent))
	{
		memset(&ent->client->coop_rescue, 0, sizeof(ent->client->coop_rescue));
		if (!(coop->value || game.autosaved) || !ent->client->pers.weapon)
		{
			InitClientPersistant(ent->client);
		}
		InitClientResp(ent->client);
		ent->client->life_id++;
	}

	if (deathmatch->value)
	{
		Progress_Connect(ent, Info_ValueForKey(userinfo, "ppid"));
		Info_RemoveKey(userinfo, "ppid");
	}
	ClientUserinfoChanged(ent, userinfo);

	if (game.maxclients > 1)
	{
		gi.dprintf("%s connected\n", ent->client->pers.netname);
	}

	if (!Coop_HasSavedBody(ent) && !PP_HelicopterForPilot(ent))
	{
		ent->svflags = bot ? SVF_BOT : 0;
		if (ent->client->coop_rescue.awaiting_redeploy)
			ent->svflags |= SVF_NOCLIENT;
	}
	ent->client->pers.connected = true;
	return true;
}

/*
 * Called when a player drops from the server.
 * Will not be called between levels.
 */
void
ClientDisconnect(edict_t *ent)
{
	int playernum;

	if (!ent)
	{
		return;
	}

	if (!ent->client)
	{
		return;
	}

	if (deathmatch->value)
		Progress_Disconnect(ent);
	else if (QM_Campaign())
		Campaign_ResetEffects(ent->client);
	DM_ModeLeave(ent);
	Base_Close(ent);
	Admin_ClientDisconnect(ent);
	PP_Tank_ReleaseDriver(ent);
	PP_Jeep_ReleaseDriver(ent);
	PP_HelicopterExit(ent, true);
	if (ent->svflags & SVF_BOT)
		Bot_ClientRemoved(ent);

	gi.bprintf(PRINT_HIGH, "%s disconnected\n", ent->client->pers.netname);
	if (coop->value && ent->inuse)
	{
		SavePlayerData(ent);
	}
	PP_RemoveOwnedMines(ent);
	PP_ClearOwnedMortars(ent);
	PP_ClearMountedRocketCredit(ent);
	Z_ClearProjectiles(ent);
	PP_ClearBurnCredit(ent);
	if (deathmatch->value)
	{
		DM_DeployDisconnect(ent);
	}
	MatchLog_ResetPlayer(ent);

	/* send effect */
	gi.WriteByte(svc_muzzleflash);
	gi.WriteShort(ent - g_edicts);
	gi.WriteByte(MZ_LOGOUT);
	gi.multicast(ent->s.origin, MULTICAST_PVS);

	gi.unlinkentity(ent);

	if (Coop_RescueActive())
	{
		int i;

		Coop_InterruptRevive(ent);
		ent->client->chase_target = NULL;
		for (i = 1; i <= game.maxclients; ++i)
		{
			edict_t *viewer = &g_edicts[i];
			if (viewer->inuse && viewer->client->chase_target == ent)
			{
				viewer->client->chase_target = NULL;
			}
		}
	}
	if (coop->value && ent->inuse)
	{
		Coop_StashBody(ent);
	}
	else
	{
		ent->s.modelindex = 0;
		ent->solid = SOLID_NOT;
		ent->inuse = false;
		ent->classname = "disconnected";
	}
	ent->client->pers.connected = false;
	if (deathmatch->value)
	{
		memset(&ent->client->quartermaster, 0, sizeof(ent->client->quartermaster));
		memset(&ent->client->loadout, 0, sizeof(ent->client->loadout));
		memset(&ent->client->deathmatch_round, 0, sizeof(ent->client->deathmatch_round));
	}

	playernum = ent - g_edicts - 1;
	gi.configstring(CS_PLAYERSKINS + playernum, "");
}

/* ============================================================== */

static edict_t *pm_passent;

/*
 * pmove doesn't need to know
 * about passent and contentmask
 */
static trace_t
PM_trace(vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end)
{
	int mask = (pm_passent->health > 0 || (pm_passent->client->ps.pmove.pm_flags & PMF_COOP_DOWNED)) ?
		MASK_PLAYERSOLID : MASK_DEADSOLID;
	trace_t trace = gi.trace(start, mins, maxs, end, pm_passent, mask);

	/* A player can hit a soft slope and slide off again before the
	 * end-of-frame fall check. Remember the impact, even across commands. */
	if (pm_passent->velocity[2] < 0 && end[2] < start[2] &&
		trace.fraction < 1 && !trace.startsolid && trace.plane.normal[2] > 0 &&
		trace.surface && (trace.surface->flags & SURF_NOFALL))
	{
		pm_passent->flags |= FL_NOFALL_CONTACT;
	}
	return trace;
}

unsigned
CheckBlock(void *b, int c)
{
	int v, i;

	if (!b)
	{
		return 0;
	}

	v = 0;

	for (i = 0; i < c; i++)
	{
		v += ((byte *)b)[i];
	}

	return v;
}

void
PrintPmove(pmove_t *pm)
{
	unsigned c1, c2;

	if (!pm)
	{
		return;
	}

	c1 = CheckBlock(&pm->s, sizeof(pm->s));
	c2 = CheckBlock(&pm->cmd, sizeof(pm->cmd));
	gi.dprintf("sv %3i:%i %i\n", pm->cmd.impulse, c1, c2);
}

void
ClientUpdateWeaponFov(gclient_t *client)
{
	int weapon = client->pers.weapon ? client->pers.weapon->weapmodel : 0;
	float base_fov = 90.0f;

	if (!deathmatch->value || !((int)dmflags->value & DF_FIXED_FOV))
	{
		float fov = (float)strtol(Info_ValueForKey(client->pers.userinfo, "fov"), NULL, 10);
		if (fov >= 1.0f)
		{
			base_fov = Q_min(fov, 160.0f);
		}
	}

	qboolean ads_allowed = (weapon != WEAP_KNIFE);

	if (ads_allowed)
	{
		pp_weapon_id_t weap_id = PP_Weapon_FromQ2Weapon(weapon);

		if (weap_id != WEAP_PP_NONE)
		{
			const pp_weapon_params_t *params = PP_Weapon_GetParams(weap_id);

			if (params && !params->ads.enabled)
			{
				ads_allowed = false;
			}
		}
	}
	client->weapon_state.ads_active = (client->buttons & BUTTON_ADS) && ads_allowed;

	/* Always the plain fov. The client zooms on its own the moment the aim key
	 * goes down (src/client/input/header/scope.h); a zoom set here would only
	 * reach it a round trip later. Shots follow the view angles, not the fov. */
	client->ps.fov = base_fov;
}

void
PP_HelicopterEnterPlayer(edict_t *pilot, edict_t *helicopter)
{
	gclient_t *client = pilot->client;
	vec3_t view = {6, helicopter->s.angles[YAW], 0};

	Coop_InterruptRevive(pilot);
	client->coop_rescue.last_use_frame = 0;
	client->grenade_time = 0;
	client->grenade_blew_up = false;
	PP_AimAssist_ResetClient(pilot);
	client->showinventory = client->showscores = client->showhelp = false;
	client->weapon_thunk = false;
	client->weapon_sound = 0;
	client->latched_buttons = 0;
	client->buttons &= ~BUTTON_ADS;
	ClientUpdateWeaponFov(client);
	client->ps.gunindex = 0;
	client->ps.pmove.pm_type = PM_FREEZE;
	client->ps.pmove.pm_flags = PMF_NO_PREDICTION;
	client->ps.pmove.pm_time = 0;
	for (int i = 0; i < 3; i++)
	{
		client->ps.pmove.delta_angles[i] = ANGLE2SHORT(view[i] - client->resp.cmd_angles[i]);
	}
	VectorCopy(view, client->v_angle);
	VectorCopy(view, client->ps.viewangles);
	VectorClear(client->kick_origin);
	VectorClear(client->kick_angles);
	VectorClear(client->oldvelocity);
	pilot->s.sound = 0;
	pilot->svflags |= SVF_NOCLIENT;
	pilot->solid = SOLID_NOT;
	pilot->movetype = MOVETYPE_NONE;
	pilot->takedamage = DAMAGE_NO;
	pilot->groundentity = NULL;
	pilot->waterlevel = pilot->watertype = 0;
	pilot->viewheight = 0;
	VectorClear(pilot->velocity);
	VectorCopy(helicopter->s.origin, pilot->s.origin);
	VectorCopy(pilot->s.origin, pilot->s.old_origin);
	gi.linkentity(pilot);
}

void
PP_HelicopterRestorePlayer(edict_t *pilot, const vec3_t exitpoint)
{
	gclient_t *client = pilot->client;

	if (pilot->inuse)
	{
		pilot->svflags &= ~SVF_NOCLIENT;
	}
	pilot->solid = SOLID_BBOX;
	pilot->movetype = MOVETYPE_WALK;
	pilot->takedamage = DAMAGE_AIM;
	pilot->groundentity = NULL;
	pilot->viewheight = 22;
	pilot->air_finished = level.time + 12;
	VectorSet(pilot->mins, -16, -16, -24);
	VectorSet(pilot->maxs, 16, 16, 32);
	VectorCopy(exitpoint, pilot->s.origin);
	VectorCopy(exitpoint, pilot->s.old_origin);
	VectorClear(pilot->velocity);
	VectorClear(client->oldvelocity);
	client->ps.pmove.pm_type = PM_NORMAL;
	client->ps.pmove.pm_flags = 0;
	client->ps.pmove.pm_time = 0;
	for (int i = 0; i < 3; i++)
	{
		client->ps.pmove.origin[i] = exitpoint[i] * 8;
		client->ps.pmove.velocity[i] = 0;
	}
	VectorCopy(client->v_angle, client->ps.viewangles);
	VectorSet(client->ps.viewoffset, 0, 0, pilot->viewheight);
	client->ps.gunindex = client->pers.weapon ? gi.modelindex(client->pers.weapon->view_model) : 0;
	client->latched_buttons = 0;
	client->ps.stats[STAT_LAYOUTS] &= ~(LAYOUT_HELICOPTER_PILOT | LAYOUT_HELICOPTER_LANDED);
	if (pilot->inuse)
	{
		gi.linkentity(pilot);
		G_TouchTriggers(pilot);
	}
}

/* Both hulls enclose a standing player. Launch from the vacated space so
 * ejection also works against walls or under a low ceiling. */
void
PP_VehicleEject(edict_t *player)
{
	pmove_state_t *pm = &player->client->ps.pmove;
	player->groundentity = NULL;
	player->flags |= FL_VEHICLE_EJECTED;
	VectorSet(player->velocity, 0, 0, 270);
	pm->pm_flags &= ~PMF_ON_GROUND;
	for (int i = 0; i < 3; i++)
	{
		pm->origin[i] = player->s.origin[i] * 8;
		pm->velocity[i] = player->velocity[i] * 8;
	}
	if (Coop_HasSavedBody(player))
	{
		player->svflags |= SVF_NOCLIENT;
		gi.unlinkentity(player);
	}
}

static qboolean
ClientThinkHelicopter(edict_t *ent, usercmd_t *cmd)
{
	gclient_t *client = ent->client;
	edict_t *helicopter = PP_HelicopterForPilot(ent);
	qboolean use_pressed = (cmd->buttons & BUTTON_USE) && !(client->buttons & BUTTON_USE);

	/* Leave the Use press to a teammate who can be revived. */
	if (!helicopter && (!use_pressed || client->tank || client->jeep ||
		client->ps.stats[STAT_COOP_RESCUE] == COOP_RESCUE_IN_REACH))
	{
		return false;
	}

	for (int i = 0; i < 3; i++)
	{
		client->resp.cmd_angles[i] = SHORT2ANGLE(cmd->angles[i]);
	}

	if (!helicopter && !PP_HelicopterTryBoard(ent))
	{
		return false;
	}

	client->oldbuttons = client->buttons;
	client->buttons = cmd->buttons;
	client->latched_buttons = 0;
	ent->light_level = cmd->lightlevel;
	if (helicopter)
	{
		for (int i = 0; i < 3; i++)
		{
			client->v_angle[i] = SHORT2ANGLE((short)(cmd->angles[i] + client->ps.pmove.delta_angles[i]));
		}
		client->v_angle[PITCH] = Q_clamp(client->v_angle[PITCH],
			-PP_HELICOPTER_PITCH_LIMIT, PP_HELICOPTER_PITCH_LIMIT);
		client->v_angle[ROLL] = 0;
		if (!use_pressed || !PP_HelicopterExit(ent, false))
		{
			PP_HelicopterPilotCommand(helicopter, cmd, client->v_angle);
		}
	}
	return true;
}

int
PP_GroundVehicleBoardingHint(edict_t *player)
{
	edict_t *tank = PP_Tank_BoardingTarget(player);
	edict_t *jeep = PP_Jeep_BoardingTarget(player);
	if (tank && jeep)
	{
		vec3_t to_tank, to_jeep;
		VectorSubtract(tank->s.origin, player->s.origin, to_tank);
		VectorSubtract(jeep->s.origin, player->s.origin, to_jeep);
		return DotProduct(to_jeep, to_jeep) < DotProduct(to_tank, to_tank) ?
			LAYOUT_JEEP_BOARD : LAYOUT_TANK_BOARD;
	}
	return jeep ? LAYOUT_JEEP_BOARD : tank ? LAYOUT_TANK_BOARD : 0;
}

/*
 * This will be called once for each client frame, which will
 * usually be a couple times for each server frame.
 */
void
ClientThink(edict_t *ent, usercmd_t *ucmd)
{
	gclient_t *client;
	edict_t *other;
	int i, j;

	if (!ent || !ucmd)
	{
		return;
	}

	level.current_entity = ent;
	client = ent->client;

	if (level.intermissiontime)
	{
		client->ps.stats[STAT_GRAPPLE_FLIGHT] = 0;
		client->ps.pmove.pm_type = PM_FREEZE;

		if (level.intermission_state == INTERMISSION_QUARTERMASTER)
		{
			if (QM_IsOpen())
			{
				QM_Input(ent, ucmd);
			}
			return;
		}
		if (level.intermission_state == INTERMISSION_DM_AWARDS)
		{
			return;
		}

		/* can exit intermission after five seconds */
		if ((level.time > level.intermissiontime + 5.0) &&
			(ucmd->buttons & BUTTON_ANY))
		{
			level.intermission_state = INTERMISSION_EXIT;
		}

		return;
	}

	if (Base_Input(ent, ucmd))
		return;

	if (DM_OpeningCountdown() && !client->resp.spectator)
	{
		client->ps.pmove.pm_type = PM_FREEZE;
		if (client->respawn_shop) QM_Input(ent, ucmd);
		for (i = 0; i < 3; ++i)
		{
			client->resp.cmd_angles[i] = SHORT2ANGLE(ucmd->angles[i]);
			client->v_angle[i] = SHORT2ANGLE((short)(ucmd->angles[i] + client->ps.pmove.delta_angles[i]));
		}
		client->v_angle[PITCH] = Q_clamp(client->v_angle[PITCH], -89, 89);
		VectorCopy(client->v_angle, client->ps.viewangles);
		return;
	}

	/* The private shop never freezes the world or grants protection.
	 * Run normal gravity and collisions without steering, grapple or fire. */
	usercmd_t neutral;
	qboolean browsing = client->respawn_shop && !ent->deadflag;
	if (browsing)
	{
		QM_Input(ent, ucmd);
		neutral = *ucmd;
		neutral.forwardmove = neutral.sidemove = neutral.upmove = 0;
		neutral.buttons = neutral.impulse = 0;
		ucmd = &neutral;
	}
	pm_passent = ent;

	if (client->coop_rescue.awaiting_redeploy)
	{
		for (i = 0; i < 3; ++i)
		{
			client->resp.cmd_angles[i] = SHORT2ANGLE(ucmd->angles[i]);
		}
		if (ucmd->upmove >= 10 && !(client->ps.pmove.pm_flags & PMF_JUMP_HELD) &&
			client->chase_target)
		{
			ChaseNext(ent);
		}
		if (ucmd->upmove >= 10)
		{
			client->ps.pmove.pm_flags |= PMF_JUMP_HELD;
		}
		else
		{
			client->ps.pmove.pm_flags &= ~PMF_JUMP_HELD;
		}
		return;
	}

	qboolean zombie = DM_IsZombie(ent);
	if (!zombie && !client->tank && !client->jeep && !PP_HelicopterForPilot(ent) &&
		DM_MountedThink(ent, ucmd))
	{
		client->ps.stats[STAT_GRAPPLE_FLIGHT] = 0;
		return;
	}

	/* Use grabs or lets go of a ladder; nothing below sees that press. */
	if (PP_Ladder_Use(ent, ucmd))
	{
		client->buttons |= BUTTON_USE;
	}

	if (!zombie && ClientThinkHelicopter(ent, ucmd))
	{
		client->ps.stats[STAT_GRAPPLE_FLIGHT] = 0;
		ent->s.modelindex3 = 0;
		return;
	}
	int boarding = 0;
	if (!zombie && !client->tank && !client->jeep && (ucmd->buttons & BUTTON_USE) &&
		!(client->buttons & BUTTON_USE))
	{
		boarding = PP_GroundVehicleBoardingHint(ent);
	}
	if (((client->tank || boarding == LAYOUT_TANK_BOARD) && PP_Tank_ClientThink(ent, ucmd)) ||
		((client->jeep || boarding == LAYOUT_JEEP_BOARD) && PP_Jeep_ClientThink(ent, ucmd)))
	{
		client->ps.stats[STAT_GRAPPLE_FLIGHT] = 0;
		ent->s.modelindex3 = 0;
		return;
	}

	if (ent->client->chase_target)
	{
		client->resp.cmd_angles[0] = SHORT2ANGLE(ucmd->angles[0]);
		client->resp.cmd_angles[1] = SHORT2ANGLE(ucmd->angles[1]);
		client->resp.cmd_angles[2] = SHORT2ANGLE(ucmd->angles[2]);
	}
	else
	{
		pmove_t pm = {0};

		/* set up for pmove */
		if (ent->movetype == MOVETYPE_NOCLIP)
		{
			client->ps.pmove.pm_type = PM_SPECTATOR;
		}
		else if (ent->s.modelindex != 255)
		{
			client->ps.pmove.pm_type = PM_GIB;
		}
		else if (ent->deadflag)
		{
			client->ps.pmove.pm_type = PM_DEAD;
		}
		else
		{
			client->ps.pmove.pm_type = PM_NORMAL;
		}

		client->ps.pmove.gravity = sv_gravity->value;
		pm.s = client->ps.pmove;

		for (i = 0; i < 3; i++)
		{
			pm.s.origin[i] = ent->s.origin[i] * 8;
			/* save to an int first, in case the short overflows
			 * so we get defined behavior (at least with -fwrapv) */
			int tmpVel = ent->velocity[i] * 8;
			pm.s.velocity[i] = tmpVel;
		}

		if (memcmp(&client->old_pmove, &pm.s, sizeof(pm.s)))
		{
			pm.snapinitial = true;
		}

		pm.cmd = *ucmd;

		/* Plastic Platoon: ADS slows movement. The client predicts the same
		 * scale from STAT_ADS_MOVE_SCALE. */
		PM_ScaleADSMove(&pm.cmd, pm.s.pm_flags, PP_Weapon_ADSMoveScaleMilli(ent));
		/* A mission hook shares the normal pull, flight and prediction.
		 * Check the launch box only on a new Use press, then keep processing
		 * the player's own line even after leaving the box. */
		qboolean mobility = deathmatch->value || (((pm.s.pm_flags & PMF_GRAPPLING) ||
			client->ps.stats[STAT_GRAPPLE_FLIGHT] ||
			((ucmd->buttons & BUTTON_USE) && !(client->buttons & BUTTON_USE))) && QM_Campaign());
		if (mobility)
		{
			DM_MobilityInput(ent, &pm);
		}

		pm.trace = PM_trace; /* adds default parms */
		pm.pointcontents = gi.pointcontents;

		/* perform a pmove */
		gi.Pmove(&pm);
		if (mobility)
		{
			DM_MobilityResult(ent, &pm);
		}

		/* save results of pmove */
		client->ps.pmove = pm.s;
		client->old_pmove = pm.s;

		/* Pmove uses eighths. Repeatedly truncating a stationary rider's
		 * offset on a turning car otherwise walks them across the deck. */
		qboolean riding = pm.groundentity == ent->groundentity && G_IsRailcar(pm.groundentity);
		for (i = 0; i < 3; i++)
		{
			if (!riding || i == 2 || pm.s.origin[i] != (int)(ent->s.origin[i] * 8))
				ent->s.origin[i] = pm.s.origin[i] * 0.125;
			ent->velocity[i] = pm.s.velocity[i] * 0.125;
		}

		VectorCopy(pm.mins, ent->mins);
		VectorCopy(pm.maxs, ent->maxs);

		client->resp.cmd_angles[0] = SHORT2ANGLE(ucmd->angles[0]);
		client->resp.cmd_angles[1] = SHORT2ANGLE(ucmd->angles[1]);
		client->resp.cmd_angles[2] = SHORT2ANGLE(ucmd->angles[2]);

		if (ent->groundentity && !pm.groundentity && (pm.cmd.upmove >= 10) &&
			(pm.waterlevel == 0))
		{
			/* A mild grunt to oneself, quieter than a footstep (pp_jump_sound.h). */
			float jump_volume = PP_JumpSoundVolume(g_jump_volume->value);

			if (jump_volume > 0.0f &&
				PP_JumpSoundDue(level.time, &client->jump_sound_time, g_jump_interval->value))
			{
				gi.sound(ent, CHAN_VOICE, gi.soundindex(
								"*jump1.wav"), jump_volume, ATTN_IDLE, 0);
			}
			PlayerNoise(ent, ent->s.origin, PNOISE_SELF);
		}

		ent->viewheight = pm.viewheight;
		ent->waterlevel = pm.waterlevel;
		ent->watertype = pm.watertype;
		if (!ent->groundentity && G_IsRailcar(pm.groundentity) &&
			(pm.groundentity->s.skinnum & PP_RAIL_MOTION))
			client->rail_landing_frame = g_physframe + 1;
		ent->groundentity = pm.groundentity;

		if (pm.groundentity)
		{
			ent->groundentity_linkcount = pm.groundentity->linkcount;
		}

		if (ent->deadflag)
		{
			client->ps.viewangles[ROLL] = 40;
			client->ps.viewangles[PITCH] = -15;
			client->ps.viewangles[YAW] = client->killer_yaw;
		}
		else
		{
			VectorCopy(pm.viewangles, client->v_angle);
			VectorCopy(pm.viewangles, client->ps.viewangles);
		}

		gi.linkentity(ent);

		if (ent->movetype != MOVETYPE_NOCLIP)
		{
			G_TouchTriggers(ent);
		}

		if (Coop_IsIncapacitated(ent) || (level.intermissiontime && Coop_RescueActive()))
		{
			return;
		}

		if (dm_match_mode == MATCH_ZOMBIES && pm.s.pm_type == PM_NORMAL)
			Z_MoveContacts(ent, &pm);

		/* touch other objects */
		for (i = 0; i < pm.numtouch; i++)
		{
			other = pm.touchents[i];

			for (j = 0; j < i; j++)
			{
				if (pm.touchents[j] == other)
				{
					break;
				}
			}

			if (j != i)
			{
				continue; /* duplicated */
			}

			if (!other->touch)
			{
				continue;
			}

			other->touch(other, ent, NULL, NULL);
			if (Coop_IsIncapacitated(ent))
			{
				return;
			}
		}
	}

	if (Coop_RescueActive())
	{
		Coop_RescueInput(ent, ucmd);
	}

	client->oldbuttons = client->buttons;
	client->buttons = ucmd->buttons;
	if (browsing) return;
	if (client->respawn_shop)
	{
		/* Keep corpse physics and button releases, but never latch a purchase as fire. */
		QM_Input(ent, ucmd);
		return;
	}
	client->latched_buttons |= client->buttons & ~client->oldbuttons;
	if (QM_Campaign())
		Campaign_RadioInput(ent);
	if (client->latched_buttons & BUTTON_ULTIMATE)
	{
		client->latched_buttons &= ~BUTTON_ULTIMATE;
		if (QM_Campaign())
			Campaign_UseUltimate(ent);
		else
			DM_UseUltimate(ent);
	}
	PP_AimAssist_Update(ent, ucmd);

	ClientUpdateWeaponFov(client);
	if (client->pers.weapon)
	{
		pp_weapon_id_t weap_id = PP_Weapon_FromQ2Weapon(client->pers.weapon->weapmodel);
		/* SMG and Thunderhead bloom decay during weapon ticks so usercmd rate
		 * does not change how quickly a burst spreads. */
		if (weap_id != WEAP_PP_NONE && weap_id != WEAP_PP_SMG &&
			weap_id != WEAP_PP_THUNDERHEAD)
		{
			PP_Weapon_UpdateBloom(ent, weap_id, Q_clamp(ucmd->msec * 0.001f, 0.0f, 0.2f));
		}
	}

	/* save light level the player is standing
	   on for monster sighting AI */
	ent->light_level = ucmd->lightlevel;

	if ((client->latched_buttons & BUTTON_ATTACK) && client->spawn_protect_framenum)
	{
		client->spawn_protect_framenum = 0;
	}

	/* fire weapon from final position if needed */
	if (client->latched_buttons & BUTTON_ATTACK)
	{
		if (client->resp.spectator)
		{
			client->latched_buttons = 0;

			if (client->chase_target)
			{
				client->chase_target = NULL;
				client->ps.pmove.pm_flags &= ~PMF_NO_PREDICTION;
				if (deathmatch->value)
				{
					client->ps.pmove.pm_type = PM_SPECTATOR;
					client->ps.gunindex = 0;
				}
			}
			else
			{
				GetChaseTarget(ent);
			}
		}
		else if (!client->weapon_thunk)
		{
			client->weapon_thunk = true;
			Think_Weapon(ent);
			/* An attack can start between the 100 ms HUD updates. The
			 * snapshot carrying its first pose and flash must also end
			 * ready, so the client learns that pose and won't fire twice. */
			if (client->weaponstate != WEAPON_READY)
				client->ps.stats[STAT_WEAPON_READY] = 0;
		}
	}

	if (client->resp.spectator)
	{
		if (deathmatch->value && (client->latched_buttons & BUTTON_USE))
		{
			client->latched_buttons &= ~BUTTON_USE;
			if (client->chase_target)
			{
				client->chase_first_person = !client->chase_first_person;
			}
		}
		if (ucmd->upmove >= 10)
		{
			if (!(client->ps.pmove.pm_flags & PMF_JUMP_HELD))
			{
				client->ps.pmove.pm_flags |= PMF_JUMP_HELD;

				if (client->chase_target)
				{
					ChaseNext(ent);
				}
				else
				{
					GetChaseTarget(ent);
				}
			}
		}
		else
		{
			client->ps.pmove.pm_flags &= ~PMF_JUMP_HELD;
		}
	}

	/* Deathmatch followers receive a finished view in ClientEndServerFrames. */
	if (!deathmatch->value)
	{
		for (i = 1; i <= maxclients->value; i++)
		{
			other = g_edicts + i;
			if (other->inuse && (other->client->chase_target == ent) &&
				!other->client->coop_rescue.awaiting_redeploy)
			{
				UpdateChaseCam(other);
			}
		}
	}
}

/*
 * This will be called once for each server
 * frame, before running any other entities
 * in the world.
 */
void
ClientBeginServerFrame(edict_t *ent)
{
	gclient_t *client;
	int buttonMask;

	if (!ent)
	{
		return;
	}

	if (level.intermissiontime)
	{
		return;
	}

	client = ent->client;

	if (Coop_IsIncapacitated(ent))
	{
		return;
	}

	if (deathmatch->value &&
		(client->pers.spectator != client->resp.spectator) &&
		((client->pers.spectator && ent->deadflag) || (level.time - client->respawn_time) >= 5))
	{
		spectator_respawn(ent);
		return;
	}

	if (client->respawn_shop && !ent->deadflag)
		QM_RespawnShopFrame(ent);
	if (DM_OpeningCountdown() && !client->resp.spectator)
		return;
	Base_Frame(ent);
	if (QM_Campaign())
		Campaign_Frame(ent);
	else
		DM_LoadoutFrame(ent);
	if (client->tank || client->jeep || PP_HelicopterForPilot(ent))
	{
		return;
	}

	/* run weapon animations if it hasn't been done by a ucmd_t */
	if (!client->weapon_thunk && !client->resp.spectator && !client->dm_mount)
	{
		Think_Weapon(ent);
	}
	else
	{
		client->weapon_thunk = false;
	}

	/* tick burn damage over time */
	Player_TickBurn(ent);

	if (ent->deadflag && client->respawn_shop)
		QM_RespawnShopFrame(ent);
	if (ent->deadflag)
	{
		if (client->respawn_shop || dm_match_mode == MATCH_SURVIVAL)
			return;
		if (dm_match_mode == MATCH_ZOMBIES)
		{
			if (level.time > client->respawn_time)
				respawn(ent);
			return;
		}
		/* wait for any button just going down */
		if (level.time > client->respawn_time)
		{
			/* in deathmatch, only wait for attack button */
			if (deathmatch->value)
			{
				buttonMask = BUTTON_ATTACK;
			}
			else
			{
				buttonMask = -1;
			}

			if ((client->latched_buttons & buttonMask) ||
				(deathmatch->value && ((int)dmflags->value & DF_FORCE_RESPAWN)))
			{
				respawn(ent);
				client->latched_buttons = 0;
			}
		}

		return;
	}

	/* add player trail so monsters can follow */
	if (!deathmatch->value)
	{
		if (!visible(ent, PlayerTrail_LastSpot()))
		{
			PlayerTrail_Add(ent->s.old_origin);
		}
	}

	client->latched_buttons = 0;
}
