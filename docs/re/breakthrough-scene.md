# The scene of a finished research field (issue #257)

Status 2026-12-20, 1.31 English. Method: static reading (0x10D1FC, loop 0x10D31C) and headless captures; three pictures of the remake
are pixel equal (`tests/app/turn_windows_data_test.cpp`). It is check 4 of the windows after a turn
([`turn-reports.md`](turn-reports.md) section 1) and is followed by the advisor dialog ([`research-screen.md`](research-screen.md) section 8).

## What the player sees

The scientist of the own race stands at the left of a laboratory, a monitor hangs in the middle, a tube stands at the right. For every
application the empire now knows from the field, one after the other: its picture turns in the tube, name and description appear
on the monitor, and the line below says which field is finished. A click goes to the next application, the last one closes the
monitor and opens the choice of the next field. A field without a known application has no scene.

## Pictures

| What | Where from | Frames |
|---|---|---|
| room with the tube | `SCIENCE.LBX` | 13, endless |
| scientist | `SR_R<n>_SC.LBX` entry 0, n = player +0x25 as a hex digit | 35, endless |
| monitor | `SCIENCE.LBX` | 15: opens, then loops over 5 .. 14; played backwards at the end |
| application | one archive per application, with its own palette part | endless |

The 211 application pictures are at most 208 wide and 270 high. Five of them (1, 3, 44, 110, 122) also use the colours 252 and 253, which come from the room's palette (`SCIENCE.LBX` 0, colours 192 to 255); a window with another
palette has to take the two from there (*read* in the files, 2026-12-30, #2415).

The application's picture has 30 frames, a whole turn of 12 degrees each; frame 0 shows the front. Frames 0 to 8 are disturbed like a hologram, their
outline is intact; 9 to 29 are clear. 39 of 211, all buildings, hardly change from frame to frame. Measured on the files of 1.31 English (#2471, #2811).

**What the disturbance is** (*read* in the files of 1.31 English, 2027-01-02, #3051): the picture was drawn in full and then mixed with one dark colour (light about 7 to 10 of 63), by another share for each row or dot. So a light of 48
becomes 22, one of 12 stays about 12. In 3, 6 and 7 whole rows are mixed, in a rhythm of three: one keeps its light, one loses up to two thirds (in some pictures nearly all), one a part. In the others single dots are mixed at
random, up to about half; 2 has both. Every frame is stored complete (flag 0x04) and in full size, so the detail is there: along the rows the disturbed frames are as fine as the clear ones or finer (1.0 to 1.5 times, by the noise).
The clear frames have a faint rhythm of dark rows, too, mostly every third one: of the rows that are clearly darker in frame 29, 6 to 7 of 10 are so in frames 10, 15, 20, 27 and 28 as well, 3 in frame 9. Some are seams of the thing.

The applications come in the order of the field's table (4 per field, 0x17590E + 0x17 x field), only those with state 3.

## Technologies captured with a colony (#1196)

The routine 0x10D0DA (list, count, planet) shows the same room and loop (*verified* 2026-12-26, 1.31 English, after an invasion with two
technologies and after mind control: right after the ground battle or the button, one scene, a click for each, the caption, no draw from the random
stream, then the next window of the turn; which file each picture comes from and the music are *static*). It is called
at two places, both for a human who has taken a colony and only when he got something: 0xE8CA5 right after the ground battle's screen, 0xE8D3E right
after mind control, both before the relations change:

- **one** scene for all technologies of the list, a click goes on to the next one;
- `SR_R<n>_TR.LBX` stands in place of `_SC` (a finished field) and `_SP` (the theft of a spy);
- the caption is message 3 of `BILLTEXT.LBX`, code 0x8A = the planet's name;
- the background music starts anew afterwards.

## Timing (one pass = one screen clock tick)

- With T = number of passes since the start: scientist frame T mod 35, tube frame (T + 4) mod 13, monitor T - 1 and then its loop. The
  application's picture counts from its first own pass.
- A new application costs two passes without its picture. Then its text comes in by a dissolve: 100 to 0 in steps of 20, the dots
  scattered by 6 down to 1 pixels. The dots are drawn from the game's generator, but the routine (0x12EEE7) saves the generator's state
  first and puts it back: **the scene and the advisor dialog leave the random state as it was** (*verified* 2026-12-19, #269: every call of
  the generator recorded while both were open; three finished fields in two played games).
- A click goes on at the press, with the left or the right button (*verified* 2026-12-29, a field with one application, both held for 2 seconds: the scene closes within 0.4 s, #2406).
- While a mouse button is held at the moment an application is set up, extra passes run: they move the tube and the monitor on, are
  not shown and do not wait for the clock, so their number depends on the speed of the computer (*static*, loop at 0x10D891; the remake
  runs one such pass). A button still held from the click before (TURN, a menu) counts as a click and skips the first application
  (*verified*); the remake leaves that out: a press made before the scene opens does nothing there.
- With the **animations** switch off (settings block +0x06) the scientist, the monitor's opening and closing **and the application**
  stand still: every pass first sets the application back to its picture 18 (0x10DA98 -> 0x12D6B2), so always that one is drawn. The
  loops of the monitor (from picture 5 on) and of the tube go on, one picture per pass as with animations (*verified* 2026-12-20, #269:
  the application's frame counter read in the running original while the two others moved; five captures of two sessions, first and
  second application, equal the remake).
