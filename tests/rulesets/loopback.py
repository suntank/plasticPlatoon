#!/usr/bin/env python3
"""Linux release smoke test. Two dedicated servers, one shared group, real SDL clients."""
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import time
from contextlib import ExitStack, contextmanager

RELEASE = Path(__file__).resolve().parents[2] / "release"


def stage(path, *programs):
    for name in (*programs, "baseq2/game.so", "baseq2/plastic-platoon.pk3",
                 "baseq2/operation-tile-tide.pk3", "baseq2/tuning/default.json"):
        dest = path / name
        dest.parent.mkdir(exist_ok=True, parents=True)
        if name.endswith("pk3"):
            dest.symlink_to(RELEASE / name)
        else:
            shutil.copy2(RELEASE / name, dest)


@contextmanager
def launch(path, program, port, *args):
    command = ["./" + program, "-portable", "-datadir", str(path),
               "+set", "ip", "127.0.0.1", "+set", "port", str(port),
               "+set", "public", "0", "+set", "logfile", "2", *args]
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_AUDIODRIVER="dummy",
               LIBGL_ALWAYS_SOFTWARE="1", LP_NUM_THREADS="2")
    console = path / "baseq2/qconsole.log"
    console.unlink(missing_ok=True)
    with (path / "run.log").open("w") as log:
        proc = subprocess.Popen(command, cwd=path, stdin=subprocess.PIPE, env=env,
                                stdout=log, stderr=subprocess.STDOUT)
        try:
            yield proc
        finally:
            if proc.poll() is None:
                if program == "quake2":
                    proc.terminate()
                try:
                    proc.communicate(b"quit\n", timeout=4)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
            proc.stdin.close()


def wait(proc, path, text):
    deadline = time.monotonic() + 15
    log = path / "baseq2/qconsole.log"
    while proc.poll() is None and time.monotonic() < deadline:
        if log.exists() and text in log.read_text(errors="replace"):
            return
        time.sleep(.05)
    raise AssertionError(f"Missing {text} at {path.name}\n" +
                         (path / "run.log").read_text(errors="replace")[-3000:])


def check(tmp):
    storage = tmp / "groups"
    client = tmp / "client"
    stage(client, "quake2", "ref_gl1.so")
    with ExitStack() as stack:
        ports = []
        with ExitStack() as reserved:
            for _ in range(3):
                sock = reserved.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM))
                sock.bind(("127.0.0.1", 0))
                ports.append(sock.getsockname()[1])
        hosts = []
        for index, preset in enumerate(("standard", "hooked")):
            server = tmp / f"server{index}"
            stage(server, "q2ded")
            rules = server / "baseq2/rulesets"
            rules.mkdir()
            (rules / "league.json").write_text(json.dumps({
                "preset": preset,
                "progression": {"enabled": True, "group": "league"},
                "economy": {"starting_sprues": 321 + index}
            }))
            host = stack.enter_context(launch(server, "q2ded", ports[index],
                "+set", "maxclients", "4", "+set", "deathmatch", "1",
                "+set", "sv_ruleset", "league", "+set", "sv_progression_path", str(storage),
                "+map", "pp_tile_tide"))
            wait(host, server, "Progression group:")
            hosts.append((host, server))

        visuals = ["+set", "vid_renderer", "gl1", "+set", "vid_fullscreen", "0",
                   "+set", "r_mode", "3", "+set", "s_initsound", "0", "+set", "allow_download", "0"]
        for visit, index in enumerate((0, 1, 0)):
            name = f"Player{visit}"
            host, server = hosts[index]
            with launch(client, "quake2", ports[2], *visuals,
                        "+set", "name", name, "+connect", f"127.0.0.1:{ports[index]}") as pc:
                wait(pc, client, "Progress group league. 321 Sprues.")
                wait(host, server, f"{name} entered the game")
                host.stdin.write(f"kick {name}\n".encode())
                host.stdin.flush()
                wait(host, server, f"{name} disconnected")
            records = list((storage / "league").glob("*.json"))
            assert len(records) == 1
            data = json.loads(records[0].read_text())
            assert data["name"] == name and data["sprues"] == 321
            assert data["owned_perks"] == 0 and data["preferred_perks"] == 0
        print("Rejoined with a new name across two dedicated servers. Shared wallet and grants OK.")
        with launch(client, "quake2", ports[2], *visuals, "+set", "deathmatch", "1",
                    "+set", "maxclients", "4", "+set", "sv_ruleset", "standard",
                    "+set", "name", "LocalSeat", "+map", "pp_tile_tide") as pc:
            wait(pc, client, "Progress group main.")
            local = client / "baseq2/progression/main/local1.json"
            assert json.loads(local.read_text())["name"] == "LocalSeat"
        print("Local hosting with the default ruleset and a separate seat record OK.")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as root:
        check(Path(root))
