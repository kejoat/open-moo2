# The configuration file `openmoo2.ini` (#318)

Every setting that lasts stands in one text file, written at the first start with a comment for each setting. Change it
with any text editor while the program is closed, or change the settings in the game (F10 in the Remake).

## Where it is

1. The file named with `--settings FILE`.
2. The folder in the environment variable `OPENMOO2_CONFIG_DIR`.
3. Portable mode (`portable.txt` beside the program): the folder `userdata` beside the program.
4. **Next to the program**, when that folder can be written to. This is the usual place.
5. Otherwise the user's folder: `%APPDATA%\OpenMOO2` (Windows), `~/.config/OpenMOO2` (Linux),
   `~/Library/Application Support/OpenMOO2` (macOS). Examples: an installation for all users, an AppImage.

The small log beside it (`logs/openmoo2.log`, [`logging.md`](logging.md)) says at every start which file is in use and why.
Test runs have no configuration file unless one of the first two is given.

## Test runs

A run nobody sits in front of uses **none of the player's folders** (#556): no saves, no data folder, no configuration file, no `window.ini`,
no hall of fame, no log. It is one with `--headless`, `--frames`, `--input-script`, `--snap`, `--snap-at` or `--window-shot`, or with a
video driver that shows nothing (`SDL_VIDEO_DRIVER=dummy` or `offscreen`). Only folders you name are used: `--save-dir`, `--data` (or
`OPENMOO2_DATA_DIR`), `--settings` (or `OPENMOO2_CONFIG_DIR`), `--log-file`. The hall of fame lies beside the named configuration file.
`--import-screen` stops with an error when no data folder is named. A line in the log (`a test run ...`) says which folders are named.

## What wins

The command line, then the environment variables (`OPENMOO2_DATA_DIR`, `OPENMOO2_LOG`), then the file, then the default.
What the command line says is never written into the file.

## Good to know

- **An older `settings.ini`** (user's folder, or the folder of places 2 and 3) is taken over when `openmoo2.ini` is written
  for the first time. It stays where it is, unchanged, and is not read while `openmoo2.ini` is there.
- **Saving in the game** changes only the lines whose values change. Your comments, the order and lines the program does
  not know stay. Missing settings are added to their section with their comment.
- **A wrong value or name** gives a warning in the small log with file, line, name and the allowed values; that setting has
  its default.
- **Back to the defaults:** delete a line, or the file. An older `settings.ini` would then be taken over again; delete it too
  if you do not want that.
- **Classic** keeps the original's look: comforts, map information and accessibility are off there, whatever the file says
  ([`design/settings.md`](design/settings.md)).
- An update or an uninstallation of the program never changes or deletes the file.
- **Monitor, full screen, size and place of the window** are remembered by the program in its own small file `window.ini` in the
  user's folder ([`design/display.md`](design/display.md)). `start_as` and `window_size` here win over it.
- **`fullscreen = false`** in a file of an older version is the old default and is passed over; `fullscreen = true` still counts.
  The setting is now `start_as`.
- The hall of fame stays in the user's folder (place 5), so another copy of the program shows the same one.
- Command line only: switches for tests and for a single run (`openmoo2 --help`).

## The complete file

This is what the program writes at the first start, also printed by `openmoo2 --print-config`. A test compares both.

```ini
# OpenMOO2: all settings that last. Change them here or in the game (F10 in the Remake).
# A line is `name = value`; lines with # are comments. What the command line (openmoo2 --help) or an
# environment variable says wins over this file; what is missing here has its default.
# Wrong lines are named in the log and ignored. The program keeps your comments when it saves.

[program]
# The program itself: which game it starts and where its files are.

# Which game starts: remake = with fixes and comforts, classic = as the original. --modern and --classic win.
# Values: remake or classic. Default: remake. Example: mode = classic
mode = remake

# Language of the program's own windows; auto = as the game data. --language wins.
# Values: auto, en or de. Default: auto. Example: language = de
language = auto

# The folder with the imported game data; empty = the program's own folder. --data and OPENMOO2_DATA_DIR win.
# Values: a folder, or empty. Default: empty. Example: data_dir = D:\Games\OpenMOO2
data_dir =

# The folder of the saved games, never that of the original game; empty = the program's own folder. --save-dir
# wins.
# Values: a folder, or empty. Default: empty. Example: save_dir = D:\Games\OpenMOO2
save_dir =

# No videos at the start.
# Values: true or false. Default: false. Example: skip_intro = true
skip_intro = false

[window]
# The window and the picture.

# Size of the window in pixels; auto = as you left it, the first time as large as the screen allows. --window
# wins.
# Values: auto or WIDTHxHEIGHT. Default: auto. Example: window_size = 1280x960
window_size = auto

# How the game starts: auto = as you left it, on the same monitor; the first time in full screen, or in a
# window if window_size is set. F11 or Alt+Enter switches at any time. --fullscreen, --windowed and --window
# win.
# Values: auto, fullscreen or window. Default: auto. Example: start_as = window
start_as = auto

# Wait for the screen, so the picture does not tear. --vsync and --no-vsync win.
# Values: true or false. Default: true. Example: vsync = false
vsync = true

# The mouse pointer: that of the original game or of the system; auto = original in Classic, system in the
# Remake. --pointer wins.
# Values: auto, original or system. Default: auto. Example: pointer = original
pointer = auto

# Use the width of the window (wider map, stars around the other screens): crisp = whole pixel sizes where
# they nearly fill it, fill = always fill it, off = 640x480 with bars. Only in the Remake.
# Values: off, crisp or fill. Default: crisp. Example: widescreen = fill
widescreen = crisp

# Videos as large as the window allows, with their own proportions; false = the size of the original. Only in
# the Remake; --video-letterbox switches it on for one run.
# Values: true or false. Default: true. Example: video_letterbox = false
video_letterbox = true

# Speed of the fades between screens in percent of the original's; 0 = no fades. Only in the Remake.
# Values: 0 for no fades, or a whole number 25 to 400. Default: 100. Example: fade_speed = 200
fade_speed = 100

# Speed of blinking and animations in percent of the original's. Only in the Remake.
# Values: a whole number 25 to 400. Default: 100. Example: animation_speed = 150
animation_speed = 100

[sound]
# Volumes in percent, 0 = silent.

# Music.
# Values: a whole number 0 to 100. Default: 100. Example: music_volume = 40
music_volume = 100

# Sound effects and videos.
# Values: a whole number 0 to 100. Default: 100. Example: effects_volume = 80
effects_volume = 100

# Voices (kept for later: the game has none outside its videos).
# Values: a whole number 0 to 100. Default: 100. Example: voice_volume = 80
voice_volume = 100

[log]
# What the program writes down for bug reports (docs/logging.md). The small log with starts, exits and errors
# is always kept, in the folder logs beside this file.

# Also write the detailed log, logs/openmoo2-detail.log: every step with its values. Switch it on before you
# repeat a bug. --log-file FILE does the same.
# Values: true or false. Default: false. Example: log_detailed = true
log_detailed = false

# How much the detailed log holds: info = the steps you would recognise, debug = every order and result with
# its values, trace = every function (large). --log and OPENMOO2_LOG win.
# Values: trace, debug, info, warn, error or off. Default: debug. Example: log_level = trace
log_level = debug

# Other levels for single parts of the program (sim = rules and turns, app, ui, audio, content, platform ...),
# over log_level.
# Values: empty, or part=level with commas between them. Default: empty. Example: log_modules = sim=trace,
# ui=info
log_modules =

# Size of one file of the detailed log in MB; then a new one begins.
# Values: a whole number 1 to 100. Default: 10. Example: log_size = 20
log_size = 10

# How many files of the detailed log are kept; the oldest is deleted.
# Values: a whole number 1 to 20. Default: 5. Example: log_files = 3
log_files = 5

# The same for the small log: size of one file in MB.
# Values: a whole number 1 to 100. Default: 1. Example: log_small_size = 2
log_small_size = 1

# The same for the small log: number of files.
# Values: a whole number 1 to 20. Default: 3. Example: log_small_files = 5
log_small_files = 3

[saving]
# Automatic saves of the Remake, on top of those of the original.

# Save before the end of every turn, to an own file (AUTOSAVE) in the folder of the saved games.
# Values: true or false. Default: false. Example: auto_save_every_turn = true
auto_save_every_turn = false

# How many of these files are kept.
# Values: a whole number 1 to 10. Default: 1. Example: autosave_slots = 5
autosave_slots = 1

[map]
# Information on the galaxy map, the lists and the boxes. Only in the Remake; no rule or result changes.

# Galaxy map: how far your colonies can see.
# Values: true or false. Default: false. Example: overlay_scan_range = true
overlay_scan_range = false

# Galaxy map: number of your colonies at every star.
# Values: true or false. Default: false. Example: overlay_colony_badges = true
overlay_colony_badges = false

# Galaxy map: number of ships beside your fleets.
# Values: true or false. Default: false. Example: overlay_fleet_ships = true
overlay_fleet_ships = false

# Galaxy map: turns until your next fleet arrives at a star.
# Values: true or false. Default: false. Example: overlay_arrivals = true
overlay_arrivals = false

# Colonies list: population, maximum and growth under every name.
# Values: true or false. Default: false. Example: overlay_list_growth = true
overlay_list_growth = false

# Galaxy map: a question mark at every star you have not explored.
# Values: true or false. Default: false. Example: overlay_unexplored = true
overlay_unexplored = false

# Galaxy map: own stars where a colony shrinks, is full or grows.
# Values: true or false. Default: false. Example: overlay_colony_state = true
overlay_colony_state = false

# Galaxy map: how many turns the colonies of a star still build.
# Values: true or false. Default: false. Example: overlay_production = true
overlay_production = false

# Galaxy map: how many turns a fleet will need that has its order but has not left yet.
# Values: true or false. Default: false. Example: overlay_order_turns = true
overlay_order_turns = false

# Galaxy map: how far your ships can go from your colonies and those of your allies.
# Values: true or false. Default: false. Example: overlay_ship_range = true
overlay_ship_range = false

# Fleets screen: speed, range and command points of the shown fleet or of the selected ships.
# Values: true or false. Default: false. Example: overlay_fleet_figures = true
overlay_fleet_figures = false

# Research box: about how many turns every project takes.
# Values: true or false. Default: false. Example: overlay_research_turns = true
overlay_research_turns = false

# Colonies list: food, industry and research of every colony as numbers.
# Values: true or false. Default: false. Example: overlay_list_net = true
overlay_list_net = false

# Planets list: how far the nearest own colony is, in parsecs.
# Values: true or false. Default: false. Example: overlay_distances = true
overlay_distances = false

[comforts]
# Keys, windows and helpers. Only in the Remake; no rule or result changes.

# A key for every main screen; F1 shows the list of keys.
# Values: true or false. Default: true. Example: keys_screens = false
keys_screens = true

# Tab: the next colony that builds nothing. Shift + Tab: the next fleet without orders.
# Values: true or false. Default: true. Example: keys_idle = false
keys_idle = true

# F5 saves the game at once, F9 loads that save.
# Values: true or false. Default: true. Example: quick_save = false
quick_save = true

# Esc opens the game menu and F5 saves during a battle; the save goes on exactly there.
# Values: true or false. Default: true. Example: save_in_battle = false
save_in_battle = true

# The mouse wheel scrolls every list.
# Values: true or false. Default: true. Example: wheel_lists = false
wheel_lists = true

# Fleet panel and fleets screen: A all, N none, W able to fight, K one class, O to the last destination.
# Values: true or false. Default: true. Example: keys_fleets = false
keys_fleets = true

# Q on a colony, its build screen or the colonies list: your own build lists, also for new colonies.
# Values: true or false. Default: true. Example: build_lists = false
build_lists = true

# J on the galaxy map: type a name of a star, colony, fleet or leader and go there.
# Values: true or false. Default: true. Example: find_by_name = false
find_by_name = true

# H, or a button below a help box: technologies, buildings, ship parts, races and a technology tree.
# Values: true or false. Default: true. Example: encyclopedia = false
encyclopedia = true

# Your own sign and text at a star: B in the star's box; B on the map lists them.
# Values: true or false. Default: true. Example: map_notes = false
map_notes = true

# Fleet panel and fleets screen: E sends the marked warships from star to unexplored star.
# Values: true or false. Default: true. Example: scouts = false
scouts = true

# A rough estimate of a battle from what you know, where the attack is chosen and in the fleet panel.
# Values: true or false. Default: false. Example: battle_forecast = true
battle_forecast = false

# U on the map, a colony or the colonies list takes back the last order of the turn.
# Values: true or false. Default: true. Example: undo_orders = false
undo_orders = true

# Records the game in its save; V on the map plays it again, only to watch.
# Values: true or false. Default: true. Example: replays = false
replays = true

# Ask before a turn ends while a colony builds nothing or no research is chosen.
# Values: true or false. Default: true. Example: turn_warning = false
turn_warning = true

# Explain a picture without a text when the pointer rests on it.
# Values: true or false. Default: true. Example: tooltips = false
tooltips = true

# A short guided game, one step at a time; switching it on starts at the first step.
# Values: true or false. Default: false. Example: tutorial = true
tutorial = false

# The zoomed galaxy map scrolls while the pointer touches the edge of the window.
# Values: true or false. Default: false. Example: edge_scroll = true
edge_scroll = false

# The wheel zooms the galaxy map smoothly to the pointer, without steps and closer than before.
# Values: true or false. Default: false. Example: seamless_zoom = true
seamless_zoom = false

# Wide window: damage of a shot, of all shots and the chance to hit beside the weapons.
# Values: true or false. Default: true. Example: battle_numbers = false
battle_numbers = true

# Wide window: the special systems of your ship stand beside its weapons.
# Values: true or false. Default: true. Example: battle_specials = false
battle_specials = true

# Wide window: attack, defense, evasion and marines of your ship.
# Values: true or false. Default: true. Example: battle_crew = false
battle_crew = true

# Wide window: your ships that still have their turn; a click chooses one.
# Values: true or false. Default: true. Example: battle_ships_to_move = false
battle_ships_to_move = true

# Wide window: shields, armor, structure and distance of the ship under the pointer.
# Values: true or false. Default: true. Example: battle_target_systems = false
battle_target_systems = true

# Wide window: the weapons of the ship under the pointer.
# Values: true or false. Default: true. Example: battle_target_weapons = false
battle_target_weapons = true

# Wide window: attack, defense, evasion and marines of the ship under the pointer.
# Values: true or false. Default: true. Example: battle_target_crew = false
battle_target_crew = true

# The pointer does not find a cloaked enemy ship, so nothing tells its name.
# Values: true or false. Default: true. Example: battle_hide_cloaked = false
battle_hide_cloaked = true

# Leaders screen, wide window: your colonies and their leaders by name on the star map. Also its key N.
# Values: true or false. Default: true. Example: leaders_map_names = false
leaders_map_names = true

# Leaders screen, very wide window: one leader in full, with what every skill does. Also its key K.
# Values: true or false. Default: true. Example: leaders_card = false
leaders_card = true

# M opens the messages of the last turns, newest first; a click goes to the place.
# Values: true or false. Default: true. Example: message_log = false
message_log = true

# Shift + T ends turns one after the other until something wants you; any key or click stops it.
# Values: true or false. Default: true. Example: run_turns = false
run_turns = true

# Running turns stops when one of your ships has arrived at a star.
# Values: true or false. Default: true. Example: stop_arrivals = false
stop_arrivals = true

# Running turns stops when a fleet of another empire is new at a star with your colony.
# Values: true or false. Default: true. Example: stop_fleets = false
stop_fleets = true

# Running turns stops after a battle, a lost colony or lost ships.
# Values: true or false. Default: true. Example: stop_battles = false
stop_battles = true

# Running turns stops when another empire speaks to you or a treaty changes.
# Values: true or false. Default: true. Example: stop_diplomacy = false
stop_diplomacy = true

# Running turns stops when a leader reaches a new level, is dismissed or joins you.
# Values: true or false. Default: true. Example: stop_leaders = false
stop_leaders = true

# Running turns stops when your spies or those of others report something.
# Values: true or false. Default: true. Example: stop_spies = false
stop_spies = true

# Running turns stops at a random event, a monster or a wave of invaders.
# Values: true or false. Default: true. Example: stop_events = false
stop_events = true

# Running turns stops when the turn summary would open by itself.
# Values: true or false. Default: true. Example: stop_summary = false
stop_summary = true

# How many messages the message log (M) keeps.
# Values: a whole number 50 to 2000. Default: 500. Example: log_keep = 1000
log_keep = 500

# The most turns one run of turns (Shift + T) takes.
# Values: a whole number 1 to 100. Default: 20. Example: run_limit = 50
run_limit = 20

[accessibility]
# Easier to see. Only in the Remake.

# Help for colour blindness. red_green sets access_signs and access_line_colours, blue_yellow and none (no
# colours at all) set access_signs, whatever those lines say; with normal and own they count.
# Values: normal, red_green, blue_yellow, none or own. Default: normal. Example: access_colour_sight =
# red_green
access_colour_sight = normal

# A shape for every empire and a letter for every star class; dashed lines for what is not yours.
# Values: true or false. Default: false. Example: access_signs = true
access_signs = false

# Lines and marks in blue and orange instead of green and red.
# Values: true or false. Default: false. Example: access_line_colours = true
access_line_colours = false

# Small boxes and help texts at double size where the picture has room for them.
# Values: true or false. Default: false. Example: access_large_boxes = true
access_large_boxes = false

# A message such as "Game saved" stays until you press a key or click.
# Values: true or false. Default: false. Example: access_messages_stay = true
access_messages_stay = false

# Highlights and warnings no longer blink or pulse; they stay lit.
# Values: true or false. Default: false. Example: access_calm = true
access_calm = false

# Screens change at once, without fading out and in.
# Values: true or false. Default: false. Example: access_no_fades = true
access_no_fades = false

[keys]
# Your own keys, only in the Remake: one or two keys with a comma between them, or none. A key is a letter, a
# digit, one of + - , . /, F1 to F9, Tab or Space, also with Shift+ before it. The lines show the program's
# own keys; remove the # to change one.

# List of keys
#key_help = F1, none

# Colonies
#key_colonies = C, F2

# Planets
#key_planets = P, F3

# Fleets
#key_fleets = F, F4

# Leaders
#key_leaders = L, F6

# Races
#key_races = R, F7

# Information
#key_info = I, none

# Research
#key_research = S, F8

# Ship design
#key_design = D, none

# End the turn
#key_end_turn = T, none

# Run turns
#key_run_turns = Shift+T, none

# Message log
#key_messages = M, none

# Find by name
#key_find = J, none

# Notes on the map
#key_notes = B, none

# Save, load, quit
#key_game_menu = G, none

# Next idle colony
#key_next_colony = Tab, none

# Next idle fleet
#key_next_fleet = Shift+Tab, none

# Zoom in
#key_map_closer = +, none

# Zoom out
#key_map_farther = -, none

# Quick save
#key_quick_save = F5, none

# Quick load
#key_quick_load = F9, none

# Fleet: mark all
#key_fleet_all = A, none

# Fleet: mark none
#key_fleet_none = N, none

# Fleet: armed ships
#key_fleet_armed = W, none

# Fleet: one class
#key_fleet_class = K, none

# Fleet: last destination
#key_fleet_again = O, none

# Fleet: explore by itself
#key_explore = E, none

# Build lists
#key_build_lists = Q, none

# Take back an order
#key_undo = U, none

# Watch the game again
#key_replay = V, none

# Encyclopedia
#key_encyclopedia = H, none

[original]
# The switches of the original's own settings page (GAME menu), in both modes.

# The reports after the end of a turn.
# Values: true or false. Default: true. Example: game_turn_summary = false
game_turn_summary = true

# Stop at every turn; false = turns in which nothing happens follow each other.
# Values: true or false. Default: true. Example: game_turn_wait = false
game_turn_wait = true

# Show the moves of others; without effect, as in the original.
# Values: true or false. Default: false. Example: game_enemy_moves = true
game_enemy_moves = false

# The box of a star system and the fleet box grow when they open.
# Values: true or false. Default: false. Example: game_expanding_help = true
game_expanding_help = false

# A fleet box opens with all its ships chosen.
# Values: true or false. Default: true. Example: game_auto_select_ships = false
game_auto_select_ships = true

# Animated scenes: landing, audience, council, news.
# Values: true or false. Default: true. Example: game_animations = false
game_animations = true

# A click on a star with an own colony opens the colony at once.
# Values: true or false. Default: false. Example: game_auto_select_colony = true
game_auto_select_colony = false

# Lines from stars that send their new ships elsewhere.
# Values: true or false. Default: true. Example: game_relocation_lines = false
game_relocation_lines = true

# Random events as news; false = only a text box.
# Values: true or false. Default: true. Example: game_event_news = false
game_event_news = true

# Trade goods and housing leave a build list that gets something else to build.
# Values: true or false. Default: false. Example: game_drop_endless_items = true
game_drop_endless_items = false

# Save the game to slot 10 before the end of every 4th turn.
# Values: true or false. Default: true. Example: game_auto_save = false
game_auto_save = true

# The turn summary opens for serious messages only.
# Values: true or false. Default: false. Example: game_serious_reports = true
game_serious_reports = false

# Tactical battles: the ships of both sides act in falling initiative. This one changes battles.
# Values: true or false. Default: false. Example: ship_initiative = true
ship_initiative = false

[monitor]
# The look of an old monitor, in both modes. Only the finished picture changes; needs a graphics card.

# The look: a ready one, or own = the five values below. --monitor-look wins.
# Values: off, light, strong or own. Default: off. Example: monitor_look = light
monitor_look = off

# Dark gaps between the rows of the picture, in percent.
# Values: a whole number 0 to 100. Default: 30. Example: monitor_scanlines = 50
monitor_scanlines = 30

# Colour stripes of the screen, in percent.
# Values: a whole number 0 to 100. Default: 0. Example: monitor_stripes = 50
monitor_stripes = 0

# Bright parts glow into their surroundings, in percent.
# Values: a whole number 0 to 100. Default: 20. Example: monitor_glow = 50
monitor_glow = 20

# Darker corners and edges, in percent.
# Values: a whole number 0 to 100. Default: 20. Example: monitor_corners = 50
monitor_corners = 20

# The picture bulges like a tube, in percent.
# Values: a whole number 0 to 100. Default: 0. Example: monitor_curve = 50
monitor_curve = 0

[build_lists]
# Your build lists. Easier to change in the game (Q on a colony).

# One line per list, at most 30: the new colonies that get it by themselves | what to build, in order | its
# name.
# Values: none, every, rich or poor | building numbers, trade, housing | a name.
#build_list = every | 1 2 housing | My list

[remembered]
# Written by the program: what it remembers from the last time.

# The save slot used last; 0 = none.
# Values: a whole number 0 to 10. Default: 0. Example: game_last_slot = 3
game_last_slot = 0

# Fast animations in tactical battles, as the last battle left them.
# Values: true or false. Default: false. Example: battle_fast = true
battle_fast = false

# Show where a ship can move.
# Values: true or false. Default: false. Example: battle_moves = true
battle_moves = false

# Ships stop before a missile hits them. This also counts in battles fought with AUTO.
# Values: true or false. Default: true. Example: battle_missile_warning = false
battle_missile_warning = true

# Show the shield sides of the ships.
# Values: true or false. Default: false. Example: battle_shields = true
battle_shields = false

# Show the grid.
# Values: true or false. Default: false. Example: battle_grid = true
battle_grid = false

# The rule options of your last new Classic game, offered again in the Rules window. No line = nothing
# remembered, an empty value = none chosen.
# Values: rule option ids with commas between them.
#last_rules_classic =

# The rule options of your last new Remake game, offered again in the Rules window. No line = nothing
# remembered, an empty value = none chosen.
# Values: rule option ids with commas between them.
#last_rules_remake =

# Whether the tutorial was offered at the first start.
# Values: true or false. Default: false. Example: tutorial_offered = true
tutorial_offered = false

# The step the tutorial stands at.
# Values: a whole number 0 to 9. Default: 0. Example: tutorial_step = 2
tutorial_step = 0
```
