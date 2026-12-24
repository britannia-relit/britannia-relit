#!/usr/bin/env python3
"""Open a disposable Relit game with persistent, selectable world files."""
import argparse
import fcntl
import os
from pathlib import Path
import re
import shutil
import struct
import sys
import xml.etree.ElementTree as ET

root = Path(__file__).resolve().parents[2]
run = root / "run"
remake = run / "ultima6/black-gate/world"
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument(
    "--project", type=Path, help="Directory for .world files and private game saves"
)
parser.add_argument(
    "--manager", action="store_true", help="Open the World Manager at startup"
)
parser.add_argument("--play", action="store_true", help="Start in play mode")
parser.add_argument(
    "--remake",
    action="store_true",
    help="Use the furnished remake instead of Black Gate",
)
parser.add_argument(
    "--version", help="Use a dated remake workshop export as the fixed starting world"
)
parser.add_argument("--base", action="store_true", help="Start with no changes")
parser.add_argument("--world", type=Path, help="Open a specific .world file")
parser.add_argument(
    "--from-game",
    action="store_true",
    help="Start from a copy of the current Black Gate gamedat",
)
args = parser.parse_args()
if (
    (args.version and not args.remake)
    or (args.remake and args.from_game)
    or (args.base and args.world)
):
    parser.error("Choose one starting world and a matching campaign.")
study = remake / "study"
if args.version:
    if not re.fullmatch(r"[0-9_-]+", args.version):
        parser.error("Expected a dated workshop version.")
    study = remake / "workshop/exports" / args.version
campaign = "remake-" + (args.version or "study") if args.remake else "black-gate"
project = (
    args.project or (remake / "layers" if args.remake else run / "blackgate-world")
).resolve()
binary = root / "build-editor/exult"
if not binary.is_file():
    sys.exit("Build World Builder with make -C ../build-editor exult first.")
folder = project / "worlds"
folder.mkdir(exist_ok=True, parents=True)
if args.world and not args.world.is_file():
    parser.error("World file not found.")
session = project / ("play" if args.play else "editor")
session.mkdir(exist_ok=True)
lock = (session / "session.lock").open("a")
try:
    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
except BlockingIOError:
    sys.exit("This project is already running in that mode.")
os.set_inheritable(lock.fileno(), True)
# Each run has fresh gamedat. Normal save slots and portable world files
# live outside this replaceable directory.
work = session / "runtime"
if work.exists():
    if work.is_symlink() or not (work / ".layer-runtime").is_file():
        sys.exit("Refusing to replace unrecognised folder " + str(work))
    shutil.rmtree(work)
work.mkdir()
(work / ".layer-runtime").touch()
saves = project / "saves" / campaign
saves.mkdir(parents=True, exist_ok=True)
cfg = work / "exult.cfg"
config = ET.parse(study / "exult.cfg" if args.remake else run / "exult.cfg")


def field(parent, key, value):
    node = parent.find(key)
    if node is None:
        node = ET.SubElement(parent, key)
    node.text = str(value)


disk = config.find("disk")
bg = disk.find("game/blackgate")
si = disk.find("game/serpentisle")
field(bg, "savegame_path", saves)
field(bg, "gamedat_path", work / "gamedat")
field(bg, "mods", work / "mods")
# Keep this run on the Black Gate archives, including the inventory display.
# Only the disposable configuration changes, never the installed game paths.
if si is not None:
    if not args.remake:
        field(si, "path", work / "si")
    field(si, "savegame_path", work / "si")
    field(si, "gamedat_path", work / "si/gamedat")
field(config.find("gameplay"), "skip_intro", "yes")
field(config.find("gameplay"), "skip_splash", "yes")
field(config.find("gameplay"), "cheat", "yes")
(work / "si").mkdir()
if args.remake:
    field(disk, "data_path", study / "runtime")
    shutil.copytree(study / "mods", work / "mods")
    shutil.copytree(study / "save/mods/Ultima6v1.3/gamedat", work / "gamedat")
    # Mod_manager derives GAMEDAT from SAVEGAME/mods, even if a different
    # gamedat path is configured for the underlying game. Split it per mode.
    mod_saves = session / "slots" / campaign
    state = mod_saves / "mods/Ultima6v1.3/gamedat"
    state.parent.mkdir(exist_ok=True, parents=True)
    if not state.is_symlink():
        state.symlink_to(work / "gamedat", target_is_directory=True)
    if state.resolve() != work / "gamedat":
        sys.exit("Unexpected campaign state path")
    field(bg, "savegame_path", mod_saves)
    if not args.version:
        os.environ["EXULT_DEV_SCRIPT"] = (
            "wait 75; avatar; enchant 22 0; pose 0 16; time 12 0; tpe 851 1320; "
            + os.environ.get("EXULT_DEV_SCRIPT", "")
        )
    patch = work / "mods/Ultima6v1.3/patch"
    os.environ["RELIT_HEIGHT_PATCH"] = str(patch / "relit-heights.txt")
else:
    os.environ.pop("RELIT_HEIGHT_PATCH", None)
    patch = work / "patch"
    patch.mkdir()
    field(bg, "patch", patch)
    (work / "mods").mkdir()
    if args.from_game:
        shutil.copytree(run / "blackgate/gamedat", work / "gamedat")
    else:
        (work / "gamedat").mkdir()
config.write(cfg, encoding="unicode")
# Only the temp patch receives carpet trim. Never change the game archives.
archive = patch / "shapes.vga"
if not archive.exists():
    header = bytearray(
        (Path(bg.findtext("path")) / "STATIC/SHAPES.VGA").read_bytes()[:128]
    )
    archive.write_bytes(header + bytes(8 * struct.unpack_from("<I", header, 84)[0]))
from relit_trim import install_dyes, install_tassels

os.environ.pop("RELIT_TASSELS", None)
os.environ.pop("RELIT_RUG_DYES", None)
if install_tassels(work, cfg.read_text(), archive):
    os.environ["RELIT_TASSELS"] = "1"
    if install_dyes(work, cfg.read_text(), archive):
        os.environ["RELIT_RUG_DYES"] = "1"
# Only the campaign's own library is active. Ignore any catalogue inherited
# from an older launcher and leave other game installations untouched.
os.environ.pop("RELIT_SI_CATALOG", None)
os.environ["RELIT_WORLD_PROJECT"] = str(project)
os.environ["RELIT_LAYER_BASE"] = campaign
if args.manager:
    os.environ["RELIT_OPEN_WORLDS"] = "1"
os.environ["RELIT_LAYER_START"] = (
    "-" if args.base else str(args.world.resolve()) if args.world else ""
)
os.environ["RELIT_LAYER_PLAY"] = "1" if args.play else "0"
os.environ["LD_LIBRARY_PATH"] = (
    str(root / "deps/prefix/lib64") + ":" + os.environ.get("LD_LIBRARY_PATH", "")
)
os.chdir(work)
print("World Builder", campaign, folder, flush=True)
opt = ["--mod", "Ultima6v1.3"] if args.remake else []
os.execv(binary, [str(binary), "-c", str(cfg), "--fov", *opt, "--nomenu"])
