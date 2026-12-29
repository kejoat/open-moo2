# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the synthetic seed files of the orders' fuzz target into tests/fuzz/order-seeds (no game data): one text for
each kind of order (docs/design/commands.md). Run: py -3 -I tests/fuzz/make_order_seeds.py"""
from pathlib import Path

ORDERS = {
    "build-queue": "build-queue 0 2 0 -50 -1 -1 -1 -1 -1 -1 refit 17 2 1 "
                   "refit-design 18 0 1:9:2:1/4,3,1,2,0;14,1,16,0,5/7/Q%201",
    "buy": "buy 0 2", "jobs": "jobs 0 1 3 2", "send": "send 0 1 3 4 -1 2", "sell": "sell 0 3 7",
    "research": "research 0 41 96", "move": "move 0 12 -1 7 8 9", "colonise": "colonise 0 7 1",
    "settle": "settle 0 3 -1", "found": "found 0 7 12", "name-star": "name-star 0 3 New Home",
    "name-star-signs": "name-star-signs 0 3 M%FCll",
    "tax": "tax 0 30",
    "scrap-freighters": "scrap-freighters 0 2", "leaders": "leaders 0 hire 3 assign 4 12",
    "leader-offer": "leader-offer 0 1", "read": "read 0 3 1 4", "scrap": "scrap 0 7 8", "relocate": "relocate 0 -1 3",
    "engage": "engage 0 3", "unload": "unload 0 1 7", "portal-attack": "portal-attack 0 7",
    "agreed": "agreed propose 0 1 7 0", "propose": "propose 0 1 7 0 1 100", "demand": "demand 0 1 2 3",
    "gift": "gift 0 1 0 100", "exchange": "exchange 0 1 3 4", "break": "break 0 1 7", "war": "war 0 1 1",
    "surrender": "surrender 0 1", "ignore": "ignore 0 1", "spy-mode": "spy-mode 0 1 2", "talk": "talk 0 1 1",
    "answer": "answer 0 1 1 0", "conquered": "conquered 0 1 1", "rename-ship": "rename-ship 0 7 Far%20Star",
    "design": "design 0 2 1:9:2:1/4,3,1,2,0;14,1,16,0,5/7/Qtest%201",
    "race-picks": "race-picks 0" + " 0" * 31, "two-answers": "agreed declined buy 0 2", "nothing": "",
    "long-name": "rename-ship 0 7 " + "-" * 5457,  # each takes three characters in the order's own text (#1463)
}


def main():
    """Writes the seed files."""
    out = Path(__file__).resolve().parent / "order-seeds"
    out.mkdir(exist_ok=True)
    for name, text in ORDERS.items():
        (out / f"{name}.seed").write_bytes(text.encode("ascii"))


if __name__ == "__main__":
    main()
