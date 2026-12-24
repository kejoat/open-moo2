// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The table of all configuration keys, and reading, writing and updating openmoo2.ini from it (#318).
#include "openmoo2/core/config_file.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <format>
#include <functional>
#include <optional>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/tutorial.hpp"

namespace openmoo2 {
namespace {

using Lines = std::vector<std::string>;  // the values a key has in the file: none, one, or several (build_list)

// One key of the file.
struct Key {
    std::string_view section{};
    std::string name{};
    std::string meaning{};
    std::string values{};   // allowed values, as in the comment and in warnings
    std::string example{};  // a valid value other than the default
    // Takes a value into the configuration; false = not allowed (nothing changed).
    std::function<bool(PlayerConfig&, std::string_view)> read{};
    std::function<Lines(const PlayerConfig&)> write{};
    bool optional = false;  // may be absent: the file shows it switched off with '#'
    bool several = false;   // one line per entry
    bool own_text = false;  // holds texts of the player: never in the log
    bool old = false;       // only read, from files of older versions; never written or shown
};

struct Section {
    std::string_view name;
    std::string_view about;
};

constexpr std::array<Section, 13> kSections{{
    {"program", "The program itself: which game it starts and where its files are."},
    {"window", "The window and the picture."},
    {"sound", "Volumes in percent, 0 = silent."},
    {"log",
     "What the program writes down for bug reports (docs/logging.md). The small log with starts, exits and errors "
     "is always kept, in the folder logs beside this file."},
    {"saving", "Automatic saves of the Remake, on top of those of the original."},
    {"map", "Information on the galaxy map, the lists and the boxes. Only in the Remake; no rule or result changes."},
    {"comforts", "Keys, windows and helpers. Only in the Remake; no rule or result changes."},
    {"accessibility", "Easier to see. Only in the Remake."},
    {"keys",
     "Your own keys, only in the Remake: one or two keys with a comma between them, or none. A key is a letter, "
     "a digit, one of + - , . /, F1 to F9, Tab or Space, also with Shift+ before it. The lines show the "
     "program's own keys; remove the # to change one."},
    {"original", "The switches of the original's own settings page (GAME menu), in both modes."},
    {"monitor", "The look of an old monitor, in both modes. Only the finished picture changes; needs a graphics card."},
    {"build_lists", "Your build lists. Easier to change in the game (Q on a colony)."},
    {"remembered", "Written by the program: what it remembers from the last time."},
}};

// --- small helpers --------------------------------------------------------------------------------------------------

// Trimmed, lower case, whole number, yes or no.
std::string_view trim(std::string_view s) {
    constexpr std::string_view kBlank = " \t\r";
    const auto first = s.find_first_not_of(kBlank);
    return first == std::string_view::npos ? std::string_view{}
                                           : s.substr(first, s.find_last_not_of(kBlank) - first + 1);
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

std::optional<int> whole_number(std::string_view text) {
    int n = 0;
    const auto* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, n);
    return ec == std::errc{} && ptr == end ? std::optional{n} : std::nullopt;
}

std::optional<bool> truth(std::string_view text) {
    const std::string v = lower(text);
    if (v == "true" || v == "yes" || v == "on" || v == "1") {
        return true;
    }
    if (v == "false" || v == "no" || v == "off" || v == "0") {
        return false;
    }
    return std::nullopt;
}

std::string_view truth_word(bool v) {
    return v ? "true" : "false";
}

// Rule ids, separated by commas: trimmed, lower case, sorted, each once.
std::vector<std::string> rule_ids(std::string_view text) {
    std::vector<std::string> ids;
    while (!text.empty()) {
        const auto comma = text.find(',');
        if (const std::string_view id = trim(text.substr(0, comma)); !id.empty()) {
            ids.emplace_back(lower(id));
        }
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
    }
    std::ranges::sort(ids);
    const auto twice = std::ranges::unique(ids);
    ids.erase(twice.begin(), twice.end());
    return ids;
}

std::string joined(const std::vector<std::string>& parts) {
    std::string out;
    for (const std::string& part : parts) {
        out += out.empty() ? "" : ", ";
        out += part;
    }
    return out;
}

// --- the table ------------------------------------------------------------------------------------------------------

// Builders for the usual kinds of keys. `field` gives the value inside a configuration; it works on const and
// non-const ones.
template <class Field>
Key flag_key(std::string_view section, std::string_view name, std::string_view meaning, Field field) {
    const PlayerConfig fresh;
    const bool standard = field(fresh);
    return {.section = section,
            .name = std::string{name},
            .meaning = std::string{meaning},
            .values = "true or false",
            .example = std::string{truth_word(!standard)},
            .read =
                [field](PlayerConfig& c, std::string_view text) {
                    const auto v = truth(text);
                    if (v) {
                        field(c) = *v;
                    }
                    return v.has_value();
                },
            .write = [field](const PlayerConfig& c) { return Lines{std::string{truth_word(field(c))}}; }};
}

template <class Field>
Key number_key(std::string_view section, std::string_view name, std::string_view meaning, int lo, int hi, int example,
               Field field) {
    return {.section = section,
            .name = std::string{name},
            .meaning = std::string{meaning},
            .values = std::format("a whole number {} to {}", lo, hi),
            .example = std::to_string(example),
            .read =
                [field, lo, hi](PlayerConfig& c, std::string_view text) {
                    const auto n = whole_number(text);
                    if (!n || *n < lo || *n > hi) {
                        return false;
                    }
                    field(c) = *n;
                    return true;
                },
            .write = [field](const PlayerConfig& c) { return Lines{std::to_string(field(c))}; }};
}

// `words` in the order of the enumeration's values.
template <std::size_t N, class Field>
Key choice_key(std::string_view section, std::string_view name, std::string_view meaning,
               const std::array<std::string_view, N>& words, std::string_view example, Field field) {
    std::string values;
    for (std::size_t i = 0; i < N; ++i) {
        values += i == 0 ? "" : i + 1 == N ? " or " : ", ";
        values += words[i];
    }
    return {
        .section = section,
        .name = std::string{name},
        .meaning = std::string{meaning},
        .values = std::move(values),
        .example = std::string{example},
        .read =
            [field, words](PlayerConfig& c, std::string_view text) {
                const auto at = std::ranges::find(words, lower(text));
                if (at == words.end()) {
                    return false;
                }
                using Value = std::remove_cvref_t<decltype(field(c))>;
                field(c) = static_cast<Value>(at - words.begin());
                return true;
            },
        .write = [field, words](
                     const PlayerConfig& c) { return Lines{std::string{words[static_cast<std::size_t>(field(c))]}}; }};
}

template <class Field>
Key folder_key(std::string_view section, std::string_view name, std::string_view meaning, Field field) {
    return {.section = section,
            .name = std::string{name},
            .meaning = std::string{meaning},
            .values = "a folder, or empty",
            .example = "D:\\Games\\OpenMOO2",
            .read =
                [field](PlayerConfig& c, std::string_view text) {
                    field(c) = std::string{text};
                    return true;
                },
            .write = [field](const PlayerConfig& c) { return Lines{field(c)}; }};
}

// The keys that need their own reading.
Key language_key() {
    return {.section = "program",
            .name = "language",
            .meaning = "Language of the program's own windows; auto = as the game data. --language wins.",
            .values = "auto, en or de",
            .example = "de",
            .read =
                [](PlayerConfig& c, std::string_view text) {
                    const std::string v = lower(text);
                    const bool english = v == "en" || v == "english";
                    const bool german = v == "de" || v == "german" || v == "deutsch";
                    if (!english && !german && v != "auto") {
                        return false;
                    }
                    if (english || german) {
                        c.comfort.language = german ? Language::german : Language::english;
                    }
                    c.comfort.language_chosen = english || german;
                    return true;
                },
            .write =
                [](const PlayerConfig& c) {
                    return Lines{!c.comfort.language_chosen               ? "auto"
                                 : c.comfort.language == Language::german ? "de"
                                                                          : "en"};
                }};
}

Key window_size_key() {
    return {.section = "window",
            .name = "window_size",
            .meaning =
                "Size of the window in pixels; auto = as you left it, the first time as large as the screen allows. "
                "--window wins.",
            .values = "auto or WIDTHxHEIGHT",
            .example = "1280x960",
            .read =
                [](PlayerConfig& c, std::string_view text) {
                    ProgramSettings& p = c.program;
                    if (lower(text) == "auto") {
                        p.window_width = p.window_height = 0;
                        return true;
                    }
                    return parse_window_size(text, p.window_width, p.window_height);
                },
            .write =
                [](const PlayerConfig& c) {
                    return Lines{c.program.window_width == 0
                                     ? "auto"
                                     : std::format("{}x{}", c.program.window_width, c.program.window_height)};
                }};
}

Key fade_key() {
    return {.section = "window",
            .name = "fade_speed",
            .meaning =
                "Speed of the fades between screens in percent of the original's; 0 = no fades. Only in the "
                "Remake.",
            .values = std::format("0 for no fades, or a whole number {} to {}", kAnimationSpeedMin, kFadeSpeedMax),
            .example = "200",
            .read =
                [](PlayerConfig& c, std::string_view text) {
                    const auto n = whole_number(text);
                    if (!n || (*n != 0 && (*n < kAnimationSpeedMin || *n > kFadeSpeedMax))) {
                        return false;
                    }
                    c.comfort.fade_speed = *n;
                    return true;
                },
            .write = [](const PlayerConfig& c) { return Lines{std::to_string(c.comfort.fade_speed)}; }};
}

Key log_level_key() {
    return {.section = "log",
            .name = "log_level",
            .meaning =
                "How much the detailed log holds: info = the steps you would recognise, debug = every order and "
                "result with its values, trace = every function (large). --log and OPENMOO2_LOG win.",
            .values = "trace, debug, info, warn, error or off",
            .example = "trace",
            .read =
                [](PlayerConfig& c, std::string_view text) {
                    if (!log::parse_level(text)) {
                        return false;
                    }
                    c.program.log.level = lower(text);
                    return true;
                },
            .write = [](const PlayerConfig& c) { return Lines{c.program.log.level}; }};
}

Key log_modules_key() {
    return {.section = "log",
            .name = "log_modules",
            .meaning =
                "Other levels for single parts of the program (sim = rules and turns, app, ui, audio, content, "
                "platform ...), over log_level.",
            .values = "empty, or part=level with commas between them",
            .example = "sim=trace, ui=info",
            .read =
                [](PlayerConfig& c, std::string_view text) {
                    const auto spec = log::parse_level_spec(text);
                    if (!spec || spec->default_level) {
                        return false;
                    }
                    c.program.log.modules = std::string{text};
                    return true;
                },
            .write = [](const PlayerConfig& c) { return Lines{c.program.log.modules}; }};
}

Key rules_key(std::string_view name, std::string_view mode,
              std::optional<std::vector<std::string>> ComfortSettings::* field) {
    return {.section = "remembered",
            .name = std::string{name},
            .meaning = std::format("The rule options of your last new {} game, offered again in the Rules window. No "
                                   "line = nothing remembered, an empty value = none chosen.",
                                   mode),
            .values = "rule option ids with commas between them",
            .example = "",
            .read =
                [field](PlayerConfig& c, std::string_view text) {
                    c.comfort.*field = rule_ids(text);
                    return true;
                },
            .write =
                [field](const PlayerConfig& c) {
                    const auto& ids = c.comfort.*field;
                    return ids ? Lines{joined(*ids)} : Lines{};
                },
            .optional = true};
}

Key build_list_key() {
    return {
        .section = "build_lists",
        .name = "build_list",
        .meaning = std::format("One line per list, at most {}: the new colonies that get it by themselves | what to "
                               "build, in order | its name.",
                               kMaxBuildLists),
        .values = "none, every, rich or poor | building numbers, trade, housing | a name",
        .example = "every | 1 2 housing | My list",
        .read =
            [](PlayerConfig& c, std::string_view text) {
                auto list = parse_build_list(text);
                auto& lists = c.comfort.build_lists;
                if (!list || lists.size() >= kMaxBuildLists) {
                    return false;
                }
                const BuildListStart start = list->start;
                list->start = BuildListStart::none;
                lists.push_back(std::move(*list));
                if (start != BuildListStart::none) {  // one list per kind of colony: the last line wins
                    assign_build_list(lists, lists.size() - 1, start);
                }
                return true;
            },
        .write =
            [](const PlayerConfig& c) {
                Lines out;
                for (const BuildList& list : c.comfort.build_lists) {
                    out.push_back(format_build_list(list));
                }
                return out;
            },
        .optional = true,
        .several = true,
        .own_text = true};
}

std::string key_names(const std::array<KeyChord, 2>& keys) {
    return key_chord_name(keys[0]) + ", " + key_chord_name(keys[1]);
}

Key action_key(std::size_t index) {
    const KeyAction& action = kKeyActions[index];
    const std::string name = "key_" + std::string{action.id};
    return {.section = "keys",
            .name = name,
            .meaning = std::string{action.english},
            .values = "one or two keys, or none",
            .example = key_names(action.keys),
            .read =
                [name](PlayerConfig& c, std::string_view text) {
                    std::string error;
                    return parse_key_line(name, text, c.comfort.keys, error) && error.empty();
                },
            .write =
                [index](const PlayerConfig& c) {
                    const auto& keys = c.comfort.keys.keys[index];
                    return keys == kKeyActions[index].keys ? Lines{} : Lines{key_names(keys)};
                },
            .optional = true};
}

// What the switches of the original's settings page do, in the order of kGameOptionFields.
constexpr std::array<std::string_view, kGameOptionCount> kGameOptionMeanings{
    "The reports after the end of a turn.",
    "Stop at every turn; false = turns in which nothing happens follow each other.",
    "Show the moves of others; without effect, as in the original.",
    "The box of a star system and the fleet box grow when they open.",
    "A fleet box opens with all its ships chosen.",
    "Animated scenes: landing, audience, council, news.",
    "A click on a star with an own colony opens the colony at once.",
    "Lines from stars that send their new ships elsewhere.",
    "Random events as news; false = only a text box.",
    "Trade goods and housing leave a build list that gets something else to build.",
    "Save the game to slot 10 before the end of every 4th turn.",
    "The turn summary opens for serious messages only.",
    "Tactical battles: the ships of both sides act in falling initiative. This one changes battles.",
};

// The table's rows, added by group.
void add_program_keys(std::vector<Key>& t) {
    t.push_back(
        choice_key("program", "mode",
                   "Which game starts: remake = with fixes and comforts, classic = as the original. --modern and "
                   "--classic win.",
                   std::array<std::string_view, 2>{"remake", "classic"}, "classic",
                   [](auto& c) -> auto& { return c.program.mode; }));
    t.push_back(language_key());
    t.push_back(folder_key("program", "data_dir",
                           "The folder with the imported game data; empty = the program's own folder. --data and "
                           "OPENMOO2_DATA_DIR win.",
                           [](auto& c) -> auto& { return c.program.data_dir; }));
    t.push_back(folder_key("program", "save_dir",
                           "The folder of the saved games, never that of the original game; empty = the program's own "
                           "folder. --save-dir wins.",
                           [](auto& c) -> auto& { return c.comfort.save_dir; }));
    t.push_back(flag_key("program", "skip_intro", "No videos at the start.",
                         [](auto& c) -> auto& { return c.comfort.skip_intro; }));
}

void add_window_keys(std::vector<Key>& t) {
    t.push_back(window_size_key());
    t.push_back(choice_key("window", "start_as",
                           "How the game starts: auto = as you left it, on the same monitor; the first time in full "
                           "screen, or in a window if window_size is set. F11 or Alt+Enter switches at any time. "
                           "--fullscreen, --windowed and --window win.",
                           std::array<std::string_view, 3>{"auto", "fullscreen", "window"}, "window",
                           [](auto& c) -> auto& { return c.program.start_as; }));
    // Before start_as every file had the line `fullscreen = false`, written by the program itself. So `false` says
    // nothing about the player's wish and is passed over; `true` was set by hand and still counts.
    t.push_back(flag_key("window", "fullscreen", "Older form of start_as.",
                         [](auto& c) -> auto& { return c.program.old_fullscreen; }));
    t.back().old = true;
    t.push_back(flag_key("window", "vsync",
                         "Wait for the screen, so the picture does not tear. --vsync and --no-vsync win.",
                         [](auto& c) -> auto& { return c.program.vsync; }));
    t.push_back(choice_key("window", "pointer",
                           "The mouse pointer: that of the original game or of the system; auto = original in Classic, "
                           "system in the Remake. --pointer wins.",
                           std::array<std::string_view, 3>{"auto", "original", "system"}, "original",
                           [](auto& c) -> auto& { return c.program.pointer; }));
    t.push_back(
        choice_key("window", "widescreen",
                   "Use the whole window (wider and higher map, longer lists): crisp = whole pixel sizes and more "
                   "rows where that is possible, fill = always the original's 480 rows, larger and a little softer, "
                   "off = 640x480 with bars. Only in the Remake.",
                   std::array<std::string_view, 3>{"off", "crisp", "fill"}, "fill",
                   [](auto& c) -> auto& { return c.comfort.widescreen; }));
    t.push_back(flag_key(
        "window", "video_letterbox",
        "Videos as large as the window allows, with their own proportions; false = the size of the original. Only in "
        "the Remake; --video-letterbox switches it on for one run.",
        [](auto& c) -> auto& { return c.comfort.video_letterbox; }));
    t.push_back(fade_key());
    t.push_back(number_key("window", "animation_speed",
                           "Speed of blinking and animations in percent of the original's. Only in the Remake.",
                           kAnimationSpeedMin, kAnimationSpeedMax, 150,
                           [](auto& c) -> auto& { return c.comfort.animation_speed; }));
}

void add_sound_and_log_keys(std::vector<Key>& t) {
    t.push_back(number_key("sound", "music_volume", "Music.", kVolumeMin, kVolumeMax, 40,
                           [](auto& c) -> auto& { return c.comfort.music_volume; }));
    t.push_back(number_key("sound", "effects_volume", "Sound effects and videos.", kVolumeMin, kVolumeMax, 80,
                           [](auto& c) -> auto& { return c.comfort.effects_volume; }));
    t.push_back(number_key("sound", "voice_volume", "Voices (kept for later: the game has none outside its videos).",
                           kVolumeMin, kVolumeMax, 80, [](auto& c) -> auto& { return c.comfort.voice_volume; }));

    t.push_back(flag_key("log", "log_detailed",
                         "Also write the detailed log, logs/openmoo2-detail.log: every step with its values. Switch it "
                         "on before you repeat a bug. --log-file FILE does the same.",
                         [](auto& c) -> auto& { return c.program.log.detailed; }));
    t.push_back(log_level_key());
    t.push_back(log_modules_key());
    t.push_back(number_key("log", "log_size", "Size of one file of the detailed log in MB; then a new one begins.", 1,
                           100, 20, [](auto& c) -> auto& { return c.program.log.size_mb; }));
    t.push_back(number_key("log", "log_files", "How many files of the detailed log are kept; the oldest is deleted.", 1,
                           20, 3, [](auto& c) -> auto& { return c.program.log.files; }));
    t.push_back(number_key("log", "log_small_size", "The same for the small log: size of one file in MB.", 1, 100, 2,
                           [](auto& c) -> auto& { return c.program.log.small_size_mb; }));
    t.push_back(number_key("log", "log_small_files", "The same for the small log: number of files.", 1, 20, 5,
                           [](auto& c) -> auto& { return c.program.log.small_files; }));
}

void add_remake_keys(std::vector<Key>& t) {
    t.push_back(
        flag_key("saving", "auto_save_every_turn",
                 "Save before the end of every turn, to an own file (AUTOSAVE) in the folder of the saved games.",
                 [](auto& c) -> auto& { return c.comfort.auto_save_every_turn; }));
    t.push_back(number_key("saving", "autosave_slots", "How many of these files are kept.", kAutosaveSlotsMin,
                           kAutosaveSlotsMax, 5, [](auto& c) -> auto& { return c.comfort.comforts.autosave_slots; }));

    struct MapLayer {
        std::string_view key;
        bool OverlaySettings::* member;
        std::string_view meaning;
    };
    constexpr std::array<MapLayer, 5> kFirstLayers{{
        {"overlay_scan_range", &OverlaySettings::scan_range, "Galaxy map: how far your colonies can see."},
        {"overlay_colony_badges", &OverlaySettings::colony_badges,
         "Galaxy map: number of your colonies at every star."},
        {"overlay_fleet_ships", &OverlaySettings::fleet_ships, "Galaxy map: number of ships beside your fleets."},
        {"overlay_arrivals", &OverlaySettings::arrivals, "Galaxy map: turns until your next fleet arrives at a star."},
        {"overlay_list_growth", &OverlaySettings::list_growth,
         "Colonies list: population, maximum and growth under every name."},
    }};
    const auto layer = [&t](std::string_view key, bool OverlaySettings::* member, std::string_view meaning) {
        t.push_back(flag_key("map", key, meaning, [member](auto& c) -> auto& { return c.comfort.overlays.*member; }));
    };
    for (const MapLayer& l : kFirstLayers) {
        layer(l.key, l.member, l.meaning);
    }
    for (const OverlayFlag& f : kMoreOverlayFlags) {
        layer(f.key, f.member, f.help_english);
    }

    for (const ComfortFlag& f : kComfortFlags) {
        t.push_back(flag_key("comforts", f.key, f.help_english,
                             [m = f.member](auto& c) -> auto& { return c.comfort.comforts.*m; }));
    }
    t.push_back(number_key("comforts", "log_keep", "How many messages the message log (M) keeps.", kLogKeepMin,
                           kLogKeepMax, 1000, [](auto& c) -> auto& { return c.comfort.comforts.log_keep; }));
    t.push_back(number_key("comforts", "run_limit", "The most turns one run of turns (Shift + T) takes.", kRunLimitMin,
                           kRunLimitMax, 50, [](auto& c) -> auto& { return c.comfort.comforts.run_limit; }));

    std::array<std::string_view, kColourSights.size()> sights{};
    std::ranges::transform(kColourSights, sights.begin(), &ColourSightChoice::word);
    t.push_back(
        choice_key("accessibility", "access_colour_sight",
                   "Help for colour blindness. red_green sets access_signs and access_line_colours, blue_yellow "
                   "and none (no colours at all) set access_signs, whatever those lines say; with normal and "
                   "own they count.",
                   sights, "red_green", [](auto& c) -> auto& { return c.comfort.access.sight; }));
    for (const AccessFlag& f : kAccessFlags) {
        t.push_back(flag_key("accessibility", f.key, f.help_english,
                             [m = f.member](auto& c) -> auto& { return c.comfort.access.*m; }));
    }
    for (std::size_t i = 0; i < kKeyActions.size(); ++i) {
        t.push_back(action_key(i));
    }
}

void add_other_keys(std::vector<Key>& t) {
    for (std::size_t i = 0; i < kGameOptionFields.size(); ++i) {
        t.push_back(flag_key("original", kGameOptionFields[i].key, kGameOptionMeanings[i],
                             [m = kGameOptionFields[i].field](auto& c) -> auto& { return c.comfort.game.*m; }));
    }
    t.push_back(choice_key("monitor", "monitor_look",
                           "The look: a ready one, or own = the five values below. --monitor-look wins.",
                           kMonitorPresetNames, "light", [](auto& c) -> auto& { return c.comfort.monitor.preset; }));
    constexpr std::array<std::string_view, kMonitorParts.size()> kPartMeanings{
        "Dark gaps between the rows of the picture, in percent.", "Colour stripes of the screen, in percent.",
        "Bright parts glow into their surroundings, in percent.", "Darker corners and edges, in percent.",
        "The picture bulges like a tube, in percent."};
    for (std::size_t i = 0; i < kMonitorParts.size(); ++i) {
        t.push_back(number_key("monitor", kMonitorParts[i].key, kPartMeanings[i], 0, 100, 50,
                               [m = kMonitorParts[i].member](auto& c) -> auto& { return c.comfort.monitor.own.*m; }));
    }
    t.push_back(build_list_key());
    t.push_back(number_key("remembered", "game_last_slot", "The save slot used last; 0 = none.", 0, 10, 3,
                           [](auto& c) -> auto& { return c.comfort.game.last_slot; }));
    // The options panel of a tactical battle, in the order of kBattleSwitchFields.
    constexpr std::array<std::string_view, kBattleSwitchFields.size()> kSwitchMeanings{
        "Fast animations in tactical battles, as the last battle left them.", "Show where a ship can move.",
        "Ships stop before a missile hits them. This also counts in battles fought with AUTO.",
        "Show the shield sides of the ships.", "Show the grid."};
    for (std::size_t i = 0; i < kBattleSwitchFields.size(); ++i) {
        t.push_back(
            flag_key("remembered", kBattleSwitchFields[i].key, kSwitchMeanings[i],
                     [m = kBattleSwitchFields[i].field](auto& c) -> auto& { return c.comfort.game.battle.*m; }));
    }
    t.push_back(rules_key("last_rules_classic", "Classic", &ComfortSettings::last_rules_classic));
    t.push_back(rules_key("last_rules_remake", "Remake", &ComfortSettings::last_rules_remake));
    t.push_back(flag_key("remembered", "tutorial_offered", "Whether the tutorial was offered at the first start.",
                         [](auto& c) -> auto& { return c.comfort.tutorial_offered; }));
    t.push_back(number_key("remembered", "tutorial_step", "The step the tutorial stands at.", 0,
                           static_cast<int>(kTutorialSteps) - 1, 2,
                           [](auto& c) -> auto& { return c.comfort.tutorial_step; }));
}

// Every key, grouped by section in the order of kSections.
const std::vector<Key>& table() {
    static const std::vector<Key> keys = [] {
        std::vector<Key> t;
        add_program_keys(t);
        add_window_keys(t);
        add_sound_and_log_keys(t);
        add_remake_keys(t);
        add_other_keys(t);
        return t;
    }();
    return keys;
}

// The key of this name, or null.
const Key* find_key(std::string_view name) {
    const auto at = std::ranges::find(table(), name, &Key::name);
    return at == table().end() ? nullptr : &*at;
}

// --- lines of a file ------------------------------------------------------------------------------------------------

// One line of an existing file and what it is.
struct Line {
    std::string text{};          // without the line end
    const Key* key = nullptr;    // a line `known key = value`
    const Key* shown = nullptr;  // `#key = value`: an optional key switched off
    std::string_view section{};  // of a line `[name]`, if it is one of ours
};

// `key = value`; nullopt without '='.
std::optional<std::pair<std::string, std::string_view>> split(std::string_view text) {
    const auto eq = text.find('=');
    if (eq == std::string_view::npos) {
        return std::nullopt;
    }
    return std::pair{lower(trim(text.substr(0, eq))), trim(text.substr(eq + 1))};
}

// Recognises a section head, a key line and a switched-off optional key.
Line classify(std::string text) {
    Line line{.text = std::move(text)};
    std::string_view body = trim(line.text);
    if (body.starts_with('[') && body.ends_with(']')) {
        const std::string name = lower(trim(body.substr(1, body.size() - 2)));
        const auto section = std::ranges::find(kSections, name, &Section::name);
        line.section = section == kSections.end() ? std::string_view{} : section->name;
        return line;
    }
    const bool comment = body.starts_with('#') || body.starts_with(';');
    if (comment) {
        body.remove_prefix(1);
    }
    if (const auto parts = split(body)) {
        const Key* key = find_key(parts->first);
        if (comment) {
            line.shown = key != nullptr && key->optional ? key : nullptr;
        } else {
            line.key = key;
        }
    }
    return line;
}

// Breaks `text` at blanks into comment lines of at most 110 characters.
void add_comment(std::vector<std::string>& out, std::string_view text) {
    constexpr std::size_t kWidth = 108;
    while (!text.empty()) {
        std::size_t end = text.size();
        if (end > kWidth) {
            end = text.rfind(' ', kWidth);
            end = end == std::string_view::npos ? text.size() : end;
        }
        out.push_back("# " + std::string{text.substr(0, end)});
        text = trim(text.substr(end));
    }
}

// "name = value".
std::string assignment(const Key& key, std::string_view value) {
    return value.empty() ? key.name + " =" : std::format("{} = {}", key.name, value);
}

// The comment of a key and its line or lines.
std::vector<std::string> key_block(const Key& key, const Lines& values) {
    std::vector<std::string> out;
    const Lines standard = key.write(PlayerConfig{});
    if (key.section == "keys") {
        add_comment(out, key.meaning);  // values and example stand above the section
    } else {
        add_comment(out, key.meaning);
        std::string facts = std::format("Values: {}.", key.values);
        if (!key.optional) {
            facts += std::format(" Default: {}.", standard.front().empty() ? "empty" : standard.front());
            facts += std::format(" Example: {}", assignment(key, key.example));
        }
        add_comment(out, facts);
    }
    if (values.empty()) {
        out.push_back("#" + assignment(key, key.example));
    }
    for (const std::string& value : values) {
        out.push_back(assignment(key, value));
    }
    return out;
}

// The head of a section, and a file split into lines with its line end and byte order mark.
void add_section_head(std::vector<std::string>& out, const Section& section) {
    out.emplace_back();
    out.push_back(std::format("[{}]", section.name));
    add_comment(out, section.about);
}

struct TextLines {
    std::vector<Line> lines;
    std::string end = "\n";  // the line end of the file
    bool byte_order_mark = false;
    bool last_ended = true;  // the last line had a line end
};

constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";  // written by some Windows editors

TextLines split_lines(std::string_view text) {
    TextLines out;
    if (text.starts_with(kByteOrderMark)) {
        out.byte_order_mark = true;
        text.remove_prefix(kByteOrderMark.size());
    }
    const auto first = text.find('\n');
    out.end = first != std::string_view::npos && first > 0 && text[first - 1] == '\r' ? "\r\n" : "\n";
    out.last_ended = text.empty() || text.ends_with('\n');
    while (!text.empty()) {
        const auto nl = text.find('\n');
        std::string_view line = text.substr(0, nl);
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        if (out.end == "\r\n" && line.ends_with('\r')) {
            line.remove_suffix(1);
        }
        out.lines.push_back(classify(std::string{line}));
    }
    return out;
}

// Replaces the value in a line and keeps what stands before it (indent, spelling and blanks round '=').
void set_value(Line& line, std::string_view value) {
    const std::size_t eq = line.text.find('=');
    const std::size_t from = line.text.find_first_not_of(" \t\r", eq + 1);
    std::string head = line.text.substr(0, std::min(from, line.text.size()));
    if (from == std::string::npos) {  // there was no value
        head = line.text.substr(0, eq + 1) + " ";
    }
    line.text = head + std::string{value};
    line.text.erase(line.text.find_last_not_of(" \t") + 1);  // an empty value leaves no blank behind
}

// Where the lines of a missing key go: after the key before it in the same section, else below the section's head.
// npos: the file does not have the section.
std::size_t place_for(const std::vector<Line>& lines, const Key& key) {
    const auto& keys = table();
    for (const Key* before = &key; before != keys.data() && (before - 1)->section == key.section;) {
        --before;
        for (std::size_t i = lines.size(); i-- > 0;) {
            if (lines[i].key == before || lines[i].shown == before) {
                return i + 1;
            }
        }
    }
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].section == key.section) {
            ++i;
            while (i < lines.size() && lines[i].shown == nullptr && trim(lines[i].text).starts_with('#')) {
                ++i;  // the text about the section
            }
            return i;
        }
    }
    return std::string::npos;
}

// Inserts classified lines at a position.
void insert_lines(std::vector<Line>& lines, std::size_t at, const std::vector<std::string>& texts) {
    std::vector<Line> fresh;
    for (const std::string& text : texts) {
        fresh.push_back(classify(text));
    }
    lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(at), std::make_move_iterator(fresh.begin()),
                 std::make_move_iterator(fresh.end()));
}

// Gives a key that stands in the file its new values (an empty list takes its lines away).
void change_key(std::vector<Line>& lines, const Key& key, const Lines& values) {
    std::size_t at = lines.size();
    for (std::size_t i = lines.size(); i-- > 0;) {
        if (lines[i].key == &key) {
            at = i;
            break;  // the last line of a key is the one that counts
        }
    }
    if (!key.several && !values.empty()) {
        set_value(lines[at], values.front());
        return;
    }
    // Several lines, or none: the new ones take the place of the first old one.
    const auto first = std::ranges::find(lines, &key, &Line::key);
    const auto place = static_cast<std::size_t>(first - lines.begin());
    std::erase_if(lines, [&key](const Line& line) { return line.key == &key; });
    std::vector<std::string> texts;
    for (const std::string& value : values) {
        texts.push_back(assignment(key, value));
    }
    if (values.empty() && std::ranges::find(lines, &key, &Line::shown) == lines.end()) {
        texts.push_back("#" + assignment(key, key.example));
    }
    insert_lines(lines, place, texts);
}

// Writes a key the file does not have yet, in its section.
void add_key(std::vector<Line>& lines, const Key& key, const Lines& values) {
    // An optional key shown as `#key = ...`: its line goes right below.
    if (const auto shown = std::ranges::find(lines, &key, &Line::shown); shown != lines.end()) {
        if (!values.empty()) {
            std::vector<std::string> texts;
            for (const std::string& value : values) {
                texts.push_back(assignment(key, value));
            }
            insert_lines(lines, static_cast<std::size_t>(shown - lines.begin()) + 1, texts);
        }
        return;
    }
    std::size_t at = place_for(lines, key);
    std::vector<std::string> texts;
    if (at == std::string::npos) {
        at = lines.size();
        add_section_head(texts, *std::ranges::find(kSections, key.section, &Section::name));
    }
    texts.emplace_back();
    const std::vector<std::string> block = key_block(key, values);
    texts.insert(texts.end(), block.begin(), block.end());
    insert_lines(lines, at, texts);
}

}  // namespace

bool parse_window_size(std::string_view text, int& width, int& height) {
    constexpr int kMax = 16384;
    const auto x = text.find_first_of("xX");
    if (x == std::string_view::npos) {
        return false;
    }
    const auto w = whole_number(text.substr(0, x));
    const auto h = whole_number(text.substr(x + 1));
    if (!w || !h || *w < 1 || *h < 1 || *w > kMax || *h > kMax) {
        return false;
    }
    width = *w;
    height = *h;
    return true;
}

ConfigParse parse_config(std::string_view text) {
    ConfigParse result;
    int line_no = 0;
    for (const Line& line : split_lines(text).lines) {
        ++line_no;
        const std::string_view body = trim(line.text);
        if (body.empty() || body.starts_with('#') || body.starts_with(';') ||
            (body.starts_with('[') && body.ends_with(']'))) {
            continue;
        }
        const auto parts = split(body);
        if (!parts) {
            result.warnings.push_back(std::format("line {}: '{}' is not 'key = value'", line_no, body));
        } else if (line.key == nullptr) {
            result.warnings.push_back(std::format("line {}: unknown setting '{}' ignored", line_no, parts->first));
        } else if (!line.key->read(result.config, parts->second)) {
            result.warnings.push_back(std::format("line {}: {} = '{}' is not valid ({}); the default is kept", line_no,
                                                  parts->first, parts->second, line.key->values));
        }
    }
    apply_colour_sight(result.config.comfort.access);
    OPENMOO2_LOG_TRACE("core", "configuration read: {} lines, {} warnings", line_no, result.warnings.size());
    return result;
}

std::string format_config(const PlayerConfig& config) {
    std::vector<std::string> lines;
    add_comment(lines, "OpenMOO2: all settings that last. Change them here or in the game (F10 in the Remake).");
    add_comment(lines,
                "A line is `name = value`; lines with # are comments. What the command line (openmoo2 --help) or an "
                "environment variable says wins over this file; what is missing here has its default.");
    add_comment(lines, "Wrong lines are named in the log and ignored. The program keeps your comments when it saves.");
    for (const Section& section : kSections) {
        add_section_head(lines, section);
        for (const Key& key : table()) {
            if (key.section == section.name && !key.old) {
                lines.emplace_back();
                const std::vector<std::string> block = key_block(key, key.write(config));
                lines.insert(lines.end(), block.begin(), block.end());
            }
        }
    }
    std::string out;
    for (const std::string& line : lines) {
        out += line;
        out += '\n';
    }
    return out;
}

std::string update_config(std::string_view text, const PlayerConfig& config) {
    // Only keys that are missing or whose value differs from what the file says now are touched.
    const PlayerConfig before = parse_config(text).config;
    TextLines file = split_lines(text);
    for (const Key& key : table()) {
        if (key.old) {
            continue;
        }
        const Lines wanted = key.write(config);
        const bool present = std::ranges::find(file.lines, &key, &Line::key) != file.lines.end();
        if (!present) {
            OPENMOO2_LOG_TRACE("core", "configuration: key {} added", key.name);
            add_key(file.lines, key, wanted);
        } else if (key.write(before) != wanted) {
            OPENMOO2_LOG_DEBUG("core", "configuration: key {} changed", key.name);
            change_key(file.lines, key, wanted);
        }
    }
    std::string out{file.byte_order_mark ? kByteOrderMark : std::string_view{}};
    for (std::size_t i = 0; i < file.lines.size(); ++i) {
        out += file.lines[i].text;
        if (i + 1 < file.lines.size() || file.last_ended) {
            out += file.end;
        }
    }
    return out;
}

std::vector<std::string> changed_settings(const PlayerConfig& config) {
    const PlayerConfig standard;
    std::vector<std::string> out;
    for (const Key& key : table()) {
        const Lines values = key.write(config);
        if (values == key.write(standard)) {
            continue;
        }
        if (key.own_text) {
            out.push_back(std::format("{}: {} lines", key.name, values.size()));
            continue;
        }
        for (const std::string& value : values) {
            out.push_back(assignment(key, value));
        }
    }
    return out;
}

std::vector<ConfigKeyInfo> config_keys() {
    std::vector<ConfigKeyInfo> out;
    for (const Key& key : table()) {
        if (key.old) {
            continue;
        }
        const Lines standard = key.write(PlayerConfig{});
        out.push_back({.section = std::string{key.section},
                       .key = key.name,
                       .meaning = key.meaning,
                       .values = key.values,
                       .standard = standard.empty() ? std::string{} : standard.front(),
                       .example = key.example});
    }
    return out;
}

// --- the comfort settings alone -------------------------------------------------------------------------------------

ComfortParse parse_comfort_settings(std::string_view text) {
    ConfigParse all = parse_config(text);
    return {.settings = std::move(all.config.comfort), .warnings = std::move(all.warnings)};
}

std::string format_comfort_settings(const ComfortSettings& settings) {
    return format_config({.comfort = settings});
}

}  // namespace openmoo2
