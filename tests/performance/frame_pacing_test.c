/* Frame pacing regressions over the production Qcommon_Frame().
 * Video, clock, console and client/server hooks are stubbed; the pacing is not.
 * GPL-2.0-or-later. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/common/frame.c"

jmp_buf abortframe;
int c_traces, c_brush_traces, c_pointcontents;

static qboolean vsync_active;
static float refresh_rate;
static int client_frames, server_frames;
static cvar_t cvars[10];
static unsigned cvar_count;

void Cbuf_AddText(char *text) { (void)text; }
void Cbuf_Execute(void) {}
void CL_Frame(int packetdelta, int renderdelta, int timedelta, qboolean packetframe, qboolean renderframe)
{
	(void)packetdelta;
	(void)renderdelta;
	(void)timedelta;
	(void)packetframe;
	(void)renderframe;
	++client_frames;
}
void CL_PerfAddServer(long long usec) { (void)usec; }
int CL_PerfEnabled(void) { return 0; }
static int server_state;
static float sv_fps;
int Com_ServerState(void) { return server_state; }
int SV_FPS(void) { return sv_fps >= 40 ? 40 : (sv_fps >= 20 ? 20 : 10); }
float Cvar_VariableValue(const char *name) { return strcmp(name, "sv_fps") ? 0 : sv_fps; }
void Com_Printf(const char *fmt, ...) { (void)fmt; }
void Cvar_SetValue(const char *name, float value)
{
	for (unsigned i = 0; i < cvar_count; ++i)
	{
		if (!strcmp(cvars[i].name, name))
		{
			cvars[i].value = value;
			return;
		}
	}

	assert(!"Cvar_SetValue() on an unknown cvar");
}
float GLimp_GetRefreshRate(void) { return refresh_rate; }
FILE *Q_fopen(const char *file, const char *mode) { (void)file; (void)mode; return NULL; }
qboolean R_IsVSyncActive(void) { return vsync_active; }
void SV_Frame(int usec) { (void)usec; ++server_frames; }
char *Sys_ConsoleInput(void) { return NULL; }
long long Sys_Microseconds(void) { return 0; }
int Sys_Milliseconds(void) { return 0; }
char *va(const char *format, ...) { (void)format; return NULL; }

static cvar_t *NewCvar(char *name, float value)
{
	cvar_t *var = &cvars[cvar_count++];

	var->name = name;
	var->value = value;
	return var;
}

/* The deltas left over from the previous scenario shift the phase, so the
   counts may deviate from the ideal by one frame. */
static void Pace(qboolean vsync, float refresh, int client_ideal, int server_ideal)
{
	vsync_active = vsync;
	refresh_rate = refresh;
	client_frames = server_frames = 0;

	for (int i = 0; i < 100000; ++i)
	{
		Qcommon_Frame(10);
	}

	fprintf(stderr, "vsync %s, %g Hz: %d client frames (ideal %d), %d server frames (ideal %d)\n",
		vsync ? "on" : "off", refresh, client_frames, client_ideal, server_frames, server_ideal);
	assert(abs(client_frames - client_ideal) <= 1 && abs(server_frames - server_ideal) <= 1);
}

int main(void)
{
	fixedtime = NewCvar("fixedtime", 0);
	timescale = NewCvar("timescale", 0);
	cl_maxfps = NewCvar("cl_maxfps", -1);
	cl_async = NewCvar("cl_async", 1);
	cl_timedemo = NewCvar("cl_timedemo", 0);
	vid_maxfps = NewCvar("vid_maxfps", 300);
	host_speeds = NewCvar("host_speeds", 0);
	log_stats = NewCvar("log_stats", 0);
	showtrace = NewCvar("showtrace", 0);
	dedicated = NewCvar("dedicated", 0);

	/* Without a positive refresh rate to pace to, fall back to vid_maxfps. */
	Pace(true, 0.0f, 300, 60);
	Pace(true, -1.0f, 300, 60);
	Pace(true, 60.0f, 72, 72);
	Pace(false, 0.0f, 300, 60);

	/* A local server at sv_fps 40 runs 40 frames a second even when packet
	   frames are capped lower (400 render frames: 25 ms is a whole number
	   of them). */
	vid_maxfps->value = 400;
	cl_maxfps->value = 30;
	Pace(false, 0.0f, 400, 30);
	server_state = 2;
	sv_fps = 40;
	Pace(false, 0.0f, 400, 40);
	server_state = 0;
	cl_maxfps->value = -1;
	vid_maxfps->value = 300;

	puts("All frame pacing tests passed.");
	return 0;
}
