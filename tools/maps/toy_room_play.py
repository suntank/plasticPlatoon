"""Raceway, stepped pit garages and deathmatch layout for Toy Room."""

from PIL import Image, ImageDraw

from brush_geometry import entity
from toy_room_shelves import Shelf

LOOKOUT = (-418, 302, 120)

# Foot positions. Items fall onto the supporting brush when the level starts.
PICKUPS = (
    # Exposed crossings, with the ammo on another route.
    ('weapon_railgun', 292, -144, 236),
    ('weapon_rocketlauncher', 0, 744, 0),
    ('weapon_grenadelauncher', 0, -528, 64),
    ('ammo_slugs', 0, 704, 224),
    ('ammo_rockets', 0, 400, 0),
    ('ammo_gl_rounds', -24, 400, 228),
    ('item_armor_jacket', 0, 16, 0),
    # Opposite sides of the fort, the crossing and the window seat.
    ('weapon_supershotgun', -320, -200, 0),
    ('weapon_smg', 320, -200, 0),
    ('weapon_smg', -936, 444, 166),
    ('weapon_supershotgun', 408, 704, 224),
    ('ammo_shells', -320, 16, 0),
    ('ammo_light_bullets', 320, 16, 0),
    ('weapon_shotgun', -1256, 344, 16),
    ('weapon_shotgun', 1256, -364, 16),
    ('item_health_large', -532, 220, 0),
    ('item_health_large', 532, 220, 0),
    # Supplies visible at the end of each rise and at the back corner.
    ('item_health_large', -1296, 608, 168),
    ('ammo_shells', 804, -1040, 212),
    ('item_armor_combat', 1232, -1272, 224),
    # On the exposed span between the two toy stations.
    ('weapon_smg', -744, 0, 224),
    # Furniture and dollhouse.
    ('item_armor_combat', -1056, -240, 96),
    ('weapon_machinegun', 484, -1000, 16),
    ('weapon_machinegun', 576, -412, 12),
    ('item_health_large', -460, -736, 0),
    ('item_armor_combat', 568, -144, 236),
    ('item_health_mega', -516, -424, 220),
    ('item_health', -516, -290, 0),
    ('item_health', 724, -144, 12),
    ('item_health', -548, 260, 96),
    ('item_health', 548, 260, 96),
    ('ammo_bullets', -728, -424, 202),
    ('ammo_bullets', 724, -424, 124),
    ('item_sprue_pack', 568, -144, 124),
    ('item_sprue_pack', -880, 16, 0),
    ('item_sprue_pack', 880, 16, 0),
)


def materials(save):
    cream, ink, gold = '#fff4cd', '#233141', '#ffba2e'

    def checks(draw, x, y, cols, rows, size):
        for i in range(cols):
            for j in range(rows):
                a, b = x + i * size, y + j * size
                draw.rectangle((a, b, a + size - 1, b + size - 1), cream if (i + j) % 2 else ink)

    road = Image.new('RGB', (256, 128), '#ea4b2c')
    draw = ImageDraw.Draw(road)
    for inset, color in ((5, gold), (10, cream), (13, '#3b5266')):
        draw.rectangle((0, inset, 255, 127 - inset), color)
    for x in range(8, 256, 32):
        draw.rectangle((x, 62, x + 16, 65), cream)
    checks(draw, 128, 14, 2, 10, 10)
    for x, y, sign in ((68, 38, -1), (194, 90, 1)):
        for i in (-12, 6):
            arrow = [(0, -14), (12, 0), (0, 14), (-10, 14), (2, 0), (-10, -14)]
            draw.polygon([(x + sign * (a + i), y + b) for a, b in arrow], gold)
    save('raceway', road)
    flag = Image.new('RGB', (128, 32), gold)
    checks(ImageDraw.Draw(flag), 0, 4, 16, 3, 8)
    save('finish', flag)
    # Numbered pit boards are visible from the window seat and from the fort.
    for name, color, digit in (
        ('ocean', '#2779ae', ('010', '110', '010', '010', '111')),
        ('coral', '#df4a33', ('111', '001', '111', '100', '111')),
    ):
        roof = Image.new('RGB', (128, 128), color)
        draw = ImageDraw.Draw(roof)
        for x in (8, 113):
            draw.rectangle((x, 0, x + 6, 127), cream)
        for y, width in ((49, 61), (60, 55), (71, 49)):
            draw.rectangle((64 - width, y, 63 + width, y + 6), gold)
        draw.ellipse((25, 30, 102, 97), ink)
        draw.ellipse((29, 34, 98, 93), cream)
        for i, row in enumerate(digit):
            for j, pixel in enumerate(row):
                if pixel == '1':
                    x, y = 49 + 10 * j, 44 + 8 * i
                    draw.rectangle((x, y, x + 9, y + 7), ink)
        save('pit_' + name, roof)


def build(brushes, block, light):
    brushes.append('// Snap-together raceway between the books and attic\n')
    road = dict(texture='toyroom/raceway', scale=(252 / 256, .75), shift=(-204 * 256 / 252, -128))
    block((204, -192, 224, 456, -96, 236), 'coral', overrides={5: road})
    for y in (-192, -102):
        block((204, y, 236, 456, y + 6, 242), 'honey')
        block((326, y, 242, 352, y + 6, 328), 'coral')
    banner = dict(texture='toyroom/finish', scale=(.75, .75), shift=(256, 448))
    block((324, -192, 328, 354, -96, 352), 'honey', overrides={0: banner, 1: banner})
    # Three lenses face both approaches to the start gantry.
    for y, paint in zip((-166, -144, -122), ('coral', 'honey', 'mint')):
        block((330, y - 9, 352, 348, y + 9, 370), 'graphite')
        block((328, y - 6, 355, 350, y + 6, 367), paint)
    for x in (255, 420):
        light(x, -144, 318, 176, '1 .87 .64')

    brushes.append('// Two pit garages. Walk over the roof or through the bay beneath it.\n')
    for side, paint in ((-1, 'ocean'), (1, 'coral')):
        def part(x, y, z, X, Y, Z, color, **options):
            a, b = (x, X) if side > 0 else (-X, -x)
            block((a, y, z, b, Y, Z), color, **options)

        # Six oversized wooden blocks form the stairs beside the bay.
        for i in range(6):
            y, h = 64 + 32 * i, 16 * (i + 1)
            part(384, y, 0, 464, y + 32, h, (paint, 'honey', 'mint')[i % 3])
        part(384, 256, 0, 464, 344, 96, paint)
        part(464, 144, 0, 480, 344, 80, paint)
        part(584, 144, 0, 640, 344, 80, paint)
        top = dict(texture='toyroom/pit_' + paint, scale=(176 / 128, 200 / 128),
                   shift=(64 - side * 552 * 128 / 176, 344 * 128 / 200))
        part(464, 144, 80, 640, 344, 96, 'honey', overrides={5: top})
        for y in (140, 344):
            stripe = dict(texture='toyroom/finish', scale=(.5, .5))
            part(464, y, 80, 640, y + 4, 96, paint, overrides={2: stripe, 3: stripe})
        light(side * 532, 244, 60, 174, '1 .89 .65')

    brushes.append('// Alphabet block cover on the play table\n')
    Shelf('south', brushes, block, None).blocks(-524, 324, 220, ['abc', 'de'])
    perch = entity('info_bot_vantage', LOOKOUT, targetname='west_garage')
    return perch + ''.join(entity(name, (x, y, z + 32)) for name, x, y, z in PICKUPS)
