# Plastic Platoon

## Download the demo

Play through barracks training and three campaign missions, or try Sandbox, Tile Tide and Toy Room in multiplayer. No Quake II installation is required.

| Platform | Demo 0.1 download | After extracting the whole archive |
| --- | --- | --- |
| Windows x64 | [Download ZIP](https://github.com/suntank/plasticPlatoon/releases/download/demo-0.1/plastic-platoon-demo-0.1-windows-x86_64.zip) | Open `play-pc.bat`. |
| Linux x64 | [Download tar.gz](https://github.com/suntank/plasticPlatoon/releases/download/demo-0.1/plastic-platoon-demo-0.1-linux-x86_64.tar.gz) | Run `./play-pc.sh`. Requires glibc 2.38+ and SDL2. |
| Mac with Apple Silicon, macOS 26+ | [Download tar.gz](https://github.com/suntank/plasticPlatoon/releases/download/demo-0.1/plastic-platoon-demo-0.1-macos-arm64.tar.gz) | Run `./play-pc.sh` in Terminal. The build is not notarized. |

[Setup and known issues](https://github.com/suntank/plasticPlatoon/releases/tag/demo-0.1) · [SHA-256 checksums](https://github.com/suntank/plasticPlatoon/releases/download/demo-0.1/SHA256SUMS) · [Demo source code](https://github.com/suntank/plasticPlatoon/releases/download/demo-0.1/plastic-platoon-demo-0.1-source.tar.gz) · [All releases](https://github.com/suntank/plasticPlatoon/releases)

## About Plastic Platoon

Plastic Platoon is a toy-soldier total conversion built on Yamagi Quake II.
The source includes the client, game module, custom soldiers and weapons,
driveable tanks and jeeps, an attack helicopter, a giant ant and spider,
sandbox maps, missions, and test ranges.

The game uses original Plastic Platoon assets and needs no Quake II PAKs.
The public source includes editable artwork, explicit source archives and build
tools; asset conversion does not require old Git commits or home-directory data.
See [the cleanup and verification record](tools/assets/STANDALONE.md) and
[history and upstream credits](HISTORY.md).

## Experimental Meta Quest 2 build

The [Quest build guide](android/README.md) covers the standalone Android APK,
Touch controls and joining a PC server. The VR client supports one local
player. The desktop build retains split-screen.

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
settings. **PLAY** joins a game on your network or the server you were on last.
When there is none it offers the campaign, or a match against five bots.
Choose **Campaign → New game** to start in the
[Green Army barracks](maps/README-sandstorm.md#green-army-base). Leave the
barracks, turn right and approach the map table to hear the General. When
he finishes, walk through the Deploy door to enter Garden Infiltration.
You can also shop at a footlocker or turn left to train. Earn gold with
the Knife, Pistol or Shotgun on any difficulty to unlock the next three
[training bays](maps/README-sandstorm.md#training-wing).
The game uses only its own data
directory and keeps settings and saves in `release/baseq2`. Copy the entire `release` folder
to another compatible machine. No numbered Quake II PAKs are release inputs.
Packaging creates original palette, font, menus, HUD, player icons and support
sounds, and includes all `baseq2/operation-*.pk3` mission packs. The generated
interface and support sounds are provisional artwork.

After the third mission, Swing Extraction, the squad returns to the barracks.
Shop or train as long as you like. Walk through Deploy to finish the demo.
The eight-second end card uses `baseq2/pics/demo_complete.png`. Replace that
PNG and rebuild the asset pack to change the image.

To build the Linux x86-64 demo archive and its matching source archive from
a Git checkout, run `python3 tools/assets/package_linux_demo.py --version 0.1`.
The archives go in `build/demo/`. Add `--include path/to/file` for each new
source file that has yet to be tracked by Git.

Use WASD, mouse look, left mouse to fire, right mouse to aim, Space to jump,
and tilde for the console. You start with a knife alongside the pistol. Cycle
weapons or enter `use Knife` in the console to equip it, then use the attack
button to slash. With VR controller aim, swing the hand holding the knife
to attack. The usual recovery time applies.

Press **F12** to save a numbered PNG. The console shows the full path.
The portable build defaults to `release/baseq2/scrnshot`. To change it,
open the console with **~** and enter `set screenshot_dir "~/Pictures/Plastic Platoon"`.
The game creates missing folders on capture and saves your choice on exit.
You can also use an absolute path or a folder relative to `baseq2`.
Enter `set screenshot_dir "scrnshot"` to restore the default.

### Host a split-screen match with LAN guests

1. On the host, open **Multiplayer**, choose **split-screen** and leave
   **allow LAN** set to **yes**. Choose **no** for offline play.
2. Choose **set up split-screen**. Have two to four local players join and
   ready up. The lobby shows the remaining LAN seats for a new match.
   Player 1 starts the match.
3. On the same trusted network, each Quest or desktop guest chooses
   **Multiplayer → local → find LAN servers** and selects the host.
   If discovery fails, enter the host's LAN address with **Join by IP**
   on Quest or use `connect <host-ip>` in the desktop console.
   The default port is UDP 27910.

Each local player, LAN guest and bot takes one seat. Split-screen LAN
deathmatch starts with eight seats on PC and can use a higher `maxclients`
setting. A Game Bird host allows eight total, so four local players and
one bot leave room for three guests. Campaign co-op supports four players
total and reserves returning players' seats in saves. Split-screen players
must host on their own machine. Each joining device brings one player.

### In-game playtest chat (desktop debug builds)

Sign in to the Codex or Claude Code CLI, then run from the repository root.

```sh
make -j4 DEBUG=1 all
python3 tools/playtest.py
```

The launcher defaults to Codex. Use `python3 tools/playtest.py --agent claude`
for Claude Code. To continue a specific conversation, add `--session UUID`
with its session ID. Leave that session idle while the game uses it. Otherwise
the first send starts a new conversation and later sends continue it. Pass
game arguments after `--`, for example `python3 tools/playtest.py -- +map pp_ant_test`.

* Press **F7** in a game or menu to capture the screen before the panel opens.
  Local single-player pauses while you type. Multiplayer keeps running.
* Type a note or paste with **Ctrl+V**. Drag on the preview to mark an area.
  Right-click to clear the box. **Esc** discards the current draft.
* **Enter** sends the note, PNG and frame details (map, camera, time and
  renderer) to the selected agent, which can edit this checkout. Review
  the frame for sensitive information before sending.
* **Tab** queues a note locally. Send up to four together with **Enter**.
  An empty draft sends only the queued notes. Quitting leaves unsent notes local.
* Keep playing while the agent works. Press **F7** to see the latest reply
  and use **Up/Down** to scroll. Review the diff and rebuild to try code changes.

The terminal shows the full reply and the run folder under `build/playtest/`.
It contains saved frames, notes, short replies and `session.txt` after a
successful turn. These files are ignored by Git and removed by `make clean`.
The shortcut is inactive without the launcher and absent from release builds.
**F1** still opens Help and **F12** still saves an ordinary screenshot.

### Test missions

Use the console to launch a test mission.

| Console command | Mission |
| --- | --- |
| `exec bedroom_solo.cfg` | Operation Nightlight / Bedroom |
| `exec endline_solo.cfg` | Operation End of the Line / Toy railway |
| `exec sandstorm_briefing_solo.cfg` | Operation Sandstorm / [Green Army base and deployment](maps/README-sandstorm.md) |
| `exec sandkeep_solo.cfg` | Sandkeep |
| `exec sandwatch_solo.cfg` | Sandwatch |
| `map pp_garden` | Garden |
| `exec garden_infiltration_solo.cfg` | Operation Garden Ghost |
| `exec quartermaster_test.cfg` | Quartermaster test range |
| `map pp_loose_thread` | [Operation Loose Thread / Sewing box](maps/README-loose-thread.md) |
| `map pp_attic` | [Attic / The Rooms Remember](maps/attic-level-design.md) |
| `map pp_kitchen` | [Kitchen / Editable room](maps/README-kitchen.md) |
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

In the tank, aim with the mouse or right stick. **Fire** (Mouse 1 or right
trigger) fires the cannon. Hold **Aim** (Mouse 2 or left trigger) to fire the
machine gun. The sight follows the cannon even with the normal crosshair off.
The gold arrow shows which way the hull will drive, even when the turret
faces elsewhere. Release forward or reverse to brake, then steer to pivot
in place. The two bars show cannon reload progress and machine-gun heat.
A cold machine gun can fire 50 shots continuously before it overheats.
Your controls appear for six seconds the first time you board each round.

In the helicopter range, take the right exit from the supply bunker to reach
the parked gunship. Press **E** or gamepad **X** to board. It takes on your
player color. You fly from the cockpit on every platform. Look down between
the speed and climb gauges to see the ground directly below. Use movement
to fly, look to turn and aim, jump to climb, and
crouch to descend. Fire shoots the twin machine guns and Aim launches rockets.
Land in an open spot and press **E** or **X** to get out.

In every mode, tanks and helicopters have **30 seconds of fuel**.
The HUD shows **Remaining Fuel** separately from hull health. Fuel drains
while the seat is occupied, even when stationary. Getting out pauses fuel
use. The next driver or pilot inherits the balance. At zero the vehicle explodes
and launches its occupant clear, protecting them from the first landing.
Enemy fire can still destroy the vehicle early and kill a tank driver.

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

**Tile Tide** is an oversized bathroom deathmatch arena with a walk-in tub,
elevated routes, and indoor mortar fire. Pick **Tile Tide** in the Deathmatch
level selector or run `exec tile_tide_dm.cfg`.
See [the Tile Tide guide](maps/README-tile-tide.md) for routes and source.

For a local loadout test on Linux, run `./test_loadout.sh` from the repo root.
It starts Tile Tide with eight bots and no time or frag limit. You spawn with
all ten perks active, all five upgrades at Tier V, and Resupply ready.
Press **F11** to list ultimates, **F1–F10** to select and fully charge one,
and **Q** to activate it. Selecting again cancels a timed effect and refills
the meter. Your selection recharges on respawn. The test bindings and unlocks
last only for this session.

**Toy Room** takes place in Pine Loop Playroom. Ride the wooden train
around the road rug, jump off with its momentum or take cover in the
dollhouse. Select **Toy Room** in Deathmatch or run `exec toy_room_dm.cfg`.
See the [playroom guide](maps/README-playroom.md) for editing and build instructions.
Map authors can reuse the [deathmatch item placement guide](maps/deathmatch-item-placement.md)
when planning pickups and spawns for another arena.

End of the Line also has `endline_easy.cfg`, `endline_hard.cfg`, and
`endline_coop.cfg`. Its shared objectives, double-barrel introduction, alternate
routes and original railway assets are described in [the mission guide](maps/README-endline.md).

## Custom deathmatch rules

From **Multiplayer → Configure session** or **Set up split-screen**, choose
deathmatch or team deathmatch and open **Custom rules**. Load a preset,
change the starting gear, pickups or Quartermaster, then **Save and use**.
Try **snipers** for one weapon, **hooked** for Grappling Hook and Sprue Spree,
or **air** for a charged Helicopter ultimate on every spawn.

The [hosting guide](doc/rulesets/README.md) covers controls, hand-written JSON,
shared progress, retention and dedicated servers. The prices and limits below
describe the **standard** ruleset.

## Deathmatch Sprues

Earn 5 Sprues for your first frag in a life, 6 for the second, 7 for the
third, and so on. Death resets the streak. Ending someone else's streak also
pays a bounty of 2 Sprues per kill in it (`sv_streak_bounty`). Switchyard and Tile Tide have
loose Sprues worth 1 and packs worth 20. Pickups pay the collector and
respawn after 30 seconds for loose Sprues or 60 seconds for packs.

The awards screen pays 50 Sprues for Most Kills. Most Deaths, Most Ammo,
Most Healthy, Longest Streak, and Most Sprues Found each pay 25. Tied
players each earn the full payout. Categories with zero activity are skipped.
Most Ammo counts rounds added by arena pickups, including ammo bundled with
weapons. Most Healthy counts health actually gained from pickups.

In every competitive mode with shopping enabled, press **Enter** or choose
**Quartermaster** from the match menu (**Esc** or controller **Start**).
The match keeps running while you shop. Gear changes apply at your next
spawn. In Survival you can also shop while waiting for the next round.

On a manual respawn screen, press **Fire** to respawn or **Enter**
(controller **Start**) to shop. Select **Respawn** or press **Start** to
return with your new loadout. **Esc** or the controller's east button
returns to the scoreboard. Forced respawns skip the death-screen shop.

The Quartermaster also opens after awards. Ready up to see everyone's scores
and ready status. Press Fire to return to the shop. The next match starts
three seconds after everyone is ready or when the 45-second timer expires.

Use **A/D** or the controller shoulders to switch tabs. Number keys jump to
visible tabs in order. Move up or down to choose a row and
press Enter, Fire or the controller's south button to select.

1. **Perks** opens first. Equip up to two and select an equipped perk to free its slot.
2. **Ultimates** lets you equip one. Selecting a different ultimate replaces it.
3. **Upgrades** lets you buy one tier per track each round, including visits while dead.
4. **Bags** opens the blind bag counter on servers with saved collections.
   In Zombies it follows the mutation and zombie ultimate tabs.

Each perk and ultimate costs Sprues once and equips on purchase. You can
change your selections for free on any visit. Standard servers keep your
upgrades, purchases, preferred selections, unspent Sprues and statistics
across disconnects and restarts. Use `mystats` in the console for your totals.
Hosts can turn saving off, set an inactivity limit or share a progression
group with other servers on the same machine.

### Collection and Blind Bags

During a match, press **Esc** or controller **Start** and choose **Collection**.
Each split-screen player has their own collection. The match keeps running
while you browse. Use the arrows or D-pad and press **Enter** or **A** to
equip a skin immediately. Select it again to restore the original in just
that slot. Press **Esc** or **B** on the controller to return to play.

* **C** or controller **X** switches between the skin grid and **All Unlocks**.
  Question marks hide missing rewards. Checkmarks show equipped items. The
  standard wall tracks 173 items, including 112 skins. Disabled offers
  on custom servers don't count toward 100%.
* **G** or the **left trigger** opens the **Armory**. Set the default on
  the Weapon row, then pick individual finishes for 16 weapons and tools.
  **Auto** follows the default and **Base** keeps that weapon's original look.
  Every weapon finish you own is available across the Armory.
* **B** on the keyboard or **Y** on a controller opens **Blind Bags**.
  Each bag costs 25 Sprues. Use **R** or **right stick click** to switch
  between Series 01 (64 skins) and Series 02 (48 skins). The first page
  covers Soldier, Weapon, Tank and Zombie. Move down past Zombie for
  Helicopter, Jeep, Parachute and Mounted M60.
  Five duplicate pellets let you craft a missing bag skin from either series.
* **V** or **left stick click** opens the **Style Locker**. Every four skins,
  up through 24, unlocks a new accessory or effect. You can toggle each
  one separately. Set `cl_stylefx 0` to hide all cosmetic effects locally.
* Finish Series 01 to earn **Holographic** and the **Collector** title.
  Complete the original wall (125 items under standard rules) to earn
  **Prestige** and **Marshal**. Equip the two bonus finishes in the last
  two columns of Series 02. Equip a title and its badge in the Style Locker.
* In free-for-all, the first bag each match also grants a one-use bonus
  on your next spawn. Other modes award cosmetics only. Team uniforms
  and vehicle colors take priority in team matches.

Standard servers save your collection and equipped skins with your wallet.
See [drop chances and controls](tools/blind_bags/README.md) for details.

### Deathmatch upgrades

In deathmatch and team deathmatch, each track costs 1,900 Sprues to finish.
All five tracks together cost 9,500 Sprues. The table shows the total effect
at each tier. Campaign and co-op keep their four tiers and separate prices.

| Upgrade | I (50) | II (100) | III (250) | IV (500) | V (1,000) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Reinforced Body, spawn and maximum HP | 105 | 115 | 130 | 150 | 175 |
| Reinforced Vest, spawn armor and extra armor capacity | 5 | 15 | 30 | 50 | 75 |
| Bandolier, ammo per arena pickup | +10% | +25% | +45% | +70% | +100% |
| Bandolier, ammo capacity | +10% | +25% | +50% | +100% | +150% |
| Bandolier, grenades and mines per type | 5 | 6 | 8 | 10 | 14 |
| Field Training, ultimate charge rate | +5% | +15% | +30% | +50% | +75% |
| Lucky Soldier, Sprues earned | +10% | +25% | +50% | +100% | +200% |

**Bandolier** rounds ammo capacity to the nearest whole round, with halves
rounded up. Grenades and proximity mines use the separate limits above.
The pickup bonus includes ammo bundled with arena weapons and excludes
dropped items. Fractions carry over by ammo type within a round.

**Field Training** boosts both passive charge and charge from frags. **Lucky Soldier**
boosts frag rewards, bounties, Sprue pickups, survival bonuses and match awards. Most Sprues Found
counts the original pickup value. Fractional bonuses add up throughout the round.

### Quartermaster prices

These are the default prices for the **Standard** ruleset, both during a
match and after awards. [Custom rulesets](doc/rulesets/README.md) can
override them. For 150 Sprues, you can fill both perk slots with Item
Magnet and Parachute and equip Resupply.

| Perk | Sprues | Ultimate | Sprues |
| --- | ---: | --- | ---: |
| Item Magnet | 50 | Resupply | 25 |
| Parachute | 75 | Shockwave | 50 |
| Salvage | 125 | Medic | 150 |
| Sticky Boots | 150 | Mounted | 200 |
| Strapped | 175 | Hard Shell | 200 |
| Sprue Spree | 200 | Ultraspeed | 300 |
| Grappling Hook | 250 | Power Surge | 500 |
| Crackshot | 300 | Battle Tank | 600 |
| Grenadier | 400 | Air Support | 750 |
| Dual Pistols | 500 | Helicopter | 1000 |

Bots spend their own Sprues at spawn and after match awards. They keep their
preferred perks and ultimate, then invest in upgrades. [Specialists](doc/060_multiplayer.md#bot-shopping)
choose gear by personality. Regular bots have stable preferences by player slot.

### Zombies

The highest individual score wins. Each enemy frag earns 1 point on
either side. Stay human until the round timer expires for **5 bonus
points and 25 Sprues**. Infecting everyone wins the round without a
group bonus.

Infected players start with claws, 125 health, 25% more running speed,
1.5× jump height and immunity to fall damage. Aim at a shelf, tap **Use**
and stay grounded for one second to launch the **Climbing Claw**.
Press **Enter** on either side to shop for both loadouts. Equip up to
**two mutations and one zombie ultimate** for your next infected spawn.
See the [Zombies guide](doc/zombies.md) for prices, controls and durations.

### Using perks and ultimates

Press Jump while falling to open the Parachute. Press Jump again to close it,
or look up to see the canopy.

With **Sticky Boots**, hold Jump and move straight into a wall to run up it,
or move alongside it with the wall on either side to run across a gap.
Both moves let you step over bumps and follow recesses up to 18 units deep.
You can turn from a climb into a sideways run. A straight climb gains about
210 units from contact, and a sideways run lasts about 1.2 seconds.
Release Jump while climbing to spring straight up. Keep moving forward to
land on the ledge, or turn toward the opposite wall before releasing Jump
to kick across the gap. Releasing Jump during a sideways run kicks you
away from the wall and keeps your sideways speed. Hold Jump again and move
into or along another wall for a fresh run. Steer away while
holding Jump to leave a wall without springing off. With the boots equipped,
you can fall twice as far before taking damage, even without a wall run.

Aim and tap Use to fire the **Grappling Hook**. You can move while the hook
flies up to 1,344 game units. It passes through players and pulls you in
when it catches on fixed scenery. Tap Use again to cancel the shot or let
go early. Only a catch starts the five-second cooldown.
On Game Bird, Use changes to Modifier + B while the hook is equipped so
you can still switch weapons.

**Grenadier** gives you at least two grenades on each spawn.

**Strapped** leaves a lit firecracker when you die. Watch the ember move
down the fuse during the 1.4-second countdown.

**Salvage** restores 15 armor for each enemy frag you
score while alive, up to your armor cap. It gives you a jacket if you have none.

At the base rate, the ultimate meter gains 1% every two seconds while alive.
An empty meter takes 3 minutes 20 seconds to fill from passive charge alone.
Enemy frags add 10% unless you're driving a tank or piloting a helicopter
when the frag registers. You still earn Sprues, build streaks and gain passive
charge in either vehicle. Charge survives death and resets each round.
When the bar flashes and the chime plays, press **Q**, **Y/Triangle**
or **L + R together on Game Bird**. You can rebind the `ultimate` command.

Medic heals 5 HP per second for you and nearby teammates in sight. Resupply
restores ammo for your weapons and one grenade every ten seconds. Ultraspeed
steadies your aim and lets you run and fire handheld guns 50% faster.
These effects last 30 seconds or until death. Mounted lasts 30 seconds even
if the caller dies. Press Use to operate it or let go. The camera pivots
with the gun on its tripod. The mounted M60 has unlimited ammo and the same
bloom as an aimed M60. The reticle arcs widen during sustained fire and
close when you pause. Stepping away lets the gun recover at the same rate.

Aim Air Support with the green marker. Bombs sweep left to right across
the marked area. Red rings warn of incoming bombs. With the Mortar Cannon
equipped the sight shows the mortar impact in gold. A red cross warns of
a blocked shot. Deploy vehicles
on clear ground and press Use to board. A blocked deployment keeps your
charge. Each caller can have one vehicle in play. An unclaimed deployment
despawns after 45 seconds. Once boarded, it has 30 seconds of fuel shared
across all rides.

Three ultimates are designed for short fights.

| Ultimate | Effect |
| --- | --- |
| Hard Shell | Take 40% less damage from enemies for 15 seconds. |
| Shockwave | Knock back enemies in sight. Damage falls from 200 within 32 map units to 85 at 112 units and 25 at the 224-unit edge, before armor and damage modifiers. |
| Power Surge | Deal 50% more damage to enemies for 15 seconds. |

### Respawning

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

## Combat feedback

Each player's own view shows what their shots did, next to the crosshair:

- **Bloom** appears as two arcs that move apart as spread builds and close
  as accuracy recovers. The center stays fixed. This works in single-player,
  split-screen and VR. Multiplayer servers need the updated game module
  to send bloom values. Older servers keep the original reticle.
- **Hit marks**: white ticks for a hit, amber when armor absorbed part of it,
  bigger red ticks for a kill. Each has its own click.
- **Damage direction**: red chevrons around the crosshair point at whoever hit
  you and turn with you.
- **Kill notice**: below the crosshair, the victim's soldier in their plastic
  color, their name, the Sprues earned and your streak.
- **Low health / low ammo**: red screen edges and a heartbeat at 25 health or
  less; an ammo icon marked LOW at 15% of the current weapon's limit.

In split-screen every player sees only their own. The top-left message lines
show chat only, and nothing in split-screen; kills, joins and other messages
still go to the console. Settings, all on by default: `cl_hitmarker`,
`cl_damagedir`, `cl_killnotice`, `cl_lowcues` (0 turns one off) and
`cl_notify` (0 none, 1 chat only, 2 every message as before). The icons and
sounds are provisional, generated by `tools/assets/build_feedback_hud.py`.

Online, your gun kicks, flashes and sounds the moment you pull the trigger
instead of a round trip later. The client does this only when the server's
last frame says the weapon will fire, and skips the server's copy of that
shot (`cl_predict_fire 0` turns it off; split-screen is unchanged). A gun
with moving parts (shotgun pump, grenade-launcher drum, SMG) also starts that
animation at the press, using the frames the server showed for the weapon's
previous shot (`cl_predict_gun 0` turns that part off).

## Mission Complete Quartermaster

In solo and co-op, open a footlocker at Green Army Base or shop at Mission
Complete after Garden Infiltration and Sandbox Assault. Each soldier has
their own wallet, upgrades and loadout. Placed
Sprue packs and secrets pay the whole squad. Loose Sprues dropped by enemies
go to whoever collects them. The amber frame in the HUD shows your balance.

The first time you can afford a purchase, the Quartermaster highlights a
suggestion and shows its price. With 100 Sprues, try **Reinforced Body** for
25 more maximum HP. Press **Enter** or **A** to follow the prompt, or move
to another row to dismiss it. You can save your Sprues for a later mission.

At the Quartermaster, use Up/Down or forward/back to select a row. Use A/D,
Left/Right, or Jump to cycle tabs. Keys **1–5** open **Upgrades**,
**Resupply**, **Weapons**, **Perks** and **Ultimates** in that order.
Press **Fire** to select. Close a locker whenever you're done. At Mission
Complete, every player must confirm **Ready** before the squad moves on.

Each upgrade has four tiers. Resupply offers ammo for your current weapons,
hand grenades, and proximity mines. Each Demolition Pouch tier adds two slots
to the capacity of each throwable. Prices scale with the amount you can carry.

Weapons lists pickups placed in the completed mission that are missing from your
inventory. Offers cost 175–250 Sprues and include a starter ammo bundle, up to
your ammo cap. Each player shops from their own balance and inventory.

### Campaign perks

You start with **Field Medic I** equipped and **Crackshot I** in reserve.
Choose one perk at base. The shop after Garden Infiltration opens a second
slot and the shop after Sandbox Assault opens a third. Joining a mission
in progress gives you that mission's slot allowance.

Select a perk to see the current and next effects. Ranks I, II and III cost
**50, 75 and 125 Sprues** respectively. After buying a new perk, select it
again to equip it or choose which perk to replace. Upgrades apply to an
equipped perk immediately. Swapping is free and keeps all purchased ranks.

| Perk | Rank I | Rank II | Rank III |
| --- | --- | --- | --- |
| Crackshot | 10% less bullet and pellet spread | 20% less | 30% less |
| Field Medic | 20% more health from ordinary pickups | 40% more | 60% more |
| Salvage | 1 armor per enemy kill | 2 armor | 3 armor |
| Scavenger | 20% more from placed bullet and shell pickups | 40% more | 60% more |
| Combat Diver | 24 seconds of air in water | 36 seconds | Unlimited air |
| Thermal Vision | Aim down sights to see enemies through cover within 256 units | 384 units | 512 units |

Health, armor and ammo caps still apply. Dropped ammo and shop supplies
give the usual amounts. Combat Diver leaves lava and slime damage intact.
Thermal Vision highlights up to 12 enemies in your own view. Campaign
bonuses are disabled during scored firing-range drills.

### Personal ultimates

Equip one free ultimate or select it again to remove it. **Hard Shell**,
the default, reduces incoming enemy damage by 40% for 12 seconds. **Medic**
restores 5 HP each second for 12 seconds to you and standing teammates in
sight within 256 units. Downed teammates still need a revive.

While standing with an ultimate equipped, gain 5% for your own enemy kill,
3% for a teammate's kill and 20% for a secret or mission goal. Charge pauses
during use. At 100%, press **Q**, **Y/Triangle** or **L + R on Game Bird**
on foot. Your choices and remaining charge carry through checkpoints,
mission changes and saves. Going down, changing maps or loading a save
ends active effects. Older YQ2-9 and YQ2-10 saves include both free perk
ranks with empty loadout slots so you can choose your build at the next shop.

### Mission equipment

Mission equipment is free and takes no perk slots. At the
[Quartermaster test range](maps/README-quartermaster-test.md), stand on
the **A** tile beyond the blue arch and tap **Use** while aiming at the
matching wall marker to grapple to the cache.
Vehicles remain under the level designer's control.

### Pickups and test range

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

## Soldier voices

In **Multiplayer → Player setup**, choose **Voice** and use **Preview voice**
to hear different takes. Back out to save the choice. **Auto** assigns Bright,
Gravelly, Sharp and Nasal in server slot order and repeats every four players.
Choose a specific voice to keep it across slots. Players can share a voice.
Before joining a server, Auto previews the local seat's default.

This setting controls soldier hurt sounds. The server picks a take for each
hit that triggers a sound, so nearby listeners hear the same performance.
Zombies and the Monstrosity keep their own voices. Jump and death sounds
still use the original player recordings.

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
voice, look speed, Y-axis inversion, and gamepad button mappings. Use **Save
profile** to keep a seat's voice and **Load profile** to restore it next time.
During a match, press **Start** on your controller or **Esc** on your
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
