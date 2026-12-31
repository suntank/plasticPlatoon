#!/usr/bin/env python3
"""Capture the packed Sandkeep boss and friendly transport with the release engine.

The observer places both stock aircraft in the helicopter test range using
spawnentity. Freeze the boss AI for repeatable camera poses while leaving
the hover animation and spinning rotors live. Invoke its second phase to
check the skin selected by the client.
Only the isolated QA client uses the developer controls and camera positions.
"""
import argparse
from hashlib import sha256
import json
import math
import os
from pathlib import Path
import shutil
import subprocess
import time

from qa_controls import FileControls, compile_controls

ROOT = Path(__file__).resolve().parents[2]
RANGE = 'operation-helicopter-test.pk3'
AIRCRAFT = {
    'boss': ('monster_boss2', 'models/monsters/plastic_boss', 320),
    'dropship': ('misc_platoon_dropship', 'models/vehicles/platoon_dropship', -320),
}
VIEWS = {
    'front': (86, -133, 57),
    'side': (37, -159, 44),
    'rear': (-100, -166, 73),
}


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--package', type=Path, help='Captured release base package for baseline')
    parser.add_argument('--source', type=Path, default=ROOT / 'release')
    parser.add_argument('--renderer', choices=['gl3', 'gl1'], default='gl3')
    args = parser.parse_args()
    source, out = args.source.resolve(), args.output.resolve()
    out.mkdir(exist_ok=False, parents=True)
    shots = out / 'screenshots'
    shots.mkdir()
    runtime = out / 'runtime'
    base = runtime / 'baseq2'
    base.mkdir(parents=True)
    for filename in ('quake2', f'ref_{args.renderer}.so', 'baseq2/game.so'):
        shutil.copy2(source / filename, runtime / filename)
    shutil.copy2(ROOT / 'tests/fixtures/maps' / RANGE, base / RANGE)
    package = base / 'plastic-platoon.pk3'
    shutil.copy2(args.package or source / 'baseq2' / package.name, package)
    shutil.copytree(source / 'baseq2/tuning', base / 'tuning')
    library, offsets = compile_controls(
        source, out, [ROOT / 'tests/input' / f'{name}_game.c' for name in
                      ('projectiles', 'boss_helicopter', 'dropship')],
        ['PP_PROJECTILE_QA', 'PP_BOSS_QA', 'PP_DROPSHIP_QA'])
    control, log = out / 'controls.txt', out / 'console.log'
    control.write_text('')
    report = dict(passed=False, renderer=args.renderer, package_sha256=digest(package),
                  mission_sha256=digest(base / RANGE), views={})
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy',
               LIBGL_ALWAYS_SOFTWARE='1', LP_NUM_THREADS='2', LD_PRELOAD=str(library),
               PP_COLOR_CONTROLS=str(control), XDG_CACHE_HOME=str(runtime/'cache'), **offsets)
    settings = dict(vid_renderer=args.renderer, vid_fullscreen=0, r_mode=-1,
                    r_customwidth=1280, r_customheight=800, r_vsync=0, vid_maxfps=90,
                    cl_maxfps=90, s_initsound=0, cheats=1, cl_gun=0, fov=55, crosshair=0,
                    r_hudscale=0, scr_showpause=0, scr_centertime=0, cl_blend=0,
                    cl_gamebird_autolevel=0, con_notifytime=0, cl_aimassist=0, in_grab=0,
                    maxclients=1, coop=0, deathmatch=0, singleplayer=1, skill=0)
    launch = [str(runtime/'quake2'), '-portable', '-datadir', str(runtime)]
    for k in ('vid_renderer', 'vid_fullscreen', 'r_mode', 'r_customwidth', 'r_customheight', 's_initsound'):
        launch += ['+set', k, str(settings[k])]
    cfg = ''.join(f'set {k} "{v}"\n' for k, v in settings.items())
    (base/'aircraft.cfg').write_text(cfg + 'map pp_helicopter_test\n')
    launch += ['+exec', 'aircraft.cfg']
    with log.open('w') as stream:
        game = subprocess.Popen(launch, cwd=runtime, env=env, stdout=stream, stderr=subprocess.STDOUT)
        qa = FileControls(control, log, game)

        def aircraft(kind):
            plural = 'bosses' if kind == 'boss' else 'dropships'
            items = qa.record(kind+'_state', 'PP_'+kind.upper()+'_STATE ')[plural]
            return next(iter(items), None)

        def render(kind):
            return qa.record(kind+'_render', 'PP_'+kind.upper()+'_RENDER ')['entities']

        def capture(kind, name, offset):
            state = aircraft(kind)
            x, y, z = state['origin']
            center = (x-(30 if name.endswith('rear') else 14), y, z+60)
            eye = [v+d for v, d in zip(center, offset)]
            pitch = math.degrees(math.atan2(offset[2], math.hypot(*offset[:2])))
            yaw = math.degrees(math.atan2(-offset[1], -offset[0]))
            qa.console('cl_bench_pose 0 ' + ' '.join(map(str, (*eye[:2], eye[2]-32, pitch, yaw))))

            def settled():
                camera = qa.record('camera_state', 'PP_QA_CAMERA ')
                if max(abs(a-b) for a, b in zip(eye, camera['origin'])) < .2:
                    qa.action('clear_teleport 0')
                    if max(abs(camera['view'][0]-pitch), abs(camera['view'][1]-yaw)) < .2:
                        return camera

            camera = qa.wait(settled, 'camera endpoint', 5)
            time.sleep(.10)
            models = render(kind)
            prefix = AIRCRAFT[kind][1] + '/'
            body, rotor = prefix+'body.md2', prefix+'main_rotor.md2'
            by_path = {e['model']: e for e in models}
            if set(by_path) != {body, rotor} or any(e['frame'] != 0 for e in models):
                raise RuntimeError(f'Unexpected {name} render state: {models}')
            if kind == 'boss':
                skin = 'body_red_1.png' if name.startswith('damaged') else 'body_red.png'
                if (by_path[body]['skin'] != prefix+'colors/'+skin or
                        by_path[rotor]['skin'] != prefix+'colors/main_rotor_red.png'):
                    raise RuntimeError(f'Unexpected {name} boss paint: {models}')
            before = set((base/'scrnshot').glob('*.png'))
            qa.console('screenshot png')
            path = qa.wait(lambda: next(iter(set((base/'scrnshot').glob('*.png'))-before), None), name)
            qa.wait(lambda: path.read_bytes().endswith(b'IEND\xaeB`\x82'), name+' PNG')
            shutil.copy2(path, shots/(name+'.png'))
            report['views'][name] = dict(camera=camera, state=state, render=models, sha256=digest(path))
            print(name, camera['origin'], by_path[rotor]['angles'], flush=True)

        try:
            qa.wait(lambda: qa.state()['clients'][0]['spawned'], 'range loaded', 60)
            qa.action('observer 0')
            qa.action('clientcmd 0 god')
            qa.action('clientcmd 0 notarget')
            for kind, (classname, _, x) in AIRCRAFT.items():
                qa.console(f'spawnentity {classname} {x} 1360 64 0 0 0 0')
                qa.wait(lambda: aircraft(kind), 'spawn '+kind, 8)
            qa.action('boss freeze')
            time.sleep(.6)
            for kind in AIRCRAFT:
                for view, offset in VIEWS.items():
                    capture(kind, kind+'-'+view, offset)
            qa.action('boss phase')
            time.sleep(.5)
            for view in ('front', 'side'):
                capture('boss', 'damaged-'+view, VIEWS[view])
            qa.console('quit')
            if game.wait(timeout=10):
                raise RuntimeError('Engine quit abnormally')
            report['passed'] = True
        finally:
            if game.poll() is None:
                game.terminate()
                game.wait(timeout=10)
            (out/'report.json').write_text(json.dumps(report, indent=2)+'\n')
    shutil.rmtree(runtime)


if __name__ == '__main__':
    main()
