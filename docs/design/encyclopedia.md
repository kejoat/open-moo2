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
| Search and list | at the left over the whole height; the search begins at the edge and is as wide as the column, a line shows its room; the scroll bar stands at the right of the list, beside the page (#2468). The list is as wide as the longest name of **all** areas, so nothing moves when another area is chosen; a longer one (mods) ends in dots |
| Page | name, numbers, text; lines of at most 560 pixels (about 90 letters) |
| Third column | the picture, twice as large where it and the links have room, below it the links. At 640 columns there is no room for it: picture and links stand on the page |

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
  the book is made anew when that choice changes, also while the window is open. Where a sentence says "the text above" it corrects the data's text.

**Links in the text (#2816):** another page is named in the running text, and its name is a green word that opens it. Who writes a sentence of ours has two ways:
- **Plain name:** the title of a technology, a building, a ship part or a race becomes a link by itself wherever it stands as whole words with the same letters. That holds for the texts of the data, for `{n}` in
  `book_texts.inc` and for names of mods. Each page is linked once in a text, at its first place, and never to itself.
- **Mark, for everything else** (planets, abilities, how-to, our rules, or a name in another form): `<r339>` = the title of the page with help record 339, `<r339|words>` = these words lead there, `<rule:ID>` and `<rule:ID|words>` = our
  rule page with this `BookPage::id` (a short English word, the same in every language). Records are those of the page: technology n = n, planets 339 to 342, picks 443 to 477, races 630 to 642.

`Builder::link()` resolves the marks when all pages exist, so the order of the pages does not matter. A mark without a page, or to a page that is hidden, leaves its words as plain text.
Values (`BookFact`) take no marks. Nobody fills `BookPage::links` for a sentence: the pass does it.

**Only what you have (#2415):** the first line of these lists switches off what the empire lacks. This is the list the original's technology review has. It is there
where a list holds such things, and works with every choice of what is hidden; a search always finds everything.

**The picture turns (#2471):** the open page shows the technology's picture of the scene after a finished research field
([`../re/breakthrough-scene.md`](../re/breakthrough-scene.md)) at the original's 18.2 passes a second (`ui/turning_picture`). The first 15 of the 30 frames are disturbed like a
hologram, with stripes and jumps of brightness. The encyclopedia leaves them out (S190) and goes through the other 15 and back; the scene itself stays as it is.
39 of the 211 pictures, all of buildings, do not turn in the original either: at most 7 % of their dots change from frame to frame, in the others at least 31 %. They show the still picture.

**Held (#2499):** a small button beside the picture has the usual signs, a square to hold it and a triangle to let it go on. It is the switch `encyclopedia_still` (page Interface, off at first), so it
counts for all pages and for the next start. A picture is held at the frame it shows, so nothing jumps; the animations off and the calm pictures hold it, too, and then there is no button. The still
picture has another size (0.74 to 2.07 times) and in 81 of the 172 another view, which only the disturbed half has: changing to it would jump. A page begins at the frame that is nearest to its view
(`nearest_frame`). What a held page shows is decided in one place, `EncyclopediaScreen::find_turning`.

**A trial for the owner (Q155):** `encyclopedia_stop_still`, off at first, shows the still picture after stop (`ui/stop_picture`): scaled to the size of the turning one and laid on its place. Where the clear half has a
similar view (at least 80 % of both shapes cover each other), the turning picture first runs on to that frame. Then the two change within a quarter of a second. After his choice the setting goes, and with way B the file, too.

**The room behind it (#2632, `ui/src/book_room`):** every picture stands in front of a black room of green lines in perspective, two walls and a floor, as in the original's technology review. It stays as it
is while the picture turns, changes or is held. The original has the room as a picture of 180 x 139 pixels, as large as its still pictures; those of the scene go up to 194 x 268, and 112 of these 211 are
higher than that picture. So the lines are our own, worked out for the size that is needed, seen by a camera fitted to the original's picture. The room is 180 x 139, twice that where the third column has
room for it, and higher behind a higher picture; its floor stays at the same distance from the lower edge. On the page (640 columns) it is a little narrower where that
leaves 150 pixels for the facts beside it; a wide picture may leave less. While the trial below changes one picture into the other, each comes out of the lines behind it.

Only the open page has its frames in memory, and its archive is closed
again at once. Five pictures also use colours of the scene they were made for; these are taken from there.

Every width is worked out from the letters of the open book (`BookMeasures`), again when the language changes. A page longer than the window
scrolls with its third column; the picture moves along.

**Buttons (#2413, `ui/book_buttons.hpp`):** Back, Tech tree, Close. The tree has the same row with Pages in the middle and two small buttons `<` and `>`
in the room beside it. The middle button stands in the exact middle of both, Back and Close at the same places.

**Colours (#2417, S184, `ui/src/book_look.hpp`):** a soft green for what one can click, grey for texts, all of them shades the palette of the metal dialogs
has. **A line one can click is plain letters, and only their brightness says what it is (#2627, #2628):** dark = the empire lacks it, brighter = it has it (general pages lie between the two), very bright =
the open page and the line under the pointer. No edge, no glow and no band: a green edge round the letters made the names hard to read. The light of the pointer is out while the keys are used, which have their own, and
while the mouse holds a button, a scroll bar or a marked text, because letting go there presses no line. All these lines have the same spacing between their
letters, so nothing moves. The open page is bright and has an arrow to it, the open area a line below it, so nobody needs the colours. In the tree what the
empire has is the brightest green and what it does not have the dark one; the signs stay. There the line under the pointer keeps its soft band, because known lines are as bright without it. The darkest green still has a contrast of 4 to 1.

## Pages

| Area | From the player's data | Numbers from the rule tables |
|---|---|---|
| Technologies | help records, names, pictures; the applications the original's help lists by category; the short line of the design screen for weapons and systems | research field, cost; what it gives: the building with cost and upkeep, the ship part with its figures (#2470) |
| Buildings | help records, names, the technology's picture | cost, upkeep, the technology |
| Ship parts | names and records of the technologies, records of the weapon modifications | space, cost, damage, speed, range |
| Planets | help records of climate, gravity, minerals, size | food, population share, industry, size base |
| Races | help records, the stock picks | - |
| Abilities | help records of the race design's picks | pick costs and amounts |
| Game functions | help records | - |
| Rules | own short texts (English, German) | upkeep surcharges, settled stars the council needs |

A word that no line can hold and that has no mark of the data is divided at a joint with a linking s, else at a syllable, with at least three letters on each side (`ui/src/word_division`, #2601).
Numbers are those of the running game's rule set, so fixes and options are included. Ship values are the base values
before miniaturisation. Buildings and ship parts cost industry, not
money; the few buildings whose price changes (in place of a smaller one, or built again) say so in words. A technology no research branch leads to
"cannot be researched"; one that the choices of the running game leave out (battles by hand off, no attacks of the invaders) cannot be "in this game". What
only the own race or government cannot have is not said there. The own texts say only what [`docs/re`](../re) marks as verified. Names, texts and pictures of
the game always come from the player's data; none are stored in the repository.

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

Typing searches as in the find window ([`find-and-notes.md`](find-and-notes.md)). Links lead to related pages; Left (or
Backspace with nothing typed) goes back, one page for each press: held down they only work in the search (#2555).

## Technology tree

The "Tech tree" button. The eight branches of the research box side by side, each with its fields in order, their cost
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
