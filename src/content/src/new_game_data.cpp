#include "openmoo2/content/new_game_data.hpp"

#include <cstring>

namespace openmoo2::content {
namespace {

std::uint16_t le16(std::span<const std::uint8_t> b, std::size_t off) {
    return static_cast<std::uint16_t>(b[off] | (b[off + 1] << 8));
}

// A table of fixed-size records: u16 count, u16 record size, the records.
struct Table {
    std::span<const std::uint8_t> bytes;
    std::size_t count = 0;
    std::size_t size = 0;
};

Expected<Table, std::string> read_table(DataFiles& data, std::string_view archive, std::size_t entry) {
    const auto e = data.entry(archive, entry);
    if (!e) {
        return Unexpected{e.error()};
    }
    const std::string where = std::string(archive) + " entry " + std::to_string(entry);
    if (e->size() < 4) {
        return Unexpected{where + " is too short (" + std::to_string(e->size()) + " bytes)"};
    }
    Table t{*e, le16(*e, 0), le16(*e, 2)};
    if (t.size == 0 || 4 + t.count * t.size > e->size()) {
        return Unexpected{where + ": " + std::to_string(t.count) + " records of " + std::to_string(t.size) +
                          " bytes do not fit into " + std::to_string(e->size()) + " bytes"};
    }
    return t;
}

std::string record_text(const Table& t, std::size_t index) {
    const auto* p = reinterpret_cast<const char*>(t.bytes.data() + 4 + index * t.size);
    return std::string(p, strnlen(p, t.size));
}

}  // namespace

Expected<NewGameData, std::string> load_new_game_data(DataFiles& data) {
    NewGameData out;
    const auto picks = read_table(data, "RACESTUF.LBX", 7);
    if (!picks) {
        return Unexpected{picks.error()};
    }
    if (picks->count < sim::kRaceCount || picks->size < 31) {
        return Unexpected{"RACESTUF.LBX entry 7: " + std::to_string(picks->count) + " records of " +
                          std::to_string(picks->size) + " bytes, expected " + std::to_string(sim::kRaceCount) +
                          " of 31"};
    }
    for (std::size_t r = 0; r < sim::kRaceCount; ++r) {
        std::array<std::int8_t, 31> rec{};
        std::memcpy(rec.data(), picks->bytes.data() + 4 + r * picks->size, rec.size());
        out.traits.push_back(sim::race_traits_from_picks(rec));
        out.picks.push_back(rec);
    }
    const auto homes = read_table(data, "STARNAME.LBX", 0);
    if (!homes) {
        return Unexpected{homes.error()};
    }
    if (homes->count < sim::kRaceCount) {
        return Unexpected{"STARNAME.LBX entry 0 has " + std::to_string(homes->count) + " records, expected " +
                          std::to_string(sim::kRaceCount)};
    }
    for (std::size_t r = 0; r < sim::kRaceCount; ++r) {
        out.home_star_names.push_back(record_text(*homes, r));
    }
    const auto names = read_table(data, "RACENAME.LBX", 0);
    if (!names) {
        return Unexpected{names.error()};
    }
    if (names->count < sim::kRaceCount * kRulerNamesPerRace) {
        return Unexpected{"RACENAME.LBX has " + std::to_string(names->count) + " records, expected " +
                          std::to_string(sim::kRaceCount * kRulerNamesPerRace)};
    }
    for (std::size_t k = 0; k < sim::kRaceCount * kRulerNamesPerRace; ++k) {
        out.ruler_names.push_back(record_text(*names, k));
    }
    return out;
}

}  // namespace openmoo2::content
