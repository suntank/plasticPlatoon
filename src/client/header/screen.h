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
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307,
 * USA.
 *
 * =======================================================================
 *
 * Header for the 2D client stuff and the .cinf file format
 *
 * =======================================================================
 */

#ifndef CL_SCREEN_H
#define CL_SCREEN_H

/* Plastic Platoon's colormap uses a gray ramp and an RGB cube. */
enum
{
	PP_UI_SURFACE = 217,
	PP_UI_ROW = 219,
	PP_UI_FOCUS = 223,
	PP_UI_EDGE = 226,
	PP_UI_BRASS = 163
};

void	SCR_Init(void);

void	SCR_UpdateScreen(void);

void	SCR_SizeUp(void);
void	SCR_SizeDown(void);
void	SCR_CenterPrint(char *str);
void	SCR_BeginLoadingPlaque(void);
void	SCR_EndLoadingPlaque(void);

void	SCR_DebugGraph(float value, int color);

void	SCR_TouchPics(void);

void	SCR_RunConsole(void);

extern	int			sb_lines;

extern	cvar_t		*scr_viewsize;
extern	cvar_t		*crosshair;

extern	vrect_t		scr_vrect; /* position of render window */

void SCR_AddDirtyPoint(int x, int y);
void SCR_DirtyScreen(void);

void SCR_LoadImageWithPalette(char *filename, byte **pic, byte **palette,
	int *width, int *height, int *bitsPerPixel);
void SCR_PlayCinematic(char *name);
qboolean SCR_DrawCinematic(void);
void SCR_RunCinematic(void);
void SCR_StopCinematic(void);
void SCR_FinishCinematic(void);

void SCR_DrawCrosshair(void);
void SCR_DrawBloom(int x, int y, float scale, const player_state_t *ps,
	const player_state_t *previous, float lerp);
#ifdef PP_VR
void SCR_DrawEyeCrosshair(float x, float y, int width);
#endif
#define SCR_HUD_STAT_ROW_STEP 36
void SCR_DrawHUDStat(int x, int y, int icon_index, const char *label, int value,
	qboolean right_aligned, float scale);
void SCR_DrawTankReticle(const refdef_t *view, float dx, float dy);
void SCR_DrawGrenadeHUD(const player_state_t *ps, int right, int y, float scale);
void SCR_DrawSpruesHUD(const player_state_t *ps, int right, int y, float scale, qboolean compact);
qboolean SCR_MatchScoreLine(const player_state_t *ps, char *text, size_t size);
qboolean SCR_DrawObjective(const player_state_t *ps, int x, int y, int width, float scale);
void SCR_DrawTeamScores(const player_state_t *ps, int x, int y, int width, float scale);
void SCR_DrawLoadoutHUD(const player_state_t *ps, int slot, int x, int y, float scale);
void SCR_DrawRescueHUD(const player_state_t *ps, int local_player,
	int x, int y, int w, int h, float scale);
void SCR_DrawRespawnHint(const player_state_t *ps, qboolean gamepad, int x, int y, int w, int h);
void SCR_DrawVehicleHint(const player_state_t *ps, int local_player,
	int x, int y, int w, int h, float scale);

float SCR_GetHUDScale(void);
float SCR_GetConsoleScale(void);
float SCR_GetMenuScale(void);

#endif
