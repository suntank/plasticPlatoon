# Toy Room — Pine Loop Playroom

Select **Multiplayer → Deathmatch → Toy Room** or run `exec toy_room_dm.cfg`.
The preset uses 20 frags, 10 minutes and farthest-spawn selection.
For a solo inspection, load `map pp_playroom` in single-player mode.

The optimized Game Bird layout is the official `pp_playroom`. The old
geometry is used only for offline comparison in the verification suite.

## Edit and rebuild

Open [pp_playroom.map](source/pp_playroom.map) with TrenchBroom's Quake 2 configuration.
The **Player starts and camera** layer contains 18 Deathmatch starts, a solo
start facing the train and the intermission camera. The map has 157 pickups,
including four on the train. The **Deathmatch pickups** layer contains 139
of them. The other 18 are outside that layer.

Build both the engine and the game module with `make client game` after
pulling the railcar code. Use `make server` for a dedicated server.
The map uses standard Quake II brush models and the project's `func_railcar` spawn function.

Install Pillow and [build the patched map compiler](../tools/maps/patches/README.md)
to preserve the angled props and the lamp cap. From the project root, run

```sh
python3 tools/maps/build_toy_room.py
python3 tools/maps/verify_playroom.py
./release/play-portable.sh +exec toy_room_dm.cfg
```

Pass `--tool /path/to/q2tool` if the compiler is outside the default search path.
The builder runs BSP, full VIS and RAD (four bounces with q2tools-220),
updates `baseq2/operation-toy-room.pk3` and installs it into an existing
portable release. It packages the pre-optimization Playroom and the
[original Toy Room](README-toy-room.md) from their saved BSPs and keeps
the textures needed by all three maps. The verifier compares spawn and
pickup positions, support heights, train settings and the basket walls
against the saved Playroom. It also checks ten routes, landing surfaces,
sound assignments and the packaged WAV files.

## Soft landings and sounds

Set `SURF_NOFALL` (1024) on soft brush faces, including the couch, pillows,
window cushion, jeans, quilts, rug, stuffed toys and blanket tent. Keep the
wooden supports and nearby hard props separate so falls onto them still hurt.

The ball and drum use the `noise` key on their `trigger_push` brushes.
The pizza hides two 10-health pickups with `style` bit 4. Their `noise`
plays once when both are collected together. The locomotive loops its
`noise` and uses `rail_whistle` as the filename prefix for three recordings.
With `wait 20` and `random 5`, it picks a different whistle every 15–25 seconds.

After editing the stereo WAVs in the project root, run
`python3 tools/maps/playroom_sounds.py` before rebuilding the map.
This creates mono sounds in `baseq2/sound/toyroom/` for positional playback
and trims the bounce to the single hit at 0.10–0.56 seconds.

## Geometry and visibility

The bookcases, closet and window seat partition the room. The **Visibility |
portal hints** layer guides cuts at the shelf fronts and under the seat.
Small props and the dollhouse use detail brushes. Keep the 64 boxes in
**Visibility | occluders** inside opaque solids when editing furniture.

The picture books under the TV and beside the floor lamp and the two
blocks under the activity table block long sightlines. Keep the passages
around them open for players. The track uses painted rails and ties on
a single surface at the original rail height. The wheels, curtains and
dollhouse trim use fewer brushes.
The wicker basket keeps its original 16 panels and rim. Its tapered sides
must meet along shared edges from the base to the rim.

The floor rocket at (−304, −336) has shorter east and west fins to let
players walk between it and the wooden legs. Leave both lanes clear from
Y −438 to −232. The route checks sweep a standing player along X −218
and X −398. Keep the large health pickup northwest of the rocket clear.

| Metric | Playroom at `52fc7b6` | Original GameBird layout |
| --- | ---: | ---: |
| BSP faces | 15,796 | 14,301 |
| BSP nodes | 10,324 | 9,464 |
| BSP size in bytes | 3,515,408 | 3,289,064 |
| Mean visible world faces per cluster | 12,981 | 11,902 |
| World triangles per view | 10,427 | 7,952 |
| Model triangles per view | 6,532 | 5,359 |
| Draw calls per view | 292 | 246 |

The last three rows average the median GL1 counters at each of the 18
Deathmatch starts in the [GameBird comparison](README-playroom-gb.md).
Both layouts ran at 480 × 480 with one player and no bots. Those results
predate the fin and lighting changes. The rebuilt map has 14,744 faces,
9,826 nodes and 256 visibility clusters.

## Deathmatch layout

See [Deathmatch item placement](deathmatch-item-placement.md) for the design
decisions, entity names and checks to reuse on other maps.

The map has 21 weapon pickups. Each weapon appears twice except the
mortar cannon. Look for a double barrel in the north bookcase, a sniper
rifle on the south bookcase, a grenade launcher on the upper TV shelf and
a rocket launcher on the train. Three loose sprues sit on the plank over
the basket. Drop onto the ball to bounce back into the room.

## Place pickups on the train

Place ordinary map items just above a parked car's wooden deck. The game drops
them onto the surface below during the first half-second. Pickups that land
on a car follow it, even while hidden between collection and respawn.
No target or team key is needed on the pickup. Keep it clear of the side rails.

| Example placement | Entity | Origin (X Y Z) |
| --- | --- | --- |
| Flatbed, rear | `ammo_rockets` | `-76 -640 66` |
| Flatbed, center | `weapon_rocketlauncher` | `-32 -640 66` |
| Flatbed, front | `ammo_rockets` | `12 -640 66` |
| Brake van, center | `item_health_large` | `-192 -640 66` |

The deck of each freight car is at Z 46. Board from either side through
the gap over the gold step. The roof of the locomotive is also solid.
The train keeps moving through collisions. The locomotive's nose deals
crush damage on direct hits, subject to normal damage protection. The sides
and following cars push players aside when there is room. Any car crushes
trapped players and breaks up bodies in its path. Contact with any car
destroys a drivable tank or helicopter, even when unoccupied.

Jumping adds the velocity of the deck under your feet to your own movement.
On straight track a standing jump lands back in place. On bends you fly
along the tangent as the train keeps turning. Steer inward to stay aboard.

## Edit the railway

Open **Railway | Pine Loop** to reach the track and three grouped cars.
Each car has a small origin brush inside its chassis that sets its pivot.
Keep all three cars on the southern straight, facing +X, and leave their
`team` set to `pine_loop`. The initial distance between pivots sets their
spacing on the loop. The current spacing is 160 units. Keep the locomotive
at the largest starting X coordinate. Its forward-facing surfaces within
16 units of the front of the brush model form the impact zone.

The game follows a rounded rectangle defined by the car keys. If you move
or resize the track, update these coordinates on all three cars to match.
TrenchBroom moves the pivot brushes with the group, but the custom keys
are absolute coordinates.

| Key | Current value | Meaning |
| --- | --- | --- |
| `rail_min` | `-648 -640 0` | Minimum X and Y of the track centerline |
| `rail_max` | `504 640 0` | Maximum X and Y of the track centerline |
| `rail_radius` | `224` | Centerline bend radius in units |
| `speed` | `160` | Units per second, up to 200 |
| `dmg` | `1000` | Crush damage on a locomotive nose hit |

Allow space for the ends of the cars to swing outward on bends. Moving
brushes do not stop at scenery. Recompile after making changes.
