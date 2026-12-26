# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the synthetic seed files of the sidecar fuzz target into tests/fuzz/sidecar-seeds (no game data): companion
files of a save (docs/design/save-sidecar.md), whole and broken. Run: py -3 -I tests/fuzz/make_sidecar_seeds.py"""
from pathlib import Path


def sidecar(version=3, mode="modern", extra=""):
    """A whole file; `extra` = more lines."""
    return (f"openmoo2-sidecar {version}\nremake 0.1.0\nmode {mode}\nruleset classic-1.31\n{extra}"
            f"rules-hash {'a' * 64}\nsave-sha256 {'b' * 64}\n").encode("latin-1")


SEEDS = {
    "classic.seed": sidecar(mode="classic", extra="option fix.popup.colony_ship_count\n"),
    "modern.seed": sidecar(extra="overlay extra\noption a.b\ninvader-prices 5 6 7 8 9 0 0 0 0 1 2 3 4 5 0 0 0 0 1\n"
                                 "command 35000 buy 0 2\ncommand 35001 research 0 3 1\n"),
    "newer.seed": sidecar(version=4, extra="later-key some text \xe4\nlater-empty\n"),
    "newer-line-end.seed": sidecar(version=4, extra="later-key some\rtext\n"),
    "comments.seed": b"# made up\r\n\r\n" + sidecar(version=1).replace(b"\n", b"\r\n"),
    "two-modes.seed": sidecar(extra="mode classic\n"),
    "empty.seed": b"",
}


def main():
    """Writes the seed files."""
    out = Path(__file__).resolve().parent / "sidecar-seeds"
    out.mkdir(exist_ok=True)
    for name, data in SEEDS.items():
        (out / name).write_bytes(data)
        print(f"{name}: {len(data)} bytes")


if __name__ == "__main__":
    main()
