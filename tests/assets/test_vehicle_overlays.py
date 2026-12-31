#!/usr/bin/env python3
"""Vehicle refresh preserves rocket ownership and every unrelated mission member."""
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/assets'))
import build_projectile_overlays as projectiles
import build_vehicle_overlays as vehicles


class VehicleOverlayTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix='pp-vehicle-overlay-test-')
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        config, _ = projectiles.configuration(ROOT)
        manifest = json.loads((ROOT / config['projectile_manifest']).read_text())
        self.outputs = [*vehicles.VEHICLES, projectiles.CONFIG, projectiles.MANIFEST]
        files = self.outputs + [config['projectile_manifest'], 'tools/assets/platoon.json']
        files += ['tools/assets/' + name for name in manifest['dependencies_sha256']]
        files += ['baseq2/' + entry['path'] for entry in manifest['files']]
        files += ['baseq2/' + name for names in vehicles.VEHICLES.values() for name in names]
        for name in files:
            target = self.root / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / name, target)

    def snapshot(self):
        return {name: (self.root / name).read_bytes() for name in self.outputs}

    def test_explicit_sync_updates_only_vehicles_and_their_pins(self):
        vehicles.sync(self.root, verify=True)
        before = self.snapshot()
        self.assertEqual(sorted(map(len, vehicles.VEHICLES.values())), [4, 23])
        for names in vehicles.VEHICLES.values():
            for name in names:
                (self.root / 'baseq2' / name).write_bytes(b'new ' + name.encode())
        with self.assertRaisesRegex(ValueError, 'stale vehicle assets'):
            vehicles.sync(self.root, verify=True)
        self.assertEqual(before, self.snapshot())
        vehicles.sync(self.root)
        after = self.snapshot()
        for path, owned in vehicles.VEHICLES.items():
            old, old_comment = projectiles.archive_members(before[path])
            new, new_comment = projectiles.archive_members(after[path])
            self.assertEqual(old_comment, new_comment)
            expected = [(info.filename, b'new ' + info.filename.encode() if info.filename in owned else data)
                        for info, data in old]
            self.assertEqual(expected, [(info.filename, data) for info, data in new])
        projectiles.verify(self.root)
        vehicles.sync(self.root, verify=True)
        vehicles.sync(self.root)
        self.assertEqual(after, self.snapshot())

    def test_second_archive_drift_blocks_all_writes(self):
        (self.root / 'baseq2/models/monsters/plastic_tank/hull.md2').write_bytes(b'new hull')
        path = self.root / 'tests/fixtures/maps/operation-helicopter-test.pk3'
        original = path.read_bytes()
        members, comment = projectiles.archive_members(original)
        for name, reason in [('maps/pp_helicopter_test.bsp', 'unmanaged mission contents changed'),
                             ('models/objects/rocket/tris.md2', 'differs from canonical source')]:
            with self.subTest(member=name):
                path.write_bytes(projectiles.updated_archive(members, comment, {name: b'local edit'}))
                before = self.snapshot()
                with self.assertRaisesRegex(ValueError, reason):
                    vehicles.sync(self.root)
                self.assertEqual(before, self.snapshot())


if __name__ == '__main__':
    unittest.main(verbosity=2)
