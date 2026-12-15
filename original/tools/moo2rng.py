# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Own reimplementation of the Master of Orion II 1.31 random number generator.

Algorithm (found in the DOS EXE, see docs/re/rng.md): a 32-bit linear congruential generator
state' = state * 0x41C64E6D + 0x3039 (mod 2^32), and rnd(n) = 1..n by rejection sampling on the whole 32-bit state.
No game data is used here.
"""
from __future__ import annotations

MULT = 0x41C64E6D
INC = 0x3039
MASK = 0xFFFFFFFF


class Moo2Rng:
    """State of the game's generator (one global 32-bit variable in the original)."""

    def __init__(self, state: int = 0) -> None:
        self.state = state & MASK

    def seed(self, value: int) -> None:
        """srand: the state is simply set to the value."""
        self.state = value & MASK

    def step(self) -> int:
        """One LCG step; returns the new state."""
        self.state = (self.state * MULT + INC) & MASK
        return self.state

    def rnd(self, n: int) -> int:
        """Random integer in 1..n (the original takes n as an unsigned 32-bit value).

        n == 0 returns 1 without touching the state. Otherwise the state is stepped until it is below
        (0xFFFFFFFF // n) * n (rejects the biased tail), and the result is state // (0xFFFFFFFF // n) + 1.
        """
        n &= MASK
        if n == 0:
            return 1
        q = MASK // n
        limit = q * n
        while True:
            s = self.step()
            if s < limit:
                return s // q + 1

    def rnd0(self, n: int) -> int:
        """0..n-1 convenience (rnd(n) - 1); not a separate routine in the original."""
        return self.rnd(n) - 1


def main() -> None:
    import argparse

    ap = argparse.ArgumentParser(description="Print MOO2 RNG outputs from a given state")
    ap.add_argument("state", type=lambda s: int(s, 0))
    ap.add_argument("n", type=lambda s: int(s, 0))
    ap.add_argument("count", type=int, nargs="?", default=10)
    a = ap.parse_args()
    r = Moo2Rng(a.state)
    print(" ".join(str(r.rnd(a.n)) for _ in range(a.count)))
    print(f"state after: {r.state:#010x}")


if __name__ == "__main__":
    main()
