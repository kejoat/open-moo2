// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The configuration file openmoo2.ini (#318, docs/configuration.md): every setting that lasts, in sections. One table
// (config_file.cpp) describes every key; the file with its comments, the warnings and the example in the documentation
// come from it; the order and the sections are in setting_places.hpp (#601). A setting nobody has changed stands there
// as `#key = default` (#1060, docs/design/settings-file.md). This is the pure part; where the file lies, reading and
// writing it is app::settings_store.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"

namespace openmoo2 {

enum class GameMode : std::uint8_t { remake, classic };
enum class StartAs : std::uint8_t { automatic, fullscreen, window };  // automatic: as the player left it
// automatic: by the mode. From own_race on for the Remake only (#2426): the people the player plays, always one people
// (first_race + 0 .. 12, in the order of the race selection), or the player's own files.
enum class PointerChoice : std::uint8_t {
    automatic,
    original,
    system,
    own_race,
    first_race,
    last_race = first_race + 12,
    own_files,
};
// Their words in the file and behind --pointer.
inline constexpr std::array<std::string_view, 18> kPointerWords{
    "auto",   "original", "system", "own_race", "race_1",  "race_2",  "race_3",  "race_4",  "race_5",
    "race_6", "race_7",   "race_8", "race_9",   "race_10", "race_11", "race_12", "race_13", "own_files"};
static_assert(kPointerWords.size() == static_cast<std::size_t>(PointerChoice::own_files) + 1);

// Section [log]; docs/logging.md. The small log is always written, the detailed one on request.
struct LogSettings {
    int small_size_mb = 1;  // the small log: size of one file and number of files
    int small_files = 3;
    bool detailed = false;
    std::string level = "debug";  // level of the detailed log, in lower case
    std::string modules{};        // levels of single modules: "sim=trace, ui=info"
    int size_mb = 10;             // the detailed log, as above
    int files = 5;
    friend bool operator==(const LogSettings&, const LogSettings&) = default;
};

// The switches of the windows a battle's panel had before its tiles (#1015). They count only in a file that does not
// say anything about the tiles yet.
struct OldBattleWindows {
    bool specials = true;
    bool crew = true;
    bool ships_to_move = true;
    bool target_systems = true;
    bool target_weapons = true;
    bool target_crew = true;
    friend bool operator==(const OldBattleWindows&, const OldBattleWindows&) = default;
};

// What the command line knows too and what lasts.
struct ProgramSettings {
    GameMode mode = GameMode::remake;
    std::string data_dir{};  // UTF-8; empty = the per-user default folder
    int window_width = 0;    // 0 = automatic
    int window_height = 0;
    std::string monitor{};     // UTF-8; empty = automatic, else "main", a name or "#2" (platform::find_named_monitor)
    int resolution_width = 0;  // of the picture in full screen; 0 = automatic
    int resolution_height = 0;
    StartAs start_as = StartAs::automatic;
    bool old_fullscreen = false;  // a line `fullscreen = true` of a file from before start_as (#535)
    OldBattleWindows old_battle{};
    int old_pointer_size = 100;  // a line `pointer_size` of a file from before the larger pointers (#2981)
    bool vsync = true;
    PointerChoice pointer = PointerChoice::automatic;
    LogSettings log{};
    friend bool operator==(const ProgramSettings&, const ProgramSettings&) = default;
};

struct PlayerConfig {
    ComfortSettings comfort{};
    ProgramSettings program{};
    friend bool operator==(const PlayerConfig&, const PlayerConfig&) = default;
};

// What counts for the settings a file of an older version does not name: the defaults, but for one that was changed for
// new players only the value of before (#1055: widescreen = crisp). A file of this version means its defaults.
[[nodiscard]] PlayerConfig silent_file_config();

// A line that is not understood (#1092).
struct ConfigMistake {
    int line = 0;
    std::string text{};          // as it stands in the file, without the blanks around it
    bool known_setting = false;  // only its value is wrong: the default counts
    bool switched_off = false;   // a value of the player's behind a '#', where nothing else is chosen (#1060)
    bool rules_in_part = false;  // understood, but as changes to the recommended rules (#1491)
    bool more_keys = false;      // a key line with more than two keys: the first two count (#2230)
    friend bool operator==(const ConfigMistake&, const ConfigMistake&) = default;
};

struct ConfigParse {
    PlayerConfig config{};
    std::vector<ConfigMistake> mistakes{};  // every line that is not understood
    // One sentence for each of them: line number, key, value, allowed values. After 100 one more with their number.
    std::vector<std::string> warnings{};
};

// `key = value` lines; `#` or `;` starts a comment line, `[name]` a section. Key names are unique, so a key counts in
// any section, and the older settings.ini (no sections) reads the same. `#key = value` switches a line off: the
// default of this version counts. In a file of an older version, where no line has a '#', a line with the default of
// that version means the same. A bad line leaves its key at the default.
[[nodiscard]] ConfigParse parse_config(std::string_view text);

// The text of a configuration file from its bytes: UTF-16 with a byte order mark ("Unicode" of some editors) becomes
// UTF-8, line ends of CR alone become LF (#669), and on Windows a line that is no UTF-8 is read in the old encoding of
// this Windows (#1045). Every other text stays as it is. nullopt: the bytes are no text.
[[nodiscard]] std::optional<std::string> config_text(std::string_view bytes);
// The number of the first line that is no UTF-8, 0 = none.
[[nodiscard]] std::size_t first_line_not_utf8(std::string_view bytes);

// The rule options as the file explains them: they belong to the simulation, which this module does not know. The
// program passes them in (app::rule_names); without them the file has no list.
struct RuleName {
    std::string_view id;
    std::string_view name;  // a few words in English
    bool recommended = false;
    bool held_back = false;  // a fix that the Remake does not recommend either
};
using RuleNames = std::span<const RuleName>;

// A whole new file with every key and its comment.
[[nodiscard]] std::string format_config(const PlayerConfig& config, RuleNames rules = {});

// `text` (an existing file) written anew: sections, explanations and defaults of this version, the player's values,
// notes, unknown lines and line ends. `known` is what the program took the file to say; only what differs from it in
// `config` changes, for others may have changed the file since, or nobody could read it before (#1113). A setting that
// gets its default stands behind a '#' again. `key = default` written by hand stays, but for the keys in `released`
// ("Default" on a page).
struct WrittenConfig {
    std::string text{};
    bool copy = false;      // lines of the old file are not in it: keep that one beside it
    std::string problem{};  // why `text` has the values alone, without notes and unknown lines (then `copy` is set)
    // One sentence for each line of an older program that is taken out although it is not today's default.
    std::vector<std::string> taken_out{};
};
[[nodiscard]] WrittenConfig write_config(std::string_view text, const PlayerConfig& known, const PlayerConfig& config,
                                         RuleNames rules = {}, std::span<const std::string> released = {});
// Its text alone; the short form knows what the file says now.
[[nodiscard]] std::string update_config(std::string_view text, const PlayerConfig& known, const PlayerConfig& config,
                                        RuleNames rules);
[[nodiscard]] std::string update_config(std::string_view text, const PlayerConfig& config, RuleNames rules = {});

// The same without a change, at the start of the program: a file of an older version, or one whose explanations and
// defaults are not those of this one. The result is checked against the old text; when a value would change or a line
// of the player would be lost, the state is `refused`.
struct RefreshedConfig {
    enum class State : std::uint8_t {
        nothing,     // no setting in it, so there is nothing to write
        up_to_date,  // written anew it would be the same
        done,        // `text` is the new file
        refused,     // the file has to stay as it is; `problem` says why
    };
    State state = State::nothing;
    std::string text{};
    bool copy = false;  // see WrittenConfig
    std::string problem{};
    std::vector<std::string> taken_out{};
};
[[nodiscard]] RefreshedConfig refresh_config(std::string_view text, RuleNames rules = {});

// The settings whose default stands in the file as the player's own line: "Default" on a page can take it back.
[[nodiscard]] std::vector<std::string> typed_defaults(std::string_view text);

// "key = value" of every setting that differs from the default, for the log. Texts of the player are only counted.
[[nodiscard]] std::vector<std::string> changed_settings(const PlayerConfig& config);

// "800x600" (1 to 16384 each) -> width and height; false when it is something else.
[[nodiscard]] bool parse_window_size(std::string_view text, int& width, int& height);

// One line of the table, for tests and documentation.
struct ConfigKeyInfo {
    std::string section{};
    std::string heading{};
    std::string key{};
    std::string meaning{};
    std::string values{};    // the allowed values
    std::string standard{};  // the default as it stands in the file; empty = none
    std::string example{};
};
[[nodiscard]] std::vector<ConfigKeyInfo> config_keys();

}  // namespace openmoo2
