#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise the Quest client with real SDL2/Mesa GLES rendering on Linux.

Build the desktop release and game data first (make). Export ANDROID_NDK_HOME
and OPENXR_PATH as in android/README.md. Requires EGL/GLES development headers,
an offscreen-capable SDL2, Mesa software rendering and Pillow.

    python3 tests/vr/run_smoke.py [--crossplay] [--vehicles] [--capture-dir build/vr-eyes]

Default mode needs no network. Crossplay also runs the desktop client and
dedicated server from release/ on IPv4 loopback. All profiles are temporary.
"""
import argparse
import ctypes as ct
from pathlib import Path
import os
import shutil
import socket
import subprocess
import tempfile
import time
from contextlib import ExitStack, contextmanager

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
RELEASE = ROOT / "release"
VEHICLES = {"jeep": "pp_tank_test", "tank": "pp_tank_test", "helicopter": "pp_helicopter_test"}
CLIENT = ["+set", "vid_renderer", "gles3", "+set", "r_mode", "3",
          "+set", "s_initsound", "0", "+set", "allow_download", "0"]

# Keep the regular client/renderer rules, including platform flags. The
# simulated runtime includes vr.c itself to supply Android's SDL JNI calls.
BUILD = """
include Makefile
CLIENT_OBJS_ += tests/vr/smoke_runtime.o
CLIENT_OBJS_ += $(filter-out src/client/vr/vr.o,$(patsubst %.c,%.o,$(wildcard src/client/vr/*.c)))
release/quake2: $(CLIENT_OBJS)
release/quake2: LDLIBS += -lEGL -lGLESv2
"""


def build_client(tmp):
    if not all(os.getenv(k) for k in ("ANDROID_NDK_HOME", "OPENXR_PATH")):
        raise SystemExit("Set ANDROID_NDK_HOME and OPENXR_PATH as in android/README.md")
    ndk = Path(os.environ["ANDROID_NDK_HOME"])
    jni = next(ndk.glob("toolchains/llvm/prebuilt/*/sysroot/usr/include/jni.h"), None)
    xr = Path(os.environ["OPENXR_PATH"]) / "prefab/modules/headers/include/openxr"
    if not jni or not (xr / "openxr.h").is_file():
        raise SystemExit("Missing NDK jni.h or OpenXR loader AAR headers")
    for name in ("src", "tests", "Makefile"):
        (tmp / name).symlink_to(ROOT / name)
    # Only expose jni.h. The Android sysroot's other headers are not host headers.
    (tmp / "include").mkdir()
    (tmp / "include/jni.h").symlink_to(jni.resolve())
    (tmp / "include/openxr").symlink_to(xr.resolve())
    env = dict(os.environ, CFLAGS="-O1 -pipe -Iinclude -DPP_VR -DWL_EGL_PLATFORM")
    proc = subprocess.run(["make", "-f", "-", "-j4", "WITH_OPENAL=no", "WITH_CURL=no",
                           "QUIET=1", "release/quake2", "release/ref_gles3.so"],
                          cwd=tmp, env=env, input=BUILD, text=True, capture_output=True)
    if proc.returncode:
        raise SystemExit(proc.stdout + proc.stderr)


def mesa_device():
    # Offscreen SDL chooses the first EGL device, sometimes a hardware adapter
    # even with LIBGL_ALWAYS_SOFTWARE. Select Mesa's software device explicitly.
    egl = ct.CDLL("libEGL.so.1")
    egl.eglGetProcAddress.argtypes = [ct.c_char_p]
    egl.eglGetProcAddress.restype = ct.c_void_p
    query = egl.eglGetProcAddress(b"eglQueryDevicesEXT")
    info = egl.eglGetProcAddress(b"eglQueryDeviceStringEXT")
    if not query or not info:
        raise SystemExit("EGL device enumeration is unavailable")
    query = ct.CFUNCTYPE(ct.c_uint, ct.c_int, ct.POINTER(ct.c_void_p), ct.POINTER(ct.c_int))(query)
    info = ct.CFUNCTYPE(ct.c_char_p, ct.c_void_p, ct.c_int)(info)
    devices, count = (ct.c_void_p * 32)(), ct.c_int()
    if query(len(devices), devices, ct.byref(count)):
        for index in range(count.value):
            extensions = info(devices[index], 0x3055)  # EGL_EXTENSIONS
            if extensions and b"EGL_MESA_device_software" in extensions:
                return str(index)
    raise SystemExit("Install Mesa with an EGL software device (llvmpipe)")


def stage(path, *programs):
    for name in (*programs, "baseq2/game.so", "baseq2/plastic-platoon.pk3",
                 "baseq2/operation-sandstorm-briefing.pk3", "baseq2/operation-tile-tide.pk3",
                 "baseq2/tuning/default.json"):
        source = ROOT / 'tests/fixtures/maps' / Path(name).name if name.endswith('-test.pk3') else RELEASE / name
        if not source.is_file():
            raise SystemExit(f"Missing release/{name}. Run make first.")
        dest = path / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, dest)


@contextmanager
def launch(path, program, port, args):
    command = ["./" + program, "-portable", "+set", "ip", "127.0.0.1",
               "+set", "port", str(port), "+set", "public", "0", "+set", "logfile", "2", *args]
    with (path / "run.log").open("w") as log:
        proc = subprocess.Popen(command, cwd=path, stdin=subprocess.PIPE,
                                stdout=log, stderr=subprocess.STDOUT)
        try:
            yield proc
        finally:
            if proc.poll() is None:
                try:
                    proc.communicate(b"quit\n", timeout=4)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
            proc.stdin.close()


def wait_for(proc, path, text):
    deadline = time.monotonic() + 35
    console = path / "baseq2/qconsole.log"
    while proc.poll() is None and time.monotonic() < deadline:
        if console.exists() and text in console.read_text(errors="replace"):
            return
        time.sleep(.1)
    raise SystemExit(f"Missing {text!r} in {path.name}\n" + (path / "run.log").read_text(errors="replace"))


def check_frames(path, output, scoped=False, shop=False):
    images = {}
    views = ["left", "right"]
    if scoped:
        views.extend(["scope2x", "scope3x", "scope5x", "burst"])
    for label in [*views, "hud"] + (["shop"] if shop else []):
        with (path / (label + ".rgba")).open("rb") as image:
            size = tuple(map(int, image.readline().split()))
            images[label] = Image.frombytes("RGBA", size, image.read(), "raw", "RGBA", 0, -1)
        (path / (label + ".rgba")).unlink()
        if output:
            output.mkdir(parents=True, exist_ok=True)
            images[label].save(output / (label + ".png"))
    if images["left"].tobytes() == images["right"].tobytes():
        raise SystemExit("The two eyes rendered identical images")
    if scoped:
        lenses = [images[key] for key in ("scope2x", "scope3x", "scope5x")]
        if len({lens.tobytes() for lens in lenses}) != 3:
            raise SystemExit("Scope zoom did not change the picture")
        for lens in lenses:
            alpha = lens.getchannel("A")
            for point in ((0, 0), (511, 0), (0, 511), (511, 511), (60, 60)):
                if alpha.getpixel(point) != 0:
                    raise SystemExit("Scope corners should be transparent")
            if alpha.getpixel((256, 256)) != 255 or alpha.getpixel((256, 4)) != 255:
                raise SystemExit("Scope center and rim should be opaque")
    for label in views:
        if len(images[label].getchannel("G").getcolors()) < 16:
            raise SystemExit(f"The {label} image was blank")
    if images["hud"].getchannel("A").getextrema() != (0, 255):
        raise SystemExit("Expected a separate transparent HUD with visible UI")
    if shop and len(images["shop"].getchannel("G").getcolors()) < 16:
        raise SystemExit("The respawn shop was blank")


def smoke(tmp, scenario, captures):
    vr = tmp / "release"
    multiplayer = scenario == "tile_tide"
    with ExitStack() as processes:
        if multiplayer:
            server, desktop = tmp / "server", tmp / "desktop"
            stage(server, "q2ded")
            stage(desktop, "quake2", "ref_gles3.so")
            with ExitStack() as reserved:
                ports = []
                for _ in range(3):
                    sock = reserved.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM))
                    sock.bind(("127.0.0.1", 0))
                    ports.append(sock.getsockname()[1])
            host = processes.enter_context(launch(server, "q2ded", ports[0],
                ["+set", "maxclients", "4", "+set", "deathmatch", "1", "+map", "pp_tile_tide"]))
            wait_for(host, server, "server initialization")
            connect = ["+connect", f"127.0.0.1:{ports[0]}"]
            pc = processes.enter_context(launch(desktop, "quake2", ports[1],
                [*CLIENT, "+set", "name", "PCuser", *connect]))
            wait_for(pc, desktop, "PCuser entered the game")
            target, port = connect, ports[2]
        elif scenario in VEHICLES:
            target, port = ["+set", "vr_test_vehicle", scenario, "+map", VEHICLES[scenario]], 0
            if scenario == "tank":
                target = ["+set", "crosshair", "0", *target]
        else:
            target, port = ["+map", "pp_sandstorm_briefing"], 0

        test = processes.enter_context(launch(vr, "quake2", port,
            [*CLIENT, "+set", "name", "VRuser", "+set", "vr_aim_hand", "1", *target]))
        try:
            test.wait(timeout=75)
        except subprocess.TimeoutExpired:
            raise SystemExit("VR client timed out\n" + (vr / "run.log").read_text(errors="replace"))
        log = (vr / "run.log").read_text(errors="replace")
        if test.returncode or "VR smoke passed" not in log:
            raise SystemExit(log)
        if multiplayer:
            wait_for(pc, desktop, "VRuser entered the game")
        check_frames(vr, captures and captures / scenario, scoped=scenario == "briefing", shop=multiplayer)
        print("Tile Tide crossplay" if multiplayer else scenario.title(), "VR smoke passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--crossplay", action="store_true", help="Also test PC + VR over loopback")
    parser.add_argument("--vehicles", action="store_true", help="Also drive the jeep, tank and helicopter")
    parser.add_argument("--capture-dir", type=Path, help="Keep stereo, scope and HUD PNGs for each run")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="pp-vr-") as folder:
        tmp = Path(folder)
        os.environ.update(HOME=folder, XDG_CACHE_HOME=folder, XDG_RUNTIME_DIR=folder,
                          XDG_CONFIG_HOME=folder, XDG_DATA_HOME=folder, XDG_STATE_HOME=folder,
                          SDL_VIDEODRIVER="offscreen", SDL_AUDIODRIVER="dummy",
                          SDL_VIDEO_GL_DRIVER="libGL.so.1", SDL_OPENGL_ES_DRIVER="1",
                          EGL_PLATFORM="surfaceless", LIBGL_ALWAYS_SOFTWARE="1", LP_NUM_THREADS="2")
        os.environ["SDL_HINT_EGL_DEVICE"] = mesa_device()
        extras = ["baseq2/operation-tank-test.pk3", "baseq2/operation-helicopter-test.pk3"]
        stage(tmp / "release", *(extras if args.vehicles else []))
        build_client(tmp)
        captures = args.capture_dir
        smoke(tmp, "briefing", captures)
        if args.crossplay:
            smoke(tmp, "tile_tide", captures)
        if args.vehicles:
            for vehicle in VEHICLES:
                smoke(tmp, vehicle, captures)


if __name__ == "__main__":
    main()
