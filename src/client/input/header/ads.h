#ifndef PP_ADS_INPUT_H
#define PP_ADS_INPUT_H

/* Shared by primary and split-screen input. Angles here exclude kick/recoil. */
typedef struct
{
	qboolean was_aiming;
	qboolean active;
	qboolean manual_pitch_pending;
	float start_pitch;
	float target_pitch;
	float delta_pitch;
	float elapsed;
} pp_ads_level_t;

/* At or above this magnification a zoom counts as a scope (the sniper's
 * base/8 is about 10x) and takes the scope multiplier. */
#define PP_SCOPE_MAGNIFICATION 4.0f

static inline float
PP_ZoomMultiplier(float configured)
{
	return isfinite(configured) ? Q_clamp(configured, 0.1f, 3.0f) : 1.0f;
}

/* Look input scale for the field of view on screen. The ratio of the
 * tangents of the half angles is the zoom's magnification, so scaling by it
 * moves the crosshair the same distance on screen for the same input at
 * the hip, through sights and through a scope. base_fov is the player's fov
 * setting, limited as the game limits it; sights and scope are the
 * player's multipliers (1 = matched). */
static inline float
PP_ZoomLookScale(float fov, float base_fov, float sights, float scope)
{
	float ratio;

	if (!isfinite(base_fov) || base_fov < 1.0f)
	{
		base_fov = 90.0f;
	}
	base_fov = Q_min(base_fov, 160.0f);
	if (!isfinite(fov) || fov <= 0.0f || fov >= base_fov - 0.01f)
	{
		return 1.0f;
	}

	ratio = tanf(fov * (float)M_PI / 360.0f) / tanf(base_fov * (float)M_PI / 360.0f);
	return ratio * PP_ZoomMultiplier(ratio * PP_SCOPE_MAGNIFICATION <= 1.0f ? scope : sights);
}

static inline void
PP_ScaleADSLook(const vec3_t before, vec3_t angles, float scale)
{
	angles[YAW] = before[YAW] + (angles[YAW] - before[YAW]) * scale;
	angles[PITCH] = before[PITCH] + (angles[PITCH] - before[PITCH]) * scale;
}

static inline float
PP_ADSAngleDelta(float angle)
{
	angle = fmodf(angle, 360.0f);
	if (angle > 180.0f) angle -= 360.0f;
	if (angle < -180.0f) angle += 360.0f;
	return angle;
}

/* Ladder tilt and ADS both hold the camera away from level. Start the
 * return only after the last of them ends, from the actual camera pitch
 * after ladder free-aim has removed its offset. */
static inline void
PP_UpdateGameBirdLevel(pp_ads_level_t *state, vec3_t angles, qboolean ads,
	qboolean on_ladder, qboolean enabled, qboolean manual_pitch, float delta_pitch,
	float seconds, float duration)
{
	qboolean aiming = ads || on_ladder;

	if (!enabled || !isfinite(duration) || duration <= 0)
	{
		memset(state, 0, sizeof(*state));
		return;
	}

	delta_pitch = PP_ADSAngleDelta(delta_pitch);
	manual_pitch = manual_pitch || state->manual_pitch_pending;
	state->manual_pitch_pending = false;
	if (state->was_aiming && !aiming && !manual_pitch)
	{
		state->active = true;
		state->start_pitch = angles[PITCH];
		state->target_pitch = angles[PITCH] +
			PP_ADSAngleDelta(-delta_pitch - angles[PITCH]);
		state->delta_pitch = delta_pitch;
		state->elapsed = 0;
	}
	state->was_aiming = aiming;
	if (aiming || manual_pitch ||
		fabsf(PP_ADSAngleDelta(delta_pitch - state->delta_pitch)) > 0.01f)
	{
		state->active = false;
	}
	if (state->active)
	{
		float fraction;
		state->elapsed += Q_max(seconds, 0.0f);
		fraction = Q_clamp(state->elapsed / duration, 0.0f, 1.0f);
		angles[PITCH] = state->start_pitch +
			(state->target_pitch - state->start_pitch) * fraction;
		if (fraction >= 1.0f) state->active = false;
	}
}

#endif
