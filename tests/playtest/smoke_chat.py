#!/usr/bin/env python3
"""Test the Linux SDL2 playtest shortcut offscreen without launching an agent.

Requires an unstripped client, SDL2 development headers and Pillow. Run with
--disabled for a release build or --unlaunched for debug without a launcher.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
MAP = 'pp_sandbox2'
NOTES = ('hud;offset', 'clip%wall')


def inputs(enabled):
    script = []
    now = 0

    def action(op, value='', delay=120):
        nonlocal now
        script.append(f'{now} {op} {value}\n')
        now += delay

    def key(name):
        action('keydown', name, 70)
        action('keyup', name)

    action('wait_active', delay=500)
    action('state', 'before')
    key('F7')
    action('state', 'open')
    if enabled:
        action('text', 'X')
        key('Escape')
        action('state', 'cancel')
        key('F12')
        for note, submit in zip(NOTES, ('Tab', 'Return')):
            key('F7')
            # A bound key must type into chat without triggering its binding.
            action('keydown', 'x')
            action('text', 'x')
            action('keyup', 'x')
            key('Backspace')
            for char in note:
                action('text', char, 15)
            key(submit)
            action('state', submit)
    action('quit')
    return ''.join(script)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--client', type=Path)
    parser.add_argument('--renderer', choices=('gl3', 'gl1', 'soft'), default='gl3')
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument('--disabled', action='store_true')
    modes.add_argument('--unlaunched', action='store_true')
    args = parser.parse_args()
    enabled = not (args.disabled or args.unlaunched)
    client = args.client or ROOT / ('release' if args.disabled else 'debug') / 'quake2'
    output = (args.output or Path(tempfile.mkdtemp(prefix='pp-chat-'))).resolve()
    print(f'Smoke test files in {output}', flush=True)
    runtime = output / 'runtime'
    base = runtime / 'baseq2'
    reports = output / 'reports'
    reports.mkdir(mode=0o700, parents=True)
    base.mkdir(parents=True)
    shutil.copy2(client, runtime / 'quake2')
    shutil.copy2(client.parent / f'ref_{args.renderer}.so', runtime)
    shutil.copy2(client.parent / 'baseq2/game.so', base)
    for name in ('plastic-platoon.pk3', 'tuning'):
        source = client.parent / 'baseq2' / name
        if not source.exists():
            source = ROOT / 'release/baseq2' / name
        (base / name).symlink_to(source.resolve())
    binding = 'x' if enabled else 'F7'
    (base / 'autoexec.cfg').write_text(f'set screenshot_dir ordinary\nbind {binding} screenshot\n')

    shim = output / 'virtual_gamepads.so'
    flags = subprocess.check_output(['sdl2-config', '--cflags', '--libs'], text=True).split()
    subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-shared', '-fPIC', '-O2',
                    '-DYQ2ARCH="test"', '-DYQ2OSTYPE="test"',
                    ROOT / 'tests/splitscreen/virtual_gamepads.c', '-ldl', *flags, '-o', shim], check=True)
    script = output / 'inputs.txt'
    script.write_text(inputs(enabled))
    env = {**os.environ, 'SDL_VIDEODRIVER': 'offscreen', 'SDL_AUDIODRIVER': 'dummy',
           'LIBGL_ALWAYS_SOFTWARE': '1', 'LP_NUM_THREADS': '2', 'LD_PRELOAD': str(shim),
           'PP_SMOKE_SCRIPT': str(script), 'PP_SMOKE_PADS': '0'}
    if args.renderer == 'soft':
        env['SDL_VIDEODRIVER'] = 'dummy'
    symbols = subprocess.check_output(['nm', runtime / 'quake2'], text=True)
    for label, name in [('STATE', 'ss_state'), ('CLIENT', 'cl'), ('STATIC', 'cls'),
                        ('CVARS', 'cvar_vars'), ('MENU', 'm_menudepth')]:
        env[f'PP_SMOKE_{label}_OFFSET'] = re.search(rf'^([\da-fA-F]+) [bdB] {name}$', symbols, re.M)[1]
    if args.unlaunched:
        env.pop('PP_PLAYTEST_DIR', None)
        env.pop('PP_PLAYTEST_AGENT', None)
    else:
        env.update(PP_PLAYTEST_DIR=str(reports), PP_PLAYTEST_AGENT='codex')
    command = [runtime / 'quake2', '-portable', '-datadir', runtime,
               '+set', 'vid_renderer', args.renderer, '+set', 'vid_fullscreen', '0',
               '+set', 'r_mode', '-1', '+set', 'r_customwidth', '640', '+set', 'r_customheight', '360',
               '+set', 's_initsound', '0', '+set', 'con_notifytime', '0',
               '+set', 'r_retexturing', '0', '+map', MAP]
    log = output / 'console.log'
    with log.open('w') as stream:
        subprocess.run(command, cwd=runtime, env=env, stdout=stream, stderr=subprocess.STDOUT,
                       timeout=60, check=True)
    states = [json.loads(line) for line in re.findall(r'PP_SMOKE_STATE (.+)', log.read_text(errors='replace'))]
    assert states and all(s['map'] == MAP and s['menu_depth'] == 0 for s in states), log
    pauses = [s['paused'] for s in states]
    assert pauses == ([0, 1, 0, 0, 0] if enabled else [0, 0]), (pauses, log)
    assert len(list((base / 'ordinary').glob('*.png'))) == 1, 'expected one ordinary screenshot'
    if not enabled:
        assert not list(reports.iterdir()), 'playtest shortcut active outside development session'
        return
    assert sorted(p.name for p in reports.iterdir()) == ['1-1.png', '1-1.txt', '1-2.png', '1-2.txt', '1.send']
    assert (reports / '1.send').read_text().strip() == '2'
    for i, note in enumerate(NOTES, 1):
        text = (reports / f'1-{i}.txt').read_text()
        assert MAP in text and 'camera' in text.lower() and text.splitlines()[-1] == 'Note: ' + note, text
        with Image.open(reports / f'1-{i}.png') as image:
            assert image.format == 'PNG' and image.size == (640, 360)
            assert image.getcolors(maxcolors=16) is None, 'capture appears blank'
            # The top edge of the chat panel at 640x360 is a solid brass rule.
            assert image.crop((72, 240, 568, 241)).getcolors(1) is None, 'chat leaked into frame'


if __name__ == '__main__':
    main()
