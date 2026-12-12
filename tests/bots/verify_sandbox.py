#!/usr/bin/env python3
"""Verify pickup navigation or live bot deathmatch on a built Linux dedicated server."""

import argparse
import binascii
from collections import Counter
from contextlib import contextmanager
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
import time
import zipfile


ROOT = Path(__file__).resolve().parents[2]
MAP = "pp_sandbox2"
PERCH = "top_sniper_perch"


def entities(text):
    return [
        dict(re.findall(r'"([^"]*)"\s*"([^"]*)"', block))
        for block in re.findall(r"\{([^{}]*)\}", text)
    ]


def pickup_roster(records):
    roster = Counter()
    for record in records:
        name = record["classname"]
        if not name.startswith(("weapon_", "ammo_", "item_")):
            continue
        if name == "ammo_glrounds":
            name = "ammo_gl_rounds"
        x, y, _ = (float(n) for n in record["origin"].split())
        roster[name, x, y] += 1
    return roster


def fixture(pack):
    with zipfile.ZipFile(pack) as archive:
        bsp = archive.read(f"maps/{MAP}.bsp")
        assert bsp == (ROOT / f"baseq2/maps/{MAP}.bsp").read_bytes(), "Stale packaged BSP"
        offset, size = struct.unpack_from("<2i", bsp, 8)
        original = bsp[offset:offset + size - 1]
        crc = binascii.crc_hqx(original, 0xffff)
        name = f"maps/{MAP}@{crc:04x}.ent"
        override = archive.read(name).decode()

    authored = pickup_roster(entities(original.decode()))
    records = entities(override)
    assert pickup_roster(records) == authored, "Entity override changed the pickup roster"
    perch, = (
        record for record in records
        if record["classname"] == "info_bot_vantage" and record["targetname"] == PERCH
    )
    return name, authored, tuple(float(n) for n in perch["origin"].split())


def wait_for(process, reader, is_target, deadline):
    while time.monotonic() < deadline:
        offset = reader.tell()
        line = reader.readline()
        if line.endswith("\n"):
            if is_target(line.rstrip()):
                return
        elif process.poll() is not None:
            raise RuntimeError(f"Server exited early with code {process.returncode}")
        else:
            # The log writer can be in the middle of a line during this read.
            if line:
                reader.seek(offset)
            time.sleep(0.025)
    raise TimeoutError("Timed out waiting for the server")


@contextmanager
def sandbox_server(runtime, override, timeout, output, port, dmflags, combat=False, profile=False):
    maxclients = "9" if profile else "5" if combat else "4"
    command = [
        "stdbuf", "-oL", str(runtime / "q2ded"), "-portable",
        "+set", "ip", "localhost", "+set", "port", str(port),
        "+set", "deathmatch", "1", "+set", "maxclients", maxclients, "+set", "dmflags", str(dmflags),
        "+set", "timelimit", "0", "+set", "fraglimit", "0",
    ]
    if profile:
        command += ["+set", "cl_maxfps", "60", "+set", "bot_profile", "1"]
    else:
        command += ["+set", "timedemo", "1", "+set", "fixedtime", "100000",
                    "+set", "bot_combat_debug", str(int(combat))]
    command += ["+map", MAP]
    deadline = time.monotonic() + timeout
    with output.open("w") as writer, output.open() as reader:
        process = subprocess.Popen(command, cwd=runtime, stdin=subprocess.PIPE, stdout=writer,
                                   stderr=subprocess.STDOUT)
        try:
            wait_for(process, reader, lambda line: line == f".ent file {override} loaded.", deadline)
            yield process, reader, deadline
        finally:
            if process.poll() is None:
                try:
                    send(process, "quit")
                    process.wait(timeout=5)
                except (BrokenPipeError, subprocess.TimeoutExpired):
                    process.kill()
                    process.wait()
            process.stdin.close()


def send(process, *commands):
    process.stdin.write(("\n".join(commands) + "\n").encode())
    process.stdin.flush()


def assert_perch(actual, expected):
    assert actual is not None and abs(actual[2] - expected[2]) <= 7, "Missing top perch arrival"
    assert sum((a - b) ** 2 for a, b in zip(actual[:2], expected[:2])) <= 24 ** 2


def check_run(runtime, override, roster, perch, timeout, output, port, dmflags, difficulty=None):
    pickups = {}
    result = None
    vantage = None
    spawned = None

    def completed(line):
        nonlocal result, vantage, spawned
        fields = line.split()
        if fields[:2] == ["bot_verify", "start"]:
            spawned = tuple(float(n) for n in line.split("spawn=", 1)[1].split())
        elif fields[:2] == ["bot_verify", "pickup"]:
            _, _, number, outcome, classname, x, y, _ = fields
            pickups[int(number)] = (outcome, (classname, float(x), float(y)))
        elif fields[:3] == ["bot_verify", "vantage", PERCH]:
            vantage = tuple(float(n) for n in fields[-3:])
        elif fields[:2] in (["bot_verify", "PASS"], ["bot_verify", "FAIL"]):
            result = line
            return True
        return False

    with sandbox_server(runtime, override, timeout, output, port, dmflags) as (process, reader, deadline):
        if difficulty:
            send(process, f"set bot_difficulty {difficulty}")
        send(process, "addbot Coverage", "sv bot_verify")
        wait_for(process, reader, completed, deadline)
        assert result.startswith("bot_verify PASS"), result
        assert spawned is not None, "Missing live bot spawn"
        assert Counter(position for _, position in pickups.values()) == roster, "Pickup coverage mismatch"
        counts = {key: int(value) for key, value in re.findall(r"(\w+)=(\d+)", result)}
        assert counts["total"] == counts["reached"] == len(pickups), result
        assert counts["acquired"] == sum(outcome == "acquired" for outcome, _ in pickups.values()), result
        assert_perch(vantage, perch)
        for movement in ("ladder", "swim", "water_exit", "jump", "step_up"):
            assert counts[movement] > 0, f"No live {movement} traversal: {result}"

        # Removed bots stay gone, and the replacement begins the next map in its slot.
        deadline = time.monotonic() + 5
        send(process, "removebot all", "addbot Replacement", f"gamemap {MAP}")
        for marker in ("Coverage disconnected", "Added bot in slot 3.",
                       "0 entities inhibited.", "Replacement entered the game"):
            wait_for(process, reader, lambda line: line == marker, deadline)
        send(process, "status")
        wait_for(process, reader, lambda line: bool(re.match(r"^\s*3\s+0\s+BOT\s+Replacement\b", line)), deadline)
        print(f"Spawn {spawned}, perch {vantage}\n{result}")


def check_combat(runtime, override, perch, timeout, output, port, dmflags, difficulty=None):
    rifles = set()
    approaches = set()
    snipers = {}
    attackers = set()
    kills = 0
    perch_kill = None

    def completed(line):
        nonlocal kills, perch_kill
        fields = line.split()
        if not fields or fields[0] != "bot_combat":
            return False
        event = fields[1]
        attributes = dict(field.split("=", 1) for field in fields[2:] if "=" in field)
        slot = int(attributes["slot"])
        if event == "pickup" and attributes["weapon"] == "weapon_railgun":
            rifles.add(slot)
        elif event == "choose_perch" and attributes["weapon"] == "weapon_railgun":
            if slot in rifles:
                approaches.add((slot, attributes["id"]))
        elif event == "perch" and attributes["name"] == PERCH and attributes["weapon"] == "weapon_railgun":
            key = (slot, attributes["id"])
            if key in approaches:
                position = tuple(float(n) for n in fields[-3:])
                assert_perch(position, perch)
                snipers[key] = position
        elif event == "hit":
            assert slot != int(attributes["enemy"]) and int(attributes["damage"]) > 0
            attackers.add(slot)
            kills += int(attributes["kill"])
            key = (slot, attributes["perch"])
            if key in snipers and attributes["mod"] == "11" and attributes["kill"] == "1":
                perch_kill = (slot, snipers[key], attributes["range"])
        return len(attackers) >= 2 and perch_kill is not None

    with sandbox_server(runtime, override, timeout, output, port, dmflags, combat=True) as (process, reader, deadline):
        if difficulty:
            send(process, f"set bot_difficulty {difficulty}")
        send(process, "addbot Olive", "addbot Sarge", "addbot Scout", "addbot Rook")
        wait_for(process, reader, completed, deadline)
        send(process, "status")
        wait_for(process, reader, lambda line: bool(re.match(r"^\s*\d+\s+[1-9]\d*\s+BOT\b", line)),
                 time.monotonic() + 5)
        slot, position, distance = perch_kill
        print(f"Combat PASS: {len(attackers)} bots landed hits, {kills} frags, "
              f"bot {slot} scored a sniper frag from {position} at {distance} units")


def package_fixture(source, output, override, *fixture_paths):
    """Replace entities inside a temporary pack while keeping the Sandbox BSP."""
    with zipfile.ZipFile(source) as original, zipfile.ZipFile(output, "w") as archive:
        world = original.read(override).partition(b"}")[0] + b"}\n"
        for info in original.infolist():
            if info.filename != override:
                archive.writestr(info, original.read(info))
        archive.writestr(override, world + b"\n".join(path.read_bytes() for path in fixture_paths))


def check_planning(runtime, override, timeout, output, port, destination, variant):
    expected = ["weapon_shotgun"]
    if variant == "armor":
        expected.append("item_armor_jacket")
    expected.append(destination)
    index = 0
    announced = False
    listed = []

    def completed(line):
        nonlocal index, announced
        event, _, body = line.partition(" ")
        if event not in ("bot_plan", "bot_objective", "bot_item"):
            return False
        fields = dict(word.split("=", 1) for word in body.split() if "=" in word)
        if event == "bot_plan":
            assert fields["destination"] == destination and fields["next"] == expected[index], line
            assert int(fields["objectives"]) == len(expected) - index, line
            announced = True
            listed.clear()
        elif event == "bot_objective":
            assert announced and int(fields["order"]) == len(listed) + 1, line
            listed.append(fields["item"])
        else:
            assert listed == expected[index:], (listed, expected[index:])
            item = expected[index]
            if variant == "interruption" and index == 0:
                # Touching the small health removes the shotgun mid-approach.
                item = "item_health_small"
            assert announced and fields["item"] == item, line
            if item == "item_health_mega":
                assert int(fields["health"]) > 100, line
            announced = False
            index += 1
        return index == len(expected)

    with sandbox_server(runtime, override, timeout, output, port, 0, combat=True) as (process, reader, deadline):
        send(process, "addbot Planner")
        wait_for(process, reader, completed, deadline)
    if variant == "interruption":
        print(f"Plan PASS: shotgun disappeared, resumed and collected {destination}")
    else:
        print(f"Plan PASS: collected {' -> '.join(expected)} in the planned order")


def check_goals(runtime, override, timeout, output, port):
    stocked = wanted_launcher = switched = armed = seeking_health = False

    def completed(line):
        nonlocal stocked, wanted_launcher, switched, armed, seeking_health
        if line.startswith("bot_goal "):
            if stocked:
                assert "target=ammo_light_bullets " not in line, line
            wanted_launcher |= "target=weapon_rocketlauncher " in line
            switched |= wanted_launcher and "target=weapon_machinegun " in line
            seeking_health |= armed and "target=item_health_large " in line
        if line.startswith("bot_item "):
            fields = dict(word.split("=", 1) for word in line.split()[1:])
            if fields["item"] == "ammo_light_bullets":
                stocked = True
            elif fields["item"] == "weapon_rocketlauncher":
                raise AssertionError("The fixture should physically block the launcher")
            elif fields["item"] == "weapon_machinegun":
                assert stocked and switched, line
                armed = True
            elif fields["item"] == "item_health_large" and armed:
                health = int(fields["health"])
                assert seeking_health and 25 < health <= 58, line
                print(f"Goals PASS: skipped full ammo, abandoned blocked launcher, acquired machine gun, "
                      f"then healed from {health - 25} to {health}")
                return True
        return False

    with sandbox_server(runtime, override, timeout, output, port, 0, combat=True) as (process, reader, deadline):
        send(process, "addbot Goals")
        wait_for(process, reader, completed, deadline)


def check_recovery(runtime, override, timeout, output, port):
    escaped = False

    def completed(line):
        nonlocal escaped
        if line.startswith("bot_profile bots ") and re.search(r"\bescaped=[1-9]\d*\b", line):
            escaped = True
        if line == "bot_combat pickup slot=4 weapon=weapon_railgun":
            assert escaped, "Bot reached the rifle before completing an escape"
            return True
        return False

    with sandbox_server(runtime, override, timeout, output, port, 0, combat=True) as (process, reader, deadline):
        send(process, "set bot_profile 1", "addbot EscapeTest")
        wait_for(process, reader, completed, deadline)
        print("Recovery PASS: bot backed out of the blocked route and reached the rifle by another approach")


def check_ladder_release(runtime, override, timeout, output, port):
    frames = 0

    def completed(line):
        nonlocal frames
        if line.startswith("bot_profile bots ") and "active=1 " in line:
            frames += 1
            assert "planner=-1 " in line, "Bot started route planning before dropping from the ladder"
            assert frames < 8, "Bot did not drop from the ladder within 0.8 seconds"
        return line == "bot_combat pickup slot=4 weapon=weapon_railgun"

    with sandbox_server(runtime, override, timeout, output, port, 0, combat=True) as (process, reader, deadline):
        send(process, "set bot_nav_budget 1", "set bot_nav_msec 1", "set bot_profile 1", "addbot LadderTest")
        wait_for(process, reader, completed, deadline)
        print(f"Ladder release PASS: bot dropped to the rifle in {(frames + 1) * 100} ms")


def check_air(runtime, override, timeout, output, port):
    """Starve the planner once the bot holds the mortar from the submerged tunnel.
    Without a route it must swim back to air instead of waiting under water."""
    slot = None
    starved = False
    surfaced = False

    def completed(line):
        nonlocal slot, starved, surfaced
        if line.startswith("bot_item ") and "item=weapon_bfg" in line and not starved:
            slot = line.split()[1]
            send(process, "set bot_nav_budget 1")
            starved = True
        elif line.startswith("bot_air surface ") and starved:
            surfaced = True
        elif line.startswith("bot_air breathe ") and starved:
            assert surfaced and line.split()[2] == slot, line
            return True
        assert "sank like a rock" not in line, "Bot drowned after taking the mortar"
        return False

    with sandbox_server(runtime, override, timeout, output, port, 0, combat=True) as (process, reader, deadline):
        send(process, "addbot AirTest")
        wait_for(process, reader, completed, deadline)
        print("Air PASS: bot with no route swam back to air from the submerged tunnel")


def stage_runtime(runtime, release, pack):
    base = runtime / "baseq2"
    base.mkdir(parents=True)
    shutil.copy2(release / "q2ded", runtime / "q2ded")
    shutil.copy2(release / "baseq2/game.so", base / "game.so")
    shutil.copy2(pack, base / "plastic-platoon.pk3")
    tuning = release / "baseq2/tuning"
    if tuning.is_dir():
        shutil.copytree(tuning, base / "tuning")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--release", type=Path, default=ROOT / "release")
    parser.add_argument("--pack", type=Path, help="Asset pack built from this checkout")
    parser.add_argument("--runs", type=int, help="Defaults to two coverage runs or one scenario check")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--combat", action="store_true", help="Run a four-bot match with no forced tactics")
    mode.add_argument("--goals", action="store_true", help="Test ammo, blocked weapon goals, and healing")
    mode.add_argument("--planning", action="store_true", help="Test defensive detours and interrupted plans")
    mode.add_argument("--recovery", action="store_true", help="Test a blocked route and an interrupted ladder climb")
    mode.add_argument("--air", action="store_true", help="Test that a bot with no route surfaces before it drowns")
    parser.add_argument("--difficulty", choices=("easy", "normal", "hard", "brutal"))
    parser.add_argument("--timeout", type=int, default=120, help="Seconds per run")
    parser.add_argument("--output", type=Path, required=True, help="Directory for server logs")
    args = parser.parse_args()
    runs = args.runs if args.runs is not None else (
        1 if args.combat or args.recovery or args.goals or args.planning or args.air else 2)
    if runs < 1 or args.timeout < 1:
        parser.error("--runs and --timeout must be positive")
    pack = args.pack or args.release / "baseq2/plastic-platoon.pk3"
    override, roster, perch = fixture(pack)
    args.output.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="pp-bot-test-") as directory:
        runtime = Path(directory)
        if args.planning:
            scenarios = [("mortar", "weapon_bfg", None), ("mortar", "weapon_bfg", "interruption"),
                         ("mortar", "weapon_bfg", "armor"), ("mega", "item_health_mega", None)]
            for layout, destination, variant in scenarios:
                name = f"plan-{layout}" + (f"-{variant}" if variant else "")
                plan_pack = runtime / f"{name}.pk3"
                fixtures = [Path(__file__).with_name("sandbox_plan.ent"),
                            Path(__file__).with_name(f"sandbox_plan_{layout}.ent")]
                if variant:
                    fixtures.append(Path(__file__).with_name(f"sandbox_plan_{variant}.ent"))
                package_fixture(pack, plan_pack, override, *fixtures)
                stage_runtime(runtime / name, args.release, plan_pack)
                for run in range(runs):
                    log = args.output / f"sandbox-{name}-{run + 1}.log"
                    check_planning(runtime / name, override, args.timeout, log, 32501 + run,
                                   destination, variant)
            return
        if args.recovery:
            blocker_pack = runtime / "sandbox-blocker.pk3"
            ladder_pack = runtime / "sandbox-ladder-release.pk3"
            ladder_runtime = runtime / "ladder"
            package_fixture(pack, blocker_pack, override, Path(__file__).with_name("sandbox_blocker.ent"))
            package_fixture(pack, ladder_pack, override, Path(__file__).with_name("sandbox_ladder_release.ent"))
            stage_runtime(ladder_runtime, args.release, ladder_pack)
            pack = blocker_pack
        if args.air:
            air_pack = runtime / "sandbox-air.pk3"
            package_fixture(pack, air_pack, override, Path(__file__).with_name("sandbox_air.ent"))
            pack = air_pack
        if args.goals:
            goals_pack = runtime / "sandbox-goals.pk3"
            package_fixture(pack, goals_pack, override, Path(__file__).with_name("sandbox_goals.ent"))
            pack = goals_pack
        stage_runtime(runtime, args.release, pack)
        for run in range(runs):
            prefix = "sandbox-recovery" if args.recovery else "sandbox-combat" if args.combat else "sandbox"
            if args.goals:
                prefix = "sandbox-goals"
            if args.air:
                prefix = "sandbox-air"
            log = args.output / f"{prefix}-{run + 1}.log"
            print(f"Server log: {log}", flush=True)
            # Alternate normal random and farthest deathmatch spawn selection.
            dmflags = 512 * (run % 2)
            if args.air:
                check_air(runtime, override, args.timeout, log, 32460 + run)
            elif args.goals:
                check_goals(runtime, override, args.timeout, log, 32430 + run)
            elif args.recovery:
                check_ladder_release(ladder_runtime, override, args.timeout,
                                     args.output / f"sandbox-ladder-release-{run + 1}.log", 32333 + run)
                check_recovery(runtime, override, args.timeout, log, 32233 + run)
            elif args.combat:
                check_combat(runtime, override, perch, args.timeout, log, 32197 + run, dmflags, args.difficulty)
            else:
                check_run(runtime, override, roster, perch, args.timeout, log, 32187 + run, dmflags, args.difficulty)


if __name__ == "__main__":
    main()
