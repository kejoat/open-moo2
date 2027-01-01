# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the synthetic seed files of the network fuzz targets (docs/design/network-messages.md, no game data):
messages of each kind into tests/fuzz/net-message-seeds, rows of packets into tests/fuzz/net-channel-seeds, those of the code
word's proof (docs/design/network-library.md section 4) into tests/fuzz/net-word-seeds.
Run: py -3 -I tests/fuzz/make_net_seeds.py"""
import hashlib
import struct
from pathlib import Path

HELLO, LIST, SEAT, REQUEST, OWN_LINES, ANSWER, QUESTION, REPLY, TURN, ROOM, CHOICE = range(1, 12)
HASH = "a" * 64
FORM = 10  # kNetForm: the form of the messages below


def u8(n):
    return struct.pack("<B", n & 0xFF)


def u16(n):
    return struct.pack("<H", n & 0xFFFF)


def u32(n):
    return struct.pack("<I", n & 0xFFFFFFFF)


def text(s):
    raw = s.encode("latin-1")
    return u32(len(raw)) + raw


def many(items):
    return u32(len(items)) + b"".join(items)


def maybe(value):
    return u8(0) if value is None else u8(1) + value


def patch(old, new):
    """Pairs of "so many stay" and "these follow", with 7 bits of a number in each byte."""
    def number(n):
        out = b""
        while n >= 0x80:
            out += u8(n | 0x80)
            n >>= 7
        return out + u8(n)
    old = old[:len(new)].ljust(len(new), b"\0")
    out, done, i = b"", 0, 0
    while i < len(new):
        if old[i] == new[i]:
            i += 1
            continue
        end = i
        while end < len(new) and old[end] != new[end]:
            end += 1
        out += number(i - done) + number(end - i) + new[i:end]
        done = i = end
    return out


def copy(new, last=None):
    changes = patch(last or b"", new)
    return (u8(1) + u32(len(new)) + u8(last is not None) + hashlib.sha256(new).digest()[:8] + u32(len(changes))
            + changes)


def result(refusal=0, message=""):
    """CommandResult without anything special."""
    return (u8(refusal) + text(message) + u32(0) + u8(0) + u32(0) * 8 + many([u16(12) + u32(44)]) + u32(0) + u32(7)
            + u32(0) + maybe(u32(5)) + maybe(many([u16(4) + u16(5)])) + many([u16(8)]) + u8(0))


def answer(number, code=0, news=None, talk=None, game=b"\0"):
    return u32(number) + u8(code) + result() + u8(1) + u8(0) + u8(1) + maybe(news) + maybe(talk) + game


def news():
    none = maybe(None)
    story = (u32(-1) + u32(2) + maybe(u32(4)) + none * 2 + maybe(u32(7)) + none * 2 + maybe(u32(3)) + none * 2)
    told = (u32(9) + u32(9) + u32(12) + u32(14) + story + maybe(text("Some")) + none * 4 + maybe(text("Home"))
            + u32(3) + many([text("First")]))
    return (u8(1) + u8(1) + maybe(u8(1) + u32(4)) + many([told]) + many([text("\x011|2|Star|Race")]) + u16(-3)
            + u16(9) + u16(12) + many([u16(3) + u16(4) + u16(1005)]))


def talk():
    return (u8(1) + u8(0) + u8(9) + u8(8) + bytes(range(8)) + u8(1) * 8 + u8(0) * 10 + u8(1) * 9
            + many([u8(3)]) + many([]) * 2 + many([u16(5)]) + u8(1) * 5 + many([u16(6)]) + many([u32(50)])
            + many([u8(8)]) + many([u8(9)]) + many([u16(1) + u16(2)]) + many([u16(5), u16(7)]))


def question(kind, fields):
    return u32(1) + u8(kind) + u8(0) + fields + copy(b"game" * 30)


def messages():
    part = text("example.mod") + text("1.0.0") + text(HASH)
    lines = many([text("3 event none 0 text")]) + many([]) + many([text("w")]) + many([])
    choice = (u32(5) + u32(1) + u32(2) + u32(7) + u32(8) + u8(1) + u32(1) * 8 + u8(2))
    colony = u32(9) + u32(-1) + u32(2) + u8(1) + u8(0)
    sides = text("Some Officer") + u8(1) + u32(3) + u8(0) + u8(1) + text("") + u8(0) + u32(0) + u8(1) + u8(0)
    council = (u32(1) + (u32(2) + u32(9) + u32(12)) + (u32(4) + u32(8) + u32(8)) + u32(30) + u32(4) + u32(35250)
               + many([u32(3) + u32(3) + u32(1), u32(1) + u32(4) + u32(0)]))
    summary = (u32(12) + u32(1) + u32(3) + u32(6) + u32(9) + u32(-1) + u32(1) * 24 + u32(-1) + u8(1) + u32(3) + u32(1))
    questions = {
        "target": (0, u32(3) + u32(1)), "choice": (1, choice + maybe(colony)),
        "bombing": (2, choice + maybe(None)),
        "invasion": (3, u32(6) + u32(2) + u8(1) + bytes(0x37) * 2 + u32(11) + maybe(sides)),
        "attacked": (4, u32(3) + u32(6) + u32(2) + u32(1)), "report": (5, u32(3) + u32(6) + u8(1) + summary),
        "noncombat": (6, u32(1)), "monster": (7, u32(3) + u32(1)),
        "film": (8, u8(0) + u32(1) + u8(1) + many([u32(5)])), "bombed": (9, u32(6) + u32(2) + bytes(0x4A)),
        "speech": (10, u32(2) + u32(1) + u32(44)), "captured": (11, u32(6) + u32(2) + many([u32(21)])),
        "council": (12, council),
    }
    turn = (u32(7) + u32(35010) + u8(1) + many([u8(1), u8(2)]) + maybe(u8(1)) + maybe(u8(2)) + many([u8(2)])
            + many([u8(3)]) + many([u8(4)]) + maybe(u32(90)) + u8(0) + u8(0) + u32(12))
    seat = lambda number, who, name, race: (u8(number) + u8(who) + u8(1) + text(name) + text(race) + u8(number) + u8(number))
    new_game = (u8(2) + u8(1) + u8(1) + u8(5) + u8(1) + u8(1) + u8(0) + u8(0) + many([text("race.stat_cost 0 1 3")]))
    room = (many([seat(0, 1, "ANNA", ""), seat(1, 3, "BEN", "OWN"), u8(2) + u8(0) * 2 + text("") * 2 + u8(0) * 2]) + u8(1) + u8(2)
            + maybe(new_game) + u8(1) + u32(4) + u8(1))
    choice_word = u32(4) + u8(3) + u8(2) + text("BEN") + text("OWN") + maybe(u8(2) + u8(1) + bytes(29)) + u8(1)
    out = {
        "hello": (HELLO, b"OpenMOO2" + u16(FORM) + text("1.0.0") + text("3f2a91c04d")),
        "hello-later": (HELLO, b"OpenMOO2" + u16(FORM + 1) + text("2.0.0") + text("ffff") + b"more"),
        "list": (LIST, text("1.0.0") + text("3f2a91c04d") + text("classic-1.31") + text(HASH) + many([part, part])
                 + maybe(part) + text(HASH) + many([text("fix.turn.order_of_people")]) + text(HASH)),
        "seat-new": (SEAT, u8(0) + bytes(16) + many([]) + maybe(None)),
        "seat": (SEAT, u8(1) + u16(3) + bytes(range(16)) + many([u32(35010), u32(35020)]) + maybe(turn)),
        "sit": (REQUEST, u32(1) + u8(0) + u32(7) + u32(35010)), "order": (REQUEST, u32(2) + u8(1) + text("tax 1 20")),
        "preview": (REQUEST, u32(3) + u8(2) + text("propose 1 2 7 0")), "talk": (REQUEST, u32(4) + u8(3) + u8(2)),
        "mark": (REQUEST, u32(5) + u8(4) + u8(8) + u16(6) + u8(7) + text("Home")),
        "back": (REQUEST, u32(6) + u8(5) + u32(2)), "keep": (OWN_LINES, u32(7) + u8(6) + lines),
        "done": (OWN_LINES, u32(8) + u8(7) + lines),
        "answer": (ANSWER, answer(1)), "answer-news": (ANSWER, answer(2, news=news(), game=copy(b"abc" * 40))),
        "answer-talk": (ANSWER, answer(3, talk=talk())),
        "huge-techs": (ANSWER, answer(3, talk=talk()[:-8] + u32(0xFFFF)) + u16(5)),
        "answer-change": (ANSWER, answer(4, game=copy(b"\7" * 200 + b"new" + b"\7" * 297, b"\7" * 500))),
        "reply": (REPLY, u32(1) + u32(-1) + u32(249)),
        "turn": (TURN, turn), "room": (ROOM, room), "choice": (CHOICE, choice_word),
        "room-made": (ROOM, many([seat(0, 1, "ANNA", ""), seat(4, 4, "BEN", "")]) + u8(4) + u8(3) + maybe(None) + u8(0) + u32(0) + u8(0)),
        "huge-list": (LIST, u32(0xFFFFFFFF)), "huge-copy": (ANSWER, answer(1, game=u8(1) + u32(4 << 20) + bytes(17))),
    }
    for name, (kind, fields) in questions.items():
        out["question-" + name] = (QUESTION, question(kind, fields))
    return {name: u8(kind) + body for name, (kind, body) in out.items()}


def piece(number, data, place=0, size=None, whole=None, kind=1, ask=1):
    whole = data if whole is None else whole
    size = len(whole) or 1 if size is None else size
    return (u8(0) + u32(number) + u8(kind) + u32(1) + u8(ask) + u32(place) + u32(size) + u32(len(whole))
            + hashlib.sha256(whole).digest()[:8] + u32(len(data)) + data)


def rows():
    """Rows of packets as the target takes them."""
    long = bytes(range(256)) * 3
    word = lambda number, rnd, done, missing: (u8(1) + u32(number) + u32(rnd) + u8(done)
                                               + many([u32(n) for n in missing]))
    out = {
        "one": [piece(1, b"hello")], "empty": [piece(1, b"")], "twice": [piece(1, b"a"), piece(1, b"a")],
        "mixed": [piece(1, long[512:], 2, 256, long), piece(1, long[:256], 0, 256, long, ask=0),
                  piece(1, long[256:512], 1, 256, long), piece(2, b"next")],
        "wrong-sum": [piece(1, b"abc", whole=b"abd")], "too-large": [piece(1, b"a" * 300, 0, 300, b"a" * 6000)],
        "arrived": [word(1, 1, 1, []), word(2, 1, 1, [])],
        "missing": [word(1, 1, 0, [1, 3]), word(1, 2, 0, [3]), word(1, 3, 1, []), word(1, 2, 0, [3])],
        "alive": [u8(2), None, u8(2)], "goodbye": [u8(3) + u8(4)], "silence": [None] * 30,
        "broken": [b"\x09\x01"], "wrong-kind": [piece(1, b"a", kind=250)],
    }
    return {name: b"".join(b"\xff\xff" if p is None else u16(len(p)) + p for p in packets)
            for name, packets in out.items()}


def proofs():
    """Rows of packets of the proof, for both sides: none of them knows the word."""
    point = bytes.fromhex("2c3c6b8c4f3800e7aef6864025b4ed79bd599117e427c41bd47d93d654b4a51c")  # draft-irtf-cfrg-cpace-21, B.3.10
    bad = bytes.fromhex("2b3c6b8c4f3800e7aef6864025b4ed79bd599117e427c41bd47d93d654b4a51c")  # B.3.11
    greeting, letter = b"\x01\x01" + b"g" * 16, b"A" + b"\0" * 7

    def first(name, share):
        return b"\x02\x01" + name + b"f" * 16 + share
    out = {
        "greeting": [greeting], "other-version": [b"\x01\x02" + b"g" * 16, b"\x02\x02"], "refused": [b"\x00\x04\x01"],
        "false-host": [greeting, b"\x03" + point, b"\x05" + b"p" * 64 + b"h" * 24], "bad-point-host": [greeting, b"\x03" + bad],
        "stranger": [first(letter, point), b"\x04" + b"p" * 64, b"\x06" + b"h" * 24 + b"s" * 17],
        "no-such-seat": [first(b"B" + b"\0" * 7, point), b"\x04" + b"p" * 64], "bad-point": [first(letter, bad)],
        "silence": [greeting, None, None, None, None, None, None, None, None], "too-large": [b"\x01" * 1100], "empty": [b""],
        "data-first": [b"\x07" + b"s" * 40],
    }
    return {name: b"".join(b"\xff\xff" if p is None else u16(len(p)) + p for p in packets) for name, packets in out.items()}


def main():
    """Writes the seed files."""
    here = Path(__file__).resolve().parent
    for folder, seeds in (("net-message-seeds", messages()), ("net-channel-seeds", rows()),
                          ("net-word-seeds", proofs())):
        out = here / folder
        out.mkdir(exist_ok=True)
        for name, data in seeds.items():
            (out / f"{name}.seed").write_bytes(data)


if __name__ == "__main__":
    main()
