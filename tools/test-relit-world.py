#!/usr/bin/env python3
"""Exercise the Black Gate and remake 1024 x 768 editor and play launchers in a private Xvfb."""
from contextlib import contextmanager
import ctypes as ct
import os
from pathlib import Path
import re
import struct
import tarfile
import xml.etree.ElementTree as ET
import subprocess as sp
import sys
import tempfile
import time
import zipfile

# Allow for first-run shader compilation on virtual displays.
STARTUP_TIMEOUT = 75

world = Path(__file__).resolve().parents[2] / "run/ultima6/black-gate/world"
if __name__ == "__main__" and not os.getenv("RELIT_TEST_DISPLAY"):
    os.environ["RELIT_TEST_DISPLAY"] = "1"
    os.execvp(
        "xvfb-run",
        [
            "xvfb-run",
            "-a",
            "-s",
            "-screen 0 1280x900x24",
            sys.executable,
            __file__,
            *sys.argv[1:],
        ],
    )


def send(sequence):
    x = ct.CDLL("libX11.so.6")
    test = ct.CDLL("libXtst.so.6")
    x.XOpenDisplay.restype = ct.c_void_p
    d = ct.c_void_p(x.XOpenDisplay(None))
    assert d
    for cmd in sequence.split():
        if cmd == "refocus":
            # Move focus off the game and back on this private Xvfb display.
            # Scripted games skip the usual window-loss pause, so a focus
            # gain must leave an existing editor pause alone.
            focus, revert = ct.c_ulong(), ct.c_int()
            x.XGetInputFocus(d, ct.byref(focus), ct.byref(revert))
            x.XDefaultRootWindow.restype = ct.c_ulong
            x.XSetInputFocus(d, ct.c_ulong(x.XDefaultRootWindow(d)), 0, 0)
            x.XSync(d, False)
            time.sleep(0.2)
            x.XSetInputFocus(d, focus, revert, 0)
        elif cmd in ("shiftdown", "shiftup"):
            code = x.XKeysymToKeycode(d, x.XStringToKeysym(b"Shift_L"))
            test.XTestFakeKeyEvent(d, code, int(cmd == "shiftdown"), 0)
        elif cmd in ("mdown", "mup"):
            test.XTestFakeButtonEvent(d, 2, int(cmd == "mdown"), 0)
        elif cmd in ("click", "down", "up"):
            for down in {"click": (1, 0), "down": (1,), "up": (0,)}[cmd]:
                test.XTestFakeButtonEvent(d, 1, down, 0)
        elif "," in cmd:
            a, b = map(int, cmd.split(","))
            test.XTestFakeMotionEvent(d, 0, a + 128, b + 66, 0)
        else:
            codes = [
                x.XKeysymToKeycode(d, x.XStringToKeysym(k.encode()))
                for k in cmd.split("+")
            ]
            assert all(codes)
            for down in (1, 0):
                for key in (codes if down else reversed(codes)):
                    test.XTestFakeKeyEvent(d, key, down, 0)
        x.XSync(d, False)
        time.sleep(0.16)
    x.XCloseDisplay(d)


@contextmanager
def editor(project, env, launcher="editor.sh", *, command=None, cwd=None):
    log = project / "editor.log"
    with log.open("wb") as stream:
        engine = sp.Popen(
            command or [world / launcher, "--project", project],
            cwd=cwd,
            env=env,
            stdout=stream,
            stderr=sp.STDOUT,
        )

        def wait_for(needle, count=1):
            for _ in range(STARTUP_TIMEOUT * 10):
                text = log.read_text(errors="replace")
                if text.count(needle) >= count:
                    return text
                if engine.poll() is not None:
                    break
                time.sleep(0.1)
            raise AssertionError((needle, text[-1600:]))

        try:
            yield wait_for
            send("Alt_L+q y d")
            assert engine.wait(timeout=6) == 0
        finally:
            if engine.poll() is None:
                engine.kill()
                engine.wait()


def smoke(project):
    env = dict(os.environ, SDL_AUDIO_DRIVER="dummy", EXULT_DEV_SCRIPT="over 848 1325")
    with editor(project, env) as wait_for:
        wait_for("[dev] over 848 1325")
        time.sleep(0.6)
        send("b")
        wait_for("[editor] Library")
        send("Control_L+f c h a i r Return 435,527 r Left Return Escape")
        wait_for("[editor] Set 873:1 at 846,1325,0")
        send("383,501 click Right Right r Return")
        wait_for("[editor] Set 873:2 at 848,1325,0")
        send("431,505 click Delete Control_L+z Control_L+y Control_L+z")
        # A single floor stroke across the x=848 terrain boundary, under the chair.
        send("f 230,700 click 367,453 down 497,557 up")
        wait_for("30 tiles painted")
        send("Control_L+z Control_L+y 440,505 i 470,505 click")
        wait_for("1 tile painted")
        send("Control_L+z l")
        wait_for("[editor] Floor library")
        # Drag in reverse to check the four corners and tassel orientation.
        send(
            "285,330 click 497,557 down 367,453 up h 715,476 click p 817,475 click Control_L+s"
        )
        wait_for("Gold fringe   /   30 tiles painted")
        result = wait_for("[editor] World saved")
        assert (
            result.count("[editor] Undone") == 4
            and result.count("[editor] Redone") == 2
        )
    version = project / "exports" / (project / "CURRENT").read_text().strip()
    assert str(version / "mods") in (version / "exult.cfg").read_text()
    region = (version / "save/mods/Ultima6v1.3/gamedat/u7ireg3f").read_bytes()
    # IREG record with x 848, y 1325, shape 873, frame 2.
    assert bytes([10, 80, 45, 105, 11]) in region
    with zipfile.ZipFile(version / "mods/Ultima6v1.3/patch/initgame.dat") as archive:
        assert archive.testzip() is None and archive.read("u7ireg3f") == region
        for n in range(1, 4):
            assert f"map0{n}/u7ireg3f" in archive.namelist()
    patch = Path("mods/Ultima6v1.3/patch")
    original, edited = world / "study" / patch, version / patch
    heights = (edited / "relit-heights.txt").read_text()
    match = re.search(r"^height 0 (\d+) (\d+) 12$", heights, re.M)
    assert match, heights[:400]
    assert "texture 0 " in heights
    probe = "terrain at " + " ".join(match.groups())
    chunks = (original / "u7chunks").read_bytes()
    updated = (edited / "u7chunks").read_bytes()
    assert updated.startswith(chunks) and len(updated) == len(chunks) + 2 * 16 * 16 * 3
    terrain = (edited / "u7map").read_bytes()
    for y in range(1323, 1328):
        for x in range(845, 851):
            region = (y // 256) * 12 + x // 256
            pos = region * 256 + (y // 16 % 16) * 16 + x // 16 % 16
            chunk = struct.unpack_from("<H", terrain, 2 * pos)[0]
            offset = 10 + 3 * (chunk * 256 + y % 16 * 16 + x % 16)
            row = (
                (26, 27, 28) if y == 1323 else (29, 30, 31) if y == 1327 else (3, 0, 1)
            )
            assert updated[offset : offset + 3] == bytes(
                (47, 0, row[0 if x == 845 else 2 if x == 850 else 1])
            )
    for n in range(1, 4):
        path = f"map0{n}/u7map"
        assert (original / path).read_bytes() == (edited / path).read_bytes()
    env["EXULT_DEV_SCRIPT"] = f"wait 800; over 848 1325; pick 440 505; {probe}; quit"
    output = sp.check_output(
        [world / "play-edited.sh", "--project", project],
        env=env,
        stderr=sp.STDOUT,
        timeout=STARTUP_TIMEOUT,
    ).decode(errors="replace")
    assert any(
        "shape 873:2 " in line and "at 848,1325,0" in line
        for line in output.splitlines()
    ), output[-1600:]
    assert "ground shape 47 frame 0 water 0" in output, output[-1600:]
    assert re.search(r"terrain corner .*delta 3\b", output), output[-1400:]
    print(
        "Items, floors, heights, textures, history, four-map export and playable reload passed."
    )


def character_smoke(project):
    project.mkdir()
    env = dict(os.environ, SDL_AUDIO_DRIVER="dummy", EXULT_DEV_SCRIPT="over 848 1325")
    with editor(project, env) as wait_for:
        wait_for("[dev] over 848 1325")
        time.sleep(0.6)
        send("n")
        wait_for("[editor] NPC generator")
        # Choose healer, then change the head, clothing, dye, name and fourth topic.
        send("341,535 click click 341,420 click 341,462 click 340,497 click")
        send("477,138 click Shift_L+m i r a 445,562 click m a g i c 933,564 click")
        # Keep this character in place for picking and conversation tests.
        send("231,576 click 902,633 click 435,527 click")
        wait_for("Mira placed")
        send(
            "Control_L+z Control_L+y 394,479 click n 562,560 click m o o n 883,628 click"
        )
        wait_for("Mira updated")
        send("Control_L+z Control_L+y Control_L+s")
        log = wait_for("[editor] World saved")
        assert "Set 457:16 at 847,1325,0" in log and log.count("Redone") == 2
    version = project / "exports" / (project / "CURRENT").read_text().strip()
    patch = version / "mods/Ultima6v1.3/patch"
    profile = (patch / "relit-people.txt").read_text().splitlines()[1]
    number = int(profile.split()[0])
    assert '457 454 4 49 2 0 "Mira"' in profile and '"magic" "moon"' in profile, profile
    with zipfile.ZipFile(patch / "initgame.dat") as archive:
        assert b"relit_person" in archive.read("npc.dat")
    env["EXULT_DEV_SCRIPT"] = "wait 500; over 847 1325; use 390 480"
    with editor(project, env, "play-edited.sh") as wait_for:
        wait_for(f"[npc] {number} portrait 49 choices 7")
        send("6")
        wait_for("[npc] selected 6")
        send("7")
        time.sleep(0.4)
    env["EXULT_DEV_SCRIPT"] = "wait 400; over 847 1325"
    with editor(project, env) as wait_for:
        wait_for("[dev] over 847 1325")
        time.sleep(0.6)
        send("390,480 click Delete")
        wait_for("Mira removed")
        send("Control_L+s")
        wait_for("[editor] World saved")
    version = project / "exports" / (project / "CURRENT").read_text().strip()
    assert (
        "Mira" not in (version / "mods/Ultima6v1.3/patch/relit-people.txt").read_text()
    )
    print("NPC kitbashing, editing, export, playable conversation and deletion passed.")


def building_smoke(project):
    project.mkdir()
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="tpe 776 1418; wait 250; over 787 1408",
    )
    with editor(project, env) as wait_for:
        wait_for("[dev] over 787 1408")
        time.sleep(0.7)
        # Both halls and the stone cottage use the same plot, cleared between builds.
        for card in ("654,528", "250,530", "690,327"):
            send(f"d {card} click 958,553 click Escape Control_L+z")
        send("d 408,205 click 803,306 click 805,502 click r 910,502 click Escape")
        send(
            "d 302,200 click 212,304 click 624,502 click Escape Control_L+z Control_L+z Control_L+z"
        )
        send("d 304,340 click 907,478 click Escape Control_L+z Control_L+y")
        # Set Stay before selecting the chicken.
        send(
            "a 228,656 click 646,308 click 349,474 click Escape Control_L+z Control_L+y Control_L+s"
        )
        log = wait_for("[editor] World saved")
        assert log.count("Built 46 parts") == 2, log[-1800:]
        assert log.count("Built 37 parts") == log.count("Built 38 parts") == 1, log[
            -1800:
        ]
        assert log.count("Window and sill placed") == 2 and "Wall placed" in log
        assert "Chicken placed" in log and log.count("[editor] Redone") == 2
        x, y = map(int, re.findall(r"Built 38 parts at (\d+),(\d+)", log)[-1])
        cx, cy = map(int, re.search(r"Set 498:0 at (\d+),(\d+),0", log).groups())
    version = project / "exports" / (project / "CURRENT").read_text().strip()
    with zipfile.ZipFile(version / "mods/Ultima6v1.3/patch/initgame.dat") as archive:
        assert b"relit_animal" in archive.read("monsnpcs.dat")
    # Inspect the animal, open the south door and cross the threshold in play.
    center = x - 6
    env["EXULT_DEV_SCRIPT"] = (
        f"wait 350; near 22; over {cx} {cy}; over {center} {y}; tp {center} {y+2}; "
        f"wait 400; use 488 308; wait 600; walkto {center} {y-4}; wait 3000; walkers; quit"
    )
    output = sp.check_output(
        [world / "play-edited.sh", "--project", project],
        env=env,
        stderr=sp.STDOUT,
        timeout=STARTUP_TIMEOUT,
    ).decode(errors="replace")
    assert f"shape 498:0 'chicken' at {cx},{cy},0" in output, output[-2800:]
    assert "shape 270:8 'door'" in output and "2 x shape 435 " in output, output[-2800:]
    assert any(
        y - 10 <= int(row) < y
        for row in re.findall(rf"walkers: 1028 at {center},(\d+)", output)
    ), output[-1500:]
    print(
        "All house plans, walls, windows, animal persistence, lighting and door traversal passed."
    )


def npc_movement_smoke(project):
    project.mkdir()
    launch = world.parents[2] / "blackgate-world"
    start = "wait 250; tpe 1101 2214; wait 400; over 1101 2214"
    env = dict(os.environ, SDL_AUDIO_DRIVER="dummy", EXULT_DEV_SCRIPT=start)
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("[dev] over 1101 2214")
        time.sleep(0.5)
        # One deliberate stay between four default wanderers. Changing
        # professions must preserve a deliberate movement choice.
        for index, tile in enumerate(
            ("665,270", "915,270", "792,399", "665,530", "913,532")
        ):
            controls = (
                "231,576 click 341,535 click click click 477,138 click Shift_L+i d l e t e s t"
                if index == 2
                else ""
            )
            send(f"n {controls} 895,632 click {tile} click Escape")
        send("Control_L+s")
        log = wait_for("[editor] World saved")
        assert log.count("placed   /   Pick and press N") == 5, log[-1800:]
    world_file = next((project / "worlds").glob("*.world"))
    records = [
        row.split()
        for row in world_file.read_text().splitlines()
        if row.startswith("npc ")
    ]
    assert all(row[3] == "0" for row in records), records
    assert [row[15] for row in records] == ["1", "1", "0", "1", "1"], records
    env["EXULT_DEV_SCRIPT"] = (
        start + "; " + "wait 1300; npc Edric; npc Idletest; " * 6 + "quit"
    )
    output = sp.check_output(
        [launch / "play.sh", "--project", project, "--world", world_file],
        env=env,
        stderr=sp.STDOUT,
        timeout=STARTUP_TIMEOUT,
    ).decode(errors="replace")
    positions = {}
    for number, name, x, y in re.findall(
        r"(\d+) '(Edric|Idletest)' at (\d+) (\d+) ", output
    ):
        positions.setdefault((number, name), set()).add((x, y))
    assert len(positions) == 5, output[-2000:]
    assert all(
        (len(tiles) > 1) == (name == "Edric") for (_, name), tiles in positions.items()
    ), positions
    print("Four new NPCs wandered independently and one stayed put after reload.")


def routine_smoke(project):
    project.mkdir()
    launch = world.parents[2] / "blackgate-world"
    start = "wait 350; tpe 1111 2215; time 12 0; wait 400; over 1111 2215"
    env = dict(os.environ, SDL_AUDIO_DRIVER="dummy", EXULT_DEV_SCRIPT=start)
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("[dev] over 1111 2215")
        time.sleep(0.5)
        # Mark a morning garden. A single corner must leave the map picker open.
        send("n 101,572 click 870,145 click 161,372 click 854,511 click")
        send("371,254 click Return 594,445 click Return")
        # Afternoon patrol, evening visits and a stationary night at home.
        send(
            "386,226 click 393,375 click 850,515 click 574,288 click 674,292 click 633,462 click Return"
        )
        send(
            "605,213 click 622,369 click 831,212 click 408,334 click 890,631 click 890,631 click"
        )
        send("592,426 click Escape Control_L+s")
        wait_for("World saved")
        send("w 330,441 click 810,540 click w 843,259 click 810,540 click")
        wait_for("World loaded")
        send("Control_L+s")
    versions = sorted((project / "worlds").glob("*.world"))
    assert len(versions) == 2 and versions[0].read_bytes() == versions[1].read_bytes()
    line = next(
        row for row in versions[0].read_text().splitlines() if row.startswith("npc ")
    )
    assert re.search(
        r"routine1 \d+ \d+ 1 4 4 2 (?:\d+ ){4}5 4 3 (?:\d+ ){6}6 4 0 1 4 0$", line
    ), line

    # Place independent actors on known open ground. Sample their real map
    # positions over four time changes, including multiple visits to each stop.
    records = ["RELIT-WORLD 1 black-gate"]

    def add(name, x, y, activity, daily=0):
        records.append(
            f'npc 0 base:455 0 0 1 {x} {y} 0 16 455 455 0 27 0 1 "Test{name}" '
            + line.split('"Edric" ')[1].split(" routine1")[0]
            + f" routine1 {x} {y} {daily} "
            + activity
        )

    add("Local", 1106, 2210, "3 3 0")
    add("Garden", 1111, 2210, "4 4 2 1113 2212 1110 2208")
    add("Patrol", 1116, 2210, "5 4 2 1115 2210 1119 2210")
    add("Worker", 1106, 2219, "7 4 2 1105 2219 1111 2219")
    add("Visit", 1117, 2217, "6 4 2 1117 2216 1117 2220")
    add(
        "Clock",
        1111,
        2217,
        "1 4 1 1111 2217 1 4 1 1111 2214 1 4 1 1114 2214 1 4 1 1114 2217",
        1,
    )
    add("Room", 1072, 2204, "2 4 0")
    file = project / "test.world"
    file.write_text("\n".join(records + ["end", ""]))
    env["EXULT_DEV_SCRIPT"] = (
        "wait 350; tpe 1111 2215; "
        + "".join(
            f"time {hour} 0; " + "wait 950; npc Test; " * 5 for hour in (7, 13, 19, 22)
        )
        + "quit"
    )
    out = sp.check_output(
        [launch / "play.sh", "--project", project, "--world", file],
        env=env,
        stderr=sp.STDOUT,
        timeout=STARTUP_TIMEOUT,
    ).decode(errors="replace")
    observed = {}
    for name, x, y in re.findall(r"'Test(\w+)' at (\d+) (\d+)", out):
        observed.setdefault(name, []).append((int(x), int(y)))
    for name in ("Local", "Garden", "Patrol", "Worker", "Visit", "Clock", "Room"):
        assert len(set(observed.get(name, []))) > 1, (name, observed)
    assert all(
        1103 <= x <= 1109 and 2207 <= y <= 2213 for x, y in observed["Local"]
    ), observed
    assert all(
        1110 <= x <= 1113 and 2208 <= y <= 2212 for x, y in observed["Garden"]
    ), observed
    assert {(1115, 2210), (1119, 2210)} <= set(observed["Patrol"]), observed
    assert {(1117, 2216), (1117, 2220)} <= set(observed["Visit"]), observed
    assert observed["Clock"][4::5] == [
        (1111, 2217),
        (1111, 2214),
        (1114, 2214),
        (1114, 2217),
    ], observed
    print(
        "Routine map controls, world round trip, area limits, routes, work, visits and four daily shifts passed."
    )


def original_wall_smoke(project):
    project.mkdir()
    launch = world.parents[2] / "blackgate-world"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 450; tpe 1072 2205; wait 400; over 1074 2207",
    )
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("shape 345:0 'wall' at 1074,2207,0")
        time.sleep(0.4)
        send("d 232,655 click 503,402 click Delete Control_L+z Control_L+y Control_L+s")
        wait_for("World saved")
        data = next((project / "worlds").glob("*.world")).read_text()
        assert "floor 0 1074 2207 base:345 0 base:" in data, data
    env["EXULT_DEV_SCRIPT"] = "wait 1100; over 1074 2207; quit"
    output = sp.check_output(
        [
            launch / "play.sh",
            "--project",
            project,
            "--world",
            project / "worlds" / (project / "CURRENT-black-gate").read_text().strip(),
        ],
        env=env,
        stderr=sp.STDOUT,
        timeout=STARTUP_TIMEOUT,
    ).decode(errors="replace")
    assert (
        "World loaded" in output
        and "wood roof" in output
        and "'wall' at 1074,2207,0" not in output
    ), output[-1500:]
    print("Original Trinsic wall removal, undo, redo and reload passed.")


def layers_smoke(project):
    project.mkdir()
    launch = world.parents[2] / "blackgate-world"
    env = dict(
        os.environ, SDL_AUDIO_DRIVER="dummy", EXULT_DEV_SCRIPT="wait 450; pick 510 401"
    )
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("[world] black-gate")
        time.sleep(0.9)
        log = wait_for("campaign artwork only")
        assert "Support for SI Multiracial Avatars is enabled." not in log
        assert "Support for SI Paperdolls is enabled." not in log
        assert not (project / "editor/runtime/si-assets.txt").exists()
        send("Control_L+f 8 1 9 Return 364,456 click Escape")
        send("l 543,301 click 404,440 down 496,488 up Escape")
        send("Control_L+f 8 7 3 Return 512,461 click Escape")
        send("n 895,632 click 282,409 click Escape")
        send("590,461 click Left Left Return 555,243 click Delete Escape")
        send("w v Escape Control_L+z Control_L+y w 519,540 click t r i n s i c Return")
        wait_for("Preview reverted")
        wait_for("World saved   /   trinsic.world")
        path = project / "worlds/trinsic.world"
        data = path.read_text()
        assert "prop 0 base:819 0 0 1 1073 2217" in data, data
        assert (
            data.count("floor ") == 15
            and "base:24 0 base:" in data
            and "si:" not in data
        ), data
        assert "prop 0 base:873 0 0 1 1079 2217" in data, data
        assert "npc 0 base:455" in data and '"Edric"' in data, data
        assert "prop 0 base:889 0 1 1084 2212 0 0 0" in data, data
        assert "prop 0 base:889 0 1 1084 2220 0 0 1 1082 2220" in data, data
        # Move the lamp into a fresh layer without taking it off the map.
        send("510,457 click k n g l o w Return 913,621 click")
        result = wait_for("Moved item to glow")
        assert "Changed 0 out, 0 in" in result
        send("space")
        result = wait_for("glow hidden")
        assert "Set 889:0 at 1084,2220" in result
        send("Control_L+z Control_L+z Control_L+z k")
        send("Shift_L+F8 Control_L+l 330,441 click 810,540 click 810,540 click")
        wait_for("Base world restored")
        send("Control_L+l 843,259 click 810,540 click")
        wait_for("World loaded   /   trinsic.world")
        # A mismatched original must leave the active world intact.
        bad = path.with_name("conflict.world")
        bad.write_text(data.replace("1084 2212", "1084 2213"))
        send("Control_L+l 843,259 click 810,540 click")
        result = wait_for("Original object missing")
        assert result.count("Set 873:0 at 1079,2217") >= 3, result[-1800:]
        send("Escape Escape")
        foreign = path.with_name("mixed.world")
        foreign.write_text(data.replace("base:819", "si:819"))
        send("Control_L+l 843,259 click")
        wait_for("requires Serpent Isle art")
        assert foreign.read_text() == data.replace("base:819", "si:819")
        send("Escape")
        assert (project / "CURRENT-black-gate").read_text().strip() == path.name
    env["EXULT_DEV_SCRIPT"] = (
        "wait 1350; over 1073 2217; saveload; wait 1200; over 1073 2217; "
        "over 1079 2217; over 1084 2212; over 1082 2220; over 1070 2215; quit"
    )
    output = sp.check_output(
        [
            launch / "play.sh",
            "--project",
            project,
            "--world",
            project / "worlds" / (project / "CURRENT-black-gate").read_text().strip(),
        ],
        env=env,
        stderr=sp.STDOUT,
        timeout=STARTUP_TIMEOUT,
    ).decode(errors="replace")
    assert output.count("'barrel' at 1073,2217,0") == 2, output[-3100:]
    assert output.count("'chair' at 1079,2217,0") == 1, output[-3100:]
    assert (
        "'lamp post' at 1082,2220,0" in output
        and "'lamp post' at 1084,2212,0" not in output
    ), output[-3100:]
    print(
        "Black Gate only, mixed-file protection, saved layers, live switching, rollback and game restore passed."
    )


def texture_smoke(project):
    project.mkdir()
    launch = world.parents[2] / "blackgate-world"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; time 9 0; tp 1111 2215; wait 400; terrain at 1111 2215",
    )
    pointer = project / "CURRENT-black-gate"

    def save():
        last = pointer.read_text() if pointer.exists() else ""
        send("Control_L+s")
        for _ in range(50):
            if pointer.exists() and pointer.read_text() != last:
                return (project / "worlds" / pointer.read_text().strip()).read_text()
            time.sleep(0.1)
        raise AssertionError("Texture save did not complete")

    def masks(data):
        return {
            (x, y): mask
            for x, y, mask in re.findall(
                r"^texture 0 (\d+) (\d+) ([0-9a-f]{64})$", data, re.M
            )
        }

    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("terrain corner 1111,2215")
        send(
            "p 600,443 mdown 570,443 mup 390,595 down 575,464 668,445 710,330 630,202 up"
        )
        wait_for("Dirt   /")
        dirt = save()
        lower = masks(dirt)
        assert dirt.startswith("RELIT-WORLD 5 black-gate") and len(lower) > 90
        assert "floor " not in dirt and "height " not in dirt
        assert any("0" in mask and "2" in mask for mask in lower.values())
        assert "2" * 64 in lower.values()
        send("Control_L+z")
        assert "texture " not in save()
        send("Control_L+y 4 520,311 down 665,510 Escape up")
        assert save() == dirt
        send("k n v e r g e Return k 5 651,360 down 720,230 up")
        wait_for("Verge   /")
        mixed = save()
        below, above = mixed.split('layer 1 0 1 "verge"')
        upper = masks(above)
        assert masks(below) == lower and "5" * 64 in upper.values()
        send("700,265 Shift_L+Return")
        wait_for("Texture erased")
        assert save() != mixed
        send("Control_L+z")
        assert save() == mixed
        send("k space k 600,350 click")
        wait_for("verge is hidden")
        send("Escape k space 879,323 click k")
        wait_for("Merged into World edits")
        combined = save()
        expected = dict(lower)
        for key, mask in upper.items():
            expected[key] = "".join(
                a if a != "0" else b for a, b in zip(mask, lower.get(key, "0" * 64))
            )
        assert masks(combined) == expected
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("terrain corner 1111,2215")
        wait_for("World loaded")
        assert save() == combined
        send("h 510,413 click")
        sculpted = save()
        assert "height 0 " in sculpted and masks(sculpted) == expected
    env["EXULT_DEV_SCRIPT"] += "; saveload; wait 1200; terrain at 1111 2215; quit"
    output = sp.check_output(
        [
            launch / "play.sh",
            "--project",
            project,
            "--world",
            project / "worlds" / (project / "CURRENT-black-gate").read_text().strip(),
        ],
        env=env,
        stderr=sp.STDOUT,
        timeout=STARTUP_TIMEOUT,
    ).decode(errors="replace")
    readings = [
        line for line in output.splitlines() if "terrain corner 1111,2215:" in line
    ]
    assert len(readings) == 2 and readings[0] == readings[1], output[-2100:]
    print(
        "Texture feathering, cancellation, erase, layer merge, Black Gate palette and reload passed."
    )


def terrain_smoke(project):
    project.mkdir()
    launch = world.parents[2] / "blackgate-world"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; time 9 0; tp 1111 2215; wait 400; terrain at 1111 2215",
    )
    pointer = project / "CURRENT-black-gate"

    def saved():
        return (project / "worlds" / pointer.read_text().strip()).read_text()

    def offsets(text):
        result = {}
        for m, x, y, q in re.findall(r"^height (\d+) (\d+) (\d+) (-?\d+)$", text, re.M):
            assert m == "0" and int(q) and (x, y) not in result
            result[x, y] = int(q)
        return result

    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("terrain corner 1111,2215")
        # A cancelled stroke leaves no trace. Middle-drag from 6 to 1 tile.
        send(
            "h 516,457 down 700,430 Escape up 600,443 mdown 550,443 mup 516,457 click Control_L+s"
        )
        wait_for("World saved")
        tiny = saved()
        assert (
            tiny.startswith("RELIT-WORLD 5 black-gate")
            and list(offsets(tiny).values()) == [12] * 4
        ), tiny[:600]
        # Resize back to 6. A fast drag over a chunk edge is one soft stroke.
        send(
            "Control_L+z 600,443 mdown 650,443 mup 516,457 down 711,433 up Control_L+z Control_L+y Control_L+s"
        )
        wait_for("Redone")
        raised = offsets(saved())
        assert (
            len(raised) > 130
            and min(raised.values()) == 1
            and max(raised.values()) == 12
        )
        assert all(
            any(int(x) == i and q == 12 for (x, y), q in raised.items())
            for i in range(1111, 1118)
        )
        # Closing Layers preserves the active terrain brush.
        send("k space k 516,457 click")
        wait_for("World edits is hidden")
        send("k space n s l o p e Return k 240,697 click 510,413 click Control_L+s")
        wait_for("Created slope")
        below, above = saved().split('layer 1 0 1 "slope"')
        lowered = offsets(above)
        assert offsets(below) == raised and min(lowered.values()) == -12
        key = ("1111", "2215")
        assert lowered[key] < 0
        total = (lowered[key] + raised[key]) / 4
        send("329,698 click 505,405 click Control_L+s")
        assert key not in offsets(saved().split('layer 1 0 1 "slope"')[1])
        send("Control_L+z Control_L+s")
        assert offsets(saved().split('layer 1 0 1 "slope"')[1]) == lowered
    env["EXULT_DEV_SCRIPT"] += "; saveload; wait 1200; terrain at 1111 2215; quit"
    output = sp.check_output(
        [
            launch / "play.sh",
            "--project",
            project,
            "--world",
            project / "worlds" / (project / "CURRENT-black-gate").read_text().strip(),
        ],
        env=env,
        stderr=sp.STDOUT,
        timeout=STARTUP_TIMEOUT,
    ).decode(errors="replace")
    matches = re.findall(
        r"terrain corner 1111,2215: ([\d.]+) units.*settled ([\d.]+), delta ([-\d.]+)",
        output,
    )
    assert (
        len(matches) == 2
        and matches[0] == matches[1]
        and all(
            float(h) == float(base) + total and float(delta) == total
            for h, base, delta in matches
        )
    ), output[-2200:]
    print(
        "Terrain falloff, middle-drag, stroke history, restore, signed layers and play reload passed."
    )


def leveling_smoke(project):
    project.mkdir()
    launch = world.parents[2] / "blackgate-world"
    inbox = project / "commands"
    inbox.touch()
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_INBOX=str(inbox),
        EXULT_DEV_SCRIPT="wait 350; time 9 0; tp 1111 2215; wait 400; terrain at 1110 2217; terrain at 1111 2218",
    )
    points = [(1111, 2215), (1114, 2216), (1118, 2216)]
    probes = "; ".join(f"terrain at {x} {y}" for x, y in points)

    def height(log, point):
        x, y = point
        return float(re.findall(rf"terrain corner {x},{y}: ([\d.]+) units", log)[-1])

    with editor(project, env, launch / "editor.sh") as wait_for:

        def check(tag, expected):
            inbox.write_text(f"{probes}; terrain at {tag} 2215\n")
            log = wait_for(f"terrain corner {tag},2215:")
            assert all(height(log, p) == expected for p in points), log[-1800:]

        wait_for("terrain corner 1111,2218:")
        # The first tile is (1110, 2217). Its centre is the mean of four
        # corners, rounded to quarter units. Probe across a chunk boundary.
        send("h 403,698 click 516,457 down 707,424 up")
        check(1100, 8.75)
        send("k n z e r o Return k 482,697 click 516,457 down 707,424 up Control_L+s")
        wait_for("World saved")
        check(1101, 0)
        send("Control_L+z")
        check(1102, 8.75)
        send("Control_L+y 4 557,450 Shift_L+Return")
        inbox.write_text("terrain at 1114 2216; terrain at 1103 2215\n")
        assert height(wait_for("terrain corner 1103,2215:"), points[1]) == 8.75
        send("Control_L+z k space")
        wait_for("zero hidden")
        check(1104, 8.75)
        send("space k")
        check(1105, 0)

    env["EXULT_DEV_SCRIPT"] = f"wait 350; tp 1111 2215; wait 500; {probes}; quit"
    output = sp.check_output(
        [
            launch / "play.sh",
            "--project",
            project,
            "--world",
            project / "worlds" / (project / "CURRENT-black-gate").read_text().strip(),
        ],
        env=env,
        stderr=sp.STDOUT,
        timeout=STARTUP_TIMEOUT,
    ).decode(errors="replace")
    assert all(height(output, p) == 0 for p in points), output[-1600:]
    print(
        "Sampled plateau, zero, height reuse, undo, layer visibility and play reload passed."
    )


def new_world_smoke(project):
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    prefs = project / "START-black-gate"
    pointer.write_text("market.world\n")
    prefs.write_text('2 1 "market.world"\n')
    source = worlds / "market.world"
    data = """RELIT-WORLD 5 black-gate
layer 1 0 1 "Market"
prop 0 base:873 0 0 1 1079 2217 0 1
height 0 1111 2215 5
layer 0 1 0 "Hidden"
prop 0 base:889 0 0 1 898 1412 0 0
end
"""
    source.write_text(data)
    launch = world.parents[2] / "blackgate-world"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; tp 1111 2215; wait 400; terrain at 1111 2215",
    )
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("terrain corner 1111,2215")
        send("w 700,475 click Return")
        wait_for("Enter a name")
        send("m a r k e t Return")
        wait_for("already in use")
        send("Escape")
        assert list(worlds.iterdir()) == [source] and source.read_text() == data
        assert pointer.read_text().strip() == "market.world"
        # A new world should have no visible or hidden edits. Pending work
        # belongs in its own file, with the original saved version intact.
        send("Escape h 510,454 click Escape w 700,475 click v a l e 670,522 click")
        wait_for("Created vale.world")
        assert not (project / "recovery/black-gate-editor.world.pending").exists()
        assert pointer.read_text().strip() == "vale.world"
        assert (worlds / "vale.world").read_text().splitlines() == [
            "RELIT-WORLD 2 black-gate",
            'layer 1 0 1 "World edits"',
            "end",
        ]
        backup = (worlds / "Backup before vale.world").read_text()
        assert (
            backup.count("height 0 ") > 1
            and '"Hidden"' in backup
            and "base:873" in backup
        )
        assert (
            source.read_text() == data and prefs.read_text() == '2 1 "market.world"\n'
        )
        send("w 535,154 click")
        wait_for("[changes] 0 locations, 0 settings")
        send("Escape Escape")
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("World loaded   /   vale.world")
        wait_for("terrain corner 1111,2215")
        send("w 700,475 click s e a Return")
        wait_for("Created sea.world")
        assert pointer.read_text().strip() == "sea.world"
        assert len(list(worlds.glob("*.world"))) == 4
    print(
        "New Black Gate world naming, cancellation, backup, clean start and reload passed."
    )


def solo_smoke(project):
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    pointer.write_text("test.world\n")
    data = """RELIT-WORLD 5 black-gate
layer 1 0 0 "Chair"
prop 0 base:873 0 0 1 1079 2217 0 1
layer 0 0 1 "Hidden"
prop 0 base:889 0 0 1 898 1412 0 0
layer 1 1 0 "Lamp"
prop 0 base:889 0 0 1 908 1421 0 0
end
"""
    (worlds / "test.world").write_text(data)
    launch = world.parents[2] / "blackgate-world"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; tp 1111 2215; wait 400; terrain at 1111 2215",
    )
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("terrain corner 1111,2215")
        # A hidden selection becomes the only visible layer, even though a
        # different layer was locked. A second click restores both flags.
        send("k 584,195 click")
        text = wait_for("Solo on   /   Hidden")
        assert "Changed 2 out, 1 in" in text
        send("584,195 click")
        text = wait_for("[layers] Solo off")
        assert "Changed 1 out, 2 in" in text
        assert pointer.read_text().strip() == "test.world"
        # Change isolated rows, edit and save while Solo is active. The file
        # should retain the original eye states, including the hidden row.
        send("Tab 957,246 click 866,209 click")
        wait_for("Solo on   /   Chair")
        send("h 516,457 click Control_L+s")
        wait_for("World saved")
        saved = (worlds / pointer.read_text().strip()).read_text()
        assert (
            'layer 1 0 1 "Chair"' in saved
            and 'layer 0 0 0 "Hidden"' in saved
            and 'layer 1 1 0 "Lamp"' in saved
        )
        assert "height 0 " in saved
        send("957,246 click")
        wait_for("[layers] Solo off", count=2)
        send("Control_L+z")
        wait_for("[editor] Undone")
        send("Escape Control_L+f 8 7 3 Return 600,430 Control_L+Return")
        wait_for("[editor] Chair placed")
        send("957,246 click Escape")
        wait_for("[layers] Solo off", count=3)
        send("Control_L+z")
        wait_for("[editor] Undone", count=2)
        send("957,246 click k")
        wait_for("[layers] Solo off", count=4)
        assert (worlds / "test.world").read_text() == data
    print("Solo toggle, mixed visibility, live editing, save and undo passed.")


def world_panels_smoke(project):
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    pointer.write_text("test.world\n")
    (worlds / "test.world").write_text(
        """RELIT-WORLD 5 black-gate
layer 1 0 1 "Lower"
layer 1 0 0 "Upper"
end
"""
    )
    launch = world.parents[2] / "blackgate-world"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; time 9 0; tp 1111 2215; wait 400; terrain at 1111 2215",
    )
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("terrain corner 1111,2215")
        # Open both panels from the centre of the toolbar while sculpting.
        send("h 510,33 click 861,135 click 41,289 click")
        wait_for("Selected Upper")
        wait_for("Group visibility changed")
        # Expand Details, lock terrain in full view, then switch back.
        send("174,93 click 481,245 click 854,151 click 235,164 click")
        wait_for("Group protection changed", 2)
        send("174,93 click Escape 32,92 click 510,33 click 115,475 click")
        wait_for("[changes]")
        # The map returns to both sidebars and the terrain tool still works.
        send("322,124 click 924,92 click Tab 516,457 click 235,217 click")
        wait_for("Group protection changed", 3)
        # Close each side separately, bring the missing one back, then
        # toggle both off and on. Check the surviving controls and save.
        send("236,93 click 789,172 click 510,33 click 982,93 click 41,289 click")
        wait_for("Lower hidden")
        wait_for("Group visibility changed", 2)
        send("510,33 click 510,33 click 510,33 click 789,172 click 820,34 click")
        wait_for("Lower visible")
        wait_for("World saved")
        data = (worlds / pointer.read_text().strip()).read_text()
        assert "groups 0 56\n" in data, data[:600]
        lower, upper = data.split("layer ")[1:]
        assert "height 0 " not in lower and "height 0 " in upper, data[:600]
    print(
        "Paired Details and Layers, group controls, map return and live editing passed."
    )


def sidebar_smoke(project):
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    pointer.write_text("test.world\n")
    (worlds / "test.world").write_text(
        """RELIT-WORLD 5 black-gate
layer 1 0 1 "Lower"
layer 1 0 0 "Upper"
end
"""
    )
    launch = world.parents[2] / "blackgate-world"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; time 9 0; tp 1111 2215; wait 400; terrain at 1111 2215",
    )
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("terrain corner 1111,2215")
        # Fold Layers over the live terrain tool. Change strength from
        # the bottom bar and paint one tile on each layer without leaving it.
        send("h k Tab 846,695 click 600,443 mdown 550,443 mup 516,457 click")
        send("861,135 click 982,135 click 624,457 click")
        wait_for("Selected Upper")
        wait_for("[editor] Upper is locked")
        send("982,135 click 846,695 click 516,457 click")
        send("789,135 click 624,457 click")
        wait_for("[editor] Upper is hidden")
        send("789,135 click 957,211 click")
        wait_for("[layers] Solo on   /   Upper")
        send("957,211 click")
        wait_for("[layers] Solo off")
        send("834,211 click p r o p s Return")
        wait_for("Created props")
        # The toolbar and item library operate normally. Move the sidebar
        # and verify both its controls and the toolbar still receive clicks.
        send(
            "239,33 click 243,122 click Control_L+f 8 7 3 Return 600,430 Control_L+Return"
        )
        wait_for("[editor] Set 873:")
        send("830,92 down 130,112 up 89,155 click")
        wait_for("props hidden")
        send("89,155 click 820,34 click")
        wait_for("World saved")
        data = (worlds / pointer.read_text().strip()).read_text()
        lower, upper, props = data.split("layer ")[1:]

        def heights(segment):
            return sorted(
                int(q) for q in re.findall(r"^height 0 \d+ \d+ (-?\d+)$", segment, re.M)
            )

        assert heights(lower) == [13] * 4 and heights(upper) == [14] * 4, data[:650]
        assert (
            "prop " not in lower + upper
            and "prop 0 base:873" in props
            and not heights(props)
        )
        send("k Escape")
    print(
        "Compact layer editing, visibility, lock, solo, placement and both toolbars passed."
    )


def windows_smoke(project):
    project.mkdir()
    launch = world.parents[2] / "blackgate-world"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; time 9 0; tp 1111 2215; wait 400; terrain at 1111 2215",
    )
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("terrain corner 1111,2215")
        # Move the height bar up by 180 px, increase strength there, fold that
        # bar, then fold everything and use the brush on the exposed ground.
        send("h 33,695 down 42,515 up 846,515 click 33,515 click")
        send(
            "35,35 click 600,443 mdown 550,443 mup 516,457 click Control_L+space Control_L+s"
        )
        wait_for("World saved")
        name = (project / "CURRENT-black-gate").read_text().strip()
        data = (project / "worlds" / name).read_text()
        offsets = [
            int(q) for q in re.findall(r"^height 0 \d+ \d+ (-?\d+)$", data, re.M)
        ]
        assert offsets == [13] * 4, data[:350]
        # Drag a search window, roll it up and move the tab. Typing into
        # a hidden window must not change its query.
        send("Escape Control_L+f c h a i r 137,91 down 537,91 up 433,91 click")
        send("470,92 down 560,119 up x x 562,119 click Return 600,430 Control_L+Return")
        wait_for("[editor] Set 873:")
        # Restore the original toolbar after dragging it down.
        send(
            "Escape 33,35 down 33,270 up Control_L+Shift_L+space 245,34 click 262,193 click"
        )
        wait_for("Floor library")
        send("Escape Escape")
    print("Draggable bars, folded brush, library search and layout reset passed.")


def travel_map_smoke(project):
    project.mkdir()
    launch = world.parents[2] / "blackgate-world"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; tpe 903 1417; wait 400; over 903 1417",
    )
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("[dev] over 903 1417")
        # From the terrain brush, dismiss the travel map twice without
        # travelling, then try open sea. No change analysis or paint.
        send("h 510,33 click 178,33 click 322,124 click 178,33 click Escape")
        send("178,33 click 273,166 click")
        log = wait_for("No walkable ground nearby")
        assert "[changes]" not in log
        # Both destinations must work without reopening the toolbar map.
        send("406,382 click 407,382 click")
        wait_for("Visited 903, 1419")
        wait_for("Visited 909, 1419")
        send("322,124 click 115,475 click")
        wait_for("[changes] 0 locations, 0 settings")
        # Drag the map over expanded Layers. Escape should return to that
        # dialog after a jump, with the terrain brush untouched.
        send("Escape 924,92 click 178,33 click 468,125 down 568,175 up 506,432 click")
        wait_for("Visited 903, 1419", count=2)
        send("Escape Tab 115,475 click")
        log = wait_for("[changes] 0 locations, 0 settings", count=2)
        assert log.count("[changes] Visited") == 3
        # A repeated click must not leak through to the active brush.
        send("Escape 178,33 click 507,432 click click 506,432 click")
        wait_for("Visited 903, 1419", count=3)
        send("Escape 115,475 click")
        wait_for("[changes] 0 locations, 0 settings", count=3)
        send("Escape")
    assert not (project / "CURRENT-black-gate").exists()
    print("Repeated travel, blocked landing and return to the editor passed.")


def filtered_map_smoke(project):
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    pointer.write_text("test.world\n")
    data = """RELIT-WORLD 5 black-gate
layer 1 0 1 "Lamps"
prop 0 base:889 0 0 1 898 1412 0 0
layer 1 0 0 "Chairs"
prop 0 base:873 0 0 1 898 1417 0 1
prop 0 base:873 0 0 1 898 1421 0 1
layer 0 0 0 "Hidden"
prop 0 base:873 0 0 1 900 1420 0 1
layer 1 0 0 "Hill"
height 0 1111 2215 5
height 0 1112 2215 6
end
"""
    (worlds / "test.world").write_text(data)
    launch = world.parents[2] / "blackgate-world"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; tpe 903 1417; wait 400; over 903 1417",
    )
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("[dev] over 903 1417")
        send("510,33 click 78,256 click click")
        wait_for("2 locations, 0 settings   /   Furniture")
        send("Escape 99,162 click click")
        wait_for("1 locations, 0 settings   /   Terrain")
        # Double-click in expanded Details and come back to that dialog.
        send("Escape 175,92 click 217,311 click click")
        wait_for("1 locations, 0 settings   /   Heights")
        send("Escape 851,152 click 951,172 click")
        log = wait_for("1 locations, 0 settings   /   Hidden layer   /   Hidden")
        assert "Selected Hidden" not in log and "Set 873:1 at 900,1420" not in log
        send("Escape 856,209 click click")
        wait_for("Selected Chairs")
        wait_for("2 locations, 0 settings   /   Layer   /   Chairs")
        # Both scoped views use the toolbar projection. The pin snaps to
        # the edited chair, then another click travels without reopening.
        send("405,382 click 440,515 click")
        wait_for("Visited 898, 1417")
        wait_for("Visited 1107, 2217")
        send("322,124 click 923,92 click 637,239 click")
        wait_for("1 locations, 0 settings   /   Layer   /   Hill")
        send("Escape Tab 951,246 click")
        wait_for("1 locations, 0 settings   /   Layer   /   Lamps")
        send("Escape")
    assert pointer.read_text().strip() == "test.world"
    assert (worlds / "test.world").read_text() == data
    print(
        "Details, layer maps, hidden layers, pin and repeated single-click travel passed."
    )


# Recenter after terrain settles so both egg tests click the expected tiles.
EGG_STARTUP = (
    "wait 350; time 9 0; tpe 903 1417; wait 400; "
    "tp 903 1417; wait 400; over 903 1417"
)


def egg_picker_smoke(project):
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    pointer.write_text("test.world\n")
    profile = '454 454 3 49 2 0 "Mara" "Hello." "I tend the garden." "well" "Cold water." "" "" "" "" "" "" routine1 914 1419 0 1 4 0'
    initial = f"""RELIT-WORLD 6 black-gate
layer 1 0 0 "Gardeners"
npc 0 base:454 0 0 1 914 1419 0 0 {profile}
layer 0 0 0 "Hidden"
npc 0 base:454 0 0 1 914 1420 0 0 {profile.replace('Mara','Other')}
layer 1 0 1 "Triggers"
end
"""
    (worlds / "test.world").write_text(initial)
    inbox = project / "commands"
    inbox.touch()

    def command(cmd):
        with inbox.open("a") as out:
            print(cmd, file=out)

    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_INBOX=str(inbox),
        EXULT_DEV_SCRIPT=EGG_STARTUP,
    )
    launch = world.parents[2] / "blackgate-world" / "editor.sh"
    with editor(project, env, launch) as wait_for:
        wait_for("[dev] over 903 1417")
        send("j 625,452 click 212,190 click 8 7 3 410,265 click")
        wait_for("Selected Chair #873:1")
        send("774,262 click 680,141 click 214,265 click")
        wait_for("Selected Bird #716:0")
        send("805,189 click 214,265 click")
        wait_for("Selected Blowgun #563:0")
        # A map click updates the pending destination only. Zoom gives a
        # single tile and Back leaves the destination and lift intact.
        send("211,223 click 406,382 z 521,411 click")
        wait_for("Target 904, 1420 lift 0")
        send("849,418 click 774,262 click 450,520 click 774,262 click Escape")
        log = wait_for("Target 1167, 2247 lift 1")
        assert "Visited" not in log and "Egg enabled" not in log
        send("212,190 click 819,139 click m a r a Return Return Control_L+s")
        log = wait_for("World saved")
        assert "Library 1 custom NPCs" in log and "Selected Mara #454:0" in log
        data = (worlds / pointer.read_text().strip()).read_text()
        assert data.startswith("RELIT-WORLD 7 black-gate") and data.count(profile) == 2
        assert "egg-npc 0 base:275 0 0 1 907 1420 0 0" in data
        assert (worlds / "test.world").read_text() == initial
    with editor(project, env, launch) as wait_for:
        wait_for("[dev] over 903 1417")
        for _ in range(2):
            command("hatch 907 1420 0 must")
        log = wait_for("hatch: 1 eggs at 907 1420", 2)
        assert log.count("[eggs] Spawned Mara") == 1
        command("over 914 1419")
        wait_for("at 914,1419,0 lifts")
        command("saveload")
        wait_for("World loaded", 2)
        command("hatch 907 1420 0 must")
        log = wait_for("hatch: 1 eggs at 907 1420", 3)
        assert log.split("saveload done")[-1].count("[eggs] Spawned Mara") == 1
        assert log.rfind("[eggs] Spawned Mara") < log.rfind("World loaded")
    print(
        "Egg libraries, custom NPC copy, game save, map zoom and destination selection passed."
    )


def project_smoke(project):
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    base = worlds / "Village.world"
    original = 'RELIT-WORLD 6 black-gate\nlayer 1 0 1 "Village"\nend\n'
    base.write_text(original)
    pointer.write_text("Village.world\n")
    launch = world.parents[2] / "blackgate-world" / "editor.sh"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; tp 489 2514 0; time 9 0; wait 400; tp 489 2514 0; wait 400; over 489 2514",
    )
    with editor(project, env, launch) as wait_for:
        wait_for("[dev] over 489 2514")
        send("Pause b 239,258 click 643,418 shiftdown down 803,418 up shiftup")
        wait_for("Painted 8 items")
        wait_for("[world] Recovery saved")
        assert pointer.read_text().strip() == base.name
        recovery = project / "recovery/black-gate-editor.world"
        assert recovery.read_text().count("prop 0 base:338") == 8
        send("Escape 639,389 i Shift_L+g 806,535 click Escape k n d e c k Return k")
        wait_for("Sampled Lit light source")
        wait_for("Created deck")
        send("Control_L+z Control_L+z Control_L+z Control_L+s")
        wait_for("World saved")
        blank = (worlds / pointer.read_text().strip()).read_text()
        assert "prop " not in blank and '"deck"' not in blank
        send("Control_L+y Control_L+y Control_L+y Control_L+s")
        wait_for("World saved", 2)
        restored = (worlds / pointer.read_text().strip()).read_text()
        assert restored.count("prop 0 base:338") == 9 and '"deck"' in restored
        assert "501 2521 0 3" in restored
        send(
            "Control_L+z Alt_L+q Escape w 383,149 click 296,226 click t e s t 312,273 click n o r a 214,452 click 398,453 click 761,361 click 809,453 click"
        )
        wait_for("Check complete")
        send("Escape 801,527 click")
        wait_for("World saved", 3)
        info = (worlds / "test.world").read_text()
        assert info.startswith("RELIT-WORLD 8 black-gate")
        assert 'info "test" "nora" "" "" 1 489 2514 9 ' in info
        assert info.count("picture ") == 60
        assert not recovery.with_suffix(".world.pending").exists()
    # Simulate interruption after the last automatic write. The snapshot
    # should become a recoverable copy, leaving the launch choice untouched.
    recovery.with_suffix(".world.pending").write_text("unsaved\n")
    with editor(project, env, launch) as wait_for:
        wait_for("World loaded   /   test.world")
        wait_for("Recovered unsaved work in")
        assert (
            worlds / "Recovered.world"
        ).exists() and pointer.read_text().strip() == "test.world"
        wait_for("[dev] over 489 2514")
        send("Pause m 562,356 down 844,487 up 460,732 click l a m p s Return")
        wait_for("Prefab saved")
        assert (worlds / "lamps.prefab").read_text().count("prop 0 base:338") == 8
        send(
            "u 240,310 click 899,510 r Return Escape Control_L+z Control_L+y Control_L+s"
        )
        wait_for("Selection placed")
        wait_for("World saved")
        assert (worlds / pointer.read_text().strip()).read_text().count(
            "prop 0 base:338"
        ) == 17
    assert base.read_text() == original
    print(
        "Item painting, eyedropper, snap, cross-layer undo, recovery, project preview, rotated prefabs and reload passed."
    )


def multi_select_smoke(project):
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    # Two raised cannonballs on the battlements. One already has an override,
    # the other still comes directly from Black Gate.
    (worlds / "Battery.world").write_text(
        'RELIT-WORLD 6 black-gate\nlayer 1 0 1 "Battery"\n'
        "prop 0 base:703 0 1 589 2475 2 0 1 589 2475 2 0\nend\n"
    )
    pointer.write_text("Battery.world\n")
    launch = world.parents[2] / "blackgate-world" / "editor.sh"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; tp 584 2476 0; time 9 56; wait 400; over 589 2475",
    )
    with editor(project, env, launch) as wait_for:
        wait_for("[dev] over 589 2475")
        send("Pause m 634,340 click 659,364 click 659,364 click")
        wait_for("Area selected   /   1 object   /", 2)
        wait_for("Area selected   /   2 objects")
        send("654,350 shiftdown down 668,378 up shiftup")
        wait_for("Area selected   /   2 objects", 2)
        send("Escape m 622,324 down 669,379 up")
        wait_for("Area selected   /   2 objects", 3)
        send("460,729 click b a l l Return")
        wait_for("Prefab saved")
        assert (worlds / "ball.prefab").read_text().count("prop 0 base:703 0 0 1 ") == 2
        send("Return Up Up Up Return Control_L+s")
        wait_for("Selection moved")
        wait_for("World saved")
        moved = pointer.read_text().strip()
        data = (worlds / moved).read_text()
        assert "prop 0 base:703 0 1 589 2475 2 0 1 589 2472 2 0" in data
        assert "prop 0 base:703 0 1 590 2476 2 0 1 590 2473 2 0" in data
        send("Control_L+z 634,340 click shiftdown 659,364 click shiftup")
        wait_for("Area selected   /   2 objects", 4)
        send("Delete Control_L+z Control_L+y Control_L+s")
        wait_for("Selection removed")
        wait_for("Layer change redone")
        wait_for("World saved", 2)
        deleted = (worlds / pointer.read_text().strip()).read_text()
        assert "prop 0 base:703 0 1 589 2475 2 0 0" in deleted
        assert "prop 0 base:703 0 1 590 2476 2 0 0" in deleted
    pointer.write_text(moved + "\n")
    with editor(project, env, launch) as wait_for:
        wait_for("World loaded   /   " + moved)
        wait_for("[dev] over 589 2475")
        send("Pause m 620,243 down 670,300 up")
        wait_for("Area selected   /   2 objects")
        # Duplicating originals must create fresh additions. A subsequent
        # mixed selection must remove all four as one undoable edit.
        send("Control_L+d 717,356 click Escape Control_L+s")
        wait_for("Selection placed")
        wait_for("World saved")
        mixed = (worlds / pointer.read_text().strip()).read_text()
        assert mixed.count("prop 0 base:703 0 0 1 ") == 2
        assert mixed.count("prop 0 base:703 0 1 ") == 2
        send("m 620,240 down 720,352 up")
        wait_for("Area selected   /   4 objects")
        send("Delete Control_L+z Control_L+s")
        wait_for("Layer change undone")
        wait_for("World saved", 2)
        assert (worlds / pointer.read_text().strip()).read_text().count(
            "prop 0 base:703 "
        ) == 4
    print(
        "Group clicks, additive drag, raised originals, prefab, move, remove, undo, redo and reload passed."
    )


def prefab_smoke(project):
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    (worlds / "Village.world").write_text(
        'RELIT-WORLD 6 black-gate\nlayer 1 0 1 "Village"\nend\n'
    )
    pointer.write_text("Village.world\n")
    launch = world.parents[2] / "blackgate-world" / "editor.sh"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; tp 489 2514 0; time 9 0; wait 400; tp 489 2514 0; wait 400; over 489 2514",
    )
    with editor(project, env, launch) as wait_for:
        wait_for("[dev] over 489 2514")
        send("Pause d 829,658 click 414,661 click 711,566 click 925,555 click Escape")
        wait_for("House built")
        # Use the visible Group select button. project_smoke covers the M shortcut.
        send("921,734 click 582,202 down 970,601 up 460,729 click f a r m Return")
        wait_for("Prefab saved")
        original = (worlds / "farm.prefab").read_text()
        assert original.count("floor 0 ") == 144 and original.count("prop 0 ") == 36
        send("Escape Control_L+z u 213,301 click 925,555 r Return Escape Control_L+s")
        wait_for("Selection placed")
        wait_for("World saved")
        rotated = (worlds / pointer.read_text().strip()).read_text()
        assert rotated.count("floor 0 ") == 144 and rotated.count("prop 0 ") == 36
        assert "prop 0 base:376 " in rotated
        assert all(
            row.endswith(" 2 1")
            for row in rotated.splitlines()
            if row.startswith("prop 0 base:435 ")
        )
        send("w 384,152 click 801,451 click")
        result = wait_for("Check complete")
        assert "Check complete   /   0 warnings" in result, result[-600:]
        send("Escape Escape Escape")
    with editor(project, env, launch) as wait_for:
        wait_for("World loaded   /   " + pointer.read_text().strip())
        wait_for("[dev] over 489 2514")
    print(
        "Furnished prefab, rotated walls, sconces, floor, world checks and reload passed."
    )


def village_smoke(project):
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    pointer.write_text("test.world\n")
    (worlds / "test.world").write_text(
        'RELIT-WORLD 6 black-gate\nlayer 1 0 1 "Village"\nend\n'
    )
    launch = world.parents[2] / "blackgate-world" / "editor.sh"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; time 9 0; tp 489 2514; wait 400; tp 489 2514; wait 400; over 489 2514",
    )
    with editor(project, env, launch) as wait_for:
        wait_for("[dev] over 489 2514")
        send("Pause")
        wait_for("[editor] World paused")
        for plan in range(16):
            card = ("300,321", "700,321", "300,515", "700,515")[plan % 4]
            send(
                "d 829,658 "
                + "click " * (plan // 4)
                + card
                + " click 1010,541 click Escape"
            )
            wait_for("House built", plan + 1)
            if plan < 15:
                send("Control_L+z")
                wait_for("[editor] Undone", plan + 1)
        send("Control_L+z Control_L+y Control_L+s")
        wait_for("World saved")
        data = (worlds / pointer.read_text().strip()).read_text()
        assert data.count("floor 0 ") == 256
        assert data.count("prop 0 base:270 ") == 3
        assert data.count("prop 0 base:696 ") == 2
        assert data.count("prop 0 base:435 ") == 4
        assert "base:27 14" in data
        assert len(re.findall(r"^prop 0 base:(?:962|963) ", data, re.M)) == 16
    with editor(project, env, launch) as wait_for:
        wait_for("World loaded")
        wait_for("[dev] over 489 2514")
    print(
        "All 16 Black Gate building plans, undo, redo and furnished manor reload passed."
    )


def house_site_smoke(project):
    """The clearing east of the village has grass variants and a protected egg."""
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    pointer.write_text("test.world\n")
    (worlds / "test.world").write_text(
        'RELIT-WORLD 6 black-gate\nlayer 1 0 1 "Clearing"\nend\n'
    )
    launch = world.parents[2] / "blackgate-world" / "editor.sh"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; tp 573 2457 0; time 9 56; wait 400; tp 573 2457 0; wait 400; over 567 2455",
    )
    with editor(project, env, launch) as wait_for:
        wait_for("[dev] over 567 2455")
        send("Pause d 300,321 click 805,525 click")
        # The Avatar and companions stand on the plot. Either can block it first.
        wait_for("S finds a clear site")
        send("414,430 click")
        wait_for("Trigger egg at 567, 2455")
        send("805,525 s")
        log = wait_for("Clear site at")
        assert "House built" not in log
        send("Return Escape Control_L+z Control_L+y Control_L+s")
        wait_for("World saved")
        data = (worlds / pointer.read_text().strip()).read_text()
        assert "base:46 " in data and "base:121 " in data
        assert data.count("floor 0 ") == 144
        assert "floor 0 573 2457 " not in data and "floor 0 567 2455 " not in data
        assert data.count("prop 0 base:371 ") == data.count("prop 0 base:345 ") == 4
    with editor(project, env, launch) as wait_for:
        wait_for("World loaded")
        wait_for("shape 275:4 'Egg' at 567,2455,0")
    print(
        "House site search, Avatar and egg protection, rocky and sandy grass reload passed."
    )


def enemy_rug_smoke(project):
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    pointer.write_text("test.world\n")
    (worlds / "test.world").write_text(
        'RELIT-WORLD 6 black-gate\nlayer 1 0 1 "Encounter"\nend\n'
    )
    launch = world.parents[2] / "blackgate-world" / "editor.sh"
    inbox = project / "commands"
    inbox.touch()
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_INBOX=str(inbox),
        # The editor stays closed during a tactical pause, which the ghost would start.
        EXULT_DEV_SCRIPT="tactical off; wait 350; time 9 0; tp 489 2514; wait 400; tp 489 2514; wait 400; over 489 2514",
    )
    with editor(project, env, launch) as wait_for:
        wait_for("[dev] over 489 2514")
        send(
            "Pause Shift_L+a 210,315 click 716,472 click Escape Control_L+z Control_L+y"
        )
        wait_for("Ghost placed")
        wait_for("[editor] Redone")
        send("j 619,505 click 212,190 click")
        wait_for("[eggs] Library")
        send("555,140 click g h o s t Return")
        wait_for("Selected Ghost #337:0")
        send("Return")
        wait_for("Egg enabled at 494, 2520")
        send("l 802,657 click 285,308 click 538,240 down 732,354 up Escape")
        wait_for("Crimson fringe   /   60 tiles painted")
        send(
            "l 802,657 click click 285,308 click 538,240 down 732,354 up Escape Control_L+z Control_L+y Control_L+s"
        )
        wait_for("Ruby diamond   /   60 tiles painted")
        wait_for("World saved")
        data = (worlds / pointer.read_text().strip()).read_text()
        assert "enemy 0 base:337 0 0 1 497 2518 0 0 3" in data
        assert '32833 100 6 0 337 0 ""' in data
        assert data.count("base:58 ") == 60
        assert set(map(int, re.findall(r"base:58 (\d+)", data))) == set(range(16, 25))
        # Leave the direct placement in the saved version, but remove it
        # from this run so combat cannot interrupt the walk onto the pad.
        send("678,426 Delete")
        wait_for("Ghost removed")
        send("624,492 click click 385,612 click")
        wait_for("Walking onto pad at 494, 2520")
        with inbox.open("a") as out:
            print("wait 1800\neggs 12\nnear 12", file=out)
        wait_for("shape 337 'ghost' x1 prob 100 avatar_footpad hatched")
        wait_for("1 x shape 337 'ghost'")
    env["EXULT_DEV_SCRIPT"] = (
        "wait 350; time 9 0; tp 489 2514; wait 400; near 14; eggs 12"
    )
    with editor(project, env, launch) as wait_for:
        wait_for("World loaded")
        wait_for("1 x shape 337 'ghost'")
        wait_for("shape 337 'ghost' x1 prob 100 avatar_footpad auto_reset -> fresh")
    print("Direct hostile, ghost egg, fitted rugs and world reload passed.")


def package_smoke(project, packages):
    """Exercise both menu paths from a single package on the private display."""
    setup = world.parents[2] / "exult.cfg"
    game = Path(ET.parse(setup).findtext("disk/game/blackgate/path"))
    env = {
        k: v for k, v in os.environ.items() if not k.startswith(("RELIT_", "EXULT_"))
    }
    inbox = project / "commands"
    inbox.touch()
    env.update(
        HOME=str(project),
        XDG_DATA_HOME=str(project / "data"),
        SDL_AUDIO_DRIVER="dummy",
        SDL_VIDEO_DRIVER="x11",
        EXULT_DEV_SCRIPT="wait 400; over 1074 2220",
        EXULT_DEV_INBOX=str(inbox),
    )
    state = project / "data/BritanniaRelit"
    library = state / "saves/WorldBuilder"

    folder = "BritanniaRelit-Linux-x86_64"
    with tarfile.open(packages / (folder + ".tar.gz")) as archive:
        assert all(member.name.split("/")[0] == folder for member in archive)
        archive.extractall(project, filter="data")
    player = project / folder
    assert not (player / "WorldBuilder").exists()
    with editor(project, env, command=[player / "BritanniaRelit", game]) as wait_for:
        wait_for("[world] Player library")
        # Click World Builder below Journey Onward on the fresh Black Gate menu.
        time.sleep(3)
        send("510,563 click")
        wait_for("[world] Opened World Builder")
        wait_for("campaign artwork only")
        send(
            "Escape Pause b Control_L+f c h a i r Return 435,527 r Left Return Escape Control_L+s"
        )
        log = wait_for("[editor] World saved")
        assert "Set 873:1" in log
    assert not list((state / "gamedat").iterdir())
    pointer = library / "CURRENT-black-gate"
    name = pointer.read_text().strip()
    file = library / "worlds" / name
    saved = file.read_bytes()
    assert b"base:873" in saved
    # Reuse the same executable for the ordinary campaign.
    config = state / "relit.cfg"
    tree = ET.parse(config)
    gameplay = tree.find("gameplay")
    assert gameplay.findtext("combat/mode") == "tactical"
    if gameplay.find("skip_intro") is None:
        ET.SubElement(gameplay, "skip_intro")
    gameplay.find("skip_intro").text = "yes"
    tree.write(config)
    env.update(RELIT_OPEN_WORLDS="1", RELIT_BUILD_LIBRARY="1", RELIT_LAYER_PLAY="0")
    with editor(
        project,
        env,
        command=[player / "exult", "-c", config, "--fov", "--nomenu"],
        cwd=player,
    ) as wait_for:
        wait_for("[world] Player library")
        wait_for("[world] Prepared 18 carpet designs")
        send("Shift_L+F8 Control_L+l 440,308 click 842,308 click Escape")
        log = wait_for("Player layer   /   World edits hidden")
        assert "Set 873:1" in log and "Opened World Builder" not in log
        assert file.read_bytes() == saved and pointer.read_text().strip() == name
        file.rename(project / "detached.world")
        inbox.write_text("saveload\n")
        wait_for("Restored game save's world")
        send("Control_L+k 842,308 click 281,266 click Escape")
        log = wait_for("Base world restored")
        assert "World edits visible" in log and log.count("Set 873:1") == 2
        assert not file.exists() and pointer.read_text().strip() == name
        # A fresh profile should pause when unnumbered monsters target the party.
        inbox.write_text(
            "avatar; tp 2760 1405 0; time 13; wait 600; tactical report; "
            "spawn 528 2; wait 5000; tactical report; tactical resume\n"
        )
        log = wait_for("[dev] tactical resume")
        before, after = log.split("[dev] spawn 528 2")
        assert "mode tactical combat 0 paused 0" in before
        # The default prompts cover contact, injury, incapacity and tasks
        # requiring intervention. Routine kills and spells stay in real time.
        for key in ("enemy_sighted", "member_ready", "member_hurt", "member_down", "out_of_ammo"):
            assert f"[tactical] trigger {key} on" in before
        for key in ("spell_done", "target_slain"):
            assert f"[tactical] trigger {key} off" in before
        assert "enemy skeleton npc -1" in after
        assert "mode tactical combat 1 paused 1" in after and "reason 'Enemy sighted'" in after
    print(
        "Integrated World Builder, shared library, player visibility, detached save, Original and tactical combat passed."
    )


def pause_smoke(project):
    """Stop a real walk, edit and save while paused, then resume normally."""
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    pointer.write_text("test.world\n")
    (worlds / "test.world").write_text(
        """RELIT-WORLD 6 black-gate
layer 1 0 1 "Bridge"
egg 0 base:275 0 0 1 938 1253 0 0 32833 100 2820 0 537 0 ""
end
"""
    )
    inbox = project / "commands"
    inbox.touch()

    def command(cmd):
        with inbox.open("a") as out:
            print(cmd, file=out)

    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_INBOX=str(inbox),
        EXULT_DEV_SCRIPT="wait 350; time 9 0; tp 936 1255; wait 400; over 938 1253",
    )
    launch = world.parents[2] / "blackgate-world" / "editor.sh"
    with editor(project, env, launch) as wait_for:
        wait_for("[dev] over 938 1253")
        send("m 775,33 click")
        wait_for("[editor] World paused")
        command("status\nwalkto 940 1251 0")
        wait_for("[dev] walkto")
        send("refocus Escape 570,307 click click 150,612 click")
        wait_for("Egg muted at 938, 1253")
        send("570,307 click click 150,612 click Control_L+s")
        wait_for("World saved")
        assert (
            "32833 100 2820 0 537 0"
            in (worlds / pointer.read_text().strip()).read_text()
        )
        command("wait 1800\nstatus\neggs 12")
        log = wait_for("avatar_footpad auto_reset -> fresh")
        times = re.findall(r"time (\d+:\d+), avatar at 936 1255 0", log)
        assert len(times) == 2 and times[0] == times[1]
        send("775,33 click")
        wait_for("[editor] World resumed")
        command("wait 1600\neggs 12")
        wait_for("shape 537 'wolf' x1 prob 100 avatar_footpad hatched")
        send("Pause")
        wait_for("[editor] World paused", 2)
        command("status\nwalkto 936 1255 0")
        wait_for("[dev] walkto", 2)
        send("936,33 click")
        command("wait 1800\nstatus")
        # The spawned wolf can force a different return path. Check for
        # progress toward the destination instead of a specific footfall.
        log = wait_for(", avatar at ", 4)
        positions = re.findall(r", avatar at (\d+) (\d+) (\d+),", log)
        before, after = [
            max(abs(int(x) - 936), abs(int(y) - 1255), int(z))
            for x, y, z in positions[-2:]
        ]
        assert after < before and after <= 1, positions
    print("Editor pause, editing, saving, resume, wolf pad and return to play passed.")


def wolf_pad_smoke(project):
    """Change a muted teleport at the Britain bridge into a live wolf pad."""
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    (project / "CURRENT-black-gate").write_text("bridge.world\n")
    (worlds / "bridge.world").write_text(
        """RELIT-WORLD 6 black-gate
layer 1 0 1 "Bridge triggers"
egg 0 base:275 0 0 1 938 1253 0 0 32839 100 16383 35207 0 1 ""
end
"""
    )
    inbox = project / "commands"
    inbox.touch()
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_INBOX=str(inbox),
        EXULT_DEV_SCRIPT="wait 350; time 9 0; tp 936 1255; wait 400; over 938 1253",
    )
    launch = world.parents[2] / "blackgate-world" / "editor.sh"
    with editor(project, env, launch) as wait_for:
        wait_for("[dev] over 938 1253")
        send("570,307 click click 71,561 click 211,189 click")
        wait_for("[eggs] Library")
        send("680,141 click 588,450 click")
        wait_for("Selected Wolf #537:0")
        send("Return")
        wait_for("Egg muted at 938, 1253")
        send("570,307 click click 150,612 click")
        wait_for("Egg enabled at 938, 1253 lift 0 spawn #537")
        with inbox.open("a") as out:
            print("eggs 12", file=out)
        wait_for("shape 537 'wolf' x1 prob 100 avatar_footpad auto_reset -> fresh")
        # Use the inspector, not a forced hatch or teleport. The Avatar must
        # enter the exact tile, and a real actor must exist beside the pad.
        send("570,307 click click 385,612 click")
        wait_for("Walking onto pad at 938, 1253")
        with inbox.open("a") as out:
            print("wait 1800\nstatus\nnear 12\neggs 12", file=out)
        log = wait_for("shape 537 'wolf' x1 prob 100 avatar_footpad hatched")
        assert "avatar at 938 1253 0" in log
        assert "1 x shape 537 'wolf'" in log
        assert "survivors: 0 of 1 slain, 1 about" in log


def egg_smoke(project):
    project.mkdir()
    launch = world.parents[2] / "blackgate-world"
    pointer = project / "CURRENT-black-gate"
    inbox = project / "commands"
    inbox.touch()
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_INBOX=str(inbox),
        EXULT_DEV_SCRIPT=EGG_STARTUP,
    )

    def command(cmd):
        with inbox.open("a") as out:
            print(cmd, file=out)

    def saved():
        return (project / "worlds" / pointer.read_text().strip()).read_text()

    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("[dev] over 903 1417")
        send("j 625,452 click Escape")
        # Use the menu to create a teleport, then change its destination.
        send(
            "261,35 click 300,448 click 625,452 click 211,223 click 406,382 click Return"
        )
        wait_for("Target 903, 1419 lift 0")
        wait_for("Egg enabled at 907, 1420")
        send(
            "624,436 click click 71,557 click 698,342 click 9 0 3 703,381 click 1 4 1 9 Return"
        )
        wait_for("Egg enabled at 907, 1420", 2)
        send("624,436 click click 148,557 click Control_L+s")
        wait_for("World saved")
        assert saved().startswith("RELIT-WORLD 6 black-gate")
        assert saved().count("egg 0 ") == 1
        assert '32839 100 16383 35719 0 1 ""' in saved()
        command("hatch 907 1420 0 must")
        wait_for("hatch: 0 eggs at 907 1420")
        send("510,33 click 68,383 click click")
        wait_for("1 locations, 0 settings   /   Eggs")
        send("Escape 510,33 click")
        command("tp 936 1255\nwait 400\nover 936 1255")
        wait_for("[dev] over 936 1255")
        send("547,384 click click 149,615 click Control_L+s")
        wait_for("Egg muted at 936, 1255")
        wait_for("World saved", 2)
        assert saved().count("egg 0 ") == 2

    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("[dev] over 903 1417")
        command("hatch 907 1420 0 must")
        wait_for("hatch: 0 eggs at 907 1420")
        send("624,436 click click 148,557 click")
        wait_for("Egg enabled at 907, 1420")
        command("tp 936 1255")
        command("hatch 936 1255 0")
        wait_for("hatch: 0 eggs at 936 1255")
        # Edit a guard's schedule, then restore its original record.
        send(
            "521,359 click click 71,611 click 737,457 click 1 1 816,144 click Return Control_L+s"
        )
        wait_for("World saved")
        assert '129 100 2820 946 0 0 ""' in saved()
        send("521,359 click click 243,611 click Control_L+z Control_L+y Control_L+s")
        wait_for("World saved", 2)
        assert saved().count("egg 0 ") == 1
        assert "936 1255" not in saved()
        command("hatch 936 1255 0")
        wait_for("hatch: 1 eggs at 936 1255")
        command("saveload")
        wait_for("saveload done")
        wait_for("World loaded", 2)
        command("tp 907 1420")
        command("hatch 907 1420 0 must")
        wait_for("hatch: 1 eggs at 907 1420")
        wait_for("Should teleport to map -1, (903, 1419)")
    # Runtime one-shot progress belongs to the game save. Opening the
    # authored world again must still start with an unused egg.
    pointer.write_text("Once.world\n")
    once = """RELIT-WORLD 6 black-gate
layer 1 0 1 "One-shot"
egg 0 base:275 0 0 1 907 1420 0 0 33096 100 2563 0 0 0 ""
end
"""
    (project / "worlds" / "Once.world").write_text(once)
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("[dev] over 903 1417")
        command("hatch 907 1420 0 must")
        wait_for("hatch: 1 eggs at 907 1420")
        command("hatch 907 1420 0 must")
        wait_for("hatch: 0 eggs at 907 1420")
        command("saveload")
        wait_for("World loaded   /   Once.world", 2)
        command("hatch 907 1420 0 must")
        wait_for("hatch: 0 eggs at 907 1420", 2)
    assert saved() == once
    print(
        "Custom and original eggs, mute, travel, restore, one-shot and save reload passed."
    )


def change_map_smoke(project):
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    pointer.write_text("start.world\n")
    data = """RELIT-WORLD 5 black-gate
layer 1 0 1 "Lamps"
prop 0 base:889 0 0 1 898 1412 0 0
prop 0 base:873 0 0 1 1079 2217 0 1
height 0 1111 2215 5
height 0 1112 2215 6
layer 0 0 0 "Hidden"
prop 0 base:873 0 0 1 900 1420 0 1
end
"""
    (worlds / "start.world").write_text(data)
    launch = world.parents[2] / "blackgate-world"
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_SCRIPT="wait 350; tpe 903 1417; wait 400; over 903 1417",
    )
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("[dev] over 903 1417")
        # Move the manager, roll it up, restore it and open the map there.
        send("w 185,153 down 235,83 up 156,81 click Control_L+space 585,84 click")
        wait_for("[changes] 3 locations")
        # Drag the map and click the relocated Trinsic pin. Reset the layout
        # after stepping back to the terrain edit.
        send("243,151 down 293,226 up 293,550 click Return")
        wait_for("[changes] Visited 1079, 2217")
        send("Left")
        wait_for("[changes] Visited 1111, 2215")
        send("750,718 click Control_L+Shift_L+space")
        wait_for("[changes] Returned 903, 1417 from 903, 1417")
        send("520,152 click")
        wait_for("[changes] 0 locations")
        # Comparing against Original must only stage a temporary preview.
        send("167,151 click 330,441 click 700,152 click Return")
        wait_for("[changes] Visited 898, 1412")
        send("Escape")
        wait_for("[world] Preview reverted")
        wait_for("[changes] Returned 903, 1417 from 903, 1417", count=2)
        send("Escape Escape Escape")
        # A fresh brush stroke must appear against the file and disappear on undo.
        send("h 516,457 click Escape w 535,154 click 520,152 click")
        log = wait_for("[changes]", count=5)
        assert not log.split("[changes]")[-1].startswith(" 0 locations")
        send("Escape Escape Control_L+z w 535,154 click 520,152 click")
        wait_for("[changes] 0 locations", count=2)
        send("Escape Escape")
    assert pointer.read_text().strip() == "start.world"
    assert (worlds / "start.world").read_text() == data
    print("Map pins, terrain grouping, jumps, Back and preview passed.")


def manager_smoke(project):
    project.mkdir()
    launch = world.parents[2] / "blackgate-world"
    worlds = project / "worlds"
    pointer = project / "CURRENT-black-gate"
    prefs = project / "START-black-gate"
    inbox = project / "commands"
    inbox.touch()
    env = dict(
        os.environ,
        SDL_AUDIO_DRIVER="dummy",
        EXULT_DEV_INBOX=str(inbox),
        EXULT_DEV_SCRIPT="wait 350; tp 1111 2215; wait 400; terrain at 1111 2215",
    )

    def command(cmd):
        with inbox.open("a") as out:
            print(cmd, file=out)

    def play(expected=None):
        # A cold renderer can spend the entire initial wait compiling shaders.
        # Query the terrain only once the selected world is running.
        with editor(project, dict(env, EXULT_DEV_SCRIPT="wait 350"), launch / "play.sh") as wait_for:
            wait_for("[world] black-gate   /   campaign artwork only")
            if expected:
                wait_for("World loaded   /   " + expected)
            command("terrain")
            return wait_for("raised; hills")

    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("terrain corner 1111,2215")
        command("terrain hills 36; terrain bold")
        wait_for("terrain bold, raised; hills 36")
        send(
            "h 510,454 click Escape p 495,426 click Escape w 519,540 click v a l e Return"
        )
        wait_for("World saved   /   vale.world")
        data = (worlds / "vale.world").read_text()
        assert (
            "setting terrain 3 1 36 " in data
            and "height 0 " in data
            and "texture 0 " in data
        )
        assert not prefs.exists()
        # A regular world save updates editor resume, never normal play.
    assert "hills 32 " in play()
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("terrain corner 1111,2215")
        wait_for("World loaded   /   vale.world")
        send("w 540,258 click 365,544 click")
        wait_for("play My default, default vale.world")
        # Each startup row has explicit choices. They must not change the open world.
        send("285,301 click 285,401 click")
        assert prefs.read_text().strip() == '0 0 "vale.world"'
        send("550,301 click 776,401 click")
        assert prefs.read_text().strip() == '2 1 "vale.world"'
        assert pointer.read_text().strip() == "vale.world"
        send("Escape 172,440 click 147,246 click 135,544 click r i d g e Return")
        wait_for("Exported ridge.terrain")
        terrain = (worlds / "ridge.terrain").read_text()
        assert (
            "setting terrain" in terrain
            and "setting look" not in terrain
            and "height 0 " in terrain
        )
        send("172,440 click 602,442 click 162,541 click m i s t Return")
        wait_for("Exported mist.look")
        look = (worlds / "mist.look").read_text()
        assert (
            "setting look" in look
            and "setting weather" in look
            and "height 0" not in look
        )
        assert pointer.read_text().strip() == "vale.world"
        # Restore Original and preview only heights. Reverting leaves no
        # textures, settings or heights behind, even after saving again.
        send(
            "330,441 click 810,540 click w 665,210 click 505,300 click 158,542 click 224,210 click 170,316 click 693,544 click Escape"
        )
        wait_for("Preview reverted")
        send("Escape Escape 519,540 click p l a i n Return")
        wait_for("World saved   /   plain.world")
        plain = (worlds / "plain.world").read_text()
        assert (
            "setting terrain 2 1 32 " in plain
            and "height 0" not in plain
            and "texture 0" not in plain
        )
        send(
            "w 665,210 click 505,300 click 158,542 click 224,210 click 170,316 click 693,544 click 694,718 click"
        )
        wait_for("Applied selection")
        send(
            "w 172,440 click 440,245 click 481,245 click Escape Escape h 515,457 click"
        )
        wait_for("Group hidden or locked")
        send("Escape w 519,540 click h i l l Return")
        wait_for("World saved   /   hill.world")
        saved = (worlds / "hill.world").read_text()
        assert (
            "groups 7 7" in saved and "height 0" in saved and "texture 0" not in saved
        )
        assert "setting terrain 2 1 32 " in saved
        assert (
            pointer.read_text().strip() == "hill.world"
            and prefs.read_text().strip() == '2 1 "vale.world"'
        )
    assert "terrain bold, raised; hills 36" in play("vale.world")
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("World loaded   /   hill.world")
        wait_for("terrain corner 1111,2215")
        # A different file with the same name must not silently win.
        (worlds / "hill.world").write_text(plain)
        command("saveload")
        wait_for("Choose saved or current version")
        send("314,449 click")
        wait_for("Restored game save's world")
        send("w 519,540 click s n a p Return")
        wait_for("World saved   /   snap.world")
        assert (worlds / "snap.world").read_text() == saved
        # Invalid settings must fail before changing the running map.
        (worlds / "invalid.world").write_text(
            saved.replace("setting terrain 2 ", "setting terrain 9 ")
        )
        send("w 843,259 click")
        wait_for("Invalid terrain settings")
        assert pointer.read_text().strip() == "snap.world"
        send("Escape")
    assert prefs.read_text().strip() == '2 1 "vale.world"'
    print(
        "Explicit defaults, selective preview, terrain and look exports, group flags and game snapshots passed."
    )


def stack_smoke(project):
    worlds = project / "worlds"
    worlds.mkdir(parents=True)
    pointer = project / "CURRENT-black-gate"
    launch = world.parents[2] / "blackgate-world"
    env = dict(
        os.environ, SDL_AUDIO_DRIVER="dummy", EXULT_DEV_SCRIPT="wait 400; pick 510 401"
    )
    source = worlds / "stack.world"
    source.write_text(
        """RELIT-WORLD 2 black-gate
layer 1 0 0 "Below"
floor 0 1074 2216 base:24 0 base:27 0
prop 0 base:889 0 1 1084 2220 0 0 1 1082 2220 0 0
prop 0 base:873 0 0 1 1079 2217 0 0
layer 1 0 1 "Above"
floor 0 1074 2216 base:24 0 base:24 1
prop 0 base:889 0 1 1084 2220 0 0 0
end
"""
    )
    pointer.write_text(source.name + "\n")
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("World loaded   /   stack.world")
        time.sleep(0.9)
        send("k Tab space")
        result = wait_for("Above hidden")
        assert "Set 889:0 at 1082,2220" in result and "Remove 873:" not in result
        send("Tab k Control_L+f 8 7 3 Return 350,450 click Escape")
        wait_for("Above is hidden")
        send("k space 745,239 click k Control_L+f 8 7 3 Return 350,450 click Escape")
        wait_for("Above is locked")
        send("k 745,239 click Control_L+Down Control_L+Up 879,323 click")
        result = wait_for("Merged into Below")
        assert result.count("Set 889:0 at 1082,2220") == 2, result[-1800:]
        send("Control_L+s")
        wait_for("World saved")
        merged = (worlds / pointer.read_text().strip()).read_text()
        assert merged.count("layer ") == 1 and merged.count("floor ") == 1
        assert (
            merged.count("base:889") == 1
            and "1082 2220" not in merged
            and "base:27" not in merged
        )
        send("Control_L+z Control_L+y Control_L+z Control_L+d F2 t r i a l Return")
        wait_for("Renamed to trial")
        send("Delete Delete Control_L+z n d e c o r Return")
        wait_for("Created decor")
        send(
            "k 236,33 click 258,124 click Control_L+f 8 7 3 Return 350,450 click Escape k"
        )
        send("879,460 click e x p o r t Return")
        wait_for("Exported export.layer")
        exported = (worlds / "export.layer").read_text()
        assert (
            'layer 1 0 1 "decor"' in exported and exported.count("base:873") == 1
        ), exported
        assert pointer.read_text().strip() != "export.layer"
        send("879,420 click 746,259 click 810,540 click")
        wait_for("Added export.layer")
        send("Control_L+z 745,240 click Control_L+s k")
        wait_for("decor locked")
    saved = worlds / pointer.read_text().strip()
    data = saved.read_text()
    assert (
        data.count("layer ") == 4
        and data.count("base:873") == 2
        and data.count("floor ") == 3
    ), data
    assert 'layer 1 1 1 "decor"' in data and 'layer 0 0 0 "trial"' in data, data
    with editor(project, env, launch / "editor.sh") as wait_for:
        wait_for("World loaded   /   " + saved.name)
        time.sleep(0.9)
        send("Shift_L+F8 Control_L+k Down Down space")
        result = wait_for("Above hidden")
        assert "Set 889:0 at 1082,2220" in result
        send("space Down 887,362 click")
        wait_for("Sorted this layer into six editable categories")
        send("k")
    print(
        "Layer priority, visibility, lock, merge, history, export, import, editing, reload and split passed."
    )


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        if sys.argv[1:2] == ["--package"]:
            package_smoke(Path(folder), Path(sys.argv[2]).resolve())
            sys.exit(0)
        project_smoke(Path(folder) / "project")
        multi_select_smoke(Path(folder) / "multi")
        prefab_smoke(Path(folder) / "prefab")
        new_world_smoke(Path(folder) / "new_world")
        solo_smoke(Path(folder) / "solo")
        world_panels_smoke(Path(folder) / "panels")
        sidebar_smoke(Path(folder) / "sidebar")
        windows_smoke(Path(folder) / "windows")
        travel_map_smoke(Path(folder) / "travel_map")
        filtered_map_smoke(Path(folder) / "filtered_map")
        egg_picker_smoke(Path(folder) / "egg_picker")
        village_smoke(Path(folder) / "village")
        house_site_smoke(Path(folder) / "clearing")
        enemy_rug_smoke(Path(folder) / "enemy-rug")
        pause_smoke(Path(folder) / "pause")
        wolf_pad_smoke(Path(folder) / "wolf-pad")
        egg_smoke(Path(folder) / "eggs")
        change_map_smoke(Path(folder) / "changes")
        manager_smoke(Path(folder) / "manager")
        texture_smoke(Path(folder) / "texture")
        terrain_smoke(Path(folder) / "terrain")
        leveling_smoke(Path(folder) / "leveling")
        stack_smoke(Path(folder) / "stack")
        layers_smoke(Path(folder) / "layers")
        npc_movement_smoke(Path(folder) / "wander")
        routine_smoke(Path(folder) / "routine")
        original_wall_smoke(Path(folder) / "wall")
        character_smoke(Path(folder) / "people")
        smoke(Path(folder))
        building_smoke(Path(folder) / "build")
