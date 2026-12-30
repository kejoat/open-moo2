# The help boxes: a right click on a part of a screen

Status 2026-12-19 (issue #258). Which parts of the 1.31 original's screens have a help text, and the box that shows it. Sources:
the English 1.31 program (*static* = read from the code) and headless DOSBox Staging captures (*verified* = seen in the running
game). No texts here: they come from the player's `HELP.LBX` at run time (record layout:
[`formats/lbx-text.md`](formats/lbx-text.md) "Help records").

## The active list (*static*; the hits *verified* on the screens under "Verification")

A help list is an array of five `s16`: record number, x1, y1, x2, y2 (both corners belong to the area). One list is active
at a time: 0x1196b8 (table = EAX, count = EDX) sets it, 0x1196f7 clears it, pointer 0x1a8838, count 0x17c4da, switch 0x17c4d8;
0x6fcab / 0x6fcce save and restore it around a box over a screen.

- The mouse input (0x11cef5) asks 0x119732 when the **right** button goes down, **before anything else** the screen does with a right
  click. The areas are tried in order, the first one with the point wins, a record of -1 is passed over. A hit opens the box and the
  screen never sees the click; without a hit the screen's own right click runs (leaving, deselecting, a ship's data sheet ...).
- Many lists end with an area for the whole screen, so the special parts have to come first.
- The box waits for a click of the left or right button, which counts when it is let go (the right one *verified* 2026-12-29, #2437; the press that opened the box closes nothing), Enter, Escape or F1 to F10; letters do nothing ([`input-fields.md`](input-fields.md)). While it is open the list is off.
- **A message over a screen has no help either** (#1326): the red-lit warning box (start 0x77961) and the notice box (0xa62e0) set the switch to 0
  while they are open and put it back at the end. *Verified* for the warning of a custom race (English 1.31, headless, 2026-12-26): a right click at (300, 210)
  closed the box and opened nothing, the next one there opened the help of the place; the other messages are *static* (the same two routines).
- **The second window of REFIT** has no list: it answers a right click itself (0xC1E74) with a title and a text of the program (E strings), one pair for a
  design (0x325, 0x324 with the names of ship and design), the line below the designs (0x326, 0x327), CANCEL (0x32A, 0x32B) and the rest (0x328, 0x329).
  *Verified* 2026-12-28 (1.31 English, headless, six places); the box is the one with a title ([`colonies-list.md`](colonies-list.md)). Remake: `RefitDesignScreen::explain`.
- **No help** (list cleared): council, score, hall of fame, landing, films, the invaders' room, events, the answers of an audience.

## The box (*verified*, pixel equal)

The notice box of `TEXTBOX.LBX` ([`build-screen.md`](build-screen.md) "The notice box") without a count-down or an opening animation.
0xa59a1 draws it, 0xa6166 its frame.

- **Pages:** a record's next field (+99: 0 = end, -1 = the following record, else its number) chains up to nine records; all stand
  one below the other in the same box.
- **Layout** from the box's corner: the first title at y 11; titles in font 4, texts in font 2, both at x 20, 339 wide. After a title come 4 rows,
  the first text starts at y 42 at the earliest; after a text come 8 rows. The height of a text block is
  `lines x (font height + spacing) - spacing + 1`. Total height = (end of the last block - 42) + 85.
- **Higher than the screen:** nothing shortens the box. In the French data two are (records 310 and 660): over a screen (660) the heading and the CLOSE button are cut (*verified* 2026-12-30, 1.31 French, headless,
  the box of the freighters), over the map the box starts at y 5 and loses its lower end (*static*). Classic does the same. **Remake only (#2481):** such a box gets fewer empty rows after its texts and titles, and only if
  that is not enough the smaller font, until it is whole; all other boxes stay as they are.
- **Tables:** a text can set the column of the words that follow (code 7, `X`, number, full stop); such a text is printed line by line,
  13 rows per line, and never wrapped. A line of such a text that uses no column (a sentence above or below the table) is
  one line as well and may run out of the box (*verified* 2026-12-20, ship design screen, hull sizes, English and German).
  **Remake only (#312):** a line without any column code is wrapped to the 339 pixels of the box as a paragraph (the box
  grows by the extra rows); lines that use a column stay as they are. Classic keeps the original's single line.
- **Picture:** a record may name a picture (archive +80, entry +94, frame +96). Only its visible part counts: its right edge stands at x 354,
  its top at the title's row, the title wraps 6 pixels before it, and the row is as high as the higher of the two. It is drawn in
  the screen's palette, not remapped.
  **Remake only (#2456):** the five boxes of the new game screen whose picture is the switch or button just clicked (`NEWGAME.LBX` entries 23 to 27)
  stand without it, so the title has all 339 pixels and one line. Classic shows the picture as the original does.
- **Place:** x 130, centred in the 480 rows. On the galaxy map (screen number 0) x 84 and centred in 400 rows from y 21, at least y 5.
- **Colours:** the ramp at 0xA0 + 3 x group of the box's palette, looked up in the screen's palette; group 2 = colony screen, colonies
  list, build queue, landing; 3 = information; 1 = main menu; 0 = the rest.
- **Fill:** rows `(y - top - 5) mod 3` = 0, 1, 2 use the box's own colours 2, 3 and 4 through the same look-up (true for every notice box).

The boxes over the map that *grow* when they open (switch 3 of the settings page) are the star system box and the fleet box, not the
help boxes ([`game-menu.md`](game-menu.md)).

## The fixed tables

Table = address of the records, setter = routine that makes it the active list. Areas: `record x1,y1-x2,y2` in the order
of the list. The remake has them in `src/ui/src/help_areas.cpp`.

**main menu** (table 0x179e66, setter 0x6fac0; the six buttons)

645 415,172-567,193; 646 415,195-567,215; 647 415,217-567,238; 648 415,240-567,260; 649 415,262-567,283;
650 415,285-567,306.

**new game options** (table 0x17b48e, setter 0xcdb72; the first record becomes 550 - technology level (548 to 550))

551 249,227-375,371; 544 409,83-524,225; 546 99,84-212,226; 547 249,85-376,225; 552 99,228-212,371;
553 380,293-524,326; 554 380,258-524,291; 555 380,328-524,362; 557 99,383-196,409; 556 417,385-513,410;
545 0,0-639,479.

**multi player setup** (table 0x179ea2, setter 0x6fad5; not in the remake)

651 135,161-294,189; 652 135,192-294,221; 653 135,225-294,253; 654 135,255-294,286; 655 253,358-385,384;
705 189,292-439,318; 656 345,161-504,189; 657 345,192-504,221; 658 345,225-504,253; 659 345,256-504,286.

**galaxy map** (table 0x179768, setter 0x6f280; stays active under the star system box and the fleet box)

284 542,24-616,41; 285 237,0-320,20; 286 541,45-617,119; 288 541,121-617,193; 290 541,195-617,268;
291 541,270-617,342; 292 541,344-617,418; 293 13,428-79,473; 294 91,428-155,473; 295 166,428-231,473;
300 236,425-307,479; 297 311,428-381,475; 298 385,428-454,475; 299 461,428-527,475; 296 542,426-618,479; 0 0,0-0,0;
0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0.

**name box** of a star and of a new game's ruler (table 0x179f88, setter 0x6fb5e; the ruler's *verified* 2026-12-24)

675 0,0-639,479.

**scrap freighters box** (table 0x1799f2, setter 0x6f83b)

660 0,0-639,479.

**game menu: load** (table 0x1799fc, setter 0x6f850; also the load list of the main menu)

415 145,0-639,26; 415 0,0-143,479; 415 145,403-420,479; 415 422,28-639,479; 424 163,43-401,357; 426 178,360-254,389;
425 310,359-385,388.

**game menu: main page** (table 0x17997a, setter 0x6f826)

415 145,0-639,26; 415 0,0-143,479; 415 145,403-420,479; 415 422,28-639,479; 416 181,69-276,97; 417 290,69-382,97;
418 182,112-275,143; 419 289,113-382,144; 420 196,188-370,236; 421 196,238-369,290; 422 181,332-276,363;
423 293,332-385,362.

**game menu: save** (table 0x179a42, setter 0x6f865)

415 145,0-639,26; 415 0,0-143,479; 415 145,403-420,479; 415 422,28-639,479; 427 155,37-402,357; 428 178,360-252,387;
425 310,359-386,388.

**game menu: settings** (table 0x179a88, setter 0x6f87a; one per switch, then the button)

415 145,0-639,26; 415 0,0-143,479; 415 145,403-420,479; 415 422,28-639,479; 429 169,67-398,80; 430 169,84-397,96;
431 170,100-396,114; 432 170,117-396,131; 433 170,134-396,148; 434 170,151-396,165; 435 170,168-396,182;
436 170,185-396,199; 437 170,202-395,216; 438 170,219-395,233; 439 170,236-395,250; 440 170,253-395,267;
441 170,270-395,284; 442 236,358-319,387.

**planets list** (table 0x179862, setter 0x6f52d)

337 17,37-415,469; 343 441,15-623,164; 345 423,14-434,469; 348 442,202-498,223; 349 502,202-564,223;
350 568,202-623,223; 351 442,267-623,287; 352 442,291-623,310; 353 442,314-623,333; 354 442,337-623,356;
355 442,360-623,378; 356 468,390-605,406; 357 468,418-605,436; 358 452,440-611,464; 338 16,12-414,32.

**ship design** (table 0x1798f8, setter 0x6f544; the two lists (383, 385) start below their lines: y1 + 15 + 14 x lines when there are any)

375 17,15-227,44; 376 231,53-427,150; 377 432,53-623,149; 378 118,55-226,149; 379 16,55-114,118; 382 18,120-111,147;
383 17,154-622,282; 385 16,304-623,429; 387 371,440-443,466; 388 459,440-531,466; 389 545,440-617,466;
390 18,441-140,466; 391 157,441-357,464.

**fleets** (table 0x179b3c, setter 0x6f88f; an area with record 360 for every empty place of the ship grid is added at run time)

361 605,59-619,349; 363 66,248-267,268; 364 19,249-50,267; 365 283,249-313,267; 366 13,280-319,465;
368 348,380-421,407; 369 441,380-529,407; 370 549,380-621,407; 371 342,430-414,456; 372 425,435-485,453;
373 487,435-546,453; 374 456,430-628,456; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0;
0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0;
0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0.

**leaders, colony page** (table 0x179c7c, setter 0x6f95f; skill lines are added at run time)

313 9,11-148,31; 314 150,11-295,31; 315 305,16-624,196; 316 91,34-299,140; 316 91,143-299,250; 316 91,252-299,359;
316 91,361-300,472; 318 364,203-566,226; 319 327,204-362,225; 320 569,204-602,225; 321 306,234-623,403;
322 363,410-567,434; 323 306,440-378,465; 324 388,440-460,465; 325 469,440-541,465; 326 554,441-623,464.

**leaders, ship page** (table 0x179d1c, setter 0x6f9bd; skill lines and empty ship places (333) are added at run time)

313 9,11-148,31; 314 150,11-295,31; 328 91,34-299,140; 328 91,143-299,250; 328 91,252-299,359; 328 91,361-300,472;
329 364,203-566,226; 330 327,204-362,225; 331 569,204-602,225; 332 306,234-623,403; 322 363,410-567,434;
323 306,440-378,465; 324 388,440-460,465; 325 469,440-541,465; 334 613,21-623,41; 335 613,45-624,167;
336 613,170-623,190; 326 554,441-623,464; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0;
0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0; 0 0,0-0,0.

**colony screen** (table 0x17b1f0, setter 0xcdb01)

484 1,1-120,14; 485 122,1-506,15; 486 508,1-638,15; 487 7,24-115,151; 488 526,27-632,112; 489 124,29-304,57;
490 307,29-512,56; 492 125,59-305,88; 493 125,88-305,118; 494 125,118-305,148; 495 307,59-512,148; 496 1,443-176,478;
497 520,124-578,143; 498 591,124-625,143; 499 552,425-638,448; 500 551,455-638,478; 483 0,0-639,50.

**colonies list** (table 0x17b29a, setter 0xcdb18; in Remake mode the name of a colony keeps its right click: the planet summary)

514 619,15-627,34; 515 8,1-95,343; 516 97,1-235,343; 517 237,1-375,343; 518 377,1-514,343; 519 516,1-594,343;
520 596,1-616,343; 521 620,39-627,312; 522 620,317-629,337; 523 9,349-91,439; 524 101,349-371,439;
525 381,349-510,439; 526 520,349-631,439; 500 537,447-612,469; 527 92,450-138,466; 528 140,450-217,466;
529 219,450-260,466; 530 262,450-324,466; 531 326,450-392,466; 532 394,450-479,466; 533 481,450-512,466;
513 1,1-638,478.

**refit list** (table 0x17b376, setter 0xcdb2a)

514 468,46-478,66; 535 159,47-460,230; 521 467,68-479,404; 536 159,239-459,424; 522 468,406-478,424;
537 272,436-363,465; 534 1,1-638,478.

**build queue** (table 0x17b3bc, setter 0xcdb3c)

501 13,9-184,469; 502 203,9-285,103; 503 302,10-462,103; 504 482,10-626,308; 505 204,114-461,302;
506 207,332-458,465; 507 490,342-623,363; 508 492,379-552,397; 509 561,379-621,397; 510 503,411-615,431;
537 493,447-554,465; 511 560,447-623,465; 512 1,1-638,478.

**transport and troop box** (table 0x17b43e, setter 0xcdb4e)

514 449,53-460,72; 522 448,244-460,263; 537 353,286-454,309; 521 446,75-458,242; 515 15,55-144,266;
538 148,54-441,266; 539 1,1-471,323.

**occupation policy box** (table 0x17b484, setter 0xcdb60)

543 0,0-639,479.

**attacked box** (table 0x17b4fc, setter 0xcdbc4)

558 0,0-639,479.

**question of a new colony** (table 0x17b506, setter 0xcdbd9)

559 0,0-639,479.

**tax rate box** (table 0x17b510, setter 0xcdbee)

560 0,0-639,479.

**new star box** (table 0x17b51a, setter 0xcdc03; not in the remake)

561 0,0-639,479.

**planet choice** (table 0x17b52e, setter 0xcdc18)

563 0,0-639,479.

**leader level box** (table 0x17b538, setter 0xcdc2d; not in the remake)

564 0,0-639,479.

**ground combat** (table 0x17a953, setter 0xb9369)

541 1,40-260,185; 542 378,40-639,185; 540 0,0-639,479.

**information: frame** (table 0x17b6a0, setter 0x103990; appended to the page lists)

242 0,40-205,197; 243 0,198-205,479; 0 0,0-0,0; 0 0,0-0,0.

**turn summary** (table 0x17b6f0, setter 0x1039d7)

247 0,0-639,479.

**research choice** (table 0x17b718, setter 0x103a2d; the advisor dialog)

254 0,0-163,479; 254 163,0-639,25; 254 163,449-639,479.

**research change** (table 0x17b736, setter 0x103a3f)

255 0,0-80,479; 255 557,0-639,479; 255 80,0-557,25.

**races** (table 0x17b7a4, setter 0x103aa2)

259 320,360-639,422; 260 429,444-515,460; 261 429,423-515,439; 262 334,423-421,439; 572 334,444-421,460;
258 0,0-319,479; 258 320,0-639,479; 0 0,0-0,0.

**race report** (table 0x17b7f4, setter 0x103ab7)

263 0,0-639,479.

## Lists made at run time (*static*)

| Screen | Setter | Areas |
|---|---|---|
| race choice | 0x5c25b | race k (0 to 13): record 630 + k, 123 x 45 at (351 or 477, 90 + 48 x (k mod 7)), the second column from k = 7; then 644 for the whole screen. The custom race's picture choice has the same screen |
| custom race | 0x59fa1 | the nine blocks 443 to 451, the abilities 452 + k at (422, 72 + 16 k) to (594, 81 + 16 k), k 0 to 21, then the buttons 478 to 481 and the governments 474 to 477 |
| banner choice | 0x5cfff | 676, whole screen |
| ship design, weapon box | 0x6f5c1 (areas), 0x697c6 (the rest) | box x 2, t = top of its lower picture: the four lists 392 103,t+10 to 199,t+34; 393 205 to 321; 394 328 to 424; 395 431 to 529; CANCEL 396 540,t+82 to 613,t+105; ACCEPT 397 540,t+130 to 612,t+153; arcs 398 or racks 399 26,t+69 to 212,t+170. The row without a weapon 690, beside the box 688 |
| ship design, special systems box | 0x68bee, 0x68c65 | CANCEL 687, the row without a system 691, beside the box 689, the box itself nothing |
| ship design, shield box and computer box | 0x6558c | CANCEL 683 / 686, the row without one 692 / 693, the box 681 / 684, beside it 682 / 685 |
| fleets | 0x6f88f | empty places of the ship grid: 360, 65 x 63 at (342 + 64 (i mod 4), 52 + 64 (i / 4)); no ship at all: 360 344,53-591,353 |
| leaders, ship page | 0x6f9bd | empty places of the ship grid: 333, 64 x 63 at (301 + 63 (i mod 5), 16 + 62 (i / 5)) |
| race statistics | 0x1088a0 | the lines of every race card: from (card x, card y + 22), 176 x 10, 13 apart; government g: 474 + g / 2; the next fourteen traits 442 + k; home world 457 (rich) or 458 (poor); later traits 443 + k |
| information pages | 0x1039a5 to 0x103a1b | one record per page: 250 history, 249 technology, 248 races, 247 turn summary, 244 reference (245 a category, 246 a "how to" list), right of x 205 |
| audience menus | 0x1fc13 | a row per entry: x 10 to 255, 21 rows apart, as high as font 4; then 694 for the whole screen. Main 567 to 574, restricted 578, 572, 573, 574, treaties 576 to 580, breaking 582 to 586, demands 588 to 596, gifts 598 to 602; the line back 613 |
| audience questions | 0x1fd06 | whole screen: war 614, surrender 612, system demanded 609, system given 616, money 615, else 694 |
| battle | 0x4602a | the panel's buttons 617, 623 to 628, the ship 618, the target, the map 620 (621 while a missile warning stops the battle); the ship's weapon and special lines: the help record of the weapon's or special's technology, 11 rows apart from y 379 |

The three replacement boxes do not use the list for everything: their loop takes the field under the pointer and opens the record.

Not built in the remake yet: the skill lines of the leaders (a composed text) and the rows of the components in the design boxes (the text box of
the technology; the research box has it already).

## Player view

Right-click anything that puzzles you: most buttons, lists and readouts of every screen explain themselves. A click, Enter, Escape or F1 to F10
close the box; a letter does nothing. Because the help comes first, a right click only means "back" or "deselect" where no help area lies.

## Verification

`tests/app/help_box_data_test.cpp` drives the real screens with the player's data to the box and compares every pixel of it with a DOSBox
capture (local case files, `OPENMOO2_HELP_CASES`); `tests/ui/help_areas_test.cpp` checks that every area lies on its screen, that the map's
areas follow canvases of 640 to 1280 pixels, and (with the player's data) that every record exists, has a title and a text, and
that its box fits. Equal on 2026-12-19: 93 English and 61 German boxes of 23 screens and boxes. Left out of the comparison: the outermost
transparent pixels of the frame where something moves behind it. Not seen in the running game: ground combat, refit list, battle (race report: a right click on the list and one on RETURN open the same general box, 2026-12-24).
