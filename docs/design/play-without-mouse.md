# Playing without a mouse (#1412, #1387)

Decided (S148): everything in the Remake shall work with the keyboard, step by step, built so that a game controller can go
the same way later (#308). Classic keeps the original's keys and knows none of this. Today's list of every key is F1; own keys:
[`key-bindings.md`](key-bindings.md).

## One way for every window

A window has **places**: what a click may choose or press now. A **mark** stands on one of them.

| Wanted | Keyboard | Controller, later |
|---|---|---|
| to the next place in a direction | arrows | cross, left stick |
| to the next and the previous place, in order | Tab, Shift + Tab | - |
| press the marked place | Enter, Space | A |
| go back | Escape (not where an answer is needed) | B |
| turn a page, the next part of a long list | Page Up, Page Down | shoulder buttons |
| the menu of the game | Escape on the map, F10 | Menu |
| explain the marked place (a right click today) | open, see step 9 | Y |

- **Nothing looks different until the first of these keys.** In a window with places that key only shows the mark, so nobody presses
  something he has not seen. From then on the mark is there in every window that comes up, on the most likely place.
- **The mouse takes it away.** A real movement or click, not a hand that rests while the picture changes its size. There are
  never two marks; the next key brings it back where it was.
- **It stays** after an order, and when a box over the window has closed. A list that got shorter has it on its last line.
- **Round the edge:** the arrow at the end of a row or column goes to its other end, nowhere else.
- **Enter meant for the window before presses nothing:** for a third of a second after a window has come up (or another page of it, such as the
  list of LOAD) Enter does nothing,
  and every such press begins that time anew. An arrow ends it: the player has seen the window.
- **A window that goes on with a click anywhere** (`MarkFields::anywhere`, so far the landing on a new colony) has no mark; Enter, Space and
  Escape are that click.
- **What comes first:** the player's own keys, an open text field, then the mark. A window with places does not get the keys of
  the first four lines; its letters stay its own.
- **A press is a click.** The program sends the window a movement, a press and a release at the middle of the place, with the
  click's sound. So there is no second way for any rule: what the mouse may not do, a key cannot do.

## The mark

The place looks as if its lamp were on, and four corners stand round it that fade towards their ends, as the original draws them round the
planet under the pointer (question Q115, choice B, built before the answer). They have the colour of the window's lettering (`MarkFields::light`:
green, orange, or pale metal where the buttons are grey) and a shape of their own, so they are found without telling colours apart. Where the
window lights the pointed place itself (`own_light`: the choice of the race) only the corners are added. It does not blink, so
"calm pictures" changes nothing. A window's own light for the pointer shows as well, as if the pointer were there. It has the dots of its
window: twice as large in an enlarged box and on a large screen.

## Long lists and maps

- **A list longer than its window** names the lines in sight. At the last line the arrow down has to scroll by one line and
  stay, and only the true end goes round; Page Up and Page Down move a whole page and take the mark along (as #1391 did for the
  settings). The mark belongs to the entry, not to the line: after sorting it is on the same colony. Both need one more function
  of the window (step 9), not another way.
- **The galaxy map:** stars and fleets in sight are the places. The way to the nearest one in a direction is tested with scattered points:
  every star can be reached. The map moves along when the mark comes near the edge. The arrows move the map today
  ([`widescreen.md`](widescreen.md)); which of the two they do is a question for the owner, with pictures, at step 11.
- **A battle:** ships are places, and so are the cells a ship can reach. The order of a turn (ship, target, shot) comes first: step 13.

## In the code

- `ui/field_mark.hpp`: the places (`MarkFields`), the way from one to the next (`next_place`), the look of the mark (`draw_field_mark`, the only place that draws it).
- `Screen::mark_fields()`: a window names its places, in its own coordinates, in the order of Tab, and which is the first. That is all it
  has to do. Only what a click may do now: a line that is done, a page that does not exist, a picture that still moves is not in it.
  `held_buttons()` can be the source where it lists all fields.
- `ScreenStack`: the mark, its movements and the press (`mark_key`, `press_place`, `follow_mark`), for enlarged boxes and
  larger dots too. `allow_mark(false)` while a guide holds the keys. `InputEvent::rests`: the picture moved, not the hand.
- `TutorialLayer::key`: the same for the box of a guide, which lies over all windows. It has the keys while a step locks everything but its
  place, and in every other step for as long as its frame is shown; there Escape takes the frame away and the window has the keys. Limit: in a
  guide that locks nothing (`"only_marked": false`) the frame never comes by a key, so its NEXT and END GUIDE need the mouse.
- `Screen::forget_mark()`: another page of the same window opens, the mark begins anew there.
- A chain of screens (`ScreenChain`) and a screen that shows another one inside do not pass places on; none of the windows below is in one.

**Tests** for every window: from the first key to the choice with keys alone; every place can be reached; Classic does nothing and draws the
same picture. `tests/ui/field_mark_test.cpp` has the common way.

## Steps, one batch each

| Step | Windows | State |
|---|---|---|
| 1 to 4 | the common way; research (advisor and box, the lists of its columns); next person at the computer; box of the tutorial | built (#1412) |
| 5 to 8 | new game (galaxy, race, banner, several people), own race and race picks again, GAME menu with load and save, the lists of keys | built (#1420) |
| 9 | lists: scrolling with the mark, the mark that follows its entry, the key that explains. With them colonies, planets, fleets, leaders, races, turn summary, message log | |
| 10 | talks: audience, requests, demand of a monster; choice of a battle's target; the boxes of the map (star, planet choice, tax, freighters, command) | |
| 11 | the map: stars and fleets as places, the fleet panel (single ships, destination, the orders of its buttons) | question to the owner first: arrows |
| 12 | a colony and what is built: colonists, the build screen, build lists, the box to send colonists | |
| 13 | ship design, refit; information, encyclopedia and technology tree; then the battle map | the battle needs a design of its own |
| 14 | from the main menu to the end of a game without a mouse: a test, and the page for players | |
| 15 | the controller (#308) | |

Colonists are dragged with the mouse. Without one: press takes them up, a direction goes to the other jobs, press lets them go, back puts
them back. The same for everything else that is dragged (an item of a build list, a ship in a fleet).

## What a controller needs on top (#308), nothing of it is built

- **The translation** of its buttons into the keys above, in `platform`; SDL3, which the program uses already, reads controllers. No new library.
- **Repeat:** a direction that is held goes on, slowly at first. The keyboard has that in text fields only today.
- **Letters:** a keyboard on the screen for names (Steam's own on its devices). Everything else must never need a letter.
- **A line of buttons** at the edge of the picture with what they do now, in the signs of that controller.
- **A free pointer** on the right stick for what has no places yet.
- **Sizes:** at the distance of a couch the larger letters and boxes ([`accessibility.md`](accessibility.md)) should be offered.

## What stays out

Classic. Other meanings for keys that exist. Controllers for several people at once. Touch (its own part of #308). Vibration.
