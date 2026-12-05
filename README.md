# Plastic Platoon

Plastic Platoon is a toy-soldier total conversion built on Yamagi Quake II.
The source includes the client, game module, custom soldiers and weapons,
driveable tanks and jeeps, an attack helicopter, a giant ant and spider,
sandbox maps, missions, and test ranges.

The game uses original Plastic Platoon assets and needs no Quake II PAKs.
The public source includes editable artwork, explicit source archives and build
tools; asset conversion does not require old Git commits or home-directory data.
See [the cleanup and verification record](tools/assets/STANDALONE.md) and
[history and upstream credits](HISTORY.md).

## Build and play

On a Linux development machine with a C compiler, Make, Python 3 with Pillow, SDL2 headers,
OpenAL headers (the sound code includes `<AL/al.h>`) and the renderer dependencies installed —
on Debian or Ubuntu, the packages the Linux CI job installs:

```sh
sudo apt install build-essential python3 python3-pil libsdl2-dev libopenal-dev \
    libgl1-mesa-dev libcurl4-openssl-dev
make -j4 all
./release/play-pc.sh
```

The PC launcher opens the main menu in borderless fullscreen at your desktop
resolution. Use `./release/play-portable.sh` to launch with your saved display
settings. Choose **New game / saves → Medium** and approach the war table in
the Operation Sandstorm briefing room. After the General finishes, walk through
the Deploy door to enter Level 1, `pp_garden_infiltration`.
The game uses only its own data
directory and keeps settings and saves in `release/baseq2`. Copy the entire `release` folder
to another compatible machine. No numbered Quake II PAKs are release inputs.
Packaging creates original palette, font, menus, HUD, player icons and support
sounds, and includes all `baseq2/operation-*.pk3` mission packs. The generated
interface and support sounds are provisional artwork.

The demo ends after Swing Extraction and the Quartermaster. Its eight-second
end card uses `baseq2/pics/demo_complete.png`. Replace that PNG and rebuild the
asset pack to change the image.

To build the Linux x86-64 demo archive and its matching source archive from
a Git checkout, run `python3 tools/assets/package_linux_demo.py --version 0.1`.
The archives go in `build/demo/`. Add `--include path/to/file` for each new
source file that has yet to be tracked by Git.

Use WASD, mouse look, left mouse to fire, right mouse to aim, Space to jump,
and tilde for the console. You start with a knife alongside the pistol. Cycle
weapons or enter `use Knife` in the console to equip it, then use the attack
button to slash. Use the console to launch a test mission.

| Console command | Mission |
| --- | --- |
| `exec bedroom_solo.cfg` | Operation Nightlight / Bedroom |
| `exec endline_solo.cfg` | Operation End of the Line / Toy railway |
| `exec sandstorm_briefing_solo.cfg` | Operation Sandstorm / [Briefing and deployment](maps/README-sandstorm.md) |
| `exec sandkeep_solo.cfg` | Sandkeep |
| `exec sandwatch_solo.cfg` | Sandwatch |
| `map pp_garden` | Garden |
| `exec garden_infiltration_solo.cfg` | Operation Garden Ghost |
| `exec quartermaster_test.cfg` | Quartermaster test range |
| `map pp_loose_thread` | [Operation Loose Thread / Sewing box](maps/README-loose-thread.md) |
| `map pp_attic` | [Attic / The Rooms Remember](maps/attic-level-design.md) |
| `exec smg_test.cfg` | SMG and Thunderhead test range |
| `exec heavy_test.cfg` | Heavy machine gunner range |
| `exec rocket_test.cfg` | Rocket soldier range |
| `exec tank_test.cfg` | [Drivable tank and jeep battle range](maps/README-tank-test.md) |
| `exec helicopter_test.cfg` | [Flyable helicopter range](maps/README-helicopter-test.md) |
| `exec ant_test.cfg` | Giant ant range |
| `exec spider_test.cfg` | Giant spider range |
| `exec ladder_test.cfg` | [Ladder range](maps/README-ladder-test.md) |

The Bedroom, Sandstorm briefing, Sandkeep and Sandwatch missions also have `_coop.cfg` launch
configs. See each mission's guide under `maps/` for details. Weapons and muzzle
flashes use [the versioned tuning profile](baseq2/tuning/README.md).

Run `./release/quake2 +exec tank_test.cfg` to find the jeep parked beside
the tank. Press **E** or gamepad **X** to get in or out. Use
**W/S** to accelerate or reverse, **A/D** to steer, and **Space** for the
handbrake. On a gamepad, use the movement stick and the jump button. The jeep
takes on your player color, and the HUD shows its hull health while driving.
If the jeep explodes, the driver dies.

In the helicopter range, take the right exit from the supply bunker to reach
the parked gunship. Press **E** or gamepad **X** to board. It takes on your
player color. Use movement to fly, look to turn and aim, jump to climb, and
crouch to descend. Fire shoots the twin machine guns and Aim launches rockets.
Land in an open spot and press **E** or **X** to get out.

Garden and its mission variant ship as separate operation packs. Garden Ghost
also has `garden_infiltration_coop.cfg`; see [the Garden mission guide](maps/README-garden-infiltration.md)
for editing, rebuilding and verification.

The N64 GoldenEye **Temple** multiplayer recreation is available as `map pp_temple`
or `exec temple_dm.cfg`, and in the split-screen map selector. It follows the
original room coordinates with existing Plastic Platoon materials; see
[the Temple guide](maps/README-temple.md) for scale, reference credits and rebuilds.

**Operation Switchyard** is an original toy-depot deathmatch arena with three
walking elevations and open loading floors for custom blocks and cover.
Use `map pp_switchyard` or `exec switchyard_dm.cfg`; see
[the Switchyard guide](maps/README-switchyard.md) for layout, editing and checks.

**Tile Tide** is an oversized bathroom deathmatch arena with a walk-in tub and
open space below the high fixtures for future toy stairs. Pick `pp_tile_tide`
in the multiplayer map selector or run `exec tile_tide_dm.cfg`.
See [the Tile Tide guide](maps/README-tile-tide.md) for routes and source.

End of the Line also has `endline_easy.cfg`, `endline_hard.cfg`, and
`endline_coop.cfg`. Its shared objectives, double-barrel introduction, alternate
routes and original railway assets are described in [the mission guide](maps/README-endline.md).

## Deathmatch Sprues

Earn 5 Sprues for your first frag in a life, 6 for the second, 7 for the
third, and so on. Death resets the streak. Ending someone else's streak also
pays a bounty of 2 Sprues per kill in it (`sv_streak_bounty`). Switchyard and Tile Tide have
loose Sprues worth 1 and packs worth 20. Pickups pay the collector and
respawn after 30 seconds for loose Sprues or 60 seconds for packs.

The awards screen pays 50 Sprues for Most Frags. Most Deaths, Most Ammo,
Most Healthy, Longest Streak, and Most Sprues Found each pay 25. Tied
players each earn the full payout. Categories with zero activity are skipped.
Most Ammo counts rounds added by arena pickups, including ammo bundled with
weapons. Most Healthy counts health actually gained from pickups.

After the awards, spend your balance on the five Quartermaster upgrade tracks,
one tier per track each round. Upgrades take effect on your next spawn, and
both tiers and unspent Sprues carry through rounds on the same connection. Disconnecting or starting a new
server resets your progress. The next round starts when everyone is ready or
when the 45-second shop timer expires.

You respawn at a random spawn point that no opponent can see, or the farthest
one when they all can (`sv_spawn_safe 0` restores the plain rules). For 1.5
seconds after spawning, other players' fire does no damage and you shimmer
white; firing ends it early (`sv_spawn_protect`, in seconds, 0 turns it off).

## Mission event log

Campaign and co-op games append one line per event to `mission-events.log`
in the directory the game writes its config and saves to (the path after
"Using ... for writing" in the console; `~/.yq2/baseq2` on Linux,
`Documents\YamagiQ2\baseq2` on Windows, `baseq2` next to the executable with
`-portable`): level start and end (with kills and secrets), deaths with
position and cause, downs, revives, squad retries and checkpoints. Nothing
appears on screen. `sv_mission_log 0` turns it off.

## Mission Complete Quartermaster

Campaign kills and secrets award Sprues. In co-op, every connected squad
member earns the full reward and spends from their own wallet. Sprues and
upgrades carry forward with the campaign save. The amber model-kit frame
in the HUD shows your balance and matches the Sprues pickups.

At the Quartermaster, use Up/Down or forward/back to select a row. Use A/D,
Left/Right, or Jump to cycle tabs. Keys 1, 2, and 3 open **Upgrades**,
**Resupply**, and **Weapons** respectively. Press your fire binding to
purchase or confirm **Ready**. In co-op, every player must select **Ready**.

Each upgrade has four tiers. Resupply offers ammo for your current weapons,
hand grenades, and proximity mines. Each Demolition Pouch tier adds two slots
to the capacity of each throwable. Prices scale with the amount you can carry.

Weapons lists pickups placed in the completed mission that are missing from your
inventory. Offers cost 175–250 Sprues and include a starter ammo bundle, up to
your ammo cap. Each player shops from their own balance and inventory.

Map authors can place an `item_sprues` pickup with a `count` value to award the
squad that many Sprues. The default is 20.

Place `ammo_prox_mines` for a proximity mine pickup. It gives two mines by
default. Set `count` to override the bundle. Mines stick to the surface they
hit and arm after half a second. The detector turns red when armed and
triggers on nearby enemies within line of sight. Use **H** and **G** on
keyboard to cycle and throw, or **Modifier + Select** and
**Select** on Game Bird. A standard gamepad uses **R3** to cycle and **RB**
to throw.

Run `exec quartermaster_test.cfg` for a fresh solo run or
`exec quartermaster_test_coop.cfg` to host network co-op. For split-screen,
choose cooperative rules and `pp_quartermaster_test`. The staging area has
1,200 Sprues, including three 300-Sprue pickups straight ahead. The blue
opening leads to an optional fight with three soldiers. Walk through the green
**Backyard Exit** on the right whenever you're ready to shop. **Ready** takes
you to Garden Infiltration, where you can check your purchases.

Rebuild the editable test map and its operation pack with
`python3 tools/maps/build_quartermaster_test.py`.

## Local split-screen

Open **Multiplayer**, choose **split-screen** and 2–4 players, then select
**set up split-screen**. Choose the map/rules and **next: controllers**.
With enough connected gamepads, every player gets a gamepad automatically;
otherwise player 1 uses keyboard/mouse and the remaining pads fill later slots.

Each player confirms **Ready** with their own controller (A, or B when using
the reversed confirm setting). Player 1 presses **Start** to launch once
everyone is ready. Cancel clears readiness; player 1 can cancel again to
return to match settings. On keyboard, **Tab** selects a player to edit,
arrows change selections, **F10** starts and **Esc** cancels. An unassigned
pad can press confirm to join. Disconnecting a pad clears its readiness;
reconnect and confirm again before starting.

Each player can open **Options** in their lobby card to set their name, color,
look speed, Y-axis inversion, and gamepad button mappings, or save and load a
profile. During a match, press **Start** on your controller or **Esc** on your
assigned keyboard, then choose **Options** in your viewport. Players can edit
settings simultaneously while anyone outside a menu keeps playing. Player 1
can also save a co-op campaign or hold confirm on **Exit Match**.

Profiles inherit shared defaults from **gamepad settings** in Multiplayer.
Missing default bindings are installed once when upgrading an older
configuration. Existing custom bindings and subsequent unbinds are preserved.

## Verify a standalone build

```sh
make -j4 assets
python3 tools/assets/build_overlay.py --verify
python3 tests/assets/test_bootstrap.py
python3 tests/assets/test_support_models.py
python3 tests/assets/test_overlay.py
python3 tests/assets/test_portable_assets.py
python3 tests/assets/test_standalone_audit.py
python3 tests/assets/test_public_source_audit.py
python3 tools/assets/audit_public_source.py --history --strict
python3 tools/assets/audit_standalone.py --strict --output /tmp/platoon-audit.json
python3 tools/assets/smoke_standalone.py --help
```

The static auditor reports file dependencies and provenance gaps. Passing it
is not an authorship or licensing certification. The smoke tool runs isolated
map loads and captures actual rendered frames without home-directory assets.

## Source and credits

Engine/game code retains its GPL version 2 or later notices; see [LICENSE](LICENSE)
and individual source headers. Newly generated bootstrap/support assets use
GPL-2.0-or-later. Original project artwork and recordings use the same GPL-2.0-or-later terms;
see [the asset license and owner declaration](ASSET-LICENSE.md). Legacy stock
fallbacks and old history are excluded from the public repository.

Yamagi Quake II builds on Icculus Quake II and id Software's GPL source release.
See [the preserved upstream README](packaging/UPSTREAM-README.md),
[asset rebuilding notes](tools/assets/README.md).
