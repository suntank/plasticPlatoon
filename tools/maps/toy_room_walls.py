"""Walkable stud bays behind the shelves, with Tile Tide style mouse holes."""

from itertools import pairwise
from math import cos, sin, tau

from PIL import Image, ImageDraw

import toy_room_nest
from brush_geometry import box, face


# Tangential distance increases uphill. Depth zero is the painted wall, 64
# is the back of the drywall. Shelf backs start 34 units inside the room.
# Each opening is a (center, sill) pair. The first leads out at floor level.
HOLES = {
    'west': ((24, 0), (344, 16), (608, 168)),
    'south': ((304, 0), (484, 16), (804, 212)),
    'east': ((-24, 0), (364, 16), (684, 240)),
}
ARCH = ((0, 96), (18, 93), (30, 87), (36, 78))
WOOD = 'bathroom/wood'
OAT = 'bedroom/living_oat'
STEEL = 'bathroom/garage_steel'
COPPER = 'bathroom/basement_copper'
ZINC = 'bathroom/basement_zinc'


def materials(save):
    """Wooden school rulers with inked graduations and a brass eyelet."""
    board = Image.new('RGB', (512, 128), '#ffcb68')
    draw = ImageDraw.Draw(board)
    for n in range(61):
        x = 16 + n * 8
        h = 32 if n % 5 == 0 else 18 if n % 2 == 0 else 10
        for y, sign in ((0, 1), (127, -1)):
            draw.line((x, y, x, y + sign * h), '#603b23', 3 if n % 5 == 0 else 2)
        if n % 5 == 0:
            draw.ellipse((x - 4, 37, x + 4, 45), '#a44829')
    for y in (53, 75):
        draw.line((52, y, 496, y), '#e29849', 3)
    for r, paint in ((16, '#985229'), (13, '#f5aa35'), (9, '#472718')):
        draw.ellipse((28 - r, 64 - r, 28 + r, 64 + r), paint)
    save('ruler', board)
    save('ruler_up', board.transpose(Image.Transpose.ROTATE_90))
    toy_room_nest.materials(save)


def ruler(brushes, start, end, color):
    """Slope a 72-wide ruler between two landings. Map the whole print once."""
    x, y, z = start
    X, Y, Z = end
    along_x = x != X
    if along_x:
        Y += 72
    else:
        X += 72
    width, height = (512, 128) if along_x else (128, 512)
    sx, sy = (X - x) / width, (Y - y) / height
    top = [(x, y, z), (x, Y, z if along_x else Z), (X, Y, Z), (X, y, Z if along_x else z)]
    bottom = [(a, b, h - 12) for a, b, h in top]
    print_name = 'toyroom/ruler' if along_x else 'toyroom/ruler_up'
    planes = [face(top[:3], print_name, scale=(sx, sy), shift=(-x / sx, Y / sy), detail=True),
              face(bottom[2::-1], 'toyroom/birch', detail=True)]
    for i in range(4):
        planes.append(face((bottom[i - 1], bottom[i], top[i]), 'toyroom/' + color, detail=True))
    brushes.append('{\n' + ''.join(planes) + '}\n')


def point(side, u, depth, z):
    if side == 'west':
        return -1152 - depth, u, z
    if side == 'east':
        return 1152 + depth, -u, z
    return u, -896 - depth, z


def bounds(side, u, d, z, U, D, Z):
    a, b = point(side, u, d, z), point(side, U, D, Z)
    return (*map(min, a, b), *map(max, a, b))


def panel(block, side, start, end, depth, back, base, top, paint, **kwargs):
    """Cut the same openings into the structural shell, skirting and shelf back."""
    def fill(a, b, z, Z):
        if a < b and z < Z:
            block(bounds(side, a, depth, z, b, back, Z), paint, **kwargs)

    cursor = start
    for u, sill in HOLES[side]:
        left, right = u - 36, u + 36
        if right <= start or left >= end or sill >= top or sill + 100 <= base:
            continue
        fill(cursor, left, base, top)
        fill(left, right, base, sill)
        fill(left, right, sill + 100, top)
        cursor = right
    fill(cursor, end, base, top)


def build(brushes, block, prism, light):
    for side, trim, start, end in (
        ('west', 'ocean', -64, 696),
        ('south', 'honey', 224, 1216),
        ('east', 'mint', -104, 1120),
    ):
        brushes.append(f'// {side.title()} wall, lined openings and stud bay\n')

        def local(u, d, z, U, D, Z, color, **kwargs):
            block(bounds(side, u, d, z, U, D, Z), color, **kwargs)

        def section(shape, d, D, color, **kwargs):
            prism([point(side, u, d, z) for u, z in shape],
                  [point(side, u, D, z) for u, z in shape], color, **kwargs)

        def lamp(u, z, power, color='1 .83 .62'):
            light(*point(side, u, 130, z), power, color)

        # A sealed extension. The east and south arms meet behind the TV.
        _, (lower, low), (upper, high) = HOLES[side]
        deck = 224 if side == 'east' else high
        roof = 400
        local(start - 32, 64, -32, start, 224, roof + 32, WOOD, structural=True)
        # The nest supplies the last stretch of the south wall and the
        # end cap of the east wall, with an entrance from each passage.
        last = 1024 if side == 'south' else end
        local(start, 224, -32, last, 256, roof + 32, OAT, structural=True)
        local(start, 64, roof, end, 224, roof + 32, WOOD, structural=True)
        if side == 'west':
            local(end, 64, -32, end + 32, 224, roof + 32, WOOD, structural=True)
        # A rising subfloor seals off the inaccessible wedge below the planks.
        a, b = lower + 40, upper - 40
        local(start, 64, -32, a, 224, 0, WOOD, structural=True)
        local(a, 64, -32, b, 224, low - 4, WOOD, structural=True)
        local(b, 64, -32, end, 224, deck, WOOD, structural=True)
        local(lower - 96, 64, 0, a, 224, low, WOOD)
        # Full-width collision at the seam. One board has a contrasting grain.
        for d, D, color in ((64, 144, WOOD), (144, 224, 'birch')):
            section([(a, low - 4), (b, low - 4), (b, deck), (a, low)], d, D, color)
        section([(a, low), (b, deck), (b, deck + 7), (a, low + 7)], 64, 72, trim)

        # Match the six facets in Tile Tide, with more room for steering.
        # The three lips meet the skirting, the cubby back and the upper
        # shelf back. Only the TV cabinet top meets the painted wall itself.
        lips = (-24, -34, 0 if side == 'east' else -34)
        for (center, sill), lip in zip(HOLES[side], lips):
            for sign in (-1, 1):
                x = center + sign * 40
                local(x - 4, lip - 3, sill, x + 4, 0, sill + 100, trim)
            for sign in (-1, 1):
                for (x, z), (X, Z) in pairwise(ARCH):
                    inner, outer = center + sign * x, center + sign * X
                    section([(inner, sill + z), (outer, sill + Z), (outer, sill + 100),
                             (inner, sill + 100)], lip - 3, 64, trim)
            local(center - 44, lip - 3, sill + 100, center + 44, 0, sill + 104, trim)
            # A warm marker light faces the room.
            local(center - 18, lip - 4, sill + 96, center + 18, lip - 3, sill + 102,
                  'cream', overrides={i: {'flags': 1, 'value': 180} for i in (0, 1, 3)})
            # Gate the PVS at the narrowest part of the throat.
            flags = {i: {'flags': 512} for i in range(6)}
            flags[{'west': 0, 'east': 1, 'south': 2}[side]]['flags'] = 256
            opening = bounds(side, center - 36, 56, sill, center + 36, 64, sill + 100)
            brushes.append(box(opening, 'common/caulk', overrides=flags))
            # Partition the gallery on both sides of each opening so a
            # camera between doors cannot see through every door at once.
            for u in (center - 36, center + 36):
                plane = {'west': 2, 'east': 3, 'south': 0}[side]
                cut = bounds(side, u, 64, sill, u + 4, 224, roof)
                flags = {i: {'flags': 256 if i == plane else 512} for i in range(6)}
                brushes.append(box(cut, 'common/caulk', overrides=flags))
            lamp(center, sill + 68, 345, '1 .90 .75')
            light(*point(side, center, lip - 52, sill + 58), 237, '1 .95 .82')

        # Recessed insulation between studs, with colored wires leading
        # to a metal junction box just above the lower pipe.
        for u in range(start, end, 168):
            U = min(u + 168, end)
            if side == 'south':
                U = min(U, 1048)
                if u >= U:
                    break
            local(u, 193, 0, u + 16, 224, roof, WOOD)
            if U > u + 16:
                local(u + 16, 206, 0, U, 224, roof, 'bathroom/laundry_terry_rose', scale=1.5)

        def pipe(first, last, z, radius, joints):
            # Fit metal bands flush between lengths of copper. Intersecting
            # octagonal collars split each pipe into hundreds of fragments.
            sides = 6

            def ring(x):
                return [point(side, x, 180 + round(radius * cos(i * tau / sides)),
                              z + round(radius * sin(i * tau / sides))) for i in range(sides)]

            for joint in joints:
                prism(ring(first), ring(joint), COPPER)
                prism(ring(joint), ring(joint + 12), ZINC)
                first = joint + 12
            prism(ring(first), ring(last), COPPER)

        # One line continues above the ramp. The return runs past the
        # junction box low enough to catch the light from the baseboard.
        pipe(start, end, 322, 10, (lower, upper))
        pipe(start, a, 54, 7, (lower - 80,))
        junction = lower - 54
        local(junction - 25, 166, 74, junction + 25, 206, 130, STEEL)
        local(junction - 20, 164, 79, junction + 20, 166, 125, ZINC)
        for offset, paint in ((-10, 'coral'), (2, 'graphite'), (14, 'cream')):
            x = junction + offset
            local(x, 177, 130, x + 5, 182, 163 + offset, paint)
            local(start, 177, 158 + offset, x, 182, 163 + offset, paint)
        for x in (junction - 14, junction + 10):
            for z in (85, 115):
                local(x, 162, z, x + 4, 164, z + 4, 'graphite')
        lamp((a + b) // 2, (low + deck) // 2 + 84, 390)
        if lower - start > 320:
            lamp(lower - 178, 106, 338, '.76 .91 1')
        if side == 'east':
            lamp(896, 302, 328)
            lamp(1040, 318, 342, '.76 .91 1')
        elif side == 'south':
            lamp(1056, 300, 332)

    toy_room_nest.build(brushes, block, prism, light, ARCH)

    # Bridge the gap between the cabinet top and the painted wall.
    block((1130, -720, 224, 1152, -648, 240), 'porcelain')

    brushes.append('// Rulers from shelf landings to the seat and attic\n')
    ruler(brushes, (-1000, 572, 168), (-896, 572, 224), 'ocean')
    ruler(brushes, (664, -708, 212), (664, -500, 236), 'honey')
    ruler(brushes, (792, -480, 236), (972, -480, 240), 'mint')
