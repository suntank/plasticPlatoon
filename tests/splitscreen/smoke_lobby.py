#!/usr/bin/env python3
"""Exercise the actual SDL client with virtual pads and retain rendered evidence.

Needs a current unstripped build, SDL2 >=2.24 or SDL3, and an offscreen
renderer. The test writes its runtime and captures under the output directory.
The preload fixture reads ss_state using the executable's own ELF symbol table;
it never changes engine state directly. All interaction uses SDL input events.
"""
import argparse
from contextlib import ExitStack
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]


def check_lan(host, log, address, occupied, timeout, check_dropout=False):
    """Use the same discovery and connection exchange as a LAN guest."""
    deadline = time.monotonic() + timeout

    def wait_state(label):
        while host.poll() is None and time.monotonic() < deadline:
            if 'PP_SMOKE_STATE {"label":"' + label + '"' in log.read_text(errors='replace'):
                return
            time.sleep(.1)
        raise RuntimeError(f'host never reached {label}')

    def request(sock, text):
        sock.sendto(b'\xff' * 4 + text.encode(), address)
        return sock.recv(2048)[4:].decode().strip()

    wait_state('started')
    with ExitStack() as guests:
        vacancies = 8 - occupied
        for i in range(vacancies + 1 + int(check_dropout)):
            if i > vacancies:
                wait_state('after_dropout')
            sock = guests.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM))
            sock.settimeout(2)
            if i == 0:
                info = request(sock, 'info 3401')
                if not re.search(rf'\b{occupied}/\s*8$', info):
                    raise RuntimeError(f'wrong LAN occupancy: {info}')
            # All test guests share one address and its connectionless rate limit.
            time.sleep(.2)
            challenge = request(sock, 'getchallenge').split()[1]
            response = request(sock, f'connect 3401 {3000+i} {challenge} "\\name\\Guest{i}\\skin\\soldier/green"')
            expected = 'Server is full' if i == vacancies else 'client_connect'
            if expected not in response:
                raise RuntimeError(f'guest {i+1}: expected {expected}, received {response}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--release-dir', type=Path, default=ROOT/'release')
    parser.add_argument('--sdl', choices=('2', '3'), default='2',
                        help='SDL version linked by the client in the release directory')
    parser.add_argument('--size', default='1280x720')
    parser.add_argument('--players', type=int, choices=(2, 3, 4), default=2)
    parser.add_argument('--renderer', choices=('gl1', 'gl3', 'gles1', 'gles3', 'soft'), default='gl1')
    parser.add_argument('--menuscale', default='-1')
    parser.add_argument('--brief-captures', action='store_true',
                        help='capture only lobby, ready and started; still check every state')
    parser.add_argument('--launch', choices=('gamepad', 'f10'), default='gamepad')
    parser.add_argument('--from-match', action='store_true',
                        help='open multiplayer after the normal solo map launch')
    parser.add_argument('--gamebird-lan', action='store_true',
                        help='check Game Bird LAN discovery, guest joins and the eight-player limit')
    parser.add_argument('--check-back', action='store_true',
                        help='use host cancel to revisit match settings and reenter')
    parser.add_argument('--rescue', action='store_true',
                        help='exercise campaign rescue input and HUD after launch')
    parser.add_argument('--save-resume', action='store_true',
                        help='save from the host pause menu, restart and continue')
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument('--deathmatch', action='store_true',
                        help='launch a Deathmatch playlist with bots and custom match limits')
    modes.add_argument('--team-deathmatch', action='store_true',
                       help='choose and change teams in the lobby and verify player and bot colors')
    parser.add_argument('--playlist', choices=('ordered', 'random', 'repeat'), default='ordered',
                        help='playback to exercise with a competitive match')
    parser.add_argument('--input-parity', action='store_true',
                        help='compare two controllers with render and packet rates separated')
    parser.add_argument('--profiles', action='store_true',
                        help='check concurrent options, live profile edits and host-only exit')
    args = parser.parse_args()
    args.deathmatch = args.deathmatch or args.team_deathmatch or args.gamebird_lan
    bots = 3 if args.team_deathmatch else 0 if args.gamebird_lan else 2
    if args.save_resume and (args.from_match or args.players != 2):
        parser.error('--save-resume requires a fresh two-player session')
    if args.deathmatch and (args.rescue or args.save_resume):
        parser.error('--deathmatch tests a separate game mode')
    if args.input_parity and (args.deathmatch or args.rescue or args.save_resume or args.players != 2):
        parser.error('--input-parity is a separate two-player co-op check')
    if args.profiles and (args.rescue or args.save_resume or args.input_parity or args.deathmatch):
        parser.error('--profiles is a separate co-op check')
    # Profiles swap Fire and Use. Testing Use beside the starting footlocker
    # opens Quartermaster and consumes subsequent guest menu inputs.
    use_test_range = args.rescue or args.input_parity or args.profiles
    width, height = map(int, args.size.split('x'))
    output = (args.output or Path(tempfile.mkdtemp(prefix='pp-lobby-smoke-'))).resolve()
    output.mkdir(parents=True, exist_ok=True)
    runtime = output / 'runtime'
    if runtime.exists():
        raise SystemExit('Output runtime already exists; choose a new output folder.')
    base = runtime / 'baseq2'
    base.mkdir(parents=True, exist_ok=True)
    release = args.release_dir.resolve()
    for source, dest in [(release/'quake2', runtime/'quake2'),
                         (release/f'ref_{args.renderer}.so', runtime/f'ref_{args.renderer}.so'),
                         (release/'baseq2/game.so', base/'game.so'),
                         (release/'baseq2/plastic-platoon.pk3', base/'plastic-platoon.pk3'),
                         (ROOT/'baseq2/operation-sandstorm-briefing.pk3', base/'operation-sandstorm-briefing.pk3')]:
        shutil.copy2(source, dest)
    (base/'maps.lst').write_text('pp_sandstorm_briefing "Briefing"\npp_sandbox2 "Backyard test"\n')
    bindings = 'bind F12 "screenshot png 0"\nbind BTN_NORTH "screenshot png 0"\nbind F9 "menu_multiplayer"\n'
    if args.deathmatch:
        shutil.copy2(ROOT/'baseq2/operation-tile-tide.pk3', base)
        shutil.copy2(ROOT/'baseq2/operation-toy-room.pk3', base)
    port = 0
    if args.gamebird_lan:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            sock.bind(('127.0.0.1', 0))
            port = sock.getsockname()[1]
        # Use the packaged server settings, preserving the fixture's input and video.
        profile = (ROOT/'packaging/gamebird/gamebird.cfg').read_text()
        bindings += ''.join(line for line in profile.splitlines(True) if line.startswith('set sv_'))
        bindings += 'set maxclients 16\n'
    bindings += f'set ip 127.0.0.1\nset port {port}\n'
    if args.team_deathmatch:
        bindings += 'set skin soldier/purple\n'
    if args.profiles:
        bindings += 'set pp_voice 3\n'
    if use_test_range:
        shutil.copy2(ROOT/'tests/fixtures/maps/operation-quartermaster-test.pk3', base)
        bindings += ('bind SHOULDR_LEFT "gamemap pp_quartermaster_test"\n'
                     'bind SHOULDR_RIGHT "kill"\nbind BTN_WEST "+use"\n')
    if args.input_parity:
        bindings += 'set cl_maxfps 25\nset joy_left_expo 2\nset joy_right_expo 2\nbind STICK_LEFT +walk\n'
    if args.save_resume:
        bindings += 'set cheats 1\nbind STICK_LEFT "give Sprues"\n'
    (base/'autoexec.cfg').write_text(bindings)
    symbols = subprocess.check_output(['nm', str(runtime/'quake2')], text=True)
    match = re.search(r'^([0-9a-fA-F]+) [bd] ss_state$', symbols, re.M)
    client = re.search(r'^([0-9a-fA-F]+) [bdB] cl$', symbols, re.M)
    static = re.search(r'^([0-9a-fA-F]+) [bdB] cls$', symbols, re.M)
    cvars = re.search(r'^([0-9a-fA-F]+) [bdB] cvar_vars$', symbols, re.M)
    if not match or not client or not static or not cvars:
        raise SystemExit('Client must retain its local symbol table (make client).')
    shim = output/'virtual_gamepads.so'
    sdl_config = ['pkg-config', '--cflags', '--libs', 'sdl3'] if args.sdl == '3' else [
        'sdl2-config', '--cflags', '--libs']
    sdl_flags = subprocess.check_output(sdl_config, text=True).split()
    subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-shared', '-fPIC', '-O2',
                    '-DYQ2ARCH="test"', '-DYQ2OSTYPE="test"',
                    *(['-DUSE_SDL3'] if args.sdl == '3' else []),
                    str(ROOT/'tests/splitscreen/virtual_gamepads.c'), '-ldl', *sdl_flags,
                    '-o', str(shim)], check=True)
    script, screenshot_labels, now = [], [], 12000 if args.from_match else 1200

    def action(op, *values, delay=250):
        nonlocal now
        script.append(f'{now} {op} ' + ' '.join(map(str, values)))
        now += delay

    def key(name):
        action('keydown', name, delay=100)
        action('keyup', name)

    def button(pad, button):
        action('button', pad, button, 1, delay=100)
        action('button', pad, button, 0)

    def shot(label, gameplay=False):
        action('state', label)
        if args.brief_captures and label not in ('lobby', 'ready', 'started'):
            return
        screenshot_labels.append(label)
        if gameplay:
            button(0, 3)
        else:
            key('F12')

    if args.from_match:
        action('state', 'solo')
        key('F9')
    key('Down'); key('Return')
    if args.deathmatch:
        button(0, 12)  # Mode -> Teams.
        if args.team_deathmatch:
            button(0, 14)  # Teams -> Yes.
        button(0, 12); button(0, 0)  # Teams -> Playlist -> Playback.
        button(0, 12); button(0, 0)  # Can't remove the only map.
        button(0, 12); button(0, 12); button(0, 0)  # Add Toy Room.
        button(0, 11); button(0, 0)  # Append Tile Tide.
        button(0, 11); button(0, 0)  # Remove Sandbox.
        button(0, 12); button(0, 13)  # Move Tile Tide ahead of Toy Room.
        button(0, 12)
        shot('playlist')
        if args.playlist == 'ordered':
            button(0, 12); button(0, 0)  # Done.
        else:
            for _ in range(3): button(0, 11)
            button(0, 14)  # Random.
            if args.playlist == 'repeat':
                button(0, 14)  # Repeat one.
                button(0, 12); button(0, 12); button(0, 0)  # Tile Tide.
            shot('playback')
            button(0, 1)  # Back retains edits.
        shot('settings')
        button(0, 12)  # Time limit.
        button(0, 14); button(0, 14); button(0, 13)  # 0 -> 5 -> 10 -> 5.
        button(0, 12)  # Frag limit.
        button(0, 13)  # Clamp at zero.
        for _ in range(2):
            action('axis', 0, 0, 32767, delay=100)
            action('axis', 0, 0, 0)
        button(0, 12)  # Bot Count.
        for _ in range(bots):
            button(0, 14)
        button(0, 12)  # Bot Difficulty.
        button(0, 14); button(0, 14)  # Normal -> Hard -> Brutal.
        button(0, 12); button(0, 12)  # Deathmatch Flags -> Next.
    else:
        for _ in range(4):
            key('Right')  # Mode -> Co-op.
        key('Down')  # Difficulty.
        if args.save_resume:
            key('Right'); key('Right')  # Start on Hard+ and verify it is restored on load.
        for _ in range(5):  # Friendly fire, rescue settings, New Game.
            key('Down')
    button(0, 0)
    shot('lobby')
    for pad in range(1, args.players):
        button(pad, 0)
    action('state', 'joined')
    if args.from_match:
        key('Tab')
        key('Down'); key('Right')
        action('state', 'swapped')
        key('Left'); key('Up')
        action('state', 'restored')
    if args.check_back:
        button(0, 1)
        shot('back')
        button(0, 0)
        shot('reopened')
        for pad in range(1, args.players):
            button(pad, 0)
    if args.team_deathmatch:
        button(1, 14)
        shot('team_changed')
    elif args.players > 2:
        button(1, 11); button(1, 14); button(1, 12)  # Skin -> next -> Ready.
        action('state', 'customized')
    if args.profiles:
        button(1, 1); button(1, 1)
        action('state', 'guest_lobby_back')
        button(1, 0)  # Rejoin the seat released by Cancel.
        action('state', 'guest_rejoined')
        button(1, 11); button(1, 14)  # Color.
        button(1, 11); button(1, 0)  # Options.
        button(0, 11); button(0, 11); button(0, 0)  # Host Options at the same time.
        for pad in range(2, args.players):
            button(pad, 11); button(pad, 11); button(pad, 0)
        shot('concurrent_lobby_options')
        button(0, 1); button(0, 12); button(0, 12)
        for pad in range(2, args.players):
            button(pad, 1); button(pad, 12); button(pad, 12)
        button(1, 0)
        if args.players == 4:
            shot('lobby_name_editor')
        button(1, 3); button(1, 0); button(1, 6)  # Player 2 -> Player A.
        button(1, 12); button(0, 14); button(1, 13)  # Only the guest can change Invert Y.
        button(1, 12); button(1, 14); button(1, 14)  # Fast look.
        shot('player_options')
        button(1, 12); button(1, 0)  # Button mappings.
        button(1, 0); button(1, 2)  # Fire -> X.
        shot('button_mappings')
        button(1, 1)
        button(1, 12); button(1, 12); button(1, 13)  # Voice Auto -> Nasal.
        button(1, 12); button(1, 0)  # Preview.
        shot('voice_preview')
        button(1, 12); button(1, 12)
        button(1, 0)  # Save profile in slot 2.
        button(1, 1); button(1, 12); button(1, 12)
        action('state', 'custom_profile')
    # Start readies an individual slot and cannot launch while anyone is unready.
    button(0, 6); button(0, 6)
    shot('not_all_ready')
    button(1, 6)
    for pad in range(2, args.players):
        button(pad, 6)
    button(1, 6)
    shot('guest_start')
    button(1, 1)
    shot('unready')
    button(1, 0)
    action('detach', 1, delay=700)
    shot('disconnected')
    action('attach', 1, delay=1800)
    shot('reconnected')
    button(1, 0)
    shot('ready')
    if args.launch == 'f10':
        key('F10')
    else:
        button(0, 6)
    now += 7000
    if use_test_range:
        button(0, 9)  # Take both players from the briefing room to the rescue range.
        now += 5000
    shot('started', gameplay=True)
    if args.gamebird_lan:
        now += 5000
    if args.profiles:
        action('state', 'before_pitch', delay=0)
        action('axis', 0, 3, 23000, delay=0)
        action('axis', 1, 3, 23000, delay=450)
        action('state', 'profile_pitch', delay=0)
        action('axis', 0, 3, 0, delay=0)
        action('axis', 1, 3, 0)
        action('button', 1, 2, 1, delay=450)
        action('state', 'profile_fire')
        action('button', 1, 2, 0)
        action('state', 'profile_release')
    if args.input_parity:
        action('state', 'before_stride')
        action('axis', 0, 1, -32768, delay=0)
        action('axis', 1, 1, -32768, delay=300)
        action('state', 'running', delay=0)
        action('button', 0, 7, 1, delay=275)
        action('state', 'host_walking', delay=0)
        action('button', 0, 7, 0, delay=0)
        action('button', 1, 7, 1, delay=275)
        action('state', 'guest_walking', delay=0)
        action('button', 1, 7, 0, delay=250)
        action('state', 'released_walk', delay=0)
        action('axis', 0, 1, 0, delay=0)
        action('axis', 1, 1, 0, delay=250)
        action('state', 'before_turn', delay=0)
        action('axis', 0, 2, 20000, delay=0)
        action('axis', 1, 2, 20000, delay=700)
        action('state', 'turned', delay=0)
        action('axis', 0, 2, 0, delay=0)
        action('axis', 1, 2, 0, delay=250)
    if args.rescue:
        if args.players == 4:
            action('axis', 1, 2, 32767, delay=560)
            action('axis', 1, 2, 0)
        button(0, 10)
        shot('downed', gameplay=True)
        action('button', 1, 2, 1, delay=800)
        shot('partial_revive', gameplay=True)
        action('button', 1, 2, 0)
        shot('released', gameplay=True)
        action('button', 1, 2, 1, delay=2400)
        action('button', 1, 2, 0)
        shot('revived', gameplay=True)
        if args.players == 2:
            button(0, 10)
            action('wait_rescue', 2)
            shot('spectating', gameplay=True)
            action('axis', 1, 0, -32768, delay=570)
            action('axis', 1, 0, 0)
            action('axis', 1, 1, -32768, delay=660)
            action('axis', 1, 1, 0)
            shot('checkpoint', gameplay=True)
    action('axis', 0, 1, -32768)
    action('axis', 1, 0, 32767, delay=700)
    shot('moving', gameplay=True)
    action('axis', 0, 1, 0)
    action('axis', 1, 0, 0)
    # Simultaneous buttons must never suppress the other controller's press.
    for pad in range(2):
        action('axis', pad, 5, 32767, delay=50)
        action('axis', pad, 4, 32767, delay=50)
        action('button', pad, 0, 1, delay=50)
    now += 500
    action('state', 'controls')
    for pad in range(2):
        action('axis', pad, 5, -32768, delay=50)
        action('axis', pad, 4, -32768, delay=50)
        action('button', pad, 0, 0, delay=50)
    if args.profiles:
        for pad in range(1, args.players):
            button(pad, 6); button(pad, 12)  # Resume -> Options, above Drop Out.
            action('button', pad, 0, 1)
        now += 3300  # Every guest holds confirm past the match-exit threshold.
        for pad in range(1, args.players):
            action('button', pad, 0, 0)
        action('axis', 0, 1, -32768)
        action('axis', 1, 2, 32767, delay=400)
        shot('guest_in_game_options', gameplay=True)
        action('axis', 0, 1, 0)
        action('axis', 1, 2, 0)
        button(1, 0); button(1, 3); button(1, 14); button(1, 0); button(1, 6)  # Player B.
        for _ in range(4): button(1, 12)
        button(1, 14)  # Live color change.
        button(1, 12); button(1, 14)  # Nasal -> Auto while connected.
        action('axis', 0, 5, 32767)  # Hold Fire across opening the host menu.
        action('axis', 0, 1, -32768)
        button(0, 6); button(0, 12); button(0, 0)
        action('state', 'concurrent_game_options')
        for pad in range(2, args.players):
            button(pad, 1); button(pad, 1)
        button(0, 0); button(0, 0); button(0, 6)  # Append A to the host name.
        button(1, 1); button(1, 1)  # Resume the guest alone.
        action('axis', 1, 1, -32768, delay=500)
        action('state', 'guest_playing_host_options')
        action('axis', 0, 1, 0)
        action('axis', 0, 5, -32768)
        action('axis', 1, 1, 0)
        button(0, 1); button(0, 1)
        button(1, 6); button(1, 11)  # Guest wraps to Drop Out.
        button(1, 0)
        action('state', 'guest_drop_released')
        action('button', 1, 0, 1, delay=3300)
        action('button', 1, 0, 0)
        action('state', 'guest_dropped')
        button(0, 6); button(0, 12); button(0, 12)  # Host Exit Match.
        button(0, 0)
        action('state', 'host_exit_released')
        action('button', 0, 0, 1, delay=3300)
        action('button', 0, 0, 0)
        action('state', 'host_exited')
    if args.save_resume:
        now += 900
        button(0, 7)  # Give the host a distinct Quartermaster balance.
        button(0, 6)  # Host pause menu.
        button(0, 11)  # Wrap to Save Campaign.
        button(0, 0)
        action('state', 'saved')
    if args.gamebird_lan and not bots:
        button(1, 6); button(1, 12); button(1, 12)  # Player 2: Drop Out.
        action('button', 1, 0, 1, delay=3300)
        action('button', 1, 0, 0, delay=3000)  # Let the server retire the old connection.
        action('state', 'after_dropout', delay=2000)
    action('quit', delay=0)
    input_script = output/'input.txt'
    input_script.write_text('\n'.join(script)+'\n')
    command = [str(runtime/'quake2'), '-portable', '-datadir', str(runtime),
               '+set', 'vid_renderer', args.renderer, '+set', 'vid_fullscreen', '0',
               '+set', 'r_mode', '-1', '+set', 'r_customwidth', str(width),
               '+set', 'r_customheight', str(height), '+set', 'r_menuscale', args.menuscale,
               '+set', 's_initsound', '0', '+set', 'r_vsync', '0',
               '+set', 'allow_download', '0',
               '+set', 'vid_maxfps', '120', '+set', 'logfile', '2',
               *(['+set', 'timelimit', '0', '+set', 'fraglimit', '0',
                  '+set', 'dmflags', '176'] if args.deathmatch else []),
               *(['+set', 'coop', '1', '+set', 'deathmatch', '0', '+set', 'pp_coop_bleedout_seconds', '8',
                  '+set', 'con_notifytime', '0'] if args.rescue else []),
               *(['+map', 'pp_sandstorm_briefing'] if args.from_match else ['+menu_multiplayer'])]
    drivers = ({'SDL_VIDEO_DRIVER': 'offscreen', 'SDL_AUDIO_DRIVER': 'dummy'} if args.sdl == '3' else
               {'SDL_VIDEODRIVER': 'offscreen', 'SDL_AUDIODRIVER': 'dummy'})
    env = {**os.environ, **drivers,
           'LIBGL_ALWAYS_SOFTWARE': '1', 'LP_NUM_THREADS': '2',
           'SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS': '1',
           'LD_PRELOAD': str(shim), 'PP_SMOKE_SCRIPT': str(input_script),
           'PP_SMOKE_PADS': str(args.players), 'PP_SMOKE_STATE_OFFSET': match[1],
           'PP_SMOKE_CLIENT_OFFSET': client[1], 'PP_SMOKE_STATIC_OFFSET': static[1],
           'PP_SMOKE_CVARS_OFFSET': cvars[1]}
    with (output/'console.log').open('w') as log, subprocess.Popen(
            command, cwd=runtime, env=env, stdout=log, stderr=subprocess.STDOUT) as result:
        try:
            if args.gamebird_lan:
                check_lan(result, output/'console.log', ('127.0.0.1', port),
                          args.players + bots, now/1000+90, check_dropout=not bots)
            result.wait(timeout=now/1000+90)
        finally:
            if result.poll() is None:
                result.kill()
    log = (output/'console.log').read_text(errors='replace')
    snapshots = {s['label']: s for s in
                 (json.loads(line) for line in re.findall(r'PP_SMOKE_STATE (.+)', log))}
    report = {'returncode': result.returncode, 'sdl': args.sdl, 'size': args.size,
              'players': args.players, 'launch': args.launch,
              'states': snapshots, 'screenshots': []}
    for name, image in zip(screenshot_labels, sorted((base/'scrnshot').glob('*.png'))):
        dest = output/(name+'.png')
        shutil.copy2(image, dest)
        report['screenshots'].append(str(dest))
    errors = []
    def check(condition, message):
        if not condition: errors.append(message)
    def state(name):
        check(name in snapshots, f'missing state: {name}')
        return snapshots.get(name, {'slots': [], 'lobby': 0, 'session': 0, 'map': ''})
    if args.from_match:
        check(state('solo')['primary_connection'] == 4, 'solo map never became active')
        check(not state('solo')['session'], 'solo fixture already had a split session')
        check([s['device'] for s in state('swapped')['slots'][:2]] == [3, 2],
              'manual occupied-device selection did not swap controllers')
        check([s['device'] for s in state('restored')['slots'][:2]] == [2, 3],
              'manual device selection did not restore controllers')
    initial = state('lobby')
    check(initial['lobby'] == 1, 'did not reach lobby through menus')
    check([s['device'] for s in initial['slots']] == [2, 0], 'lobby did not start with one host')
    check([s['device'] for s in state('joined')['slots']] == list(range(2, args.players+2)),
          'unassigned pads did not join successive seats')
    check(not any(s['ready'] for s in state('joined')['slots']), 'joining should not also ready a seat')
    if args.team_deathmatch:
        joined = state('joined')['slots']
        changed = state('team_changed')['slots']
        defaults = ['green', 'red'] * 2
        check([s['team'] for s in joined] == defaults[:args.players], 'new seats did not join balanced teams')
        defaults[1] = 'green'
        check([s['team'] for s in changed] == defaults[:args.players], 'guest could not change their own team')
        check([s['skin_index'] for s in joined] == [s['skin_index'] for s in changed],
              'changing team overwrote the profile colors')
    elif args.players > 2:
        original = [s['skin_index'] for s in state('joined')['slots']]
        customized = [s['skin_index'] for s in state('customized')['slots']]
        check(len(original) == len(customized) == args.players and original[1] != customized[1]
              and original[:1] + original[2:] == customized[:1] + customized[2:],
              'changing player 2 skin affected another seat or did not take effect')
    if args.check_back:
        check(not state('back')['lobby'] and not state('back')['session'],
              'host cancel did not return to match settings')
        check(state('reopened')['lobby'] == 1, 'host confirm did not reopen lobby')
    for label in ('not_all_ready', 'guest_start', 'unready', 'disconnected', 'reconnected', 'ready'):
        check(state(label)['lobby'] == 1 and state(label)['session'] == 0,
              f'{label}: launched prematurely or left lobby')
    check([s['ready'] for s in state('not_all_ready')['slots'][:2]] == [1, 0],
          'repeated host Start did not keep just the host ready')
    check(all(s['ready'] for s in state('guest_start')['slots']),
          'guest Start changed readiness')
    for label in ('unready', 'disconnected', 'reconnected'):
        slots = state(label)['slots']
        check(len(slots) > 1 and not slots[1]['ready'], f'{label}: player 2 was still ready')
    check(all(s['ready'] for s in state('ready')['slots']), 'ready state not reached by all pads')
    check(state('started')['session'] == 1, 'host Start did not launch match')
    expected_maps = ['pp_quartermaster_test' if use_test_range else 'pp_sandstorm_briefing']
    if args.deathmatch:
        expected_maps = ['pp_tile_tide', 'pp_playroom'] if args.playlist == 'random' else ['pp_tile_tide']
    check(state('started')['map'] in expected_maps, 'session did not launch the expected map')
    if args.deathmatch:
        match = state('started')
        check(match.get('timelimit') == 5 and match.get('fraglimit') == 10,
              'controller-adjusted time and frag limits did not reach the server')
        check(match.get('bots') == bots, 'wrong bot count joined the match')
        check(not bots or match.get('bot_difficulty') == 'brutal',
              'menu-selected bot difficulty did not reach the server')
        expected_list = 'pp_tile_tide' if args.playlist == 'repeat' else 'pp_tile_tide pp_playroom'
        check(match.get('maplist') == expected_list and match.get('maprandom') == (args.playlist == 'random'),
              'playlist did not reach the server')
        flags = (80 if args.team_deathmatch else 16) | (32 if args.playlist == 'repeat' else 0)
        check(match.get('dmflags') == flags,
              'mode did not replace the old team flags while preserving the other flags')
        check(match.get('team_deathmatch') == args.team_deathmatch, 'server did not select the lobby mode')
        check(all(s['team_hud'] == args.team_deathmatch for s in match['slots']),
              'wrong score HUD mode in a local viewport')
        if args.team_deathmatch:
            check(sorted((match.get('green_bots', 0), match.get('red_bots', 0))) == [1, 2],
                  'bots were not balanced across the two teams')
            check([s['wire_skin'] for s in match['slots']] == ['soldier/'+team for team in defaults[:args.players]],
                  'lobby teams were not applied to the in-game team colors')
    slots = state('moving')['slots']
    check(len(slots) == args.players and all(s['snapshot'] for s in slots[1:]),
          'a split-screen guest never received a gameplay snapshot')
    check(len(slots) > 1 and slots[0]['forward'] > 0 and slots[1]['side'] > 0,
          'independent sticks did not produce movement for both players')
    expected = [1, 2] if args.profiles else [1, 1]
    check(all(s['buttons'] & action_bit and s['buttons'] & 4 and s['up'] > 0
              for s, action_bit in zip(state('controls')['slots'][:2], expected)),
          'simultaneous attack/ADS/jump did not reach both players')
    if args.input_parity:
        prediction_leads = []
        for label, expected in (('running', [400, 400]), ('host_walking', [200, 400]),
                                ('guest_walking', [400, 200]), ('released_walk', [400, 400])):
            running_slots = state(label)['slots']
            check([s['forward'] for s in running_slots] == expected,
                  f'{label}: hold-to-walk input did not stay with the assigned controller')
            if len(running_slots) == 2 and running_slots[1]['prediction_valid']:
                guest = running_slots[1]
                prediction_leads.append(guest['predicted_y'] - guest['origin'][1])
        check(len(prediction_leads) == 4 and max(prediction_leads) > 2,
              f'guest camera did not predict movement ahead of server snapshots {prediction_leads}')
        before, during = state('before_stride')['slots'], state('running')['slots']
        if len(before) == len(during) == 2:
            distance = [end['origin'][1]-start['origin'][1] for start, end in zip(before, during)]
            check(min(distance) > 30 and abs(distance[0]-distance[1]) <= 14,
                  f'identical running input moved the players different distances {distance}')
        before, after = state('before_turn')['slots'], state('turned')['slots']
        if len(before) == len(after) == 2:
            degrees = [(b['yaw']-a['yaw']+180) % 360-180 for a, b in zip(before, after)]
            packets = [b['packets']-a['packets'] for a, b in zip(before, after)]
            check(min(map(abs, degrees)) > 10 and abs(degrees[0]-degrees[1]) < 4,
                  f'identical stick input did not turn both players equally {degrees}')
            check(min(packets) > 5 and abs(packets[0]-packets[1]) <= 1,
                  f'the two clients sent different numbers of movement packets {packets}')
    if args.rescue:
        downed = state('downed')['slots']
        partial = state('partial_revive')['slots']
        released = state('released')['slots']
        revived = state('revived')['slots']
        if min(map(len, (downed, partial, released, revived))) >= 2:
            check(downed[0]['health'] == 0 and downed[0]['rescue'] == 1,
                  'host did not enter Downed')
            check(partial[0]['progress'] == partial[1]['progress'] > 1 and
                  partial[1]['teammate'] == 1, 'rescuer and patient did not get matching progress')
            check(all(s['progress'] == 0 for s in partial[2:]),
                  'revive progress leaked into another viewport')
            check(released[0]['rescue'] == 1 and released[0]['progress'] == released[1]['progress'] == 0,
                  'releasing guest Use did not cancel the revive')
            check(revived[0]['health'] == 30 and all(s['rescue'] == 0 for s in revived),
                  'holding guest Use did not revive the host to 30 HP')
        if args.players == 2:
            waiting = state('spectating')['slots']
            checkpoint = state('checkpoint')['slots']
            if waiting and checkpoint:
                check(waiting[0]['rescue'] == 2 and waiting[0]['health'] == 100,
                      'host did not enter living teammate chase mode after bleed-out')
                check(checkpoint[0]['rescue'] == 0 and checkpoint[0]['health'] == 100 and
                      checkpoint[0]['origin'][0] < -110 and checkpoint[0]['origin'][1] == -43,
                      'guest did not redeploy the host at a checkpoint pad')
    check(result.returncode == 0, f'client exited {result.returncode}')
    check(len(report['screenshots']) == len(screenshot_labels), 'missing rendered screenshots')
    if args.profiles:
        profile = state('custom_profile')['slots']
        left, rejoined = state('guest_lobby_back'), state('guest_rejoined')
        check(left['lobby'] and len(left['slots']) > 1 and not left['slots'][1]['device'],
              'guest Cancel must release the seat without leaving the lobby')
        check([s['device'] for s in rejoined['slots']] == list(range(2, args.players+2)),
              'guest could not reclaim the empty seat')
        check([s['options_open'] for s in state('concurrent_lobby_options')['slots']]
              == [1] * args.players, 'lobby options could not open independently')
        check(len(profile) == args.players and profile[0]['invert_y'] == 0 and profile[0]['look_speed'] == 0
              and profile[0]['west'] == 0 and profile[1]['invert_y'] == 2
              and profile[1]['look_speed'] == 2 and profile[1]['west'] == 2
              and profile[1]['name'] == 'Player A', 'controls or name did not stay with seat 2')
        started = state('started')['slots']
        expected_voices = [3, 4] + [0] * (args.players - 2)
        check([s['voice'] for s in profile] == expected_voices, 'seat choices leaked')
        check([s['sent_voice'] for s in started] == expected_voices, 'wrong per-seat voice userinfo')
        check(len(started) == args.players and started[1]['wire_name'] == 'Player A',
              'the server did not receive the guest name')
        start, end = state('before_pitch')['slots'], state('profile_pitch')['slots']
        if len(start) == len(end) == args.players:
            delta = [after['pitch'] - before['pitch'] for before, after in zip(start[:2], end[:2])]
            check(delta[0] * delta[1] < 0 and abs(delta[1]) > abs(delta[0]),
                  f'guest pitch was not inverted and scaled {delta}')
        firing, released = state('profile_fire')['slots'], state('profile_release')['slots']
        check(len(firing) == len(released) == args.players and not firing[0]['buttons'] & 1
              and firing[1]['buttons'] & 1 and not released[1]['buttons'] & 1,
              'remapped Fire did not press and release exclusively on the guest')
        guest_options = state('guest_in_game_options')
        slots = guest_options['slots']
        check(guest_options['session'] and guest_options.get('paused') == 0 and len(slots) == args.players and
              slots[0]['forward'] > 0 and not slots[0]['menu_open'] and
              all(s['options_open'] and s['forward'] == 0 for s in slots[1:]),
              'guest options blocked host play or exposed a match exit')
        both = state('concurrent_game_options')['slots']
        check(len(both) >= 2 and both[1]['sent_voice'] == 0, 'live voice update was not sent')
        check([s['options_open'] for s in both] == [1] * args.players,
              'gameplay options could not open concurrently')
        check(len(both) >= 2 and len(started) >= 2 and both[1]['wire_name'] == 'Player B' and
              both[1]['wire_skin'] and both[1]['wire_skin'] != started[1]['wire_skin'],
              'guest name or color did not update on the server during the match')
        host_options = state('guest_playing_host_options')
        slots = host_options['slots']
        check(host_options.get('paused') == 0 and len(slots) >= 2 and slots[0]['options_open'] and
              slots[0]['forward'] == 0 and not slots[0]['buttons'] & 1 and
              slots[1]['forward'] > 0 and not slots[1]['menu_open'],
              'host options leaked held controls or blocked guest play')
        check(len(slots) >= 2 and len(started) >= 2 and
              slots[0]['wire_name'] == started[0]['wire_name'] + 'A' and slots[1]['wire_name'] == 'Player B',
              'host name edit did not stay with the host')
        dropped = state('guest_dropped')
        before_drop = state('guest_drop_released')['slots']
        check(dropped['session'] and len(before_drop) == len(dropped['slots']) == args.players
              and before_drop[1]['snapshot'] and not dropped['slots'][1]['snapshot']
              and all(s['snapshot'] for s in dropped['slots'][2:]),
              'guest drop-out did not require a hold or interrupted another seat')
        check(state('host_exit_released')['session'] and not state('host_exited')['session'],
              'host exit did not require holding confirm or failed to exit the match')
        check((base/'splitprofiles'/'profile2.txt').is_file(), 'guest profile was never saved')
        script.clear()
        now = 1300
        key('Down'); key('Return')
        for _ in range(4):
            key('Right')  # Co-op.
        for _ in range(6):
            key('Down')  # New Game.
        button(0, 0)
        button(1, 0); button(1, 11); button(1, 11); button(1, 0)
        button(1, 11); button(1, 11); button(1, 0)  # Load profile.
        action('state', 'loaded_profile')
        button(1, 1); button(0, 1)  # Leave Options and the lobby.
        button(0, 0); button(1, 0)  # Reopen the lobby and rejoin as the guest.
        action('state', 'retained_profile')
        action('quit', delay=0)
        profile_script = output/'profile-input.txt'
        profile_script.write_text('\n'.join(script)+'\n')
        with (output/'profile.log').open('w') as profile_log:
            reload_env = {**env, 'PP_SMOKE_SCRIPT': str(profile_script)}
            reload = subprocess.run(command, cwd=runtime, env=reload_env, stdout=profile_log,
                                    stderr=subprocess.STDOUT, timeout=now/1000+90)
        snapshots.update((s['label'], s) for s in (json.loads(line) for line in
            re.findall(r'PP_SMOKE_STATE (.+)', (output/'profile.log').read_text(errors='replace'))))
        loaded = state('loaded_profile')['slots']
        check(reload.returncode == 0 and len(loaded) == 2, 'profile reload failed')
        for before, after in zip(profile, loaded):
            for setting in ('name', 'invert_y', 'look_speed', 'west', 'skin_index', 'voice'):
                check(before[setting] == after[setting], f'profile did not restore {setting}')
        retained = state('retained_profile')
        check(retained['lobby'] and len(retained['slots']) == 2, 'guest did not rejoin the reopened lobby')
        for before, after in zip(loaded, retained['slots']):
            for setting in ('name', 'invert_y', 'look_speed', 'west', 'skin_index', 'voice'):
                check(before[setting] == after[setting], f'reopened lobby lost {setting}')
    if args.save_resume:
        save = base/'save'/'coopquick'
        check('Game saved.' in log and (save/'game.ssv').is_file(), 'host pause menu did not save the campaign')
        check(re.search(r'^ +Campaign saved$', log, re.M), 'campaign save confirmation was not displayed')
        if (save/'server.ssv').is_file():
            records = (save/'server.ssv').read_bytes()
            check(all(f'local{i}'.encode() + b'\0' in records for i in (1, 2)),
                  'co-op save did not record both local seats')
        script.clear()
        now = 1400
        for _ in range(4):
            key('Right')
        key('Up'); key('Return')  # Co-op -> Continue Game.
        key('Down'); button(0, 0)  # Continue with the selected quick save.
        action('state', 'resume_lobby')
        button(1, 0); button(0, 0); button(1, 0); button(0, 6)
        now += 6500
        action('state', 'continued')
        action('quit', delay=0)
        resume_script = output/'resume-input.txt'
        resume_script.write_text('\n'.join(script)+'\n')
        (base/'autoexec.cfg').write_text(bindings + 'set skill 0\n')
        with (output/'resume.log').open('w') as resume_log:
            resume_env = {**env, 'PP_SMOKE_SCRIPT': str(resume_script)}
            resume = subprocess.run([*command[:-1], '+menu_startserver'], cwd=runtime, env=resume_env,
                                    stdout=resume_log, stderr=subprocess.STDOUT, timeout=now/1000+90)
        resumed = (output/'resume.log').read_text(errors='replace')
        snapshots.update((s['label'], s) for s in
                         (json.loads(line) for line in re.findall(r'PP_SMOKE_STATE (.+)', resumed)))
        check(resume.returncode == 0, f'continued client exited {resume.returncode}')
        check(state('resume_lobby')['lobby'] and state('continued')['session'], 'could not continue via the lobby')
        check('Savegame: coopquick' in resumed, 'continue did not load the selected quick save')
        check(state('started').get('skill') == state('continued').get('skill') == 3,
              'Hard+ was not applied to the campaign and restored on continue')
        saved, continued = state('saved')['slots'], state('continued')['slots']
        check(len(saved) == len(continued) == 2 and continued[1]['snapshot'] and
              state('saved')['map'] == state('continued')['map'],
              'both saved players did not connect')
        check(len(saved) == 2 and saved[0]['sprues'] > saved[1]['sprues'],
              'the players did not have distinct Quartermaster balances at save time')
        for i, (before, after) in enumerate(zip(saved, continued), 1):
            check(before['origin'][:2] == after['origin'][:2], f'player {i} position was not restored')
            for stat in ('health', 'armor', 'ammo', 'gun', 'sprues'):
                check(before[stat] == after[stat], f'player {i} {stat} was not restored')
    report['errors'] = errors
    (output/'report.json').write_text(json.dumps(report, indent=2)+'\n')
    print(json.dumps({'output': str(output), 'errors': errors}, indent=2))
    if errors:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
