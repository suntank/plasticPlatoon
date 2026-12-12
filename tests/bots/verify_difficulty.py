#!/usr/bin/env python3
"""Compare bot reaction and aim in repeated pistol duels on the Sandbox BSP."""

import argparse
import json
from pathlib import Path
import statistics
import tempfile

from verify_sandbox import ROOT, fixture, package_fixture, sandbox_server, send, stage_runtime, wait_for


REACTION_MS = {"easy": (700, 1000), "normal": (400, 600), "hard": (300, 400), "brutal": (200, 200)}
DUEL_FLAGS = 0x0200 | 0x2000  # Farthest spawn and infinite ammo keep the starting conditions comparable.
DUEL_BOTS = ("addbot DuelA", "addbot DuelB")
BOUT_TICKS = 160
BOUTS = 12


def duel(runtime, override, skill, log, port, timeout, setting=None, bots=DUEL_BOTS):
    """Pistol bouts; skill is the tier the bots must aim at, setting the bot_difficulty to set."""
    contacts = []
    shots = hits = frags = 0
    first_tick = current_tick = None

    def bout_finished(line):
        nonlocal first_tick, current_tick, shots, hits, frags
        if line.startswith("bot_profile bots "):
            fields = dict(word.split("=", 1) for word in line.split()[2:])
            if fields["active"] == "2":
                current_tick = int(fields["frame"])
                if first_tick is None:
                    first_tick = current_tick
                return current_tick - first_tick >= BOUT_TICKS
        elif line.startswith("bot_combat "):
            _, event, *words = line.split()
            fields = dict(word.split("=", 1) for word in words if "=" in word)
            if event == "aim" and fields["weapon"] == "weapon_blaster":
                assert fields["difficulty"] == skill, line
                delay, elapsed = int(fields["delay_ms"]), int(fields["elapsed_ms"])
                low, high = REACTION_MS[skill]
                assert low <= delay <= high and elapsed >= delay, line
                contacts.append((delay, elapsed, float(fields["error_deg"])))
            elif event == "hitscan" and fields["mod"] == "1":
                shots += 1
                hits += int(fields["hit"])
            elif event == "hit":
                frags += int(fields["kill"])
        return False

    with sandbox_server(runtime, override, timeout, log, port, DUEL_FLAGS, combat=True) as (process, reader, deadline):
        send(process, f"set bot_difficulty {setting or skill}", "set bot_combat_debug 2", "set bot_profile 1")
        for bout in range(BOUTS):
            first_tick = None
            send(process, *(() if bout == 0 else ("removebot all",)), *bots)
            wait_for(process, reader, bout_finished, deadline)

    assert len(contacts) >= BOUTS and 0 < hits < shots and frags > 0, (skill, len(contacts), hits, shots, frags)
    return {
        "contacts": len(contacts), "shots": shots, "hits": hits, "misses": shots - hits, "frags": frags,
        "hit_rate": round(hits / shots, 3),
        "reaction_ms_median": statistics.median(row[0] for row in contacts),
        "first_attack_ms_median": statistics.median(row[1] for row in contacts),
        "aim_error_degrees_median": round(statistics.median(row[2] for row in contacts), 3),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--release", type=Path, default=ROOT / "release")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--timeout", type=int, default=60, help="Seconds allowed for each tier")
    parser.add_argument("--personalities", action="store_true",
                        help="Check that hunter and recruit bots aim one tier above and below normal")
    args = parser.parse_args()
    pack = args.release / "baseq2/plastic-platoon.pk3"
    override, _, _ = fixture(pack)
    args.output.mkdir(parents=True, exist_ok=True)
    report = {}
    with tempfile.TemporaryDirectory(prefix="pp-bot-difficulty-") as directory:
        runtime = Path(directory)
        duel_pack = runtime / "duel.pk3"
        package_fixture(pack, duel_pack, override, Path(__file__).with_name("sandbox_duel.ent"))
        stage_runtime(runtime, args.release, duel_pack)
        if args.personalities:
            for i, (style, skill) in enumerate((("hunter", "hard"), ("recruit", "easy"))):
                bots = (f"addbot DuelA green {style}", f"addbot DuelB green {style}")
                result = duel(runtime, override, skill, args.output / f"sandbox-{style}.log", 32310 + i,
                              args.timeout, setting="normal", bots=bots)
                print(style, "aims at", skill, result, flush=True)
            return
        for i, skill in enumerate(REACTION_MS):
            report[skill] = duel(runtime, override, skill, args.output / f"sandbox-{skill}.log",
                                 32300 + i, args.timeout)
            print(skill, report[skill], flush=True)
    (args.output / "summary.json").write_text(json.dumps(report, indent=2) + "\n")
    for metric in ("reaction_ms_median", "aim_error_degrees_median"):
        values = [entry[metric] for entry in report.values()]
        assert all(a > b for a, b in zip(values, values[1:])), (metric, values)
    rates = [entry["hit_rate"] for entry in report.values()]
    assert all(a < b for a, b in zip(rates, rates[1:])), ("hit rates", rates)
    assert report["brutal"]["first_attack_ms_median"] < report["easy"]["first_attack_ms_median"], report


if __name__ == "__main__":
    main()
