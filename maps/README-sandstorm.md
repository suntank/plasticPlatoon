# Barracks and training

## Green Army base

Choose Campaign, New game to start in the four-bed barracks. You can also use
`exec sandstorm_briefing_solo.cfg` or `exec sandstorm_briefing_coop.cfg`.
In a local split-screen co-op session, use `map pp_sandstorm_briefing`.
To start the campaign, leave the barracks and turn right. Follow the gold
line to the briefing room and walk up to the General's map table.
Shopping and training are optional.

Press **Use** (E or the west face button by default) beside any footlocker
to open your Quartermaster. Purchases use your existing Sprues. Closing the
shop returns you to the barracks immediately. Other players can keep moving.

### Training wing

Leave the barracks and turn left at the signs. Earn **one gold** on any
difficulty with any weapon in a group to open the next group. Each player
unlocks bays with their own campaign medals. The locks apply only to the range.

| Bays | Weapons | Opens after |
| --- | --- | --- |
| 01, 02, 04 | Pistol, Knife, Shotgun | Available at the start |
| 03, 05, 06 | SMG, Rifle, Double Barrel | Gold in 01, 02 or 04 |
| 07–10 | Heavy Machinegun, Thunderhead, Flamethrower, Proximity Mines | Gold in 03, 05 or 06 |
| 11–15 | Grenade Launcher, Hand Grenades, Sniper Rifle, Mortar Cannon, Rocket Launcher | Gold in 07–10 |

Each bay has a display on the table. Use it to see the best run for that weapon
and the record for the selected difficulty. Choose Easy, Medium or Hard with
the arrow keys or D-pad and confirm with Enter or A. Escape or B closes the
menu. Each bay supports one active player, so squadmates can take different
drills at the same time.

You move to the firing line for a two-second countdown. Aim and use Fire
for every drill, including grenades and mines. Press Use to cancel. Finish
the required hits before the timer expires. Watch for sliding and rising
plates, brief windows when the face turns toward you, and covered targets
in the grenade bays. The sniper lane reaches nearly 2,000 map units.

A hit is worth 50, 75 or 100 points from the outside to the bullseye.
A shotgun blast uses its best pellet. Each automatic round counts separately.
The final score awards up to 500 for average hit quality, 300 for accuracy
and 200 for time remaining. Each miss also costs five points. Completed
runs earn bronze, silver at 670 or gold at 850. A tie goes to the faster run.
Each difficulty shows your best medal for that weapon. A dash marks a drill
you haven't completed yet. Your first gold on each drill earns 25 Sprues.
Bronze, silver and repeat golds earn no Sprues. Medals and rewards follow
your campaign wallet through saves and level changes.
On the results screen, Enter or A returns to the drill list. Escape or B exits.

The host stores records under `baseq2/progression/range-*.txt`, separate from
campaign saves. Finishing, cancelling, saving or deploying returns all loaned
gear and restores the player's original inventory.

### Briefing and deployment

Turn right at the junction. Approach the low war table to hear the General. Subtitles appear above the
bottom HUD, with one caption shared across all local split-screen players.
The table and wall diagram mark the garden drop point, Sandcastle One inside the
sandbox, and extraction on the far side. The General explains that the first
stage starts in the garden and leads to the sandbox breach. Once he finishes,
the objective updates and the Deploy door opens. Walk through it to enter
`pp_garden_infiltration`. Loading a save made during the briefing replays the
performance from the beginning.

After [Swing Extraction](README-swing-extraction.md), the squad returns to
the barracks with the Deploy door open. Use the footlockers and training
wing again or take the right turn and walk through Deploy to end the demo.
The General skips the briefing on this visit.

The editable map is `maps/source/pp_sandstorm_briefing.map`. The mission pack
`baseq2/operation-sandstorm-briefing.pk3` contains the compiled level, diagrams,
animated General and the recording from `dialog_briefing1.wav`. The General
uses the standard soldier's green skin, with a peaked cap and molded rank
insignia. The pack runs with the current game module and uses
`operation-garden-infiltration.pk3` for the first mission.

Rebuild with the map compiler, Python with NumPy and Pillow, DejaVu fonts,
and FFmpeg. The map generator is `tools/maps/build_sandstorm_briefing.py`.

```sh
python3 tools/maps/build_sandstorm_briefing.py --tool /path/to/q2tool
```

Use `--voice /path/to/general.wav` to build with a different recording. The build
converts the clip to mono PCM and regenerates the mouth animation and deployment
timing from it. The default recording's timed subtitles are in
`tools/assets/sources/sandstorm-briefing.sub` and ship with that recording.
Build the subtitle-capable client with `make client` and copy the rebuilt mission
pack into `release/baseq2` for local play. Use `make game` if the portable game
module needs to be rebuilt.
