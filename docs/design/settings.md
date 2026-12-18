# Comfort settings (#161, owner decision C3)

Per-user preferences that **never change a game result**: they are not rule options (those are chosen before a game
starts, ADR 0006), never stored in a save or its sidecar, and never touch parity tests. The set is the owner's list of
2026-12-15 (`open-decisions.md` C3).

**One exception:** `ship_initiative` does change battles. It is one of the original's own game settings (since version
1.3), which the original keeps in its settings file and not in a save, so it lives in the player's settings here too; it is
no rule option and the Rules window does not list it.

## The settings

| Key | Values | Default | Effect | Where wired |
|---|---|---|---|---|
| `music_volume` | 0..100 % | 100 | the in-game music (#206); 0 = music off | `app::GameSound::set_volumes` (music sink), `audio::GameAudio::set_volumes` |
| `effects_volume` | 0..100 % | 100 | sound effects (#206) and the sound of videos | `audio::VolumeSink` around the video sink and the effect voices (`app::run`, `app::GameSound`) |
| `voice_volume` | 0..100 % | 100 | voices; stored now, no effect: the game has no spoken lines outside the videos (docs/re/game-audio.md) | `ComfortSettings` |
| `fade_speed` | 0 or 25..400 % | 100 | speed of the fades between screens (docs/re/new-game.md "Fades"); 0 = no fades, a transition happens at once | `ui::ScreenStack::set_fade_speed` |
| `animation_speed` | 25..400 % | 100 | the screen clock (blinking, animations): the top screen gets `speed/100` clock steps per tick; videos keep their own time (`Screen::scales_with_animation_speed`) | `ui::ScreenStack::set_animation_speed` |
| `language` | `en`, `de` | `en` | language of the remake's own windows (Rules window, settings screen); `--language` overrides it and is never written back, unless the player picks a language on the settings screen (row "Language": English / Deutsch, takes effect at once for the screen itself and for the Rules window opened afterwards, written when the screen closes); the game's own texts come from the chosen data folder and are not affected; kept in Classic | `app::run` -> `Session::language`, `ui::RulesScreen`, `ui::SettingsScreen` |
| `last_rules_classic`, `last_rules_remake` | comma separated rule option ids (empty = none) | absent | the player's last rule choice per mode, written when the Rules window is accepted and offered again next time (#194, `rule-options.md`); only pre-selects, never part of a save; kept in Classic | `Session::remember_rules`, `app/new_game.cpp` |
| `skip_intro` | true/false | false | no start-up videos (`--skip-intro` does the same) | `Options::skip_intro` |
| `auto_save_every_turn` | true/false | false | an own slot `AUTOSAVE.GAM` (+ sidecar) written **before every turn end**, on top of the original's slot-10 cadence (every 4th turn, `--auto-save-dir`). Folder: `--auto-save-dir`, else `.../OpenMOO2/saves` next to the data folder. A write failure is logged, the turn goes on | `Session::turn_save_dir`, `app::end_turn` |
| `video_letterbox` | true/false | false | videos scaled to the largest size that fits (#57; `--video-letterbox` does the same) | `Options::video_letterbox` |
| `ship_initiative` | true/false | false | tactical battles: the ships of both sides act in one turn in falling initiative ([`../re/tactical-ai.md`](../re/tactical-ai.md) section 19) | `Session::ship_initiative` -> `TurnState::tactical_settings` (`app::end_turn`) |
| `keys_screens`, `keys_idle`, `quick_save`, `wheel_lists` | true/false each | true | keys for every main screen and the F1 list, next idle colony / fleet, quick save and load, the wheel over lists (#234, [`comfort-features.md`](comfort-features.md)); forced off in Classic | `Session::comforts`, `app::Comforts` |
| `turn_warning`, `tooltips` | true/false each | false | question before a turn with forgotten orders, tooltips (#234); forced off in Classic | `app::ask_before_turn`, `ui::ComfortLayer` |
| `autosave_slots` | 1..10 | 1 | how many files `auto_save_every_turn` keeps: `AUTOSAVE`, `AUTOSAVE2`, ... (#234) | `app::shift_auto_saves` |
| `overlay_unexplored`, `overlay_colony_state`, `overlay_production`, `overlay_research_turns`, `overlay_list_net`, `overlay_distances` | true/false each | false | the second group of information layers (#170, [`overlays.md`](overlays.md)); forced off in Classic | `Session::overlays`, `ui/more_overlays.*` |
| `widescreen` | `off`, `crisp`, `fill` | `crisp` | a wider galaxy map and a star field around the other screens (#164, [`widescreen.md`](widescreen.md)): `crisp` = whole-number scaling where that nearly fills the window, `fill` = always fill it, `off` = 640x480 with black bars; Modern only, forced off in Classic; takes effect at once | `app/src/wide_stage.hpp`, `app::run` |
| `overlay_scan_range`, `overlay_colony_badges`, `overlay_fleet_ships`, `overlay_arrivals`, `overlay_list_growth` | true/false each | false | information layers on the galaxy map and the colonies list (#170, [`overlays.md`](overlays.md)); Modern only, forced off in Classic | `Session::overlays`, read by `GalaxyMapScreen` and `ColoniesListScreen` at every drawing |

The other input extras of ADR 0004 (pointer style, own key bindings) are not part of this set: `--pointer` stays a command
line option.

## Classic

Classic keeps the original's defaults (`effective_comfort_settings(stored, classic = true)`): fade speed, animation
speed, video scaling, the extra auto-save, the comforts of #234 and every overlay are forced to the original's values whatever the file says. Only the
device-level comforts apply in Classic, because the original has them too: the volumes, skipping the start-up videos
(the original's `/skipintro`) and ship initiative (a setting of the original). The settings screen is not offered in Classic (the file can still be edited).

## The file

`settings.ini`, text, `key = value` lines, `#` or `;` comments, case-insensitive keys (`core/comfort_settings.hpp`).
Unknown keys and invalid values are logged as warnings (naming file, line, key, value) and that setting keeps its
default; a missing file means all defaults. It is written through a temporary file and renamed. The commented file is
written when the settings screen closes.

| Platform | Folder |
|---|---|
| Windows | `%APPDATA%\OpenMOO2\` |
| Linux | `$XDG_CONFIG_HOME/OpenMOO2/`, else `~/.config/OpenMOO2/` |
| macOS | `~/Library/Application Support/OpenMOO2/` |

`OPENMOO2_CONFIG_DIR` replaces the folder; `--settings FILE` names the file itself. **Headless runs (`--headless`)
read no file unless `--settings` is given**, so tests never depend on or change the user's settings. Command line flags
(`--skip-intro`, `--video-letterbox`, `--mute`) are applied on top of the file and are never written back.

## The settings screen

`ui::SettingsScreen` (`ui/settings_screen.hpp`), **F10** in the game (Modern, not during a video or fade; also from an
input script) or `--settings-screen` at the start (needs the data folder: it draws with the game's fonts). A remake-only
screen in the remake's own style: no pictures of the original, a dark panel with its own palette and the game's fonts;
it is opaque and sets no pointer images (Modern uses the system pointer). It follows the screen pattern of
[`ui-screens.md`](ui-screens.md): a `Screen` with `handle` / `draw`, pure helper functions (`settings_step`,
`settings_click`, `settings_row_at`) for tests, and a handler that the app installs.

Keys: Up/Down/Tab move the focus, Left/Right step the value, Space/Enter switch a box, cycle a choice or press a
button, Escape or F10 close. Mouse: click or drag a slider, click a choice or box, buttons. The language row has two segments (English, Deutsch); Defaults does not reset it. Volumes step by 10, speeds
choose from Off/Slow/Normal/Fast (a hand-edited value in between steps to the next listed one). Changes apply live
(volume of videos, fades, animation speed, the auto-save folder); skip intro and video scaling apply at the next start.
**Defaults** restores the original's values; **Close** (and Escape) writes the file. Labels are English or German
(`language`, below; the umlaut mechanism is described in `rule-options.md`); more languages follow with the translation
files (C5).

**More...** opens the second page, `ui::ComfortsScreen` (`ui/comforts_screen.*`): the switches of #234 and the
second group of overlays. Its rows are built from `kComfortFlags` and `kMoreOverlayFlags` (`core/`), so a new switch
needs one line there; the line under the rows explains the focused one. Up/Down/Tab, Space/Enter, Left/Right and the
mouse work as on the first page; Escape goes back to it, and the file is written when the first page closes.

## Tests

`tests/core/comfort_settings_test.cpp`, `tests/audio/volume_sink_test.cpp`, `tests/ui/settings_screen_test.cpp`,
`tests/ui/comforts_screen_test.cpp`, `tests/ui/screen_stack_test.cpp` (animation and fade speed), `tests/app/settings_store_test.cpp`,
`tests/app/options_test.cpp`. Screenshots: `openmoo2 --headless --data DIR --settings FILE --settings-screen
--snap-at N out.png`.

## Not yet

The voice volume has nothing to scale: the original has no spoken lines outside its videos (docs/re/game-audio.md).
Other interface comforts of the catalogue come after 1.0 (C3).
