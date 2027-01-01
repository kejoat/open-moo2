# F12: a picture of the window with the mouse pointer (#2819)

Remake only; Classic knows no such key. The wish is the owner's (2026-12-31): the programs of the system that take pictures of the screen leave out the
mouse pointer, and in the Remake the system draws every kind of pointer ([`mouse-pointers.md`](mouse-pointers.md) "Who draws it"). The key, the
folder and the message below are filled in by us.

- **F12**, in every window of the game, in films and while a text is typed. No screen of the original or of the Remake uses it, own keys end at F9
  ([`key-bindings.md`](key-bindings.md)), and Print Screen belongs to the system. With Shift, Ctrl or Alt it does the same.
- **It does nothing else:** no window closes, no film ends, no run of turns stops (`deliver_key` in `app.cpp`, before all others). While a turn is
  worked out it is dropped as every key is. The import screen of the first start does not have it.
- **What is in it:** the finished picture of the window in its own pixels, with the star field, the black bars and the look of an old monitor
  (`Window::grab_next_frame`), and over it the pointer in the picture, size and place that the system shows: the drawn sets and the original's
  pictures (`PointerLook::seen`) and our plain arrow. No pointer when the mouse is outside the window, over a film with a set, or has not moved yet.
- **The colours** are the bytes that go to the screen. Settings of the monitor and of Windows (night light, HDR) come after that and are not in it.
- **Where:** `OpenMOO2 YEAR-MONTH-DAY HOUR-MINUTE-SECOND.png` in the folder `OpenMOO2` of the player's pictures (`SDL_GetUserFolder`). Where that does
  not work (Windows can lock the folder for programs it does not know), and in runs with `--save-dir` or without a visible window: `screenshots` beside
  the folder of the saves. A file is never overwritten.
- **A message** at the upper edge names the file and the folder, or says that it could not be saved; the log has the reason. A second picture taken
  while it stands shows it. A film covers it, so there it waits until the film is over (#2856).
  A path too long for a line is broken after a folder, else between two letters; of a very long one the middle is left out (#2923, every message and hint of the Remake).
- **The game goes on** meanwhile: a thread of its own writes the file (`app::WindowPictures`). A picture taken right before the program ends still gets
  its file. The files are small (`formats::PngPacking::small`), for a stored picture at 5120x2160 would have 33 MB.

Tests: `window_picture_test` (the file against the screen for every kind of pointer, Classic, folders, faults, films), `png_small_test`.
