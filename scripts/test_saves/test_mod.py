# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""A small mod of our own, written for one test save (#2977): a question, a page with an order for the player, and panels. A save carries the scripts of its
mods, so the owner loads it without installing anything."""
import json
from pathlib import Path

ID = 'test.views'

_MANIFEST = {
    'format': 'openmoo2-mod',
    'format_version': '1.0',
    'package': {'id': ID, 'version': '1.0.0', 'title': 'title', 'summary': 'summary',
                'authors': [{'name': 'OpenMOO2 project', 'role': 'author'}], 'licence': 'AGPL-3.0-only',
                'languages': ['en', 'de'], 'default_language': 'en'},
    'panels': ['map', 'colony', 'colonies', 'fleets'],
    'orders': ['press'],
}

_TEXTS = {
    'en': {'title': 'Test Views', 'summary': 'A question, a page and panels for looking at them.',
           'ask': 'Travellers of the rim offer {money} for your research notes.', 'yes': 'Sell them', 'no': 'Send them away',
           'head': 'Your empire', 'text': 'This page is made by a mod. You have {1} {money}.', 'turn': 'Turn',
           'tax': 'Taxes {1} %', 'money': 'Money', 'bar': 'Treasury', 'colonies': 'Your colonies', 'colony': 'Colony', 'people': 'People'},
    'de': {'title': 'Testansichten', 'summary': 'Eine Frage, eine Seite und Felder zum Ansehen.',
           'ask': 'Reisende am Rand bieten {money} für deine Forschungsnotizen.', 'yes': 'Verkaufen',
           'no': 'Wegschicken', 'head': 'Dein Reich', 'text': 'Diese Seite macht ein Mod. Du hast {1} {money}.',
           'tax': 'Steuern {1} %', 'turn': 'Spielzug', 'money': 'Geld', 'bar': 'Staatskasse', 'colonies': 'Deine Kolonien', 'colony': 'Kolonie',
           'people': 'Bewohner'},
}

_MAIN = """on("turn_start", function(event)
  act.ask(1, "ask", { "yes", "no", closed = "no" })
end)
"""

_WINDOW = """on("page", function(event)
  page.heading("head")
  page.text("text")
  page.number(game.own("treasury"))
  page.bar("bar", game.own("treasury"), 5000)
  page.button("tax", "tax", 30) page.number(30)
  page.table()
  page.column("colony") page.column("people")
  for i = 1, game.own("colonies") do
    page.row()
    page.colony_name(i) page.number(game.colony(i, "population"))
  end
end)

on("press", function(event)
  act.tax(event.number)
end)

on("panel", function(event)
  page.bar("bar", game.own("treasury"), 5000)
end)
"""


def write(folder):
    """Writes the mod's folder into `folder`; returns it."""
    mod = Path(folder) / ID
    (mod / 'text').mkdir(parents=True, exist_ok=True)
    (mod / 'script').mkdir(exist_ok=True)
    (mod / 'mod.json').write_text(json.dumps(_MANIFEST, indent=2), encoding='utf-8')
    for language, texts in _TEXTS.items():
        (mod / 'text' / f'{language}.json').write_text(json.dumps(texts, ensure_ascii=False, indent=2), encoding='utf-8')
    (mod / 'script/main.lua').write_text(_MAIN, encoding='utf-8')
    (mod / 'script/window.lua').write_text(_WINDOW, encoding='utf-8')
    return mod
