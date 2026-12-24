#!/usr/bin/env python3
"""Open a private Relit editor session or play a copy of a saved version."""
import argparse
import fcntl
import os
from pathlib import Path
import shutil
import sys
import tempfile
import time


from relit_trim import install_dyes, install_tassels


locations = {
    "stable": (851, 1320),
    "britain": (1129, 1245),
    "bank": (1022, 1235),
    "castle": (903, 1073),
    "court": (936, 1076),
    "kitchen": (974, 1082),
    "moonglow": (2772, 1548),
}
root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("location", nargs="?", choices=list(locations))
parser.add_argument("--study", type=Path, required=True)
parser.add_argument("--project", type=Path, required=True)
parser.add_argument("--version", help='Start from a dated export, or "study"')
parser.add_argument("--play", action="store_true")
args = parser.parse_args()
study = args.study.resolve()
project = args.project.resolve()
binary = root / "build-editor/exult"
if not binary.is_file():
    sys.exit("Build the editor in " + str(binary.parent) + " first.")
if study == project or study in project.parents:
    sys.exit("Choose a project directory outside the study.")
project.mkdir(exist_ok=True, parents=True)
slot = "play" if args.play else "work"
lock = (project / (slot + ".lock")).open("a")
try:
    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
except BlockingIOError:
    sys.exit("This project is already open in that mode.")
os.set_inheritable(lock.fileno(), True)
current = project / "CURRENT"
version = args.version or (current.read_text().strip() if current.exists() else "study")
if not version or Path(version).name != version or version in (".", ".."):
    sys.exit("Invalid version name.")
seed = study if version == "study" else project / "exports" / version
if not (seed / "exult.cfg").is_file():
    sys.exit("Missing world at " + str(seed))
work = project / slot
# Never edit a published version in place. Keep the last working folder
# for crash recovery, including any ordinary play saves made there.
if work.is_symlink():
    sys.exit("Unrecognised working directory " + str(work))
resume_play = False
if work.exists():
    if not (work / ".relit-session").is_file():
        sys.exit("Unrecognised working directory " + str(work))
    resume_play = args.play and (work / ".relit-session").read_text().strip() == version
if not resume_play:
    with tempfile.TemporaryDirectory(dir=project) as temp:
        staged = Path(temp) / slot
        shutil.copytree(seed, staged, symlinks=True)
        (staged / ".relit-session").write_text(version + "\n")
        cfg = staged / "exult.cfg"
        text = cfg.read_text()
        for old in [study, project / "work", seed]:
            text = text.replace(str(old) + "/", str(work) + "/")
        cfg.write_text(text)
        os.environ.pop("RELIT_TASSELS", None)
        os.environ.pop("RELIT_RUG_DYES", None)
        if not args.play and install_tassels(staged, text):
            os.environ["RELIT_TASSELS"] = "1"
            if install_dyes(staged, text):
                os.environ["RELIT_RUG_DYES"] = "1"
        if work.exists():
            recovery = project / "recovery"
            recovery.mkdir(exist_ok=True)
            work.rename(recovery / (slot + "-" + str(time.time_ns())))
        staged.rename(work)
cfg = work / "exult.cfg"
os.environ["RELIT_HEIGHT_PATCH"] = str(work / "mods/Ultima6v1.3/patch/relit-heights.txt")
if args.play:
    os.environ.pop("RELIT_WORLD_PROJECT", None)
else:
    os.environ["RELIT_WORLD_PROJECT"] = str(project)
os.environ["LD_LIBRARY_PATH"] = (
    str(root / "deps/prefix/lib64") + ":" + os.environ.get("LD_LIBRARY_PATH", "")
)
location = args.location or (
    "stable" if version == "study" and not resume_play else None
)
if location:
    x, y = locations[location]
    first = (
        "avatar; enchant 22 0; pose 0 16; time 12 0; "
        if version == "study" and not resume_play
        else ""
    )
    os.environ["EXULT_DEV_SCRIPT"] = f"wait 75; {first}tpe {x} {y}; " + os.environ.get(
        "EXULT_DEV_SCRIPT", ""
    )
print("Opening", version, "in", work, flush=True)
os.chdir(work)
os.execv(
    binary, [str(binary), "-c", str(cfg), "--fov", "--mod", "Ultima6v1.3", "--nomenu"]
)
