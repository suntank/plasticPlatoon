# Plastic Platoon VR for Meta Quest 2

This experimental arm64 build uses OpenXR, SDL2 and the GLES3 renderer. The
debug APK contains the original Plastic Platoon game data. You do not need a
Quake II installation. Test on a trusted LAN with a matching Plastic Platoon
PC build. The Quest client supports one local player.

## Try the APK

Enable Developer Mode and authorize USB debugging on the headset. Install
`PlasticPlatoonVR-debug.apk` through SideQuest or use Android Platform Tools.

```sh
adb install -r PlasticPlatoonVR-debug.apk
```

Open **Plastic Platoon VR** from **Unknown Sources**. On first run the app
copies about 129 MiB of packaged data into its own Android files directory.
Allow space for both copies. Updates signed with the same key refresh changed
game files and retain saves and settings. A locally rebuilt APK usually has
a different debug key. Back up your saves before uninstalling an earlier build.

### Deploy over Wi-Fi from Linux

Use a trusted private LAN. Meta's USB-assisted ADB mode uses unencrypted TCP
port 5555. Never forward it through your router. Enable Developer Mode, connect
the awake headset to Wi-Fi and attach it to this PC with a USB data cable.
For the USB debugging prompt, select **Always allow from this computer**.
From the project root, run `python3 android/quest.py setup`. It checks the
USB headset, enables wireless ADB, verifies the wireless connection and saves
the serial and address in `~/.android/plastic-platoon-quest.json`.

Unplug USB, then use these commands as needed.

```sh
python3 android/quest.py check           # Reconnect and verify without installing
python3 android/quest.py install         # Update from build/android, retaining saves
python3 android/quest.py install --launch
```

The helper uses the existing APK. Rebuild it first to pick up source changes.
If the headset is unreachable, wake it and check Wi-Fi. A reboot can turn
off wireless ADB. Repeat USB setup after that or after an IP change. A DHCP
reservation on the main router can keep the address stable. To turn off TCP
debugging, run `adb -s HEADSET_IP:5555 usb` using the address printed by setup.

### Play in VR

Start with **New game / saves**. Face forward when entering play. Look around
with the headset and point the right Touch controller to aim. The left stick
moves relative to your headset, even while you point to one side. Physical
movement lets you lean a short distance. Stick movement still uses the desktop
speeds. Walking across a room does not move your character.

Under **Options & controls**, choose **VR aim source** to use Right Touch
(default), Left Touch or Headset. The selected Touch controller holds the
equipped item. The other hand closes when you squeeze its grip. Headset
mode uses the original first-person models. Button mappings stay the same.
**VR turning** defaults to Smooth. Adjust **VR turn speed** from 30° to 240°
per second. Select Snap to use **VR snap angle** in 5° steps from 0° to 90°.
A snap angle of 0° disables stick turns. **VR resolution** adjusts both eyes from
60% to 100% in 5% steps without restarting. Try a lower setting if the
game stutters. The menus and zoom panel keep their own resolution.

| Default Touch control | Action |
| --- | --- |
| Either stick in menus | Navigate, returning to center between steps |
| A or right trigger in menus | Confirm |
| B in menus or left menu button | Back or pause |
| Left stick | Move relative to your facing direction |
| Right stick left or right | Turn smoothly at up to 120° per second by default |
| Right stick straight up or down | Previous or next item, or change zoom while scoped |
| A / B | Jump / crouch |
| X / Y | Use or grab a ladder / scores |
| Left / right trigger | Cycle grenades / fire (swing the tracked knife instead) |
| Left / right grip | Hold to aim / quick grenade |
| Left / right stick click | Walk / activate a charged multiplayer ultimate |

Menus, scoreboards and the Quartermaster stay in place when you move your
head. Face the direction you want to read them before opening a menu.
Recenter the headset to place the panel in front of you again.

Select a text or number field with A or the right trigger. Navigate the
on-screen keyboard with either stick. **SP** adds a space and **CAPS**
switches case. Press Y to delete a character. On the number pad the first
digit replaces the previous value. Select an arrow or **DEL** to edit the
existing number instead.
Choose **SAVE** to apply the change or B to discard the draft. Chat uses
**SEND** and the console uses **RUN**.

To change items or zoom, start at center and push the right stick at least
85% of the way up or down. After moving the stick sideways to turn, let it
return to center before switching. This applies to both smooth and snap turns.

With the knife equipped, make a short swing with your selected aiming hand.
The model follows your hand. Let it slow down between swings. The game uses
the usual knife attack speed and ignores swings during recovery. In headset
aim mode (`vr_aim_hand 0`), use the attack button.

Hold the left grip and move your free hand in front of the firing hand to
brace the weapon. Your aim follows the line between your hands. ADS uses
the equipped weapon's movement and accuracy settings. If you lose tracking
on the support hand, you can keep aiming one-handed.

Face a ladder, move close, and press X. Push the left stick forward to climb
and pull it back to descend. Press X again to let go, or A to jump off.
Press the left trigger to cycle through the throwable types you have in stock.
To rebind it, choose **Cycle Throwables** under **Gamepad Buttons**.

The archived settings are `vr_aim_hand` (0 headset, 1 right, 2 left),
`vr_turn_mode` (0 smooth, 1 snap), `vr_turn_speed` (default 120),
`vr_snapturn_angle` (default 30) and `vr_render_scale` (default 100).
Gamepad remaps also affect Touch buttons. If a controller loses position
tracking, its hand disappears. Losing the selected controller's orientation
temporarily switches aim to the headset. Ladders and mounted positions use
headset aim. Underwater, look where you want to swim between shots. The
held model stays visible and firing follows the controller. Flashes follow
the tracked hand, including the second hand with dual pistols.

Two arcs beside the reticle spread apart as bloom builds and close as
accuracy recovers. Multiplayer requires a server that sends bloom updates.

Each hand uses its own controller's grip position and pointing direction.
With the Grappling Hook equipped, point and tap X to fire the hook. If the
controller misses and you aren't firing, the hook tries the direction you're
looking. The pull starts when the hook catches. Tap X again to cancel the
shot or drop the rope early.

In Zombies, aim at scenery with your controller and tap X for the
**Climbing Claw**. Stay grounded for one second while it winds up.
Tap X again to cancel or release. Equipping **Tentacles** removes
the windup and lets you grab survivors or vehicles.

The circular zoom view opens at 2× on first use. Flick the right stick up
or down to step between 2×, 3× and 5×, returning to center between steps.
**Options → Sniper zoom** remembers the selected level (`vr_scope_level`
0–2). Stick zoom follows the existing `cl_scope_wheel` setting.

**Options → VR scope stabilization** smooths small Touch movements while
zoomed. Try the default 60%, or set it to 0% to compare raw tracking
(`vr_scope_stabilization` 0–100). Larger movements remain responsive.
Headset aiming and peripheral vision stay at normal tracking speed.

Use X to board or exit a vehicle when prompted. The jeep camera follows
steering while allowing you to look around. The tank's controls keep
steering separate from Touch aim. The gold arrow shows where pushing the
left stick forward will take you. Move the stick straight sideways to pivot.

The helicopter uses headset steering. The cockpit turns with the aircraft
and stays level through banks. The left dial shows ground speed and the
right dial shows climb or descent. Look down between them through the lower
window to see the ground. Use A to rise and B to descend. Land
before exiting.

In deathmatch, press the right trigger to respawn or the left controller's
Menu button to shop while the match continues. In the Quartermaster, use
the grips to change tabs, either stick to move, and A to select. Press B
to return to the scoreboard or Menu to respawn. After a round, Menu marks
you ready instead. Servers with forced respawns skip the mid-match shop.

## Test a shared match

To join a split-screen host, have the PC or Game Bird players choose
**Multiplayer → split-screen**, keep **allow LAN** on and start their
match. On the Quest, use **Multiplayer → local → find LAN servers**.
The headset takes one of the LAN seats shown in the host lobby.

1. On the PC, start a LAN match from Multiplayer or run a dedicated server
   from the Linux release directory with the command below.
2. On the headset choose **Multiplayer → local → find LAN servers** and
   select the PC. Use the same Wi-Fi network and allow UDP 27910 on the
   host's private network. Network isolation can prevent discovery.
3. Join with the PC client as well. In the server console, `status` should
   show one entry per player. Check movement, respawning, menus and reconnects.

```sh
./q2ded -portable +set deathmatch 1 +set maxclients 4 +map pp_tile_tide
```

If the PC doesn't appear, choose **Join by IP** in the server list. Use
either stick to highlight a key and A to enter the PC's IPv4 address.
Select **JOIN**. The default port is 27910. For a custom port, enter the
full address, for example `192.168.1.20:27911`. The keypad remembers the
last address you submitted. **CLEAR** starts a new entry and **B** cancels.

When hosting through **Configure LAN**, highlight **Max Players** and move
either stick left or right to change it by one slot.

## First headset check

* In a quiet area of the first mission, hold the controller still and turn
  your head. The reticle should stay on the same point while it is in view.
  Walk forward while pointing to the side, then test smooth and snap turns.
* Lean toward a nearby wall. Check that the eyes stay aligned. Recenter the
  headset, pause and resume, then make sure no held menu button activates
  an in-game action.
* Put the headset to sleep while playing locally. Wake it and check that
  movement and sound return. Repeat with the pause menu open. The menu
  should stay open and the mission should remain paused until you close it.
* Join a PC match, respawn, disconnect and try the saved **Join by IP** entry.
  Check positional sound and frame pacing on both small and large maps.

For launch diagnostics use `adb logcat | grep -E 'Plastic Platoon|OpenXR|SDL'`.
Check the OpenXR stereo dimensions, renderer initialization and map load.
If Android replaces the EGL context on wake, the client restarts video
and recreates the OpenXR session. Check the log for a second renderer startup.

## Build from source

Use a Linux host with the [desktop build prerequisites](../README.md),
JDK 21, Android SDK platform 34, Build Tools 35.0.0 and NDK r26b
(26.1.10909125). Put `java`, `javac` and `keytool` on PATH. Set
`ANDROID_HOME` to the SDK directory and `ANDROID_NDK_HOME` to the NDK.
Use absolute dependency paths without spaces. The following commands run
from the repository root.

```sh
export SDL_PATH="$PWD/build/deps/SDL"
export OPENXR_PATH="$PWD/build/deps/openxr"
mkdir -p build/deps
git clone --depth 1 --branch release-2.32.10 https://github.com/libsdl-org/SDL.git "$SDL_PATH"
curl -fL https://repo.maven.apache.org/maven2/org/khronos/openxr/openxr_loader_for_android/1.1.46/openxr_loader_for_android-1.1.46.aar -o build/deps/openxr.aar
echo "c2f5268dcdc461dfc5cec16317c4cb317eb22768f5a9ef576d0db17765da0466  build/deps/openxr.aar" | sha256sum -c -
unzip -q build/deps/openxr.aar -d "$OPENXR_PATH"
```

For each build, run the following commands. Set `PP_DEBUG_KEYSTORE` to
override the default `~/.android/plastic-platoon-debug.keystore`. Keep this
test signing key outside the repository. The output is a debuggable APK for
sideloading only.

```sh
make assets
(cd android && "$ANDROID_NDK_HOME/ndk-build" -j4 SDL_PATH="$SDL_PATH" OPENXR_PATH="$OPENXR_PATH")
sh tests/vr/check_android_libs.sh
python3 android/package_debug.py
sh tests/vr/run_tests.sh build/android/PlasticPlatoonVR-debug.apk
adb install -r build/android/PlasticPlatoonVR-debug.apk
```

The native library checks inspect the ABI, loader linkage and dynamic entry
points. The host tests exercise Touch aiming and movement, tracking loss,
hand placement, vehicle cameras, the server keypad, stereo projection and
culling, split-screen restrictions and installation from the signed APK.

### Test without a headset

Build the desktop release with `make` and keep the NDK and OpenXR paths above
exported. The optional Linux smoke test needs SDL2 with offscreen support,
Mesa software rendering, EGL/GLES development files and Python Pillow.
It builds a temporary VR client, simulates the OpenXR runtime and renders
the game through GLES. The full run also starts a local PC client and server.

```sh
python3 tests/vr/run_smoke.py --crossplay --vehicles --capture-dir build/vr-eyes
```

The default run exercises both eyes in Bedroom, loss and recovery of
tracking, movement, changing resolution, all three zoom levels, a stationary
menu, headset focus changes and a simulated graphics reset. `--crossplay`
adds a shared Tile Tide match over loopback. `--vehicles` exercises the
jeep, tank and helicopter on their test maps. Captures show the individual
eye images, HUD and zoom layers before compositor blending.

The gloves, hand-held props and helicopter cockpit ship in `baseq2/models/vr`.
With NumPy and Pillow installed, run `python3 tools/assets/build_vr_hands.py --write`
and `python3 tools/assets/build_vr_cockpit.py --write` to regenerate them.
Use `--verify` with either script to check the shipped files.

## Implementation and limitations

* The Android build shares the desktop source lists and game module. Only
  the client and renderer use `PP_VR`. The extra per-eye projection fields
  are local to the renderer interface. The server still receives standard
  Plastic Platoon commands using protocols 3401/3402.
* Each compositor frame advances the game once. The renderer draws the
  same scene for two independently tracked views and draws UI once on a
  transparent quad. Gameplay indicators follow the headset. Menu panels
  stay in local tracking space. One collision check limits lean to 12 world
  units while preserving the distance between the eyes.
* The controller poses drive local models. Other players see the usual
  soldier animations. Even with dual items the server receives a single
  aim direction and the usual player origin. Each eye projects the same
  world point for the reticle. The zoom panel costs one additional 512×512
  world render while active. It does not change either eye projection.
* The local pilot sees a stereo cockpit in place of the helicopter body and
  rotors. The server uses the pilot seat for visibility and aiming. If the
  aircraft drops out of a snapshot, the view stays at the server's seat position.
* Physical Quest testing remains necessary for Android startup, audio,
  controller fit, tracking, suspend/resume, LAN discovery and frame timing.
  Check the 13.9 ms frame budget at 72 Hz on large maps and while zoomed.

## Credits

The OpenXR session, frame submission, quaternion transforms and Touch input
adapt [Team Beef's Quake2Quest](https://github.com/Team-Beef-Studios/Quake2Quest/tree/d4dac8b5cdd9627f006cc62b8575c26036e90227/Projects/Android/jni/Quake2VR)
by Simon Brown and contributors, particularly `Q2VR_SurfaceView.c`,
`VrInputDefault.c` and `VrInputCommon.c`. The Quest manifest follows their
Android project. See [LICENSE](../LICENSE) and [ASSET-LICENSE.md](../ASSET-LICENSE.md).
The APK includes the SDL2 and Khronos loader licenses under `assets/licenses`.
