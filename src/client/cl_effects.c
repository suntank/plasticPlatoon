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
 * This file implements all specialized client side effects.  E.g.
 * weapon effects, enemy effects, flash, etc.
 *
 * =======================================================================
 */

#include "header/client.h"
#include "header/compact_weapon_effects.h"
#include "../common/header/pp_json.h"
#include "../game/monster/misc/player.h"

void CL_LogoutEffect(vec3_t org, int type);
void CL_ItemRespawnParticles(vec3_t org);
void CL_ClearLightStyles(void);
void CL_ClearDlights(void);
void CL_ClearParticles(void);

/* Eight dark gray shades in the Plastic Platoon palette. */
#define PP_SMOKE_GRAY 224

int pp_viewmodel_muzzle_seq = 0;
int pp_viewmodel_muzzle_rounds = 1;
int cl_effect_render_slot = -1;
int cl_effect_only_slot = 0;
int cl_effect_exclude_slot = 0;
qboolean cl_effect_force_unique_dlight_keys = false;

/* Stateless presentation variation never advances the shared gameplay/effect
 * random stream just because another camera submits a beam or light. */
unsigned int
CL_EffectNoise(unsigned int entity, unsigned int sample)
{
	unsigned int x = entity * 0x9e3779b9u ^ sample * 0x85ebca6bu ^ (unsigned int)cl.time;
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	return x ^ (x >> 16);
}

void
CL_SetEffectScope(int only_slot, int exclude_slot, qboolean force_unique_dlight_keys)
{
	cl_effect_only_slot = (only_slot >= 0) ? (only_slot + 1) : 0;
	cl_effect_exclude_slot = (exclude_slot >= 0) ? (exclude_slot + 1) : 0;
	cl_effect_force_unique_dlight_keys = force_unique_dlight_keys;
}

qboolean
CL_EffectVisibleInRenderSlot(int only_slot, int exclude_slot)
{
	int render_slot;

	if (cl_effect_render_slot < 0)
	{
		return true;
	}

	render_slot = cl_effect_render_slot + 1;

	if (only_slot && render_slot != only_slot)
	{
		return false;
	}

	if (exclude_slot && render_slot == exclude_slot)
	{
		return false;
	}

	return true;
}

/* Muzzle flash sprite cvars */
cvar_t *cl_mflash_forward;   /* Forward offset from player origin */
cvar_t *cl_mflash_right;     /* Right offset from player origin */
cvar_t *cl_mflash_up;        /* Up offset from player origin */
cvar_t *cl_mflash_scale;     /* Scale (skinnum value, 1-255, lower=bigger) */
cvar_t *cl_mflash_duration;  /* Duration in milliseconds */
cvar_t *cl_mflash_vel_scale; /* Velocity inheritance factor (0.0-1.0) */
cvar_t *cl_mflash_enabled;   /* Enable/disable muzzle flash sprites */
cvar_t *cl_mflash_thirdperson_up; /* Model-local height for unsupported player models */
cvar_t *cl_mflash_thirdperson_crouch_down; /* Legacy crouch correction for unsupported models */
cvar_t *cl_mflash_thirdperson_model_lag_comp; /* Retired; retained for config compatibility */
cvar_t *cl_mflash_thirdperson_model_lag_max; /* Retired; rendered poses already interpolate movement */
cvar_t *cl_mflash_tune_mode; /* Debug tuning camera mode: 0=off,1=right side,2=left side,3=rear */
cvar_t *cl_mflash_tune_cam_back; /* Camera pullback distance in tune mode */
cvar_t *cl_mflash_tune_cam_right; /* Lateral camera offset in tune mode (mode 1/2) */
cvar_t *cl_mflash_tune_cam_up; /* Vertical camera offset in tune mode */
cvar_t *cl_mflash_tune_target_up; /* Vertical target offset when camera looks at player */
cvar_t *cl_mflash_tune_lookat; /* Look-at player target when tune camera is active */
cvar_t *cl_mflash_tune_show_viewmodel; /* Draw first-person weapon model in tune mode */
cvar_t *cl_mflash_ads_size_scale; /* ADS-only first-person muzzle flash size multiplier */

static vec3_t avelocities[NUMVERTEXNORMALS];
extern struct model_s *cl_mod_smoke;
extern struct model_s *cl_mod_flash;

extern cparticle_t *active_particles, *free_particles;

#define MFLASH_CONFIG_COUNT (MZ_THUNDERHEAD + 1)
static muzzle_flash_config_t weapon_mflash_configs_firstperson[MFLASH_CONFIG_COUNT];
static muzzle_flash_config_t weapon_mflash_configs_thirdperson[MFLASH_CONFIG_COUNT];
static char mflash_config_source[MAX_OSPATH];

#define MFLASH_THIRDPERSON_MODEL_LAG_COMP_DEFAULT "1.0"
#define MFLASH_THIRDPERSON_MODEL_LAG_MAX_DEFAULT "100"
#define MFLASH_THIRDPERSON_MODEL_LAG_MAX_FALLBACK 100.0f

typedef enum
{
	MFLASH_TUNE_FORWARD,
	MFLASH_TUNE_RIGHT,
	MFLASH_TUNE_UP,
	MFLASH_TUNE_SCALE,
	MFLASH_TUNE_DURATION,
	MFLASH_TUNE_VELOCITY
} mflash_tune_param_t;

static const char *CL_GetWeaponNameFromID(int weapon);
static void CL_LoadMuzzleFlashConfig(void);

static qboolean
CL_MFlashTune_ParseAmount(float *out_amount)
{
	const char *arg;
	char *end;

	if (Cmd_Argc() != 2)
	{
		return false;
	}

	arg = Cmd_Argv(1);
	if (!arg || !arg[0])
	{
		return false;
	}

	*out_amount = (float)strtod(arg, &end);
	if (end == arg || (end && *end))
	{
		return false;
	}

	return true;
}

static int
CL_MFlashTune_GetCurrentWeapon(void)
{
	const player_state_t *ps = &cl.frame.playerstate;
	const char *gun_model;

	if (!ps || ps->gunindex <= 0 || ps->gunindex >= MAX_MODELS)
	{
		return -1;
	}

	gun_model = cl.configstrings[CS_MODELS + ps->gunindex];
	if (!gun_model || !gun_model[0])
	{
		return -1;
	}

	if (strstr(gun_model, "v_blast")) return MZ_BLASTER;
	if (strstr(gun_model, "v_shotg2")) return MZ_SSHOTGUN;
	if (strstr(gun_model, "v_shotg")) return MZ_SHOTGUN;
	if (strstr(gun_model, "v_thunderhead")) return MZ_THUNDERHEAD;
	if (strstr(gun_model, "v_machn")) return MZ_MACHINEGUN;
	if (strstr(gun_model, "v_smg")) return MZ_SMG;
	if (strstr(gun_model, "v_chain")) return MZ_CHAINGUN1;
	if (strstr(gun_model, "v_handgr")) return MZ_GRENADE;
	if (strstr(gun_model, "v_launch")) return MZ_GRENADE;
	if (strstr(gun_model, "v_rocket")) return MZ_ROCKET;
	if (strstr(gun_model, "v_rail")) return MZ_RAILGUN;
	if (strstr(gun_model, "v_bfg")) return MZ_BFG;
	if (strstr(gun_model, "v_etf")) return MZ_ETF_RIFLE;

	return -1;
}

static muzzle_flash_config_t *
CL_MFlashTune_GetCurrentThirdPersonConfig(int *out_weapon)
{
	int weapon;

	if (!cl_mflash_tune_mode || (cl_mflash_tune_mode->value <= 0.0f))
	{
		Com_Printf("mflash_tune: cl_mflash_tune_mode must be > 0\n");
		return NULL;
	}

	weapon = CL_MFlashTune_GetCurrentWeapon();
	if (weapon < 0 || weapon >= MFLASH_CONFIG_COUNT)
	{
		Com_Printf("mflash_tune: invalid current weapon id (%d), expected 0-%d\n", weapon, MFLASH_CONFIG_COUNT - 1);
		return NULL;
	}

	if (out_weapon)
	{
		*out_weapon = weapon;
	}

	return &weapon_mflash_configs_thirdperson[weapon];
}

static void
CL_MFlashTune_ModifyValue(mflash_tune_param_t param, float amount)
{
	int weapon;
	muzzle_flash_config_t *cfg;
	cfg = CL_MFlashTune_GetCurrentThirdPersonConfig(&weapon);
	if (!cfg)
	{
		return;
	}

	switch (param)
	{
		case MFLASH_TUNE_FORWARD:
			cfg->forward = Q_clamp(cfg->forward + amount, 0.0f, 50.0f);
			Com_Printf("muzzle_flash_thirdperson.forward = %.3f\n", cfg->forward);
			break;
		case MFLASH_TUNE_RIGHT:
			cfg->right = Q_clamp(cfg->right + amount, -20.0f, 20.0f);
			Com_Printf("muzzle_flash_thirdperson.right = %.3f\n", cfg->right);
			break;
		case MFLASH_TUNE_UP:
			cfg->up = Q_clamp(cfg->up + amount, -20.0f, 20.0f);
			Com_Printf("muzzle_flash_thirdperson.up = %.3f\n", cfg->up);
			break;
		case MFLASH_TUNE_SCALE:
			cfg->scale = Q_clamp((int)lroundf((float)cfg->scale + amount), 1, 255);
			Com_Printf("muzzle_flash_thirdperson.scale = %d\n", cfg->scale);
			break;
		case MFLASH_TUNE_DURATION:
			cfg->duration_ms = Q_clamp((int)lroundf((float)cfg->duration_ms + amount), 10, 500);
			Com_Printf("muzzle_flash_thirdperson.duration_ms = %d\n", cfg->duration_ms);
			break;
		case MFLASH_TUNE_VELOCITY:
			cfg->velocity_scale = Q_clamp(cfg->velocity_scale + amount, 0.0f, 1.0f);
			Com_Printf("muzzle_flash_thirdperson.velocity_scale = %.3f\n", cfg->velocity_scale);
			break;
	}

	Com_DPrintf("mflash_tune: weapon %d updated\n", weapon);
}

static void
CL_MFlashTune_Forward_f(void)
{
	float amount;

	if (!CL_MFlashTune_ParseAmount(&amount))
	{
		Com_Printf("usage: mflash_tune_forward <amount>\n");
		return;
	}

	CL_MFlashTune_ModifyValue(MFLASH_TUNE_FORWARD, amount);
}

static void
CL_MFlashTune_Right_f(void)
{
	float amount;

	if (!CL_MFlashTune_ParseAmount(&amount))
	{
		Com_Printf("usage: mflash_tune_right <amount>\n");
		return;
	}

	CL_MFlashTune_ModifyValue(MFLASH_TUNE_RIGHT, amount);
}

static void
CL_MFlashTune_Up_f(void)
{
	float amount;

	if (!CL_MFlashTune_ParseAmount(&amount))
	{
		Com_Printf("usage: mflash_tune_up <amount>\n");
		return;
	}

	CL_MFlashTune_ModifyValue(MFLASH_TUNE_UP, amount);
}

static void
CL_MFlashTune_Scale_f(void)
{
	float amount;

	if (!CL_MFlashTune_ParseAmount(&amount))
	{
		Com_Printf("usage: mflash_tune_scale <amount>\n");
		return;
	}

	CL_MFlashTune_ModifyValue(MFLASH_TUNE_SCALE, amount);
}

static void
CL_MFlashTune_Duration_f(void)
{
	float amount;

	if (!CL_MFlashTune_ParseAmount(&amount))
	{
		Com_Printf("usage: mflash_tune_duration <amount>\n");
		return;
	}

	CL_MFlashTune_ModifyValue(MFLASH_TUNE_DURATION, amount);
}

static void
CL_MFlashTune_Velocity_f(void)
{
	float amount;

	if (!CL_MFlashTune_ParseAmount(&amount))
	{
		Com_Printf("usage: mflash_tune_velocity <amount>\n");
		return;
	}

	CL_MFlashTune_ModifyValue(MFLASH_TUNE_VELOCITY, amount);
}

static void
CL_MFlashTune_Print_f(void)
{
	int weapon;
	const char *weapon_name;
	muzzle_flash_config_t *cfg;

	if (Cmd_Argc() != 1)
	{
		Com_Printf("usage: mflash_tune_print\n");
		return;
	}

	cfg = CL_MFlashTune_GetCurrentThirdPersonConfig(&weapon);
	if (!cfg)
	{
		return;
	}

	weapon_name = CL_GetWeaponNameFromID(weapon);
	if (!weapon_name)
	{
		weapon_name = "UNKNOWN";
	}

	Com_Printf("// %s (weapon id %d)\n", weapon_name, weapon);
	Com_Printf("\"muzzle_flash_thirdperson\": {\n");
	Com_Printf("  \"enabled\": %s,\n", cfg->enabled ? "true" : "false");
	Com_Printf("  \"forward\": %.3f,\n", cfg->forward);
	Com_Printf("  \"right\": %.3f,\n", cfg->right);
	Com_Printf("  \"up\": %.3f,\n", cfg->up);
	Com_Printf("  \"scale\": %d,\n", cfg->scale);
	Com_Printf("  \"duration_ms\": %d,\n", cfg->duration_ms);
	Com_Printf("  \"velocity_scale\": %.3f,\n", cfg->velocity_scale);
	Com_Printf("  \"image\": \"%s\"\n", cfg->image);
	Com_Printf("},\n");
	Com_Printf("\"muzzle_flash2_thirdperson\": {\n");
	Com_Printf("  \"enabled\": %s,\n", cfg->flash2_enabled ? "true" : "false");
	Com_Printf("  \"forward\": %.3f,\n", cfg->flash2_forward);
	Com_Printf("  \"right\": %.3f,\n", cfg->flash2_right);
	Com_Printf("  \"up\": %.3f,\n", cfg->flash2_up);
	Com_Printf("  \"scale\": %d,\n", cfg->flash2_scale);
	Com_Printf("  \"duration_ms\": %d,\n", cfg->flash2_duration_ms);
	Com_Printf("  \"velocity_scale\": %.3f,\n", cfg->flash2_velocity_scale);
	Com_Printf("  \"image\": \"%s\"\n", cfg->flash2_image);
	Com_Printf("}\n");
}

static void
CL_MFlashTune_Source_f(void)
{
	if (mflash_config_source[0])
	{
		Com_Printf("mflash_tune: config source = %s\n", mflash_config_source);
	}
	else
	{
		Com_Printf("mflash_tune: config source = defaults (tuning/default.json not found)\n");
	}
}

static void
CL_MFlashTune_Reload_f(void)
{
	CL_LoadMuzzleFlashConfig();
	CL_MFlashTune_Source_f();
}

void
CL_MFlashTune_RegisterCommands(void)
{
	Cmd_AddCommand("mflash_tune_forward", CL_MFlashTune_Forward_f);
	Cmd_AddCommand("mflash_tune_right", CL_MFlashTune_Right_f);
	Cmd_AddCommand("mflash_tune_up", CL_MFlashTune_Up_f);
	Cmd_AddCommand("mflash_tune_scale", CL_MFlashTune_Scale_f);
	Cmd_AddCommand("mflash_tune_duration", CL_MFlashTune_Duration_f);
	Cmd_AddCommand("mflash_tune_velocity", CL_MFlashTune_Velocity_f);
	Cmd_AddCommand("mflash_tune_print", CL_MFlashTune_Print_f);
	Cmd_AddCommand("mflash_tune_source", CL_MFlashTune_Source_f);
	Cmd_AddCommand("mflash_tune_reload", CL_MFlashTune_Reload_f);
}

/*
 * Get weapon name from weapon ID for JSON lookup
 */
static const char *
CL_GetWeaponNameFromID(int weapon)
{
	switch (weapon)
	{
		case MZ_MACHINEGUN: return "M16";
		case MZ_SMG: return "SMG";
		case MZ_CHAINGUN1:
		case MZ_CHAINGUN2:
		case MZ_CHAINGUN3: return "M60";
		case MZ_SHOTGUN:
		case MZ_SHOTGUN2: return "SHOTGUN";
		case MZ_SSHOTGUN: return "DOUBLE_BARREL_SHOTGUN";
		case MZ_THUNDERHEAD: return "THUNDERHEAD";
		case MZ_ROCKET: return "BAZOOKA";
		case MZ_GRENADE: return "GRENADE_LAUNCHER";
		case MZ_BLASTER: return "PISTOL";
		case MZ_HYPERBLASTER: return "M1_FLAMETHROWER";
		case MZ_RAILGUN: return "SNIPER_RIFLE";
		case MZ_BFG: return "MORTAR_CANNON";
		case MZ_ETF_RIFLE: return "SMG";
		default: return NULL;
	}
}

static qboolean
CL_IsPlayerCrouchFrame(int frame)
{
	return (frame >= FRAME_crstnd01) && (frame <= FRAME_crdeath5);
}

static void
CL_SetFirstPersonMuzzleFlashDefaults(muzzle_flash_config_t *cfg)
{
	cfg->enabled = true;
	cfg->forward = 18.0f;
	cfg->right = 8.0f;
	cfg->up = 0.0f;
	cfg->ads_up = cfg->up;
	cfg->scale = 40;
	cfg->duration_ms = 150;
	cfg->velocity_scale = 0.15f;
	Q_strlcpy(cfg->image, "sprites/muzzleFlashSmall.png", sizeof(cfg->image));

	cfg->flash2_enabled = false;
	cfg->flash2_forward = 18.0f;
	cfg->flash2_right = 8.0f;
	cfg->flash2_up = 0.0f;
	cfg->flash2_ads_up = cfg->flash2_up;
	cfg->flash2_scale = 40;
	cfg->flash2_duration_ms = 150;
	cfg->flash2_velocity_scale = 0.15f;
	Q_strlcpy(cfg->flash2_image, "sprites/muzzleFlashSmall.png", sizeof(cfg->flash2_image));
}

static void
CL_SetThirdPersonMuzzleFlashDefaults(muzzle_flash_config_t *cfg)
{
	cfg->enabled = true;
	cfg->forward = 14.0f;
	cfg->right = 4.0f;
	cfg->up = -2.0f;
	cfg->scale = 2;
	cfg->duration_ms = 50;
	cfg->velocity_scale = 0.05f;
	Q_strlcpy(cfg->image, "sprites/muzzleFlashSmall.png", sizeof(cfg->image));

	cfg->flash2_enabled = false;
	cfg->flash2_forward = 14.0f;
	cfg->flash2_right = 4.0f;
	cfg->flash2_up = -2.0f;
	cfg->flash2_scale = 2;
	cfg->flash2_duration_ms = 50;
	cfg->flash2_velocity_scale = 0.05f;
	Q_strlcpy(cfg->flash2_image, "sprites/muzzleFlashSmall.png", sizeof(cfg->flash2_image));
}

static void
CL_LoadMuzzleFlashPrimarySection(json_value_t *mflash, muzzle_flash_config_t *cfg)
{
	if (!mflash)
	{
		return;
	}

	if (JSON_GetMember(mflash, "enabled"))
		cfg->enabled = JSON_GetBool(JSON_GetMember(mflash, "enabled"), cfg->enabled);

	if (JSON_GetMember(mflash, "forward"))
		cfg->forward = JSON_GetFloat(JSON_GetMember(mflash, "forward"), cfg->forward);

	if (JSON_GetMember(mflash, "right"))
		cfg->right = JSON_GetFloat(JSON_GetMember(mflash, "right"), cfg->right);

	if (JSON_GetMember(mflash, "up"))
		cfg->up = JSON_GetFloat(JSON_GetMember(mflash, "up"), cfg->up);

	if (JSON_GetMember(mflash, "ads_up"))
		cfg->ads_up = JSON_GetFloat(JSON_GetMember(mflash, "ads_up"), cfg->ads_up);

	if (JSON_GetMember(mflash, "scale"))
		cfg->scale = JSON_GetInt(JSON_GetMember(mflash, "scale"), cfg->scale);

	if (JSON_GetMember(mflash, "duration_ms"))
		cfg->duration_ms = JSON_GetInt(JSON_GetMember(mflash, "duration_ms"), cfg->duration_ms);

	if (JSON_GetMember(mflash, "velocity_scale"))
		cfg->velocity_scale = JSON_GetFloat(JSON_GetMember(mflash, "velocity_scale"), cfg->velocity_scale);

	if (JSON_GetMember(mflash, "image"))
	{
		const char *img = JSON_GetString(JSON_GetMember(mflash, "image"), cfg->image);
		Q_strlcpy(cfg->image, img, sizeof(cfg->image));
	}
}

static void
CL_LoadMuzzleFlashSecondarySection(json_value_t *mflash2, muzzle_flash_config_t *cfg)
{
	if (!mflash2)
	{
		return;
	}

	/* If muzzle_flash2 section exists, enable it unless explicitly disabled */
	cfg->flash2_enabled = true;

	if (JSON_GetMember(mflash2, "enabled"))
		cfg->flash2_enabled = JSON_GetBool(JSON_GetMember(mflash2, "enabled"), cfg->flash2_enabled);

	if (JSON_GetMember(mflash2, "forward"))
		cfg->flash2_forward = JSON_GetFloat(JSON_GetMember(mflash2, "forward"), cfg->flash2_forward);

	if (JSON_GetMember(mflash2, "right"))
		cfg->flash2_right = JSON_GetFloat(JSON_GetMember(mflash2, "right"), cfg->flash2_right);

	if (JSON_GetMember(mflash2, "up"))
		cfg->flash2_up = JSON_GetFloat(JSON_GetMember(mflash2, "up"), cfg->flash2_up);

	if (JSON_GetMember(mflash2, "ads_up"))
		cfg->flash2_ads_up = JSON_GetFloat(JSON_GetMember(mflash2, "ads_up"), cfg->flash2_ads_up);

	if (JSON_GetMember(mflash2, "scale"))
		cfg->flash2_scale = JSON_GetInt(JSON_GetMember(mflash2, "scale"), cfg->flash2_scale);

	if (JSON_GetMember(mflash2, "duration_ms"))
		cfg->flash2_duration_ms = JSON_GetInt(JSON_GetMember(mflash2, "duration_ms"), cfg->flash2_duration_ms);

	if (JSON_GetMember(mflash2, "velocity_scale"))
		cfg->flash2_velocity_scale = JSON_GetFloat(JSON_GetMember(mflash2, "velocity_scale"), cfg->flash2_velocity_scale);

	if (JSON_GetMember(mflash2, "image"))
	{
		const char *img = JSON_GetString(JSON_GetMember(mflash2, "image"), cfg->flash2_image);
		Q_strlcpy(cfg->flash2_image, img, sizeof(cfg->flash2_image));
	}
}

/*
 * Load muzzle flash config for a specific weapon
 */
static void
CL_LoadWeaponMuzzleFlashConfig(json_value_t *weapon_root, const char *weapon_name, int weapon_id)
{
	json_value_t *mflash, *mflash2, *mflash_ads, *mflash2_ads, *mflash_thirdperson, *mflash2_thirdperson;
	json_value_t *thirdperson_root;
	qboolean has_inline_ads_up = false;
	qboolean has_inline_flash2_ads_up = false;
	muzzle_flash_config_t *cfg_firstperson = &weapon_mflash_configs_firstperson[weapon_id];
	muzzle_flash_config_t *cfg_thirdperson = &weapon_mflash_configs_thirdperson[weapon_id];

	mflash = JSON_GetMember(weapon_root, "muzzle_flash");
	mflash2 = JSON_GetMember(weapon_root, "muzzle_flash2");
	mflash_ads = JSON_GetMember(weapon_root, "muzzle_flash_ads");
	mflash2_ads = JSON_GetMember(weapon_root, "muzzle_flash2_ads");
	has_inline_ads_up = (mflash && JSON_GetMember(mflash, "ads_up")) ? true : false;
	has_inline_flash2_ads_up = (mflash2 && JSON_GetMember(mflash2, "ads_up")) ? true : false;
	CL_LoadMuzzleFlashPrimarySection(mflash, cfg_firstperson);
	CL_LoadMuzzleFlashSecondarySection(mflash2, cfg_firstperson);

	if (!has_inline_ads_up)
		cfg_firstperson->ads_up = cfg_firstperson->up;

	if (!has_inline_flash2_ads_up)
		cfg_firstperson->flash2_ads_up = cfg_firstperson->flash2_up;

	if (mflash_ads && JSON_GetMember(mflash_ads, "up"))
		cfg_firstperson->ads_up = JSON_GetFloat(JSON_GetMember(mflash_ads, "up"), cfg_firstperson->ads_up);

	if (mflash2_ads && JSON_GetMember(mflash2_ads, "up"))
		cfg_firstperson->flash2_ads_up = JSON_GetFloat(JSON_GetMember(mflash2_ads, "up"), cfg_firstperson->flash2_ads_up);

	mflash_thirdperson = JSON_GetMember(weapon_root, "muzzle_flash_thirdperson");
	mflash2_thirdperson = JSON_GetMember(weapon_root, "muzzle_flash2_thirdperson");

	thirdperson_root = JSON_GetMember(weapon_root, "thirdperson");
	if (thirdperson_root)
	{
		if (!mflash_thirdperson)
			mflash_thirdperson = JSON_GetMember(thirdperson_root, "muzzle_flash");

		if (!mflash2_thirdperson)
			mflash2_thirdperson = JSON_GetMember(thirdperson_root, "muzzle_flash2");
	}

	CL_LoadMuzzleFlashPrimarySection(mflash_thirdperson, cfg_thirdperson);
	CL_LoadMuzzleFlashSecondarySection(mflash2_thirdperson, cfg_thirdperson);

	Com_DPrintf("Muzzle flash: Loaded first-person config for weapon %s\n", weapon_name);
	if (mflash2)
	{
		Com_DPrintf("Muzzle flash: Loaded first-person muzzle_flash2 for weapon %s\n", weapon_name);
	}
	if (mflash_thirdperson || mflash2_thirdperson)
	{
		Com_DPrintf("Muzzle flash: Loaded third-person config for weapon %s\n", weapon_name);
	}
}

/*
 * Load muzzle flash config from default.json tuning file
 */
static void
CL_LoadMuzzleFlashConfig(void)
{
	char *buffer;
	int len;
	int open_len;
	fileHandle_t f;
	const char *resolved_path;
	char error[256];
	json_value_t *root, *weapons;
	int weapon_id;
	const char *weapon_name;

	/* Initialize all weapon configs so muzzle flashes still work without tuning/default.json */
	for (weapon_id = 0; weapon_id < MFLASH_CONFIG_COUNT; weapon_id++)
	{
		CL_SetFirstPersonMuzzleFlashDefaults(&weapon_mflash_configs_firstperson[weapon_id]);
		CL_SetThirdPersonMuzzleFlashDefaults(&weapon_mflash_configs_thirdperson[weapon_id]);
	}

	mflash_config_source[0] = '\0';

	open_len = FS_FOpenFileTrusted("tuning/default.json", &f, false);
	if (open_len > 0)
	{
		resolved_path = FS_GetFilenameForHandle(f);
		if (resolved_path && resolved_path[0])
		{
			Q_strlcpy(mflash_config_source, resolved_path, sizeof(mflash_config_source));
		}

		FS_FCloseFile(f);
	}

	/* Try to load from tuning directory */
	len = FS_LoadFileTrusted("tuning/default.json", (void **)&buffer);
	if (len <= 0 || !buffer)
	{
		Com_DPrintf("Muzzle flash: No tuning/default.json found, using defaults\n");
		return;
	}

	root = JSON_Parse(buffer, error, sizeof(error));
	FS_FreeFile(buffer);

	if (!root)
	{
		Com_Printf("Muzzle flash: JSON parse error: %s\n", error);
		return;
	}

	weapons = JSON_GetMember(root, "weapon_overrides");
	if (!weapons)
	{
		Com_DPrintf("Muzzle flash: No weapon_overrides section in tuning file\n");
		JSON_Free(root);
		return;
	}

	/* Load config for each weapon */
	for (weapon_id = 0; weapon_id < MFLASH_CONFIG_COUNT; weapon_id++)
	{
		weapon_name = CL_GetWeaponNameFromID(weapon_id);
		if (!weapon_name)
			continue;

		json_value_t *weapon_cfg = JSON_GetMember(weapons, weapon_name);
		if (weapon_cfg)
		{
			CL_LoadWeaponMuzzleFlashConfig(weapon_cfg, weapon_name, weapon_id);
		}
	}

	PP_LoadRecoilTuning(weapons);
	Com_DPrintf("Muzzle flash: Loaded per-weapon configs from tuning/default.json\n");
	if (mflash_config_source[0])
	{
		Com_Printf("Muzzle flash: loaded config from %s\n", mflash_config_source);
	}
	else
	{
		Com_Printf("Muzzle flash: loaded config from tuning/default.json\n");
	}
	JSON_Free(root);
}

/*
 * Get muzzle flash config for a weapon
 */
muzzle_flash_config_t *
CL_GetMuzzleFlashConfig(int weapon, qboolean thirdperson)
{
	if (weapon < 0 || weapon >= MFLASH_CONFIG_COUNT)
		return NULL;

	if (thirdperson)
		return &weapon_mflash_configs_thirdperson[weapon];

	return &weapon_mflash_configs_firstperson[weapon];
}

float
CL_GetADSMuzzleFlashSizeScale(void)
{
	float scale = 1.0f;

	if (cl_mflash_ads_size_scale)
	{
		scale = cl_mflash_ads_size_scale->value;
	}

	if (scale < 0.1f)
	{
		scale = 0.1f;
	}

	return scale;
}

/*
 * Initialize muzzle flash cvars and load from JSON
 */
void
CL_InitMuzzleFlashCvars(void)
{
	/* Register cvars with defaults first */
	cl_mflash_enabled = Cvar_Get("cl_mflash_enabled", "1", CVAR_ARCHIVE);
	cl_mflash_forward = Cvar_Get("cl_mflash_forward", "18", CVAR_ARCHIVE);
	cl_mflash_right = Cvar_Get("cl_mflash_right", "8", CVAR_ARCHIVE);
	cl_mflash_up = Cvar_Get("cl_mflash_up", "0", CVAR_ARCHIVE);
	cl_mflash_scale = Cvar_Get("cl_mflash_scale", "40", CVAR_ARCHIVE);
	cl_mflash_duration = Cvar_Get("cl_mflash_duration", "150", CVAR_ARCHIVE);
	cl_mflash_vel_scale = Cvar_Get("cl_mflash_vel_scale", "0.15", CVAR_ARCHIVE);
	cl_mflash_thirdperson_up = Cvar_Get("cl_mflash_thirdperson_up", "25", CVAR_ARCHIVE);
	cl_mflash_thirdperson_crouch_down = Cvar_Get("cl_mflash_thirdperson_crouch_down", "18", CVAR_ARCHIVE);
	cl_mflash_thirdperson_model_lag_comp = Cvar_Get("cl_mflash_thirdperson_model_lag_comp",
		MFLASH_THIRDPERSON_MODEL_LAG_COMP_DEFAULT, CVAR_ARCHIVE);
	cl_mflash_thirdperson_model_lag_max = Cvar_Get("cl_mflash_thirdperson_model_lag_max",
		MFLASH_THIRDPERSON_MODEL_LAG_MAX_DEFAULT, CVAR_ARCHIVE);
	cl_mflash_tune_mode = Cvar_Get("cl_mflash_tune_mode", "0", CVAR_ARCHIVE);
	cl_mflash_tune_cam_back = Cvar_Get("cl_mflash_tune_cam_back", "105", CVAR_ARCHIVE);
	cl_mflash_tune_cam_right = Cvar_Get("cl_mflash_tune_cam_right", "95", CVAR_ARCHIVE);
	cl_mflash_tune_cam_up = Cvar_Get("cl_mflash_tune_cam_up", "16", CVAR_ARCHIVE);
	cl_mflash_tune_target_up = Cvar_Get("cl_mflash_tune_target_up", "24", CVAR_ARCHIVE);
	cl_mflash_tune_lookat = Cvar_Get("cl_mflash_tune_lookat", "1", CVAR_ARCHIVE);
	cl_mflash_tune_show_viewmodel = Cvar_Get("cl_mflash_tune_show_viewmodel", "0", CVAR_ARCHIVE);
	cl_mflash_ads_size_scale = Cvar_Get("cl_mflash_ads_size_scale", "0.6", CVAR_ARCHIVE);

	/* Load from JSON tuning file (overrides defaults) */
	CL_LoadMuzzleFlashConfig();
}

static qboolean cl_muzzle_sound_suppressed;
static byte cl_smg_last_sound[MAX_CL_ENTNUM + 1];
static const char *const cl_smg_sounds[] = {
	"weapons/smg_fire_down2.wav", "weapons/smg_fire_down1.wav",
	"weapons/smg_fire.wav",
	"weapons/smg_fire_up1.wav", "weapons/smg_fire_up2.wav"
};

static void
CL_StartMuzzleSound(vec3_t origin, int entnum, int entchannel,
	struct sfx_s *sfx, float volume, float attenuation, float timeofs)
{
	if (!cl_muzzle_sound_suppressed)
	{
		S_StartSound(origin, entnum, entchannel, sfx, volume, attenuation, timeofs);
	}
}

static void
CL_StartSMGSound(int entnum, float volume, float timeofs)
{
	unsigned int previous, sound;

	if (cl_muzzle_sound_suppressed)
	{
		return;
	}

	/* Stored indexes start at one so zero represents a first shot. */
	previous = cl_smg_last_sound[entnum];
	sound = CL_EffectNoise(entnum, previous) % (ARRLEN(cl_smg_sounds) - (previous != 0));
	if (previous && sound >= previous - 1)
	{
		++sound;
	}
	cl_smg_last_sound[entnum] = sound + 1;
	S_StartSoundSpaced(NULL, entnum, CHAN_AUTO, S_RegisterSound(cl_smg_sounds[sound]),
		volume, ATTN_NORM, timeofs, 50);
}

void
CL_ParseMuzzleFlash(qboolean monster_flash, qboolean silent)
{
	qboolean saved_suppression = cl_muzzle_sound_suppressed;
	cl_muzzle_sound_suppressed = silent;
	if (monster_flash)
	{
		CL_AddMuzzleFlash2();
	}
	else
	{
		CL_AddMuzzleFlash();
	}
	cl_muzzle_sound_suppressed = saved_suppression;
}

void
CL_PlayMuzzleFlash(int i, int weapon)
{
	vec3_t fv, rv, uv;
	cdlight_t *dl;
	centity_t *pl;
	int silenced;
	float volume;
	char soundname[64];
	qboolean local_player;
	qboolean smg_double;
	qboolean tune_local_as_thirdperson;
	qboolean split_primary_scope;
	int saved_effect_only_slot;
	int saved_effect_exclude_slot;
	qboolean saved_force_unique_dlight_keys;

	silenced = weapon & MZ_SILENCED;
	weapon &= ~MZ_SILENCED;
	smg_double = weapon == MZ_SMG2;
	if (smg_double)
	{
		weapon = MZ_SMG;
	}
	local_player = (i == cl.playernum + 1);
	/* These player effects share the muzzle flash message with shots. */
	if (local_player && weapon != MZ_LOGIN && weapon != MZ_LOGOUT &&
		weapon != MZ_RESPAWN && weapon != MZ_ITEMRESPAWN)
	{
		pp_viewmodel_muzzle_seq++;
		pp_viewmodel_muzzle_rounds = smg_double ? 2 :
			(weapon >= MZ_CHAINGUN1 && weapon <= MZ_CHAINGUN3) ? weapon - MZ_CHAINGUN1 + 1 : 1;
	}
	tune_local_as_thirdperson = local_player && cl_mflash_tune_mode &&
		(cl_mflash_tune_mode->value > 0.0f);
	/* Each split-screen connection supplies this observer's muzzle events.
	 * A primary-stream third-person flash must not leak into the shooter's
	 * own viewport alongside its separate first-person flash. */
	split_primary_scope = (cl_effect_only_slot == 0) && (cl_effect_exclude_slot == 0) &&
		SS_IsSessionActive();
	saved_effect_only_slot = cl_effect_only_slot;
	saved_effect_exclude_slot = cl_effect_exclude_slot;
	saved_force_unique_dlight_keys = cl_effect_force_unique_dlight_keys;

	if (split_primary_scope)
	{
		CL_SetEffectScope(0, -1, true);
	}

	pl = CL_AllocEntity(i);
	if (!pl)
	{
		if (split_primary_scope)
		{
			cl_effect_only_slot = saved_effect_only_slot;
			cl_effect_exclude_slot = saved_effect_exclude_slot;
			cl_effect_force_unique_dlight_keys = saved_force_unique_dlight_keys;
		}

		return;
	}

	dl = CL_AllocDlight(i);
	VectorCopy(pl->current.origin, dl->origin);
	AngleVectors(pl->current.angles, fv, rv, uv);
	VectorMA(dl->origin, 18, fv, dl->origin);
	VectorMA(dl->origin, 16, rv, dl->origin);
	if (!local_player || tune_local_as_thirdperson)
	{
		vec3_t muzzle, forward, right, up;
		if (CL_GetThirdPersonMuzzle(i, weapon, muzzle, forward, right, up))
		{
			VectorCopy(muzzle, dl->origin);
		}
	}

	if (silenced)
	{
		dl->radius = 100.0f + (randk() & 31);
	}

	else
	{
		dl->radius = 200.0f + (randk() & 31);
	}

	dl->minlight = 32;
	dl->die = cl.time;

	if (silenced)
	{
		volume = 0.2f;
	}

	else
	{
		volume = 1;
	}

	switch (weapon)
	{
		case MZ_BLASTER:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			Com_sprintf(soundname, sizeof(soundname), "weapons/pistol%d.wav",
				(randk() % 4) + 1);
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound(soundname), volume, ATTN_NORM, 0);
			break;
		case MZ_BLUEHYPERBLASTER:
			dl->color[0] = 0;
			dl->color[1] = 0;
			dl->color[2] = 1;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/hyprbf1a.wav"), volume, ATTN_NORM, 0);
			break;
		case MZ_HYPERBLASTER:
			/* Flamethrower: orange/red muzzle flash */
			dl->color[0] = 1.0f;
			dl->color[1] = 0.5f;
			dl->color[2] = 0.1f;
			dl->radius = 150.0f + (randk() & 31);
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/hyprbf1a.wav"), volume, ATTN_NORM, 0);
			break;
		case MZ_MACHINEGUN:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			Com_sprintf(soundname, sizeof(soundname), "weapons/machgf%db.wav",
				(randk() % 5) + 1);
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON, S_RegisterSound(
						soundname), volume, ATTN_NORM, 0);
			break;
		case MZ_SMG:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartSMGSound(i, volume, 0);
			if (smg_double)
			{
				CL_StartSMGSound(i, volume, 0.05f);
			}
			break;
		case MZ_SHOTGUN:
		case MZ_THUNDERHEAD:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/shotgf1b.wav"), volume, ATTN_NORM, 0);
			if (weapon == MZ_SHOTGUN)
			{
				/* The pump WAV includes one tick of silence before frame 10. */
				CL_StartMuzzleSound(NULL, i, CHAN_AUTO,
					S_RegisterSound("weapons/pp_shotgun_pump.wav"), volume, ATTN_NORM, 0);
			}
			break;
		case MZ_SSHOTGUN:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/sshotf1b.wav"), volume, ATTN_NORM, 0);
			break;
		case MZ_CHAINGUN1:
			dl->radius = 200.0f + (randk() & 31);
			dl->color[0] = 1;
			dl->color[1] = 0.25;
			dl->color[2] = 0;
			Com_sprintf(soundname, sizeof(soundname), "weapons/m60%d.wav",
				(randk() % 5) + 1);
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON, S_RegisterSound(
						soundname), volume, ATTN_NORM, 0);
			break;
		case MZ_CHAINGUN2:
			dl->radius = 225.0f + (randk() & 31);
			dl->color[0] = 1;
			dl->color[1] = 0.5;
			dl->color[2] = 0;
			dl->die = cl.time + 0.1;  /* long delay */
			Com_sprintf(soundname, sizeof(soundname), "weapons/m60%d.wav",
				(randk() % 5) + 1);
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON, S_RegisterSound(
						soundname), volume, ATTN_NORM, 0);
			Com_sprintf(soundname, sizeof(soundname), "weapons/m60%d.wav",
				(randk() % 5) + 1);
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON, S_RegisterSound(
						soundname), volume, ATTN_NORM, 0.05);
			break;
		case MZ_CHAINGUN3:
			dl->radius = 250.0f + (randk() & 31);
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			dl->die = cl.time + 0.1;  /* long delay */
			Com_sprintf(soundname, sizeof(soundname), "weapons/m60%d.wav",
				(randk() % 5) + 1);
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON, S_RegisterSound(
						soundname), volume, ATTN_NORM, 0);
			Com_sprintf(soundname, sizeof(soundname), "weapons/m60%d.wav",
				(randk() % 5) + 1);
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON, S_RegisterSound(
						soundname), volume, ATTN_NORM, 0.033f);
			Com_sprintf(soundname, sizeof(soundname), "weapons/m60%d.wav",
				(randk() % 5) + 1);
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON, S_RegisterSound(
						soundname), volume, ATTN_NORM, 0.066f);
			break;
		case MZ_RAILGUN:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/railgf1a.wav"), volume, ATTN_NORM, 0);
			break;
		case MZ_ROCKET:
			dl->color[0] = 1;
			dl->color[1] = 0.5;
			dl->color[2] = 0.2;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/rocklf1a.wav"), volume, ATTN_NORM, 0);
			CL_StartMuzzleSound(NULL, i, CHAN_AUTO,
				S_RegisterSound("weapons/rocklr1b.wav"), volume, ATTN_NORM, 0.1f);
			break;
		case MZ_GRENADE:
			dl->color[0] = 1;
			dl->color[1] = 0.5;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/grenlf1a.wav"), volume, ATTN_NORM, 0);
			CL_StartMuzzleSound(NULL, i, CHAN_AUTO,
				S_RegisterSound("weapons/grenlr1b.wav"), volume, ATTN_NORM, 0.1f);
			break;
		case MZ_BFG:
			dl->color[0] = 1;
			dl->color[1] = 0.5;
			dl->color[2] = 0.2;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/bfg__f1y.wav"), volume, ATTN_NORM, 0);
			break;

		case MZ_LOGIN:
			dl->color[0] = 0;
			dl->color[1] = 1;
			dl->color[2] = 0;
			dl->die = cl.time + 1;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/grenlf1a.wav"), 1, ATTN_NORM, 0);
			CL_LogoutEffect(pl->current.origin, weapon);
			break;
		case MZ_LOGOUT:
			dl->color[0] = 1;
			dl->color[1] = 0;
			dl->color[2] = 0;
			dl->die = cl.time + 1;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/grenlf1a.wav"), 1, ATTN_NORM, 0);
			CL_LogoutEffect(pl->current.origin, weapon);
			break;
		case MZ_RESPAWN:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			dl->die = cl.time + 1.0;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/grenlf1a.wav"), 1, ATTN_NORM, 0);
			CL_LogoutEffect(pl->current.origin, weapon);
			break;
		case MZ_PHALANX:
			dl->color[0] = 1;
			dl->color[1] = 0.5;
			dl->color[2] = 0.5;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/plasshot.wav"), volume, ATTN_NORM, 0);
			break;
		case MZ_IONRIPPER:
			dl->color[0] = 1;
			dl->color[1] = 0.5;
			dl->color[2] = 0.5;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/rippfire.wav"), volume, ATTN_NORM, 0);
			break;
		case MZ_ETF_RIFLE:
			dl->color[0] = 0.9f;
			dl->color[1] = 0.7f;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/nail1.wav"), volume, ATTN_NORM, 0);
			break;
		case MZ_SHOTGUN2:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/shotg2.wav"), volume, ATTN_NORM, 0);
			break;
		case MZ_HEATBEAM:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			dl->die = cl.time + 100;
			break;
		case MZ_BLASTER2:
			dl->color[0] = 0;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/blastf1a.wav"), volume, ATTN_NORM, 0);
			break;
		case MZ_TRACKER:
			/* negative flashes handled the same in gl/soft until CL_AddDLights */
			dl->color[0] = -1;
			dl->color[1] = -1;
			dl->color[2] = -1;
			CL_StartMuzzleSound(NULL, i, CHAN_WEAPON,
				S_RegisterSound("weapons/disint2.wav"), volume, ATTN_NORM, 0);
			break;
		case MZ_NUKE1:
			dl->color[0] = 1;
			dl->color[1] = 0;
			dl->color[2] = 0;
			dl->die = cl.time + 100;
			break;
		case MZ_NUKE2:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			dl->die = cl.time + 100;
			break;
		case MZ_NUKE4:
			dl->color[0] = 0;
			dl->color[1] = 0;
			dl->color[2] = 1;
			dl->die = cl.time + 100;
			break;
		case MZ_NUKE8:
			dl->color[0] = 0;
			dl->color[1] = 1;
			dl->color[2] = 1;
			dl->die = cl.time + 100;
			break;
	}

	/* Keep automatic-fire lights local to the muzzle in handheld four-player mode. */
	if ((weapon == MZ_MACHINEGUN || weapon == MZ_SMG ||
		weapon == MZ_CHAINGUN1 || weapon == MZ_CHAINGUN2 || weapon == MZ_CHAINGUN3) &&
		CL_UseCompactWeaponEffects())
	{
		dl->radius *= 0.5f;
		if (!local_player && cl.frame.valid && cl_effect_only_slot > 0)
		{
			/* This muzzle event is scoped to the observer whose frame is active.
			 * Fade the world light at range; the shooter still has a visible sprite. */
			vec3_t offset;
			for (int axis = 0; axis < 3; ++axis)
			{
				offset[axis] = dl->origin[axis] -
					(cl.frame.playerstate.pmove.origin[axis] * 0.125f + cl.frame.playerstate.viewoffset[axis]);
			}
			float strength = (512.0f - VectorLength(offset)) / 256.0f;
			dl->radius *= Q_clamp(strength, 0.0f, 1.0f);
		}
	}

	/* Spawn muzzle flash sprite for applicable weapons */
	if (weapon == MZ_MACHINEGUN || weapon == MZ_SMG || weapon == MZ_CHAINGUN1 ||
		weapon == MZ_CHAINGUN2 || weapon == MZ_CHAINGUN3 ||
		weapon == MZ_SHOTGUN || weapon == MZ_SSHOTGUN || weapon == MZ_THUNDERHEAD ||
		weapon == MZ_BLASTER || weapon == MZ_HYPERBLASTER || weapon == MZ_RAILGUN ||
		weapon == MZ_ETF_RIFLE || weapon == MZ_SHOTGUN2 ||
		weapon == MZ_ROCKET || weapon == MZ_GRENADE || weapon == MZ_BFG)
	{
		vec3_t mflash_origin, mflash_fv, mflash_rv, mflash_uv;
		vec3_t mflash_velocity;
		const float vel_scale = 1.0f / 8.0f;  /* pmove velocity is 12.3 fixed point */
		qboolean ads_active = false;

		/* For local player, use actual view position (accounts for crouch, view bob, etc) */
		if (local_player && !tune_local_as_thirdperson)
		{
			muzzle_flash_config_t *cfg;
			float ads_center_right = 8.0f;
			const float ads_down = 0.0f;

			vec3_t mflash_angles;

			VectorCopy(cl.refdef.vieworg, mflash_origin);
			/* a climber's gun points at the free crosshair, not the camera */
			PP_LadderAimAim(CL_ViewLadderAim(cl_effect_only_slot - 1),
				cl.refdef.viewangles, mflash_angles);
			AngleVectors(mflash_angles, mflash_fv, mflash_rv, mflash_uv);
			mflash_velocity[0] = (float)cl.frame.playerstate.pmove.velocity[0] * vel_scale;
			mflash_velocity[1] = (float)cl.frame.playerstate.pmove.velocity[1] * vel_scale;
			mflash_velocity[2] = (float)cl.frame.playerstate.pmove.velocity[2] * vel_scale;

			ads_active = CL_IsADSActive();
			if (ads_active && !CL_UsesModelADS(&cl.frame.playerstate))
			{
				cfg = CL_GetMuzzleFlashConfig(weapon, false);
				if (cfg)
				{
					ads_center_right = cfg->right;
				}

				/* Re-anchor first-person muzzle flash to centered ADS weapon overlay and lower it. */
				VectorMA(mflash_origin, -ads_center_right, mflash_rv, mflash_origin);
				VectorMA(mflash_origin, -ads_down, mflash_uv, mflash_origin);
			}
		}
		else
		{
			/* For other players, use entity origin and angles */
			float lerpfrac = Q_clamp(cl.lerpfrac, 0.0f, 1.0f);
			float crouch_blend = 0.0f;
			qboolean was_crouched;
			qboolean is_crouched;
			vec3_t ent_angles;

			if (local_player)
			{
				frame_t *oldframe = &cl.frames[(cl.frame.serverframe - 1) & UPDATE_MASK];
				player_state_t *ops = &oldframe->playerstate;

				if ((oldframe->serverframe != cl.frame.serverframe - 1) || !oldframe->valid)
				{
					ops = &cl.frame.playerstate;
				}

				was_crouched = (ops->pmove.pm_flags & PMF_DUCKED) != 0;
				is_crouched = (cl.frame.playerstate.pmove.pm_flags & PMF_DUCKED) != 0;
			}
			else
			{
				was_crouched = CL_IsPlayerCrouchFrame(pl->prev.frame);
				is_crouched = CL_IsPlayerCrouchFrame(pl->current.frame);
			}

			if (was_crouched && is_crouched)
			{
				crouch_blend = 1.0f;
			}
			else if (was_crouched)
			{
				crouch_blend = 1.0f - lerpfrac;
			}
			else if (is_crouched)
			{
				crouch_blend = lerpfrac;
			}

			mflash_origin[0] = pl->prev.origin[0] + lerpfrac * (pl->current.origin[0] - pl->prev.origin[0]);
			mflash_origin[1] = pl->prev.origin[1] + lerpfrac * (pl->current.origin[1] - pl->prev.origin[1]);
			mflash_origin[2] = pl->prev.origin[2] + lerpfrac * (pl->current.origin[2] - pl->prev.origin[2]);

			ent_angles[0] = LerpAngle(pl->prev.angles[0], pl->current.angles[0], lerpfrac);
			ent_angles[1] = LerpAngle(pl->prev.angles[1], pl->current.angles[1], lerpfrac);
			ent_angles[2] = LerpAngle(pl->prev.angles[2], pl->current.angles[2], lerpfrac);
			/* MD2 rendering rotates local roll with the opposite sign.
			 * Legacy tuning for unsupported player models is model-local,
			 * including its height correction, rather than world-up. */
			ent_angles[ROLL] = -ent_angles[ROLL];
			AngleVectors(ent_angles, mflash_fv, mflash_rv, mflash_uv);
			VectorMA(mflash_origin, cl_mflash_thirdperson_up->value -
				cl_mflash_thirdperson_crouch_down->value * crouch_blend,
				mflash_uv, mflash_origin);

			/* Estimate velocity from entity position delta */
			VectorSubtract(pl->current.origin, pl->prev.origin, mflash_velocity);
			VectorScale(mflash_velocity, 10.0f, mflash_velocity);
		}

		CL_SpawnMuzzleFlashSprite(mflash_origin, mflash_fv, mflash_rv, mflash_uv,
			mflash_velocity, weapon, (!local_player || tune_local_as_thirdperson), ads_active, i);
	}

	if (split_primary_scope)
	{
		cl_effect_only_slot = saved_effect_only_slot;
		cl_effect_exclude_slot = saved_effect_exclude_slot;
		cl_effect_force_unique_dlight_keys = saved_force_unique_dlight_keys;
	}
}

void
CL_AddMuzzleFlash(void)
{
	int i, weapon;

	i = MSG_ReadShort(&net_message);

	if ((i < 1) || (i > MAX_CL_ENTNUM))
	{
		Com_Error(ERR_DROP, "%s: bad entity %d > %d\n",
			__func__, i, MAX_CL_ENTNUM);
	}

	weapon = MSG_ReadByte(&net_message);

	/* A shot already shown at the trigger press is not shown twice. */
	weapon = CL_FirePredict_Confirm(i, weapon);
	if (weapon >= 0)
	{
		CL_PlayMuzzleFlash(i, weapon);
	}
}

void
CL_AddMuzzleFlash2(void)
{
	int entnum;
	centity_t *ent;
	vec3_t origin;
	unsigned flash_number;
	cdlight_t *dl;
	vec3_t forward, right;
	char soundname[64];
	int saved_effect_only_slot;
	int saved_effect_exclude_slot;
	qboolean saved_force_unique_dlight_keys;

	entnum = MSG_ReadShort(&net_message);

	if (entnum == cl.playernum + 1)
	{
		pp_viewmodel_muzzle_seq++;
		pp_viewmodel_muzzle_rounds = 1;
	}

	if ((entnum < 1) || (entnum > MAX_CL_ENTNUM))
	{
		Com_Error(ERR_DROP, "%s: bad entity %d > %d\n",
			__func__, entnum, MAX_CL_ENTNUM);
	}

	flash_number = MSG_ReadByte(&net_message);

	if (flash_number > MZ2_HELICOPTER_ROCKET_R)
	{
		Com_DPrintf("%s: bad offset\n", __func__);
		return;
	}

	ent = CL_AllocEntity(entnum);
	if (!ent)
	{
		return;
	}

	/* Secondary observers parse their own copy with an explicit scope. The
	 * ordinary client parser supplies the primary observer's copy. */
	saved_effect_only_slot = cl_effect_only_slot;
	saved_effect_exclude_slot = cl_effect_exclude_slot;
	saved_force_unique_dlight_keys = cl_effect_force_unique_dlight_keys;
	if (!cl_effect_only_slot && !cl_effect_exclude_slot && SS_IsSessionActive())
	{
		CL_SetEffectScope(0, -1, true);
	}

	/* locate the origin */
	AngleVectors(ent->current.angles, forward, right, NULL);
	origin[0] = ent->current.origin[0] + forward[0] *
				monster_flash_offset[flash_number][0] + right[0] *
				monster_flash_offset[flash_number][1];
	origin[1] = ent->current.origin[1] + forward[1] *
				monster_flash_offset[flash_number][0] + right[1] *
				monster_flash_offset[flash_number][1];
	origin[2] = ent->current.origin[2] + forward[2] *
				monster_flash_offset[flash_number][0] + right[2] *
				monster_flash_offset[flash_number][1] +
				monster_flash_offset[flash_number][2];
	if (flash_number >= MZ2_HELICOPTER_MACHINEGUN_L)
	{
		vec3_t up;
		/* The gunship banks in flight: its gun/pod height follows body up. */
		AngleVectors(ent->current.angles, NULL, NULL, up);
		VectorMA(origin, monster_flash_offset[flash_number][2], up, origin);
		origin[2] -= monster_flash_offset[flash_number][2];
	}

	dl = CL_AllocDlight(entnum);
	VectorCopy(origin, dl->origin);
	dl->radius = 200.0f + (randk() & 31);
	dl->minlight = 32;
	dl->die = cl.time;

	switch (flash_number)
	{
		case MZ2_INFANTRY_MACHINEGUN_1:
		case MZ2_INFANTRY_MACHINEGUN_2:
		case MZ2_INFANTRY_MACHINEGUN_3:
		case MZ2_INFANTRY_MACHINEGUN_4:
		case MZ2_INFANTRY_MACHINEGUN_5:
		case MZ2_INFANTRY_MACHINEGUN_6:
		case MZ2_INFANTRY_MACHINEGUN_7:
		case MZ2_INFANTRY_MACHINEGUN_8:
		case MZ2_INFANTRY_MACHINEGUN_9:
		case MZ2_INFANTRY_MACHINEGUN_10:
		case MZ2_INFANTRY_MACHINEGUN_11:
		case MZ2_INFANTRY_MACHINEGUN_12:
		case MZ2_INFANTRY_MACHINEGUN_13:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_ParticleEffect(origin, vec3_origin, PP_SMOKE_GRAY, 40);
			CL_SmokeAndFlash(origin);
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("infantry/infatck1.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_SOLDIER_ROCKET:
			dl->color[0] = 1;
			dl->color[1] = 0.5f;
			dl->color[2] = 0.2f;
			CL_SmokeAndFlash(origin);
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("soldier/player/rocklf1a.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_HELICOPTER_ROCKET_L:
		case MZ2_HELICOPTER_ROCKET_R:
			dl->color[0] = 1;
			dl->color[1] = 0.5f;
			dl->color[2] = 0.2f;
			CL_SmokeAndFlash(origin);
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("weapons/rocklf1a.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_SOLDIER_HEAVY:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_SmokeAndFlash(origin);
			Com_sprintf(soundname, sizeof(soundname), "soldier/player/m60%i.wav", 1 + randk() % 5);
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound(soundname), 1, ATTN_NORM, 0);
			break;

		case MZ2_SOLDIER_MACHINEGUN_1:
		case MZ2_SOLDIER_MACHINEGUN_2:
		case MZ2_SOLDIER_MACHINEGUN_3:
		case MZ2_SOLDIER_MACHINEGUN_4:
		case MZ2_SOLDIER_MACHINEGUN_5:
		case MZ2_SOLDIER_MACHINEGUN_6:
		case MZ2_SOLDIER_MACHINEGUN_7:
		case MZ2_SOLDIER_MACHINEGUN_8:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_ParticleEffect(origin, vec3_origin, PP_SMOKE_GRAY, 40);
			CL_SmokeAndFlash(origin);
			Com_sprintf(soundname, sizeof(soundname), "soldier/player/machgf%ib.wav", 1 + randk() % 5);
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound(soundname), 1, ATTN_NORM, 0);
			break;

		case MZ2_GUNNER_MACHINEGUN_1:
		case MZ2_GUNNER_MACHINEGUN_2:
		case MZ2_GUNNER_MACHINEGUN_3:
		case MZ2_GUNNER_MACHINEGUN_4:
		case MZ2_GUNNER_MACHINEGUN_5:
		case MZ2_GUNNER_MACHINEGUN_6:
		case MZ2_GUNNER_MACHINEGUN_7:
		case MZ2_GUNNER_MACHINEGUN_8:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_ParticleEffect(origin, vec3_origin, PP_SMOKE_GRAY, 40);
			CL_SmokeAndFlash(origin);
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("gunner/gunatck2.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_ACTOR_MACHINEGUN_1:
		case MZ2_SUPERTANK_MACHINEGUN_1:
		case MZ2_SUPERTANK_MACHINEGUN_2:
		case MZ2_SUPERTANK_MACHINEGUN_3:
		case MZ2_SUPERTANK_MACHINEGUN_4:
		case MZ2_SUPERTANK_MACHINEGUN_5:
		case MZ2_SUPERTANK_MACHINEGUN_6:
		case MZ2_TURRET_MACHINEGUN:
		case MZ2_HELICOPTER_MACHINEGUN_L:
		case MZ2_HELICOPTER_MACHINEGUN_R:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;

			CL_ParticleEffect(origin, vec3_origin, PP_SMOKE_GRAY, 40);
			CL_SmokeAndFlash(origin);
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound(flash_number >= MZ2_HELICOPTER_MACHINEGUN_L ?
					"weapons/machgf1b.wav" : "infantry/infatck1.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_BOSS2_MACHINEGUN_L1:
		case MZ2_BOSS2_MACHINEGUN_L2:
		case MZ2_BOSS2_MACHINEGUN_L3:
		case MZ2_BOSS2_MACHINEGUN_L4:
		case MZ2_BOSS2_MACHINEGUN_L5:
		case MZ2_CARRIER_MACHINEGUN_L1:
		case MZ2_CARRIER_MACHINEGUN_L2:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;

			CL_ParticleEffect(origin, vec3_origin, PP_SMOKE_GRAY, 40);
			CL_SmokeAndFlash(origin);
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("infantry/infatck1.wav"), 1, ATTN_NONE, 0);
			break;

		case MZ2_SOLDIER_BLASTER_1:
		case MZ2_SOLDIER_BLASTER_2:
		case MZ2_SOLDIER_BLASTER_3:
		case MZ2_SOLDIER_BLASTER_4:
		case MZ2_SOLDIER_BLASTER_5:
		case MZ2_SOLDIER_BLASTER_6:
		case MZ2_SOLDIER_BLASTER_7:
		case MZ2_SOLDIER_BLASTER_8:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			/* These soldiers use pistols, despite the legacy blaster event ID. */
			CL_SmokeAndFlash(origin);
			Com_sprintf(soundname, sizeof(soundname), "soldier/player/pistol%i.wav", 1 + randk() % 4);
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound(soundname), 1, ATTN_NORM, 0);
			break;

		case MZ2_TURRET_BLASTER:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("soldier/solatck2.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_FLYER_BLASTER_1:
		case MZ2_FLYER_BLASTER_2:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("flyer/flyatck3.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_MEDIC_BLASTER_1:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("medic/medatck1.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_HOVER_BLASTER_1:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("hover/hovatck1.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_FLOAT_BLASTER_1:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("floater/fltatck1.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_SOLDIER_SHOTGUN_1:
		case MZ2_SOLDIER_SHOTGUN_2:
		case MZ2_SOLDIER_SHOTGUN_3:
		case MZ2_SOLDIER_SHOTGUN_4:
		case MZ2_SOLDIER_SHOTGUN_5:
		case MZ2_SOLDIER_SHOTGUN_6:
		case MZ2_SOLDIER_SHOTGUN_7:
		case MZ2_SOLDIER_SHOTGUN_8:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_SmokeAndFlash(origin);
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("soldier/player/shotgf1b.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_TANK_BLASTER_1:
		case MZ2_TANK_BLASTER_2:
		case MZ2_TANK_BLASTER_3:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("tank/tnkatck3.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_TANK_MACHINEGUN_1:
		case MZ2_TANK_MACHINEGUN_2:
		case MZ2_TANK_MACHINEGUN_3:
		case MZ2_TANK_MACHINEGUN_4:
		case MZ2_TANK_MACHINEGUN_5:
		case MZ2_TANK_MACHINEGUN_6:
		case MZ2_TANK_MACHINEGUN_7:
		case MZ2_TANK_MACHINEGUN_8:
		case MZ2_TANK_MACHINEGUN_9:
		case MZ2_TANK_MACHINEGUN_10:
		case MZ2_TANK_MACHINEGUN_11:
		case MZ2_TANK_MACHINEGUN_12:
		case MZ2_TANK_MACHINEGUN_13:
		case MZ2_TANK_MACHINEGUN_14:
		case MZ2_TANK_MACHINEGUN_15:
		case MZ2_TANK_MACHINEGUN_16:
		case MZ2_TANK_MACHINEGUN_17:
		case MZ2_TANK_MACHINEGUN_18:
		case MZ2_TANK_MACHINEGUN_19:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_ParticleEffect(origin, vec3_origin, PP_SMOKE_GRAY, 40);
			CL_SmokeAndFlash(origin);
			Com_sprintf(soundname, sizeof(soundname), "tank/tnkatk2%c.wav",
				'a' + (char)(randk() % 5));
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound(soundname), 1, ATTN_NORM, 0);
			break;

		case MZ2_CHICK_ROCKET_1:
		case MZ2_TURRET_ROCKET:
			dl->color[0] = 1;
			dl->color[1] = 0.5f;
			dl->color[2] = 0.2f;
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("chick/chkatck2.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_TANK_ROCKET_1:
		case MZ2_TANK_ROCKET_2:
		case MZ2_TANK_ROCKET_3:
			dl->color[0] = 1;
			dl->color[1] = 0.5f;
			dl->color[2] = 0.2f;
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("tank/tnkatck1.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_SUPERTANK_ROCKET_1:
		case MZ2_SUPERTANK_ROCKET_2:
		case MZ2_SUPERTANK_ROCKET_3:
		case MZ2_BOSS2_ROCKET_1:
		case MZ2_BOSS2_ROCKET_2:
		case MZ2_BOSS2_ROCKET_3:
		case MZ2_BOSS2_ROCKET_4:
		case MZ2_CARRIER_ROCKET_1:
			dl->color[0] = 1;
			dl->color[1] = 0.5f;
			dl->color[2] = 0.2f;
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("tank/rocket.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_GUNNER_GRENADE_1:
		case MZ2_GUNNER_GRENADE_2:
		case MZ2_GUNNER_GRENADE_3:
		case MZ2_GUNNER_GRENADE_4:
			dl->color[0] = 1;
			dl->color[1] = 0.5;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("gunner/gunatck3.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_GLADIATOR_RAILGUN_1:
		case MZ2_CARRIER_RAILGUN:
		case MZ2_WIDOW_RAIL:
			dl->color[0] = 0.5;
			dl->color[1] = 0.5;
			dl->color[2] = 1.0;
			break;

		case MZ2_MAKRON_BFG:
			dl->color[0] = 0.5;
			dl->color[1] = 1;
			dl->color[2] = 0.5;
			break;

		case MZ2_MAKRON_BLASTER_1:
		case MZ2_MAKRON_BLASTER_2:
		case MZ2_MAKRON_BLASTER_3:
		case MZ2_MAKRON_BLASTER_4:
		case MZ2_MAKRON_BLASTER_5:
		case MZ2_MAKRON_BLASTER_6:
		case MZ2_MAKRON_BLASTER_7:
		case MZ2_MAKRON_BLASTER_8:
		case MZ2_MAKRON_BLASTER_9:
		case MZ2_MAKRON_BLASTER_10:
		case MZ2_MAKRON_BLASTER_11:
		case MZ2_MAKRON_BLASTER_12:
		case MZ2_MAKRON_BLASTER_13:
		case MZ2_MAKRON_BLASTER_14:
		case MZ2_MAKRON_BLASTER_15:
		case MZ2_MAKRON_BLASTER_16:
		case MZ2_MAKRON_BLASTER_17:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("makron/blaster.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_JORG_MACHINEGUN_L1:
		case MZ2_JORG_MACHINEGUN_L2:
		case MZ2_JORG_MACHINEGUN_L3:
		case MZ2_JORG_MACHINEGUN_L4:
		case MZ2_JORG_MACHINEGUN_L5:
		case MZ2_JORG_MACHINEGUN_L6:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_ParticleEffect(origin, vec3_origin, PP_SMOKE_GRAY, 40);
			CL_SmokeAndFlash(origin);
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("boss3/xfire.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_JORG_MACHINEGUN_R1:
		case MZ2_JORG_MACHINEGUN_R2:
		case MZ2_JORG_MACHINEGUN_R3:
		case MZ2_JORG_MACHINEGUN_R4:
		case MZ2_JORG_MACHINEGUN_R5:
		case MZ2_JORG_MACHINEGUN_R6:
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_ParticleEffect(origin, vec3_origin, PP_SMOKE_GRAY, 40);
			CL_SmokeAndFlash(origin);
			break;

		case MZ2_JORG_BFG_1:
			dl->color[0] = 0.5;
			dl->color[1] = 1;
			dl->color[2] = 0.5;
			break;

		case MZ2_BOSS2_MACHINEGUN_R1:
		case MZ2_BOSS2_MACHINEGUN_R2:
		case MZ2_BOSS2_MACHINEGUN_R3:
		case MZ2_BOSS2_MACHINEGUN_R4:
		case MZ2_BOSS2_MACHINEGUN_R5:
		case MZ2_CARRIER_MACHINEGUN_R1:
		case MZ2_CARRIER_MACHINEGUN_R2:

			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;

			CL_ParticleEffect(origin, vec3_origin, PP_SMOKE_GRAY, 40);
			CL_SmokeAndFlash(origin);
			break;

		case MZ2_STALKER_BLASTER:
		case MZ2_DAEDALUS_BLASTER:
		case MZ2_MEDIC_BLASTER_2:
		case MZ2_WIDOW_BLASTER:
		case MZ2_WIDOW_BLASTER_SWEEP1:
		case MZ2_WIDOW_BLASTER_SWEEP2:
		case MZ2_WIDOW_BLASTER_SWEEP3:
		case MZ2_WIDOW_BLASTER_SWEEP4:
		case MZ2_WIDOW_BLASTER_SWEEP5:
		case MZ2_WIDOW_BLASTER_SWEEP6:
		case MZ2_WIDOW_BLASTER_SWEEP7:
		case MZ2_WIDOW_BLASTER_SWEEP8:
		case MZ2_WIDOW_BLASTER_SWEEP9:
		case MZ2_WIDOW_BLASTER_100:
		case MZ2_WIDOW_BLASTER_90:
		case MZ2_WIDOW_BLASTER_80:
		case MZ2_WIDOW_BLASTER_70:
		case MZ2_WIDOW_BLASTER_60:
		case MZ2_WIDOW_BLASTER_50:
		case MZ2_WIDOW_BLASTER_40:
		case MZ2_WIDOW_BLASTER_30:
		case MZ2_WIDOW_BLASTER_20:
		case MZ2_WIDOW_BLASTER_10:
		case MZ2_WIDOW_BLASTER_0:
		case MZ2_WIDOW_BLASTER_10L:
		case MZ2_WIDOW_BLASTER_20L:
		case MZ2_WIDOW_BLASTER_30L:
		case MZ2_WIDOW_BLASTER_40L:
		case MZ2_WIDOW_BLASTER_50L:
		case MZ2_WIDOW_BLASTER_60L:
		case MZ2_WIDOW_BLASTER_70L:
		case MZ2_WIDOW_RUN_1:
		case MZ2_WIDOW_RUN_2:
		case MZ2_WIDOW_RUN_3:
		case MZ2_WIDOW_RUN_4:
		case MZ2_WIDOW_RUN_5:
		case MZ2_WIDOW_RUN_6:
		case MZ2_WIDOW_RUN_7:
		case MZ2_WIDOW_RUN_8:
			dl->color[0] = 0;
			dl->color[1] = 1;
			dl->color[2] = 0;
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("tank/tnkatck3.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_WIDOW_DISRUPTOR:
			dl->color[0] = -1;
			dl->color[1] = -1;
			dl->color[2] = -1;
			CL_StartMuzzleSound(NULL, entnum, CHAN_WEAPON,
				S_RegisterSound("weapons/disint2.wav"), 1, ATTN_NORM, 0);
			break;

		case MZ2_WIDOW_PLASMABEAM:
		case MZ2_WIDOW2_BEAMER_1:
		case MZ2_WIDOW2_BEAMER_2:
		case MZ2_WIDOW2_BEAMER_3:
		case MZ2_WIDOW2_BEAMER_4:
		case MZ2_WIDOW2_BEAMER_5:
		case MZ2_WIDOW2_BEAM_SWEEP_1:
		case MZ2_WIDOW2_BEAM_SWEEP_2:
		case MZ2_WIDOW2_BEAM_SWEEP_3:
		case MZ2_WIDOW2_BEAM_SWEEP_4:
		case MZ2_WIDOW2_BEAM_SWEEP_5:
		case MZ2_WIDOW2_BEAM_SWEEP_6:
		case MZ2_WIDOW2_BEAM_SWEEP_7:
		case MZ2_WIDOW2_BEAM_SWEEP_8:
		case MZ2_WIDOW2_BEAM_SWEEP_9:
		case MZ2_WIDOW2_BEAM_SWEEP_10:
		case MZ2_WIDOW2_BEAM_SWEEP_11:
			dl->radius = 300.0f + (randk() & 100);
			dl->color[0] = 1;
			dl->color[1] = 1;
			dl->color[2] = 0;
			dl->die = cl.time + 200;
			break;
	}

	cl_effect_only_slot = saved_effect_only_slot;
	cl_effect_exclude_slot = saved_effect_exclude_slot;
	cl_effect_force_unique_dlight_keys = saved_force_unique_dlight_keys;
}

void
CL_TeleporterParticles(entity_state_t *ent)
{
	int i, j;
	cparticle_t *p;
	float time;

	time = (float)cl.time;

	for (i = 0; i < 8; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = 0xdb;

		for (j = 0; j < 2; j++)
		{
			p->org[j] = ent->origin[j] - 16 + (randk() & 31);
			p->vel[j] = crandk() * 14;
		}

		p->org[2] = ent->origin[2] - 8 + (randk() & 7);
		p->vel[2] = 80 + (randk() & 7);

		p->accel[0] = p->accel[1] = 0;
		p->accel[2] = -PARTICLE_GRAVITY;
		p->alpha = 1.0;

		p->alphavel = -0.5;
	}
}

void
CL_LogoutEffect(vec3_t org, int type)
{
	int i, j;
	cparticle_t *p;
	float time;

	time = (float)cl.time;

	for (i = 0; i < 500; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;

		if (type == MZ_LOGIN)
		{
			p->color = 0xd0 + (randk() & 7);
		}

		else if (type == MZ_LOGOUT)
		{
			p->color = 0x40 + (randk() & 7);
		}

		else
		{
			p->color = 0xe0 + (randk() & 7);
		}

		p->org[0] = org[0] - 16 + frandk() * 32;
		p->org[1] = org[1] - 16 + frandk() * 32;
		p->org[2] = org[2] - 24 + frandk() * 56;

		for (j = 0; j < 3; j++)
		{
			p->vel[j] = crandk() * 20;
		}

		p->accel[0] = p->accel[1] = 0;
		p->accel[2] = -PARTICLE_GRAVITY;
		p->alpha = 1.0;

		p->alphavel = -1.0 / (1.0 + frandk() * 0.3);
	}
}

void
CL_ItemRespawnParticles(vec3_t org)
{
	int i, j;
	cparticle_t *p;
	float time;

	time = (float)cl.time;

	for (i = 0; i < 64; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = 0xd4 + (randk() & 3);
		p->org[0] = org[0] + crandk() * 8;
		p->org[1] = org[1] + crandk() * 8;
		p->org[2] = org[2] + crandk() * 8;

		for (j = 0; j < 3; j++)
		{
			p->vel[j] = crandk() * 8;
		}

		p->accel[0] = p->accel[1] = 0;
		p->accel[2] = -PARTICLE_GRAVITY * 0.2;
		p->alpha = 1.0;

		p->alphavel = -1.0f / (1.0f + frandk() * 0.3f);
	}
}

void
CL_ExplosionParticles(vec3_t org)
{
	int i, j;
	cparticle_t *p;
	float time;

	time = (float)cl.time;

	for (i = 0; i < 256; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = 0xe0 + (randk() & 7);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = org[j] + ((randk() % 32) - 16);
			p->vel[j] = (randk() % 384) - 192;
		}

		p->accel[0] = p->accel[1] = 0;
		p->accel[2] = -PARTICLE_GRAVITY;
		p->alpha = 1.0;

		p->alphavel = -0.8f / (0.5f + frandk() * 0.3f);
	}
}

/*
 * Grey smoke particles that linger after explosions
 */
void
CL_SmokeParticles(vec3_t org, int count)
{
	int i, j;
	cparticle_t *p;
	float time;

	time = (float)cl.time;

	for (i = 0; i < count; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = PP_SMOKE_GRAY + (randk() & 7);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = org[j] + ((randk() % 48) - 24);
			p->vel[j] = (randk() % 60) - 30;
		}

		/* Smoke rises slowly */
		p->vel[2] = 20 + (randk() % 40);

		p->accel[0] = p->accel[1] = 0;
		p->accel[2] = 5;  /* slight upward drift */
		p->alpha = 0.7f + frandk() * 0.3f;

		/* Smoke fades slowly over ~3 seconds */
		p->alphavel = -0.25f / (1.5f + frandk() * 1.5f);
	}
}

void
CL_BigTeleportParticles(vec3_t org)
{
	int i;
	cparticle_t *p;
	float time;

	time = (float)cl.time;
	float angle, dist;
	static int colortable[4] = {2 * 8, 13 * 8, 21 * 8, 18 * 8};

	for (i = 0; i < 4096; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = colortable[randk() & 3];

		angle = M_PI * 2 * (randk() & 1023) / 1023.0f;
		dist = (float)(randk() & 31);
		p->org[0] = org[0] + (float)cos(angle) * dist;
		p->vel[0] = (float)cos(angle) * (70 + (randk() & 63));
		p->accel[0] = -(float)cos(angle) * 100;

		p->org[1] = org[1] + (float)sin(angle) * dist;
		p->vel[1] = (float)sin(angle) * (70 + (randk() & 63));
		p->accel[1] = -(float)sin(angle) * 100;

		p->org[2] = org[2] + 8 + (randk() % 90);
		p->vel[2] = -100 + (randk() & 31);
		p->accel[2] = PARTICLE_GRAVITY * 4;
		p->alpha = 1.0;

		p->alphavel = -0.3f / (0.5f + frandk() * 0.3f);
	}
}

/*
 *  Wall impact puffs
 */
void
CL_BlasterParticles(vec3_t org, vec3_t dir)
{
	int i, j;
	cparticle_t *p;
	float d;
	int count;
	float time;

	time = (float)cl.time;

	count = 40;

	for (i = 0; i < count; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = 0xe0 + (randk() & 7);
		d = randk() & 15;

		for (j = 0; j < 3; j++)
		{
			p->org[j] = org[j] + ((randk() & 7) - 4) + d * dir[j];
			p->vel[j] = dir[j] * 30 + crandk() * 40;
		}

		p->accel[0] = p->accel[1] = 0;
		p->accel[2] = -PARTICLE_GRAVITY;
		p->alpha = 1.0;

		p->alphavel = -1.0f / (0.5f + frandk() * 0.3f);
	}
}

void
CL_BlasterTrail(vec3_t start, vec3_t end)
{
	vec3_t move;
	vec3_t vec;
	int len;
	int j;
	cparticle_t *p;
	int dec;
	float time;

	time = (float)cl.time;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = (int)VectorNormalize(vec);

	dec = 5;
	VectorScale(vec, 5, vec);

	while (len > 0)
	{
		len -= dec;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;

		p->alpha = 1.0;
		p->alphavel = -1.0f / (0.3f + frandk() * 0.2f);
		p->color = 0xe0;

		for (j = 0; j < 3; j++)
		{
			p->org[j] = move[j] + crandk();
			p->vel[j] = crandk() * 5;
			p->accel[j] = 0;
		}

		VectorAdd(move, vec, move);
	}
}

void
CL_QuadTrail(vec3_t start, vec3_t end)
{
	vec3_t move;
	vec3_t vec;
	int len;
	int j;
	cparticle_t *p;
	int dec;
	float time;

	time = (float)cl.time;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = (int)VectorNormalize(vec);

	dec = 5;
	VectorScale(vec, 5, vec);

	while (len > 0)
	{
		len -= dec;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;

		p->alpha = 1.0;
		p->alphavel = -1.0f / (0.8f + frandk() * 0.2f);
		p->color = 115;

		for (j = 0; j < 3; j++)
		{
			p->org[j] = move[j] + crandk() * 16;
			p->vel[j] = crandk() * 5;
			p->accel[j] = 0;
		}

		VectorAdd(move, vec, move);
	}
}

void
CL_FlagTrail(vec3_t start, vec3_t end, int color)
{
	vec3_t move;
	vec3_t vec;
	int len;
	int j;
	cparticle_t *p;
	int dec;
	float time;

	time = (float)cl.time;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = (int)VectorNormalize(vec);

	dec = 5;
	VectorScale(vec, 5, vec);

	while (len > 0)
	{
		len -= dec;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;

		p->alpha = 1.0;
		p->alphavel = -1.0f / (0.8f + frandk() * 0.2f);
		p->color = color;

		for (j = 0; j < 3; j++)
		{
			p->org[j] = move[j] + crandk() * 16;
			p->vel[j] = crandk() * 5;
			p->accel[j] = 0;
		}

		VectorAdd(move, vec, move);
	}
}

void
CL_DiminishingTrail(vec3_t start, vec3_t end, centity_t *old, int flags)
{
	vec3_t move;
	vec3_t vec;
	int len;
	int j;
	cparticle_t *p;
	float dec;
	float orgscale;
	float velscale;
	float time;

	time = (float)cl.time;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = VectorNormalize(vec);

	dec = 0.5;
	VectorScale(vec, dec, vec);

	if (old->trailcount > 900)
	{
		orgscale = 4;
		velscale = 15;
	}
	else if (old->trailcount > 800)
	{
		orgscale = 2;
		velscale = 10;
	}
	else
	{
		orgscale = 1;
		velscale = 5;
	}

	while (len > 0)
	{
		len -= dec;

		if (!free_particles)
		{
			return;
		}

		/* drop less particles as it flies */
		if ((randk() & 1023) < old->trailcount)
		{
			p = CL_AllocParticle();
			VectorClear(p->accel);

			p->time = time;

			if (flags & EF_GREENGIB)
			{
				p->alpha = 1.0;
				p->alphavel = -1.0f / (1 + frandk() * 0.4f);
				p->color = 0xd0 + (randk() & 7);

				for (j = 0; j < 3; j++)
				{
					p->org[j] = move[j] + crandk() * orgscale;
					p->vel[j] = crandk() * velscale;
					p->accel[j] = 0;
				}

				p->vel[2] -= PARTICLE_GRAVITY;
			}
			else if (flags & EF_GIB)
			{
				p->alpha = 1.0;
				p->alphavel = -1.0f / (1 + frandk() * 0.4f);
				p->color = 0x50 + (randk() & 7);

				for (j = 0; j < 3; j++)
				{
					p->org[j] = move[j] + crandk() * orgscale;
					p->vel[j] = crandk() * velscale;
					p->accel[j] = 0;
				}

				p->vel[2] -= PARTICLE_GRAVITY;
			}
			else
			{
				p->alpha = 1.0;
				p->alphavel = -1.0f / (1 + frandk() * 0.2f);
				p->color = 4 + (randk() & 7);

				for (j = 0; j < 3; j++)
				{
					p->org[j] = move[j] + crandk() * orgscale;
					p->vel[j] = crandk() * velscale;
				}

				p->accel[2] = 20;
			}
		}

		old->trailcount -= 5;

		if (old->trailcount < 100)
		{
			old->trailcount = 100;
		}

		VectorAdd(move, vec, move);
	}
}

void
MakeNormalVectors(vec3_t forward, vec3_t right, vec3_t up)
{
	float d;

	/* this rotate and negate guarantees a 
	   vector not colinear with the original */
	right[1] = -forward[0];
	right[2] = forward[1];
	right[0] = forward[2];

	d = DotProduct(right, forward);
	VectorMA(right, -d, forward, right);
	VectorNormalize(right);
	CrossProduct(right, forward, up);
}

void
CL_RocketTrail(vec3_t start, vec3_t end, centity_t *old)
{
	vec3_t move;
	vec3_t vec;
	int len;
	int j;
	cparticle_t *p;
	int dec;
	float time;

	time = (float)cl.time;

	/* smoke */
	CL_DiminishingTrail(start, end, old, EF_ROCKET);

	/* fire */
	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = (int)VectorNormalize(vec);

	dec = 1;
	VectorScale(vec, dec, vec);

	while (len > 0)
	{
		len -= dec;

		if (!free_particles)
		{
			return;
		}

		if ((randk() & 7) == 0)
		{
			p = CL_AllocParticle();

			VectorClear(p->accel);
			p->time = time;

			p->alpha = 1.0;
			p->alphavel = -1.0f / (1 + frandk() * 0.2f);
			p->color = 0xdc + (randk() & 3);

			for (j = 0; j < 3; j++)
			{
				p->org[j] = move[j] + crandk() * 5;
				p->vel[j] = crandk() * 20;
			}

			p->accel[2] = -PARTICLE_GRAVITY;
		}

		VectorAdd(move, vec, move);
	}
}

void
CL_RailTrail(vec3_t start, vec3_t end)
{
	vec3_t move;
	vec3_t vec;
	int len;
	int j;
	cparticle_t *p;
	float dec;
	vec3_t right, up;
	int i;
	float d, c, s;
	vec3_t dir;
	byte clr = 0x74;
	float time;

	time = (float)cl.time;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = VectorNormalize(vec);

	MakeNormalVectors(vec, right, up);

	for (i = 0; i < len; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		VectorClear(p->accel);

		d = i * 0.1f;
		c = (float)cos(d);
		s = (float)sin(d);

		VectorScale(right, c, dir);
		VectorMA(dir, s, up, dir);

		p->alpha = 1.0;
		p->alphavel = -1.0f / (1 + frandk() * 0.2f);
		p->color = clr + (randk() & 7);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = move[j] + dir[j] * 3;
			p->vel[j] = dir[j] * 6;
		}

		VectorAdd(move, vec, move);
	}

	dec = 0.75;
	VectorScale(vec, dec, vec);
	VectorCopy(start, move);

	while (len > 0)
	{
		len -= dec;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		VectorClear(p->accel);

		p->alpha = 1.0;
		p->alphavel = -1.0f / (0.6f + frandk() * 0.2f);
		p->color = 0x0 + (randk() & 15);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = move[j] + crandk() * 3;
			p->vel[j] = crandk() * 3;
			p->accel[j] = 0;
		}

		VectorAdd(move, vec, move);
	}
}

void
CL_IonripperTrail(vec3_t start, vec3_t ent)
{
	vec3_t move;
	vec3_t vec;
	int len;
	int j;
	cparticle_t *p;
	int dec;
	int left = 0;
	float time;

	time = (float)cl.time;

	VectorCopy(start, move);
	VectorSubtract(ent, start, vec);
	len = (int)VectorNormalize(vec);

	dec = 5;
	VectorScale(vec, 5, vec);

	while (len > 0)
	{
		len -= dec;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;
		p->alpha = 0.5;
		p->alphavel = -1.0f / (0.3f + frandk() * 0.2f);
		p->color = 0xe4 + (randk() & 3);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = move[j];
			p->accel[j] = 0;
		}

		if (left)
		{
			left = 0;
			p->vel[0] = 10;
		}
		else
		{
			left = 1;
			p->vel[0] = -10;
		}

		p->vel[1] = 0;
		p->vel[2] = 0;

		VectorAdd(move, vec, move);
	}
}

void
CL_BubbleTrail(vec3_t start, vec3_t end)
{
	vec3_t move;
	vec3_t vec;
	int len;
	int i, j;
	cparticle_t *p;
	float dec;
	float time;

	time = (float)cl.time;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = VectorNormalize(vec);

	dec = 32;
	VectorScale(vec, dec, vec);

	for (i = 0; i < len; i += 32)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		VectorClear(p->accel);
		p->time = time;

		p->alpha = 1.0;
		p->alphavel = -1.0f / (1 + frandk() * 0.2f);
		p->color = 4 + (randk() & 7);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = move[j] + crandk() * 2;
			p->vel[j] = crandk() * 5;
		}

		p->vel[2] += 6;

		VectorAdd(move, vec, move);
	}
}

void
CL_FlyParticles(vec3_t origin, int count)
{
	int i;
	cparticle_t *p;
	float angle;
	float sp, sy, cp, cy;
	vec3_t forward;
	float dist = 64;
	float ltime;
	float time;

	time = (float)cl.time;

	if (count > NUMVERTEXNORMALS)
	{
		count = NUMVERTEXNORMALS;
	}

	if (!avelocities[0][0])
	{
		for (i = 0; i < NUMVERTEXNORMALS; i++)
		{
			avelocities[i][0] = (randk() & 255) * 0.01f;
			avelocities[i][1] = (randk() & 255) * 0.01f;
			avelocities[i][2] = (randk() & 255) * 0.01f;
		}
	}

	ltime = time / 1000.0f;

	for (i = 0; i < count; i += 2)
	{
		angle = ltime * avelocities[i][0];
		sy = (float)sin(angle);
		cy = (float)cos(angle);
		angle = ltime * avelocities[i][1];
		sp = (float)sin(angle);
		cp = (float)cos(angle);

		forward[0] = cp * cy;
		forward[1] = cp * sy;
		forward[2] = -sp;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;

		dist = (float)sin(ltime + i) * 64;
		p->org[0] = origin[0] + bytedirs[i][0] * dist + forward[0] * 16;
		p->org[1] = origin[1] + bytedirs[i][1] * dist + forward[1] * 16;
		p->org[2] = origin[2] + bytedirs[i][2] * dist + forward[2] * 16;

		VectorClear(p->vel);
		VectorClear(p->accel);

		p->color = 0;
		p->colorvel = 0;
		p->alpha = 1;
		p->alphavel = -100;
	}
}

void
CL_FlyEffect(centity_t *ent, vec3_t origin)
{
	int n;
	int count;
	int starttime;

	if (ent->fly_stoptime < cl.time)
	{
		starttime = cl.time;
		ent->fly_stoptime = cl.time + 60000;
	}
	else
	{
		starttime = ent->fly_stoptime - 60000;
	}

	n = cl.time - starttime;

	if (n < 20000)
	{
		count = (int)n * 162 / 20000.0;
	}

	else
	{
		n = ent->fly_stoptime - cl.time;

		if (n < 20000)
		{
			count = (int)n * 162 / 20000.0;
		}

		else
		{
			count = 162;
		}
	}

	CL_FlyParticles(origin, count);
}

void
CL_BfgParticles(entity_t *ent)
{
	int i;
	cparticle_t *p;
	float angle;
	float sp, sy, cp, cy;
	vec3_t forward;
	float dist = 64;
	vec3_t v;
	float ltime;
	float time;

	time = (float)cl.time;

	if (!avelocities[0][0])
	{
		for (i = 0; i < NUMVERTEXNORMALS; i++)
		{
			avelocities[i][0] = (randk() & 255) * 0.01f;
			avelocities[i][1] = (randk() & 255) * 0.01f;
			avelocities[i][2] = (randk() & 255) * 0.01f;
		}
	}

	ltime = time / 1000.0;

	for (i = 0; i < NUMVERTEXNORMALS; i++)
	{
		angle = ltime * avelocities[i][0];
		sy = (float)sin(angle);
		cy = (float)cos(angle);
		angle = ltime * avelocities[i][1];
		sp = (float)sin(angle);
		cp = (float)cos(angle);

		forward[0] = cp * cy;
		forward[1] = cp * sy;
		forward[2] = -sp;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;

		dist = (float)sin(ltime + i) * 64;
		p->org[0] = ent->origin[0] + bytedirs[i][0] * dist + forward[0] * 16;
		p->org[1] = ent->origin[1] + bytedirs[i][1] * dist + forward[1] * 16;
		p->org[2] = ent->origin[2] + bytedirs[i][2] * dist + forward[2] * 16;

		VectorClear(p->vel);
		VectorClear(p->accel);

		VectorSubtract(p->org, ent->origin, v);
		dist = VectorLength(v) / 90.0f;
		p->color = (int)floor(0xd0 + dist * 7);
		p->colorvel = 0;
		p->alpha = 1.0f - dist;
		p->alphavel = -100;
	}
}

void
CL_TrapParticles(entity_t *ent)
{
	vec3_t move;
	vec3_t vec;
	vec3_t start, end;
	int len;
	int j;
	cparticle_t *p;
	int dec;
	float time;

	time = (float)cl.time;

	ent->origin[2] -= 14;
	VectorCopy(ent->origin, start);
	VectorCopy(ent->origin, end);
	end[2] += 64;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = (int)VectorNormalize(vec);

	dec = 5;
	VectorScale(vec, 5, vec);

	while (len > 0)
	{
		len -= dec;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;

		p->alpha = 1.0;
		p->alphavel = -1.0f / (0.3f + frandk() * 0.2f);
		p->color = 0xe0;

		for (j = 0; j < 3; j++)
		{
			p->org[j] = move[j] + crandk();
			p->vel[j] = crandk() * 15;
			p->accel[j] = 0;
		}

		p->accel[2] = PARTICLE_GRAVITY;

		VectorAdd(move, vec, move);
	}

	{
		int i, j, k;
		cparticle_t *p;
		float vel;
		vec3_t dir;
		vec3_t org;

		ent->origin[2] += 14;
		VectorCopy(ent->origin, org);

		for (i = -2; i <= 2; i += 4)
		{
			for (j = -2; j <= 2; j += 4)
			{
				for (k = -2; k <= 4; k += 4)
				{
					if (!free_particles)
					{
						return;
					}

					p = CL_AllocParticle();

					p->time = time;
					p->color = 0xe0 + (randk() & 3);
					p->alpha = 1.0;
					p->alphavel = -1.0f / (0.3f + (randk() & 7) * 0.02f);

					p->org[0] = org[0] + i + ((randk() & 23) * crandk());
					p->org[1] = org[1] + j + ((randk() & 23) * crandk());
					p->org[2] = org[2] + k + ((randk() & 23) * crandk());

					dir[0] = j * 8.0f;
					dir[1] = i * 8.0f;
					dir[2] = k * 8.0f;

					VectorNormalize(dir);
					vel = (float)(50 + (randk() & 63));
					VectorScale(dir, vel, p->vel);

					p->accel[0] = p->accel[1] = 0;
					p->accel[2] = -PARTICLE_GRAVITY;
				}
			}
		}
	}
}

void
CL_BFGExplosionParticles(vec3_t org)
{
	int i, j;
	cparticle_t *p;
	float time;

	time = (float)cl.time;

	for (i = 0; i < 256; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = 0xd0 + (randk() & 7);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = org[j] + ((randk() % 32) - 16);
			p->vel[j] = (randk() % 384) - 192;
		}

		p->accel[0] = p->accel[1] = 0;
		p->accel[2] = -PARTICLE_GRAVITY;
		p->alpha = 1.0;

		p->alphavel = -0.8f / (0.5f + frandk() * 0.3f);
	}
}

void
CL_TeleportParticles(vec3_t org)
{
	int i, j, k;
	cparticle_t *p;
	float vel;
	vec3_t dir;
	float time;

	time = (float)cl.time;

	for (i = -16; i <= 16; i += 4)
	{
		for (j = -16; j <= 16; j += 4)
		{
			for (k = -16; k <= 32; k += 4)
			{
				if (!free_particles)
				{
					return;
				}

				p = CL_AllocParticle();

				p->time = time;
				p->color = 7 + (randk() & 7);
				p->alpha = 1.0;
				p->alphavel = -1.0f / (0.3f + (randk() & 7) * 0.02f);

				p->org[0] = org[0] + i + (randk() & 3);
				p->org[1] = org[1] + j + (randk() & 3);
				p->org[2] = org[2] + k + (randk() & 3);

				dir[0] = j * 8.0f;
				dir[1] = i * 8.0f;
				dir[2] = k * 8.0f;

				VectorNormalize(dir);
				vel = (float)(50 + (randk() & 63));
				VectorScale(dir, vel, p->vel);

				p->accel[0] = p->accel[1] = 0;
				p->accel[2] = -PARTICLE_GRAVITY;
			}
		}
	}
}

/*
 * An entity has just been parsed that has an 
 * event value. the female events are there for
 * backwards compatability
 */
void
CL_EntityEvent(entity_state_t *ent)
{
	switch (ent->event)
	{
		case EV_ITEM_RESPAWN:
			S_StartSound(NULL, ent->number, CHAN_WEAPON,
				S_RegisterSound("items/respawn1.wav"), 1, ATTN_IDLE, 0);
			CL_ItemRespawnParticles(ent->origin);
			break;
		case EV_PLAYER_TELEPORT:
			S_StartSound(NULL, ent->number, CHAN_WEAPON,
				S_RegisterSound("misc/tele1.wav"), 1, ATTN_IDLE, 0);
			CL_TeleportParticles(ent->origin);
			break;
		case EV_FOOTSTEP:

			if (cl_footsteps->value)
			{
				S_StartSound(NULL, ent->number, CHAN_BODY,
						CL_RandomFootstepSfx(), 1, ATTN_NORM, 0);
			}

			break;
		case EV_FALLSHORT:
			S_StartSound(NULL, ent->number, CHAN_AUTO,
				S_RegisterSound("player/land1.wav"), 1, ATTN_NORM, 0);
			break;
		case EV_FALL:
			S_StartSound(NULL, ent->number, CHAN_AUTO,
				S_RegisterSound("*fall2.wav"), 1, ATTN_NORM, 0);
			break;
		case EV_FALLFAR:
			S_StartSound(NULL, ent->number, CHAN_AUTO,
				S_RegisterSound("*fall1.wav"), 1, ATTN_NORM, 0);
			break;
	}
}

void
CL_ClearEffects(void)
{
	memset(cl_smg_last_sound, 0, sizeof(cl_smg_last_sound));
	CL_ClearParticles();
	CL_ClearDlights();
	CL_ClearLightStyles();
}

void
CL_Flashlight(int ent, vec3_t pos)
{
	cdlight_t *dl;

	dl = CL_AllocDlight(ent);
	VectorCopy(pos, dl->origin);
	dl->radius = 400;
	dl->minlight = 250;
	dl->die = cl.time + 100;
	dl->color[0] = 1;
	dl->color[1] = 1;
	dl->color[2] = 1;
}

void
CL_ColorFlash(vec3_t pos, int ent, float intensity, float r, float g, float b)
{
	cdlight_t *dl;

	dl = CL_AllocDlight(ent);
	VectorCopy(pos, dl->origin);
	dl->radius = intensity;
	dl->minlight = 250;
	dl->die = cl.time + 100;
	dl->color[0] = r;
	dl->color[1] = g;
	dl->color[2] = b;
}

void
CL_DebugTrail(vec3_t start, vec3_t end)
{
	vec3_t move;
	vec3_t vec;
	float len;
	cparticle_t *p;
	float dec;
	vec3_t right, up;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = VectorNormalize(vec);

	MakeNormalVectors(vec, right, up);

	dec = 3;
	VectorScale(vec, dec, vec);
	VectorCopy(start, move);

	while (len > 0)
	{
		len -= dec;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = (float)cl.time;
		VectorClear(p->accel);
		VectorClear(p->vel);
		p->alpha = 1.0;
		p->alphavel = -0.1f;
		p->color = 0x74 + (randk() & 7);
		VectorCopy(move, p->org);
		VectorAdd(move, vec, move);
	}
}

void
CL_SmokeTrail(vec3_t start, vec3_t end, int colorStart,
		int colorRun, int spacing)
{
	vec3_t move;
	vec3_t vec;
	float len, time;
	int j;
	cparticle_t *p;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = VectorNormalize(vec);

	VectorScale(vec, spacing, vec);

	time = (float)cl.time;

	while (len > 0)
	{
		len -= spacing;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;

		p->alpha = 1.0;
		p->alphavel = -1.0f / (1 + frandk() * 0.5f);
		p->color = colorStart + (float)(randk() % colorRun);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = move[j] + crandk() * 3;
			p->accel[j] = 0;
		}

		p->vel[2] = 20 + crandk() * 5;

		VectorAdd(move, vec, move);
	}
}

void
CL_ForceWall(vec3_t start, vec3_t end, int color8)
{
	vec3_t move;
	vec3_t vec;
	int j;
	cparticle_t *p;

	float len, time;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = VectorNormalize(vec);

	VectorScale(vec, 4, vec);

	time = (float)cl.time;

	while (len > 0)
	{
		len -= 4;

		if (!free_particles)
		{
			return;
		}

		if (frandk() > 0.3)
		{
			p = CL_AllocParticle();
			VectorClear(p->accel);

			p->time = time;

			p->alpha = 1.0;
			p->alphavel = -1.0f / (3.0 + frandk() * 0.5f);
			p->color = color8;

			for (j = 0; j < 3; j++)
			{
				p->org[j] = move[j] + crandk() * 3;
				p->accel[j] = 0;
			}

			p->vel[0] = 0;
			p->vel[1] = 0;
			p->vel[2] = -40 - (crandk() * 10);
		}

		VectorAdd(move, vec, move);
	}
}

/*
 * CL_BubbleTrail2 (lets you control the # of bubbles
 * by setting the distance between the spawns)
 */
void
CL_BubbleTrail2(vec3_t start, vec3_t end, int dist)
{
	vec3_t move;
	vec3_t vec;
	float len, time;
	int i;
	int j;
	cparticle_t *p;

	time = (float)cl.time;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = VectorNormalize(vec);

	VectorScale(vec, dist, vec);

	for (i = 0; i < len; i += dist)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		VectorClear(p->accel);
		p->time = time;

		p->alpha = 1.0;
		p->alphavel = -1.0f / (1 + frandk() * 0.1f);
		p->color = 4 + (randk() & 7);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = move[j] + crandk() * 2;
			p->vel[j] = crandk() * 10;
		}

		p->org[2] -= 4;
		p->vel[2] += 20;
		VectorAdd(move, vec, move);
	}
}

void
CL_Heatbeam(vec3_t start, vec3_t forward)
{
	vec3_t move;
	vec3_t vec;
	float len;
	int j;
	cparticle_t *p;
	vec3_t right, up;
	float i;
	float c, s;
	vec3_t dir;
	float ltime;
	float step = 32.0, rstep;
	float start_pt;
	float rot;
	float variance;
	float time;
	vec3_t end;

	VectorMA(start, 4096, forward, end);

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = VectorNormalize(vec);

	VectorCopy(cl.v_right, right);
	VectorCopy(cl.v_up, up);

	VectorMA(move, -0.5, right, move);
	VectorMA(move, -0.5, up, move);

	time = (float)cl.time;

	ltime = (float)cl.time / 1000.0f;
	start_pt = (float)fmod(ltime * 96.0f, step);
	VectorMA(move, start_pt, vec, move);

	VectorScale(vec, step, vec);

	rstep = M_PI / 10.0f;

	for (i = start_pt; i < len; i += step)
	{
		if (i > step * 5) /* don't bother after the 5th ring */
		{
			break;
		}

		for (rot = 0; rot < M_PI * 2; rot += rstep)
		{
			if (!free_particles)
			{
				return;
			}

			p = CL_AllocParticle();

			p->time = time;
			VectorClear(p->accel);
			variance = 0.5;
			c = (float)cos(rot) * variance;
			s = (float)sin(rot) * variance;

			/* trim it so it looks like it's starting at the origin */
			if (i < 10)
			{
				VectorScale(right, c * (i / 10.0f), dir);
				VectorMA(dir, s * (i / 10.0f), up, dir);
			}
			else
			{
				VectorScale(right, c, dir);
				VectorMA(dir, s, up, dir);
			}

			p->alpha = 0.5;
			p->alphavel = -1000.0;
			p->color = 223 - (randk() & 7);

			for (j = 0; j < 3; j++)
			{
				p->org[j] = move[j] + dir[j] * 3;
				p->vel[j] = 0;
			}
		}

		VectorAdd(move, vec, move);
	}
}

/*
 *Puffs with velocity along direction, with some randomness thrown in
 */
void
CL_ParticleSteamEffect(vec3_t org, vec3_t dir, int color,
		int count, int magnitude)
{
	int i, j;
	cparticle_t *p;
	float d, time;
	vec3_t r, u;

	time = (float)cl.time;
	MakeNormalVectors(dir, r, u);

	for (i = 0; i < count; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = color + (randk() & 7);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = org[j] + magnitude * 0.1f * crandk();
		}

		VectorScale(dir, magnitude, p->vel);
		d = crandk() * magnitude / 3;
		VectorMA(p->vel, d, r, p->vel);
		d = crandk() * magnitude / 3;
		VectorMA(p->vel, d, u, p->vel);

		p->accel[0] = p->accel[1] = 0;
		p->accel[2] = -PARTICLE_GRAVITY / 2;
		p->alpha = 1.0;

		p->alphavel = -1.0f / (0.5f + frandk() * 0.3f);
	}
}

void
CL_ParticleSteamEffect2(cl_sustain_t *self)
{
	int i, j;
	cparticle_t *p;
	float d;
	vec3_t r, u;
	vec3_t dir;

	VectorCopy(self->dir, dir);
	MakeNormalVectors(dir, r, u);

	for (i = 0; i < self->count; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = cl.time;
		p->color = self->color + (randk() & 7);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = self->org[j] + self->magnitude * 0.1 * crandk();
		}

		VectorScale(dir, self->magnitude, p->vel);
		d = crandk() * self->magnitude / 3;
		VectorMA(p->vel, d, r, p->vel);
		d = crandk() * self->magnitude / 3;
		VectorMA(p->vel, d, u, p->vel);

		p->accel[0] = p->accel[1] = 0;
		p->accel[2] = -PARTICLE_GRAVITY / 2;
		p->alpha = 1.0;

		p->alphavel = -1.0 / (0.5 + frandk() * 0.3);
	}

	self->nextthink += self->thinkinterval;
}

void
CL_TrackerTrail(vec3_t start, vec3_t end, int particleColor)
{
	vec3_t move;
	vec3_t vec;
	vec3_t forward, right, up, angle_dir;
	float len;
	int j;
	cparticle_t *p;
	int dec;
	float dist;
	float time;

	time = (float)cl.time;
	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = VectorNormalize(vec);

	VectorCopy(vec, forward);
	AngleVectors2(forward, angle_dir);
	AngleVectors(angle_dir, forward, right, up);

	dec = 3;
	VectorScale(vec, 3, vec);

	while (len > 0)
	{
		len -= dec;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;

		p->alpha = 1.0;
		p->alphavel = -2.0;
		p->color = particleColor;
		dist = DotProduct(move, forward);
		VectorMA(move, 8 * cos(dist), up, p->org);

		for (j = 0; j < 3; j++)
		{
			p->vel[j] = 0;
			p->accel[j] = 0;
		}

		p->vel[2] = 5;

		VectorAdd(move, vec, move);
	}
}

void
CL_Tracker_Shell(vec3_t origin)
{
	vec3_t dir;
	int i;
	cparticle_t *p;
	float time;

	time = (float)cl.time;

	for (i = 0; i < 300; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;

		p->alpha = 1.0;
		p->alphavel = INSTANT_PARTICLE;
		p->color = 0;
		dir[0] = crandk();
		dir[1] = crandk();
		dir[2] = crandk();
		VectorNormalize(dir);

		VectorMA(origin, 40, dir, p->org);
	}
}

void
CL_MonsterPlasma_Shell(vec3_t origin)
{
	vec3_t dir;
	int i;
	cparticle_t *p;
	float time;

	time = (float)cl.time;

	for (i = 0; i < 40; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;

		p->alpha = 1.0;
		p->alphavel = INSTANT_PARTICLE;
		p->color = 0xe0;
		dir[0] = crandk();
		dir[1] = crandk();
		dir[2] = crandk();
		VectorNormalize(dir);

		VectorMA(origin, 10, dir, p->org);
	}
}

void
CL_Widowbeamout(cl_sustain_t *self)
{
	vec3_t dir;
	int i;
	cparticle_t *p;
	static int colortable[4] = {2 * 8, 13 * 8, 21 * 8, 18 * 8};
	float ratio;
	float time;

	ratio = 1.0f - (((float)self->endtime - (float)cl.time) / 2100.0f);
	time = (float)cl.time;

	for (i = 0; i < 300; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;

		p->alpha = 1.0;
		p->alphavel = INSTANT_PARTICLE;
		p->color = colortable[randk() & 3];
		dir[0] = crandk();
		dir[1] = crandk();
		dir[2] = crandk();
		VectorNormalize(dir);

		VectorMA(self->org, (45.0 * ratio), dir, p->org);
	}
}

void
CL_Nukeblast(cl_sustain_t *self)
{
	vec3_t dir;
	int i;
	cparticle_t *p;
	static int colortable[4] = {110, 112, 114, 116};
	float ratio;
	float time;

	ratio = 1.0f - (((float)self->endtime - (float)cl.time) / 1000.0f);
	time = (float)cl.time;

	for (i = 0; i < 700; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;

		p->alpha = 1.0;
		p->alphavel = INSTANT_PARTICLE;
		p->color = colortable[randk() & 3];
		dir[0] = crandk();
		dir[1] = crandk();
		dir[2] = crandk();
		VectorNormalize(dir);

		VectorMA(self->org, (200.0 * ratio), dir, p->org);
	}
}

void
CL_WidowSplash(vec3_t org)
{
	static int colortable[4] = {2 * 8, 13 * 8, 21 * 8, 18 * 8};
	int i;
	cparticle_t *p;
	vec3_t dir;
	float time;

	time = (float)cl.time;

	for (i = 0; i < 256; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = colortable[randk() & 3];
		dir[0] = crandk();
		dir[1] = crandk();
		dir[2] = crandk();
		VectorNormalize(dir);
		VectorMA(org, 45.0, dir, p->org);
		VectorMA(vec3_origin, 40.0, dir, p->vel);

		p->accel[0] = p->accel[1] = 0;
		p->alpha = 1.0;

		p->alphavel = -0.8f / (0.5f + frandk() * 0.3f);
	}
}

void
CL_Tracker_Explode(vec3_t origin)
{
	vec3_t dir, backdir;
	int i;
	cparticle_t *p;
	float time;

	time = (float)cl.time;

	for (i = 0; i < 300; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;

		p->alpha = 1.0;
		p->alphavel = -1.0;
		p->color = 0;
		dir[0] = crandk();
		dir[1] = crandk();
		dir[2] = crandk();
		VectorNormalize(dir);
		VectorScale(dir, -1, backdir);

		VectorMA(origin, 64, dir, p->org);
		VectorScale(backdir, 64, p->vel);
	}
}

void
CL_TagTrail(vec3_t start, vec3_t end, int color)
{
	vec3_t move;
	vec3_t vec;
	float len;
	int j;
	cparticle_t *p;
	int dec;
	float time;

	time = (float)cl.time;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = VectorNormalize(vec);

	dec = 5;
	VectorScale(vec, 5, vec);

	while (len >= 0)
	{
		len -= dec;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;

		p->alpha = 1.0;
		p->alphavel = -1.0f / (0.8f + frandk() * 0.2f);
		p->color = color;

		for (j = 0; j < 3; j++)
		{
			p->org[j] = move[j] + crandk() * 16;
			p->vel[j] = crandk() * 5;
			p->accel[j] = 0;
		}

		VectorAdd(move, vec, move);
	}
}

void
CL_ColorExplosionParticles(vec3_t org, int color, int run)
{
	int i;
	int j;
	cparticle_t *p;
	float time;

	time = (float)cl.time;

	for (i = 0; i < 128; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = color + (randk() % run);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = org[j] + ((randk() % 32) - 16);
			p->vel[j] = (randk() % 256) - 128;
		}

		p->accel[0] = p->accel[1] = 0;
		p->accel[2] = -PARTICLE_GRAVITY;
		p->alpha = 1.0;

		p->alphavel = -0.4f / (0.6f + frandk() * 0.2f);
	}
}

/*
 * Like the steam effect, but unaffected by gravity
 */
void
CL_ParticleSmokeEffect(vec3_t org, vec3_t dir, int color,
		int count, int magnitude)
{
	int i, j;
	cparticle_t *p;
	float d;
	vec3_t r, u;
	float time;

	time = (float)cl.time;

	MakeNormalVectors(dir, r, u);

	for (i = 0; i < count; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = color + (randk() & 7);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = org[j] + magnitude * 0.1f * crandk();
		}

		VectorScale(dir, magnitude, p->vel);
		d = crandk() * magnitude / 3;
		VectorMA(p->vel, d, r, p->vel);
		d = crandk() * magnitude / 3;
		VectorMA(p->vel, d, u, p->vel);

		p->accel[0] = p->accel[1] = p->accel[2] = 0;
		p->alpha = 1.0;

		p->alphavel = -1.0f / (0.5f + frandk() * 0.3f);
	}
}

/*
 * Wall impact puffs (Green)
 */
void
CL_BlasterParticles2(vec3_t org, vec3_t dir, unsigned int color)
{
	int i, j;
	cparticle_t *p;
	float d;
	int count;
	float time;

	time = (float)cl.time;

	count = 40;

	for (i = 0; i < count; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = color + (randk() & 7);
		d = (float)(randk() & 15);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = org[j] + ((randk() & 7) - 4) + d * dir[j];
			p->vel[j] = dir[j] * 30 + crandk() * 40;
		}

		p->accel[0] = p->accel[1] = 0;
		p->accel[2] = -PARTICLE_GRAVITY;
		p->alpha = 1.0;

		p->alphavel = -1.0f / (0.5f + frandk() * 0.3f);
	}
}

/*
 * Green!
 */
void
CL_BlasterTrail2(vec3_t start, vec3_t end)
{
	vec3_t move;
	vec3_t vec;
	float len;
	int j;
	cparticle_t *p;
	int dec;
	float time;

	time = (float)cl.time;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = VectorNormalize(vec);

	dec = 5;
	VectorScale(vec, 5, vec);

	while (len > 0)
	{
		len -= dec;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();
		VectorClear(p->accel);

		p->time = time;

		p->alpha = 1.0;
		p->alphavel = -1.0f / (float)(0.3f + frandk() * 0.2f);

		for (j = 0; j < 3; j++)
		{
			p->org[j] = move[j] + crandk();
			p->vel[j] = crandk() * 5;
			p->accel[j] = 0;
		}

		VectorAdd(move, vec, move);
	}
}

/*
 * Flame effect for fire puddles and burning entities
 * Creates rising flame tongues with fade and slight inward pull so
 * they visually contract before disappearing.
 */
void
CL_FlameEffect(vec3_t org)
{
	int i;
	cparticle_t *p;
	float time;
	cdlight_t *dl;
	float vx, vy;

	time = (float)cl.time;

	/* Dynamic flickering light */
	dl = CL_AllocDlight(0);
	VectorCopy(org, dl->origin);
	dl->radius = 48.0f + (randk() & 15);
	dl->die = cl.time + 80;
	dl->decay = 420;
	dl->minlight = 32;
	dl->color[0] = 1.0f;
	dl->color[1] = 0.45f + frandk() * 0.2f;
	dl->color[2] = 0.1f;

	/* Flame tongues - rise, fade, and tighten inward over lifetime */
	for (i = 0; i < 6; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = 0xe0 + (randk() & 7);

		p->org[0] = org[0] + crandk() * 10;
		p->org[1] = org[1] + crandk() * 10;
		p->org[2] = org[2] + frandk() * 3;

		vx = crandk() * 18;
		vy = crandk() * 18;
		p->vel[0] = vx;
		p->vel[1] = vy;
		p->vel[2] = 36 + frandk() * 26;

		/* Pull X/Y velocity back in over time to emulate shrinking tongues. */
		p->accel[0] = -vx * 3.5f;
		p->accel[1] = -vy * 3.5f;
		p->accel[2] = -55.0f;

		p->alpha = 0.95f;
		p->alphavel = -1.6f;
	}

	/* Small smoke wisps to soften the transition */
	for (i = 0; i < 2; i++)
	{
		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = 0x00 + (randk() & 3);

		p->org[0] = org[0] + crandk() * 7;
		p->org[1] = org[1] + crandk() * 7;
		p->org[2] = org[2] + frandk() * 4;

		p->vel[0] = crandk() * 5;
		p->vel[1] = crandk() * 5;
		p->vel[2] = 14 + frandk() * 10;

		p->accel[0] = 0;
		p->accel[1] = 0;
		p->accel[2] = 4;

		p->alpha = 0.45f;
		p->alphavel = -0.55f;
	}
}

/*
 * Trail effect for flame projectiles - orange particles
 */
void
CL_FlameTrail(vec3_t start, vec3_t end)
{
	vec3_t move;
	vec3_t vec;
	float len;
	cparticle_t *p;
	float time;

	time = (float)cl.time;

	VectorCopy(start, move);
	VectorSubtract(end, start, vec);
	len = VectorNormalize(vec);

	VectorScale(vec, 8, vec);

	while (len > 0)
	{
		len -= 8;

		if (!free_particles)
		{
			return;
		}

		p = CL_AllocParticle();

		p->time = time;
		p->color = 0xe0 + (randk() & 7);

		p->org[0] = move[0] + crandk() * 2;
		p->org[1] = move[1] + crandk() * 2;
		p->org[2] = move[2] + crandk() * 2;

		p->vel[0] = crandk() * 10;
		p->vel[1] = crandk() * 10;
		p->vel[2] = 15 + frandk() * 10;

		p->accel[0] = 0;
		p->accel[1] = 0;
		p->accel[2] = 5;

		p->alpha = 0.8f;
		p->alphavel = -1.5f;

		VectorAdd(move, vec, move);
	}
}
