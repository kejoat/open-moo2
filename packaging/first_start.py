# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The first start of a finished package, as far as a machine without a screen can make one (#2533).

    python3 -I packaging/first_start.py [--german] -- PROGRAM [ARGUMENTS]

Starts the program with a window of SDL's invisible driver, without game data and with folders of its own (one has an
umlaut in its name, as a user's name may), so nothing of the user's is touched. It must write its settings file and its small
log, open the import screen, draw it, and end by itself. A second start must keep a setting that was changed meanwhile.
Not covered: a window on a real screen, the automatic opening of the import screen, the AppImage by double click (FUSE).
Exit code 0 = all of it, 1 = what was missing is named.
"""
import argparse
import os
import subprocess
import sys
import tempfile
from pathlib import Path

LIMIT_S = 600  # only for a program that hangs
OPENED = "import screen: data folder"
CLOSED = "import screen closed without a game"


def start(command: list[str], work: Path, language: str) -> tuple[int, str]:
    """One start; gives back the exit code and what the program said."""
    env = os.environ | {"SDL_VIDEO_DRIVER": "dummy", "SDL_AUDIO_DRIVER": "dummy", "SDL_RENDER_DRIVER": "software"}
    for name in ("OPENMOO2_DATA_DIR", "OPENMOO2_CONFIG_DIR", "OPENMOO2_LOG", "SDL_VIDEODRIVER", "SDL_AUDIODRIVER"):
        env.pop(name, None)
    options = ["--import-screen", "--import-source", str(work / "no such game"), "--data", str(work / "data"),
               "--save-dir", str(work / "saves"), "--settings", str(work / "openmoo2.ini"), "--language", language,
               "--mute", "--window", "640x480", "--frames", "5", "--snap", str(work / "screen.png"), "--log", "app=info"]
    done = subprocess.run(command + options, cwd=work, env=env, stdin=subprocess.DEVNULL, capture_output=True, timeout=LIMIT_S,
                          creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    return done.returncode, (done.stdout + done.stderr).decode("utf-8", "replace")


def check(command: list[str], work: Path, language: str) -> list[str]:
    """What is wrong with the first two starts in the empty folder `work`."""
    faults = []
    settings, small_log, picture = work / "openmoo2.ini", work / "logs/openmoo2.log", work / "screen.png"
    for which in ("first", "second"):
        picture.unlink(missing_ok=True)
        code, said = start(command, work, language)
        if code != 0:
            return faults + [f"the {which} start ended with {code}:\n{said}"]
        for line in (OPENED, CLOSED):
            if line not in said:
                faults.append(f"the {which} start does not say '{line}':\n{said}")
        if not picture.is_file() or not picture.read_bytes().startswith(b"\x89PNG"):
            faults.append(f"the {which} start drew no import screen")
        # The program adds to the log of the start before.
        ends = small_log.read_text(encoding="utf-8", errors="replace").count("ends with code 0") if small_log.is_file() else 0
        if ends < (1 if which == "first" else 2):
            faults.append(f"the {which} start left no log {small_log.name} with its end")
        if not settings.is_file() or "[sound]" not in settings.read_text(encoding="utf-8"):
            return faults + [f"the {which} start left no settings file {settings.name}"]
        text = settings.read_text(encoding="utf-8")
        if which == "first":  # as a player does it, by hand
            settings.write_text(text.replace("[sound]", "[sound]\nmusic_volume = 37", 1), encoding="utf-8")
        elif "\nmusic_volume = 37" not in text:
            faults.append("the second start lost a setting of the player")
    return faults


def main(arguments: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--german", action="store_true", help="the screen in German")
    parser.add_argument("command", nargs="+", help="the program and its first arguments, after --")
    a = parser.parse_args(arguments)
    # A log that is still held must not turn a good start into a fault.
    with tempfile.TemporaryDirectory(prefix="openmoo2 Jörg ", ignore_cleanup_errors=True) as folder:
        faults = check(a.command, Path(folder).resolve(), "de" if a.german else "en")
    for fault in faults:
        print(f"first start: {fault}", file=sys.stderr)
    print(f"first start: {len(faults)} fault(s)")
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
