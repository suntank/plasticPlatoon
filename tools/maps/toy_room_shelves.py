"""Painted wooden cutouts and miniature toys in Toy Room shelf coordinates."""

from math import cos, sin, tau

from PIL import Image, ImageDraw

from brush_geometry import face


ENAMEL = {
    'toffee': '#c88554', 'blush': '#ef9ba2', 'berry': '#ae435e',
    'lilac': '#978ac9', 'fleece': '#ffedcf', 'skyblue': '#88cbd8',
}
COLORS = dict(ENAMEL, mint='#41bb9e', coral='#e55842', honey='#ffb934', ocean='#2779ae',
              slate='#414453', dusk='#446886', clay='#bc5940', moss='#428f81',
              ochre='#e5a43b', cord='#72b9c9')
INK = '#292639'
CREAM = '#fff0ce'


def plush_art(fur, scarf, animal):
    """One continuous print across the ears, head and body. Feet at (64, 176)."""
    base = COLORS[fur]
    paw = COLORS['slate'] if animal == 'panda' else base
    accent = COLORS[scarf]
    lining = '#d45a77' if fur == 'blush' else '#f79898'
    outline = '#785052' if fur in ('toffee', 'blush') else '#706586'
    im = Image.new('RGB', (128, 256), paw)
    d = ImageDraw.Draw(im)
    for sign in (-1, 1):
        if animal == 'bunny':
            x = 64 + sign * 20
            d.rounded_rectangle((x - 7, 15, x + 7, 61), 7, lining)
            d.line((x - 4, 26, x - 4, 43), '#ffd2cb', 2)
        else:
            x = 64 + sign * 40
            d.ellipse((x - 10, 48, x + 10, 68), lining if animal != 'panda' else '#797b94')
    # Belly, paws and a knotted striped scarf.
    d.rectangle((0, 114, 127, 190), base)
    d.ellipse((37, 117, 91, 185), CREAM, outline, 2)
    for x in (33, 95):
        d.ellipse((x - 16, 121, x + 16, 151), paw, outline, 2)
        d.ellipse((x - 17, 141, x + 17, 177), paw, outline, 2)
        d.ellipse((x - 9, 154, x + 9, 171), lining if fur == 'fleece' else CREAM)
        for offset in (-6, 0, 6):
            d.ellipse((x + offset - 2, 148, x + offset + 2, 152), CREAM)
    d.rounded_rectangle((71, 116, 86, 144), 3, accent, INK, 2)
    for y in (134, 139):
        d.line((73, y, 84, y), CREAM, 2)
    d.rectangle((14, 112, 114, 125), accent, INK, 2)
    for x in range(26, 105, 14):
        d.polygon([(x, 118), (x + 3, 115), (x + 6, 118), (x + 3, 121)], CREAM)
    # A rounded, shaded chin and a short seam over the forehead.
    d.rounded_rectangle((16, 51, 112, 114), 26, base, outline, 2)
    for y in range(58, 76, 5):
        d.line((64, y, 64, y + 2), outline, 1)
    for sign in (-1, 1):
        x = 64 + sign * 20
        if animal == 'panda':
            d.ellipse((x - 13, 70, x + 13, 97), paw)
        else:
            cx = x + sign * 10
            d.ellipse((cx - 7, 87, cx + 7, 95), lining)
        d.ellipse((x - 7, 74, x + 7, 90), INK)
        d.ellipse((x - 4, 76, x + 1, 81), 'white')
        d.ellipse((x + 2, 84, x + 4, 86), '#bbccde')
    d.ellipse((47, 83, 81, 109), CREAM)
    d.rounded_rectangle((57, 85, 71, 93), 4, INK)
    d.line((64, 92, 64, 97), INK, 2)
    for x in (59, 69):
        d.arc((x - 5, 92, x + 5, 101), 0, 180, INK, 2)
    return im


def vehicle_art(paint, kind):
    """Sides of the railway and road toys, including the printed wheel hubs."""
    im = Image.new('RGB', (256, 128), COLORS[paint])
    d = ImageDraw.Draw(im)
    d.rectangle((54, 90, 202, 97), CREAM)
    d.line((61, 85, 195, 85), INK, 2)
    d.rounded_rectangle((60, 82, 69, 89), 2, '#fff785')
    d.rectangle((188, 83, 195, 89), '#a9303b')

    def glass(x, y, X, Y):
        d.rounded_rectangle((x, y, X, Y), 3, '#335377', INK, 2)
        d.polygon([(x + 2, y + 2), (X - 3, y + 2), (x + 2, Y - 3)], '#98dcec')

    if kind == 'bus':
        d.rectangle((57, 37, 199, 44), CREAM)
        for x in range(68, 188, 24):
            glass(x, 49, x + 20, 71)
        d.rectangle((61, 75, 195, 78), INK)
    elif kind == 'truck':
        d.rectangle((58, 31, 108, 82), COLORS['honey'])
        glass(68, 43, 99, 66)
        d.rectangle((92, 70, 99, 72), INK)
        for x in range(119, 189, 13):
            d.line((x, 54, x, 75), '#803e34', 3)
            d.line((x + 2, 54, x + 2, 75), CREAM, 1)
        d.rectangle((113, 45, 205, 51), CREAM)
    elif kind == 'car':
        for points in ([(90, 79), (110, 58), (125, 58), (125, 79)],
                       [(131, 79), (131, 58), (150, 58), (166, 79)]):
            d.polygon(points, '#335377', INK, 2)
        d.polygon([(98, 76), (111, 61), (122, 61)], '#98dcec')
    elif kind == 'engine':
        d.rectangle((137, 30, 190, 82), COLORS['ocean'])
        glass(145, 39, 180, 66)
        d.line((162, 40, 162, 65), INK, 3)
        d.rectangle((59, 69, 137, 75), COLORS['honey'])
        for x in range(76, 134, 18):
            d.ellipse((x, 60, x + 5, 65), CREAM)
    elif kind == 'wagon':
        d.rectangle((59, 58, 197, 64), '#e5bc85')
        for x in (73, 110, 146, 181):
            d.ellipse((x, 69, x + 6, 75), CREAM)
    for x in (86, 170):
        for radius, color in ((16, INK), (11, CREAM), (8, '#d48e36'), (4, INK)):
            d.ellipse((x - radius, 97 - radius, x + radius, 97 + radius), color)
    return im


def robot_art(paint, _kind):
    im = Image.new('RGB', (128, 256), COLORS[paint])
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((33, 67, 95, 94), 8, INK, CREAM, 2)
    for x in (49, 79):
        d.ellipse((x - 7, 73, x + 7, 87), '#71deec')
        d.ellipse((x - 4, 74, x, 78), 'white')
    d.rectangle((41, 119, 87, 143), CREAM, INK, 2)
    for x, color in zip((50, 64, 78), ('coral', 'honey', 'mint')):
        d.ellipse((x - 5, 126, x + 5, 136), COLORS[color], INK)
    for y in range(147, 158, 4):
        d.line((51, y, 77, y), INK, 2)
    return im


def materials(save):
    for name, color in ENAMEL.items():
        save(name, Image.new('RGB', (64, 64), color))
    for color in ('moss', 'clay', 'ochre', 'dusk', 'lilac', 'berry', 'cord'):
        im = Image.new('RGB', (32, 128), COLORS[color])
        d = ImageDraw.Draw(im)
        d.rectangle((0, 0, 31, 127), outline='#423b4b', width=2)
        for y in (12, 18, 110, 116):
            d.line((3, y, 28, y), CREAM, 3)
        d.polygon([(6, 49), (16, 33), (26, 49), (16, 65)], '#ffe58c')
        save('tale_' + color, im)
    # Derive the exact print variants from the layout, including shared designs.
    prints = {}
    build([], lambda *a, **kw: None, lambda *a: None, prints=prints)
    for name, (draw, args) in prints.items():
        save(name, draw(*args))


class Shelf:
    """u increases along the wall, v points into the room from the shelf backing."""

    def __init__(self, wall, brushes, block, prism, prints=None):
        self.wall = wall
        self.brushes = brushes
        self.block = block
        self.prism = prism
        self.prints = prints

    def point(self, u, v, z):
        if self.wall == 'west':
            return (-1128 + v, u, z)
        if self.wall == 'east':
            return (1128 - v, u, z)
        return (u, -872 + v, z)

    def box(self, u, v, z, U, V, Z, paint, **options):
        a, b = self.point(u, v, z), self.point(U, V, Z)
        self.block((*map(min, a, b), *map(max, a, b)), paint, **options)

    def cutout(self, u, v, z, size, origin, draw, *args):
        """Extrude convex pieces, sharing one front print in local coordinates.

        Only the outer silhouette needs geometry. The varying thickness of
        the pieces still reads from the sides, especially in the lower bays.
        """
        name = '_'.join(args)
        if self.prints is not None:
            self.prints[name] = (draw, args)
        # Keep S increasing with u on every wall so asymmetrical prints
        # (truck cab vs. cargo bed) always line up with their solid parts.
        offset = (origin[0] - u / size, origin[1] + z / size)

        def piece(outline, depth, color):
            # Counterclockwise in (u, z). The west wall mirrors the other two.
            if self.wall == 'west':
                outline = outline[::-1]

            def panel(y):
                return [
                    self.point(u + round(x * size), v + round(y * size), z + round(h * size))
                    for x, h in outline
                ]

            front, back = panel(depth), panel(-depth)
            faces = [face(front[:3], 'toyroom/' + name, scale=size, shift=offset, detail=True)]
            side = 'toyroom/' + color
            faces.append(face(back[-1:-4:-1], side, detail=True))
            for i in range(len(front)):
                faces.append(face((front[i], front[i - 1], back[i - 1]), side, detail=True))
            self.brushes.append('{\n' + ''.join(faces) + '}\n')

        return piece

    def plush(self, u, v, z, size, fur, scarf, animal='bear'):
        piece = self.cutout(u, v, z, size, (64, 176), plush_art, fur, scarf, animal)
        piece([(-38, 0), (38, 0), (46, 8), (46, 46), (32, 62), (-32, 62),
               (-46, 46), (-46, 8)], 29, fur)
        piece([(-32, 62), (32, 62), (46, 76), (46, 106), (30, 122), (-30, 122),
               (-46, 106), (-46, 76)], 33, fur)
        if animal == 'bunny':
            ear = [(10, 122), (30, 122), (34, 156), (27, 167), (14, 167), (7, 156)]
        else:
            ear = [(30, 122), (46, 106), (54, 114), (54, 126), (46, 134), (34, 134)]
        for outline in (ear, [(-x, h) for x, h in reversed(ear)]):
            piece(outline, 14, 'slate' if animal == 'panda' else fur)

    def stacker(self, u, v, z, r):
        # One tapered octagon per turned ring.
        def ring(h, radius):
            return [
                self.point(
                    u + round(radius * cos(tau * i / 8), 3), v + round(radius * sin(tau * i / 8), 3), h
                )
                for i in range(8)
            ]

        for i, color in enumerate(('birch', 'lilac', 'ocean', 'mint', 'honey', 'coral')):
            radius = r - i * (r // 7)
            self.prism(ring(z, radius), ring(z + 15, radius - 3), color)
            z += 15
        self.prism(ring(z, 7), ring(z + 12, 7), 'birch')

    def blocks(self, u, v, z, rows, side=40):
        scale = side / 256
        for i, row in enumerate(rows):
            for j, letter in enumerate(row):
                x = u + (2 * j - len(row)) * side // 2
                y = v - side // 2
                h = z + i * side
                # Quake projects vertical textures along +X or +Y and -Z.
                # Reverse S for the two walls viewed toward decreasing u.
                sign = 1 if self.wall == 'west' else -1
                # The shared F artwork is already mirrored.
                if letter == 'f':
                    sign *= -1
                front = {'west': 1, 'south': 3, 'east': 0}[self.wall]
                face = dict(
                    texture='sandbox/abc_block_' + letter,
                    scale=(sign * scale, scale),
                    shift=(-sign * x / scale, h / scale),
                )
                self.box(x, y, h, x + side, y + side, h + side, 'birch', overrides={front: face})

    def books(self, u, v, z, count):
        front = {'west': 1, 'south': 3, 'east': 0}[self.wall]
        for i in range(count):
            paint = ('moss', 'clay', 'ochre', 'dusk', 'lilac', 'berry', 'cord')[i % 7]
            x = u + (2 * i - count) * 9
            h = (76, 90, 82, 94, 70)[i % 5]
            y = v - (i * 5 % 11)
            spine = dict(texture='toyroom/tale_' + paint, scale=(18 / 32, h / 128),
                         shift=(-x * 32 / 18, z * 128 / h))
            self.box(x, y - 68, z, x + 18, y, z + h, paint, overrides={front: spine})

    def robot(self, u, v, z, paint):
        piece = self.cutout(u, v, z, 1, (64, 176), robot_art, paint, 'robot')
        for s in (-1, 1):
            x = s * 17
            self.box(u + x - 12, v - 16, z, u + x + 12, v + 21, z + 24, 'dusk')
            x = s * 39
            self.box(u + x - 9, v - 11, z + 28, u + x + 9, v + 11, z + 65, 'trim')
        piece([(-30, 24), (30, 24), (30, 72), (-30, 72)], 17, paint)
        piece([(-36, 72), (36, 72), (36, 114), (-36, 114)], 20, paint)
        self.box(u - 4, v - 4, z + 114, u + 4, v + 4, z + 130, 'brass')

    def vehicle(self, u, v, z, paint, kind):
        piece = self.cutout(u, v, z, 1, (128, 112), vehicle_art, paint, kind)
        piece([(-67, 15), (67, 15), (67, 30), (-67, 30)], 23, paint)
        for cx in (-42, 42):
            piece([(cx + x, h) for x, h in ((-6, 0), (6, 0), (15, 9), (15, 21),
                                            (6, 30), (-6, 30), (-15, 21), (-15, 9))],
                  30, 'graphite')
        if kind == 'car':
            piece([(-47, 30), (47, 30), (26, 58), (-21, 58)], 20, paint)
        elif kind == 'bus':
            piece([(-65, 30), (65, 30), (65, 74), (-65, 74)], 22, paint)
        elif kind == 'truck':
            piece([(-65, 30), (-22, 30), (-22, 78), (-65, 78)], 20, 'honey')
            piece([(-15, 30), (62, 30), (76, 67), (-15, 67)], 24, paint)
        elif kind == 'engine':
            piece([(-61, 30), (9, 30), (9, 54), (-61, 54)], 20, paint)
            self.box(u - 50, v - 10, z + 54, u - 32, v + 10, z + 82, 'graphite')
            piece([(9, 30), (60, 30), (60, 79), (9, 79)], 21, 'ocean')
            self.box(u + 3, v - 25, z + 79, u + 66, v + 25, z + 87, paint)
        elif kind == 'wagon':
            piece([(-64, 30), (64, 30), (64, 54), (-64, 54)], 21, paint)
            self.blocks(u, v, z + 54, ['abc'], 34)


def build(brushes, block, prism, *, prints=None):
    # Keep the center of the walk-in bottom bays clear on all three walls.
    brushes.append('// West cubbies and wooden railway\n')
    west = Shelf('west', brushes, block, prism, prints)
    west.vehicle(214, 84, 16, 'mint', 'truck')
    west.blocks(426, 92, 16, ['b', 'a'], 36)
    west.blocks(450, 51, 16, ['d', 'e', 'f'], 30)
    west.vehicle(566, 67, 16, 'honey', 'bus')
    west.stacker(212, 71, 168, 49)
    # The robot and bunny now mark the two railway tunnels.
    west.robot(120, 216, 360, 'coral')
    west.plush(-152, 772, 368, 1.10, 'blush', 'mint', 'bunny')
    if prints is not None:
        stock(west)

    brushes.append('// South picture books, stacking toys and stuffed animals\n')
    south = Shelf('south', brushes, block, prism, prints)
    south.books(403, 126, 16, 4)
    south.blocks(565, 117, 16, ['e', 'd', 'c'], 48)
    south.vehicle(735, 102, 16, 'coral', 'truck')
    south.books(640, 133, 212, 2)
    south.blocks(710, 64, 212, ['b', 'a'])
    south.vehicle(510, 111, 212, 'ocean', 'car')
    south.books(400, 111, 212, 3)
    south.vehicle(695, 103, 328, 'mint', 'engine')
    south.blocks(806, 124, 328, ['d', 'f'])
    south.books(482, 142, 328, 11)
    south.plush(444, 92, 460, 1.19, 'toffee', 'mint')
    south.stacker(557, 103, 460, 40)
    south.plush(682, 99, 460, 0.99, 'fleece', 'berry', 'bunny')
    south.plush(798, 85, 460, 1.00, 'skyblue', 'honey')
    south.plush(736, 88, 656, 1.34, 'fleece', 'coral', 'panda')
    south.robot(536, 122, 656, 'mint')
    south.blocks(426, 92, 656, ['cb', 'a'], 52)
    south.plush(463, 92, 864, 1.67, 'fleece', 'lilac', 'bunny')
    south.plush(629, 76, 864, 1.44, 'blush', 'berry')
    south.plush(777, 98, 864, 1.30, 'toffee', 'ocean')

    brushes.append('// East media console, toy garage and plush collection\n')
    east = Shelf('east', brushes, block, prism, prints)
    east.vehicle(-612, 104, 16, 'coral', 'car')
    east.blocks(-465, 86, 16, ['a', 'c'])
    east.vehicle(-172, 96, 16, 'mint', 'bus')
    east.plush(-589, 52, 240, .86, 'skyblue', 'berry')
    east.plush(-487, 48, 240, 0.83, 'blush', 'mint', 'bunny')
    east.stacker(-394, 57, 240, 37)
    east.plush(-280, 90, 240, 1.02, 'toffee', 'coral')
    east.plush(-152, 78, 240, 1.03, 'fleece', 'honey', 'panda')


def stock(west):
    west.vehicle(197, 66, 324, 'coral', 'engine')
    west.vehicle(355, 66, 324, 'mint', 'wagon')
    west.box(264, 60, 341, 288, 72, 348, 'brass')
