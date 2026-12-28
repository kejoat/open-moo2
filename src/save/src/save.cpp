// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The original's save file in memory: field lists per record, reading (bytes -> fields), writing (fields -> bytes, on
// top of the bytes read), layout checks and the file helpers. The named fields for dumps and edits are in fields.cpp.
#include "openmoo2/save/save.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <fstream>
#include <type_traits>

#include "codec.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "tail_values.hpp"

namespace openmoo2::save {
namespace {

using Span = std::span<const std::uint8_t>;
using MutSpan = std::span<std::uint8_t>;

// One list of fields per record type (visit_*), used by three visitors: Reader (bytes -> fields), Writer (fields ->
// bytes) and Dumper (fields -> names and values). `idx` >= 0 marks an array element. Offsets are inside the record.

[[noreturn]] void bug_out_of_record() {
    std::abort();  // a field list that does not fit its record is a bug in this file, caught by the unit tests
}

// The text field at `off`: its bytes up to the first NUL.
std::string read_text(Span bytes, std::size_t off, std::size_t size) {
    if (off + size > bytes.size()) {
        bug_out_of_record();
    }
    const auto field = bytes.subspan(off, size);
    const auto nul = std::ranges::find(field, std::uint8_t{0});
    return {field.begin(), nul};
}

// Visitor that fills the named fields from a record's bytes (little-endian).
struct Reader {
    Span in;
    template <class T>
    void num(const char*, int, std::size_t off, T& v) const {
        using U = std::make_unsigned_t<T>;
        if (off + sizeof(T) > in.size()) {
            bug_out_of_record();
        }
        U u = 0;
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            u = static_cast<U>(u | (static_cast<U>(in[off + i]) << (8 * i)));
        }
        v = static_cast<T>(u);
    }
    void text(const char*, std::size_t off, std::size_t size, std::string& v) const { v = read_text(in, off, size); }
};

// Visitor that writes the named fields into a record's bytes.
struct Writer {
    MutSpan out;
    std::string* problem = nullptr;  // receives the first field that does not fit
    template <class T>
    void num(const char*, int, std::size_t off, const T& v) const {
        using U = std::make_unsigned_t<T>;
        if (off + sizeof(T) > out.size()) {
            bug_out_of_record();
        }
        const auto u = static_cast<U>(v);
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            out[off + i] = static_cast<std::uint8_t>(u >> (8 * i));
        }
    }
    // Only a changed string is rewritten, so unnamed bytes behind the NUL of an untouched one survive.
    void text(const char* name, std::size_t off, std::size_t size, const std::string& v) const {
        if (read_text(out, off, size) == v) {
            return;
        }
        if (v.size() > size - 1 || v.find('\0') != std::string::npos) {
            if (problem != nullptr && problem->empty()) {
                *problem = v.size() > size - 1 ? std::format("{}: text '{}' has {} bytes, the field holds at most {}",
                                                             name, v, v.size(), size - 1)
                                               : std::format("{}: text '{}' contains a NUL byte", name, v);
            }
            return;
        }
        std::fill_n(out.begin() + static_cast<std::ptrdiff_t>(off), size, std::uint8_t{0});
        std::copy_n(v.begin(), v.size(), out.begin() + static_cast<std::ptrdiff_t>(off));
    }
};

// The field lists: own name, array index (-1 none), offset in the record and the member it belongs to.
template <class R, class V>
void visit_header(R& r, V& v) {
    v.num("header_u32_0", -1, 0x00, r.header_u32_0);
    v.text("description", 0x04, 37, r.description);
    v.num("stardate_x10", -1, 0x29, r.stardate_x10);
    v.num("save_counter", -1, 0x43, r.save_counter);
    v.num("rng_seed", -1, 0x257, r.rng_seed);
    v.num("colony_slot_high_water", -1, 0x25B, r.colony_slot_high_water);
}

template <class R, class V>
void visit_colony(R& r, V& v) {
    v.num("owner", -1, 0, r.owner);
    v.num("planet", -1, 2, r.planet);
    v.num("population", -1, 0x0A, r.population);
    for (std::size_t k = 0; k < 16; ++k) {
        v.num("pop_job", static_cast<int>(k), 0x0C + 4 * k, r.pop_job[k]);
    }
    for (std::size_t k = 0; k < 8; ++k) {
        v.num("growth_acc_race", static_cast<int>(k), 0xB4 + 2 * k, r.growth_acc_race[k]);
    }
    for (std::size_t k = 0; k < 8; ++k) {
        v.num("growth_race", static_cast<int>(k), 0xC8 + 2 * k, r.growth_race[k]);
    }
    v.num("age_turns", -1, 0xDC, r.age_turns);
    v.num("food", -1, 0xE7, r.food);
    v.num("industry", -1, 0xE9, r.industry);
    v.num("research", -1, 0xEB, r.research);
    v.num("bc_gross", -1, 0xED, r.bc_gross);
    v.num("bc_net_negated", -1, 0xF9, r.bc_net_negated);
    for (std::size_t k = 0; k < 8; ++k) {
        v.num("queue", static_cast<int>(k), 0x115 + 2 * k, r.queue[k]);
    }
}

template <class R, class V>
void visit_planet(R& r, V& v) {
    v.num("colony", -1, 0, r.colony);
    v.num("star", -1, 2, r.star);
    v.num("orbit", -1, 3, r.orbit);
    v.num("kind", -1, 4, r.kind);
    v.num("size", -1, 5, r.size);
    v.num("gravity", -1, 6, r.gravity);
    v.num("unk7", -1, 7, r.unk7);
    v.num("type", -1, 8, r.type);
    v.num("scenery", -1, 9, r.scenery);
    v.num("richness", -1, 10, r.richness);
    v.num("base_food", -1, 11, r.base_food);
    v.num("terraform", -1, 12, r.terraform);
    v.num("size_value", -1, 13, r.size_value);
    v.num("constructed", -1, 14, r.constructed);
    v.num("special", -1, 15, r.special);
    v.num("unk16", -1, 16, r.unk16);
}

template <class R, class V>
void visit_star(R& r, V& v) {
    v.text("name", 0, 15, r.name);
    v.num("x", -1, 15, r.x);
    v.num("y", -1, 17, r.y);
    v.num("size", -1, 19, r.size);
    v.num("unk20", -1, 20, r.unk20);
    v.num("color", -1, 22, r.color);
    for (std::size_t k = 0; k < 5; ++k) {
        v.num("orbit", static_cast<int>(k), 0x4A + 2 * k, r.orbit[k]);
    }
}

template <class R, class V>
void visit_player(R& r, V& v) {
    v.text("leader", 1, 20, r.leader);
    v.text("race", 0x15, 15, r.race);
    v.num("treasury_bc", -1, 0x32, r.treasury_bc);
    v.num("population_total", -1, 0xA6, r.population_total);
    v.num("food_produced", -1, 0xA8, r.food_produced);
    v.num("industry_total", -1, 0xAA, r.industry_total);
    v.num("research_total", -1, 0xAC, r.research_total);
    v.num("bc_gross", -1, 0xAE, r.bc_gross);
    v.num("food_net", -1, 0xB0, r.food_net);
    v.num("bc_net", -1, 0xB2, r.bc_net);
    v.num("bc_upkeep", -1, 0xB4, r.bc_upkeep);
    v.num("research_accumulated", -1, 0x1EB, r.research_accumulated);
    v.num("research_target", -1, 0x321, r.research_target);
    v.num("food_deficit_turns", -1, 0x7EC, r.food_deficit_turns);
}

template <class R, class V>
void visit_ship(R& r, V& v) {
    v.text("name", 0, 16, r.name);
    v.num("owner", -1, 0x63, r.owner);  // +0x5D is the empire that built it
    v.num("mode", -1, 0x64, r.mode);
    v.num("star_or_trip", -1, 0x65, r.star_or_trip);
    v.num("x", -1, 0x67, r.x);
    v.num("y", -1, 0x69, r.y);
    v.num("trip_turns", -1, 0x6C, r.trip_turns);
    v.num("trip_turns_left", -1, 0x6D, r.trip_turns_left);
}

// Decode: copy the record's bytes into `raw`, then read the named fields.
template <class Rec, class VisitFn>
Rec decode(Span bytes, VisitFn fn) {
    Rec r;
    if constexpr (requires { r.raw.set_wide(true); }) {
        r.raw.set_wide(bytes.size() == r.raw.kWide);  // a record of a game for 13 empires
    }
    std::copy(bytes.begin(), bytes.end(), r.raw.begin());
    const Reader reader{bytes};
    fn(r, reader);
    return r;
}

// Encode: start from `raw`, write the named fields over it.
template <class Rec, class VisitFn>
void encode(const Rec& r, MutSpan out, VisitFn fn, std::string* problem = nullptr) {
    std::copy(r.raw.begin(), r.raw.end(), out.begin());
    const Writer writer{out, problem};
    fn(r, writer);
}

// Unchecked little-endian u16 (the table counts): the caller has checked the file's length.
std::uint16_t read_u16(Span in, std::size_t off) {
    return static_cast<std::uint16_t>(in[off] | (in[off + 1] << 8));
}

void write_u16(MutSpan out, std::size_t off, std::uint16_t v) {
    out[off] = static_cast<std::uint8_t>(v & 0xFF);
    out[off + 1] = static_cast<std::uint8_t>(v >> 8);
}

// Every refusal of this file is made here. The log gets the detail up to a quoted text (it can be a name from the
// game).
SaveError make_error(SaveErrorCode code, std::string_view file, std::uint64_t offset, const std::string& detail) {
    OPENMOO2_LOG_DEBUG("save", "{} refused ({}) at offset 0x{:X}: {}", log::untrusted(file), to_string(code), offset,
                       std::string_view{detail}.substr(0, std::min(detail.find(" '"), detail.find(" \""))));
    return {.code = code,
            .file = std::string{file},
            .offset = offset,
            .message = std::format("{}: at offset 0x{:X}: {}", file, offset, detail)};
}

}  // namespace

std::string_view to_string(SaveErrorCode code) noexcept {
    switch (code) {
        case SaveErrorCode::too_short:
            return "too-short";
        case SaveErrorCode::count_out_of_range:
            return "count-out-of-range";
        case SaveErrorCode::bad_table_size:
            return "bad-table-size";
        case SaveErrorCode::io:
            return "io";
        case SaveErrorCode::unknown_field:
            return "unknown-field";
        case SaveErrorCode::value_out_of_range:
            return "value-out-of-range";
        case SaveErrorCode::not_original_layout:
            return "not-original-layout";
        case SaveErrorCode::remake_save:
            return "remake-save";
        case SaveErrorCode::newer_program:
            return "newer-program";
        case SaveErrorCode::held:
            return "held";
        case SaveErrorCode::path_too_long:
            return "path-too-long";
    }
    return "unknown";
}

SaveLayout SaveLayout::of(const SaveFile& save) noexcept {
    return {.planet_slots = save.planets.size(),
            .star_slots = save.stars.size(),
            .wide = save.players.size() > kPlayerSlots,
            .colony_slots = save.colonies.size(),
            .ship_slots = save.ships.size()};
}

std::size_t SaveLayout::wide_tail_size() const noexcept {
    return wide ? detail::kWideTailSize : 0;
}

std::uint64_t SaveFile::file_size() const noexcept {
    return SaveLayout::of(*this).tail_offset() + tail.size() + wide_tail.size();
}

Expected<SaveFile, SaveError> parse_save(Span data, std::string_view name, SaveLayout layout) {
    if (layout.planet_slots < kPlanetSlots || layout.star_slots < kStarSlots) {
        return Unexpected{make_error(SaveErrorCode::bad_table_size, name, 0,
                                     std::format("layout of {} planet and {} star slots is below the original's {} "
                                                 "and {}",
                                                 layout.planet_slots, layout.star_slots, kPlanetSlots, kStarSlots))};
    }
    if (layout.colony_slots < kColonySlots || layout.ship_slots < kShipSlots) {
        return Unexpected{
            make_error(SaveErrorCode::bad_table_size, name, 0,
                       std::format("layout of {} colony and {} ship slots is below the original's {} and {}",
                                   layout.colony_slots, layout.ship_slots, kColonySlots, kShipSlots))};
    }
    const std::size_t tail_at = layout.tail_offset();
    if (data.size() < tail_at + layout.wide_tail_size()) {
        return Unexpected{
            make_error(SaveErrorCode::too_short, name, data.size(),
                       std::format("{} bytes; a save needs at least {} (0x{:X}) bytes up to the end "
                                   "of the ship table",
                                   data.size(), tail_at + layout.wide_tail_size(), tail_at + layout.wide_tail_size()))};
    }
    // The header and the five record tables, every slot.
    SaveFile s;
    s.header = decode<SaveHeader>(data.first(kHeaderSize), [](auto& r, const Reader& v) { visit_header(r, v); });
    const auto table = [&](auto& out, std::size_t base, std::size_t stride, std::size_t slots, auto fn) {
        using Rec = typename std::decay_t<decltype(out)>::value_type;
        out.reserve(slots);
        for (std::size_t i = 0; i < slots; ++i) {
            out.push_back(decode<Rec>(data.subspan(base + i * stride, stride), fn));
        }
    };
    const SaveLayout& l = layout;
    table(s.colonies, kColonyOffset, l.colony_size(), l.colony_slots,
          [](auto& r, const Reader& v) { visit_colony(r, v); });
    table(s.planets, l.at(kPlanetOffset), kPlanetSize, l.planet_slots,
          [](auto& r, const Reader& v) { visit_planet(r, v); });
    table(s.stars, l.star_offset(), l.star_size(), l.star_slots, [](auto& r, const Reader& v) { visit_star(r, v); });
    table(s.players, l.at(kPlayerOffset), l.player_size(), l.player_slots(),
          [](auto& r, const Reader& v) { visit_player(r, v); });
    table(s.ships, l.at(kShipOffset), kShipSize, l.ship_slots, [](auto& r, const Reader& v) { visit_ship(r, v); });
    // The table counts and the two parts without a description yet (kept as bytes).
    s.planet_count = read_u16(data, l.at(kPlanetCountOffset));
    s.star_count = read_u16(data, l.star_count_offset());
    s.player_count = read_u16(data, l.at(kPlayerCountOffset));
    s.ship_count = read_u16(data, l.at(kShipCountOffset));
    s.star_gap.assign(data.begin() + static_cast<std::ptrdiff_t>(l.star_gap_offset()),
                      data.begin() + static_cast<std::ptrdiff_t>(l.at(kPlayerCountOffset)));
    const auto tail_end = data.end() - static_cast<std::ptrdiff_t>(l.wide_tail_size());
    s.tail.assign(data.begin() + static_cast<std::ptrdiff_t>(tail_at), tail_end);
    s.wide_tail.assign(tail_end, data.end());
    // A count above its table means a damaged file.
    const struct {
        std::size_t offset;
        std::uint16_t value;
        std::size_t slots;
        const char* what;
    } counts[] = {{l.at(kPlanetCountOffset), s.planet_count, l.planet_slots, "planet"},
                  {l.star_count_offset(), s.star_count, l.star_slots, "star"},
                  {l.at(kPlayerCountOffset), s.player_count, l.player_slots(), "player"},
                  {l.at(kShipCountOffset), s.ship_count, l.ship_slots, "ship"}};
    for (const auto& c : counts) {
        if (c.value > c.slots) {
            return Unexpected{
                make_error(SaveErrorCode::count_out_of_range, name, c.offset,
                           std::format("{} count is {}, the table has only {} slots", c.what, c.value, c.slots))};
        }
    }
    OPENMOO2_LOG_TRACE("save", "{}: {} bytes read, {} stars, {} planets, {} empires, {} ships", log::untrusted(name),
                       data.size(), s.star_count, s.planet_count, s.player_count, s.ship_count);
    return s;
}

Expected<Bytes, SaveError> serialize_save(const SaveFile& s, std::string_view name) {
    const SaveLayout l = SaveLayout::of(s);
    // Every table but that of the empires may be larger than the original's (SaveLayout), never smaller.
    const struct {
        std::size_t have;
        std::size_t want;
        bool at_least;
        const char* what;
    } sizes[] = {{s.colonies.size(), kColonySlots, true, "colony"},
                 {s.planets.size(), kPlanetSlots, true, "planet"},
                 {s.stars.size(), kStarSlots, true, "star"},
                 {s.players.size(), l.player_slots(), false, "player"},
                 {s.ships.size(), kShipSlots, true, "ship"},
                 {s.star_gap.size(), kPlayerCountOffset - kStarGapOffset, false, "star gap"},
                 {s.wide_tail.size(), l.wide_tail_size(), false, "values of the empires 8 to 12"}};
    for (const auto& c : sizes) {
        if (c.at_least ? c.have < c.want : c.have != c.want) {
            return Unexpected{make_error(SaveErrorCode::bad_table_size, name, 0,
                                         std::format("{} table has {} entries, expected {}{}", c.what, c.have,
                                                     c.at_least ? "at least " : "", c.want))};
        }
    }
    const struct {
        std::size_t offset;
        std::uint16_t value;
        std::size_t slots;
        const char* what;
    } counts[] = {{l.at(kPlanetCountOffset), s.planet_count, l.planet_slots, "planet"},
                  {l.star_count_offset(), s.star_count, l.star_slots, "star"},
                  {l.at(kPlayerCountOffset), s.player_count, l.player_slots(), "player"},
                  {l.at(kShipCountOffset), s.ship_count, l.ship_slots, "ship"}};
    for (const auto& c : counts) {
        if (c.value > c.slots) {
            return Unexpected{
                make_error(SaveErrorCode::count_out_of_range, name, c.offset,
                           std::format("{} count is {}, the table has only {} slots", c.what, c.value, c.slots))};
        }
    }
    // All records are of the size of the game's layout.
    const auto of_layout = [&l](const auto& records) {
        return std::ranges::all_of(records, [&l](const auto& r) { return r.raw.wide() == l.wide; });
    };
    if (!of_layout(s.colonies) || !of_layout(s.stars) || !of_layout(s.players)) {
        return Unexpected{make_error(
            SaveErrorCode::bad_table_size, name, 0,
            std::format("records of another size than those of a game with {} player slots", l.player_slots()))};
    }
    // Header and every record over their old bytes; the first value that does not fit is reported.
    Bytes out(l.tail_offset() + s.tail.size() + s.wide_tail.size());
    const MutSpan all{out};
    std::string problem;
    std::optional<SaveError> failure;
    const auto note = [&](const char* region, std::size_t index, std::uint64_t offset) {
        if (!problem.empty() && !failure) {
            failure = make_error(SaveErrorCode::value_out_of_range, name, offset,
                                 std::format("{}[{}].{}", region, index, problem));
        }
        problem.clear();
    };
    encode(s.header, all.first(kHeaderSize), [](const auto& r, const Writer& v) { visit_header(r, v); }, &problem);
    note("header", 0, 0);
    const auto table = [&](const char* region, const auto& recs, std::size_t base, std::size_t stride, auto fn) {
        for (std::size_t i = 0; i < recs.size(); ++i) {
            encode(recs[i], all.subspan(base + i * stride, stride), fn, &problem);
            note(region, i, base + i * stride);
        }
    };
    table("colony", s.colonies, kColonyOffset, l.colony_size(),
          [](const auto& r, const Writer& v) { visit_colony(r, v); });
    table("planet", s.planets, l.at(kPlanetOffset), kPlanetSize,
          [](const auto& r, const Writer& v) { visit_planet(r, v); });
    table("star", s.stars, l.star_offset(), l.star_size(), [](const auto& r, const Writer& v) { visit_star(r, v); });
    table("player", s.players, l.at(kPlayerOffset), l.player_size(),
          [](const auto& r, const Writer& v) { visit_player(r, v); });
    table("ship", s.ships, l.at(kShipOffset), kShipSize, [](const auto& r, const Writer& v) { visit_ship(r, v); });
    if (failure) {
        return Unexpected{*failure};
    }
    // The counts and the parts kept as bytes.
    write_u16(all, l.at(kPlanetCountOffset), s.planet_count);
    write_u16(all, l.star_count_offset(), s.star_count);
    write_u16(all, l.at(kPlayerCountOffset), s.player_count);
    write_u16(all, l.at(kShipCountOffset), s.ship_count);
    std::ranges::copy(s.star_gap, out.begin() + static_cast<std::ptrdiff_t>(l.star_gap_offset()));
    std::ranges::copy(s.tail, out.begin() + static_cast<std::ptrdiff_t>(l.tail_offset()));
    std::ranges::copy(s.wide_tail, out.end() - static_cast<std::ptrdiff_t>(s.wide_tail.size()));
    OPENMOO2_LOG_TRACE("save", "{}: {} bytes built, {} stars, {} planets, {} ships", log::untrusted(name), out.size(),
                       s.star_count, s.planet_count, s.ship_count);
    return out;
}

bool is_original_save(std::span<const std::uint8_t> head) noexcept {
    if (head.size() < kOriginalHeadSize) {
        return false;
    }
    std::uint32_t version = 0;
    for (std::size_t i = 0; i < sizeof(version); ++i) {
        version |= static_cast<std::uint32_t>(head[i]) << (8 * i);
    }
    return version == kFormatVersion;
}

bool give_standard_size(SaveFile& save) {
    const std::uint64_t size = save.file_size();
    if (size >= kReservedOffset && size < kStandardSize) {
        OPENMOO2_LOG_DEBUG("save", "a save of {} bytes gets the reserved bytes it lacks", size);
        save.tail.resize(save.tail.size() + static_cast<std::size_t>(kStandardSize - size), 0);
    }
    return save.file_size() == kStandardSize;
}

std::optional<SaveError> check_original_layout(const SaveFile& s, std::string_view name) {
    if (s.players.size() > kPlayerSlots) {
        return make_error(SaveErrorCode::not_original_layout, name, 0, std::string{kTooManyEmpires});
    }
    if (const SaveLayout l = SaveLayout::of(s); l.more_room()) {
        return make_error(SaveErrorCode::not_original_layout, name, 0,
                          std::format("the game has room for {} colonies and {} ships (a rule of the Remake for large "
                                      "games); the original holds {} and {}",
                                      l.colony_slots, l.ship_slots, kColonySlots, kShipSlots));
    }
    if (const SaveLayout l = SaveLayout::of(s); !l.original()) {
        return make_error(SaveErrorCode::not_original_layout, name, 0,
                          std::format("the game has {} star and {} planet slots (a larger Remake galaxy); the original "
                                      "holds {} and {}",
                                      l.star_slots, l.planet_slots, kStarSlots, kPlanetSlots));
    }
    if (s.file_size() != kStandardSize) {
        return make_error(SaveErrorCode::not_original_layout, name, s.file_size(),
                          std::format("the file would have {} bytes; the original 1.31 loads only {} bytes",
                                      s.file_size(), kStandardSize));
    }
    if (s.header.header_u32_0 != kFormatVersion) {
        return make_error(SaveErrorCode::not_original_layout, name, 0,
                          std::format("format version field is 0x{:X}; the original refuses everything but 0x{:X}",
                                      s.header.header_u32_0, kFormatVersion));
    }
    if (s.header.colony_slot_high_water > kColonySlots) {
        return make_error(SaveErrorCode::count_out_of_range, name, 0x25B,
                          std::format("colony slot high-water mark is {}, the table has {} slots",
                                      s.header.colony_slot_high_water, kColonySlots));
    }
    return std::nullopt;
}

Expected<Bytes, SaveError> serialize_original_save(const SaveFile& save, std::string_view name) {
    if (auto failure = check_original_layout(save, name)) {
        return Unexpected{std::move(*failure)};
    }
    return serialize_save(save, name);
}

// Single records for field access (codec.hpp, used by fields.cpp).
namespace detail {

template <class Rec, class VisitFn>
Bytes encode_with(const Rec& rec, std::size_t size, VisitFn fn, std::string* problem) {
    Bytes out(size);
    encode(rec, out, fn, problem);
    return out;
}

Bytes encode_record(const SaveHeader& r, std::string* p) {
    return encode_with(r, kHeaderSize, [](const auto& rec, const Writer& v) { visit_header(rec, v); }, p);
}
Bytes encode_record(const Colony& r, std::string* p) {
    return encode_with(r, r.raw.size(), [](const auto& rec, const Writer& v) { visit_colony(rec, v); }, p);
}
Bytes encode_record(const Planet& r, std::string* p) {
    return encode_with(r, kPlanetSize, [](const auto& rec, const Writer& v) { visit_planet(rec, v); }, p);
}
Bytes encode_record(const Star& r, std::string* p) {
    return encode_with(r, r.raw.size(), [](const auto& rec, const Writer& v) { visit_star(rec, v); }, p);
}
Bytes encode_record(const Player& r, std::string* p) {
    return encode_with(r, r.raw.size(), [](const auto& rec, const Writer& v) { visit_player(rec, v); }, p);
}
Bytes encode_record(const Ship& r, std::string* p) {
    return encode_with(r, kShipSize, [](const auto& rec, const Writer& v) { visit_ship(rec, v); }, p);
}

void decode_record(Span b, SaveHeader& out) {
    out = decode<SaveHeader>(b, [](auto& r, const Reader& v) { visit_header(r, v); });
}
void decode_record(Span b, Colony& out) {
    out = decode<Colony>(b, [](auto& r, const Reader& v) { visit_colony(r, v); });
}
void decode_record(Span b, Planet& out) {
    out = decode<Planet>(b, [](auto& r, const Reader& v) { visit_planet(r, v); });
}
void decode_record(Span b, Star& out) {
    out = decode<Star>(b, [](auto& r, const Reader& v) { visit_star(r, v); });
}
void decode_record(Span b, Player& out) {
    out = decode<Player>(b, [](auto& r, const Reader& v) { visit_player(r, v); });
}
void decode_record(Span b, Ship& out) {
    out = decode<Ship>(b, [](auto& r, const Reader& v) { visit_ship(r, v); });
}

}  // namespace detail

Expected<SaveFile, SaveError> read_save_file(const std::filesystem::path& path) {
    const std::string name = path_to_generic_text(path);
    auto file = read_file_bytes(path, kMaxOriginalFile);
    if (!file) {
        return Unexpected{make_error(SaveErrorCode::io, name, 0, file.error().text())};
    }
    const Bytes& data = *file;
    OPENMOO2_LOG_DEBUG("save", "original save '{}': {} bytes read", log::path_str(path), data.size());
    return parse_save(data, name);
}

Expected<std::uint64_t, SaveError> write_save_file(const std::filesystem::path& path, const SaveFile& save) {
    const std::string name = path_to_generic_text(path);
    const auto bytes = serialize_save(save, name);
    if (!bytes) {
        return Unexpected{bytes.error()};
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes->data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
              static_cast<std::streamsize>(bytes->size()));
    out.close();
    if (!out) {
        return Unexpected{make_error(SaveErrorCode::io, name, 0, std::format("cannot write {} bytes", bytes->size()))};
    }
    OPENMOO2_LOG_DEBUG("save", "'{}' written directly: {} bytes", log::path_str(path), bytes->size());
    return static_cast<std::uint64_t>(bytes->size());
}

Expected<std::uint64_t, SaveError> write_original_save_file(const std::filesystem::path& path, const SaveFile& save) {
    const std::string name = path_to_generic_text(path);
    const auto bytes = serialize_original_save(save, name);
    if (!bytes) {
        return Unexpected{bytes.error()};
    }
    if (const auto problem = replace_file(path, *bytes)) {
        return Unexpected{make_error(SaveErrorCode::io, name, 0, file_problem_text(*problem, bytes->size()))};
    }
    OPENMOO2_LOG_DEBUG("save", "original save '{}' written: {} bytes through a temporary file", log::path_str(path),
                       bytes->size());
    return static_cast<std::uint64_t>(bytes->size());
}

}  // namespace openmoo2::save
