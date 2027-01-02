# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The German page and the text list of the test saves (#2977): which save shows what, and what no save can show."""
import html
from pathlib import Path

from catalogue import FOLDERS, GAME, MENU, NEVER, SAVE, SAVES, SCENES, START

HEADINGS = {
    SAVE: ('Neue Spielstände', 'Jeder Stand liegt in einem eigenen Ordner unter saves-testing.'),
    SCENES: ('Schon vorhanden: „Scenes 1-6“', 'Diese Ansichten zeigen die Stände, die es schon gab.'),
    GAME: ('In jedem laufenden Spiel', 'Kein eigener Stand nötig. Mit „Volles Spiel“ sind die Listen gefüllt.'),
    MENU: ('Vom Hauptmenü aus', 'Kein Spielstand nötig.'),
    START: ('Nur beim Start einer Beispiel-Kampagne', 'Diese Szenen laufen, bevor gespeichert werden kann.'),
    NEVER: ('Geht mit keinem Spielstand', 'Hier steht, wie man die Ansicht sonst sieht.'),
}
HOW_TO_LOAD = ('Hauptmenü, LOAD GAME, FOLDER, „Choose Folder“, dann %APPDATA%\\OpenMOO2\\saves-testing, den Ordner und '
               'den Spielstand wählen.')

_STYLE = """
body{margin:0;background:#15171b;color:#d6d9de;font:15px/1.45 "Segoe UI",sans-serif}
main{max-width:1180px;margin:0 auto;padding:24px}
h1{font-size:24px;margin:0 0 4px}h2{font-size:18px;margin:36px 0 4px}p{margin:0 0 12px;color:#9aa0a9}
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(270px,1fr));gap:16px}
.card{background:#22252b;border:1px solid #4a505a;box-shadow:inset 0 1px #5d646f;padding:10px}
.card img{display:block;width:100%;height:auto;border:1px solid #000}
.shots{display:grid;gap:6px;margin-bottom:8px;align-items:start}.shots.many{grid-template-columns:1fr 1fr}
.card b{display:block}.where{color:#8fd08f;margin:2px 0}.say{color:#b9bec6}
code{font-size:12px;color:#7f8690}
"""


def _where(view):
    if view.kind in (SAVE, SCENES):
        save = SAVES[view.save]
        return f'{FOLDERS[save.folder][0]} / {save.title}' if view.kind == SAVE else f'{save.folder} / {save.title}'
    return ''


def write_page(folder, views, pictures):
    """`views`: the catalogue; `pictures`: view number -> file names below `folder`/img. Returns the page."""
    parts = ['<!doctype html><html lang="de"><head><meta charset="utf-8"><title>Test-Spielstände</title>',
             f'<style>{_STYLE}</style></head><body><main><h1>Test-Spielstände: welcher zeigt was</h1>',
             f'<p>So lädst du einen Stand: {html.escape(HOW_TO_LOAD)}</p>']
    for kind, (heading, about) in HEADINGS.items():
        chosen = [(n, v) for n, v in enumerate(views) if v.kind == kind]
        if not chosen:
            continue
        parts.append(f'<h2>{html.escape(heading)} ({len(chosen)})</h2><p>{html.escape(about)}</p><div class="grid">')
        for number, view in chosen:
            parts.append('<div class="card">')
            if number in pictures:
                parts.append('<div class="shots many">' if len(pictures[number]) > 1 else '<div class="shots">')
                for name in pictures[number]:
                    source = f'img/{name}'
                    parts.append(f'<a href="{source}"><img src="{source}" alt="{html.escape(view.title)}" loading="lazy"></a>')
                parts.append('</div>')
            parts.append(f'<b>{html.escape(view.title)}</b>')
            if where := _where(view):
                parts.append(f'<div class="where">{html.escape(where)}</div>')
            parts.append(f'<div class="say">{html.escape(view.say)}</div><code>{", ".join(view.screens)}</code></div>')
        parts.append('</div>')
    parts.append('</main></body></html>\n')
    page = Path(folder) / 'index.html'
    page.write_text(''.join(parts), encoding='utf-8')
    return page


def index_text(views):
    """The same as a plain list, for the folder of the test saves."""
    lines = ['Welcher Spielstand zeigt was', '', HOW_TO_LOAD, '']
    for kind, (heading, about) in HEADINGS.items():
        chosen = [v for v in views if v.kind == kind]
        if not chosen:
            continue
        lines += ['', heading.upper(), about, '']
        for view in chosen:
            lines.append(f'- {view.title}' + (f'  ->  {_where(view)}' if _where(view) else ''))
            lines.append(f'    {view.say}')
    return '\n'.join(lines) + '\n'
