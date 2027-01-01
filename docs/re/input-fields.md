# Mouse fields and buttons of the original (version 1.31)

How the original's screens find out what was clicked, and which buttons look pressed. *Verified* = read from the running program on
2026-12-22/23 (English and German 1.31, one save with 25 colonies) and compared with captures; *static* = read in the code.

## The field table

Every screen registers its fields again before it waits for input. The table (*verified*): pointer at data address 0x17C480, number of records
(s16, one more than used, record 0 is empty) at 0x1ABE0E, 0x37 bytes per record. The first record that has the pointer wins. The addresses are the same
in the German program.

| Offset | Type | Meaning |
|---|---|---|
| +0x00 | s16 x 4 | x and y of the first, x and y of the last pixel (both inside) |
| +0x08 | s16 | kind |
| +0x1C | s32 | own value (radio buttons, menu items) |
| +0x20 | pointer | the variable the field changes |
| +0x2C | pointer | the picture; frame 1 = pressed or chosen |
| +0x34 | u8 | key: an upper-case letter, a digit or 0x1B (Escape) |
| +0x35 | u8 | sound of a click, an entry of the sound archive: 40, 41 or 0 = none (*verified* 2026-12-26, [`game-audio.md`](game-audio.md)) |

| Kind | What |
|---|---|
| 0 | button with a picture of its own size |
| 1 | switch: the picture shows its value |
| 2 | switch that can only be turned on |
| 3 | one of a group (radio button) |
| 6 | field that follows the pointer while the button is held on it (scroll bars, volume bars, the jobs of the colonies list) |
| 7 | field without a picture |
| 8 | key only (its rectangle is -1) |
| 9, 10, 11 | menu item, line of a list, text field |
| 12 | a grid that reports the pixel (the map) |
| 13 | button whose picture lies elsewhere than its field (the bottom bar of the map: every picture shows its group of three) |
| 14 | circle |

Fields at 5000,5000 are out of reach of the mouse and only listen to their key. A field that is switched off for now has a kind around -1000
(the arrows of a race report with one page: -1001) and does not react.

## How a click works

Routine 0x1171AB (*static*, the pictures *verified*):

- while the left button is held, the field **under the pointer** is drawn pressed; off it, it is drawn released again, and another field under
  the pointer is pressed instead;
- the click counts **on release**, for the field under the pointer then, wherever the button went down. Beside every field nothing happens.
  *Verified* 2026-12-23 (English): a press on empty ground of the map, on a row of the colonies list, on its scroll bar and on its
  job cells, each let go on a button, clicks the button (no drag of these ends without a click). A row's name and building line act
  on release too: a press held on one does nothing, and the line under the pointer at the release counts. A ship cell of the fleet
  panel is marked **at the press** and stays marked when the button is let go elsewhere;
- a click right after RETURN closed a screen reaches the map: a double click on RETURN, which lies over TURN, ends the turn
  (*verified* with the colonies list, 0.05 and 0.5 s between the clicks);
- a held switch shows the value it would get, and its old one again off it;
- a held radio button is drawn chosen and the others of its group released, and **it stays chosen off the group too**: the variable behind the
  group changes while the button is held (*verified* 2026-12-23, English and German: tax rates, sort buttons of both lists, tabs of the race report, spy
  modes, hull sizes of the ship design). Let go beside the group, the tax rate and the spy mode hold. The hull size holds with its first picture, but
  the design keeps its name (a click gives the default name). At the lists and the tabs only the light has changed: the rows stand as before
  until the screen is opened again; **the remake sorts them and turns the page at once**. The pages of the information screen are the exception: off
  them the first one is lit and the page shown stays; the remake lights the shown page;
- the lines of a menu (audience, English and German; vote in the council, English; *verified* 2026-12-23) light under the pointer, held or not, the last one stays lit
  beside them, and the line under the pointer counts on release;
- a key draws its button pressed for one pass and acts;
- Enter is a click at the pointer, wherever it stands (*verified* on the colony screen, in a question, the GAME menu, the game
  settings, the load window, the research box and the new game page);
- the right button works in the same way: what a screen does with it counts when it is let go, for the place under the pointer then (centring the map, the text of a building, the ship window, a leader's
  portrait, leaving the zoom frame and F9, closing a notice, the help box or the command summary; *verified* 2026-12-29, #2437). Only the **help areas** open at the press ([`help-areas.md`](help-areas.md));
- **the middle button does nothing** (*verified* 2026-12-29 on a star, TURN, GAME, a value box, both kinds of notices and the command summary, #2437). **The right button pressed and let go while the left one is held** does
  nothing and does not take the left click away (*verified* the same day over GAME and a star). **A key waits while the left button is held over a field**
  until it is let go: the click counts first, then the keys in their order, each for the window that is open then (*verified* 2026-12-29 with a star and C, GAME and C, COLONIES and P, P and Escape over the
  map, Escape in the GAME menu and on the build screen, #2473). What counts is the place of the pointer now, not that of the press (*verified* 2026-12-30): on the frame of the map P opens the planets list at once,
  also when the button came there from the map; slid from the frame onto the map it waits. The button still held then clicks in the window the key has opened, where it is let go. See "Places without a field";
- **a bar or slider (kind 6) follows the held button wherever that went down** (*verified* with the freighter slider, reached from beside; the bars of the lists: [`planets-list.md`](planets-list.md)). The colonists' rows are of kind 6
  as well, but a colonist is taken and put down only at the release;
- **scenes with one field over everything** (*verified* 2026-12-29, 1.31 English, headless, #2406: fields, generator and picture read every 0.2 s while the button was held for 0.6 to 2.5 s): the
  entrance of an audience, a statement, a refusal to talk, the greeting before a request, the request 0x7D (a text alone), the reply to an answer and the room of the invaders do nothing until the **left button is let
  go**; the right one goes on nowhere, and the entrance runs its whole length under it. At 0x7D it does something unseen: the left click after it is lost, only the second one closes (seen twice; Classic takes the
  first). The scene of a finished research field is different: it goes on **at the press, with either button**. Films look at the button itself ([`videos.md`](videos.md)). **The window after a film**: a usual click over
  the film leaves it open, a button held on for long clicks what it is let go on there (HIRE lights up meanwhile; *verified* 2026-12-29, the offer of a leader and an audience after a film of invaders). *Verified* 2026-12-30
  with that film and the offer of a leader, the pointer on HIRE (#2486, 83 trials, 80 usable; the picture read every 10 to 35 ms, no memory): after a left click the offer stood after 0.27 s (median; 0.22 to 0.30 s in most
  trials, up to 0.56 s in 14 of them). **A second press, left or right alike, counts when it goes down at most 0.07 s before the offer stands**, also when it is over at once; an earlier one is lost, also when it is held for 0.05 to
  0.07 s over that moment. One click alone, held for 0.20 to 0.35 s (18 trials), never counts, held for 0.8 s it does. The two limits explain 78 of the 80 trials, the other two lie within 7 ms of the first. *Hypothesis*: the end of the film
  forgets the presses made until then, and a button still down counts anew a little after the offer stands; where exactly between 0.35 s and 0.8 s is not measured. The original's time varies, Classic has fixed ones: a new press counts from
  0.20 s on, an earlier one when it is held for 0.37 s.
  **With the right button** (*verified* the same day, the help of HIRE as the sign): the window stands sooner after a film that the right button has ended, 0.18 to 0.24 s after the press: a second click with either
  button does nothing after 0.12 s (tried with the right one) and counts after 0.18 s. One right click does nothing when it is short (0.06 s) and counts when it is held (0.8 s). Classic takes 0.2 s there.
  Not looked at: the report of a scrapping; the last
  words of an audience (Classic treats them like a reply, *hypothesis*).
- **Alt, Shift or Ctrl alone is no key**: pressed twice each during the opening film they do not end it, a letter does (*verified* 2026-12-27, English
  1.31, headless DOSBox, #1506). That they give no word of the BIOS is a *hypothesis*. In the remake the window reports no such key, nor the Windows key, the locks,
  Print Screen, the volume and the keys of a music player (`platform/window.cpp`).
- **Presses made while a turn is worked out are kept** (*verified* 2026-12-27, English 1.31, headless DOSBox, a new game with quiet turns of 0.1 to 0.4 s,
  #1504): four presses of T within 160 ms ended four turns, four clicks on TURN within 300 ms three, T and two clicks two. Its own ring of ten words
  took them. When the turn brought a window they ended no further turn: letters pressed meanwhile did
  nothing in the choice of the next research and in the statement of an empire.

### Keys while a window closes

*Verified* 2026-12-31 (English 1.31, headless, one save, each trial once; the sign is the window that stands afterwards). No key is lost while a window moves; it counts for the window that is open afterwards:

| Pressed while | Key | Afterwards |
|---|---|---|
| RETURN of the GAME menu is held | P, C, L, T | planets list, colonies list, leaders, the next turn |
| the same | P, Escape, C in a row | planets list, back to the map, colonies list |
| the menu slides out: 0.1 to 0.7 s after RETURN, or after Escape | P | planets list |
| the menu slides in: 0.1 to 0.35 s after the click on GAME | L, Escape | its page LOAD; the menu closes |
| a line of the research box is held | P, C, T | planets list, colonies list, the next turn |
| the picked line blinks: 0.1 to 0.7 s after the click | P | planets list |
| a line of the choice of the next research is held that comes by itself after a turn | P | planets list |
| the button is held beside the open list of a branch | P; Escape | the list closes and P does nothing; the list closes, then the box |

In the same save the number of records in the field table told which window was open, without a picture: map 22, planets list 57, colonies list 19, leaders 56. The date does not tell whether a key ended a turn when earlier keys ended turns too: try a letter that opens a window.

### Places without a field

*Verified* 2026-12-30 (English 1.31, headless, one save, the field table of each open window): most windows end with a field over the whole screen, so a key waits there wherever the button is held: colonies list,
colony, fleets, leaders, races, research box, GAME menu, the two boxes that only tell something, every notice. These have none, and beside their fields a key counts at once (tried on the map, the planets list, the
information screen and the build screen, in a gap each; the colonies list as the counter-proof):

| Window | Fields |
|---|---|
| Map | the buttons, the five value boxes, the map 22,22 to 527,421; with a star's box or the fleet panel open the same and the box |
| Planets list | the buttons, SEND, the rows 18 to 414, the bar, 6x6 at each star of the small map |
| Information | RETURN, the five pages, the buttons and lines of the page, an arrow while there is a page that way; on the page of the races only RETURN and the five pages, its traits are no fields |
| Build screen | the buttons, the lines of both lists, the seven places of the queue |
| Tax rate; question | ACCEPT and the six rates; YES and NO |

Not read: ship design, the freighters, the box that sends colonists, refit, the battle and its windows, the windows before a game; Classic takes them as if they had the field over everything.

### Every window, with its proof (#2437)

M = seen in the original while the button was held, slid off and slid on; R = follows from the kind of its fields; the date is 2026-12-29 where none is given. "Classic" is the test that holds it there; `rule` is
"screen stack: every place of Classic waits for the release, but for what follows the button".

| Window | What the original does | Seen | Classic, test |
|---|---|---|---|
| Map: star, fleet, ground | release; a star slid on opens, slid off not; a star slid on GAME opens the menu alone | M | "galaxy map: Classic's clicks count when the button is let go" |
| Map: right button | centres at the release, for the place of the pointer then | M | the same |
| Date box between turns that go on by themselves | a key or a mouse button ends the run ([`game-menu.md`](game-menu.md), 2026-12-19); at the press: *assumed*, not measured, for the box stands only while the turn is worked out | the button M, the press assumed | "screen stack: a press stops turns that go on by themselves, in Classic, too" |
| Map: buttons, value boxes | release | M 2026-12-23 | `held_walk.hpp`, "galaxy map: ..." |
| Zoom frame; F9 | release; the right button leaves at its release | M | `rule`; "galaxy map: Classic's clicks count ..." |
| Star box | release; CLOSE stands still while held | M 2026-12-24 | `star_system_popup_test.cpp` |
| Fleet panel | a ship is marked at the press; a target star orders at the release, also when the button comes from a ship: the ships still marked go; the bar | M; bar R | "fleet panel: Classic orders at the release, also when the button comes from a ship", "fleet panel: Classic's bar takes a held button" |
| Fleet panel: right button on a ship | ship window at the release | M | `rule` |
| Tax, freighters, command summary | release; the slider follows the button from anywhere; the right button closes the summary | M | "map boxes: Classic's slider and right button" |
| Question, notice, red box, help box | release, a notice and the help box with the right button, too | M | the same |
| Colony | colonists, buildings, numbers at the release, the right button's text, too; a colonist slid on RETURN: only RETURN | M | "colony screen: Classic's clicks count when the button is let go" |
| Box that sends colonists | release; the bar follows the button from anywhere | M; bar R | "colony send box: Classic sends when the button is let go", "colony send box: Classic's bar takes a held button" |
| Colonies list | release, the colonists, too; the bar follows the button from anywhere | M | "colonies list screen: Classic takes colonists when the button is let go", "colonies list screen: Classic's bar takes a held button" |
| Planets list | a row orders at the release; the map's stars | M; R | "planets list: Classic's stars and bar with the button held" |
| Fleets | a ship is marked at the press; the small map at the release, also from a ship; the bar | M; bar R | "fleets screen: Classic's small map counts when the button is let go", "fleets screen: Classic's bar takes a held button" |
| Leaders | panels, tabs, a planet, a ship for an officer: release; the bar | M; bar R | `rule`; "leaders screen: Classic's bar takes a held button" |
| Races | an empire with a lit button, the spies: release; let go beside, the lit button goes out | M | "races screen: Classic's empires and spies count when the button is let go" |
| Race report | release (tabs: see above); the arrows are ordinary buttons | M; R | `rule` |
| Information | release | M 2026-12-23 | `info_screen_test.cpp` |
| Research box | release: beside or a line slid on CANCEL, CANCEL slid on a header or a line | M | "research box: Classic's click is one of the place it ends on" |
| Build, refit | release; the bar of the ships | M 2026-12-23; bar R | `build_screen_test.cpp`, there "refit popup 1: Classic's bar takes a held button" |
| Ship design | count buttons at the press, repeating; the rest at the release | M 2026-12-24 | `ship_design_screen_test.cpp` |
| Ship design, a refusal (red box) | opens at the release, also when the button was slid onto the field, and **stays**; the next click closes it at its release | M (shield) | "ship design screen: the click that brings a refusal leaves it open" |
| Ship window | release, the right button nothing | M | `ship_window_test.cpp` |
| Battle, target choice, beaten colony | release, the right button's turn, too | M 2026-12-24 | `tactical_hand_play_test.cpp` |
| Boarding | release; the slider follows the button | M; from beside R | `tactical_boarding_test.cpp`, `rule` |
| Ground combat | press and release count while the fight runs, then the release | M 2026-12-27 | "ground screen: Classic's fight hears the press, its end the release" |
| News | release of a press that was seen | M | "news: Classic turns the page when the button is let go" |
| Research scene; films | press, either button | M | "science scene: a press goes on in Classic, not the release"; "films: a press ends them in Classic, too, not the release" |
| Window after a film | a usual click over the film does nothing there, nor a quick second one; from 0.20 s after the first press on it counts; a button held on for 0.37 s counts there when it is let go | M (offer of a leader, audience; the second click and the held one with the offer, 2026-12-30) | "film and box: the click that ends the film leaves the box open", "film and box: a quick second click does not reach the box in Classic", "film and box: the right button that ends the film in Classic" |
| Any window: a key with the button held | waits over a field, counts at once beside the fields | M | "screen stack: Classic's keys wait ..." (three tests), "galaxy map: Classic's keys do not wait on the frame" |
| Box after the film of the Guardian | a notice after a film: as the two rows say | R | the same; "film and box: the right button closes the box in Classic only" |
| Landing scene | release, either button | R (0xB9802) | "landing scene: Classic ends it when the button is let go" |
| Audience, council | lines and messages at the release | M | `audience_request_test.cpp`, `council_screen_test.cpp` |
| Invaders' room | release of the left button | M | `invader_room_screen_test.cpp` |
| Load window, GAME menu's page LOAD | release (a line and its button) | M 2026-12-23 | `game_menu_test.cpp`; Classic's window at the start: `rule` |
| Choosing the race picks again | its introduction: release, the right button, too; the sheet as the custom race | R, not looked at | "picks again: the introduction closes with Classic's right button only" |
| Choice of a planet for a colony ship | release; CLOSE stands still while held | M 2026-12-28 | `star_system_popup_test.cpp` |
| Offer of a leader | release; REJECT and HIRE light up while held, also when the button comes from beside | M | `rule`, `leaders_screen_test.cpp` |
| Notice about a leader | release, one field over everything | R, not looked at | `rule` |
| Arrival report | release | M 2026-12-28 | `rule`; the notice before it: "arrival report: the notice before it closes with Classic's right button only" (that button not looked at there) |
| Report of a bombing, of a scrapping | release, one field over everything | R, not looked at | `rule` |
| Demand of a monster | buttons and stars at the release | M 2026-12-24 | `monster_demand_test.cpp` |
| Score page, its message, hall of fame | release, one field over everything | M 2026-12-23 | "score screen and table: a click counts when the button is let go" |
| Settings and their menu (the remake's own windows) | none in the original; they follow the held button | - | "settings: a volume and a button of the menu follow the held button in Classic" |
| GAME menu, new game, race, names, several people | release; the volume bars follow the button | M 2026-12-23 to 28 | `game_menu_test.cpp`, `new_game_screens_test.cpp`, `hotseat_screens_test.cpp` |

## Fields of the main screens

Rectangles as x, y, width x height.

| Screen | Fields |
|---|---|
| Map | GAME 249,5 59x17; TURN 544,441 65x26 (key T); zoom + 244,428 55x16, zoom - 244,455 55x19; COLONIES 17,434 63x38; PLANETS 91,434 64x38; FLEETS 167,434 64x38; LEADERS 312,435 68x37; RACES 386,435 68x37; INFO 462,435 65x37 (keys: their first letters); the five value boxes at x 545; the map 22,22 506x400 |
| Colonies list | RETURN 531,445 85x26; arrows 619,15 10x20 and 619,316 11x22 (keys + and -); sort buttons at y 446, 24 high, x 89, 140, 219, 262, 326, 393, 480 (keys N P F I S R B); bar 621,40 6x272; a hidden key Z that shows nothing in an idle list |
| Colony | RETURN 556,459 73x20; LEADERS 556,427 73x20; CHANGE 519,123 62x22; BUY 590,123 39x23 (without a picture while the item cannot be bought) |
| Planets list | RETURN 454,440 156x25; sort buttons at y 200, 24 high, x 441, 501, 567; five switches at x 441, 183 wide (keys 1 to 5); SEND COLONY SHIP 454,386 156x23 (C, only with such a ship); SEND OUTPOST SHIP 454,413 157x25 (O; missing when the list opens, [`planets-list.md`](planets-list.md) "Buttons"); arrows 422,16 11x19 (-) and 421,448 12x19 (+) |
| Fleets | ALL 348,380 74x28; RETURN 556,430 73x27; previous 19,249 32x19 and next 283,249 31x19 (keys , and .); RELOCATE 441,380 90x29 (kind 7: never looks pressed); SCRAP 549,380 73x28 while a ship is marked; SUPPORT 425,435 61x19 and COMBAT 487,435 60x19 (switches) |
| Leaders | the tabs 9,11 151x24 and 156,11 141x24; RETURN 538,441 80x27; HIRE 313,441 74x27 while a leader is on offer (key H), POOL 388,441 75x28 (P) and DISMISS 463,441 75x28 (D): the last two never look pressed; CANCEL 460,439 77x29 (X) in a mode; previous 327,205 and next 568,205, 35x21; arrows 613,22 10x19 and 613,170 11x21 (ship page) |
| Races | RETURN 535,433 73x18; with a known empire also AUDIENCE 334,423 88x17 (A), DECLARE WAR 334,444 88x17 (D), REPORT 429,423 87x17 (R), IGNORE 429,444 87x17 (I) (switches) and the three modes of every empire (radio buttons) |
| Race report | RETURN 534,433 106x47; the four tabs at y 427, 16 high (radio buttons); arrows 410,65 and 410,395, 13x15 |
| Battle | the map 0,0 640x360 (kind 12, it goes on under the panel's upper edge); AUTO 273,364 (key A), SCAN 337,364 (S), BOARD 273,392 (B), RETREAT 337,392 (R), WAIT 273,420 (W), DONE 337,420 (D), 56x20 each; OPTIONS 298,448 68x19 (O); tabs 114,361 74x14 and 187,361 76x14 (radio buttons); eight weapon rows 120,379 136x11, 11 apart; radar 500,364 121x102 (kind 12), in its place while the missile warning stands one field 505,370 118x95; the portrait 15,379 86x82 (C) shows the current ship on the map; keys T end of the side's turn, Z AUTO without pauses. See "Battle" below |
| Information | RETURN 535,434 91x30; the five pages at x 21, 164 wide, y 50, 77, 102, 128, 154 (radio buttons) |

**The other keys** (*verified* 2026-12-27, English, #1560: the byte +0x34 of every record of the open screen; a key without a record does nothing, and no record has a
cursor key, a page key or Tab): colony `<` `>` `C` (hidden, before CHANGE) `L` `A` `B` Escape; box that sends colonists none; build screen `<` `>` `B` `R` `D` `E` Escape;
choice of the ship to refit `+` `-`, no Escape; information, race report and turn summary Escape, their arrows none; tax rate `0` to `5` Escape; freighters `+` `-` Escape; command summary and research
Escape; star box and fleet panel Escape beside the keys of the map; GAME menu `S` `L` `N` `Q` `O` Escape, load page `L` `C` Escape and a hidden `D`, save page `S` `C` Escape; battle also a hidden `[`; audience none;
new technology Escape; new game and race Escape; own race `A` `C` Escape. The colonies list and the races screen have a last field over the whole screen with the space bar: pressed in the colonies list,
nothing is seen.

**Open** (nobody has tried it; Classic stays as it was there, #1560):
- F1 to F10 at a statement of an audience, in its sub-menus, in the answer of another human, the notices and boxes with a heading and during a ground battle. There is no common rule: each window was tried by itself.
- What the hidden keys are for: `D` on the load page, `[` in a battle, `Z` and the space bar in the colonies list, the space bar on the races screen. Pressed, nothing is seen; Classic has none of them.
- The letters of the battle, the race report, the boxes for ships and special systems and the questions in the German, French, Spanish and Italian programs. The other screens were read there: only AUTO BUILD on
  the colony screen differs, `U` in Spanish and Italian.
- Whether Enter clicks in the two boxes of the multi-player set-up; the rank of a colony leader above the first level in the help of REJECT (Classic takes the ranks of ship officers, seen with one leader).

## Boxes

| Box | Fields |
|---|---|
| Question | YES 235,302 52x22 (key Y) and NO 345,302 52x22 (key N), kind 7: **each looks pressed while it is held** (*verified* 2026-12-23 with the questions before ships are scrapped, before a war and before a ship destroys itself). Escape does nothing, Enter only with the pointer on an answer |
| Demand of a monster | CANCEL 186,313 70x22 (Escape) and ACCEPT 381,313 70x22 (key Y), **both look pressed while held**; the stars of its map 6x6; a star counts where the button is let go (*verified* 2026-12-24) |
| Report of an arrival | the planets like the star box, the box 147,104 348x274 and the whole screen, **no field for CLOSE** (it never looks pressed) and no key: every left click closes it, on a planet and beside the box too, when the button is let go. A right click anywhere opens the facts of the planet that is drawn last, Escape does nothing (*verified* 2026-12-28, "Escape without a field") (the first field; nothing for a gas giant). Enter clicks at the pointer (*verified* 2026-12-24 at two stars; a click on an own colony or a fleet: *hypothesis*, the same way) |
| Box of a find over it | one field over the whole screen without a key. The leader's box closes with Escape, the picture box ignores it; both at the release (*verified* 2026-12-24) |
| Help box, command summary, research help, a leader's new level | one field over the whole screen with the key Escape: any left click at the release (*verified* 2026-12-24, research help 2026-12-26) and Escape close it, **a letter does nothing** (*verified* 2026-12-26 for the first three); Enter clicks at the pointer (tried with the research help) |
| Garrison box of the colony screen | one field over the whole screen **without a key**: a left click closes it at the release; a letter and Escape do nothing. A right click opens the help of a cancel button over it; the first click then shows nothing, the second takes both boxes away (*verified* 2026-12-26, seen twice) |
| Notice, warning box | one field over the whole screen with the key Escape: any click, Enter and Escape close it, letters do not (*verified*); CLOSE never looks pressed. **The click does nothing else** (*verified* 2026-12-28 on the race sheet with the refused option, another one, ACCEPT and CLEAR below it, on the planets list with a sort button, a restriction and RETURN; the right button closes it as well) |
| Choice of a planet | CLOSE 410,340 67x23 (Escape), pressed while held; the planets and belts as in the star box; everything at the release (*verified* 2026-12-28) |
| Several people: kind of game | the four kinds 155x27 at x 138, y 163, 194, 227, 259 (N M U H), never pressed; the buttons 154x26 at x 348 (S L J), CANCEL 255,358 129x25: pressed while held; all at the release (*verified* 2026-12-28) |
| Several people: list of saves, choice of the next player | rows 363x23 at x 118, 27 apart from y 108; lines 330x30 at x 186, banners 26x29 at x 120, 36 apart: no key, at the release, wherever the button went down (*verified* 2026-12-28) |
| Main menu | the six items at x 415, 153 wide; the item under the pointer is lit, held or not |
| New game | pictures 68x66 at (136, 291, 446; 124) and (136, 291; 264); the plates below them do the same: 101x21 at (120, 276, 432; 209) and (120, 276; 354); switches 395,264 144x32, 395,300 144x30, 395,335 144x31; CANCEL 115,391 95x22; ACCEPT 433,392 95x23. A held switch shows the value it gets, a held picture or plate nothing |
| Race, picture of the own race | 14 (13) buttons 123x45, two columns at x 351 and 477, 48 apart from y 90; lit under the pointer, dark while held |
| Custom race | CLEAR 76,448 68x21; ACCEPT 506,448 67x21; the name 248,15 151x15; the options as wide as their column, 10 high, without a held picture |
| Ruler name | ACCEPT 273,225 99x29, without a held picture; the name 211,179 103x27 |
| Ship design | the six sizes x 118 to 227, y 54 to 149 (radio buttons); picture arrows 17,82 and 94,82, 21x14; count buttons at x 19 and 55 from y 169, 13 apart, 11x9 (act at the press and repeat); the weapon rows x 77 to 556, the special rows x 17 to 623, 14 high; CANCEL 461,443, CLEAR 374,443, 68x23, BUILD 547,443 70x23 |
| Tax rate | ACCEPT 237,254 73x19; the six rates at y 198, 22 high (radio buttons) |
| Research | CANCEL 269,452 92x19; the headers, lines and fields: [`research-screen.md`](research-screen.md) |
| GAME menu | SAVE 184,68, LOAD 291,68, NEW 184,113, QUIT 291,113 (91x28), SETTINGS 184,332, RETURN 295,332 (91x27); the volume bars 206,219 and 206,241, 156x13 (kind 6: [`game-menu.md`](game-menu.md)); let go beside the panel it closes, wherever the button went down (*verified*) |
| Turn summary | CLOSE 242,374 65x19; arrows 441,95 and 441,353, 11x15, the one without a page off; the rows x 92, 308 wide; the map around the window closes it |
| Offer of a leader after a turn | REJECT 211,333 92x27, HIRE 342,333 85x27; a right click on one of them opens its help (E 321 with E 506 for HIRE), beside them nothing (*verified* 2026-12-28 after a turn, the word 0x17C4B0 at 1, #2008) |
| Fleet panel | ALL 48x21 at the lower left of the grid, the wide buttons 195x32 (the box itself is a field behind them) |
| Command summary, value notices | one field over the whole screen |
| Score page, its message box, hall of fame (also from the main menu), messages of the council | one field over the whole screen: a press alone does nothing, letting go goes on (*verified* 2026-12-23, English). **Clips are different:** the press ends them |

| Choice of a battle's target | CLOSE 410,340 67x23 (Escape); planets 23x23 and the fleets below, without a held picture; the text under the pointer stands still while the button is held |
| Beaten colony | the buttons 110x26 at x 373, from y 334 upwards 25 apart (keys Escape, B, I; while the bombs fall H halt, A drop all) |
| Report after a battle | one field over the whole screen with the key Escape |
| Ground combat | one field over the whole screen and the key Escape; letters do nothing. **A click counts twice** unless the button goes down and up within one pass: pressing it during the fight decides the fight, letting it go leaves the screen |
| Landing scene | one field over the whole screen, no key |
| Boarding | the slider 187,249 208x14 (kind 6, follows the pointer while the button is held and keeps its number off it), arrows 164,253 19x11 and 406,253 20x11, RAID 163,273 63x20, CAPTURE 345,273 79x16; Escape leaves; the right button and the arrow keys do nothing |

## Battle

*Verified* 2026-12-23 in the running original (1.31, English), every button held, let go on it, beside it and on another one:

- everything counts on release: the buttons, the weapon rows, the radar, a flight or a shot on the map, and the turn of the ship with the
  **right** button, which does nothing when it is let go over the panel. All buttons and tabs have a pressed picture; SCAN and BOARD show the unlit
  one while they are lit. The ships' animations go on while a button is held;
- a press on the map (also on a ship) that slides onto DONE lights DONE and clicks it (*verified*; the Remake does neither), as the slider of the boarding window let go on RAID starts the raid (*verified*; the Remake does not);
- while **the options panel** is open only its five switches (264,383 144x14, 16 apart), SELF DESTRUCT 283,348 100x20, its close button
  298,301 68x19 (Escape; O does not close it), the radar, the weapon rows and the portrait work, also by key;
- while **the computer plays** (AUTO or the other side) one field without a key lies over the whole screen: any click stops the player's AUTO. Clicks during a flight of an own ship are lost as well ([`tactical-animations.md`](tactical-animations.md),
  *verified*); that this holds for every other animation of an own ship is *assumed* (Classic does it so, #2059);
- **a tab (WEAPONS / SPECIALS) let go beside it** (*verified* 2026-12-23, #347): the tab lights and counts at once (a weapon row
  clicked then follows the new tab), but the list is the old one until the panel is made again: an order (also a weapon's
  switch, WAIT, DONE, a click on the radar) or a whole click on a tab; not SCAN or BOARD. While the pointer is over the map a
  chosen SPECIALS tab draws its list anyway and shows the old one again when the pointer comes back to the panel; a chosen
  WEAPONS tab does not;
- **while CLOSE of the target choice or of the star system box is held** what was under the pointer stands still (#348,
  *verified* 2026-12-23 in both: no planet box appears under a pointer dragged off CLOSE);
- **the window of a scanned ship** closes when the left button is let go, or by Enter; not by Escape, other keys or the right button;
- boarding refused: one field over the whole screen, Escape and Enter close it.
- **a letter with Ctrl or Alt held does nothing** (*verified* 2026-12-25, English 1.31, headless DOSBox, #1199: S, B, O, C, W, A, Z, T, D, R with Ctrl, with
  Alt and with both; S alone and with Shift works). The low byte of the word is then 1 to 26 or 0, no letter. Ctrl + `[` arrives as Escape (0x1A1B) and
  closed the options panel. The same (*verified* 2026-12-26, each with Ctrl and
  with Alt, #1394) on the map (C, P, F, L, R, I, G, T, D), in the GAME menu (S, L, N, Q, O) and in the colonies list (its seven
  letters for sorting; Ctrl + `[` closes the list as Escape does). The same on six more
  (*verified* 2026-12-27, one letter each): leaders (S), races (D), fleets (A), colony (L), build screen (E), ship design (L). Other screens: *hypothesis*, they take the same word.

## The number pad

*Verified* 2026-12-24 (English 1.31, headless DOSBox, #810) unless marked. The game reads the 16-bit words of the BIOS keyboard buffer (its own
handler of interrupt 9 at 0x12C4D8 calls the BIOS and takes the word); the low byte is the character. **What a key of the pad is with and without Num Lock is
the BIOS's doing, here that of DOSBox**; that a real PC's BIOS gives the same words is *hypothesis*, what the game does with a word is a fact about the game.

| Key | Num Lock on | Num Lock off | The keys beside the letters |
|---|---|---|---|
| 0 to 9 | the digit (0x5230, 0x4F31 ..) | no character (0x5200, 0x4F00 ..; 5: 0x4CF0) | digits 0x0231 ..; cursor keys 0x4BE0 .. |
| point | `.` (0x532E) | no character (0x5300) | Delete 0x53E0 |
| `*` `-` `+` | the character (0x372A, 0x4A2D, 0x4E2B) | the same | the character |
| `/` | 0xE02F: the game divides the word with its sign, so no character comes out | the same | 0x352F, `/` |
| Enter | 0xE00D, taken as Enter in the text fields, the notices and for the click at the pointer (0x11D21E, *static*) | the same | 0x1C0D |

Shift turns Num Lock round (Shift + 4: 0x4B00; without Num Lock Shift + 3: `3`).

| Place | Num Lock on | Num Lock off |
|---|---|---|
| map | nothing: no key of the map is a digit, `+`, `-` or `.` | nothing |
| battle, its options panel open or not | nothing; Enter closes the notice before it | nothing |
| colonies list | `+` and `-` scroll like the keys beside the letters, digits nothing | `+` and `-` the same, the others nothing |
| planets list | 1 to 5 switch the restrictions like the digits above the letters (every pixel equal) | nothing |
| fleets screen | the point is the key of the next fleet (*static*; tried with one fleet only) | nothing (*static*) |
| name field (home star) | digits, `.`, `*`, `-`, `+` are typed, `/` is not; Enter takes the name | digits and point type nothing and move nothing |

The cursor keys of their own do nothing on the map and in these lists either. The routine of the text fields asks for Left, Right and Delete of the cursor
block (0x4BE0, 0x4DE0, 0x53E0; *static*, 0x1162CC), never for those of the pad, but **in the ship window's name they do nothing** (*verified* 2026-12-27, 1.31 English, headless: "abc", twice Left,
Delete, x gives "abcx"); ruler's name and name of a save: not tried.

## Escape without a field

*Verified* 2026-12-28 (#2008: ten presses at an offer, two at an arrival, the word read each time; code 0x11CEF5): when no field has the key, Escape is taken for the first field of the
screen as if it were clicked with the right button, but only while the word 0x17C4B0 is 0. It is 0 from the start of the program until the galaxy map (0x8625C), the choice of a race, the research or the hall of
fame opens for the first time; nothing sets it back. So in a game Escape does nothing at the offer of a leader and at the report of an arrival. Two older entries here said that it opens the help of REJECT and the
facts of a planet: that is what happens with the word at 0; how they came to see it is not known.

## The first place of a box

*Verified* 2026-12-28 over the planets list (#2039), the code is the same for every box (*static*): a box gets a table of fields
of its own directly behind the fields of the screen below (0x10FE41 moves the pointer 0x17C480 on by the number of fields,
0x10FEC1 moves it back). Place 0 stands for "no field"; it is not written when a box opens and keeps what an older table left
there. The search for a key (0x11CACE) begins at place 0. When the key of an older field stands there, it finds "no field" and
the box does not hear this key; the mouse and Enter are not touched. It needs an older box or a longer screen whose field with
this key stood exactly there. Seen for the planets list only; for other screens *open*.

## Keys pressed one by one

*Verified* 2026-12-27 (1.31 English, headless DOSBox, throw-away copies): each key alone, picture and field table before and after, the pointer beside the fields. F = F1 to F10: each of
them pressed in the help box, elsewhere F3 (score box F2 and F3). F11, F12, Home, Page Down, Delete, Insert, Tab and Backspace did nothing in the help box. A dash = not tried there.

| Screen | Enter | Escape | Space, letter, Up | F1 to F10 |
|---|---|---|---|---|
| council, a message | goes on | nothing | nothing | nothing |
| council, a menu | on a line: takes the line; beside the lines nothing | nothing | nothing (nor a digit) | vote: **abstains**; question about the ruling: leaves the council without an answer ([`council-screens.md`](council-screens.md) section 6) |
| score page | document of 2026-12-23: goes on | goes on | nothing | nothing |
| message box over the score page | document of 2026-12-23: goes on | nothing | nothing | **goes on** |
| hall of fame | goes on | - | nothing | nothing |
| news | turns the page | nothing | nothing | nothing |
| ground battle | - | document: leaves | nothing | **leaves** (seen after the fight) |
| the invaders' room | goes on | nothing | nothing | nothing |
| landing scene | **ends it** | nothing | nothing | **ends it** |
| help box | closes | closes | nothing | **closes** |
| warning box (race sheet, planets list, ship design; the choice of race picks again opens it by the same routine 0x77433, *read*) | closes | closes, with the sound of a click | nothing | **closes**, silent |
| new technology (scene) | - | - | nothing | **goes on** |
| box of a find over an arrival | - | - | - | **closes** |
| audience, menu of the player | - | - | - | **ends the audience** |
| offer of a leader, question | - | nothing (corrected 2026-12-28, see above) | nothing | nothing |
| offer of a leader, answered (Tutor and Easy only) | - | - | nothing; N closes it | nothing |
| race picks again (no field has a key) | - | nothing | nothing | nothing |
| ship window | - | nothing | nothing | nothing |
| red box before a battle | - | - | nothing | **closes** |
| report after an automatic battle | - | - | nothing | **closes** |
| garrison box of a colony | - | nothing | nothing | **closes** |
| name of the home star | - | - | typed | **closes, the old name stays**, typed letters are lost |
| demand of a monster | - | - | nothing | nothing |
| turn summary | - | - | nothing (nor Page Down) | nothing |
| entrance of an audience | - | - | - | nothing, it goes on running |

So F1 to F10 have no single rule. *Hypothesis* that fits all of them: the key gives the screen a value that is no field; a loop that waits for anything goes on, one that waits for a field does nothing, a
menu takes it as its way out. The result of a boarding runs through 0xA644D (*read*, not pressed): Enter, Escape, F1 to F10 and a click close it, letters do not; that the click presses nothing below it (#2053) follows from the field over the whole screen (*assumed* for this box).

**Letters in other languages** (field tables of the running German, French, Spanish and Italian 1.31 against the English one, 2026-12-27): map, colonies, planets, fleets, leaders, races, information, GAME menu, save
page, load page, colony, build screen, ship design with its weapon box, offer of a leader. All letters are the same but one: AUTO BUILD on the colony screen is A in English, German and French, **U in Spanish and
Italian**. Not read there: battle, race report, the other boxes.

**Hidden keys** with a field out of sight: D on the load page (11 x 11 at 629,469), `[` in a battle, Z and Space in the colonies list, Space on the races screen. Pressed in English the picture does not change; what they are for is
not known.

## What the text fields take

*Verified* 2026-12-24 (English 1.31, headless DOSBox with a US keyboard, #874). The same row of characters, `*(}~_+@/:`, was typed into five fields:

| Field | Taken |
|---|---|
| home star's name | all but `_`; the save holds them in this order |
| name of a save | all but `_`; the save holds them too |
| name of an own race | all but `_` |
| ruler's name | the same, until the width is used up |
| ship's name in the ship window | `(`, `)`, `*` seen; at most 14 characters ([`ship-window.md`](ship-window.md)) |

The ship design's field takes 0x20 to 0x7E except `_` (verified before, [`ship-design-screen.md`](ship-design-screen.md) "Names"). `~` is stored, but the fonts have no
picture for it: a gap. Codes above 0x7E are never taken (0x11A1AD, *static*); the German edition draws its umlauts in the place of `[ ] { } # $ |`
([`formats/lbx-text.md`](formats/lbx-text.md)). **Not looked at:** the fields of the diplomacy chat between people, the net and modem screens.

## In the remake

Colonists in hand hang over a lit button (*verified* on the colony screen, the colonies list and the box that sends them; `Screen::draw_over_held`).
`Screen::held_buttons()` names the buttons of a screen with their pressed pictures; `ScreenStack` holds a click on one of them back until the mouse
button is let go and draws the picture on top. Both modes use it, on wide canvases too (`make_wide_part` widens the pictures of the map's bar like the bar).
**In Classic every other place waits as well** (#2437): `ScreenStack` passes a left or right press on only when the button is let go, as a click at that place. A screen names what is different there with
`Screen::press_use`: `own` (it follows the button itself from the press on: a ship of a fleet, the title of a box, films, the battle ...) or `follows` (a bar or slider, which takes the held button wherever that went down). The middle
button is dropped, and a right press during a held left one, too. **The Remake** acts at the press there; in it rows and lines without a picture are held too (colonies list, leader panels, star box, information
screen, summary box, and the lists of the remake's own screens, as are the council, the score page and the hall of fame), so they count on release. A press beside every button that is let
go on one clicks it, a button that was there when the press came: what the press itself brings (the window behind a warning) is not clicked by its release (#1902). In Classic that holds for a message the same click has opened (the red box of the ship design) and for the window after a film, where only a button held on counts, with a second click as well (`ScreenStack::take_scene_press`, `scene_just_ended`, #2437). A key that has to wait is kept by the stack, up to ten; they come one a tick, each for
a window that has stood for a tick, so what a turn brings gets them and not the map below (`give_kept_key`, `Screen::only_works`). Keys pressed while the GAME menu slides, a picked line of the research box blinks or its list closes wait in the same way (#2603, "Keys while a window closes"); in the Remake they do nothing. A window without a field over everything names its fields with `Screen::has_field_at` (#2473). In the Remake a held button that a key has taken away or given another question clicks nothing (#1978). **The Remake differs from the original** in these points, Classic does not: a drag of a screen's own (a scroll bar,
colonists in hand, the panned map also beside the fleet panel, the map of a battle, the boarding slider, the freighter slider, a held spy mode) does not click the button it ends on, a click within half a second after a screen closed
does not reach TURN, beside a star's box or the fleet panel neither (`Screen::drag_from`, `Screen::ends_turn_at`, #1505). The further
clicks of a double click answer no question they have opened (`Screen::binding_question`, [`turn-moments.md`](../design/turn-moments.md)), and a right
or middle press while the left button holds a button or drags does not take that click away or end the drag (#1905). After a turn of the
wheel the screen looks under the resting pointer again (#1904). The battle, its dialogs and the notices have the field over the whole screen, so a click beside the buttons counts on release too. In Remake O also
closes the options panel of a battle, the arrow keys move the boarding slider, and letting go of the click that decided a ground combat does not leave it.
**When the window loses the focus** no button is held any more (both modes, #1507; the original has no such moment): `ScreenStack::forget_press` clears its own
presses and calls `Screen::press_lost` on every screen, which orders, closes and stores nothing and ends a drag where it stands. A release without its press is
dropped. In the Remake a window that opens over another one does the same to the ones below (#1861). Classic
keeps what it did before; the original was not looked at for this. A new screen that remembers a press needs both, `press_lost` and the check of `tests/ui/lost_press.hpp`; `lost_press_test.cpp` finds it if not.
In Classic the keys follow the original too (`Screen::original_key_use`,
`ScreenStack::set_original_keys`): Enter clicks at the pointer and a question knows only its letters; in Remake Enter means YES and Escape NO, and any key
closes a notice. The captures are compared by the test of the windows after a turn (`hold=x,y`).
