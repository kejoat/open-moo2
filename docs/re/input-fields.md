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

Fields at 5000,5000 are out of reach of the mouse and only listen to their key.

## How a click works

Routine 0x1171AB (*static*, the pictures *verified*):

- while the left button is held, the field **under the pointer** is drawn pressed; off it, it is drawn released again, and another field under
  the pointer is pressed instead;
- the click counts **on release**, for the field under the pointer then, wherever the button went down. Beside every field nothing happens;
- a held switch shows the value it would get; a held radio button is drawn chosen and the chosen one of its group released; released beside
  the group, everything is as before;
- a key draws its button pressed for one pass and acts;
- Enter is a click at the pointer;
- the right button works in the same way and opens the help of the field where the screen has no use for it.

## Fields of the main screens

Rectangles as x, y, width x height.

| Screen | Fields |
|---|---|
| Map | GAME 249,5 59x17; TURN 544,441 65x26 (key T); zoom + 244,428 55x16, zoom - 244,455 55x19; COLONIES 17,434 63x38; PLANETS 91,434 64x38; FLEETS 167,434 64x38; LEADERS 312,435 68x37; RACES 386,435 68x37; INFO 462,435 65x37 (keys: their first letters); the five value boxes at x 545; the map 22,22 506x400 |
| Colonies list | RETURN 531,445 85x26; arrows 619,15 10x20 and 619,316 11x22 (keys + and -); sort buttons at y 446, 24 high, x 89, 140, 219, 262, 326, 393, 480 (keys N P F I S R B); bar 621,40 6x272 |
| Colony | RETURN 556,459 73x20; LEADERS 556,427 73x20; CHANGE 519,123 62x22; BUY 590,123 39x23 (without a picture while the item cannot be bought) |
| Planets list | RETURN 454,440 156x25; sort buttons at y 200, 24 high, x 441, 501, 567; five switches at x 441, 183 wide (keys 1 to 5); arrows 422,16 11x19 and 421,448 12x19 |
| Fleets | ALL 348,380 74x28; RETURN 556,430 73x27; previous 19,249 32x19 and next 283,249 31x19 (keys , and .); RELOCATE 441,380 90x29; SUPPORT 425,435 61x19 and COMBAT 487,435 60x19 (switches) |
| Leaders | the tabs 9,11 151x24 and 156,11 141x24; RETURN 538,441 80x27; previous 327,205 and next 568,205, 35x21; arrows 613,22 10x19 and 613,170 11x21 (ship page) |
| Races | RETURN 535,433 73x18 |
| Information | RETURN 535,434 91x30; the five pages at x 21, 164 wide, y 50, 77, 102, 128, 154 (radio buttons) |

## In the remake

`Screen::held_buttons()` names the buttons of a screen with their pressed pictures; `ScreenStack` holds a click on one of them back until the mouse
button is let go and draws the picture on top. Both modes use it, on wide canvases too (`make_wide_part` widens the pictures of the map's bar like the bar).
Fields without a picture still act on the press. The captures are compared by the test of the windows after a turn (`hold=x,y`).
