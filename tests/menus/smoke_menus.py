#!/usr/bin/env python3
"""Render every registered menu using the actual SDL2 client in an isolated run.

Requires an unstripped client build, GL1/GLES1 renderer, SDL2 development headers
and a C compiler. It navigates through real menu key handlers and retains PNGs,
selected-row state, the complete action script, console log and report.json.
Nothing is written to the developer's game settings or saves.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
MENU_SYMBOLS = {
    'main': 's_main', 'game': 's_game_menu', 'loadgame': 's_loadgame_menu',
    'savegame': 's_savegame_menu', 'joinserver': 's_find_menu',
    'addressbook': 's_addressbook_menu', 'startserver': 's_startserver_menu',
    'dmoptions': 's_dmoptions_menu', 'playerconfig': 's_player_config_menu',
    'downloadoptions': 's_downloadoptions_menu', 'credits': 's_credits',
    'mods': 's_mods_menu', 'multiplayer': 's_multiplayer_menu',
    'multiplayer_keys': 's_multiplayer_keys_menu', 'video': 's_opengl_menu',
    'options': 's_options_menu', 'keys': 's_keys_menu', 'joy': 's_joy_menu',
    'gyro': 's_gyro_menu', 'buttons': 's_controller_buttons_menu',
    'altbuttons': 's_controller_alt_buttons_menu', 'sticks': 's_sticks_config_menu',
    'quit': 's_quit_menu',
}
SCROLL_MENUS = {'options', 'video', 'keys', 'joy', 'gyro', 'buttons', 'altbuttons',
                'sticks', 'dmoptions', 'addressbook', 'savegame', 'loadgame',
                'playerconfig', 'startserver', 'downloadoptions', 'game',
                'multiplayer', 'multiplayer_keys', 'joinserver'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--size', default='240x240')
    parser.add_argument('--renderer', choices=('gl1', 'gles1'), default='gl1')
    parser.add_argument('--client', type=Path, default=ROOT/'release/quake2')
    args = parser.parse_args()
    width, height = map(int, args.size.split('x'))
    output = (args.output or Path(tempfile.mkdtemp(prefix='pp-menu-smoke-'))).resolve()
    output.mkdir(parents=True, exist_ok=True)
    runtime = output/'runtime'
    if runtime.exists():
        raise SystemExit('Output runtime already exists; choose a new output folder.')
    base = runtime/'baseq2'
    base.mkdir(parents=True)
    client = args.client.resolve()
    build = client.parent
    # Copy executable/modules so a concurrent rebuild cannot alter this run.
    for source, dest in [(client, runtime/'quake2'),
                         (build/f'ref_{args.renderer}.so', runtime/f'ref_{args.renderer}.so'),
                         (build/'baseq2/game.so', base/'game.so'),
                         (build/'baseq2/plastic-platoon.pk3', base/'plastic-platoon.pk3')]:
        shutil.copy2(source, dest)
    for source in (build/'baseq2').glob('operation-*.pk3'):
        shutil.copy2(source, base/source.name)
    (base/'maps.lst').write_text('pp_sandbox_coop1 "Sandbox co-op"\n')
    (base/'autoexec.cfg').write_text('set allow_download 0\n')
    symbols = {name: value for value, _, name in re.findall(
        r'^([0-9a-fA-F]+) ([a-zA-Z]) (\S+)$',
        subprocess.check_output(['nm', str(runtime/'quake2')], text=True), re.M)}
    required = ['Cbuf_AddText', 'M_ForceMenuOff', 'M_Keydown', 'Key_SetEventGamepadIndex', 's_rules_editor', 'keyboard',
                'm_menudepth', 'm_popup_string', *MENU_SYMBOLS.values()]
    missing = [name for name in required if name not in symbols]
    if missing:
        raise SystemExit('An unstripped current client is required; missing symbols: '+', '.join(missing))
    shim = output/'menu_driver.so'
    flags = subprocess.check_output(['sdl2-config', '--cflags', '--libs'], text=True).split()
    subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-shared', '-fPIC', '-O2',
                    '-DYQ2ARCH="test"', '-DYQ2OSTYPE="test"',
                    str(ROOT/'tests/menus/menu_driver.c'), '-ldl', *flags, '-o', str(shim)], check=True)
    entries = re.findall(r'Cmd_AddCommand\("menu_([^\"]+)"', (ROOT/'src/client/menu/menu.c').read_text())
    if set(entries) != set(MENU_SYMBOLS):
        raise SystemExit('Menu registration changed; update MENU_SYMBOLS to cover '+str(set(entries) ^ set(MENU_SYMBOLS)))
    MENU_SYMBOLS['rules'] = 's_rules_editor'  # Nested, no standalone console command.
    MENU_SYMBOLS['keyboard'] = 'keyboard'
    script, captures, expectations = [], [], {}

    def action(op, text='', delay=120):
        script.append(f'{delay} {op} {text}')

    def capture(label, menu, delay=120):
        action('state', f'{label} {symbols[MENU_SYMBOLS[menu]]}', delay=delay)
        action('cmd', 'screenshot png 0')
        captures.append(label)
        expectations[label] = menu

    capture('startup', 'main', delay=1200)
    action('open', 'menu_game', delay=250)  # The first row is PLAY, which joins a game.
    action('top', symbols[MENU_SYMBOLS['game']])
    action('key', 'enter')
    action('cmd', 'set joy_advanced 1', delay=4000)
    for menu in entries:
        action('open', 'menu_'+menu, delay=250)
        capture(menu, menu, delay=1800 if menu == 'credits' else 120)
        if menu == 'joinserver':
            capture('joinserver_list', menu, delay=2200)
        if menu in SCROLL_MENUS:
            action('bottom', symbols[MENU_SYMBOLS[menu]])
            capture(menu+'_bottom', menu)
        if menu == 'playerconfig':
            action('top', symbols[MENU_SYMBOLS[menu]])
            action('buttons', 'A UA D RRRA UU RA DD A ULA')  # Clear, type "a b", save.
            capture('player_name', menu)
            action('cmd', 'set scr_gamebird_hud 1')
            action('key', 'enter')
            action('buttons', 'UA')  # Clear only the draft.
            capture('gamebird_keyboard', 'keyboard')
            action('buttons', 'B')
            action('cmd', 'set scr_gamebird_hud 0')
            capture('player_cancel', menu)
            action('buttons', 'B')
        if menu == 'options':
            action('pad', 'enter')  # Go to console.
            action('type', 'echo controller_line')
            action('buttons', 'URA')
            capture('console_result', 'keyboard')
            action('buttons', 'B')
            action('cmd', 'set scr_gamebird_hud 1')
            action('open', 'messagemode2')
            capture('team_chat_keyboard', 'keyboard')
            action('buttons', 'B')
            action('cmd', 'set scr_gamebird_hud 0')
            # The fixture uses a solo map. Keep the local server running so
            # the in-match controls receive their normal multiplayer replies.
            action('open', 'servermenu; set paused 0')
            action('buttons', 'DDDDDDA', delay=1000)  # Local admin, Server.
            action('buttons', 'DA AAA')  # Password prompt, type 111, cancel.
            capture('masked_keyboard', 'keyboard')
            action('buttons', 'B')
        if menu == 'addressbook':
            # Enter a1.a:2 on the last row, starting at the keypad's 1.
            action('buttons', 'A RRRA LLLA UUA DDRRRA LUUA DDLA')
            capture('address_keyboard', menu)
            action('buttons', 'UA')  # Save.
            # VR sends Enter, arrows and Escape. Clear the draft, then cancel.
            for key in ('enter', 'up', 'enter', 'escape'):
                action('key', key)
            capture('address_cancel', menu)
            action('buttons', 'B')
            action('open', 'menu_addressbook')
            capture('address_reopened', menu)
            # Direct edits in the list must also persist on gamepad Back.
            action('key', 'backspace')
            action('key', 'backspace')
            action('buttons', 'B')
            action('open', 'menu_addressbook')
            capture('address_direct', menu)
            # Clear, enable Caps, type BA, insert C in the middle, delete A.
            action('buttons', 'A UA RRA DA LA URA DA URA RA')
            capture('address_caps', menu)
            action('buttons', 'RRA')
            capture('address_edited', menu)
            # Wrap to the first slot and exceed its capacity by one.
            action('buttons', 'DA' + 'A' * 60 + 'URA')
            capture('address_limit', menu)
    action('open', 'menu_keys', delay=250)
    action('key', 'enter')
    capture('binding_prompt', 'keys')
    action('key', 'escape')
    action('open', 'menu_savegame', delay=250)
    # Save menu remembers its last cursor; navigate to the first reserved slot.
    action('top', symbols[MENU_SYMBOLS['savegame']])
    action('key', 'enter')
    capture('reserved_save_popup', 'savegame')
    action('open', 'menu_multiplayer')
    action('top', symbols[MENU_SYMBOLS['multiplayer']])
    action('key', 'right')  # Switch from split-screen to Local.
    action('key', 'down')
    action('key', 'enter')
    # Test both mode lists, retaining shared choices and resetting exclusive ones.
    for label, keys in [('solo_hill', 'R'), ('solo_survival', 'R'), ('solo_zombies', 'R'),
                        ('teams_on', 'DR'), ('team_dm', 'U'), ('team_hill', 'R'),
                        ('team_survival', 'R'), ('team_ctf', 'R'), ('teams_off', 'DL'),
                        ('solo_dm', 'U'), ('coop_mode', 'RRRR')]:
        action('buttons', keys)
        capture(label, 'startserver')
    action('buttons', 'DDD R')
    capture('coop_bleedout', 'startserver')
    action('buttons', 'D L')
    capture('coop_revive', 'startserver')
    action('buttons', 'D RR')
    capture('coop_health', 'startserver')
    action('buttons', 'UUUUU LLLL')
    action('bottom', symbols[MENU_SYMBOLS['startserver']])
    for _ in range(3):
        action('key', 'up')
    action('state', f"slots_initial {symbols[MENU_SYMBOLS['startserver']]}")
    action('pad', 'right')
    action('state', f"slots_raised {symbols[MENU_SYMBOLS['startserver']]}")
    action('pad', 'left')
    action('state', f"slots_restored {symbols[MENU_SYMBOLS['startserver']]}")
    action('pad', 'enter')  # Touch sends a controller-tagged Enter.
    action('buttons', 'A')
    capture('slots_keyboard', 'keyboard')
    action('buttons', 'B')
    capture('slots_cancel', 'startserver')
    action('buttons', 'A DA U ULA')  # Replace the old value with 4 and save.
    capture('slots_saved', 'startserver')
    action('buttons', 'D A UA DA URA')  # Hostname, clear, type 1, save.
    capture('hostname_saved', 'startserver')
    action('buttons', 'U')
    # Navigate the same menu path used for local and split-screen hosts.
    action('buttons', 'DDA')
    capture('rules', 'rules')
    # A real SDL mouse click on Load ruleset, including drawable scaling.
    scale = max(1, min(width // 400, height // 300))
    row = (26 if width < 352 * scale else 19) * scale
    visible = min(14, max(1, (height - 80 * scale) // row))
    top = (height - 76 * scale - visible * row) // 2 + 35 * scale
    action('click', f'{width // 2} {top + row // 2}')
    capture('rules_load', 'rules')
    action('buttons', 'DA DDA UUUUU')  # Snipers preset, Weapons, Sniper Rifle.
    capture('rules_weapons', 'rules')
    action('buttons', 'A DDD')  # Starting ammunition.
    action('key', 'right')
    action('buttons', 'A RA DDDA DRA')  # Enter 20 on the number pad.
    capture('rules_sniper', 'rules')
    action('buttons', 'BB UA')  # Back to Save and use.
    capture('rules_save', 'rules')
    action('buttons', 'DA')  # Save to first free filename.
    action('buttons', 'AA')  # Reopen editor and browse the saved files.
    capture('rules_reload', 'rules')
    action('buttons', 'A DDA UUUUU A DDD')
    capture('rules_restored', 'rules')
    action('buttons', 'LLLL')  # Invalid spawn, no ammo.
    action('buttons', 'BB UA')
    capture('rules_invalid', 'rules')
    action('buttons', 'A')  # Dismiss validation.
    action('buttons', 'BUA AA UUUA')  # Discard changes, open Hooked.
    action('buttons', 'DDDD A L')  # Map pickups, disable vehicles.
    capture('rules_vehicles', 'rules')
    action('buttons', 'B D A')  # Perks.
    capture('rules_perks', 'rules')
    action('buttons', 'B DD A DL DL DD')  # No bot mutations, one slot, select Leap.
    capture('rules_mutations', 'rules')
    action('buttons', 'A RR D R')  # Start with Leap, price 75.
    capture('rules_leap', 'rules')
    action('buttons', 'BB D A DD')
    capture('rules_zombie_ultimates', 'rules')
    action('type', '65')
    action('buttons', 'D RR DDDD A RRR')  # Ten seconds to recharge, force Wings.
    capture('rules_wings', 'rules')
    action('buttons', 'BB DD A R DA')  # Save progress, edit group.
    action('buttons', 'A URA')  # Append 1 and save using the on-screen keyboard.
    action('buttons', 'DR D')
    action('type', '275')
    capture('rules_group', 'rules')
    action('buttons', 'B D A DDD A')  # Mode settings, Zombies.
    capture('rules_zombies', 'rules')
    action('type', '175')
    action('buttons', 'D')
    action('type', '140')
    action('buttons', 'D RR D')
    action('type', '50')
    capture('rules_falls', 'rules')
    action('buttons', 'B D A DD R')  # CTF, capture with own flag away.
    capture('rules_ctf', 'rules')
    action('buttons', 'BB DDD A DA')  # Save the second profile.
    resize = width > 400 and height > 300
    if resize:
        # Compact mode drops section headings. Reopen with the desktop
        # menu's last selection and press Enter before moving the cursor.
        player_menu = symbols[MENU_SYMBOLS['playerconfig']]
        action('open', 'menu_playerconfig', delay=250)
        action('bottom', player_menu)
        action('key', 'escape')
        action('cmd', 'set r_customwidth 400; set r_customheight 300; vid_restart')
        action('open', 'menu_playerconfig', delay=1500)
        action('state', f'player_compact {player_menu}')
        action('key', 'enter')
    action('quit', delay=250)
    controls = output/'actions.txt'
    controls.write_text('\n'.join(script)+'\n')
    env = {**os.environ, 'SDL_VIDEODRIVER': 'offscreen', 'SDL_AUDIODRIVER': 'dummy',
           'LIBGL_ALWAYS_SOFTWARE': '1', 'LP_NUM_THREADS': '2',
           'LD_PRELOAD': str(shim), 'PP_MENU_SCRIPT': str(controls),
           'PP_MENU_ADD_OFFSET': symbols['Cbuf_AddText'],
           'PP_MENU_CLOSE_OFFSET': symbols['M_ForceMenuOff'],
           'PP_MENU_KEY_OFFSET': symbols['M_Keydown'],
           'PP_MENU_SET_GAMEPAD_OFFSET': symbols['Key_SetEventGamepadIndex'],
           'PP_MENU_DEPTH_OFFSET': symbols['m_menudepth'],
           'PP_MENU_POPUP_OFFSET': symbols['m_popup_string']}
    command = [str(runtime/'quake2'), '-portable', '-datadir', str(runtime),
               '+set', 'vid_renderer', args.renderer, '+set', 'vid_fullscreen', '0',
               '+set', 'r_mode', '-1', '+set', 'r_customwidth', str(width),
               '+set', 'r_customheight', str(height), '+set', 'r_menuscale', '-1',
               '+set', 's_initsound', '0', '+set', 'r_vsync', '0',
               '+set', 'allow_download', '0', '+set', 'vid_maxfps', '60',
               '+set', 'logfile', '2', '+set', 'developer', '1']
    with (output/'console.log').open('w') as log:
        result = subprocess.run(command, cwd=runtime, env=env, stdout=log,
                                stderr=subprocess.STDOUT, timeout=180)
    log = (output/'console.log').read_text(errors='replace')
    snapshots = {state['label']: state for state in
                 (json.loads(line) for line in re.findall(r'PP_MENU_STATE (.+)', log))}
    errors, images = [], []

    def check(condition, message):
        if not condition:
            errors.append(message)

    screenshots = sorted((base/'scrnshot').glob('*.png'))
    check(len(screenshots) == len(captures), f'expected {len(captures)} screenshots; found {len(screenshots)}')
    for label, source in zip(captures, screenshots):
        dest = output/(label+'.png')
        shutil.copy2(source, dest)
        with dest.open('rb') as file:
            header = file.read(24)
        check(header[:8] == b'\x89PNG\r\n\x1a\n' and struct.unpack('>II', header[16:24]) == (width, height),
              f'{label}: wrong PNG size')
        images.append(str(dest))
    for label, menu in expectations.items():
        state = snapshots.get(label)
        check(state is not None, f'{label}: missing menu state')
        if state:
            check(state['depth'] > 0, f'{label}: menu did not open')
            if menu not in ('credits', 'quit', 'keyboard'):
                check(state['items'] > 0, f'{label}: no menu items')
                check(0 <= state['top'] <= state['cursor'] < state['items'], f'{label}: invalid selected row')
            if label.endswith('_bottom'):
                check(state['cursor'] >= snapshots[menu]['cursor'], f'{label}: navigation did not reach a later row')
                if width <= 400 and state['items'] > 7:
                    check(state['top'] > 0, f'{label}: long menu failed to scroll')
    check(result.returncode == 0, f'client exited {result.returncode}')
    check('PP_MENU_ERROR' not in log, 'runtime fixture reported an error')
    startup_log, _, gameplay_log = log.partition('PP_MENU_ACTION key enter')
    check('SpawnServer:' not in startup_log, 'startup loaded a map or demo')
    background = 'compact' if width * 3 < height * 4 else 'wide'
    check(f'loaded: pics/pp_menu_backyard_{background}.jpg' in startup_log,
          'startup background did not load')
    check(re.findall(r'^SpawnServer: (\S+)', gameplay_log, re.M) == ['pp_sandstorm_briefing'],
          'New Game did not start in the Sandstorm briefing room')
    check(snapshots.get('binding_prompt', {}).get('value') == 'Press a button...', 'binding prompt did not become active')
    check('reserved' in snapshots.get('reserved_save_popup', {}).get('popup', ''), 'reserved-slot popup did not open')
    for label, selected, value in [
        ('rules', 'Load ruleset', 'standard'), ('rules_load', 'standard', 'Preset'),
        ('rules_weapons', 'Sniper Rifle', 'Equipped'), ('rules_sniper', 'Sniper Rounds', '20'),
        ('rules_save', 'File name', 'custom1'), ('rules_reload', 'custom1', 'JSON'),
        ('rules_restored', 'Sniper Rounds', '20'), ('rules_invalid', 'Save and use', ''),
        ('rules_vehicles', 'Map vehicles', 'Off'), ('rules_perks', 'Enable perks', 'On'),
        ('rules_mutations', 'Leap', 'For sale'), ('rules_leap', 'Price', '75'),
        ('rules_zombie_ultimates', 'Spawn charge', 'Shared'), ('rules_wings', 'State', 'Forced'),
        ('rules_group', 'Starting Sprues', '275'),
        ('rules_zombies', 'Starting health', '125'), ('rules_falls', 'Fall damage', '50%'),
        ('rules_ctf', 'Capture while away', 'On'),
    ]:
        state = snapshots.get(label, {})
        check(state.get('selected') == selected and state.get('value') == value,
              f'{label}: expected {selected} / {value}')
    profile = base/'rulesets'/'custom1.json'
    check(profile.exists(), 'rules editor did not write custom1.json')
    if profile.exists():
        rules = json.loads(profile.read_text())
        check(rules['items']['sniper_rounds']['start'] == 20 and
              rules['items']['sniper_rifle']['start'] == 1 and
              not rules['items']['pistol']['allowed'] and not rules['items']['knife']['allowed'],
              'sniper preset or edited ammunition missing in saved file')
    profile = base/'rulesets'/'custom2.json'
    check(profile.exists(), 'rules editor did not write custom2.json')
    if profile.exists():
        rules = json.loads(profile.read_text())
        check(rules['progression'] == {'enabled': True, 'group': 'main1', 'retention_days': 1}
              and not rules['map_vehicles'] and rules['economy']['starting_sprues'] == 275
              and rules['perks']['grappling_hook']['state'] == 'forced',
              'edited group, progression, items or perks missing from second profile')
        modes = rules['modes']
        check(modes['zombie_health'] == 175 and modes['zombie_speed'] == 140
              and modes['zombie_jump'] == 160 and modes['zombie_fall_damage'] == 50
              and modes['ctf_away'], 'custom mode settings missing from second profile')
        mutations = rules['mutations']
        ultimates = rules['zombie_ultimates']
        check(not mutations['bots'] and mutations['slots'] == 1
              and mutations['leap'] == {'state': 'equipped', 'cost': 75}
              and ultimates['wings']['state'] == 'forced' and ultimates['bots']
              and ultimates['spawn_charge'] == 65 and ultimates['recharge_seconds'] == 10,
              'custom zombie rules missing from second profile')
    if resize:
        compact = snapshots.get('player_compact', {})
        check(compact.get('depth', 0) > 0 and
              0 <= compact['cursor'] < compact['items'] <= snapshots['playerconfig_bottom']['cursor'],
              'Player Setup did not restore a valid selection after switching to compact mode')
    for label, choice in [('solo_hill', 'King of the Hill'), ('solo_survival', 'Survival'),
                          ('solo_zombies', 'Zombies'), ('teams_on', 'Yes'), ('team_dm', 'Deathmatch'),
                          ('team_hill', 'King of the Hill'), ('team_survival', 'Survival'),
                          ('team_ctf', 'Capture the Flag'), ('teams_off', 'No'),
                          ('solo_dm', 'Deathmatch'), ('coop_mode', 'Co-op'),
                          ('coop_bleedout', '30'), ('coop_revive', '1.5'), ('coop_health', '50')]:
        check(snapshots.get(label, {}).get('value') == choice, f'{label}: expected {choice}')
    for label, slots in [('slots_initial', '4'), ('slots_raised', '5'), ('slots_restored', '4')]:
        state = snapshots.get(label, {})
        check(state.get('selected') == 'max players' and state.get('value') == slots,
              f'{label}: expected max players to be {slots}')
    for label, value in [('slots_cancel', '4'), ('slots_saved', '4'), ('hostname_saved', '1'),
                         ('player_name', 'a b'), ('player_cancel', 'a b')]:
        check(snapshots.get(label, {}).get('value') == value, f'{label}: expected {value}')
    for opened, closed in [('gamebird_keyboard', 'player_cancel'), ('slots_keyboard', 'slots_cancel')]:
        check(snapshots.get(opened, {}).get('depth') == snapshots.get(closed, {}).get('depth', 0) + 1,
              f'{opened}: keyboard did not open')
    check(re.search(r'^controller_line *$', log, re.M), 'on-screen console did not submit the command')
    check(snapshots.get('masked_keyboard', {}).get('depth') == 2, 'password prompt did not open the keyboard')
    for label, title in [('gamebird_keyboard', 'name'), ('slots_keyboard', 'max players'),
                         ('console_result', 'Console'), ('team_chat_keyboard', 'Team chat'),
                         ('masked_keyboard', 'Join password')]:
        check(snapshots.get(label, {}).get('title', '').startswith(title), f'{label}: expected {title}')
    for label in ('address_cancel', 'address_reopened'):
        state = snapshots.get(label, {})
        check(state.get('cursor') == 8 and state.get('value') == 'a1.a:2',
              f'{label}: address book entry changed or was lost')
    for label, value in [('address_direct', 'a1.a'), ('address_edited', 'BC'), ('address_limit', '1' * 59)]:
        check(snapshots.get(label, {}).get('value') == value, f'{label}: incorrect address')
    report = {'returncode': result.returncode, 'size': args.size, 'renderer': args.renderer,
              'registered_menus': entries, 'states': snapshots, 'screenshots': images, 'errors': errors}
    (output/'report.json').write_text(json.dumps(report, indent=2)+'\n')
    print(json.dumps({'output': str(output), 'menus': len(entries), 'screenshots': len(images), 'errors': errors}, indent=2))
    if errors:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
