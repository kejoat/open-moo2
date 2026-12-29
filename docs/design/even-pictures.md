# Pictures at an even pace, and no flashes (#2408)

A monitor with a variable refresh rate (G-SYNC, FreeSync) shows a picture when the program hands one over. When the time between two of them
jumps, its rate jumps too, and many screens, OLED most of all, change their brightness a little with it: the whole picture flickers faintly.
Confirmed on such a monitor on 2026-12-29: without the variable rate the flicker was gone. For people with photosensitive epilepsy that is
more than a nuisance. The program solves it by itself, in both modes: it asks nobody to change a setting and changes none of the computer's.
What is seen, how fast it moves and what the rules do stay as they were.

## Two threads

| Thread | Does | Code |
|---|---|---|
| the window's (the main thread) | events of the system, everything that talks to the window, drawing: shows the last finished picture with **every turn of the monitor**, also when nothing has changed | `platform::Window::run_beside`, `show_next` |
| the game's | the whole round of the program as before: input, ticks, screens, the finished picture | the round in `app.cpp` |

They meet in three places only (`platform/side_loop.hpp`):

- **A call.** What only the window's thread may do (events, clipboard, full screen, file dialogs) the game asks for and waits. `Window` does that by itself, so the rest of the program notices nothing.
- **The picture.** There is one place for it. It belongs to the game while it is empty and to the window while it is full; so no picture is ever half old and half new.
  The game waits for an empty place, so it never runs faster than the monitor.
- **The end of the Windows session**, which the system tells the window: the game's thread saves, at its next wait for events or for the picture.

Size, focus, Shift and the like are noted by the window's thread in every round and read without a call. An error of the graphics card ends the
showing and comes out of the game's next picture, as if it had drawn itself; the last whole game is saved as before.

Runs without a window (`--headless`) have one thread and one picture for every tick, as before. So has the import screen of the first start.

## The pace

`platform/even_pace.hpp`. A new picture goes out at once, and the monitor makes it wait for its turn. When none has come shortly before the turn, the last one is
shown again. Where nothing makes the program wait (`vsync = false`, or a system that does not do it, as for a covered window) the clock keeps the same pace; in front again the monitor is asked anew.

- **A still screen has the same pace as a moving one.** A change of the pace is what is seen. Showing the same picture again costs one textured rectangle; the game itself draws only after a tick or an input.
- **A graphics card that cannot keep up** (a fifth of 240 pictures late) gets every second or third turn: slower, but even, and never below 48 pictures a second. That is chosen once and
  stays until the window has another size or the look of an old monitor changes.
- A window nobody sees gets no picture.
- The window's thread has a higher priority than the rest: it needs little, and a busy computer must not hold it up.

## What goes to the graphics card

The picture of a film or of a scene in the player's own picture has the window's own pixels, 44 MB at 5120x2160. `platform/changed_parts.hpp` finds what differs from the last one, and only
that is sent, at most 6 MB between two pictures. It goes to the one of two textures that is not shown; when it is whole they change places.

## Measuring it

`openmoo2 --headless --real-time --log platform=debug ...` runs with the real clock and the graphics card, in a window that is never shown; the log says for each screen how long
the times between two pictures were, how many missed a turn, and what the longest one was made of. A normal run logs the same lines at the level `debug`.

## Flashes

`tests/flash_check.hpp` looks at a row of pictures after the guideline WCAG 2.3.1 (more than three flashes a second over a quarter of a view), and more strictly for a single picture that is
lighter or darker than both its neighbours. `tests/app/flash_data_test.cpp` first finds made-up flashes, then runs the menu, the map, an audience, a turn, a battle, the news and the invaders.
