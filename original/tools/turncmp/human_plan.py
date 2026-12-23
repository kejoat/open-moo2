# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""What a human who plays does in one turn, as mouse clicks and keys: made from the save alone, so that the same steps run in the
original (human_rec.py) and in our program (human_cmp.py).

A step is (kind, a, b, wait): ('c', x, y, wait) a left click, ('k', name, 0, wait) a key. wait: 's' the same screen stays, 'm' a box
opens or closes, 'l' another screen. The plans click on what is likely to be there; a click on nothing is a step like any other.
"""
from __future__ import annotations

import random
import struct

COLONY, PLANET, STAR, LEADER, PLAYER, SHIP = ((0x25D, 0x169), (0x162E9, 0x11), (0x17AD3, 0x71), (0x19A9B, 0x3B),
                                              (0x1AA0E, 0xEA9), (0x21F58, 0x81))
ORBIT, UNDER_WAY, ORDERED = 0, 1, 2     # ship +0x64


def u16(b: bytes, o: int) -> int:
    return struct.unpack_from('<H', b, o)[0]


class Save:
    """The records of a 1.31 save the plans look at; the human is player 0."""

    def __init__(self, d: bytes):
        """The parts of a save the planner reads."""
        self.d = d
        self.stars, self.players = u16(d, 0x17AD1), u16(d, 0x1AA0C)
        self.scale = u16(d, 0x31BE4)
        self.tactical = d[0x106] == 0

    def rec(self, table: tuple[int, int], i: int) -> bytes:
        """Record i of a table (offset, record size)."""
        off, size = table
        return self.d[off + i * size:off + (i + 1) * size]

    def colonies(self) -> list[int]:
        """The human's colonies, without outposts."""
        return [i for i in range(250) if (c := self.rec(COLONY, i))[0] == 0 and u16(c, 2) < 360 and c[6] == 0]

    def star_of(self, colony: int) -> int:
        """Star of a colony."""
        return self.rec(PLANET, u16(self.rec(COLONY, colony), 2))[2]

    def ships(self) -> list[int]:
        """Ships that can get orders."""
        return [i for i in range(500) if (s := self.rec(SHIP, i))[0x63] == 0 and s[0x64] <= ORDERED]

    def met(self) -> list[int]:
        """Empires the human has met and that still live."""
        me = self.rec(PLAYER, 0)
        return [o for o in range(1, self.players) if me[0x584 + o] and not self.rec(PLAYER, o)[0x24]]


def click(x: int, y: int, wait: str = 's') -> tuple:
    """Input step: click at a point, then wait ("s" short, "m" middle, "l" long)."""
    return 'c', x, y, wait


def key(name: str, wait: str = 's') -> tuple:
    """Input step: press a key."""
    return 'k', name, 0, wait


ESC_BOX, ESC = key('ESC', 'm'), key('ESC', 'l')
COLONIES, PLANETS, FLEETS = click(60, 446, 'l'), click(120, 450, 'l'), click(196, 450, 'l')
LEADERS, RACES = click(350, 450, 'l'), click(420, 446, 'l')
YES = click(262, 310, 'm')
REFIT_CANCEL = click(318, 451, 'm')                                             # the only way out of the refit boxes
PORTRAITS = [(21, 49), (21, 156), (21, 262), (21, 369), (544, 50), (544, 157), (544, 262)]      # races screen
SPIES = [(120, 126), (120, 233), (120, 338), (120, 445), (332, 126), (332, 233), (332, 338)]
TALK_LINES = [145 + 21 * k for k in range(10)]


def rows(s: Save) -> int:
    """Rows of the colony list."""
    return min(10, len(s.colonies()))


def tax(s, r):
    """Sets another tax rate."""
    now = s.rec(PLAYER, 0)[0x31]
    v = r.choice([x for x in range(6) if x * 10 != now])
    return [click(579, 84, 'm'), click([147, 193, 234, 275, 316, 357][v] + 15, 206), click(265, 263, 'm')]


def jobs(s, r):
    """People of one colony change their job on its screen."""
    a, b = r.sample(range(3), 2)
    return [COLONIES, click(30, 47 + 31 * r.randrange(rows(s)), 'l'), click(r.randrange(312, 420), 77 + 30 * a),
            click(r.randrange(312, 500), 77 + 30 * b), click(r.randrange(312, 420), 77 + 30 * b),
            click(r.randrange(312, 500), 77 + 30 * r.randrange(3)), ESC, ESC]


def people(s, r):
    """People go to another colony (or to another job) in the list of the colonies."""
    n = rows(s)
    a, b = r.sample(range(n), 2) if n > 1 else (0, 0)
    return [COLONIES, click([103, 238, 380][r.randrange(3)] + r.randrange(60), 47 + 31 * a),
            click([110, 240, 385][r.randrange(3)], 47 + 31 * b, 'm'), YES, key(r.choice('yn'), 'l'), ESC_BOX, ESC_BOX, ESC]


def queue(s, r, buy=False):
    """Items of a build queue are added, moved, repeated and deleted; with `buy` the first one is bought."""
    row = r.randrange(rows(s))
    out = [COLONIES, click(555, 47 + 31 * row, 'l')]
    for _ in range(r.randrange(1, 4)):
        k = r.random()
        if k < .55:
            out.append(click(r.randrange(20, 120), 28 + 19 * min(int(r.expovariate(.25)), 20)))
        elif k < .9:
            out.append(click(r.randrange(490, 560), 28 + 19 * r.choice([0, 1, 2, 2, 3, 3, 4, 4, 5, 6, 7, 8, 9, 10, 11, 12])))
        elif k < .95:
            out += [click(560, 421), click(r.randrange(490, 580), 24 + 12 * r.randrange(8))]
        else:
            out += [click(330, 340 + 20 * r.randrange(3)), click(330, 340 + 20 * r.randrange(3))]
    out.append(click(592, 456, 'l'))
    out += [key('y', 'l'), key('y', 'l')] if r.random() < .5 else [key('n', 'l')]
    if buy:
        out += [click(608, 48 + 31 * row, 'm'), YES, ESC_BOX]
    return out + [ESC]


def refit(s, r):
    """One of the ships at the colony's star gets another design of its class."""
    return [COLONIES, click(555, 47 + 31 * r.randrange(rows(s)), 'l'), click(512, 388, 'l'),
            click(188 + 60 * r.randrange(3), 77, 'l'),
            click(240, 60 + 22 * r.randrange(1, 6), 'l'), REFIT_CANCEL, REFIT_CANCEL, click(592, 456, 'l'), key('n', 'l'), ESC, ESC, ESC]


def sell(s, r):
    """A building of a colony is sold: clicks on its picture."""
    out = [COLONIES, click(30, 47 + 31 * r.randrange(rows(s)), 'l')]
    out += [click(r.randrange(120, 520), r.randrange(300, 440), 'm') for _ in range(3)]
    return out + [YES, ESC_BOX, ESC, ESC]


def design(s, r):
    """Opens the ship design and picks hull and parts at random."""
    if not s.tactical:
        return []
    out = [COLONIES, click(555, 47, 'l'), click(592, 388), click(530, 28 + 19 * (6 + min(r.randrange(5), 3)), 'l'),
           click(150, 60 + 16 * r.randrange(4))]
    out += [click(103 if r.random() < .5 else 27, 88) for _ in range(r.randrange(4))]
    out.append(click(408, 453))
    for i in range(r.randrange(1, 4)):                                      # weapons, then a special device
        y = 130 + 17 * r.randrange(1, 9)
        out += [click(200, 180 + 15 * i, 'm'), click(200, y), click(200, y, 'm'), ESC_BOX]
    if r.random() < .6:
        out += [click(80, 325, 'm'), click(200, 255 + 17 * r.randrange(5), 'm'), ESC_BOX]
    return out + [click(580, 453, 'l'), ESC, ESC, ESC]


def goal(s, r, want=None) -> tuple[int, int]:
    """A star on the map of the fleets screen, the nearer ones more often; `want` picks by the star's record."""
    homes = [s.star_of(i) for i in s.colonies()] or [0]
    home = s.rec(STAR, homes[r.randrange(len(homes))])
    stars = [i for i in range(s.stars) if want is None or want(s.rec(STAR, i))] or list(range(s.stars))
    stars.sort(key=lambda i: sum((u16(s.rec(STAR, i), o) - u16(home, o)) ** 2 for o in (0xF, 0x11)))
    star = s.rec(STAR, stars[min(int(r.expovariate(.4)), len(stars) - 1)])
    return (15 + (u16(star, 0xF) * 1000 // s.scale) * 10 // 1659, 52 + (u16(star, 0x11) * 1000 // s.scale) * 10 // 2197)


def send(s, r, want=None):
    """Sends a fleet somewhere."""
    if not s.ships():
        return []
    out = [FLEETS] + [click(293, 257)] * r.randrange(5)
    out.append(click(385, 390) if r.random() < .5 else click(375 + 62 * r.randrange(3), 80))
    out += [click(*goal(s, r, want), 'm') for _ in range(2)]
    return out + [ESC, ESC_BOX]


def attack(s, r):
    """Sends a fleet to a star of a met empire."""
    others = sum(1 << o for o in s.met())
    return send(s, r, lambda star: star[0x38] & others)


def guard(s, r):
    """Sends a fleet to one of the own stars."""
    return send(s, r, lambda star: star[0x38] & 1)


def scrap(s, r):
    """Scraps a ship."""
    if len(s.ships()) < 4:
        return []
    return [FLEETS] + [click(293, 257)] * r.randrange(3) + [click(375 + 62 * r.randrange(3), 80), click(580, 390, 'm'), YES, ESC, ESC_BOX]


def settle(s, r):
    """Colony and outpost ships get a planet of the planets list."""
    free = [i for i in s.ships() if s.rec(SHIP, i)[0x11] in (1, 4) and s.rec(SHIP, i)[0x64] in (ORBIT, ORDERED)]
    if not free:
        return []
    out = [PLANETS]
    for _ in range(min(3, len(free))):
        out += [click(200, 60 + 55 * r.randrange(7), 'm'), key('ENTER', 'm')]
    return out + [ESC_BOX, ESC]


def panel(s, r):
    """The buttons of the fleet panel on the map: outpost, colonise, engage, unload."""
    at = r.randrange(1, 4)
    return [key('F1', 'm')] * at + [click(*r.choice([(428, 405), (428, 373), (110, 166), (110, 198)]), 'm'), YES, ESC_BOX, ESC_BOX]


def leaders(s, r):
    """Hires, moves or dismisses a leader."""
    mine = [i for i in range(67) if (x := s.rec(LEADER, i))[0x3A] == 0 and x[0x39] < 5]
    out = [LEADERS, click(80, 20, 'm') if r.random() < .5 else click(230, 20, 'm')]
    k = r.random()
    who = click(60, 80 + 109 * r.randrange(4 if len(mine) > 3 else max(1, len(mine))), 'm')
    if k < .35:
        out += [click(350, 454, 'm'), who, click(385, 346, 'm'), key('n', 'm'), ESC_BOX]                # hire
    elif k < .5:
        out += [click(425, 454, 'm'), who, key('n', 'm'), ESC_BOX]                                      # to the pool
    elif k < .6:
        out += [click(500, 454, 'm'), who, YES, ESC_BOX]                                                # dismiss
    else:                                                                                              # to a post
        out += [click(578, 215, 'm')] * r.randrange(3) + [who, click(330 + 62 * r.randrange(3), 47, 'm'), YES, YES, ESC_BOX]
    return out + [ESC, ESC_BOX]


def spies(s, r):
    """Changes the spies against one empire."""
    met = s.met()
    if not met:
        return []
    out = [RACES]
    for _ in range(2):                                                      # hide, espionage, sabotage
        x, y = SPIES[r.randrange(len(met))]
        out.append(click(x + [30, 95, 155][r.randrange(3)], y + 7))
    return out + [ESC]


def warn(s, r):
    """War or "ignore" on the races screen."""
    met = s.met()
    if not met:
        return []
    x, y = PORTRAITS[r.randrange(len(met))]
    button = click(378, 452, 'm') if r.random() < .6 else click(472, 452, 'm')
    return [RACES, button, click(x + 38, y + 44, 'm'), YES, ESC, ESC]


def talk(s, r):
    """An audience: treaties, tribute, demands, gifts, exchange, war."""
    met = s.met()
    if not met:
        return []
    n = r.randrange(len(met))
    x, y = PORTRAITS[n]
    human, other = s.rec(PLAYER, 0), s.rec(PLAYER, met[n])
    war = human[0x627 + met[n]] >= 4
    out = [RACES, click(378, 431, 'm'), click(x + 38, y + 44, 'l'), click(600, 200, 'l'), click(600, 200, 'm')]
    if human[0x8B2] or other[0x8B2]:                                        # the short menu: peace, war, surrender, good bye
        if r.random() < .5:
            out += [click(100, TALK_LINES[0 if war else 1], 'l'), YES, click(600, 200, 'm'), click(600, 200, 'm')]
        return out + [click(100, TALK_LINES[3], 'l'), click(600, 200, 'l'), ESC, ESC]
    for _ in range(r.randrange(1, 3)):
        a = r.choice([0, 0, 0, 3, 4] if war else [0, 0, 0, 0, 1, 2, 2, 3, 3, 4, 4, 5])
        b = r.choice({0: [0, 1, 2, 3, 4], 1: [0, 1, 2], 2: [0, 3, 4, 5, 6, 7], 3: [0, 1, 2, 3, 4, 5], 4: [0, 1, 2, 3], 5: [0]}[a])
        out += [click(100, TALK_LINES[a], 'l'), click(100, TALK_LINES[b], 'l')]
        if a in (2, 3, 4):
            out.append(click(100, TALK_LINES[r.randrange(4)], 'l'))
        out.append(click(600, 200, 'm'))
    return out + [click(100, TALK_LINES[7], 'l'), click(600, 200, 'l'), ESC, ESC]


def research(s, r):
    """Picks a research field."""
    return [click(575, 380, 'm'), click([170, 400][r.randrange(2)], 76 + r.randrange(4) * 105 + 17 * r.randrange(2), 'l'), ESC_BOX]


def freighters(s, r):
    """Moves freighters or colonists."""
    if u16(s.rec(PLAYER, 0), 0x36) < 5:
        return []
    return [click(575, 305, 'm'), click(r.randrange(305, 330), 297, 'm'), click(415, 321, 'm'), ESC_BOX, ESC_BOX]


ACTIONS = {  # name: (plan, weight)
    'refit': (refit, 1.5), 'research': (research, 3), 'tax': (tax, 2), 'jobs': (jobs, 4), 'people': (people, 3), 'queue': (queue, 6),
    'buy': (lambda s, r: queue(s, r, buy=True), 6), 'design': (design, 2), 'send': (send, 4), 'attack': (attack, 6), 'guard': (guard, 1),
    'scrap': (scrap, 1), 'colship': (settle, 6), 'panel': (panel, 2), 'leaders': (leaders, 4), 'spies': (spies, 2), 'warn': (warn, .5),
    'talk': (talk, 4), 'freighters': (freighters, .3), 'sell': (sell, 1)}


def plan(save: bytes, seed: int, count: int = 3) -> list[tuple[str, list[tuple]]]:
    """`count` different actions for the turn that starts from `save`; the same seed gives the same plan."""
    s, r, out = Save(save), random.Random(seed), []
    names, weights = list(ACTIONS), [w for _, w in ACTIONS.values()]
    while s.colonies() and len(out) < count:
        name = r.choices(names, weights)[0]
        if name not in (n for n, _ in out) and (steps := ACTIONS[name][0](s, r)):
            out.append((name, steps))
    return out
