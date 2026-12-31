/* Exercise real SDL2 controller discovery and button events on four virtual
 * devices, without opening physical input devices attached to the test host. */
#include <SDL2/SDL.h>
#include <assert.h>
static int pads[4];
#define SDL_NumJoysticks() 4
#define SDL_JoystickOpen(i) SDL_JoystickOpen(pads[i])
#define SDL_IsGameController(i) SDL_IsGameController(pads[i])
#define SDL_GameControllerOpen(i) SDL_GameControllerOpen(pads[i])
#include "../../src/client/input/sdl2.c"
#undef SDL_NumJoysticks
#undef SDL_JoystickOpen
#undef SDL_IsGameController
#undef SDL_GameControllerOpen

void Com_Printf(const char *fmt, ...) {}
const char *FS_GetNextRawPath(const char *last) { return NULL; }
client_static_t cls;
cvar_t *Cvar_Get(const char *name, const char *value, int flags)
{
	static cvar_t enabled = {.value = 1};
	static cvar_t disabled;
	return strcmp(name, "in_initjoy") ? &disabled : &enabled;
}

static void
set_defaults(void)
{
	static cvar_t setting;
	joy_labels = joy_confirm = joy_trigger = &setting;
	gyro_mode = gyro_space = gyro_local_roll = gyro_yawsensitivity = &setting;
	gyro_pitchsensitivity = gyro_tightening = gyro_smoothing = &setting;
	gyro_smoothing_window = gyro_acceleration = gyro_accel_multiplier = &setting;
	gyro_accel_lower_thresh = gyro_accel_upper_thresh = &setting;
	gyro_calibration_a = gyro_calibration_x = gyro_calibration_y = gyro_calibration_z = &setting;
}

static void
check_event(int slot, int button, int pressed)
{
	SDL_Event event;
	int matched = 0;
	while (SDL_PollEvent(&event))
	{
		if (event.type == SDL_CONTROLLERBUTTONDOWN || event.type == SDL_CONTROLLERBUTTONUP)
		{
			assert(IN_FindGamepadIndexByInstanceId(event.cbutton.which) == slot);
			/* SDL2 can release the opposite half-axis at neutral. */
			if (event.cbutton.state == SDL_RELEASED &&
				(pressed || event.cbutton.button != button)) continue;
			assert(event.cbutton.button == button && event.cbutton.state == pressed);
			matched++;
		}
	}
	assert(matched == 1);
}

static void
exercise(int slot)
{
	SDL_GameController *pad = registered_controllers[slot];
	SDL_Joystick *joy = SDL_GameControllerGetJoystick(pad);
	const int buttons[] = {
		SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_A,
		SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_Y,
		SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
		-1, -1, SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_START
	};
	const int dirs[] = {
		SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
		SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN
	};
	for (int i = 0; i < 10; i++)
	{
		if (buttons[i] < 0) continue;
		for (int pressed = 1; pressed >= 0; pressed--)
		{
			assert(!SDL_JoystickSetVirtualButton(joy, i, pressed));
			check_event(slot, buttons[i], pressed);
		}
	}
	for (int i = 0; i < 4; i++)
	{
		assert(!SDL_JoystickSetVirtualAxis(joy, i / 2, i % 2 ? 32767 : -32768));
		check_event(slot, dirs[i], 1);
		assert(!SDL_JoystickSetVirtualAxis(joy, i / 2, 0));
		check_event(slot, dirs[i], 0);
	}
	assert(!SDL_JoystickSetVirtualAxis(joy, 0, -32768));
	check_event(slot, SDL_CONTROLLER_BUTTON_DPAD_LEFT, 1);
	assert(!SDL_JoystickSetVirtualAxis(joy, 1, 32767));
	check_event(slot, SDL_CONTROLLER_BUTTON_DPAD_DOWN, 1);
	assert(SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT));
	assert(!SDL_JoystickSetVirtualAxis(joy, 0, 0));
	check_event(slot, SDL_CONTROLLER_BUTTON_DPAD_LEFT, 0);
	assert(!SDL_JoystickSetVirtualAxis(joy, 1, 0));
	check_event(slot, SDL_CONTROLLER_BUTTON_DPAD_DOWN, 0);
}

int main(void)
{
	SDL_VirtualJoystickDesc snes = {
		.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION,
		.type = SDL_JOYSTICK_TYPE_UNKNOWN, .naxes = 2, .nbuttons = 10,
		.vendor_id = 0x081f, .product_id = 0xe401, .name = "USB gamepad           "
	};
	set_defaults();
	assert(!SDL_Init(SDL_INIT_GAMECONTROLLER));
	pads[0] = SDL_JoystickAttachVirtualEx(&snes);
	pads[1] = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 15, 1);
	pads[2] = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 15, 1);
	snes.name = "USB gamepad";
	pads[3] = SDL_JoystickAttachVirtualEx(&snes);
	for (int i = 0; i < 4; i++) assert(pads[i] >= 0);
	IN_Controller_Init(false);
	assert(IN_GetDetectedGamepadCount() == 4);
	for (int i = 0; i < 4; i++)
	{
		assert(IN_GetDetectedGamepadId(i) == SDL_JoystickGetDeviceInstanceID(pads[i]));
		const qboolean digital = i == 0 || i == 3;
		assert(Key_IsGameBirdPad(i) == digital);
		assert(!strcmp(Key_KeynumToString_Joy(K_BTN_WEST, i), digital ? "North" : "BTN_WEST"));
		assert(!strcmp(Key_KeynumToString_Joy(K_BTN_NORTH, i), digital ? "West" : "BTN_NORTH"));
	}
	while (SDL_PollEvent(NULL)) SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
	exercise(0);
	exercise(3);
	SDL_Joystick *analog = SDL_GameControllerGetJoystick(registered_controllers[1]);
	assert(!SDL_JoystickSetVirtualAxis(analog, 0, 15000));
	SDL_GameControllerUpdate();
	assert(SDL_GameControllerGetAxis(registered_controllers[1], SDL_CONTROLLER_AXIS_LEFTX) == 15000);
	for (int i = 0; i < 4; i++) SDL_GameControllerClose(registered_controllers[i]);
	for (int i = 3; i >= 0; i--) assert(!SDL_JoystickDetachVirtual(pads[i]));
	SDL_Quit();
	puts("SDL2 USB SNES pads on ports 1 and 4 and a native analog stick passed");
	return 0;
}
