# New menus of the Remake (#538, #539, #540)

Status 2026-12-24: **design, nothing built yet**. Decided by the owner: S73 (German words), S75 (Mods dimmed), S79 (options screen with six
buttons, Mods in the main menu), S81 (Campaign in the main menu, above New Game). The look of the three menus is **not judged yet**: new test pictures are drawn, the question about them comes
before the build. Remake only: Classic keeps the original's menus pixel for pixel. The wish: the game menu gets a button for every page of
settings, the main menu gets an entry that leads to the same buttons, and the long list behind F10 becomes pages. Look and handling follow
[`native-look.md`](native-look.md).

## The seven buttons

| Button | German | What a player looks for there |
|---|---|---|
| Graphics | Grafik | window, films, movement, old monitor |
| Sound | Ton | the volumes |
| Gameplay | Spielablauf | rules and bug fixes, battles, saving, end of the turn, helpers |
| Controls | Steuerung | keys and mouse |
| Interface | Oberfläche | language, information on map and lists, windows, messages |
| Accessibility | Barrierefrei | colours, larger boxes, calm pictures |
| Mods | Mods | nothing yet (#158): dimmed (S75); in the game menu and in the main menu, not on the options screen (S79) |

"Spielablauf" and not "Spielregeln", because most of that page is no rule. "Oberfläche" and not "Anzeige", which today heads what is now
"Grafik". The button says "Barrierefrei": the noun is too long for a button 91 pixels wide; the page has the noun as its title.

**One language per menu (S73).** The painted words of the original are English in every edition. With German as language of our windows all words
of these three menus are ours, also those of the old buttons. With English the painted buttons stay as they are. The words of the main menu:
Fortsetzen, Spiel laden, Kampagne, Neues Spiel, Mehrspieler, Optionen, Mods, Ruhmeshalle, Beenden; of the game menu: Speichern, Laden, Neues Spiel, Beenden,
then the seven buttons and Zurück; the lower button of the options screen: Abbrechen.
"Kampagne" and not "Feldzug": it is the word German players know from other games, it does not promise a war only (the first campaign is the
tutorial), and its eight letters fill the button like the words around it.

## Game menu (#538)

- The panel keeps its size and place. The first four buttons stay where they are; the field with the volumes goes.
- Below them four more rows, two by two, at the panel's own pitch: tops at 172, 217, 262, 307, left 40 and 147. The last button (back to the
  game) moves 4 columns to the left, so that it stands under the others.
- Made from the panel at run time: rows 34 to 123 (two rows of sockets) twice more at 163 and 253; between them 39
  plain rows: 124 to 136, 286 to 297 and 296 to 283 upside down, which meet where they fit best. No new drawing.
- A new button is the face of an old one without its word ([`native-look.md`](native-look.md) "Shared parts") with a word in the lettering of
  #537. That needs one more `LetterStyle`: capitals 10 high, stems 2.25 pixels, ordinary width 6.5; painted words written with it for a
  test were hard to tell from the originals. Held: orange. Dimmed (Mods): the original's own dimmed buttons of this menu.

## Main menu (#539, S79, S81)

- **Three new entries:** Campaign directly above New Game (S81; what it opens: #532 and [`campaign.md`](campaign.md)); Options and, dimmed, Mods
  between several players and the hall of fame. Pointer, right button and F1 say that mods come later. Nine rows in all.
- **There is room for all three** at 640, 854 and 1280 columns: the monitor then stands in rows 107 to 375 of 480, over the station and the stars, clear of
  the logo, the version number (row 436) and the frame's corners. A tenth
  row would touch the collars of the frame's pipes (rows 92 and 389).
- The entries keep their heights (22 and 23 in turn), so the row of buttons grows by 69 rows: 34 up, 35 down; the first starts at 138.
- The monitor grows by the same 69 rows in the even part of its side pipes and of its arm, between the clamps (rows 206 to 274 once more). Corners,
  clamps, glass and the shadow on the frame are the player's picture, only moved; the frame's pipes meet the moved part at rows 128 and 349 of today's picture. A small
  painted scratch of the glass, right of the third button, must not appear twice: there columns 566 to 580 take other rows of the same grid.
  Nothing else of the painting changes, at any width.
- **Other version, drawn too:** Options and Mods share one row, each half as wide; the monitor grows by 46 rows (rows 210 to 255 once more). Not
  recommended: the original has no half buttons here, and "Optionen" gets much narrower letters than the words above and below it.
- The opening: the monitor comes in from the right in 50 pictures; each gets the same rows and the new buttons at that picture's place.
- Lettering: a `LetterStyle` with capitals 10.5 high and stems up to 5.75 pixels; as painted, every word is as wide as the button allows. **Mods is
  the exception:** four letters pulled to that width fall apart, so it has broad letters, three pixels between them, and stands in the middle.
  Where two lines of the glass's grid cross, the letters are a little lighter, except in dimmed words. Three states as painted: normal, under the
  pointer, dimmed.
- To move along: the click places, help areas and the mark of the tutorial (#527).

## Options screen (#539, S79)

- The screen for several players with other words: **six buttons** in three rows (Graphics, Sound / Gameplay, Controls / Interface, Accessibility) and
  **Cancel** at the bottom. No Mods.
- **The console is 67 rows less high** (268 instead of 335) and stays in the middle of the screen (top at 106 instead of 72). Between the line under the
  title and the frames of the first row are 36 rows, and as many between the frames of the third row and that of the lower button.
- Nothing is stretched: rows 187 to 253 of the console go (fourth row, place of the online service). The pipes at the sides lose 67 rows where both
  ends fit best: from 103 on the left, from 152 on the right. Rows 183 to 186 of the field become plain dark. What the lower console no longer
  covers shows the green grid of the screen's own picture.
- Buttons and lower button keep their columns. All states are the original's: normal, held (orange), dimmed.
- Every change on a page counts at once; Cancel only leaves the screen and takes nothing back.
- Lettering: a third `LetterStyle` (10 high, stems 3) and one for the title plate (17 high, stems 4.5).

## Pages (#540)

- A page looks like today's settings dialog and works the same (mouse, keys, explanation below, right button). It **takes the place of the menu**, as
  the original's own settings page does, and closing it brings back the menu it came from.
- Headings group the rows; more than 17 lines scroll. A short page is a lower dialog, by whole pieces of 58 rows of the side pipes (Sound: three
  pieces less).
- "Defaults" sets back the shown page only. Today it sets back everything.
- **Rules.** The page shows the preset and two lines with "so many of so many"; a click opens the Rules window of today, which keeps its
  look and all its options. From the main menu this is what the next new game starts with; it is offered again there, as now. In a running game the
  three lines are dimmed and the explanation says that a game keeps the rules it was started with; a click still opens the list, only to read.
- **Mods** has no page until there are mods (S75).

## Keys

| Where | Keys |
|---|---|
| everywhere | arrows move from button to button, Enter presses, Escape goes back one step, F1 lists the keys |
| game menu | S, L, N, Q as in the original; G Graphics, U Sound, P Gameplay, C Controls, I Interface, A Accessibility, M Mods, R or Escape back; O (the old settings page) opens Gameplay |
| main menu | as in the original, and O for the options; Campaign gets its key in the build step, Mods with mod support |
| options screen | the same letters as in the game menu, without M; Escape is Cancel |
| F10 | main menu and the steps of a new game: options screen. In a game: the game menu, over any screen; away from the map its first four buttons are dimmed. Pressed again it closes |

The letters are the same in both languages.

## Every setting

147 keys stand in `openmoo2.ini` today: 97 on a page, 31 are the player's own keys behind "change the keys", 19 stay in the file. Five
rows open a window, three stand in the program's own `window.ini` ([`display.md`](display.md)), one comes with another task. No key, value or effect changes. A test in the build step proves that every key of the file stands on
exactly one page or in the list "Not on a page".

Today: F = F10 dialog, O = the original's own settings page, B = switches of a battle (they stay there too), K = page of the keys, R = Rules window,
- = only in the file (a new row).

### Graphics

| Heading | Order | Setting | Key | Today |
|---|---|---|---|---|
| Window | 1 | shown as: full screen or window | `window.ini` | F |
|  | 2 | monitor: which monitor shows the game | `window.ini` | F |
|  | 3 | resolution: the monitor's own or a smaller one | `window.ini` | F |
|  | 4 | use of a wide window | `widescreen` | F |
|  | 5 | size of the picture: the chosen step of enlargement | with its task | #454 |
|  | 6 | wait for the screen | `vsync` | - |
| Movement | 7 | speed of the fades | `fade_speed` | F |
|  | 8 | speed of the animations | `animation_speed` | F |
|  | 9 | animated scenes | `game_animations` | O |
|  | 10 | boxes grow when they open | `game_expanding_help` | O |
| Films | 11 | films as large as the window allows (#520) | `video_letterbox` | F |
|  | 12 | no films at the start | `skip_intro` | F |
| Old monitor | 13 | the look | `monitor_look` | F |
|  | 14 | lines | `monitor_scanlines` | F |
|  | 15 | colour stripes | `monitor_stripes` | F |
|  | 16 | glow | `monitor_glow` | F |
|  | 17 | dark corners | `monitor_corners` | F |
|  | 18 | curve | `monitor_curve` | F |

18 rows, 4 headings.

### Sound

| Heading | Order | Setting | Key | Today |
|---|---|---|---|---|
| Volume | 1 | music | `music_volume` | F, game menu |
|  | 2 | effects and films | `effects_volume` | F, game menu |

2 rows, 1 headings.

### Gameplay

| Heading | Order | Setting | Key | Today |
|---|---|---|---|---|
| Rules | 1 | rules: none, recommended, own | `last_rules_remake` | R |
|  | 2 | bug fixes: opens the list, 37 today | (opens a window) | R |
|  | 3 | rule changes: opens the list, 31 today, with the galaxy window | (opens a window) | R |
| Battles | 4 | ships of both sides act by initiative | `ship_initiative` | O |
|  | 5 | fast animations; like the two lines beside it, it can change a battle | `battle_fast` | B |
|  | 6 | ships stop before a missile hits | `battle_missile_warning` | B |
|  | 7 | rough estimate before an attack | `battle_forecast` | F |
|  | 8 | cloaked ships stay hidden | `battle_hide_cloaked` | F |
| Saving | 9 | slot 10, every fourth turn | `game_auto_save` | O |
|  | 10 | own file before every turn end | `auto_save_every_turn` | F |
|  | 11 | how many of these files | `autosave_slots` | F |
|  | 12 | save and load at once | `quick_save` | F |
|  | 13 | save during a battle | `save_in_battle` | F |
| End of the turn | 14 | question about forgotten orders | `turn_warning` | F |
|  | 15 | wait after every turn | `game_turn_wait` | O |
|  | 16 | run turns | `run_turns` | F |
|  | 17 | most turns in one run | `run_limit` | F |
| A run of turns stops at | 18 | arrivals | `stop_arrivals` | F |
|  | 19 | foreign fleets | `stop_fleets` | F |
|  | 20 | battles | `stop_battles` | F |
|  | 21 | diplomacy | `stop_diplomacy` | F |
|  | 22 | leaders | `stop_leaders` | F |
|  | 23 | spies | `stop_spies` | F |
|  | 24 | events | `stop_events` | F |
|  | 25 | the turn summary | `stop_summary` | F |
| Helpers | 26 | the guided first game | `tutorial` | F |
|  | 27 | build lists | `build_lists` | F |
|  | 28 | ships explore by themselves | `scouts` | F |
|  | 29 | take back orders | `undo_orders` | F |
|  | 30 | endless items leave the build list | `game_drop_endless_items` | O |
| Recording | 31 | record the game | `replays` | F |
|  | 32 | watch the game again: starts the replay; dimmed in the main menu | (opens a window) | F |

32 rows, 7 headings.

### Controls

| Heading | Order | Setting | Key | Today |
|---|---|---|---|---|
| Keys | 1 | change the keys: opens the page of the own keys (31 actions) | (opens a window) | F, K |
|  | 2 | keys for every main screen | `keys_screens` | F |
|  | 3 | keys for idle colonies and fleets | `keys_idle` | F |
|  | 4 | keys for the ships of a fleet | `keys_fleets` | F |
| Mouse | 5 | the game's pointer or the system's | `pointer` | - |
|  | 6 | wheel moves lists | `wheel_lists` | F |
|  | 7 | map moves at the edge | `edge_scroll` | F |
|  | 8 | a fleet opens with its ships chosen | `game_auto_select_ships` | O |
|  | 9 | a click on a star opens the colony | `game_auto_select_colony` | O |

9 rows, 2 headings.

### Interface

| Heading | Order | Setting | Key | Today |
|---|---|---|---|---|
| Language | 1 | language of our windows | `language` | F |
|  | 2 | other copy of the game: reads in another copy; its texts come with it | (opens a window) | F |
| Help and search | 3 | explanations at the pointer | `tooltips` | F |
|  | 4 | encyclopedia | `encyclopedia` | F |
|  | 5 | find by name | `find_by_name` | F |
|  | 6 | own notes on the map | `map_notes` | F |
| Galaxy map | 7 | scanner range | `overlay_scan_range` | F |
|  | 8 | range of the ships | `overlay_ship_range` | F |
|  | 9 | unexplored stars | `overlay_unexplored` | F |
|  | 10 | colonies per star | `overlay_colony_badges` | F |
|  | 11 | colonies that shrink, are full, grow | `overlay_colony_state` | F |
|  | 12 | turns still to build | `overlay_production` | F |
|  | 13 | ships per fleet | `overlay_fleet_ships` | F |
|  | 14 | arrival of fleets | `overlay_arrivals` | F |
|  | 15 | travel time of a fleet with an order | `overlay_order_turns` | F |
|  | 16 | lines of new ships sent elsewhere | `game_relocation_lines` | O |
| Lists and boxes | 17 | growth in the colonies list | `overlay_list_growth` | F |
|  | 18 | output in the colonies list | `overlay_list_net` | F |
|  | 19 | distances in the planets list | `overlay_distances` | F |
|  | 20 | figures of a fleet | `overlay_fleet_figures` | F |
|  | 21 | turns per research project | `overlay_research_turns` | F |
| Messages | 22 | message log | `message_log` | F |
|  | 23 | how many messages it keeps | `log_keep` | F |
|  | 24 | turn summary | `game_turn_summary` | O |
|  | 25 | only for serious messages | `game_serious_reports` | O |
|  | 26 | events as news | `game_event_news` | O |
| Leaders | 27 | names on their map | `leaders_map_names` | F |
|  | 28 | one leader in full | `leaders_card` | F |
| Battle | 29 | where a ship can move | `battle_moves` | B |
|  | 30 | shield sides | `battle_shields` | B |
|  | 31 | grid | `battle_grid` | B |
|  | 32 | weapons with numbers | `battle_numbers` | F |
|  | 33 | special systems | `battle_specials` | F |
|  | 34 | crew | `battle_crew` | F |
|  | 35 | ships still to move | `battle_ships_to_move` | F |
|  | 36 | systems of the target | `battle_target_systems` | F |
|  | 37 | weapons of the target | `battle_target_weapons` | F |
|  | 38 | crew of the target | `battle_target_crew` | F |

38 rows, 7 headings.

### Accessibility

| Heading | Order | Setting | Key | Today |
|---|---|---|---|---|
| Colours | 1 | kind of colour blindness | `access_colour_sight` | F |
|  | 2 | signs beside the colours | `access_signs` | F |
|  | 3 | blue and orange lines | `access_line_colours` | F |
| Reading and rest | 4 | larger boxes | `access_large_boxes` | F |
|  | 5 | messages wait | `access_messages_stay` | F |
|  | 6 | calm pictures | `access_calm` | F |
|  | 7 | no fades | `access_no_fades` | F |

7 rows, 2 headings.

### Not on a page

| Key | Why |
|---|---|
| `mode` | which game starts; a start parameter does the same |
| `data_dir`, `save_dir` | folders, wrong ones lock the player out |
| `window_size`, `start_as` | how the first window opens; the rows "Window" on the page Graphics do it better (#534 to #536) |
| `voice_volume` | does nothing: the game has no voices outside its films. The row comes back when it does something |
| `log_detailed`, `log_level`, `log_modules`, `log_size`, `log_files`, `log_small_size`, `log_small_files` | for bug reports, explained in [`../logging.md`](../logging.md) |
| `game_enemy_moves` | without effect, in the original too |
| `build_list` | the player's lists, changed with their own window |
| `game_last_slot`, `last_rules_classic`, `tutorial_offered`, `tutorial_step` | the program's memory |

The rule options themselves (37 fixes, 31 changes, the galaxy window) are listed in [`rule-options.md`](rule-options.md); they are saved with a
game, not in the file.

## Open

1. The owner's judgement of the look of all three menus, and whether Options and Mods get a row each in the main menu (recommended) or share one.
2. The look of the pages (#540): drawn, not judged either.

Not tried yet: heights above 480 rows, the opening with the larger monitor, French, Italian and Spanish words, and the menu over other screens than the map,
whose colours it then has to take. The pictures use a trial of the lettering. The build uses `ui/lettering.*`: its styles for the game menu and the
monitor must first be brought to the measures above; one for the console of the options screen is missing.
