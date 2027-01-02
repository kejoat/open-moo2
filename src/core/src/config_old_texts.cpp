// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The comments that older versions of the program wrote into openmoo2.ini and settings.ini and this one does not write
// any more, line by line as they stood there. Writing an older file anew (config_write.cpp, #601, #1060) takes them
// away and keeps every other comment as the player's. All of them have one '#'. Who changes the explanation of a key
// that a version before #1060 wrote adds that old text here: a test with the files of tests/core/old_configs says
// so. A forgotten one does no harm: it then stays in the file as if the player had written it.
#include <array>

#include "config_table.hpp"

namespace openmoo2::config_detail {
namespace {

constexpr auto kOldComments = std::to_array<std::string_view>({
    "# Volumes in percent, 0 = silent.",
    "# Values: a whole number 0 to 100. Default: 100. Example: music_volume = 40",
    "# Values: a whole number 0 to 100. Default: 100. Example: effects_volume = 80",
    "# The window and the picture.",
    "# Size of the window in pixels; auto = as large as the screen allows. --window wins.",
    "# Start in full screen (F11 switches in the game). --fullscreen and --windowed win.",
    "# Values: true or false. Default: false. Example: fullscreen = true",
    "# Use the width of the window (wider map, stars around the other screens): crisp = whole pixel "
    "sizes where\n"
    "# they nearly fill it, fill = always fill it, off = 640x480 with bars. Only in the Remake.",
    "# Videos as large as the window allows. Only in the Remake; --video-letterbox does the same.",
    "# Values: true or false. Default: false. Example: video_letterbox = true",
    "# Speed of the fades between screens in percent of the original's; 0 = no fades. Only in the Remake.",
    "# Speed of blinking and animations in percent of the original's. Only in the Remake.",
    "# Automatic saves of the Remake, on top of those of the original.",
    "# Information on the galaxy map, the lists and the boxes. Only in the Remake; no rule or result "
    "changes.",
    "# Keys, windows and helpers. Only in the Remake; no rule or result changes.",
    "# Easier to see. Only in the Remake.",
    "# Highlights and warnings no longer blink or pulse; they stay lit.",
    "# A message such as \"Game saved\" stays until you press a key or click.",
    "# Your own keys, only in the Remake: one or two keys with a comma between them, or none. A key is a "
    "letter, a\n"
    "# digit, one of + - , . /, F1 to F9, Tab or Space, also with Shift+ before it. The lines show the "
    "program's\n"
    "# own keys; remove the # to change one.",
    "# The switches of the original's own settings page (GAME menu), in both modes.",
    "# The look of an old monitor, in both modes. Only the finished picture changes; needs a graphics "
    "card.",
    "# Your build lists. Easier to change in the game (Q on a colony).",
    "# The rule options of your last new Classic game, offered again in the Rules window. No line = "
    "nothing\n"
    "# remembered, an empty value = none chosen.",
    "# Values: rule option ids with commas between them.",
    "# The rule options of your last new Remake game, offered again in the Rules window. No line = "
    "nothing\n"
    "# remembered, an empty value = none chosen.",
    "# Videos as large as the window allows, with their own proportions; false = the size of the "
    "original. Only in\n"
    "# the Remake; --video-letterbox switches it on for one run.",
    "# Values: true or false. Default: false. Example: turn_warning = true",
    "# Values: true or false. Default: false. Example: tooltips = true",
    "# Modern only: comforts (they never change a result).",
    "# The tutorial: whether it was offered at the first start, and the step it stands at (0 to 9).",
    "# How many files auto_save_every_turn keeps, 1 to 10.",
    "# How many messages the log keeps, 50 to 2000.",
    "# How many turns one run of turns may take at most, 1 to 100.",
    "# Your build lists: the new colonies that get it by themselves (none, every, rich, poor) | building "
    "numbers in",
    "# order, trade, housing | the name. Easier to change in the game (Q on a colony).",
    "# Modern only: accessibility (#297).",
    "# Modern only: own keys (#299), one line per changed action: key_<action> = <key>, <key> or none.",
    "# The look of an old monitor: off, light, strong or own. Only the finished picture changes. It "
    "needs a graphics",
    "# card. The five values below (0 to 100) are those of `own`.",
    "# The rule options of your last new game, offered again in the next Rules window (comma separated "
    "ids; empty = none).",
    "# Written by the game when you accept the Rules window; deleting a line forgets the choice.",
    "# The folder of the save games; empty = the saves folder beside the imported data. Never the "
    "original game's folder.",
    "# The switches of the settings page in the GAME menu, in its order, and the save slot used last (0 "
    "= none).",
    "# Tactical battles: the ships of both sides act in falling initiative. false = one side after the "
    "other.",
    "# The switches of the options panel in a tactical battle, as the last battle left them.",
    "# OpenMOO2 comfort settings (never part of a save, never a rule). Edit here or in the game (F10, "
    "Modern).",
    "# Unknown or invalid lines are reported in the log and ignored.",
    "# Language of the game's own windows (Rules window, settings): en, de, or auto = as the game data.",
    "# Volumes in percent, 0 (silent) to 100. Videos play with the effects volume until music and voices "
    "play.",
    "# Speeds in percent of the original's (100 = as the original). Modern only: Classic keeps 100.",
    "# fade_speed: 0 = no fades between screens, else 25 to 400. animation_speed: 25 to 400.",
    "# No start-up videos (as the original's /skipintro).",
    "# Modern only: write an auto-save slot before every turn end (the original's every-4th-turn slot "
    "stays).",
    "# Modern only: scale videos up to the largest size that fits the window.",
    "# Modern only: use the width of the window (a wider galaxy map, stars around the other screens). "
    "crisp = only",
    "# whole pixel sizes where that nearly fills the window, fill = always fill the window, off = "
    "640x480 with bars.",
    "# Modern only: information layers on the original screens (they never change a result).",
    "# Galaxy map: scanner range of own colonies, colony counts, ship counts of own fleets, arrival "
    "turns.",
    "# Colonies list: population / maximum and growth under every colony name.",
    "# Language of the game's own windows (Rules window, settings): en or de.",
    "# Tactical battles: the ships of both sides act in falling initiative (a game setting of the "
    "original; both",
    "# modes). false = one side after the other. Used from the next battle on.",
    // Until 2026-12-24 (#891, #892, #894, #895).
    "# A rough estimate of a battle from what you know, where the attack is chosen and in the fleet panel.",
    "# The pointer does not find a cloaked enemy ship, so nothing tells its name.",
    "# F5 saves the game at once, F9 loads that save.",
    "# Esc opens the game menu and F5 saves during a battle; the save goes on exactly there.",
    "# Shift + T ends turns one after the other until something wants you; any key or click stops it.",
    "# The most turns one run of turns (Shift + T) takes.",
    "# Q on a colony, its build screen or the colonies list: your own build lists, also for new colonies.",
    "# Fleet panel and fleets screen: E sends the marked warships from star to unexplored star.",
    "# U on the map, a colony or the colonies list takes back the last order of the turn.",
    "# Trade goods and housing leave a build list that gets something else to build.",
    "# Records the game in its save; V on the map plays it again, only to watch.",
    "# A key for every main screen; F1 shows the list of keys.",
    "# Tab: the next colony that builds nothing. Shift + Tab: the next fleet without orders.",
    "# Fleet panel and fleets screen: A all, N none, W able to fight, K one class, O to the last destination.",
    "# The mouse wheel scrolls every list.",
    "# Explain a picture without a text when the pointer rests on it.",
    "# H, or a button below a help box: technologies, buildings, ship parts, races and a technology tree.",
    "# J on the galaxy map: type a name of a star, colony, fleet or leader and go there.",
    "# Your own sign and text at a star: B in the star's box; B on the map lists them.",
    "# Galaxy map: how many turns the colonies of a star still build.",
    "# Galaxy map: number of ships beside your fleets.",
    "# Colonies list: food, industry and research of every colony as numbers.",
    "# M opens the messages of the last turns, newest first; a click goes to the place.",
    "# How many messages the message log (M) keeps.",
    "# Wide window: damage of a shot, of all shots and the chance to hit beside the weapons.",
    "# Wide window: damage of all shots and the chance to hit beside the weapons; with more room also of one shot.",
    "# Wide window: the special systems of your ship stand beside its weapons.",
    "# Wide window: attack, defense, evasion and marines of your ship.",
    "# Wide window: your ships that still have their turn; a click chooses one.",
    "# Wide window: shields, armor, structure and distance of the ship under the pointer.",
    "# Wide window: the weapons of the ship under the pointer.",
    "# Wide window: attack, defense, evasion and marines of the ship under the pointer.",
    "# Values: true or false. Default: true. Example: battle_specials = false",
    "# Values: true or false. Default: true. Example: battle_crew = false",
    "# Values: true or false. Default: true. Example: battle_ships_to_move = false",
    "# Values: true or false. Default: true. Example: battle_target_systems = false",
    "# Values: true or false. Default: true. Example: battle_target_weapons = false",
    "# Values: true or false. Default: true. Example: battle_target_crew = false",
    "# Small boxes and help texts at double size where the picture has room for them.",
    // Until 2026-12-25 (#1055).
    "# Use the whole window (wider and higher map, longer lists): crisp = whole pixel sizes and more rows where\n"
    "# that is possible, fill = always the original's 480 rows, larger and a little softer, off = 640x480 with\n"
    "# bars.",
    "# Values: off, crisp or fill. Default: crisp. Example: widescreen = fill",
    // Until 2026-12-25 (#1133).
    "# Esc opens the game menu and F5 saves during a battle; the save goes on exactly there. Your own keys:\n"
    "# key_quick_save.",
    // Until 2026-12-25 (#1053): both are off at first now.
    "# Values: true or false. Default: true. Example: run_turns = false",
    "# Values: true or false. Default: true. Example: battle_wait_all = false",
    // Until 2026-12-26 (#1053): the key on the ship design screen fills the ship that is shown.
    "# Ship design screen: F puts sensible ships into the free slots; your own designs stay as they are. Your own\n"
    "# keys: key_design_fill.",
    // Until 2026-12-24 (#1027).
    "# The rules of your last new Remake game, offered again before the next one: ids of the list above. No line =\n"
    "# the recommended ones, an empty value = none of them.",
    "# The rules of your last new Classic game, offered again before the next one: ids of the list above. No line =\n"
    "# the recommended ones, an empty value = none of them.",
    "# Values: ids with commas between them.",
    "# Leaders screen and hire box: the technologies a leader brings along, and which of them you know already.",
    // Until 2026-12-24 (#904, #1015).
    "# The windows of a battle's panel need a wide picture, and seldom all of them have room at once: those that\n"
    "# battle_window_order names first are shown, the others wait until there is room.",
    "# Which window of a battle's panel gets room first. The game writes the one you switch on last to the\n"
    "# beginning; windows not named here follow.",
    "# Values: numbers, specials, crew, ships_to_move, target_systems, target_weapons, target_crew, with commas\n"
    "# between them. Default: numbers, specials, crew, ships_to_move, target_systems, target_weapons, target_crew.\n"
    "# Example: battle_window_order = crew, target_crew",
    "# Council: a hall from your own pictures in the folder pictures/council beside the saves, if there are any.",
    // Until 2026-12-25 (#1060), when the explanations got two signs: everything the versions before wrote with one
    // sign and this one says in other words. New texts have two and need no line here.
    "# A line is `name = value`; lines with # are comments. What the command line (openmoo2 --help) or an\n"
    "# environment variable says wins over this file; what is missing here has its default.",
    "# OpenMOO2: all settings that last. Change them here or in the game (F10 in the Remake).",
    "# Wrong lines are named in the log and ignored. The program keeps your comments when it saves.",
    "# The sections follow the pages of the options; what is on no page comes after them.",
    "# Use the whole window (wider and higher map, longer lists): crisp = whole pixel sizes and more rows where\n"
    "# that is possible, fill = always the original's 480 rows, larger and a little softer, off = 640x480 with\n"
    "# bars. A file without this line means crisp.",
    "# The rules of your last new Remake game, offered again before the next one: the name of a preset, or your own\n"
    "# choice: ids of the list above, with a minus before the recommended ones you leave out. No line =\n"
    "# recommended.",
    "# The rules of your last new Classic game, offered again before the next one: the name of a preset, or your\n"
    "# own choice: ids of the list above, with a minus before the recommended ones you leave out. No line =\n"
    "# recommended.",
    "# Values: none, every, rich or poor | building numbers, trade, housing | a name.",
    // Until 2026-12-25 (#989).
    "# Records the game in its save; V on the map plays it again, only to watch. Your own keys: key_replay.",
    "# Tactical battles: the ships of both sides act in falling initiative. This one changes battles.",
    "# Ships stop before a missile hits them. This also counts in battles fought with AUTO.",
    // Until 2026-12-25 (#1150): the line of a switch that was taken out.
    "#    fix.events.arrival_without_zoom: The map view decides no arrivals",
    // Until 2026-12-25 (#1083): the name of an option in the list of the rules.
    "#    opt.galaxy.wide: Wide galaxy",
    // Until 2026-12-26 (#1430): the wide galaxies with the original's number of stars.
    "#    opt.galaxy.fit_window: Galaxy fits my window",
    "#    opt.galaxy.wide: Galaxy for 16:9",
    "#    opt.galaxy.wide_21_9: Galaxy for 21:9",
    "#    opt.galaxy.wide_32_9: Galaxy for 32:9",
    // Until 2026-12-25 (#1068): the first tour.
    "# A short guided game, one step at a time; switching it on starts at the first step.",
    "# Values: true or false. Default: false. Example: tutorial = true",
    "# Whether the tutorial was offered at the first start.",
    "# The step the tutorial stands at.",
    "# Values: a whole number 0 to 9. Default: 0. Example: tutorial_step = 2",
    // Until 2026-12-25 (#1059): plainer words, also for the names of rules.
    "# The ids: fix. = a mistake of the original is repaired, opt. = the rules change (only in the Remake). In the\n"
    "# Remake every fix. without a - and each opt. with a * is recommended, in Classic each fix. with a *.",
    "# A rough estimate of a battle from what you know: where the attack is chosen, and at the fleet panel while\n"
    "# the pointer is on a star with enemies.",
    "# The better of the two cloaks: while it hides an enemy ship, the pointer does not find it or its name. A ship\n"
    "# with the ordinary cloak is found.",
    "# Shift + T ends turns one after the other until something wants you; any key or click stops it. Your own\n"
    "# keys: key_run_turns.",
    "# Next idle colony",
    "# Next idle fleet",
    "# Galaxy map: own stars where a colony shrinks, is full or grows.",
    "# Galaxy map: the turns until the first colony of a star finishes what it builds; a red ! = one builds\n"
    "# nothing.",
    "# Colonies list: what every colony has left of its food, industry and research after its own upkeep.",
    "# German game data: three peoples have more natural German names on every screen. Saved games do not change.",
    "# With German game data: three races have more natural German names on every screen. Saved games do not\n"
    "# change.",
    "#    fix.ai.colony_worth_flags: AI rates colonies with its own traits",
    "#  * fix.colony.repeat_cancel_after_purchase: No money from cancelled repeat builds",
    "#  * fix.colony.settler_job_check: Farmers sent by the fields of their new home",
    "#    fix.combat.captured_carrier_fighters: Fighters of a taken ship stay loyal",
    "#    fix.combat.explosion_draws: Explosions without random draws",
    "#  * fix.design.miniaturization_loop: Miniaturization chain loop",
    "#    fix.design.tech_of_player_zero: AI ship design uses the right technologies",
    "#    fix.economy.job_memory: Colony output without remembered job values",
    "#  * fix.fleets.chain_bounds: Fleet icon chain bounds",
    "#    fix.galaxy.generator_quirks: Galaxy generator slips",
    "#    fix.invaders.tables_in_save: Invaders' tables in the save",
    "#  * fix.research.ai_pick_nothing_finishable: AI research pick with nothing finishable",
    "#    fix.research.ai_quirks: AI research choice",
    "#  * fix.research.chain_self_loop: Research chain self loop",
    "#  * fix.specials.claimed_system_keeps_planets: Claiming a special keeps planet specials",
    "#    fix.turn.economy_step_first: Empire economy before colonies",
    "#  * fix.ui.load_list_month: Month in the list of saves for several",
    "#  * fix.ui.load_slot_number: Slot number in the refusal for several",
    "#  * fix.ui.no_last_race_button_multiplayer: No last-race button in multiplayer",
    "#  * fix.ui.race_selection_custom_button: Custom race button and picture",
    "#  * fix.ui.redraw_bounds_checks: Redraw bounds checks",
    "#    opt.newgame.post_warp_start: Post-warp start",
    // Until 2026-12-26 (#1373).
    "# U on the map, a colony or the colonies list takes back the last order of the turn. Your own keys: key_undo.",
    "# Tab: the next colony that builds nothing. Shift + Tab: the next fleet without orders. Your own keys:\n"
    "# key_next_colony, key_next_fleet.",
    "# A short explanation where the pointer rests: fleets and figures of the map, a colony, the colonies list, the\n"
    "# message log and the menus.",
    "# Running turns stops when a fleet of another empire is new at a star with your colony.",
    // Until batch 145 (#1177): more kinds of pictures.
    "# Council, audience, news and invaders in your own PNG pictures, if any are in the folder 'pictures' beside\n"
    "# the saves.",
    // Until batch 147 (#1117): the size counts with "fill", too.
    "# Size of the galaxy map, the battles and the long lists: window pixels for each dot of the game. Smaller =\n"
    "# you see more of them, with smaller letters; auto = as large as possible, like all other screens. A number\n"
    "# that does not fit the window counts as the nearest one that does. Only with widescreen = crisp.",
    // Until batch 147 (#1094): the rules of a running game can be changed.
    "# The rules and bug fixes are chosen in the Rules window before a new game. A game keeps the rules it was\n"
    "# started with, in its save; the lines here only fill in the window for the next new game.",
    // Until batch 154 (#1873): clicks and videos got lines of their own.
    "# Sound effects and videos.",
    // Until batch 155 (#1968): plainer English.
    "# A click on a star with an own colony opens the colony at once.",
    "# Save before the end of every turn, to an own file (AUTOSAVE) in the folder of the saved games.",
    "# Planets list: how far the nearest own colony is, in parsecs.",
    "# Running turns stops when one of your ships has arrived at a star.",
    "# Running turns stops after a battle, a lost colony or lost ships.",
    "# Running turns stops when another empire speaks to you or a treaty changes.",
    "# Running turns stops when a leader reaches a new level, is dismissed or joins you.",
    "# Running turns stops when your spies or those of others report something.",
    "# Running turns stops at a random event, a monster or a wave of invaders.",
    "# Running turns stops when the turn summary would open by itself.",
    // Until #2163: they did not say to write the full path.
    "# The folder with the imported game data; empty = the program's own folder. --data and OPENMOO2_DATA_DIR win.",
    "# The folder of the saved games, never that of the original game; empty = the program's own folder. --save-dir\n"
    "# wins.",
    // Until #2532: the name of the document without its address.
    "# What the program writes down for bug reports (docs/logging.md). The small log with starts, exits and errors\n"
    "# is always kept, in the folder logs beside this file.",
    // Until #2427: the pace between normal and fast.
    "# Fast animations in tactical battles, as the last battle left them.",
    "# Values: true or false. Default: false. Example: battle_fast = true",
    // Until #2415: it did not say that the information screen changes with it.
    "# H, or a button below a help box: technologies, buildings, ship parts, races and a technology tree. Your own\n"
    "# keys: key_encyclopedia.",
    // Until #2426: the pointers of the races and the player's own.
    "# The mouse pointer: that of the original game or of the system; auto = original in Classic, system in the\n"
    "# Remake. --pointer wins.",
    "# Values: auto, original or system. Default: auto. Example: pointer = original",
    "# Values: off, crisp or fill. Default: fill. Example: widescreen = crisp",
    "# The look: a ready one, or own = the five values below. --monitor-look wins.",
    // Until #2975: ten slots in the Remake, too.
    "# Values: a whole number 0 to 10. Default: 0. Example: game_last_slot = 3",
});

}  // namespace

std::span<const std::string_view> old_comments() noexcept {
    return kOldComments;
}

}  // namespace openmoo2::config_detail
