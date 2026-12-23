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

| Kind | What |
|---|---|
| 0 | button with a picture of its own size |
| 1 | switch: the picture shows its value |
| 2 | switch that can only be turned on |
| 3 | one of a group (radio button) |
| 6 | field that follows the pointer while the button is held (scroll bars, the jobs of the colonies list) |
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
- the right button works in the same way and opens the help of the field where the screen has no use for it.

## Fields of the main screens

Rectangles as x, y, width x height.

| Screen | Fields |
|---|---|
| Map | GAME 249,5 59x17; TURN 544,441 65x26 (key T); zoom + 244,428 55x16, zoom - 244,455 55x19; COLONIES 17,434 63x38; PLANETS 91,434 64x38; FLEETS 167,434 64x38; LEADERS 312,435 68x37; RACES 386,435 68x37; INFO 462,435 65x37 (keys: their first letters); the five value boxes at x 545; the map 22,22 506x400 |
| Colonies list | RETURN 531,445 85x26; arrows 619,15 10x20 and 619,316 11x22 (keys + and -); sort buttons at y 446, 24 high, x 89, 140, 219, 262, 326, 393, 480 (keys N P F I S R B); bar 621,40 6x272; a hidden key Z that shows nothing in an idle list |
| Colony | RETURN 556,459 73x20; LEADERS 556,427 73x20; CHANGE 519,123 62x22; BUY 590,123 39x23 (without a picture while the item cannot be bought) |
| Planets list | RETURN 454,440 156x25; sort buttons at y 200, 24 high, x 441, 501, 567; five switches at x 441, 183 wide (keys 1 to 5); SEND COLONY SHIP 454,386 156x23 (C, only with such a ship; SEND OUTPOST SHIP: O in the remake, *hypothesis*); arrows 422,16 11x19 (-) and 421,448 12x19 (+) |
| Fleets | ALL 348,380 74x28; RETURN 556,430 73x27; previous 19,249 32x19 and next 283,249 31x19 (keys , and .); RELOCATE 441,380 90x29 (kind 7: never looks pressed); SCRAP 549,380 73x28 while a ship is marked; SUPPORT 425,435 61x19 and COMBAT 487,435 60x19 (switches) |
| Leaders | the tabs 9,11 151x24 and 156,11 141x24; RETURN 538,441 80x27; HIRE 313,441 74x27 while a leader is on offer (key H), POOL 388,441 75x28 (P) and DISMISS 463,441 75x28 (D): the last two never look pressed; CANCEL 460,439 77x29 (X) in a mode; previous 327,205 and next 568,205, 35x21; arrows 613,22 10x19 and 613,170 11x21 (ship page) |
| Races | RETURN 535,433 73x18; with a known empire also AUDIENCE 334,423 88x17 (A), DECLARE WAR 334,444 88x17 (D), REPORT 429,423 87x17 (R), IGNORE 429,444 87x17 (I) (switches) and the three modes of every empire (radio buttons) |
| Race report | RETURN 534,433 106x47; the four tabs at y 427, 16 high (radio buttons); arrows 410,65 and 410,395, 13x15 |
| Information | RETURN 535,434 91x30; the five pages at x 21, 164 wide, y 50, 77, 102, 128, 154 (radio buttons) |

## Boxes

| Box | Fields |
|---|---|
| Question | YES 235,302 52x22 (key Y) and NO 345,302 52x22 (key N), kind 7: **they never look pressed**. Escape does nothing, Enter only with the pointer on an answer (*verified* with the question before ships are scrapped) |
| Notice, warning box | one field over the whole screen with the key Escape: any click, Enter and Escape close it, letters do not (*verified*); CLOSE never looks pressed |
| Main menu | the six items at x 415, 153 wide; the item under the pointer is lit, held or not |
| New game | pictures 68x66 at (136, 291, 446; 124) and (136, 291; 264); the plates below them do the same: 101x21 at (120, 276, 432; 209) and (120, 276; 354); switches 395,264 144x32, 395,300 144x30, 395,335 144x31; CANCEL 115,391 95x22; ACCEPT 433,392 95x23. A held switch shows the value it gets, a held picture or plate nothing |
| Race, picture of the own race | 14 (13) buttons 123x45, two columns at x 351 and 477, 48 apart from y 90; lit under the pointer, dark while held |
| Custom race | CLEAR 76,448 68x21; ACCEPT 506,448 67x21; the name 248,15 151x15; the options as wide as their column, 10 high, without a held picture |
| Ruler name | ACCEPT 273,225 99x29, without a held picture; the name 211,179 103x27 |
| Ship design | the six sizes x 118 to 227, y 54 to 149 (radio buttons); picture arrows 17,82 and 94,82, 21x14; count buttons at x 19 and 55 from y 169, 13 apart, 11x9 (act at the press and repeat); the weapon rows x 77 to 556, the special rows x 17 to 623, 14 high; CANCEL 461,443, CLEAR 374,443, 68x23, BUILD 547,443 70x23 |
| Tax rate | ACCEPT 237,254 73x19; the six rates at y 198, 22 high (radio buttons) |
| Research | CANCEL 269,452 92x19; the headers, lines and fields: [`research-screen.md`](research-screen.md) |
| GAME menu | SAVE 184,68, LOAD 291,68, NEW 184,113, QUIT 291,113 (91x28), SETTINGS 184,332, RETURN 295,332 (91x27); let go beside the panel it closes, wherever the button went down (*verified*) |
| Turn summary | CLOSE 242,374 65x19; arrows 441,95 and 441,353, 11x15, the one without a page off; the rows x 92, 308 wide; the map around the window closes it |
| Offer of a leader after a turn | REJECT 211,333 92x27, HIRE 342,333 85x27 |
| Fleet panel | ALL 48x21 at the lower left of the grid, the wide buttons 195x32 (the box itself is a field behind them) |
| Command summary, value notices | one field over the whole screen |
| Score page, its message box, hall of fame (also from the main menu), messages of the council | one field over the whole screen: a press alone does nothing, letting go goes on (*verified* 2026-12-23, English). **Clips are different:** the press ends them |

## In the remake

`Screen::held_buttons()` names the buttons of a screen with their pressed pictures; `ScreenStack` holds a click on one of them back until the mouse
button is let go and draws the picture on top. Both modes use it, on wide canvases too (`make_wide_part` widens the pictures of the map's bar like the bar).
Rows and lines without a picture are held too (colonies list, leader panels, star box, information screen, summary box, and the lists
of the remake's own screens, as are YES and NO, the council, the score page and the hall of fame), so they count on release; the
fleet panel's ship cells, the fleets grid and the job cells follow the button themselves. A press beside every button that is let
go on one clicks it. **The Remake differs from the original** in two points, Classic does not: a drag of a screen's own (a scroll bar,
colonists in hand, the panned map) does not click the button it ends on, and a click within half a second after a screen closed
does not reach TURN (`Screen::drag_from`, `Screen::ends_turn_at`). In Classic the keys follow the original too (`Screen::original_key_use`,
`ScreenStack::set_original_keys`): Enter clicks at the pointer and a question knows only its letters; in Remake Enter means YES and Escape NO, and any key
closes a notice. The captures are compared by the test of the windows after a turn (`hold=x,y`).
