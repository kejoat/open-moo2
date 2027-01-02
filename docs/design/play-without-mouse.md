# Playing without a mouse (#1412, #1387)

Decided (S148): everything in the Remake shall work with the keyboard, step by step, built so that a game controller can go
the same way later (#308). Classic keeps the original's keys and knows none of this. Today's list of every key is F1; own keys:
[`key-bindings.md`](key-bindings.md).

## One way for every window

A window has **places**: what a click may choose or press now. A **mark** stands on one of them.

| Wanted | Keyboard | Controller, later |
|---|---|---|
| to the next place in a direction | arrows | cross, left stick |
| to the next and the previous place, in order; in a window with areas (the map, the fleet panel, ship design, information, race report, technology tree) to the next and the previous area | Tab, Shift + Tab | shoulder buttons |
| press the marked place | Enter, Space | A |
| go back | Escape (not where an answer is needed) | B |
| turn a page, the next part of a long list | Page Up, Page Down | triggers |
| the first and the last line of a long list | Home, End | - |
| the menu of the game | Escape on the map, F10 | Menu |
| explain the marked place (a right click today) | Shift + Enter | Y |
| move the enlarged map alone | Shift + arrows | right stick |

- **Nothing looks different until the first of these keys.** In a window with places that key only shows the mark (not at the choice of the race,
  where it is seen already), so nobody presses
  something he has not seen. From then on the mark is there in every window that comes up, on the most likely place.
- **The mouse takes it away.** A real movement or click, not a hand that rests while the picture changes its size. There are
  never two marks; the next key brings it back where it was.
- **It stays** after an order, and when a box over the window has closed. A list that got shorter has it on its last line. Is what it stood on gone, it never goes
  to another button by itself: an entry of a list gives way to the nearest line, everything else to the first place of the window, and the keys rest.
- **Round the edge:** the arrow at the end of a row or column goes to its other end, nowhere else.
- **Enter and Space press only what has stood there for a third of a second** (`kMarkRestTicks`). A second quick press was meant for what was there
  before, so it does nothing. That holds in every window of the Remake, with places or without (questions, notices, the text field that has
  just opened), also for somebody who uses the mouse:
  - The rest begins when a window comes up or goes, by a press or by itself; when it shows another page or a question inside it; when the marked
    place goes or stands for something else and the player has not moved the mark. Nothing but time ends it, no arrow either; a press that comes too
    soon begins it anew, so hammering does nothing. Where Enter only reads on (`Screen::reads_on`: news, notices, the scene of a new technology, the
    messages of the council, films) it does not begin anew: whoever taps steadily gets a page per rest time.
  - Where any press stops something that goes on by itself (`Screen::stops_at_any_press`: the box of a run of turns, the note between two quiet turns) no rest begins with the window,
    for it comes anew with every turn. Only a third of a second after an Enter or Space in another window the key does nothing there (`stops_from_`, #2600).
  - After every other press the same key has to wait as long, for a window cannot say what its button does the second time (HIRE is the
    next leader then). Whoever goes on pressing gets one press per rest time; an arrow ends this wait, and so
    does Page Up, Page Down, Home and End in a long list.
  - **Steps** count as fast as they are pressed: arrows that turn pages or go from fleet to fleet, the values of a new game, a line of the
    settings under Space. A window names them; everything it does not name rests.
  - Letters, Escape, the arrows and the mouse never rest, but in the first window after a turn or a loaded game everything pressed too early does nothing,
    keys and mouse alike. Classic has none of this.
- **A window that goes on with a click anywhere** (`MarkFields::anywhere`, so far the landing on a new colony) has no mark; Enter, Space and
  Escape are that click.
- **An answer that binds** (war, the end of a treaty, a trade, a vote in the council, a request, a hired leader, the money of a monster) has the mark on the refusal first: Enter
  alone never agrees, somebody has to go to the YES. The question before an attack that breaks a treaty and the one about too few freighters do the
  same (`ConfirmBoxScreen::set_weighs`), and in a battle those about self-destruct, releasing a stasis, a retreat by a key and a quick load; so do the questions after a save that
  failed (leave, load, start a new game or read another copy anyway). Where a save would go over a game that could not be kept, Enter does nothing. In every other question
  Enter is YES and Escape NO, as before.
  While a mouse button is held the mark presses nothing, and Enter and Space do not reach such a window either (#2272): Enter alone agrees there at
  no time.
- **What comes first:** the player's own keys, an open text field, then the mark. A window with places does not get the keys of
  the first four lines; its letters stay its own.
- **A press is a click.** The program sends the window a movement, a press and a release at the middle of the place, with the
  click's sound. So there is no second way for any rule: what the mouse may not do, a key cannot do.

## The galaxy map (#1801, S168)

Five **areas**, in this order; Tab goes to the next one, Shift + Tab back, the arrows stay inside, Enter presses. While a panel of a mod with buttons is open
(#2847), Shift + Tab goes through those; Tab still goes round the areas:

| Area | Arrows |
|---|---|
| GAME | nothing |
| the map | to the nearest star or fleet that way |
| the numbers at the right: tax, command points, food, freighters, research | up and down |
| the bar: COLONIES, PLANETS, FLEETS, LEADERS, RACES, INFO; on wide windows DESIGN and CODEX in their places, too (#1892) | left and right; up and down are ZOOM + and ZOOM -, the light stays |
| TURN | nothing; Enter ends the turn only here (T does it everywhere) |

- **It begins on the map,** at the star it was on last, else at the home star; is neither in sight, at the place nearest to the middle. A star opened with
  the mouse counts as the last one. After a turn it begins there again and never on TURN: whoever closes the windows of a turn with Enter ends no
  second one. Whoever opened a window from TURN, or with a key while the light stood there, comes back to the map as well; the other areas keep
  their place. Every person at one computer has a last star of his own; a loaded or new game begins at home.
- **Each area keeps its place:** Tab comes back to the star or the button where the light stood.
- **Ships are places of their own:** every fleet's icon, beside its star or under way. From a star the arrow towards the icon goes to it, from there on to the next
  star. Enter on the star opens its box, on the icon the fleet panel, as a click does. Of icons that lie wholly under others only the top one is a
  place; the mouse cannot choose the others either.
- **The way:** the nearest place in the quarter straight ahead, and only when there is none the nearest in the half ahead (`way_to`). So every star and
  every fleet can be reached; with other measures some maps had stars without a way. At the edge of the galaxy the arrow does nothing.
- **With nothing in sight** (enlarged, or moved away) the light stands in the middle of the map: Enter does nothing there, an arrow goes to the nearest
  star that way. In the fleet panel it is the line that names the goal.
- **The map moves along** when the next place lies within 48 dots of the edge of its window or outside. Shift + arrow moves an enlarged map
  alone, as the plain arrows did before; the light stays with its star, and when that leaves the window it goes to the place where it would begin.
- **Tab was "next colony without work"** and Shift + Tab "next fleet without orders". They are N and Shift + N now. Who has chosen own keys keeps them,
  also Tab for something else; then the areas have no key. A key the player has chosen always goes before the program's own on the same key.

**The fleet panel** has two areas: the ships with ALL, the orders and CLOSE, and the stars. All ships that can leave are marked when it opens, so
Tab, the arrows to a star and Enter send them; Enter on a ship marks it or takes the mark away. The line to the star and the turns are shown as under the pointer. The map draws the light of the
star, for it can lie beside the panel's own picture. Stars under the panel are no places; when the map moves along and the star comes to lie there, it moves on until the star looks out;
at the edge of the galaxy, where the map cannot, the light stays where it is. What Enter does is always lit: after a key that marks other ships or moves the map the
panel hears of the mark again (`Screen::tell_mark_again`), so star, line and turns come back. For ships under way it begins at the nearest star.

**In the code:** `MarkFields::areas` (`MarkArea`: where it begins, where the mark appears, what up and down press), `Screen::walk_mark` (a window without rows and columns
moves the mark itself), `Screen::note_area`, `GalaxyMapScreen::spots` (where a click meets each star and fleet; worked out again only when the picture of the map has changed).

## The mark

Light alone (S159): the place looks as if its lamp were on, and nothing is drawn outside of it, no frame, no corners, no shine. The light has
the colour of the window's lettering (`MarkFields::light`: green, orange, or pale metal where the buttons are grey).

- **In a list the whole line is lit,** from the left to the right edge of its list, up to the scroll bar when there is one, never over a rail
  or the next line. Is the place only a part of the line (the building of a colony, BUY, one of two keys), that part is lit once more, half as strong.
- **The letters stand in its middle** (#2432). The original's fields often begin at the head of the letters; a click still counts there, the light lies some rows
  higher (`MarkFields::add_line`, the build screen by the height of its font). A line goes from rail to rail, in the queue of the build screen between its two rails.
- **The keyboard lights only the moving face** on the map bar, GAME and TURN (#2937). The Remake compares the raised and pressed pictures
  once for each layout, after widening the buttons. The painted outlines (#2513, #2594) exclude reflections on a neighbouring button. Equal colours
  between moving edges stay inside the mask. Each side follows its joint at the median distance measured across the moving rows, leaving a pixel
  dark at the rim. The slanted buttons light evenly. GAME and TURN keep a soft edge. GAME moves only its word, so the mask includes the dark ground
  around the letters. The metal stays on its own grey ramp under the light. The pointer shows a pressed picture only while held.
  The two zoom arrows have no stop of their own. Zooming keeps the mark on the selected button.
- **Other painted buttons** use the plates of the report, the fleet panel and the offer of a leader (`MarkFields::parts`).
- **In a talk** the light is as wide as the longest line of the menu, so that it covers little of the ambassador (`audience_mark_width`).
- **Seen on every ground:** dark ground gets brighter by 8 of 63 or more, black too, pictures (a face, a planet) by three quarters of their
  own brightness, a place as small as a star twice as much. When the palette has
  no such colour near by, a brighter one further off is taken. So it is found by its brightness, without telling colours apart. Letters
  that are bright already may stay as they are, so that they keep their hue; the ground round them changes.
- **A colour that is chosen by its look stays:** round a banner its recess lights up, the banner keeps its colours (`MarkFields::parts`). Of an
  option of a new game the picture and the plate light up, not the ground between them; of a planet only the planet (`LitPart::only`). A strong colour that cannot get
  brighter (full red, full blue) gets paler.
- **The orange word of a chosen SEND button** (planets list) keeps its colour, the plate round it is lit as every other one (`MarkFields::parts`, #2545): both lit
  would be equally bright.
- **The grey buttons of the encyclopedia and of the technology tree** have the light of metal, their windows a green one (#2546): green light colours a dark word.
- **RETURN and CODEX of the information screen** are grey plates in a green window: the plate alone is lit up to its edges, in the light of metal, its word stays dark (`LitPart::light`, `LitPart::plate`, #2517).
- **A line that pulses under the pointer** (ship design) stands at its brightest under the mark, else its dark steps could not be read on the lit ground.
- **Windows that take the arrows themselves** (settings, rules, galaxy settings, build lists, encyclopedia with its own parts, search, notes, list of keys, tiles
  of the battle panel, campaigns, mods) have no places, but their line is lit in the same way while the player goes by keys.
- **The choice of the race** has a light of its own, which stays alone (`own_light`): the dark word of the button becomes a bright
  one, and more light would swallow it. It is seen from the start, so the first arrow moves at once.
- It does not blink, so "calm pictures" changes nothing. A window's own light for the pointer shows as well, as if the pointer were there. It
  has the dots of its window: twice as large in an enlarged box and on a large screen.

## Long lists and maps

- **A list longer than its window** (#1441) names the lines in sight. At the last line the arrow down scrolls by one line and the mark
  stays at its height; Tab does the same after the last place of a line. Only the true end goes on to what lies below the list, or
  round to its very first line. Page Up and Page Down move a whole page and take the mark along; when the list is at its end they
  take it to the last line. On a button they move the list and leave the mark.
- **The mark belongs to the entry,** not to the line: after sorting or with another filter it is on the same colony, and the list scrolls
  to it. Is the entry gone, the mark stays at its line. After the wheel of the mouse it comes back at a line in sight.
- **Shift + Enter explains the mark without pressing it.** In the build list editor this also leaves ACCEPT alone when the selected list is empty.
  An open text field keeps its own Enter key. Where a right click only leaves (technology tree) `left_by_right_click`
  says so, and in a window without places the stack drops the key, unless it names what is lit (`Screen::lit_point`: main menu, GAME menu, options) or a text is typed (#2557). A test goes through the windows (`press_twice_data_test.cpp`).
- **Shift + Enter** is a right click at the marked place: the help text, the window of a ship, where a leader is. It does nothing where a
  right click would leave the window (`left_by_right_click`: build screen, message log), Escape does that.
  While a note is typed it begins a new line instead, as fast as any letter (`Screen::takes_lines`, [`text-fields.md`](text-fields.md)).
- **The box of a star,** also as the choice of a planet or of a battle's target: its planets by orbit, then fleets, gates, CLOSE. Every
  planet is a place, also one a click does nothing with, because the mark names it as the pointer does. A place is only where the mouse finds
  exactly that thing (`popup_mark_fields`): for a belt some of its rocks, for a covered planet what is still free of it. It begins on an own
  colony, on a planet that can be chosen, on a target that can be attacked. The report of an arrival has the same places and begins on CLOSE, so
  Enter alone closes it and never opens a colony; the picture of a find goes first, with any key but Shift + Enter (#2554, #2562).
- **The list of a research column:** its arrows, then its entries. Enter does nothing on an entry, as a click; Shift + Enter explains it (#2561).
- **A battle:** ships are places, and so are the cells a ship can reach. The order of a turn (ship, target, shot) comes first: step 13.

## In the code

- `ui/field_mark.hpp`: the places (`MarkFields`), the way from one to the next (`next_place`), the look of the mark (`draw_field_mark`, the only place that draws it).
- `Screen::mark_fields()`: a window names its places, in its own coordinates, in the order of Tab, and which is the first. That is all it
  has to do. Only what a click may do now: a line that is done, a page that does not exist, a picture that still moves is not in it.
  `held_buttons()` can be the source where it lists all fields.
- **What lights up:** `MarkFields::lit_rows` are the lines of the window's lists from edge to edge; a place whose middle lies in one lights all of
  it (`row_of`). `metal_line` makes such a line in the metal look. A window without places names the line of its keys in
  `MarkFields::chosen`; its keys stay its own.
- `ScreenStack`: the mark, its movements and the press (`mark_key`, `press_place`, `follow_mark`), for enlarged boxes and
  larger dots too. `allow_mark(false)` while a guide holds the keys. `InputEvent::rests`: the picture moved, not the hand.
- `TutorialLayer::key`: the same for the box of a guide, which lies over all windows. It has the keys while a step locks everything but its
  place, and in every other step for as long as its frame is shown; there Escape takes the frame away and the window has the keys. Limit: in a
  guide that locks nothing (`"only_marked": false`) the frame never comes by a key, so its NEXT and END GUIDE need the mouse.
- **Long lists:** `MarkFields::add` gives each place a name (the number of a colony, a ship, a planet), `add_button` one made of its position;
  the mark stays with the name. `MarkFields::list` and `lines` say where the lines are and how many are in sight, `Screen::scroll_list` moves
  them, `show_entry` scrolls to one, `list_sorted()` tells that the order is another one. `explained_at` moves the right click to where it
  explains (a leader's portrait).
- `Screen::forget_mark()`: another page or a second menu of the same window opens, the mark begins anew there. Needed wherever the places have no names (council).
- **The rest of the keys** is kept at one place, `ScreenStack::press`, with `PressRest` (`field_mark.hpp`; the guide's box uses the same). The stack
  compares what it can see: the window, its places, the mark, an open text field. A window helps where that is not enough: `Screen::shown_page()` when it
  goes on by itself (council, science, audience, import), `MarkFields::add_step` and `Screen::stepped_line()` for what may be pressed quickly. A layer above
  the stack that takes an Enter calls `rest_keys()`; a guide that presses itself calls `next_key_counts()` first.
- A chain of screens (`ScreenChain`) and a screen that shows another one inside do not pass places on; none of the windows below is in one.

The boxes of the map are opened from its areas (step 11) or, for a star, with the search (J). In the freighter box Page Up and Page Down click the bar ten further up or down.

What the windows of step 9 leave to later steps: the small maps are chosen from only
where a click does something (fleets: stars once ships are marked, before that the fleets, foreign ones too (#2564); leaders: own colonies where no list of them stands beside). On the
races screen a press on a spy takes it with all to its right, as a click does; the next press puts them down in the marked row, and Escape puts them back first (#2565).
On the fleets screen Enter presses the mark now; it closed the screen before, as Escape still does.

**Tests** for every window: from the first key to the choice with keys alone; every place can be reached; Classic does nothing and draws the
same picture. `tests/ui/field_mark_test.cpp` has the common way, and all that may follow a press with a second one 0 to 500 ms later.
`tests/app/press_twice_data_test.cpp` walks through the windows of the running program and does the same in each (needs the game's data);
its "mark light" goes through a list of all windows with a list: the whole line is lit, nothing beside it, the letters stand in the middle of it, and the ground of the
list does not go on beside the light. A second one walks through the windows in three sizes and compares each light with the button that a press changes in the picture; with
`OPENMOO2_MARK_PICTURES` it also writes the pictures and all places into a folder. A new window with a list gets its line there.

## Steps, one batch each

| Step | Windows | State |
|---|---|---|
| 1 to 4 | the common way; research (advisor and box, the lists of its columns); next person at the computer; box of the tutorial | built (#1412) |
| 5 to 8 | new game (galaxy, race, banner, several people), own race and race picks again, GAME menu with load and save, the lists of keys | built (#1420) |
| 9 | lists: scrolling with the mark, the mark that follows its entry, the key that explains. With them colonies, planets, fleets, leaders, races, turn summary, message log | built (#1441) |
| 10 | talks: audience, requests, demand of a monster; choice of a battle's target; the boxes of the map (star, planet choice, tax, freighters, command); with them the beaten colony and the offer of a leader | built (#1786, #1783) |
| 11 | the map: stars and fleets as places, the fleet panel (single ships, destination, the orders of its buttons) | built (#1801, S168) |
| 12 | a colony and what is built: colonists, the build screen, the box to send colonists (the build lists had their keys) | built (#1788) |
| 13 | ship design, refit; information, race report, encyclopedia and technology tree; the name in the window of a ship | built (#1970) |
| 13b | the battle by hand | built (#2052) |
| 14 | from the main menu to the end of a game without a mouse: a test, and the page for players | |
| 15 | the controller (#308) | |

**Ship design** (step 13) has five areas: name, picture and size; shield and computer; the weapons with their count buttons; the special systems; the
buttons. It begins on the first weapon, and in the last area on CANCEL, because BUILD replaces the old design for good. Of the empty rows, which all
do the same, only the first one is a place. A count button stays a place when it can do nothing more: Enter does nothing there, and the light does not jump
to another button. An open box has areas of its own (list, filters, arcs or racks, modifications, ACCEPT and CANCEL); when it closes, the light is back
where the box was opened. The mouse and the mark ask the same list of fields (`ShipDesignScreen::fields`, `DesignWeaponBox::fields` and the others).
**Refit:** the ships are a grid that scrolls by rows; the choice of the design begins on the first one that fits the ship, else on the line to the design screen.
**Information and race report:** the pages (not in the report), what the page lists, the buttons with RETURN (and CODEX left of it, #2480). Under the curves of the own empire (#2416) the line below them is the list: left and right go through the turns. In a list of several pages up and down go
through all of it and turn the pages. The traits of the races are places although a click does nothing there: Shift + Enter explains them. BACK in
the reference leads to the row that was opened. With more than 8 empires the names beside the curves are places, and Page Up and Page Down still go from curve to curve.
**Encyclopedia:** letters search at any time, so it keeps its keys and has parts of its own (`EncyclopediaScreen::BookPart`): list, links of the page,
a turning picture (#2499, #2839), chapters, the button "known" where it can do something (#2415, #2808), buttons. Chapters and buttons stand in a row: left and right go through them, up and down do the same. Tab was "next chapter" before. The space bar is a letter there. A movement of the mouse leads back to the list, so Enter never presses what is not lit.
A held Backspace or Left only works in the search; one page back needs a press of its own (#2555).
**Technology tree:** the lines with a page and the buttons; the arrows go through the whole tree, which turns its pages (`TechTreeScreen::walk_mark`) and ends at both sides, or goes round (`tech_tree_round`, #2412). Tab closed it
before; Escape still does.

Colonists are dragged with the mouse. Without one: press takes them up, a direction goes to the other jobs, press lets them go, back puts
them back. The same for everything else that is dragged (an item of a build list, a ship in a fleet).

**A colony** (step 12): every colonist is a place; Enter takes him up with the same ones after him, as a click does. Then only the three rows, the own
colonies of the system and the button for another colony are places, and the mark begins on the row he came from. Escape puts the colonists
back in the Remake, also for somebody with a mouse, and only the next one leaves. Without colonists in hand the numbers, buttons, planets, the
garrison and everything that can be sold or described are places; for a building it is a point where the pointer finds it and nothing before it
(`ColonyScreen::find_buildings`). Enter presses the mark now; it closed the screen before, as Escape still does.
**The colonies list:** the same with the colonists of a line, between its name and its building. While some are carried only names and job cells
are places; Escape puts them back first there, too.
**The build screen:** the lines of both lists, the queue (its empty places only while an item is picked up) and the buttons. The build lists keep
the arrow keys they had; the buttons of their editor are its last part under Tab (#2559, [`build-lists.md`](build-lists.md)).

## The battle (#2052)

Way A of #1970, decided by the owner on 2026-12-28: a light on the field. Remake only; the mouse works as before.

**A double click with the mouse (#2272):** only RETREAT is kept from it. Its second half does not send the next ship away, too
(`TacticalScreen::retreat_by_mouse`; a click of its own does). DONE and WAIT take both clicks, because players click them quickly on purpose.

| Key | What it does |
|---|---|
| arrows | the light goes from cell to cell; a held arrow goes on, faster and faster |
| Page Down, Page Up | to the next and the previous enemy, the nearest one first; behind the ships come missiles and fighters a weapon reaches |
| Home | back to the ship that has its turn |
| Enter, Space | a click at the lit place: fly there, fire, take another own ship, scan, board |
| Shift + Enter | the ship turns towards the light, as with the right mouse button |
| Tab, Shift + Tab | field, weapons (with the tabs of the panel), buttons |
| Shift + arrows | the map alone; the light comes along at the edge of the view |
| A, S, B, R, W, D, T, O, C, Z | the buttons, as before. R and RETREAT by Enter ask first, with the light on NO; the mouse is not asked |
| Escape | ends SCAN and BOARD, then it is the menu of the game |
| N, Shift + N | the next tab of the own ship's side and of the target's (they were Tab and Shift + Tab) |

- **It begins on the ship that has its turn,** and Enter does nothing there. So whoever presses once too often gives no order to the next ship.
- **The words beside the light** say what Enter would do and are worked out from the same place: "fly here: 6 of 11", "fire: 3 weapons reach", "no weapon reaches", "no shot left", "weapons switched off", "held for one volley",
  "out of reach". A dotted line shows the way of a flight. A weapon counts when it is on, bears, reaches and still has a shot. Stored energy goes off at a ship near
  enough before the guns do, also with all of them switched off, as in the original: "release the stored energy", "fire: energy and 2 weapons" (#2156).
- **One answer for all** (#2153): where the light is and what a press does say `TacticalScreen::light` and `light_aim`, asked anew each time (`battle_light_now`). The picture, the
  words, the order and what keeps a press back use nothing else. When the answer changes and the player has not moved the light, Enter waits a third of a second again.
- **What lights up** is what the press is for: the cells the ship would cover, the whole of another ship, the cell of a stack. Over a large ship or a planet an
  arrow goes in one step, for the light looks the same on all its cells.
- **Missiles and fighters** take their cell only while a weapon reaches them; else the light is on the cell and the ship can fly there. The player's own never do.
  The light flies along with them, and gives the cell back when the last shot at them is fired.
- **Hidden ships** are left out of everything, as the pointer does it (`battle_hide_cloaked`).
- **What costs something happens once.** No light while something flies or a box is open. Enter rests a third of a second as in every window. A, D, R, T, W and Z do nothing
  for as long after another ship has got its turn, for they were meant for the one before (`TacticalScreen::pressed_too_soon`; not after a ship the player has chosen himself); so does every key but Escape when the
  box of a boarding has just come up. Nothing but the light repeats while a key is held.
- **What it stood on is gone** (destroyed, hidden, flown away): it goes back to the own ship, never on to another enemy.
- **In sight:** the view moves along three cells before the edge. When the light goes farther by itself or with Page Down, the view goes there as with a click on the small map.
  These are orders for the view, as those of the mouse at the edge; recordings and saves know them.
- **Never at a place out of the picture:** whatever has moved the view (the mouse at the edge, the small map, another size of the window, a flight or a shot that was
  shown), Enter or an arrow brings it back to the light first and does nothing else (`TacticalScreen::handle`), and the words say so.
  C shows the own ship and leaves the light where it is; only Shift + arrows take it along.
- **Questions that cost something begin on NO,** also after a click: RETREAT, SELF DESTRUCT, the release of a frozen ship, and the quick load over a battle.
- **The pointer rests:** while the keys play, a pointer left at the edge of the window does not scroll, and the box of the cell under it is not drawn.
- **SCAN and BOARD** by a key take the light to the nearest enemy, also as the first key after the mouse; the picture stays then until the next key (#2154). The box of the marines begins beside the number: left and right are the number, as ever, down leads to
  RAID and CAPTURE, so Enter alone sends nobody.
- **Long lists of the wide panel** (ships still to move, special systems, #2155): the arrows go on past the last line, Page Up, Page Down, Home and End turn the list the light is
  in; on the field they are the light's. Enter takes a ship, or says that ship initiative fixes the order; a special system is explained by Shift + Enter.
- **The options panel** has its own places and begins on the button that closes it. SELF DESTRUCT has the light on NO.
- **The warning of a missile** in place of the small map is a place among the buttons.

**In the code:** `battle_light.hpp` has the light as pure functions on the state, without keys (`battle_light_now`, `battle_aim`, `battle_light_step`, `battle_light_enemies`, `battle_light_words`).
`tactical_light.cpp` keeps it and names the places; `light_step`, `light_to_enemy` and `light_home` are its ways, for a controller too. A press goes through
`TacticalScreen::handle` as a click, so no rule has a second way. A held arrow: the platform tells when it is let go (`EventType::arrow_up`), `ScreenStack::hold_key` walks on where
`Screen::walks_on` allows it. `tests/ui/battle_light_test.cpp` plays the same battle by keys and by mouse and compares orders, ships and random numbers.

The other way that was looked at (from ship to ship, flying as a step of its own) took fewer presses to fire, but its arrows had two meanings.

## How a controller goes the same way (#308), nothing of it is built

It sends the keys above and nothing else, so no window needs to know of it: the shoulder buttons are Tab and Shift + Tab, the cross and the left stick the arrows, one
button is Enter, one is Escape. On the map that means: a shoulder button to the numbers or the bar, the stick from star to star, A opens, B goes
back; to end the turn, one shoulder button goes back from the map to GAME and once more to TURN, then A. In the fleet panel the right shoulder button goes from the ships to the stars, the stick chooses the
goal, A sends. What it needs on top:

- **The translation** of its buttons into the keys above, in `platform`; SDL3, which the program uses already, reads controllers. No new library.
- **Repeat:** a direction that is held goes on, slowly at first: `ScreenStack::hold_key` and `let_go`. Today only the light of a battle uses it (`Screen::walks_on`).
- **Triggers:** Page Up and Page Down, in a battle from enemy to enemy.
- **Letters:** a keyboard on the screen for names (Steam's own on its devices). Everything else must never need a letter.
- **A line of buttons** at the edge of the picture with what they do now, in the signs of that controller.
- **A free pointer** on the right stick for what has no places yet.
- **Sizes:** at the distance of a couch the larger letters and boxes ([`accessibility.md`](accessibility.md)) should be offered.

## All windows (2026-12-28)

What a mouse can do in each window of the Remake, and the key for it. "Mark" = arrows, Tab, Enter and Shift + Enter as above.

| Window | With the mouse | With keys |
|---|---|---|
| main menu | choose, explain (right click) | arrows and Enter, letters; Shift + Enter explains (`Screen::lit_point`) |
| new game: galaxy, race, own race, banner, race picks again | choose, change values | mark |
| name of the ruler, of a star | type, ACCEPT | typing, Enter, Escape |
| several people: kind of play, seats, next player, "your turn" | choose, go on | mark; Enter, Space or Escape |
| GAME menu, load, save, settings, options, rules, changed rules, galaxy settings | choose, change, scroll | mark or the page's own arrows |
| list of keys (F1), key page | scroll, choose a key | arrows, Page Up, Page Down, Enter |
| galaxy map | stars, fleets, numbers, bar, TURN, zoom, move | mark with areas, + and -, Shift + arrows |
| fleet panel | ships, goal, orders | mark with areas |
| box of a star, choice of a planet, of a target, report of an arrival | planets, fleets, CLOSE | mark |
| boxes for tax, freighters, command points, summary | choose, close | mark; any key closes the last two |
| colony, build screen, box to send colonists, garrison | colonists, jobs, items, queue | mark; any key closes the garrison |
| colonies, planets, fleets, leaders, races, turn summary, message log | lines, columns, buttons | mark |
| ships are pulled aside with the mouse (box of a star, fleet panel) | move the box | not needed: the map moves, the stars below are chosen after that |
| ship design with its boxes, refit | all parts, counts, name, buttons; wheel | mark with areas; 1 to 5 the design slots, F fills |
| window of a ship | the name, close | mark, Escape |
| information, race report | pages, lists, curves, traits, colony of a message | mark with areas, Page Up, Page Down |
| encyclopedia | search, list, links, a turning picture, chapters, the button "known", buttons | letters, Tab from part to part, arrows, Enter |
| technology tree | lines, buttons, scroll | mark with areas |
| help box | More, close | H is More, any other key closes |
| research, its box and the advisor | choose, explain | mark |
| talks, requests, demand of a monster, offer of a leader | choose | mark; Escape closes the answer of a leader (#2834) |
| council | choose | mark, beginning on the row that gives no vote or refuses; 1 to 3 |
| news, reports, landing, science, invaders, films, score, hall of fame | go on | Enter (most of them: any key) |
| question, notice, warning | YES, NO, CLOSE | Enter, Escape, Y, N |
| beaten colony, report of a battle or a bombing | orders, close | mark; Enter |
| battle by hand with its options panel; the box of the marines | everything | light on the field, mark with areas, letters of the buttons, see "The battle" |
| tiles of the battle panel (settings) | choose | its own arrows |
| search, notes, one note, build lists, their editor, "Which colonies?" | choose, type, buttons | its own arrows, letters, Tab |
| campaigns, mods | choose, buttons | its own arrows |
| campaign editor | desk, map, fields | Tab, arrows, Enter |
| guide of a campaign, tutorial box | NEXT, END GUIDE | mark while a step locks the rest; **else the gap below** |
| replay | bar and buttons | Space, arrows, Page Up, Page Down, + (faster, round) and - (slower, #2566), Escape; V leaves the replay of a running game and changes the view after its end |
| import | choose, folder, image, start | arrows, Enter, letters, Escape |

The gap that is left:

- **A guide that locks nothing** (small): its NEXT and END GUIDE need the mouse, because the keys belong to the window below.

## What stays out

Classic. Other meanings for keys that exist. Controllers for several people at once. Touch (its own part of #308). Vibration.
