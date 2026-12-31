#!/usr/bin/env python3
"""Run the blind bag playtest, or use --capture for a disposable offscreen test."""
import argparse
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
RELEASE = ROOT / 'release'
OUT = ROOT / 'build/blind-bags'
SLOTS = ('soldier', 'weapon', 'tank', 'zombie', 'helicopter', 'jeep', 'parachute', 'mounted')
FINISHES = 8
TOTAL = FINISHES * len(SLOTS)
WALL = 2 * TOTAL + 1
ARMORY = WALL + 14 * len(SLOTS) + 61  # Non-cosmetic unlocks
GUNS, COLS = 16, FINISHES + 2
INHERIT = '0' * GUNS
STYLE = ARMORY + GUNS * COLS
DONE = STYLE + 8
PAINTS = '012345678abcdefgh'
PARTIAL = (47, 77, 102, 21, 165, 75, 178, 85)
FULL = (255,) * len(SLOTS)


def stage(runtime, review, zombies=False, standard=False, gear=False):
    base = runtime/'baseq2'
    (base/'rulesets').mkdir(exist_ok=True, parents=True)
    for name in ['quake2', 'baseq2/game.so', 'ref_gl3.so', 'ref_gl1.so']:
        shutil.copy2(RELEASE/name, runtime/name)
    # Retire only the obsolete playtest symlink left by the standalone trial.
    old_pack = base/'blind-bags.pk3'
    if old_pack.is_symlink() and old_pack.resolve() == OUT/'blind-bags.pk3':
        old_pack.unlink()
    for path in (RELEASE/'baseq2/plastic-platoon.pk3',
                 (ROOT/'tests/fixtures/maps/operation-tank-test.pk3' if gear else RELEASE/'baseq2/operation-tile-tide.pk3')):
        if not (base/path.name).exists():
            (base/path.name).symlink_to(path)
    shutil.copytree(RELEASE/'baseq2/tuning', base/'tuning', dirs_exist_ok=True)
    rules = dict(starting_weapon='rifle', items=dict(rifle=dict(start=1), heavy_bullets=dict(start=100)),
                 ultimates=dict(resupply=dict(state='equipped'), battle_tank=dict(state='unlocked')),
                 progression=dict(enabled=True, group='blindbags'), economy=dict(starting_sprues=250))
    if gear:
        rules.update(ultimates=dict(mounted=dict(state='equipped'), spawn_charge=100),
                     perks=dict(parachute=dict(state='equipped')), map_vehicles=True)
    (base/'rulesets/bags.json').write_text(json.dumps(rules, indent=2))
    settings = dict(name='Scout', skin='soldier/green', sv_ruleset='standard' if standard else 'bags',
                    sv_matchmode=3 if zombies else 0, sv_team_deathmatch=0, deathmatch=1, singleplayer=0, coop=0,
                    maxclients=5, dmflags=528, fraglimit=15, timelimit=0, bot_fill=3 if zombies and not review else 0,
                    r_retexturing=1, public=0, r_vsync=0, vid_maxfps=60, cl_maxfps=60)
    command = [str(runtime/'quake2'), '-portable', '-datadir', str(runtime),
               '+set', 'ip', '127.0.0.1', '+set', 'public', '0']
    if review:
        video = dict(vid_renderer='gl3', vid_fullscreen=0, r_mode=-1,
                     r_customwidth=960, r_customheight=960, s_initsound=0)
        for k, v in video.items():
            command.extend(['+set', k, str(v)])
        settings.update(video, cheats=1, logfile=2, con_notifytime=0, cl_bob=0,
                        cl_blend=0, r_msaa_samples=0, gl3_intensity_2D=1, crosshair=0,
                        cl_mflash_tune_cam_back=-57, cl_mflash_tune_cam_right=49,
                        cl_mflash_tune_cam_up=4, cl_mflash_tune_target_up=3,
                        cl_mflash_tune_lookat=1, cl_mflash_tune_show_viewmodel=0)
    cfg = ''.join(f'set {k} "{v}"\n' for k, v in settings.items())
    if not standard:
        cfg += 'bind F3 "cmd qm_nav collection"\nbind F2 "cmd qm_nav unlocks"\n'
        cfg += 'bind F4 "cmd qm_nav bags"\nbind F5 "addbot"\nbind F6 "kill"\n'
    cfg += 'map pp_tank_test\n' if gear else 'map pp_tile_tide\n'
    (base/'trial.cfg').write_text(cfg)
    return command + ['+exec', 'trial.cfg']


def capture(runtime, command, output, *, gallery=False):
    sys.path.insert(0, str(ROOT/'tools/performance'))
    from qa_controls import compile_controls, FileControls
    lib, env = compile_controls(runtime, runtime, defines=['PP_MENU_QA'])
    controls = runtime/'commands.txt'
    controls.write_text('')
    env.update(SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy', SDL_HINT_EGL_DEVICE='1',
               LIBGL_ALWAYS_SOFTWARE='1', LP_NUM_THREADS='3', LD_PRELOAD=str(lib),
               XDG_CACHE_HOME=str(runtime/'cache'), PP_COLOR_CONTROLS=str(controls))
    output.mkdir(parents=True, exist_ok=True)
    log = output/(f'{gallery}.log' if gallery else 'console.log')
    base = runtime/'baseq2'
    group = 'main' if gallery == 'standard' else 'blindbags'
    profile = base/'progression'/group/'local1.json'
    # The second process must wait for its own spawn message.
    (base/'qconsole.log').unlink(missing_ok=True)
    with log.open('w') as f:
        game = subprocess.Popen(command, cwd=runtime, stdout=f, stderr=subprocess.STDOUT, env={**os.environ, **env})
    qa = FileControls(controls, log, game, timeout=12)

    def cmd(*commands):
        for text in commands:
            qa.console(text)
        time.sleep(.35)

    def shot(label):
        before = set((base/'scrnshot').glob('*.png'))
        qa.console('screenshot png')
        def complete():
            for file in set((base/'scrnshot').glob('*.png')) - before:
                if file.read_bytes().endswith(b'IEND\xaeB`\x82'):
                    return file
        path = qa.wait(complete, label)
        shutil.copyfile(path, output/(label+'.png'))
        print(label, flush=True)

    try:
        qa.wait(lambda: 'Scout entered the game' in (base/'qconsole.log').read_text(errors='replace')
                if (base/'qconsole.log').exists() else False, 'player profile', timeout=40)
        time.sleep(1.5)
        pose = '318 -671 32 -8 128' if gallery in ('standard', 'air') else '932 72 60 0 153'
        if gallery == 'gear':
            pose = '112 -1400 24 0 90'
        cmd('cl_bench_pose 0 ' + pose, 'set r_modulate 1.28', 'set fov 66')

        def nav(*keys):
            cmd(*('cmd qm_nav '+str(k) for k in keys))
            time.sleep(.28)

        def inventory():
            return json.loads(profile.read_text())['blind_bags']

        def expect(soldier=0, weapon=0, tank=0, zombie=0, helicopter=0, jeep=0,
                   parachute=0, mounted=0, *, armory=INHERIT, style=0):
            chosen = (soldier, weapon, tank, zombie, helicopter, jeep, parachute, mounted)

            def saved():
                bags = inventory()
                return (tuple(bags[s]['equipped'] for s in SLOTS) == chosen and
                        bags.get('armory', INHERIT) == armory and bags.get('style', 0) == style)

            qa.wait(saved, f'equipped {chosen} and armory {armory}')
            # Human snapshots suppress the infected finish. The compact form
            # is still used for players with only the original four slots.
            digits = ''.join(PAINTS[n] for n in chosen[:3]) + '0'
            if any(chosen[4:]) or armory != INHERIT or style:
                digits += ''.join(PAINTS[n] for n in chosen[4:]) + armory
            if style:
                digits += f'{style:02X}'
            key = f'bb{digits}_' if digits.strip('0') else ''
            qa.wait(lambda: qa.state()['clients'][0]['body_skin'] == f'soldier/{key}green',
                    'player configstring')
            color = f'bag{soldier:02d}' if soldier else 'green'
            assert qa.state()['clients'][0]['body_image'] == f'players/soldier/colors/body_{color}.png'

        def portrait(name):
            cmd('set vid_gamma 1.65', 'set cl_mflash_tune_mode 1')
            shot(name)
            cmd('set cl_mflash_tune_mode 0', 'set vid_gamma 1.2')

        def press(*keys):
            for key in keys:
                qa.action('key ' + key)
                time.sleep(.4)

        def screen(row, series=0):
            def visible():
                client = qa.state()['clients'][0]
                if not client['layouts'] & 4 or f'qmbags {row} ' not in client['layout']:
                    return False
                # Compare the server's actual menu payload to the saved kit,
                # including the last slot and last weapon on scrolled pages.
                values = shlex.split(client['layout'].partition('qmbags ')[2])
                end = 5 + 2*len(SLOTS)
                bags = inventory()
                expected = [bags[s][field] for field in ('owned', 'equipped') for s in SLOTS]
                return (list(map(int, values[5:end])) == expected and
                        values[end+2] == bags.get('armory', INHERIT) and
                        list(map(int, values[end+3:end+6])) ==
                        [series, bags.get('style', 0), bags.get('prestige', 0)])
            qa.wait(visible, f'collection cursor {row}')

        if gallery == 'standard':
            # Exercise real menu input on standard, with no test bindings.
            expect(3, 8, 2, 5)
            assert qa.state()['clients'][0]['layouts'] & 0x8000
            before = json.loads(profile.read_text())['sprues']
            press('Escape', 'Down')
            shot('pause')
            press('Return')
            screen(1)
            shot('main-collection')
            press('C')
            screen(WALL)
            shot('main-unlocks')
            press('B')
            screen(0)
            shot('main-bags')
            press('C', 'Right', 'Right', 'Return')
            screen(3)
            expect(0, 8, 2, 5)
            press('Down', 'Left', 'Left', 'Left')
            screen(16)
            shot('main-gold')
            # Cross the page boundary, equip a finish on each new model,
            # then check that returning from Done reaches the final tile.
            press('Down', 'Down', 'Down', 'Return')
            expect(0, 8, 2, 5, 8)
            screen(40)
            shot('main-helicopter')
            for row in (47, 54, 61):
                press('Down', 'Left', 'Return')
                screen(row)
            kit = (0, 8, 2, 5, 8, 7, 6, 5)
            expect(*kit)
            shot('main-equipment')
            press('Down')
            screen(DONE)
            press('Up')
            screen(TOTAL)
            press('G')
            screen(ARMORY)
            shot('main-armory')
            # Deep Sea is locked on weapons. Tiger Stripe is owned and can
            # be pinned to the M9 independently of the shared gold finish.
            press('Right', 'Right', 'Return')
            screen(ARMORY + 2)
            expect(*kit)
            press('Right', 'Return')
            pistol = '3' + INHERIT[1:]
            expect(*kit, armory=pistol)
            screen(ARMORY + 3)
            shot('main-armory-pistol')
            # Check both special columns on a second gun and wrap vertically
            # to the last row without overwriting the pistol selection.
            press('Down', 'Left', 'Left', 'Left', 'Left', 'Return')
            screen(ARMORY + 2*COLS - 1)
            expect(*kit, armory='39' + INHERIT[2:])
            press('Right', 'Return', 'Up', 'Up')
            expect(*kit, armory=pistol)
            screen(STYLE - COLS)
            shot('main-armory-last')
            press('G')
            screen(FINISHES + 1)
            press('Escape')
            qa.wait(lambda: not qa.state()['clients'][0]['layouts'] & 4, 'resume via Escape')
            assert json.loads(profile.read_text())['sprues'] == before
            assert qa.state()['clients'][0]['gunmodel'] == 'models/weapons/v_blast/tris.md2'
            cmd('set vid_gamma 1.45')
            shot('main-pistol')
            portrait('main-player')

            # A dead player has the full tab strip. Walk through Bags both
            # ways, enter it, then back out of a grid without respawning.
            cmd('cmd kill')
            qa.wait(lambda: qa.state()['clients'][0]['pm_type'] in (2, 3), 'death screen')

            def tab(token):
                qa.wait(lambda: qa.state()['clients'][0]['layout'].startswith('quartermaster ' + token + ' '),
                        token + ' tab')

            press('Return')
            tab('qmperks')
            press('Left')
            tab('qmbagtab')
            shot('main-bags-tab')
            press('Right')
            tab('qmperks')
            press('Left', 'Return')
            screen(0)
            press('Down', 'Right')
            screen(2)
            press('Escape')
            tab('qmbagtab')
            press('Left')
            tab('qmup')
            press('Right', 'Escape')
            qa.wait(lambda: not qa.state()['clients'][0]['layouts'] & 4, 'close from tab strip')
            assert json.loads(profile.read_text())['sprues'] == before
            return
        if gallery == 'gear':
            expect(3, 8, 2, 8)
            qa.wait(lambda: qa.state()['clients'][0]['layouts'] & 256, 'jeep available')
            cmd('+use')
            cmd('-use')
            qa.wait(lambda: qa.state()['clients'][0]['layouts'] & 512, 'jeep driver')
            # Neutral lights keep the range's red wash off the paint swatches.
            cmd('set fov 74', 'set vid_gamma 1.55', 'set gl3_colorlight 0', 'set r_modulate 1.6')
            nav('collection', 'down', 'down', 'down')
            nav('down', 'down', 'left', 'select')
            expect(3, 8, 2, 8, jeep=8)
            nav('close')
            shot('jeep-driving')
            cmd('+use')
            cmd('-use')
            qa.wait(lambda: not qa.state()['clients'][0]['layouts'] & 512, 'jeep parked')
            cmd('cl_bench_pose 0 -180 -1488 24 0 90')
            nav('collection', 'down', 'down', 'down')
            nav('down', 'down', 'down', 'down')
            nav('right', 'right', 'select')
            expect(3, 8, 2, 8, jeep=8, mounted=3)
            nav('close')
            cmd('ultimate')
            qa.wait(lambda: any(e['model'].endswith('/field_stand/tris.md2') and
                    e['flags'] & 0x00400000 and e['skinnum'] == 0 and
                    e['attached'][0].endswith('/g_chain/tris.md2') for e in
                    qa.record('enemy_state', 'PP_COLOR_ENEMIES ')['entities']), 'mounted M60 deployed')
            cmd('cl_bench_pose 0 -111 -1494 24 12 142', 'set cl_gun 0', 'set fov 75')
            time.sleep(3.2)
            shot('mounted-deployed')
            nav('collection', 'down', 'down', 'down')
            nav('down', 'down', 'down')
            nav('left', 'left', 'left', 'select')
            expect(3, 8, 2, 8, jeep=8, parachute=6, mounted=3)
            nav('close')
            cmd('set fov 100', 'set r_modulate 2', 'cl_bench_pose 0 0 -730 340 -85 90')
            cmd('+moveup')
            qa.wait(lambda: qa.state()['clients'][0]['pm_flags'] & 1024, 'parachute deployed', timeout=3)
            shot('parachute-open')
            cmd('-moveup')
            return
        if gallery == 'air':
            expect(3, 8, 2, 8)
            cmd('ultimate')
            qa.wait(lambda: qa.state()['clients'][0]['layouts'] & 16, 'boarding prompt')
            cmd('+use')
            cmd('-use')

            def piloting():
                client = qa.state()['clients'][0]
                if not client['layouts'] & 32 or client['gunindex']:
                    return False
                entities = qa.record('enemy_state', 'PP_COLOR_ENEMIES ')['entities']
                return any(e['model'].endswith('/plastic_helicopter/body.md2') and
                           e['flags'] & 0x00400000 and e['skinnum'] == client['playernum']
                           for e in entities)

            qa.wait(piloting, 'local player owns the helicopter')
            cmd('set vid_gamma 1.3', 'set fov 99', '+moveup')
            time.sleep(1.6)
            cmd('-moveup')
            shot('cockpit-original')
            press('Escape', 'Down', 'Return')
            screen(1)
            press('Down', 'Down', 'Down', 'Down', 'Left', 'Return')
            screen(40)
            expect(3, 8, 2, 8, 8)
            press('Escape')
            qa.wait(piloting, 'still piloting after equipping Gold Rush')
            shot('cockpit-gold')
            return
        if gallery == 'field':
            expect(3, 8, 2, 8)
            cmd('ultimate')
            def driven():
                entities = qa.record('enemy_state', 'PP_COLOR_ENEMIES ')['entities']
                return sum('plastic_tank/' in e['model'] and bool(e['flags'] & 0x00400000)
                           for e in entities) == 2
            time.sleep(.6)
            cmd('+use')
            cmd('-use')
            qa.wait(driven, 'driver owns both hull and turret')
            press('Escape', 'Down', 'Return')
            screen(1)
            press('Down', 'Down', 'Return')
            expect(3, 8, 1, 8)
            press('Right', 'Return', 'Escape')
            expect(3, 8, 2, 8)
            qa.wait(driven, 'still driving after using the collection')
            cmd('set vid_gamma 1.55', 'set fov 92')
            shot('driving')
            return
        if gallery in ('zombies', 'wings'):
            def logged(phrase):
                return phrase in (base/'qconsole.log').read_text(errors='replace')
            press('Escape', 'Down')
            shot('zombies-pause')
            press('Return')
            screen(1)
            press('B')
            screen(0)
            shot('zombies-bags')
            press('D')
            shot('zombies-tabs')
            press('Escape')
            cmd('notarget', 'addbot', 'addbot', 'addbot')
            qa.wait(lambda: logged('Zombies round 1 started'), 'infection', timeout=50)
            if not logged('Scout is the first zombie'):
                # Convert a survivor to infected while teammates keep the round live.
                for _ in range(40):
                    cmd('cmd kill')
                    if logged('Scout turned into a zombie'):
                        break
                else:
                    raise RuntimeError('Could not enter the infected team')
                for _ in range(40):
                    cmd('cmd qm_nav open', 'cmd qm_nav spawn')
                    if qa.state()['clients'][0]['body_skin'] == 'soldier/bb0008_gray':
                        break
            qa.wait(lambda: qa.state()['clients'][0]['body_skin'] == 'soldier/bb0008_gray',
                    'infected uniform after map change')
            cmd('cl_bench_pose 0 932 72 60 0 153', 'set fov 66')
            time.sleep(1)
            portrait('infected')
            nav('collection', 'down', 'down', 'down', 'left', 'select')
            qa.wait(lambda: qa.state()['clients'][0]['body_skin'] == 'soldier/gray', 'live infected reset')
            nav('select', 'close')
            qa.wait(lambda: qa.state()['clients'][0]['body_skin'] == 'soldier/bb0008_gray', 'live infected equip')
            if gallery == 'wings':
                nav('collection', 'series', 'down', 'down')
                nav('down', 'left', 'left', 'left', 'select')
                screen(30, 1)
                nav('close')
                qa.wait(lambda: qa.state()['clients'][0]['body_skin'] == 'soldier/bb000f_gray',
                        'infected Cosmic finish')
                cmd('set vid_gamma 1.6')
                shot('cosmic-claws')
                cmd('ultimate')
                time.sleep(.6)
                cmd('set cl_mflash_tune_cam_back -88', 'set cl_mflash_tune_cam_right 29')
                portrait('cosmic-wings')
            return
        if gallery == 'series':
            expect(3, 8, 2, 5)
            nav('collection')
            press('R')
            screen(1, 1)
            shot('series-locked')
            press('B')
            screen(0, 1)
            shot('series-counter')
            press('Return')
            qa.wait(lambda: json.loads(profile.read_text())['sprues'] == 200, 'Series 02 purchase')
            bags = inventory()
            assert sum(bags[s]['owned'].bit_count() for s in SLOTS) == TOTAL+1
            assert all(255 <= bags[s]['owned'] < 16384 for s in SLOTS)
            assert bags['prestige'] == 1 and bags['pellets'] == 5
            shot('series-reveal')
            nav('collection', 'left', 'select')
            screen(8, 1)
            expect(16, 8, 2, 5)
            shot('prestige')
            nav('down', 'left', 'select')
            screen(15, 1)
            expect(16, 15, 2, 5)
            shot('holographic')
            press('V')
            screen(STYLE, 1)
            nav('select', 'down', 'select', 'down')
            nav('select', 'down', 'select', 'down')
            nav('select', 'down', 'select', 'down')
            nav('select')
            expect(16, 15, 2, 5, style=127)
            shot('collector')
            nav('down', 'select')
            screen(STYLE+7, 1)
            expect(16, 15, 2, 5, style=191)
            shot('style')
            nav('close')
            portrait('marshal')
            cmd('set r_hudscale 3', 'cmd score')
            shot('badge')
            return
        if gallery == 'restore':
            expect(16, 15, 2, 5, style=191)
            assert json.loads(profile.read_text())['sprues'] == 200 and inventory()['prestige'] == 1
            nav('style')
            screen(STYLE)
            shot('restored-style')
            nav('close')
            return
        if gallery == 'showcase':
            nav('collection', 'series', 'right', 'right')
            screen(3, 1)
            shot('afterglow')
            nav('left', 'left', 'select', 'close')
            expect(9, 8, 2, 5)
            portrait('toy-box')
            nav('collection', 'right', 'right')
            nav('select', 'down', 'right', 'select')
            screen(12, 1)
            expect(11, 12, 2, 5)
            shot('magma')
            nav('down', 'right', 'select')
            screen(21, 1)
            shot('chrome')
            nav('down', 'right', 'select')
            screen(30, 1)
            shot('cosmic')
            nav('down', 'right', 'select')
            screen(39, 1)
            shot('series-heli')
            nav('down', 'right', 'right', 'right')
            screen(42, 1)
            shot('sea-glass')
            nav('armory', 'down', 'right', 'right')
            nav('right', 'right', 'right', 'right', 'select')
            screen(ARMORY + COLS + 6, 1)
            expect(11, 12, 13, 14, 15, armory='0f' + INHERIT[2:])
            shot('series-armory')
            nav('series')
            screen(ARMORY + COLS + 6)
            shot('cross-series')
            nav('series', 'unlocks', 'down', 'left')
            screen(WALL + 27, 1)
            shot('all-complete')
            nav('close')
            portrait('afterglow-soldier')
            shot('cosmic-rifle')
            return
        if gallery == 'complete':
            # Restore a mixed kit, craft the last item and verify duplicate handling.
            expect(3, 8, 2, 5)
            nav('open', 'collection', 'down', 'down', 'down', 'left')
            shot('last-tile')
            nav('select', 'select')
            expect(3, 8, 2, 8)
            bags = inventory()
            assert bags['pellets'] == 0 and sum(bags[s]['owned'].bit_count() for s in SLOTS) == TOTAL
            shot('complete')
            assert inventory()['prestige'] == 1
            nav('down')
            screen(40)
            shot('helicopter-gold')
            nav('down')
            screen(48)
            shot('jeep-gold')
            nav('down', 'left', 'left')
            screen(54)
            shot('parachute-arcade')
            nav('down', 'left', 'left', 'left')
            screen(59)
            shot('mounted-tiger')
            nav('armory', 'down', 'down', 'down')
            nav('down', 'down', 'down')
            nav('left', 'left')
            screen(ARMORY + 6*COLS + 8)
            shot('m60-gold')
            nav('down', 'down', 'down')
            nav('left', 'left', 'select')
            screen(ARMORY + 9*COLS + 6)
            expect(3, 8, 2, 8, armory='0'*9 + '6' + '0'*6)
            shot('rocket-arcade')
            nav('select')
            expect(3, 8, 2, 8)
            nav('unlocks', 'down')
            nav('left')
            shot('classic-wall')
            nav('bags', 'select')
            qa.wait(lambda: inventory()['pellets'] == 1, 'duplicate')
            shot('duplicate')
            nav('bags', 'select')
            assert json.loads(profile.read_text())['sprues'] == 200
            return
        if gallery:
            nav('bags')
            shot('shop')
            nav('up', 'down', 'right', 'right')
            nav('right', 'right', 'right', 'right', 'right')
            screen(WALL + 14 + 7)
            shot('all-locked')
            nav('select')
            shot('craft')
            nav('select')
            shot('gold-reveal')
            assert inventory()['pellets'] == 0 and inventory()['weapon']['owned'] == 205
            nav('select')
            expect(weapon=8)
            shot('collection')
            nav('unlocks', 'down')
            nav('left')
            shot('all-unlocks')
            nav('close')
            portrait('green-gold')
            shot('rifle-gold')
            nav('open', 'collection', 'right', 'right')
            shot('preview')
            expect(weapon=8)
            nav('select')
            expect(3, 8)
            shot('paired')
            nav('close')
            portrait('tiger-gold')
            shot('tiger-rifle')
            nav('open', 'collection', 'down', 'down', 'right', 'select')
            expect(3, 8, 2)
            shot('tank')
            nav('down', 'right', 'right', 'right', 'select')
            expect(3, 8, 2, 5)
            shot('zombie')
            nav('collection', 'right', 'right', 'select')
            expect(0, 8, 2, 5)
            nav('down', 'left', 'left', 'left')
            shot('restored')
            nav('up', 'right', 'right', 'right', 'select')
            expect(3, 8, 2, 5)
            nav('close')
            return

        time.sleep(.8)
        portrait('standard')
        nav('bags')
        shot('counter')
        nav('down')
        shot('empty')
        nav('up', 'select')
        shot('reveal')
        data = json.loads(profile.read_text())
        print(data['blind_bags'], flush=True)
        masks = [inventory()[s]['owned'] for s in SLOTS]
        assert data['sprues'] == 225 and sum(m.bit_count() for m in masks) == 1
        nav('select')
        expect(*(m.bit_length() for m in masks))
        shot('equipped')
        nav('bags')
        shot('cosmetic-only')
        nav('close')
        # Respawn and suicide delays use server frames, which can lag wall
        # time on a software renderer. Wait for the server to acknowledge.
        for _ in range(30):
            cmd('cmd kill')
            if qa.state()['clients'][0]['pm_type'] in (2, 3):
                break
        else:
            raise RuntimeError('Player did not reach the death screen')
        cmd('cmd qm_nav open', 'cmd qm_nav spawn')
        qa.wait(lambda: 'Blind Bag bonus:' in (base/'qconsole.log').read_text(errors='replace'),
                'spawn bonus', timeout=30)
        time.sleep(1.9)
        shot('bonus')
        expect(*(m.bit_length() for m in masks))
    finally:
        if game.poll() is None:
            qa.console('quit')
            try:
                game.wait(timeout=5)
            except subprocess.TimeoutExpired:
                game.terminate()
                game.wait(timeout=5)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--capture', action='store_true')
    p.add_argument('--only', choices=['menu', 'gallery', 'complete', 'field', 'air', 'gear', 'series', 'showcase', 'wings'], help='capture a single flow with a prepared profile')
    p.add_argument('--field', action='store_true', help='also drive a tank, spawn infected and pilot a helicopter')
    p.add_argument('--zombies', action='store_true', help='play Zombies with the same saved cosmetics')
    args = p.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    if args.capture:
        with tempfile.TemporaryDirectory(dir=OUT) as folder:
            runtime = Path(folder)
            command = stage(runtime, True)
            # Limit the run to one flow when profiling the menu or field.
            path = runtime/'baseq2/progression/blindbags/local1.json'
            checks = {'menu': (47, 205, *PARTIAL[2:]), 'gallery': PARTIAL,
                      'complete': (255, 255, 255, 127, *FULL[4:]), 'air': FULL, 'field': FULL, 'gear': FULL,
                      'series': FULL, 'showcase': (16383,)*len(SLOTS), 'wings': (16383,)*len(SLOTS)}
            if args.only:
                path.parent.mkdir(parents=True)
                path.write_text(json.dumps(dict(version=1, last_seen=int(time.time()), sprues=225,
                    preferred_ultimate=0, frags=0, deaths=0, ammo=0, health=0, best_streak=0,
                    sprues_found=0, zombie={}, blind_bags={s: {} for s in SLOTS})))
                flows = [(args.only, checks[args.only])]
            else:
                capture(runtime, command, OUT/'captures')
                flows = [(name, checks[name]) for name in ('gallery', 'complete')]
            for name, masks in flows:
                fixture = json.loads(path.read_text())
                # Mix purchases and remaining gaps for the full server inventory.
                full = name in ('complete', 'field', 'air', 'gear', 'series', 'showcase', 'wings')
                fixture.update(owned_perks=1023 if full else 93, preferred_perks=1,
                               owned_ultimates=2046 if full else 100,
                               reinforced_body=5 if full else 2, reinforced_vest=5 if full else 3,
                               bandolier=5, field_training=5 if full else 1, lucky_soldier=5 if full else 0)
                fixture['zombie'].update(owned_mutations=1023 if full else 199, mutations=1,
                                         owned_ultimates=126 if full else 18, ultimate=4 if name == 'wings' else 1)
                bags = fixture['blind_bags']
                bags['pellets'] = 5 if name in ('gallery', 'complete', 'series') else 0
                bags['armory'] = INHERIT
                selected = ((0,)*len(SLOTS) if name == 'gallery' else
                            (3, 8, 2, 8 if name in ('air', 'field', 'gear', 'wings') else 5, 0, 0, 0, 0))
                for slot, owned, equipped in zip(SLOTS, masks, selected, strict=True):
                    bags[slot]['owned'] = owned
                    if name != 'complete' or args.only:
                        bags[slot]['equipped'] = equipped
                path.write_text(json.dumps(fixture))
                if name == 'wings':
                    command = stage(runtime, True, zombies=True)
                    ruleset = runtime/'baseq2/rulesets/bags.json'
                    rules = json.loads(ruleset.read_text())
                    rules['zombie_ultimates'] = dict(wings=dict(state='equipped'), spawn_charge=100)
                    ruleset.write_text(json.dumps(rules))
                    capture(runtime, command, OUT/'captures', gallery=name)
                if name == 'gear':
                    capture(runtime, stage(runtime, True, gear=True), OUT/'captures', gallery=name)
                if name in ('gallery', 'complete', 'series', 'showcase'):
                    capture(runtime, command, OUT/'captures', gallery=name)
                if name == 'series':
                    capture(runtime, command, OUT/'captures', gallery='restore')
                if name == 'menu' or (name == 'gallery' and not args.only):
                    # Seed a separate, disposable standard profile for the pause-menu test.
                    normal = runtime/'baseq2/progression/main/local1.json'
                    normal.parent.mkdir(exist_ok=True)
                    shutil.copyfile(path, normal)
                    capture(runtime, stage(runtime, True, standard=True), OUT/'captures', gallery='standard')
                    command = stage(runtime, True)
            def vehicle(name, ultimate):
                command = stage(runtime, True)
                ruleset = runtime/'baseq2/rulesets/bags.json'
                rules = json.loads(ruleset.read_text())
                rules['ultimates'] = {ultimate: dict(state='equipped'), 'spawn_charge': 100}
                ruleset.write_text(json.dumps(rules))
                capture(runtime, command, OUT/'captures', gallery=name)

            if args.field or args.only == 'field':
                vehicle('field', 'battle_tank')
                command = stage(runtime, True, zombies=True)
                capture(runtime, command, OUT/'captures', gallery='zombies')
            if args.field or args.only == 'air':
                vehicle('air', 'helicopter')
    else:
        runtime = OUT/'play'
        subprocess.run(stage(runtime, False, zombies=args.zombies), cwd=runtime, check=True)


if __name__ == '__main__':
    main()
