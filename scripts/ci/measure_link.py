# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Temporary (#2339): runs a link step and prints its peak memory; for the big test program it also links once more with
# each other linker that is there and prints theirs, into a file of its own.
import os
import shutil
import subprocess
import sys
import time


def run(command):
    """Runs one command; returns its exit code, the largest memory of one of its processes (MB) and the seconds."""
    start = time.time()
    child = subprocess.Popen(command)
    _, status, usage = os.wait4(child.pid, 0)
    return os.waitstatus_to_exitcode(status), usage.ru_maxrss // 1024, time.time() - start


def say(text):
    """Ninja keeps the output of a step until it ends; the file is written at once."""
    print(text, flush=True)
    with open("link-memory.txt", "a", encoding="utf-8") as report:
        report.write(text + "\n")


def main():
    command = sys.argv[1:]
    output = command[command.index("-o") + 1]
    code, peak, seconds = run(command)
    size = os.path.getsize(output) // (1 << 20) if code == 0 else 0
    say(f"LINKMEM default {output}: peak {peak} MB, {seconds:.0f} s, program {size} MB, exit {code}")
    if code == 0 and os.path.basename(output) == "openmoo2_tests":
        variants = [("bfd-lean", ["-Wl,--no-keep-memory", "-Wl,--reduce-memory-overheads", "-Wl,--no-map-whole-files"])]
        for name, program in (("gold", "ld.gold"), ("lld", "ld.lld"), ("mold", "ld.mold")):
            if shutil.which(program):
                variants.append((name, [f"-fuse-ld={name}"]))
            else:
                say(f"LINKMEM {name}: {program} is not there")
        for name, more in variants:
            other = list(command)
            other[other.index("-o") + 1] = output + "." + name
            code_2, peak, seconds = run(other + more)
            say(f"LINKMEM {name} {output}: peak {peak} MB, {seconds:.0f} s, exit {code_2}")
            if os.path.exists(output + "." + name):
                os.remove(output + "." + name)
    return code


if __name__ == "__main__":
    sys.exit(main())
