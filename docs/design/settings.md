# Comfort settings (#161, owner decision C3)

Per-user preferences that **never change a game result**: they are not rule options (those are chosen before a game
starts, ADR 0006), never stored in a save or its sidecar, and never touch parity tests. The set is the owner's list of
2026-12-15 (`open-decisions.md` C3).

**Classic is the exception:** there `ship_initiative`, `game_event_news`, `battle_missile_warning` and `battle_fast` change the course of
a game, because they do in the original, which keeps them in its settings file and not in a save. In the Remake the same save and the
same orders give the same game, whatever the player has switched on:

- ship initiative is a rule of each game, `opt.combat.ship_initiative`, chosen with the other rules and kept in the save (#940, below);
- the news draw their opening lines always, and the switch only shows or hides them (#939);
- with `fix.combat.screen_independent_rules` (recommended) the missile warning counts only for ships a human steers (#940), and the
  speed of the animations is part of the same repair (#744).

`tests/app/same_game_test.cpp` proves it: 50 turns with the defaults and with every key of the configuration file at another value. It
takes the keys from the table of the file, so a new setting is tried by itself. **A new setting that changes a game fails there: make it
a rule option.**

### A setting becomes a rule of the game

`app/moved_settings.hpp`, `kMovedSettings` (`core/game_options.hpp`) counts them. Nobody loses what he had switched on:

- **A game from before** (no `moved-settings` in its save) takes the player's setting when it is loaded, once, with a line in the log; from
  then on the save decides. A turn that waits in its middle keeps what it was started with.
- **A new game:** the rules window opens with the rule chosen when the player has the setting on, until he has accepted the rules once
  (`moved_settings` in the file). The page Gameplay has no row for it any more; the row "Rule changes..." names it.
- **Classic** keeps the setting on its page of the GAME menu.

## The wheel over a value

`wheel_settings` (#2982, off at first, independent of `wheel_lists`). The value is what stands at the right of a line: the column of the volume bars, and as far left as a longer text goes.

- Up = louder, larger or the next choice, down = back, one step for each notch; it stops at both ends. Lists that begin with the largest (Resolution, Picture size) go the other way round (`SettingRow::falls`), so up is always larger.
- Over the text at the left, a heading, a switch (its lamp is at the left), a line that opens a window and a dimmed line it scrolls as always.
- It goes on with what it has begun until the pointer moves: a value that slides under the pointer while the page is scrolled is not changed.
- What gives the window another size (`SettingRow::window`: Shown as, Monitor, Resolution, Widescreen) changes once for each picture drawn, however fast the wheel turns. Is another line under the pointer afterwards, nothing happens until it moves, as with a click.

## The settings

| Key | Values | Default | Effect | Where wired |
|---|---|---|---|---|
| `music_volume` | auto, 0..100 % | auto = 100 in the Remake, 50 in Classic as in the original (#1677); a file from before keeps 100 | the in-game music (#206); 0 = music off | `app::GameSound::set_volumes` (music sink), `audio::GameAudio::set_volumes` |
| `master_volume` | 0..100 % | 100 | Remake only (#1873): one volume over all others, which count within it; 0 = silence | `app::volumes_of` |
| `effects_volume` | auto, 0..100 % | as for the music | sound effects (#206); in Classic also clicks and the sound of videos | `app::GameSound::set_volumes` (effect voices) |
| `clicks_volume` | auto, 0..100 % | auto = as loud as `effects_volume` | Remake only (#1873): the two sounds of clicked fields (entries 40 and 41) | `audio::group_of_entry` |
| `films_volume` | auto, 0..100 % | auto = as loud as `effects_volume` | Remake only (#1873): the sound of the videos | `app::GameSound::watch_film` |
| `background_mute` | on, off | off | Remake only (#1874): silent while another window has the keys or the game is minimised; a quarter of a second down and up, music and effects go on unheard | `app::GameSound::set_away`, `platform::Window::in_front` |
| `music_choice` | original, all | original | Remake only (#1882): `all` plays every piece of the game (tracks 1 to 6, 8, 10, 101 to 116, 118 to 120) once in a mixed order on the everyday screens; battles, talks and the other scenes keep theirs. The order comes from the generator of the music, never from that of the game | `audio::GameAudio::set_all_tracks` |
| `music_crossfade` | on, off | off | Remake only (#1877): when the music changes both tracks overlap for 1.2 seconds, about as loud as one; before a film the music still goes down at once | `app::SoundFeatures` |
| `music_ducking` | on, off | off | Remake only (#1877): the music goes down to 45 percent of its volume in an eighth of a second for blasts, monsters that break up, a boarding and the call of a new turn, and is back about a second later | `app::SoundFeatures`, `audio::music_steps_back_for` |
| `music_rear` | on, off | off | Remake only (#1879): with 5.1 or 7.1 speakers a soft copy of the music comes from behind, [`sound.md`](sound.md) "More speakers"; films and clicks never. Its row is only there when the device has them | `app::rear_music_of`, `audio::RearMusic` |
| `sound_device` | auto or a name | auto = the system's default | Remake only (#1875): the device that plays, live; one that is missing counts as the default until it is back | `platform::SoundOutput::choose`, `app::GameSound::choose_device` |
| `speakers` | auto, stereo, headphones, 5.1, 7.1 | auto | Remake only (#1875): `auto` = as many speakers as the device has; `headphones` = the sounds that have a place lie around the head (#1878), `5.1` and `7.1` = around the room (#1879), [`sound.md`](sound.md) "The library" and "More speakers". A device with fewer speakers plays what it has, and the page Sound offers only what the device of the moment has | `app::listening_of`, `audio::listening_on`, `platform::SoundOutput::listen` |
| `sound_places` | on, off | on | Remake only (#1979): a sound of a battle by hand or on the ground comes from where it happens, [`sound.md`](sound.md) "Places" | `audio::GameAudio::set_places`, `audio::gains_at` |
| `room_sound` | off, subtle, full | off | Remake only (#1880): effects have the echo of the room the screen stands for, [`sound.md`](sound.md) "Rooms"; its row is only there when the sound library can do it | `app::rooms_of`, `audio::room_of_screen`, `platform::SoundOutput::room` |
| `clean_sound` | on, off | off | Remake only (#1881): music and effects are worked out anew from the 8 bit samples, [`sound.md`](sound.md) "Less hiss"; films stay as they are | `audio::CleanSound` |
| `own_sounds` | on, off | on | Remake only (#1883): WAV, FLAC and OGG files of mods and of the player's own folder `own-sounds` in place of the game's, [`own-sounds.md`](own-sounds.md) | `app::find_own_sounds`, `app::GameSound::set_own_sounds` |
| `voice_volume` | 0..100 % | 100 | voices; stored now, no effect: the game has no spoken lines outside the videos (docs/re/game-audio.md) | `ComfortSettings` |
| `fade_speed` | 0 or 25..400 % | 100 | speed of the fades between screens (docs/re/new-game.md "Fades"); 0 = no fades, a transition happens at once | `ui::ScreenStack::set_fade_speed` |
| `animation_speed` | 25..400 % | 100 | the screen clock (blinking, animations): the top screen gets `speed/100` clock steps per tick; videos keep their own time (`Screen::scales_with_animation_speed`); with `access_epilepsy` more than 200 counts as 200 | `ui::ScreenStack::set_animation_speed` |
| `pointer_scale` | 50..200 % | 100 | Remake only (#2425, #2615, #2981): the size of the mouse pointer, every kind of pointer; its name was `pointer_size` while 100 was two thirds of today's: such a line counts until there is one with the new name (150 = 100, 200 = 125, up to 100 the same number); the list has 50, 75, 100, 125, 150 and 200, a larger number (400 was allowed until 2026-12-30) counts as 200, [`../re/mouse-pointer.md`](../re/mouse-pointer.md) "The size of the pointer"; the point that clicks stays | `app::PointerSize`, `app::PointerLook`, `ui::original_pointer_film` |
| `pointer_moves` | auto, always, never | auto | the races' pointers move a little: on a click, over a ship, while the game waits, #2440, [`mouse-pointers.md`](mouse-pointers.md); forced off in Classic | `app::PointerLook` |
| `battle_fast` = `half` | with `true` and `false` | - | Remake only (#2427): the pace between normal and fast, [`../re/tactical-animations.md`](../re/tactical-animations.md) "The pace between"; `false` in Classic; in no save and no recorded turn, as the battle is played at the normal speed | `BattleSwitches::half_fast` -> `TacticalSettings::half_pace` -> `ui::TacticalRun` |
| `language` | `auto`, `en`, `de` | `auto` | language of the remake's own windows (Rules window, settings screen); `auto` = the player has chosen none: German with German game data, else English (#235; a file written before that has `en`, which counts as a choice); `--language` overrides it and is never written back, unless the player picks a language on the settings screen (row "Language": English / Deutsch, takes effect at once, also in every window that lies under the page (#1296, `ui::LiveLanguage`; messages already written down keep their words), written when the screen closes); the game's own texts come from the chosen data folder and are not affected; kept in Classic | `app::run` -> `Session::language`, `ui::RulesScreen`, `ui::SettingsScreen` |
| `data_language` | `auto`, `en`, `de`, `fr`, `es`, `it` | `auto` | the language of the original's own texts where the data have several, #1565, [`data-language.md`](data-language.md); `auto` = as the original of this copy starts; `--data-language` overrides it; counts from the next start on; kept in Classic and by **Defaults** | `Session::data_language`, `app::open_data_files` -> `content::DataFiles::choose_language` |
| `data_language_told` | true/false | true; a file from before: false | whether the player was told once that an update has changed the language of the game's texts (#1588) | `app::changed_texts_notice` |
| `last_rules_classic`, `last_rules_remake` | `recommended`, `none`, `all` (Classic), or an own choice as comma separated ids, those left out with a minus before them (empty = none) | absent | the player's last rule choice per mode, written when the Rules window is accepted and offered again next time (#194, #1027, `rule-options.md`); only pre-selects, never part of a save; kept in Classic | `Session::remember_rules`, `app/new_game.cpp` |
| `custom_rules`, `own_rules_1`, `own_rules_2`, `own_rules_3` | empty, or as `last_rules_remake` | empty | Remake: the last own choice of the Rules window (#1686) and the player's three places (#1687, `rule-options.md`); kept in Classic, which does not use them | `Session::own_rules`, `ui::RulesScreen::offer_own_sets` |
| `skip_intro` | true/false | false | no start-up videos (`--skip-intro` does the same) | `Options::skip_intro` |
| `auto_save_every_turn` | true/false | false | an own file `AUTOSAVE` written **before every turn end**, on top of the original's slot-10 cadence (every 4th turn). Folder: the save folder ([`save-games.md`](save-games.md)). A failure costs none of the older files; the player is told once until it works again, the turn goes on (#1110) | `Session::turn_save_dir`, `app::write_turn_save` |
| `video_letterbox` | true/false | true (#520) | the intro and the ending films as large as the window allows ([`videos.md`](videos.md) section 5b; `--video-letterbox` switches it on for one run); forced off in Classic | `app::video_fit` -> `Session::video_fit` |
| `ship_initiative` | true/false | false | tactical battles: the ships of both sides act in one turn in falling initiative ([`../re/tactical-ai.md`](../re/tactical-ai.md) section 19); Classic only, on the settings page of the GAME menu; in the Remake a rule of each game (#940, above) | `app::turn_switches` -> `TurnState::tactical_settings` (`app::end_turn`) |
| `battle_fast`, `battle_moves`, `battle_missile_warning`, `battle_shields`, `battle_grid` | true/false each | only the warning true | the switches of the options panel in a tactical battle, as the last battle left them ([`../re/tactical-combat-screen.md`](../re/tactical-combat-screen.md)); in both modes; in the Remake also on the pages Gameplay and Interface, there dimmed while a turn runs; also written into saves | `GameOptions::battle` <-> `TurnState::tactical_settings` (`app::end_turn`) |
| `keys_screens`, `keys_idle`, `quick_save`, `save_in_battle`, `wheel_lists` | true/false each | true | keys for every main screen and the F1 list, next idle colony / fleet, quick save and load, saving in a battle (#439, [`battle-save.md`](battle-save.md)), the wheel over lists (#234, [`comfort-features.md`](comfort-features.md)); forced off in Classic | `Session::comforts`, `app::Comforts` |
| `wheel_settings` | true/false | false | Remake only (#2982): on the pages of F10 the wheel changes the volume or choice it is over, below "The wheel over a value"; forced off in Classic | `ui::SettingsScreen::wheel_changes` |
| `turn_warning`, `tooltips` | true/false each | true (#433) | question before a turn with forgotten orders, tooltips (#234); forced off in Classic | `app::ask_before_turn`, `ui::ComfortLayer` |
| `edge_scroll` | true/false | false | the zoomed galaxy map scrolls while the pointer touches the window's edge, #437, [`comfort-features.md`](comfort-features.md); forced off in Classic | `app::EdgeScroll`, `GalaxyMapScreen::scroll_edge` |
| `seamless_zoom` | true/false | false | the galaxy map zooms without steps, glides to the pointer and comes nearly three times as close; everything on it grows, #600, #905, [`widescreen.md`](widescreen.md) "Seamless zoom"; forced off in Classic | `GalaxyMapScreen::set_seamless`, `ui::MapGlide` |
| `map_depth` | true/false | true | with the seamless zoom the map gets depth (#1005, S119, [`widescreen.md`](widescreen.md) "Seamless zoom"); the words `light` and `strong` of its trial count as true; forced off in Classic | `GalaxyMapScreen::set_depth` |
| `battle_tiles` | true/false | true | a battle's bottom panel in tiles on a wide canvas, #1015, [`widescreen.md`](widescreen.md) "The panel's tiles"; forced off in Classic | `ui::battle_tiles_for` |
| `battle_numbers` | true/false | true | the weapons with damage and chance to hit where their tile has room, #468; forced off in Classic | `ui::plan_battle_tiles` |
| `battle_panel_own`, `battle_panel_target` | the contents of a side with commas, each alone (a tile), with `tab` or with `hidden` | `ship, weapons, crew, systems tab, specials, initiative`; `crew, weapons, systems, ship` | which tiles, in which order from left to right, #1015; what is left out is hidden. Files with the older switches (`battle_specials`, `battle_crew`, `battle_ships_to_move`, `battle_target_...`) are taken over: what was off is hidden, all off = `battle_tiles` off | `core/battle_panel.hpp`, `ui::BattlePanelScreen` |
| `battle_wait_all` | true/false | false (S132) | key Shift + W in a battle: all own ships that have not acted yet wait, #699, [`comfort-features.md`](comfort-features.md); forced off in Classic | `ui::comfort_action`, `TacticalScreen::let_all_wait` |
| `battle_follow` | true/false | true | a battle's view goes to the ship whose turn has come when it is not clearly in the picture, #1096, [`comfort-features.md`](comfort-features.md); forced off in Classic | `TacticalScreen::bring_into_view` |
| `battle_hide_cloaked` | true/false | true | the pointer, SCAN and the panel do not find an enemy ship with the better cloak while it cannot be shot at, #470, nor does the panel tell what it is in its own turn, #1154, [`../re/tactical-combat-screen.md`](../re/tactical-combat-screen.md); forced off in Classic (the original tells everything) | `TacticalScreen::pick` |
| `leaders_map_names`, `leaders_card` | true/false each | true | leaders screen on a wide window: names of the own colonies and their leaders on the star map (key N there), the card about one leader (key K), #469, [`widescreen.md`](widescreen.md); forced off in Classic | `Session::comforts` -> `ui::LeadersExtras` |
| `leaders_gifts` | true/false | true (S87) | the technologies a leader on offer brings along: a sign on his portrait on the leaders screen, the names in its tooltip, in the hire box and on the card, and which of them are known already, there and in the box after a turn, #704, #1009, [`comfort-features.md`](comfort-features.md); forced off in Classic | `Session::comforts` -> `ui::LeadersExtras`, `app/leader_offers.cpp` |
| `map_tax_rate`, `summary_settlers`, `research_chance` | true/false each | true (S87) | figures the original leaves out: the tax rate beside the money on the galaxy map (#701), the colonists under way in the turn summary (#702), the chance of a breakthrough in the research box (#703), [`comfort-features.md`](comfort-features.md) "Figures the original leaves out"; forced off in Classic | `sim::MapValues::show_tax_rate`, `app::settler_rows`, `ResearchBoxScreen::set_chances` |
| `encyclopedia_hides` | nothing, unknown, future | future | which technologies the encyclopedia and its tree leave out: none, all the empire does not have, or those it cannot research yet, #2418, [`encyclopedia.md`](encyclopedia.md); "nothing" in Classic | `ComfortFeatures::book_hide` -> `EncyclopediaScreen`, `app::tree_branches` |
| `encyclopedia_still` | true/false | false | the pictures of technologies in the encyclopedia stand still, #2471, [`encyclopedia.md`](encyclopedia.md); forced off in Classic | `Session::comforts` -> `EncyclopediaScreen::set_turning` |
| `tech_tree_round` | true/false | false | technology tree: the arrows go round its ends, `<` and `>` move by one branch; off = the arrows stop and whole pages are turned, #2412, [`encyclopedia.md`](encyclopedia.md); forced off in Classic | `Session::comforts` -> `TechTreeScreen` |
| `map_buttons` | true/false | true (S170) | DESIGN and CODEX in the bar of the galaxy map on windows from 16:9 on; needs `encyclopedia`, #1892, [`widescreen.md`](widescreen.md); forced off in Classic | `Session::comforts` -> `GalaxyMapScreen::set_bar_buttons` |
| `campaign_goals` | true/false | true | a campaign: the open goals and the shown counters beside the galaxy map on windows from 16:9 on, and three lines on where one is after loading, #2927, [`campaign.md`](campaign.md) section 29; forced off in Classic | `Session::comforts` -> `goals_beside_map`, `arm_recap` |
| `own_pictures` | true/false | true | council, audience, news and the invaders' room in pictures from the player's own folders, if there are any, #904, #1021, [`own-pictures.md`](own-pictures.md); forced off in Classic | `app::own_pictures` -> `CouncilScreen::set_own_halls` |
| `different_text` | true/false | false | Remake only (#2978): the words on the buttons of the game menu in a second lettering, [`menus.md`](menus.md) "The second lettering of the game menu"; forced off in Classic | `ui::make_game_menu_pictures` |
| `natural_names` | true/false | true | with German data three peoples have more natural German names wherever a screen shows them, #1051; saves, recordings, the stored message log and rules keep the names of the data; forced off in Classic | `core/german_names.*`, `Assets::set_natural_names`, `app/src/shown_names.*` |
| `keys_fleets` | true/false | true | keys that mark the ships of a fleet and send them to the last destination, #296, [`comfort-features.md`](comfort-features.md); forced off in Classic | `ui::comfort_action`, `app::Comforts` |
| `build_lists` | true/false | true | key Q: the player's build lists, #295, [`build-lists.md`](build-lists.md); forced off in Classic | `app::open_build_lists`, `app::bring_in_waiting` |
| `build_list` | one line per list, at most 30 | none | the lists: which new colonies get it, the items, the name; kept in Classic and by **Defaults** | `Session::build_lists`, `core/build_lists.hpp` |
| `find_by_name` | true/false | true | key J: find a star, colony, fleet or leader by name, #298, [`find-and-notes.md`](find-and-notes.md); forced off in Classic | `ui::comfort_action`, `app::open_find` |
| `undo_orders` | true/false | true | key U takes back the orders of the turn, #302, [`undo.md`](undo.md); forced off in Classic | `app::Comforts`, `UndoHistory` |
| `replays` | true/false | true | the game is recorded in its save and can be watched again (key V on the map), #300, [`replay.md`](replay.md); off: no new recording begins; forced off in Classic | `Session::replay` |
| `encyclopedia` | true/false | true | key H, CODEX on the galaxy map (#1892) and beside RETURN on the information screen (#2480): the encyclopedia and the technology tree, #305, [`encyclopedia.md`](encyclopedia.md); forced off in Classic | `app::Comforts` |
| `scouts` | true/false | true | key E on the fleet panel and the fleets screen: the marked warships explore by themselves, #301, [`scouts.md`](scouts.md); forced off in Classic | `ui::comfort_action`, `app::toggle_scouts` |
| `design_fill` | true/false | true | F fills the ship on the design screen, its button DEFAULT a cleared one, Shift + D on the build screen the free design slots, #700, #1053, #2991, [`design-fill.md`](design-fill.md); forced off in Classic | `app::Comforts::look`, `sim::fill_ship`, `app::fill_free_designs` |
| `show_tips` | true/false | true | a tip that comes once, for a key that is switched on, #1053, [`comfort-features.md`](comfort-features.md) "Where a key is shown"; forced off in Classic | `app::Comforts::show_tip` |
| `tutorial_light` | true/false | false | the tutorial and the guides of campaigns mark with light instead of the white corners: a ring round a star, a rounded frame round everything else, #2501, [`tutorial.md`](tutorial.md) "Light instead of the corners"; forced off in Classic | `CampaignGuide::box`, `TutorialMark::light` |
| `tip_wait_all_told` | true/false | false | remembered: that tip has come; "Show tips again" sets it back | `app::Comforts::on_tip_told` |
| `battle_forecast` | true/false | false | a rough estimate of a battle where the attack is chosen and in the fleet panel, #303, [`battle-forecast.md`](battle-forecast.md); forced off in Classic | `app::target_forecast`, `app::panel_forecast` |
| `map_notes` | true/false | true | the player's own notes on the map (key B), #304, [`find-and-notes.md`](find-and-notes.md); forced off in Classic | `app::own_notes`, `app::open_notes` |
| `message_log`, `run_turns` | true/false each | true, false (S132) | the message log (key M) and running turns (Shift + T), #293 / #294, [`message-log.md`](message-log.md); forced off in Classic | `Session::log`, `Session::run`, `app::open_message_log`, `app::start_run` |
| `stop_arrivals`, `stop_fleets`, `stop_battles`, `stop_diplomacy`, `stop_leaders`, `stop_spies`, `stop_events`, `stop_summary` | true/false each | true | what stops a run of turns besides every question (which always stops it); forced off in Classic | `app::run_after_turn` |
| `log_keep` | 50..2000 | 500 | how many messages the log keeps (the settings page offers 100, 200, 500, 1000, 2000) | `MessageLog::set_limit` |
| `run_limit` | 1..100 | 20 | the most turns one run takes (the settings page offers 5, 10, 20, 50, 100) | `app::run_after_turn` |
| `tutorial_offered` | true/false | false | whether the question about the tutorial at the first start was answered ([`tutorial.md`](tutorial.md)); `tutorial` and `tutorial_step` of older files are read and do nothing | `app::TutorialOffer` |
| `network_hint_read` | true/false | false | remembered: the hint before the first game over a network was read (S53, [`network-step-5.md`](network-step-5.md)); afterwards it stands in the help | `app::after_network_hint` |
| `autosave_slots` | 1..10 | 1 | how many files `auto_save_every_turn` keeps: `AUTOSAVE`, `AUTOSAVE2`, ... (#234) | `app::write_turn_save` |
| `save_dir` | a folder, empty = the default | empty | where the player's saves go and come from; `--save-dir` overrides it ([`save-games.md`](save-games.md)); kept in Classic and by **Defaults** | `app::save_folder` |
| `new_game_*` (9 values) | numbers; true/false | the original's first choices | the page before a new game as it was accepted last, in both modes (#952); the page opens with them, Classic with 8 empires at most (a higher number stays kept while its page is left at 8, and so does the random number, which Classic does not offer); written at ACCEPT, no row on the pages | `Session::options`, `LastNewGame` in `core/game_options.hpp` |
| `game_*` (12 switches), `game_last_slot` | true/false; 0..99 | as the original | the other switches of the original's own settings page in the GAME menu and the slot used last ([`save-games.md`](save-games.md)); kept in Classic; in the Remake rows of the pages since #540 (all but `game_enemy_moves`, which does nothing), so **Defaults** of their page sets them back (not the slot) | `Session::options`, `core/game_options.hpp` |
| `game_declined_states` | written by the program: ten games, and the campaign runs apart from them | empty | which states of a game *Continue* is not to offer again ([`kept-games.md`](kept-games.md)); Remake only |
| `game_load_folder` | a folder | empty | the folder chosen last on the page LOAD ([`load-page.md`](load-page.md)); written by the program, Remake only |
| `campaign_scripts_allowed` | written by the program, up to 40 check numbers | empty | the scripts of campaigns and mods the player has allowed ([`scripting.md`](scripting.md) sections 9 and 12); a changed script asks again; Remake only |
| `mod_panels_on` | written by the program, up to 100 names like `my.mod:map` | empty | the panels of mods the player has switched on ([`scripting.md`](scripting.md) section 13); Remake only |
| `mod_orders_on` | written by the program, check numbers with `:press` or `:my_turn`, as many as fit into 10,000 letters (about 135); the oldest yes goes first | empty | the mods that may give orders for the player ([`scripting.md`](scripting.md) section 13); Remake only |
| `rules_against_mods` | written by the program, up to 200 entries like `example.no-holes:-opt.galaxy.no_wormholes` | empty | where the player has set a switch of the rules otherwise than a mod wants it, a minus = he has it off ([`mods.md`](mods.md) section 5, #2942); counts for later new games as long as the same mod decides that line; `last_rules_remake` keeps his own choice without the mods' switches; Remake only | `Session::rules_against_mods`, `sim::ModSwitches` |
| `monitor_look`, `monitor_scanlines`, `monitor_stripes`, `monitor_glow`, `monitor_corners`, `monitor_curve`, `monitor_tone` | `off`/`light`/`strong`/`own`; 0..100 | off | the look of an old monitor on the finished picture, #307, [`monitor-look.md`](monitor-look.md); **also in Classic** (file or `--monitor-look`) | `app::run` -> `platform::Window::set_monitor_look` |
| `overlay_unexplored`, `overlay_colony_state`, `overlay_production`, `overlay_research_turns`, `overlay_list_net`, `overlay_distances`, `overlay_order_turns`, `overlay_ship_range`, `overlay_fleet_figures` | true/false each | false | the second group of information layers (#170, [`overlays.md`](overlays.md)); forced off in Classic | `Session::overlays`, `ui/more_overlays.*`, `ui/fleet_figures.*` |
| `overlay_areas` | `off`, `soft`, `hexagons`, `glow`, `corridors`, `dust` | `off` | the area each empire controls, in one of the styles of [`map-areas.md`](map-areas.md) (#698); Remake only |
| `widescreen` | `off`, `crisp`, `fill`, `16:9`, `21:9`, `32:9` | `fill` for new players; who has a file from before keeps `crisp` (#1055) | more room for the galaxy map, the lists, the fleets, the leaders and the build screen, and a star field around the other screens (#164, [`widescreen.md`](widescreen.md)): `crisp` = whole-number scaling where that nearly fills the window, `fill` = always fill it, `off` = 640x480 with black bars, a shape = as `fill` in a picture of that shape (#2934, [`widescreen.md`](widescreen.md) "A fixed shape"); Modern only, forced off in Classic; takes effect at once | `app/src/wide_stage.hpp`, `app::run` |
| `picture_size` | `auto`, 1..16 | `auto` | size of the galaxy map, the battles and the long lists (#454, [`tall-screens.md`](tall-screens.md) "Step 10"): how many window pixels each dot of the game gets there. `auto` = as large as possible, like all other screens; a smaller number shows more of them; not with `widescreen = off` (with `fill` since #1117); a number that does not fit the window counts as the nearest one that does; Modern only, forced to `auto` in Classic; takes effect at once | `app::picture_step`, `app::PictureRow` |
| `overlay_scan_range`, `overlay_colony_badges`, `overlay_fleet_ships`, `overlay_arrivals`, `overlay_list_growth` | true/false each | false | information layers on the galaxy map and the colonies list (#170, [`overlays.md`](overlays.md)); Modern only, forced off in Classic | `Session::overlays`, read by `GalaxyMapScreen` and `ColoniesListScreen` at every drawing |
| `access_colour_sight` | `normal`, `red_green`, `blue_yellow`, `none`, `own` | `normal` | one choice for the kind of colour blindness (#463): sets `access_signs` and `access_line_colours`; forced off in Classic; also offered on the first start | `choose_colour_sight`, `apply_colour_sight` (`core/access_settings.hpp`) |
| `access_signs`, `access_line_colours`, `access_large_boxes`, `access_messages_stay`, `access_calm`, `access_no_fades`, `access_epilepsy` | true/false each | false | accessibility (#297, [`accessibility.md`](accessibility.md)); forced off in Classic; also offered on the first start | `ui::set_access_look`, `ui/access.*` |
| `key_<action>` | two keys or `none` | the program's own | own keys (#299, [`key-bindings.md`](key-bindings.md)); only changed actions are written; Modern only | `ui::apply_key_bindings` |

Settings of the program itself (mode, window, pointer, data folder, log) are in the same file but not part of this set:
`core/config_file.hpp`, `ProgramSettings`.

The first three rows of the page Graphics (shown as, monitor, resolution) show and move the window itself; they are
no `ComfortSettings`, are remembered in `window.ini`, have the lines `start_as`, `monitor`, `resolution` and `window_size` in the file, and stay
with **Defaults** ([`display.md`](display.md)).

## Classic

Classic keeps the original's defaults (`effective_comfort_settings(stored, classic = true)`): fade speed, animation
speed, video scaling, the extra auto-save, the comforts of #234 and every overlay are forced to the original's values whatever the file says. Only the
device-level comforts apply in Classic, because the original has them too: the volumes (50 percent as long as the player has set none, #1677), the look of an old monitor (#307: only the finished picture), skipping the start-up videos
(the original's `/skipintro`) and ship initiative (a setting of the original). The pages do not exist in Classic: `install_settings_pages` sets
nothing there (test), the game menu keeps the original's own settings page, and the file can still be edited.

## The file

The settings are part of the configuration file `openmoo2.ini` (#318). For players: [`../configuration.md`](../configuration.md)
(place, what wins, the complete file). For the code:

- `core/setting_places.hpp` (#601): **where every key stands**, one line per key: section, small heading, order. The first six sections are the
  pages of the settings ([`menus.md`](menus.md)), built from the same list (#540). A key without a row says there why.
- `core/config_file.*`: **one table** (`table()` in `config_file.cpp`) with name, meaning, allowed values, example,
  reading and writing of every key. The file with its comments, the warnings, the list of changed settings in the log and the
  example in the documentation come from it. **A new setting = one entry there** (switches of `kComfortFlags`,
  `kMoreOverlayFlags`, `kAccessFlags`, `kKeyActions` come in by themselves) **and one line in `setting_places.hpp`**, without which the build or a
  test fails. "Only in the Remake." below a comfort setting comes by itself, from `effective_comfort_settings`. Then replace the example in
  `docs/configuration.md` by the output of `openmoo2 --print-config` (a test compares them).
- A setting nobody has changed stands there as `#key = default`, explanations begin with `##`, and the file is written anew every time (#1060, #1134):
  [`settings-file.md`](settings-file.md). `core/src/config_lines.cpp` judges whose a line is, `core/src/config_write.cpp` (#601) writes the text. Before the new
  text is used it is checked against the old one: same values, every line of the player as often as before; else the file stays.
- Explanations of versions before #1060 have one `#`. They are told from the player's notes by comparing whole groups of lines with today's words and with
  `config_old_texts.cpp`. **Who changes an explanation that such a version wrote adds the old text there**; a test with `tests/core/old_configs` says so.
- The rules in the comment come from the registry of the simulation, which `core` does not know: `app::rule_names()` passes them in.
- `app/settings_store.*`: the place (`locate_config`), the first start with the take-over of an older `settings.ini`
  (`create_config`), bringing the file up to date at the start (`refresh_file`), saving through a temporary file, and `apply_program_settings` (what the
  command line left open).
- `app/main_entry.cpp` reads the file before the log is set up and names it in `Options::settings_file`; `run()` uses only that.
  So tests that call `run()` never see a file of the user, and **test runs have none** unless `--settings` or
  `OPENMOO2_CONFIG_DIR` is given. Command line flags are applied on top and never written back.

## The pages (#540)

Six dialogs over the running screen that look like the original's own settings dialog and are built from its parts at run time (#233,
[`native-look.md`](native-look.md)): Graphics, Sound, Gameplay, Controls, Interface, Accessibility. What stands where, and where a new setting goes:
[`menus.md`](menus.md) "Pages". The way there: `Session::settings_page(page)` from any screen; **F10** in the game opens the game menu, which leads to them (Modern, not during a video or fade;
also from an input script), `--settings-screen` or `--settings-page NAME` at the start (they need the data folder).

| Part | What |
|---|---|
| `ui/settings_rows.*` | the rows: key, kind (volume, choice, switch, window), label and explanation in both languages, how to read and write the value |
| `ui/settings_pages.*` | the six pages: `page_rows()` takes the rows of a page in the order of `core/setting_places.hpp` and gives them their headings |
| `ui/settings_screen.*` | the dialog: lines, height, mouse, keys, dimmed rows, Defaults |
| `ui/page_buttons.*` | frame, words, letters and places of Accept, Default and Cancel, shared with the page of the keys |
| `app/settings_keeper.*` | what a change does until the player decides: values, session, program and window act at once; the lines of the file wait for Accept (or the end of the program); `remember()` as the page opens gives what Cancel does |
| `app/settings_host.*` | what only the program knows: rows of the window, of the program (waiting for the screen, pointer) and of the rules, notes, locks, opening |

The explanation of the row under the pointer stands below the list; the right button opens it as a help box.

Mouse: a click switches a switch, takes the next value of a choice, or sets a volume (drag; left of the bar = silent); wheel and
scroll bar move the list; a right click beside the lines cancels, a left click beside the dialog closes it while nothing is changed. Keys: Up/Down choose a row, Left/Right step its value,
Space does what a click does, Page Up/Down, Home and End scroll, F1 lists the keys, Enter accepts, Escape and F10 cancel. Volumes step by 10, speeds choose from
Off/Slow/Normal/Fast for the fades and Slow/Normal/Fast/Faster for the animations (a hand-edited value in between steps to the next listed one). Changes apply live, also the original's own switches; skipping
the intro applies at the next start. A row that cannot be changed now is dimmed and says why. **Default** restores the values of the shown page,
except the own keys, the language, the rules and the window, and is dimmed when there is nothing to restore. **Accept** keeps,
**Cancel** takes everything back ([`menus.md`](menus.md) "Pages"). More languages follow with the translation files (C5).

## Tests

`tests/core/comfort_settings_test.cpp`, `tests/audio/volume_sink_test.cpp`, `tests/ui/settings_screen_test.cpp`, `tests/app/settings_host_test.cpp`, `tests/app/settings_keeper_test.cpp` (every row changed and cancelled, the file byte for byte),
`tests/ui/screen_stack_test.cpp` (animation and fade speed), `tests/app/settings_store_test.cpp`,
`tests/app/options_test.cpp`. Screenshots: `openmoo2 --headless --data DIR --save-dir DIR --settings FILE --settings-page NAME
--snap-at N out.png`.

## Not yet

The voice volume has nothing to scale and so no row: the original has no spoken lines outside its videos (docs/re/game-audio.md).
Other interface comforts of the catalogue come after 1.0 (C3).
