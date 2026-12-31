"""Star-painted toy chest with a hinged lid and three floor-level openings."""

from math import cos, pi, sin

from PIL import Image, ImageDraw

from brush_geometry import face
from toy_room_shelves import Shelf


def materials(save):
    navy, blue, gold, cream = '#183058', '#1265a1', '#ffc43c', '#fff5d5'

    # The same painted stars appear on the lid and on the box beneath it.
    lid = Image.new('RGB', (512, 256), navy)
    d = ImageDraw.Draw(lid)

    def star(x, y, r, color):
        d.polygon([(x + a * r / 10, y + b * r / 10) for a, b in (
            (0, -10), (3, -3), (10, -3), (5, 2), (6, 10),
            (0, 6), (-6, 10), (-5, 2), (-10, -3), (-3, -3))], color)

    for margin, color in ((3, gold), (10, blue), (21, cream), (25, navy)):
        d.rounded_rectangle((margin, margin, 511 - margin, 255 - margin), 14, color)
    for x in (48, 464):
        for y in (45, 211):
            star(x, y, 13, gold)
    for x, y, r in ((92, 66, 7), (158, 189, 14), (280, 56, 12), (396, 65, 7),
                    (376, 166, 9), (412, 204, 6), (70, 166, 10), (214, 55, 5)):
        star(x, y, r, cream)
    # Draw the far half of the orbit behind the planet.
    def ring(start):
        points = []
        for step in range(41):
            a = start + step * pi / 40
            points.append((260 + 90 * cos(a), 126 + 14 * sin(a) - 32 * cos(a)))
        d.line(points, '#96382d', 15)
        d.line(points, gold, 10)

    ring(pi)
    for r, color in ((46, cream), (42, '#ea5833'), (34, '#ff983b')):
        d.ellipse((260 - r, 126 - r, 260 + r, 126 + r), color)
    ring(0)
    d.ellipse((233, 98, 253, 114), '#ffc257')
    for x in (104, 406):
        for y in (102, 122, 142):
            d.line(((x - 16, y + 6), (x, y - 6), (x + 16, y + 6)), gold, 6)
    # Strapped brass hinges and their inset screws.
    for x in (95, 417):
        d.rounded_rectangle((x - 23, 187, x + 23, 262), 18, gold, '#9a512b', 4)
        for y in (207, 230):
            d.ellipse((x - 6, y - 6, x + 6, y + 6), '#ab6331')
            d.line((x - 3, y - 2, x + 3, y + 2), cream, 2)
    save('orbit_lid', lid)

    side = Image.new('RGB', (256, 128), blue)
    d = ImageDraw.Draw(side)
    for y in (0, 115):
        d.rectangle((0, y, 255, y + 12), navy)
        d.line((0, y + 4, 255, y + 4), gold, 4)
    for x in range(32, 256, 64):
        star(x, 65, 20, '#3188b9')
        d.ellipse((x + 28, 26, x + 36, 34), cream)
        d.ellipse((x - 36, 92, x - 28, 100), gold)
    save('orbit_panel', side)

    # A painted wooden spaceship. One print spans the body and both fins.
    ship = Image.new('RGB', (128, 128), cream)
    d = ImageDraw.Draw(ship)
    red = '#ea4233'
    d.polygon([(20, 0), (108, 0), (64, 44)], red)
    for y in (76, 92):
        d.rectangle((0, y, 127, y + 6), red)
    for r, color in ((18, navy), (15, gold), (12, blue)):
        d.ellipse((64 - r, 51 - r, 64 + r, 51 + r), color)
    d.ellipse((58, 43, 64, 50), cream)
    d.rectangle((0, 108, 127, 127), navy)
    for x in (0, 88):
        d.rectangle((x, 50, x + 40, 127), red)
        d.line((x, 95, x + 40, 95), gold, 6)
    save('orbit_ship', ship)


def build(brushes, block, prism, light):
    brushes.append('// Star chest. The two end handles and the missing front slat are walkable.\n')
    panel = dict(texture='toyroom/orbit_panel', scale=.875, shift=(0, 128))

    def timber(bounds):
        block(bounds, 'birch', structural=True, overrides={i: panel for i in range(4)})

    # Three notches reach down to the room floor. The interior is clear
    # between the handles and from the middle to the play table.
    timber((-672, -864, 0, -360, -848, 112))
    for x in (-672, -376):
        timber((x, -848, 0, x + 16, -784, 112))
        timber((x, -688, 0, x + 16, -640, 112))
        timber((x, -784, 80, x + 16, -688, 112))
    for x, X in ((-672, -564), (-468, -360)):
        timber((x, -640, 0, X, -624, 112))
    timber((-564, -640, 80, -468, -624, 112))

    for x in (-672, -376):
        block((x, -848, 112, x + 16, -640, 118), 'honey')
    block((-672, -640, 112, -360, -624, 118), 'honey')
    block((-531, -645, 92, -501, -619, 127), 'brass')
    block((-522, -619, 103, -510, -617, 116), 'graphite')
    for x in (-614, -418):
        block((x - 16, -868, 104, x + 16, -854, 129), 'brass')

    # Toys sit against the lining, off the walkway. The robot uses the same
    # print as the one above the western railway tunnel.
    toys = Shelf('south', brushes, block, prism)
    toys.robot(-430, 48, 0, 'coral')
    part = toys.cutout(-599, 50, 0, 1, (64, 120), None, 'orbit_ship')
    part([(-24, 0), (24, 0), (24, 78), (0, 112), (-24, 78)], 18, 'cream')
    for sign in (-1, 1):
        fin = [(24 * sign, 0), (51 * sign, 0), (51 * sign, 26), (24 * sign, 55)]
        part(fin if sign > 0 else fin[::-1], 13, 'coral')

    # The lid rests flush on the table at the open end. Its hinge is
    # level with the planks leading off the eighth book.
    top = [(-672, -864, 128), (-672, -624, 220), (-360, -624, 220), (-360, -864, 128)]
    base = [(x, y, z - 16) for x, y, z in top]
    sx, sy = 312 / 512, 240 / 256
    planes = [face(top[:3], 'toyroom/orbit_lid', scale=(sx, sy), shift=(672 / sx, -624 / sy)),
              face(base[2::-1], 'toyroom/birch')]
    for i in range(4):
        planes.append(face((base[i - 1], base[i], top[i]), 'toyroom/coral'))
    brushes.append('{\n' + ''.join(planes) + '}\n')
    for x in (-658, -386):
        block((x, -661, 118, x + 12, -649, 192), 'brass')

    # Two sections of a wooden construction set. The floor lane underneath
    # stays open and the far end clears the door trim.
    block((-360, -856, 128, -256, -352, 144), 'birch')
    block((-256, -448, 128, -108, -352, 144), 'birch')
    for x in (-356, -266):
        block((x, -856, 144, x + 6, -448, 147), 'mint')
    for y in (-448, -358):
        block((-256, y, 144, -108, y + 6, 147), 'mint')
    light(-514, -748, 91, 298, '1 .89 .76')
    light(-312, -672, 61, 254, '.80 .90 1')
    light(-544, -674, 394, 370, '1 .95 .84')
