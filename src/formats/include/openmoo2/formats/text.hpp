// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Text and record tables of the LBX archives. Spec: docs/re/formats/lbx-text.md (verified over the 1.31 installs);
// Python reference original/tools/lbxtext.py. All reads are bounds checked, all errors are values (Expected).
//
// Table entry: u16 count, u16 record size, count * size bytes (exactly the entry size). Text is plain bytes up to the
// first NUL; the bytes after the NUL are stale leftovers of the archive tool and are kept (readers stop at the NUL).
// Placeholder substitution (codes 0x80-0x95) is game logic and not done here: tokenize() only names the codes.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"

namespace openmoo2::formats {

// Stable identifiers (to_string); they appear in the JSON output of openmoo2-tool.
enum class TextErrorCode : std::uint8_t {
    too_short,    // fewer bytes than the 4-byte table header
    not_a_table,  // count or record size zero, or 4 + count * size differs from the entry size
    bad_layout,   // the entry is a table but not of the expected shape (e.g. a string block with count != 1)
    bad_index,    // record, string or slot number out of range
    bad_name,     // an archive name that is not a text archive
};
// What the text readers refuse.
[[nodiscard]] std::string_view to_string(TextErrorCode code) noexcept;

struct TextError {
    TextErrorCode code = TextErrorCode::too_short;
    std::string name{};        // entry name as given by the caller, e.g. "ESTRINGS.LBX:0"
    std::uint64_t offset = 0;  // byte offset in the entry where the problem was found
    std::string message{};     // complete text: name, offset and the values involved
};

inline constexpr std::size_t kTableHeaderSize = 4;
inline constexpr std::size_t kDiplomacyRecordSize = 5202;  // 2 header bytes + 26 slots
inline constexpr std::size_t kDiplomacyHeaderSize = 2;
inline constexpr std::size_t kDiplomacySlotSize = 200;
inline constexpr std::size_t kDiplomacySlotCount = 26;
inline constexpr std::size_t kNamedRecordNameSize = 63;  // MSGENG / ENGMSG: identifier, then the text

// A table entry; `payload` points into the entry given to parse_text_table() (keep that alive).
struct TextTable {
    std::uint16_t count = 0;
    std::uint16_t record_size = 0;
    std::span<const std::uint8_t> payload{};  // exactly count * record_size bytes

    [[nodiscard]] std::span<const std::uint8_t> record(std::size_t index) const noexcept;  // empty when out of range
};

// A table: count, record size, records; the sizes must fit exactly.
[[nodiscard]] Expected<TextTable, TextError> parse_text_table(std::span<const std::uint8_t> entry,
                                                              std::string_view name = "<entry>");

// NUL terminated strings back to back. A trailing run of padding NULs gives no extra strings, and a last string
// without its terminating NUL is dropped (the game finds strings by scanning for NULs).
[[nodiscard]] std::vector<std::string> packed_strings(std::span<const std::uint8_t> payload);

// The first NUL terminated string of every record (all of the record when it holds no NUL).
[[nodiscard]] std::vector<std::string> record_strings(const TextTable& table);
// The first string of one record.
[[nodiscard]] Expected<std::string, TextError> record_string(const TextTable& table, std::size_t index,
                                                             std::string_view name = "<entry>");

// ---- string tables addressed by number (E, H and R strings) ------------------------------------------------------

// The game's string archives and languages.
enum class StringTableKind : std::uint8_t { e_strings, h_strings, r_strings };
enum class Language : std::uint8_t { english = 0, german = 1, french = 2, spanish = 3, italian = 4, polish = 5 };

// Archive stem (upper case, no extension) of a global string table for a language; H strings of Polish fall back to
// English as the game does. Any language number above 5 is an error.
[[nodiscard]] Expected<std::string, TextError> string_archive_name(StringTableKind kind, unsigned language);

// Entry 0 of such an archive: `count 1`, one big record of NUL separated strings. The code addresses a string by its
// number, never by name.
class StringTable {
public:
    std::vector<std::string> strings{};
    std::uint16_t block_size = 0;  // size of the packed block (the game checks it per language)

    [[nodiscard]] std::size_t size() const noexcept { return strings.size(); }
    [[nodiscard]] Expected<std::string_view, TextError> at(std::size_t number) const;
};

// The packed strings of a one-record table.
[[nodiscard]] Expected<StringTable, TextError> parse_string_table(std::span<const std::uint8_t> entry,
                                                                  std::string_view name = "<entry>");

// ---- message files and diplomacy entries ------------------------------------------------------------------------

// A message entry (JIMTEXT, EVENTMS?, ...): `count 1`, the record is one string.
[[nodiscard]] Expected<std::string, TextError> parse_message(std::span<const std::uint8_t> entry,
                                                             std::string_view name = "<entry>");

// A diplomacy entry: a set of alternative wordings of one message. Header byte 1 is the number of used slots (the
// used slots are contiguous from slot 0), header byte 0 the mood: 1 friendly words, 0 hostile
// ones, which chooses the music of an audience (docs/re/game-audio.md "Diplomacy theme"). The game draws one slot at
// random; the remake does that in the simulation, not here.
struct DiplomacyEntry {
    std::uint8_t flag = 0;
    std::uint8_t used_slots = 0;
    std::vector<std::string> slots{};  // all 26 slots (unused ones are empty)

    [[nodiscard]] std::size_t non_empty() const noexcept;
};
// A diplomacy entry's flags and sentence slots.
[[nodiscard]] Expected<DiplomacyEntry, TextError> parse_diplomacy(std::span<const std::uint8_t> entry,
                                                                  std::string_view name = "<entry>");

// MSGENG (384 x 1063) and ENGMSG (20 records): 63-byte identifier + text.
struct NamedRecord {
    std::string name{};
    std::string text{};
};
// Records that are a name followed by a text.
[[nodiscard]] Expected<std::vector<NamedRecord>, TextError> parse_named_records(
    const TextTable& table, std::size_t name_size = kNamedRecordNameSize, std::string_view name = "<entry>");

// ---- layout classification (which archive holds what) ------------------------------------------------------------

// How an entry of a text archive is laid out.
enum class LayoutKind : std::uint8_t {
    empty,
    other,  // not a text archive
    packed_noheader,
    binary,
    packed,
    diplomacy,
    message,
    records_text,
    records_mixed,
    records_binary,
};
// "empty", "other", "packed-noheader", "binary", "packed", "diplomacy", "message", "records-text", "records-mixed",
// "records-binary" (the names of original/tools/lbxtext.py).
[[nodiscard]] std::string_view to_string(LayoutKind kind) noexcept;

struct EntryLayout {
    LayoutKind kind = LayoutKind::other;
    bool has_table = false;
    std::uint16_t count = 0;
    std::uint16_t record_size = 0;
    std::size_t strings = 0;               // packed kinds
    std::size_t max_len = 0;               // packed kinds, message, records-text
    std::size_t padding = 0;               // packed: trailing NULs of the block
    std::size_t slots_used = 0;            // diplomacy: non-empty slots
    std::array<std::uint8_t, 2> header{};  // diplomacy
    std::size_t non_empty = 0;             // records-*
    bool message_empty = false;            // message
};

// True for the archives that hold text or rule records; `stem` is the upper case archive name without extension.
[[nodiscard]] bool is_text_archive(std::string_view stem) noexcept;
[[nodiscard]] EntryLayout classify_entry(std::string_view stem, std::span<const std::uint8_t> entry);
// All strings of an entry in layout order (packed strings, first string of every record, non-empty diplomacy slots).
[[nodiscard]] std::vector<std::string> entry_strings(std::string_view stem, std::span<const std::uint8_t> entry);

// ---- control codes ----------------------------------------------------------------------------------------------

inline constexpr std::uint8_t kPlaceholderFirst = 0x80;
inline constexpr std::uint8_t kPlaceholderLast = 0x95;

// Parts of a text: plain letters and codes.
enum class TokenKind : std::uint8_t {
    literal,      // a run of bytes 0x20-0x7F
    control,      // one byte below 0x20 (line break, hyphenation point, ...)
    placeholder,  // one byte 0x80-0x95: replaced by the game before printing (leader, race, star name, number, ...)
    high,         // one byte above 0x95 (not seen in the 1.31 files)
};
struct TextToken {
    TokenKind kind = TokenKind::literal;
    std::uint8_t code = 0;  // control, placeholder, high
    std::string text{};     // literal
};
[[nodiscard]] std::vector<TextToken> tokenize(std::string_view text);
// Number of control, placeholder and high bytes of a string.
[[nodiscard]] std::size_t count_codes(std::string_view text) noexcept;
// Printable ASCII kept, everything else as \xNN, a backslash as two backslashes.
[[nodiscard]] std::string escape_text(std::string_view text);

}  // namespace openmoo2::formats
