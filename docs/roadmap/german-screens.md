# German screens against the original (#272)

State 2026-12-20. Which screens have reference cases with the German data (`local/refs/<group>/cases-de.txt`, run by the
`*-de` entries of `original/tools/reference_suite.json`), counted from the case lists. The English column is the number
of recorded cases of that group; the German column what existed before this work; the last column the cases added
by it (kept as `pending-272.txt` until merged).

The audit of 2026-12-23 added about 240 German cases (main screens and their boxes with every button held, new game pages, score message, ship
design); the counts of today are in the screen inventory of [`parity-1.0.md`](parity-1.0.md).

| group | screens | English cases | German cases | new German cases (#272) |
|---|---|---|---|---|
| ui-audience | audience with another empire (greeting, offers, answers) | 18 | 0 | 2 |
| ui-build | build screen (queue, lists, product info) | 114 | 6 | 13 |
| ui-colonies | colonies list | 25 | 2 | 0 |
| ui-colony | colony screen and its boxes (tax, buildings, population) | 23 | 11 | 6 |
| ui-council | galactic council (opening, nomination, vote, result) | 11 | 4 | 0 |
| ui-design | ship design screen and its pick boxes | 161 | 12 | 0 |
| ui-fleets | fleets screen (list, orders, ship lines) | 29 | 0 | 2 |
| ui-galaxy | galaxy map (stars, scrolling, zoom, text layers) | 68 | 10 | 0 |
| ui-game-menu | game menu, load, save, settings, confirm boxes | 31 | 15 | 0 |
| ui-ground | ground combat screen | 33 | 0 | 0 |
| ui-help | help texts (right click boxes) | 93 | 61 | 0 |
| ui-info | info screen (history, tech, race pages) | 109 | 24 | 2 |
| ui-landing | landing / colonise questions and scene | 23 | 0 | 0 |
| ui-leaders | leaders screen, hire window | 86 | 5 | 0 |
| ui-map-boxes | map side boxes, command boxes, popups on the map | 95 | 27 | 1 |
| ui-newgame | main menu, new game, custom race | 20 | 20 | 0 |
| ui-news | news studio | 8 | 3 | 0 |
| ui-notice | notice and message boxes | 1 | 0 | 0 |
| ui-panel | map panel (star pick, panel values, buttons) | 36 | 0 | 6 |
| ui-planets | planets list and its boxes | 61 | 3 | 0 |
| ui-popup | ship and fleet popups on the map | 51 | 0 | 0 |
| ui-races | race relations screen | 8 | 8 | 0 |
| ui-report | race report | 20 | 2 | 0 |
| ui-research | research screen and its boxes | 31 | 19 | 1 |
| ui-score | score screen, hall of fame | 2 | 2 | 0 |
| ui-ship-window | ship window | 38 | 12 | 0 |
| ui-tactical | tactical battle screen | 45 | 0 | 0 |
| ui-turn-summary | turn summary pages, invaders room | 12 | 12 | 0 |
| ui-turn-windows | windows after a turn (science, advisor, arrival, battle report ...) | 47 | 19 | 0 |
| total | | 1299 | 277 | 33 |

## Without a German case yet (state 2026-12-20, round three)

| Screen | Why |
|---|---|
| tactical screen: options box, scan window, report after a fight | the options box and its words are pictures of the data (English words also in the German original); the remake has no options box yet (#252, other agents); the main screen with the panel texts equals the German capture (1 case) |
| star popup of a star with several planets (second capture of the same star) | one planet's rotation picture of the German captures cannot be matched by any value of the planet counter (111 pixels), the English captures of the same star can; open |
| planets list notices after a colonise order, the research box's tech detail page | not reached with the clicks of the English cases |
| windows after a turn, custom race boxes, names in battles, hire window | worked on in `feat-turn-compare` |

Round three added (pending lists `pending-272c.txt`, German data): ground combat 10 frames of one fight (ui-ground), landing scene and
name prompt (ui-landing), colonise question over the map (ui-build), star popups of unexplored stars with and without an all-seeing
viewer (ui-popup 3), tactical main screen with the panel (ui-tactical 1), planets list notice box (ui-planets 1). English
cases of round three (`pending-272c-en.txt`): the planets list's scanned star after a restriction click (ui-planets 3), the
popup of an unexplored star for an all-seeing viewer (ui-popup 1).

## What the German comparison found

1. **Soft hyphens in item descriptions.** The German data marks the places where a long word may break with code 8.
   The build screen's description box printed such words in one piece (the code has no width and no glyph) and broke
   its lines at other places than the original, which ends a line with a hyphen and moves the rest of the word down.
   `wrap_text` now breaks there, as the paragraph printer of the other screens already did; 13 descriptions compared
   pixel by pixel (5 of them differed before).
2. **The audience data test read the English diplomacy messages** whatever the data's language; it now takes the
   message of the data's language like the program, so the German greeting is compared (it equals the original).

## Own windows of the Remake in German

Rules window, settings (all pages), list of keys, tooltips, the wide lists' headings were looked at in 640 and 1280
columns with the German data: nothing is cut off and every text is German; the longest explanation of the Rules
window (a fix with several sentences) uses all six lines of its box.

## Round three: the two differences in behaviour (also with English data)

3. **Planets list, scanned star after a restriction click** (87 pixels): not a rule difference. The original forgets the
   scanned star when a restriction or sort click replaces the list (code: the rebuild sets the scanned value to "none", the
   remake did the same) and then follows the pointer: while it moves from the button to the next place it crosses the
   rows and the last row it touched is scanned again (the first row of the new list in the capture). The earlier
   remake script jumped the pointer, the original's moved on a straight line. Three English cases record the rule
   (path over rows ending on a row; path along the panel without a row: no scanned star).
4. **Star popup: explored view of a star the viewer has not explored** (also English): not about repeated clicks. The
   original's view check also allows a viewer whose all-seeing byte or lore byte is set (not a black hole); the sample
   saves have that byte set for the human. `to_star_system_view` now does the same; the galaxy map still names such
   stars in brackets. Cases: English and German popup of an unexplored star, with the byte set and cleared.
