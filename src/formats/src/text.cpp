// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Text and record tables of the LBX entries: strings, messages, diplomacy slots and the layout guess.
#include "openmoo2/formats/text.hpp"

#include <algorithm>
#include <format>

#include "gfx_internal.hpp"

namespace openmoo2::formats {

namespace {
using detail::Span;
using detail::u16_at;

// Every refusal of this file is made here.
TextError make_error(TextErrorCode code, std::string_view name, std::uint64_t offset, const std::string& detail) {
    OPENMOO2_LOG_DEBUG("formats", "{}: text {} at offset {}: {}", log::untrusted(name), to_string(code), offset,
                       detail);
    return {.code = code,
            .name = std::string{name},
            .offset = offset,
            .message = std::format("{}: offset {}: {}", name, offset, detail)};
}

std::string_view as_view(Span bytes) noexcept {
    return {reinterpret_cast<const char*>(bytes.data()),
            bytes.size()};  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
}

// Up to the first NUL.
std::string first_string(Span bytes) {
    const auto end = std::ranges::find(bytes, std::uint8_t{0});
    return std::string{as_view(bytes.first(static_cast<std::size_t>(end - bytes.begin())))};
}

// Archive names (without number or extension) by the layout of their text entries.
constexpr std::string_view kPackedStems[] = {"ESTRINGS", "ESTRFREN", "ESTRGERM", "ESTRITAL", "ESTRPOLI", "ESTRSPAN",
                                             "HESTRNGS", "HGSTRNGS", "HFSTRNGS", "HSSTRNGS", "HISTRNGS", "RSTRING"};
constexpr std::string_view kMessageStems[] = {"BILLTEXT", "BILLTEX2", "JIMTEXT",  "JIMTEXT2", "KENTEXT",
                                              "KENTEXT1", "COUNCMSG", "ANTARMSG", "MAINTEXT", "MAINFREN",
                                              "MAINGERM", "MAINITAL", "MAINSPAN", "MAINPOLI", "EVENTMSE",
                                              "EVENTMSF", "EVENTMSG", "EVENTMSI", "EVENTMSP", "EVENTMSS"};
constexpr std::string_view kDiplomacyStems[] = {"DIPLOMSE", "DIPLOMSF", "DIPLOMSG", "DIPLOMSI", "DIPLOMSP", "DIPLOMSS"};
constexpr std::string_view kTextRecordStems[] = {"RACENAME", "SHIPNAME", "STARNAME", "SKILDESC", "TECHDESC",
                                                 "CREDITS",  "HELP",     "FRE_HELP", "GER_HELP", "ITA_HELP",
                                                 "SPA_HELP", "MSGENG",   "ENGMSG"};
constexpr std::string_view kMixedStems[] = {"HERODATA", "HERODATF", "HERODATG", "HERODATI", "HERODATS", "NDATA",
                                            "FIREPTS",  "FILEDATA", "RACESTUF", "PLAYSPEC", "CUSTMSTR", "TECHNAME"};

// The name is in the list.
bool in(std::span<const std::string_view> list, std::string_view stem) noexcept {
    return std::ranges::find(list, stem) != list.end();
}

// "RSTRING" followed by digits and the exact names of the other packed archives.
bool is_packed_stem(std::string_view stem) noexcept {
    return std::ranges::any_of(kPackedStems, [&](std::string_view p) {
        if (stem == p) {
            return true;
        }
        if (!stem.starts_with(p)) {
            return false;
        }
        const std::string_view rest = stem.substr(p.size());
        return !rest.empty() && std::ranges::all_of(rest, [](char c) { return c >= '0' && c <= '9'; });
    });
}

// The name holds text or records at all.
bool is_data_stem(std::string_view stem) noexcept {
    return in(kMessageStems, stem) || in(kDiplomacyStems, stem) || in(kTextRecordStems, stem) ||
           in(kMixedStems, stem) || is_packed_stem(stem);
}

// The fixed-size sentence slots of a diplomacy entry.
Expected<std::vector<std::string>, TextError> diplomacy_slots(Span entry, std::string_view name) {
    const auto table = parse_text_table(entry, name);
    if (!table) {
        return Unexpected{table.error()};
    }
    std::vector<std::string> slots;
    if (table->payload.size() > kDiplomacyHeaderSize) {
        const Span body = table->payload.subspan(kDiplomacyHeaderSize);
        for (std::size_t at = 0; at + kDiplomacySlotSize <= body.size(); at += kDiplomacySlotSize) {
            slots.push_back(first_string(body.subspan(at, kDiplomacySlotSize)));
        }
    }
    return slots;
}
}  // namespace

std::string_view to_string(TextErrorCode code) noexcept {
    switch (code) {
        case TextErrorCode::too_short:
            return "too-short";
        case TextErrorCode::not_a_table:
            return "not-a-table";
        case TextErrorCode::bad_layout:
            return "bad-layout";
        case TextErrorCode::bad_index:
            return "bad-index";
        case TextErrorCode::bad_name:
            return "bad-name";
    }
    return "unknown";
}

std::string_view to_string(LayoutKind kind) noexcept {
    switch (kind) {
        case LayoutKind::empty:
            return "empty";
        case LayoutKind::other:
            return "other";
        case LayoutKind::packed_noheader:
            return "packed-noheader";
        case LayoutKind::binary:
            return "binary";
        case LayoutKind::packed:
            return "packed";
        case LayoutKind::diplomacy:
            return "diplomacy";
        case LayoutKind::message:
            return "message";
        case LayoutKind::records_text:
            return "records-text";
        case LayoutKind::records_mixed:
            return "records-mixed";
        case LayoutKind::records_binary:
            return "records-binary";
    }
    return "unknown";
}

std::span<const std::uint8_t> TextTable::record(std::size_t index) const noexcept {
    if (index >= count) {
        return {};
    }
    return payload.subspan(index * record_size, record_size);
}

Expected<TextTable, TextError> parse_text_table(std::span<const std::uint8_t> entry, std::string_view name) {
    if (entry.size() < kTableHeaderSize) {
        return Unexpected{
            make_error(TextErrorCode::too_short, name, 0,
                       std::format("entry has {} bytes, a table needs at least {}", entry.size(), kTableHeaderSize))};
    }
    const std::uint16_t count = u16_at(entry, 0);
    const std::uint16_t size = u16_at(entry, 2);
    const std::uint64_t expected = kTableHeaderSize + std::uint64_t{count} * size;
    if (count == 0 || size == 0 || expected != entry.size()) {
        return Unexpected{
            make_error(TextErrorCode::not_a_table, name, 0,
                       std::format("count {} x record size {} + {} header bytes = {}, but the entry has {} "
                                   "bytes",
                                   count, size, kTableHeaderSize, expected, entry.size()))};
    }
    return TextTable{.count = count, .record_size = size, .payload = entry.subspan(kTableHeaderSize)};
}

std::vector<std::string> packed_strings(std::span<const std::uint8_t> payload) {
    std::size_t end = payload.size();
    while (end > 0 && payload[end - 1] == 0) {
        --end;
    }
    std::vector<std::string> out;
    std::size_t start = 0;
    for (std::size_t i = 0; i < end; ++i) {
        if (payload[i] == 0) {
            out.emplace_back(as_view(payload.subspan(start, i - start)));
            start = i + 1;
        }
    }
    // The last non-empty string needs its NUL, which lies at index `end` when the block has padding.
    if (end > 0 && end < payload.size()) {
        out.emplace_back(as_view(payload.subspan(start, end - start)));
    }
    return out;
}

std::vector<std::string> record_strings(const TextTable& table) {
    std::vector<std::string> out;
    out.reserve(table.count);
    for (std::size_t i = 0; i < table.count; ++i) {
        out.push_back(first_string(table.record(i)));
    }
    return out;
}

Expected<std::string, TextError> record_string(const TextTable& table, std::size_t index, std::string_view name) {
    if (index >= table.count) {
        return Unexpected{make_error(TextErrorCode::bad_index, name, 0,
                                     std::format("record {} requested, the table has {} records", index, table.count))};
    }
    return first_string(table.record(index));
}

Expected<std::string, TextError> string_archive_name(StringTableKind kind, unsigned language) {
    if (language > static_cast<unsigned>(Language::polish)) {
        return Unexpected{make_error(TextErrorCode::bad_index, "<language>", 0,
                                     std::format("language {} requested, the game knows 0 to 5", language))};
    }
    static constexpr std::string_view kE[] = {"ESTRINGS", "ESTRGERM", "ESTRFREN", "ESTRSPAN", "ESTRITAL", "ESTRPOLI"};
    static constexpr std::string_view kH[] = {"HESTRNGS", "HGSTRNGS", "HFSTRNGS", "HSSTRNGS", "HISTRNGS", "HESTRNGS"};
    switch (kind) {
        case StringTableKind::e_strings:
            return std::string{kE[language]};
        case StringTableKind::h_strings:
            return std::string{kH[language]};
        case StringTableKind::r_strings:
            return std::format("RSTRING{}", language);
    }
    return std::string{};
}

Expected<std::string_view, TextError> StringTable::at(std::size_t number) const {
    if (number >= strings.size()) {
        return Unexpected{
            make_error(TextErrorCode::bad_index, "<string table>", 0,
                       std::format("string {} requested, the table has {} strings", number, strings.size()))};
    }
    return std::string_view{strings[number]};
}

Expected<StringTable, TextError> parse_string_table(std::span<const std::uint8_t> entry, std::string_view name) {
    const auto table = parse_text_table(entry, name);
    if (!table) {
        return Unexpected{table.error()};
    }
    if (table->count != 1) {
        return Unexpected{make_error(TextErrorCode::bad_layout, name, 0,
                                     std::format("a string table has count 1, this one {}", table->count))};
    }
    OPENMOO2_LOG_TRACE("formats", "{}: string table, {} bytes", log::untrusted(name), table->record_size);
    return StringTable{.strings = packed_strings(table->payload), .block_size = table->record_size};
}

Expected<std::string, TextError> parse_message(std::span<const std::uint8_t> entry, std::string_view name) {
    const auto table = parse_text_table(entry, name);
    if (!table) {
        return Unexpected{table.error()};
    }
    if (table->count != 1) {
        return Unexpected{make_error(TextErrorCode::bad_layout, name, 0,
                                     std::format("a message entry has count 1, this one {}", table->count))};
    }
    return first_string(table->record(0));
}

std::size_t DiplomacyEntry::non_empty() const noexcept {
    return static_cast<std::size_t>(std::ranges::count_if(slots, [](const std::string& s) { return !s.empty(); }));
}

Expected<DiplomacyEntry, TextError> parse_diplomacy(std::span<const std::uint8_t> entry, std::string_view name) {
    const auto table = parse_text_table(entry, name);
    if (!table) {
        return Unexpected{table.error()};
    }
    if (table->count != 1 || table->record_size != kDiplomacyRecordSize) {
        return Unexpected{make_error(TextErrorCode::bad_layout, name, 0,
                                     std::format("a diplomacy entry has count 1 and record size {}, this one {} and {}",
                                                 kDiplomacyRecordSize, table->count, table->record_size))};
    }
    DiplomacyEntry out;
    out.flag = table->payload[0];
    out.used_slots = table->payload[1];
    auto slots = diplomacy_slots(entry, name);
    if (!slots) {
        return Unexpected{slots.error()};
    }
    out.slots = std::move(*slots);
    return out;
}

Expected<std::vector<NamedRecord>, TextError> parse_named_records(const TextTable& table, std::size_t name_size,
                                                                  std::string_view name) {
    if (table.record_size <= name_size) {
        return Unexpected{make_error(TextErrorCode::bad_layout, name, 0,
                                     std::format("record size {} leaves no room for text after the {}-byte name",
                                                 table.record_size, name_size))};
    }
    std::vector<NamedRecord> out;
    out.reserve(table.count);
    for (std::size_t i = 0; i < table.count; ++i) {
        const Span rec = table.record(i);
        out.push_back({.name = first_string(rec.first(name_size)), .text = first_string(rec.subspan(name_size))});
    }
    return out;
}

bool is_text_archive(std::string_view stem) noexcept {
    return is_data_stem(stem);
}

EntryLayout classify_entry(std::string_view stem, std::span<const std::uint8_t> entry) {
    EntryLayout out;
    if (entry.empty()) {
        out.kind = LayoutKind::empty;
        return out;
    }
    if (!is_data_stem(stem)) {
        out.kind = LayoutKind::other;
        return out;
    }
    const auto table = parse_text_table(entry, stem);
    if (!table) {
        // TECHNAME, RACESTUF, PLAYSPEC, CUSTMSTR: entries without a table header
        std::size_t texty = 0;
        std::size_t zeros = 0;
        for (const std::uint8_t b : entry) {
            texty += (b == 0 || (b >= 0x20 && b < 0x7F) || b >= 0x80) ? 1 : 0;
            zeros += b == 0 ? 1 : 0;
        }
        if (texty * 10 >= entry.size() * 9 && zeros > 1) {
            const auto s = packed_strings(entry);
            out.kind = LayoutKind::packed_noheader;
            out.strings = s.size();
            for (const auto& x : s) {
                out.max_len = std::max(out.max_len, x.size());
            }
        } else {
            out.kind = LayoutKind::binary;
        }
        return out;
    }
    out.has_table = true;
    out.count = table->count;
    out.record_size = table->record_size;
    if (table->count == 1 && is_packed_stem(stem)) {
        const auto s = packed_strings(table->payload);
        out.kind = LayoutKind::packed;
        out.strings = s.size();
        for (const auto& x : s) {
            out.max_len = std::max(out.max_len, x.size());
        }
        std::size_t end = table->payload.size();
        while (end > 0 && table->payload[end - 1] == 0) {
            --end;
        }
        out.padding = table->payload.size() - end;
        return out;
    }
    if (table->count == 1 && in(kDiplomacyStems, stem) && table->record_size == kDiplomacyRecordSize) {
        const auto d = parse_diplomacy(entry, stem);
        out.kind = LayoutKind::diplomacy;
        if (d) {
            out.slots_used = d->non_empty();
        }
        out.header = {table->payload[0], table->payload[1]};
        return out;
    }
    if (table->count == 1 && in(kMessageStems, stem)) {
        const std::string s = first_string(table->record(0));
        out.kind = LayoutKind::message;
        out.message_empty = s.empty();
        out.max_len = s.size();
        return out;
    }
    const auto rs = record_strings(*table);
    out.non_empty =
        static_cast<std::size_t>(std::ranges::count_if(rs, [](const std::string& s) { return !s.empty(); }));
    if (in(kTextRecordStems, stem)) {
        out.kind = LayoutKind::records_text;
        for (const auto& x : rs) {
            out.max_len = std::max(out.max_len, x.size());
        }
        return out;
    }
    out.kind = out.non_empty != 0 ? LayoutKind::records_mixed : LayoutKind::records_binary;
    return out;
}

std::vector<std::string> entry_strings(std::string_view stem, std::span<const std::uint8_t> entry) {
    const EntryLayout lay = classify_entry(stem, entry);
    if (lay.kind == LayoutKind::packed_noheader) {
        return packed_strings(entry);
    }
    const auto table = parse_text_table(entry, stem);
    if (!table) {
        return {};
    }
    switch (lay.kind) {
        case LayoutKind::packed:
            return packed_strings(table->payload);
        case LayoutKind::message:
        case LayoutKind::records_text:
            return record_strings(*table);
        case LayoutKind::diplomacy: {
            auto d = parse_diplomacy(entry, stem);
            std::vector<std::string> out;
            if (d) {
                for (auto& s : d->slots) {
                    if (!s.empty()) {
                        out.push_back(std::move(s));
                    }
                }
            }
            return out;
        }
        default:
            return {};
    }
}

std::vector<TextToken> tokenize(std::string_view text) {
    std::vector<TextToken> out;
    for (const char ch : text) {
        const auto b = static_cast<std::uint8_t>(ch);
        if (b >= 0x20 && b < 0x80) {
            if (out.empty() || out.back().kind != TokenKind::literal) {
                out.push_back({.kind = TokenKind::literal, .code = 0, .text = {}});
            }
            out.back().text += ch;
            continue;
        }
        const TokenKind kind = b < 0x20                                            ? TokenKind::control
                               : (b >= kPlaceholderFirst && b <= kPlaceholderLast) ? TokenKind::placeholder
                                                                                   : TokenKind::high;
        out.push_back({.kind = kind, .code = b, .text = {}});
    }
    return out;
}

std::size_t count_codes(std::string_view text) noexcept {
    return static_cast<std::size_t>(std::ranges::count_if(text, [](char c) {
        const auto b = static_cast<std::uint8_t>(c);
        return b < 0x20 || b >= 0x80;
    }));
}

std::string escape_text(std::string_view text) {
    std::string out;
    for (const char ch : text) {
        const auto b = static_cast<std::uint8_t>(ch);
        if (b == '\\') {
            out += "\\\\";
        } else if (b >= 0x20 && b < 0x7F) {
            out += ch;
        } else {
            out += std::format("\\x{:02x}", b);
        }
    }
    return out;
}

}  // namespace openmoo2::formats
