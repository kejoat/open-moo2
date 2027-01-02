// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The table of all configuration keys and reading openmoo2.ini with it (#318). Where a key stands in the file is in
// setting_places.hpp, which line is the player's in config_lines.cpp, and the text is written in config_write.cpp.
#include "openmoo2/core/config_file.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <format>
#include <functional>
#include <optional>
#include <utility>

#include "config_table.hpp"
#include "openmoo2/core/key_texts.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/setting_places.hpp"
#include "openmoo2/core/utf8.hpp"

namespace openmoo2 {
namespace config_detail {
namespace {

// The first six are the pages of the options, in their order (docs/design/menus.md).
constexpr std::array<Section, 9> kSections{{
    {"graphics", "The window, the picture and the films."},
    {"sound", "Volumes in percent, 0 = silent; auto = 100 in the Remake, 50 in Classic as in the original."},
    {"gameplay", "Rules, battles, saving, the end of the turn and helpers."},
    {"controls", "Mouse and keys."},
    {"interface", "Language, help, and what the map, the lists, the messages and the battles show. No rule changes."},
    {"accessibility", "Easier to see."},
    {"program", "The program itself: which game it starts and where its files are."},
    {"log",
     "What the program writes down for bug reports (https://github.com/kejoat/open-moo2/blob/main/docs/logging.md). "
     "The small log with starts, exits and errors "
     "is always kept, in the folder logs beside this file."},
    {"remembered", "Written by the program: what it remembers from the last time."},
}};

// What a small heading explains for all its keys.
struct HeadingNote {
    std::string_view heading;
    std::string_view note;
};
constexpr std::array<HeadingNote, 5> kHeadingNotes{{
    {"Window",
     "auto = as you left the window; the program remembers that in its own small file window.ini. Another value here "
     "counts at every start; if you then choose something else in the settings (F10), it is written here."},
    {"Old monitor",
     "The look of an old monitor, in both modes. Only the finished picture changes; needs a graphics card."},
    {"Rules",
     "The rules and bug fixes are chosen in the Rules window before a new game. A game keeps its rules in its save; "
     "the lines here only fill in the window for the next new game."},
    {"Battle",
     "The tiles of a battle's panel need a wide window. Where they have no room, the innermost tile becomes a tab "
     "first; then the weapons lose their numbers. battle_panel_own is your ship's side, battle_panel_target the "
     "other."},
    {"Own keys",
     "Your own keys, only in the Remake: one or two keys with a comma between them, or none. A key is a letter, "
     "a digit, one of + - , . /, F1 to F9, Tab or Space, also with Shift+ before it. The lines show the "
     "program's own keys; remove the # to change one."},
}};

// The top of the file: how it works, for somebody who has never seen such a file. Line by line as it stands there.
constexpr auto kFileHead = std::to_array<std::string_view>({
    "OpenMOO2: the settings of the game. You can change them in the game (F10 in the Remake) or here.",
    "",
    "HOW THIS FILE WORKS",
    "  #music_volume = auto  One # in front: you have not changed this setting. The default counts, and when a",
    "                        newer version has a better default, you get it by itself.",
    "  music_volume = 40     No # in front: this is your own choice. It stays, also in newer versions.",
    "",
    "To change a setting: take the # away, write your value behind the = and save the file. It counts from the",
    "next start of the game. Above each setting you find what it does, the values it can have and its default.",
    "To go back to the default: delete your line. The game writes the line with the # again.",
    "",
    "Lines with ## are explanations. The game writes them anew, so do not write into them.",
    "Your own notes stay with their setting. Give each a line of its own that begins with ; or one #, never",
    "write it behind a value. Like this:",
    "  ; quieter at night",
    "",
    "When a new version has to write this file in a new form, it first keeps the old one beside it as",
    "openmoo2-old.ini, the next time as openmoo2-old-2.ini and so on. It never writes over such a copy.",
    "A line the game does not understand does nothing; the game names it in its log. What you write behind",
    "openmoo2 on the command line (see openmoo2 --help) counts more than this file.",
});
constexpr std::string_view kOnlyRemake = "Only in the Remake.";
constexpr std::array<std::string_view, 3> kRuleListHead{
    "The ids: fix. = a mistake of the original is repaired, opt. = the rules change (only in the Remake). Recommended "
    "in the Remake: every fix. but those with a -, and the opt. with a *. Recommended in Classic: the fix. with a *.",
    "Of the opt.galaxy. ids some exclude each other (more or fewer planets); the window of the galaxy settings shows "
    "which.",
    "The list is that of the version that wrote it; openmoo2 --print-config prints the newest.",
};

// The switches that come from shared tables have their place (setting_places.hpp), or this does not compile.
static_assert(all_have_a_place(kComfortFlags));
static_assert(all_have_a_place(kMoreOverlayFlags));
static_assert(all_have_a_place(kAccessFlags));
static_assert(all_have_a_place(kGameOptionFields));
static_assert(all_have_a_place(kBattleSwitchFields));
static_assert(all_have_a_place(kMonitorParts));

}  // namespace

std::span<const Section> sections() noexcept {
    return kSections;
}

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

namespace {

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
Key flag_key(std::string_view name, std::string_view meaning, Field field) {
    const PlayerConfig fresh;
    const bool standard = field(fresh);
    return {.name = std::string{name},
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
Key number_key(std::string_view name, std::string_view meaning, int lo, int hi, int example, Field field) {
    return {.name = std::string{name},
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

// The same, but a number above the largest one counts as that: earlier versions allowed more.
template <class Field>
Key capped_key(std::string_view name, std::string_view meaning, int lo, int hi, int example, Field field) {
    Key out = number_key(name, meaning, lo, hi, example, field);
    out.values += std::format("; more counts as {}", hi);
    out.read = [field, hi, number = std::move(out.read)](PlayerConfig& c, std::string_view text) {
        if (const auto n = whole_number(text); n && *n > hi) {
            field(c) = hi;
            return true;
        }
        return number(c, text);
    };
    return out;
}

// battle_fast knows a third word beside true and false (#2427).
void add_half_pace(Key& entry) {
    static constexpr std::string_view kHalf = "half";  // static: the lambdas use it without a capture
    entry.values = "true, half or false";
    entry.read = [flag = std::move(entry.read)](PlayerConfig& c, std::string_view text) {
        const bool half = lower(text) == kHalf;
        if (!flag(c, half ? std::string_view{"false"} : text)) {
            return false;
        }
        c.comfort.game.battle.half_fast = half;
        return true;
    };
    entry.write = [flag = std::move(entry.write)](const PlayerConfig& c) {
        return c.comfort.game.battle.half_fast ? Lines{std::string{kHalf}} : flag(c);
    };
}

// A volume: a number like the others, or auto as long as the player has set none.
template <class Field>
Key volume_key(std::string_view name, std::string_view meaning, int example, Field field) {
    Key out = number_key(name, meaning, kVolumeMin, kVolumeMax, example, field);
    out.values = std::format("auto, or {}", out.values);
    out.read = [field, number = std::move(out.read)](PlayerConfig& c, std::string_view text) {
        if (lower(text) == "auto") {
            field(c) = kVolumeAuto;
            return true;
        }
        return number(c, text);
    };
    out.write = [field](const PlayerConfig& c) {
        return Lines{field(c) == kVolumeAuto ? std::string{"auto"} : std::to_string(field(c))};
    };
    return out;
}

// `words` in the order of the enumeration's values.
template <std::size_t N, class Field>
Key choice_key(std::string_view name, std::string_view meaning, const std::array<std::string_view, N>& words,
               std::string_view example, Field field) {
    std::string values;
    for (std::size_t i = 0; i < N; ++i) {
        values += i == 0 ? "" : i + 1 == N ? " or " : ", ";
        values += words[i];
    }
    return {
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
Key folder_key(std::string_view name, std::string_view meaning, Field field) {
    return {.name = std::string{name},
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

// What "Continue" is not to offer again (app/kept_games.hpp). Its form is the app's; here only its letters count.
Key declined_states_key() {
    return {.name = "game_declined_states",
            .meaning =
                "The later states of your games that you did not want to continue with; Continue does not offer "
                "them again.",
            .values = "written by the program, or empty",
            .example = "0123456789abcdef:133795812000000000",
            .read =
                [](PlayerConfig& c, std::string_view text) {
                    if (text.size() > kMostDeclinedText ||
                        text.find_first_not_of("0123456789abcdef:- ") != std::string_view::npos) {
                        return false;
                    }
                    c.comfort.game.declined_states = std::string{text};
                    return true;
                },
            .write = [](const PlayerConfig& c) { return Lines{c.comfort.game.declined_states}; }};
}

// The scripts the player has said yes to (app/campaign_script.hpp): letters of SHA-256.
Key allowed_scripts_key() {
    return {
        .name = "campaign_scripts_allowed",
        .meaning =
            "The scripts of campaigns and mods that you have allowed to run, each by a check number: for a campaign "
            "that of the script, for a mod that of mod.json, its texts and its script together. Every other one asks "
            "first.",
        .values = "written by the program, or empty",
        .example = "0123456789abcdef0123456789abcdef",
        .read =
            [](PlayerConfig& c, std::string_view text) {
                constexpr std::size_t kMost = 2000;
                if (text.size() > kMost || text.find_first_not_of("0123456789abcdef ") != std::string_view::npos) {
                    return false;
                }
                c.comfort.game.allowed_scripts = std::string{text};
                return true;
            },
        .write = [](const PlayerConfig& c) { return Lines{c.comfort.game.allowed_scripts}; }};
}

// The panels of mods that are switched on (app/mod_panels.hpp): the id of the mod and the screen.
Key mod_panels_key() {
    return {.name = "mod_panels_on",
            .meaning =
                "The panels of mods that you have switched on, each as the name of the mod and the screen it stands "
                "beside (map, colony, colonies or fleets).",
            .values = "written by the program, or empty",
            .example = "my.mod:map my.mod:colony",
            .read =
                [](PlayerConfig& c, std::string_view text) {
                    constexpr std::size_t kMost = 10'000;  // 100 names of 80 letters with their screens
                    constexpr std::string_view kSigns = "abcdefghijklmnopqrstuvwxyz0123456789._-: ";
                    if (text.size() > kMost || text.find_first_not_of(kSigns) != std::string_view::npos) {
                        return false;
                    }
                    c.comfort.game.mod_panels = std::string{text};
                    return true;
                },
            .write = [](const PlayerConfig& c) { return Lines{c.comfort.game.mod_panels}; }};
}

// The mods that may give orders for the player (app/mod_orders.hpp): the check number of the mod and the moment.
Key mod_orders_key() {
    return {.name = "mod_orders_on",
            .meaning =
                "The mods that may give orders for you, each by the check number of its texts and its script, with "
                "the moment: press (when you press one of its buttons) or my_turn (by itself at the start of your "
                "turn). You switch them on in the game, in the list of its mods.",
            .values = "written by the program, or empty",
            .example = "0123456789abcdef:press 0123456789abcdef:my_turn",
            .read =
                [](PlayerConfig& c, std::string_view text) {
                    constexpr std::string_view kSigns = "abcdefghijklmnopqrstuvwxyz0123456789_: ";
                    if (text.size() > kMostModOrders || text.find_first_not_of(kSigns) != std::string_view::npos) {
                        return false;
                    }
                    c.comfort.game.mod_orders = std::string{text};
                    return true;
                },
            .write = [](const PlayerConfig& c) { return Lines{c.comfort.game.mod_orders}; }};
}

// The keys that need their own reading.
Key language_key() {
    return {.name = "language",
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

Key data_language_key() {
    return {
        .name = "data_language",
        .meaning =
            "Language of the game's own texts, where your copy of the game has several; auto = as the "
            "original of your copy starts. It counts from the next start on, also in Classic. "
            "--data-language wins. There is no Polish: the original was never translated.",
        .values = "auto, en, de, fr, es or it",
        .example = "fr",
        .read =
            [](PlayerConfig& c, std::string_view text) {
                const auto chosen = data_language_of(lower(text));
                c.comfort.data_language = chosen.value_or(c.comfort.data_language);
                return chosen.has_value();
            },
        .write =
            [](const PlayerConfig& c) { return Lines{std::string{data_language_word(c.comfort.data_language).code}}; }};
}

// A size in pixels in a file, auto = {0, 0}.
bool read_size(std::string_view text, int& width, int& height) {
    if (lower(text) == "auto") {
        width = height = 0;
        return true;
    }
    return parse_window_size(text, width, height);
}

std::string size_text(int width, int height) {
    return width == 0 ? "auto" : std::format("{}x{}", width, height);
}

// Which monitor and which resolution (#535, #536): until #601 only in window.ini.
Key monitor_key() {
    return {
        .name = "monitor",
        .meaning =
            "The monitor that shows the game; main = the system's main monitor. A name is that of the settings "
            "(F10), its beginning is enough. #2 behind it, or alone, takes the second one from the left. One that is "
            "not there counts as auto.",
        .values = "auto, main, a name, or # and a number",
        .example = "main",
        .read =
            [](PlayerConfig& c, std::string_view text) {
                if (text.empty()) {
                    return false;
                }
                const std::string word = lower(text);
                c.program.monitor = word == "auto" ? "" : word == "main" ? word : std::string{text};
                return true;
            },
        .write = [](const PlayerConfig& c) { return Lines{c.program.monitor.empty() ? "auto" : c.program.monitor}; }};
}

Key resolution_key() {
    return {
        .name = "resolution",
        .meaning =
            "Resolution of the picture in full screen. A smaller one than the monitor's own is enlarged, the desktop "
            "stays as it is. One that does not fit the monitor, or is below 640x480, counts as the monitor's own.",
        .values = "auto or WIDTHxHEIGHT",
        .example = "1920x1080",
        .read =
            [](PlayerConfig& c, std::string_view text) {
                return read_size(text, c.program.resolution_width, c.program.resolution_height);
            },
        .write =
            [](const PlayerConfig& c) {
                return Lines{size_text(c.program.resolution_width, c.program.resolution_height)};
            },
        .remake_only = true};
}

Key window_size_key() {
    return {
        .name = "window_size",
        .meaning =
            "Size of the window in pixels; auto = as you left it, the first time as large as the screen allows. "
            "--window wins.",
        .values = "auto or WIDTHxHEIGHT",
        .example = "1280x960",
        .read = [](PlayerConfig& c,
                   std::string_view text) { return read_size(text, c.program.window_width, c.program.window_height); },
        .write =
            [](const PlayerConfig& c) { return Lines{size_text(c.program.window_width, c.program.window_height)}; }};
}

Key sound_device_key() {
    return {
        .name = "sound_device",
        .meaning =
            "The device that plays the sound, by its full name in the system. Easiest is to choose it in the settings "
            "(F10), which write the name here; auto = the system's default, also as long as the named one is not "
            "there.",
        .values = "auto or a name",
        .example = "Headphones",
        .read =
            [](PlayerConfig& c, std::string_view text) {
                constexpr std::size_t kLongest = 300;
                if (text.empty() || text.size() > kLongest) {
                    return false;
                }
                c.comfort.sound_device = lower(text) == "auto" ? "" : std::string{text};
                return true;
            },
        .write =
            [](const PlayerConfig& c) {
                return Lines{c.comfort.sound_device.empty() ? "auto" : c.comfort.sound_device};
            }};
}

// How large the picture is shown (#454): a whole number, auto = 0.
Key picture_size_key() {
    return {.name = "picture_size",
            .meaning =
                "Size of the galaxy map, the battles and the long lists: window pixels for each dot of the game. "
                "Smaller = you see more of them, with smaller letters; auto = as large as possible, like all other "
                "screens. A number that does not fit the window counts as the nearest one that does. Not with "
                "widescreen = off.",
            .values = std::format("auto, or a whole number 1 to {}", kPictureSizeMax),
            .example = "2",
            .read =
                [](PlayerConfig& c, std::string_view text) {
                    const auto n = lower(text) == "auto" ? std::optional{0} : whole_number(text);
                    if (!n || *n < 0 || *n > kPictureSizeMax || (*n == 0 && lower(text) != "auto")) {
                        return false;
                    }
                    c.comfort.picture_size = *n;
                    return true;
                },
            .write =
                [](const PlayerConfig& c) {
                    const int size = c.comfort.picture_size;
                    return Lines{size == 0 ? std::string{"auto"} : std::to_string(size)};
                }};
}

Key fade_key() {
    return {.name = "fade_speed",
            .meaning = "Speed of the fades between screens in percent of the original's; 0 = no fades.",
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
    return {.name = "log_level",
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
    return {.name = "log_modules",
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

constexpr std::string_view kRecommended = "recommended";

Key rules_key(std::string_view name, std::string_view mode,
              std::optional<std::vector<std::string>> ComfortSettings::* field) {
    return {
        .name = std::string{name},
        .meaning = std::format("The rules of your last new {} game, offered again before the next one: the name of a "
                               "preset, or your own choice: ids of the list above, with a minus before the "
                               "recommended ones you leave out. A short list you write yourself counts as changes to "
                               "the recommended ones; with \"none\" in it only the rules you name are on.",
                               mode),
        .values = mode == "Classic" ? "recommended, all, none, or ids with commas between them"
                                    : "recommended, none, or ids with commas between them",
        .example = "none",
        .read =
            [field](PlayerConfig& c, std::string_view text) {
                c.comfort.*field = rule_ids(text);
                return true;
            },
        // In the Remake "recommended" is what counts without a choice. In Classic it is a choice: until the first one
        // the list of saves for several players is the original's (app/game_menu.cpp).
        .write =
            [field, same = mode != "Classic"](const PlayerConfig& c) {
                const auto& ids = c.comfort.*field;
                const std::string text = ids ? joined(*ids) : std::string{};
                return ids && !(same && text == kRecommended) ? Lines{text} : Lines{};
            },
        .standard = std::string{kRecommended},
        .reset = [field](PlayerConfig& c) { (c.comfort.*field).reset(); },
        .optional = true};
}

// The player's own selections of the Rules window (#1686, #1687).
Key own_rules_key(std::string name, std::string meaning,
                  std::function<std::optional<std::vector<std::string>>&(OwnRuleSets&)> of) {
    return {.name = std::move(name),
            .meaning = std::move(meaning),
            .values = "empty = none, else as last_rules_remake",
            .example = "-fix.ui.panel_place, recommended",
            .read =
                [of](PlayerConfig& c, std::string_view text) {
                    std::vector<std::string> ids = rule_ids(text);
                    auto& set = of(c.comfort.own_rules);
                    set.reset();
                    if (!ids.empty()) {
                        set = std::move(ids);
                    }
                    return true;
                },
            .write =
                [of](const PlayerConfig& c) {
                    OwnRuleSets sets = c.comfort.own_rules;
                    const auto& set = of(sets);
                    return Lines{set ? joined(*set) : std::string{}};
                }};
}

// Short names with commas between them, in their order. False = one is too long or has a sign that none has; of a list
// by hand that is longer than `most` the beginning stays.
bool read_names(std::string_view text, std::size_t most, std::size_t longest, std::string_view signs,
                std::vector<std::string>& into) {
    std::vector<std::string> names;
    while (!text.empty()) {
        const std::size_t comma = std::min(text.find(','), text.size());
        const std::string_view one = trim(text.substr(0, comma));
        text.remove_prefix(std::min(comma + 1, text.size()));
        if (one.size() > longest || one.find_first_not_of(signs) != std::string_view::npos) {
            return false;
        }
        if (!one.empty() && names.size() < most) {
            names.emplace_back(one);
        }
    }
    into = std::move(names);
    return true;
}

// The list of the window Mods; the order counts, so it is not sorted as the rules are.
Key mods_key() {
    return {.name = "mods",
            .meaning =
                "The mods of the window Mods in their order: id and first digits of the file's number, with a minus "
                "in front of those that are switched off. Only in the Remake; they count for the next new game.",
            .values = "empty, or entries like the example with commas between them",
            .example = "example.busy-yards:1a2b3c4d, -example.other:folder",
            .read =
                [](PlayerConfig& c, std::string_view text) {
                    // The window keeps the list at 200 unless more than that are switched on: none of those is refused
                    // (#2157).
                    constexpr std::size_t kMost = 1000, kLongest = 100;
                    return read_names(text, kMost, kLongest, "abcdefghijklmnopqrstuvwxyz0123456789.:-", c.comfort.mods);
                },
            .write = [](const PlayerConfig& c) { return Lines{joined(c.comfort.mods)}; }};
}

// Where the player has decided against a mod in the Rules window (#2942).
Key against_mods_key() {
    return {.name = "rules_against_mods",
            .meaning =
                "Switches of the rules that a mod sets and that you have set otherwise before a new game: the id of "
                "the mod and the switch, with a minus when you have it off. Only in the Remake.",
            .values = "written by the program, or empty",
            .example = "example.no-holes:-opt.galaxy.no_wormholes",
            .read =
                [](PlayerConfig& c, std::string_view text) {
                    constexpr std::size_t kMost = 200,
                                          kLongest = 200;  // sim::kMostAgainst; two names of a mod's length
                    return read_names(text, kMost, kLongest, "abcdefghijklmnopqrstuvwxyz0123456789._:-",
                                      c.comfort.rules_against_mods);
                },
            .write = [](const PlayerConfig& c) { return Lines{joined(c.comfort.rules_against_mods)}; }};
}

Key build_list_key() {
    return {
        .name = "build_list",
        .meaning = std::format("One line per list, at most {}: the new colonies that get it by themselves | what to "
                               "build, in order | its name.",
                               kMaxBuildLists),
        .values = "empty, or none, every, rich or poor | building numbers, trade, housing | a name",
        .example = "every | 1 2 housing | My list",
        .read =
            [](PlayerConfig& c, std::string_view text) {
                if (text.empty()) {
                    return true;  // no list, as without the line
                }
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
        .reset = [](PlayerConfig& c) { c.comfort.build_lists.clear(); },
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
    return {.name = name,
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
            .standard = key_names(action.keys),
            .optional = true,
            .short_comment = true};
}

// What the switches of the original's settings page do, in the order of kGameOptionFields.
constexpr std::array<std::string_view, kGameOptionCount> kGameOptionMeanings{
    "The reports after the end of a turn.",
    "Stop at every turn; false = turns in which nothing happens follow each other.",
    "Show the moves of others; without effect, as in the original.",
    "The box of a star system and the fleet box grow when they open.",
    "A fleet box opens with all its ships chosen.",
    "Animated scenes: landing, audience, council, news.",
    "A click on a star with one of your colonies opens the colony at once.",
    "Lines from stars that send their new ships elsewhere.",
    "Random events as news; false = only a text box.",
    "Trade goods and housing that stand before something else leave a build list when you accept it; false = you are "
    "asked.",
    "Save the game to slot 10 before the end of every 4th turn.",
    "The turn summary opens for serious messages only.",
    "Classic, tactical battles: the ships of both sides act in falling initiative. In the Remake this is a rule of "
    "each "
    "game, chosen with the others before it.",
};

// The table's rows, added by group.
void add_program_keys(std::vector<Key>& t) {
    t.push_back(
        choice_key("mode",
                   "Which game starts: remake = with fixes and comforts, classic = as the original. --modern and "
                   "--classic win.",
                   std::array<std::string_view, 2>{"remake", "classic"}, "classic",
                   [](auto& c) -> auto& { return c.program.mode; }));
    t.push_back(language_key());
    t.push_back(data_language_key());
    t.push_back(
        folder_key("data_dir",
                   "The folder with the imported game data; empty = the program's own folder. --data and "
                   "OPENMOO2_DATA_DIR win. Write the full path: a relative one counts from the folder the program is "
                   "started in.",
                   [](auto& c) -> auto& { return c.program.data_dir; }));
    t.push_back(
        folder_key("save_dir",
                   "The folder of the saved games, never that of the original game; empty = the program's own "
                   "folder. --save-dir wins. Write the full path: a relative one counts from the folder the program "
                   "is started in.",
                   [](auto& c) -> auto& { return c.comfort.save_dir; }));
    t.push_back(
        flag_key("skip_intro", "No videos at the start.", [](auto& c) -> auto& { return c.comfort.skip_intro; }));
}

void add_window_keys(std::vector<Key>& t) {
    t.push_back(monitor_key());
    t.push_back(resolution_key());
    t.push_back(window_size_key());
    t.push_back(choice_key("start_as",
                           "How the game starts: auto = as you left it, on the same monitor; the first time in full "
                           "screen, or in a window if window_size is set. F11 or Alt+Enter switches at any time. "
                           "--fullscreen, --windowed and --window win.",
                           std::array<std::string_view, 3>{"auto", "fullscreen", "window"}, "window",
                           [](auto& c) -> auto& { return c.program.start_as; }));
    // Before start_as every file had the line `fullscreen = false`, written by the program itself. So `false` says
    // nothing about the player's wish and is passed over; `true` was set by hand and still counts.
    t.push_back(flag_key("fullscreen",
                         "Older form of start_as: true still counts, false is passed over. You can delete this line.",
                         [](auto& c) -> auto& { return c.program.old_fullscreen; }));
    t.back().old = true;
    t.push_back(flag_key("vsync", "Wait for the screen, so the picture does not tear. --vsync and --no-vsync win.",
                         [](auto& c) -> auto& { return c.program.vsync; }));
    t.push_back(choice_key("pointer",
                           "The mouse pointer: that of the original game or of the system; auto = original in Classic, "
                           "system in the Remake. Only in the Remake: own_race = that of the race you play (the "
                           "original's until a game has started), race_1 to race_13 = always that of one race, in the "
                           "order of the race selection, own_files = your own pictures from the folder "
                           "pictures/pointers beside the saves. --pointer wins.",
                           kPointerWords, "own_race", [](auto& c) -> auto& { return c.program.pointer; }));
    t.push_back(
        capped_key("pointer_scale",
                   "Size of the mouse pointer in percent, for every kind of pointer. Each clicks at the same point as "
                   "before.",
                   kPointerSizeMin, kPointerSizeMax, 150, [](auto& c) -> auto& { return c.comfort.pointer_size; }));
    t.push_back(capped_key(
        "pointer_size",
        "Of an older version, when the pointers were smaller; it counts only while pointer_scale is missing. "
        "You can delete this line.",
        kPointerSizeMin, kPointerSizeMax, 150, [](auto& c) -> auto& { return c.program.old_pointer_size; }));
    t.back().old = true;
    t.push_back(
        choice_key("pointer_moves",
                   "The pointers of the races move a little: on a click, over a ship and while you wait. No click "
                   "waits for it. auto = as the other animations: they stand still while the animations are off, the "
                   "pictures are calm or the game is epilepsy friendly. always = also then.",
                   std::array<std::string_view, 3>{"auto", "always", "never"}, "always",
                   [](auto& c) -> auto& { return c.comfort.pointer_moves; }));
    // Until #2936 it was true or false, and true did not count while the pictures were calm.
    t.back().read = [now = t.back().read](PlayerConfig& c, std::string_view text) {
        const std::optional<bool> old = truth(text);  // also yes, no, on, off, 1 and 0, as every switch
        return now(c, old ? (*old ? "auto" : "never") : text);
    };
    t.push_back(
        choice_key("widescreen",
                   "Use the whole window (wider and higher map, longer lists): crisp = whole pixel sizes and more "
                   "rows where that is possible, fill = always the original's 480 rows, larger and a little softer, "
                   "off = 640x480 with bars. 16:9, 21:9 and 32:9 = as fill, but always in that shape, with bars where "
                   "the monitor has another one.",
                   std::array<std::string_view, kWidescreenCount>{"off", "crisp", "fill", "16:9", "21:9", "32:9"},
                   "crisp", [](auto& c) -> auto& { return c.comfort.widescreen; }));
    t.push_back(picture_size_key());
    t.push_back(
        flag_key("video_letterbox",
                 "Videos as large as the window allows, with their own proportions; false = the size of the original. "
                 "--video-letterbox switches it on for one run.",
                 [](auto& c) -> auto& { return c.comfort.video_letterbox; }));
    t.push_back(fade_key());
    t.push_back(number_key("animation_speed", "Speed of blinking and animations in percent of the original's.",
                           kAnimationSpeedMin, kAnimationSpeedMax, 150,
                           [](auto& c) -> auto& { return c.comfort.animation_speed; }));
}

void add_sound_and_log_keys(std::vector<Key>& t) {
    t.push_back(number_key("master_volume", "Everything together; each volume below counts within it.", kVolumeMin,
                           kVolumeMax, 60, [](auto& c) -> auto& { return c.comfort.master_volume; }));
    t.push_back(volume_key("music_volume", "Music.", 40, [](auto& c) -> auto& { return c.comfort.music_volume; }));
    t.push_back(volume_key("effects_volume", "Sound effects; in Classic also clicks and videos.", 80,
                           [](auto& c) -> auto& { return c.comfort.effects_volume; }));
    t.push_back(volume_key("clicks_volume", "Clicks on buttons, lists and the map; auto = as loud as the effects.", 30,
                           [](auto& c) -> auto& { return c.comfort.clicks_volume; }));
    t.push_back(volume_key("films_volume", "The sound of the videos; auto = as loud as the effects.", 70,
                           [](auto& c) -> auto& { return c.comfort.films_volume; }));
    t.push_back(flag_key("background_mute", "Silent while you work in another window or the game is minimised.",
                         [](auto& c) -> auto& { return c.comfort.background_mute; }));
    t.push_back(choice_key("music_choice",
                           "The music of the everyday screens: original = its three pieces, all = every piece of the "
                           "game in a mixed order. Battles, talks and other scenes keep their own.",
                           std::array<std::string_view, 2>{"original", "all"}, "all",
                           [](auto& c) -> auto& { return c.comfort.music_choice; }));
    t.push_back(
        flag_key("music_crossfade",
                 "When the music changes, the new piece comes up while the old one goes down; false = one after "
                 "the other, as in the original.",
                 [](auto& c) -> auto& { return c.comfort.music_crossfade; }));
    t.push_back(flag_key("music_ducking",
                         "The music gets quieter for a moment when something blows up, a ship is boarded or a new turn "
                         "is called.",
                         [](auto& c) -> auto& { return c.comfort.music_ducking; }));
    t.push_back(sound_device_key());
    t.push_back(
        choice_key("speakers",
                   "What you listen with; the sounds of sound_places come from there. auto = as many speakers as the "
                   "device has. headphones = around your head, the right choice for headphones. The spatial sound of "
                   "Windows (Windows Sonic, Dolby Atmos) may stay on for other games; if a battle sounds hollow or "
                   "far away, switch it off for this one. Switch surround effects of the sound card's own software "
                   "off. 5.1 and 7.1 = around you, blasts also from the speaker for deep sounds; a device with fewer "
                   "speakers plays what it has. While the spatial sound is on, Windows reports only two channels: "
                   "then there is no 5.1 or 7.1.",
                   std::array<std::string_view, 5>{"auto", "stereo", "headphones", "5.1", "7.1"}, "headphones",
                   [](auto& c) -> auto& { return c.comfort.speakers; }));
    t.push_back(flag_key("music_rear",
                         "With 5.1 or 7.1 speakers the music also comes softly from behind. In front it stays as it "
                         "is; films and clicks stay in front.",
                         [](auto& c) -> auto& { return c.comfort.music_rear; }));
    t.push_back(flag_key("sound_places",
                         "In battles by hand and on the ground a sound comes from where it happens: left, right, and "
                         "quieter outside the picture; false = from the middle, as in the original.",
                         [](auto& c) -> auto& { return c.comfort.sound_places; }));
    t.push_back(choice_key("room_sound",
                           "The echo of the room you are in: short on the bridge (map, battles), long in the hall of "
                           "the council and in talks, faint on a planet. Music and films have none.",
                           std::array<std::string_view, 3>{"off", "subtle", "full"}, "subtle",
                           [](auto& c) -> auto& { return c.comfort.room_sound; }));
    t.push_back(flag_key("clean_sound",
                         "Music and effects smoother and with less hiss: the old 8 bit sounds are worked out anew with "
                         "48,000 samples a second. false = as recorded.",
                         [](auto& c) -> auto& { return c.comfort.clean_sound; }));
    t.push_back(number_key("voice_volume", "Voices (kept for later: the game has none outside its videos).", kVolumeMin,
                           kVolumeMax, 80, [](auto& c) -> auto& { return c.comfort.voice_volume; }));

    t.push_back(flag_key("log_detailed",
                         "Also write the detailed log, logs/openmoo2-detail.log: every step with its values. Switch it "
                         "on before you repeat a bug. --log-file FILE does the same.",
                         [](auto& c) -> auto& { return c.program.log.detailed; }));
    t.push_back(log_level_key());
    t.push_back(log_modules_key());
    t.push_back(number_key("log_size", "Size of one file of the detailed log in MB; then a new one begins.", 1, 100, 20,
                           [](auto& c) -> auto& { return c.program.log.size_mb; }));
    t.push_back(number_key("log_files", "How many files of the detailed log are kept; the oldest is deleted.", 1, 20, 3,
                           [](auto& c) -> auto& { return c.program.log.files; }));
    t.push_back(number_key("log_small_size", "The same for the small log: size of one file in MB.", 1, 100, 2,
                           [](auto& c) -> auto& { return c.program.log.small_size_mb; }));
    t.push_back(number_key("log_small_files", "The same for the small log: number of files.", 1, 20, 5,
                           [](auto& c) -> auto& { return c.program.log.small_files; }));
}

// One side of a battle's panel as a line.
template <class Side>
Key tiles_key(std::string_view name, std::string_view meaning, std::string_view example, Side side) {
    const PlayerConfig fresh;
    return {.name = std::string{name},
            .meaning = std::string{meaning} +
                       " From left to right. A word alone = a tile of its own, with \"tab\" = a tab of the next tile "
                       "towards the edge, with \"hidden\" or left out = not shown.",
            .values = tiles_text(side(fresh)) + "; in any order, with commas between them",
            .example = std::string{example},
            .read =
                [side](PlayerConfig& c, std::string_view text) {
                    const bool good = read_tiles(text, side(c));
                    mend_tiles(c.comfort.comforts.battle_panel);
                    return good;
                },
            .write = [side](const PlayerConfig& c) { return Lines{tiles_text(side(c))}; }};
}

void add_battle_panel_keys(std::vector<Key>& t) {
    t.push_back(tiles_key("battle_panel_own", "Your ship's side of a battle's panel.",
                          "ship, weapons, specials tab, systems, crew hidden",
                          [](auto& c) -> auto& { return c.comfort.comforts.battle_panel.own; }));
    t.push_back(tiles_key("battle_panel_target", "The side of the ship under the pointer.",
                          "weapons, systems, crew tab, ship",
                          [](auto& c) -> auto& { return c.comfort.comforts.battle_panel.target; }));
    struct Old {
        std::string_view key;
        bool OldBattleWindows::* on;
    };
    constexpr std::array<Old, 6> kOld{{{"battle_specials", &OldBattleWindows::specials},
                                       {"battle_crew", &OldBattleWindows::crew},
                                       {"battle_ships_to_move", &OldBattleWindows::ships_to_move},
                                       {"battle_target_systems", &OldBattleWindows::target_systems},
                                       {"battle_target_weapons", &OldBattleWindows::target_weapons},
                                       {"battle_target_crew", &OldBattleWindows::target_crew}}};
    constexpr std::string_view kGone =
        "Of an older version; it counts only while battle_panel_own and battle_panel_target are missing. You can "
        "delete this line.";
    for (const Old& o : kOld) {
        t.push_back(flag_key(o.key, kGone, [m = o.on](auto& c) -> auto& { return c.program.old_battle.*m; }));
        t.back().old = true;
    }
    // Which window got room first (#891): the tiles have an order of their own.
    t.push_back({.name = "battle_window_order",
                 .meaning = "Of an older version; it does nothing any more. You can delete this line.",
                 .values = "anything",
                 .example = "crew",
                 .read = [](PlayerConfig&, std::string_view) { return true; },
                 .write =
                     [](const PlayerConfig&) {
                         return Lines{
                             "numbers, specials, crew, ships_to_move, target_systems, target_weapons, target_crew"};
                     }});
    t.back().old = true;
}

}  // namespace

int pointer_size_today(int before) noexcept {
    constexpr int kUsual = 100, kStep = 25;
    return before <= kUsual ? before : std::max(kUsual, before * 2 / 3 / kStep * kStep);
}

// A file from before the tiles: a window that was switched off is hidden, and all of them off was the panel of the
// original.
void take_over_windows(PlayerConfig& c, const OldBattleWindows& old) {
    const OldBattleWindows& all = c.program.old_battle;
    ComfortFeatures& on = c.comfort.comforts;
    const bool target = all.target_systems || all.target_weapons || all.target_crew;
    if (!on.battle_numbers && !all.specials && !all.crew && !all.ships_to_move && !target) {
        on.battle_tiles = false;
        return;
    }
    const auto hide = [](auto& side, BattleContent what, bool shown) {
        if (!shown) {
            std::ranges::find(side, what, &BattleTile::what)->as = TileState::hidden;
        }
    };
    hide(on.battle_panel.own, BattleContent::specials, old.specials);
    hide(on.battle_panel.own, BattleContent::crew, old.crew);
    hide(on.battle_panel.own, BattleContent::initiative, old.ships_to_move);
    hide(on.battle_panel.target, BattleContent::systems, old.target_systems);
    hide(on.battle_panel.target, BattleContent::weapons, old.target_weapons);
    hide(on.battle_panel.target, BattleContent::crew, old.target_crew);
}

namespace {

// The explanation of a switch as a comment: the keys in it are the program's own, since a comment stays as it was
// written, and the lines that give the player's own ones are named.
std::string file_words(const ComfortFlag& flag) {
    const std::string_view text = flag.help_english;
    std::string out = with_keys(text, KeyBindings{}, Language::english);
    const auto actions = actions_in(text);
    for (std::size_t i = 0; i < actions.size(); ++i) {
        out += (i == 0 ? " Your own keys: key_" : ", key_") + std::string{actions[i]};
    }
    return actions.empty() ? out : out + ".";
}

void add_remake_keys(std::vector<Key>& t) {
    t.push_back(
        flag_key("auto_save_every_turn",
                 "Save before the end of every turn, to a file of its own (AUTOSAVE) in the folder of the saved games.",
                 [](auto& c) -> auto& { return c.comfort.auto_save_every_turn; }));
    t.push_back(number_key("autosave_slots", "How many of these files are kept.", kAutosaveSlotsMin, kAutosaveSlotsMax,
                           5, [](auto& c) -> auto& { return c.comfort.comforts.autosave_slots; }));

    struct MapLayer {
        std::string_view key;
        bool OverlaySettings::* member;
        std::string_view meaning;
    };
    constexpr std::array<MapLayer, 5> kFirstLayers{{
        {"overlay_scan_range", &OverlaySettings::scan_range, "Galaxy map: how far your colonies can see."},
        {"overlay_colony_badges", &OverlaySettings::colony_badges,
         "Galaxy map: number of your colonies at every star."},
        {"overlay_fleet_ships", &OverlaySettings::fleet_ships,
         "Galaxy map: number of ships beside your fleets of two or more."},
        {"overlay_arrivals", &OverlaySettings::arrivals, "Galaxy map: turns until your next fleet arrives at a star."},
        {"overlay_list_growth", &OverlaySettings::list_growth,
         "Colonies list: population, maximum and growth under every name."},
    }};
    const auto layer = [&t](std::string_view key, bool OverlaySettings::* member, std::string_view meaning) {
        t.push_back(flag_key(key, meaning, [member](auto& c) -> auto& { return c.comfort.overlays.*member; }));
    };
    for (const MapLayer& l : kFirstLayers) {
        layer(l.key, l.member, l.meaning);
    }
    for (const OverlayFlag& f : kMoreOverlayFlags) {
        layer(f.key, f.member, f.help_english);
    }
    std::array<std::string_view, kMapAreaStyles.size()> area_styles{};
    std::ranges::transform(kMapAreaStyles, area_styles.begin(), &MapAreaStyleChoice::word);
    t.push_back(choice_key("overlay_areas", kMapAreasHelpEnglish, area_styles, "soft",
                           [](auto& c) -> auto& { return c.comfort.overlays.areas; }));

    for (const ComfortFlag& f : kComfortFlags) {
        t.push_back(flag_key(f.key, file_words(f), [m = f.member](auto& c) -> auto& { return c.comfort.comforts.*m; }));
        if (f.member == &ComfortFeatures::map_depth) {  // the words of its trial (#1005)
            t.back().read = [usual = t.back().read](PlayerConfig& c, std::string_view text) {
                const std::string word = lower(text);
                return usual(c, word == "light" || word == "strong" ? std::string_view{"true"} : text);
            };
        }
    }
    std::array<std::string_view, kBookHides.size()> book_hides{};
    std::ranges::transform(kBookHides, book_hides.begin(), &BookHideChoice::word);
    t.push_back(choice_key("encyclopedia_hides", kBookHideHelpEnglish, book_hides, "nothing",
                           [](auto& c) -> auto& { return c.comfort.comforts.book_hide; }));
    add_battle_panel_keys(t);
    t.push_back(number_key("log_keep", "How many messages the message log keeps.", kLogKeepMin, kLogKeepMax, 1000,
                           [](auto& c) -> auto& { return c.comfort.comforts.log_keep; }));
    t.push_back(number_key("run_limit", "The most turns one run of turns takes.", kRunLimitMin, kRunLimitMax, 50,
                           [](auto& c) -> auto& { return c.comfort.comforts.run_limit; }));

    std::array<std::string_view, kColourSights.size()> sights{};
    std::ranges::transform(kColourSights, sights.begin(), &ColourSightChoice::word);
    t.push_back(
        choice_key("access_colour_sight",
                   "Help for colour blindness. red_green sets access_signs and access_line_colours, blue_yellow "
                   "and none (no colours at all) set access_signs, whatever those lines say; with normal and "
                   "own they count.",
                   sights, "red_green", [](auto& c) -> auto& { return c.comfort.access.sight; }));
    for (const AccessFlag& f : kAccessFlags) {
        t.push_back(flag_key(f.key, f.help_english, [m = f.member](auto& c) -> auto& { return c.comfort.access.*m; }));
    }
    for (std::size_t i = 0; i < kKeyActions.size(); ++i) {
        t.push_back(action_key(i));
    }
}

// The choices of the page before a new game, as they were accepted last (#952).
void add_new_game_keys(std::vector<Key>& t) {
    const auto number = [&t](std::string_view name, std::string_view meaning, int lo, int hi, int example,
                             int LastNewGame::* m) {
        t.push_back(
            number_key(name, meaning, lo, hi, example, [m](auto& c) -> auto& { return c.comfort.game.new_game.*m; }));
    };
    const auto flag = [&t](std::string_view name, std::string_view meaning, bool LastNewGame::* m) {
        t.push_back(flag_key(name, meaning, [m](auto& c) -> auto& { return c.comfort.game.new_game.*m; }));
    };
    number("new_game_difficulty", "The last new game: its level, from the easiest (0) to the hardest (4).", 0, 4, 2,
           &LastNewGame::difficulty);
    number("new_game_galaxy_size", "The last new game: the size of the galaxy, from small (0) to huge (3).", 0, 3, 2,
           &LastNewGame::galaxy_size);
    number("new_game_galaxy_age",
           "The last new game: the age of the galaxy, 0 = rich in minerals, 1 = average, 2 = rich in organic worlds.",
           0, 2, 0, &LastNewGame::galaxy_age);
    number("new_game_players",
           "The last new game: the number of empires, yours included; more than 8 only in the Remake.", 2,
           LastNewGame::kMostPlayers, 8, &LastNewGame::players);
    flag("new_game_random_players", "The last new game: a random number of empires; only the Remake offers it.",
         &LastNewGame::random_players);
    number("new_game_tech_level", "The last new game: the technology at the start, from none (0) to advanced (2).", 0,
           2, 0, &LastNewGame::tech_level);
    flag("new_game_tactical_combat", "The last new game: battles fought by hand.", &LastNewGame::tactical_combat);
    flag("new_game_random_events", "The last new game: random events.", &LastNewGame::random_events);
    flag("new_game_invaders", "The last new game: the invaders may come.", &LastNewGame::antarans);
}

void add_other_keys(std::vector<Key>& t) {
    for (std::size_t i = 0; i < kGameOptionFields.size(); ++i) {
        t.push_back(flag_key(kGameOptionFields[i].key, kGameOptionMeanings[i],
                             [m = kGameOptionFields[i].field](auto& c) -> auto& { return c.comfort.game.*m; }));
    }
    t.push_back(choice_key("monitor_look", "The look: a ready one, or own = the six values below. --monitor-look wins.",
                           kMonitorPresetNames, "light", [](auto& c) -> auto& { return c.comfort.monitor.preset; }));
    constexpr std::array<std::string_view, kMonitorParts.size()> kPartMeanings{
        "Dark gaps between the rows of the picture, in percent.",
        "Colour stripes of the screen, in percent.",
        "Bright parts glow into their surroundings, in percent.",
        "Darker corners and edges, in percent.",
        "The picture bulges like a tube, in percent.",
        "Cooler, more neutral colours, in percent; 0 = the plain ones."};
    for (std::size_t i = 0; i < kMonitorParts.size(); ++i) {
        t.push_back(number_key(kMonitorParts[i].key, kPartMeanings[i], 0, 100, 50,
                               [m = kMonitorParts[i].member](auto& c) -> auto& { return c.comfort.monitor.own.*m; }));
    }
    t.push_back(build_list_key());
    t.push_back(number_key("game_last_slot", "The save slot used last; 0 = none.", 0, 99, 3,
                           [](auto& c) -> auto& { return c.comfort.game.last_slot; }));
    t.push_back(declined_states_key());
    t.push_back(folder_key("game_load_folder",
                           "The folder the page Load was led to last, to look for saved games there; empty = none.",
                           [](auto& c) -> auto& { return c.comfort.game.load_folder; }));
    t.push_back(allowed_scripts_key());
    t.push_back(mod_panels_key());
    t.push_back(mod_orders_key());
    add_new_game_keys(t);
    // The options panel of a tactical battle, in the order of kBattleSwitchFields.
    constexpr std::array<std::string_view, kBattleSwitchFields.size()> kSwitchMeanings{
        "Fast animations in tactical battles, as the last battle left them. half = half as much faster, only in the "
        "Remake (Classic then plays at the normal speed).",
        "Show where a ship can move.",
        "Your ships stop before a missile hits them. In Classic this also counts in battles fought with AUTO.",
        "Show the shield sides of the ships.", "Show the grid."};
    for (std::size_t i = 0; i < kBattleSwitchFields.size(); ++i) {
        t.push_back(
            flag_key(kBattleSwitchFields[i].key, kSwitchMeanings[i],
                     [m = kBattleSwitchFields[i].field](auto& c) -> auto& { return c.comfort.game.battle.*m; }));
        if (kBattleSwitchFields[i].field == &BattleSwitches::fast) {
            add_half_pace(t.back());
        }
    }
    t.push_back(rules_key("last_rules_classic", "Classic", &ComfortSettings::last_rules_classic));
    t.push_back(rules_key("last_rules_remake", "Remake", &ComfortSettings::last_rules_remake));
    t.push_back(own_rules_key("custom_rules",
                              "Your last own choice in the rules window of the Remake; \"Custom\" brings it back after "
                              "another preset was picked. \"none\" = you have made no choice of your own yet.",
                              [](OwnRuleSets& s) -> auto& { return s.custom; }));
    for (std::size_t n = 0; n < kOwnRulePlaces; ++n) {
        t.push_back(own_rules_key(
            std::format("own_rules_{}", n + 1),
            std::format("What you have stored as \"Preset {}\" in the rules window of the Remake.", n + 1),
            [n](OwnRuleSets& s) -> auto& { return s.places.at(n); }));
    }
    t.push_back(number_key("moved_settings",
                           "How many of the settings that became rules of a Remake game (1 = ship_initiative) the line "
                           "last_rules_remake speaks for; the others are offered once with the rules of a new game.",
                           0, kMovedSettings, kMovedSettings,
                           [](auto& c) -> auto& { return c.comfort.moved_settings; }));
    t.push_back(mods_key());
    t.push_back(against_mods_key());
    t.push_back(flag_key("data_language_told",
                         "Whether you were told once that the language of the game's texts can be chosen, when an "
                         "update has changed it.",
                         [](auto& c) -> auto& { return c.comfort.data_language_told; }));
    t.push_back(flag_key("tutorial_offered", "Whether the question about the tutorial at the first start was answered.",
                         [](auto& c) -> auto& { return c.comfort.tutorial_offered; }));
    t.push_back(flag_key("network_hint_read", "Whether the hint before the first game over a network was read.",
                         [](auto& c) -> auto& { return c.comfort.network_hint_read; }));
    t.push_back(flag_key("tip_wait_all_told", "Whether the tip about the key for all ships of a battle has come.",
                         [](auto& c) -> auto& { return c.comfort.tip_wait_all_told; }));
    // The first tour of older versions (#1068) and the trial of what stop shows in the encyclopedia (#2499): any value
    // says nothing now, and a file nobody touched loses the lines.
    struct Gone {
        std::string_view name, standard, meaning;
    };
    constexpr std::string_view kTour =
        "Of an older version; the tutorial stands under CAMPAIGN in the main menu now. You can delete this line.";
    constexpr std::string_view kTrial =
        "Of an older version; a picture of the encyclopedia is held as it stands now. You can delete this line.";
    for (const Gone gone : {Gone{"tutorial", "false", kTour}, Gone{"tutorial_step", "0", kTour},
                            Gone{"encyclopedia_stop_still", "false", kTrial}}) {
        t.push_back({.name = std::string{gone.name},
                     .meaning = std::string{gone.meaning},
                     .values = "anything",
                     .example = std::string{gone.standard},
                     .read = [](PlayerConfig&, std::string_view) { return true; },
                     .write = [standard = std::string{gone.standard}](const PlayerConfig&) { return Lines{standard}; },
                     .old = true});
    }
}

// The default of a key as the file shows it, and the way back to it.
void fill_in_default(Key& key) {
    key.fresh = key.write(PlayerConfig{});
    if (key.standard.empty() && !key.fresh.empty()) {
        key.standard = key.fresh.front();
    }
    if (!key.reset) {
        key.reset = [read = key.read, standard = key.standard](PlayerConfig& c) { read(c, standard); };
    }
}

// Whether a comfort setting does nothing in Classic: another value of it is lost there.
bool lost_in_classic(const Key& key) {
    PlayerConfig changed;
    if (key.optional || key.old || !key.read(changed, key.example)) {
        return false;
    }
    PlayerConfig standard;
    standard.comfort = effective_comfort_settings(standard.comfort, true);
    changed.comfort = effective_comfort_settings(changed.comfort, true);
    return key.write(changed) == key.write(standard);
}

}  // namespace

// Every key in the order of setting_places.hpp. One without a place comes last, in the last section; a test finds it.
const std::vector<Key>& table() {
    static const std::vector<Key> keys = [] {
        std::vector<Key> t;
        add_program_keys(t);
        add_window_keys(t);
        add_sound_and_log_keys(t);
        add_remake_keys(t);
        add_other_keys(t);
        for (Key& key : t) {
            const std::size_t place = setting_place(key.name);
            key.section = place == kNoSettingPlace ? kSections.back().name : kSettingPlaces[place].section;
            key.heading = place == kNoSettingPlace ? std::string_view{} : kSettingPlaces[place].heading;
            key.remake_only = key.remake_only || lost_in_classic(key);
            fill_in_default(key);
        }
        std::ranges::stable_sort(t, {}, [](const Key& key) { return setting_place(key.name); });
        return t;
    }();
    return keys;
}

namespace {

// The key of this name, or null.
const Key* find_key(std::string_view name) {
    const auto at = std::ranges::find(table(), name, &Key::name);
    return at == table().end() ? nullptr : &*at;
}

// --- lines of a file ------------------------------------------------------------------------------------------------

// Recognises a section head, a key line and a switched-off one.
Line classify(std::string text) {
    Line line{.text = std::move(text)};
    std::string_view body = trim(line.text);
    if (body.starts_with('[') && body.ends_with(']')) {
        const std::string name = lower(trim(body.substr(1, body.size() - 2)));
        const auto section = std::ranges::find(kSections, name, &Section::name);
        line.section = section == kSections.end() ? std::string_view{} : section->name;
        return line;
    }
    if (const auto parts = parts_of(body)) {
        const Key* key = find_key(parts->first);
        if (!is_comment(body)) {
            line.key = key;
        } else if (key != nullptr && !key->old && value_of(*key, parts->second)) {
            line.shown = key;  // with another value it is a sentence of the player
        }
    }
    return line;
}

}  // namespace

std::optional<Lines> value_of(const Key& key, std::string_view value) {
    PlayerConfig config;
    return key.read(config, value) ? std::optional{key.write(config)} : std::nullopt;
}

bool is_comment(std::string_view text) noexcept {
    return text.starts_with('#') || text.starts_with(';');
}

std::optional<std::pair<std::string, std::string_view>> parts_of(std::string_view line) {
    std::string_view text = trim(line);
    if (is_comment(text)) {
        text.remove_prefix(1);
    }
    const auto eq = text.find('=');
    if (eq == std::string_view::npos) {
        return std::nullopt;
    }
    return std::pair{lower(trim(text.substr(0, eq))), trim(text.substr(eq + 1))};
}

// Breaks `text` at blanks.
void add_comment(Lines& out, std::string_view text, std::string_view mark) {
    constexpr std::size_t kWidth = 108;
    while (!text.empty()) {
        std::size_t end = text.size();
        if (end > kWidth) {
            end = text.rfind(' ', kWidth);
            end = end == std::string_view::npos ? text.size() : end;
        }
        out.push_back(std::string{mark} + std::string{text.substr(0, end)});
        text = trim(text.substr(end));
    }
}

// "name = value".
std::string assignment(const Key& key, std::string_view value) {
    return value.empty() ? key.name + " =" : std::format("{} = {}", key.name, value);
}

std::string untouched_line(const Key& key) {
    return "#" + assignment(key, key.standard);
}

namespace {

// What stands above a key. `older`: as before #1060, when an optional key did not say what counts without its line.
std::vector<Lines> comment_of(const Key& key, bool older) {
    const std::string_view mark = older ? kOlderMark : kMark;
    const std::string standard = std::format("Default: {}.", key.standard.empty() ? "empty" : key.standard);
    std::vector<Lines> out(1);
    if (key.old || (key.short_comment && older)) {
        add_comment(out.back(), key.meaning, mark);
        return out;
    }
    if (key.short_comment) {
        add_comment(out.back(), std::format("{}. {}", key.meaning, standard), mark);
        return out;
    }
    add_comment(out.back(), key.meaning, mark);
    std::string facts = std::format("Values: {}.", key.values);
    if (!key.optional || !older) {
        facts += std::format(" {} Example: {}", standard, assignment(key, key.example));
    }
    add_comment(out.emplace_back(), facts, mark);
    if (key.remake_only) {
        add_comment(out.emplace_back(), kOnlyRemake, mark);
    }
    return out;
}

std::vector<Lines> rule_list_head(std::string_view mark) {
    std::vector<Lines> out;
    for (const std::string_view text : kRuleListHead) {
        add_comment(out.emplace_back(), text, mark);
    }
    return out;
}

}  // namespace

std::vector<Lines> key_comment(const Key& key) {
    return comment_of(key, false);
}

std::vector<Lines> older_key_comment(const Key& key) {
    return comment_of(key, true);
}

// The top of the file, one paragraph: the player's words can stand below it.
std::vector<Lines> file_head() {
    std::vector<Lines> out(1);
    for (const std::string_view text : kFileHead) {
        out.back().push_back(text.empty() ? std::string{trim(kMark)} : std::string{kMark} + std::string{text});
    }
    return out;
}

std::string heading_line(std::string_view heading, std::string_view mark) {
    return std::format("{}--- {} ---", mark, heading);
}

// What stands below a heading.
std::vector<Lines> heading_notes(std::string_view heading, std::string_view mark) {
    std::vector<Lines> out;
    if (const auto at = std::ranges::find(kHeadingNotes, heading, &HeadingNote::heading); at != kHeadingNotes.end()) {
        add_comment(out.emplace_back(), at->note, mark);
    }
    return out;
}

// The rules that can be chosen, one below the other.
std::vector<Lines> rule_list(RuleNames rules) {
    if (rules.empty()) {
        return {};
    }
    std::vector<Lines> out = rule_list_head(kMark);
    for (const RuleName& rule : rules) {
        out.push_back({std::format("{} {} {}: {}", kMark,
                                   rule.held_back     ? '-'
                                   : rule.recommended ? '*'
                                                      : ' ',
                                   rule.id, rule.name)});
    }
    return out;
}

std::vector<Lines> older_rule_list_head() {
    return rule_list_head(kOlderMark);
}

namespace {

constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";  // written by some Windows editors

}  // namespace

// A file as lines, with its line end and byte order mark, and back.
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

std::string join_lines(const TextLines& file) {
    std::string out{file.byte_order_mark ? kByteOrderMark : std::string_view{}};
    for (std::size_t i = 0; i < file.lines.size(); ++i) {
        out += file.lines[i].text;
        if (i + 1 < file.lines.size() || file.last_ended) {
            out += file.end;
        }
    }
    return out;
}

}  // namespace config_detail

using namespace config_detail;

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

namespace {

// UTF-16 without its byte order mark as UTF-8; nullopt for half a character.
std::optional<std::string> from_utf16(std::string_view bytes, bool big_endian) {
    if (bytes.size() % 2 != 0) {
        return std::nullopt;
    }
    const auto unit = [&](std::size_t at) {
        const auto a = static_cast<unsigned char>(bytes[at]);
        const auto b = static_cast<unsigned char>(bytes[at + 1]);
        return static_cast<std::uint32_t>(big_endian ? (a << 8) | b : (b << 8) | a);
    };
    std::string out;
    for (std::size_t i = 0; i < bytes.size(); i += 2) {
        std::uint32_t c = unit(i);
        if (c >= 0xD800 && c <= 0xDFFF) {  // a character of two units
            const std::uint32_t low = c <= 0xDBFF && i + 3 < bytes.size() ? unit(i + 2) : 0;
            if (low < 0xDC00 || low > 0xDFFF) {
                return std::nullopt;
            }
            c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
            i += 2;
        }
        append_utf8(out, c);
    }
    return out;
}

// Every line that is no UTF-8 as if it were in the old encoding of this Windows (#1045). By lines: a file written by
// the program and then changed with an old editor holds both.
std::string lines_as_utf8(std::string_view text) {
    std::string out;
    out.reserve(text.size() + text.size() / 8);
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        const std::size_t size = end == std::string_view::npos ? text.size() : end + 1;
        out += to_valid_utf8(text.substr(0, size));
        text.remove_prefix(size);
    }
    return out;
}

}  // namespace

std::optional<std::string> config_text(std::string_view bytes) {
    const bool little = bytes.starts_with("\xFF\xFE");
    const bool big = bytes.starts_with("\xFE\xFF");
    std::optional<std::string> text = little || big ? from_utf16(bytes.substr(2), big) : std::string{bytes};
    // A few zero bytes do not make the lines around them unreadable; many are UTF-16 without its mark or no text.
    if (!text || std::ranges::count(*text, '\0') > static_cast<std::ptrdiff_t>(text->size() / 4)) {
        OPENMOO2_LOG_DEBUG("core", "configuration: {} bytes are no text", bytes.size());
        return std::nullopt;
    }
    // A carriage return ends a line by itself, too: an old Mac wrote so, and pasted text may bring it along. A run of
    // them before a line feed is one end.
    for (std::size_t at = text->find('\r'); at != std::string::npos;) {
        const std::size_t end = std::min(text->find_first_not_of('\r', at), text->size());
        if (end == text->size() || (*text)[end] != '\n') {
            std::fill(text->begin() + static_cast<std::ptrdiff_t>(at), text->begin() + static_cast<std::ptrdiff_t>(end),
                      '\n');
        }
        at = text->find('\r', end);
    }
    // Where names are bytes, a folder in such a line has these very bytes for its name.
    return !kNamesAreText || is_utf8(*text) ? text : std::optional{lines_as_utf8(*text)};
}

std::size_t first_line_not_utf8(std::string_view bytes) {
    if (bytes.starts_with("\xFF\xFE") || bytes.starts_with("\xFE\xFF")) {
        return 0;  // UTF-16, which config_text turns as a whole
    }
    for (std::size_t line = 1; !bytes.empty(); ++line) {  // lines as config_text ends them
        const std::size_t end = std::min(bytes.find_first_of("\r\n"), bytes.size());
        if (!is_utf8(bytes.substr(0, end))) {
            return line;
        }
        const std::size_t feed = std::min(bytes.find_first_not_of('\r', end), bytes.size());
        const bool run = feed < bytes.size() && bytes[feed] == '\n';
        bytes.remove_prefix(std::min((run ? feed : end) + 1, bytes.size()));
    }
    return 0;
}

PlayerConfig silent_file_config() {
    PlayerConfig config;
    for (const OldDefault& before : for_new_players_only()) {
        find_key(before.key)->read(config, before.value);
    }
    return config;
}

ConfigParse parse_config(std::string_view text) {
    Reading reading = read_lines(text);
    ConfigParse result{.config = std::move(reading.config)};
    int line_no = 0;
    // A whole sentence for the first ones only: the log of a file that is no settings file stays short.
    constexpr std::size_t kMostSentences = 100;
    const auto warn = [&result](const auto& sentence) {
        if (result.warnings.size() < kMostSentences) {
            result.warnings.push_back(sentence());
        }
    };
    PlayerConfig tried;  // here the lines are only looked at, `reading` knows which of them count
    for (const Line& line : reading.file.lines) {
        ++line_no;
        const std::string_view body = trim(line.text);
        if (reading.forgotten[static_cast<std::size_t>(line_no) - 1]) {
            result.mistakes.push_back(
                {.line = line_no, .text = std::string{body}, .known_setting = true, .switched_off = true});
            warn([&] {
                return std::format("line {}: '{}' has a # in front, so it does not count; the default is kept", line_no,
                                   body);
            });
        }
        if (body.empty() || is_comment(body) || (body.starts_with('[') && body.ends_with(']'))) {
            continue;
        }
        const auto parts = parts_of(body);
        const auto mistake = [&](bool known) {
            result.mistakes.push_back({.line = line_no, .text = std::string{body}, .known_setting = known});
        };
        if (!parts) {
            mistake(false);
            warn([&] { return std::format("line {}: '{}' is not 'key = value'", line_no, body); });
        } else if (line.key == nullptr) {
            mistake(false);
            warn([&] { return std::format("line {}: unknown setting '{}' ignored", line_no, parts->first); });
        } else if (!line.key->read(tried, parts->second)) {
            mistake(true);
            warn([&] {
                return std::format("line {}: {} = '{}' is not valid ({}); the default is kept", line_no, parts->first,
                                   parts->second, line.key->values);
            });
        } else if (std::string more, unused;
                   line.key->name.starts_with("key_") &&
                   parse_key_line(line.key->name, parts->second, tried.comfort.keys, unused, &more) && !more.empty()) {
            mistake(true);
            result.mistakes.back().more_keys = true;
            warn([&] {
                return std::format("line {}: {} = '{}' names more than two keys; the first two count", line_no,
                                   parts->first, parts->second);
            });
        }
    }
    if (result.mistakes.size() > result.warnings.size()) {
        result.warnings.push_back(
            std::format("{} more lines are not understood", result.mistakes.size() - result.warnings.size()));
    }
    apply_colour_sight(result.config.comfort.access);
    OPENMOO2_LOG_TRACE("core", "configuration read: {} lines, {} warnings", line_no, result.warnings.size());
    return result;
}

std::vector<std::string> changed_settings(const PlayerConfig& config) {
    std::vector<std::string> out;
    for (const Key& key : table()) {
        const Lines values = key.write(config);
        if (values == key.fresh) {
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
        out.push_back({.section = std::string{key.section},
                       .heading = std::string{key.heading},
                       .key = key.name,
                       .meaning = key.meaning,
                       .values = key.values,
                       .standard = key.standard,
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
