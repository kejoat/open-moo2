# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""How the test saves are made (#2977): games the program plays by itself, then a few numbers raised.

Nothing here holds game data: record numbers and offsets are the ones of our own save layer (src/save), the names of ships and
rulers are our own. A base game is made once per run and used by several saves.
"""
import re
import shutil
import struct
from pathlib import Path

import test_mod
from omsave import Save

# The clicks of a new game's windows (picture of 640 x 480), each one step further in the window of the options.
ADVANCED, PLAYERS = (325, 298), (168, 298)
NEW_GAME, ACCEPT_OPTIONS, ACCEPT_RULES = (490, 194), (480, 403), (530, 451)
RACE, RULER, BANNER = (410, 351), (322, 238), (137, 190)
REJECT = (252, 346)  # the button of the box in which a leader offers himself

# Places in the records of the save (src/save), for the numbers the saves raise.
STAR_SPECIAL, STAR_ARRIVED, STAR_CONTROLLER, STAR_COLONIES = 0x28, 0x34, 0x37, 0x38
COLONY_OWNER = 0
LEADER_LEVEL, LEADER_STATUS, LEADER_EMPLOYER = 0x38, 0x39, 0x3A
ON_DUTY, OFFERED = 0, 4
PLAYER_BREAKTHROUGH, PLAYER_OFFER, PLAYER_FIELDS, PLAYER_APPS = 0x30, 0x5A1, 0xC4, 0x117
PLAYER_TARGET, PLAYER_TECH_62, PLAYER_CHOSE_AGAIN = 0x321, 0x155, 0x8DD
CAN_CHOOSE, KNOWN = 2, 3   # states of a field or an application of research
REPORTS_DONE = 0x31FC8     # one bit per empire: nothing is left to tell
PLAYER_ELIMINATED, PLAYER_MONEY, PLAYER_HOME, PLAYER_CONTACT, PLAYER_TREATY = 0x24, 0x32, 0x29, 0x584, 0x627
WAR = 5
BATTLES_BY_HAND_OFF = 0x106  # header of the original's file: 1 = the computer fights every battle
SHIP_BYTES, SHIP_OWNER, SHIP_MODE, SHIP_KIND = 0x81, 0x63, 0x64, 0x11
WARSHIP, COLONY_SHIP, TRANSPORT, OUTPOST_SHIP = 0, 1, 2, 4
SHIP_BUILDER = 0x5D
UNUSED_SHIP = 5              # a ship mode: the record is free
MONSTER = 12                 # owner of a paying monster in a game of eight empires
GUARDIAN = 9                 # owner of the ship that guards Orion, in a game of eight empires
ENEMY = 2                    # the empire the battles are fought with
BEAMS = ((10, 6), (9, 8), (17, 6))           # weapon number, how many
BOMBS = ((24, 8), (23, 8))
# A hot seat game of two humans: from the main menu to BEGIN and its YES.
HOTSEAT = ('key m', (425, 177), (480, 403), 'key enter', (410, 351), 'key enter', (137, 190), (318, 228), (400, 158),
           'key enter', (262, 190), (318, 265), (260, 314))
# The scenes a sample campaign opens with, up to its map.
VISITORS_OPENING = ('key enter',) * 5 + ('key 1', 'key enter') * 5
# TURN, then whatever is told is read and answered.
# The click at the end is RETURN of a colony that opened by itself: only on the map can the next turn be ended.
CAMPAIGN_TURN = ('click 576 455', 'key y') + ('key enter', 'key 1') * 4 + ('key enter', 'click 590 467')


def click(tick, point):
    return f'at {tick} click {point[0]} {point[1]}'


def new_game_script(options, banner=True):
    """From the main menu to the map: the options' clicks, then race, name, banner and the home star's name as proposed."""
    script = [click(12, NEW_GAME), *(click(30 + 4 * k, at) for k, at in enumerate(options)), click(60, ACCEPT_OPTIONS),
              click(100, ACCEPT_RULES), click(140, RACE), click(180, RULER)]
    if banner:
        script += [click(220, BANNER), 'at 270 key enter', 'at 300 move 300 5']
    return script


def away(tick, count, gap=30):
    """Lines that send windows away: Escape, and now and then REJECT for a leader who offers himself."""
    return [click(tick + gap * k, REJECT) if k % 3 == 2 else f'at {tick + gap * k} key escape' for k in range(count)]


TURNS = 50  # of the game the saves come from: all eight empires live, and they know each other


def steps_script(steps, gap=60, start=30):
    """Input lines from steps: a pair is a click, anything else is taken as it is."""
    return [f'at {start + gap * k} ' + (f'click {s[0]} {s[1]}' if isinstance(s, tuple) else s) for k, s in enumerate(steps)]


# Saves that do not come from the game of eight empires: the method of the same name returns the whole save.
OWN_GAME = ('quiet', 'hotseat', 'handover', 'scripts', 'opening', 'guest', 'council', 'caravan', 'card')


def build(games, key):
    """The save `key` of the catalogue, not yet named: the base game with what this save needs."""
    if key in OWN_GAME:
        return getattr(games, key)()
    save = Save(games.read(TURNS))
    save.set_windows(0, [])
    getattr(games, key)(save)
    return save


class Games:
    """The base games of one run of the script."""

    def __init__(self, program, rules, campaigns):
        self.program = program
        self.rules = Path(rules)
        self.campaigns = Path(campaigns)  # the sample campaigns of the repository
        self.made = {}

    def file(self, name):
        return self.program.work / 'games' / f'{name}.omsave'

    def keep(self, name, build):
        """The base game `name`, built on the first wish."""
        if name not in self.made:
            path = self.file(name)
            path.parent.mkdir(parents=True, exist_ok=True)
            path.unlink(missing_ok=True)
            build(path)
            if not path.is_file():
                raise RuntimeError(f'base game {name}: {path} was not written')
            self.made[name] = path
        return self.made[name]

    def new_game(self, path, seed, options, empires=0, name='new'):
        extra = ['--empires', empires] if empires else []
        self.program.run('--seed', seed, *extra, '--save-to', path, name=name, script=new_game_script(options))

    def play(self, start, turns, path, name, log='error'):
        """Ends `turns` turns with no order of the human; returns the log."""
        return self.program.run('--load', start, '--turns', turns, '--save-to', path, '--frames', 2, name=name, log=log)

    def eight(self):
        """Eight empires with an advanced start, turn 0: the game most saves come from."""
        return self.keep('eight', lambda p: self.new_game(p, 16, [ADVANCED, PLAYERS, PLAYERS, PLAYERS]))

    def turn(self, turns):
        """The same game `turns` turns later, every window still unread."""
        return self.keep(f'eight-{turns}', lambda p: self.play(self.eight(), turns, p, f'eight-{turns}'))

    def read(self, turns):
        """The same game as after a player who has read every window: research goes on for long, colonies make trade goods."""
        return self.keep(f'eight-{turns}-read', lambda p: self.tidy(self.turn(turns), p, f'tidy-{turns}'))

    def table(self, name, rows):
        """The numbers of one table of the research rules."""
        lines = (self.rules / 'classic-1.31/research.rules').read_text(encoding='utf-8').split('\n')
        at = next(k for k, line in enumerate(lines) if line.startswith(f'table {name} '))
        return [[int(v) for v in line.split()] for line in lines[at + 1:] if re.match(r'\s*-?\d', line)][:rows]

    def full(self, save):
        """For looking around: a warship, a colony ship and an outpost ship stand at the home star, and battles are fought
        by hand, which also lets ships be refitted."""
        save.header_byte(BATTLES_BY_HAND_OFF, 0)
        home = self.home_star(save, 0)
        save.set('star', home, STAR_CONTROLLER, 'B', 0)  # the empire may settle here; the turn works this out
        self.add_ship(save, 0, home, False, hull=2, name='Testschiff')
        self.add_ship(save, 0, home, False, hull=2, weapons=(), kind=COLONY_SHIP, name='Siedlerschiff')
        self.add_ship(save, 0, home, False, hull=2, weapons=(), kind=OUTPOST_SHIP, name='Aussenposten')

    # ---- games of their own: hot seat, a mod, the sample campaigns -------------------------------------------------

    def quiet(self):
        """A few turns later than the other saves, after the council: the next turn brings nothing to tell."""
        save = Save(self.read(TURNS + 3))
        save.set_windows(0, [])
        return save

    def hot(self):
        """A hot seat game of two humans at its start."""
        return self.keep('hot', lambda p: self.program.run('--seed', 16, '--save-to', p, name='hot',
                                                           script=steps_script(HOTSEAT)))

    def hotseat(self):
        """The same, the two knowing each other."""
        save = Save(self.hot())
        for one, two in ((0, 1), (1, 0)):
            save.set('player', one, PLAYER_CONTACT + two, 'B', 1)
        return save

    def handover(self):
        """A hot seat game in which the second human is out: the program says so when the turn goes round."""
        save = Save(self.hot())
        save.set('player', 1, PLAYER_ELIMINATED, 'B', 1)
        return save

    def scripts(self):
        """A game with the script mod of test_mod.py, as saved when it starts: loading it asks whether the script may run,
        and then the script asks its first question."""
        mod = test_mod.write(self.program.work / 'mods')
        return Save(self.keep('mod-start', lambda p: self.program.run(
            '--seed', 16, '--mod', mod, '--save-to', p, name='mod-start', script=new_game_script([ADVANCED]))))

    def quick_save(self, path, name, args, steps):
        """One run that presses `steps`, the last of them F5; the quick save goes to `path`."""
        text = self.program.run(*args, name=name, script=steps_script(steps))
        quick = self.program.work / 'runs' / name / 'saves' / 'QUICKSAVE.omsave'
        if not quick.is_file():
            raise RuntimeError(f'{name}: no quick save was written: {text[-600:]}')
        shutil.copy2(quick, path)

    def campaign(self, name, sample, steps):
        """A sample campaign, played by `steps` and saved."""
        return Save(self.keep(name, lambda p: self.quick_save(
            p, name, ['--campaign', self.campaigns / sample], [*steps, 'key f5'])))

    def opening(self):
        """"The visitors" as the program saves it when its map begins: the adviser speaks when it is loaded."""
        return Save(self.keep('opening', lambda p: self.program.run(
            '--campaign', self.campaigns / 'the-visitors', '--save-to', p, name='opening',
            script=steps_script(['key enter'] * 6))))

    def guest(self):
        """The first map of "the visitors" after its opening: the guest comes at the next TURN."""
        return self.campaign('guest', 'the-visitors', VISITORS_OPENING)

    def council(self):
        """One turn later: the council meets at the second TURN from here."""
        return self.campaign('council', 'the-visitors', [*VISITORS_OPENING, *CAMPAIGN_TURN])

    def caravan(self):
        """The first map of "the caravan" with its goal all but reached and three leaders, of whom two can come along."""
        save = self.campaign('caravan', 'the-caravan', ['key enter'] * 10)
        for _ in range(3):
            leader = self.free_leader(save)
            save.set('leader', leader, LEADER_STATUS, 'B', ON_DUTY)
            save.set('leader', leader, LEADER_EMPLOYER, 'B', 0)
        save.set('player', 0, PLAYER_MONEY, 'i', 2000)
        return save

    def card(self):
        """The only map of "one map", its rival's colonies the player's own: the next turn wins the campaign."""
        save = self.campaign('card', 'one-map', ['key enter'] * 8)
        star = self.home_star(save, 1)
        for colony in save.colonies_of(1):
            save.set('colony', colony, COLONY_OWNER, 'B', 0)
        save.set('star', star, STAR_CONTROLLER, 'B', 0)
        save.set('star', star, STAR_COLONIES, 'B', 1)
        return save

    # ---- windows that wait when a save is loaded -------------------------------------------------------------------

    def unread(self, save):
        """The reports of the turn count as not read: the program looks for them after loading."""
        save.set_tail(REPORTS_DONE, 'B', save.tail(REPORTS_DONE) & ~1)

    def free_leader(self, save):
        """A leader record nobody employs."""
        for k in range(save.slots('leader')):
            if save.get('leader', k, LEADER_EMPLOYER) == 0xFF:
                return k
        raise RuntimeError('every leader is employed already')

    def leader_offer(self, save):
        leader = self.free_leader(save)
        save.set('leader', leader, LEADER_STATUS, 'B', OFFERED)
        save.set('leader', leader, LEADER_EMPLOYER, 'B', 0)
        save.set('player', 0, PLAYER_OFFER, 'B', leader)
        self.unread(save)

    def leader_level(self, save):
        leader = self.free_leader(save)
        save.set('leader', leader, LEADER_STATUS, 'B', ON_DUTY)
        save.set('leader', leader, LEADER_EMPLOYER, 'B', 0)
        save.set('leader', leader, LEADER_LEVEL, 'B', 1)
        self.unread(save)

    def science(self, save):
        """A field the empire has finished: the laboratory, then the choice of the next one."""
        apps = [row[0] for row in self.table('research.app', 212)]
        for field in range(1, 75):
            if save.get('player', 0, PLAYER_FIELDS + field) != KNOWN:
                continue
            if any(apps[a] == field and save.get('player', 0, PLAYER_APPS + a) == KNOWN for a in range(1, 212)):
                save.set('player', 0, PLAYER_TARGET, 'B', field)
                save.set('player', 0, PLAYER_BREAKTHROUGH, 'B', 1)
                self.unread(save)
                return
        raise RuntimeError('no finished field with an application was found')

    def advisor(self, save):
        """No field is being researched: the choice comes by itself."""
        save.set('player', 0, PLAYER_TARGET, 'B', 0)
        self.unread(save)

    def own_star(self, save):
        stars = [k for k in range(save.count('star')) if save.get('star', k, STAR_COLONIES) & 1]
        if not stars:
            raise RuntimeError('the player has no colony at any star')
        return stars[0]

    def arrival(self, save):
        star = self.own_star(save)
        save.set('star', star, STAR_ARRIVED, 'B', save.get('star', star, STAR_ARRIVED) | 1)
        save.set('star', star, STAR_SPECIAL, 'B', 0)
        self.unread(save)

    def summary(self, save):
        save.set_windows(0, ['summary'])

    def landing(self, save):
        colony = save.colonies_of(0)[-1]
        save.set_windows(0, [f'landing {save.get("colony", colony, 2, "H")}'])

    def picks(self, save):
        save.set('player', 0, PLAYER_TECH_62, 'B', KNOWN)
        save.set('player', 0, PLAYER_CHOSE_AGAIN, 'B', 0)
        self.unread(save)

    # ---- battles, monsters and the end of the game (they happen in the turn that TURN begins) -----------------------

    def war(self, save, other=ENEMY):
        for one, two in ((0, other), (other, 0)):
            save.set('player', one, PLAYER_TREATY + two, 'B', WAR)
            save.set('player', one, PLAYER_CONTACT + two, 'B', 1)
            save.set('player', one, PLAYER_MONEY, 'i', 30000)  # else ships are scrapped before the battle

    def home_star(self, save, empire):
        return save.get('planet', save.get('player', empire, PLAYER_HOME, 'H'), 2)

    def clear_ships(self, save, star, owners):
        """Takes away the ships of `owners` that stand at or fly to `star`."""
        for k in range(save.count('ship')):
            if save.get('ship', k, SHIP_OWNER) in owners and save.get('ship', k, 0x65, 'H') % 500 == star:
                save.set('ship', k, SHIP_MODE, 'B', UNUSED_SHIP)

    def add_ship(self, save, owner, star, arrives, hull=4, weapons=BEAMS, kind=WARSHIP, name='Testschiff'):
        """One ship in a free record. `arrives`: it is one turn away, so that nobody sends it elsewhere first."""
        slot = next((k for k in range(save.slots('ship'))
                     if k >= save.count('ship') or save.get('ship', k, SHIP_MODE) == UNUSED_SHIP), None)
        if slot is None:
            raise RuntimeError('no ship record is free')
        ship = bytearray(SHIP_BYTES)
        ship[0:15] = name.encode('ascii')[:14].ljust(15, b'\0')
        ship[0x10], ship[SHIP_KIND] = hull, kind
        ship[0x12:0x17] = bytes((2, 3, 4, 5, 2))  # shield, drive, speed, computer, armour
        for k, (weapon, number) in enumerate(weapons):
            shots = 10 if 21 <= weapon <= 26 else 5
            struct.pack_into('<HBBBBBB', ship, 0x1C + 8 * k, weapon, number, number, 16, 0, 0, shots)
        ship[0x5C], ship[0x5D], ship[0x60] = 8 * hull, owner, 12
        struct.pack_into('<H', ship, 0x5E, 100)
        x, y = save.get('star', star, 15, 'H'), save.get('star', star, 17, 'H')
        place = (1, star + 500, x + 12, y, 0, 3, 1) if arrives else (0, star, x, y, 0, 0, 0)
        struct.pack_into('<BBHHHBBB', ship, SHIP_OWNER, owner, *place)
        ship[0x71] = 3
        struct.pack_into('<h', ship, 0x74, -1)  # no officer
        for offset, byte in enumerate(ship):
            save.set('ship', slot, offset, 'B', byte)
        save.set_count('ship', max(save.count('ship'), slot + 1))
        return slot

    def computer_fights(self, save):
        save.header_byte(BATTLES_BY_HAND_OFF, 1)

    def attacked(self, save):
        """An enemy fleet arrives at a colony of the player, where ships of his stand: he is told, then the report."""
        star = self.home_star(save, 0)
        self.war(save)
        self.computer_fights(save)
        for _ in range(3):
            self.add_ship(save, 0, star, False)
            self.add_ship(save, ENEMY, star, True)

    def bombing(self, save):
        """Ships with bombs arrive at a colony nobody defends."""
        star = self.home_star(save, 0)
        self.war(save)
        self.clear_ships(save, star, (0,))
        for _ in range(4):
            self.add_ship(save, ENEMY, star, True, weapons=BOMBS)

    def invade(self, save):
        """The player's fleet and transports arrive at an enemy colony."""
        star = self.home_star(save, ENEMY)
        self.war(save)
        self.computer_fights(save)
        self.clear_ships(save, star, (ENEMY,))
        for _ in range(3):
            self.add_ship(save, 0, star, True, hull=5)
        for _ in range(4):
            self.add_ship(save, 0, star, True, hull=0, weapons=(), kind=TRANSPORT, name='Transporter')

    def monster(self, save):
        self.clear_ships(save, self.home_star(save, 0), (0,))
        save.set('player', 0, PLAYER_MONEY, 'i', 30000)
        self.add_ship(save, MONSTER, self.home_star(save, 0), True)

    def guardian(self, save):
        """A great fleet arrives at Orion: the guardian is beaten, and its film runs."""
        star = next((save.get('ship', k, 0x65, 'H') % 500 for k in range(save.count('ship'))
                     if save.get('ship', k, SHIP_OWNER) == GUARDIAN and save.get('ship', k, SHIP_MODE) != UNUSED_SHIP), None)
        if star is None:
            raise RuntimeError('no guardian was found')
        self.computer_fights(save)
        save.set('player', 0, PLAYER_MONEY, 'i', 30000)
        for _ in range(60):
            self.add_ship(save, 0, star, True, hull=5)

    def captured(self, save):
        """The only ship at the home star is one another empire built: scrapping it teaches what it is made of."""
        home = self.home_star(save, 0)
        self.clear_ships(save, home, (0,))
        ship = self.add_ship(save, 0, home, False, hull=3, name='Beuteschiff')
        save.set('ship', ship, SHIP_BUILDER, 'B', ENEMY)

    def won(self, save):
        """Every other empire is out of the game: the next turn ends it."""
        for empire in range(1, save.count('player')):
            save.set('player', empire, PLAYER_ELIMINATED, 'B', 1)

    def lost(self, save):
        save.set('player', 0, PLAYER_ELIMINATED, 'B', 1)

    def tidy(self, state, path, name):
        """Writes `state` to `path` as it is after a player who has answered every window."""
        save = Save(state)
        orders = [f'build-queue 0 {c} 0 -2 -1 -1 -1 -1 -1 -1' for c in save.colonies_of(0)]
        costs = [row[0] for row in self.table('research.field', 83)]
        app_field = [row[0] for row in self.table('research.app', 212)]
        quick = self.program.work / 'runs' / name / 'saves' / 'QUICKSAVE.omsave'
        keys = ['at 30 key enter', *away(60, 14), 'at 500 key f5', 'at 540 move 300 5']
        can_choose = [f for f in range(1, 75) if save.get('player', 0, PLAYER_FIELDS + f) == CAN_CHOOSE]
        log = ''
        for field in sorted(can_choose, key=lambda f: -costs[f]):  # the dearest field: nothing is finished soon
            for app in (a for a in range(1, 212) if app_field[a] == field):
                args = [x for o in [f'research 0 {field} {app}', *orders] for x in ('--order', o)]
                log = self.program.run('--load', state, *args, script=keys, name=name, expect=None)
                if quick.is_file():
                    done = Save(quick)
                    done.set('player', 0, 0x1EB, 'I', 0)  # no field is finished in the next turns
                    done.write(path)
                    return
        raise RuntimeError(f'{name}: no field of research could be chosen: {log[-600:]}')
