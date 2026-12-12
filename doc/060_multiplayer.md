# Multiplayer Servers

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

Map rotations are configured through the `sv_maplist` CVar added with
Quake II patch 3.15. The map list must be enclosed in quotation marks
and all maps must exist. Start the game with the first map.

For example: `q2ded +set sv_maplist '"q2dm1 q2dm2 q2dm3"' +map q2dm1`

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

**Mode** defaults to **Deathmatch** in Multiplayer match settings. Choose
**Team Deathmatch** to play on the Green and Red teams. Split-screen assigns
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
`addbot "Name" blue` or `addbot "Name" blue sniper` on an active deathmatch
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
| `hunter` | One difficulty step harder, notices opponents almost all around it, remembers and chases them for 8 s, prefers machine guns. |
| `recruit` | One difficulty step easier, notices only what is in front of it, forgets after 2 s, never throws grenades, barely dodges. |

The difficulty step moves from `bot_difficulty` and stops at `easy` and
`brutal`. Bots use player slots, collect supplies, and fight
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
use the same navigation, pickup rules, and weapons.

In deathmatch, bots rank destinations by their current inventory, health,
weapon preferences, and estimated travel distance. A bot can plan up to two
useful pickups on the way to its destination. For example, it can grab a
shotgun to defend itself on the way to the Mortar Cannon or Mega Health. The
detours have to keep it moving toward the destination. If another player takes
a planned pickup, the bot skips that stop. Low health can interrupt the plan.
Set `bot_combat_debug 1` to see the destination in `bot_plan`, the ordered
stops in `bot_objective`, and the pickups the bot actually takes.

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
python3 tests/bots/verify_difficulty.py --output /tmp/pp-bot-difficulty
python3 tests/bots/profile_sandbox.py --output /tmp/pp-bot-profile
```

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
spent planning ahead and route continuations. Set `bot_profile 1` to log the
same counters on a running server.
The planner's default time target is 8 milliseconds per tick across both
active searches. Bots can plan from the predicted end of a short move or a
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
