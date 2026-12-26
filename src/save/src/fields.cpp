// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading and writing any named field of a save by region, index and field name (the lists are in field_tables.cpp).
#include "openmoo2/save/fields.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>

#include "codec.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::save {
namespace {

using Span = std::span<const std::uint8_t>;

// Where the bytes of a region live in a SaveFile.
enum class Store : std::uint8_t { header, colony, planet, star, player, ship, leader, count, tail };

// Which member of SaveFile holds a region; every other name lies behind the ship table.
Store store_of(std::string_view region) {
    if (region == "header") {
        return Store::header;
    }
    if (region == "colony") {
        return Store::colony;
    }
    if (region == "planet") {
        return Store::planet;
    }
    if (region == "star") {
        return Store::star;
    }
    if (region == "player") {
        return Store::player;
    }
    if (region == "ship") {
        return Store::ship;
    }
    if (region == "leader") {
        return Store::leader;
    }
    if (region == "planet_count" || region == "star_count" || region == "player_count" || region == "ship_count") {
        return Store::count;
    }
    return Store::tail;
}

// The table count a region name ending in "_count" stands for.
template <class S>
auto* count_member(S& s, std::string_view region) {
    if (region == "planet_count") {
        return &s.planet_count;
    }
    if (region == "star_count") {
        return &s.star_count;
    }
    if (region == "player_count") {
        return &s.player_count;
    }
    return &s.ship_count;
}

// Every refusal of the field access. The log stops before a quoted text, which can be a value of the file.
SaveError make_error(SaveErrorCode code, std::string_view file, std::uint64_t offset, const std::string& detail) {
    OPENMOO2_LOG_DEBUG("save", "{}: field access refused ({}) at offset 0x{:X}: {}", log::untrusted(file),
                       to_string(code), offset, log::untrusted(std::string_view{detail}.substr(0, detail.find(" '"))));
    return {.code = code,
            .file = std::string{file},
            .offset = offset,
            .message = std::format("{}: at offset 0x{:X}: {}", file, offset, detail)};
}

// File offset of record `index`, and "region[index].field" for messages.
std::uint64_t record_offset(const RegionDef& r, std::size_t index) {
    return r.start + static_cast<std::uint64_t>(index) * r.element_size;
}

std::string label(const RegionDef& r, std::size_t index, std::string_view field = {}) {
    return field.empty() ? std::format("{}[{}]", r.name, index) : std::format("{}[{}].{}", r.name, index, field);
}

// The type of a field in words: "u16", "text of 15 bytes".
std::string kind_text(const FieldDef& f) {
    switch (f.kind) {
        case FieldKind::unsigned_int:
            return std::format("u{}", 8 * f.size);
        case FieldKind::signed_int:
            return std::format("i{}", 8 * f.size);
        case FieldKind::text:
            return std::format("text of {} bytes", f.size);
        case FieldKind::hex:
            return std::format("{} bytes", f.size);
    }
    return {};
}

// Records of a region: the colony and ship tables are longer in a game with more room (SaveLayout::more_room).
std::size_t records_of(const SaveFile& s, const RegionDef& r) {
    switch (store_of(r.name)) {
        case Store::colony:
            return s.colonies.size();
        case Store::ship:
            return s.ships.size();
        default:
            return r.count;
    }
}

// The bytes of one record (a copy) or an error.
Expected<Bytes, SaveError> load_record(const SaveFile& s, const RegionDef& r, std::size_t index,
                                       std::string_view file) {
    const std::uint64_t at = record_offset(r, index);
    if (index >= records_of(s, r)) {
        return Unexpected{make_error(
            SaveErrorCode::unknown_field, file, at,
            std::format("{} does not exist: region '{}' has {} record(s)", label(r, index), r.name, records_of(s, r)))};
    }
    const auto missing = [&](std::size_t have) {
        return make_error(
            SaveErrorCode::too_short, file, at,
            std::format("{} lies outside the data ({} of {} bytes present)", label(r, index), have, r.element_size));
    };
    const auto typed = [&](const auto& table) -> Expected<Bytes, SaveError> {
        if (index >= table.size()) {
            return Unexpected{make_error(
                SaveErrorCode::unknown_field, file, at,
                std::format("{} does not exist: the table holds {} record(s)", label(r, index), table.size()))};
        }
        return detail::encode_record(table[index]);
    };
    switch (store_of(r.name)) {
        case Store::header:
            return detail::encode_record(s.header);
        case Store::colony:
            return typed(s.colonies);
        case Store::planet:
            return typed(s.planets);
        case Store::star:
            return typed(s.stars);
        case Store::player:
            return typed(s.players);
        case Store::ship:
            return typed(s.ships);
        case Store::leader: {
            const std::uint64_t from = at - kStarGapOffset;
            if (from + r.element_size > s.star_gap.size()) {
                return Unexpected{missing(from < s.star_gap.size() ? s.star_gap.size() - from : 0)};
            }
            return Bytes(s.star_gap.begin() + static_cast<std::ptrdiff_t>(from),
                         s.star_gap.begin() + static_cast<std::ptrdiff_t>(from + r.element_size));
        }
        case Store::count: {
            const auto value = *count_member(s, r.name);
            return Bytes{static_cast<std::uint8_t>(value & 0xFF), static_cast<std::uint8_t>(value >> 8)};
        }
        case Store::tail: {
            const std::uint64_t from = at - kTailOffset;
            if (at < kTailOffset || from + r.element_size > s.tail.size()) {
                return Unexpected{missing(at < kTailOffset || from >= s.tail.size() ? 0 : s.tail.size() - from)};
            }
            return Bytes(s.tail.begin() + static_cast<std::ptrdiff_t>(from),
                         s.tail.begin() + static_cast<std::ptrdiff_t>(from + r.element_size));
        }
    }
    return Unexpected{make_error(SaveErrorCode::unknown_field, file, at, "unknown region")};
}

// Puts the bytes back (typed records are decoded again, so their members follow).
void store_record(SaveFile& s, const RegionDef& r, std::size_t index, Span bytes) {
    const std::uint64_t at = record_offset(r, index);
    switch (store_of(r.name)) {
        case Store::header:
            detail::decode_record(bytes, s.header);
            break;
        case Store::colony:
            detail::decode_record(bytes, s.colonies[index]);
            break;
        case Store::planet:
            detail::decode_record(bytes, s.planets[index]);
            break;
        case Store::star:
            detail::decode_record(bytes, s.stars[index]);
            break;
        case Store::player:
            detail::decode_record(bytes, s.players[index]);
            break;
        case Store::ship:
            detail::decode_record(bytes, s.ships[index]);
            break;
        case Store::leader:
            std::ranges::copy(bytes, s.star_gap.begin() + static_cast<std::ptrdiff_t>(at - kStarGapOffset));
            break;
        case Store::count:
            *count_member(s, r.name) = static_cast<std::uint16_t>(bytes[0] | (bytes[1] << 8));
            break;
        case Store::tail:
            std::ranges::copy(bytes, s.tail.begin() + static_cast<std::ptrdiff_t>(at - kTailOffset));
            break;
    }
}

// A little-endian number of the field's width, sign extended for signed fields.
std::int64_t read_number(Span rec, const FieldDef& f) {
    std::uint64_t u = 0;
    for (std::size_t i = 0; i < f.size; ++i) {
        u |= static_cast<std::uint64_t>(rec[f.offset + i]) << (8 * i);
    }
    if (f.kind == FieldKind::signed_int) {
        const std::uint64_t sign = std::uint64_t{1} << (8 * f.size - 1);
        return static_cast<std::int64_t>(u ^ sign) - static_cast<std::int64_t>(sign);
    }
    return static_cast<std::int64_t>(u);
}

// One field of a record as number, text (up to the NUL) or hex string.
FieldValue read_field(Span rec, const FieldDef& f) {
    FieldValue v{.name = std::string{f.name}};
    switch (f.kind) {
        case FieldKind::unsigned_int:
        case FieldKind::signed_int:
            v.number = read_number(rec, f);
            break;
        case FieldKind::text: {
            const auto field = rec.subspan(f.offset, f.size);
            const auto nul = std::ranges::find(field, std::uint8_t{0});
            v.text.assign(field.begin(), nul);
            v.is_text = true;
            break;
        }
        case FieldKind::hex:
            for (std::size_t i = 0; i < f.size; ++i) {
                v.text += std::format("{:02x}", rec[f.offset + i]);
            }
            v.is_text = true;
            v.is_hex = true;
            break;
    }
    return v;
}

// All fields of the region's table, read from `rec`.
std::vector<FieldValue> describe_bytes(std::string_view region, Span rec) {
    std::vector<FieldValue> out;
    const RegionDef* r = find_region(region);
    if (r == nullptr) {
        std::abort();  // a typed record without a region table: a bug caught by the tests
    }
    out.reserve(r->fields.size());
    for (const FieldDef& f : r->fields) {
        out.push_back(read_field(rec, f));
    }
    return out;
}

struct Located {
    const RegionDef* region = nullptr;
    const FieldDef* field = nullptr;
};

// The definitions of a region and, when `field` is not empty, of one of its fields.
Expected<Located, SaveError> locate(std::string_view region, std::size_t index, std::string_view field,
                                    std::string_view file) {
    const RegionDef* r = find_region(region);
    if (r == nullptr) {
        return Unexpected{
            make_error(SaveErrorCode::unknown_field, file, 0, std::format("unknown region '{}'", region))};
    }
    if (field.empty()) {
        return Located{r, nullptr};
    }
    const FieldDef* f = find_field(*r, field);
    if (f == nullptr) {
        return Unexpected{make_error(SaveErrorCode::unknown_field, file, record_offset(*r, index),
                                     std::format("{} has no field '{}'", label(*r, index), field))};
    }
    return Located{r, f};
}

}  // namespace

const RegionDef* find_region(std::string_view name) noexcept {
    const auto all = regions();
    const auto it = std::ranges::find(all, name, &RegionDef::name);
    return it == all.end() ? nullptr : &*it;
}

const FieldDef* find_field(const RegionDef& region, std::string_view name) noexcept {
    const auto it = std::ranges::find(region.fields, name, &FieldDef::name);
    return it == region.fields.end() ? nullptr : &*it;
}

Expected<std::vector<FieldValue>, SaveError> describe_region(const SaveFile& save, std::string_view region,
                                                             std::size_t index, std::string_view file) {
    const auto where = locate(region, index, {}, file);
    if (!where) {
        return Unexpected{where.error()};
    }
    const auto bytes = load_record(save, *where->region, index, file);
    if (!bytes) {
        return Unexpected{bytes.error()};
    }
    return describe_bytes(region, *bytes);
}

Expected<FieldValue, SaveError> get_field(const SaveFile& save, std::string_view region, std::size_t index,
                                          std::string_view field, std::string_view file) {
    const auto where = locate(region, index, field, file);
    if (!where) {
        return Unexpected{where.error()};
    }
    const auto bytes = load_record(save, *where->region, index, file);
    if (!bytes) {
        return Unexpected{bytes.error()};
    }
    return read_field(*bytes, *where->field);
}

std::optional<SaveError> set_field(SaveFile& save, std::string_view region, std::size_t index, std::string_view field,
                                   std::int64_t value, std::string_view file) {
    const auto where = locate(region, index, field, file);
    if (!where) {
        return where.error();
    }
    const FieldDef& f = *where->field;
    const std::uint64_t at = record_offset(*where->region, index) + f.offset;
    if (f.kind != FieldKind::unsigned_int && f.kind != FieldKind::signed_int) {
        return make_error(SaveErrorCode::value_out_of_range, file, at,
                          std::format("{}: is a {} field, not a number (value {})", label(*where->region, index, field),
                                      kind_text(f), value));
    }
    const int bits = 8 * f.size;
    const std::int64_t lo = f.kind == FieldKind::signed_int ? -(std::int64_t{1} << (bits - 1)) : 0;
    const std::int64_t hi =
        f.kind == FieldKind::signed_int ? (std::int64_t{1} << (bits - 1)) - 1 : (std::int64_t{1} << bits) - 1;
    if (value < lo || value > hi) {
        return make_error(SaveErrorCode::value_out_of_range, file, at,
                          std::format("{}: value {} does not fit {} ({}..{})", label(*where->region, index, field),
                                      value, kind_text(f), lo, hi));
    }
    auto bytes = load_record(save, *where->region, index, file);
    if (!bytes) {
        return bytes.error();
    }
    const auto u = static_cast<std::uint64_t>(value);
    for (std::size_t i = 0; i < f.size; ++i) {
        (*bytes)[f.offset + i] = static_cast<std::uint8_t>(u >> (8 * i));
    }
    store_record(save, *where->region, index, *bytes);
    OPENMOO2_LOG_TRACE("save", "{}[{}].{} set to {}", log::untrusted(region), index, log::untrusted(field), value);
    return std::nullopt;
}

std::optional<SaveError> set_field_text(SaveFile& save, std::string_view region, std::size_t index,
                                        std::string_view field, std::string_view value, std::string_view file) {
    const auto where = locate(region, index, field, file);
    if (!where) {
        return where.error();
    }
    const FieldDef& f = *where->field;
    const std::string name = label(*where->region, index, field);
    const std::uint64_t at = record_offset(*where->region, index) + f.offset;
    const auto fail = [&](const std::string& detail) {
        return make_error(SaveErrorCode::value_out_of_range, file, at, std::format("{}: {}", name, detail));
    };
    Bytes data(f.size, 0);
    if (f.kind == FieldKind::text) {
        if (value.size() > static_cast<std::size_t>(f.size) - 1U) {
            return fail(
                std::format("text '{}' has {} bytes, the field holds at most {}", value, value.size(), f.size - 1));
        }
        if (value.find('\0') != std::string_view::npos) {
            return fail(std::format("text '{}' contains a NUL byte", value));
        }
        std::ranges::copy(value, data.begin());
    } else if (f.kind == FieldKind::hex) {
        if (value.size() != static_cast<std::size_t>(f.size) * 2) {
            return fail(
                std::format("hex string '{}' has {} digits, the field needs {}", value, value.size(), f.size * 2));
        }
        for (std::size_t i = 0; i < value.size(); ++i) {
            const char c = value[i];
            int digit = -1;
            if (c >= '0' && c <= '9') {
                digit = c - '0';
            } else if (c >= 'a' && c <= 'f') {
                digit = c - 'a' + 10;
            } else if (c >= 'A' && c <= 'F') {
                digit = c - 'A' + 10;
            }
            if (digit < 0) {
                return fail(std::format("hex string '{}' has the non-hex character '{}' at digit {}", value, c, i));
            }
            data[i / 2] = static_cast<std::uint8_t>(data[i / 2] | (digit << (i % 2 == 0 ? 4 : 0)));
        }
    } else {
        return fail(std::format("is a {} field, not a text (value '{}')", kind_text(f), value));
    }
    auto bytes = load_record(save, *where->region, index, file);
    if (!bytes) {
        return bytes.error();
    }
    std::ranges::copy(data, bytes->begin() + f.offset);
    store_record(save, *where->region, index, *bytes);
    OPENMOO2_LOG_TRACE("save", "{}[{}].{} set from a text of {} characters", log::untrusted(region), index,
                       log::untrusted(field), value.size());
    return std::nullopt;
}

std::vector<FieldValue> describe(const SaveHeader& r) {
    return describe_bytes("header", detail::encode_record(r));
}
std::vector<FieldValue> describe(const Colony& r) {
    return describe_bytes("colony", detail::encode_record(r));
}
std::vector<FieldValue> describe(const Planet& r) {
    return describe_bytes("planet", detail::encode_record(r));
}
std::vector<FieldValue> describe(const Star& r) {
    return describe_bytes("star", detail::encode_record(r));
}
std::vector<FieldValue> describe(const Player& r) {
    return describe_bytes("player", detail::encode_record(r));
}
std::vector<FieldValue> describe(const Ship& r) {
    return describe_bytes("ship", detail::encode_record(r));
}

}  // namespace openmoo2::save
