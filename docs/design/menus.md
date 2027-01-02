# New menus of the Remake (#538, #539, #540)

Status 2026-12-24: **built**: the six pages (#540), the game menu (#538), main menu and options screen (#539). Decided by the owner: S73 (German
words), S75 (Mods dimmed), S79 (options screen with six buttons, Mods in the main menu), S81 (Campaign in the main menu), S85 (its place, the German
words, better letters, a wider game menu; the look of the options screen is accepted) and the answer to Q51 (Options and Mods in a row each). Small
details of the letters may still change: **words, letters and their places stand in one file**, `ui/menu_letters.*`; a changed stroke needs no other change.
The pictures are put together in `ui/menu_pictures.*` at run time from the player's own; nothing of them is in the repository. Remake only: Classic
keeps the original's menus pixel for pixel (`tests/ui/remake_menus_data_test.cpp`). Look and handling follow [`native-look.md`](native-look.md).

## The seven buttons

| Button | German | What a player looks for there |
|---|---|---|
| Graphics | Grafik | window, films, movement, old monitor |
| Sound | Audio | volumes, music, output |
| Gameplay | Spiel | rules and bug fixes, battles, saving, end of the turn, helpers |
| Controls | Steuerung | keys and mouse |
| Interface | Anzeige | language, information on map and lists, windows, messages |
| Accessibility | Barrierefrei | colours, larger boxes, calm pictures |
| Mods | Mods | the window Mods ([`mods.md`](mods.md) section 4); in the game menu and in the main menu, not on the options screen (S79). Over the map, in a game with scripts of mods: first the list of these ([`scripting.md`](scripting.md) section 13) |

The German words are the owner's (S85) and the same everywhere: in the game menu, on the options screen and as titles of the pages. The button says "Barrierefrei", the page has the noun as its title.

**One language per menu (S73).** The painted words of the original are English in every edition. With German as language of our windows all words
of these three menus are ours, also those of the old buttons. With English the painted buttons stay as they are. The words follow at once when the language is changed on the page Interface. The words of the main menu:
Fortsetzen, Spiel laden, Neues Spiel, Kampagne, Mehrspieler, Optionen, Mods, Ruhmeshalle, Beenden; of the game menu: Speichern, Laden, Neues Spiel, Beenden,
then the seven buttons and Zurück; the lower button of the options screen: Abbrechen.
"Kampagne" and not "Feldzug": it is the word German players know from other games, it does not promise a war only (the first campaign is the
tutorial), and its eight letters fill the button like the words around it.

## Game menu (#538, S85)

- The panel is **28 columns wider** (307 instead of 279, ten percent), keeps its height and its middle: at 640 columns it stands at 130 to 436, still
  over the map and clear of the bar on the right. Every button is 14 columns wider (105 instead of 91).
- **Nothing is stretched:** in the left and in the right half 14 columns of the player's picture stand once more, in bands of rows, each where both ends
  fit best: rows 0 to 7 (from column 45 and 204), 8 to 21 (41, 181), 22 to 33 (83, 164), sockets of the buttons (85, 175), the plain metal between the
  groups (48, 146), 343 to 355 (68, 196), 356 to the end (41, 179). A button: columns 39 to 52 of its face without the word once more.
- With English the painted words stay: what a word changes on its plain face moves to the middle of the wider one.
- The field with the volumes goes. Below the first four buttons stand four more rows, two by two, at the panel's own pitch: tops at 172, 217, 262, 307,
  left 40 and 161.
- Made from the panel at run time: rows 34 to 123 (two rows of sockets) twice more at 163 and 253; between them the 39
  plain rows above and below the volumes, each once and in its order: 124 to 145 and 281 to 297 (#3032; before, some stood upside down and the strip looked
  mirrored). The panel's upright lines go on behind the volumes, so both parts fit. The six rows where they meet (142 to 145, 281, 282) lie in the shadow of the
  volumes: they become as light as the plain rows near them. No new drawing.
- A new button is the face of an old one without its word ([`native-look.md`](native-look.md) "Shared parts") with a word in our lettering (below).
  Only the letters go, with their soft edge and the light beside them; the hole is filled evenly from the metal on all four sides, so the bright ends of the face run on
  into it without an edge (#3033). Face (`without_letters`) and word (`lettered`, `with_painted_word`, `differently_lettered`) are separate steps.
  Held: orange, two rows lower. Dimmed (SAVE of a game that cannot be saved): the original's own dimmed buttons of this menu.
- Save opens the original's own page, unchanged; Load a window of ours ([`load-page.md`](load-page.md)). A page of the settings stands in the place of the menu.
- **Classic, or pictures of another size (a mod):** the original's first page.

## Main menu (#539, S79, S81, S85)

- **Three new entries:** Campaign between New Game and several players (S85; what it opens: #532 and [`campaign.md`](campaign.md)); Options and Mods
  between several players and the hall of fame. Pointer and right button say what they are for. Nine rows in all.
- **There is room for all three** at 640, 854 and 1280 columns: the monitor then stands in rows 107 to 375 of 480, over the station and the stars, clear of
  the logo, the version number (row 436) and the frame's corners. A tenth
  row would touch the collars of the frame's pipes (rows 92 and 389).
- **The version number** at the lower right is that of this program (`0.N.F`, [`../building.md`](../building.md) "Version number", #2642), in the original's font,
  colours and place, the same in both languages. Classic keeps the original's "Version 1.31".
- The entries keep their heights (22 and 23 in turn), so the row of buttons grows by 69 rows: 34 up, 35 down; the first starts at 138.
- The monitor grows by the same 69 rows in the even part of its side pipes and of its arm, between the clamps (rows 206 to 274 once more). Corners,
  clamps, glass and the shadow on the frame are the player's picture, only moved; the frame's pipes meet the moved part at rows 128 and 349 of today's picture. A small
  painted scratch of the glass, right of the third button, must not appear twice: there columns 566 to 580 take other rows of the same grid.
  Nothing else of the painting changes, at any width.
- **The opening:** the monitor comes in from the right in 50 pictures and turns towards the player. Each picture gets the same rows. The block of
  buttons is laid in anew, turned as the painted one is: its four corners were measured on every picture (a table in `menu_pictures.cpp`), and each
  column keeps the light it has on the player's picture. The buttons have their words, also German ones, and their dimmed look from the start.
- **The page LOAD** ([`load-page.md`](load-page.md)) is a window over this menu.
- Lettering: below. **A short word stays short** and stands in the middle: Mods is 65 columns wide, Options 101; Load Game as painted 127.
  Three states as painted: normal, under the pointer, dimmed; the original has no picture of its own for a pressed button here.
- **MULTIPLAYER is one word** (#1847), in our letters; the painted button of the original has two, and Classic keeps them.
- The mark of the tutorial (#527) and its free place move with the buttons.

## Options screen (#539, S79)

- The screen for several players with other words: **six buttons** in three rows (Graphics, Sound / Gameplay, Controls / Interface, Accessibility) and
  **Cancel** at the bottom. No Mods.
- **The console is 67 rows less high** (268 instead of 335) and stays in the middle of the screen (top at 106 instead of 72). Between the line under the
  title and the frames of the first row are 36 rows, and as many between the frames of the third row and that of the lower button.
- Nothing is stretched: rows 187 to 253 of the console go (fourth row, place of the online service). The pipes at the sides lose 67 rows where both
  ends fit best: from 103 on the left, from 152 on the right. Rows 183 to 186 of the field become plain dark. What the lower console no longer
  covers shows the green grid of the screen's own picture.
- Buttons and lower button keep their columns. All states are the original's: normal, held (orange), dimmed.
- Cancel here only leaves the screen: every page has asked for itself whether its changes are kept.
- **The look is accepted (S85)**; only the German words changed after that. Lettering: measures of their own for the buttons (10 high, stems 3) and
  for the title plate (17 high, stems 4.5).
- A held button is filled along its rows when the painted word is taken out, a normal and a dimmed one from the rows above and below.

## Letters (S85)

Measured on the painted words, in pixels. Common to all: thick strokes on the left, thin ones on the right (U, N, the left leg of A and M), level bars
of 1.4, corners only slightly round, the slant of N 1.2 to 1.3 stems wide. S, which the monitor's six words do not have, follows the one of the game menu: a
thick middle 2.5 to 2.7 rows high. Whole numbers only: 800 units a pixel, looked at in 8 x 8 points.

| | Main menu, wide (Load Game, New Game) | Main menu, narrow (Multi Player, Hall of Fame) | Game menu | Options screen |
|---|---|---|---|---|
| height | 1 | 11.4 | 9.5 | 10 |
| thick / thin stroke | 4.9 / 1.9 | 4 / 1.5 | 2.1 / 1.2 | 3 / 2 |
| between letters | 2.7 | 1.6 | 1 | 1 |
| A, D, E, G | 14, 13.4, 11.4, 13.4 | 12.4, 11.8, 9.4, 11.9 | 7, 6, 5, 6 | 8, 8, 7, 8 |
| M, N, O, S | 17.4, 15, 13.9, 12.4 | 14.4, 12.6, 11.9, 10.4 | 9, 6, 6, 6 | 11, 9, 8, 8 |
| I, L, P, T | 5.4, 10.4, 13.4, 12.4 | 4.4, 9, 11.4, 10.4 | 2, 5, 6, 6 | 3, 7, 8, 8 |

- **Width on the monitor.** The painted words are 127 columns wide. A word that comes near (110 or more: Campaign, Optionen, Kampagne) gets this width
  by wider letters and gaps, its strokes stay; a longer one gets narrower letters, step by step down to those of Multi Player and a little beyond
  (Ruhmeshalle); a short one stays short.
- **Paint on the monitor.** The painted letters are uneven: three dark greens, the lightest beside the lines of the glass. A pixel of our letters takes the
  colour that one of the player's painted words has at the same place of its button, in the same state; only where none covers it, the middle green. So
  ours are as light and as uneven as the painted ones. Reddish flecks, where the nebula shines through the glass, are left out.
- **Distance.** Two letters stand so that the space between their outlines is on the average that of two upright strokes, and nowhere closer than 80
  percent of it. So Y moves under its neighbours in Gameplay and Accessibility, as in the painted words with A, V and Y.
- **Whole pixels.** In the game menu and on the options screen letters begin on whole pixels and are whole pixels wide: every stem is equally dark.
  On the monitor half pixels are allowed, its painted words are soft.
- **Soft ends in the game menu and on the options screen** (#1885, measured on the painted words). Letters on whole pixels alone look harder than the
  painted ones: of all steps in brightness along a row 56 to 70 percent went from dark to metal at once, in the painted words 25 to 33. The painted
  strokes do not end on whole pixels. In the game menu the pixel left of a stroke is about 7/16 dark, and only the metal at the right of a letter and
  below it is lighter (light from the upper left; before, ours had light all round). On the options screen 3/16 lie before a stroke, its last pixel
  keeps 10/16, and there is no light. Colour and height of the letters were right and stay. Tests hold the share of hard steps in the game menu and both ends of the strokes on the options screen.
- **How soft** (S176, #2344): these measures are the soft end. `kLetterSoftness` in `ui/lettering.hpp` sets how far all our words on painted buttons (game
  menu, options screen, race choice) go there from the hard letters of before, in thirds: 2.
- **Open holes** (#2344). In the game menu and on the options screen the hole of the A is measured by itself: its right side is upright, it ends on whole
  pixels, and the bar lies lower, so three or four rows of plain metal stay (on the race buttons the bar is a row lower, too). The two holes of the B are two whole pixels wide. A test counts the free pixels.
- In the game menu every word has the full size: the wider buttons have room for Accessibility (77 columns) and Barrierefrei (72).
- A word of another language that is still too long gets narrower letters by itself.

### The second lettering of the game menu (#2978, `different_text`)

Chosen by the owner from drawn samples (S225): today's lettering stays the default, the switch "Different text" (page Graphics, off at first, off in Classic)
changes the words on the twelve buttons of the game menu and nothing else. It is seen at once when the menu comes back from the page.

- **Every word in the same letters,** also SAVE GAME, LOAD GAME, NEW GAME, QUIT GAME and RETURN, which are the painted ones otherwise. 24 letters and the Ü, each
  drawn once, dot by dot in tenths of ink, in `ui/menu_different_text.cpp`. Words of this menu exist in English and German only.
- **Size as in the original:** capitals ten rows high from row 9 of the button (held: two rows lower, one column to the right), Q two more for its tail, the dots of the Ü two above.
- **Distance:** one column between letters, none after F before A and after A before V and Y; three columns between two words, four behind W, T and S.
- **Edges** (`differently_lettered`): tenths of ink become 0, 12, 24, 36, 46, 56, 66, 76, 84, 92, 100 percent; 29 percent of a stroke lie on the pixel left of it. The metal right of a stroke and
  below it is up to 29 of 255 lighter, 6 on a dimmed button. Held: six steps of orange.
- Whoever adds a word with another letter draws that letter; a test names the words without one.

## Pages (#540, #902, built)

- Six pages: Graphics, Sound, Gameplay, Controls, Interface, Accessibility. A page looks and works like the settings dialog before it (mouse, keys,
  explanation below, right button). It **stands in the place of the menu**, as the original's own settings page does, and closing it brings back what
  it was opened from.
- Headings group the rows; more than 17 lines scroll. A short page is a lower dialog around the same middle, by whole pieces of 58 rows of the side
  pipes: today only Accessibility is two pieces less; Controls has the full height and Sound scrolls.
- **Three buttons (S91): Accept, Default, Cancel**, in German Übernehmen, Standard, Abbrechen. Words, letters and places stand in one file,
  `ui/page_buttons.*`; Cancel is the word of the options screen. For them a page is two pieces of 79 columns of the frame's rails wider than the
  original's dialog (437 columns, at 101 to 537 of 640); at these columns the rails repeat without a visible seam.
- **Everything can be seen at once, but only Accept keeps it.** Accept: the button, Enter or its letter. Cancel: the button, its letter, Escape, the
  right button beside the lines, and F10. It brings back every setting as it was when the page opened, in the program and in the files, whatever way
  it was changed: in a line, by Default, on the page of the keys, in the Rules window. A left click beside the page closes it only as long as nothing
  was changed; after that a button has to decide, because such a click happens too easily.
- **Not taken back:** what the player did not do on the page: values the program itself wrote down meanwhile (save slot used last, step of the
  tutorial), and a window moved with the mouse or F11 when no line of the window was used. An import of another copy of the game restarts the
  program; the changes made on the page before it are kept, as when the program is closed (#787).
- The page of the keys has the same three buttons, the Rules window Cancel and Accept. What they keep still belongs to the page below them.
- Default sets back the lines of the shown page only. It leaves alone what is the player's work or belongs elsewhere: the player's own keys (their
  page has a Default of its own), the language, the rules, the window (shown as, monitor, resolution), build lists, folders.
- **Rules.** Four lines: the preset, bug fixes, rule changes and the galaxy (#1691) with "so many of so many". A click opens the Rules window, which keeps its look and
  all its options. Outside a game this is what the next new game starts with (`last_rules_remake`); the window is offered again there. In a running
  game the lines show the rules of that game, and those that do no harm can be changed (#1094); the line of the galaxy is locked.
- **Dimmed, with the reason in place of the explanation:** the rules in a running game; "Watch the game again" without a game; the five switches of a
  battle's own options while a turn runs (the battle changes them itself). A click on a dimmed line changes nothing.
- F1 on a page says what the keys do. The file is written on Accept, or when the program is closed with the page open (#787).
- **Mods** is no page of the settings but a window of its own ([`mods.md`](mods.md) section 4).
- When the menus cannot be made (pictures of another size, a mod), F10 and the original's settings page lead to a small dialog with the six names
  (`open_settings_menu`).

### For the menus: opening a page

`session.settings_page(ui::SettingsPage::sound)` gives the transition that opens a page over the open screen, from anywhere; it is unset in Classic
(`app/settings_host.hpp`, names in `ui/settings_pages.hpp`). A menu that answers `Screen::gives_place()` with true is not drawn while the page is
open; one that fills the screen (the options screen) is still drawn and leaves out its console while `place_taken()`. A second page must not open while
one waits further down (under its Rules window or its keys), because that one still holds the older values, nor a second menu over a question of the
first: ask `app::settings_may_open(stack)`, as F10 does. A page writes back its whole copy of the settings; values without a row that the program may
change meanwhile (the save slot used last, the answer about the tutorial) are kept by `app::settings_of_page()`.

### Where a new setting goes

1. One line in `src/core/include/openmoo2/core/setting_places.hpp`: page, heading, key. Its place in the list is its place on the page and in the file.
2. The key itself in the table of `config_file.cpp`, or one entry in a shared table of switches (`kComfortFlags`, `kMoreOverlayFlags`), which brings the
   row along. Everything else needs a row in `src/ui/src/settings_rows.cpp`.
3. Without a row the line says why (fourth field). A test names every key that has neither.

Built this way: `map_tax_rate` (#701, Interface, Galaxy map), `summary_settlers` (#702, Messages), `research_chance` (#703, Lists and boxes), `natural_names` (#1051, Language), `map_buttons` (#1892, Interface, Galaxy map).

A rule option needs none of this: it appears in the Rules window by itself. No setting is waiting for its place at the moment.

## Keys

| Where | Keys |
|---|---|
| everywhere | arrows move from button to button, Enter presses, Escape goes back one step, F1 lists the keys |
| game menu | S, L, N, Q as in the original; G Graphics, U Sound, P Gameplay, C Controls, I Interface, A Accessibility, M Mods, R or Escape back; O (the old settings page) opens Gameplay |
| main menu | as in the original, O for the options, A for the campaigns, D for Mods (M is the original's key for several players), all three also while the monitor still moves in |
| a page of the settings | A, D, C (German U, S, A): Accept, Default, Cancel, the first letters of the words shown; Enter is Accept, Escape and F10 are Cancel; arrows, Space, Page Up and Down, Home, End as before |
| options screen | the same letters as in the game menu, without M; Escape is Cancel |
| F10 | main menu and the steps of a new game: options screen. In a game: the game menu, over any screen; away from the map its first four buttons are dimmed. Pressed again it closes |

The letters are the same in both languages.

## Every setting

145 rows on six pages: 134 settings of `openmoo2.ini`, nine lines that open a window and two that act at once (next piece of music, tips again). The player's own keys stand behind "change the keys",
42 keys have no row of their own (`new_game_*` counted as one). No key, value or effect changed. The one table is `core/setting_places.hpp`; the tests in `tests/app/settings_host_test.cpp` prove that every key of the file stands on
exactly one page or has a reason not to, and that a row writes the line that bears its name.

Before: F = F10 dialog, O = the original's own settings page, B = switches of a battle (they stay there too), K = page of the keys, R = Rules window,
- = only in the file (a new row). The column "Before" says where a player found it until #540.

### Graphics

| Heading | Order | Setting | Key | Before |
|---|---|---|---|---|
| Window | 1 | shown as: full screen or window | `start_as` | F |
|  | 2 | monitor: which monitor shows the game | `monitor` | F |
|  | 3 | resolution: the monitor's own or a smaller one | `resolution` | F |
|  | 4 | use of a wide window, or a fixed shape (#2934) | `widescreen` | F |
|  | 5 | picture size of map, battles and lists: automatic or a smaller step (#454); dimmed while Widescreen is off | `picture_size` | - |
|  | 6 | no tearing (VSync) | `vsync` | - |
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
|  | 19 | colour tone (#3008) | `monitor_tone` | new |
| Pictures | 20 | scenes from the player's own pictures (#904, #1021) | `own_pictures` | - |
|  | 21 | opens the list of own pictures and mouse pointers ([`own-files.md`](own-files.md)) | `open:own_pictures_list` | new (#2980) |
|  | 22 | the second lettering of the game menu's buttons (#2978) | `different_text` | new |

22 rows, 5 headings.

### Sound

| Heading | Order | Setting | Key | Before |
|---|---|---|---|---|
| Volume | 1 | everything together | `master_volume` | new (#1873) |
|  | 2 | music | `music_volume` | F, game menu |
|  | 3 | effects | `effects_volume` | F, game menu |
|  | 4 | clicks; as the effects until set | `clicks_volume` | new (#1873) |
|  | 5 | films; as the effects until set | `films_volume` | new (#1873) |
|  | 6 | silent in the background | `background_mute` | new (#1874) |
| Music | 7 | the pieces of the everyday screens: the original's three, or all mixed | `music_choice` | new (#1882) |
|  | 8 | next piece of music; also Shift + M | (acts at once) | new (#1882) |
|  | 9 | tracks overlap when the music changes | `music_crossfade` | new (#1877) |
|  | 10 | music steps back for blasts, boardings and the call of a new turn | `music_ducking` | new (#1877) |
| Output | 11 | sound device | `sound_device` | new (#1875) |
|  | 12 | speakers: as the device, two, headphones, and 5.1 or 7.1 when the device has them | `speakers` | new (#1878, #1879) |
|  | 13 | music also from behind; only there while the device has 5.1 or 7.1, also when it changes on the open page | `music_rear` | new (#1879) |
|  | 14 | sounds of a battle from where they happen | `sound_places` | new (#1979) |
|  | 15 | echo of rooms: off, subtle, full; only there when the library can do it | `room_sound` | new (#1880) |
|  | 16 | less hiss | `clean_sound` | new (#1881) |
|  | 17 | music and sounds of mods and of the player's own files | `own_sounds` | new (#1883) |
|  | 18 | opens the list of own music and sounds ([`own-files.md`](own-files.md)) | `open:own_sounds_list` | new (#2979) |

18 rows, 3 headings.

### Gameplay

| Heading | Order | Setting | Key | Before |
|---|---|---|---|---|
| Rules | 1 | rules: none, recommended, own | `last_rules_remake` | R |
|  | 2 | bug fixes: opens the list, 195 today, 194 in the Remake | (opens a window) | R |
|  | 3 | rule changes: opens the list, 40 lines today (ship initiative since #940, one line for each setting of the galaxy since #1693) | (opens a window) | R |
|  | 4 | galaxy: opens the Galaxy window, which leads to the rules | (opens a window) | new (#1691) |
| Battles | 5 | fast animations: off, half, on (#2427) | `battle_fast` | B |
|  | 6 | ships stop before a missile hits | `battle_missile_warning` | B |
|  | 7 | rough estimate before an attack | `battle_forecast` | F |
|  | 8 | fully cloaked ships stay hidden | `battle_hide_cloaked` | F |
|  | 9 | all ships of a battle wait (Shift + W), off at first (S132) | `battle_wait_all` | new (#699) |
| Saving | 10 | slot 10, every fourth turn | `game_auto_save` | O |
|  | 11 | own file before every turn end | `auto_save_every_turn` | F |
|  | 12 | how many of these files | `autosave_slots` | F |
|  | 13 | save and load at once | `quick_save` | F |
|  | 14 | save during a battle | `save_in_battle` | F |
| End of the turn | 15 | question about forgotten orders | `turn_warning` | F |
|  | 16 | wait after every turn | `game_turn_wait` | O |
|  | 17 | run turns, off at first (S132) | `run_turns` | F |
|  | 18 | most turns in one run | `run_limit` | F |
| A run of turns stops at | 19 | arrivals | `stop_arrivals` | F |
|  | 20 | foreign fleets | `stop_fleets` | F |
|  | 21 | battles | `stop_battles` | F |
|  | 22 | diplomacy | `stop_diplomacy` | F |
|  | 23 | leaders | `stop_leaders` | F |
|  | 24 | spies | `stop_spies` | F |
|  | 25 | events | `stop_events` | F |
|  | 26 | the turn summary | `stop_summary` | F |
| Helpers | 27 | build lists | `build_lists` | F |
|  | 28 | ships explore by themselves | `scouts` | F |
|  | 29 | take back orders | `undo_orders` | F |
|  | 30 | endless items leave the build queue | `game_drop_endless_items` | O |
|  | 31 | tips that come once (#1053) | `show_tips` | new |
|  | 32 | show tips again; dimmed while none has come | (does it at once) | new |
| Recording | 33 | record the game | `replays` | F |
|  | 34 | watch the game again: starts the replay; dimmed in the main menu | (opens a window) | F |

36 rows, 7 headings: these 34, `encyclopedia_hides` (after "take back orders", #2418) and `tutorial_light` (the last of the helpers, #2501).

### Controls

| Heading | Order | Setting | Key | Before |
|---|---|---|---|---|
| Keys | 1 | change the keys: opens the page of the own keys (39 actions) | (opens a window) | F, K |
|  | 2 | keys for every main screen | `keys_screens` | F |
|  | 3 | keys for idle colonies and fleets | `keys_idle` | F |
|  | 4 | keys for the ships of a fleet | `keys_fleets` | F |
|  | 5 | filling ship designs (#700, #1053) | `design_fill` | new |
| Mouse | 6 | the pointer: the system's, the game's, that of a race or own pictures, with a small picture beside the name (#2426) | `pointer` | - |
|  | 7 | size of the pointer (#2425, #2981) | `pointer_scale` | new |
|  | 8 | the races' pointers move a little: as the other animations, always or never (#2440, #2936) | `pointer_moves` | new |
|  | 9 | wheel moves lists | `wheel_lists` | F |
|  | 10 | the wheel changes a setting while it is over its value (#2982) | `wheel_settings` | new |
|  | 11 | map moves at the edge | `edge_scroll` | F |
|  | 12 | map zooms without steps (#600) | `seamless_zoom` | F |
|  | 13 | the map looks deep (#1005) | `map_depth` | new |
|  | 14 | a fleet opens with its ships chosen | `game_auto_select_ships` | O |
|  | 15 | a click on a star opens the colony | `game_auto_select_colony` | O |

15 rows, 2 headings.

### Interface

| Heading | Order | Setting | Key | Before |
|---|---|---|---|---|
| Language | 1 | language of our windows | `language` | F |
|  | 2 | language of the game's own texts, where the copy has several (#1588) | `data_language` | new |
|  | 3 | other copy of the game: reads in another copy; its texts come with it | (opens a window) | F |
| Help and search | 4 | explanations at the pointer | `tooltips` | F |
|  | 5 | encyclopedia | `encyclopedia` | F |
|  | 6 | find by name | `find_by_name` | F |
|  | 7 | own notes on the map | `map_notes` | F |
| Galaxy map | 8 | scanner range | `overlay_scan_range` | F |
|  | 9 | range of the ships | `overlay_ship_range` | F |
|  | 10 | area each empire controls (#698) | `overlay_areas` | new |
|  | 11 | unexplored stars | `overlay_unexplored` | F |
|  | 12 | colonies per star | `overlay_colony_badges` | F |
|  | 13 | colonies that shrink, are full, grow | `overlay_colony_state` | F |
|  | 14 | turns still to build | `overlay_production` | F |
|  | 15 | ships per fleet | `overlay_fleet_ships` | F |
|  | 16 | arrival of fleets | `overlay_arrivals` | F |
|  | 17 | travel time of a fleet with an order | `overlay_order_turns` | F |
|  | 18 | where new ships go | `game_relocation_lines` | O |
| Lists and boxes | 19 | growth in the colonies list | `overlay_list_growth` | F |
|  | 20 | output in the colonies list | `overlay_list_net` | F |
|  | 21 | distances in the planets list | `overlay_distances` | F |
|  | 22 | figures of a fleet | `overlay_fleet_figures` | F |
|  | 23 | turns per research project | `overlay_research_turns` | F |
| Messages | 24 | message log | `message_log` | F |
|  | 25 | how many messages it keeps | `log_keep` | F |
|  | 26 | turn summary | `game_turn_summary` | O |
|  | 27 | only for serious messages | `game_serious_reports` | O |
|  | 28 | events as news | `game_event_news` | O |
| Leaders | 29 | technology a leader brings (#704) | `leaders_gifts` | - |
|  | 30 | names on their map | `leaders_map_names` | F |
|  | 31 | one leader in full | `leaders_card` | F |
| Battle | 32 | where a ship can move | `battle_moves` | B |
|  | 33 | shield sides | `battle_shields` | B |
|  | 34 | grid | `battle_grid` | B |
|  | 35 | the view follows the turn | `battle_follow` | new (#1096) |
|  | 36 | battle panel in tiles | `battle_tiles` | new (#1015) |
|  | 37 | weapons with numbers | `battle_numbers` | F |
|  | 38 | tiles of the battle panel: opens a page with the tiles of both sides, each own tile, tab or hidden, arrows for the order, and a small picture of the panel as it is now (#1099) | (opens a window) | new (#1015) |

46 rows, 7 headings: these 38, `natural_names`, `encyclopedia_still` (#2471) and `tech_tree_round` (#2412) after the encyclopedia, and `map_tax_rate`, `map_buttons`, `campaign_goals`, `research_chance` and `summary_settlers` ("Where a new setting goes").

### Accessibility

| Heading | Order | Setting | Key | Before |
|---|---|---|---|---|
| Colours | 1 | kind of colour blindness | `access_colour_sight` | F |
|  | 2 | signs beside the colours | `access_signs` | F |
|  | 3 | blue and orange lines | `access_line_colours` | F |
| Reading and rest | 4 | larger boxes | `access_large_boxes` | F |
|  | 5 | messages wait | `access_messages_stay` | F |
|  | 6 | calm pictures | `access_calm` | F |
|  | 7 | no fades | `access_no_fades` | F |
|  | 8 | epilepsy friendly | `access_epilepsy` | new (#2498) |

8 rows, 2 headings.

### Not on a page

| Key | Why |
|---|---|
| `mode` | which game starts; a start parameter does the same |
| `data_dir`, `save_dir` | folders, wrong ones lock the player out |
| `window_size`, `fullscreen` | in a window the row "resolution" sets the first; the second is the older form of `start_as` |
| `custom_rules`, `own_rules_1`, `own_rules_2`, `own_rules_3` | picked and stored in the rules window |
| `mods`, `rules_against_mods`, `data_language_told` | the program's memory of the window Mods, of rules set otherwise than a mod wants them, and of a notice shown once |
| `voice_volume` | does nothing: the game has no voices outside its films. The row comes back when it does something |
| `log_detailed`, `log_level`, `log_modules`, `log_size`, `log_files`, `log_small_size`, `log_small_files` | for bug reports, explained in [`../logging.md`](../logging.md) |
| `game_enemy_moves` | without effect, in the original too |
| `build_list` | the player's lists, changed with their own window |
| `game_last_slot`, `game_declined_states`, `game_load_folder`, `campaign_scripts_allowed`, `mod_panels_on`, `mod_orders_on`, `new_game_*`, `last_rules_classic`, `moved_settings`, `tip_wait_all_told`, `tutorial_offered`, `network_hint_read` | the program's memory |
| `ship_initiative` | a rule of each game in the Remake (#940), in the row "rule changes" |
| `battle_panel_own`, `battle_panel_target` | on the page that the row of the battle panel opens |
| `pointer_size`, `tutorial`, `tutorial_step`, `battle_specials`, `battle_crew`, `battle_ships_to_move`, `battle_target_systems`, `battle_target_weapons`, `battle_target_crew`, `battle_window_order` | of older versions, only read |

The rule options themselves (195 fixes, 81 changes, among them two ways of two rules each, four steps of one rule, six numbers of race picks and 42 steps of the eleven settings of the galaxy, the galaxy window) are listed in [`rule-options.md`](rule-options.md); they are saved with a
game, not in the file.

## Words: one thing, one word (#1936)

For the texts that the program and the website write themselves. Names that come from the player's game data stay as they are.

| Thing | German | English | Not |
|---|---|---|---|
| the people of an empire | Volk | race | Rasse |
| an empire the computer plays | Computergegner | computer player | Computerspieler |
| the machine | Computer | computer | Rechner |
| the whole map of stars | Galaxie | galaxy | Galaxis |
| what research goes into | Forschungsgebiet (the box on the map's panel: Forschungsfeld) | research field | |
| a turn of the game | Spielzug | turn | Zug |
| the turn of one ship in a battle | Zug | turn | |
| a fight | Kampf | battle | Schlacht (in a story it may stand) |
| a battle without the battle screen | berechneter Kampf | computed battle | Schnellkampf, automatischer, einfacher Kampf |
| the setting with Tactical Combat off | ohne taktische Kämpfe | without tactical battles | einfache Kämpfe |
| the Enter key | Enter | Enter | Eingabe |
| the file the program writes about itself | Logdatei | log file | Protokoll |
| the list of the game's messages | Protokoll, Meldungsprotokoll | message log | |
| the window where rules and repairs are switched | Fenster der Regeln | rules window | Menü der Korrekturen, Fehlermenü |
| weapons that fire at missiles and fighters | Punktabwehr | point defence | Nahabwehr |
| to take a leader into service | anheuern | hire | anwerben |
| one screen of the game | Bildschirm | screen | Schirm |
| the hole in space | Schwarzes Loch | black hole | schwarzes Loch |
| the peoples an empire is made of, as chosen at the start | Volk | race | people |
| a treaty with another empire | Vertrag (Bündnis, Nichtangriff, Handel, Forschung) | treaty (alliance, non-aggression pact, trade, research) | peace, "No attack" |
| the leader that speeds a fleet | Navigator | navigator | pilot (Fighter Pilot is another skill) |
| a repair of a fault of the original | Korrektur | bug fix | correction, mistake |
| a choice the player made himself | eigene Auswahl | custom (a choice of your own) | own choice |
| the points of a race of your own | Picks | picks | Punkte |
| what a colony builds next | Bauliste | build queue ("build list" is the Remake's template) | building list, building queue |
| taking a colony by mind | Gedankenkontrolle | mind control | take over the minds |
| what a planet's industry gives off | Verschmutzung | pollution | dirt |
| the date of the game | Sternzeit | stardate | star date |
| taking effect | gilt | applies, takes effect | counts, stays good |
| the spelling of English | | British (defence, armour, licence); names of the original stay | |
| money | the unit of the player's data: MC with German data, else BC (`ui::money_unit`); our texts write BC and it is put in when they are shown | | |

## Open

1. The owner compares the letters on large pictures; what changes is a number or a stroke in `menu_letters.cpp`.
2. French, Italian and Spanish words (the program speaks English and German).
