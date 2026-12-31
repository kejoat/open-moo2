# The moments between a turn, its battles and its windows

Status 2026-12-25, read in the code for #1127. For everybody who adds a window, a question or a key: every state in which the program waits between the
click on TURN and the free map, and what a save, a key or the closed window does there. What a save of such a moment holds is explained in
[`battle-save.md`](battle-save.md), the ways to save in [`save-games.md`](save-games.md).

## How the moments follow each other

1. **TURN** (`set_turn_handler` in `app.cpp`): perhaps the question about forgotten orders, then `turn_button` or, with several people, `end_seat`.
2. **The turn runs** on a thread (`TurnWorker`, `turn_run.cpp`). A turn that asks nothing is over before the click has returned; else the screen
   `turn-battles` takes the map's place and shows one pause after the other.
3. **After the turn** (`next_map`): the next person, the end of the game, or a new map whose *start prompt* opens one window per tick (`turn_prompt`)
   until none is left.

The program takes no input while a turn is worked out. Keys and clicks of that time come **all together** with the next picture, when the new screen
may have had a tick already.

**The sign (Remake, #2121, #2506).** A turn that takes longer than half a second (`kBusySignAfter`) gets a quiet line of text, "Calculating the turn ...", and a waiting
pointer. Shorter turns look as ever. The line has no box: grey letters with a dark rim (`ui::lay_turn_line`), under GAME and centred on it (S200),
while a message is at the upper edge above ZOOM. In a picture without the map (a battle, a scene) it stands in the middle of the upper edge.
Where a pause of the turn shows nothing the picture with the line stays, and the waiting pointer comes again.

- **Nothing can be clicked meanwhile**, neither GAME nor anything else: the screens get no input until the turn is over or asks something. So no place keeps the hand.
- **The pointer:** where the game draws the original's pointer it becomes the original's clock ([`../re/mouse-pointer.md`](../re/mouse-pointer.md) "The clock"), one step further
  each time the sign comes (more than once in a turn with questions or battles). Its picture is laid before the turn's thread goes on (`Session::before_turn_runs`), because afterwards no screen may be asked. The system's pointer becomes the
  system's own waiting pointer (`Window::show_wait_pointer`), in the system's size, and is back with the next round of the main loop. The pointers of a race and the player's own pictures
  ([`mouse-pointers.md`](mouse-pointers.md)) show the waiting picture of their set, which goes on moving: the window plays its film by itself, so the system's pointer must not lie over it. Over a scene in the player's own picture the
  game's own pointer stays the hand, and so it does where the pointer set of a screen has no clock (palette 2) and after a
  battle that stood at another size than the map (a size of the picture chosen by the player).
- The screen thread waits for the turn as before, only in steps: every 50 ms `Session::while_turn_runs` (set by `run()`) lets the system hear of the
  program, so it is never called hanging. The calculation, its random numbers and its result know nothing of it.
- **No screen is asked meanwhile**, for the turn may be writing what it reads: the line is laid over a copy of the finished picture.
  So the picture stands still, as do the original's pointer with its clock and the light on a button; the system's pointer moves.
- No sign where the picture says it already (the box of a run of turns, the note between two turns), in a window nobody sees, and right after a film.
- Presses wait in the system's queue and fall under the rule below. When Windows signs out in the middle of a turn, saving waits for the turn's thread
  (`until_it_stands`): at a question the game is saved as with its window open. A turn that has ended meanwhile counts, and its windows open after loading. Only
  when it failed, ended the game or several people play, the save holds the game before it (`LastSave::take_for_closing`).
- A sign that cannot be drawn is left out with a line in the log: no error may leave the wait while the turn's thread writes.
- **Classic has none of it:** `TurnWorker` waits in one piece, as the original stands still.
- To see it: `--headless --test-slow-turn 900 --busy-shot sign.png` with a script that presses T (hidden test options). Every part of the turn takes so much longer: before and
  after each question or battle.

**One rule for all early presses (Remake, #1504): a press counts only for what the player can have seen.**

- What is pressed while the program works on a turn or loads a game (`Session::stood_still`) is dropped by the main loop: keys, clicks and the wheel, on
  every screen. Not the X of the window, and not where any press stops something (`Screen::stops_at_any_press`): the box of a run of turns, the note
  between two quiet turns.
- The **first window** after the click on TURN or after loading takes no press for a third of a second (`ScreenStack::rest_window`); a press meanwhile does
  not begin that time anew. A press on the map ends the rest, so windows the player opens or clicks through never rest for the mouse and quick clicking through the news loses
  nothing. Enter and Space have their own rest at every window ([`play-without-mouse.md`](play-without-mouse.md)); it lasts as long.
- **A double click answers no question it has opened** (#1862): where a click answers for good (a yes-no question, the lines of a talk, a monster's
  demand, a leader's offer, the target of an attack, the council's vote, the planet to settle; `Screen::binding_question`), the second and third click of
  one series count only when the question was already there at the first. Clicks dropped here or during the first window's rest are silent.
  News and reports are clicked through as fast as before.
  The same holds (#2272) for CHANGE of the warning before the rules of a running game change, for the buttons of a beaten colony once they have closed
  up, for a line of an audience's list where turning the page has put another entry (the same page line may be clicked on and on), for the second DELETE of the build lists and for "once more" of the campaign editor when nothing
  can be saved. In a battle by hand only RETREAT is kept from it ([`play-without-mouse.md`](play-without-mouse.md) "The battle").
  `tests/ui/binding_windows_test.cpp` tries every such window: each button with two and three clicks and with Enter and Space that go on (#2334). It reads
  the sources, so a new window with such a question fails it until it has its own line there.
- **Buttons that change by themselves rest, too** (#2479): when the last bomb falls on a beaten colony, INVADE comes to the place of HALT. As soon as the question of the
  top window changes in its own clock tick, keys and clicks do nothing for the same third of a second (`ScreenStack::tick_top`). So it is with every window that has a
  `binding_question`: also when the lines of a talk come up behind an entrance that ends by itself. What a click or key brings does not rest: the council's menus, the advisor behind a
  closed list, the options panel of a battle.
- **TURN itself** rests as long on the map of a new turn (`ScreenStack::rest_turn`): a double click ends one turn, whoever goes on pressing gets one
  turn per third of a second. Everything else on the map works at once.
- Classic has none of this: like the original it keeps the presses, and each does what it does in the picture that is there then
  ([`../re/input-fields.md`](../re/input-fields.md) "How a click works"). The main loop goes on with them after the first tick of the new map
  (`kept_events` in `app.cpp`), so a window of the turn opens first and gets them. Keys that wait because the mouse button is held are kept by the
  screen stack: one a tick, only for a window that has stood for a tick, and never for `turn-battles` or a box that still grows, which take no input (`Screen::only_works`,
  #2473). So they, too, go to the window the turn brings.

## The states

**F5** (Remake) saves in every state what closing the window saves there, into the file of the quick save (#1133); the exceptions stand in the column. F9 loads
on the map, its lists and boxes and in a battle only. "Before" = the save holds the game before the turn and the section `TURN`.

| State | Screen | The answer counts | F5 | Window closed: slot 10 holds | Escape |
|---|---|---|---|---|---|
| question about forgotten orders | `confirm-box` | at the click | yes | the game | no turn |
| a person is called to the computer | `hand-over`, `next-player` | - | yes | before, or the game with who was not told yet | - |
| whom to attack, with its notices and the question about a treaty | `battle-target`, `notice-box`, `confirm-box` | with the next tick of `turn-battles` | yes | before, the same question | no attack |
| what to do with a beaten colony; a bombing | `colony-popup` | the same; every bomb at once | yes | before, bombs that have fallen count; the bombing opens halted (#2188) | leaves the colony alone |
| a monster asks for money | `monster-demand` | the same | yes | before, the same question | not paid |
| attack announced, report, bombing, ships lost, film, ground battle, speech of a leader | `battle-attacked`, `combat-report`, `bombing-report`, `notice-box`, `event-clip`, `ground-combat`, `audience` | nothing to answer; the turn goes on when it closes | yes, not in a film | before, the same window | closes |
| space battle | `tactical` | every order at once | yes, F9 too | before, with every order | game menu |
| council | `council` | when the screen closes, not at the vote | yes | before, the council from its beginning | goes on |
| windows that tell: invaders, news, reports, arrival, leader's level, spies, statement, summary | `invader-room`, `news`, `notice-box`, `arrival-report`, `leader-notice`, `science`, `audience`, `turn-summary` | read when it **opens** | yes | the game before the window (Remake) | closes |
| somebody of a campaign speaks (#1937), behind the news and the messages of the turn | `room-audience`, `room-news`, `room-invaders`, `room-council`, `portrait-box`, `titled-box` | read when the talk is **over** or left | yes | the game; the talk comes again from its first line | leaves the talk |
| windows that ask: landing, research, race picks, leader, settling, request of an empire, idle or conquered colony | `landing`, `research-advisor`, `picks-again`, `leader-offer`, `confirm-box`, `planet-choice`, `audience`, `colony` | with the order it gives | yes | the game; the question comes again | refuses, or nothing where an answer is needed |
| between two windows | `galaxy-map` with a start prompt, one tick | - | - | the game before the last window | - |
| a window waits for a missing file | `galaxy-map`, `windows_held` | TURN shows it again | yes | the game, the window comes again | game menu |
| the end of the game waits for a missing file (#1146) | `galaxy-map`, `game_end` | TURN shows it; no further turn is ended | yes | the game after its last turn; loaded again, TURN ends one more turn and with it the game | game menu |
| turns that follow by themselves | `run-turns`, `turn-note` | any key stops them | stops them | the game | stops |
| end of the game | `video`, `score`, `hall-of-fame` | - | says that there is no game | **nothing is written** (#1130) | goes on |

F10 opens the pages of the settings over every state but films and help boxes; saving, loading, a new game and quitting are dimmed there. Loading another game
is therefore possible on the map, its lists and in a battle: the turn is dropped where it stands. The switches of a battle cannot be changed in the settings
while a turn runs.

## Rules that keep it whole

- **An answer is written down by the next tick of `turn-battles`, never by the window.** Until then a save opens with the window again.
- **TURN is not taken while a start prompt waits.** Several presses during a long turn would else end the next turns before anybody has seen the windows
  of the first one. A start prompt waits after **every** turn, because only its first tick finds out whether there is a window. That holds in both modes; the
  Remake's rule for early presses above comes on top. Other keys and clicks on the map may come between two windows: the window follows when their screen closes.
- **A turn that has happened always shows its windows.** What fails after it (a file that cannot be written) is one more report among them (`tell_after_turn`,
  #1534). A map that cannot be shown keeps them waiting (`Session::map_owed`): the old map stays, takes over the new game with its next tick, and
  TURN builds the new one, with the end of a campaign's map first. Behind a turn with questions there is no old map: the program tries again after each
  notice. The notice has words of its own (`tell_no_map`): the turn has run, and what to press.
- **A window that cannot be shown never ends the chain.** One that only tells counts as read, gives `stay` and not "nothing", so the next one of its kind follows,
  and a box names the missing file once per turn (`tell_lost_window`, #1539; a film names its archive, #1611). A window inside the turn that is left out is told
  after it (`tell_left_out`, #1612), with several people to its own human, and to all when it was for everybody. One that asks waits for TURN (`hold_question`) and counts as shown only when its screen
  is there (#1538). An answer the rules refuse ends nothing either: settlers without a place
  wait until the next turn (`settlers_refused`, #1610), the Remake says why. A window opened as a start prompt never answers `pop`: that would close the map (#1535).
- **What tells is read when it opens, what asks when it is answered.** A new window of the first kind goes through `tell` in `turn_prompt`, or a save loses it.
- **A loaded turn begins with the switches of its save, the player's settings stay his.** Only a switch he changes in a battle is stored.
- **From the first screen of the end on the game counts as left** (`Session::in_game`): nothing the program saves by itself touches slot 10.
- **Every state has its human.** With several people `human_of` (`turn_run.cpp`) says whose eyes a window is for.
