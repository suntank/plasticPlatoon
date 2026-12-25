# Hosting custom matches

Open **Multiplayer → Configure session** (or **Set up split-screen**) and
select a competitive mode. **Custom rules → Load ruleset** lists
the five presets and up to 59 local JSON files. Select a profile, then
**Use ruleset**. To change a preset, edit it and choose **Save and use**.
The editor proposes a filename and asks before replacing an existing file.
**Save a copy** exports the full settings of an unchanged preset. The host
remembers the selection in `sv_ruleset`. Campaign and co-op use their own saves.

| Preset | What players get | Saving |
| --- | --- | --- |
| `standard` | Pistol equipped, knife, 50 light bullets, normal shop | Main group, indefinitely |
| `snipers` | Sniper rifle and 15 rounds. Weapon and ammo locations supply sniper rounds. No map vehicles or shop | Off |
| `hooked` | Grappling Hook and Sprue Spree required, two extra perk slots and double earnings | Off |
| `air` | Helicopter equipped and fully charged every life, 15-second recharge, no shop | Off |
| `classic` | Starting pistol and knife, normal map gear, no Sprue income or shop | Off |

With **air**, activate the ultimate as usual on open ground. Existing vehicle
limits apply. With **snipers**, keep an eye on ammo. Health and armor pickups
still work.

## Editing with a mouse, keyboard or controller

| Action | Mouse | Keyboard | Controller |
| --- | --- | --- | --- |
| Move and open | Point and click | Up / down, Enter | D-pad, confirm |
| Change a value | Click the left or right side of the value | Left / right | D-pad left / right |
| Larger steps | Shift-click | Shift + left / right | Shoulders |
| Fine adjustment for stepped counts and prices | Use the arrow controls | Type digits, Backspace to trim | West button −1, confirm +1 |
| Return | Right-click | Esc | Back |

Select a file or group name to open the keyboard. Choose **Save** to accept it.
Use 1–31 ASCII letters, digits, hyphens or underscores. Preset names are reserved.

In **Weapons**, select an item, then **Only this weapon** to set the starter,
remove the other weapons and throwables, convert their map locations to ammo
where applicable and disable map vehicles. Set **Ultimates** and **Perks**
separately to control special abilities. **Equip at spawn** changes the item
in hand. **Give at spawn** adds gear to the inventory. **Map pickups** and
**Death drops** control other sources. Bots follow the same rules.

## Mode settings

Open **Custom rules → Mode settings** and pick any mode. A single profile
holds all five modes. **Restore defaults** resets the selected mode in the
draft. **Save and use** writes the profile for the next match. Existing files
inherit the standard values for settings they omit.

In a running game, **Server → Game mode and rules** shows the active mode.
Use left and right or select a number to type it. Changes to Survival and
Zombies take effect together at the next round. In the other modes, new rules
apply to subsequent events. For instance, changing respawn delay affects
the next death. **Restore mode rules** clears overrides for that mode.
It leaves global flags, round limits and ability access alone.

For a dedicated server, prefix a key below with `sv_`. For example,
`set sv_zombie_health 200` gives each zombie 200 HP. Use 1 or 0 for
switches and -1 to inherit the profile. Overrides carry through map changes.
Saving server settings writes them to `admin.cfg`. A fresh match started
from the graphical host menu clears these overrides and uses its selected
profile.

For JSON, put the keys in a `modes` object and use true or false for switches.
This example starts two zombies where possible, gives them double jump
height and half falling damage, and makes hill control the only way to score
in King of the Hill.

```json
{
  "modes": {
    "zombie_count": 2,
    "zombie_health": 175,
    "zombie_speed": 140,
    "zombie_jump": 200,
    "zombie_fall_damage": 50,
    "hill_frag": 0
  }
}
```

| Mode | Key | Default | Range | Setting |
| --- | --- | ---: | --- | --- |
| Deathmatch | `dm_health` | 100 | 1–500 | Starting health |
| Deathmatch | `dm_respawn` | 1s | 0–30s | Respawn delay |
| Deathmatch | `dm_frag` | 1 | 1–10 | Points per frag |
| Deathmatch | `dm_penalty` | 1 | 0–10 | Point penalty |
| Deathmatch | `dm_heal` | 0 | 0–200 | Heal per frag |
| King of the Hill | `hill_radius` | 144 | 64–384 | Hill radius |
| King of the Hill | `hill_interval` | 1s | 1–30s | Hold time |
| King of the Hill | `hill_points` | 1 | 1–10 | Hold points |
| King of the Hill | `hill_frag` | 1 | 0–10 | Points per frag |
| King of the Hill | `hill_starts` | Off | Off or on | Use player starts |
| King of the Hill | `hill_respawn` | 1s | 0–30s | Respawn delay |
| Survival | `survival_seconds` | 180s | 15–1800s | Round length |
| Survival | `survival_break` | 4s | 1–30s | Round break |
| Survival | `survival_health` | 100 | 1–500 | Starting health |
| Survival | `survival_swap` | On | Off or on | Swap bases |
| Survival | `survival_tiebreak` | Off | Off or on | Health tie-break |
| Zombies | `zombie_health` | 125 | 1–500 | Starting health |
| Zombies | `zombie_speed` | 125% | 25–300% | Run speed |
| Zombies | `zombie_jump` | 150% | 25–500% | Jump height |
| Zombies | `zombie_fall_damage` | 0% | 0–300% | Fall damage |
| Zombies | `zombie_claws` | 45 | 1–200 | Claw damage |
| Zombies | `zombie_count` | 1 | 1–32 | Initial zombies |
| Zombies | `zombie_respawn` | 1s | 0–30s | Respawn delay |
| Zombies | `zombie_seconds` | 180s | 15–1800s | Round length |
| Zombies | `zombie_break` | 4s | 1–30s | Round break |
| Zombies | `zombie_infection_sprues` | 10 | 0–500 | Base Sprues per credited infection |
| Zombies | `zombie_first_bonus` | 10 | 0–500 | Extra Sprues if an opening zombie scores the first credited infection |
| Zombies | `zombie_survival_points` | 5 | 0–50 | Extra points per surviving human |
| Zombies | `zombie_survival_sprues` | 25 | 0–500 | Base Sprues per surviving human |
| Capture the Flag | `ctf_return` | 20s | 1–180s | Flag return |
| Capture the Flag | `ctf_radius` | 48 | 32–144 | Touch radius |
| Capture the Flag | `ctf_away` | Off | Off or on | Capture while away |
| Capture the Flag | `ctf_respawn` | 1s | 0–30s | Respawn delay |

* **Zombies** leaves at least one survivor. Run speed and jump height use
  a survivor as 100%. Zero fall damage grants immunity. At 100% zombies
  take normal damage on hard landings. The global falling damage switch
  still applies. Leap and Monstrosity guarantee at least 300% jump height.
  Leap deals `zombie_claws` plus Sharp Claws once per survivor touched during a jump.
  Lunge adds 45 damage. Rage adds 50 percentage points to running speed.
* **Deathmatch** applies the penalty to suicides and team kills. Healing on
  a frag stops at max health. Deathmatch and Survival add purchased health
  upgrades on top of the selected starting HP.
* **King of the Hill** awards points after each uninterrupted interval.
  The ring shows the scoring radius in world units. The site toggle chooses
  player starts instead of eligible weapons. Hill movement still follows
  `sv_hilltime`.
* **Survival** can break a timeout tie using remaining health. Teams
  compare the combined HP of living members. Equal HP still gives a draw.
* **Capture the Flag** uses the touch radius for steals, returns and captures.
  With `ctf_away` enabled, carry the enemy flag to your home base to score
  even while your flag is stolen or dropped.

## Files and server startup

The console prints the writable game directory on startup. It is also available
as `fs_writedir`. In portable mode it is normally `baseq2` next to the executable.
Put profiles in its `rulesets/` subdirectory. Hosts using different install
directories can copy the same JSON to each server. No client download is needed.

For example, copy [infantry.json](infantry.json) to `baseq2/rulesets/` and
[infantry.cfg](infantry.cfg) to `baseq2/` in a portable installation, then run

```sh
./q2ded -portable +exec infantry.cfg
```

To use a built-in preset directly, run

```sh
./q2ded -portable +set deathmatch 1 +set sv_ruleset snipers +map pp_switchyard
```

The game reads the profile when the server starts. Restart the session to
apply file edits. A missing or invalid file produces an error. The editor
checks the same rules before saving and starting a match.

### Writing a profile by hand

A short file can override a built-in preset. Without a `preset` field the
base is `standard`, including persistent progress. For example, save this
as `rulesets/rooftops.json` and set `sv_ruleset rooftops`.

```json
{
  "preset": "snipers",
  "items": {
    "sniper_rounds": {"start": 20},
    "adrenaline": {"allowed": false}
  },
  "perks": {
    "enabled": true,
    "slots": 1,
    "grappling_hook": {"state": "forced"}
  }
}
```

The editor writes a complete profile. Choose **Save a copy** on Standard to
get a file with every accepted key and default value. Additional examples
include [Skyhook](skyhook.json) and [Sharpshooters](sharpshooters.json).
Use JSON booleans for switches and whole numbers for prices and quantities.

| Key | Meaning |
| --- | --- |
| `modes` | [Mode settings](#mode-settings) for competitive matches |
| `starting_weapon` | An allowed weapon key with `start` set to 1 and enough starting ammo for one shot |
| `map_vehicles` | Allow map-placed jeeps, tanks and helicopters. Vehicle ultimates have independent settings |
| `items.<key>` | `allowed`, `start` (weapons 0 or 1, ammo and throwables 0–999), `map`, `drop`, `replace` |
| `perks` | `enabled`, `slots` (0–10), `forced_consumes_slot`, individual offers |
| `ultimates` | `enabled`, `spawn_charge` (minimum 0–100% every life), `recharge_seconds` (1–600, default 200), individual offers |
| `mutations` | `enabled`, `bots`, `slots` (0–2), individual offers |
| `zombie_ultimates` | `enabled`, `bots`, optional `spawn_charge` (0–100%) and `recharge_seconds` (1–600), individual offers |
| `upgrades` | `enabled`, individual tracks with `max_tier` (0 disables, 5 maximum) and `costs` (five prices in tier order) |
| `economy` | `starting_sprues` (new wallets only) and `earning_percent` (0–1000, default 100) |
| `progression` | `enabled`, `group`, `retention_days` (0–36500, zero keeps records indefinitely) |

An explicit `replace` changes the original map location even when that source
is disabled. The target must be allowed. Substitutions happen once. Set
`replace` to `"none"` to clear it. Pickups use their normal refill caps even
when the starting amount exceeds them. Death drops apply to eligible weapons
and Sprue Spree. Flags such as disabling health or armor continue to apply.

Multiplayer ignores the retired Power Screen, Power Shield, Quad Damage,
Invulnerability, Silencer, Rebreather, Environment Suit, Ancient Head,
Bandolier and Ammo Pack pickups in older profiles. The Quartermaster's
Bandolier upgrade remains available.

Each perk, mutation and ultimate takes a `cost` and a `state`. All prices and starting
balances range from 0 to 99999 Sprues.

| State | In play |
| --- | --- |
| `disabled` | Hidden and inactive |
| `purchasable` | Buy once and keep ownership in the current progression group |
| `unlocked` | Free to select on this server |
| `equipped` | Initially equipped, can be changed |
| `forced` | Always equipped, cannot be changed |

Choose at most one equipped or forced ultimate per role. Equipped perks and any forced
perks that consume slots must fit the slot limit. The game hides incompatible
offers such as Dual Pistols with the pistol banned, Grenadier with grenades
banned or Field Training without ultimates. Empty tabs disappear. The shop
skips when there are no choices. Keys 1–7 select visible tabs in order.

## Zombies

**Custom rules → Upgrades** includes the five [Z-Gear tracks](../zombies.md#zombie-upgrades).
Use `thick_skin`, `sharp_claws`, `putrefaction`, `reanimation` and `scavenger`
in the JSON `upgrades` section. Set a track's `max_tier` to zero to hide it
and suspend its bonuses. Older rulesets inherit the default tracks.

Under **Custom rules**, open **Zombie mutations** or **Zombie ultimates**.
Both categories start enabled for players and bots. Each **Allow bots** setting
controls purchases and use, including server grants. Each forced mutation
uses one slot. For a first-round ability, choose **Equipped** or **Forced**.
**Unlocked** makes the ability free to select at the Quartermaster.
Temporary grants and restrictions leave saved purchases intact.

**Shared** uses the corresponding value from **Ultimates**. In a JSON file,
omit either charge setting to inherit it. A spawn charge of zero is an
explicit minimum of 0%. Server menu restrictions can further limit who uses
each category on the [next round](../060_multiplayer.md).

This example starts infected players and bots with Leap and a fully charged
Wings ultimate. Tentacles costs 175 Sprues and Bloat is unavailable.

```json
{
  "mutations": {
    "enabled": true, "bots": true, "slots": 2,
    "leap": {"state": "equipped"},
    "tentacles": {"cost": 175},
    "bloat": {"state": "disabled"}
  },
  "zombie_ultimates": {
    "enabled": true, "bots": true,
    "spawn_charge": 100, "recharge_seconds": 60,
    "wings": {"state": "equipped"}
  }
}
```

The [catalog](../zombies.md) lists every ability. Use the lowercase name
with underscores for spaces, such as `volatile_spores` or `quantum_tunneling`.

## Sharing progress on one machine

Give each server a distinct port. Point them at the same local directory
with `sv_progression_path` and give their profiles the same `progression.group`.
Both processes need read and write access. For example, run these from two
portable installations with the same local data path, after installing
[infantry.json](infantry.json) in the second installation.

```sh
./q2ded -portable +set port 27910 +set sv_progression_path /srv/platoon/players +set sv_ruleset standard +map pp_switchyard
./q2ded -portable +set port 27911 +set sv_progression_path /srv/platoon/players +set sv_ruleset infantry +map pp_switchyard
```

The parent directory must exist. By default the storage root is
`<fs_writedir>/progression`. Servers using the same root and group share
wallets, owned perks, mutations and ultimates, preferred
selections, upgrade tiers, skin collections, duplicate pellets and statistics. Each server enforces its current
restrictions and prices. Forced grants never become purchases. Give high-income
or free-shop servers their own group to keep economies separate. Use the same
retention policy on all servers in a group. A shorter policy can expire
the group's records for everyone.

The best round of a group is in `records.json` beside the profiles: most frags
by one person in one round, and the faster one of two equal rounds. Delete the
file while the servers are stopped to start again.

Use `mystats` in the client console to see the wallet, frags, deaths, longest
streak, ammo, health and Sprues found. Live streaks, active effects, charge
and scoreboard positions stay in the match. Rejoining the same round retains
the one-tier-per-track purchase limit. Bots use temporary wallets. The
`sv_test_loadout` development setting disables persistence.

### Collections

Saved match profiles include Blind Bags by default. Set `sv_blind_bags 0`
before starting the server to hide the counter and collection and suspend
equipped paint. Changing this setting takes effect on the next server
restart or map load. Existing ownership survives the change. Guest sessions,
temporary rulesets and campaign saves have no collection.

**Match menu → Collection** opens the private collection while alive or
during a manual respawn. The normal Quartermaster also has a **Bags** tab.
Each purchase, craft or equip writes the profile immediately. Eight skin
slots, 16 individual Armory choices, Style Locker settings and earned
rewards share the same progression group. The two series share pellets
and the once-per-match field bonus. Each series has its own draw pool.
Server grants count toward the original wall and disabled items are
excluded. Once earned, Prestige stays with the profile across rule changes. Existing four-slot saves load with the new slots empty and all
weapons following the shared Weapon selection. A bag costs
25 Sprues. Only free-for-all grants the once-per-match field bonus.
See [Blind Bags and Collection](../../tools/blind_bags/README.md) for the odds and controls.

### Identity, storage and backups

The client saves a random ID for each destination IP in `dm_profiles/`.
Different ports at that address use the same ID. Changing a player's name
or home network has no effect. Connecting through a different server address,
including switching between LAN and public addresses, can select another ID.
Back up the client's `dm_profiles/` to move progress to another installation.
Local hosts and split-screen players use seats `local1` through `local4`.
A different player using the same seat inherits its record.

These IDs support guest continuity. Anyone with a copy of an ID can claim
that profile. Keep client ID files and server records private and outside
public download directories. A client without an ID can play as a guest.
Only one session can write each profile. A busy or damaged record triggers
a guest warning. Rejoin after the first session disconnects or times out.

Each player has one JSON record under `<storage root>/<group>/`. The server
checkpoints every ten seconds of game time and saves on disconnect, map
transition and orderly shutdown. A crash can lose changes since the last
checkpoint. Back up the group directory with the servers stopped. Empty
`.lock` files can remain after normal shutdown. The operating system releases
the lock when the process exits. Expiration is checked on join and at startup,
and during map changes when the last cleanup was at least a day ago.

## Verification

Run `sh tests/rulesets/run_tests.sh` for configuration and storage tests.
After building the SDL2 release and assets, run
`python3 tests/rulesets/loopback.py` on Linux for a real client and two
dedicated servers. The [menu checks](../../tests/menus/README.md) exercise
the editor on handheld and desktop layouts.
