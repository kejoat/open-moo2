# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The catalogue of the test saves (#2977): how every screen of the program is reached, and which save shows it.

One entry for each view. `screens` are the names of the program's screens the view opens (screens.screen_names): a test holds
the catalogue against the source, so a new screen cannot be forgotten. The German texts are for the owner's page; the words in
capitals are the ones on the buttons of the game.
"""
from dataclasses import dataclass, field

# Where a view is reached: from the main menu, in any running game, with a test save of its own, with one of the older
# saves of the scenes, only at the start of a sample campaign, or with no save at all.
MENU, GAME, SAVE, SCENES, START, NEVER = 'menu', 'game', 'save', 'scenes', 'start', 'never'

# Playthrough folders: key -> (folder name, which is what the owner reads, and the ruler's name, which the list of the
# load page shows as the title of the playthrough; at most 19 letters).
FOLDERS = {
    'full': ('Volles Spiel - Listen, Kolonie, Flotte', 'Volles Spiel'),
    'news': ('Meldungen - Anfuehrer, Forschung', 'Meldungen'),
    'battle': ('Kampf - Angriff, Bomben, Boden', 'Kampf'),
    'end': ('Ende - Sieg und Niederlage', 'Spielende'),
    'two': ('Zu zweit - Uebergabe und Antwort', 'Zu zweit'),
    'mods': ('Mods - Frage, Seite, Skripte', 'Mods'),
    'campaign': ('Kampagne - Anfuehrer, Stationen', 'Kampagne'),
}


@dataclass(frozen=True)
class Save:
    """One test save: its folder, and its name in the list (at most 36 letters, ASCII)."""

    folder: str
    title: str


SAVES = {
    'full': Save('full', 'Volles Spiel - Listen und Kolonie'),
    'leader_offer': Save('news', 'Anfuehrer bietet sich an'),
    'leader_level': Save('news', 'Anfuehrer mit neuem Rang'),
    'science': Save('news', 'Forschung fertig'),
    'advisor': Save('news', 'Neues Forschungsfeld waehlen'),
    'arrival': Save('news', 'Schiffe kommen an'),
    'summary': Save('news', 'Rundenbericht'),
    'landing': Save('news', 'Neue Kolonie landet'),
    'picks': Save('news', 'Rasse neu waehlen'),
    'monster': Save('news', 'Monster fordert Geld - TURN'),
    'attacked': Save('battle', 'Du wirst angegriffen - TURN'),
    'bombing': Save('battle', 'Bomben auf deine Kolonie - TURN'),
    'invade': Save('battle', 'Invasion, Bodenkampf - TURN'),
    'won': Save('end', 'Sieg - TURN'),
    'lost': Save('end', 'Niederlage - TURN'),
    'quiet': Save('news', 'Ruhige Runde - TURN'),
    'captured': Save('news', 'Beuteschiff verschrotten'),
    'guardian': Save('battle', 'Orion, Waechter faellt - TURN'),
    'hotseat': Save('two', 'Hotseat - zu zweit'),
    'handover': Save('two', 'Hotseat - einer ist ausgeschieden'),
    'scripts': Save('mods', 'Spiel mit Skript-Mod'),
    'opening': Save('campaign', 'Besucher - der Ratgeber spricht'),
    'guest': Save('campaign', 'Besucher - der Gast kommt - TURN'),
    'council': Save('campaign', 'Besucher - der Rat, zweimal TURN'),
    'card': Save('campaign', 'Eine Karte - gewonnen, TURN'),
    'caravan': Save('campaign', 'Karawane - Anfuehrer mitnehmen TURN'),
    # the older saves of the scenes (local/ops/scenes): only listed and proven, never written
    'scene1': Save('Scenes 1-6', 'Scene 1 Council 8'),
    'scene2': Save('Scenes 1-6', 'Scene 2 Audience'),
    'scene3': Save('Scenes 1-6', 'Scene 3 News'),
    'scene4': Save('Scenes 1-6', 'Scene 4 Invaders'),
    'scene6': Save('Scenes 1-6', 'Scene 6 Battle'),
}


@dataclass(frozen=True)
class View:
    """One view of the program."""

    screens: tuple          # the names of the screens it opens, the one that has to open first
    title: str              # German, for the page
    kind: str               # MENU, GAME, SAVE, SCENES or NEVER
    say: str                # German: what to do, or why there is no save
    steps: tuple = ()       # the same as lines of an input script, without their ticks
    save: str = ''          # key of SAVES
    args: tuple = ()        # switches of the program for the proof
    run: dict = field(default_factory=dict)  # more for Program.run: settings, skip_intro


def click(x, y, button=''):
    return f'click {x} {y}' + (f' {button}' if button else '')


# A save of a campaign made on a new map shows the briefing again and asks for the home star's name: send both away.
BRIEFED = ('key enter', 'wait 30') * 3
# From "the caravan" to the choice of the leaders: its first map is won with this TURN.
TO_THE_LEADERS = (*BRIEFED, 'key t', 'wait 60', 'key y', 'wait 200', 'key enter', 'wait 80', 'key enter', 'wait 120')
# Steps that many views begin with.
NEW = (click(490, 183),)                              # NEW GAME
RULES = (*NEW, click(480, 403))                       # ACCEPT of the options
RACES = (*RULES, click(530, 451))                     # ACCEPT of the rules
NAME = (*RACES, click(410, 351))                      # a race
FLAG = (*NAME, click(322, 238))                       # the name
COLONY = (click(48, 453), click(45, 47))              # COLONIES, the first colony
MENU_KEY = ('key f10',)                               # the window of GAME
STAR = (click(487, 243),)                             # the home star on the map
CLASSIC = ('--classic',)
VISITORS = ('--campaign', '{samples}/the-visitors')
EDITOR = ('--campaign-dir', '{work}/campaigns')       # a run without a window has no folder of campaigns by itself


def settings(text):
    """A settings file with one more setting than the plain one."""
    return {'settings': '[controls]\nquick_save = true\n' + text}


def menu(screens, title, say, steps=(), **more):
    return View(tuple(screens.split()), title, MENU, say, tuple(steps), **more)


def game(screens, title, say, steps=(), **more):
    return View(tuple(screens.split()), title, GAME, say, tuple(steps), **more)


def saved(screens, title, save, say, steps=(), **more):
    return View(tuple(screens.split()), title, SAVE, say, tuple(steps), save, **more)


def scene(screens, title, save, say, steps=(), **more):
    return View(tuple(screens.split()), title, SCENES, say, tuple(steps), save, **more)


def start(screens, title, say, steps=(), **more):
    return View(tuple(screens.split()), title, START, say, tuple(steps), **more)


def never(screens, title, say):
    return View(tuple(screens.split()), title, NEVER, say)


VIEWS = (
    # ---- saves of their own -------------------------------------------------------------------------------------
    saved('leader-offer', 'Anführer bietet seine Dienste an', 'leader_offer', 'Laden: das Fenster ist sofort da.'),
    saved('leader-notice', 'Anführer erreicht einen neuen Rang', 'leader_level', 'Laden: das Fenster ist sofort da.'),
    saved('science', 'Labor: Forschung abgeschlossen', 'science', 'Laden: die Szene ist sofort da.'),
    saved('research-advisor', 'Berater: nächstes Forschungsfeld', 'advisor', 'Laden: das Fenster ist sofort da.'),
    saved('arrival-report', 'Bericht: eigene Schiffe kommen an', 'arrival', 'Laden: das Fenster ist sofort da.'),
    saved('turn-summary', 'Zusammenfassung der Runde', 'summary', 'Laden: das Fenster ist sofort da.'),
    saved('landing', 'Landung einer neuen Kolonie', 'landing', 'Laden: die Szene läuft sofort.'),
    saved('picks-again', 'Eigenschaften des Volks neu wählen', 'picks', 'Laden: das Fenster ist sofort da.'),
    saved('scrap-report', 'Bericht nach dem Verschrotten eines erbeuteten Schiffs', 'captured',
          'Laden, FLEETS, das Schiff anklicken, SCRAP, YES.',
          [click(199, 453), click(375, 81), click(585, 394), 'key y', 'wait 60']),
    saved('turn-note', 'Hinweis nach einer ruhigen Runde', 'quiet',
          'Nur mit ausgeschalteter Einstellung „Turn wait“: Laden, dann TURN.', ['key t', 'snap 8'],
          run=settings('[gameplay]\ngame_turn_wait = false\n')),
    saved('monster-demand', 'Ein Monster fordert Geld', 'monster', 'Laden, dann TURN (Taste T).', ['key t', 'wait 150']),
    saved('battle-target combat-report', 'Schlacht mit eigenen Schiffen: Ziel wählen, dann der Kampfbericht', 'attacked',
          'Laden, dann TURN. Den Gegner wählen (oder zweimal Enter), dann kommt der Bericht.',
          ['key t', 'wait 120', 'snap', 'key enter', 'wait 60', 'key enter', 'wait 120', 'snap']),
    saved('battle-attacked bombing-report', 'Du wirst angegriffen, dann der Bericht über die Bomben', 'bombing',
          'Laden, dann TURN. Die Meldung und den Kampfbericht mit Enter schließen, dann kommt der Bericht über die Bomben.',
          ['key t', 'wait 120', 'snap', 'key enter', 'wait 120', 'snap', 'key enter', 'wait 150', 'snap']),
    saved('colony-popup ground-combat', 'Nach dem Sieg über einem Planeten, dann der Bodenkampf', 'invade',
          'Laden, TURN, den Planeten wählen (zweimal Enter), den Kampfbericht mit Enter schließen, dann INVADE.',
          ['key t', 'wait 90', 'key enter', 'wait 60', 'key enter', 'wait 200', 'key enter', 'wait 200', 'snap',
           click(422, 296), 'snap 80']),
    saved('notice-box', 'Hinweisfenster, hier: mit diesem Volk ist schon Krieg', 'attacked',
          'Laden, RACES, DECLARE WAR, dann das Bild unter dem ersten.',
          [click(420, 453), click(377, 453), click(58, 197)]),
    saved('score hall-of-fame', 'Sieg: Film, Punktestand und Ruhmeshalle', 'won', 'Laden, TURN, dann weiterklicken.',
          ['key t', 'wait 200', 'key enter', 'wait 100', 'snap', 'key enter', 'wait 100', 'key enter', 'wait 100', 'snap',
           'key enter', 'wait 60']),
    saved('score', 'Niederlage: Film und Punktestand', 'lost', 'Laden, TURN, den Film wegklicken.',
          ['key t', 'wait 200', 'key enter', 'wait 100', 'snap', 'key enter', 'wait 60']),
    saved('event-clip', 'Film eines Ereignisses: der Wächter fällt', 'guardian',
          'Laden, dann TURN, die Frage mit Enter beantworten.',
          ['key t', 'wait 120', 'key enter', 'wait 200', 'key enter', 'wait 200']),
    saved('next-player', 'Hotseat: wer ist dran?', 'hotseat', 'Laden: die Frage ist sofort da.'),
    saved('hand-over', 'Hotseat: Rechner weitergeben', 'handover', 'Laden: die Seite ist sofort da.'),
    saved('human-answer', 'Hotseat: der andere Mensch antwortet', 'hotseat',
          'Laden, Spieler wählen, RACES, AUDIENCE, sein Bild, Vertrag vorschlagen.',
          [click(250, 222), 'wait 60', 'key enter', 'wait 30', click(421, 447), click(378, 432), click(60, 93),
           'wait 400', click(70, 145), 'wait 100', click(70, 145), 'wait 100']),
    saved('campaign-script confirm-box', 'Rückfrage zu einem Skript im Spielstand', 'scripts',
          'Laden: die Frage ist sofort da.'),
    saved('mod-page game-scripts', 'Seite eines Mods und Liste der Skripte', 'scripts',
          'Laden, YES, die Frage mit Esc schließen, Heimatstern mit Enter, dann Taste X (Seite des Mods) und M (Skripte).',
          ['wait 30', 'key y', 'wait 60', 'key escape', 'wait 30', 'key enter', 'wait 30', 'key x', 'wait 60', 'snap',
           'key m', 'wait 60', 'snap']),
    saved('mod-orders', 'Hinweis: ein Mod hat Befehle gegeben', 'scripts',
          'Laden, YES, die Frage mit Esc schließen. In der Liste der Skripte (Taste M auf der Seite des Mods) die Befehle '
          'erlauben, dann auf der Seite (Taste X) den Knopf „Steuern 30 %“.',
          ['wait 30', 'key y', 'wait 60', 'key escape', 'wait 30', 'key enter', 'wait 30', 'key x', 'wait 60', 'key m',
           'wait 60', 'key 5', 'key escape', 'wait 30', 'key x', 'wait 60', click(98, 168), 'wait 60']),
    saved('choice-box', 'Frage mit Antworten (Mod oder Kampagne)', 'scripts', 'Laden, YES: die Frage ist da.',
          ['wait 30', 'key y', 'wait 60']),
    saved('portrait-box', 'Kampagne: ein Anführer spricht', 'opening', 'Laden: das Fenster ist sofort da.'),
    saved('room-invaders', 'Kampagne: Gespräch mit den Eindringlingen', 'guest',
          'Laden, die Texte mit Enter wegklicken, dann TURN und YES.', [*BRIEFED, 'key t', 'wait 60', 'key y', 'wait 200']),
    saved('room-council', 'Kampagne: Sitzung des Rats', 'council',
          'Laden, den Kasten mit Enter schließen, TURN (und YES), dann noch einmal TURN.',
          ['key enter', 'wait 30', 'key t', 'wait 60', 'key y', 'wait 200', 'key t', 'wait 60', 'key y', 'wait 300']),
    saved('campaign-goals', 'Kampagne: Ziele der Karte', 'caravan', 'Laden, die Texte mit Enter wegklicken, dann Taste O.',
          [*BRIEFED, 'key o']),
    saved('campaign-result campaign-card', 'Kampagne: Seite nach der Karte, am Ende die Karte mit allen Zahlen', 'card',
          'Laden, Texte wegklicken, TURN und YES, dann mit Enter weiter: erst die Seite „Sieg“, zuletzt die Karte.',
          [*BRIEFED, 'key enter', 'wait 30', 'key t', 'wait 60', 'key y', 'wait 200', *('key enter', 'wait 80') * 3, 'snap',
           *('key enter', 'wait 80') * 2, 'snap']),
    saved('campaign-stations', 'Kampagne: Liste der Stationen', 'caravan',
          'Laden, TURN wie bei „Anführer mitnehmen“. Bei der Wahl der Anführer abbrechen (Esc, YES), dann CAMPAIGN, '
          'STATIONS (Taste S).',
          [*TO_THE_LEADERS, 'key escape', 'wait 80', 'key y', 'wait 150', click(490, 206), 'wait 80', 'key s', 'wait 80']),
    saved('campaign-leaders', 'Kampagne: Anführer auf die nächste Karte mitnehmen', 'caravan',
          'Laden, Texte wegklicken, TURN, YES, dann weiterklicken, bis die Anführer zur Wahl stehen.',
          [*TO_THE_LEADERS]),
    # ---- the older saves of the scenes --------------------------------------------------------------------------
    scene('council', 'Der Rat wählt', 'scene1', 'Laden, dann TURN (Taste T).', ['key t', 'wait 90']),
    scene('audience', 'Audienz: ein anderes Volk spricht', 'scene2', 'Laden, dann TURN.', ['key t', 'wait 500']),
    scene('news', 'Nachrichtenstudio', 'scene3', 'Laden, dann TURN.', ['key t', 'wait 90']),
    scene('invader-room', 'Die Höhle der Eindringlinge', 'scene4', 'Laden, dann TURN.', ['key t', 'wait 60']),
    scene('battle-target tactical', 'Schlacht: Ziel wählen, dann Kampf von Hand', 'scene6',
          'Laden, TURN, dann den Planeten links anklicken (oder zweimal Enter).',
          ['key t', 'wait 90', 'snap', 'key enter', 'wait 60', 'key enter', 'wait 60', 'snap']),
    # ---- in any running game ------------------------------------------------------------------------------------
    game('galaxy-map', 'Sternenkarte', 'Nach dem Laden.'),
    game('colonies-list', 'Liste der Kolonien', 'COLONIES', [click(48, 453)]),
    game('planets-list', 'Liste der Planeten', 'PLANETS', [click(123, 453)]),
    game('fleets', 'Flottenübersicht', 'FLEETS', [click(199, 453)]),
    game('leaders', 'Anführer', 'LEADERS', [click(346, 453)]),
    game('races', 'Beziehungen zu den Völkern', 'RACES', [click(420, 453)]),
    game('report', 'Bericht über ein Volk', 'RACES, REPORT, dann das Bild eines Volks.',
         [click(420, 453), click(470, 431), click(58, 90)]),
    game('audience', 'Audienz selbst rufen', 'RACES, AUDIENCE, dann das Bild eines Volks.',
         [click(420, 453), click(377, 431), click(58, 90), 'wait 500']),
    game('confirm-box', 'Rückfrage, hier: Krieg erklären', 'RACES, DECLARE WAR, dann das Bild eines Volks.',
         [click(420, 453), click(377, 453), click(58, 90)]),
    game('info', 'Informationen', 'INFO', [click(494, 453)]),
    game('tax-box', 'Steuersatz', 'Klick auf das Geld rechts oben.', [click(579, 84)]),
    game('summary-box', 'Aufstellung einer Zahl', 'Klick auf die Kommandopunkte (zweites Feld rechts).', [click(579, 157)]),
    game('freighter-box', 'Frachter', 'Klick auf die Frachter (viertes Feld rechts).', [click(579, 305)]),
    game('research-box', 'Forschung wählen', 'Klick auf das Labor rechts unten.', [click(575, 380)]),
    game('research-help', 'Hilfe zu einer Forschung', 'Labor rechts unten, dann Rechtsklick auf eine Zeile.',
         [click(575, 380), click(200, 75, 'right')]),
    game('find', 'Stern suchen', 'Taste J.', ['key j']),
    game('notes', 'Notizen zur Karte', 'Taste B.', ['key b']),
    game('note-edit', 'Notiz zu einem Stern schreiben', 'Einen Stern anklicken, dann die Zeile unter dem Fenster.',
         [*STAR, click(197, 306)]),
    game('message-log', 'Log der Meldungen', 'Taste M.', ['key m']),
    game('replay', 'Wiederholung des Spiels', 'Taste V.', ['key v']),
    game('key-help', 'Hilfe zu den Tasten', 'Taste F1.', ['key f1']),
    game('encyclopedia', 'Lexikon', 'Taste H.', ['key h']),
    game('tech-tree', 'Technikbaum', 'Taste H, dann TECH TREE.', ['key h', click(320, 446)]),
    game('ship-design', 'Schiffe entwerfen', 'Taste D.', ['key d']),
    game('star-system-popup', 'Fenster eines Sternsystems', 'Einen Stern anklicken, z. B. Sol.', STAR),
    game('titled-box', 'Kasten mit Überschrift, hier: Daten eines Planeten',
         'Stern anklicken, dann Rechtsklick auf einen Planeten.', [*STAR, click(281, 114, 'right')]),
    game('fleet-panel', 'Fenster einer Flotte auf der Karte', 'Klick auf ein Schiff neben einem Stern.', [click(500, 234)]),
    game('ship-window', 'Daten eines Schiffs', 'FLEETS, Rechtsklick auf ein Schiff.',
         [click(199, 453), click(375, 77, 'right')]),
    game('colony', 'Kolonie', 'COLONIES, Klick auf den Namen einer Kolonie.', COLONY),
    game('build', 'Bauauftrag', 'In der Kolonie: CHANGE.', [*COLONY, click(548, 132)]),
    game('build-lists', 'Baulisten', 'In der Kolonie: Taste Q.', [*COLONY, 'key q']),
    game('build-list-edit', 'Bauliste bearbeiten', 'In der Kolonie: Taste Q, dann NEW.', [*COLONY, 'key q', click(203, 427)]),
    game('colony-send-box', 'Siedler verschicken: Zielkolonie', 'In der Kolonie eine Figur anklicken, dann den Knopf darunter.',
         [*COLONY, click(322, 72), click(320, 170)]),
    game('summary-box', 'Aufstellung einer Kolonie-Zahl', 'In der Kolonie auf die Industrie-Zeile klicken.',
         [*COLONY, click(150, 104)]),
    game('garrison-box', 'Besatzung der Kolonie', 'In der Kolonie auf die Soldaten unten links klicken.',
         [*COLONY, click(14, 462)]),
    game('confirm-box', 'Gebäude verkaufen', 'In der Kolonie ein Gebäude anklicken.', [*COLONY, click(325, 345)]),
    game('game-menu', 'Menü GAME', 'Knopf GAME oben (oder F10).', MENU_KEY),
    game('load-list', 'Laden aus dem Spiel', 'GAME, LOAD GAME.', [*MENU_KEY, click(343, 82)]),
    game('save-list', 'Speichern', 'GAME, SAVE GAME.', [*MENU_KEY, click(222, 82)]),
    game('delete-box', 'Rückfrage: Spielstand löschen', 'Schnell speichern (F5), GAME, LOAD GAME, dann Taste Entf und den Spielstand anklicken.',
         ['key f5', 'wait 60', *MENU_KEY, click(343, 82), 'key delete', click(300, 50)]),
    game('own-files', 'Liste der eigenen Bilder und Zeiger',
         'GAME, GRAPHICS, ganz unten „Own pictures and pointers...“. Die Liste der Töne steht unter SOUND.',
         [*MENU_KEY, click(222, 210), 'key up', 'key space']),
    game('settings', 'Einstellungen', 'GAME, dann GRAPHICS, SOUND, GAMEPLAY, CONTROLS, INTERFACE oder ACCESSIBILITY.',
         [*MENU_KEY, click(222, 210)]),
    game('mods', 'Mods dieses Spiels', 'GAME, MODS.', [*MENU_KEY, click(222, 345)]),
    game('planet-choice', 'Planet für ein Schiff wählen', 'Die eigene Flotte bei Sol anklicken, dann COLONIZE.',
         [click(500, 234), click(120, 286)]),
    game('refit-ships refit-designs', 'Schiffe umrüsten', 'COLONIES, Sol III, CHANGE, Taste R, dann ein Schiff.',
         [click(48, 453), click(555, 81), 'key r', 'snap', click(188, 77), 'snap']),
    game('rules-change', 'Regeln im laufenden Spiel ändern', 'GAME, GAMEPLAY, „Rules of this game“, eine Regel, ACCEPT.',
         [*MENU_KEY, 'key p', click(200, 86), click(243, 231), click(530, 458)]),
    game('key-page', 'Tasten selbst belegen', 'GAME, CONTROLS, „Change the keys...“.',
         [*MENU_KEY, click(343, 255), click(190, 85)]),
    game('battle-panel-page', 'Kacheln des Schlachtfelds einstellen', 'GAME, INTERFACE, ganz unten „Tiles of the battle panel...“.',
         [*MENU_KEY, click(222, 300), 'key up', 'key space']),
    game('import', 'Andere Spieldaten übernehmen', 'GAME, INTERFACE, „Other copy of the game...“, dann YES.',
         [*MENU_KEY, click(222, 300), click(190, 135), 'key y']),
    game('help-box', 'Hilfefenster', 'Rechtsklick auf FLEETS.', [click(199, 453, 'right')]),
    game('build-targets', 'Baulisten: Zielkolonien wählen', 'COLONIES, Taste Q, NEW, wählen, zweimal Enter.',
         ['key c', 'key q', 'key n', 'key tab', 'key space', 'key enter', 'key enter']),
    game('growing-box', 'Aufwachsendes Fenster', 'Nur mit der Einstellung „expanding help“: einen Stern anklicken.',
         [*STAR, 'snap 6'], run=settings('[graphics]\ngame_expanding_help = true\n')),
    game('run-turns', 'Runden laufen lassen', 'Nur mit der Einstellung „Run turns“: Umschalt+T.', ['key shift+t', 'snap 1'],
         run=settings('[gameplay]\nrun_turns = true\n')),
    game('map-distance', 'Entfernung messen (nur Classic)', 'Im Classic-Modus: F9, dann mit der Maus von Stern zu Stern.',
         ['key f9', click(487, 243), 'move 265 150'], args=CLASSIC),
    game('map-zoom', 'Karte vergrößern (nur Classic)', 'Im Classic-Modus: Taste +.', ['key +'], args=CLASSIC),
    # ---- from the main menu -------------------------------------------------------------------------------------
    menu('main-menu', 'Hauptmenü', 'Programm starten.'),
    menu('load-list', 'Spielstände laden', 'LOAD GAME.', [click(490, 161)]),
    menu('new-game-options', 'Neues Spiel: Einstellungen', 'NEW GAME.', NEW),
    menu('rules', 'Neues Spiel: Regeln', 'NEW GAME, ACCEPT.', RULES),
    menu('galaxy-settings', 'Regeln: Galaxie', 'NEW GAME, ACCEPT, Taste G.', [*RULES, 'key g']),
    menu('race-select', 'Neues Spiel: Volk wählen', 'NEW GAME, ACCEPT, ACCEPT.', RACES),
    menu('ruler-name', 'Neues Spiel: Name', 'Ein Volk wählen.', NAME),
    menu('banner-select', 'Neues Spiel: Farbe', 'Namen bestätigen.', FLAG),
    menu('home-star-prompt', 'Neues Spiel: Name des Heimatsterns', 'Farbe wählen.', [*FLAG, click(137, 190), 'wait 60']),
    menu('options', 'Options', 'OPTIONS.', [click(490, 251)]),
    menu('mods', 'Mods', 'MODS.', [click(490, 274)]),
    menu('hall-of-fame', 'Ruhmeshalle', 'HALL OF FAME.', [click(490, 297)]),
    menu('campaign-list', 'Kampagnen', 'CAMPAIGN.', [click(490, 206)]),
    menu('multiplayer-setup', 'Mehrspieler: Einstellungen', 'MULTI PLAYER (Taste M).', ['key m']),
    menu('campaign-editor', 'Eigene Kampagne bauen', 'CAMPAIGN, MAKE YOUR OWN.', [click(490, 206), click(379, 428)],
         args=EDITOR),
    menu('video', 'Filme', 'Programm starten: vor dem Menü laufen die Filme.', ['wait 100'], run={'skip_intro': False}),
    menu('custom-race', 'Neues Spiel: eigenes Volk', 'NEW GAME, ACCEPT, ACCEPT, CUSTOM, dann ein Bild.',
         [*RACES, click(538, 400), click(400, 158)]),
    menu('hotseat-setup', 'Hotseat: Mitspieler', 'MULTI PLAYER, START NEW GAME, Einstellungen, Volk, Name, Farbe.',
         ['key m', click(425, 177), click(480, 403), 'key enter', click(410, 351), 'key enter', click(137, 190)]),
    menu('warning-box', 'Warnung, hier: keine Frachter', 'In einem neuen Spiel auf die Frachter klicken (rechts).',
         [*FLAG, click(137, 190), 'key enter', 'wait 60', click(579, 305)]),
    # ---- only at the start of a sample campaign -----------------------------------------------------------------
    start('room-news video room-audience', 'Kampagne: Nachrichtenstudio, Film und Audienz',
          'Läuft beim Start der Beispiel-Kampagne „The Visitors“: openmoo2 --campaign '
          '<Projektordner>\\docs\\design\\campaign-format\\the-visitors. Kein Spielstand führt dorthin.',
          ['snap', 'key enter', 'snap 90', 'key enter', 'key enter', 'key enter', 'wait 60', 'snap'], args=VISITORS),
    # ---- no save leads there ------------------------------------------------------------------------------------
    never('net-room', 'Netzwerk: Warteraum', 'Nur mit einem Netzwerkspiel: MULTI PLAYER, Network, Host.'),
    never('tactical-board', 'Schlacht: Schiff entern',
          'Im Kampf von Hand (z. B. „Scene 6 Battle“): neben ein Schiff ohne Schild fliegen, Taste B, das Schiff anklicken. '
          'Das Prüfskript hat diese Ansicht nicht ausprobiert.'),
    never('net-join', 'Netzwerk: beitreten', 'Nur mit Netzwerk: MULTI PLAYER, Network, JOIN GAME. Das Prüfskript öffnet '
          'kein Netzwerk und hat diese Ansicht nicht ausprobiert.'),
    never('multiplayer-load', 'Classic: Hotseat-Spielstand laden',
          'Nur im Classic-Modus, der nur seine eigenen Speicherplätze kennt: dort ein Hotseat-Spiel speichern, dann '
          'MULTI PLAYER, LOAD GAME.'),
    never('campaign-maps', 'Kampagne: Karten werden gebaut',
          'Erscheint nur kurz beim Start einer Kampagne mit mehr als fünf weiteren Karten; keine Beispiel-Kampagne hat so '
          'viele.'),
    never('turn-windows', 'Netzwerk: Fenster beim Gast', 'Nur als Gast eines Netzwerkspiels, mit zweitem Rechner.'),
    never('no-menu', 'Start ohne passende Spieldaten', 'Nur wenn der Datenordner fehlt oder unvollständig ist.'),
    never('test-pattern', 'Testbild', 'Nur ohne Fenster und ohne Spieldaten (für Entwickler).'),
    never('chain turn-battles', 'Unsichtbare Halter', 'Haben kein eigenes Bild: sie reihen Szenen und Schlachten aneinander.'),
)
