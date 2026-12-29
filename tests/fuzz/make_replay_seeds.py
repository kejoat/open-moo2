# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the synthetic seed files of the recording's fuzz target into tests/fuzz/replay-seeds (no game data): small
recordings in the form of docs/design/replay.md and a few broken variants. Run: py -3 -I tests/fuzz/make_replay_seeds.py"""
from pathlib import Path

ORDER, TURN, TAKEN, CHANGE, JOBS, PROGRAM, HIDDEN = range(7)


def number(value):
    """A number in groups of seven bits, low group first."""
    out = bytearray()
    while value >= 0x80:
        out.append((value & 0x7F) | 0x80)
        value >>= 7
    out.append(value)
    return bytes(out)


def text(data):
    """Length and bytes."""
    return number(len(data)) + data


def patch(skip, run):
    """A patch of the start image: bytes to skip, then a run."""
    return number(skip) + text(run)


def entry(kind, data, turn=False, winner=0):
    """One entry of a recording."""
    out = bytes([kind]) + number(35000) + number(12345) + text(data)
    if turn:
        out += number(0x1FFF) + number(winner) + bytes([0]) + text(b"") + bytes(32)
    return out


def record(entries, image=64, slots=(360, 72)):
    """A whole recording."""
    out = b"RPL1" + text(b"0.1.0") + text(b"a" * 64) + number(1) + number(1) + text(b"fix.popup.colony_ship_count")
    out += number(slots[0]) + number(slots[1]) + number(image) + text(patch(0, bytes(range(32)))) + text(b"")
    return out + number(len(entries)) + b"".join(entries) + bytes(32)


def part(tables):
    """Where the recorded game got longer tables: the program, no rules, the game, the six numbers of the tables."""
    out = text(b"0.1.0 turns 1") + text(b"a" * 64) + number(1) + text(b"") + text(patch(0, bytes(range(32)))) + number(0)
    return out + b"".join(number(n) for n in tables)


def packed(plain, zeros):
    """A long recording's form: its bytes in a part that is not packed, then a packed part of so many zeros (20 to 273)."""
    step = bytes([0x1F, 0, 1, 0, zeros - 20, 0])  # one plain zero, the others repeat it, and the end
    return b"RPL4" + number(len(plain)) + number(0) + plain + number(zeros) + number(len(step)) + step


SEEDS = {
    "empty-game.seed": record([]),
    "turns.seed": record([entry(ORDER, b"research 0 41 96"), entry(TURN, b"", True),
                          entry(TAKEN, patch(3, b"ab"), True), entry(CHANGE, patch(60, b"cd"))]),
    "orders.seed": record([entry(ORDER, b"buy 0 2"), entry(ORDER, b"agreed propose 0 1 7 0"),
                           entry(ORDER, b"agreed declined buy 0 2"), entry(ORDER, b"move 0 12 -1 7 8")]),
    "longer-tables.seed": record([entry(PROGRAM, part((365, 73, 0, 250, 500, 80))), entry(TURN, b"", True)]),
    "hidden.seed": record([entry(HIDDEN, b"35000 ship 3 00ff\n35000 people 1 8 3"), entry(ORDER, b"buy 0 2"),
                           entry(CHANGE, patch(60, b"cd")), entry(HIDDEN, b""), entry(TURN, b"", True)]),
    "packed.seed": packed(record([entry(ORDER, b"buy 0 2"), entry(TURN, b"", True)])[:-32], 32),
    "packed-too-short.seed": packed(record([])[:-32], 31),
    "field-too-large.seed": record([entry(TURN, b"", True, winner=(1 << 63) - 1)]),
    "patch-too-far.seed": record([entry(CHANGE, patch(1000, b"x"))]),
    "huge-image.seed": record([], image=1 << 40),
    "huge-slots.seed": record([], slots=(1 << 31, 1 << 31)),
    "cut.seed": record([entry(TURN, b"", True)])[:-20],
    "other-magic.seed": b"XXXX" + record([])[4:],
    "nothing.seed": b"",
}


def main():
    """Writes the seed files."""
    out = Path(__file__).resolve().parent / "replay-seeds"
    out.mkdir(exist_ok=True)
    for name, data in SEEDS.items():
        (out / name).write_bytes(data)
        print(f"{name}: {len(data)} bytes")


if __name__ == "__main__":
    main()
