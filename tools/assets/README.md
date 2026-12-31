# Plastic Platoon asset sources and releases

The source tree contains the project's runtime assets, editable artwork and
checked original conversion inputs. The project needs no Quake II PAKs, stock
palette, historical Git objects or home-directory assets. Original asset terms
and the owner's declaration are in [ASSET-LICENSE.md](../../ASSET-LICENSE.md).

## Build a playable release

```sh
make -j4 all
./release/play-portable.sh
```

The asset target uses standard-library Python and Pillow generators for original
branding, palette/font/UI, provisional support sounds, props and color variants,
then creates
`release/baseq2/plastic-platoon.pk3`. It stages only the six packs listed in `demo_maps.py`,
the launchers (shell scripts; batch files for a Windows build), notices, loose
`music/*.ogg` tracks and an identical loose `tuning/default.json` needed by the
game module. Personal configs and saves are never packaging inputs.

Regenerate the release pack after editing runtime files:

```sh
make -j4 assets
python3 tools/assets/build_overlay.py --verify
```

For tools that run directly from `baseq2`, use
`python3 tools/assets/build_overlay.py --output baseq2/plastic-platoon.pk3`
to generate a local copy. Both locations are build outputs.

The Quartermaster uses 384×384 JPEG portraits for perks and ultimates.
The scrolling shop list and HUD use matching 32×32 PNG thumbnails. The
five original sheets and the standalone Thermal Vision portrait live in
[sources/quartermaster](sources/quartermaster),
with prompts and references in [asset-provenance.json](asset-provenance.json).
To regenerate both sizes, the field stand, toy firecracker and shockwave sound, run
`python3 tools/assets/build_loadout.py` with Pillow and NumPy installed, then
rebuild the pack. Use `--verify` to check the files without rewriting them.

Ultimate Ready and Flag Captured use recordings from the project root.
To refresh their game files, run the following from the root before rebuilding the pack.

```sh
for cue in ultimate_ready flag_captured; do
    ffmpeg -y -i "$cue.wav" -ac 1 -ar 22050 -c:a pcm_s16le -bitexact "baseq2/sound/misc/$cue.wav"
done
```

Archive manifests record every entry's size/hash. MD2 skin and SP2 image
references must resolve within the pack. Legacy male/grunt media has no exception
and is excluded from both the source tree and its conversion inputs.

## Player voices and Survival victory

Player slots cycle through four voices. The first uses the existing
`baseq2/sound/player/male` recordings. The other three use pitch, EQ and
saturation variations of those recordings in `players/soldier/voice2`
through `voice4`. The same script synthesizes the Survival bugle and snare
cue in `sound/misc/round_win.wav`. Run
`python3 tools/assets/build_player_sounds.py` to regenerate them, or add
`--verify` to compare all outputs. Rebuild the asset pack after changes.

## Music

The game streams Ogg Vorbis from `baseq2/music`. The menu plays
`plastic-platoon-theme.ogg`, the briefing room plays `briefing.ogg`, and
`pp_garden_infiltration` plays `infiltration.ogg`. The briefing music is encoded
8 dB below its source level to leave room for the General's voice. Briefing,
Infiltration and Sandstorm play at 85% of the music volume setting.
`mission-complete.ogg` plays once at the full music volume setting during
mission intermissions or in the Sandbreak debrief room.
Team match awards use the same track for winners and `round-lost.ogg` for
the losing side. Both play once before the Briefing loop. To refresh the
defeat track from the original stereo WAV, run
`ffmpeg -i round_lost.wav -map_metadata -1 -c:a libvorbis -q:a 7 baseq2/music/round-lost.ogg`.

## Reproduce models and textures

### Zombies

The [Sculta sources and rebuild guide](sources/zombie/README.md) cover both
body forms, desktop and VR claws, wings, tentacles, spores and boulders.
The original 4×4 ability atlas in `sources/zombies/abilities.png` was generated
with OpenAI image generation for Plastic Platoon. Run
`python3 tools/assets/build_zombie_effects.py` with FFmpeg, NumPy and Pillow
to compile its Quartermaster and HUD tiles and generate the fumes, gray rock
dust and chips, vomit, puddle and splatter sprites, and the three
`pp_morph_*.png` Monstrosity screen effects. The compiled assets are
checked in. Repack with `python3 tools/assets/build_overlay.py`.

### Modeling with Sculta

Agents should use [Sculta](https://github.com/wrong-nebula/sculta) for new
3D models, including toy vehicles, props and equipment. Keep the editable
`.sculta` file with the asset's source inputs and record the Sculta version
and export command. Building the game from existing assets needs no Sculta
installation.

From the directory containing your model, replace `prop` with its name.
Use the CLI path in the repository's ignored `SCULTA.local.md` if Sculta
is outside your `PATH`.

```sh
sculta --version
sculta eval --strict --scene --out prop.glb --render prop.png prop.sculta
sculta inspect prop.glb
```

`--scene` includes every named part. Review the PNG and use the GLB for
Blender work. For an in-game MD2, follow the asset's conversion workflow
and check scale, pivot, triangle count and skin references before rebuilding
the pack.

### Skyboxes

Each skybox uses six 256×256 faces rendered from one fixed viewpoint.

- `pp_garage` frames a workshop with the garage door toward +X and the
  workbench toward −Y. A concrete floor complements the slab near the horizon.
- `pp_kids_bedroom` frames a child's room with the patchwork bed toward +X,
  the curtained window toward −Y, and a moon-and-stars mobile overhead.
  An oatmeal carpet complements the floor near the horizon.
- `pp_backyard` frames a grassy yard with the house toward +X, the oak
  and tire swing toward +Y, and a cedar fence around the perimeter.
- `pp_attic` looks out from 9 cm above worn floorboards, with a dresser toward
  +X, stacked cartons toward +Y, and a sheet-covered chair and trunk toward −Y.
  One bare bulb lights the exposed rafters and cobwebs.
- `pp_kitchen` frames a retro kitchen from the checker-tile floor, with
  the range toward +X, the sink window toward +Y, and the breakfast nook
  toward −Y.
- `pp_window_yard` looks out across the same property from 1.62 m above
  the lawn. The oak, vegetable beds, and sandcastle are toward −X. The
  driveway, sidewalks, and houses across the street are toward +X. Build
  the foreground house and window frames in the map.

On a map with sky surfaces, run `sky pp_backyard` in the console to preview
the yard, or substitute another name. For the map default, set the `sky`
key to the chosen name and `skyrotate` to `0` on `worldspawn`. The map
supplies the walkable floor, cover, and lighting.

The normal asset build includes the images in `baseq2/env/`. To edit the
original scenes and render their faces again, use Blender with Cycles.

```sh
blender -b -t 8 --python-exit-code 1 --python tools/assets/render_garage_skybox.py
blender -b -t 8 --python-exit-code 1 --python tools/assets/render_bedroom_skybox.py
blender -b -t 8 --python-exit-code 1 --python tools/assets/render_backyard_skybox.py
blender -b -t 8 --python-exit-code 1 --python tools/assets/render_attic_skybox.py
blender -b -t 8 --python-exit-code 1 --python tools/assets/render_kitchen_skybox.py
blender -b -t 8 --python-exit-code 1 --python tools/assets/render_window_yard_skybox.py
```

### Models and other textures

The [Sculta M16](sources/m16-trial/README.md) uses 340 triangles for the
pickup and held versions and 956 in first person. The latter includes 496
triangles for both arms, the flared cuffs and posed hands. The first-person
sights retain the existing model-based ADS alignment.
See [the M16 experiment](../../doc/performance/m16-simple-shapes.md) for
rebuilding, visual review, validation and performance limits. Its dedicated
generator and manifest own these paths; the old decimation records remain
under `superseded_*` only for historical comparison.

The [Sculta P-7](sources/pistol-trial/README.md) uses 622 first-person
triangles including the molded hand and cuff. Its pickup and held versions
use 196 triangles. The shared 256 by 256 atlas accepts every player pigment.
Single-player and split-screen use the model's sights.
See [the pistol notes](../../doc/performance/pistol-simple-shapes.md).

The [Sculta S-12](sources/shotgun-trial/README.md) uses 836 first-person
triangles including both hands and sleeves, and 324 for each pickup and
held model. The cuff, hand and fore-end move together through the 40-frame
pump animation. See [the shotgun notes](../../doc/performance/shotgun-simple-shapes.md).

The [Sculta Thunderhead](sources/thunderhead-trial/README.md) uses 424 triangles
for the pickup and soldier versions and 980 in first person. The drum faces
forward and back. The view includes both arms and the moving bolt.

The [Sculta D-2 double-barrel shotgun](sources/sshotgun-trial/README.md)
uses 860 first-person triangles with the shared M16 hands and 320 triangles
for the pickup and held models. Its two barrels share a central muzzle marker.
See [the double-barrel shotgun notes](../../doc/performance/sshotgun-simple-shapes.md).

The [Sculta K-1 Scout knife](sources/knife-trial/README.md) uses 172 triangles
for the world model and 516 in first person. The right hand holds the blade
with its cutting edge angled away from the camera through all three swings.

The [Sculta Kestrel-9 SMG](sources/smg-trial/README.md) uses 320 triangles
for the pickup and held models and 820 in first person. The octagonal
front sight and moving bolt share a mesh with both hands and sleeves.

The heavy weapons use the shared M16 hands and cuffs. Triangle counts
include both arms in first person. Each weapon's notes cover the editable
Sculta sources, pinned exports and validation.

| Weapon | Pickup | Held | First person | Animation |
| --- | ---: | ---: | ---: | --- |
| [M60](../../doc/performance/m60-simple-shapes.md) | 340 | 340 | 812 | Side box and folded bipod follow player and enemy poses |
| [Sniper rifle](../../doc/performance/sniper-simple-shapes.md) | 492 | 492 | 996 | The modeled scope gives way to the scope mask at full aim |
| [Carousel G-8 grenade launcher](sources/glauncher/README.md) | 300 | 300 | 752 | Five poses rotate the drum through one chamber |
| [Comet R-4 rocket launcher](sources/rlauncher/README.md) | 236 | 236 | 684 | The open tube and rear flare follow recoil and aiming |
| [M1 Ember flamethrower](sources/flamethrower/README.md) | 688 | 688 | 884 | Tanks follow the back while the hose bends to the wand |
| [M-8 mortar](sources/mortar/README.md) | 328 | 312 | 736 | The pickup deploys its legs and plate at 55° |

See [the comparison workflow](../../doc/performance/heavy-weapon-review.md)
for matched GL1 screenshots, studio renders and the offline gallery.

### Sculta pickups

The [seven ammunition pickups](sources/ammo/README.md) include latched
boxes, two flat-topped GL cartridges in a labeled holder, fuel tanks,
sniper rounds, a frag grenade and a finned rocket. The ammo generator
also builds three matching distant models.

The [field pickup generator](sources/pickups/README.md) builds the blue-taped
light magazine, striped proximity mines, power cube, single and bundled
sprues and the M-8 shell. Mortar rounds use their own model on the ground
and in flight. The rocket, hand grenade and GL projectile retain their
flight meshes and dedicated atlases. See [the projectile notes](../../doc/performance/projectiles-simple-shapes.md).

Five health pickups use authored medical shapes: an injector, bandage bundle,
medkit, mega-health canister and adrenaline booster. Their quantity/BOOST marks
are painted on the modeled surfaces. See
[the health notes](../../doc/performance/health-simple-shapes.md).

The armor pickups are an open wrist guard, paired boots, hollow helmet and
plate-carrier vest, using 76, 248, 168 and 212 triangles respectively. The
existing shard/jacket/combat/body classes keep their gameplay rules. See
[the armor notes](../../doc/performance/armor-simple-shapes.md).

### Sculta vehicles

The [H-07 heavy tank](sources/heavy-tank/README.md),
[H-17 attack helicopter](sources/helicopter/README.md) and
[H-17 cockpit](sources/helicopter-cockpit/README.md) ship as MD2s.
Each source directory includes editable scenes, their GLB exports and a
hash inventory. The linked guides cover Sculta exports, the original
builders and the coordinate system for each assembly. Use a Python
environment with NumPy and Pillow for the three model builders.

After rebuilding a hull, turret, fuselage, rotor or vehicle skin, run
these steps with the same Python and Pillow used for packaging.

```sh
python3 tools/assets/build_color_variants.py
python3 -S tools/assets/build_vehicle_overlays.py
make -j4 all
python3 -S tools/assets/build_vehicle_overlays.py --verify
python3 tools/assets/build_color_variants.py --verify
```

The refresh checks the original projectile archive receipt before replacing
the 23 existing tank files and four helicopter files in the two test missions.
It checks every other member, advances the two archive fingerprints and
updates the projectile receipt. Normal Make and CMake builds rescan the
mission contents for color coverage and check the vehicle copies. A change
to just the cabin or pointer only needs a regular build after generation.

For a before/after review, use a fresh `build/vehicle-review` directory.
Save the earlier release and capture the original pilot view before replacing
the assets.

```sh
d=build/vehicle-review
mkdir -p "$d/before/baseq2"
cp release/baseq2/plastic-platoon.pk3 "$d/before.pk3"
cp tests/fixtures/maps/operation-{tank,helicopter}-test.pk3 "$d/before/baseq2/"
unzip -q "$d/before.pk3" 'models/monsters/plastic_tank/*' 'models/monsters/plastic_helicopter/*' -d "$d/before/baseq2"
python3 tools/performance/capture_cockpit.py --output "$d/cockpit-before"
```

After rebuilding the release, these Linux host checks use the offscreen
test client and Blender. The studio views decode the old and current game
models at the same scale within each pair. The game captures use the
matching mission and base archives for each version.

```sh
d=build/vehicle-review
capture=tools/performance/capture_cockpit.py
for renderer in gl1 gl3 soft; do
    python3 "$capture" --renderer "$renderer" --output "$d/flight-after-$renderer"
done
for kind in tank helicopter; do
    python3 "$capture" --renderer gl3 --exterior "$kind" --output "$d/gl3-before-$kind" \
        --package "$d/before.pk3" --mission-pack "$d/before/baseq2/operation-$kind-test.pk3"
    python3 "$capture" --renderer gl3 --exterior "$kind" --output "$d/gl3-after-$kind"
done
blender -b --factory-startup -noaudio --python-exit-code 1 -P tools/assets/render_vehicles.py
python3 tools/assets/compare_vehicles.py
```

The sheets in `build/vehicle-review/` show the studio models, parked vehicles,
seated view, lower window and moving instruments. The capture tool uses a
fresh output directory per run and leaves the player's settings untouched.

### Boss helicopter and friendly transport

The [B-01 boss helicopter](sources/boss-helicopter/README.md) uses 988
triangles with all six blades. The [T-07 friendly transport](sources/dropship/README.md)
uses 740 with all four blades. Both use the original rotor attachment.
The source guides cover the Sculta scenes, GLB exports and offline
rebuilds. The [boss notes](../../doc/performance/boss-helicopter.md) and
[transport notes](../../doc/performance/dropship-simple-shapes.md) cover
mission compatibility.

To compare revisions, save the old release before rebuilding. Start in the
repository root with a fresh review directory.

```sh
d=build/aircraft-review
mkdir -p "$d/before/baseq2"
cp release/baseq2/plastic-platoon.pk3 "$d/before.pk3"
unzip -q "$d/before.pk3" 'models/monsters/plastic_boss/*' 'models/vehicles/platoon_dropship/*' -d "$d/before/baseq2"
```

After building the models, run the following commands on the Linux host.
The release build refreshes the enemy colors and three transport mission
archives. The captures use the same helicopter test range and camera
positions with each package. The boss hovers with its AI held for review.
The rotors keep spinning. The last two views exercise the damaged skin.

```sh
make -j4 all
d=build/aircraft-review
python3 tools/performance/capture_aircraft.py --package "$d/before.pk3" --output "$d/qa/before"
python3 tools/performance/capture_aircraft.py --output "$d/qa/after"
blender -b --factory-startup -noaudio --python-exit-code 1 -P tools/assets/render_vehicles.py -- --aircraft
python3 tools/assets/compare_vehicles.py --aircraft
```

The sheets in `build/aircraft-review/` compare the packed models, the two
aircraft in the test range, their profiles and the boss damage states.

### Other models

Install the tested conversion dependencies separately from the game build:

```sh
python3 -m venv .venv
.venv/bin/python -m pip install -r tools/assets/requirements.txt
```

`platoon.json` pins `sources/platoon-originals.pk3`, which contains 146 authorized
original model, texture and sprite inputs. `platoon-originals.json` records its
contents. Corrected pickup originals are retained in `sources/pickups-local.pk3`.
`pickup-manifest.json`, `pickups.json` and `platoon-manifest.json` identify input
and output hashes, geometry/animation checks and conversion settings. No source
reader falls back to Git history or an installed game.

```sh
.venv/bin/python tools/assets/md2_assets.py verify
.venv/bin/python tools/assets/build_platoon.py verify
.venv/bin/python tests/assets/test_md2_assets.py
.venv/bin/python tests/assets/test_md2_animation.py
python3 tests/assets/test_source_archives.py
```

All original decimated pickup pairs now have dedicated authored owners. The
retired pickup inventory has no active conversion outputs; its pinned archive
and historical records remain available for provenance and compatibility
atlases. Rebuild the remaining legacy assets and all authored families with:

```sh
.venv/bin/python tools/assets/build_platoon.py build --write --review
```

The legacy model manifest covers 15 custom MD2s and 42 PNGs; authored weapons
have separate `m16-manifest.json`, `pistol-manifest.json`,
`shotgun-manifest.json`, `sshotgun-manifest.json`, `m60-manifest.json`,
`glauncher-manifest.json`, `rlauncher-manifest.json`, `sniper-manifest.json`,
`flamethrower-manifest.json` and `mortar-manifest.json` inventories.
Authored ammo, health, armor and flying projectiles have separate
`ammo-manifest.json`, `health-manifest.json`, `armor-manifest.json` and
`projectiles-manifest.json` inventories. The original shared rocket atlas
remains a legacy compatibility output in mission archives; the rocket pickup
uses `skin_ammo.png`, and the flying rocket has its own object atlas.
The standard vehicles and the green friendly dropship have independent
builders. The enemy M60 and rocket attachments come from the respective
weapon generators. Run these checks to verify the installed models.

```sh
.venv/bin/python tools/assets/build_heavy_tank.py --verify
.venv/bin/python tools/assets/build_helicopter.py --verify
.venv/bin/python tools/assets/build_vr_cockpit.py --verify
.venv/bin/python tools/assets/build_boss_helicopter.py --verify
python3 -S tools/assets/verify_boss_helicopter_runtime.py
.venv/bin/python tools/assets/build_dropship.py --verify
python3 -S tools/assets/verify_dropship_runtime.py
python3 -S tools/assets/build_dropship_overlays.py --verify
.venv/bin/python tools/assets/build_heavy_gunner.py --verify
.venv/bin/python tools/assets/build_heavy_gunner.py --weapon rocket --verify
.venv/bin/python tools/assets/build_ant.py --verify
.venv/bin/python tools/assets/build_spider.py --verify
.venv/bin/python tools/assets/build_insect_gibs.py --verify
```

The [ant and spider](sources/insect-trial/README.md) builders use pinned Sculta
exports. Run them without `--verify` to rebuild the game models, or add
`--review` for decoded animation sheets. Use `--legacy` to reproduce the
previous procedural models in the review directory. Repackage the two enemy
test ranges before rebuilding color variants and the portable overlay.
The species-specific gib generator is independent of the animated models.

The dedicated friendly dropship media are synchronized into the Endline,
Garden Infiltration and Sandstorm preview archives by `build_dropship_overlays.py`.
It verifies 91 immutable Endline members, 56 Garden Infiltration members and
55 Sandstorm map, material and compatibility members. The booster and dropship have
explicit, registered peer exclusions in Sandstorm: each archive gate checks
its own exact payload, and both gates together check every authored payload.
Neither sync invokes a map packager. Future mission packagers collect the
new transport's model/skin dependencies without changing their map selection
rules. Continue to avoid old Sandstorm packaging defaults when preserving the
newer edited loose map.

Original recordings are retained in `sources/player-sounds.zip`. Soldier sound
conversion has an independent hash manifest and verifier. The support-sound
manifest identifies synthesized placeholders separately from those recordings.
The six supplied ElevenLabs soldier clips and reproducible mono conversions are
recorded in `enemy-sounds-manifest.json`; `import_enemy_sounds.py --verify` checks
them during both Make and CMake asset builds. See `SOLDIER-SOUNDS.md`.
Eight additional alert takes, their MP3 exports and decoded WAV sources are
recorded in `soldier-callouts-manifest.json`; `import_soldier_callouts.py --verify`
checks them during both build systems without needing an MP3 decoder.

## Distant pickup models

Five common pickups have additive `lod1.md2` siblings. All five are now
byte-identical to their authored close-up models, retaining the same shapes
and markings at a distance. Current budgets are:

| Pickup | Close triangles | Distant triangles |
| --- | ---: | ---: |
| Bullet ammo | 116 | 116 |
| Shell ammo | 116 | 116 |
| Grenade ammo | 144 | 144 |
| Armor shard | 76 | 76 |
| Small health | 124 | 124 |

`r_pickup_lod 1` enables these models by default in GL1/GLES1, GL3/GLES3 and the
software renderer. Each camera selects independently: the pickup must be at
least 256 units away and its canonical bounding sphere must project to no more
than 12 pixels in diameter. Larger displays and zoom retain the close model
until it is sufficiently small. Animated frames, renderer-origin interpolation
and special rendering effects keep the original mesh. Missing LOD files also
fall back to the original.
`r_pickup_lod 0` disables substitution for comparisons.

The configuration and output hashes are in `pickup-lods.json` and
`pickup-lods-manifest.json`. The three ammo siblings, injector and wrist guard
come from `build_ammo.py`, `build_health.py` and `build_armor.py`, including
identical markings and quantization. After intentional pickup reauthoring,
`--refresh-authored` adopts only independently verified owner hash pins and
metadata. The full asset builder performs that refresh after generating all
three owners. The original source archives remain hash-pinned; no active QEM
LOD recipe remains, so full LOD generation no longer needs PyMeshLab.
Generation and checks:

```sh
python3 tools/assets/build_ammo.py
python3 tools/assets/build_health.py
python3 tools/assets/build_armor.py
python3 -S tools/assets/build_pickup_lods.py --refresh-authored
python3 -S tools/assets/build_pickup_lods.py --verify
# Optional combined regeneration/review uses NumPy and Pillow:
.venv/bin/python tools/assets/build_pickup_lods.py --review
sh tests/renderers/run_pickup_lod_tests.sh
python3 tools/performance/capture_pickup_lod.py
```

Normal Make/CMake asset builds verify the checked-in LODs before packaging;
they do not require conversion dependencies. The runtime capture checks mixed
near/far cameras, expected triangle counts, renderer restart, map reload,
toggle restoration and absent-LOD fallback. Host captures verify behavior and
appearance; Pi performance must be measured on the device.

## Player colors and enemy variants

`build_color_variants.py` generates separate PNG skins for red enemies, their
held weapons and debris, plus player bodies, every first-person weapon, linked
third-person weapon and ADS overlay in each selectable soldier color. It
discovers colors from `players/soldier/<color>.png` skins with matching selection icons; missing
or unsupported held-weapon variants fall back to green at runtime. Per-entity
skin overrides keep each player's weapon color independent and leave unheld
pickups and existing player debris unchanged.

The [Blind Bags generator](../blind_bags/README.md) bakes unlockable finishes
on these same UVs. The main overlay includes the checked-in `*_bagNN.png`
atlases and `pics/bags/` artwork. Rebuild those with
`python3 tools/blind_bags/build.py` after changing the underlying textures or
UVs. The shared renderer composes mixed hands and weapons when loading a
view model, so the pack needs one atlas per finish per weapon.
The same bake covers the helicopter and cockpit, jeep, parachute,
mounted M60, grapple and rope, grenades, firecrackers, mines, launcher
projectiles and zombie appendages. The [soldier accessories](sources/soldier-style/README.md)
have editable Sculta sources and separate rifle and pistol animations. Keep the
weapon order in `tools/blind_bags/armory.py` aligned with the saved
indices in `src/common/header/blind_bags.h` when adding new models.

Player body atlases use `players/soldier/colors/body_<color>.png`, shared by the
unchanged `tris.md2` and `tris_pistol.md2` models. They apply the weapon pigment
hue/saturation and brightness curve to the original green body atlas, retaining
its shading and texture detail. This also normalizes the brighter original
pink, skin and white bodies to their held weapons; gray and white remain
achromatic. The body mask includes deep plastic shadows and preserves neutral
details and alpha. Canonical skin images, menu icons and player debris remain
unchanged. Missing generated body art retains the selected canonical body;
normal missing-skin handling still chooses green.

Generated model skins use `<model-directory>/colors/<model-stem>_<color>.png`;
additional enemy skin indices use `_<color>_<index>.png`. ADS art uses
`pics/colors/ads_<weapon>_<color>.png`. Taller soldier models share the canonical
soldier color paths. `color-variants-manifest.json` records source/model hashes,
palette values, material-mask rules and hashes, output dimensions and hashes,
and coverage of enemy models in the bundled operation archives. Enemy plastic
uses the same saturated red pigment on bodies, parts and held weapons while
retaining the source brightness and shading. Material masks preserve alpha and
contrasting eyes, glass, optics, metal and dark mechanical details. Original
model and texture inputs remain unchanged.

`build_soldier_height.py` reads `soldier-height.json` (currently scale `1.2`, a
20% increase, anchored at foot Z `-24`) and writes six enemy body/held-weapon MD2s
under `models/monsters/soldier/tall/`. Only each frame's scale and translation
change; packed vertices, normals, skins, UVs, triangles and frame names remain
exact. `soldier-height-manifest.json` pins the inputs/outputs and generated
`src/common/header/soldier_dimensions.h` keeps gameplay dimensions aligned.
Make and CMake regenerate height models before color variants and packaging.

Rebuild and verify these derived assets with Python and Pillow:

```sh
python3 tools/assets/build_soldier_height.py
python3 tools/assets/build_color_variants.py
python3 tools/assets/build_soldier_height.py --verify
python3 tools/assets/build_color_variants.py --verify --review
python3 tests/assets/test_soldier_height.py
python3 tests/assets/test_color_variants.py
```

Color verification checks hashes, dimensions, alpha and exact preservation of
pixels outside each plastic mask. Review sheets are written to
`build/color-variants/red-material-review.png` and `player-body-review.png`.
The manifest also pins both body model layouts and their shared generated
atlases. Body recipes have a separate cache key, so body changes retain identical
weapon/enemy/ADS bytes. Unchanged source/palette/recipe inputs reuse identical
generated PNG bytes; run the overlay verifier above after packaging to check
that every variant ships.

## Maps, palette and branding

Editable `.map`, `.blend`, PSD and material source images remain in this source
release. The separate private pre-cleanup backup also preserves editor backups
and removed diagnostic files. Runtime downloads do not need editable sources.

All map material generators use `tools/maps/platoon_palette.py`, which imports
the original palette defined in `build_bootstrap.py`. Indexed WALs were migrated
from their truecolor companions while retaining headers, flags, animation links,
BSP geometry and truecolor image bytes. Verify or update indexed outputs with:

```sh
.venv/bin/python tools/maps/reindex_materials.py
# After changing the authored truecolor textures:
.venv/bin/python tools/maps/reindex_materials.py --write
```

`tools/maps/material-palette-manifest.json` records 195 loose/archive WAL
representations across the source textures and seven mission packages.
`build_branding.py --verify` checks the original SDL, PNG and Windows icons.
The macOS workflow packages source-built binaries rather than an old app bundle.

## Public-source and runtime verification

```sh
python3 tools/assets/audit_public_source.py --history --strict
python3 tools/assets/audit_standalone.py --strict --output /tmp/platoon-runtime-audit.json
python3 tools/assets/smoke_standalone.py --renderer gl3 --renderer gl1 --renderer soft
```

The public-source guard checks tracked files, archive members and all Git blobs,
including unreachable objects, for known removed media, prohibited paths and
private backups. It does not independently establish ownership. Retain the GPL
and component notices; the source release relies on the recorded owner declaration.

See [the cleanup record](STANDALONE.md) for backups, test results and remaining
presentation/platform limitations. Historical offline model comparisons are
retained because they show project artwork; stock-map/runtime screenshots were
removed from the public source.

## Ant and spider audio

See [insect sound sources and rebuild checks](INSECT-SOUNDS.md). The eighteen
approved effects are reproduced and checked by `import_insect_sounds.py`;
both build systems verify them before packaging. Spider sight remains silent.

## Optional Pi actor models

The Pi profile uses a separate model-only overlay for remaining legacy actor
and view models. Authored weapon replacements come from the main package.
Rebuild the accepted Pi topology with the pinned asset virtual environment:

```sh
.venv/bin/python tools/assets/build_pi_actor_models.py
.venv/bin/python tools/assets/build_pi_actor_models.py --verify
```

The output is `build/assets/pi-actor-models.pkz`; install it explicitly in the
Pi package's `baseq2/`. It is deliberately outside the normal asset build.
The current pack replaces only four body models. All twenty-six weapon entries
from the original recipe are omitted; the main package supplies the ten authored
guns, including hands and model ADS.
Rebuild the Pi pack after integrating replacements; an older installed PKZ can
override the main PK3.
Player bodies use 1,012/994 triangles instead of
1,766/1,768; normal and taller soldier bodies use 1,028 instead of 1,784.
The M16 uses 340 triangles when carried and 956 in first person, including
hands. The authored sniper rifle also comes from the main package, including
its held model, which the legacy Pi recipe did not cover.
Yamagi loads PKZ archives after PK3 archives, placing them earlier in the search
path. A `zz` prefix alone does not guarantee precedence among this engine's
unsorted PK3 files. Remove the PKZ to restore the original models.

`pi-actor-models.json` records the reviewed topology, original vertex indices,
UVs, and exact source/output hashes. Animated models retain every original
frame, name, skin reference, quantization lattice and surviving packed vertex
and normal byte. The builder replays the accepted topology on the original
frames and requires byte-exact reproduction. It does not rerun an unconstrained
decimator. The embedded manifest records triangle counts and quality evidence.

The original recipe's first-person cleanup retained vertex/frame/skin/ST
bytes and surviving triangle order. Its historical `pi-firstperson-proof.json`
certificate covers default zero `gun_x/y/z` with `r_cull 1`, normal recoil,
bob, lowering, mirrored hands and FOV changes within a 29-unit bound. Those
legacy gun entries are now omitted in favor of the authored main-package
models and their dedicated validation. The animated hand grenade remains
outside the overlay. No texture, renderer, game logic, level or map source is
in the pack.
