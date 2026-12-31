#!/usr/bin/env python3
"""Compare the optimized Playroom with the original arena and check its portable pack."""

from collections import Counter
from copy import copy
from io import BytesIO
from math import cos, sin, tau
import wave
from zipfile import ZipFile

from build_endline import BASE, ROOT
from map_inventory import bsp_inventory
from playroom_sounds import FILES as PLAYROOM_SOUNDS
from toy_room_crossing import BELL
from verify_sandkeep import BSP, PLAYER_MAXS, PLAYER_MINS, SOLID, parse_entities, vec
from bsp_collision import Collision



def placements(entities):
    return Counter((k['classname'], vec(k['origin'])) for k in (e['keys'] for e in entities)
                   if k['classname'].startswith(('info_player_', 'weapon_', 'ammo_', 'item_')))


def opaque(bsp, node, bounds):
    """Follow the renderer's conservative box test through the BSP."""
    if node < 0:
        # SOLID, excluding WINDOW and TRANSLUCENT.
        return bsp.leaves[-1 - node][0] & (1 | 2 | 0x10000000) == 1
    plane, front, back = bsp.nodes[node]
    *normal, distance = bsp.planes[plane]
    low = sum(v * bounds[i if v >= 0 else i + 3] for i, v in enumerate(normal))
    high = sum(v * bounds[i + 3 if v >= 0 else i] for i, v in enumerate(normal))
    if low >= distance:
        return opaque(bsp, front, bounds)
    if high < distance:
        return opaque(bsp, back, bounds)
    # At an axial split each child only needs to cover its side of the box.
    above, below = list(bounds), list(bounds)
    if 1 in normal:
        axis = normal.index(1)
        above[axis] = below[axis + 3] = distance
    return opaque(bsp, front, above) and opaque(bsp, back, below)


def check_cover(bsp, expected):
    markers = 0
    for entity, index, offset in bsp.bmodels:
        if entity['keys']['classname'] != 'func_occluder':
            continue
        model = bsp.models[index]
        bounds = tuple(v + offset[i % 3] for i, v in enumerate(model[:6]))
        inset = tuple(v + (1 if i < 3 else -1) for i, v in enumerate(model[:6]))
        if (model[-1] or not opaque(bsp, model[9], inset)
                or not opaque(bsp, bsp.models[0][9], bounds)):
            raise ValueError(f'Visible or unsupported occluder at {bounds}')
        markers += 1
    if markers != expected:
        raise ValueError(f'Expected {expected} authored occluders, got {markers}')
    return markers


def gameplay_brushes(bsp):
    result = []
    for entity in bsp.entities:
        keys = entity['keys']
        if keys['classname'] in ('func_railcar', 'trigger_push', 'func_mortar_sky'):
            model = bsp.models[int(keys['model'][1:])]
            # Wheel bevels account for less than 1/32 unit in the old bounds.
            ignore = {'model', 'noise'}
            if keys['classname'] == 'func_railcar':
                ignore.update(('rail_whistle', 'wait', 'random'))
            settings = {k: v for k, v in keys.items() if not k.startswith('_tb_') and k not in ignore}
            result.append((settings, tuple(round(v, 1) for v in model[:6])))
    return result


def check_playroom_sounds(bsp, pack):
    expected = Counter({
        ('func_railcar', '128 -640 32', 'toyroom/train_drone.wav'): 1,
        ('trigger_push', '60', 'toyroom/bounce.wav'): 1,
        ('trigger_push', '110', 'toyroom/drum.wav'): 1,
        ('item_health', '-1054 262 20', 'toyroom/munch.wav'): 1,
        ('item_health', '-1064 270 20', 'toyroom/munch.wav'): 1,
    })
    actual = Counter()
    for entity in bsp.entities:
        k = entity['keys']
        kind = k['classname']
        if kind == 'func_railcar' and ('noise' in k or 'rail_whistle' in k):
            if (k.get('rail_whistle'), k.get('wait'), k.get('random')) != (
                    'toyroom/train_whistle', '20', '5'):
                raise ValueError('Wrong locomotive whistle settings')
        if kind in ('trigger_push', 'func_railcar', 'item_health') and 'noise' in k:
            if kind == 'item_health' and k.get('style') != '4':
                raise ValueError('Visible health model on the pizza')
            actual[kind, k['speed' if kind == 'trigger_push' else 'origin'], k['noise']] += 1
    if actual != expected:
        raise ValueError(f'Unexpected sound assignments: {actual}')
    for name in PLAYROOM_SOUNDS:
        data = pack.read(name)
        if data != (BASE / name).read_bytes():
            raise ValueError(f'Stale sound: {name}')
        with wave.open(BytesIO(data)) as sound:
            if sound.getparams()[:3] != (1, 2, 48000) or not sound.getnframes():
                raise ValueError(f'Expected positional 48 kHz PCM16 for {name}')


def check_landings(bsp):
    # Test compiled collision surfaces. The same fabrics and colours can
    # also appear on hard props, so checking texture names is insufficient.
    soft = [(-865, 84, 400), (-875, -404, 400), (-1011, 265, 500),  # couch
            (-735, 15, 165), (-900, 878, 210), (-967, 515, 211), (294, 1001, 430),  # pillows
            (-35, -184, 200), (450, -1180, 300), (782, -1110, 300),  # jeans and quilts
            (308, 6, 210), (-650, 734, 380), (-72, 892, 400), (95, 497, 497),
            (-920, -567, 175), (720, 783, 170)]
    hard = [(846, -122, 400), (350, -345, 349)]  # floor and table
    collision = Collision(bsp)
    for start in soft + hard:
        hit = collision.ray(start, (*start[:2], -16))
        if not hit:
            raise ValueError(f'Missing landing below {start}')
        first, count, _ = bsp.brushes[hit['brush']]
        x, y, z = hit['point']
        flags = []
        for side, texture in bsp.sides[first:first + count]:
            nx, ny, nz, d = bsp.planes[side]
            if texture >= 0 and nz > 0 and abs(x*nx + y*ny + z*nz - d) < 0.01:
                flags.append(bool(bsp.texinfo[texture][8] & 0x400))
        if not flags or any(flag != (start in soft) for flag in flags):
            raise ValueError(f'Wrong SURF_NOFALL below {start}')


def check_basket(original, current):
    # Trace toward the ball at three heights. A folded wicker panel can
    # stick out by tens of units while leaving the rim and trigger intact.
    for z in (36, 76, 110):
        for i in range(64):
            angle = tau * i / 64
            start = (-920 + 124 * cos(angle), -568 + 124 * sin(angle), z)
            end = (-920, -568, z)
            old, new = (level.ray(start, end) for level in (original, current))
            if not old or not new or abs(old['fraction'] - new['fraction']) * 124 > 0.1:
                raise ValueError(f'Basket wall changed along ray from {start}')


def check_layout(original, bsp, source):
    # Compare every loadout and shelf against the published pre-optimization
    # map, including the later additions to the closet and the jump pads.
    points = placements(bsp.entities)
    if points != placements(source) or points != placements(original.entities):
        raise ValueError('Starts or pickups differ from the source or original Playroom')
    if gameplay_brushes(original) != gameplay_brushes(bsp):
        raise ValueError('Train, jump pad or mortar sky settings or bounds changed')

    # Only the train contributes moving collision. Compare support directly
    # with this Playroom revision, including items hanging above the floor.
    original, bsp = copy(original), copy(bsp)
    for level in (original, bsp):
        level.bmodels = [m for m in level.bmodels if m[0]['keys']['classname'] == 'func_railcar']
    baseline, collision = Collision(original), Collision(bsp)
    check_basket(baseline, collision)
    cargo = Counter()
    for (name, origin), count in points.items():
        if count != 1:
            raise ValueError(f'Duplicate {name} at {origin}')
        x, y, z = origin
        if name == 'info_player_intermission':
            if bsp.point_contents(origin) & SOLID:
                raise ValueError('Intermission camera inside a solid')
            continue
        if name.startswith('info_player_'):
            hit = collision.hit(origin, PLAYER_MINS, (16, 16, 42))
        else:
            size = 6 if name == 'item_sprue' else 15
            hit = collision.hit(origin, (-size,) * 3, (size,) * 3)
        if hit:
            raise ValueError(f'{name} at {origin} intersects {hit}')
        floors = [level.segment_hits(origin, (x, y, -64)) for level in (original, bsp)]
        if not all(floors):
            raise ValueError(f'No floor under {name} at {origin}')
        old, new = (hits[0] for hits in floors)
        delta = abs(old['fraction'] - new['fraction']) * (z + 64)
        if bool(old['model']) != bool(new['model']) or delta > 0.1:
            raise ValueError(f'Support changed for {name} at {origin}')
        # Several tight pickups are reached from the side in the original.
        # Preserve standing room wherever the original has it.
        feet = z - new['fraction'] * (z + 64)
        standing = (x, y, feet - PLAYER_MINS[2] + 0.1)
        if collision.hit(standing) and not baseline.hit(standing):
            raise ValueError(f'Lost standing room for {name} at {origin}')
        if new['model']:
            cargo[name] += 1
    if cargo != Counter(weapon_rocketlauncher=1, ammo_rockets=2, item_health_large=1):
        raise ValueError(f'Unexpected railcar cargo {cargo}')


def check_routes(bsp, *, rocket=False):
    # Sweep a standing player along the straight escape lanes beside the
    # new books and blocks. Use the whole swept volume, including the ends.
    lanes = (
        ((900, 337, 25), (1112, 337, 25)),  # under TV, north opening
        ((851, -332, 25), (1112, -332, 25)),  # south opening
        ((1060, -350, 25), (1060, 332, 25)),  # through the shotgun
        ((-1090, 508, 25), (-1090, 890, 25)),  # west wall at lamp
        ((-1090, 676, 25), (-782, 676, 25)),  # lamp shotgun
        ((413, -462, 31), (413, -243, 31)),  # between blocks and track
        ((260, -449, 31), (412, -449, 31)),  # south of table
        ((331, -234, 31), (414, -234, 31)),  # behind blocks
    )
    if rocket:
        # The saved GameBird variant predates the shorter fins. Sweep the
        # full width of a player through both gaps between the wooden legs.
        lanes += (
            ((-218, -438, 31), (-218, -232, 31)),  # east fin
            ((-398, -438, 31), (-398, -232, 31)),  # west fin
        )
    collision = Collision(bsp)
    for start, end in lanes:
        maximum = tuple(b - a + extent for a, b, extent in zip(start, end, PLAYER_MAXS))
        hit = collision.hit(start, PLAYER_MINS, maximum, models=False)
        if hit:
            raise ValueError(f'Route {start} to {end} blocked by {hit}')
    print(f'{len(lanes)} cover access lanes clear')


def verify(map_id, package, config, archives=(), *, occluders=52):
    member = f'maps/{map_id}.bsp'
    path = BASE / member
    original = BSP(ROOT / 'tests/fixtures/maps/pp_playroom_backup.bsp')
    stats = bsp_inventory(path, require_release=True, require_full_vis=True)
    bsp = BSP(path)
    if len(bsp.faces) >= len(original.faces) or len(bsp.nodes) >= len(original.nodes):
        raise ValueError('Expected fewer faces and BSP nodes than the original Playroom')
    markers = check_cover(bsp, occluders)
    source = parse_entities((ROOT / 'maps/source' / f'{map_id}.map').read_text())
    check_layout(original, bsp, source)
    with ZipFile(BASE / package) as pack:
        if pack.testzip():
            raise ValueError('Damaged Playroom package')
        if map_id in ('pp_playroom', 'pp_playroom_gb'):
            check_routes(bsp, rocket=map_id == 'pp_playroom')
            check_landings(bsp)
            check_playroom_sounds(bsp, pack)
        for name in (member, config, 'sound/' + BELL, *archives):
            if pack.read(name) != (BASE / name).read_bytes():
                raise ValueError(f'Stale package entry: {name}')
        if f'map {map_id}'.encode() not in pack.read(config).splitlines():
            raise ValueError('Wrong map in Deathmatch preset')
        for level in (bsp, *(BSP(BASE / name) for name in archives)):
            for info in level.texinfo:
                material = info[-2].split(b'\0')[0].decode('ascii')
                pack.getinfo(f'textures/{material}.wal')
        for side in ('bk', 'dn', 'ft', 'lf', 'rt', 'up'):
            pack.getinfo(f'env/pp_window_yard{side}.png')
    print(f'{map_id} layout, basket, train, {markers} occluders, lighting and package OK')
    print(f"{len(bsp.faces)} faces, {stats['clusters']} clusters, "
          f"{stats['pvs_visible_fraction_mean']:.1%} visible on average")


if __name__ == '__main__':
    verify('pp_playroom', 'operation-toy-room.pk3', 'toy_room_dm.cfg',
           occluders=64)
