# Pictures at an even pace (#2408)

A monitor with a variable refresh rate (G-SYNC, FreeSync) shows a picture when the program hands one over. When the time between two of them
jumps, its rate jumps too, and many screens, OLED most of all, change their brightness a little with it: the whole picture flickers faintly.
Confirmed on such a monitor on 2026-12-29: without the variable rate the flicker was gone. The program solves it by itself,
in both modes: it asks nobody to change a setting and changes none of the computer's.

Animations, films and fades keep their pictures and their pace: the game's clock works as before. What a player can see besides the even pace:

- a fade of a scene in the player's own picture shows all its steps; the graphics card dims it, and a colour can differ by 1 of 255 from the picture the program would have dimmed itself;
- after another size of the window the last picture is stretched for a moment;
- the Remake has no black picture any more where a turn has nothing to show between two windows (#2472).

## Two threads

| Thread | Does | Code |
|---|---|---|
| the window's (the main thread) | events of the system, everything that talks to the window, drawing: shows the last finished picture with **every turn of the monitor**, also when nothing has changed | `platform::Window::run_beside`, `show_next` |
| the game's | the whole round of the program as before: input, ticks, screens, the finished picture | the round in `app.cpp` |

They meet in three places only (`platform/side_loop.hpp`):

- **A call.** What only the window's thread may do (events, clipboard, full screen, file dialogs) the game asks for and waits. `Window` does that by itself, so the rest of the program notices nothing.
- **The picture.** There is one place for it. It belongs to the game while it is empty and to the window while it is full; so no picture is ever half old and half new.
  The game waits for an empty place, so it never runs faster than the monitor.
- **The end of the Windows session**, which the system tells the window: the game's thread saves, at its next wait for events or for the picture. After half a second any call of
  the game will do, also one the window's thread is just serving, for else both could wait for ever. A game that does not come by within 8 seconds is not waited for any longer; it still
  saves when it does.

Focus, Shift and the like are noted by the window's thread in every round and read without a call; the window's size the game takes over with its events, so a whole
round works with one size. The sound starts and stops on the game's thread, and never while the window's thread takes the events in (`sound_share.hpp`).

SDL's header allows `SDL_InitSubSystem` on the main thread only. For the sound alone that is harmless in the version used, 3.4.22 (its source read on 2026-12-30): the
video part and the events were started on the main thread before, so which thread counts as the main one stays, and of the events only a counter changes that nobody else touches
meanwhile. On Windows the sound part (WASAPI) does its work with the system on a thread of its own, on Linux the message bus is opened only once. What is not protected is what the
event pump reads of the sound part, and that is what the lock above is for. With another version of SDL this has to be looked at again. An error of the graphics card ends the
showing and comes out of the game's next picture, as if it had drawn itself; the last whole game is saved as before.

Runs without a window (`--headless`) have one thread and one picture for every tick, as before. So has the import screen of the first start.

## The pace

`platform/even_pace.hpp`. A new picture goes out at once, and the monitor makes it wait for its turn. When none has come shortly before the turn, the last one is
shown again: 3 ms before it. Measured on 2026-12-30 at 5120x2160 while the game painted for 50 ms: from then until everything is drawn it takes 1.0 ms in the middle and 3.0 at most, for the
system wakes a thread up to about 2 ms late. With half a millisecond three of four came too late, with 3 ms none of 1200. A round of the game of 14 to 16 ms at 60 Hz still has its new picture
for each turn (59 to 60 a second, as with one thread). Where nothing makes the program wait (`vsync = false`, or a system that does not do it, as for a covered window) the clock keeps the same pace; in front again the monitor is asked anew.

- **A still screen has the same pace as a moving one.** A change of the pace is what is seen. Showing the same picture again costs one textured rectangle; the game itself draws only after a tick or an input.
- **A graphics card that cannot keep up** (a fifth of 240 pictures late) gets every second or third turn: slower, but even, and never below 48 pictures a second. That is chosen once and
  stays until the window has another size or the look of an old monitor changes. The time while the player moves or drags the window does not count, for there Windows gives the pace.
- A window nobody sees gets no picture.
- The window's thread has a higher priority than the rest: it needs little, and a busy computer must not hold it up.

## What goes to the graphics card

The picture of a film or of a scene in the player's own picture has the window's own pixels, 44 MB at 5120x2160. `platform/changed_parts.hpp` finds what differs from the last one, and only
that is sent, at most 6 MB between two pictures, and a megabyte for each millisecond where the monitor's turn is longer (16 MB at 60 Hz). It goes to the one of two textures that is not shown; when it is whole they change places. A fade
sends nothing at all, also not to the other texture: the graphics card shows less of the picture's light, so every step is seen in any window. The first picture that
moves after it is then sent whole.

## No dark picture in between

- **Another size of the window:** until the game has laid out its picture for it, the last one is stretched over the whole window. While the player drags the edge, Windows keeps the program
  inside its own loop; the window then draws from there (`SDL_EVENT_WINDOW_EXPOSED`).
- **A graphics driver that was reset or lost:** the window's thread hears of it at once and takes the last picture again from its place, also during a long turn.
- **A turn between two windows** has nothing to show for a moment (`ui::Screen::shows_nothing`): the picture before stays. Classic is black there, and so are several people at one computer.

## Measuring it

`openmoo2 --headless --real-time --log platform=debug ...` runs with the real clock and the graphics card, in a window that is never shown; the log says for each screen how long
the times between two pictures were, how many missed a turn, and what the longest one was made of. `--refresh N` makes it a monitor with N pictures a second. A normal run logs the same
lines at the level `debug`.

## Single dark or light pictures

`tests/flash_check.hpp` looks at a row of pictures for places that go light and dark more than three times a second (counted as in WCAG 2.3.1, over a quarter of a view), and for a whole picture that is
lighter or darker for a tenth of a second or less than before and after. `tests/app/flash_data_test.cpp` first finds made-up flashes, then runs the menu, the map, an audience, a turn, a battle, the news and the invaders.
`tests/app/beside_run_test.cpp` runs the whole program beside its window, without a screen, and looks at every picture of the window: a turn that takes long, two other sizes, a council in the
player's own picture.

The program hands every picture it draws to a test, with the screen on top (`Options::test_picture`). `flash_data_test.cpp` checks that way that the box of a run of turns stays from the first
turn to the last (#2449). How often an effect of the original flashes is only told there, never judged: its pictures and its pace are the original's in both modes, at every speed of the animations.
The exception is the switch "Epilepsy friendly" of the Remake ([`accessibility.md`](accessibility.md), #2498): with it the test judges the places that were over the limit, and more strictly (#2641).
`tests/app/flash_measure_test.cpp` is for measuring any run of the program by hand.
