"""A walkable wooden railway and a working shuttle on the west shelf."""

from math import cos, pi, sin
from random import Random

from PIL import Image, ImageDraw

from brush_geometry import entity, face
from toy_room_crossing import REQUEST
from toy_room_shelves import Shelf, stock

# Minimum corner of the moving engine and wagon at each stop.
STOPS = ((-1092, 130, 324), (-1092, 350, 324))


def materials(save):
    """Print rail hardware on the wood. A flat deck lets bots steer across it."""
    rng = Random(440)
    iron, shine, shade = '#303e4c', '#e3f6ee', '#62392e'

    def wood(size):
        img = Image.new('RGB', size, '#ecb76d')
        d = ImageDraw.Draw(img)
        for _ in range(size[1] * 2):
            x, y = rng.randrange(-90, size[0]), rng.randrange(size[1])
            d.line((x, y, x + rng.randint(18, 95), y), rng.choice(('#e5aa62', '#f8c37a')))
        return img

    # A section repeats every 192 units, with the rails 48 units apart.
    straight = wood((256, 128))
    d = ImageDraw.Draw(straight)
    for x in range(16, 256, 32):
        d.rounded_rectangle((x - 9, 11, x + 9, 117), 4, shade)
        d.rectangle((x - 7, 14, x + 6, 113), '#a95b36')
        for y in (19, 45, 83, 109):
            d.ellipse((x - 3, y - 3, x + 3, y + 3), iron)
            d.ellipse((x - 2, y - 2, x + 1, y + 1), shine)
    for y in (32, 96):
        for off, width, color in ((0, 14, shade), (0, 11, iron), (-1, 6, '#809caf'), (-2, 3, shine)):
            d.line((0, y + off, 255, y + off), color, width)
    save('rails', straight)
    lengthwise = straight.transpose(Image.Transpose.ROTATE_90)
    save('rails_y', lengthwise.copy())

    # Turnout at the play table. Continue straight or curve into the fort.
    switch = lengthwise.crop((0, 0, 128, 128))
    d = ImageDraw.Draw(switch)
    for i in range(3):
        a = (i + .5) * pi / 6
        for width, color in ((17, shade), (12, '#a95b36')):
            d.line([(128 - r * sin(a), r * cos(a)) for r in (10, 116)], color, width)
    for r in (32, 96):
        for off, width, color in ((0, 14, shade), (0, 11, iron), (1, 6, '#809caf'), (2, 3, shine)):
            R = r + off + width // 2
            d.arc((128 - R, -R, 128 + R, R), 90, 180, color, width)
    save('turnout', switch)

    # Quarter circle, rendered on a 128 x 128 corner. The mating pieces
    # share one projection so the printed tracks line up across seams.
    turn = wood((256, 256))
    d = ImageDraw.Draw(turn)
    for i in range(5):
        a = (i + .5) * pi / 10
        for start, end, width, color in ((81, 239, 27, shade), (84, 236, 20, '#a95b36')):
            d.line([(r * cos(a), 256 - r * sin(a)) for r in (start, end)], color, width)
        for r in (92, 132, 188, 228):
            x, y = r * cos(a), 256 - r * sin(a)
            d.ellipse((x - 5, y - 5, x + 5, y + 5), iron)
            d.ellipse((x - 3, y - 3, x + 1, y + 1), shine)
    for r in (112, 208):
        for off, width, color in ((0, 21, shade), (0, 16, iron), (1, 9, '#809caf'), (3, 4, shine)):
            R = r + off + width // 2
            d.arc((-R, 256 - R, R, 256 + R), 270, 360, color, width)
    save('rail_bend', turn)

    # Locomotive emblem on both faces of the tunnel lintel.
    sign = Image.new('RGB', (256, 64), '#c23832')
    d = ImageDraw.Draw(sign)
    cream = '#fff2cb'
    d.rounded_rectangle((4, 4, 251, 59), 12, '#16425f', cream, 4)
    for x in (118, 139):
        d.ellipse((x - 7, 37, x + 7, 51), '#ffba26')
    d.rectangle((102, 33, 152, 40), cream)
    d.rectangle((106, 22, 131, 32), cream)
    d.rectangle((109, 15, 115, 23), cream)
    d.rectangle((132, 15, 149, 33), cream)
    d.rectangle((136, 18, 145, 27), '#16425f')
    for x, signum in ((88, -1), (168, 1)):
        for y, length in ((21, 60), (30, 48), (39, 36)):
            d.line((x, y, x + signum * length, y), '#ffbd3e', 5)
    save('station', sign)

    # Both stacks share one sheet. Each strip has three painted blocks,
    # so a whole pillar takes one solid brush and one material.
    sheet = Image.new('RGB', (256, 256), '#593e32')
    d = ImageDraw.Draw(sheet)
    letters = ('010101111101101', '110101110101110', '011100100100011',
               '110101101101110', '111100110100111', '111100110100100')
    for index, glyph in enumerate(letters):
        x, y = index // 3 * 64, index % 3 * 64
        color = ('#d73735', '#f79c28', '#209992', '#197bbc', '#ba5499', '#63a444')[index]
        for a in (x, x + 128):
            d.rectangle((a, y, a + 63, y + 63), '#704529')
            d.rounded_rectangle((a + 1, y + 1, a + 62, y + 62), 5, color, '#f8be70', 2)
            d.rounded_rectangle((a + 7, y + 7, a + 56, y + 56), 4,
                                cream if a < 128 else color, '#fec674', 2)
        for i, pixel in enumerate(glyph):
            if pixel == '1':
                a, b = x + 20 + 8 * (i % 3), y + 12 + 8 * (i // 3)
                d.rectangle((a, b, a + 7, b + 7), color)
    save('station_blocks', sheet)


def build(brushes, block, light):
    brushes.append('// Wooden railway, from the west cubbies past the table to the fort\n')

    def deck(top, texture, scale, shift, depth=16):
        # Clockwise top. The projection is continuous over all four facets
        # of each bend and across both ends of the sloped run.
        base = [(x, y, z - depth) for x, y, z in top]
        planes = [face(top[:3], 'toyroom/' + texture, detail=True, scale=scale, shift=shift),
                  face(base[2::-1], 'toyroom/birch', detail=True)]
        for i in range(4):
            planes.append(face((base[i - 1], base[i], top[i]), 'toyroom/birch', detail=True))
        brushes.append('{\n' + ''.join(planes) + '}\n')

    def north(x, y, Y, z=224, Z=224, depth=16):
        deck([(x - 48, y, z), (x - 48, Y, Z), (x + 48, Y, Z), (x + 48, y, z)],
             'rails_y', .75, ((48 - x) / .75, Y / .75), depth)

    def east(x, X, y, z=224, depth=16):
        deck([(x, y - 48, z), (x, y + 48, z), (X, y + 48, z), (X, y - 48, z)],
             'rails', .75, (-x / .75, (y + 48) / .75), depth)

    def bend(x, y, z, sign):
        def point(i, radius):
            a = i * pi / 8
            return x + sign * round(radius * cos(a)), y + sign * round(radius * sin(a)), z

        for i in range(4):
            deck([point(i, 32), point(i + 1, 32), point(i + 1, 128), point(i, 128)],
                 'rail_bend', .5 * sign, (-2 * sign * x, 2 * sign * y))

    east(-1104, -1000, 384, 172, 4)
    east(-1000, -992, 384, 168)
    bend(-992, 304, 168, 1)
    north(-912, 164, 304, 224, 168)
    north(-912, 80, 164)
    bend(-832, 80, 224, -1)
    east(-832, -680, 0)
    bend(-680, -80, 224, 1)
    north(-600, -104, -80)
    block((-648, -200, 208, -552, -104, 224), 'birch', overrides={
        5: dict(texture='toyroom/turnout', scale=.75, shift=(648 / .75, -104 / .75))})
    north(-600, -224, -200)
    north(-600, -288, -224, depth=4)
    deck([(-552, -200, 224), (-552, -104, 224), (-456, -104, 232), (-456, -200, 232)],
         'rails', .75, (552 / .75, -104 / .75))
    east(-456, -204, -152, 232)

    # Piers straddle the aisle. Leave the floor route to the mouse hole
    # and the entrance to the couch open under the railway.
    for x in (-980, -848):
        block((x - 16, 90, 0, x + 16, 138, 208), 'honey')
    block((-996, 90, 192, -832, 138, 208), 'ocean')
    block((-622, -161, 0, -578, -113, 208), 'mint')

    def tunnel(cx, cy, h, axis):
        # Stacks of letter blocks, a double-sided engine badge and a lamp.
        def part(u, v, z, U, V, Z, color, **opts):
            x, y, X, Y = (v, u, V, U) if axis else (u, v, U, V)
            block((cx + x, cy + y, h + z, cx + X, cy + Y, h + Z), color, **opts)

        for stack, u in enumerate((-80, 48)):
            if not axis or u > 0:  # the other foot rests on the plywood landing
                part(u, -32, -16, u + 32, 32, 0, 'ocean')
            marks = {}
            for side in range(4):
                # Quake projects horizontal texture coordinates along +X or +Y.
                # Mirror each far face to keep the lettering upright from both ends.
                front = side // 2 != axis
                sign = 1 if side in (1, 2) else -1
                along = (cy if axis else cx) + u if front else (cx if axis else cy) - 32
                scale = sign * (.5 if front else 1)
                offset = stack * 64 + (0 if front else 128) + (64 if sign < 0 else 0)
                marks[side] = dict(texture='toyroom/station_blocks', scale=(scale, .5),
                                   shift=(offset - along / scale, (h + 96) * 2))
            part(u, -32, 0, u + 32, 32, 96, 'birch', overrides=marks)
        badge = dict(texture='toyroom/station', scale=.625,
                     shift=(128 - (cy if axis else cx) / .625, (h + 136) / .625))
        part(-80, -40, 96, 80, 40, 136, 'coral',
             overrides={2 - 2 * axis: badge, 3 - 2 * axis: badge})
        part(-29, -12, 92, 29, 12, 96, 'cream', overrides={4: {'flags': 1, 'value': 230}})
        light(cx, cy, h + 69, 245, '1 .94 .76')

    tunnel(-912, 120, 224, 0)
    tunnel(-356, -152, 232, 1)
    light(-716, 0, 370, 340)
    light(-1048, 484, 248, 244)

    # The motorized set has its own line above the cubby, separated from
    # the playable track. Stop on obstruction and pause at both buffers.
    north(-1062, 120, 652, 324, 324, 8)
    for y in (114, 652):
        block((-1106, y, 316, -1018, y + 6, 346), 'coral')
    start = len(brushes)
    stock(Shelf('west', brushes, block, None))
    train = ''.join(brushes[start:])
    del brushes[start:]
    return ('{\n"classname" "func_train"\n"target" "station_a"\n"spawnflags" "5"\n'
            '"speed" "88"\n' + train + '}\n'
            + entity('path_corner', STOPS[0], targetname='station_a', target='station_b', wait=1)
            + entity('path_corner', STOPS[1], targetname='station_b', target='station_a',
                     pathtarget=REQUEST, wait=1))
