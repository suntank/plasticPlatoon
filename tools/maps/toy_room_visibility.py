"""Visibility cuts and inset solid cover for Toy Room."""

from brush_geometry import box


# Each plane starts at the low end of one axis. Its other five faces are skip.
HINTS = (
    (1, (-896, 576, 0, 896, 584, 176)),    # across the opening under the bench
    (1, (-256, 192, 0, 256, 200, 168)),    # lower fort crossing
    (1, (-256, -96, 0, 256, -88, 168)),
    (0, (456, -500, 12, 464, -76, 336)),  # open side of dollhouse
    (1, (-1108, -64, 0, -992, -56, 148)),  # doorway under the north arm
    (0, (-800, -784, 0, -792, -64, 80)),   # underneath the sofa
)

# Always stay inside opaque world brushes, including at sloping and clipped
# edges. The renderer further insets each marker by one unit on each side.
COVER = (
    (-882, 578, 178, 882, 870, 222),   # window seat
    (-830, 256, 2, -642, 574, 62),     # two steps inside the solid foam wedge
    (-830, 390, 2, -642, 574, 128),
    (-244, -190, 170, 244, 190, 222),  # fort
    # Keep the seams between stacked cushions clear.
    *((x, y, z + 2, x2, y2, z + 54)
      for x, y, x2, y2 in ((-242, -178, 242, -110),
                            (-242, 142, -118, 178),
                            (118, 142, 242, 178))
      for z in (0, 56, 112)),
    (-130, 186, 204, 130, 586, 226),   # bridge
    (-640, -618, 198, -392, -230, 218),  # tabletop
    (-982, -770, 82, -816, -78, 94),    # couch deck, rear lining and arms
    (-1106, -782, 250, -994, -66, 300),  # hollow back, lid and facing
    (-1006, -506, 98, -994, -122, 246),
    (-1126, -764, 98, -1110, -84, 300),
    (-1106, -768, 98, -818, -742, 246),
    (-986, -106, 98, -818, -78, 246),
    (458, -498, 114, 666, -78, 122),   # floor plates
    (458, -498, 226, 666, -78, 234),
    (488, -62, 114, 654, 46, 122),
    (782, -406, 14, 790, -170, 334),   # east facade between open windows
    (458, -510, 14, 510, -502, 334),
    (586, -510, 14, 662, -502, 334),
    (618, -74, 14, 662, -66, 334),
    # Above the two arched openings in the south bookcase back.
    (354, -870, 316, 866, -864, 846),
    (354, -860, 6, 362, -710, 846),
    (858, -860, 6, 866, -710, 846),
)


def add_visibility(brushes):
    """Append world hints and return the separate occluder entities."""
    brushes.append('// Visibility cuts at openings\n')
    for axis, bounds in HINTS:
        flags = {i: {'flags': 256 if i == axis * 2 else 512} for i in range(6)}
        brushes.append(box(bounds, 'common/caulk', overrides=flags))

    nodraw = {i: {'flags': 128} for i in range(6)}
    return ''.join(
        '{\n"classname" "func_occluder"\n' + box(bounds, 'common/caulk', overrides=nodraw) + '}\n'
        for bounds in COVER
    )
