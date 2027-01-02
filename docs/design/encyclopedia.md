# Encyclopedia and technology tree (#305)

A comfort of the Remake (`encyclopedia`, on by default, off in Classic): one window for what the game explains, and the
technologies as a tree. It only shows: no command, no random draw, nothing in a save.

## Opening it

- **H** on the galaxy map and the other main screens, except the leaders (H hires there, as in the original). The key can be changed (action `encyclopedia`,
  [`key-bindings.md`](key-bindings.md)).
- **CODEX** in the bar of the galaxy map on windows from 16:9 on (#1892), and beside RETURN on the information screen in every window (#2480, [`widescreen.md`](widescreen.md)).
- A **button under a help box** (right click) opens the page of that subject; H does the same. The help box itself is
  unchanged and closes as before. Records without a page get no button.

## The window (#2411)

One arrangement for every size, made for wide windows:

| Part | Place |
|---|---|
| Areas | a row over the whole width; the chosen one is lit and has a line below its word. Words that need more room go on in a second row |
| Search and list | at the left over the whole height. On top a black box with a frame of metal to type into, with the grey word for it while it is empty (#2807), beside it the button `known` (#2808); a line parts them from the list. The scroll bar stands at the right of the list, beside the page (#2468). The list is as wide as the longest name of **all** areas, so nothing moves when another area is chosen; a longer one (mods) ends in dots |
| Page | name, numbers, text; lines of at most 560 pixels (about 90 letters), its scroll bar at its right |
| Third column | the room with the picture, from wall to wall (#2810). A page without a picture has none and no line for it (#2875): its text may be 560 pixels wide then, its scroll bar stands at the edge of the field, and everything beside the page stays where it is (`look_at_room`). At 640 columns there is no place for it: the room stands on the page, below the name and right of the numbers |

**Categories (#2469):** technologies and buildings stand below the 14 categories the original's own reference has (their names are the data's), ship parts below
headings of ours by kind; what belongs to none stands below "Other". A search shows what it finds without headings. An arrow leads from the heading to the open page and to the
entry under the pointer: it turns round a corner and ends in a full head, all in one colour (#2629), with 4 pixels before the name (#2630); while the heading is out of sight it comes from the upper
edge of the list. The heading of the group that is looked through is a brighter white (#2631): that of the entry under the pointer or marked by the keys, at the scroll bar that of the group at the top.

**Sentences of our own (#2470, S185):** below the data's text up to four sentences say what the rules do and that text does not say, or says wrongly (473 sentences on the pages of 209 technologies, and
on those of their buildings and ship parts). Facts only: each rests on the code that runs the rules or a verified place of `docs/re`, and a second reader who had not written it checked it there.
- `src/app/src/book_texts.inc` holds them in both languages, `book_texts_pages.inc` which stand where, `book_texts.cpp` puts them together. A new one goes to the end of the first file, its number to its pages in the second.
- **No numbers of the rules** (a test): mods and switches change them, and the facts above show those of the running game. A sentence that rests on a value of the rule tables is marked and left out as soon as the
  game has changed numbers; one that a rule option makes untrue names it and is left out while it is on. Who changes a rule looks for the sentences about it.
- `{n}` in a sentence becomes the title of technology n's page in the player's own data (the list of names often writes it otherwise, #2678), and `{mN}` the name of weapon modification N (#2677), so no name of the game's tables is in the repository. A sentence that names a technology hidden by `encyclopedia_hides` is left out;
  the book is made anew when that choice changes, also while the window is open. As on the rule pages, `{?a...}` and `{?t...}` keep a phrase or sentence about androids or torpedoes hidden until at least one of that kind is visible (#2930). Each sentence has at most one such part, ending at its last closing brace. Where a sentence says "the text above" it corrects the data's text.

**Links in the text (#2816):** another page is named in the running text, and its name is a green word that opens it. Who writes a sentence of ours has two ways:
- **Plain name:** the title of a technology, a building, a ship part or a race becomes a link by itself wherever it stands as whole words with the same letters, of pages with the same title the one of the same area, else the technology. That holds for the texts of the data, for `{n}` in
  `book_texts.inc` and for names of mods. Each page is linked once in a text, at its first place, and never to itself.
- **Mark, for everything else** (planets, abilities, how-to, our rules, or a name in another form): `<r339>` = the title of the page with help record 339, `<r339|words>` = these words lead there, `<rule:ID>` and `<rule:ID|words>` = our
  rule page with this `BookPage::id` (a short English word, the same in every language). Records are those of the page: technology n = n, planets 339 to 342, picks 443 to 477, races 630 to 642.

`Builder::link()` resolves the marks when all pages exist, so the order of the pages does not matter. A mark without a page, or to a page that is hidden, leaves its words as plain text.
Values (`BookFact`) take no marks. Nobody fills `BookPage::links` for a sentence: the pass does it (`app/src/book_links`). What belongs together (technologies of one field, what a technology gives, the traits of a race and the
races with a trait, the pages about planets) is handed to it with a short sentence: where the text names all of them, in small or capital letters, it links those words, else the sentence stands below the text and names all.
The modifications of a weapon are linked where its text names them, by the title of their page or the name in the list of names, with or without blanks (`BookPage::named`); four of them (multiple warheads, counter-countermeasures, guidance by
emissions, overloaded) have no help record and so no page: in the texts of missiles and torpedoes these words lead to our rule page `missile-modifications` and stay words without it (`LinkWords`). The help of the four pages about planets explains columns of the planets list; it is left out, the numbers stand there themselves. There is no list "See also" any more. Tab leads to the links, the arrows from one to the next in the order of the text.

**Known (#2415, #2808):** the button `known` (German `erforscht`) beside the search leaves out what the empire lacks: the list the original's technology review has. Its ground is green while it is on.
A search always finds everything, and some lists hold nothing the empire can lack: there it is dim, does nothing and stands where it stood. A book without anything of that kind (no game) has no button, and the search takes its room.

**The room of the pictures (#2810, #2632, `ui/src/book_room`):** every picture stands in front of the same black room of green lines in perspective, two walls and a floor, as in the original's technology review. It has one size and
one place on all pages, whatever stands in it or how long the name is. In the third column it goes from wall to wall and down to the end with 8 pixels round it, but at most a quarter higher than wide; it stays there while the text scrolls.
On the page it is 180 x 139 as the original's, or a little narrower so that 150 pixels are left for the numbers, and moves with the rows. The lines are our own, seen by a camera fitted to the original's picture; only the width says how
large the squares are, so they are never distorted. The picture stands in the middle and covers at most two thirds of the width and three quarters of the height (`ui/src/picture_fit`): so pictures of 37 to 194 dots have about the
same size, a tower is higher and a flat thing wider. Every dot is the mean of what it covers, in the picture's own colours; none is enlarged more than three times.

**The picture turns (#2471, #2811):** the open page shows the technology's picture of the scene after a finished research field ([`../re/breakthrough-scene.md`](../re/breakthrough-scene.md), `ui/turning_picture`). Its 30 frames are a
whole turn, 12 degrees each. The first 9 are disturbed like a hologram (what the effect does: [`../re/breakthrough-scene.md`](../re/breakthrough-scene.md)). The encyclopedia takes it out (S190: no flicker), one
frame at a time, when it is first shown (`TurningPicture::shown`, `ui/src/hologram`, `PictureFit::calmed`); the open page keeps what it has made, in the size of its room:
1. Darkened rows get their light back. How much each row has lost comes from the rows beside it. The things have dark rows themselves, seams and a faint rhythm of three in all 30 frames; what both clear frames beside the disturbed ones have in
   a row stays there. What goes beyond it counts only where another such row follows three or four rows away. Rows that have lost nearly everything take their dots from the rows beside them, and every darkened row takes its colour from there.
2. The noise that is left is measured against those two clear frames. Each dot is mixed with those within 3 dots whose surroundings look alike, just as far as that noise reaches; a third of the fine texture stays.
3. Light and colours go evenly from the last clear frame to the first one.

Until #3051 every dot was mixed with the 5 x 3 round it (#2811). That took the noise away and half of the drawing with it: down the rows these frames had 0.47 of the fineness of the clear ones, and the player saw 9 of 30 frames coarse.
Tried and left out: a picture made of the two clear neighbours (they stand 120 degrees apart, it tears) and looking for like dots in the frames beside it, too (four times the work for a little less noise).
The picture window of the ship design screen (#2990) uses the same frames. So the thing turns all the way round, 12 frames a second instead of the
scene's 18.2: 2.5 seconds for a turn. The scene itself stays as it is. 39 of the 211 pictures, all of buildings, do not turn in the original either: at most 7 % of their dots change from frame to frame, in the others at least 31 %. They
show the still picture.

**Held (#2499, #2839):** a click anywhere in the room of a turning picture holds it, another one lets it go on; there is no button. With the keys the picture is a part of the window of its own (`BookPart::motion`), Enter does the same.
It is the switch `encyclopedia_still` (page Interface, off at first), so it counts for all pages and for the next start. A picture is held at the frame it shows, so nothing jumps; the animations off and the calm pictures hold it, too, and
then a click does nothing, as on pictures that do not turn. A page begins at the frame that is nearest to the view of its still picture (`nearest_frame`). What a held page shows is decided in one place, `EncyclopediaScreen::find_turning`.

**Other pictures (`ui/book_pictures`):** the page of a race has its portrait from the race selection (#2814). The page about climates has a globe for each of the ten, that about sizes the same planet in all five, in their true
proportions on one line, each with its name below it (#2812); they are the globes of the battles. As many rows as let them be largest without names that touch, the longer rows in the middle. Portraits and globes have palettes of their own; the window has 64 colours free
for the picture, so their shades are brought into the 64 that serve them best. The data has no picture for gravity and minerals.

**Tried and left out (#2499, Q173):** to change to the clear still picture on stop, at once or by turning on to the view nearest to it and flowing over. The owner tried both with twelve technologies and chose that the picture halts as it stands.

Only the open page has its frames in memory, and its archive is closed
again at once. Five pictures also use colours of the scene they were made for; these are taken from there.

Every width is worked out from the letters of the open book (`BookMeasures`), again when the language changes.

**Buttons (#2413, `ui/book_buttons.hpp`):** Back, Tech tree, Close. The tree has the same row with Pages in the middle and two small buttons `<` and `>`
in the room beside it. The middle button stands in the exact middle of both, Back and Close at the same places.

**Colours (#2417, S184, `ui/src/book_look.hpp`):** a soft green for what one can click, grey for texts. **A line one can click is plain letters, and only their brightness says what it is (#2627, #2628), in three clear steps (#2809):**
dark = the empire lacks it, normal = it has it (and all general pages), bright and greener = the open page and the line under the pointer. Their contrast to the ground is 3.4, 7.9 and 12.4 to 1. No edge, no glow and no band: a green edge
round the letters made the names hard to read. The metal dialogs' palette does not have the first and the last of these greens, so the window puts them in place of colours that stand in it twice (`add_own_greens`). The light of the
pointer is out while the keys are used, which have their own, and while the mouse holds a button, a scroll bar or a marked text, because letting go there presses no line. All these lines have the same spacing between their letters, so
nothing moves. The open page is bright and has an arrow to it, the open area a line below it, so nobody needs the colours. In the tree what the empire has is the brightest green and what it does not have a dark one with a contrast of 4
to 1; the signs stay. There the line under the pointer keeps its soft band, because known lines are as bright without it.

## Pages

| Area | From the player's data | Numbers from the rule tables |
|---|---|---|
| Technologies | help records, names, pictures; the applications the original's help lists by category; the short line of the design screen for weapons and systems | research field, cost; what it gives: the building with cost and upkeep, the ship part with its figures (#2470) |
| Buildings | help records, names, the technology's picture | cost, upkeep, the technology |
| Ship parts | names and records of the technologies, records of the weapon modifications | space, cost, damage, speed, range |
| Planets | help records of climate, gravity, minerals, size, the globes | food, population share, what the gravity takes (also for the two races used to another one, #2813), industry, size base |
| Races | help records, the stock picks, the portraits | - |
| Abilities | help records of the race design's picks, without the prices the data writes into them (#2815) | pick costs and amounts |
| Game functions | help records | - |
| Rules | own short texts (English, German), see below | nearly all: see below |

A word that no line can hold and that has no mark of the data is divided at a joint with a linking s, else at a syllable, with at least three letters on each side (`ui/src/word_division`, #2601).
A number never parts from the `%` behind it: in the values (#2810) and in the text, where the sign takes its number along into the next line (`ParagraphStyle::whole_percent`, #2859). No other window asks for that.
Numbers are those of the running game's rule set, so fixes and options are included. Ship values are the base values
before miniaturisation. Buildings and ship parts cost industry, not
money; the few buildings whose price changes (in place of a smaller one, or built again) say so in words. A technology no research branch leads to
"cannot be researched"; one that the choices of the running game leave out (battles by hand off, no attacks of the invaders) cannot be "in this game". What
only the own race or government cannot have is not said there. The own texts say only what [`docs/re`](../re) marks as verified. Names, texts and pictures of
the game always come from the player's data; none are stored in the repository.

**Pages about the rules (#2817, the one about a network #2595):** 46 short pages under seven headings, from food to the score. `rule_pages()` (`src/app/src/encyclopedia_rules*.cpp`) puts them together, `rule_writer.hpp` names the marks of the texts.
- **True for the running game:** a number that stands in a rule table is read from the rules of the game (mods and a campaign's own rules included), examples are worked out from it. A sentence that depends on a rule option asks for it (`w.on`). What only the
  code knows (a building gives 2 food) stands in the text. Who changes a rule looks for its page. The number of a turn goes through `ui::shown_turn`: the rules count from 0, the screens from 1 (#2896). Formulas that both the rules and a page need are in `sim/rule_numbers.hpp`, so they cannot differ.
- **A sentence that names a technology hidden from the reader is left out**, with it the line of the table. Androids and torpedoes are words of ours: `{?a words}` and `{?t words}` keep them out until one is known (#2913). So these pages grow with the game; without any technology each still says something (a test).
- **The search** finds a page also by other words a player would type: `also`, in both languages.
- Written for players: the answer first, short sentences, one example with numbers where it helps. No names of our switches; "as the rules of this game say" where an option made it so.
- Tests without the player's data: `tests/app/encyclopedia_rules_test.cpp`, every number with three sets of rules, many of them against the calculation of the rules themselves.

**What is hidden (#2418):** the setting `encyclopedia_hides` (page Gameplay, always "nothing" in Classic) with three choices:

| Choice | Leaves out |
|---|---|
| `nothing` | nothing |
| `unknown` | every technology the empire does not have |
| `future` (at first) | what it does not have and cannot research yet: the field is neither open nor finished |

"Has" means from wherever: research, trade, spies, a captured colony. It holds for technologies, buildings and ship parts, in the lists, the search, the links, the
button under a help box and the tree, where `...` at the end of a branch says that it goes on. Nothing tells the name or the price of what is hidden. General pages always stay. The advanced forms of
government are technologies, but nobody has to guess that they exist: they never count as future, so only `unknown` hides them until the empire has one. The state is that of whoever sits at the computer; without a game, or while nobody has sat down, nothing is hidden. The choice counts at once in an open window: a page that is
hidden now gives way to the first of the list. What is shown but not there yet has darker letters (S184). Code: `sim::tech_reach`, `ui::BookState`, `ui::book_hidden`.

Typing searches as in the find window ([`find-and-notes.md`](find-and-notes.md)). Back then leads to the page before the search, not through those that came up letter by letter (#2918). Links lead to related pages; Left (or
Backspace with nothing typed) goes back (Left and Right go to the next link, chapter or button while Tab has chosen one, #2916), one page for each press: held down they only work in the search (#2555).

## Technology tree

The "Tech tree" button (German "Tech-Baum", #2935). The eight branches of the research box side by side, each with its fields in order, their cost
and what they offer. A sign says the state beside the colour: `+` known, `>` in research, `x` passed over (the field
is finished without it), `-` open, `/` never offered to this empire (#1237), `*` locked by a campaign. Three branches fit at 640 columns, more on the wide canvas;
Up / Down and the wheel scroll. A click on a technology opens its page, whose Back
leads to the tree again. Back and Pages return to the encyclopedia, Close closes the whole window.

**Turning (#2412):** a switch of the page Interface, `tech_tree_round`, off at first, always off in Classic:

| | Off | On |
|---|---|---|
| Arrows left / right at the end of the tree | stop | go round to the other end |
| `<` and `>`, and the arrows while nothing is marked | a whole page: only branches that were not in sight. The last page shows what is left, the rest stays empty | one branch |

Off, the tree opens on the page with the branch in research, an arrow that leaves the page turns a whole one, and a window of another size shows the
page of the same branch. The choice counts at once in an open tree. Up and down inside a branch go round it in both cases.

It shows **only the viewer's own research** and nothing the research screens do not tell. Without a game, and in a hot
seat while nobody sits at the computer, every entry is open.

`/` stands at what research never gives this empire: the other forms of government, what its race cannot use, and what the choices of the game leave out (battles by
hand, attacks of the invaders). The original's own list of a field leaves these out. An empire that cannot choose within a field sees the others as open until the
field is finished: which one the lot has taken is not told, so there `/` stands only at forms of government and at what the game leaves out.

## Code

`ui/encyclopedia_book` (pages), `ui/encyclopedia_screen`, `ui/tech_tree_screen`, `app/encyclopedia` (fills them),
`sim/tech_tree` (state of the tree). Units and the decimal sign follow the language of the data, as on the map (#873, #876). Tests: `tests/ui/encyclopedia_test.cpp`, `tests/ui/encyclopedia_look_test.cpp`, `tests/sim/tech_tree_test.cpp` and, with
the player's data, `tests/app/encyclopedia_data_test.cpp`.
