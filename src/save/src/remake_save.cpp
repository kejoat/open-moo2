// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake save container (#157): the reader (heads and checksum first, then each section), the writer, the
// conversion from and to the original's layout, and the file helpers. Format: docs/design/remake-save.md.
#include "openmoo2/save/remake_save.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <initializer_list>
#include <limits>
#include <system_error>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"
#include "openmoo2/sim/remembered_rules.hpp"

namespace openmoo2::save {
namespace {

using Span = std::span<const std::uint8_t>;
using Pairs = std::vector<std::pair<std::string, std::string>>;

constexpr std::size_t kStartSize = kRemakeMagic.size() + 4;  // magic + major + minor
constexpr std::size_t kSectionHead = 8;                      // tag + u32 length
constexpr std::size_t kMaxNameSize = 32;
constexpr std::size_t kMaxSections = 1000;  // a game has about 30; the rest is room for newer programs
constexpr std::size_t kMaxUnknownSections = kMaxSections - 100;  // so that our own have room beside them

// Offsets of the parts of a 1.31 file that are not in save.hpp.
constexpr std::size_t kStardateOffset = 0x29;  // u32 (save.hpp's header field is its low half)
constexpr std::size_t kSaveSlotOffset = 0x43;
constexpr std::size_t kRngOffset = 0x257;
constexpr std::size_t kColonyCountOffset = 0x25B;
constexpr std::size_t kDescriptionOffset = 0x04;
constexpr std::size_t kDescriptionSize = 37;
constexpr std::size_t kLeaderOffset = kStarGapOffset;
constexpr std::string_view kNamesUnknown = "unknown";  // in GAME `names`, in the place of a language
constexpr std::size_t kLeaderSize = 0x3B;
constexpr std::size_t kLeaderSlots = 67;
constexpr std::size_t kEventOffset = 0x31FDA;
constexpr std::size_t kEventSize = 9;
constexpr std::size_t kEventSlots = 36;
constexpr std::size_t kEventEnd = kEventOffset + kEventSize * kEventSlots;

// Where each table of version 1 sits in a 1.31 file. count_at = offset of its u16 count field (0 = none: count =
// slots). wide_size = the record size of layout 2 (13 empires), 0 = there is only layout 1; the ship's keeps its size
// and differs in the codes of the owners that are no empire.
struct OriginalTable {
    std::string_view name;
    std::size_t record_size;
    std::size_t slots;
    std::size_t offset;
    std::size_t count_at;
    std::size_t wide_size = 0;
    // The record size of a layout; 0 = this program does not know the layout.
    [[nodiscard]] constexpr std::size_t size_of(std::uint16_t layout) const noexcept {
        return layout == 1 ? record_size : layout == kWideRecordLayout ? wide_size : 0;
    }
};
constexpr std::array<OriginalTable, 7> kOriginalTables{{
    {"colony", kColonySize, kColonySlots, kColonyOffset, kColonyCountOffset, sim::wide::kColony},
    {"planet", kPlanetSize, kPlanetSlots, kPlanetOffset, kPlanetCountOffset},
    {"star", kStarSize, kStarSlots, kStarOffset, kStarCountOffset, sim::wide::kStar},
    {"leader", kLeaderSize, kLeaderSlots, kLeaderOffset, 0},
    {"player", kPlayerSize, kPlayerSlots, kPlayerOffset, kPlayerCountOffset, sim::wide::kPlayer},
    {"ship", kShipSize, kShipSlots, kShipOffset, kShipCountOffset, kShipSize},
    {"event", kEventSize, kEventSlots, kEventOffset, 0},
}};
static_assert(kRemakeTableNames.size() == kOriginalTables.size());

// Slots of a table in a layout: the star and planet tables grow with a larger galaxy, the player table with 13 empires,
// the colony and ship tables in a game with more room.
// The last lines of campaign/run, each in a part of its own, in their order.
struct RunPart {
    std::string_view tag, key, what;
};
constexpr std::array<RunPart, 3> kRunParts{{{"PRIZ", "prizes ", "the count of the campaign's ships that nobody builds"},
                                            {"FILE", "file ", "the number of the campaign's file"},
                                            {"AGIN", "again ", "the number of the campaign's run"}}};

std::size_t table_slots(const OriginalTable& t, const SaveLayout& layout) {
    if (t.name == "star") {
        return layout.star_slots;
    }
    if (t.name == "planet") {
        return layout.planet_slots;
    }
    if (t.name == "player") {
        return layout.player_slots();
    }
    if (t.name == "colony") {
        return layout.colony_slots;
    }
    if (t.name == "ship") {
        return layout.ship_slots;
    }
    return t.slots;
}

// The record layout of a table in a game's layout.
std::uint16_t record_layout(const OriginalTable& t, const SaveLayout& layout) {
    return layout.wide && t.wide_size != 0 ? kWideRecordLayout : std::uint16_t{1};
}

// The table of that name; nullptr = not part of this format.
const OriginalTable* original_table(std::string_view name) {
    const auto it = std::ranges::find(kOriginalTables, name, &OriginalTable::name);
    return it == kOriginalTables.end() ? nullptr : &*it;
}

// Every refusal of this file is made here. The log gets the detail up to a quoted text (it can be a name from the
// game).
RemakeError make_error(RemakeErrorCode code, std::string_view file, std::uint64_t offset, std::string detail) {
    OPENMOO2_LOG_DEBUG(
        "save", "{} refused ({}) at offset 0x{:X}: {}", log::untrusted(file), to_string(code), offset,
        log::untrusted(std::string_view{detail}.substr(0, std::min(detail.find(" '"), detail.find(" \"")))));
    return {.code = code,
            .file = std::string{file},
            .offset = offset,
            .message = offset == 0 ? std::format("{}: {}", file, detail)
                                   : std::format("{}: offset 0x{:X}: {}", file, offset, detail)};
}

// Little-endian access; unchecked, the callers have checked the lengths.
std::uint16_t get16(Span b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8));
}
std::uint32_t get32(Span b, std::size_t at) {
    return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8) |
           (static_cast<std::uint32_t>(b[at + 2]) << 16) | (static_cast<std::uint32_t>(b[at + 3]) << 24);
}
void put16(Bytes& b, std::size_t at, std::uint16_t v) {
    b[at] = static_cast<std::uint8_t>(v & 0xFFU);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8);
}
void put32(Bytes& b, std::size_t at, std::uint32_t v) {
    for (std::size_t i = 0; i < 4; ++i) {
        b[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
    }
}
void append16(Bytes& b, std::uint16_t v) {
    b.push_back(static_cast<std::uint8_t>(v & 0xFFU));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
}
void append32(Bytes& b, std::uint32_t v) {
    for (std::size_t i = 0; i < 4; ++i) {
        b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
}

// What may stand in a text section: keys, names, table names, hashes, versions and the kinds of lines.
bool is_key(std::string_view s) {
    return !s.empty() && s.size() <= 64 &&
           std::ranges::all_of(s, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}
bool is_name(std::string_view s) {
    return !s.empty() && s.size() <= 64 && std::ranges::all_of(s, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
    });
}
bool is_table_name(std::string_view s) {
    return !s.empty() && s.size() <= kMaxNameSize && is_key(s);
}
bool is_hash(std::string_view s) {
    return s.size() == 64 &&
           std::ranges::all_of(s, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}
bool is_version(std::string_view s) {
    int parts = 0;
    std::size_t i = 0;
    while (i <= s.size()) {
        const std::size_t dot = std::min(s.find('.', i), s.size());
        unsigned value = 0;
        const auto part = s.substr(i, dot - i);
        const auto [end, ec] = std::from_chars(part.data(), part.data() + part.size(), value);
        if (part.empty() || part.size() > 9 || ec != std::errc{} || end != part.data() + part.size()) {
            return false;
        }
        ++parts;
        i = dot + 1;
    }
    return parts == 3;
}
bool is_journal_line(std::string_view s) {
    return !s.empty() && s.size() <= kSidecarCommandMax &&
           std::ranges::all_of(s, [](char ch) { return ch >= 0x20 && ch <= 0x7E; });
}
constexpr std::size_t kLogLineMax = 1024;
bool is_wait_line(std::string_view s) {
    return !s.empty() && s.size() <= kRemakeMaxLine &&
           std::ranges::all_of(s, [](char c) { return c >= 0x20 && c < 0x7F; });
}
bool is_log_line(std::string_view s) {
    return !s.empty() && s.size() <= kLogLineMax &&
           std::ranges::all_of(s, [](char ch) { return static_cast<unsigned char>(ch) >= 0x20 && ch != 0x7F; });
}
bool is_tag_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ';
}
bool is_critical(const std::array<char, 4>& tag) {
    return tag[0] >= 'A' && tag[0] <= 'Z';
}
std::string tag_text(const std::array<char, 4>& tag) {
    return {tag.begin(), tag.end()};
}

// Strict UTF-8 (no overlong forms, no surrogates, at most U+10FFFF). Returns the code points or nullopt.
std::optional<std::vector<std::uint32_t>> decode_utf8(std::string_view s) {
    std::vector<std::uint32_t> out;
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<std::uint8_t>(s[i]);
        std::size_t n = 0;
        std::uint32_t cp = 0;
        std::uint32_t min = 0;
        if (c < 0x80) {
            n = 1;
            cp = c;
        } else if ((c & 0xE0U) == 0xC0U) {
            n = 2;
            cp = c & 0x1FU;
            min = 0x80;
        } else if ((c & 0xF0U) == 0xE0U) {
            n = 3;
            cp = c & 0x0FU;
            min = 0x800;
        } else if ((c & 0xF8U) == 0xF0U) {
            n = 4;
            cp = c & 0x07U;
            min = 0x10000;
        } else {
            return std::nullopt;
        }
        if (i + n > s.size()) {
            return std::nullopt;
        }
        for (std::size_t k = 1; k < n; ++k) {
            const auto cc = static_cast<std::uint8_t>(s[i + k]);
            if ((cc & 0xC0U) != 0x80U) {
                return std::nullopt;
            }
            cp = (cp << 6) | (cc & 0x3FU);
        }
        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
            return std::nullopt;
        }
        out.push_back(cp);
        i += n;
    }
    return out;
}

// The original's texts are Latin-1, the Remake save's are UTF-8.
std::string latin1_to_utf8(std::string_view latin1) {
    std::string out;
    for (const char ch : latin1) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x80) {
            out += ch;
        } else {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

// The name of a save as the text value it becomes: a line break, which only a damaged or edited original has, is a
// blank. Else the game could never be saved in the Remake's format.
std::string on_one_line(std::string text) {
    std::ranges::replace_if(text, [](char c) { return c == '\n' || c == '\r'; }, ' ');
    return text;
}

// A text value is valid UTF-8 without line breaks or NUL, at most one line long.
bool is_text_value(std::string_view s) {
    return s.size() < kRemakeMaxLine && s.find_first_of(std::string_view{"\n\r\0", 3}) == std::string_view::npos &&
           decode_utf8(s).has_value();
}

// Unsigned decimal of at most ten digits that fits T; false leaves `out` alone.
template <class T>
bool parse_number(std::string_view s, T& out) {
    if (s.empty() || s.size() > 10 || !std::ranges::all_of(s, [](char c) { return c >= '0' && c <= '9'; })) {
        return false;
    }
    std::uint64_t v = 0;
    std::from_chars(s.data(), s.data() + s.size(), v);
    if (v > std::numeric_limits<T>::max()) {
        return false;
    }
    out = static_cast<T>(v);
    return true;
}

// ---- reading ----

// One section of the file as found by the first pass.
struct Section {
    std::array<char, 4> tag{};
    std::size_t at = 0;  // offset of the tag
    Span payload{};
};

// Reads one file; each section method returns the error or nullopt.
class Parser {
public:
    Parser(Span data, std::string_view name, RemakeReadOptions options) : data_(data), name_(name), opt_(options) {}

    Expected<RemakeSave, RemakeError> run() {
        if (data_.size() > kRemakeMaxFileSize) {
            return fail(RemakeErrorCode::too_large, 0,
                        std::format("{} bytes, a Remake save holds at most {}", data_.size(), kRemakeMaxFileSize));
        }
        if (!is_remake_save(data_)) {
            return fail(RemakeErrorCode::not_remake_save, 0, "not a Remake save (the OPENMOO2-SAVE magic is missing)");
        }
        if (data_.size() < kStartSize) {
            return fail(RemakeErrorCode::truncated, 0,
                        std::format("the file ends after {} bytes, inside the version field", data_.size()));
        }
        // The version: a newer major one is refused, a newer minor one is read as far as known.
        out_.format_major = get16(data_, kRemakeMagic.size());
        out_.format_minor = get16(data_, kRemakeMagic.size() + 2);
        if (out_.format_major == 0) {
            return fail(RemakeErrorCode::bad_value, kRemakeMagic.size(), "format major version 0 does not exist");
        }
        if (out_.format_major > kRemakeFormatMajor) {
            return fail(RemakeErrorCode::newer_format, kRemakeMagic.size(),
                        std::format("written by a newer OpenMOO2 (format {}.{}); this program reads format {}.x: "
                                    "update OpenMOO2 to load it",
                                    out_.format_major, out_.format_minor, kRemakeFormatMajor));
        }
        out_.from_newer = out_.format_minor > kRemakeFormatMinor;
        if (auto e = split()) {
            return Unexpected{*e};
        }
        for (const Section& s : sections_) {
            if (auto e = section(s)) {
                return Unexpected{*e};
            }
        }
        // META was checked as the first section; these two must be there as well.
        const std::pair<bool, std::string_view> required[] = {{seen_game_, "GAME"}, {seen_rand_, "RAND"}};
        for (const auto& [seen, tag] : required) {
            if (!seen) {
                return fail(RemakeErrorCode::missing, 0, std::format("the required section {} is missing", tag));
            }
        }
        OPENMOO2_LOG_DEBUG("save",
                           "{}: Remake save format {}.{}, {} bytes: {} tables, {} blocks, {} journal lines, {} log "
                           "lines, {} unknown sections kept",
                           log::untrusted(name_), out_.format_major, out_.format_minor, data_.size(),
                           out_.tables.size(), out_.blobs.size(), out_.journal.size(), out_.message_log.size(),
                           out_.unknown_sections.size());
        return std::move(out_);
    }

private:
    Unexpected<RemakeError> fail(RemakeErrorCode code, std::uint64_t at, std::string detail) const {
        return Unexpected{make_error(code, name_, at, std::move(detail))};
    }
    std::optional<RemakeError> err(RemakeErrorCode code, std::uint64_t at, std::string detail) const {
        return make_error(code, name_, at, std::move(detail));
    }

    // Pass 1: the section heads, the place of SUMS and the checksum, before any content is interpreted (a damaged file
    // is reported as damaged, not as whatever field the damage happened to hit).
    std::optional<RemakeError> split() {
        std::size_t pos = kStartSize;
        bool sums = false;
        while (pos < data_.size()) {
            if (data_.size() - pos < kSectionHead) {
                return err(RemakeErrorCode::truncated, pos,
                           std::format("a section head needs {} bytes, {} are left", kSectionHead, data_.size() - pos));
            }
            Section s;
            s.at = pos;
            std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(pos), 4, s.tag.begin());
            if (!std::ranges::all_of(s.tag, is_tag_char)) {
                return err(RemakeErrorCode::bad_value, pos,
                           std::format("section tag bytes {:02X} {:02X} {:02X} {:02X} are not letters, digits or "
                                       "spaces",
                                       static_cast<unsigned>(static_cast<unsigned char>(s.tag[0])),
                                       static_cast<unsigned>(static_cast<unsigned char>(s.tag[1])),
                                       static_cast<unsigned>(static_cast<unsigned char>(s.tag[2])),
                                       static_cast<unsigned>(static_cast<unsigned char>(s.tag[3]))));
            }
            const std::uint32_t len = get32(data_, pos + 4);
            if (len > data_.size() - pos - kSectionHead) {
                return err(RemakeErrorCode::truncated, pos,
                           std::format("section {} has {} bytes, the file has {} left", tag_text(s.tag), len,
                                       data_.size() - pos - kSectionHead));
            }
            s.payload = data_.subspan(pos + kSectionHead, len);
            const std::string tag = tag_text(s.tag);
            if (sections_.empty() && tag != "META") {
                return err(RemakeErrorCode::bad_structure, pos,
                           std::format("the first section is {}, it must be META", tag));
            }
            pos += kSectionHead + len;
            if (tag == "SUMS") {
                if (len != 32) {
                    return err(RemakeErrorCode::bad_value, s.at,
                               std::format("SUMS holds {} bytes, a SHA-256 has 32", len));
                }
                if (pos != data_.size()) {
                    return err(
                        RemakeErrorCode::bad_structure, pos,
                        std::format("{} bytes follow the SUMS section, which must be the last", data_.size() - pos));
                }
                if (opt_.check_integrity) {
                    Sha256 sha;
                    sha.update(data_.first(s.at));
                    const Sha256Digest digest = sha.finish();
                    if (!std::equal(digest.begin(), digest.end(), s.payload.begin())) {
                        return err(RemakeErrorCode::checksum, s.at,
                                   "the SHA-256 of the file does not match its SUMS section: the file is damaged");
                    }
                }
                sums = true;
                break;
            }
            if (sections_.size() == kMaxSections) {
                return err(RemakeErrorCode::too_large, s.at, std::format("more than {} sections", kMaxSections));
            }
            sections_.push_back(s);
        }
        if (!sums) {
            return err(RemakeErrorCode::truncated, data_.size(),
                       "the file ends without its SUMS section (cut short or not finished writing)");
        }
        return std::nullopt;
    }

    // `key value` lines of a text section.
    std::optional<RemakeError> lines(const Section& s, Pairs& out) const {
        if (s.payload.size() > kRemakeMaxTextSection) {
            return err(RemakeErrorCode::too_large, s.at,
                       std::format("text section {} has {} bytes, at most {}", tag_text(s.tag), s.payload.size(),
                                   kRemakeMaxTextSection));
        }
        const std::string_view text(reinterpret_cast<const char*>(s.payload.data()),  // NOLINT(*-reinterpret-cast)
                                    s.payload.size());
        std::size_t pos = 0;
        int line_no = 0;
        while (pos < text.size()) {
            const std::size_t eol = std::min(text.find('\n', pos), text.size());
            const std::string_view line = text.substr(pos, eol - pos);
            pos = eol + 1;
            ++line_no;
            if (line.empty()) {
                continue;
            }
            const std::size_t sp = line.find(' ');
            const std::string_view key = line.substr(0, sp);
            const std::string_view value = sp == std::string_view::npos ? std::string_view{} : line.substr(sp + 1);
            if (!is_key(key) || !is_text_value(value)) {
                return err(RemakeErrorCode::bad_value, s.at,
                           std::format("section {} line {}: not a \"key value\" line of UTF-8 text (key [a-z0-9-], "
                                       "at most {} bytes)",
                                       tag_text(s.tag), line_no, kRemakeMaxLine - 1));
            }
            out.emplace_back(std::string{key}, std::string{value});
        }
        return std::nullopt;
    }

    std::optional<RemakeError> once(const Section& s, bool& seen) const {
        if (seen) {
            return err(RemakeErrorCode::bad_structure, s.at, std::format("section {} appears twice", tag_text(s.tag)));
        }
        seen = true;
        return std::nullopt;
    }

    std::optional<RemakeError> section(const Section& s) {
        const std::string tag = tag_text(s.tag);
        OPENMOO2_LOG_TRACE("save", "section {} at offset 0x{:X}: {} bytes", tag, s.at, s.payload.size());
        // Capital first letter = critical: unknown ones are refused, unknown others are kept and written back.
        if (tag == "META") {
            if (auto e = once(s, seen_meta_)) {
                return e;
            }
            return meta(s);
        }
        if (tag == "GAME") {
            if (auto e = once(s, seen_game_)) {
                return e;
            }
            return game(s);
        }
        if (tag == "RAND") {
            if (auto e = once(s, seen_rand_)) {
                return e;
            }
            return rand(s);
        }
        if (tag == "TABL") {
            return table(s);
        }
        if (tag == "BLOB") {
            return blob(s);
        }
        if (tag == "jrnl") {
            if (auto e = once(s, seen_jrnl_)) {
                return e;
            }
            return journal(s);
        }
        if (tag == "mlog") {
            if (auto e = once(s, seen_mlog_)) {
                return e;
            }
            return message_log(s);
        }
        if (tag == "rply") {
            if (auto e = once(s, seen_rply_)) {
                return e;
            }
            out_.replay.assign(s.payload.begin(), s.payload.end());
            return std::nullopt;
        }
        if (tag == "note") {
            if (auto e = once(s, seen_note_)) {
                return e;
            }
            return map_notes(s);
        }
        if (tag == "bwai") {
            if (auto e = once(s, seen_bwai_)) {
                return e;
            }
            return build_waits(s);
        }
        if (tag == "xplr") {
            if (auto e = once(s, seen_xplr_)) {
                return e;
            }
            return scouts(s);
        }
        if (tag == "nums") {
            if (auto e = once(s, seen_nums_)) {
                return e;
            }
            return person_numbers(s);
        }
        if (tag == "seat") {
            if (auto e = once(s, seen_seat_)) {
                return e;
            }
            return campaign_lines(s, "people of a network game", out_.net_seats);
        }
        if (tag == "stat") {
            if (auto e = once(s, seen_stat_)) {
                return e;
            }
            return campaign_lines(s, "records of the empires", out_.statistics, kRemakeMaxStatistics);
        }
        if (tag == "wind") {
            if (auto e = once(s, seen_wind_)) {
                return e;
            }
            return windows(s);
        }
        if (tag == "gone") {
            if (auto e = once(s, seen_gone_)) {
                return e;
            }
            return campaign_lines(s, "orders of this turn", out_.before_orders);
        }
        if (tag == "brif") {
            if (auto e = once(s, seen_brif_)) {
                return e;
            }
            return campaign_lines(s, "the briefing of the campaign's map", out_.campaign_briefing);
        }
        if (tag == "pick") {
            if (auto e = once(s, seen_pick_)) {
                return e;
            }
            return campaign_lines(s, "the choice of leaders", out_.campaign_pick);
        }
        if (tag == "card") {
            if (auto e = once(s, seen_card_)) {
                return e;
            }
            return campaign_lines(s, "what the card of the campaign tells", out_.campaign_card);
        }
        if (tag == "came") {
            if (auto e = once(s, seen_came_)) {
                return e;
            }
            return campaign_lines(s, "the ships that came along to the campaign's map", out_.campaign_came);
        }
        if (tag == "camx") {
            if (auto e = once(s, seen_camx_)) {
                return e;
            }
            return campaign_lines(s, "what else belongs to the campaign's map", out_.campaign_more);
        }
        if (tag == "EMPS") {
            if (auto e = once(s, seen_emps_)) {
                return e;
            }
            out_.wide_tail.assign(s.payload.begin(), s.payload.end());
            return std::nullopt;
        }
        if (tag == "ROOM") {
            if (auto e = once(s, seen_room_)) {
                return e;
            }
            return room(s);
        }
        if (tag == "SIZE") {
            if (auto e = once(s, seen_size_)) {
                return e;
            }
            return map_size(s);
        }
        if (tag == "WIDE") {
            if (auto e = once(s, seen_wide_)) {
                return e;
            }
            return wide_numbers(s);
        }
        if (tag == "CAMP") {
            if (auto e = once(s, seen_camp_)) {
                return e;
            }
            return campaign_lines(s, "the campaign's run", out_.campaign_run, kRemakeMaxFleetSection);
        }
        if (const auto part = std::ranges::find(kRunParts, tag, &RunPart::tag); part != kRunParts.end()) {
            std::vector<std::string> number;  // one line
            if (auto e = campaign_lines(s, part->what, number)) {
                return e;
            }
            // Neither twice nor behind one that comes later.
            const bool there =
                !out_.campaign_run.empty() && std::any_of(part, kRunParts.end(), [this](const RunPart& p) {
                    return out_.campaign_run.back().starts_with(p.key);
                });
            if (number.size() != 1 || !number.front().starts_with(part->key) || out_.campaign_run.empty() || there) {
                return err(RemakeErrorCode::bad_value, s.at, std::format("{} stands there wrongly", part->what));
            }
            out_.campaign_run.push_back(std::move(number.front()));
            return std::nullopt;
        }
        if (tag == "MISN") {
            if (auto e = once(s, seen_misn_)) {
                return e;
            }
            return campaign_lines(s, "the campaign's map", out_.campaign_map, kRemakeMaxFleetSection);
        }
        if (tag == "CDEF") {
            if (auto e = once(s, seen_cdef_)) {
                return e;
            }
            if (s.payload.size() > kRemakeMaxCampaign) {
                return err(RemakeErrorCode::too_large, s.at,
                           std::format("a campaign of {} bytes, at most {}", s.payload.size(), kRemakeMaxCampaign));
            }
            out_.campaign_files.assign(s.payload.begin(), s.payload.end());
            return std::nullopt;
        }
        if (tag == "MDEF") {
            if (auto e = once(s, seen_mdef_)) {
                return e;
            }
            if (s.payload.size() > kRemakeMaxCampaign) {
                return err(
                    RemakeErrorCode::too_large, s.at,
                    std::format("scripts of mods of {} bytes, at most {}", s.payload.size(), kRemakeMaxCampaign));
            }
            out_.mod_files.assign(s.payload.begin(), s.payload.end());
            return std::nullopt;
        }
        if (tag == "MSCR") {
            if (auto e = once(s, seen_mscr_)) {
                return e;
            }
            return campaign_lines(s, "the scripts of mods", out_.mod_scripts);
        }
        if (tag == "TURN") {
            if (auto e = once(s, seen_turn_)) {
                return e;
            }
            return waiting_turn(s);
        }
        if (tag == "RULE") {
            if (auto e = once(s, seen_rule_)) {
                return e;
            }
            return rule_changes(s);
        }
        if (is_critical(s.tag)) {
            return err(RemakeErrorCode::unknown_section, s.at,
                       std::format("critical section {} is unknown to this program (format {}.{}): the game would be "
                                   "incomplete; update OpenMOO2",
                                   tag, kRemakeFormatMajor, kRemakeFormatMinor));
        }
        if (out_.unknown_sections.size() == kMaxUnknownSections) {  // what can be loaded can be saved again
            return err(RemakeErrorCode::too_large, s.at,
                       std::format("more than {} sections that are unknown here", kMaxUnknownSections));
        }
        OPENMOO2_LOG_DEBUG("save", "section {} is unknown here: its {} bytes are kept as they are", tag,
                           s.payload.size());
        out_.unknown_sections.push_back({.tag = s.tag, .payload = Bytes(s.payload.begin(), s.payload.end())});
        return std::nullopt;
    }

    // The errors of the key sections: a bad value, a key given twice, a required key missing.
    std::optional<RemakeError> bad_key(const Section& s, std::string_view key, std::string_view value,
                                       std::string_view what) const {
        return err(RemakeErrorCode::bad_value, s.at,
                   std::format("section {} key {}: {} \"{}\"", tag_text(s.tag), key, what, value));
    }
    std::optional<RemakeError> twice(const Section& s, std::string_view key, bool& seen) const {
        if (seen) {
            return err(RemakeErrorCode::bad_value, s.at,
                       std::format("section {}: key {} appears twice", tag_text(s.tag), key));
        }
        seen = true;
        return std::nullopt;
    }
    std::optional<RemakeError> missing_key(const Section& s, std::string_view key) const {
        return err(RemakeErrorCode::missing, s.at,
                   std::format("section {}: the required key {} is missing", tag_text(s.tag), key));
    }

    // META: program version, rule set and its options, mods and where the game came from.
    std::optional<RemakeError> meta(const Section& s) {
        Pairs pairs;
        if (auto e = lines(s, pairs)) {
            return e;
        }
        RemakeMeta& m = out_.meta;
        bool remake = false, ruleset = false, hash = false, own = false, origin = false, origin_hash = false,
             moved = false;
        for (const auto& [key, value] : pairs) {
            std::optional<RemakeError> e;
            if (key == "remake") {
                e = twice(s, key, remake);
                if (!e && !is_version(value)) {
                    e = bad_key(s, key, value, "invalid version (major.minor.patch)");
                }
                m.remake_version = value;
            } else if (key == "ruleset") {
                e = twice(s, key, ruleset);
                if (!e && !is_name(value)) {
                    e = bad_key(s, key, value, "invalid name");
                }
                m.ruleset = value;
            } else if (key == "overlay" || key == "option") {
                if (!is_name(value)) {
                    e = bad_key(s, key, value, "invalid name");
                }
                auto& names = key == "overlay" ? m.overlays : m.options;
                if (!e && names.size() == kMostRuleNames) {
                    e = err(RemakeErrorCode::too_large, s.at,
                            std::format("more than {} lines with the key {} in META", kMostRuleNames, key));
                }
                names.push_back(value);
            } else if (key == "mod") {
                auto mod = parse_mod_line(value);
                if (!mod) {
                    e = bad_key(s, key, value, "not \"<id> <version> <sha256>\"");
                }
                m.mods.push_back(std::move(mod).value_or(RemakeMod{}));
            } else if (key == "rules-hash" || key == "origin-sha256") {
                e = twice(s, key, key == "rules-hash" ? hash : origin_hash);
                if (!e && !is_hash(value)) {
                    e = bad_key(s, key, value, "invalid SHA-256 (64 lower-case hex digits)");
                }
                (key == "rules-hash" ? m.rules_hash : m.origin_sha256) = value;
            } else if (key == "own-rules") {
                e = twice(s, key, own);
                if (!e && value != "yes") {
                    e = bad_key(s, key, value, "not \"yes\"");
                }
                m.own_rules = true;
            } else if (key == "origin") {
                e = twice(s, key, origin);
                if (!e && !is_name(value)) {
                    e = bad_key(s, key, value, "invalid name");
                }
                m.origin = value;
            } else if (key == "moved-settings") {
                e = twice(s, key, moved);
                if (!e && (!parse_number(value, m.moved_settings) || m.moved_settings <= 0)) {
                    e = bad_key(s, key, value, "no number of settings");
                }
            } else {
                m.unknown.emplace_back(key, value);
            }
            if (e) {
                return e;
            }
        }
        if (!remake) {
            return missing_key(s, "remake");
        }
        if (!ruleset) {
            return missing_key(s, "ruleset");
        }
        if (!origin) {
            return missing_key(s, "origin");
        }
        return std::nullopt;
    }

    // GAME: stardate, save slot, description and the invaders' tables.
    std::optional<RemakeError> game(const Section& s) {
        Pairs pairs;
        if (auto e = lines(s, pairs)) {
            return e;
        }
        bool stardate = false, slot = false, description = false, invaders = false, turns = false, names = false;
        std::optional<std::uint32_t> turns_at, names_at;  // the stardate beside `turns` and `names`
        for (const auto& [key, value] : pairs) {
            std::optional<RemakeError> e;
            if (key == "stardate") {
                e = twice(s, key, stardate);
                if (!e && !parse_number(value, out_.stardate_x10)) {
                    e = bad_key(s, key, value, "not a number 0..4294967295");
                }
            } else if (key == "save-slot") {
                e = twice(s, key, slot);
                if (!e && !parse_number(value, out_.save_slot)) {
                    e = bad_key(s, key, value, "not a number 0..255");
                }
            } else if (key == "description") {
                e = twice(s, key, description);
                out_.description = value;
            } else if (key == "invader-prices") {
                e = twice(s, key, invaders);
                if (!e && !is_invader_prices(value)) {
                    e = bad_key(s, key, value, "not 19 numbers (9 costs, 9 maxima, the cut flag 0 or 1)");
                }
                out_.invader_prices = value;
            } else if (key == "turns") {
                e = twice(s, key, turns);
                // The number and the stardate it was written at. Without the second it proves nothing.
                const auto gap = value.find(' ');
                std::uint32_t number = 0;
                if (!e && (!parse_number(std::string_view{value}.substr(0, gap), number) ||
                           (gap != std::string::npos &&
                            !parse_number(std::string_view{value}.substr(gap + 1), turns_at.emplace())))) {
                    e = bad_key(s, key, value, "not two numbers 0..4294967295");
                }
                out_.turn_calculation = number;
            } else if (key == "names") {
                e = twice(s, key, names);
                // The language and the stardate it was written at, as above. A language this program does not know
                // says nothing. That nobody knows it holds for every date: playing on makes nobody wiser.
                const auto gap = value.find(' ');
                if (!e && (gap == std::string::npos ||
                           !parse_number(std::string_view{value}.substr(gap + 1), names_at.emplace()))) {
                    e = bad_key(s, key, value, "not a language and a number 0..4294967295");
                }
                const std::string_view word = std::string_view{value}.substr(0, gap);
                out_.names_language = data_language_of(word);
                out_.names_unknown = word == kNamesUnknown;
            } else {
                out_.game_unknown.emplace_back(key, value);
            }
            if (e) {
                return e;
            }
        }
        if (!stardate) {
            return missing_key(s, "stardate");
        }
        if (turns_at != out_.stardate_x10) {
            // A program that does not know the key wrote it back as it was, after turns of its own (#1766).
            out_.turn_calculation = 0;
        }
        if (names_at != out_.stardate_x10 || out_.names_language == DataLanguage::automatic) {
            out_.names_language.reset();  // the same, and it may have played with data of another language (#2149)
        }
        return std::nullopt;
    }

    // RAND: the random generator's kind and state.
    std::optional<RemakeError> rand(const Section& s) {
        Pairs pairs;
        if (auto e = lines(s, pairs)) {
            return e;
        }
        bool generator = false, state = false;
        for (const auto& [key, value] : pairs) {
            std::optional<RemakeError> e;
            if (key == "generator") {
                e = twice(s, key, generator);
                if (!e && value != kRemakeGenerator) {
                    e = bad_key(s, key, value,
                                std::format("unknown generator (this program has {})", kRemakeGenerator));
                }
                out_.generator = value;
            } else if (key == "state") {
                e = twice(s, key, state);
                if (!e && !parse_number(value, out_.rng_state)) {
                    e = bad_key(s, key, value, "not a number 0..4294967295");
                }
            } else {
                out_.rand_unknown.emplace_back(key, value);
            }
            if (e) {
                return e;
            }
        }
        if (!generator) {
            return missing_key(s, "generator");
        }
        if (!state) {
            return missing_key(s, "state");
        }
        return std::nullopt;
    }

    // ROOM: the slots of the colony and the ship table.
    std::optional<RemakeError> room(const Section& s) {
        Pairs pairs;
        if (auto e = lines(s, pairs)) {
            return e;
        }
        RemakeSave::Room out;
        bool colonies = false, ships = false;
        for (const auto& [key, value] : pairs) {
            const bool colony = key == "colonies";
            if (!colony && key != "ships") {
                return bad_key(s, key, value, "unknown key; update OpenMOO2");
            }
            if (auto e = twice(s, key, colony ? colonies : ships)) {
                return e;
            }
            if (!parse_number(value, colony ? out.colonies : out.ships)) {
                return bad_key(s, key, value, "not a number 0..4294967295");
            }
        }
        if (!colonies || !ships) {
            return missing_key(s, colonies ? "ships" : "colonies");
        }
        out_.room = out;
        return std::nullopt;
    }

    // SIZE: the galaxy's width, height and whole-map scale.
    std::optional<RemakeError> map_size(const Section& s) {
        Pairs pairs;
        if (auto e = lines(s, pairs)) {
            return e;
        }
        RemakeSave::MapSize out;
        struct Field {
            std::string_view key;
            std::uint32_t* value;
            bool seen = false;
        };
        std::array<Field, 3> fields{{{"width", &out.width}, {"height", &out.height}, {"scale", &out.scale}}};
        for (const auto& [key, value] : pairs) {
            const auto field = std::ranges::find(fields, std::string_view{key}, &Field::key);
            if (field == fields.end()) {
                return bad_key(s, key, value, "unknown key; update OpenMOO2");
            }
            if (auto e = twice(s, key, field->seen)) {
                return e;
            }
            if (!parse_number(value, *field->value)) {
                return bad_key(s, key, value, "not a number 0..4294967295");
            }
        }
        if (const auto missing = std::ranges::find(fields, false, &Field::seen); missing != fields.end()) {
            return missing_key(s, missing->key);
        }
        out_.map_size = out;
        return std::nullopt;
    }

    // WIDE: one line for each kind of number, so far only `supernova`. A later kind is refused as the section was.
    std::optional<RemakeError> wide_numbers(const Section& s) {
        Pairs pairs;
        if (auto e = lines(s, pairs)) {
            return e;
        }
        RemakeSave::WideNumbers out;
        bool seen = false;
        for (const auto& [key, value] : pairs) {
            if (key != "supernova") {
                return bad_key(s, key, value, "unknown key; update OpenMOO2");
            }
            if (auto e = twice(s, key, seen)) {
                return e;
            }
            if (!parse_number(value, out.supernova)) {
                return bad_key(s, key, value, "not a number 0..4294967295");
            }
        }
        if (!seen) {
            return missing_key(s, "supernova");
        }
        out_.wide_numbers = out;
        return std::nullopt;
    }

    // u8 name length + name; returns the bytes consumed or 0 on an error (stored in `e`).
    std::size_t name_field(const Section& s, std::string& name, std::optional<RemakeError>& e) const {
        const Span p = s.payload;
        if (p.empty() || p.size() < 1U + p[0]) {
            e = err(
                RemakeErrorCode::truncated, s.at,
                std::format("section {}: the name field runs past the section's {} bytes", tag_text(s.tag), p.size()));
            return 0;
        }
        if (p[0] == 0 || p[0] > kMaxNameSize) {
            e = err(RemakeErrorCode::bad_value, s.at,
                    std::format("section {}: a name of {} bytes (1..{})", tag_text(s.tag), p[0], kMaxNameSize));
            return 0;
        }
        name.assign(p.begin() + 1, p.begin() + 1 + p[0]);
        if (!is_table_name(name)) {
            e = err(RemakeErrorCode::bad_value, s.at,
                    std::format("section {}: name \"{}\" is not [a-z0-9-]", tag_text(s.tag), latin1_to_utf8(name)));
            return 0;
        }
        return 1U + p[0];
    }

    // TABL: name, layout, record size, slots, count, then the records; all checked against the section's length.
    std::optional<RemakeError> table(const Section& s) {
        RemakeTable t;
        std::optional<RemakeError> e;
        const std::size_t head = name_field(s, t.name, e);
        if (e) {
            return e;
        }
        const Span p = s.payload.subspan(head);
        if (p.size() < 14) {
            return err(RemakeErrorCode::truncated, s.at,
                       std::format("table {}: the head needs 14 bytes after the name, {} are there", t.name, p.size()));
        }
        t.layout = get16(p, 0);
        t.record_size = get32(p, 2);
        const std::uint32_t slots = get32(p, 6);
        t.count = get32(p, 10);
        const OriginalTable* known = original_table(t.name);
        if (known == nullptr) {
            return err(RemakeErrorCode::unknown_section, s.at,
                       std::format("table {} is unknown to this program (format {}.{}): update OpenMOO2", t.name,
                                   kRemakeFormatMajor, kRemakeFormatMinor));
        }
        if (t.layout == 0) {
            return err(RemakeErrorCode::bad_value, s.at,
                       std::format("table {}: record layout 0 does not exist", t.name));
        }
        const std::size_t size = known->size_of(t.layout);
        if (size == 0) {
            return err(RemakeErrorCode::newer_layout, s.at,
                       std::format("table {}: record layout {} is newer than this program's ({}): update OpenMOO2",
                                   t.name, t.layout, known->wide_size != 0 ? kWideRecordLayout : 1));
        }
        if (t.record_size != size) {
            return err(RemakeErrorCode::bad_value, s.at,
                       std::format("table {} layout {}: record size {} (0x{:X}), the layout has {} (0x{:X})", t.name,
                                   t.layout, t.record_size, t.record_size, size, size));
        }
        if (t.record_size > kRemakeMaxRecordSize || slots > kRemakeMaxSlots) {
            return err(RemakeErrorCode::too_large, s.at,
                       std::format("table {}: {} slots of {} bytes, at most {} slots of {} bytes", t.name, slots,
                                   t.record_size, kRemakeMaxSlots, kRemakeMaxRecordSize));
        }
        const std::uint64_t need = static_cast<std::uint64_t>(slots) * t.record_size;
        if (need != p.size() - 14) {
            return err(p.size() - 14 < need ? RemakeErrorCode::truncated : RemakeErrorCode::bad_value, s.at,
                       std::format("table {}: {} slots x {} bytes = {} bytes, the section holds {}", t.name, slots,
                                   t.record_size, need, p.size() - 14));
        }
        if (t.count > slots) {
            return err(RemakeErrorCode::bad_value, s.at,
                       std::format("table {}: count {} is larger than its {} slots", t.name, t.count, slots));
        }
        if (out_.table(t.name) != nullptr) {
            return err(RemakeErrorCode::bad_structure, s.at, std::format("table {} appears twice", t.name));
        }
        t.records.assign(p.begin() + 14, p.end());
        out_.tables.push_back(std::move(t));
        return std::nullopt;
    }

    // BLOB: the header and the tail of the original's file, which have no tables of their own.
    std::optional<RemakeError> blob(const Section& s) {
        RemakeBlob b;
        std::optional<RemakeError> e;
        const std::size_t head = name_field(s, b.name, e);
        if (e) {
            return e;
        }
        if (b.name != kBlobOriginalHeader && b.name != kBlobOriginalTail) {
            return err(RemakeErrorCode::unknown_section, s.at,
                       std::format("block {} is unknown to this program (format {}.{}): update OpenMOO2", b.name,
                                   kRemakeFormatMajor, kRemakeFormatMinor));
        }
        if (out_.blob(b.name) != nullptr) {
            return err(RemakeErrorCode::bad_structure, s.at, std::format("block {} appears twice", b.name));
        }
        b.bytes.assign(s.payload.begin() + static_cast<std::ptrdiff_t>(head), s.payload.end());
        out_.blobs.push_back(std::move(b));
        return std::nullopt;
    }

    // jrnl: the commands of the game, one per line.
    std::optional<RemakeError> journal(const Section& s) {
        if (s.payload.size() > kRemakeMaxTextSection) {
            return err(RemakeErrorCode::too_large, s.at,
                       std::format("journal of {} bytes, at most {}", s.payload.size(), kRemakeMaxTextSection));
        }
        const std::string_view text(reinterpret_cast<const char*>(s.payload.data()),  // NOLINT(*-reinterpret-cast)
                                    s.payload.size());
        std::size_t pos = 0;
        int line_no = 0;
        while (pos < text.size()) {
            const std::size_t eol = std::min(text.find('\n', pos), text.size());
            const std::string_view line = text.substr(pos, eol - pos);
            pos = eol + 1;
            ++line_no;
            if (line.empty()) {
                continue;
            }
            if (!is_journal_line(line)) {
                return err(RemakeErrorCode::bad_value, s.at,
                           std::format("journal line {}: not a command line (printable ASCII, 1..{} characters)",
                                       line_no, kSidecarCommandMax));
            }
            out_.journal.emplace_back(line);
        }
        return std::nullopt;
    }

    // The message log (#293): UTF-8 lines; a line that is not printable text is an error, what a line means is the
    // reader's of the log (core/message_log.hpp), which skips lines it does not know.
    std::optional<RemakeError> message_log(const Section& s) {
        if (s.payload.size() > kRemakeMaxLogSection) {
            return err(RemakeErrorCode::too_large, s.at,
                       std::format("message log of {} bytes, at most {}", s.payload.size(), kRemakeMaxLogSection));
        }
        const std::string_view text(reinterpret_cast<const char*>(s.payload.data()),  // NOLINT(*-reinterpret-cast)
                                    s.payload.size());
        std::size_t pos = 0;
        int line_no = 0;
        while (pos < text.size()) {
            const std::size_t eol = std::min(text.find('\n', pos), text.size());
            const std::string_view line = text.substr(pos, eol - pos);
            pos = eol + 1;
            ++line_no;
            if (line.empty()) {
                continue;
            }
            if (!is_log_line(line) || !decode_utf8(line)) {
                return err(RemakeErrorCode::bad_value, s.at,
                           std::format("message log line {}: not text (UTF-8, 1..{} bytes, no control characters)",
                                       line_no, kLogLineMax));
            }
            out_.message_log.emplace_back(line);
        }
        return std::nullopt;
    }

    // The notes on the map (#304): UTF-8 lines like the log's; what a line means is the reader's (core/map_notes.hpp).
    std::optional<RemakeError> map_notes(const Section& s) {
        if (s.payload.size() > kRemakeMaxLogSection) {
            return err(RemakeErrorCode::too_large, s.at,
                       std::format("map notes of {} bytes, at most {}", s.payload.size(), kRemakeMaxLogSection));
        }
        const std::string_view text(reinterpret_cast<const char*>(s.payload.data()),  // NOLINT(*-reinterpret-cast)
                                    s.payload.size());
        std::size_t pos = 0;
        while (pos < text.size()) {
            const std::size_t eol = std::min(text.find('\n', pos), text.size());
            const std::string_view line = text.substr(pos, eol - pos);
            pos = eol + 1;
            if (line.empty()) {
                continue;
            }
            if (!is_log_line(line) || !decode_utf8(line)) {
                return err(RemakeErrorCode::bad_value, s.at, "map notes: a line is not printable UTF-8 text");
            }
            out_.map_notes.emplace_back(line);
        }
        return std::nullopt;
    }

    // Printable ASCII lines as the journal's; what a line means is the reader's (core/build_lists.hpp).
    std::optional<RemakeError> build_waits(const Section& s) {
        if (s.payload.size() > kRemakeMaxTextSection) {
            return err(
                RemakeErrorCode::too_large, s.at,
                std::format("waiting build items of {} bytes, at most {}", s.payload.size(), kRemakeMaxTextSection));
        }
        const std::string_view text(reinterpret_cast<const char*>(s.payload.data()),  // NOLINT(*-reinterpret-cast)
                                    s.payload.size());
        std::size_t pos = 0;
        while (pos < text.size()) {
            const std::size_t eol = std::min(text.find('\n', pos), text.size());
            const std::string_view line = text.substr(pos, eol - pos);
            pos = eol + 1;
            if (line.empty()) {
                continue;
            }
            if (!is_wait_line(line)) {
                return err(RemakeErrorCode::bad_value, s.at, "waiting build items: a line is not printable ASCII");
            }
            out_.build_waits.emplace_back(line);
        }
        return std::nullopt;
    }

    // The exploring ships (#301): printable ASCII lines; what a line means is the reader's (core/scouts.hpp).
    std::optional<RemakeError> scouts(const Section& s) {
        if (s.payload.size() > kRemakeMaxTextSection) {
            return err(RemakeErrorCode::too_large, s.at,
                       std::format("exploring ships of {} bytes, at most {}", s.payload.size(), kRemakeMaxTextSection));
        }
        const std::string_view text(reinterpret_cast<const char*>(s.payload.data()),  // NOLINT(*-reinterpret-cast)
                                    s.payload.size());
        std::size_t pos = 0;
        while (pos < text.size()) {
            const std::size_t eol = std::min(text.find('\n', pos), text.size());
            const std::string_view line = text.substr(pos, eol - pos);
            pos = eol + 1;
            if (line.empty()) {
                continue;
            }
            if (!is_wait_line(line)) {
                return err(RemakeErrorCode::bad_value, s.at, "exploring ships: a line is not printable ASCII");
            }
            out_.scouts.emplace_back(line);
        }
        return std::nullopt;
    }

    // The numbers of people at other computers (#1722): printable ASCII lines, read by save/person_numbers.hpp.
    std::optional<RemakeError> person_numbers(const Section& s) {
        if (s.payload.size() > kRemakeMaxNumbersSection) {
            return err(
                RemakeErrorCode::too_large, s.at,
                std::format("numbers of people of {} bytes, at most {}", s.payload.size(), kRemakeMaxNumbersSection));
        }
        const std::string_view text(reinterpret_cast<const char*>(s.payload.data()),  // NOLINT(*-reinterpret-cast)
                                    s.payload.size());
        for (std::size_t pos = 0; pos < text.size();) {
            const std::size_t eol = std::min(text.find('\n', pos), text.size());
            const std::string_view line = text.substr(pos, eol - pos);
            pos = eol + 1;
            if (!line.empty() && !is_wait_line(line)) {
                return err(RemakeErrorCode::bad_value, s.at, "numbers of people: a line is not printable ASCII");
            }
            if (!line.empty()) {
                out_.person_numbers.emplace_back(line);
            }
        }
        return std::nullopt;
    }

    // The windows after a turn that still wait (#554): printable ASCII lines; what a line means is the reader's
    // (app/open_windows.hpp).
    std::optional<RemakeError> windows(const Section& s) {
        if (s.payload.size() > kRemakeMaxTextSection) {
            return err(RemakeErrorCode::too_large, s.at,
                       std::format("waiting windows of {} bytes, at most {}", s.payload.size(), kRemakeMaxTextSection));
        }
        const std::string_view text(reinterpret_cast<const char*>(s.payload.data()),  // NOLINT(*-reinterpret-cast)
                                    s.payload.size());
        std::size_t pos = 0;
        while (pos < text.size()) {
            const std::size_t eol = std::min(text.find('\n', pos), text.size());
            const std::string_view line = text.substr(pos, eol - pos);
            pos = eol + 1;
            if (line.empty()) {
                continue;
            }
            if (!is_wait_line(line)) {
                return err(RemakeErrorCode::bad_value, s.at, "waiting windows: a line is not printable ASCII");
            }
            out_.windows.emplace_back(line);
        }
        return std::nullopt;
    }

    // The run or the map of a campaign (#620): printable ASCII lines; what a line means is the reader's
    // (campaign/run.hpp).
    std::optional<RemakeError> campaign_lines(const Section& s, std::string_view what, std::vector<std::string>& out,
                                              std::size_t most = kRemakeMaxTextSection) {
        if (s.payload.size() > most) {
            return err(RemakeErrorCode::too_large, s.at,
                       std::format("{} of {} bytes, at most {}", what, s.payload.size(), most));
        }
        const std::string_view text(reinterpret_cast<const char*>(s.payload.data()),  // NOLINT(*-reinterpret-cast)
                                    s.payload.size());
        std::size_t pos = 0;
        while (pos < text.size()) {
            const std::size_t eol = std::min(text.find('\n', pos), text.size());
            const std::string_view line = text.substr(pos, eol - pos);
            pos = eol + 1;
            if (line.empty()) {
                continue;
            }
            if (!is_wait_line(line)) {
                return err(RemakeErrorCode::bad_value, s.at, std::format("{}: a line is not printable ASCII", what));
            }
            out.emplace_back(line);
        }
        return std::nullopt;
    }

    // The changed numbers of the rules (#158). Whether the tables have such places is asked when the game is loaded.
    std::optional<RemakeError> rule_changes(const Section& s) {
        std::vector<std::string> lines;
        if (auto e = campaign_lines(s, "the changed numbers of the rules", lines)) {
            return e;
        }
        if (const std::string fault = rule_changes_fault(lines); !fault.empty()) {
            return err(RemakeErrorCode::bad_value, s.at, std::format("section RULE: {}", fault));
        }
        out_.rule_changes = RuleChangeLines{std::move(lines)};
        return std::nullopt;
    }

    // The turn that waits (#439): printable ASCII lines; what a line means is the reader's (app/turn_record.hpp).
    std::optional<RemakeError> waiting_turn(const Section& s) {
        if (s.payload.size() > kRemakeMaxTextSection) {
            return err(RemakeErrorCode::too_large, s.at,
                       std::format("a waiting turn of {} bytes, at most {}", s.payload.size(), kRemakeMaxTextSection));
        }
        const std::string_view text(reinterpret_cast<const char*>(s.payload.data()),  // NOLINT(*-reinterpret-cast)
                                    s.payload.size());
        std::size_t pos = 0;
        while (pos < text.size()) {
            const std::size_t eol = std::min(text.find('\n', pos), text.size());
            const std::string_view line = text.substr(pos, eol - pos);
            pos = eol + 1;
            if (line.empty()) {
                continue;
            }
            if (!is_wait_line(line)) {
                return err(RemakeErrorCode::bad_value, s.at, "waiting turn: a line is not printable ASCII");
            }
            out_.turn.emplace_back(line);
        }
        return std::nullopt;
    }

    Span data_;
    std::string_view name_;
    RemakeReadOptions opt_;
    std::vector<Section> sections_{};
    RemakeSave out_{};
    bool seen_meta_ = false, seen_game_ = false, seen_rand_ = false, seen_jrnl_ = false, seen_mlog_ = false,
         seen_bwai_ = false, seen_note_ = false, seen_xplr_ = false, seen_rply_ = false, seen_turn_ = false,
         seen_nums_ = false, seen_rule_ = false, seen_wind_ = false, seen_gone_ = false, seen_emps_ = false,
         seen_room_ = false, seen_size_ = false, seen_wide_ = false, seen_camp_ = false, seen_misn_ = false,
         seen_cdef_ = false, seen_stat_ = false, seen_brif_ = false, seen_camx_ = false, seen_came_ = false,
         seen_pick_ = false, seen_card_ = false, seen_seat_ = false, seen_mdef_ = false, seen_mscr_ = false;
};

// ---- writing ----

// Builds the text lines and sections of a file being written.
class Writer {
public:
    explicit Writer(std::string_view name) : name_(name) {}

    std::optional<RemakeError> text_line(std::string& out, std::string_view section, std::string_view key,
                                         std::string_view value) const {
        if (!is_key(key) || !is_text_value(value)) {
            return make_error(RemakeErrorCode::bad_value, name_, 0,
                              std::format("section {}: key \"{}\" or its value cannot be written (key [a-z0-9-], value "
                                          "one line of UTF-8, at most {} bytes)",
                                          section, latin1_to_utf8(key), kRemakeMaxLine - 1));
        }
        out += key;
        out += ' ';
        out += value;
        out += '\n';
        return std::nullopt;
    }

    void section(Bytes& out, std::string_view tag, std::span<const std::uint8_t> payload) const {
        out.insert(out.end(), tag.begin(), tag.end());
        append32(out, static_cast<std::uint32_t>(payload.size()));
        out.insert(out.end(), payload.begin(), payload.end());
    }
    void section(Bytes& out, std::string_view tag, std::string_view text) const {
        section(out, tag,
                std::span{reinterpret_cast<const std::uint8_t*>(text.data()),  // NOLINT(*-reinterpret-cast)
                          text.size()});
    }

    std::string_view name_;
};

// The newest orders that fit the journal's section: a game has to stay savable. journal_is_whole tells the readers.
std::vector<std::string> newest_orders(const std::vector<std::string>& journal) {
    std::size_t bytes = 0;
    auto first = journal.end();
    while (first != journal.begin() && bytes + (first - 1)->size() + 1 <= kRemakeMaxTextSection) {
        --first;
        bytes += first->size() + 1;
    }
    if (first != journal.begin()) {
        OPENMOO2_LOG_DEBUG("save", "journal of {} orders: the oldest {} are left out", journal.size(),
                           first - journal.begin());
    }
    return {first, journal.end()};
}

// A message or note as a reader takes it: a "?" for every byte that is no text, cut at the longest line without
// splitting a character. "" for a line that is empty or a mark of an empire or a place: a wrong one says nothing.
std::string mended_line(std::string_view line) {
    if (line.starts_with('@') || line.starts_with("at ")) {
        return {};
    }
    std::string out;
    for (std::size_t i = 0; i < line.size();) {
        const auto lead = static_cast<unsigned char>(line[i]);
        std::size_t size = 1;
        if (lead >= 0xC0) {
            size = lead >= 0xF0 ? 4 : (lead >= 0xE0 ? 3 : 2);
        }
        std::string_view letter = line.substr(i, size);
        const bool text = is_log_line(letter) && decode_utf8(letter).has_value();
        if (!text) {
            letter = "?";
            size = 1;
        }
        if (out.size() + letter.size() > kLogLineMax) {
            break;
        }
        out += letter;
        i += size;
    }
    return out;
}

// The lines of the message log or of the notes that a reader takes. One that is no text must not cost the player every
// save (#1264): a message or a note is mended. A wrong mark or place is left out with what belongs to it, for the mark
// of an empire the lines up to the next mark: else they would count for the message or the empire before. The log gets
// no text of a line.
std::vector<std::string> readable_lines(const std::vector<std::string>& lines, std::string_view what,
                                        std::string_view file) {
    std::vector<std::string> out;
    out.reserve(lines.size());
    bool bad = false;       // the last message, note or place was left out
    bool bad_mark = false;  // the last mark of an empire was left out
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        const bool mark = line.starts_with('@');
        const bool belongs = !mark && (bad_mark || (bad && line.starts_with("at ")));
        const bool good = is_log_line(line) && decode_utf8(line).has_value();
        if (mark) {
            bad_mark = !good;
        }
        if (good && !belongs) {
            bad = false;
            out.push_back(line);
            continue;
        }
        if (std::string mended = belongs ? std::string{} : mended_line(line); !mended.empty()) {
            bad = false;
            OPENMOO2_LOG_WARN("save",
                              "{}: line {} of {} ({} bytes) is saved with \"?\" for what is no text, at most {} bytes",
                              log::untrusted(file), i + 1, what, line.size(), kLogLineMax);
            out.push_back(std::move(mended));
            continue;
        }
        bad = true;
        OPENMOO2_LOG_WARN("save", "{}: line {} of {} ({} bytes) is not saved: {}", log::untrusted(file), i + 1, what,
                          line.size(),
                          good ? "it belongs to a line that is not saved"
                               : "not text (UTF-8 without control characters, 1 to 1024 bytes)");
    }
    return out;
}

// An error unless `ok`.
std::optional<RemakeError> check(bool ok, std::string_view file, std::string detail) {
    if (ok) {
        return std::nullopt;
    }
    return make_error(RemakeErrorCode::bad_value, file, 0, std::move(detail));
}

}  // namespace

bool journal_is_whole(const std::vector<std::string>& journal) noexcept {
    std::size_t bytes = 0;
    for (const std::string& line : journal) {
        bytes += line.size() + 1;
    }
    return bytes <= kRemakeMaxTextSection - kJournalRoom;
}

std::string_view to_string(RemakeErrorCode code) noexcept {
    switch (code) {
        case RemakeErrorCode::io:
            return "io";
        case RemakeErrorCode::not_remake_save:
            return "not-remake-save";
        case RemakeErrorCode::newer_format:
            return "newer-format";
        case RemakeErrorCode::truncated:
            return "truncated";
        case RemakeErrorCode::checksum:
            return "checksum";
        case RemakeErrorCode::bad_structure:
            return "bad-structure";
        case RemakeErrorCode::unknown_section:
            return "unknown-section";
        case RemakeErrorCode::bad_value:
            return "bad-value";
        case RemakeErrorCode::missing:
            return "missing";
        case RemakeErrorCode::newer_layout:
            return "newer-layout";
        case RemakeErrorCode::too_large:
            return "too-large";
        case RemakeErrorCode::does_not_fit:
            return "does-not-fit";
    }
    return "?";
}

const RemakeTable* RemakeSave::table(std::string_view name) const noexcept {
    const auto it = std::ranges::find(tables, name, &RemakeTable::name);
    return it == tables.end() ? nullptr : &*it;
}

const RemakeBlob* RemakeSave::blob(std::string_view name) const noexcept {
    const auto it = std::ranges::find(blobs, name, &RemakeBlob::name);
    return it == blobs.end() ? nullptr : &*it;
}

bool is_remake_save(std::span<const std::uint8_t> data) noexcept {
    return data.size() >= kRemakeMagic.size() &&
           std::equal(kRemakeMagic.begin(), kRemakeMagic.end(), data.begin(),
                      [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

std::optional<Sha256Digest> remake_save_sum(std::span<const std::uint8_t> data) {
    constexpr std::array<std::uint8_t, kSectionHead> kHead{'S', 'U', 'M', 'S', 32, 0, 0, 0};
    static_assert(kRemakeSumsSize == kSectionHead + std::tuple_size_v<Sha256Digest>);
    if (!is_remake_save(data) || data.size() < kRemakeMagic.size() + kRemakeSumsSize) {
        return std::nullopt;
    }
    const auto section = data.last(kRemakeSumsSize);
    if (!std::ranges::equal(section.first(kSectionHead), kHead)) {
        return std::nullopt;
    }
    Sha256Digest out{};
    std::ranges::copy(section.subspan(kSectionHead), out.begin());
    return out;
}

Expected<RemakeSave, RemakeError> parse_remake_save(std::span<const std::uint8_t> data, std::string_view name,
                                                    RemakeReadOptions options) {
    return Parser{data, name, options}.run();
}

Expected<Bytes, RemakeError> serialize_remake_save(const RemakeSave& save, std::string_view name) {
    const Writer w{name};
    const RemakeMeta& m = save.meta;
    // META
    std::string meta;
    // Kept keys of a newer version; a known key among them would not parse back as the same value.
    const auto pairs = [&](std::string& out, std::string_view tag, const Pairs& unknown,
                           std::initializer_list<std::string_view> known) -> std::optional<RemakeError> {
        for (const auto& [k, v] : unknown) {
            if (std::ranges::find(known, std::string_view{k}) != known.end()) {
                return make_error(RemakeErrorCode::bad_value, name, 0,
                                  std::format("section {}: kept key {} is a known key", tag, k));
            }
            if (auto e = w.text_line(out, tag, k, v)) {
                return e;
            }
        }
        return std::nullopt;
    };
    // Refuse whatever would not parse back.
    std::optional<RemakeError> e =
        check(is_version(m.remake_version), name,
              std::format("remake version \"{}\" is not major.minor.patch", m.remake_version));
    e = e ? e : check(is_name(m.ruleset), name, std::format("rule set \"{}\" is not a name", m.ruleset));
    e = e ? e : check(is_name(m.origin), name, std::format("origin \"{}\" is not a name", m.origin));
    e = e ? e
          : check(m.rules_hash.empty() || is_hash(m.rules_hash), name,
                  std::format("rules hash \"{}\" is not a SHA-256", m.rules_hash));
    e = e ? e
          : check(m.origin_sha256.empty() || is_hash(m.origin_sha256), name,
                  std::format("origin SHA-256 \"{}\" is not a SHA-256", m.origin_sha256));
    for (const std::vector<std::string>* list : {&m.overlays, &m.options}) {
        if (!e && list->size() > kMostRuleNames) {
            e = make_error(
                RemakeErrorCode::too_large, name, 0,
                std::format("{} overlays or options, a save names at most {}", list->size(), kMostRuleNames));
        }
        for (const std::string& o : *list) {
            e = e ? e : check(is_name(o), name, std::format("overlay or option \"{}\" is not a name", o));
        }
    }
    for (const RemakeMod& mod : m.mods) {
        e = e ? e
              : check(parse_mod_line(mod_line(mod)).has_value(), name,
                      std::format("mod \"{} {} {}\" is not \"<id> <version> <sha256>\"", mod.id, mod.version,
                                  mod.sha256));
    }
    e = e ? e
          : check(save.generator == kRemakeGenerator, name,
                  std::format("generator \"{}\" is unknown (this program has {})", save.generator, kRemakeGenerator));
    for (const std::string& line : save.journal) {
        e = e ? e : check(is_journal_line(line), name, std::format("journal line \"{}\" is not a command line", line));
    }
    for (const std::string& line : save.build_waits) {
        e = e ? e : check(is_wait_line(line), name, "a line of waiting build items is not printable ASCII");
    }
    for (const std::string& line : save.scouts) {
        e = e ? e : check(is_wait_line(line), name, "a line of exploring ships is not printable ASCII");
    }
    for (const std::string& line : save.person_numbers) {
        e = e ? e : check(is_wait_line(line), name, "a line of the numbers of people is not printable ASCII");
    }
    for (const std::string& line : save.net_seats) {
        e = e ? e : check(is_wait_line(line), name, "a line of the people of a network game is not printable ASCII");
    }
    for (const std::string& line : save.statistics) {
        e = e ? e : check(is_wait_line(line), name, "a line of the records of the empires is not printable ASCII");
    }
    for (const std::string& line : save.windows) {
        e = e ? e : check(is_wait_line(line), name, "a line of the waiting windows is not printable ASCII");
    }
    for (const std::string& line : save.before_orders) {
        e = e ? e : check(is_wait_line(line), name, "a line of the orders of this turn is not printable ASCII");
    }
    for (const std::string& line : save.turn) {
        e = e ? e : check(is_wait_line(line), name, "a line of the waiting turn is not printable ASCII");
    }
    if (const std::string fault = rule_changes_fault(save.rule_changes.lines()); !fault.empty()) {
        e = e ? e : make_error(RemakeErrorCode::bad_value, name, 0, fault);
    }
    for (const auto* lines : {&save.campaign_run, &save.campaign_map, &save.campaign_briefing, &save.campaign_more,
                              &save.campaign_came, &save.campaign_pick, &save.campaign_card, &save.mod_scripts}) {
        for (const std::string& line : *lines) {
            e = e ? e : check(is_wait_line(line), name, "a line of the campaign is not printable ASCII");
        }
    }
    if (e) {
        return Unexpected{*e};
    }
    (void)w.text_line(meta, "META", "remake", m.remake_version);
    (void)w.text_line(meta, "META", "ruleset", m.ruleset);
    for (const std::string& o : m.overlays) {
        (void)w.text_line(meta, "META", "overlay", o);
    }
    for (const std::string& o : m.options) {
        (void)w.text_line(meta, "META", "option", o);
    }
    for (const RemakeMod& mod : m.mods) {
        (void)w.text_line(meta, "META", "mod", mod_line(mod));
    }
    if (m.moved_settings != 0) {
        (void)w.text_line(meta, "META", "moved-settings", std::to_string(m.moved_settings));
    }
    if (!m.rules_hash.empty()) {
        (void)w.text_line(meta, "META", "rules-hash", m.rules_hash);
    }
    if (m.own_rules) {
        (void)w.text_line(meta, "META", "own-rules", "yes");
    }
    (void)w.text_line(meta, "META", "origin", m.origin);
    if (!m.origin_sha256.empty()) {
        (void)w.text_line(meta, "META", "origin-sha256", m.origin_sha256);
    }
    if (auto pe = pairs(meta, "META", m.unknown,
                        {"remake", "ruleset", "overlay", "option", "mod", "moved-settings", "rules-hash", "own-rules",
                         "origin", "origin-sha256"})) {
        return Unexpected{*pe};
    }
    // GAME
    std::string game;
    (void)w.text_line(game, "GAME", "stardate", std::to_string(save.stardate_x10));
    (void)w.text_line(game, "GAME", "save-slot", std::to_string(save.save_slot));
    if (!save.description.empty()) {
        if (auto de = w.text_line(game, "GAME", "description", save.description)) {
            return Unexpected{*de};
        }
    }
    if (!save.invader_prices.empty()) {
        if (!is_invader_prices(save.invader_prices)) {
            return Unexpected{
                make_error(RemakeErrorCode::bad_value, name, 0,
                           std::format("GAME invader-prices \"{}\" is not 19 numbers", save.invader_prices))};
        }
        (void)w.text_line(game, "GAME", "invader-prices", save.invader_prices);
    }
    if (save.turn_calculation != 0) {
        (void)w.text_line(game, "GAME", "turns", std::format("{} {}", save.turn_calculation, save.stardate_x10));
    }
    if (save.names_unknown) {
        (void)w.text_line(game, "GAME", "names", std::format("{} {}", kNamesUnknown, save.stardate_x10));
    } else if (save.names_language && *save.names_language != DataLanguage::automatic) {
        (void)w.text_line(game, "GAME", "names",
                          std::format("{} {}", data_language_word(*save.names_language).code, save.stardate_x10));
    }
    if (auto pe = pairs(game, "GAME", save.game_unknown,
                        {"stardate", "save-slot", "description", "invader-prices", "turns", "names"})) {
        return Unexpected{*pe};
    }
    // RAND
    std::string rand;
    (void)w.text_line(rand, "RAND", "generator", save.generator);
    (void)w.text_line(rand, "RAND", "state", std::to_string(save.rng_state));
    if (auto pe = pairs(rand, "RAND", save.rand_unknown, {"generator", "state"})) {
        return Unexpected{*pe};
    }
    for (const std::string* text : {&meta, &game, &rand}) {
        if (text->size() > kRemakeMaxTextSection) {
            return Unexpected{
                make_error(RemakeErrorCode::too_large, name, 0,
                           std::format("a text section of {} bytes, at most {}", text->size(), kRemakeMaxTextSection))};
        }
    }

    // Magic, version and the three required sections.
    Bytes out(kRemakeMagic.begin(), kRemakeMagic.end());
    append16(out, kRemakeFormatMajor);
    append16(out, kRemakeFormatMinor);
    w.section(out, "META", meta);
    w.section(out, "GAME", game);
    w.section(out, "RAND", rand);
    // The record tables, each once and in the layout this program writes.
    std::vector<std::string_view> names;
    for (const RemakeTable& t : save.tables) {
        const OriginalTable* known = original_table(t.name);
        const auto bad = [&](std::string detail) {
            return Unexpected{
                make_error(RemakeErrorCode::bad_value, name, 0, std::format("table {}: {}", t.name, detail))};
        };
        if (known == nullptr) {
            return bad("not a table of this format");
        }
        if (std::ranges::find(names, std::string_view{t.name}) != names.end()) {
            return bad("appears twice");
        }
        names.push_back(t.name);
        if (t.record_size == 0 || t.record_size != known->size_of(t.layout)) {
            return bad(std::format("layout {} record size {}: this program writes layout 1 with record size {}{}",
                                   t.layout, t.record_size, known->record_size,
                                   known->wide_size != 0
                                       ? std::format(" and layout {} with {}", kWideRecordLayout, known->wide_size)
                                       : std::string{}));
        }
        if (t.records.size() % t.record_size != 0 || t.slots() > kRemakeMaxSlots || t.count > t.slots()) {
            return bad(
                std::format("{} bytes of records (record size {}), count {}: not whole records, more than {} "
                            "slots or a count above the slots",
                            t.records.size(), t.record_size, t.count, kRemakeMaxSlots));
        }
        Bytes payload;
        payload.push_back(static_cast<std::uint8_t>(t.name.size()));
        payload.insert(payload.end(), t.name.begin(), t.name.end());
        append16(payload, t.layout);
        append32(payload, t.record_size);
        append32(payload, static_cast<std::uint32_t>(t.slots()));
        append32(payload, t.count);
        payload.insert(payload.end(), t.records.begin(), t.records.end());
        w.section(out, "TABL", payload);
    }
    // The original's blocks, then the optional sections (left out when empty) and the kept unknown ones.
    std::vector<std::string_view> blob_names;
    for (const RemakeBlob& b : save.blobs) {
        if ((b.name != kBlobOriginalHeader && b.name != kBlobOriginalTail) ||
            std::ranges::find(blob_names, std::string_view{b.name}) != blob_names.end()) {
            return Unexpected{make_error(
                RemakeErrorCode::bad_value, name, 0,
                std::format("block \"{}\" is not a block of this format or appears twice", latin1_to_utf8(b.name)))};
        }
        blob_names.push_back(b.name);
        Bytes payload;
        payload.push_back(static_cast<std::uint8_t>(b.name.size()));
        payload.insert(payload.end(), b.name.begin(), b.name.end());
        payload.insert(payload.end(), b.bytes.begin(), b.bytes.end());
        w.section(out, "BLOB", payload);
    }
    if (!save.wide_tail.empty()) {
        w.section(out, "EMPS", save.wide_tail);
    }
    if (save.room) {
        w.section(out, "ROOM", std::format("colonies {}\nships {}\n", save.room->colonies, save.room->ships));
    }
    if (save.map_size) {
        w.section(out, "SIZE",
                  std::format("width {}\nheight {}\nscale {}\n", save.map_size->width, save.map_size->height,
                              save.map_size->scale));
    }
    if (save.wide_numbers) {
        w.section(out, "WIDE", std::format("supernova {}\n", save.wide_numbers->supernova));
    }
    if (!save.rule_changes.empty()) {
        std::string text;
        for (const std::string& line : save.rule_changes.lines()) {
            text += line;
            text += '\n';
        }
        if (text.size() > kRemakeMaxTextSection) {
            return Unexpected{make_error(RemakeErrorCode::too_large, name, 0,
                                         std::format("changed numbers of the rules of {} bytes, at most {}",
                                                     text.size(), kRemakeMaxTextSection))};
        }
        w.section(out, "RULE", text);
    }
    // A run begun again has its number in a part of its own (#2103), and so has the number of the file its campaign was
    // started from (#465): a program from before that says that a newer one wrote the save. In `CAMP` it would call the
    // save damaged.
    // So have ships that 0.167 and 0.168 may refuse (#2860).
    std::vector<std::string> campaign_run = save.campaign_run;
    std::array<std::vector<std::string>, kRunParts.size()> parts;
    for (std::size_t i = kRunParts.size(); i-- > 0;) {
        if (campaign_run.size() > 1 && campaign_run.back().starts_with(kRunParts[i].key)) {
            parts[i].push_back(std::move(campaign_run.back()));
            campaign_run.pop_back();
        }
    }
    std::vector<std::pair<std::string_view, const std::vector<std::string>*>> texts{{"CAMP", &campaign_run}};
    for (std::size_t i = 0; i < kRunParts.size(); ++i) {
        texts.emplace_back(kRunParts[i].tag, &parts[i]);
    }
    texts.emplace_back("MISN", &save.campaign_map);
    for (const auto& [tag, lines] : texts) {
        std::string text;
        for (const std::string& line : *lines) {
            text += line;
            text += '\n';
        }
        const auto limit =
            lines == &campaign_run || lines == &save.campaign_map ? kRemakeMaxFleetSection : kRemakeMaxTextSection;
        if (text.size() > limit) {
            return Unexpected{make_error(RemakeErrorCode::too_large, name, 0,
                                         std::format("section {} of {} bytes, at most {}", tag, text.size(), limit))};
        }
        if (!text.empty()) {
            w.section(out, tag, text);
        }
    }
    if (save.campaign_files.size() > kRemakeMaxCampaign) {
        return Unexpected{make_error(
            RemakeErrorCode::too_large, name, 0,
            std::format("a campaign of {} bytes, at most {}", save.campaign_files.size(), kRemakeMaxCampaign))};
    }
    if (!save.campaign_files.empty()) {
        w.section(out, "CDEF", save.campaign_files);
    }
    if (save.mod_files.size() > kRemakeMaxCampaign) {
        return Unexpected{make_error(
            RemakeErrorCode::too_large, name, 0,
            std::format("scripts of mods of {} bytes, at most {}", save.mod_files.size(), kRemakeMaxCampaign))};
    }
    if (!save.mod_files.empty()) {
        w.section(out, "MDEF", save.mod_files);
    }
    const std::vector<std::string> message_log = readable_lines(save.message_log, "the message log", name);
    const std::vector<std::string> map_notes = readable_lines(save.map_notes, "the map notes", name);
    // The sections of lines. One that is larger could be written, but not be read again.
    struct Lines {
        std::string_view tag;
        std::string_view what;
        const std::vector<std::string>& lines;
        std::size_t most = kRemakeMaxTextSection;
    };
    for (const Lines& s :
         {Lines{"MSCR", "the scripts of mods", save.mod_scripts}, Lines{"TURN", "a waiting turn", save.turn},
          Lines{"jrnl", "a journal", save.journal}, Lines{"mlog", "a message log", message_log, kRemakeMaxLogSection},
          Lines{"note", "map notes", map_notes, kRemakeMaxLogSection},
          Lines{"bwai", "waiting build items", save.build_waits}, Lines{"xplr", "exploring ships", save.scouts},
          Lines{"stat", "records of the empires", save.statistics, kRemakeMaxStatistics},
          Lines{"nums", "numbers of people", save.person_numbers, kRemakeMaxNumbersSection},
          Lines{"seat", "people of a network game", save.net_seats}, Lines{"wind", "waiting windows", save.windows},
          Lines{"gone", "orders of this turn", save.before_orders},
          Lines{"brif", "the briefing of a campaign's map", save.campaign_briefing},
          Lines{"camx", "what else belongs to a campaign's map", save.campaign_more},
          Lines{"came", "the ships that came along to a campaign's map", save.campaign_came},
          Lines{"pick", "the choice of leaders", save.campaign_pick},
          Lines{"card", "what the card of a campaign tells", save.campaign_card}}) {
        std::string text;
        for (const std::string& line : s.lines) {
            text += line;
            text += '\n';
        }
        if (text.size() > s.most) {
            return Unexpected{make_error(RemakeErrorCode::too_large, name, 0,
                                         std::format("{} of {} bytes, at most {}", s.what, text.size(), s.most))};
        }
        if (!text.empty()) {
            w.section(out, s.tag, text);
        }
    }
    if (!save.replay.empty()) {
        w.section(out, "rply", save.replay);
    }
    if (save.unknown_sections.size() > kMaxUnknownSections) {
        return Unexpected{
            make_error(RemakeErrorCode::too_large, name, 0,
                       std::format("{} kept sections, at most {}", save.unknown_sections.size(), kMaxUnknownSections))};
    }
    for (const RemakeSection& s : save.unknown_sections) {
        const std::string tag = tag_text(s.tag);
        if (!std::ranges::all_of(s.tag, is_tag_char) || is_critical(s.tag) || tag == "jrnl" || tag == "mlog" ||
            tag == "bwai" || tag == "note" || tag == "xplr" || tag == "nums" || tag == "wind" || tag == "gone" ||
            tag == "brif" || tag == "camx" || tag == "came" || tag == "pick" || tag == "card" || tag == "rply" ||
            tag == "stat" || tag == "seat") {
            return Unexpected{make_error(RemakeErrorCode::bad_value, name, 0,
                                         std::format("kept section \"{}\" is not an ancillary section", tag))};
        }
        w.section(out, tag, s.payload);
    }
    if (out.size() + kSectionHead + 32 > kRemakeMaxFileSize) {
        return Unexpected{
            make_error(RemakeErrorCode::too_large, name, 0,
                       std::format("{} bytes, a Remake save holds at most {}", out.size(), kRemakeMaxFileSize))};
    }
    // The checksum over everything before it closes the file.
    Sha256 sha;
    sha.update(out);
    const Sha256Digest digest = sha.finish();
    w.section(out, "SUMS", digest);
    OPENMOO2_LOG_DEBUG("save",
                       "{}: Remake save built, {} bytes: {} tables, {} journal lines, {} log lines, {} map notes",
                       log::untrusted(name), out.size(), save.tables.size(), save.journal.size(), message_log.size(),
                       map_notes.size());
    return out;
}

// The lines of a newer sidecar go into META as they are, each with the version of its file (#1220): this program keeps
// them there, and a newer one finds them. A line the save cannot hold is left out: the game has to stay savable.
static void keep_sidecar_lines(const Sidecar& settings, RemakeMeta& meta, std::string_view name) {
    std::size_t room = kRemakeMaxTextSection / 4;
    std::size_t lost = 0;
    for (const auto& [key, value] : settings.unknown) {
        std::string line = std::format("{} {} {}", settings.format_version, key, value);
        const std::size_t cost = kSidecarLineKey.size() + line.size() + 2;  // with the blank and the line's end
        if (!is_text_value(line) || cost > room) {
            ++lost;
            continue;
        }
        room -= cost;
        meta.unknown.emplace_back(kSidecarLineKey, std::move(line));
    }
    if (lost != 0) {
        OPENMOO2_LOG_WARN("save",
                          "{}: {} of {} lines of a newer sidecar do not fit into a Remake save and are left out",
                          log::untrusted(name), lost, settings.unknown.size());
    }
}

namespace {

// The slot of the supernova in the tail of a save, and what it needs when that is more than the original's field holds
// (sim::work_left); nullopt for every other game.
constexpr std::size_t kSupernovaSlot = kEventOffset - kTailOffset + kEventSize * sim::kSupernova;
constexpr std::size_t kSlotState = 1, kSlotFirst = 5, kSlotSecond = 7;
std::optional<std::uint32_t> supernova_work(const SaveFile& save) {
    if (save.tail.size() < kSupernovaSlot + kEventSize || save.tail[kSupernovaSlot + kSlotState] == 0) {
        return std::nullopt;
    }
    const int second = get16(save.tail, kSupernovaSlot + kSlotSecond);
    if (!sim::long_work(second)) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(sim::work_left(get16(save.tail, kSupernovaSlot + kSlotFirst), second));
}

}  // namespace

void drop_false_wide_marks(SaveFile& save) {
    if (supernova_work(save)) {
        OPENMOO2_LOG_DEBUG("save", "the supernova of an original save looks like one with a large number: it is none");
        put16(save.tail, kSupernovaSlot + kSlotSecond, 0);
    }
}

Expected<RemakeSave, RemakeError> from_original_save(const SaveFile& save, const std::optional<Sidecar>& settings,
                                                     std::string_view origin, std::string_view origin_sha256,
                                                     std::string_view name) {
    auto serialized = serialize_save(save, name);
    if (!serialized) {
        return Unexpected{
            make_error(RemakeErrorCode::does_not_fit, name, serialized.error().offset,
                       std::format("the original save cannot be written: {}", serialized.error().message))};
    }
    const Bytes& b = *serialized;
    // A larger Remake galaxy (#163) has more star and planet slots: its tables are cut at their own offsets.
    const SaveLayout layout = SaveLayout::of(save);
    if (save.original_end() < kEventEnd) {
        return Unexpected{make_error(RemakeErrorCode::does_not_fit, name, save.original_end(),
                                     std::format("the file ends at 0x{:X}; a complete 1.31 save reaches at least "
                                                 "0x{:X} (the end of the event table)",
                                                 save.original_end(), kEventEnd))};
    }
    // Metadata from this program and the trusted sidecar, then the header values.
    RemakeSave out;
    const Version v = version();
    out.meta.remake_version = std::format("{}.{}.{}", v.major, v.minor, v.patch);
    if (settings) {
        out.meta.ruleset = settings->ruleset;
        out.meta.overlays = settings->overlays;
        // A Classic list (the tool that converts) says only what is on: the game has exactly that and what the Remake
        // always did, and the file says what is off, so that no load has to guess (#1997).
        out.meta.options =
            settings->mode == SidecarMode::modern
                ? sim::saved_options(sim::rule_option_registry(), settings->options, settings->newer_options)
                : sim::saved_options(sim::rule_option_registry(),
                                     sim::imported_options(sim::rule_option_registry(), settings->options));
        out.meta.moved_settings = settings->moved_settings;
        out.meta.rules_hash = settings->rules_hash;
        out.rule_changes = settings->rule_changes;
        out.meta.mods = settings->mods;
        out.journal = newest_orders(settings->journal);
        out.message_log = settings->message_log;
        out.map_notes = settings->map_notes;
        out.build_waits = settings->build_waits;
        out.scouts = settings->scouts;
        out.statistics = settings->statistics;
        out.person_numbers = settings->person_numbers;
        out.net_seats = settings->net_seats;
        out.windows = settings->windows;
        out.before_orders = settings->before_orders;
        out.turn = settings->turn;
        out.campaign_run = settings->campaign_run;
        out.campaign_map = settings->campaign_map;
        out.campaign_briefing = settings->campaign_briefing;
        out.campaign_more = settings->campaign_more;
        out.campaign_came = settings->campaign_came;
        out.campaign_pick = settings->campaign_pick;
        out.campaign_card = settings->campaign_card;
        out.campaign_files = settings->campaign_files;
        out.mod_files = settings->mod_files;
        out.mod_scripts = settings->mod_scripts;
        out.replay = settings->replay;
        out.invader_prices = settings->invader_prices;
        out.turn_calculation = settings->turn_calculation;
        out.names_language = settings->names_language;
        out.names_unknown = settings->names_unknown;
        out.meta.own_rules = settings->own_rules;
        if (settings->kept) {  // of a newer program: back into the file as it came
            if (out.meta.mods.empty()) {
                out.meta.mods = settings->kept->mods;
            }
            out.meta.unknown = settings->kept->meta;
            out.game_unknown = settings->kept->game;
            out.rand_unknown = settings->kept->rand;
            out.unknown_sections = settings->kept->sections;
        }
        keep_sidecar_lines(*settings, out.meta, name);
    }
    out.meta.origin = origin;
    out.meta.origin_sha256 = origin_sha256;
    out.stardate_x10 = get32(b, kStardateOffset);
    out.save_slot = b[kSaveSlotOffset];
    out.rng_state = get32(b, kRngOffset);
    out.description = on_one_line(latin1_to_utf8(save.header.description));
    // Cut the flat image into the tables, the header and the tail.
    for (const OriginalTable& t : kOriginalTables) {
        RemakeTable table;
        table.name = t.name;
        table.layout = record_layout(t, layout);
        table.record_size = static_cast<std::uint32_t>(t.size_of(table.layout));
        const std::size_t slots = table_slots(t, layout);
        const std::size_t count_at = t.count_at == 0 ? 0 : layout.at(t.count_at);
        table.count = t.count_at == 0 ? static_cast<std::uint32_t>(slots) : get16(b, count_at);
        if (table.count > slots) {
            return Unexpected{
                make_error(RemakeErrorCode::does_not_fit, name, count_at,
                           std::format("table {}: count {} is larger than its {} slots", t.name, table.count, slots))};
        }
        const auto first = b.begin() + static_cast<std::ptrdiff_t>(layout.at(t.offset));
        table.records.assign(first, first + static_cast<std::ptrdiff_t>(std::size_t{table.record_size} * slots));
        out.tables.push_back(std::move(table));
    }
    out.blobs.push_back({.name = std::string{kBlobOriginalHeader}, .bytes = Bytes(b.begin(), b.begin() + kHeaderSize)});
    out.blobs.push_back({.name = std::string{kBlobOriginalTail}, .bytes = save.tail});
    out.wide_tail = save.wide_tail;
    if (layout.more_room()) {
        out.room = {.colonies = static_cast<std::uint32_t>(layout.colony_slots),
                    .ships = static_cast<std::uint32_t>(layout.ship_slots)};
    }
    if (const auto g = read_galaxy_block(save, name);
        g && !sim::fits_earlier_limits(g->galaxy_width, g->galaxy_height, g->whole_galaxy_scale)) {
        out.map_size = {.width = g->galaxy_width, .height = g->galaxy_height, .scale = g->whole_galaxy_scale};
    }
    if (const auto work = supernova_work(save)) {
        out.wide_numbers = {.supernova = *work};
    }
    OPENMOO2_LOG_DEBUG("save", "{}: {} bytes of the original layout taken over, origin {}, rule set {}, sidecar {}",
                       log::untrusted(name), b.size(), log::untrusted(out.meta.origin),
                       log::untrusted(out.meta.ruleset), settings.has_value());
    return out;
}

namespace {

// The game state of a Remake save as the SaveFile the program plays with. `larger` allows star and planet tables with
// more slots than the original's (a larger Remake galaxy, #163: an in-memory image only); without it the result is the
// original's file (export).
Expected<SaveFile, RemakeError> to_save_file(const RemakeSave& save, std::string_view name, bool larger) {
    const auto unfit = [&](const std::string& detail) {
        return Unexpected{
            make_error(RemakeErrorCode::does_not_fit, name, 0,
                       std::format("does not fit the {}: {}", larger ? "game's tables" : "original's save", detail))};
    };
    // A larger galaxy: the image grows with the slots of its star and planet tables. A game for 13 empires: with the
    // player table, every other table of layout 2 and the section EMPS has to belong to it (checked below). A game with
    // more room: the section ROOM names the slots, and both tables have to have them.
    SaveLayout layout;
    if (larger) {
        const RemakeTable* players = save.table("player");
        layout.wide = players != nullptr && players->layout == kWideRecordLayout;
        const RemakeTable* planets = save.table("planet");
        const RemakeTable* stars = save.table("star");
        if (planets != nullptr && planets->record_size == kPlanetSize && planets->slots() > kPlanetSlots) {
            layout.planet_slots = planets->slots();
        }
        if (stars != nullptr && stars->record_size == layout.star_size() && stars->slots() > kStarSlots) {
            layout.star_slots = stars->slots();
        }
        if (layout.star_slots > kMaxGameStarSlots || layout.planet_slots > kMaxGameStarSlots * 5) {
            return unfit(std::format("{} star and {} planet slots (the game holds at most {} stars)", layout.star_slots,
                                     layout.planet_slots, kMaxGameStarSlots));
        }
        if (save.room) {
            layout.colony_slots = save.room->colonies;
            layout.ship_slots = save.room->ships;
            if (!layout.more_room() || layout.colony_slots < kColonySlots || layout.ship_slots < kShipSlots ||
                layout.colony_slots > static_cast<std::size_t>(sim::kMostColonySlots) ||
                layout.ship_slots > static_cast<std::size_t>(sim::kMostShipSlots)) {
                return unfit(std::format("room for {} colonies and {} ships (the game holds {} to {} and {} to {})",
                                         layout.colony_slots, layout.ship_slots, kColonySlots, sim::kMostColonySlots,
                                         kShipSlots, sim::kMostShipSlots));
            }
        }
    }
    if (save.generator != kRemakeGenerator) {
        return unfit(std::format("generator {} (the original has {})", save.generator, kRemakeGenerator));
    }
    // Without the original's header and tail there is nothing to build on.
    const RemakeBlob* header = save.blob(kBlobOriginalHeader);
    const RemakeBlob* tail = save.blob(kBlobOriginalTail);
    if (header == nullptr || header->bytes.size() != kHeaderSize) {
        return unfit(std::format(
            "block {} {} (needs {} bytes)", kBlobOriginalHeader,
            header == nullptr ? std::string{"is missing"} : std::format("has {} bytes", header->bytes.size()),
            kHeaderSize));
    }
    if (tail == nullptr || tail->bytes.size() < kEventEnd - kTailOffset) {
        return unfit(
            std::format("block {} {} (needs at least {} bytes)", kBlobOriginalTail,
                        tail == nullptr ? std::string{"is missing"} : std::format("has {} bytes", tail->bytes.size()),
                        kEventEnd - kTailOffset));
    }
    if (save.wide_tail.size() != layout.wide_tail_size()) {
        return unfit(std::format("section EMPS has {} bytes, a game with {} player slots has {}", save.wide_tail.size(),
                                 layout.player_slots(), layout.wide_tail_size()));
    }
    // The description back to the original's Latin-1 text field.
    std::string latin1;
    const auto cps = decode_utf8(save.description);
    if (!cps) {
        return unfit("the description is not UTF-8");
    }
    for (const std::uint32_t cp : *cps) {
        if (cp == 0 || cp > 0xFF) {
            return unfit(
                std::format("the description \"{}\" has the character U+{:04X}, the original's text holds "
                            "Latin-1 only",
                            save.description, cp));
        }
        latin1 += static_cast<char>(cp);
    }
    // The image: header and tail, the named values over them, then the tables with their counts.
    Bytes b(layout.tail_offset() + tail->bytes.size() + save.wide_tail.size(), 0);
    std::ranges::copy(save.wide_tail, b.end() - static_cast<std::ptrdiff_t>(save.wide_tail.size()));
    std::ranges::copy(header->bytes, b.begin());
    std::ranges::copy(tail->bytes, b.begin() + static_cast<std::ptrdiff_t>(layout.tail_offset()));
    put32(b, kStardateOffset, save.stardate_x10);
    b[kSaveSlotOffset] = save.save_slot;
    put32(b, kRngOffset, save.rng_state);
    const auto old_text = std::ranges::find(b.begin() + kDescriptionOffset,
                                            b.begin() + kDescriptionOffset + kDescriptionSize, std::uint8_t{0});
    // Rewritten only when changed: an original's text may fill all 37 bytes without a NUL, a new one holds 36.
    if (!std::equal(b.begin() + kDescriptionOffset, old_text, latin1.begin(), latin1.end(), [](std::uint8_t x, char y) {
            return x == static_cast<std::uint8_t>(y) || (y == ' ' && (x == '\n' || x == '\r'));
        })) {
        if (latin1.size() > kDescriptionSize - 1) {
            return unfit(std::format("the description \"{}\" has {} characters, the original holds {}",
                                     save.description, latin1.size(), kDescriptionSize - 1));
        }
        std::fill_n(b.begin() + kDescriptionOffset, kDescriptionSize, std::uint8_t{0});
        std::ranges::copy(latin1, b.begin() + kDescriptionOffset);
    }
    for (const OriginalTable& t : kOriginalTables) {
        const RemakeTable* table = save.table(t.name);
        if (table == nullptr) {
            return unfit(std::format("table {} is missing", t.name));
        }
        if (const std::uint16_t want = record_layout(t, layout);
            table->layout != want || table->record_size != t.size_of(want)) {
            return unfit(std::format(
                "table {} has layout {} with {}-byte records, the {} has layout {} with {}-byte "
                "records",
                t.name, table->layout, table->record_size, larger ? "game" : "original", want, t.size_of(want)));
        }
        const std::size_t slots = table_slots(t, layout);
        if (table->slots() != slots) {
            return unfit(std::format("table {} has {} slots, the {} holds {}", t.name, table->slots(),
                                     larger ? "game" : "original", slots));
        }
        if (t.count_at != 0) {
            put16(b, layout.at(t.count_at), static_cast<std::uint16_t>(table->count));  // count <= slots < 65536
        } else if (table->count != slots) {
            return unfit(std::format("table {} has count {}, the original's table has no count and {} slots", t.name,
                                     table->count, slots));
        }
        std::ranges::copy(table->records, b.begin() + static_cast<std::ptrdiff_t>(layout.at(t.offset)));
    }
    auto parsed = parse_save(b, name, layout);
    if (!parsed) {
        return Unexpected{make_error(RemakeErrorCode::does_not_fit, name, parsed.error().offset,
                                     std::format("does not fit the original's save: {}", parsed.error().message))};
    }
    if (save.map_size) {
        const auto g = read_galaxy_block(*parsed, name);
        if (!g) {
            return unfit(g.error().message);
        }
        if (*save.map_size != RemakeSave::MapSize{g->galaxy_width, g->galaxy_height, g->whole_galaxy_scale}) {
            return unfit(std::format("section SIZE says {} x {} at scale {}, the galaxy is {} x {} at scale {}",
                                     save.map_size->width, save.map_size->height, save.map_size->scale, g->galaxy_width,
                                     g->galaxy_height, g->whole_galaxy_scale));
        }
    }
    // The section WIDE and the slot say the same. Without the section the slot has no such mark: what looks like one is
    // the second value of the original, which nobody reads.
    const auto work = supernova_work(*parsed);
    if (save.wide_numbers && work != save.wide_numbers->supernova) {
        return unfit(std::format("section WIDE says {} for the supernova, its slot says {}",
                                 save.wide_numbers->supernova, work.value_or(0)));
    }
    if (work && !save.wide_numbers) {
        put16(parsed->tail, kSupernovaSlot + kSlotSecond, 0);
    } else if (work && !larger) {  // the original counts on from the most its field holds
        put16(parsed->tail, kSupernovaSlot + kSlotFirst, 0x7FFF);
        put16(parsed->tail, kSupernovaSlot + kSlotSecond, 0x7FFF);
    }
    OPENMOO2_LOG_DEBUG("save", "{}: {} bytes of the {} layout built from the Remake save", log::untrusted(name),
                       b.size(), larger ? "game's" : "original's");
    return std::move(*parsed);
}

}  // namespace

Expected<SaveFile, RemakeError> to_original_save(const RemakeSave& save, std::string_view name) {
    if (!save.turn.empty()) {
        return Unexpected{make_error(RemakeErrorCode::does_not_fit, name, 0,
                                     "does not fit the original's save: it was saved in the middle of a turn, during a "
                                     "battle; load it in OpenMOO2, finish the turn and save again")};
    }
    if (!save.campaign_run.empty() || !save.campaign_map.empty() || !save.campaign_files.empty()) {
        return Unexpected{make_error(RemakeErrorCode::does_not_fit, name, 0,
                                     "does not fit the original's save: it is a game of a campaign, whose goals the "
                                     "original does not know")};
    }
    if (!save.meta.mods.empty() && save.rule_changes.empty()) {
        const RemakeMod& mod = save.meta.mods.front();
        return Unexpected{make_error(RemakeErrorCode::does_not_fit, name, 0,
                                     std::format("does not fit the original's save: the game needs the mod {} {}, "
                                                 "which the original does not have",
                                                 mod.id, mod.version))};
    }
    if (const RemakeTable* players = save.table("player"); players != nullptr && players->layout == kWideRecordLayout) {
        return Unexpected{make_error(RemakeErrorCode::does_not_fit, name, 0,
                                     std::format("does not fit the original's save: {}", kTooManyEmpires))};
    }
    auto file = to_save_file(save, name, false);
    if (file) {
        // A galaxy with more stars of before #1816 keeps the original's tables, but its map is not one of them.
        if (const auto g = read_galaxy_block(*file, name);
            g && !sim::is_original_map(g->galaxy_width, g->galaxy_height, g->whole_galaxy_scale)) {
            return Unexpected{make_error(RemakeErrorCode::does_not_fit, name, 0,
                                         std::format("does not fit the original's save: the galaxy is {} x {} at "
                                                     "scale {}, a map the original does not have",
                                                     g->galaxy_width, g->galaxy_height, g->whole_galaxy_scale))};
        }
    }
    return file;
}

Expected<SaveFile, RemakeError> to_game_save(const RemakeSave& save, std::string_view name) {
    return to_save_file(save, name, true);
}

Sidecar remake_settings_sidecar(const RemakeSave& save) {
    Sidecar sc;
    sc.remake_version = save.meta.remake_version;
    sc.mode = SidecarMode::modern;
    sc.ruleset = save.meta.ruleset;
    sc.overlays = save.meta.overlays;
    sc.options = sim::read_saved_options(sim::rule_option_registry(), save.meta.options);
    sc.newer_options = sim::newer_options(sim::rule_option_registry(), save.meta.options);
    sc.moved_settings = save.meta.moved_settings;
    sc.rules_hash = save.meta.rules_hash;
    // With their numbers in the save the mods are only named; without them this program cannot give what they do.
    sc.rule_changes = save.rule_changes;
    const bool numbers = !save.rule_changes.empty();
    sc.mods = numbers ? save.meta.mods : std::vector<RemakeMod>{};
    sc.journal = save.journal;
    sc.message_log = save.message_log;
    sc.map_notes = save.map_notes;
    sc.build_waits = save.build_waits;
    sc.scouts = save.scouts;
    sc.statistics = save.statistics;
    sc.person_numbers = save.person_numbers;
    sc.net_seats = save.net_seats;
    sc.windows = save.windows;
    sc.before_orders = save.before_orders;
    sc.turn = save.turn;
    sc.campaign_run = save.campaign_run;
    sc.campaign_map = save.campaign_map;
    sc.campaign_briefing = save.campaign_briefing;
    sc.campaign_more = save.campaign_more;
    sc.campaign_came = save.campaign_came;
    sc.campaign_pick = save.campaign_pick;
    sc.campaign_card = save.campaign_card;
    sc.campaign_files = save.campaign_files;
    sc.mod_files = save.mod_files;
    sc.mod_scripts = save.mod_scripts;
    sc.replay = save.replay;
    sc.invader_prices = save.invader_prices;
    sc.turn_calculation = save.turn_calculation;
    sc.names_language = save.names_language;
    sc.names_unknown = save.names_unknown;
    sc.own_rules = save.meta.own_rules;
    KeptParts kept{.mods = numbers ? std::vector<RemakeMod>{} : save.meta.mods,
                   .meta = save.meta.unknown,
                   .game = save.game_unknown,
                   .rand = save.rand_unknown,
                   .sections = save.unknown_sections};
    if (!kept.empty()) {
        sc.kept = std::make_shared<const KeptParts>(std::move(kept));
    }
    return sc;
}

Expected<RemakeSave, RemakeError> read_remake_save_file(const std::filesystem::path& path) {
    const std::string name = path_to_generic_text(path);
    auto file = read_file_bytes(path, kRemakeMaxFileSize);
    if (!file) {
        const bool large = file.error().why == ReadError::Why::too_large;
        return Unexpected{
            make_error(large ? RemakeErrorCode::too_large : RemakeErrorCode::io, name, 0, file.error().text())};
    }
    const Bytes& data = *file;
    OPENMOO2_LOG_DEBUG("save", "Remake save '{}': {} bytes read", log::path_str(path), data.size());
    return parse_remake_save(data, name);
}

Expected<std::uint64_t, RemakeError> write_remake_save_file(const std::filesystem::path& path, const RemakeSave& save,
                                                            Bytes* written) {
    const std::string name = path_to_generic_text(path);
    auto bytes = serialize_remake_save(save, name);
    if (!bytes) {
        return Unexpected{bytes.error()};
    }
    if (const auto problem = replace_file(path, *bytes)) {
        return Unexpected{make_error(RemakeErrorCode::io, name, 0, file_problem_text(*problem, bytes->size()))};
    }
    OPENMOO2_LOG_DEBUG("save", "Remake save '{}' written: {} bytes through a temporary file", log::path_str(path),
                       bytes->size());
    const auto size = static_cast<std::uint64_t>(bytes->size());
    if (written != nullptr) {
        *written = std::move(*bytes);
    }
    return size;
}

}  // namespace openmoo2::save
