#include "openmoo2/save/save.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <fstream>
#include <type_traits>

namespace openmoo2::save {
namespace {

using Span = std::span<const std::uint8_t>;
using MutSpan = std::span<std::uint8_t>;

// One list of fields per record type (visit_*), used by three visitors: Reader (bytes -> fields), Writer (fields ->
// bytes) and Dumper (fields -> names and values). `idx` >= 0 marks an array element. Offsets are inside the record.

[[noreturn]] void bug_out_of_record() {
    std::abort();  // a field list that does not fit its record is a bug in this file, caught by the unit tests
}

std::string read_text(Span bytes, std::size_t off, std::size_t size) {
    if (off + size > bytes.size()) {
        bug_out_of_record();
    }
    const auto field = bytes.subspan(off, size);
    const auto nul = std::ranges::find(field, std::uint8_t{0});
    return {field.begin(), nul};
}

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

struct Writer {
    MutSpan out;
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
    void text(const char*, std::size_t off, std::size_t size, const std::string& v) const {
        if (read_text(out, off, size) == v) {
            return;
        }
        const std::size_t n = std::min(v.size(), size - 1);
        std::fill_n(out.begin() + static_cast<std::ptrdiff_t>(off), size, std::uint8_t{0});
        std::copy_n(v.begin(), n, out.begin() + static_cast<std::ptrdiff_t>(off));
    }
};

struct Dumper {
    std::vector<FieldValue>& out;
    static std::string full_name(const char* name, int idx) {
        return idx < 0 ? std::string{name} : std::format("{}{}", name, idx);
    }
    template <class T>
    void num(const char* name, int idx, std::size_t, const T& v) const {
        out.push_back({.name = full_name(name, idx), .number = static_cast<std::int64_t>(v)});
    }
    void text(const char* name, std::size_t, std::size_t, const std::string& v) const {
        out.push_back({.name = name, .text = v, .is_text = true});
    }
};

template <class R, class V>
void visit_header(R& r, V& v) {
    v.num("header_u32_0", -1, 0x00, r.header_u32_0);
    v.text("description", 0x04, 30, r.description);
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
    v.text("race", 0x15, 20, r.race);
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
    v.text("name", 0, 21, r.name);
    v.num("owner", -1, 0x5D, r.owner);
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
    std::copy(bytes.begin(), bytes.end(), r.raw.begin());
    const Reader reader{bytes};
    fn(r, reader);
    return r;
}

// Encode: start from `raw`, write the named fields over it.
template <class Rec, class VisitFn>
void encode(const Rec& r, MutSpan out, VisitFn fn) {
    std::copy(r.raw.begin(), r.raw.end(), out.begin());
    const Writer writer{out};
    fn(r, writer);
}

template <class Rec, class VisitFn>
std::vector<FieldValue> describe_with(const Rec& r, VisitFn fn) {
    std::vector<FieldValue> out;
    const Dumper dumper{out};
    fn(r, dumper);
    return out;
}

std::uint16_t read_u16(Span in, std::size_t off) {
    return static_cast<std::uint16_t>(in[off] | (in[off + 1] << 8));
}

void write_u16(MutSpan out, std::size_t off, std::uint16_t v) {
    out[off] = static_cast<std::uint8_t>(v & 0xFF);
    out[off + 1] = static_cast<std::uint8_t>(v >> 8);
}

SaveError make_error(SaveErrorCode code, std::string_view file, std::uint64_t offset, const std::string& detail) {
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
    }
    return "unknown";
}

std::vector<FieldValue> describe(const SaveHeader& r) {
    return describe_with(r, [](const auto& rec, const auto& v) { visit_header(rec, v); });
}
std::vector<FieldValue> describe(const Colony& r) {
    return describe_with(r, [](const auto& rec, const auto& v) { visit_colony(rec, v); });
}
std::vector<FieldValue> describe(const Planet& r) {
    return describe_with(r, [](const auto& rec, const auto& v) { visit_planet(rec, v); });
}
std::vector<FieldValue> describe(const Star& r) {
    return describe_with(r, [](const auto& rec, const auto& v) { visit_star(rec, v); });
}
std::vector<FieldValue> describe(const Player& r) {
    return describe_with(r, [](const auto& rec, const auto& v) { visit_player(rec, v); });
}
std::vector<FieldValue> describe(const Ship& r) {
    return describe_with(r, [](const auto& rec, const auto& v) { visit_ship(rec, v); });
}

Expected<SaveFile, SaveError> parse_save(Span data, std::string_view name) {
    if (data.size() < kTailOffset) {
        return Unexpected{make_error(SaveErrorCode::too_short, name, data.size(),
                                     std::format("{} bytes; a save needs at least {} (0x{:X}) bytes up to the end "
                                                 "of the ship table",
                                                 data.size(), kTailOffset, kTailOffset))};
    }
    SaveFile s;
    s.header = decode<SaveHeader>(data.first(kHeaderSize), [](auto& r, const Reader& v) { visit_header(r, v); });
    const auto table = [&](auto& out, std::size_t base, std::size_t stride, std::size_t slots, auto fn) {
        using Rec = typename std::decay_t<decltype(out)>::value_type;
        out.reserve(slots);
        for (std::size_t i = 0; i < slots; ++i) {
            out.push_back(decode<Rec>(data.subspan(base + i * stride, stride), fn));
        }
    };
    table(s.colonies, kColonyOffset, kColonySize, kColonySlots, [](auto& r, const Reader& v) { visit_colony(r, v); });
    table(s.planets, kPlanetOffset, kPlanetSize, kPlanetSlots, [](auto& r, const Reader& v) { visit_planet(r, v); });
    table(s.stars, kStarOffset, kStarSize, kStarSlots, [](auto& r, const Reader& v) { visit_star(r, v); });
    table(s.players, kPlayerOffset, kPlayerSize, kPlayerSlots, [](auto& r, const Reader& v) { visit_player(r, v); });
    table(s.ships, kShipOffset, kShipSize, kShipSlots, [](auto& r, const Reader& v) { visit_ship(r, v); });
    s.planet_count = read_u16(data, kPlanetCountOffset);
    s.star_count = read_u16(data, kStarCountOffset);
    s.player_count = read_u16(data, kPlayerCountOffset);
    s.ship_count = read_u16(data, kShipCountOffset);
    s.star_gap.assign(data.begin() + static_cast<std::ptrdiff_t>(kStarGapOffset),
                      data.begin() + static_cast<std::ptrdiff_t>(kPlayerCountOffset));
    s.tail.assign(data.begin() + static_cast<std::ptrdiff_t>(kTailOffset), data.end());
    const struct {
        std::size_t offset;
        std::uint16_t value;
        std::size_t slots;
        const char* what;
    } counts[] = {{kPlanetCountOffset, s.planet_count, kPlanetSlots, "planet"},
                  {kStarCountOffset, s.star_count, kStarSlots, "star"},
                  {kPlayerCountOffset, s.player_count, kPlayerSlots, "player"},
                  {kShipCountOffset, s.ship_count, kShipSlots, "ship"}};
    for (const auto& c : counts) {
        if (c.value > c.slots) {
            return Unexpected{
                make_error(SaveErrorCode::count_out_of_range, name, c.offset,
                           std::format("{} count is {}, the table has only {} slots", c.what, c.value, c.slots))};
        }
    }
    return s;
}

Expected<Bytes, SaveError> serialize_save(const SaveFile& s, std::string_view name) {
    const struct {
        std::size_t have;
        std::size_t want;
        const char* what;
    } sizes[] = {{s.colonies.size(), kColonySlots, "colony"},
                 {s.planets.size(), kPlanetSlots, "planet"},
                 {s.stars.size(), kStarSlots, "star"},
                 {s.players.size(), kPlayerSlots, "player"},
                 {s.ships.size(), kShipSlots, "ship"},
                 {s.star_gap.size(), kPlayerCountOffset - kStarGapOffset, "star gap"}};
    for (const auto& c : sizes) {
        if (c.have != c.want) {
            return Unexpected{make_error(SaveErrorCode::bad_table_size, name, 0,
                                         std::format("{} table has {} entries, expected {}", c.what, c.have, c.want))};
        }
    }
    Bytes out(kTailOffset + s.tail.size());
    const MutSpan all{out};
    encode(s.header, all.first(kHeaderSize), [](const auto& r, const Writer& v) { visit_header(r, v); });
    const auto table = [&](const auto& recs, std::size_t base, std::size_t stride, auto fn) {
        for (std::size_t i = 0; i < recs.size(); ++i) {
            encode(recs[i], all.subspan(base + i * stride, stride), fn);
        }
    };
    table(s.colonies, kColonyOffset, kColonySize, [](const auto& r, const Writer& v) { visit_colony(r, v); });
    table(s.planets, kPlanetOffset, kPlanetSize, [](const auto& r, const Writer& v) { visit_planet(r, v); });
    table(s.stars, kStarOffset, kStarSize, [](const auto& r, const Writer& v) { visit_star(r, v); });
    table(s.players, kPlayerOffset, kPlayerSize, [](const auto& r, const Writer& v) { visit_player(r, v); });
    table(s.ships, kShipOffset, kShipSize, [](const auto& r, const Writer& v) { visit_ship(r, v); });
    write_u16(all, kPlanetCountOffset, s.planet_count);
    write_u16(all, kStarCountOffset, s.star_count);
    write_u16(all, kPlayerCountOffset, s.player_count);
    write_u16(all, kShipCountOffset, s.ship_count);
    std::ranges::copy(s.star_gap, out.begin() + static_cast<std::ptrdiff_t>(kStarGapOffset));
    std::ranges::copy(s.tail, out.begin() + static_cast<std::ptrdiff_t>(kTailOffset));
    return out;
}

Expected<SaveFile, SaveError> read_save_file(const std::filesystem::path& path) {
    const std::string name = path.generic_string();
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return Unexpected{make_error(SaveErrorCode::io, name, 0, "cannot open the file for reading")};
    }
    const std::streamoff end = in.tellg();
    if (end < 0) {
        return Unexpected{make_error(SaveErrorCode::io, name, 0, "cannot determine the file size")};
    }
    Bytes data(static_cast<std::size_t>(end));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(data.data()), end);  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
    if (!in) {
        return Unexpected{make_error(SaveErrorCode::io, name, 0, std::format("read failed ({} bytes expected)", end))};
    }
    return parse_save(data, name);
}

Expected<std::uint64_t, SaveError> write_save_file(const std::filesystem::path& path, const SaveFile& save) {
    const std::string name = path.generic_string();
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
    return static_cast<std::uint64_t>(bytes->size());
}

}  // namespace openmoo2::save
