"""A nest among the floor joists, hidden beyond the two high wall passages."""

from itertools import pairwise
from math import cos, sin, tau
from random import Random

from PIL import Image, ImageDraw

from brush_geometry import box, face


def materials(save):
    # Scraps of newspaper, wrappers and ruled paper woven around the hollow.
    rng = Random(18)
    bed = Image.new('RGB', (256, 256), '#9d6641')
    pen = ImageDraw.Draw(bed)
    for i in range(530):
        angle = rng.random() * tau
        radius = rng.uniform(0, 184)
        x, y = 128 + radius * cos(angle), 128 + radius * sin(angle)
        turn = angle + rng.uniform(-.64, .64)
        dx, dy = -sin(turn), cos(turn)
        w, h = rng.randint(15, 34), rng.randint(4, 10)

        def strip(a, b, c, d, color):
            pen.polygon([(x + t * dx - u * dy, y + t * dy + u * dx)
                         for t, u in ((a, b), (c, b), (c, d), (a, d))], color)

        strip(-w - 2, -h - 2, w + 2, h + 2, '#865130')
        strip(-w, -h, w, h, rng.choice(('#ffeab8', '#e2b77b', '#fffbde', '#d6965a',
                                       '#eecca2', '#f0d398', '#ba6454', '#9bbcac')))
        strip(-w, -h, w, -h + 1, '#fff6db')
        if i % 3 == 0:
            for a in range(-w + 3, w - 7, 12):
                strip(a, -2, a + rng.randint(6, 10), 0, '#89563c')
        elif i % 3 == 1:
            strip(-w, 0, w, 1, '#708e94')
    save('nest', bed)

    # A soda cap with a dozing dormouse under a crescent moon. The entire
    # crimped rim and illustration share one face on an octagonal brush.
    cap = Image.new('RGB', (256, 256), '#702735')
    pen = ImageDraw.Draw(cap)

    def disc(x, y, r, color):
        pen.ellipse((x - r, y - r, x + r, y + r), color)

    for i in range(32):
        angle = i * tau / 32
        pen.polygon([(128 + r * cos(angle + a), 128 + r * sin(angle + a))
                     for r, a in ((92, -.05), (132, -.08), (132, .05), (92, .05))], '#ed5740')
    ink, milk = '#302345', '#fff0b8'
    for r, c in ((112, '#ff8b47'), (104, '#bd3840'), (98, milk), (91, '#21395c')):
        disc(128, 128, r, c)
    disc(164, 88, 26, '#ffc54b')
    disc(174, 80, 23, '#21395c')
    for x, y in ((84, 86), (122, 64), (195, 122), (60, 134), (108, 195)):
        pen.polygon([(x, y - 8), (x + 2, y - 2), (x + 6, y), (x + 2, y + 2),
                     (x, y + 8), (x - 2, y + 2), (x - 6, y), (x - 2, y - 2)], milk)
    pen.arc((65, 112, 176, 185), 264, 514, '#ff9988', width=7)
    for x, y, r, color in ((110, 138, 37, '#c1937e'), (134, 142, 32, '#edd1ad'),
                           (122, 116, 23, ink), (122, 116, 19, '#f4d4aa'),
                           (122, 116, 13, '#f18b73')):
        disc(x, y, r, color)
    pen.polygon([(142, 112), (185, 151), (142, 171)], '#edd1ad')
    pen.arc((141, 128, 155, 143), 10, 170, ink, width=4)
    disc(180, 149, 6, ink)
    disc(146, 150, 5, '#f88b70')
    save('nap_cap', cap)

    cheese = Image.new('RGB', (64, 64), '#ffcb38')
    pen = ImageDraw.Draw(cheese)
    for x, y, r in ((11, 13, 7), (49, 10, 4), (29, 29, 9), (49, 51, 8),
                    (54, 28, 5), (11, 47, 5), (25, 56, 3)):
        for d, color in ((2, '#ffe884'), (0, '#b64e10'), (-2, '#e78018')):
            pen.ellipse((x - r, y - r + d, x + r, y + r + d), color)
    save('gouda', cheese)


def build(brushes, block, prism, light, arch):
    brushes.append('// Mouse nest behind the corner. Two entrances keep the armor on a loop.\n')
    wood = 'bathroom/wood'
    # Both passages enter from the north. The south gallery steps up 12
    # units, while the east gallery already meets the bedding at its edge.
    for bounds in (
        (992, -1408, 192, 1024, -1152, 432),
        (1360, -1408, 192, 1392, -1152, 432),
        (1024, -1408, 192, 1360, -1376, 432),
        (1024, -1376, 400, 1360, -1152, 432),
        (1024, -1152, -32, 1376, -1120, 224),
        (1024, -1152, 324, 1376, -1120, 432),
        (1024, -1152, 224, 1060, -1120, 324),
        (1132, -1152, 224, 1244, -1120, 324),
        (1316, -1152, 224, 1376, -1120, 324),
    ):
        block(bounds, wood, structural=True)
    bedding = dict(texture='toyroom/nest', scale=(336 / 256, 224 / 256),
                   shift=(-1024 * 256 / 336, -1152 * 256 / 224))
    block((1024, -1376, 192, 1360, -1152, 224), wood, structural=True,
          overrides={5: bedding})
    for x in (1096, 1280):
        for sign in (-1, 1):
            for (u, z), (v, h) in pairwise(arch):
                a, b = x + sign * u, x + sign * v
                shape = [(a, 224 + z), (b, 224 + h), (b, 324), (a, 324)]
                prism([(s, -1152, t) for s, t in shape],
                      [(s, -1120, t) for s, t in shape], 'brass')
        flags = {i: {'flags': 256 if i == 2 else 512} for i in range(6)}
        brushes.append(box((x - 36, -1152, 224, x + 36, -1144, 324),
                           'common/caulk', overrides=flags))
        light(x, -1112, 272, 210, '1 .80 .50')

    # Fluffed paper banks slope up at the edges, clear of both doorways.
    for x, sign in ((1024, 1), (1360, -1)):
        shape = [(x, 224), (x + 36 * sign, 224), (x, 262)]
        prism([(a, -1376, b) for a, b in shape],
              [(a, -1152, b) for a, b in shape], 'nest')

    # A large cap against the back wall and one lodged in the lintel between
    # the two entrances. Axial mapping keeps each mouse centered at any size.
    def cap(x, y, z, r):
        cut = round(.41 * r)
        rim = [(r, cut), (cut, r), (-cut, r), (-r, cut),
               (-r, -cut), (-cut, -r), (cut, -r), (r, -cut)]
        front = [(x + a, y + 10, z + b) for a, b in rim]
        back = [(x + a, y, z + b) for a, b in rim]
        scale = r / 128
        planes = [face(front[:3], 'toyroom/nap_cap', scale=scale, detail=True,
                       shift=(128 - x / scale, 128 + z / scale)),
                  face(back[2::-1], 'toyroom/coral', detail=True)]
        for i in range(len(rim)):
            planes.append(face((back[i - 1], back[i], front[i]), 'toyroom/coral', detail=True))
        brushes.append('{\n' + ''.join(planes) + '}\n')

    cap(1192, -1376, 312, 64)
    cap(1184, -1120, 264, 32)
    # Leave a hull-width lane at the right bank. A narrower gap can trap
    # a player who slides down the paper onto the cheese.
    for x, y, w, h in ((1064, -1368, 76, 48), (1212, -1360, 52, 32)):
        shape = [(x, y), (x + w, y), (x, y + w - 12)]
        prism([(a, b, 224) for a, b in shape], [(a, b, 224 + h) for a, b in shape], 'gouda')
    light(1192, -1248, 340, 640, '1 .94 .85')
