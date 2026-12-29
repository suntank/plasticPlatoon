#!/usr/bin/env python3
"""Author the Toy Room blanket fort, furniture and original brush materials."""

import argparse
from math import cos, sin, pi, tau
from pathlib import Path
from random import Random

from PIL import Image, ImageDraw

import toy_room_chest
import toy_room_couch
import toy_room_crossing
import toy_room_dollhouse
import toy_room_play
import toy_room_shelves
import toy_room_train
import toy_room_visibility
import toy_room_walls
from build_endline import BASE, ROOT
from generate_endline_materials import write_wal
from brush_geometry import box, convex, entity

MAP = ROOT / 'maps/source/pp_toy_room.map'
PAINT = {
    'cream': '#fff0ce',
    'coral': '#e55842',
    'honey': '#ffb934',
    'mint': '#41bb9e',
    'ocean': '#2779ae',
}


def materials():
    rng = Random(54)
    folder = BASE / 'textures/toyroom'
    folder.mkdir(parents=True, exist_ok=True)

    def save(name, image, *, anim=''):
        # Fine grain shared by the maple and matte enamel.
        pixels = image.load()
        for y in range(image.height):
            for x in range(image.width):
                noise = rng.randrange(-4, 5)
                pixels[x, y] = tuple(max(0, min(255, v + noise)) for v in pixels[x, y])
        image.save(folder / (name + '.png'))
        write_wal(folder / (name + '.wal'), 'toyroom/' + name, image, anim=anim)

    for name, color in PAINT.items():
        save(name, Image.new('RGB', (64, 64), color))

    wood = Image.new('RGB', (512, 256), '#875032')
    d = ImageDraw.Draw(wood)
    for row, seam in enumerate((66, 336, 191, 456)):
        y = 64 * row
        shade = rng.randint(-10, 10)
        tone = (217 + shade, 156 + shade, 94 + shade)
        d.rectangle((0, y + 2, 511, y + 63), tone)
        d.line((0, y + 2, 511, y + 2), '#f2c88a', 2)
        for _ in range(45):
            h, phase = rng.randint(7, 59), rng.random() * tau
            color = tuple(v + rng.randint(-9, 9) for v in tone)
            d.line(
                [
                    (x, y + h + 3 * sin(x * tau / 256 + phase) + sin(x * tau / 64 + phase))
                    for x in range(0, 517, 4)
                ],
                color,
            )
        d.line((seam, y + 1, seam, y + 63), '#a86e43', 2)
        d.line((seam + 2, y + 2, seam + 2, y + 63), '#f4c589')
    save('maple', wood)

    save('wall', Image.new('RGB', (64, 64), '#a1c4ce'))
    save('trim', Image.new('RGB', (64, 64), '#abb9bc'))
    save('brass', Image.new('RGB', (64, 64), '#cb914f'))
    # Birch plywood and end grain for the slide, the fort frame and loose boards.
    birch = Image.new('RGB', (256, 128), '#dbaf79')
    d = ImageDraw.Draw(birch)
    for _ in range(112):
        y = rng.randrange(128)
        phase = rng.random() * tau
        shade = rng.randint(-14, 14)
        d.line(
            [
                (x, y + sin(x * tau / 128 + phase) * 2 + sin(x * tau / 256 + phase) * 2)
                for x in range(257)
            ],
            tuple(v + shade for v in (219, 175, 121)),
        )
    save('birch', birch)
    # A stitched binding and a small repeat of stars on the fort quilt.
    quilt = Image.new('RGB', (256, 256), '#305875')
    d = ImageDraw.Draw(quilt)
    for x in range(-256, 513, 64):
        for y in range(0, 256, 8):
            for direction in (1, -1):
                d.line((x + direction * y, y, x + direction * (y + 4), y + 4), '#4d7890')
    for j in range(4):
        for i in range(4):
            x, y = 32 + i * 64, 32 + j * 64
            r = (7, 11, 6, 9)[(i + 3 * j) % 4]
            phase = rng.random() * tau
            d.polygon(
                [
                    (x + sin(phase + k * pi / 5) * r * s, y + cos(phase + k * pi / 5) * r * s)
                    for k, s in enumerate([1, 0.42] * 5)
                ],
                ('#ffe1a0', '#bfdcdf')[(j + i) % 2],
            )
            d.ellipse((x - 19, y - 14, x - 17, y - 12), '#fff2c6')
    save('quilt', quilt)
    # The page block repeats once per 16-unit book, with dark sewn signatures.
    pages = Image.new('RGB', (64, 16), '#f8e6c4')
    d = ImageDraw.Draw(pages)
    for y in (0, 3, 7, 10, 14):
        d.line((0, y, 63, y), '#ceb38a')
    save('pages', pages)
    for name, color in (
        ('dusk', '#446886'),
        ('clay', '#bc5940'),
        ('moss', '#428f81'),
        ('ochre', '#e5a43b'),
    ):
        cover = Image.new('RGB', (256, 16), color)
        d = ImageDraw.Draw(cover)
        for x in (14, 19, 236, 241):
            d.line((x, 2, x, 13), '#ffdb89', 2)
        for x in (108, 128, 148):
            d.polygon([(x - 4, 8), (x, 4), (x + 4, 8), (x, 12)], '#ffdb89')
        save(name + '_spine', cover)
        save(name, Image.new('RGB', (64, 64), color))

    # Charcoal upholstery and the contrasting cotton cushions on the sofa.
    for name, base in (
        ('slate', (65, 68, 83)),
        ('seam', (95, 97, 109)),
        ('cord', (114, 185, 201)),
        ('tufts', (251, 232, 194)),
    ):
        cloth = Image.new('RGB', (128, 128))
        pixels = cloth.load()
        for y in range(128):
            for x in range(128):
                weave = 5 * cos(tau * (x + y) / 4) + 4 * sin(tau * (x - y) / 8)
                if name == 'cord':
                    weave += 16 * sin(tau * x / 8)
                pixels[x, y] = tuple(round(v + weave) for v in base)
        if name == 'tufts':
            d = ImageDraw.Draw(cloth)
            for j in range(4):
                for i in range(4):
                    x, y = 12 + 32 * i + 8 * (j % 2), 16 + 32 * j
                    color = ('#dea632', '#ce7262', '#558990', '#83b69f')[(i + 3 * j) % 4]
                    d.ellipse((x - 8, y - 6, x + 8, y + 10), '#c9a988')
                    d.ellipse((x - 8, y - 8, x + 8, y + 8), color)
                    d.arc((x - 6, y - 6, x + 6, y + 6), 190, 298, '#f6dcaf', 2)
        save(name, cloth)

    save('porcelain', Image.new('RGB', (64, 64), '#e2e2da'))
    save('graphite', Image.new('RGB', (64, 64), '#1b2029'))
    # Dark glass with a faint reflection of the divided window.
    glass = Image.new('RGB', (512, 256))
    pixels = glass.load()
    for y in range(256):
        for x in range(512):
            sheen = 22 * (1 - y / 256) + 13 * max(0, 1 - abs(x + y * 0.66 - 354) / 160)
            u, v = x + 0.24 * y, y - 0.09 * x
            if 70 < u < 244 and 37 < v < 163 and (u - 70) % 58 > 5 and (v - 37) % 63 > 5:
                sheen += (163 - v) * 0.16
            pixels[x, y] = tuple(round(c + sheen) for c in (12, 17, 28))
    save('glass', glass)
    toy_room_dollhouse.materials(save)
    toy_room_shelves.materials(save)
    toy_room_play.materials(save)
    toy_room_walls.materials(save)
    toy_room_couch.materials(save)
    toy_room_train.materials(save)
    toy_room_crossing.materials(save)
    toy_room_chest.materials(save)
    toy_room_crossing.signal_materials(save)


def generate():
    brushes, lights = [], []

    def block(bounds, color, *, structural=False, scale=1, overrides=None):
        texture = color if '/' in color else 'toyroom/' + color
        brushes.append(box(bounds, texture, detail=not structural, scale=scale, overrides=overrides))

    def light(x, y, z, value, color='1 .90 .76'):
        # Scale linear intensity and falloff together to preserve the radius.
        falloff = 0.92 if z < 160 else 0.46
        lights.append(
            entity('light', (x, y, z), light=round(value * falloff), _wait=falloff, _color=color)
        )

    def prism(front, back, color, *, top_color=None, structural=False):
        sides = [[front[i - 1], front[i], back[i], back[i - 1]] for i in range(len(front))]
        top = 'toyroom/' + top_color if top_color else None
        texture = color if '/' in color else 'toyroom/' + color
        brushes.append(convex([front, back, *sides], texture,
                              detail=not structural, top_texture=top))

    def mirrored(a, b, side):
        return (a, b) if side == 1 else (-b, -a)

    brushes.append('// Room envelope and north window\n')
    block((-1216, -960, -64, 1216, 960, 0), 'maple', structural=True, scale=1.5)
    block((-1216, -960, 1248, 1216, 960, 1312), 'cream', structural=True)
    for s in (-1, 1):
        side = 'west' if s < 0 else 'east'
        toy_room_walls.panel(block, side, -960, 960, 0, 64, 0, 1248, 'wall',
                             structural=True, scale=2)
        a, b = mirrored(448, 1152, s)
        block((a, 896, 0, b, 960, 1248), 'wall', structural=True, scale=2)
    toy_room_walls.panel(block, 'south', -1152, 1152, 0, 64, 0, 1248, 'wall',
                         structural=True, scale=2)
    for z, top in ((0, 384), (1024, 1248)):
        block((-448, 896, z, 448, 960, top), 'wall', structural=True, scale=2)
    block((-448, 896, 384, 448, 960, 1024), 'sandkeep/sky', structural=True)
    for x in (-464, -152, 136, 432):
        block((x, 856, 360, x + 32, 896, 1048), 'cream')
    for z in (360, 692, 1016):
        block((-464, 852, z, 464, 856, z + 32), 'cream')
    block((-496, 808, 344, 496, 896, 368), 'porcelain')
    for x in (-280, 0, 280):
        light(x, 792, 684, 534, '.73 .89 1')

    # The window is a cool landmark. The timber rod and folded cotton
    # curtains leave the center panes open for projected sunlight.
    brushes.append('// Window curtains and trim\n')
    block((-636, 776, 1092, 636, 792, 1108), 'brass')
    for s in (-1, 1):
        a, b = mirrored(602, 616, s)
        block((a, 792, 1094, b, 896, 1106), 'brass')
        a, b = mirrored(628, 652, s)
        block((a, 772, 1088, b, 796, 1112), 'brass')
        # Broad fabric folds avoid splitting dozens of narrow angled faces.
        a, b = mirrored(404, 596, s)
        block((a, 779, 348, b, 807, 1076), 'porcelain', scale=3)
        for j in range(3):
            a, b = mirrored(412 + j * 64, 444 + j * 64, s)
            block((a, 762, 348, b, 779, 1114), 'porcelain', scale=3)

    brushes.append('// Low skirting and crown\n')
    for z, top, width, color in (
        (0, 48, 24, 'porcelain'),
        (48, 58, 16, 'trim'),
        (1184, 1216, 24, 'porcelain'),
        (1216, 1248, 44, 'porcelain'),
    ):
        for s in (-1, 1):
            side = 'west' if s < 0 else 'east'
            toy_room_walls.panel(block, side, -896, 896, -width, 0, z, top, color)
            a, b = mirrored(896 - width, 896, s)
            spans = [(-1152 + width, 1152 - width)]
            if s == -1 and z < 58:
                spans = [(-1152 + width, -248), (248, 1152 - width)]
            for x, X in spans:
                if s < 0:
                    toy_room_walls.panel(block, 'south', x, X, -width, 0, z, top, color)
                else:
                    block((x, a, z, X, b, top), color)

    brushes.append('// South door and inset panels\n')
    block((-224, -896, 0, 224, -868, 1008), 'porcelain')
    for x in (-256, 224):
        block((x, -896, 0, x + 32, -828, 1040), 'porcelain')
    block((-224, -896, 1008, 224, -828, 1040), 'porcelain')
    for x in (-184, 20):
        for z, Z in ((64, 376), (480, 936)):
            block((x, -868, z, x + 164, -858, Z), 'trim')
            block((x + 8, -858, z + 8, x + 156, -850, Z - 8), 'porcelain')
    block((144, -868, 384, 192, -856, 474), 'brass')
    for y, Y, radius in ((-856, -824, 13), (-824, -788, 31)):

        def circle(depth):
            return [
                (
                    168 + round(radius * cos(i * tau / 12)),
                    depth,
                    439 + round(radius * sin(i * tau / 12)),
                )
                for i in range(12)
            ]

        prism(circle(y), circle(Y), 'brass')

    def octagon(x, y, X, Y, r):
        return [
            (x + r, y),
            (X - r, y),
            (X, y + r),
            (X, Y - r),
            (X - r, Y),
            (x + r, Y),
            (x, Y - r),
            (x, y + r),
        ]

    def slab(bounds, r, color, *, structural=False):
        x, y, z, X, Y, Z = bounds
        edge = octagon(x, y, X, Y, r)
        prism([(a, b, z) for a, b in edge], [(a, b, Z) for a, b in edge], color, structural=structural)

    def cushion(bounds, r, color, lean=0):
        # Keep the clipped corners and the rake of the sofa back.
        x, y, z, X, Y, Z = bounds
        edge = octagon(x, y, X, Y, r)
        prism([(a, b, z) for a, b in edge], [(a + lean, b, Z) for a, b in edge], color)

    brushes.append('// Upholstered window bench with a continuous, lit passage below\n')
    block((-896, 576, 176, 896, 872, 200), 'porcelain', structural=True)
    slab((-896, 576, 200, 896, 872, 222), 12, 'cord')
    slab((-896, 576, 222, 896, 872, 224), 12, 'seam')
    for s in (-1, 1):

        def side_block(x, X, y, Y, z, Z, color):
            a, b = mirrored(x, X, s)
            block((a, y, z, b, Y, Z), color)

        for x in (96, 412, 832):
            side_block(x, x + 48, 592, 644, 0, 176, 'porcelain')
            side_block(x - 5, x + 53, 586, 650, 148, 176, 'cream')
            side_block(x, x + 48, 816, 864, 0, 176, 'porcelain')
        # Overstuffed bolsters interrupt views between the ramp landings.
        a, b = mirrored(256, 484, s)
        cushion((a, 582, 224, b, 652, 310), 14, 'tufts' if s < 0 else 'dusk')
        side_block(152, 620, 580, 604, 136, 176, 'cream')

    brushes.append('// Two ways onto the bench: folding foam wedge and birch slide\n')

    def wedge(x, X, section, color, *, structural=False):
        prism([(x, y, z) for y, z in section], [(X, y, z) for y, z in section], color,
              structural=structural)

    for i in range(4):
        y = 128 + 112 * i
        z = 56 * i
        wedge(
            -832,
            -640,
            [(y, -4), (y + 112, -4), (y + 112, z + 56), (y, z)],
            'dusk' if i % 2 == 0 else 'cord',
            structural=True,
        )
    # Leave the outer binding open where the railway landing meets the wedge.
    for x, y, Y in ((-832, 128, 392), (-832, 496, 576), (-654, 128, 576)):
        low, high = (y - 128) // 2, (Y - 128) // 2
        wedge(x, x + 14, [(y, low), (Y, high), (Y, high + 6), (y, low + 6)], 'cream')
    # Solid at the toe and open at the high end so a player can cross underneath.
    wedge(640, 832, [(128, -16), (576, 208), (576, 224), (128, 0)], 'birch', structural=True)
    # Break the inside rail where the garage roof meets the slide.
    for x, y, Y in ((640, 128, 268), (640, 364, 576), (820, 128, 576)):
        low, high = (y - 128) // 2, (Y - 128) // 2
        wedge(x, x + 12, [(y, low), (Y, high), (Y, high + 24), (y, low + 24)], 'clay')
    wedge(644, 828, [(160, -8), (312, -8), (312, 76), (160, 0)], 'birch')

    brushes.append('// Storybooks with board covers, stamped spines and inset pages\n')
    # Each exposed spine advances exactly one tread.
    for i in range(14):
        y, z = -640 + 32 * i, 16 * i
        color = ('dusk', 'ochre', 'clay', 'moss', 'dusk', 'clay', 'ochre')[i % 7]
        offset = (0, 8, -8, 4, -4)[i % 5]
        x, X = offset - 128, offset + 128
        block((x, y, z, X, -192, z + 16), color, overrides={
            0: {'texture': 'toyroom/pages'}, 1: {'texture': 'toyroom/pages'},
            2: {'texture': 'toyroom/' + color + '_spine', 'shift': (-x, 0)},
        })

    brushes.append('// Cushion fort, lower crossing and quilt canopy\n')
    # Cushion stacks on either side hold the padded deck above the crossing.
    for i in range(3):
        for x, X, y, Y in ((-256, 256, -192, -96), (-256, -104, 128, 192), (104, 256, 128, 192)):
            cushion((x, y, i * 56, X, Y, i * 56 + 56), 9, ('dusk', 'cord', 'moss')[i])
    slab((-256, -192, 168, 256, 192, 184), 10, 'birch', structural=True)
    slab((-256, -192, 184, 256, 192, 218), 10, 'cord')
    slab((-256, -192, 218, 256, 192, 224), 10, 'seam')
    # The ridge runs toward the window. The openings are tall enough for
    # players to pass each other with the same sightline down the bridge.
    for s in (-1, 1):

        def roof(section, y, Y, color):
            prism([(s * x, y, z) for x, z in section], [(s * x, Y, z) for x, z in section], color)

        roof([(0, 544), (256, 224), (256, 244), (0, 564)], -60, 196, 'quilt')
        for y in (-76, 196):
            roof([(0, 516), (234, 224), (256, 224), (0, 544)], y, y + 16, 'birch')
            roof([(0, 544), (256, 224), (256, 244), (0, 564)], y, y + 16, 'ochre')
        side_block(244, 258, -76, 212, 224, 243, 'birch')
    block((-12, -100, 536, 12, 244, 560), 'birch')
    # A warm reading strip under the ridge.
    block((-8, -44, 529, 8, 180, 536), 'cream', overrides={4: {'flags': 1, 'value': 270}})
    # Sewn pennants along the front of the tent.
    for j in range(-3, 4):
        x = 36 * j
        z = 354 + j * j * 3
        triangle = [(x - 18, z - 3 * j), (x + 18, z + 3 * j), (x, z - 50)]
        (x1, z1), (x2, z2), _ = triangle
        tape = [(x1, z1), (x2, z2), (x2, z2 + 4), (x1, z1 + 4)]
        prism([(a, -86, b) for a, b in tape], [(a, -75, b) for a, b in tape], 'cream')
        prism(
            [(a, -85, b) for a, b in triangle],
            [(a, -76, b) for a, b in triangle],
            ('clay', 'ochre', 'moss', 'cream', 'dusk')[(j + 4) % 5],
        )
    light(0, 44, 376, 316, '1 .80 .54')

    brushes.append('// Plywood links to the bench, play table and couch\n')
    for x in (-132, 0):
        block((x, 184, 202, x + 132, 588, 228), 'birch', structural=True)
        block((x, 184, 228, x + 3, 588, 229), 'brass')
    for x, y in ((-132, 264), (116, 392)):
        block((x, y, 228, x + 16, y + 120, 260), 'birch')
    # The landing overlaps each support and rises only 12 units off the table.
    block((-404, -320, 220, -204, -200, 232), 'birch')
    for y in (-500, -424):
        profile = [
            (-820, 164),
            (-796, 164),
            (-664, 210),
            (-640, 210),
            (-640, 224),
            (-664, 224),
            (-796, 178),
            (-820, 178),
        ]
        for i in range(3):
            section = [profile[i], profile[i + 1], profile[-i - 2], profile[-i - 1]]
            prism([(a, y, b) for a, b in section], [(a, y + 76, b) for a, b in section], 'birch')

    toy_room_couch.build(brushes, block, prism, light, slab, cushion)

    brushes.append('// Play table with a rolled edge, apron and turned legs\n')
    for x in (-628, -404):
        for y in (-584, -264):
            # Octagonal lathe profile with square shoulders below the apron.
            def ring(z, r):
                return [(a, b, z) for a, b in octagon(x - r, y - r, x + r, y + r, round(0.58 * r))]

            profile = [(0, 17), (18, 13), (132, 19), (164, 17)]
            for (z, r), (Z, R) in zip(profile, profile[1:]):
                prism(ring(z, r), ring(Z, R), 'porcelain')
            block((x - 18, y - 18, 164, x + 18, y + 18, 196), 'porcelain')
    for x in (-640, -400):
        block((x, -566, 168, x + 8, -282, 196), 'porcelain')
    for y in (-596, -260):
        block((-610, y, 168, -422, y + 8, 196), 'porcelain')
    slab((-660, -620, 196, -372, -228, 212), 16, 'cream', structural=True)
    slab((-664, -624, 212, -368, -224, 220), 20, 'porcelain')
    light(-516, -424, 124, 208)

    # Each lowest shelf is a walkable 16-unit step including the plinth.
    def shelves(wall, start, span, depth, columns, levels, trim):
        # Local coordinates run along the wall, then out into the room.
        def board(u, v, z, U, V, Z, color='porcelain'):
            if wall == 'south':
                bounds = (start + u, -872 + v, z, start + U, -872 + V, Z)
            elif wall == 'west':
                bounds = (-1128 + v, start + u, z, -1128 + V, start + U, Z)
            else:
                bounds = (1128 - V, start + u, z, 1128 - v, start + U, Z)
            block(bounds, color)

        top = levels[-1]
        first, last = (-(start + span), -start) if wall == 'east' else (start, start + span)
        toy_room_walls.panel(block, wall, first, last, -34, 0, 0, top, 'cream')
        board(0, 10, 0, span, depth - 12, 4, 'cream')
        pitch = (span - 12) // columns
        for i in range(columns + 1):
            u = i * pitch
            # A passage through the upper divider links the arch to the railway.
            if wall == 'west' and i == 2:
                board(u, 10, 4, u + 12, depth, 168)
                board(u, 10, 280, u + 12, depth, top)
            else:
                board(u, 10, 4, u + 12, depth, top)
        for i in range(columns):
            u = i * pitch
            for h in levels[:-1]:
                board(u + 12, 10, h, u + pitch, depth, h + 12)
            if wall == 'east':
                board(u + 12, 10, 156, u + pitch, depth - 3, top, 'cream')
                board(u + 15, depth - 3, 160, u + pitch - 3, depth + 3, top - 4)
                board(
                    u + pitch // 2 - 20, depth + 3, 192, u + pitch // 2 + 32, depth + 9, 198, 'graphite'
                )
        board(-4, -2, top, span + 4, depth + 4, top + 5, trim)
        board(-4, -2, top + 5, span + 4, depth + 4, top + 16)

    brushes.append('// West cubbies, tall south bookcase and east media shelves\n')
    shelves('west', 116, 540, 128, 3, [4, 156, 300], 'ocean')
    shelves('south', 352, 516, 164, 2, [4, 200, 316, 448, 644, 848], 'honey')
    shelves('east', -736, 672, 156, 3, [4, 144, 224], 'mint')
    for x in (484, 736):
        for z in (116, 264, 388, 548, 752):
            light(x, -664, z, 108 if z == 116 else 177, '1 .95 .86')
    for y in (208, 384, 560):
        light(-962, y, 112, 182, '.85 .93 1')
        light(-962, y, 232, 182, '.85 .93 1')
    light(-840, 508, 501, 260, '.93 .96 1')
    light(492, -530, 608, 249)
    for y in (-620, -400, -180):
        light(928, y, 88, 112)

    brushes.append('// East wall television, recessed screen and standby indicator\n')
    block((1088, -500, 480, 1152, -300, 640), 'graphite')
    block((1080, -642, 426, 1088, -158, 698), 'graphite')
    block((1068, -696, 388, 1080, -104, 732), 'graphite')
    block(
        (1066, -688, 400, 1068, -112, 724),
        'glass',
        overrides={0: {'scale': (1.125, 324 / 256), 'shift': (688 / 1.125, 724 * 256 / 324)}},
    )
    for y in (-696, -112):
        block((1062, y, 388, 1068, y + 8, 732), 'graphite')
    for z, Z in ((388, 400), (724, 732)):
        block((1062, -688, z, 1068, -112, Z), 'graphite')
    block((1060, -174, 392, 1062, -164, 396), 'coral', overrides={0: {'flags': 1, 'value': 50}})
    block((1122, -448, 240, 1128, -442, 452), 'graphite')
    block((1078, -448, 412, 1122, -442, 418), 'graphite')
    light(814, -392, 610, 448, '.77 .89 1')

    brushes.append('// Three-storey dollhouse, west play side open\n')
    toy_room_dollhouse.build(block, prism, light)
    toy_room_shelves.build(brushes, block, prism)

    brushes.append('// Recessed ceiling lights and warm under-gallery strips\n')

    def fixture(x, y, z, w, h, power):
        block((x - w - 8, y - h - 8, z - 8, x + w + 8, y + h + 8, z), 'honey')
        block(
            (x - w, y - h, z - 12, x + w, y + h, z - 8),
            'cream',
            overrides={4: {'flags': 1, 'value': power}},
        )

    for x in (-640, 640):
        for y in (-448, 448):
            fixture(x, y, 1248, 156, 84, 325)
            light(x, y, 1128, 740)
    for x in (-672, -336, 0, 336, 672):
        fixture(x, 744, 176, 68, 12, 300)
        light(x, 740, 132, 275, '1 .83 .61')
    for y in (16, 376):
        fixture(0, y, 168 if y == 16 else 202, 68, 12, 300)
        light(0, y, 128, 270)
    for s in (-1, 1):
        for x, y, z, value in (
            (880, -544, 476, 490),
            (896, 208, 424, 545),
            (408, 340, 308, 392),
            (388, -232, 428, 360),
        ):
            light(x * s, y, z, value, '.88 .94 1' if s < 0 else '1 .93 .84')
    light(0, -552, 496, 548)
    light(0, 0, 808, 705)
    lights += [
        entity('light', (-232, 812, 872), target='window_sun'),
        entity('info_null', (136, -336, 96), targetname='window_sun'),
    ]

    toy_room_walls.build(brushes, block, prism, light)
    toy_room_chest.build(brushes, block, prism, light)
    toy_room_crossing.build(brushes, block, prism, light)
    signals = toy_room_crossing.controls(brushes, block, prism)
    train = toy_room_train.build(brushes, block, light)
    markers = toy_room_visibility.add_visibility(brushes)
    pickups = toy_room_play.build(brushes, block, light)

    starts = [
        entity('info_player_start', (-248, -748, 32), angle=86),
        entity('info_player_intermission', (-816, -752, 600), angles='21 48 0'),
        entity('info_player_deathmatch', (-880, -424, 206), angle=8),
        entity('info_player_deathmatch', (144, -128, 256), angle=118),
        entity('info_player_deathmatch', (-514, -812, 181), angle=68),
        entity('info_player_deathmatch', (748, -612, 32), angle=182),
    ]
    for s in (-1, 1):
        for x, y, z, angle in (
            (272, -512, 0, 60),
            (916, 356, 0, 260),
            (360, 464, 0, 272),
            (752, 728, 224, 255),
            (184, 800, 224, 298),
        ):
            if s == -1 and x == 916:
                starts.append(entity('info_player_deathmatch', (-1056, 384, 204), angle=340))
                continue
            yaw = angle if s == 1 else (180 - angle) % 360
            starts.append(entity('info_player_deathmatch', (s * x, y, z + 32), angle=yaw))
    starts.append(entity('info_player_deathmatch', (-1296, 60, 32), angle=80))
    starts.append(entity('info_player_deathmatch', (1296, -24, 32), angle=266))

    return (
        '// Game: Quake 2\n// Format: Quake2\n'
        '{\n"classname" "worldspawn"\n"message" "Toy Room"\n"sky" "pp_window_yard"\n'
        '"_sun" "window_sun"\n"_sun_light" "102"\n"_sun_ambient" "12"\n'
        '"_sun_color" "1 .96 .85"\n' + ''.join(brushes) + '}\n' + ''.join(starts) + ''.join(lights)
        + pickups + markers + train + signals
    )


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, default=MAP)
    parser.add_argument('--materials-only', action='store_true')
    args = parser.parse_args()
    materials()
    if not args.materials_only:
        toy_room_crossing.write_bell(BASE)
        args.output.write_text(generate())
