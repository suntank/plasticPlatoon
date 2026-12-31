"""Photograph the legacy and installed insects in isolated GL3 range sessions."""

import json
import math
import os
from pathlib import Path
import shutil
import subprocess
import time
from zipfile import ZipFile

import qa_controls

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build/insect-review"
RANGE = "operation-helicopter-test.pk3"
BUGS = {"ant": 320, "spider": -320}
MODELS = {
    f"models/monsters/{bug}/{asset}"
    for bug in BUGS
    for asset in ("tris.md2", "skin.png", "colors/tris_red.png")
}


def controls(out):
    # Reuse the test controller's pose and render probes in the temporary
    # QA build, targeting actual live insects and leaving their models intact.
    inputs = out / "tests/input"
    inputs.mkdir(parents=True)
    for name in ["color_variants_game.c", "color_variants_runtime.c"]:
        src = (ROOT / "tests/input" / name).read_text()
        src = src.replace("../../src/", str(ROOT / "src") + "/")
        if name.endswith("_game.c"):
            start = src.index("if(!e->classname||strncmp(e->classname,")
            end = src.index("changed++;", start)
            src = (
                src[:start]
                + """if(!e->classname||strcmp(e->classname,kind))continue;
            e->nextthink=0;e->s.frame=frame;VectorClear(e->velocity);
            """
                + src[end:]
            )
        else:
            for bug, path in zip(BUGS, ["tris", "tall/tris"]):
                src = src.replace(f"models/monsters/soldier/{path}.md2", f"models/monsters/{bug}/tris.md2")
        (inputs / name).write_text(src)
    old = qa_controls.ROOT
    try:
        qa_controls.ROOT = out
        return qa_controls.compile_controls(
            ROOT / "release",
            out,
            [ROOT / "tests/input/projectiles_game.c"],
            ["PP_PROJECTILE_QA", "PP_SOLDIER_QA"],
        )
    finally:
        qa_controls.ROOT = old


def run(legacy=False, smoke=False):
    out = BUILD / ("installed-check" if smoke else "current" if legacy else "proposed")
    out.mkdir(exist_ok=False)
    runtime = out / "runtime"
    base = runtime / "baseq2"
    base.mkdir(parents=True)
    source = ROOT / "release"
    for file in ["quake2", "ref_gl3.so", "baseq2/game.so"]:
        shutil.copy2(source / file, runtime / file)
    shutil.copytree(source / "baseq2/tuning", base / "tuning")
    shutil.copy2(ROOT / 'tests/fixtures/maps' / RANGE, base / RANGE)
    package = base / "plastic-platoon.pk3"
    if legacy:
        with ZipFile(source / "baseq2" / package.name) as before, ZipFile(package, "w") as after:
            assert MODELS.issubset(before.namelist())
            for info in before.infolist():
                path = info.filename
                data = (BUILD / "legacy/baseq2" / path).read_bytes() if path in MODELS else before.read(info)
                after.writestr(info, data)
    else:
        shutil.copy2(source / "baseq2" / package.name, package)
    library, offsets = controls(out)
    control, log = out / "controls.txt", out / "console.log"
    control.write_text("")
    env = dict(
        os.environ,
        SDL_VIDEODRIVER="offscreen",
        SDL_AUDIODRIVER="dummy",
        LIBGL_ALWAYS_SOFTWARE="1",
        LP_NUM_THREADS="2",
        LD_PRELOAD=str(library),
        PP_COLOR_CONTROLS=str(control),
        XDG_CACHE_HOME=str(runtime / "cache"),
        **offsets,
    )
    settings = dict(
        vid_renderer="gl3",
        vid_fullscreen=0,
        r_mode=-1,
        r_customwidth=960,
        r_customheight=600,
        r_vsync=0,
        vid_maxfps=60,
        cl_maxfps=60,
        s_initsound=0,
        cheats=1,
        cl_gun=0,
        fov=65,
        crosshair=0,
        r_hudscale=0,
        scr_showpause=0,
        scr_centertime=0,
        cl_blend=0,
        cl_gamebird_autolevel=0,
        con_notifytime=0,
        cl_aimassist=0,
        in_grab=0,
        maxclients=1,
        coop=0,
        deathmatch=0,
        singleplayer=1,
        skill=0,
    )
    launch = [str(runtime / "quake2"), "-portable", "-datadir", str(runtime)]
    for k in list(settings)[:5] + ["s_initsound"]:
        launch += ["+set", k, str(settings[k])]
    cfg = "".join(f'set {k} "{v}"\n' for k, v in settings.items())
    (base / "review.cfg").write_text(cfg + "map pp_helicopter_test\n")
    launch += ["+exec", "review.cfg"]
    report = {}
    with log.open("w") as stream:
        game = subprocess.Popen(launch, cwd=runtime, env=env, stdout=stream, stderr=subprocess.STDOUT)
        qa = qa_controls.FileControls(control, log, game)

        def shoot(bug, label, frame, offset):
            x = BUGS[bug]
            dx, dy, dz = offset
            yaw = math.degrees(math.atan2(-dy, -dx))
            pitch = math.degrees(math.atan2(dz + 3, math.hypot(dx, dy)))
            qa.action(f"body_pose monster_{bug} {frame}")
            if label in ("three", "face", "back", "walk0"):
                qa.console(f"cl_bench_pose 0 {x + dx} {1360 + dy} {24 + dz - 32} {pitch} {yaw}")
                qa.action("clear_teleport 0")

            def ready():
                cam = qa.record("camera_state", "PP_QA_CAMERA ")
                if (
                    abs(cam["view"][0] - pitch) < 0.1
                    and abs(cam["view"][1] - yaw) < 0.1
                    and abs(cam["origin"][0] - x - dx) < 0.25
                ):
                    return cam

            camera = qa.wait(ready, "camera", 6)
            path = f"models/monsters/{bug}/tris.md2"

            def actor():
                rows = qa.record("body_render", "PP_BODY_RENDER ")["bodies"]
                return next((b for b in rows if b["model"] == path and b["frame"] == frame), None)

            pose = qa.wait(actor, "pose", 6)
            time.sleep(0.18)
            key = f"{bug}-{label}"
            report[key] = dict(camera=camera, body=pose)
            print(key, pose, flush=True)
            prev = set((base / "scrnshot").glob("*.png"))
            qa.console("screenshot png")
            shot = qa.wait(lambda: next(iter(set((base / "scrnshot").glob("*.png")) - prev), None), label)
            qa.wait(lambda: shot.read_bytes().endswith(bytes.fromhex("49454e44ae426082")), label + " png")
            shutil.copy2(shot, out / (key + ".png"))

        try:
            qa.wait(lambda: qa.state()["clients"][0]["spawned"], "range loaded", 60)
            qa.action("observer 0")
            qa.action("clientcmd 0 god")
            qa.action("clientcmd 0 notarget")
            for bug, x in BUGS.items():
                qa.console(f"spawnentity monster_{bug} {x} 1360 64 0 0 0 0")
                time.sleep(0.7)
                ant = bug == "ant"
                shoot(bug, "three", 0, (59, -69, 36) if ant else (113, -118, 56))
                shoot(bug, "face", 35, (83, -31, 45) if ant else (146, -28, 24))
                if smoke:
                    continue
                shoot(bug, "back", 0, (-54, -68, 60) if ant else (-98, -106, 118))
                for i, frame in enumerate([*range(8, 20), *range(32, 40)]):
                    shoot(bug, "walk" + str(i), frame, (61, -85, 37) if ant else (111, -134, 67))
            qa.console("quit")
            assert game.wait(timeout=10) == 0
        finally:
            if game.poll() is None:
                game.terminate()
                game.wait(timeout=10)
    (out / "report.json").write_text(json.dumps(report, indent=2))
    shutil.rmtree(runtime)


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--legacy", action="store_true")
    mode.add_argument("--smoke", action="store_true")
    run(**vars(parser.parse_args()))
