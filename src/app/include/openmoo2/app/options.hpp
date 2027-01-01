// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Command line of the game program `openmoo2` (ADR 0004: Modern is the default, --classic selects Classic).
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::app {

struct Session;  // app.hpp

// Classic = the original's presentation and rules, Modern = the Remake.
enum class Presentation : std::uint8_t { modern, classic };
// Which mouse pointer the window shows: the system's, or the original's own cursor pictures (drawn into the frame).
// From own_race on in the Remake only (#2426, ui/pointer_set.hpp): the set of the people the player plays, that of one
// people (first_race + its number), or the player's own files. Their order is that of the row in the settings.
enum class PointerStyle : std::uint8_t {
    system,
    original,
    own_race,
    first_race,
    last_race = first_race + 12,
    own_files,
};
// The same as the word of the file says it: `automatic` is none of them.
[[nodiscard]] constexpr std::optional<PointerStyle> style_of(PointerChoice choice) noexcept {
    switch (choice) {
        case PointerChoice::automatic:
            return std::nullopt;
        case PointerChoice::original:
            return PointerStyle::original;
        case PointerChoice::system:
            return PointerStyle::system;
        default:
            return static_cast<PointerStyle>(static_cast<int>(PointerStyle::own_race) + static_cast<int>(choice) -
                                             static_cast<int>(PointerChoice::own_race));
    }
}
[[nodiscard]] constexpr PointerChoice choice_of(PointerStyle style) noexcept {
    return style == PointerStyle::original ? PointerChoice::original
           : style == PointerStyle::system
               ? PointerChoice::system
               : static_cast<PointerChoice>(static_cast<int>(PointerChoice::own_race) + static_cast<int>(style) -
                                            static_cast<int>(PointerStyle::own_race));
}
static_assert(choice_of(PointerStyle::own_files) == PointerChoice::own_files &&
              style_of(PointerChoice::own_files) == PointerStyle::own_files);

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct Options {
    // Hidden test option --test-crash: the program crashes on purpose in its first frame, so that testers can see the
    // crash report (docs/logging.md). Only the command line knows it: no menu, no setting.
    bool test_crash = false;
    // Hidden test option --test-error: an exception leaves the main loop in the first frame, as an unexpected error
    // does.
    bool test_error = false;
    // Hidden test option --test-crash-in PLACE[:overflow]: the program crashes on purpose in the thread `errand` (with
    // --import-screen), `turn`, `edition` or `stack` (with --real-time) (#2537), by an error that nobody catches or by
    // an overflow of the stack.
    std::string test_crash_in{};
    bool test_crash_overflow = false;
    // Hidden test options for the sign that a turn is being worked out (#2121): --test-slow-turn MS lets every turn
    // take so much longer, before and after each question or battle in it, --busy-shot PATH writes the picture with the
    // sign as PNG. Both need --headless.
    std::int32_t test_slow_turn = 0;
    std::string busy_shot{};
    std::function<void(Session&)> test_session{};  // tests only, no option: sees the session before the main loop
    // A network game on this computer for headless tests (#2482, src/net_start.hpp): --host PORT opens the game of
    // --load for the people of --net-seats, --join 127.0.0.1:PORT takes part in one. 0 and "" = none.
    std::uint16_t net_port = 0;
    std::vector<std::uint16_t> net_seats{};
    std::string net_place{};
    // --codes FILE: the host writes the code of each free seat there, for his own account alone, and takes the file
    // away at the end. --code @FILE: --join takes the first one in it, for which it waits a while. Two programs of a
    // test have nobody who reads a code out; on the command line a code would stand in the log.
    std::string net_codes{}, net_code{};
    // Hidden, too: NETWORK in the multi-player set-up opens games on 127.0.0.1 at this port (--network PORT, #2766).
    std::uint16_t network_port = 0;
    int test_busy_fails = 0;  // tests only, no option: so often the picture with the sign does not reach the window
    Presentation presentation = Presentation::modern;
    bool mode_given = false;  // --classic or --modern was on the command line: over the configuration file
    std::optional<PointerStyle> pointer{};  // --pointer; empty = Classic: original, Modern: system
    bool headless = false;                  // offscreen video, dummy audio, software renderer (tests, CI)
    std::int64_t frames = 0;                // > 0: exit after this many frames (smoke tests); 0 = run until closed
    render::Size window_size{};             // empty = automatic
    std::int32_t canvas_width =
        0;  // --canvas-width N: Modern only, columns of the picture (even, 640 or more); 0 = off
    std::int32_t canvas_height = 0;  // --canvas-height N: rows of the picture (480 or more), with canvas_width; 0 = 480
    bool canvas_from_window =
        false;  // --canvas-width window: scripted runs take the size from the window and the setting
    bool fullscreen = false;
    // --fullscreen, --windowed, or --window alone (a window); then the configuration file's start_as. False = as the
    // player left it (app/display_store.hpp).
    bool fullscreen_given = false;
    bool fullscreen_from_config = false;  // fullscreen_given comes from start_as, not from the command line
    std::string monitor{};  // the configuration file's monitor and resolution (#601); empty = as remembered
    render::Size resolution{};
    bool vsync = true;
    bool pointer_from_config = false;   // `pointer` comes from the configuration file
    bool vsync_given = false;           // --vsync or --no-vsync, as above
    std::string log_levels{};           // e.g. "info,platform=debug"
    std::string log_file{};             // empty = none
    bool at_one_computer = false;       // not a switch: `load` comes from the list for several people (#605)
    bool into_room = false;             // nor this: the game that is loaded opens for people at other computers (#2766)
    std::string load{};                 // save to show (SAVEn.GAM); empty = the test picture (no main menu yet)
    std::string data_dir{};             // imported data; empty = the importer's default folder
    bool data_dir_from_config = false;  // data_dir comes from the configuration file, not from --data
    std::string rules_dir{};            // rule tables (data/rules); empty = next to the program
    std::optional<std::uint32_t> seed{};  // --seed: galaxy seed of a new game (default: from the clock; tests)
    std::int64_t empires = 0;             // --empires: a new game has 9 to 13 empires (tests; 0 = as chosen)
    std::int64_t colony = -1;           // >= 0: open the colony screen of this colony slot over the map (needs --load)
    std::int64_t turns = 0;             // --turns N: end N turns right after loading (needs --load; tests)
    std::vector<std::string> orders{};  // --order TEXT (repeatable): player commands applied after loading (tests)
    std::string save_to{};        // --save-to FILE: write the game (original format + sidecar) after every turn end
    std::string auto_save_dir{};  // --auto-save-dir DIR: where the auto-save (every 4th turn) writes its slot 10 file
    std::string save_dir{};       // --save-dir DIR: the folder of the save games (default: settings, per-user folder)
    // Campaigns (#620, Remake only): --campaign PATH starts the one in this folder at --campaign-level, --campaigns
    // opens the list; --campaign-dir DIR is where the list looks (default: `campaigns` in the player's folder).
    std::string campaign{};
    std::string campaign_level{};
    std::string campaign_choices{};  // --campaign-choices "race=9,size=1": the answers at the start, no windows (#994)
    std::string campaign_dir{};
    bool campaigns = false;
    // Mods (#158, Remake only): --mod PATH (repeatable) uses just these instead of the player's choice, --mods-dir DIR
    // is where the window looks (default: `mods` in the player's folder), --no-mods starts without any.
    std::vector<std::string> mods{};
    std::string mods_dir{};
    bool no_mods = false;
    // Headless tests of a guide (#532): --guide-play TICKS presses the first button of its box by itself after so many
    // ticks, --guide-choice N takes the N-th of several ways (0 = the first).
    int guide_play = 0;
    int guide_choice = 0;
    bool colonies = false;        // open the colonies list over the map (needs --load)
    bool research = false;        // open the research box over the map (needs --load)
    bool planets = false;         // open the planets list over the map (needs --load)
    bool leaders = false;         // open the leaders screen over the map (needs --load)
    bool fleets = false;          // open the fleets screen over the map (needs --load)
    int info = -1;                // open this page (0..4) of the information screen (needs --load)
    int report = -1;              // open the race report of this empire over the diplomacy screen (needs --load)
    int audience = -1;            // open the audience scene with this empire over the diplomacy screen (needs --load)
    bool diplomacy = false;       // open the diplomacy screen (the RACES button) over the map (needs --load)
    std::string tactical{};       // --tactical FILE: show the tactical combat screen of this battle set-up
    std::string tactical_dump{};  // --tactical-dump PATH: write the battle state there when an AUTO battle ends
    bool ship_design = false;     // open the ship design screen over the map (needs --load)
    int design_slot = 0;          // the design slot (0..4) the ship design screen opens on
    std::string snap{};           // write the 640x480 screen as PNG here when the program ends; empty = no
    std::string input_script{};   // test runs: file with scripted key/mouse events at ticks (needs --headless)
    std::vector<std::pair<std::int64_t, std::string>> snap_at{};  // test runs: PNG of the screen after tick N
    bool snap_pointer = false;  // --snap/--snap-at pictures also show the original's pointer at the last mouse position
    // Test runs: PNG of the window itself, with the look of an old monitor, after tick N. Uses the real video driver
    // with a window that is never shown (--headless still: no sound, no dialogs).
    std::vector<std::pair<std::int64_t, std::string>> window_shot{};
    // --real-time: test runs: the screens' clock is the real one and pictures go through the real video driver, with a
    // window that is never shown; the log then tells how evenly they came (#2408).
    bool real_time = false;
    double refresh = 0;  // --refresh N: such a run counts on a monitor with N pictures a second; 0 = the one there is
    // Tests: the program runs beside its window as for a player, but without a screen, and every picture of the window
    // comes here.
    std::function<void(const render::Rgba32Image&)> watch_window{};
    // Tests only, no option: gets every picture the program draws, in its order, with the screen on top (#2438).
    std::function<void(const render::Rgba32Image&, std::string_view)> test_picture{};
    std::optional<MonitorPreset> monitor_look{};  // --monitor-look: over the settings file, both modes (#307)
    bool mute = false;                            // no sound (headless runs are always silent)
    bool skip_intro = false;                      // no start-up videos, as the original's /skipintro
    bool video_letterbox = false;                 // Modern only: films fill the window whatever the settings say
    // --settings FILE: the configuration file. main_entry() puts the file in use here when it was not given
    // (app::locate_config); empty = this run has none.
    std::string settings_file{};
    std::string settings_older{};        // one of an older place that could not be read yet (ConfigCreation::unread)
    bool settings_older_counts = false;  // or could not be taken over: this run uses it (ConfigCreation::waiting)
    bool settings_unread = false;   // settings_file is there, but could not be read: mode and folders are the defaults
    bool settings_refused = false;  // the same, because nothing in it can be used (LoadedConfig::refused)
    std::string settings_fault{};   // the file one of the two is about: settings_file or one of an older place
    std::string keep_dir{};         // the folder of the hall of fame; empty = that of settings_file
    // SDL's video driver the environment asks for (SDL_VIDEO_DRIVER); main_entry() fills it, empty = SDL chooses.
    std::string video_driver{};
    std::optional<Language> language{};  // --language en|de: the language of the remake's own windows (over the file)
    // --data-language: the language of the game's own texts where the data have several (#1565), over the file; run()
    // puts the choice of the file in here when the command line has none.
    std::optional<DataLanguage> data_language{};
    bool settings_screen = false;  // --settings-screen: open the settings screen at the start (Modern; needs data)
    std::string settings_page{};   // --settings-page NAME: one page of them at the start (ui::kSettingsPages)
    bool tutorial_offer = false;   // --tutorial-offer: headless tests ask about the tutorial as at a first start
    bool import_screen = false;    // --import-screen: open the import screen (first start) even though data exists
    std::vector<std::string> import_sources{};  // --import-source PATH (repeatable): the screen's list, no own search
    bool show_help = false;
    bool show_version = false;
    bool print_config = false;  // --print-config: a complete configuration file with the defaults on stdout
};
// NOLINTEND(readability-redundant-member-init)

// The options of a command line, or why it is wrong.
struct ParseResult {
    Options options{};
    std::string error{};  // non-empty: the command line is invalid; names the argument and the problem
};

// args excludes the program name.
[[nodiscard]] ParseResult parse_options(std::span<const std::string_view> args);

// Options that do not go together, e.g. a Remake option with Classic: the sentence, or empty. parse_options() asks it;
// again after the configuration file chose the mode.
[[nodiscard]] std::string option_conflict(const Options& options);

// The pointer the program really uses: --pointer, else the original's in Classic and the system's in Modern. Classic
// never has one of the Remake's sets: the original's stands there.
[[nodiscard]] PointerStyle pointer_style(const Options& options) noexcept;

// Whether no sound card is used: --mute, a run without a window, or OPENMOO2_MUTE (`by_environment`).
[[nodiscard]] constexpr bool stays_silent(const Options& options, bool by_environment) noexcept {
    return options.mute || options.headless || by_environment;
}

// A run with a script, a limit of frames or pictures of itself, or --headless: nobody sits in front of it.
[[nodiscard]] bool scripted_run(const Options& options) noexcept;
// The one decision whether a run belongs to a machine and not to a person at the screen (#556): a scripted run, or a
// video driver that shows nothing (`dummy`, `offscreen`). Such a run uses none of the player's folders (saves, data,
// configuration, window.ini, hall of fame, logs) unless the command line or an OPENMOO2_ variable names one.
[[nodiscard]] bool run_by_machine(const Options& options);

// The text of --help.
[[nodiscard]] std::string_view usage_text() noexcept;

}  // namespace openmoo2::app
