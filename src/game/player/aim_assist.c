/* Controller aiming assistance. Selection is authoritative, so clients never
 * attract their aim toward a corpse, a squad mate, or a target behind a wall. */
#include "../header/local.h"

typedef struct
{
	int target;
	qboolean active, ads;
	float hip_pitch, hip_yaw;
	int last_framenum;
	int frame_msec;
} pp_aimassist_state_t;

/* Deliberately transient: changing gclient_t would invalidate existing saves. */
static pp_aimassist_state_t aim_states[MAX_CLIENTS];
static cvar_t *assist_enabled, *assist_range, *assist_ads_cone;
static cvar_t *assist_hip_cone, *assist_hip_speed, *assist_dm;

/* Low enemies grow rapidly farther below the reticle as they approach. Keep
 * this extra reach local and vertical; turning toward a target is still manual. */
#define AIMASSIST_CLOSE_RANGE 192.0f
#define AIMASSIST_HIP_PLAYER_PITCH 20.0f
#define AIMASSIST_RETAIN_BIAS 0.8f

static pp_aimassist_state_t *
PP_AimAssist_State(edict_t *ent)
{
	int index;
	if (!ent || !ent->client || !g_edicts)
	{
		return NULL;
	}
	index = (int)(ent - g_edicts) - 1;
	return index >= 0 && index < MAX_CLIENTS ? &aim_states[index] : NULL;
}

static float
PP_AimAssist_AngleDelta(float angle)
{
	angle = fmodf(angle, 360.0f);
	if (angle > 180.0f) angle -= 360.0f;
	if (angle < -180.0f) angle += 360.0f;
	return angle;
}

static float
PP_AimAssist_Approach(float current, float target, float step)
{
	float delta = target - current;
	if (delta > step) delta = step;
	if (delta < -step) delta = -step;
	return current + delta;
}

static float
PP_AimAssist_Value(cvar_t *var, float fallback, float low, float high)
{
	float value = var->value;
	if (!isfinite(value)) value = fallback;
	return Q_clamp(value, low, high);
}

static void
PP_AimAssist_Init(void)
{
	if (assist_enabled) return;
	assist_enabled = gi.cvar("sv_aimassist", "1", 0);
	assist_range = gi.cvar("sv_aimassist_range", "1024", 0);
	assist_ads_cone = gi.cvar("sv_aimassist_ads_cone", "8", 0);
	assist_hip_cone = gi.cvar("sv_aimassist_hip_cone", "6", 0);
	assist_hip_speed = gi.cvar("sv_aimassist_hip_speed", "40", 0);
	assist_dm = gi.cvar("sv_aimassist_dm", "1", 0);
}

void
PP_AimAssist_ResetClient(edict_t *ent)
{
	pp_aimassist_state_t *state = PP_AimAssist_State(ent);
	int i;
	if (!state) return;
	memset(state, 0, sizeof(*state));
	for (i = STAT_AIMASSIST_FLAGS; i <= STAT_AIMASSIST_HIP_YAW; ++i)
	{
		ent->client->ps.stats[i] = 0;
	}
}

/* Use one consistent chest/body point in both modes. Choosing whichever body
 * sample is nearest the reticle biases assistance toward heads at eye level. */
static qboolean
PP_AimAssist_Target(edict_t *player, edict_t *target, qboolean ads, float cone, float margin, float range,
	float *pitch, float *yaw, float *score, qboolean *close_target)
{
	vec3_t eye, point, direction, angles;
	trace_t trace;
	float distance, horizontal, p, y, pitch_cone, candidate_score;
	qboolean close;
	if (cone <= 0 || !target->inuse || target == player ||
		(target->svflags & (SVF_DEADMONSTER | SVF_NOCLIENT)) ||
		target->health <= 0 || target->deadflag || target->takedamage == DAMAGE_NO)
	{
		return false;
	}
	if (deathmatch->value)
	{
		if (!assist_dm->value || !target->client || target->client->resp.spectator ||
			target->solid == SOLID_NOT || (target->flags & FL_NOTARGET) || OnSameTeam(player, target))
		{
			return false;
		}
	}
	else if (target->client || !(target->svflags & SVF_MONSTER) ||
		(target->monsterinfo.aiflags & AI_GOOD_GUY))
	{
		return false;
	}
	VectorCopy(player->s.origin, eye);
	eye[2] += player->viewheight;
	point[0] = target->s.origin[0] + (target->mins[0] + target->maxs[0]) * 0.5f;
	point[1] = target->s.origin[1] + (target->mins[1] + target->maxs[1]) * 0.5f;
	point[2] = target->s.origin[2] + target->mins[2] +
		(target->maxs[2] - target->mins[2]) * 0.6f;
	VectorSubtract(point, eye, direction);
	distance = VectorLength(direction);
	if (distance < 1.0f || distance > range) return false;
	horizontal = hypotf(direction[0], direction[1]);
	/* vectoangles() rounds to whole degrees; assistance must not inherit
 * that visible one-degree stepping while settling onto a target. */
	angles[YAW] = atan2f(direction[1], direction[0]) * (180.0f / M_PI);
	angles[PITCH] = -atan2f(direction[2], horizontal) * (180.0f / M_PI);
	p = PP_AimAssist_AngleDelta(angles[PITCH] - player->client->v_angle[PITCH]);
	y = PP_AimAssist_AngleDelta(angles[YAW] - player->client->v_angle[YAW]);
	close = horizontal <= AIMASSIST_CLOSE_RANGE && direction[2] < 0 &&
		(target->client ? !ads : target->s.origin[2] + target->maxs[2] < eye[2]);
	pitch_cone = close && p > 0 ?
		Q_max(cone, target->client ? AIMASSIST_HIP_PLAYER_PITCH : AIMASSIST_CLOSE_PITCH) : cone;
	/* At close range, a player's chest can drop below the narrow hip cone
	 * even on level ground. The wider downward reach keeps yaw bounded. */
	if (p * p / ((pitch_cone + margin) * (pitch_cone + margin)) +
		y * y / ((cone + margin) * (cone + margin)) > 1.0f) return false;
	trace = gi.trace(eye, NULL, NULL, point, player, MASK_SHOT);
	if (trace.startsolid || trace.allsolid || (trace.fraction < 1.0f && trace.ent != target)) return false;
	candidate_score = p * p / (pitch_cone * pitch_cone) + y * y / (cone * cone);
	*pitch = p;
	*yaw = y;
	/* Distance matters alongside alignment, including for an existing lock. */
	*score = candidate_score + distance / AIMASSIST_CLOSE_RANGE;
	*close_target = close;
	return true;
}

void
PP_AimAssist_Update(edict_t *ent, const usercmd_t *cmd)
{
	pp_aimassist_state_t *state = PP_AimAssist_State(ent);
	gclient_t *client;
	float range, cone, pitch = 0, yaw = 0, score = 0, dt, step;
	qboolean close_target = false;
	int target = 0, i, candidate_end;
	if (!state || !cmd) return;
	PP_AimAssist_Init();
	client = ent->client;
	if (!assist_enabled->value || !(cmd->buttons & BUTTON_GAMEPAD) ||
		ent->health <= 0 || ent->deadflag || client->resp.spectator || client->chase_target ||
		(client->pers.weapon && client->pers.weapon->weapmodel == WEAP_KNIFE) ||
		client->ps.pmove.pm_type != PM_NORMAL || level.intermissiontime ||
		client->showhelp || client->showinventory || client->showscores)
	{
		PP_AimAssist_ResetClient(ent);
		return;
	}
	state->active = true;
	state->ads = (cmd->buttons & BUTTON_ADS) != 0;
	range = PP_AimAssist_Value(assist_range, 1024, 64, 4096);
	cone = PP_AimAssist_Value(state->ads ? assist_ads_cone : assist_hip_cone,
		state->ads ? 8 : 6, 0, 20);
	candidate_end = deathmatch->value ? Q_min(game.maxclients + 1, globals.num_edicts) : globals.num_edicts;
	/* A retained target gets a release margin and a score advantage. Nearby
 * threats can still replace it when they become a clearly better target. */
	if (state->target > 0 && state->target < candidate_end &&
		PP_AimAssist_Target(ent, &g_edicts[state->target], state->ads, cone, 2, range,
			&pitch, &yaw, &score, &close_target))
	{
		target = state->target;
		score *= AIMASSIST_RETAIN_BIAS;
	}
	for (i = 1; i < candidate_end; ++i)
	{
		float p, y, candidate_score = 0;
		qboolean close;
		if (i == target) continue;
		if (PP_AimAssist_Target(ent, &g_edicts[i], state->ads, cone, 0, range, &p, &y, &candidate_score, &close) &&
			(!target || candidate_score < score))
		{
			target = i;
			pitch = p;
			yaw = y;
			score = candidate_score;
			close_target = close;
		}
	}
	/* A PvP correction belongs to the current opponent. Drop it when that
	 * opponent leaves sight, changes teams, or gives way to a new target. */
	if (deathmatch->value && target != state->target)
	{
		state->hip_pitch = state->hip_yaw = 0;
	}
	state->target = target;
	if (level.framenum > 0)
	{
		int msec;

		if (state->last_framenum != level.framenum)
		{
			state->last_framenum = level.framenum;
			state->frame_msec = 0;
		}
		msec = Q_clamp(cmd->msec, 0, Q_max(0, 200 - state->frame_msec));
		state->frame_msec += msec;
		dt = Q_clamp(msec * 0.001f, 0, 0.2f);
	}
	else
	{
		dt = Q_clamp(cmd->msec * 0.001f, 0, 0.2f);
	}
	step = PP_AimAssist_Value(assist_hip_speed, 40, 1, 180) * dt;
	if (state->ads)
	{
		/* The client moves the actual ADS view; hip offset is never also
 * applied to those shots, which would double the correction. */
		state->hip_pitch = state->hip_yaw = 0;
	}
	else if (deathmatch->value && target &&
		((cmd->buttons & BUTTON_ATTACK) || client->weaponstate == WEAPON_FIRING))
	{
		/* A quick trigger press can fire before the preview offset settles.
		 * Use the current body correction for the shot and its reticle. */
		state->hip_pitch = pitch;
		state->hip_yaw = yaw;
	}
	else
	{
		state->hip_pitch = PP_AimAssist_Approach(state->hip_pitch, target ? pitch : 0, step);
		state->hip_yaw = PP_AimAssist_Approach(state->hip_yaw, target ? yaw : 0, step);
	}
	client->ps.stats[STAT_AIMASSIST_FLAGS] = AIMASSIST_ACTIVE |
		(target ? AIMASSIST_TARGET : 0) | (close_target ? AIMASSIST_CLOSE_TARGET : 0);
	client->ps.stats[STAT_AIMASSIST_PITCH] = (short)lroundf(pitch * 100);
	client->ps.stats[STAT_AIMASSIST_YAW] = (short)lroundf(yaw * 100);
	client->ps.stats[STAT_AIMASSIST_HIP_PITCH] = (short)lroundf(state->hip_pitch * 100);
	client->ps.stats[STAT_AIMASSIST_HIP_YAW] = (short)lroundf(state->hip_yaw * 100);
}

qboolean
PP_AimAssist_BeginShot(edict_t *ent, vec3_t saved_angles)
{
	pp_aimassist_state_t *state = PP_AimAssist_State(ent);
	if (!state || !state->active || state->ads) return false;
	VectorCopy(ent->client->v_angle, saved_angles);
	ent->client->v_angle[PITCH] += state->hip_pitch;
	ent->client->v_angle[YAW] += state->hip_yaw;
	return true;
}

void
PP_AimAssist_EndShot(edict_t *ent, const vec3_t saved_angles)
{
	if (ent && ent->client) VectorCopy(saved_angles, ent->client->v_angle);
}
