/* Exercise the SDL2 event latch and frame transition without a window or pad. */
#include <assert.h>
#include "../../src/client/input/sdl2.c"

client_static_t cls;
static cvar_t paused;
cvar_t *cl_paused = &paused;
static int event_pad, presses[2][K_LAST], releases[2][K_LAST];
static int split_menu;
static int devices[2];

void Key_SetEventGamepadIndex(int index) { event_pad = index; }
void Key_Event(int key, qboolean down, qboolean special)
{
	assert(event_pad >= 0 && event_pad < 2 && special);
	if (down)
		presses[event_pad][key]++;
	else
		releases[event_pad][key]++;
}
qboolean SS_IsMenuInputActiveForDevice(int device) { return device == split_menu; }
qboolean SS_IsSessionActive(void) { return false; }
ss_local_player_t *SS_GetSlot(int slot) { return NULL; }
qboolean SS_ShouldCaptureGameplayDevice(int device) { return false; }
void SS_SetDeviceAxis(int device, ss_axis_t axis, int value) { assert(0); }
Sint16 SDL_GameControllerGetAxis(SDL_GameController *pad, SDL_GameControllerAxis axis)
{
	return axis == SDL_CONTROLLER_AXIS_LEFTY ? -27123 : 0;
}

int main(void)
{
	registered_controllers[0] = controller = (SDL_GameController *)&devices[0];
	registered_controllers[1] = (SDL_GameController *)&devices[1];
	cls.key_dest = key_menu;
	paused.value = 1;
	for (int i = 0; i < 120; ++i)
	{
		/* A full tilt followed by noisy values on both sides of 16896. */
		int value = i == 0 ? 32767 : (i % 2 ? 16000 : 17500);
		IN_MenuStickAxis(0, SDL_CONTROLLER_AXIS_LEFTY, value);
		IN_MenuStickAxis(1, SDL_CONTROLLER_AXIS_LEFTY, value);
		IN_UpdateGamepadAxes();
	}
	for (int pad = 0; pad < 2; ++pad)
	{
		assert(presses[pad][K_DOWNARROW] == 1);
		assert(releases[pad][K_DOWNARROW] == 0);
	}
	IN_MenuStickAxis(0, SDL_CONTROLLER_AXIS_LEFTY, 0);
	IN_MenuStickAxis(0, SDL_CONTROLLER_AXIS_LEFTY, 26000);
	IN_MenuStickAxis(0, SDL_CONTROLLER_AXIS_LEFTY, -32768);
	assert(presses[0][K_DOWNARROW] == 2 && releases[0][K_DOWNARROW] == 2);
	assert(presses[0][K_UPARROW] == 1 && releases[1][K_DOWNARROW] == 0);
	IN_MenuStickAxis(0, SDL_CONTROLLER_AXIS_RIGHTX, 30000);
	assert(presses[0][K_RIGHTARROW] == 0);
	IN_MenuStickAxis(0, SDL_CONTROLLER_AXIS_LEFTX, 30000);
	assert(presses[0][K_RIGHTARROW] == 1);

	/* Player one returns to gameplay while player two still has a menu. */
	cls.key_dest = key_game;
	paused.value = 0;
	split_menu = 3;
	IN_UpdateGamepadAxes();
	assert(joystick_left_y == -27123);
	assert(releases[0][K_UPARROW] == 1 && releases[0][K_RIGHTARROW] == 1);
	assert(releases[1][K_DOWNARROW] == 0);
	split_menu = 0;
	IN_UpdateGamepadAxes();
	assert(releases[1][K_DOWNARROW] == 1);
	puts("SDL2 menu stick transitions passed");
	return 0;
}
