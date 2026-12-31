#!/usr/bin/env python3
"""Capture the live pilot view or a parked vehicle in the two test ranges.

Uses an isolated release copy with the opt-in host QA controls. In the pilot
view the camera hook changes the look angle at the seated pilot's position.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import time

from qa_controls import compile_controls, FileControls

ROOT = Path(__file__).resolve().parents[2]
EXTERIORS = {
    # Camera position and angles in each mission's coordinates.
    'tank': (89, -1211, 76, 19, -136.3),
    'helicopter': (634, -1201, 71, 13, -35.7),
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--source', type=Path, default=ROOT / 'release')
    p.add_argument('--package', type=Path, help='Override the base PK3 for a baseline run')
    p.add_argument('--mission-pack', type=Path, help='Matching archived test PK3 for a baseline')
    p.add_argument('--exterior', choices=EXTERIORS, help='Capture a parked vehicle instead of boarding')
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--renderer', choices=['gl1', 'gl3', 'soft'], default='gl1')
    p.add_argument('--size', choices=['1280x800', '640x480'], default='1280x800')
    args = p.parse_args()
    kind = args.exterior or 'helicopter'
    mission = f'operation-{kind}-test.pk3'
    width, height = (int(n) for n in args.size.split('x'))
    source = args.source.resolve()
    out = args.output.resolve()
    out.mkdir(exist_ok=False, parents=True)
    runtime = out / 'runtime'
    base = runtime / 'baseq2'
    base.mkdir(parents=True)
    shots = out / 'screenshots'
    shots.mkdir()
    for name in ('quake2', f'ref_{args.renderer}.so', 'baseq2/game.so'):
        shutil.copy2(source / name, runtime / name)
    shutil.copy2(args.mission_pack or ROOT / 'tests/fixtures/maps' / mission, base / mission)
    package = base / 'plastic-platoon.pk3'
    shutil.copy2(args.package or source / 'baseq2' / package.name, package)
    shutil.copytree(source / 'baseq2/tuning', base / 'tuning')
    shim, offsets = compile_controls(source, out, [ROOT / 'tests/input/projectiles_game.c'],
                                     ['PP_PROJECTILE_QA'])
    commands = out / 'controls.txt'
    commands.write_text('')
    log = out / 'console.log'
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy',
               LIBGL_ALWAYS_SOFTWARE='1', LP_NUM_THREADS='2', XDG_CACHE_HOME=str(runtime / 'cache'),
               PP_COLOR_CONTROLS=str(commands), LD_PRELOAD=str(shim), **offsets)
    settings = dict(vid_renderer=args.renderer, vid_fullscreen=0, r_mode=-1,
                    r_customwidth=width, r_customheight=height, r_vsync=0, vid_maxfps=90,
                    cl_maxfps=90, s_initsound=0, cheats=1, crosshair=0, r_hudscale=0, scr_showpause=0,
                    cl_gamebird_autolevel=0, con_notifytime=0, cl_aimassist=0, in_grab=0,
                    maxclients=1, coop=0, deathmatch=0, singleplayer=1, skill=0)
    launch = [str(runtime / 'quake2'), '-portable', '-datadir', str(runtime)]
    for k in ('vid_renderer', 'vid_fullscreen', 'r_mode', 'r_customwidth', 'r_customheight', 's_initsound'):
        launch += ['+set', k, str(settings[k])]
    cfg = ''.join(f'set {k} "{v}"\n' for k, v in settings.items())
    (base / 'cockpit.cfg').write_text(cfg + f'map pp_{kind}_test\n')
    launch += ['+exec', 'cockpit.cfg']
    report = dict(renderer=args.renderer, package_sha256=digest(package), mission_sha256=digest(base / mission),
                  size=args.size, completed=False, views={})
    with log.open('w') as stream:
        game = subprocess.Popen(launch, cwd=runtime, env=env, stdout=stream, stderr=subprocess.STDOUT)
        qa = FileControls(commands, log, game)

        def camera():
            return qa.record('camera_state', 'PP_QA_CAMERA ')

        def pilot():
            player = qa.state()['clients'][0]
            return player['spawned'] and player['pm_type'] == 4 and player['gunindex'] == 0

        def look(pitch):
            xyz = camera()['origin']
            qa.action('camera_pose ' + ' '.join(map(str, (*xyz, pitch, 90))))
            time.sleep(.35)
            qa.wait(lambda: abs(camera()['view'][0] - pitch) < .05, f'pilot pitch {pitch}', 4)

        def screenshot(name):
            before = set((base / 'scrnshot').glob('*.png'))
            qa.console('screenshot png')
            image = qa.wait(lambda: next(iter(set((base / 'scrnshot').glob('*.png')) - before), None), name)
            qa.wait(lambda: image.read_bytes().endswith(b'IEND\xaeB`\x82'), name + ' completion')
            shutil.copy2(image, shots / (name + '.png'))
            report['views'][name] = dict(camera=camera(), sha256=digest(image))
            print(name, report['views'][name]['camera'], flush=True)

        try:
            qa.wait(lambda: qa.state()['clients'][0]['spawned'], 'map start', 60)
            qa.action('clientcmd 0 god')
            qa.action('clientcmd 0 notarget')
            if args.exterior:
                pose = EXTERIORS[kind]
                qa.console('set cl_gun 0')
                time.sleep(1.2)  # Let the spawn effect fade before freezing the range.
                qa.console('set paused 1')
                time.sleep(.4)
                qa.action('camera_pose ' + ' '.join(map(str, pose)))
                qa.wait(lambda: abs(camera()['origin'][0] - pose[0]) < 1, 'exterior camera', 5)
                time.sleep(.4)
                screenshot(kind)
            else:
                qa.console('cl_bench_pose 0 744 -1374 24 0 90')
                qa.wait(lambda: abs(camera()['origin'][0] - 744) < 1, 'beside the aircraft', 8)
                time.sleep(.4)
                qa.console('+use')
                qa.wait(pilot, 'boarding the helicopter', 6)
                qa.console('-use')
                time.sleep(.6)
                screenshot('seat')
                look(18)
                screenshot('instruments')
                look(66)
                screenshot('chin')
                look(18)
                qa.console('+moveup')
                qa.console('+forward')
                qa.wait(lambda: camera()['origin'][2] > 230, 'takeoff', 8)
                qa.console('set paused 1')
                time.sleep(.25)
                if not pilot() or camera()['origin'][1] < -1200:
                    raise RuntimeError('Pilot did not climb and accelerate')
                screenshot('climb')
                qa.console('-moveup')
                qa.console('-forward')
            qa.console('quit')
            if game.wait(timeout=10):
                raise RuntimeError('Game process failed')
            report['completed'] = True
        finally:
            if game.poll() is None:
                game.terminate()
                game.wait(timeout=10)
            (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    # Only the temporary engine copy is disposable. Preserve failed runs for
    # diagnosis and keep the captures, console log and package hashes for review.
    if report['completed']:
        shutil.rmtree(runtime)


if __name__ == '__main__':
    main()
