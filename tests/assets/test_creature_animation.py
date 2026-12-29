#!/usr/bin/env python3
"""Check that creature deaths visibly roll onto their backs and settle quickly."""
from pathlib import Path
import sys
import unittest
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/assets'))
from md2_assets import MD2
from build_insect_trial import geometry


class CreatureAnimationTests(unittest.TestCase):
    def test_death_finishes_upside_down_and_on_the_floor_by_frame_49(self):
        for species in ('ant', 'spider'):
            with self.subTest(species=species):
                model = MD2.read((ROOT / f'baseq2/models/monsters/{species}/tris.md2').read_bytes())
                # The current GLB exporter concatenates named parts in bake order.
                start = 0
                for name, vertices, _ in geometry(species)[1]:
                    if name == 'HindShell':
                        break
                    start += len(vertices)
                else:
                    self.fail('Missing abdomen')
                shell = model.positions[:, start:start + len(vertices)]
                end = 50 if species == 'ant' else 54
                self.assertEqual([n.rstrip(b'\0').decode() for n in model.names[44:]], [f'death{i:02}' for i in range(end - 44)])
                upright = shell[44]
                inverted = shell[49]
                upright = upright - upright.mean(axis=0)
                inverted = inverted - inverted.mean(axis=0)
                alignment = (upright * inverted).sum(axis=0) / (
                    np.linalg.norm(upright, axis=0) * np.linalg.norm(inverted, axis=0))
                self.assertGreater(alignment[0], .95)
                self.assertLess(alignment[1], -.95)
                self.assertLess(alignment[2], -.95)
                for frame in range(44, end):
                    self.assertAlmostEqual(float(model.positions[frame,:,2].min()), -24, delta=.2)
                # Spiders rest on the shell. The ant legacy animation rests
                # on its antennae. Live ants gib instead of taking this move.
                if species == 'spider':
                    self.assertAlmostEqual(float(shell[49, :, 2].min()), -24, delta=.2)
                else:
                    self.assertAlmostEqual(float(shell[49, :, 2].min()), -19.61, delta=.2)
                for frame in range(50, end):
                    np.testing.assert_allclose(model.positions[49], model.positions[frame], atol=.35)


if __name__ == '__main__':
    unittest.main()
