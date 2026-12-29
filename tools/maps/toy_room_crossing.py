"""A timber pedestrian crossing between the west railway bend and foam wedge."""

from math import exp, sin, tau
import struct
import wave

from PIL import Image, ImageDraw

from brush_geometry import box, entity

BELL = 'toyroom/crossing.wav'


def write_bell(base):
    """Two strikes on a toy bell with a short, inharmonic metallic decay."""
    dest = base / 'sound' / BELL
    dest.parent.mkdir(parents=True, exist_ok=True)
    rate = 22050
    pcm = bytearray()
    partials = ((1080, .42, 5), (1091, .16, 6), (1618, .19, 9), (2780, .12, 16), (3975, .07, 45))
    for sample in range(rate):
        t = sample / rate
        value = 0
        for strike in (0, .31):
            u = t - strike
            if u >= 0:
                value += min(1, u * 600) * sum(
                    level * exp(-decay * u) * sin(tau * f * u) for f, level, decay in partials
                )
        pcm.extend(struct.pack('<h', round(22200 * value * min(1, (1 - t) * 24))))
    with wave.open(str(dest), 'wb') as audio:
        audio.setparams((1, 2, rate, 0, 'NONE', 'not compressed'))
        audio.writeframes(pcm)


def materials(save):
    # Board joints, spikes and enamel edges share a single top texture.
    planks = Image.new('RGB', (128, 128), '#733b28')
    d = ImageDraw.Draw(planks)
    for x in range(0, 128, 32):
        d.rectangle((x + 1, 0, x + 30, 127), '#e6aa59' if x % 64 else '#ffcc77')
        d.line((x + 2, 0, x + 2, 127), '#ffe4a5', 2)
        for y in (14, 113):
            d.ellipse((x + 12, y - 4, x + 20, y + 4), '#3d3841')
            d.ellipse((x + 13, y - 3, x + 17, y + 1), '#d5e8ed')
        for y in (0, 121):
            d.rectangle((x + 1, y, x + 30, y + 6), '#fff4cc' if x % 64 else '#ce3926')
    save('crosswalk', planks)


def build(brushes, block, prism, light):
    brushes.append('// Timber crossing from the inside of the railway bend to the foam wedge\n')
    # Sit two units below the bend so the existing rails remain continuous.
    block((-1000, 392, 150, -896, 496, 166), 'birch', overrides={
        5: dict(texture='toyroom/crosswalk', scale=104 / 128, shift=(1000 * 128 / 104, 496 * 128 / 104))
    })
    # The foam edge rises 52 units along the length of this flat platform.
    # Four planar pieces join the two without a lip on either approach.
    for y in (392, 444):
        a, b = (-896, y, 166), (-896, y + 52, 166)
        c, d = (-832, y + 52, (y + 52 - 128) // 2), (-832, y, (y - 128) // 2)
        for tri in ((a, b, c), (a, c, d)):
            prism([(x, s, z - 16) for x, s, z in tri], tri, 'birch')
    light(-888, 444, 268, 225, '1 .91 .68')
    light(-796, 444, 246, 230, '1 .93 .79')


SIGNALS = ('signal_idle', 'signal_ready', 'signal_left', 'signal_right')
PIVOTS = ((-888, 386, 204), (-888, 502, 204))
REQUEST = 'crossing_request'
LOWER = 'crossing_lower'


def signal_materials(save):
    # Quake II switches a button from frames 0/1 to 2/3 while pressed.
    # A four-frame WAL chain flashes the lenses without updating lightmaps.
    for index, name in enumerate(SIGNALS):
        image = Image.new('RGB', (128, 64), '#232739')
        d = ImageDraw.Draw(image)
        d.rounded_rectangle((1, 1, 126, 62), 14, '#1a2230', '#ffd05d', 3)
        for i, x in enumerate((33, 95)):
            on = index == 2 + i
            for r, color in ((26, '#131321'), (23, '#ffd058' if on else '#705048'),
                             (20, '#ff401b' if on else '#701b24'),
                             (15, '#ff9371' if on else '#9a2322'),
                             (10, '#fff5ad' if on else '#9a2322')):
                d.ellipse((x - r, 32 - r, x + r, 32 + r), color)
            d.arc((x - 16, 16, x + 16, 48), 200, 276, '#fff9cb' if on else '#e06356', 3)
        save(name, image, anim='toyroom/' + SIGNALS[(index + 1) % 4])

    stripe = Image.new('RGB', (32, 64), '#fff4d7')
    d = ImageDraw.Draw(stripe)
    for y in range(-32, 96, 32):
        d.polygon([(0, y), (32, y + 16), (32, y + 32), (0, y + 16)], '#e23023')
    save('barrier', stripe)

    plate = Image.new('RGB', (64, 64), '#212c3d')
    d = ImageDraw.Draw(plate)
    d.rounded_rectangle((2, 2, 61, 61), 9, '#df3c2a', '#fff1b3', 3)
    d.ellipse((26, 8, 38, 21), '#ffc243')
    d.ellipse((26, 43, 38, 55), '#ffdf73')
    d.ellipse((17, 14, 47, 44), '#ffbd26')
    d.polygon([(17, 27), (47, 27), (52, 45), (12, 45)], '#ffbd26')
    d.line((13, 44, 51, 44), '#fff2ba', 4)
    d.arc((20, 17, 44, 43), 184, 265, '#ffefb2', 4)
    save('ring', plate)


def controls(brushes, block, prism):
    """An arrival or a foot on the bell pad requests the same crossing cycle."""
    brushes.append('// Twin crossing arms, signal posts and bell pad\n')
    lamps, entities = [], []
    for x, y, z in PIVOTS:
        # Gate hinges are just outside the footpath. Even when horizontal
        # the 28-unit arms leave a 60-unit gap along its center line.
        block((-912, y - 10, 150, -892, y + 10, 166), 'ocean')
        block((-907, y - 5, 166, -897, y + 5, 284), 'graphite')
        block((-912, y - 9, 166, -892, y + 9, 184), 'honey')
        block((-910, y - 8, 196, -890, y + 8, 212), 'coral')
        # Two crossed ivory boards above the warning lights.
        for slope in (-1, 1):
            shape = [(y + u, 276 + slope * u // 2 + h)
                     for u, h in ((-24, -5), (24, -5), (24, 5), (-24, 5))]
            start = -898 if slope == 1 else -893
            prism([(start, a, b) for a, b in shape], [(start + 5, a, b) for a, b in shape],
                  'cream' if slope == 1 else 'honey')
        signal = dict(texture='toyroom/' + SIGNALS[0], scale=.375,
                      shift=(64 - y / .375, 260 / .375))
        lamps.append(box((-897, y - 24, 236, -891, y + 24, 260), 'toyroom/graphite',
                         overrides={0: signal, 1: signal}))

        # Explicit origins give q2tool the pivot of each striped arm.
        pole = box((x - 2, y - 4, z - 3, x + 2, y + 4, z + 28),
                   'toyroom/barrier', scale=.25)
        flags = 64 | (2 if y < 444 else 0)
        props = entity('func_door_rotating', (x, y, z), targetname=LOWER,
                       distance=90, speed=180, wait=1.1, spawnflags=flags, sounds=1)
        entities.append(props[:-2] + pole + '}\n')

    # A short, silent button stroke animates both lamp faces as one model.
    # The button only fires once per cycle, including simultaneous requests.
    props = entity('func_button', targetname=REQUEST, target=LOWER,
                   angle=180, lip=6, speed=40, wait=2, sounds=1)
    entities.append(props[:-2] + ''.join(lamps) + '}\n')
    entities.append(entity('target_speaker', (-902, 444, 226), targetname=LOWER,
                           noise=BELL, volume=.44, attenuation=3))

    # The pad sits on the corner of the landing, clear of the main line.
    block((-992, 450, 166, -956, 486, 169), 'honey', overrides={
        5: dict(texture='toyroom/ring', scale=36 / 64, shift=(992 * 64 / 36, 486 * 64 / 36))})
    touch = box((-987, 455, 169, -961, 481, 177), 'common/caulk',
                overrides={i: dict(flags=128) for i in range(6)})
    props = entity('trigger_multiple', target=REQUEST, wait=5)
    entities.append(props[:-2] + touch + '}\n')
    return ''.join(entities)
