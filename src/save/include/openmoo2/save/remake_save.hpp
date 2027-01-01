// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Remake (Modern) save format of issue #157 (design: docs/design/remake-save.md, ADR 0007 amendment): a versioned
// container of tagged sections (metadata, named scalars, the generator, the record tables with free slot counts, the
// original's blocks the remake does not model yet, the command journal) closed by a SHA-256 of the whole file. Classic
// keeps the original's files (save.hpp + sidecar.hpp).
//
// No I/O in the parser (byte span in, value out); read/write helpers at the end. All lengths are checked against the
// bytes left; errors are values naming the file, the section (tag and offset), the field and the value.
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/data_language.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/sidecar.hpp"

namespace openmoo2::save {

inline constexpr std::string_view kRemakeMagic{"OPENMOO2-SAVE\r\n\x1A", 16};
inline constexpr std::uint16_t kRemakeFormatMajor = 1;
inline constexpr std::uint16_t kRemakeFormatMinor = 0;
inline constexpr std::string_view kRemakeSuffix = ".omsave";
inline constexpr std::string_view kRemakeGenerator = "lcg-1.31";

// Limits that keep a damaged or hostile file from making the reader allocate without bound.
inline constexpr std::uint64_t kRemakeMaxFileSize = 256ULL * 1024 * 1024;
inline constexpr std::uint32_t kRemakeMaxRecordSize = 64U * 1024;
inline constexpr std::uint32_t kRemakeMaxSlots = 1'000'000;
inline constexpr std::uint32_t kRemakeMaxTextSection = 1024U * 1024;
inline constexpr std::uint32_t kRemakeMaxFleetSection = 16U * 1024 * 1024;  // CAMP and MISN, as for a run
// META key of a line that a newer sidecar had when its game was taken over: "<format version> <key> <value>" (#1220).
inline constexpr std::string_view kSidecarLineKey = "sidecar-line";
// The message log: 13 people at one computer with the most messages a log keeps, each of the longest kind. The notes
// on the map, too: 13 people with the longest note at every star of the largest galaxy need 2.4 MB.
inline constexpr std::uint32_t kRemakeMaxLogSection = 8U * 1024 * 1024;
// The numbers of people at other computers: 13 of them who know every ship, colony and planet of the largest game need
// 2 MB. A program that does not know the section keeps it, however long it is.
inline constexpr std::uint32_t kRemakeMaxNumbersSection = 8U * 1024 * 1024;
// The records of the empires: 13 people with the most turns a record keeps need 1.5 MB.
inline constexpr std::uint32_t kRemakeMaxStatistics = 8U * 1024 * 1024;
inline constexpr std::size_t kRemakeMaxLine = 4096;
// A journal that lost its oldest orders in a save is as full as its section allows, short of the one order that found
// no room (at most kRemakeMaxLine bytes), and it never gets shorter again. This many times larger room proves it whole.
inline constexpr std::uint32_t kJournalRoom = 16 * kRemakeMaxLine;
inline constexpr std::uint32_t kRemakeMaxCampaign = 5U * 1024 * 1024;  // the author's files of a campaign

// Origins (META `origin`).
inline constexpr std::string_view kOriginNewGame = "new-game";
inline constexpr std::string_view kOriginOriginal131 = "original-1.31";

// Table names and blob names of version 1.
inline constexpr std::array<std::string_view, 7> kRemakeTableNames{"colony", "planet", "star", "leader",
                                                                   "player", "ship",   "event"};
inline constexpr std::string_view kBlobOriginalHeader = "original-header";
inline constexpr std::string_view kBlobOriginalTail = "original-tail";

// Stable identifiers (to_string); they appear in the JSON output of openmoo2-tool.
enum class RemakeErrorCode : std::uint8_t {
    io,               // the file could not be read or written
    not_remake_save,  // the magic is missing
    newer_format,     // a major version above the reader's
    truncated,        // a section or field runs past the end of the file
    checksum,         // the SHA-256 does not match: the file is damaged
    bad_structure,    // META not first, SUMS not last or missing, bytes after SUMS, a section twice
    unknown_section,  // a critical section this reader does not know
    bad_value,        // a bad key, number, name, text or size in a section
    missing,          // a required section or key is absent
    newer_layout,     // a table's record layout above the reader's
    too_large,        // above one of the limits
    does_not_fit,     // converting: the game does not fit the original's (or the simulation's) limits
};
// Whether a journal surely still holds every order of its game. A save drops the oldest orders of a very long game and
// says so nowhere; false therefore means "perhaps not". Who concludes something from an order that is NOT in the
// journal has to ask here first.
[[nodiscard]] bool journal_is_whole(const std::vector<std::string>& journal) noexcept;

// Why a Modern save is refused.
[[nodiscard]] std::string_view to_string(RemakeErrorCode code) noexcept;

struct RemakeError {
    RemakeErrorCode code = RemakeErrorCode::io;
    std::string file{};
    std::uint64_t offset = 0;  // byte offset in the file (0 when not tied to one)
    std::string message{};     // complete text: file, section, field and the values involved
};

// META: who wrote the game and with which rules.
struct RemakeMeta {
    std::string remake_version{};  // "major.minor.patch" of the writer
    std::string ruleset{std::string{kClassicRulesetId}};
    std::vector<std::string> overlays{};
    std::vector<std::string> options{};
    std::vector<RemakeMod> mods{};
    int moved_settings = 0;    // personal settings `options` speaks for (`moved-settings`, sidecar.hpp)
    std::string rules_hash{};  // 64 lower-case hex digits, empty = not recorded (an import without a sidecar)
    bool own_rules = false;    // saved with rule tables that are not the program's own (#936)
    std::string origin{std::string{kOriginNewGame}};
    std::string origin_sha256{};  // SHA-256 of the imported file, empty for new games
    std::vector<std::pair<std::string, std::string>> unknown{};
    friend bool operator==(const RemakeMeta&, const RemakeMeta&) = default;
};

// The highest record layout this program knows: 2 for the star, player, colony and ship tables (records for 13 empires,
// docs/design/more-empires.md), 1 for the others.
inline constexpr std::uint16_t kWideRecordLayout = 2;

// One record table: slot count = records.size() / record_size.
struct RemakeTable {
    std::string name{};
    std::uint16_t layout = 1;
    std::uint32_t record_size = 0;
    std::uint32_t count = 0;
    Bytes records{};
    [[nodiscard]] std::size_t slots() const noexcept { return record_size == 0 ? 0 : records.size() / record_size; }
    friend bool operator==(const RemakeTable&, const RemakeTable&) = default;
};

struct RemakeBlob {
    std::string name{};
    Bytes bytes{};
    friend bool operator==(const RemakeBlob&, const RemakeBlob&) = default;
};

// A Modern save in memory.
struct RemakeSave {
    std::uint16_t format_major = kRemakeFormatMajor;
    std::uint16_t format_minor = kRemakeFormatMinor;
    RemakeMeta meta{};
    // GAME
    std::uint32_t stardate_x10 = 35000;
    std::uint8_t save_slot = 0;
    std::string description{};           // UTF-8
    std::string invader_prices{};        // the invaders' tables (is_invader_prices), empty = the rule values (#223)
    std::uint32_t turn_calculation = 0;  // `turns`: Sidecar::turn_calculation
    std::optional<DataLanguage> names_language{};  // `names`: Sidecar::names_language
    bool names_unknown = false;                    // the same with the word `unknown`
    std::vector<std::pair<std::string, std::string>> game_unknown{};
    // RAND
    std::string generator{std::string{kRemakeGenerator}};
    std::uint32_t rng_state = 0;
    std::vector<std::pair<std::string, std::string>> rand_unknown{};
    std::vector<RemakeTable> tables{};
    std::vector<RemakeBlob> blobs{};
    std::vector<std::string> journal{};         // "<stardate x 10> <command text>", oldest first
    std::vector<std::string> message_log{};     // `mlog`: one line per message of the message log (#293), oldest first
    std::vector<std::string> map_notes{};       // `note`: the players' notes on the map (#304)
    std::vector<std::string> build_waits{};     // `bwai`: what waits outside the build queues (#295), a line per colony
    std::vector<std::string> scouts{};          // `xplr`: the exploring ships (#301), a line per ship
    std::vector<std::string> statistics{};      // `stat`: the record of each person's empire (#2416)
    std::vector<std::string> person_numbers{};  // `nums`: the numbers of people at other computers (#1722)
    std::vector<std::string> net_seats{};       // `seat`: who sits at another computer, and unread news (#2766)
    std::vector<std::string> windows{};         // `wind`: the windows after the turn that still wait (#554)
    std::vector<std::string> before_orders{};   // `gone`: what the orders of this turn changed at once (#1617)
    std::vector<std::string> turn{};  // `TURN`: the turn that waits in the middle (#439), a line per step of it
    // A game of a campaign (#620, docs/design/campaign.md section 10): the run (`CAMP`) and the map (`MISN`), a line
    // per step, and the author's files (`CDEF`). All three or none; what they mean is the reader's (campaign/run.hpp).
    std::vector<std::string> campaign_run{};
    std::vector<std::string> campaign_map{};
    std::vector<std::string> campaign_briefing{};  // `brif`: what its briefing was told with (#2365)
    std::vector<std::string> campaign_more{};      // `camx`: who was hired, the messages of its start (#2702)
    std::vector<std::string> campaign_came{};      // `came`: the ships from an earlier map (#2885)
    std::vector<std::string> campaign_pick{};      // `pick`: leaders and ships marked for this map
    std::vector<std::string> campaign_card{};      // `card`: what the card at its end tells of each map (#2929)
    Bytes campaign_files{};
    // The scripts of mods (#2801, docs/design/mods.md section 9): their files (`MDEF`) and how they stand, in lines
    // (`MSCR`). Both or none; what they mean is the reader's (mods/script.hpp). A program that does not know them
    // refuses the save: it would play on without them and nobody would know.
    Bytes mod_files{};
    std::vector<std::string> mod_scripts{};
    // `ROOM`: the slots of the colony and ship tables, only when they are not the original's (#1382). The tables say it
    // as well; the section is there because a program that does not know such games has to refuse them.
    struct Room {
        std::uint32_t colonies = 0, ships = 0;
        friend bool operator==(const Room&, const Room&) = default;
    };
    std::optional<Room> room{};
    // `SIZE`: width, height and whole-map scale of a galaxy larger than the programs until 2026-12-27 take (#1683). The
    // original's tail says them as well; the section is there because such a program has to refuse the game.
    struct MapSize {
        std::uint32_t width = 0, height = 0, scale = 0;
        friend bool operator==(const MapSize&, const MapSize&) = default;
    };
    std::optional<MapSize> map_size{};
    // `WIDE`: numbers above what the original's fields hold (#1777). The records say them as well; the section is there
    // because a program from before it would read them wrong and has to refuse the game.
    struct WideNumbers {
        std::uint32_t supernova = 0;  // research a star about to explode still needs (sim::work_left, #1791)
        friend bool operator==(const WideNumbers&, const WideNumbers&) = default;
    };
    std::optional<WideNumbers> wide_numbers{};
    // `RULE`: the numbers of the rule tables this game has changed (docs/design/mods.md section 7), empty = none. A
    // program that does not know the section refuses the save: it would play the game by other rules.
    RuleChangeLines rule_changes{};
    Bytes wide_tail{};  // `EMPS`: a game for 13 empires, the rest of SaveFile::wide_tail
    Bytes replay{};     // `rply`: what the game keeps to be watched again (#300), opaque here
    std::vector<RemakeSection> unknown_sections{};
    bool from_newer = false;  // minor version above the reader's: the caller warns

    [[nodiscard]] const RemakeTable* table(std::string_view name) const noexcept;
    [[nodiscard]] const RemakeBlob* blob(std::string_view name) const noexcept;
    friend bool operator==(const RemakeSave&, const RemakeSave&) = default;
};

// True when `data` starts with the magic (no other check).
[[nodiscard]] bool is_remake_save(std::span<const std::uint8_t> data) noexcept;
// The SHA-256 a Remake save carries in its last section, about everything before that section: read only, not
// compared. Nothing when the bytes are no Remake save or do not end with it.
inline constexpr std::size_t kRemakeSumsSize = 40;  // of that section
[[nodiscard]] std::optional<Sha256Digest> remake_save_sum(std::span<const std::uint8_t> data);

// Limits of the reader.
struct RemakeReadOptions {
    // Off only for the fuzz target, so it can reach the sections behind the checksum.
    bool check_integrity = true;
};
// Parses a Modern save from memory or from a file.
[[nodiscard]] Expected<RemakeSave, RemakeError> parse_remake_save(std::span<const std::uint8_t> data,
                                                                  std::string_view name = "<memory>",
                                                                  RemakeReadOptions options = {});
// Validates like the parser (a value that would not parse back is an error) and writes the canonical file (sections in
// the writer's order, unknown sections after the known ones, the SHA-256 at the end). Always the newest version.
// A line of the message log or of the notes that is no text is left out and named in the log: it costs no save (#1264).
[[nodiscard]] Expected<Bytes, RemakeError> serialize_remake_save(const RemakeSave& save,
                                                                 std::string_view name = "<memory>");

// Import (docs/design/remake-save.md "Import"): a parsed original save (any 1.31-layout file long enough for the event
// table) and the settings of its trusted sidecar (none: base rule set, no options). `origin_sha256` is the SHA-256 of
// the file read (empty for a game that never was a file, e.g. a new game: origin new-game).
// For a save in the original's format that the Remake takes over, before anything else reads it: the original writes a
// number of its own where the Remake marks the work at a supernova as a large one (sim::long_work, #1791). Nobody reads
// that number, so it goes.
void drop_false_wide_marks(SaveFile& save);
[[nodiscard]] Expected<RemakeSave, RemakeError> from_original_save(const SaveFile& save,
                                                                   const std::optional<Sidecar>& settings,
                                                                   std::string_view origin,
                                                                   std::string_view origin_sha256,
                                                                   std::string_view name = "<save>");
// Export: the original's file of a Remake save that fits the original's limits (does_not_fit names what does not).
// For an import that was not changed the bytes equal the imported file.
[[nodiscard]] Expected<SaveFile, RemakeError> to_original_save(const RemakeSave& save,
                                                               std::string_view name = "<save>");
// The game a Remake save holds, as the program plays it: as to_original_save, but the star and planet tables may have
// more slots (a larger Remake galaxy, #163; at most kMaxGameStarSlots stars and five planets per star slot), and the
// star, player, colony and ship tables may have record layout 2 (13 empires, #434; all four of them, with the section
// EMPS). Such a SaveFile exists in memory only: check_original_layout() refuses it.
[[nodiscard]] Expected<SaveFile, RemakeError> to_game_save(const RemakeSave& save, std::string_view name = "<save>");
// The sidecar that carries a Remake game's settings next to an exported original file (mode modern; save_sha256 is set
// when it is written).
[[nodiscard]] Sidecar remake_settings_sidecar(const RemakeSave& save);

[[nodiscard]] Expected<RemakeSave, RemakeError> read_remake_save_file(const std::filesystem::path& path);
// Through a temporary file in the same folder that replaces `path` at the end. Returns the number of bytes written;
// `written` (when given) gets them.
[[nodiscard]] Expected<std::uint64_t, RemakeError> write_remake_save_file(const std::filesystem::path& path,
                                                                          const RemakeSave& save,
                                                                          Bytes* written = nullptr);

}  // namespace openmoo2::save
