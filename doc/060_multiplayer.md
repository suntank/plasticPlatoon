# Multiplayer Servers

## Plastic Platoon match settings

Choose **Mode** and **Teams** when hosting a local, internet or split-screen game.
Green and Red share a score with Teams set to Yes. Changing Teams keeps shared
modes and resets an incompatible selection to Deathmatch. Open [Playlist](#map-rotation) to
choose the maps for any competitive mode. Co-op follows the campaign.

| Mode | sv_matchmode | Teams | Match score |
| --- | --- | --- | --- |
| Deathmatch | 0 | No or Yes | Frags |
| King of the Hill | 1 | No or Yes | Enemy kills plus seconds in control |
| Survival | 2 | No or Yes | Rounds won |
| Zombies | 3 | No | 1 point per enemy frag plus 5 for surviving a round |
| Capture the Flag | 4 | Yes | Captures |

**Custom rules → Mode settings** lets hosts change each competitive mode
independently. For example, turn off frag points in King of the Hill, heal
on a kill in Deathmatch, or enable a health tie-break in Survival. The
[mode settings guide](rulesets/README.md#mode-settings) lists the defaults,
ranges and dedicated server commands. During a match, admins can use
**Server → Game mode and rules**. Survival and Zombies changes start with
the next round.

Co-op hosts can adjust rescue rules alongside difficulty and friendly fire,
including in split-screen. The same controls appear under **Game mode and
rules** during co-op. The defaults give your squad 25 seconds to reach
a downed teammate, require 2 seconds holding Use and restore 30% of maximum
health. The dedicated server variables are `pp_coop_bleedout_seconds`,
`pp_coop_revive_seconds` and `pp_coop_revive_health_percent`.

Dedicated hosts can set `deathmatch 1`, `sv_matchmode` and `sv_team_deathmatch`
(0 or 1) before loading a map. The server enforces the team setting for the
two exclusive modes. `fraglimit` counts the score in the table. Zero disables
that limit. `timelimit` still applies to the whole match in minutes. Use an
updated client for markers, directions, round timers and infection colors.

For Survival and Zombies, **Round limit** (`sv_roundlimit`) counts completed
rounds, including draws. Zero leaves the round count open. The first limit
reached ends the match. For exactly five rounds, set `sv_roundlimit 5`,
`fraglimit 0` and `timelimit 0`. Players can look around during the opening
countdown and start playing from those positions when the timer ends.

When no game answers, **PLAY** offers **Play against bots**: a deathmatch with
the first five soldiers of `bots.json`, over at 20 kills or after ten minutes.
It uses your map playlist, bot difficulty and ruleset, and others on your
network can join it. Without a playlist of your own it goes through all maps.

In every competitive mode, press **Enter** or choose **Quartermaster** from
the match menu (**Esc** or controller **Start**) to change gear for your
next spawn. The match keeps running and you can still take damage. In
split-screen each player shops independently. Server rules determine which
tabs are available. The shop stays hidden when all gear choices are disabled.

At the end of a team match, the losing side hears the defeat music during
the awards screen. Winners, spectators and tied teams hear the usual theme.
Split-screen uses Player 1’s result for the shared speakers. During a match,
the music dips to 15% of its usual volume for flag captures, round wins and
draws, then fades back up. When a score or time limit ends the match, the
awards music takes over immediately, cutting short any remaining round cue.

**King of the Hill** moves every 60 seconds by default. Set **Hill time (sec)**
(`sv_hilltime`) to the desired interval, or use zero for a fixed hill.
The hill uses stationary weapon pickups enabled by the current rules.
Taking the weapon leaves the site eligible while it respawns. A single
eligible site stays fixed. Maps without any eligible sites use deathmatch
starts. Yellow is neutral, orange is contested,
and green indicates solo control. Team control uses the team's color. Hold
the ring uncontested for a full second to earn a point. Multiple teammates
share credit and score one team point per second. Each enemy kill anywhere
on the map also earns one point for the killer and, in team games, their team.

**Capture the Flag** uses the two farthest deathmatch starts as bases.
Steal the enemy flag and touch your own at home to score. Touch your dropped
flag to return it, or wait 20 seconds. A carrier drops the flag on death,
disconnect, spectator entry or a team change.

**Survival** gives everyone one life per round. The last player or team
standing wins. Squads start together where space permits and swap ends each
round. Eliminated players and late arrivals can shop while waiting. Closing
the shop returns you to the scoreboard. The next round starts on schedule
even if the shop is still open.

**Zombies** picks one random zombie each round by default. Everyone else starts
human. When a human dies, even to a hazard, they respawn as a zombie.
Late arrivals join the infected team. The default starting stats are
125 health, 125% run speed, 150% jump height and immunity to fall damage.

Survivors can pilot helicopters. A zombie with **Tentacles** can latch
onto a vehicle without boarding it.

Zombies have unlimited respawns. Hold Attack to strike with your claws. Zombies cannot pick up
weapons or ammo, operate mounted guns or board vehicles.

Every zombie has a [Climbing Claw](zombies.md#climbing-claw). Aim at
scenery, tap **Use** and stay grounded for one second. Tap **Use** again
to let go. Each catch starts a 10-second cooldown.

On either side, press **Enter** or open the match menu and choose
**Quartermaster** to edit both loadouts. Changes apply on your next spawn
on the corresponding side. You can also shop on the death screen and
after match awards. The default zombie kit allows **two mutations and one
zombie ultimate**. The [Z-Gear tab](zombies.md#zombie-upgrades) offers
five permanent upgrades that apply while infected.

**Clawed Feet** unlocks unlimited climbing and wall-running. **Tentacles**
upgrades the Climbing Claw to fire instantly and grab survivors.
**Volatile Spores** gives you one splatter grenade per life.
See [Zombies loadouts](zombies.md)
for the full catalog, prices and controls.

To configure abilities before hosting, open **Match Settings → Custom Rules**
and choose **Zombie mutations** or **Zombie ultimates**. Both pages include
an **Allow bots** switch. See [Zombies server rules](rulesets/README.md#zombies)
for pricing, starting abilities and charge settings.

During a Zombies match, admins can open **Server → Game mode and rules**
or **Server → Bots**. Set each category to **Use ruleset**, **No bots** or
**Off**. Changes apply at the start of the next round. Dedicated hosts
can set `sv_zombie_mutations` and `sv_zombie_ultimates` to `1` (use ruleset,
the default), `2` (exclude bots) or `0` (disable for everyone). Saving the
server settings includes both values in `admin.cfg`.

The player with the most points wins the Zombies match. Each enemy frag
earns 1 point on either side. You keep your points when you turn.
Infections pay **10 Sprues**. An opening zombie earns **10 extra Sprues**
for scoring the first credited infection of the round.
If the timer runs out, each living human earns **5 extra points and 25
Sprues** by default. Zombies win the round by infecting everyone. That
earns no group bonus. The zombie HUD counts personal infections separately.

The host menu defaults to a **25-point limit** for Zombies. Set it to
zero to play to a round or time limit alone. Equal top scores share the win.

When one human remains, their HUD says **MARKED**. Zombies see a gold
chevron above that survivor through walls and a direction on their HUD.

Survival and Zombies require at least two players, including bots. Both teams
must have players for team Survival. By default, both modes run for up to
three minutes per round. Unresolved Survival rounds normally end in a draw.
A fanfare and a shared banner announce the winning player or team during
the round break (four seconds by default). Zombies has its own victory
music. Draws have a separate sound.
The host menu defaults to three wins, three captures or 100
hill points. See the [custom rules and player progression guide](rulesets/README.md)
for loadouts and progression.

During the post-match Quartermaster, **Ready** opens a ranked list of
players, scores and ready states. Use up and down to change pages and
Fire to resume shopping. Once everyone is ready the next match starts
after three seconds, or sooner if the 45-second shop timer runs out.

When aiming a Mortar Cannon, look for a gold ring at the predicted impact.
With a different weapon and Air Support ready, a green marker shows the
center and direction of the bombing run. A red cross warns of an obstructed
mortar launch or an invalid run. The mortar can still hit the ceiling.
Air Support keeps its charge if there are no valid drops. Pulsing red rings
warn nearby players where the bombs will fall, in order from left to right
as seen by the caller.

Soldiers use four voice variants assigned by player slot. Changing teams
or skins keeps the same voice.

In general running a Yamagi Quake II server is the same as running a
Vanilla Quake2 server, so the old guides should still apply.

One thing to keep in mind is that the server must be restarted at least
every 49 days, because the Quake II network protocol represents the
interal time as a 32 bit integer and after 49 days that integer
overflows, leading to all kinds of trouble.

This problem has always existed in Quake II and is not fixable (at least
not without breaking compatibility with the existing network protocol),
but back in Win9x days this was less of a problem because Windows
crashed frequently anyways and Win9x had the same bug and crashed after
49 days or so...

Apart from this, we'll only document changes/additions here.

## Saving server addresses

Open **Address Book** from the server list and select one of the nine slots
to open the on-screen keyboard. Move with the D-pad or either VR stick.
Press the menu confirm button or the right Touch trigger to enter a key.
The keypad on the right includes the dot and colon for addresses such as
`192.168.1.20:27910`. You can also enter hostnames such as `game-1.example.org`.

Use **CAPS** for uppercase letters, **<** and **>** to move the cursor, and
**DEL** to erase the previous character. Choose **SAVE** to keep the entry
or press Back to discard the draft. To remove an entry, choose **CLR** and
then **SAVE**. Return to the server list and choose **Refresh server list**
to look for saved servers.


## Security considerations

Quake II was released in 1997 into a world where security didn't matter.
The most important thing when connecting to random servers is: **Quake
II allows the server to do anything on the client!** The server may
execute any console command, it may overwrite any cvar, download any
file to your computer and given the rather fragile state of the command
parsers chances are high that there are remote code execution
vulnerabilities. Only connect to trustworthy servers!



## HTTP Downloads

Like r1q2 and some other Quake II source ports, we allow downloading
game data for multiplayer via HTTP. This is a lot faster than the Quake
II internal protocol that was used in the original client and Yamagi
Quake II up to version 7.30.

As a **client** you don't have to do anything, just use a Yamagi Quake
II version newer than 7.30 and if you build it yourself don't disable
cURL support.

For **servers** the following must be done:


### Put the game data on a http server

The directory structure on the server must be the same as in the game,
so if you want to provide `maps/foo.bsp` and your server base path is
`http://example.com/q2data/`, then you must put that map into
`http://example.com/q2data/maps/foo.bsp`.

You can either just put the raw .bsp (and files the bsp needs, textures,
modes and so on) on your HTTP server, or you can upload a whole `.pak`
or `.pk3` that contains the needed data. If you're using a `.pak` or
`.pk3` you need a **file list** that's hosted on your http server.


#### Map specific file lists

One way is to have one file list for each map that's running on your
server.  If your server is rotating between `maps/foo.bsp` and
`maps/bar.bsp`, you'd have `http://example.com/q2data/maps/foo.filelist`
and `http://example.com/q2data/maps/bar.filelist`.

A file list is a plain text file that lists one file path per line
that's to be downloaded. Those paths are relative to the server base
path and **must not** begin with a slash!

So if `maps/bar.bsp` needs `bar.pak` and `textures.pak`, your
`http://example.com/q2data/maps/bar.filelist` would look like:

```
bar.pak
textures.pak
```


#### Global File List

Instead of map-specific file lists, you could have one global file list.
All those files are downloaded when someone connects to your server,
regardless of the currently running map.

This global file list must be at your server base path and must be
called `.filelist`.

So in our example `http://example.com/q2data/.filelist` could look like:

```
bar.pak
foo.pak
textures.pak
```
or

```
maps/bar.bsp
maps/foo.bsp
textures/my_tex.wal
```


### Configure the Quake II server to tell clients about the HTTP server

All you have to do is to set the `sv_downloadserver` CVar to your server
base path, so in our example you could start your dedicated server with
`q2ded +set sv_downloadserver http://example.com/q2data/` (+ your other
options).

This CVar will be set to connecting Multiplayer Clients and if they
support HTTP downloading they will try to load missing game data from
that server.



## Map rotation

Open **Match settings → Playlist** for local, internet or split-screen play.
Select Sandbox, Tile Tide or Toy Room to add it to the end of the list.
Select it again to remove it. Keep at least one map selected.

- **In order** starts at 1 and loops after the last map. Highlight a selected
  map and use Left or Right to move it earlier or later.
- **Random** picks the first map at random and skips the last map played
  whenever another selected map is available.
- **Repeat one** lets you pick a single map without losing your other selections.

Done and Back both keep your choices for future sessions. The playlist advances
at the end of a match, including the last round of Survival or Zombies. During
a match, admins can change playback under **Server → Maps**.

Dedicated servers use a quoted `sv_maplist` of installed maps. Start on the
first one, for example `q2ded +set sv_maplist '"pp_sandbox2 pp_tile_tide pp_playroom"' +map pp_sandbox2`.
Set `sv_maprandom 1` for random rotation or `0` for list order. The same-map
flag (`dmflags` bit 32) takes precedence over both.

## Network movement

Deathmatch defaults to `sv_fps 40` on the server and `cl_updaterate 40`
on the client. That gives each player a new snapshot every 25 ms when
the connection and host can keep up. A listen server can run a tick
between the host's display frames. Single-player and co-op still run at
10 Hz. Local split-screen uses a 10 Hz snapshot stream.

Hosts and joining players both get `cl_player_smoothing 1` by default.
It buffers other players, bots and occupied helicopters for one snapshot
interval plus up to 40 ms for uneven delivery. At 20 and 40 Hz the client
also averages two player poses up to 25 ms apart. This adds up to 12.5 ms
of visual delay to other players and smooths uneven command arrivals.
If packets stop, players settle at their last known positions. Teleports
and visibility changes reset the history.

Your movement prediction, first-person weapon sway and helicopter camera
turns use local input. The server controls flight and confirms shots.
The first shot with a new model still needs a server response before
the client can learn its effects. Split-screen and demos use their own
playback paths.

For a comparison, use `cl_player_smoothing 0` and restore it to `1` after
testing. No reconnect is needed. Use `showclamp 2` to print the local
clock, latest snapshot, original clock and player playback time each draw.
Return to `showclamp 0` afterward. Run `netstats` on the server to see each
client's update rate, ping, skipped snapshots (`dropped`), truncated entity
lists (`cut`) and discarded effects batches (`fxlost`).

See [Netplay timing tests](performance/netplay.md) for measurements and
regression checks.

## Spectating deathmatch

In a Local or Internet deathmatch, open the pause menu and choose
**Spectate match**. The camera starts following a player or bot when one is
available. While following, press **Use** to switch between third person and
first person, or **Jump** to follow the next target. **Fire** switches between
following and free camera. The HUD shows the current target, camera mode and
your bindings. Choose **Join match** from the pause menu to play again.

With the default bindings, **Use** is **E** or the controller's west face
button, **Jump** is **Space** or the south face button, and **Fire** is the left
mouse button or right trigger. The weapon cycle bindings also switch targets
while following.

## Deathmatch modes and bots

**Mode** defaults to **Deathmatch** in Multiplayer match settings. Set
**Teams** to **Yes** to play on the Green and Red teams. Split-screen assigns
each local player a team as they join. Use left or right on the team row in
your lobby card to change it, then ready up. Each team supplies its own uniform
for the match. For network play, you can set your team in **Player Setup** or
leave it on **Auto**. The host can also choose a team in match settings.
The HUD shows both team scores. Enemy frags add to your team's total, while
suicides and team kills subtract from it. The frag limit applies to the team
total, and already-earned frags stay with their original team.

Set **Bot Count** and **Bot Difficulty** before starting. A count of 0 starts
without bots. Team Deathmatch splits bots as evenly as possible between Green
and Red.
A hosted match adds as many bots as **Max Players** allows after reserving a
slot for the host. Split-screen reserves a slot for each local player and
adds the selected bots to the match.

From the host or dedicated server console, run `addbot`, `addbot "Name"`,
`addbot "Name" blue`, `addbot "Name" blue sniper` or `addbot "Name" blue sniper hard` on an active deathmatch
map. The optional colour is any soldier skin (`blue`, `gray`, `green`,
`orange`, `pink`, `purple`, `red`, `skin`, `tan`, `white`); without one a bot
is green. Team Deathmatch still assigns team colours. The optional
personality changes how the bot plays; without one it is `regular`:

| Personality | Plays |
|---|---|
| `regular` | As every bot did before personalities. |
| `rusher` | Prefers shotguns and the flamethrower, fights at half the usual distance, chases for 6 s, keeps fighting down to a fifth of its health, cares less for armor. |
| `sniper` | Prefers the sniper rifle and the rifle, keeps 1.6 times the usual distance, holds a sniper perch for 40 s, never chases, rarely throws. |
| `grenadier` | Prefers rockets, the grenade launcher and the mortar, wants more ammunition, throws grenades and mines 2.5 times as often. |
| `cautious` | Values health and armor twice as much, leaves a fight to heal below 60% health, keeps its distance, dodges more, never chases. |
| `hunter` | Notices opponents almost all around it, remembers and chases them for 8 s, prefers machine guns. |
| `recruit` | Notices only what is in front of it, forgets after 2 s, never throws grenades, barely dodges. |

The optional skill is `match` (the default: `bot_difficulty`), a difficulty
name, or `-1`/`+1` for one step easier or harder than `bot_difficulty`,
stopping at `easy` and `brutal`. The built-in roster plays its hunters one
step harder and its recruit one step easier. Bots use player slots, collect supplies, and fight
opponents they can see. They choose from loaded weapons based on distance and
can follow an opponent's last known position. They release the trigger when
they lose sight and start knife swings only within melee reach. Use
`removebot <slot or name>` or `removebot all` to remove them. Bots keep their
slots, names, and teams between rounds and through `gamemap` transitions in
deathmatch. Use `status` to see their slot numbers.

Use `set bot_difficulty easy`, `set bot_difficulty normal`,
`set bot_difficulty hard`, or `set bot_difficulty brutal` in the host console.
Normal is the default. The setting applies to the whole match and can be
changed while bots are playing.

| Difficulty | Reaction to new sight | Aim |
| --- | --- | --- |
| Easy | 0.7–1.0 s | Slow turns, loose tracking, and wide aim error |
| Normal | 0.4–0.6 s | Moderate turns and tracking |
| Hard | 0.3–0.4 s | Fast turns and tight tracking |
| Brutal | 0.2 s | Very fast turns and tight tracking with some aim drift |

Bots have to react again after losing sight of an opponent. All four settings
use the same movement, pickup and weapon rules. In Zombies, higher difficulties
favor direct climbs over long detours to jump pads. Hard and Brutal hunters
also look for alternate landing spots when another zombie is climbing the same edge.

On Play Room, bots watch the locomotive and freight cars as they turn.
They can brake before crossing the tracks or sidestep if they are already
in the train's path. A bot riding a car can stay aboard.

In deathmatch, bots rank destinations by their current inventory, health,
weapon preferences, and estimated travel distance. A bot can plan up to two
useful pickups on the way to its destination. For example, it can grab a
shotgun to defend itself on the way to the Mortar Cannon or Mega Health. The
detours have to keep it moving toward the destination. If another player takes
a planned pickup, the bot skips that stop. Low health can interrupt the plan.
Set `bot_combat_debug 1` to see the destination in `bot_plan`, the ordered
stops in `bot_objective`, and the pickups the bot actually takes.

### Bot shopping

Bots earn Sprues from pickups, frags and awards. Each spends its own balance
at spawn and after awards, then readies up automatically. Regular bots vary
their preferred perks and ultimate by player slot. Auto-filled bots use the
personality assigned in the roster. A custom personality inherits its shopping
plan from its base, including after saving or reloading the roster. Changing
a bot's personality changes its priorities on its next visit.

Give a bot a personality with a command like `addbot Scout blue sniper`.
It will save for the following equipment and keep it across rounds.

| Personality | Preferred perks | Ultimate | Top upgrade priorities |
|---|---|---|---|
| Rusher | Sticky Boots, Strapped | Ultraspeed | Reinforced Body, Bandolier |
| Sniper | Crackshot, Grappling Hook | Mounted | Bandolier, Reinforced Vest |
| Grenadier | Grenadier, Strapped | Air Support | Bandolier, Field Training |
| Cautious | Salvage, Item Magnet | Medic | Reinforced Vest, Reinforced Body |
| Hunter | Dual Pistols, Grappling Hook | Power Surge | Bandolier, Reinforced Body |
| Recruit | Item Magnet, Parachute | Hard Shell | Reinforced Body, Reinforced Vest |

Bots try the first perk, then their ultimate. If the first perk is too
expensive, they can take the second one early. They can buy one upgrade
tier while saving for the kit. Once they finish it, they spend spare
Sprues on upgrades. Regular bots favor their least developed tracks.
Each track is limited to one tier per round, even across respawns.

Bots respect required gear and the server's slot limits. They use their
slot preferences for extra slots and disabled favorites. A price change
affects how long they save. Switching personalities can change the kit.
Bots keep their existing unlocks and only remove a perk when they can
equip its replacement. Infected bots still use separate shopping rules
for mutations and zombie ultimates.

With `bot_combat_debug 1`, look for `bot_shop` to see purchases and remaining
balances and `bot_ultimate` to see activations. Run `python3 tests/bots/verify_roster.py`
with the release build and asset pack to check all six specialist plans over two rounds.
Run `python3 tests/bots/verify_loadouts.py` to check purchases and ultimate
activations across map changes in Deathmatch and Zombies.

### How bots play objectives

* **Zombies** pick up a fresh trail from each living human every 3.5 seconds,
  even if the human stays quiet. The pack shares sightings and investigates
  sounds. The first zombie pursues directly. Others can approach from the
  sides or search near the last known position. The pack tracks the last
  survivor's waypoint even without a sighting. Bots with **Unnatural
  Senses** can track every survivor's current position. Walls still block
  attacks. Hunters prioritize visible survivors and aim for their floor
  when climbing. They use **Tentacles** to pull survivors off ledges,
  grapple scenery or latch onto vehicles. With **Wings** they prioritize
  occupied helicopters and fly alongside to attack. They can also leap
  to ledges, throw spores and activate ambush abilities on approach.
  See [Zombies loadouts](zombies.md#bots)
  for how they buy and use mutations and ultimates.
* **Survivor bots in Zombies** follow a nearby player or group around a bot
  when everyone is computer-controlled. They look for supplies and high
  ground between fights. They fire while backing away at full speed, checking
  side routes when a wall, ledge or second zombie blocks their retreat.
  They keep moving even when out of ammo. They prioritize immediate danger,
  then give extra attention to zombies closing on another survivor.
* **Team support** applies to players and bots. For 2.5 seconds after a
  teammate takes damage, nearby bots give priority to the attacker if they
  can see them. In Team Deathmatch and team Survival, one available bot can
  move over to help. Flag and hill assignments keep their destinations.
* **Team Deathmatch and team Survival** form pairs. Each human player can
  have one bot partner. Other bots pair up and patrol together, regrouping
  if they get separated. An unpaired bot can patrol on its own.
* **Capture the Flag** sends attackers to steal the flag and keeps a defender
  near home when enough bots are available. Teammates escort the carrier,
  intercept a thief or retrieve a dropped flag. Carriers head home to score.
* **King of the Hill** sends solo bots to the current hill. Teams keep one
  bot on the hill and spread out nearby while they control it. They converge
  again when opponents contest it and move when the hill rotates.
* **Survival** bots gather supplies for four seconds, then alternate between
  searching the map and restocking. They investigate recent sounds and
  sightings. Wounded or outnumbered bots and the last two solo players
  keep more distance in a fight and look for cover.

Side approaches, defensive positions and cover use places recorded in the
map's route graph. On a fresh map, bots may head straight for the objective
until they learn more routes. Set `bot_combat_debug 1` to log `bot_order`
changes. The `focus` field is the opposing player slot or -1 for none.
Use `bot_combat_debug 2` to log survivor retreat directions, the number of
nearby threats tracked and whether the bot is firing as it moves.

### Bot tactics

Bots watch the ledges above and below their routes. They can detour to
Toy Room's ball or drum for a pickup or a chase. The planner simulates
the launch, delays steering to clear overhangs and tries landing spots
beside a player when the player blocks the direct route.
Set `bot_combat_debug 1` to log launches as `bot_launch`.

Bots can use Sticky Boots and the Grappling Hook to reach higher ground and
open a Parachute on long falls. They wait for a suitable moment to spend a
full charge. For example, a bot can use Medic near a wounded teammate or
hold Shockwave until an opponent is close and in sight. Bots can also
operate their mounted guns, drive their tanks and pilot their helicopters.

Bots generally aim down sights beyond 140 map units. They can quick-throw a
grenade at an opponent or place a proximity mine near one who lingers on the
ground. Both use the same inventory and throwing action available to players.

Bots with a loaded Sniper Rifle seek a marked lookout, scope in on visible
opponents, and return to roaming when the hold ends or they run out of rounds.
`pp_sandbox2` marks the top sniper perch. You can also send a bot to a lookout
with `sv bot_vantage [slot]`. Map authors can place an `info_bot_vantage`
entity with its `origin` at standing player height and its `angle` set to the
desired facing direction. The shipped Sandbox hint lives in the entity
override for the checked-in BSP. That override also corrects two legacy ammo
classnames and raises a shell box clear of the floor.

### Server control menu

Type `servermenu` (or `rconmenu`) in the console of a connected client to open
the server menu. Bind it to a key with `bind F5 servermenu`. Every player can
use **Vote**, which shows the running vote and calls one on the map, the next
map, a restart, the frag or time limit, the number of bots, bot difficulty,
the game mode, or kicking a player. A vote passes with a majority of the human
players; it runs for `vote_time` seconds (30). After a failed vote the caller
waits 30 seconds. Set `vote_allow 0` to turn voting off.

Admins also get **Maps** (change, next, restart, edit the rotation in
`sv_maplist`), **Limits**, **Players** (kick, ban by address, move teams, bot
settings), **Game mode and rules** (free for all or teams, and the `dmflags`
rules), **Bots** and **Server** (name, join password, voting, a message to
everyone, any console command, and **Save settings as the defaults**, which
writes `admin.cfg` into the game directory for `server.cfg` to `exec`). The
host of a listen server is an admin. Anyone else logs in from the menu with
the server's `admin_password`, or its `rcon_password` when `admin_password` is
empty. A client logs in by itself when the menu opens if its own
`rcon_address` is exactly the address it connected to and its `rcon_password`
is right; no other server is ever sent the password. Three wrong passwords lock the slot out for 30 seconds. Maps offered
are the shipped deathmatch maps, the rotation and any names in `admin_maps`.

The menu travels over the normal game connection, so it works where rcon is
blocked. The same requests are console commands: `cmd ppmenu login <password>`,
`cmd callvote <what> [value]`, `cmd vote yes|no`.

### Bot roster and personalities (bots.json)

With `bot_fill 1` the server keeps the roster playing by itself: the first
`bot_count` bots of the roster (all of it at -1) join while room is left after
`bot_free_slots` slots (1) kept for people. In Team Deathmatch it keeps the
teams even. The roster and the personalities live in `bots.json` in the game
directory (`bot_file` names another file); without one the server uses
built-in ones. **Bots** in the server menu edits both and saves the file;
from the console, `sv bot_reload` reads it again and `sv bot_save` writes it.

```json
{
  "version": 1,
  "personalities": [
    { "name": "sniper", "description": "Wants the rifle and high ground", "base": "regular",
      "perception": { "view": 157, "memory": 2, "hearing": 1 },
      "fighting": { "range": 1.6, "strafe": 0.8, "throws": 0.5, "hurt": 40, "chases": false, "investigates": false },
      "supplies": { "ranking": ["sniper_rifle", "rifle", "heavy_mg", "mortar"], "health": 1, "armor": 1, "weapons": 1, "ammo": 1.2 },
      "positioning": { "high_ground": 2, "dwell": 40, "patience": 18, "perches": true },
      "learning": { "danger_rate": 1.2, "danger_memory": 180, "opponent_rate": 1, "grudge": 0.8, "respect": 1.2, "contest": 0.3, "variation": 0.12 } }
  ],
  "roster": [ { "name": "Lt.Longshot", "color": "white", "personality": "sniper", "skill": "match" } ]
}
```

A new personality copies `base` and changes only the fields it names. `view` is
in degrees and `hurt` in percent of health; the server menu shows every field
with its range. The weapon
`ranking` lists favourites first; the rest follow in combat-value order. Each
rank carries the same weight for every personality, so personalities differ in
order, not in how much they want weapons overall. In a fight a bot still
chooses by distance and ammunition, leaning a little toward its ranking. Skill
is `match` (follows `bot_difficulty`), a difficulty name, or `-1`/`+1` relative
to it. A bot added by hand outside the roster (`addbot <name> <color> hunter`)
plays one step harder as a hunter and one easier as a recruit. Two bots with one personality still play a little differently: their
traits vary by a few percent, seeded by the name.

### What bots learn

Bots remember, per map, where they died and where they were shot from, and
avoid those places a little; places they cross safely and places where they
win draw them back. They hold a grudge against whoever keeps beating them and
respect for whoever wins their fights, which changes whom they chase and when
they back off, and they keep track of which weapons work for them. In Team
Deathmatch a death warns teammates about the shooter's position. Several bots
may go after the same strong player. Everything fades over a few minutes, so
nothing stays fixed. `bot_learning 0` turns learning off, `bot_grudges` scales
grudges (0 turns them off), `bot_chat 0` silences the odd chat line. On a
dedicated server, `sv botmemory <name>` prints what one bot learned.

On each deathmatch map the server surveys high ground when the map starts:
raised floors with cover, a view of spawns and items, and weapons nearby. Bots
with a weapon that reaches climb there, hold for a while and leave when they
are hurt, are hit from out of sight, or nothing happens. `bot_zones 0` turns
this off; mapper `info_bot_vantage` perches count as the best spots.

Bots plan routes in the background, a little each frame. A bot waiting for
its route looks around, and one holding a spot looks over the open directions,
shifts a step now and then, and sometimes crouches. The planner gets
up to `bot_nav_msec` milliseconds (8) and `bot_nav_budget` search
nodes (96) per 100 ms, shared by up to three bots planning at once. A dedicated server with
CPU to spare can double both so bots wait less.

Each map also learns a route graph from play, bots and people alike: the
places players stand and the moves they make between them, a jump or a drop
only in the direction someone took it. A move made while being hit, through a
teleporter or after a respawn teaches nothing. For a long trip a bot looks the
way up in the graph and plans one short stretch at a time along it, which
keeps it from heading straight at a wall with the goal behind it; where the
graph knows no way, it plans the whole route as before. A link that fails a bot
is rested and, if it keeps failing, forgotten; links learned only from people
go at their first clean failure. The graph is saved as
`botnav-<map>.dat` in the write directory at each map change and when the
server stops, and is thrown away if the map file changed. `sv botgraph` prints
its size; `bot_graph 0` turns it off.

On Tile Tide, bots heading to the upper flag can follow the tub rim,
switchbacks and shelf even on a fresh map. They can join the climb partway
after a fight and return to normal navigation if a turn stays blocked.

### Testing bots

Run `python3 tests/bots/verify_playroom.py` with a built Linux release to
test the climb from the TV shelf to the rocket launcher via the drum, then
check that a bot dropped onto the ball steers out of the basket. At 10 and
40 Hz, four zombies must infect a stationary survivor at each of eight
holdouts on the full map. Unupgraded hunters must use the drum for four
shelves and the ball for the couch. Three other cases give them 200
Sprues and a full meter to buy and use Wings. A ninth holdout puts the
survivor deep inside the bookcase against eight zombies at 20 Hz.

Run `python3 tests/bots/verify_zombies.py` to test a long pull, a pull off
the couch, a grapple onto the cushions and an attack on a moving, occupied
helicopter at 10, 20 and 40 Hz. Both Play Room scripts need the Toy Room
pack and a C compiler for the test server adapter.

Run `python3 tests/bots/verify_tile_tide.py` on Linux with a built release
and the Tile Tide pack. The check starts a clean CTF match at 10 and 40 Hz.
One unopposed bot must steal the lower flag and score at the upper base.

For coverage testing, run `sv bot_verify` with one bot on a private match and
no time or frag limit. It reports each placement the bot touches, whether the
pickup succeeds, and the bot's arrival at a marked lookout. Run the bundled
Sandbox check on Linux after building the game and asset pack.

```sh
python3 tests/bots/verify_sandbox.py --output /tmp/pp-bot-coverage
python3 tests/bots/verify_sandbox.py --combat --output /tmp/pp-bot-combat
python3 tests/bots/verify_sandbox.py --goals --output /tmp/pp-bot-goals
python3 tests/bots/verify_sandbox.py --planning --output /tmp/pp-bot-planning
python3 tests/bots/verify_sandbox.py --recovery --output /tmp/pp-bot-recovery
python3 tests/bots/verify_loadouts.py
python3 tests/bots/verify_difficulty.py --output /tmp/pp-bot-difficulty
python3 tests/bots/profile_sandbox.py --output /tmp/pp-bot-profile
```

The loadout check follows two bots across a round change. It verifies
separate balances, purchases, collection of Sprue Spree drops and an
Ultraspeed activation. It also checks that infected bots buy and use
their kits on first infection and keep them across a map change.

The combat check starts a four-bot match and verifies damage from multiple
bots, a normal scoreboard frag, and a sniper frag from the top perch after the
bot acquires the rifle and chooses the perch on its own.

The goals check fills a bot's pistol ammo, blocks its preferred launcher, and
wounds it when it collects an alternative gun. It verifies the change of target
and the subsequent health pickup on the Sandbox BSP.

The planning check gives the bot a shotgun on the way to the Mortar Cannon
or Mega Health and checks both its announced plan and the actual pickups.
One variant adds jacket armor between the shotgun and mortar. Another removes
the shotgun before the bot gets there.

The difficulty check compares reaction delays, firing angles, and pistol hits
in repeated duels on the Sandbox collision geometry.

The recovery check spawns a solid obstacle in front of a moving bot on the
Sandbox BSP. The bot has to back out and reach the rifle by another route.
It also checks that a bot facing a ladder without a route drops under gravity
before starting a search from its new position.
The profile runs matches with 0, 2, 4, and 8 bots at real-time server pace. It
records server tick cost, route search cost, short moves while queued,
stationary bots, and blocked-route recoveries. It also records search slices
spent planning ahead, route continuations and learned graph routes, hops
and failed hops. Set `bot_profile 1` to log the
same counters on a running server.
The planner shares its default 8 ms budget across the active searches
and physics ticks in each 100 ms step. Bots can plan from the predicted end of a short move or a
partial route, and check their position and momentum before following the
continuation. On local walks, bots can strafe or backpedal while turning to
face their direction of travel. On open ground they can continue along a
physics-checked approach without waiting for a route search. If the way ahead
is blocked, they first try to skirt the obstacle toward their goal, then try
ground they recently crossed.
If the next leg is still being calculated, a bot can also
double back and return to the point where that leg starts. Both movements are
checked against the current level geometry and share the short-move step cap.
After a sustained pause on the ground, the bot can also try a short jump if
player physics predicts a safe landing clear of its starting spot.
The profile reports patrols and return trips. It also counts each tick a bot
remains stationary after a full second, excluding deliberate lookout holds.
