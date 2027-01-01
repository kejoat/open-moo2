# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""German texts call a turn of the game "Spielzug"; "Zug" is the move of a ship in a battle (S131, #2462)."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORD = re.compile(r"\b(?:Zug|Zugs|Zuges|Züge|Zügen)\b")
LITERAL = re.compile(r'"(?:[^"\\\n]|\\.)*"')
# Right as they are: whose move it is, and what a ship does in a battle.
RIGHT = ("am Zug", "Bild folgt dem Zug", "Beginn seines Zuges", "für den Zug geladen wurden, feuern in diesem Zug",
         "Anfang seines Zuges", "beendet auch den Zug des letzten Schiffs", "Behoben: Der Zug endet", "der ganze Zug, obwohl",
         "Beginn seines nächsten Zugs", "Das geht einmal je Zug.")


def wrong_words(text):
    """The string literals that say "Zug" outside the phrases above."""
    out = []
    for literal in LITERAL.findall(text):
        rest = literal
        for phrase in RIGHT:
            rest = rest.replace(phrase, "")
        if WORD.search(rest):
            out.append(literal)
    return out


class GermanTurnWordTests(unittest.TestCase):
    def test_the_program_says_spielzug(self):
        found = []
        for path in sorted((ROOT / "src").rglob("*.?pp")):
            found += [f"{path.relative_to(ROOT).as_posix()}: {words}" for words in wrong_words(path.read_text(encoding="utf-8"))]
        self.assertEqual(found, [])

    def test_a_wrong_word_is_found(self):
        self.assertEqual(wrong_words('x = {"turn", "Zug"}; y = "Du bist am Zug."; z = "nach 3 Spielzügen";'), ['"Zug"'])


if __name__ == "__main__":
    unittest.main()
