#!/usr/bin/env python3
"""Launch the real client with isolated configs to check controller migration."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class ControllerMigrationTest(unittest.TestCase):
    def test_saved_bindings_and_later_customization(self):
        with tempfile.TemporaryDirectory(prefix='pp-controller-test-') as folder:
            runtime = Path(folder)
            base = runtime / 'baseq2'
            base.mkdir()
            for name in ('quake2', 'ref_soft.so'):
                shutil.copy2(ROOT / 'release' / name, runtime / name)
            (base / 'plastic-platoon.pk3').symlink_to(ROOT / 'release/baseq2/plastic-platoon.pk3')
            config = base / 'config.cfg'
            config.write_text('unbindall\nbind SHOULDR_RIGHT "weapnext"\n'
                              'bind TRIG_RIGHT "+attack"\n')

            def launch():
                command = [str(runtime / 'quake2'), '-portable', '-datadir', str(runtime),
                           '+set', 'vid_renderer', 'soft', '+set', 'vid_fullscreen', '0',
                           '+set', 's_initsound', '0', '+bind', 'TRIG_LEFT',
                           '+bind', 'SHOULDR_RIGHT', '+bind', 'TRIG_RIGHT',
                           '+bind', 'BTN_SOUTH', '+bind', 'BTN_BACK', '+quit']
                result = subprocess.run(command, cwd=runtime,
                    env={**os.environ, 'SDL_VIDEODRIVER': 'dummy', 'SDL_AUDIODRIVER': 'dummy'},
                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=30)
                self.assertEqual(result.returncode, 0, result.stdout)
                return result.stdout

            output = launch()
            self.assertIn('"TRIG_LEFT" = "+ads"', output)
            self.assertIn('"SHOULDR_RIGHT" = "quickgrenade"', output)
            saved = config.read_text()
            self.assertIn('set pp_controller_bindings "7"', saved)
            self.assertIn('bind F12 "screenshot"', saved)
            self.assertIn('bind TRIG_RIGHT "+attack"', saved)
            self.assertIn('bind h "cyclegrenade"', saved)
            self.assertIn('bind q "ultimate"', saved)
            for key, command in {
                'TRIG_RIGHT': '+attack', 'BTN_SOUTH': '+moveup',
                'BTN_EAST': '+movedown', 'BTN_WEST': '+use',
                'BTN_NORTH': 'ultimate', 'SHOULDR_LEFT': 'weapprev',
                'STICK_LEFT': '+walk', 'STICK_RIGHT': 'cyclegrenade',
                'DP_UP': 'invuse', 'DP_DOWN': 'inven',
                'DP_LEFT': 'weapprev', 'DP_RIGHT': 'weapnext', 'BTN_BACK': '+scores',
            }.items():
                self.assertIn(f'bind {key} "{command}"', saved)
            # Normal shutdown/restart retains the upgraded bindings.
            output = launch()
            self.assertIn('"TRIG_LEFT" = "+ads"', output)
            self.assertIn('"SHOULDR_RIGHT" = "quickgrenade"', output)
            # Later remaps and intentional unbinds are not overwritten.
            config.write_text(config.read_text().replace('bind TRIG_LEFT "+ads"\n', '')
                              .replace('bind SHOULDR_RIGHT "quickgrenade"',
                                       'bind SHOULDR_RIGHT "weapnext"'))
            output = launch()
            self.assertNotIn('"TRIG_LEFT" = "+ads"', output)
            self.assertIn('"SHOULDR_RIGHT" = "weapnext"', output)
            # Version 2 must not refill deliberate unbinds after its first upgrade.
            config.write_text(config.read_text().replace('bind BTN_SOUTH "+moveup"\n', '')
                              .replace('bind TRIG_RIGHT "+attack"', 'bind TRIG_RIGHT "+use"'))
            output = launch()
            self.assertNotIn('"BTN_SOUTH" = "+moveup"', output)
            self.assertIn('"TRIG_RIGHT" = "+use"', output)
            # Existing v1 users get the missing controls without reviving an
            # intentionally unbound v1 ADS button or overwriting custom fire.
            config.write_text('unbindall\nset pp_controller_bindings "1"\n'
                              'bind TRIG_RIGHT "+use"\n')
            output = launch()
            self.assertIn('"BTN_SOUTH" = "+moveup"', output)
            self.assertIn('"BTN_BACK" = "+scores"', output)
            self.assertIn('"TRIG_RIGHT" = "+use"', output)
            self.assertNotIn('"TRIG_LEFT" = "+ads"', output)
            # An existing custom layout is also preserved on first upgrade.
            config.write_text('unbindall\nbind TRIG_LEFT "+moveup"\n'
                              'bind SHOULDR_RIGHT "+moveright"\n'
                              'bind STICK_RIGHT "+movedown"\nbind h "help"\n')
            output = launch()
            self.assertIn('"TRIG_LEFT" = "+moveup"', output)
            self.assertIn('"SHOULDR_RIGHT" = "+moveright"', output)
            saved = config.read_text()
            self.assertIn('bind STICK_RIGHT "+movedown"', saved)
            self.assertIn('bind h "help"', saved)
            config.write_text('unbindall\nset pp_controller_bindings "3"\nbind STICK_LEFT "+speed"\n')
            launch()
            self.assertIn('bind STICK_LEFT "+walk"', config.read_text())
            config.write_text('unbindall\nset pp_controller_bindings "3"\nbind STICK_LEFT "+use"\n')
            launch()
            self.assertIn('bind STICK_LEFT "+use"', config.read_text())
            config.write_text('unbindall\nset pp_controller_bindings "4"\nbind q "weapprev"\n'
                              'bind BTN_NORTH "quickgrenade"\nbind SHOULDR_RIGHT "+moveright"\n')
            launch()
            self.assertIn('bind q "weapprev"', config.read_text())
            self.assertIn('bind BTN_NORTH "quickgrenade"', config.read_text())
            config.write_text('unbindall\nset pp_controller_bindings "5"\n')
            launch()
            self.assertNotIn('bind q "ultimate"', config.read_text())
            self.assertIn('bind F12 "screenshot"', config.read_text())
            config.write_text(config.read_text().replace('bind F12 "screenshot"\n', ''))
            launch()
            self.assertNotIn('bind F12 ', config.read_text())
            config.write_text('unbindall\nset pp_controller_bindings "5"\nbind F12 "help"\n')
            launch()
            self.assertIn('bind F12 "help"', config.read_text())
            # Tab shows the scores while held. The inventory moves to I, once.
            def upgraded(binds):
                config.write_text('unbindall\nset pp_controller_bindings "6"\n' + binds)
                launch()
                return config.read_text()
            saved = upgraded('bind TAB "inven"\nbind DP_DOWN "inven"\nbind BTN_BACK "score"\n')
            for line in ('bind TAB "+scores"', 'bind i "inven"', 'bind BTN_BACK "+scores"', 'bind DP_DOWN "inven"'):
                self.assertIn(line, saved)
            config.write_text(saved.replace('bind i "inven"\n', ''))
            launch()
            self.assertNotIn('bind i ', config.read_text())
            saved = upgraded('bind TAB "+use"\nbind BTN_BACK "wave"\n')
            self.assertIn('bind TAB "+use"', saved)
            self.assertIn('bind BTN_BACK "wave"', saved)
            self.assertNotIn('bind i ', saved)
            saved = upgraded('bind TAB "inven"\nbind i "+use"\n')
            self.assertIn('bind TAB "+scores"', saved)
            self.assertIn('bind i "+use"', saved)
            saved = upgraded('bind TAB "inven"\nbind k "inven"\n')
            self.assertNotIn('bind i ', saved)


if __name__ == '__main__':
    unittest.main()
