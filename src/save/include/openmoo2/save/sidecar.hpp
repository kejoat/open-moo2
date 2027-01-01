// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The save sidecar of ADR 0007: what the original's save layout cannot hold (mode, rule set and its hash, options,
// program version), in a text file next to the save. Format and rules: docs/design/save-sidecar.md. No I/O in the
// parser; read/write helpers at the end. Errors are values naming file, line and value.
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/data_language.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_changes.hpp"

namespace openmoo2::save {

// Version 2 (#184) added the `command` journal; version 3 (#223) the `invader-prices` line. Older files are read as
// they are (no journal, no tables).
inline constexpr std::uint32_t kSidecarFormatVersion = 4;
// Written only for a game with changed numbers of the rules (`mod` and `rule` lines, #158): every other game keeps the
// version it had, byte for byte.
inline constexpr std::uint32_t kSidecarRulesVersion = 5;
// The newest is `moved-settings` (kMovedSettings in core/game_options.hpp): a game that holds fewer of them takes the
// others from the player's settings, once, when it is loaded (app/moved_settings.hpp).
// Longest journal line value; an order can be longer (a move of 2000 ships has 10,000): journal_lines() cuts it.
inline constexpr std::size_t kSidecarCommandMax = 4096;
// Most `option` and most `overlay` lines of a game, here and in a Remake save: every question about a rule looks
// through them (#1064). A game names each of our switches once at most, and there are fewer than 200.
inline constexpr std::size_t kMostRuleNames = 1024;
inline constexpr std::string_view kSidecarSuffix = ".openmoo2";
inline constexpr std::string_view kClassicRulesetId = "classic-1.31";

// The rules mode a sidecar file names.
enum class SidecarMode : std::uint8_t { classic, modern };

// The invaders' cost and maximum tables as text (fix.invaders.tables_in_save, #223): 9 costs, 9 maxima of the attack
// table and the cost-cut flag (0 or 1), separated by single spaces. The value of the sidecar key `invader-prices` and
// of the Remake save's GAME key of the same name.
inline constexpr std::size_t kInvaderPricesNumbers = 19;
[[nodiscard]] bool is_invader_prices(std::string_view value) noexcept;

enum class SidecarErrorCode : std::uint8_t {
    io,             // the file could not be read or written
    bad_header,     // the first line is not "openmoo2-sidecar <version>", or the version is 0
    bad_line,       // a line without a value, a bad number, a bad name, a bad hash
    unknown_value,  // a mode other than classic/modern
    duplicate_key,  // a single-valued key twice
    missing_key,    // a required key is absent
    inconsistent,   // Classic with overlays/options or another rule set than the base
    held,           // the file is there and cannot be read now: another program has it for itself
};
// Why a sidecar file is refused.
[[nodiscard]] std::string_view to_string(SidecarErrorCode code) noexcept;

struct SidecarError {
    SidecarErrorCode code = SidecarErrorCode::io;
    std::string file{};
    std::uint32_t line = 0;  // 1-based, 0 when not tied to a line
    std::string message{};   // complete text: file, line and the values involved
};

// One mod a Remake save names (META `mod`).
struct RemakeMod {
    std::string id{};
    std::string version{};
    std::string sha256{};
    friend bool operator==(const RemakeMod&, const RemakeMod&) = default;
};
// "<id> <version> <sha256>", the value of a `mod` line here and in a Remake save.
[[nodiscard]] std::optional<RemakeMod> parse_mod_line(std::string_view value);
[[nodiscard]] std::string mod_line(const RemakeMod& mod);
// A section of a newer minor version this reader does not know (ancillary: kept and written back unchanged).
struct RemakeSection {
    std::array<char, 4> tag{};
    std::vector<std::uint8_t> payload{};
    friend bool operator==(const RemakeSection&, const RemakeSection&) = default;
};
// What a Remake save holds that this program does not use: mods, keys of the sections META, GAME and RAND, and whole
// sections of a newer program. A game that is loaded and saved again gives it back unchanged (#936).
struct KeptParts {
    using Keys = std::vector<std::pair<std::string, std::string>>;
    std::vector<RemakeMod> mods{};
    Keys meta{}, game{}, rand{};
    std::vector<RemakeSection> sections{};
    [[nodiscard]] bool empty() const noexcept {
        return mods.empty() && meta.empty() && game.empty() && rand.empty() && sections.empty();
    }
};

// The small file beside an original save.
struct Sidecar {
    std::uint32_t format_version = kSidecarFormatVersion;
    std::string remake_version{};  // "major.minor.patch" of the writer
    SidecarMode mode = SidecarMode::classic;
    std::string ruleset{std::string{kClassicRulesetId}};
    std::vector<std::string> overlays{};
    std::vector<std::string> options{};
    // Remake: recommended switches that came after this game was begun; they are off, and the player has not seen them
    // in its rules yet (sim::newer_options, #1094). Not a line of its own: what is not here is named with a minus.
    std::vector<std::string> newer_options{};
    int moved_settings = 0;    // of kMovedSettings, those `options` speaks for (`moved-settings`); Remake only
    std::string rules_hash{};  // 64 lower-case hex digits
    // The numbers of the rule tables this game has changed (docs/design/mods.md section 7), and the mods they come
    // from. The game goes by the numbers alone; the mods are only named. Without numbers there are none here: a mod
    // that is named without them is one this program cannot give the game (KeptParts::mods).
    RuleChangeLines rule_changes{};
    std::vector<RemakeMod> mods{};
    std::string save_sha256{};
    // The command journal (`command` lines): the text form of every player command the program applied to this game,
    // each prefixed with the stardate x 10 it was given at (docs/design/commands.md "Journal"), oldest first.
    std::vector<std::string> journal{};
    // The message log of a Remake game (#293, one line per message, core/message_log.hpp). It is part of the Remake
    // save (section `mlog`) and never written to a sidecar file: a game given back to the original starts without one.
    std::vector<std::string> message_log{};
    // The player's notes on the map (#304, core/map_notes.hpp): lines of `@<empire>` and notes. Section `note` of the
    // Remake save, as above.
    std::vector<std::string> map_notes{};
    // What waits outside the build queues (#295, one line per colony, core/build_lists.hpp); section `bwai`, as above.
    std::vector<std::string> build_waits{};
    // The ships that explore by themselves (#301, core/scouts.hpp); section `xplr`, as above.
    std::vector<std::string> scouts{};
    // The record of each person's empire (#2416, sim/empire_record.hpp): groups that begin with `@<empire>`. Section
    // `stat` of the Remake save, as above.
    std::vector<std::string> statistics{};
    // The numbers by which people at other computers know the records of the game (#1722, person_numbers.hpp); section
    // `nums`, as above. None in a game at one computer.
    std::vector<std::string> person_numbers{};
    // A network game (#2766, app/saved_seats.hpp): who sits at another computer, and the news they have not read;
    // section `seat`, as above. Never the secret of a seat.
    std::vector<std::string> net_seats{};
    // The turn that waits in the middle, in a battle or at a question (#439, app/turn_record.hpp); section `TURN`, as
    // above. Not empty: the game itself is the one before the turn.
    std::vector<std::string> turn{};
    // The windows after the turn that still wait for the player (#554, app/open_windows.hpp); section `wind`, as above.
    std::vector<std::string> windows{};
    // Several people at one computer: what the orders of this turn have changed at once, as it was before, for the
    // others (#1617, save/before_orders.hpp); section `gone`, as above.
    std::vector<std::string> before_orders{};
    // What the game keeps to be watched again (#300, app/replay_record.hpp); section `rply`, as above.
    std::vector<std::uint8_t> replay{};
    // A game of a campaign (#620): its run, its map and the author's files; sections `CAMP`, `MISN` and `CDEF`, as
    // above.
    std::vector<std::string> campaign_run{};
    std::vector<std::string> campaign_map{};
    // What the briefing of the map was told with (#2365, campaign/run.hpp); section `brif`, as above.
    std::vector<std::string> campaign_briefing{};
    // Who was hired on the map, and the messages of its start (#2702, #2703); section `camx`, as above.
    std::vector<std::string> campaign_more{};
    std::vector<std::string> campaign_came{};  // the ships that came along to it (#2885); section `came`, as above
    std::vector<std::string> campaign_pick{};  // leaders marked for this map (#2524)
    std::vector<std::string> campaign_card{};  // what the card at its end tells of each map (#2929); section `card`
    std::vector<std::uint8_t> campaign_files{};
    // The scripts of mods this game was begun with (#2801, mods/script.hpp): what each needs, and how it stands;
    // sections `MDEF` and `MSCR`, as above.
    std::vector<std::uint8_t> mod_files{};
    std::vector<std::string> mod_scripts{};
    // The invaders' tables (`invader-prices`, is_invader_prices); empty = the rule values (also every game without the
    // fix option, whose tables the original does not save).
    std::string invader_prices{};
    // Remake save only, as above: the game was saved with rule tables that are not the program's own (META
    // `own-rules`), and what this program does not know of the file (null = nothing).
    bool own_rules = false;
    // Remake save only: the number of the turn's calculation the game has run by (`turns`, sim::kTurnCalculation);
    // 0 = from before the key, or an older program has played on since.
    std::uint32_t turn_calculation = 0;
    // Remake save only: the language of the data in whose signs the names of this game are written (`names`, #2149);
    // nothing = the save does not say it.
    std::optional<DataLanguage> names_language{};
    // Nobody knows it, and nobody will: `names unknown`. Then nothing is ever turned over.
    bool names_unknown = false;
    std::shared_ptr<const KeptParts> kept{};
    // Keys of a newer format version that this reader does not know, kept in file order and written back unchanged.
    std::vector<std::pair<std::string, std::string>> unknown{};
    bool from_newer = false;  // format_version above kSidecarRulesVersion: the caller warns
    friend bool operator==(const Sidecar&, const Sidecar&) = default;
};

// The lines of the journal for one order: "<stardate x 10> <text>". A text too long for one line goes on in lines
// "<stardate x 10> + <rest>", cut at blanks, so an order of any length can be saved and older versions read it too
// (#1332). Everybody who puts an order into a journal takes them.
[[nodiscard]] std::vector<std::string> journal_lines(std::int64_t stardate, std::string_view text);

[[nodiscard]] Expected<Sidecar, SidecarError> parse_sidecar(std::string_view text, std::string_view name = "<memory>");
// Validates like the parser (a Sidecar that would not parse back is an error) and writes the canonical text.
[[nodiscard]] Expected<std::string, SidecarError> serialize_sidecar(const Sidecar& sidecar,
                                                                    std::string_view name = "<memory>");

// Whether a file is a backup by its name, in any letter case: SAVE3.GAM.backup, SAVE3.GAM.backup-2.
[[nodiscard]] bool is_backup(const std::filesystem::path& file);

// "<save path>.openmoo2". Where the disk tells capital from small letters, a companion with the same name in other
// letters is taken when there is none of exactly this name and no other save it is named after (#2244).
[[nodiscard]] std::filesystem::path sidecar_path(const std::filesystem::path& save_path);
// The same without a look at the disk: always exactly the name of the save.
[[nodiscard]] std::filesystem::path own_sidecar_path(const std::filesystem::path& save_path);
// The save whose companion one written at `path` would take: `path` is not there yet, and the name of the other save
// differs from it only in the letter case. Empty = there is none.
[[nodiscard]] std::filesystem::path twin_with_sidecar(const std::filesystem::path& path);
// A missing file is not an error: it returns nullopt, and the save is then Classic.
[[nodiscard]] Expected<std::optional<Sidecar>, SidecarError> read_sidecar_file(const std::filesystem::path& path);
// The same in two steps, for who needs the text too: none when there is no file, then what it says.
[[nodiscard]] Expected<std::optional<std::string>, SidecarError> read_sidecar_text(const std::filesystem::path& path);
[[nodiscard]] Expected<std::optional<Sidecar>, SidecarError> parse_sidecar_text(
    const Expected<std::optional<std::string>, SidecarError>& text, const std::filesystem::path& path);
// It holds the orders of the game, at most some megabytes of a very long one.
inline constexpr std::uint64_t kMaxSidecarFile = 64ULL * 1024 * 1024;
// Through a temporary file in the same folder that replaces `path` at the end.
// `written` (when given) gets the text of the file.
[[nodiscard]] std::optional<SidecarError> write_sidecar_file(const std::filesystem::path& path, const Sidecar& sidecar,
                                                             std::string* written = nullptr);

// SHA-256 (hex) of the bytes of a save file, for Sidecar::save_sha256.
[[nodiscard]] std::string save_digest(std::span<const std::uint8_t> save_bytes);

// Whether the sidecar belongs to the save.
enum class SidecarMatch : std::uint8_t {
    none,   // no sidecar: Classic
    ok,     // the sidecar belongs to these save bytes
    stale,  // the save changed after the sidecar was written: not trusted, load as Classic
};
[[nodiscard]] SidecarMatch match_sidecar(const std::optional<Sidecar>& sidecar,
                                         std::span<const std::uint8_t> save_bytes);

}  // namespace openmoo2::save
