# The configuration file `openmoo2.ini` (#318)

Every setting that lasts stands in one text file, written at the first start with an explanation of each setting. Change it
with any text editor while the program is closed, or change the settings in the game (F10 in the Remake).

**The file shows what you have changed** (#1060). Its first lines explain that, too:

| Line | Means |
|---|---|
| `#music_volume = auto` | you have not changed it; this is the default, and a newer version may bring a better one |
| `music_volume = 40` | your own choice; it stays, whatever a newer version brings |
| `## Music.` | an explanation of the program, with the default of every setting; it is written anew, so write nothing there |
| `; quieter at night` or `# quieter at night` | your own note, on a line of its own, never behind a value; it stays |

To change a setting by hand, take the `#` away and write your value; it counts from the next start. To go back to the default, delete
your line: the program writes the line with the `#` again. A `#` before your line does the same, but the line stays, and the notice
below names it.

Save the file as UTF-8. UTF-16 with a byte order mark ("Unicode") is read too (#669). On Windows a line that is no UTF-8 is read in the
old encoding of that Windows ("ANSI", Windows-1252 in Western Europe), and the log names the first one (#1045); on other
systems it counts as it is, as the name of a folder does there. Before the program changes such a file it keeps the old
one as `openmoo2-old.ini`. A file that is no text at all (zero bytes after a power failure, UTF-16 without its mark) or larger
than 16 MB is kept the same way and replaced by a whole new one. Until then the defaults count, as for an empty file, and the
Remake says so at the start and on the import screen (#1727).

The program changes only the settings that were changed in it since its start. So what you or a second program change in the
file meanwhile stays, and so does a file that another program (a virus scanner, a backup) held while the game started: the
defaults count for that run, the Remake says so, and your settings are there again at the next start (#1113,
[`design/held-files.md`](design/held-files.md)).

A line that is not understood does no harm: its default counts, and the log names the line. The same holds for a value of yours
that still has its `#` in front. In the Remake a notice after the start says it, too, once for each change of such lines (`settings-notice.txt` beside the hall of fame remembers it;
#1092).

The sections follow the pages of the options: `[graphics]`, `[sound]`, `[gameplay]`, `[controls]`, `[interface]`,
`[accessibility]`; then what is on no page: `[program]` (which game starts, folders), `[log]` and `[remembered]`. Small headings
(`## --- Window ---`) divide a section. A setting counts in any section, so nothing breaks when you move a line; the next time the
program writes the file the line is back in its section.

## Where it is

1. The file named with `--settings FILE`.
2. The folder in the environment variable `OPENMOO2_CONFIG_DIR`.
3. Portable mode (`portable.txt` beside the program, on Linux beside the AppImage): the folder `userdata` beside it.
4. **Next to the program**, when that folder can be written to. This is the usual place. A full disk changes nothing about that (#1528); settings of an older place that cannot be taken over for want of room count for this run and are taken over as soon as there is room.
5. Otherwise the user's folder: `%APPDATA%\OpenMOO2` (Windows), `~/.config/OpenMOO2` (Linux),
   `~/Library/Application Support/OpenMOO2` (macOS). Examples: an installation for all users, an AppImage.
   A new player begins with the default settings there, also when somebody has started the program as administrator before and a file lies beside
   the program: an ordinary start cannot change that one, so it does not count (#1345). It stays as it is, and the small log names it at every
   start. Were those settings yours? Close the program and copy that file into your folder, over the new one.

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

- **The file may be a link,** for example to one in a synchronised folder: the link stays, and the file it names is written.
- **A file of an older version** is written anew once, at the first start. There every setting stood without a `#`. A line with the default of
  the version that wrote it (its explanation names it) gets the `#` and today's default; every other value is yours and stays. Six
  defaults are for new players only: who has a file already keeps `widescreen = crisp`, `run_turns = true`, `battle_wait_all = true`,
  `music_volume = 100`, `effects_volume = 100` and `data_language_told = false`. Your notes, your build lists and lines the program does not
  know stay: a note goes with the setting below it, an unknown line with the setting above it, sections of your own stand at the end.
- **A note of yours with `##`** becomes one with `# ##`, so it stays. Words you write into an explanation of the program can go at any
  start: it writes its explanations anew.
- **A file without any explanation counts as one of an older version**, so its picture is `widescreen = crisp`, and the keys for
  "Run turns" and "All ships wait" are on, when it does not say otherwise.
  Leave the first line of the file in it when you tidy it up.
- **The old file** stays beside the new one as `openmoo2-old.ini`. No copy is ever written over: the next one is `openmoo2-old-2.ini`, then
  `-old-3` and so on. You can delete them.
- **After an update** the first start brings the explanations and the defaults behind the `#` up to date, and new settings appear. When that cannot
  be done safely (write-protected, no plain text, a line would get lost), the file stays as it is, all your settings count, and the small log says why.
- **An older program** reads the new file too: your own choices count there, for the rest it takes its own defaults. When it saves, it writes every setting
  into the file without a `#`. The newer program knows such lines and takes them out again; what you have changed in the older one stays,
  also a window of the battle's panel that only the older one has: its tile is hidden here. The small log names a line that is taken out though
  its value is not today's default. A block you copy from an older version's file looks the same: copy only the line `name = value`.
- **An older `settings.ini`** (user's folder, or the folder of places 2 and 3) is taken over, with your comments, when `openmoo2.ini` is
  written for the first time. It stays where it is, unchanged, and is not read while `openmoo2.ini` is there.
- **Saving in the game** writes the whole file anew: your choices, your notes and the lines the program does not know stay, everything
  else is that of this version. A setting you put back to its default in the game, or with "Default" on its page, gets its `#` again (your own keys: when you delete the line). A default you typed
  yourself without a `#` counts as your choice and stays until you do that.
- **A wrong value or name** gives a warning in the small log with file, line, name and the allowed values; that setting has
  its default.
- **Back to the defaults:** delete your line, or the file. An older `settings.ini` would then be taken over again; delete it too
  if you do not want that.
- **Classic** keeps the original's look: comforts, map information and accessibility are off there, whatever the file says
  ([`design/settings.md`](design/settings.md)).
- Installing an update or removing the program never changes or deletes the file.
- **Monitor, full screen, resolution, size and place of the window** are remembered by the program in its own small file `window.ini` in the
  user's folder ([`design/display.md`](design/display.md)). `start_as`, `monitor`, `resolution` and `window_size` here win over it unless they
  say `auto`. What you choose in the settings (F10) counts at the next start in any case: a line that names a value gets the new one.
- **Rules and bug fixes** are chosen in the Rules window before a new game and are kept in its save. The lines `last_rules_...` only fill in that
  window for the next new game; the explanation above them lists every id. `recommended` stays recommended after an update, with the new repairs; an
  own choice stays as it is, and the window says when there is something new. A short list written by hand counts as changes to `recommended`
  (`-ID` takes one out, `ID` adds one); with `none` in it, only the rules you name are on.
- **`fullscreen = false`** in a file of an older version is the old default and goes; `fullscreen = true` stays and counts.
  The setting is now `start_as`.
- **Not in this file**, because it is no setting: the place of the window and whether it is maximized (`window.ini`), the hall of fame
  (`HOF.M2` of Classic, `HOF-REMAKE.M2` of the Remake), the custom race used last (`last-race.txt`), which wrong lines you have been told of (`settings-notice.txt`) and the result of the check of your game data (`edition-check.cache`), all in the user's folder (place 5), so another copy of the
  program shows the same; notes on the map, the message log and the rules of a game, which are in its save.
- Command line only: switches for tests and for a single run (`openmoo2 --help`).

## The complete file

This is what the program writes at the first start, also printed by `openmoo2 --print-config`. A test compares both.

```ini
## OpenMOO2: the settings of the game. You can change them in the game (F10 in the Remake) or here.
##
## HOW THIS FILE WORKS
##   #music_volume = auto  One # in front: you have not changed this setting. The default counts, and when a
##                         newer version has a better default, you get it by itself.
##   music_volume = 40     No # in front: this is your own choice. It stays, also in newer versions.
##
## To change a setting: take the # away, write your value behind the = and save the file. It counts from the
## next start of the game. Above each setting you find what it does, the values it can have and its default.
## To go back to the default: delete your line. The game writes the line with the # again.
##
## Lines with ## are explanations. The game writes them anew, so do not write into them.
## Your own notes stay with their setting. Give each a line of its own that begins with ; or one #, never
## write it behind a value. Like this:
##   ; quieter at night
##
## When a new version has to write this file in a new form, it first keeps the old one beside it as
## openmoo2-old.ini, the next time as openmoo2-old-2.ini and so on. It never writes over such a copy.
## A line the game does not understand does nothing; the game names it in its log. What you write behind
## openmoo2 on the command line (see openmoo2 --help) counts more than this file.

[graphics]
## The window, the picture and the films.

## --- Window ---
## auto = as you left the window; the program remembers that in its own small file window.ini. Another value
## here counts at every start; if you then choose something else in the settings (F10), it is written here.

## How the game starts: auto = as you left it, on the same monitor; the first time in full screen, or in a
## window if window_size is set. F11 or Alt+Enter switches at any time. --fullscreen, --windowed and --window
## win.
## Values: auto, fullscreen or window. Default: auto. Example: start_as = window
#start_as = auto

## The monitor that shows the game; main = the system's main monitor. A name is that of the settings (F10), its
## beginning is enough. #2 behind it, or alone, takes the second one from the left. One that is not there
## counts as auto.
## Values: auto, main, a name, or # and a number. Default: auto. Example: monitor = main
#monitor = auto

## Resolution of the picture in full screen. A smaller one than the monitor's own is enlarged, the desktop
## stays as it is. One that does not fit the monitor, or is below 640x480, counts as the monitor's own.
## Values: auto or WIDTHxHEIGHT. Default: auto. Example: resolution = 1920x1080
## Only in the Remake.
#resolution = auto

## Size of the window in pixels; auto = as you left it, the first time as large as the screen allows. --window
## wins.
## Values: auto or WIDTHxHEIGHT. Default: auto. Example: window_size = 1280x960
#window_size = auto

## Use the whole window (wider and higher map, longer lists): crisp = whole pixel sizes and more rows where
## that is possible, fill = always the original's 480 rows, larger and a little softer, off = 640x480 with
## bars. 16:9, 21:9 and 32:9 = as fill, but always in that shape, with bars where the monitor has another one.
## Values: off, crisp, fill, 16:9, 21:9 or 32:9. Default: fill. Example: widescreen = crisp
## Only in the Remake.
#widescreen = fill

## Size of the galaxy map, the battles and the long lists: window pixels for each dot of the game. Smaller =
## you see more of them, with smaller letters; auto = as large as possible, like all other screens. A number
## that does not fit the window counts as the nearest one that does. Not with widescreen = off.
## Values: auto, or a whole number 1 to 16. Default: auto. Example: picture_size = 2
## Only in the Remake.
#picture_size = auto

## Wait for the screen, so the picture does not tear. --vsync and --no-vsync win.
## Values: true or false. Default: true. Example: vsync = false
#vsync = true

## --- Movement ---

## Speed of the fades between screens in percent of the original's; 0 = no fades.
## Values: 0 for no fades, or a whole number 25 to 400. Default: 100. Example: fade_speed = 200
## Only in the Remake.
#fade_speed = 100

## Speed of blinking and animations in percent of the original's.
## Values: a whole number 25 to 400. Default: 100. Example: animation_speed = 150
## Only in the Remake.
#animation_speed = 100

## Animated scenes: landing, audience, council, news.
## Values: true or false. Default: true. Example: game_animations = false
#game_animations = true

## The box of a star system and the fleet box grow when they open.
## Values: true or false. Default: false. Example: game_expanding_help = true
#game_expanding_help = false

## --- Films ---

## Videos as large as the window allows, with their own proportions; false = the size of the original.
## --video-letterbox switches it on for one run.
## Values: true or false. Default: true. Example: video_letterbox = false
## Only in the Remake.
#video_letterbox = true

## No videos at the start.
## Values: true or false. Default: false. Example: skip_intro = true
#skip_intro = false

## --- Old monitor ---
## The look of an old monitor, in both modes. Only the finished picture changes; needs a graphics card.

## The look: a ready one, or own = the six values below. --monitor-look wins.
## Values: off, light, strong or own. Default: off. Example: monitor_look = light
#monitor_look = off

## Dark gaps between the rows of the picture, in percent.
## Values: a whole number 0 to 100. Default: 30. Example: monitor_scanlines = 50
#monitor_scanlines = 30

## Colour stripes of the screen, in percent.
## Values: a whole number 0 to 100. Default: 0. Example: monitor_stripes = 50
#monitor_stripes = 0

## Bright parts glow into their surroundings, in percent.
## Values: a whole number 0 to 100. Default: 20. Example: monitor_glow = 50
#monitor_glow = 20

## Darker corners and edges, in percent.
## Values: a whole number 0 to 100. Default: 20. Example: monitor_corners = 50
#monitor_corners = 20

## The picture bulges like a tube, in percent.
## Values: a whole number 0 to 100. Default: 0. Example: monitor_curve = 50
#monitor_curve = 0

## Cooler, more neutral colours, in percent; 0 = the plain ones.
## Values: a whole number 0 to 100. Default: 0. Example: monitor_tone = 50
#monitor_tone = 0

## --- Pictures ---

## Council, audience, news and invaders in your own pictures (PNG, JPEG, WebP ...), if any are in the folder
## 'pictures' beside the saves.
## Values: true or false. Default: true. Example: own_pictures = false
## Only in the Remake.
#own_pictures = true

## The words on the buttons of the game menu (GAME on the galaxy map) in another lettering with clearer edges. Off
## = the usual one, like that of the original.
## Values: true or false. Default: false. Example: different_text = true
## Only in the Remake.
#different_text = false

[sound]
## Volumes in percent, 0 = silent; auto = 100 in the Remake, 50 in Classic as in the original.

## --- Volume ---

## Everything together; each volume below counts within it.
## Values: a whole number 0 to 100. Default: 100. Example: master_volume = 60
## Only in the Remake.
#master_volume = 100

## Music.
## Values: auto, or a whole number 0 to 100. Default: auto. Example: music_volume = 40
#music_volume = auto

## Sound effects; in Classic also clicks and videos.
## Values: auto, or a whole number 0 to 100. Default: auto. Example: effects_volume = 80
#effects_volume = auto

## Clicks on buttons, lists and the map; auto = as loud as the effects.
## Values: auto, or a whole number 0 to 100. Default: auto. Example: clicks_volume = 30
## Only in the Remake.
#clicks_volume = auto

## The sound of the videos; auto = as loud as the effects.
## Values: auto, or a whole number 0 to 100. Default: auto. Example: films_volume = 70
## Only in the Remake.
#films_volume = auto

## Silent while you work in another window or the game is minimised.
## Values: true or false. Default: false. Example: background_mute = true
## Only in the Remake.
#background_mute = false

## Voices (kept for later: the game has none outside its videos).
## Values: a whole number 0 to 100. Default: 100. Example: voice_volume = 80
#voice_volume = 100

## --- Music ---

## The music of the everyday screens: original = its three pieces, all = every piece of the game in a mixed
## order. Battles, talks and other scenes keep their own.
## Values: original or all. Default: original. Example: music_choice = all
## Only in the Remake.
#music_choice = original

## When the music changes, the new piece comes up while the old one goes down; false = one after the other, as
## in the original.
## Values: true or false. Default: false. Example: music_crossfade = true
## Only in the Remake.
#music_crossfade = false

## The music gets quieter for a moment when something blows up, a ship is boarded or a new turn is called.
## Values: true or false. Default: false. Example: music_ducking = true
## Only in the Remake.
#music_ducking = false

## --- Output ---

## The device that plays the sound, by its full name in the system. Easiest is to choose it in the settings
## (F10), which write the name here; auto = the system's default, also as long as the named one is not there.
## Values: auto or a name. Default: auto. Example: sound_device = Headphones
## Only in the Remake.
#sound_device = auto

## What you listen with; the sounds of sound_places come from there. auto = as many speakers as the device has.
## headphones = around your head, the right choice for headphones. The spatial sound of Windows (Windows Sonic,
## Dolby Atmos) may stay on for other games; if a battle sounds hollow or far away, switch it off for this one.
## Switch surround effects of the sound card's own software off. 5.1 and 7.1 = around you, blasts also from the
## speaker for deep sounds; a device with fewer speakers plays what it has. While the spatial sound is on,
## Windows reports only two channels: then there is no 5.1 or 7.1.
## Values: auto, stereo, headphones, 5.1 or 7.1. Default: auto. Example: speakers = headphones
## Only in the Remake.
#speakers = auto

## With 5.1 or 7.1 speakers the music also comes softly from behind. In front it stays as it is; films and
## clicks stay in front.
## Values: true or false. Default: false. Example: music_rear = true
## Only in the Remake.
#music_rear = false

## In battles by hand and on the ground a sound comes from where it happens: left, right, and quieter outside
## the picture; false = from the middle, as in the original.
## Values: true or false. Default: true. Example: sound_places = false
## Only in the Remake.
#sound_places = true

## The echo of the room you are in: short on the bridge (map, battles), long in the hall of the council and in
## talks, faint on a planet. Music and films have none.
## Values: off, subtle or full. Default: off. Example: room_sound = subtle
## Only in the Remake.
#room_sound = off

## Music and effects smoother and with less hiss: the old 8 bit sounds are worked out anew with 48,000 samples
## a second. false = as recorded.
## Values: true or false. Default: false. Example: clean_sound = true
## Only in the Remake.
#clean_sound = false

## WAV, FLAC and OGG files take the place of music and sounds: from mods, and from the folder 'own-sounds'
## beside the saves.
## Values: true or false. Default: true. Example: own_sounds = false
## Only in the Remake.
#own_sounds = true

[gameplay]
## Rules, battles, saving, the end of the turn and helpers.

## --- Rules ---
## The rules and bug fixes are chosen in the Rules window before a new game. A game keeps its rules in its
## save; the lines here only fill in the window for the next new game.
## The ids: fix. = a mistake of the original is repaired, opt. = the rules change (only in the Remake).
## Recommended in the Remake: every fix. but those with a -, and the opt. with a *. Recommended in Classic: the
## fix. with a *.
## Of the opt.galaxy. ids some exclude each other (more or fewer planets); the window of the galaxy settings
## shows which.
## The list is that of the version that wrote it; openmoo2 --print-config prints the newest.
##    fix.ai.better_shield: An old shield counts less, not a better one
##    fix.ai.character_picks: Characters fit the race picks
##    fix.ai.colony_worth_flags: Computer players rate colonies by their own race
##    fix.ai.design_rival: Computer players arm against empires they know
##    fix.ai.fighter_space: Fighters take the space they need
##    fix.ai.heavy_mount: Heavy mounts only where they are allowed
##    fix.ai.plan_owner: No war over a planet you lost
##    fix.ai.revenge_plan: A plan of revenge is not forgotten
##    fix.ai.secret_attacks: Secret attacks also after the first
##    fix.ai.settlers_when_behind: Small computer empires go on settling
##  - fix.ai.ships_on_order: Ships on order count for the plan
##    fix.ai.shortage_as_wealth: A shortage does not count as wealth
##    fix.ai.spy_groups: No group of spies is lost on the way
##    fix.ai.spy_targets: Good spy defence does not draw spies
##    fix.ai.strong_ships: Very strong ships count in full
##  * fix.colony.base_needs_place: Settlement base only with a free planet
##  * fix.colony.bought_item_locked: Nothing goes before a bought item
##    fix.colony.conquered_purchase: No bought production for a conqueror
##  - fix.colony.foreign_outpost_safe: No settling on a foreign outpost
##  - fix.colony.garrison_limit: Trained troops stay in a full colony
##    fix.colony.lost_refit_officer: Leader of a ship lost with its yard is free
##    fix.colony.refit_taken_back: Cancelled refit keeps the ship
##  * fix.colony.repeat_cancel_after_purchase: No money from cancelled repeats
##  * fix.colony.settler_job_check: Settlers farm where there are fields
##    fix.colony.spy_without_room: Spy without room
##  * fix.combat.battle_signs: Signs in battle tell the truth
##    fix.combat.black_hole_retreat: No retreat out of a black hole
##    fix.combat.board_once: One boarding a turn
##  - fix.combat.bombing_loads: Bombing drops every bomb
##    fix.combat.broken_cloak: A broken cloak hides no ship
##    fix.combat.broken_weapon_fires: Broken weapons do not fire
##    fix.combat.capture_crew: Crew experience counts in a capture
##    fix.combat.captured_carrier_fighters: Fighters of a captured ship stay loyal
##    fix.combat.captured_retreat: A captured ship does not retreat
##    fix.combat.captured_ship_rests: A captured ship takes no orders
##    fix.combat.damage_quirks: Combat damage slips
##    fix.combat.defence_range_at_moment: Defensive fire at the real distance
##    fix.combat.explosion_draws: Combat effects use no random numbers
##    fix.combat.fast_ships_without_drive: Fast ships fight without a drive
##    fix.combat.fighter_aim_point: Fighters strike alike from every side
##    fix.combat.fighter_beam_maximum: Fighter beams keep their maximum
##    fix.combat.fighters_own_target: Fighters stay with their missiles
##    fix.combat.fighters_reload: Every fighter that comes home counts
##    fix.combat.fled_ship_saved: A ship that got away is not lost
##    fix.combat.frozen_ship_out: Frozen ships are out of the battle
##    fix.combat.guardian_must_fall: The guardian must really fall
##    fix.combat.hidden_ship_untouchable: Fully hidden ships are out of reach
##  * fix.combat.immobile_ship_end: Battle end with a ship that cannot move
##    fix.combat.initiative_fraction: Ship initiative counts all of the attack
##    fix.combat.jump_breaks_beam: A jump ends a holding beam
##    fix.combat.jump_reach: Jump reaches 20 squares
##    fix.combat.keep_target: Strong ships stay with their target
##    fix.combat.last_ship_ends_turn: T ends the last ship's turn, too
##    fix.combat.lost_colony_retreat: Ships leave a colony that is gone
##    fix.combat.minefield_winner: Whoever survives a minefield can win
##    fix.combat.missile_field_share: The missile field stops half
##    fix.combat.modes_hold_fire: No shot with SCAN or BOARD
##  * fix.combat.out_of_range_reads: Ground battery shots are not lost
##    fix.combat.planet_range: Same distance to a planet on all sides
##    fix.combat.point_defence_off: Point defence can be switched off
##    fix.combat.raid_last_system: Raids reach the last system
##    fix.combat.repaired_parts_work: Repaired parts work again
##    fix.combat.screen_independent_rules: Combat rules independent of the screen
##    fix.combat.ship_without_shots: Unarmed ships are not passed over
##    fix.combat.ships_on_the_map: All ships stand on the battlefield
##    fix.combat.sphere_reach: Aim and blast of sphere weapons
##    fix.combat.strong_volleys: Very heavy volleys count in full
##    fix.combat.system_exact_damage: Devices break at their last point
##    fix.combat.turn_missile_warning: Missile warning when turning
##    fix.design.largest_class_simple: Without tactical battles: the largest ships too
##  * fix.design.miniaturization_loop: No hang while a ship is designed
##    fix.design.own_prices: Computer players design ships at their own prices
##  * fix.design.refit_condition: Refit as soon as warships can be built
##    fix.design.refit_value: Value of a finished refit
##    fix.design.research_prices: New prices of your designs at once
##    fix.design.tech_of_player_zero: Computer players design with their own technologies
##    fix.diplomacy.council_memory: A yes wins votes in the council
##    fix.diplomacy.counter_overflow: Trust and protection stop at their limits
##    fix.diplomacy.demand_dear_tech: No valuable technology just for the asking
##    fix.diplomacy.exchange_demanded_tech: No exchange for what you already got
##    fix.diplomacy.exchange_is_yes: An accepted exchange counts as a yes
##    fix.diplomacy.growth_after_350: Growth is still judged right after 350 turns
##    fix.diplomacy.human_exchange_list: Humans may trade every technology
##    fix.diplomacy.joint_war_price: Price for a joint war
##    fix.diplomacy.only_own_goods: Demands only for what you have
##    fix.diplomacy.outdated_requests: Requests that are out of date are dropped
##    fix.diplomacy.person_after_computer: Treaties count whoever is listed first
##    fix.diplomacy.promised_war: A promise of war stands
##    fix.diplomacy.relation_overflow: Relations stop at their limits
##    fix.diplomacy.right_names: Ambassadors name the right empire and system
##  * fix.diplomacy.spy_truce_pair: A promise not to spy goes to the one who asked
##    fix.diplomacy.surrender_technologies: All technologies of a surrendered empire
##    fix.diplomacy.treaty_end_penalty: Breaking agreements costs reputation
##    fix.economy.food_from_production: No production below zero for food
##    fix.economy.job_memory: Colonies use new values at once
##    fix.economy.scrap_count: No ship too many scrapped for a debt
##    fix.events.arrival_without_zoom: The map view decides no arrivals
##    fix.events.diplomatic_events: Diplomatic events change relations
##  * fix.events.finished_stays_finished: What is over stays over
##    fix.events.flux_test: Comets really come
##    fix.events.large_empires: Large empires are not spared
##    fix.events.monster_end_told: News of the hydra's end
##  - fix.events.monster_leaves_once: Monsters stay and wander on
##  * fix.events.monster_news: Every deed of a monster is told
##    fix.events.new_owner: News names a colony's new owner
##    fix.events.no_research_field: No research event without research
##  * fix.events.pirate_loot: Pirates never bring money
##    fix.events.supernova_no_research: A star does not save itself
##    fix.events.waste_for_all: Monsters lay every world waste
##    fix.fleets.captured_not_relocated: Captured ships stay where they are
##  * fix.fleets.chain_bounds: No crash of the list of fleets
##  * fix.fleets.consumed_ship_revive: Used colony ship cannot fly on
##  * fix.fleets.settlers_together: Colony and outpost ships do not block each other
##    fix.fleets.turns_after_lost_colony: Right number of turns after a colony is destroyed
##    fix.galaxy.generator_quirks: Faults of the galaxy generator
##    fix.galaxy.home_planet_minimum: Guaranteed planets in home systems
##    fix.galaxy.lone_wormhole: No wormhole without a partner
##    fix.galaxy.nebula_kind_repeat: Every nebula looks different
##    fix.galaxy.nebula_mark: Nebulae where you see them
##    fix.galaxy.neighbour_promise: A planet to settle near every home
##    fix.invaders.bomb_arc: Bombs of the invaders in every direction
##    fix.invaders.counts_less: Invaders spare those who count less
##  - fix.invaders.home_fighters: Fighters at the invaders' home
##    fix.invaders.tables_in_save: Invaders stay as strong after loading
##    fix.invaders.waves_go_on: Invaders never stop attacking
##  * fix.leaders.captured_on_the_way: No leader for a captured ship
##  * fix.leaders.discovery_first: A hero found joins before an offer
##    fix.leaders.gone_stays_gone: A leader who has left can be hired again
##    fix.leaders.mind_reader_guard: Mind readers protect a colony
##    fix.leaders.mind_reader_level: Mind readers give what the screen says
##    fix.leaders.navigator_at_once: A fleet follows its navigator at once
##  * fix.leaders.navigator_text: A navigator's real speed is shown
##    fix.leaders.no_offers_to_fallen: Beaten empires get no offers of leaders
##    fix.leaders.only_serving: A debt dismisses only leaders in service
##    fix.leaders.spy_hunter: Every spy hunter finds spies
##    fix.leaders.traveller_survives: An officer on his way survives an event
##    fix.newgame.advanced_start_lists: Fair colonies for an advanced start
##  * fix.newgame.mutation_choices: Prices when race picks are chosen again
##  * fix.popup.colony_numbers: Numbers explained on the colony screen
##  * fix.popup.colony_ship_count: Colony ship count in the fleet tooltip
##  * fix.popup.freighter_box: Text and keys of the freighter box
##  * fix.research.ai_pick_nothing_finishable: No hang while a computer player picks research
##    fix.research.ai_quirks: Research choice of the computer players
##  * fix.research.chain_self_loop: No hang after a lucky research event
##    fix.research.first_turn_points: Research of the first turn counts
##    fix.research.repair_tech_offer: No useless repair technology
##  * fix.specials.claimed_system_keeps_planets: Planets keep their special finds
##    fix.turn.economy_step_first: Money is booked before the colonies
##    fix.turn.order_of_people: The order of the players does not count
##    fix.ui.artifact_technologies: Artifacts name every technology
##  * fix.ui.battle_report_names: Monster names in the battle report
##    fix.ui.build_time: Build time without the extra turn
##  * fix.ui.captured_label: The word captured in the ship window
##  * fix.ui.fleet_scroll_bar: Scroll bar after a change of the fleet
##  * fix.ui.guardian_technologies: The prize names every technology
##  * fix.ui.hidden_ship_counts: Hidden ships in the counts of a fleet
##  * fix.ui.last_race_text: Values in the text of the last custom race
##  * fix.ui.list_put_back: Colonists put back in the colonies list
##  * fix.ui.load_list_month: Saves for several players with their month
##  * fix.ui.load_slot_number: Right slot number for saves of several players
##  * fix.ui.lone_repeat: No lone repeat in the build queue
##  * fix.ui.map_stays: The map stays where you put it
##  * fix.ui.message_to_colony: Message of the information screen leads to its colony
##  * fix.ui.modem_info_button_disabled: Modem info button disabled
##  * fix.ui.no_false_vesa_message: No false graphics-mode message
##  * fix.ui.no_last_race_button_multiplayer: Several players: no button for the last race
##  * fix.ui.no_transport_text: Message without a marked transport
##  * fix.ui.panel_after_order: Fleet panel after an order
##  * fix.ui.panel_place: Fleet panel place
##  * fix.ui.planet_numbers: Numbers of a planet
##  * fix.ui.planets_both_ships: Planets list with both kinds of ships
##  * fix.ui.planets_send_choice: Kind of ship in the planets list
##  * fix.ui.points_after_landing: Command points right after a landing
##  * fix.ui.queue_moves: Moving a repeated item in the build queue
##  * fix.ui.race_selection_custom_button: Right button for a custom race
##  * fix.ui.race_traits_all: All traits of a race in the statistics
##  * fix.ui.redraw_bounds_checks: No crashes while drawing
##  * fix.ui.refused_boarding_list: Weapon list under a refused boarding
##  * fix.ui.relocate_unexplored: No relocation to an unexplored star
##  * fix.ui.repeat_cost_shown: Right cost of repeatable research
##  * fix.ui.research_turns: Right number of turns until a breakthrough
##  * fix.ui.right_button_after_load: Right button after loading the automatic save
##  * fix.ui.score_icons: Icon rows of the score screen
##  * fix.ui.scrap_message: Message after scrapping a captured ship
##  * fix.ui.serious_reports: Forced sales are serious reports
##  * fix.ui.settlers_lost: Lost settlers are told as lost
##  * fix.ui.ship_numbers: Numbers of a ship
##  * fix.ui.spy_points: Spy bonuses in points
##  * fix.ui.star_and_planet_icons: Marks of brown stars and icons of tiny planets
##  * fix.ui.system_question_side: The right ambassador offers a system
##  * fix.ui.trip_report: Report about colonists who left
##  * fix.ui.troop_numbers: Numbers of the ground troops
##  * fix.ui.unexplored_star_name: Name of an unexplored star
##  * fix.ui.unseen_guard: Guards in the planets list
##  * fix.ui.values_in_sentences: Values in translated sentences
##  * opt.colony.repeat_settlement_base: Repeat goes on for settlement bases
##    opt.combat.auto_may_retreat: Ships on AUTO may retreat
##    opt.combat.black_holes_all_lost: Black holes: both ships are lost
##    opt.combat.black_holes_defender_lost: Black holes: the defender's ship is lost
##    opt.combat.computer_destroys_planets: Computer players destroy planets, too
##    opt.combat.distance_counts_less: Distance has less impact
##    opt.combat.distance_counts_more: Distance has more impact
##    opt.combat.distance_counts_much_less: Distance has little impact
##    opt.combat.distance_counts_much_more: Distance has much more impact
##    opt.combat.officers_help_fighters: Officers strengthen fighters
##    opt.combat.one_shot_each: One shot for each special weapon
##    opt.combat.ship_initiative: Ship initiative
##  * opt.combat.special_destroys_with_initiative: Destroying specials with ship initiative
##  * opt.council.as_early_as_usual: The council meets as early as usual
##    opt.diplomacy.small_technologies_less: Small technologies count less
##  * opt.events.come_again: Events can come again
##    opt.galaxy.abundant_planets: Planets in abundance
##    opt.galaxy.abundant_space_monsters: Space monsters in abundance
##    opt.galaxy.abundant_specials: Special finds in abundance
##    opt.galaxy.closer_homes: Closer home systems
##    opt.galaxy.double_stars: Twice the stars
##    opt.galaxy.farther_homes: Home systems farther apart
##    opt.galaxy.fewer_planets: Fewer planets
##    opt.galaxy.fewer_space_monsters: Fewer space monsters
##    opt.galaxy.fewer_specials: Fewer special finds
##    opt.galaxy.five_planet_homes: Five planets at home
##    opt.galaxy.friendlier_climates: Friendlier climates
##    opt.galaxy.half_more_stars: One and a half times the stars
##    opt.galaxy.half_stars: Half the stars
##    opt.galaxy.harsher_climates: Harsher climates
##    opt.galaxy.larger_planets: Larger planets
##    opt.galaxy.lots_of_planets: Lots of planets
##    opt.galaxy.lots_of_space_monsters: Lots of space monsters
##    opt.galaxy.lots_of_specials: Lots of special finds
##    opt.galaxy.more_planets: More planets
##    opt.galaxy.more_space_monsters: More space monsters
##    opt.galaxy.more_specials: More special finds
##    opt.galaxy.no_black_holes: No black holes
##    opt.galaxy.no_nebulae: No nebulae
##    opt.galaxy.no_orion: No Orion system
##    opt.galaxy.no_space_monsters: No space monsters
##    opt.galaxy.no_splinter_worlds: No splinter worlds
##    opt.galaxy.no_wormholes: No wormholes
##    opt.galaxy.poorer_minerals: Poorer minerals
##    opt.galaxy.quarter_more_stars: One and a quarter times the stars
##    opt.galaxy.rare_planets: Few planets
##    opt.galaxy.rare_space_monsters: Space monsters rare
##    opt.galaxy.rare_specials: Special finds rare
##    opt.galaxy.rich_neighbour_planet: Stronger neighbour planet
##    opt.galaxy.richer_home_systems: Richer home systems
##    opt.galaxy.richer_minerals: Richer minerals
##    opt.galaxy.shape_16_9: Galaxy for 16:9
##    opt.galaxy.shape_21_9: Galaxy for 21:9
##    opt.galaxy.shape_32_9: Galaxy for 32:9
##    opt.galaxy.smaller_planets: Smaller planets
##    opt.galaxy.star_cluster: Dense star cluster
##    opt.galaxy.three_quarter_stars: Three quarters of the stars
##    opt.galaxy.three_quarters_more_stars: One and three quarter times the stars
##    opt.galaxy.triple_stars: Three times the stars
##    opt.galaxy.very_rare_planets: Very few planets
##    opt.galaxy.very_rare_space_monsters: Space monsters very rare
##    opt.galaxy.very_rare_specials: Special finds very rare
##    opt.newgame.post_warp_start: Start with more technologies
##    opt.newgame.race_picks_0: Picks for your own race: 0
##    opt.newgame.race_picks_15: Picks for your own race: 15
##    opt.newgame.race_picks_20: Picks for your own race: 20
##    opt.newgame.race_picks_25: Picks for your own race: 25
##    opt.newgame.race_picks_30: Picks for your own race: 30
##    opt.newgame.race_picks_5: Picks for your own race: 5
##  * opt.newgame.room_for_ships: Room for more ships in large games
##    opt.research.dearer_late_fields: Late technologies cost more
##    opt.research.keep_surplus: Surplus research is kept
##    opt.research.repeat_each_tech: Every technology of a field: full price
##    opt.research.repeat_each_tech_half: Every technology of a field: half price
##    opt.tech.cloak_expires_for_all_players: Cloaking wears off for every player
##  * opt.turn.beaten_at_once: Beaten in the same turn
##  * opt.ui.refit_price_shown: Refit price in the choice
##    opt.view.cloaked_ships_stay_hidden: Cloaked ships stay hidden on the map

## The rules of your last new Remake game, offered again before the next one: the name of a preset, or your own
## choice: ids of the list above, with a minus before the recommended ones you leave out. A short list you
## write yourself counts as changes to the recommended ones; with "none" in it only the rules you name are on.
## Values: recommended, none, or ids with commas between them. Default: recommended. Example: last_rules_remake
## = none
#last_rules_remake = recommended

## The rules of your last new Classic game, offered again before the next one: the name of a preset, or your
## own choice: ids of the list above, with a minus before the recommended ones you leave out. A short list you
## write yourself counts as changes to the recommended ones; with "none" in it only the rules you name are on.
## Values: recommended, all, none, or ids with commas between them. Default: recommended. Example:
## last_rules_classic = none
#last_rules_classic = recommended

## Your last own choice in the rules window of the Remake; "Custom" brings it back after another preset was
## picked. "none" = you have made no choice of your own yet.
## Values: empty = none, else as last_rules_remake. Default: empty. Example: custom_rules =
## -fix.ui.panel_place, recommended
#custom_rules =

## What you have stored as "Preset 1" in the rules window of the Remake.
## Values: empty = none, else as last_rules_remake. Default: empty. Example: own_rules_1 = -fix.ui.panel_place,
## recommended
#own_rules_1 =

## What you have stored as "Preset 2" in the rules window of the Remake.
## Values: empty = none, else as last_rules_remake. Default: empty. Example: own_rules_2 = -fix.ui.panel_place,
## recommended
#own_rules_2 =

## What you have stored as "Preset 3" in the rules window of the Remake.
## Values: empty = none, else as last_rules_remake. Default: empty. Example: own_rules_3 = -fix.ui.panel_place,
## recommended
#own_rules_3 =

## --- Battles ---

## Classic, tactical battles: the ships of both sides act in falling initiative. In the Remake this is a rule
## of each game, chosen with the others before it.
## Values: true or false. Default: false. Example: ship_initiative = true
#ship_initiative = false

## Fast animations in tactical battles, as the last battle left them. half = half as much faster, only in the
## Remake (Classic then plays at the normal speed).
## Values: true, half or false. Default: false. Example: battle_fast = true
#battle_fast = false

## Your ships stop before a missile hits them. In Classic this also counts in battles fought with AUTO.
## Values: true or false. Default: true. Example: battle_missile_warning = false
#battle_missile_warning = true

## Roughly estimates how a battle will end, from what you know: where the attack is chosen, and at the fleet
## panel while the pointer is on a star with enemies.
## Values: true or false. Default: false. Example: battle_forecast = true
## Only in the Remake.
#battle_forecast = false

## While a ship with the better cloak is hidden, the pointer finds neither the ship nor its name. A ship with
## the ordinary cloak is found.
## Values: true or false. Default: true. Example: battle_hide_cloaked = false
## Only in the Remake.
#battle_hide_cloaked = true

## Shift + W: your ships that have not acted yet let the enemy's go first. Needs ship initiative. Your own
## keys: key_battle_wait_all.
## Values: true or false. Default: false. Example: battle_wait_all = true
## Only in the Remake.
#battle_wait_all = false

## --- Saving ---

## Save the game to slot 10 before the end of every 4th turn.
## Values: true or false. Default: true. Example: game_auto_save = false
#game_auto_save = true

## Save before the end of every turn, to a file of its own (AUTOSAVE) in the folder of the saved games.
## Values: true or false. Default: false. Example: auto_save_every_turn = true
## Only in the Remake.
#auto_save_every_turn = false

## How many of these files are kept.
## Values: a whole number 1 to 10. Default: 1. Example: autosave_slots = 5
## Only in the Remake.
#autosave_slots = 1

## F5 saves the game at once, F9 loads that save. Your own keys: key_quick_save, key_quick_load.
## Values: true or false. Default: true. Example: quick_save = false
## Only in the Remake.
#quick_save = true

## Esc opens the game menu in a battle, F5 saves in every window of a turn. After loading, the game goes on
## exactly there. Your own keys: key_quick_save.
## Values: true or false. Default: true. Example: save_in_battle = false
## Only in the Remake.
#save_in_battle = true

## --- End of the turn ---

## Ask before a turn ends while a colony builds nothing or no research is chosen.
## Values: true or false. Default: true. Example: turn_warning = false
## Only in the Remake.
#turn_warning = true

## Stop at every turn; false = turns in which nothing happens follow each other.
## Values: true or false. Default: true. Example: game_turn_wait = false
#game_turn_wait = true

## Shift + T ends one turn after the other until something needs your decision; any key or click stops it. Your
## own keys: key_run_turns.
## Values: true or false. Default: false. Example: run_turns = true
## Only in the Remake.
#run_turns = false

## The most turns one run of turns takes.
## Values: a whole number 1 to 100. Default: 20. Example: run_limit = 50
## Only in the Remake.
#run_limit = 20

## Show the moves of others; without effect, as in the original.
## Values: true or false. Default: false. Example: game_enemy_moves = true
#game_enemy_moves = false

## --- A run of turns stops at ---

## The run stops when one of your ships has arrived at a star.
## Values: true or false. Default: true. Example: stop_arrivals = false
## Only in the Remake.
#stop_arrivals = true

## The run stops when a fleet of another empire flies to a star with your colony, and when it is there.
## Values: true or false. Default: true. Example: stop_fleets = false
## Only in the Remake.
#stop_fleets = true

## The run stops after a battle, a lost colony or lost ships.
## Values: true or false. Default: true. Example: stop_battles = false
## Only in the Remake.
#stop_battles = true

## The run stops when another empire speaks to you or a treaty changes.
## Values: true or false. Default: true. Example: stop_diplomacy = false
## Only in the Remake.
#stop_diplomacy = true

## The run stops when a leader reaches a new level, is dismissed or joins you.
## Values: true or false. Default: true. Example: stop_leaders = false
## Only in the Remake.
#stop_leaders = true

## The run stops when your spies or those of others report something.
## Values: true or false. Default: true. Example: stop_spies = false
## Only in the Remake.
#stop_spies = true

## The run stops at a random event, a monster or a wave of invaders.
## Values: true or false. Default: true. Example: stop_events = false
## Only in the Remake.
#stop_events = true

## The run stops when the turn summary would open by itself.
## Values: true or false. Default: true. Example: stop_summary = false
## Only in the Remake.
#stop_summary = true

## --- Helpers ---

## Q on a colony, its build screen or the colonies list: your own build lists, also for new colonies. Your own
## keys: key_build_lists.
## Values: true or false. Default: true. Example: build_lists = false
## Only in the Remake.
#build_lists = true

## One line per list, at most 30: the new colonies that get it by themselves | what to build, in order | its
## name.
## Values: empty, or none, every, rich or poor | building numbers, trade, housing | a name. Default: empty.
## Example: build_list = every | 1 2 housing | My list
#build_list =

## Fleet panel and fleets screen: E sends the marked warships from star to unexplored star. Your own keys:
## key_explore.
## Values: true or false. Default: true. Example: scouts = false
## Only in the Remake.
#scouts = true

## U takes back the last order of the turn: map, fleet panel, colony, lists of colonies and planets, leaders,
## races. Your own keys: key_undo.
## Values: true or false. Default: true. Example: undo_orders = false
## Only in the Remake.
#undo_orders = true

## What the encyclopedia and its technology tree leave out: nothing, every technology your empire does not
## have, or only those you cannot research yet. General pages always stay.
## Values: nothing, unknown or future. Default: future. Example: encyclopedia_hides = nothing
## Only in the Remake.
#encyclopedia_hides = future

## Trade goods and housing that stand before something else leave a build list when you accept it; false = you
## are asked.
## Values: true or false. Default: false. Example: game_drop_endless_items = true
#game_drop_endless_items = false

## A tip in a small window, once, where a key that you have switched on would help.
## Values: true or false. Default: true. Example: show_tips = false
## Only in the Remake.
#show_tips = true

## The tutorial and the guides of campaigns mark the place to click with light: a ring round a star, a frame
## with round corners round everything else. Off: the place glows or stands in white corners.
## Values: true or false. Default: false. Example: tutorial_light = true
## Only in the Remake.
#tutorial_light = false

## --- Recording ---

## Records the game in its save; V on the map plays it again, only to watch. Off: no new recording begins, one
## already begun goes on. Your own keys: key_replay.
## Values: true or false. Default: true. Example: replays = false
## Only in the Remake.
#replays = true

[controls]
## Mouse and keys.

## --- Keys ---

## A key for every main screen; F1 shows the list of keys. Your own keys: key_help.
## Values: true or false. Default: true. Example: keys_screens = false
## Only in the Remake.
#keys_screens = true

## N: the next colony that builds nothing. Shift + N: the next fleet without orders. Your own keys:
## key_next_colony, key_next_fleet.
## Values: true or false. Default: true. Example: keys_idle = false
## Only in the Remake.
#keys_idle = true

## Fleet panel and fleets screen: A all, N none, W able to fight, K one class, O to the last destination. Your
## own keys: key_fleet_all, key_fleet_none, key_fleet_armed, key_fleet_class, key_fleet_again.
## Values: true or false. Default: true. Example: keys_fleets = false
## Only in the Remake.
#keys_fleets = true

## Ship design: F fills this ship, what you chose stays; DEFAULT fills an empty one. Build screen: Shift + D
## fills the free designs. Your own keys: key_design_fill, key_fill_designs.
## Values: true or false. Default: true. Example: design_fill = false
## Only in the Remake.
#design_fill = true

## --- Mouse ---

## The mouse pointer: that of the original game or of the system; auto = original in Classic, system in the
## Remake. Only in the Remake: own_race = that of the race you play (the original's until a game has started),
## race_1 to race_13 = always that of one race, in the order of the race selection, own_files = your own
## pictures from the folder pictures/pointers beside the saves. --pointer wins.
## Values: auto, original, system, own_race, race_1, race_2, race_3, race_4, race_5, race_6, race_7, race_8,
## race_9, race_10, race_11, race_12, race_13 or own_files. Default: auto. Example: pointer = own_race
#pointer = auto

## Size of the mouse pointer in percent, for every kind of pointer. Each clicks at the same point as before.
## Values: a whole number 50 to 200; more counts as 200. Default: 100. Example: pointer_scale = 150
## Only in the Remake.
#pointer_scale = 100

## The pointers of the races move a little: on a click, over a ship and while you wait. No click waits for it.
## auto = as the other animations: they stand still while the animations are off, the pictures are calm or the
## game is epilepsy friendly. always = also then.
## Values: auto, always or never. Default: auto. Example: pointer_moves = always
## Only in the Remake.
#pointer_moves = auto

## The mouse wheel scrolls the lists of the original's screens. The windows OpenMOO2 adds always scroll.
## Values: true or false. Default: true. Example: wheel_lists = false
## Only in the Remake.
#wheel_lists = true

## On these pages the mouse wheel changes a value while you point at it, at the right of its line. Over the
## text at the left it scrolls.
## Values: true or false. Default: false. Example: wheel_settings = true
## Only in the Remake.
#wheel_settings = false

## The zoomed galaxy map scrolls while the pointer touches the edge of the window.
## Values: true or false. Default: false. Example: edge_scroll = true
## Only in the Remake.
#edge_scroll = false

## The wheel zooms the galaxy map smoothly to the pointer, without steps and closer than before.
## Values: true or false. Default: false. Example: seamless_zoom = true
## Only in the Remake.
#seamless_zoom = false

## With the seamless map zoom: far stars stay behind and nebulae have a faint veil, so the map looks deep.
## Values: true or false. Default: true. Example: map_depth = false
## Only in the Remake.
#map_depth = true

## A fleet box opens with all its ships chosen.
## Values: true or false. Default: true. Example: game_auto_select_ships = false
#game_auto_select_ships = true

## A click on a star with one of your colonies opens the colony at once.
## Values: true or false. Default: false. Example: game_auto_select_colony = true
#game_auto_select_colony = false

## --- Own keys ---
## Your own keys, only in the Remake: one or two keys with a comma between them, or none. A key is a letter, a
## digit, one of + - , . /, F1 to F9, Tab or Space, also with Shift+ before it. The lines show the program's
## own keys; remove the # to change one.

## List of keys. Default: F1, none.
#key_help = F1, none

## Colonies. Default: C, F2.
#key_colonies = C, F2

## Planets. Default: P, F3.
#key_planets = P, F3

## Fleets. Default: F, F4.
#key_fleets = F, F4

## Leaders. Default: L, F6.
#key_leaders = L, F6

## Races. Default: R, F7.
#key_races = R, F7

## Information. Default: I, none.
#key_info = I, none

## Research. Default: S, F8.
#key_research = S, F8

## Ship design. Default: D, none.
#key_design = D, none

## End the turn. Default: T, none.
#key_end_turn = T, none

## Run turns. Default: Shift+T, none.
#key_run_turns = Shift+T, none

## Message log. Default: M, none.
#key_messages = M, none

## Find by name. Default: J, none.
#key_find = J, none

## Notes on the map. Default: B, none.
#key_notes = B, none

## Save, load, quit. Default: G, none.
#key_game_menu = G, none

## Next colony without work. Default: N, none.
#key_next_colony = N, none

## Next fleet without orders. Default: Shift+N, none.
#key_next_fleet = Shift+N, none

## Zoom in. Default: +, none.
#key_map_closer = +, none

## Zoom out. Default: -, none.
#key_map_farther = -, none

## Quick save. Default: F5, none.
#key_quick_save = F5, none

## Quick load. Default: F9, none.
#key_quick_load = F9, none

## Fleet: mark all. Default: A, none.
#key_fleet_all = A, none

## Fleet: mark none. Default: N, none.
#key_fleet_none = N, none

## Fleet: armed ships. Default: W, none.
#key_fleet_armed = W, none

## Fleet: one class. Default: K, none.
#key_fleet_class = K, none

## Fleet: last destination. Default: O, none.
#key_fleet_again = O, none

## Fleet: explore by itself. Default: E, none.
#key_explore = E, none

## Build lists. Default: Q, none.
#key_build_lists = Q, none

## Fill this ship design. Default: F, none.
#key_design_fill = F, none

## Fill free designs. Default: Shift+D, none.
#key_fill_designs = Shift+D, none

## Take back an order. Default: U, none.
#key_undo = U, none

## Watch the game again. Default: V, none.
#key_replay = V, none

## Pages of the mods. Default: X, none.
#key_mod_pages = X, none

## Panels of the mods. Default: Shift+X, none.
#key_mod_panels = Shift+X, none

## Encyclopedia. Default: H, none.
#key_encyclopedia = H, none

## Next piece of music. Default: Shift+M, none.
#key_next_track = Shift+M, none

## Battle: all ships wait. Default: Shift+W, none.
#key_battle_wait_all = Shift+W, none

## Battle: next tab, own ship. Default: N, none.
#key_battle_tab_own = N, none

## Battle: next tab, target. Default: Shift+N, none.
#key_battle_tab_target = Shift+N, none

[interface]
## Language, help, and what the map, the lists, the messages and the battles show. No rule changes.

## --- Language ---

## Language of the program's own windows; auto = as the game data. --language wins.
## Values: auto, en or de. Default: auto. Example: language = de
#language = auto

## Language of the game's own texts, where your copy of the game has several; auto = as the original of your
## copy starts. It counts from the next start on, also in Classic. --data-language wins. There is no Polish:
## the original was never translated.
## Values: auto, en, de, fr, es or it. Default: auto. Example: data_language = fr
#data_language = auto

## With German game data: three races have more natural German names on every screen. Saved games do not
## change.
## Values: true or false. Default: true. Example: natural_names = false
## Only in the Remake.
#natural_names = true

## --- Help and search ---

## A short explanation where the pointer rests: the map, a colony, the colonies list, the leaders, a battle,
## the message log, the menus and a new game.
## Values: true or false. Default: true. Example: tooltips = false
## Only in the Remake.
#tooltips = true

## H, CODEX, or a button below a help box: technologies, buildings, ship parts, races, technology tree. Off:
## the information screen has Tech Review and Reference again. Your own keys: key_encyclopedia.
## Values: true or false. Default: true. Example: encyclopedia = false
## Only in the Remake.
#encyclopedia = true

## The pictures of technologies stand still and do not turn. They also stand still while the animations are off
## or the pictures are calm.
## Values: true or false. Default: false. Example: encyclopedia_still = true
## Only in the Remake.
#encyclopedia_still = false

## The arrow keys go from the last branch on to the first, and < and > move by one branch. Off: the arrows stop
## at the ends, < and > turn a whole page.
## Values: true or false. Default: false. Example: tech_tree_round = true
## Only in the Remake.
#tech_tree_round = false

## J on the galaxy map: type a name of a star, colony, fleet or leader and go there. Your own keys: key_find.
## Values: true or false. Default: true. Example: find_by_name = false
## Only in the Remake.
#find_by_name = true

## Your own sign and text at a star: B in the star's box; B on the map lists them. Your own keys: key_notes.
## Values: true or false. Default: true. Example: map_notes = false
## Only in the Remake.
#map_notes = true

## --- Galaxy map ---

## Galaxy map: how far your colonies can see.
## Values: true or false. Default: false. Example: overlay_scan_range = true
## Only in the Remake.
#overlay_scan_range = false

## Galaxy map: how far your ships can go from your colonies and those of your allies.
## Values: true or false. Default: false. Example: overlay_ship_range = true
## Only in the Remake.
#overlay_ship_range = false

## Galaxy map: the area around the stars of every empire, as far as you know them, in its colour. Corridors
## only join neighbours, they are no routes; dust is no nebula and slows no ship.
## Values: off, soft, hexagons, glow, corridors or dust. Default: off. Example: overlay_areas = soft
## Only in the Remake.
#overlay_areas = off

## Galaxy map: a question mark at every star you have not explored.
## Values: true or false. Default: false. Example: overlay_unexplored = true
## Only in the Remake.
#overlay_unexplored = false

## Galaxy map: number of your colonies at every star.
## Values: true or false. Default: false. Example: overlay_colony_badges = true
## Only in the Remake.
#overlay_colony_badges = false

## Galaxy map: shows at your stars whether a colony shrinks, is full or grows.
## Values: true or false. Default: false. Example: overlay_colony_state = true
## Only in the Remake.
#overlay_colony_state = false

## Galaxy map: the turns until the next colony of the star has finished what it builds. A red ! means: a colony
## builds nothing.
## Values: true or false. Default: false. Example: overlay_production = true
## Only in the Remake.
#overlay_production = false

## Galaxy map: number of ships beside your fleets of two or more.
## Values: true or false. Default: false. Example: overlay_fleet_ships = true
## Only in the Remake.
#overlay_fleet_ships = false

## Galaxy map: turns until your next fleet arrives at a star.
## Values: true or false. Default: false. Example: overlay_arrivals = true
## Only in the Remake.
#overlay_arrivals = false

## Galaxy map: how many turns a fleet will need that has its order but has not left yet.
## Values: true or false. Default: false. Example: overlay_order_turns = true
## Only in the Remake.
#overlay_order_turns = false

## Lines from stars that send their new ships elsewhere.
## Values: true or false. Default: true. Example: game_relocation_lines = false
#game_relocation_lines = true

## Galaxy map: the tax rate stands beside the money of your empire.
## Values: true or false. Default: true. Example: map_tax_rate = false
## Only in the Remake.
#map_tax_rate = true

## Window of 16:9 or wider: DESIGN (ship design) and CODEX (encyclopedia) in the bar of the galaxy map. Needs
## the encyclopedia.
## Values: true or false. Default: true. Example: map_buttons = false
## Only in the Remake.
#map_buttons = true

## Window of 16:9 or wider: the open goals of a campaign stand beside the galaxy map. After loading, three
## lines say where you are.
## Values: true or false. Default: true. Example: campaign_goals = false
## Only in the Remake.
#campaign_goals = true

## --- Lists and boxes ---

## Colonies list: population, maximum and growth under every name.
## Values: true or false. Default: false. Example: overlay_list_growth = true
## Only in the Remake.
#overlay_list_growth = false

## Colonies list: how much food, industry and research every colony has left after its own use.
## Values: true or false. Default: false. Example: overlay_list_net = true
## Only in the Remake.
#overlay_list_net = false

## Planets list: how far your nearest colony is, in parsecs.
## Values: true or false. Default: false. Example: overlay_distances = true
## Only in the Remake.
#overlay_distances = false

## Fleets screen: speed, range and command points of the shown fleet or of the selected ships.
## Values: true or false. Default: false. Example: overlay_fleet_figures = true
## Only in the Remake.
#overlay_fleet_figures = false

## Research box: about how many turns every project takes.
## Values: true or false. Default: false. Example: overlay_research_turns = true
## Only in the Remake.
#overlay_research_turns = false

## Research screen: the chance that a project is finished with the next turn, beside its points.
## Values: true or false. Default: true. Example: research_chance = false
## Only in the Remake.
#research_chance = true

## --- Messages ---

## M opens the messages of the last turns, newest first; a click goes to the place. Your own keys:
## key_messages.
## Values: true or false. Default: true. Example: message_log = false
## Only in the Remake.
#message_log = true

## How many messages the message log keeps.
## Values: a whole number 50 to 2000. Default: 500. Example: log_keep = 1000
## Only in the Remake.
#log_keep = 500

## The reports after the end of a turn.
## Values: true or false. Default: true. Example: game_turn_summary = false
#game_turn_summary = true

## The turn summary opens for serious messages only.
## Values: true or false. Default: false. Example: game_serious_reports = true
#game_serious_reports = false

## The turn summary also lists your colonists on their way and the turn they arrive.
## Values: true or false. Default: true. Example: summary_settlers = false
## Only in the Remake.
#summary_settlers = true

## Random events as news; false = only a text box.
## Values: true or false. Default: true. Example: game_event_news = false
#game_event_news = true

## --- Leaders ---

## Leaders on offer: "+ Tech" on the portrait for a technology that is new to you; rest the pointer there, or
## open the hire box, for the names.
## Values: true or false. Default: true. Example: leaders_gifts = false
## Only in the Remake.
#leaders_gifts = true

## Leaders screen, wide window: your colonies and their leaders by name on the star map. Also its key N.
## Values: true or false. Default: true. Example: leaders_map_names = false
## Only in the Remake.
#leaders_map_names = true

## Leaders screen, very wide window: one leader in full, with what every skill does. Also its key K.
## Values: true or false. Default: true. Example: leaders_card = false
## Only in the Remake.
#leaders_card = true

## --- Battle ---
## The tiles of a battle's panel need a wide window. Where they have no room, the innermost tile becomes a tab
## first; then the weapons lose their numbers. battle_panel_own is your ship's side, battle_panel_target the
## other.

## Show where a ship can move.
## Values: true or false. Default: false. Example: battle_moves = true
#battle_moves = false

## Show the shield sides of the ships.
## Values: true or false. Default: false. Example: battle_shields = true
#battle_shields = false

## Show the grid.
## Values: true or false. Default: false. Example: battle_grid = true
#battle_grid = false

## The view goes to your ship whose turn has come when it is not well in sight, and only then.
## Values: true or false. Default: true. Example: battle_follow = false
## Only in the Remake.
#battle_follow = true

## Wide window: your ship at the left, the target at the right, in tiles with tabs. Off = the parts of the
## original.
## Values: true or false. Default: true. Example: battle_tiles = false
## Only in the Remake.
#battle_tiles = true

## Tiles of a battle, with enough room: damage of a shot and of all shots and the chance to hit beside the
## weapons.
## Values: true or false. Default: true. Example: battle_numbers = false
## Only in the Remake.
#battle_numbers = true

## Your ship's side of a battle's panel. From left to right. A word alone = a tile of its own, with "tab" = a
## tab of the next tile towards the edge, with "hidden" or left out = not shown.
## Values: ship, weapons, crew, systems tab, specials, initiative; in any order, with commas between them.
## Default: ship, weapons, crew, systems tab, specials, initiative. Example: battle_panel_own = ship, weapons,
## specials tab, systems, crew hidden
## Only in the Remake.
#battle_panel_own = ship, weapons, crew, systems tab, specials, initiative

## The side of the ship under the pointer. From left to right. A word alone = a tile of its own, with "tab" = a
## tab of the next tile towards the edge, with "hidden" or left out = not shown.
## Values: crew, weapons, systems, ship; in any order, with commas between them. Default: crew, weapons,
## systems, ship. Example: battle_panel_target = weapons, systems, crew tab, ship
## Only in the Remake.
#battle_panel_target = crew, weapons, systems, ship

[accessibility]
## Easier to see.

## --- Colours ---

## Help for colour blindness. red_green sets access_signs and access_line_colours, blue_yellow and none (no
## colours at all) set access_signs, whatever those lines say; with normal and own they count.
## Values: normal, red_green, blue_yellow, none or own. Default: normal. Example: access_colour_sight =
## red_green
## Only in the Remake.
#access_colour_sight = normal

## A shape for every empire and a letter for every star class; dashed lines for what is not yours.
## Values: true or false. Default: false. Example: access_signs = true
## Only in the Remake.
#access_signs = false

## Lines and marks in blue and orange instead of green and red.
## Values: true or false. Default: false. Example: access_line_colours = true
## Only in the Remake.
#access_line_colours = false

## --- Reading and rest ---

## Questions, help boxes, messages and tooltips two or three times as large where the picture has room.
## Values: true or false. Default: false. Example: access_large_boxes = true
## Only in the Remake.
#access_large_boxes = false

## Messages stay until you press a key or click. A battle on AUTO waits for it, too, after a boarding.
## Values: true or false. Default: false. Example: access_messages_stay = true
## Only in the Remake.
#access_messages_stay = false

## Highlights and warnings stay lit instead of blinking. Flashes in battles are weaker. Films and moving scenes
## go on.
## Values: true or false. Default: false. Example: access_calm = true
## Only in the Remake.
#access_calm = false

## Screens change at once, without fading out and in.
## Values: true or false. Default: false. Example: access_no_fades = true
## Only in the Remake.
#access_no_fades = false

## Less flashing: shields and burning webs in battles flow softly instead of flickering. Includes "Calm
## pictures". No promise of medical safety.
## Values: true or false. Default: false. Example: access_epilepsy = true
## Only in the Remake.
#access_epilepsy = false

[program]
## The program itself: which game it starts and where its files are.

## Which game starts: remake = with fixes and comforts, classic = as the original. --modern and --classic win.
## Values: remake or classic. Default: remake. Example: mode = classic
#mode = remake

## The folder with the imported game data; empty = the program's own folder. --data and OPENMOO2_DATA_DIR win.
## Write the full path: a relative one counts from the folder the program is started in.
## Values: a folder, or empty. Default: empty. Example: data_dir = D:\Games\OpenMOO2
#data_dir =

## The folder of the saved games, never that of the original game; empty = the program's own folder. --save-dir
## wins. Write the full path: a relative one counts from the folder the program is started in.
## Values: a folder, or empty. Default: empty. Example: save_dir = D:\Games\OpenMOO2
#save_dir =

[log]
## What the program writes down for bug reports
## (https://github.com/kejoat/open-moo2/blob/main/docs/logging.md). The small log with starts, exits and errors
## is always kept, in the folder logs beside this file.

## Also write the detailed log, logs/openmoo2-detail.log: every step with its values. Switch it on before you
## repeat a bug. --log-file FILE does the same.
## Values: true or false. Default: false. Example: log_detailed = true
#log_detailed = false

## How much the detailed log holds: info = the steps you would recognise, debug = every order and result with
## its values, trace = every function (large). --log and OPENMOO2_LOG win.
## Values: trace, debug, info, warn, error or off. Default: debug. Example: log_level = trace
#log_level = debug

## Other levels for single parts of the program (sim = rules and turns, app, ui, audio, content, platform ...),
## over log_level.
## Values: empty, or part=level with commas between them. Default: empty. Example: log_modules = sim=trace,
## ui=info
#log_modules =

## Size of one file of the detailed log in MB; then a new one begins.
## Values: a whole number 1 to 100. Default: 10. Example: log_size = 20
#log_size = 10

## How many files of the detailed log are kept; the oldest is deleted.
## Values: a whole number 1 to 20. Default: 5. Example: log_files = 3
#log_files = 5

## The same for the small log: size of one file in MB.
## Values: a whole number 1 to 100. Default: 1. Example: log_small_size = 2
#log_small_size = 1

## The same for the small log: number of files.
## Values: a whole number 1 to 20. Default: 3. Example: log_small_files = 5
#log_small_files = 3

[remembered]
## Written by the program: what it remembers from the last time.

## The save slot used last; 0 = none.
## Values: a whole number 0 to 99. Default: 0. Example: game_last_slot = 3
#game_last_slot = 0

## The later states of your games that you did not want to continue with; Continue does not offer them again.
## Values: written by the program, or empty. Default: empty. Example: game_declined_states =
## 0123456789abcdef:133795812000000000
#game_declined_states =

## The folder the page Load was led to last, to look for saved games there; empty = none.
## Values: a folder, or empty. Default: empty. Example: game_load_folder = D:\Games\OpenMOO2
#game_load_folder =

## The scripts of campaigns and mods that you have allowed to run, each by a check number: for a campaign that
## of the script, for a mod that of mod.json, its texts and its script together. Every other one asks first.
## Values: written by the program, or empty. Default: empty. Example: campaign_scripts_allowed =
## 0123456789abcdef0123456789abcdef
#campaign_scripts_allowed =

## The panels of mods that you have switched on, each as the name of the mod and the screen it stands beside
## (map, colony, colonies or fleets).
## Values: written by the program, or empty. Default: empty. Example: mod_panels_on = my.mod:map my.mod:colony
#mod_panels_on =

## The mods that may give orders for you, each by the check number of its texts and its script, with the
## moment: press (when you press one of its buttons) or my_turn (by itself at the start of your turn). You
## switch them on in the game, in the list of its mods.
## Values: written by the program, or empty. Default: empty. Example: mod_orders_on = 0123456789abcdef:press
## 0123456789abcdef:my_turn
#mod_orders_on =

## The last new game: its level, from the easiest (0) to the hardest (4).
## Values: a whole number 0 to 4. Default: 0. Example: new_game_difficulty = 2
#new_game_difficulty = 0

## The last new game: the size of the galaxy, from small (0) to huge (3).
## Values: a whole number 0 to 3. Default: 1. Example: new_game_galaxy_size = 2
#new_game_galaxy_size = 1

## The last new game: the age of the galaxy, 0 = rich in minerals, 1 = average, 2 = rich in organic worlds.
## Values: a whole number 0 to 2. Default: 1. Example: new_game_galaxy_age = 0
#new_game_galaxy_age = 1

## The last new game: the number of empires, yours included; more than 8 only in the Remake.
## Values: a whole number 2 to 13. Default: 5. Example: new_game_players = 8
#new_game_players = 5

## The last new game: a random number of empires; only the Remake offers it.
## Values: true or false. Default: false. Example: new_game_random_players = true
#new_game_random_players = false

## The last new game: the technology at the start, from none (0) to advanced (2).
## Values: a whole number 0 to 2. Default: 1. Example: new_game_tech_level = 0
#new_game_tech_level = 1

## The last new game: battles fought by hand.
## Values: true or false. Default: false. Example: new_game_tactical_combat = true
#new_game_tactical_combat = false

## The last new game: random events.
## Values: true or false. Default: true. Example: new_game_random_events = false
#new_game_random_events = true

## The last new game: the invaders may come.
## Values: true or false. Default: true. Example: new_game_invaders = false
#new_game_invaders = true

## How many of the settings that became rules of a Remake game (1 = ship_initiative) the line last_rules_remake
## speaks for; the others are offered once with the rules of a new game.
## Values: a whole number 0 to 1. Default: 0. Example: moved_settings = 1
## Only in the Remake.
#moved_settings = 0

## Whether the tip about the key for all ships of a battle has come.
## Values: true or false. Default: false. Example: tip_wait_all_told = true
## Only in the Remake.
#tip_wait_all_told = false

## The mods of the window Mods in their order: id and first digits of the file's number, with a minus in front
## of those that are switched off. Only in the Remake; they count for the next new game.
## Values: empty, or entries like the example with commas between them. Default: empty. Example: mods =
## example.busy-yards:1a2b3c4d, -example.other:folder
## Only in the Remake.
#mods =

## Switches of the rules that a mod sets and that you have set otherwise before a new game: the id of the mod
## and the switch, with a minus when you have it off. Only in the Remake.
## Values: written by the program, or empty. Default: empty. Example: rules_against_mods =
## example.no-holes:-opt.galaxy.no_wormholes
## Only in the Remake.
#rules_against_mods =

## Whether you were told once that the language of the game's texts can be chosen, when an update has changed
## it.
## Values: true or false. Default: true. Example: data_language_told = false
#data_language_told = true

## Whether the question about the tutorial at the first start was answered.
## Values: true or false. Default: false. Example: tutorial_offered = true
## Only in the Remake.
#tutorial_offered = false

## Whether the hint before the first game over a network was read.
## Values: true or false. Default: false. Example: network_hint_read = true
## Only in the Remake.
#network_hint_read = false
```
