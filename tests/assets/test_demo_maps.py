"""Check the real demo assets against the campaign and multiplayer entry points."""
from pathlib import Path
import re
import struct
import sys
import unittest
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/assets'))
from demo_maps import MISSIONS, OVERLAY_MAP, verify_pack

BASE = ROOT / 'baseq2'
CHAIN = ('pp_sandstorm_briefing', 'pp_garden_infiltration',
         'pp_sandbox_assault', 'pp_swing_extraction')
ARENAS = ('pp_sandbox2', 'pp_tile_tide', 'pp_playroom')


class DemoMaps(unittest.TestCase):
    def test_inventory_and_playlist(self):
        expected = set(CHAIN + ARENAS)
        self.assertEqual({OVERLAY_MAP, *MISSIONS.values()}, expected)
        self.assertEqual({p.stem for p in (BASE / 'maps').glob('*.bsp')}, expected)
        self.assertEqual({p.name for p in BASE.glob('operation-*.pk3')}, set(MISSIONS))
        playlist = (ROOT / 'src/client/menu/playlist.inc').read_text()
        self.assertEqual(re.findall(r'\{"[^"]+",\s*"(pp_\w+)"\}', playlist), list(ARENAS))
        for cfg in BASE.glob('*.cfg'):
            for target in re.findall(r'\b(?:game)?map\s+\*?(pp_\w+)', cfg.read_text()):
                self.assertIn(target, expected, cfg)

    def test_campaign_exits_and_packed_copies(self):
        self.assertIn(f'alias newgame "map {CHAIN[0]}"', (BASE / 'default.cfg').read_text())
        exits = dict(zip(CHAIN, (*CHAIN[1:], f'*{CHAIN[0]}$debrief')))
        for pack, level in MISSIONS.items():
            verify_pack(BASE / pack, level)
            name = f'maps/{level}.bsp'
            with ZipFile(BASE / pack) as archive:
                bsp = archive.read(name)
            self.assertEqual(bsp, (BASE / name).read_bytes(), level)
            if level in exits:
                start, size = struct.unpack_from('<ii', bsp, 8)
                targets = re.findall(rb'"map"\s*"([^"]+)"', bsp[start:start + size])
                self.assertEqual(set(targets), {exits[level].encode()}, level)


if __name__ == '__main__':
    unittest.main()
