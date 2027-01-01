# Comforts of a modern remake (issue #234)

Status 2026-12-19. What players expect from a remake of a classic strategy game besides the rules: keys, jumps, quick
saves, warnings, explanations. A comfort is a **switch in the settings** (K15 and K25 have none: nothing changes until they are used), exists in the **Remake only** and is
**forced off in Classic** (`effective_comfort_settings`). No comfort changes a rule, a random draw or what a save
holds. Information drawn on the screens is the subject of [`overlays.md`](overlays.md).

## What others offer, what players ask for

Short research of 2026-12-18. "Read" = the page itself was read; "snippet" = only the text of a search result, so treat
it as a hint.

| Source | What it has | Read? |
|---|---|---|
| FreeOrion, [manual page](https://dyn.manpages.debian.org/trixie/freeorion/freeorion.6.en.html) | keys for the menu, the encyclopedia and ending the turn; next / previous idle fleet and next / previous fleet; zoom and scroll keys, "home" for the map; an auto-save every turn that keeps ten files. No warning before a turn ends is documented | read |
| OpenXcom, [options](https://ufopaedia.org/index.php/Options_(OpenXcom)) | automatic saves in slots of their own, on by default, with an adjustable distance | snippet |
| Heroes of Might and Magic, [key list](https://www.magicgameworld.com/?p=98911), [key list of a newer part](https://primagames.com/?p=363192) | Tab = next hero that can still move; F5 / F9 = quick save / quick load; a key ends the turn | snippet |
| Players of this game, [forum wish list](https://gog.com/forum/master_of_orion_series/if_you_could_change_moo2) | an editable default build list for new colonies, easier transport of colonists, modern resolutions in the original's art style | read |
| Players of another space 4X, [forum](https://admin-forum.paradoxplaza.com/forum/threads/build-order-templates-and-automation.880013) | having to check every planet's short build list all the time is tiring | snippet |
| Players of another 4X, [forum](https://forums.elementalgame.com/456763) | a warning about idle cities | snippet |
| The community patch of this game | its interface changes: [`community-patches.md`](../re/community-patches.md), section E | read |

Two wishes come up everywhere: **nothing may be forgotten** (idle colonies, idle fleets, no research) and **no
progress may be lost** (automatic saves, quick saves).

## The list

Effort: S = hours, M = a day or two, L = more. "Default" is the value of a fresh install in the Remake.

| # | Comfort | Benefit | Effort | Default | Status |
|---|---|---|---|---|---|
| K1 | **Keys for every main screen** and a list of them (F1) | high: the original needs the mouse for nearly every step | S | on | **built** (`keys_screens`) |
| K2 | **Next idle colony** (N), **next idle fleet** (Shift + N; until #1801 Tab and Shift + Tab) | high: the most asked for | S | on | **built** (`keys_idle`) |
| K3 | **Quick save** (F5) and **quick load** (F9) | high | S | on | **built** (`quick_save`) |
| K4 | **Several auto-save files** | high: one bad turn no longer overwrites the last good one | S | 1 file | **built** (`autosave_slots`, 1 to 10; used by `auto_save_every_turn`) |
| K5 | **Question before a turn ends** while a colony builds nothing or no research is chosen | high | S | on | **built** (`turn_warning`, on since #433) |
| K6 | **Mouse wheel in every list** | medium | S | on | **built** (`wheel_lists`); over the values of our settings pages: `wheel_settings`, off at first (#2982, [`settings.md`](settings.md) "The wheel over a value") |
| K7 | **Zoom and scroll the map** with the wheel and the keys | medium, high in large galaxies | M | on | built with the wide map (#164, [`widescreen.md`](widescreen.md)), not here |
| K8 | **Tooltips** where the original shows only a picture | high for new players | S | on | **built** (`tooltips`, on since #433): the map's panel, the colony screen, the lists |
| K9 | **Run turns**: end turns one after the other until something wants the player (Shift + T) | medium | M | off (S132) | **built** (`run_turns`, `stop_*`, #294, [`message-log.md`](message-log.md)) |
| K10 | **Build lists**: own named lists put on one or several colonies and on new ones | high | L | on | **built** (`build_lists`, #295, [`build-lists.md`](build-lists.md)) |
| K14 | **Colonies list**: a right click on a name shows the planet (picture and description), the stars of the small map can be hovered and clicked: the name of a star the player knows (#1475), and his colony opened last there (#1478) | medium | S | on | **built** (#251). Both exist in the original's code but never appear there ([`colonies-list.md`](../re/colonies-list.md)); Classic leaves them out |
| K11 | Own keys (change the key of an action) | medium | M | - | **built**, #299 ([`key-bindings.md`](key-bindings.md)) |
| K12 | Load and save screen of the Remake with all files and their turn | high | M | - | **built**: the page LOAD ([`load-page.md`](load-page.md)); a screen, not a switch |
| K15 | **Colonies list sorted by morale, growth, distance and people** as well (#436, #466, below) | medium, high for large empires | S | on | **built** (Remake only, no switch: nothing changes until it is used) |
| K16 | **The map scrolls while the pointer touches the window's edge** (#437, below) | medium | S | off | **built** (`edge_scroll`) |
| K21 | **Seamless zoom of the galaxy map**: no steps, nearly three times as close, stars, ships and nebulae grow with it, the map looks deep (#600, #905, #1005, [`widescreen.md`](widescreen.md) "Seamless zoom") | medium, high in large galaxies | M | off | **built** (`seamless_zoom`) |
| K17 | **A battle's panel in tiles** on a wide window: both ships, their weapons with damage and chance to hit, crew, systems, special systems, ships still to move (#468, #1015, [`widescreen.md`](widescreen.md) "The panel's tiles") | high: is a shot worth it, will it hit? | L | on | **built** (`battle_tiles`, `battle_numbers`, and a page for the tiles) |
| K18 | **Enemy ships with the better cloak stay hidden** from the pointer, SCAN and the panel of a battle while they cannot be shot at (#470) | medium | S | on | **built** (`battle_hide_cloaked`) |
| K19 | **Names on the leaders' star map** on a wide window: own colonies and their leaders (key N) | medium | M | on | **built** (`leaders_map_names`, #469, [`widescreen.md`](widescreen.md) "The leaders screen") |
| K20 | **Card about one leader** on a very wide window, with what every skill gives (key K) | medium | M | on | **built** (`leaders_card`, #469, same section) |
| K22 | **Scenes from the player's own pictures**: the council with a seat for every voter (#904), audience, news and the invaders' room (#1021; JPEG, WebP and others beside PNG: #1177; [`own-pictures.md`](own-pictures.md)) | low: for who has such a picture | M | on | **built, a trial** (`own_pictures`) |
| K21 | **Save and leave in a battle** (Esc, F5, F9) | high: a long battle need not be fought in one go | M | on | **built** (`save_in_battle`, #439, [`battle-save.md`](battle-save.md)) |
| K22 | **One key for all ships of a battle to wait** (Shift + W) | medium, high with many ships | S | off (S132) | **built** (`battle_wait_all`, #699, below) |
| K22 | **The view follows the turn in a battle** | medium: ships that have drifted apart are found | S | on | **built** (`battle_follow`, #1096, below) |
| K22 | **Technology a leader brings**, before the hire: a sign on the portrait, the names in the tooltip, in the hire box and on the card (#704, #1009, below) | medium: is the price worth it? | S | on | **built** (`leaders_gifts`) |
| K22 | **Filling ship designs** (F, and DEFAULT on a cleared ship, for one ship; Shift + D on the build screen for all free ones, S142) | medium, high for new players | M | on | **built** (`design_fill`, #700, [`design-fill.md`](design-fill.md)) |
| K22 | **Tax rate on the galaxy map**, beside the money (#701, below) | medium: the rate decides the income, but the original hides it in a box | S | on | **built** (`map_tax_rate`) |
| K22 | **DESIGN and CODEX in the bar of the map**, on windows from 16:9 on (#1892, S170, [`widescreen.md`](widescreen.md) "Two more buttons in the bar") | medium: two screens that had only a key | S | on | **built** (`map_buttons`) |
| K22 | **The open goals of a campaign beside the map**, and three lines after loading (#2927, [`campaign.md`](campaign.md) section 29) | medium: else the goals are one key away | S | on | **built** (`campaign_goals`) |
| K23 | **Colonists under way in the turn summary**, with the turn they arrive (#702, below) | medium: the summary named them only on arrival | S | on | **built** (`summary_settlers`) |
| K24 | **Chance of a breakthrough in the research box** (#703, below) | medium | S | on | **built** (`research_chance`) |
| K25 | **A random number of empires** in the window of a new game, not told to the player (#705, [`more-empires.md`](more-empires.md) 4.7) | medium | S | not chosen | **built** (a choice of that window, no switch) |
| K26 | **Playing without a mouse**: a mark goes from place to place with the arrows and Tab, Enter presses it (#1412, [`play-without-mouse.md`](play-without-mouse.md)) | high for who cannot or does not want to use a mouse; the way for controllers (#308) | L | always; nothing is seen before the first such key | **built** for what stopped the game: new game, race picks, research, load and save, next person, box of the tutorial; and for the lists of the empire (#1441) |
| K13 | **Keys for the ships of a fleet**: mark all, none, those able to fight, one class; send them to the last destination | medium | M | on | **built** (`keys_fleets`, #296, below) |

**Second list (owner, 2026-12-19),** from a comparison with the sister project and other remakes; each one has its issue:

| Comfort | Issue | Milestone |
|---|---|---|
| **Message log** (M): read all reports again, jump to the place | #293 (**built**, [`message-log.md`](message-log.md)) | 1.0 |
| Accessibility: colours for the colour-blind, larger text | #297 (**built**, [`accessibility.md`](accessibility.md)) | 1.0 |
| Find a star, planet or leader by name | #298 (**built**, [`find-and-notes.md`](find-and-notes.md)) | 1.0 |
| Watch replays of own games | #300 (**built**, [`replay.md`](replay.md)) | 1.0 |
| Scouts explore by themselves | #301 (**built**, [`scouts.md`](scouts.md)) | 1.0 |
| Undo the last order | #302 (**built**, [`undo.md`](undo.md)) | 1.0 |
| Battle forecast before an attack | #303 (**built**, [`battle-forecast.md`](battle-forecast.md)) | 1.0 |
| Own notes on the map | #304 (**built**, [`find-and-notes.md`](find-and-notes.md)) | 1.0 |
| Encyclopedia with a technology tree | #305 (**built**, [`encyclopedia.md`](encyclopedia.md)) | 1.0 |
| Tutorial for new players | #306 (**built**, [`tutorial.md`](tutorial.md)) | 1.0 |
| Look of an old monitor (scanlines, glow, curve) | #307 (**built**, [`monitor-look.md`](monitor-look.md)) | 1.0 |
| Gamepad, Steam Deck and touch | #308 | X.X |
| Achievements and challenges | #309 | X.X |
| More languages | #310 | X.X |

**Defaults.** What waits for a key or the wheel is **on**, because nothing looks or happens differently until the player
uses it. The question before a turn ends (K5) and the short explanations (K8) are on too (decided on 2026-12-23, S37,
#433; who never changed them gets them in an older file, too, #1060). Everything else that shows something unasked (the overlays, S36) is **off**, and
one auto-save file is kept. Classic has none of them. The defaults are in `core/comfort_features.hpp`.

## Keys

The list is in `ui/comfort_keys.cpp`; the F1 page is built from it. A key that has a meaning on a screen of the
original is never taken there: the letters work on the galaxy map and on the screens named below, the function keys on all main screens (the
map, the lists, the colony screen, the fleet box, the research box, the star box).
Over the box of a star and the fleet panel a letter they do not use themselves is the map's, also as an own key: the box closes and T, C, P ... do what
they do on the map (#1804, `InputEvent::of_map`). Tab moves the mark in the box of a star, on the map it goes through its areas.

| Key | Effect |
|---|---|
| F1 | the list of keys (more than 28 lines: wheel, arrow and page keys scroll it) |
| C / F2, P / F3, F / F4, L / F6, R / F7, S / F8 | colonies, planets, fleets, leaders, races, research |
| I | the information screen |
| D | ship design (from before, always) |
| T | end the turn |
| M | the message log (#293) |
| J | find a star, colony, fleet or leader by name (#298) |
| B | the own notes on the map; in a star's box the star's note (#304) |
| H | the encyclopedia, over a help box at its page (#305) |
| X | the page of a mod, or the list of this game's scripts (#2804); only in a game with scripts of mods, and only there in the list of F1 |
| Shift + X | the panels of mods beside the open screen: open, next ones, close (#2846); in a campaign the goals beside the map: away and back (#2927); where none is switched on, the list of this game's scripts; over a box of the map it does nothing |
| Shift + T | run turns until something wants the player (#294) |
| U | map, fleet panel, colony, colonies list, planets list, leaders, races: take back the last order of the turn (#302, [`undo.md`](undo.md)) |
| V | map: watch the game again; in the replay: back while the game runs, the next view after its end (#2428) (#300, [`replay.md`](replay.md)) |
| N | the build screen of the next colony that builds nothing; every game and every human begins with the first one (#1452) |
| Shift + N | the next own fleet that stands at a star without an order; the same |
| F5 | quick save, wherever closing the window would save: also in the windows of a turn, at the council, between two people (#1133). Where it cannot, a short sentence says why: the campaign forbids it, there is no folder, saving inside a turn is switched off (`save_in_battle`), the game is over, the rules of an imported save are being chosen (#1216), or the player is choosing what to load (the question of F9, the load list): the file he has read about stays. In a film and while turns run by themselves it does what every key does. A letter chosen for it works on the main screens only |
| F9 | quick load, on the main screens, in the main menu and in a battle, where Esc opens the GAME menu (#439) |
| Q | colony, build screen, colonies list: the build lists (#295) |
| `<`, `>` | colony, build screen: the next, the previous colony (keys of the original, also in Classic) |
| A, N, W, K, O | fleet panel and fleets screen: the ships of the shown fleet (#296, below) |
| Shift + W | battle: all own ships that have not acted yet wait (#699, below) |
| Shift + M | another piece of music, on the main screens and in a battle (#1882) |
| N, Shift + N (battle; until #2052 Tab and Shift + Tab) | the next tab of the own side, of the target's side ([`widescreen.md`](widescreen.md) "The panel's tiles") |
| F (ship design screen) | weapons and systems for the rest of this ship ([`design-fill.md`](design-fill.md)) |
| 1 to 5 (ship design screen) | the design of that slot, while nothing was changed |
| Shift + D (build screen) | sensible ships into the free design slots |
| O (map of a campaign) | the goals again; listed only in a campaign (#1066) |
| F10, F11 or Alt+Enter | settings, full screen ([`display.md`](display.md)) |
| F12 | saves a picture of the window with the mouse pointer ([`window-pictures.md`](window-pictures.md)) |
| G, Escape on the map | the GAME menu (#236; Escape in Remake only, the original ignores it there) |
| E (fleet box, fleets screen) | the marked warships explore by themselves, or stop ([`scouts.md`](scouts.md)) |

- Going from one main screen to another closes the first as Escape does, so the way back always leads to the map.
  Screens with something unfinished (the build screen, questions, battles, the council) keep their keys; nothing can
  be left by accident.
- A letter, digit or sign held with Ctrl or Alt is no key on any screen (battle #1199, the others #1387), in both modes, as in
  the original ([`input-fields.md`](../re/input-fields.md)): nobody hands the battle to the computer with Ctrl + Z.
- That the original opens its screens with the first letters of its buttons is remembered, not verified
  (*hypothesis*); the letters above follow the buttons' names.

## The ships of a fleet (#296)

What the original has ([`fleet-panel.md`](../re/fleet-panel.md), [`fleets-screen.md`](../re/fleets-screen.md)):

| | Fleet panel on the map | Fleets screen |
|---|---|---|
| mark all | ALL button, mouse only; the setting for it opens the panel with all marked | ALL button, key A |
| mark none | a second click on ALL | no: ship by ship |
| one ship, several | click | click, or drag over several |
| a kind of ship | no | two filters hide the warships or the support ships, which also unmarks them |
| those able to fight, one class | no | no |
| send | click on the star | click on the star of the small map |
| the last destination again | no | no |

So only this was missing, as keys (switch `keys_fleets`, on: nothing changes until a key is pressed):

| Key | Effect |
|---|---|
| A | mark all ships (panel only; the fleets screen has the original's own A) |
| N | mark none |
| W | mark the ships able to fight: warships with at least one weapon |
| K | mark one class: that of the ship under the pointer, otherwise the next class with every press |
| O | the marked ships go to the star the last ones were sent to |

- **Class** = warships of the same hull, or the colony ships, the transports, the outpost ships.
- A key replaces the marks. When no ship fits, the marks stay. Ships hidden by the filters of the fleets screen are never
  marked. Ships of others and fleets that take no orders ignore the keys.
- **O is the click on that star**: the same check, the same order (`MoveShips`), the same boxes when it is refused. The
  panel of the original says "out of range" only while the pointer is on the star, so the key says it in a message.
- The last destination is the star of the last accepted move order, also one given by the mouse. It is not saved, a
  loaded or new game starts without one, and in a hot seat every human has his own. An unexplored star is not named. An order the program
  gives by itself (exploring, taking back a colonise order in the planets list, #2025) does not count.
- G keeps its meaning over the panel (the GAME menu).

## All ships of a battle wait (#699)

The original has WAIT (W) for one ship: the next one of the turn order comes first, this one comes again. With ship initiative that lets the
enemy come closer first, but with ten ships it takes ten presses, one after each enemy ship. Shift + W does it once for all.

- Every own ship that has not acted yet gets WAIT as it comes up, each one once, and only while another side still has a ship to act.
  Then the next one waits for the player as always. No ship loses its turn.
- They are the original's own orders, given one by one: no new rule, no random number, and a battle that is saved holds
  nothing else. A new round starts without the wish.
- With two people at one computer each presses it for their own ships; the wish of the other one stays (#2191).
- **Without ship initiative** (the default) one side's turn comes after the other's, so there is nobody to wait for: no order is
  given and a line says that it needs ship initiative. The same when every enemy ship has acted.
- **Off at first** (decision S132, 2026-12-25; on since S87 before), a switch on the page Gameplay, like "run turns". A settings file keeps what it
  says, and one from before the switch has it on: off is for new players only (S146). Why Shift + W: it stands beside the original's W, as
  Shift + T beside T; with the switch off, and in Classic, it is the plain WAIT it always was. Own key: `key_battle_wait_all`.
- Code: `TacticalScreen::let_all_wait`, `TacticalBattle::others_to_act`; tests `tests/ui/battle_wait_all_test.cpp`.

## Where a key is shown (#1053)

Decided as S132 and S142. Each hint follows the switch of its feature: what is off is named nowhere. It names the player's own key.
In Classic there is none of them.

| Where | What |
|---|---|
| battle, with ship initiative and `battle_wait_all` | a quiet blue line above the buttons names the key |
| the same, after the third ship that waited alone | a tip in a small window, once, as soon as the player pauses: the next key would close it unread (`show_tips`, on; "Show tips again" on the page Gameplay brings it back; remembered as `tip_wait_all_told`) |
| galaxy map, with `run_turns` | TURN shows RUN while Shift is held; a click then does what the key does |
| ship design, build screen, with `design_fill` | [`design-fill.md`](design-fill.md) |

- No key: no line in the battle and no tip. On the build screen the line then names Shift + click, which still works.
- With "Larger boxes" the quiet lines have larger letters where there is room (`ui/quiet_line.cpp`). A line that has no room is left out.
- While the guide of a campaign holds the input no button changes and no tip comes.
- The words RUN, FILL and DEFAULT are put together from letters of the player's own button pictures (`ui/button_words.cpp`); the metal under the old word goes evenly from the row above it to the row below (#2431);
  on the ship design screen it is the row above alone, because the old word tints the row below.
- Whether Shift is held is asked once per picture (`platform::Window::shift_held`, `app::Comforts::look`); in an input script: `shift on`.

## The view follows the turn in a battle (#1096)

The original moves the view only to the first ship of a side's turn, or to every ship with ship initiative (*verified* in its routine by the
oracle, [`../re/tactical-ai.md`](../re/tactical-ai.md) section 3). After DONE the next ship can stand outside the picture or behind the panel.

- When the turn of another ship of a player comes, the view goes to it if it is not **clearly in the picture**: a part of it outside, behind the
  panel, or in the row or column of cells at the very edge (where the field ends there, the edge is good enough). Else nothing moves.
- It is the click on the ship's portrait, given by the program: an order of the original that a saved battle and a recording know already. No random
  number, no other state of the battle than the view. With `fix.combat.screen_independent_rules` (recommended) no rule reads the view; without it a view
  moved this way counts like one the player has moved himself ([`../re/original-bugs.md`](../re/original-bugs.md) Q9).
- Not for ships the computer plays, not for ships that only wait (Shift + W), not for a ship the player clicks on the battle map, not when a saved battle is loaded, and not again after the player has scrolled away.
- **On at first**; with the setting off, and in Classic, the view stays as in the original.
- Code: `TacticalScreen::bring_into_view`, `TacticalCamera::clearly_shows_current`; tests `tests/ui/battle_follow_test.cpp`.

## More sort keys of the colonies list (#436, #466)

The original's seven sorts stay as they are. The Remake adds four, always on: nothing is sorted differently until the
player uses one. Classic has none of them (no buttons, keys or mark).

| Button | Key | Order |
|---|---|---|
| Morale | M | best first. Under a government without morale all colonies are equal, so nothing moves |
| Growth | G | fastest growth first (the value of the scan text, "+73k"); a shrinking colony comes last |
| Distance | D | nearest first: parsecs from the star of the **capital** to the colony's star (the F9 measure of the map); without a capital all are equal |
| People | V | colonies with the same people stand together: the own people first, then the others by the people's name; inside a group by the colony's name |

- Equal values keep the order the list had before, as in the original's sorts; so sorting by name and then by distance
  orders the colonies of one star by name. A second click changes nothing, as in the original.
- **Race** (#466): a mixed colony counts for its largest group (equal groups: the own people, else the smaller race
  number). Natives and androids are peoples of their own (they come after the races in a tie). Races that bear the same
  name are one people. This order does not depend on the order before.
- **Where the buttons are.** The bar has no free room at 640 columns: a click on its "SORT" plate shows the four
  new buttons instead of the seven (and back, where a small arrow stands on the plate). The first set looks exactly
  as the original's (it is compared with its recorded pictures), so the way there is the F1 list and the keys. The
  bar shows the set of the chosen sort on entry, also when the list is opened again (#1480). From a canvas 212 columns wider than 640 (16:9) all eleven stand side by side and there is no arrow (below a canvas of 916 columns the four new ones are narrower and their letters too). The buttons
  are built from the player's own lit "name" button and the game's font (no new art), in English or German.
- A sort by **owner** was also asked for and is not built: in a list of one's own colonies every row has the same
  owner (question to the owner, #436).

## The technology a leader brings (#704)

Setting `leaders_gifts` ("Technology a leader brings"), **on** at first (decision S87). A few leaders bring one to three
technologies, one of them the next government. The original names them only once, in its box after a turn. Who says no there,
or finds a leader on offer later, sees price and skills on the leaders screen, but nothing of the technology.

| Place | With the setting |
|---|---|
| leaders screen, portrait of a leader **on offer** | "+ Tech" in the lower left corner for one technology that is new to the empire, "+ 2 Tech" for two; no sign when it knows all of them |
| tooltip of that portrait (setting `tooltips`) | "Brings" and the names, the new ones first; a last line says that a click hires, as long as it does (#2403) |
| hire box of that screen | a line below the skills: "Brings" and the names, the new ones first; the question stays the original's |
| card (very wide window) | the same line between the price and the skills |
| box after a turn | as in the original, but true: see the next two points |

- **What the empire knows already** is dimmed and says "(known)": it is no gain. The original names it like the others.
- **What the empire can never get** is left out, such as the technology of the invaders in a game without them.
- The list comes from the rule of the hire itself (`sim::leader_gifts`; a test hires and compares), so it is right after every
  step of the visit too: a technology the first of two leaders has just brought is known for the second.
- **Why only a sign:** the owner's choice of 2026-12-24 (S109): the list stays quiet and close to the original. Until then the names stood
  in the panel. The sign is a word with a black rim, so it does not live by its colour; with "Larger boxes" its letters are larger.
- **Why on:** nothing secret is told, the original says the same in its own box. It is a sign for few leaders, and only while
  they wait for an answer. Off = every picture as before (test). Classic never has it.
- **Room.** In the hire box the names take a smaller font, and the skill lines move closer, where nothing fits otherwise (`ui::place_gifts`).

## The map at the window's edge (#437)

Setting `edge_scroll` ("Scroll the map at the edge"), **off** at first: in a window it moves the map whenever the
pointer is on its way out.

- Only the galaxy map, and only the Remake's zoomed view that can still move; the view stays inside the galaxy.
- The edge is that of the **window** (the whole screen in full screen): 6 window pixels, both axes, corners scroll
  diagonally; 8 game pixels per clock tick (480 a second).
- It stops when the pointer leaves the window or the window loses the focus, while a box, the fleet panel or another
  screen is on top, and while the map is dragged.
- Classic has no camera and the switch is forced off there.

## Figures the original leaves out (#701, #702, #703)

Three switches of their own, each **on** at first (S87): they show what the player knows or could look up, in places that were
empty, and change nothing else. Off = the original's picture, pixel for pixel.

| Switch | Shows | Where it comes from |
|---|---|---|
| `map_tax_rate` | galaxy map, money box: "Tax 30%" (German data "Steuer 30%") in the dark strip above the coins, font 1. While the tax box is open the figure follows each click, as the income does. The tooltip of the box names it too | the empire's rate (`sim::MapValues::tax_rate`) |
| `summary_settlers` | turn summary (the window after a turn and the page of the information screen): one row for every planet and turn of arrival, below the messages, the next arrival first: "3 colonists reach (planet) in 2 turns (3502.3)." The row speaks the language of the game data, as the messages above it do (#2494). A click opens the colony | the empire's list of colonists under way (`sim::settlers_under_way`); the date is that of the turn that begins with their arrival |
| `research_chance` | research box and the choice at the start of a turn: the chance in percent of every project, at the left edge of the dark field in its heading (Q59); the points stay at the right edge | the draw at the end of the turn at today's research (`sim::research_chances`) |

- **The rows never open the summary by themselves.** The window opens for the same messages as before; without one, the page of
  the information screen (key I) shows the rows. "Run turns" is not stopped by them either.
- When the colony at the target is lost the row says so: colonists that arrive there are lost with it. Colonists sent inside a star
  system are there at once and never on the list. Only the viewer's own list is read.
- **No chance, no figure**, as on the galaxy map, whose research box has always shown the chance of the running project above 0 (the
  original does). A chance begins when the points collected so far and those of this turn exceed the cost. The points in the box are
  those still missing *before* this turn's research, so "33%  150 RP" is right.
- The chance is what the turn draws with, at today's research. What changes until the turn ends (jobs, buildings, leaders) moves it.
- A repeatable project is shown one step dearer than the turn counts it, in the original too
  ([`research-screen.md`](../re/research-screen.md)). Chance and expected turns use the turn's cost (#678).
- Beside thousands of points the figure gets narrower letters, so that the two never touch.

## Details

- **Idle colony**: the first slot of the build list is empty and the automatic build is off. Outposts never count.
  Trade goods and housing are orders, so such a colony is not idle. N opens the build screen itself; leaving it
  without a choice gives no hidden order.
- **Idle fleet**: ships of the player at a star without a move order, in the order of the stars. A garrison is listed
  too; the key is a jump, not a judgement.
- **Quick save**: the file `QUICKSAVE` in the save folder ([`save-games.md`](save-games.md); `--auto-save-dir` replaces it), in the format of the
  running game. **Quick load** reads the file completely before anything of the running game is dropped, and asks
  first. It also works in the main menu. Headless runs write no quick save without `--save-dir` or `--auto-save-dir`, so a test never
  touches the player's files.
- **Auto-save files**: the new game is written first (`AUTOSAVE0`), then the older ones move on to `AUTOSAVE2`, `AUTOSAVE3`, ... up
  to the chosen number, then it becomes `AUTOSAVE`. So a disk without room costs none of them (#1110). With 1 the file is simply replaced, as before. The original's own slot 10 stays as it is.
- **Question before the turn**: it uses the original's question box and names what was forgotten. YES ends the turn, NO
  stays on the map. For research it names the microscope to click (#1525). Colonies that were reported can be reached with N.
- **Mouse wheel**: one notch moves one row (planets, colonies: the selection as the arrow keys do). In the fleets
  screen the wheel scrolls the ships of a fleet with more than 20 ships, as the original's arrows there do.
  In the ship design screen it scrolls the weapon and the special systems box, in the race report the list of allies and
  enemies when it is longer than its box (only with more than eight empires).
- **Tooltips** appear after half a second of rest and go away with the next move, click or key, and when the picture gets another place in the window (#1554). They are drawn over the
  finished picture with the game's small font in the closest colours of the screen's palette. Where a click opens something, the last line names it (#2382): the map's boxes
  for money, command points, freighters (only while some can be scrapped and none are missing) and research, on the colony screen the morale and the four rows of production.
- Messages ("Game saved") stay at least two and a half seconds at the upper edge, longer ones 4 ticks a letter.

## Code

| Part | Where |
|---|---|
| switches, texts, file keys | `core/comfort_features.hpp` (`kComfortFlags`), `core/comfort_settings.*` |
| which key means what | `ui/comfort_keys.*` |
| list of keys (a help box in the original's look, #233), messages and tooltips | `ui/key_help_screen.*`, `ui/comfort_layer.*`, `ui/tooltips.*` |
| rows of the settings dialog | `ui/settings_screen.cpp` (`make_rows`, from the tables) |
| marks of a fleet's ships (#296) | `ui/fleet_marks.*`, `FleetPanel::mark` / `send_to`, `FleetsScreen::mark` / `send_to`, `app/src/comforts_fleets.cpp` |
| figures the original leaves out (#701 to #703) | `ui/map_values.cpp`, `sim/settlers.*` + `ui::settler_row` + `app::settler_rows`, `sim::research_chances` + `ui::draw_research_chances` |
| actions | `app/comforts.*` (`Comforts`), called from the main loop |

A new switch needs one line in `kComfortFlags`; the settings file and the settings dialog follow from it. Its explanation says exactly
what is shown, and names a key by its action ([`key-bindings.md`](key-bindings.md)).

## Tests

`tests/core/comfort_settings_test.cpp`, `tests/ui/comfort_keys_test.cpp`, `tests/ui/comfort_layer_test.cpp`, `tests/ui/settings_screen_test.cpp`,
`tests/ui/tooltips_test.cpp`, `tests/ui/fleet_marks_test.cpp`, `tests/app/comforts_test.cpp`; the log and the run: [`message-log.md`](message-log.md).
