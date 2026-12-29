#!/usr/bin/env python3
"""Refresh existing tank and helicopter test-pack models and skins.

Run after generating the vehicle models and color variants. The projectile
overlay pins cover these files, so an explicit refresh advances those pins
and their receipt only after checking both original archives.
"""
from __future__ import annotations

import argparse
import json

import build_projectile_overlays as overlays


COLORS = ('blue', 'gray', 'green', 'orange', 'pink', 'purple', 'red', 'skin', 'tan', 'white')
VEHICLES = {
    'tests/fixtures/maps/operation-tank-test.pk3': {
        'models/monsters/plastic_tank/' + name
        for name in ['hull.md2', 'turret.md2', 'tan.png'] +
        [f'colors/{part}_{color}.png' for part in ('hull', 'turret') for color in COLORS]
    },
    'tests/fixtures/maps/operation-helicopter-test.pk3': {
        'models/monsters/plastic_helicopter/' + name
        for name in ('body.md2', 'main_rotor.md2', 'tail_rotor.md2', 'tan.png')
    },
}


def encoded(data):
    return (json.dumps(data, indent=2) + '\n').encode()


def sync(root=overlays.ROOT, *, verify=False):
    # Validate the complete original receipt, including the rocket payloads.
    overlays.verify(root)
    config, _ = overlays.configuration(root)
    if {spec['path'] for spec in config['archives']} != set(VEHICLES):
        raise ValueError('unexpected vehicle mission archive inventory')
    rockets, source_sha = overlays.source_assets(root, config)
    plans, records = [], []
    for spec in config['archives']:
        path = spec['path']
        owned = VEHICLES[path]
        raw, members, comment = overlays.inspect_archive(root, spec, config)
        if not owned.issubset(info.filename for info, _ in members) or owned.intersection(rockets):
            raise ValueError('missing or conflicting vehicle mission member: ' + path)
        sources = {name: overlays.checked_path(root, 'baseq2/' + name).read_bytes()
                   for name in sorted(owned)}
        updated = overlays.updated_archive(members, comment, sources)
        if updated is not None:
            if verify:
                raise ValueError('stale vehicle assets in ' + path + '; run build_vehicle_overlays.py')
            revised, revised_comment = overlays.archive_members(updated)
            # Compare every member, including rockets, before advancing the pins.
            expected = [(info.filename, sources.get(info.filename, data)) for info, data in members]
            if revised_comment != comment or [(info.filename, data) for info, data in revised] != expected:
                raise ValueError('unexpected vehicle mission changes: ' + path)
            raw, members = updated, revised
            spec['untouched_members'], spec['untouched_sha256'] = overlays.untouched_fingerprint(members, rockets)
            plans.append((overlays.checked_path(root, path), raw))
        records.append(overlays.archive_record(spec, raw, members, rockets))
    if plans:
        pins = encoded(config)
        receipt = overlays.receipt(overlays.sha(pins), source_sha, records)
        plans.append((overlays.checked_path(root, overlays.CONFIG), pins))
        plans.append((overlays.checked_path(root, overlays.MANIFEST), encoded(receipt)))
        for path, data in plans:
            overlays.atomic_write(path, data)
        overlays.verify(root)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--verify', action='store_true', help='reject stale vehicle assets without writing')
    args = parser.parse_args()
    sync(verify=args.verify)
    print('Verified tank and helicopter test-pack models, skins and color variants')
