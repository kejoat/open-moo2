// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reads what a new game needs from the player's archives: race picks, names, leaders, pick lists and credits.
#include "openmoo2/content/new_game_data.hpp"

#include <array>
#include <cstring>
#include <string_view>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/text.hpp"

namespace openmoo2::content {
namespace {

// Little-endian 16-bit value; the caller has checked the size.
std::uint16_t le16(std::span<const std::uint8_t> b, std::size_t off) {
    return static_cast<std::uint16_t>(b[off] | (b[off + 1] << 8));
}

// A table of fixed-size records: u16 count, u16 record size, the records.
struct Table {
    std::span<const std::uint8_t> bytes;
    std::size_t count = 0;
    std::size_t size = 0;
};

// A record table of an archive entry, refused when its records do not fit into the entry.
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
    OPENMOO2_LOG_TRACE("content", "{}: {} records of {} bytes", where, t.count, t.size);
    return t;
}

// A record's text up to its end mark, never past the record.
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
    OPENMOO2_LOG_DEBUG("content", "new game data: {} races, {} ruler names", out.traits.size(), out.ruler_names.size());
    return out;
}

Expected<std::vector<std::string>, std::string> load_ship_names(DataFiles& data) {
    const auto table = read_table(data, "SHIPNAME.LBX", 0);
    if (!table) {
        return Unexpected{table.error()};
    }
    std::vector<std::string> out;
    out.reserve(table->count);
    for (std::size_t k = 0; k < table->count; ++k) {
        out.push_back(record_text(*table, k));
    }
    OPENMOO2_LOG_DEBUG("content", "{} ship names loaded", out.size());
    return out;
}

Expected<std::vector<std::array<std::uint8_t, kLeaderPoolRecord>>, std::string> load_leader_pool(DataFiles& data,
                                                                                                 unsigned language) {
    constexpr std::array<std::string_view, 5> kFiles{"HERODATA.LBX", "HERODATG.LBX", "HERODATF.LBX", "HERODATS.LBX",
                                                     "HERODATI.LBX"};
    const std::string_view file = kFiles[language < kFiles.size() ? language : 0];
    const auto table = read_table(data, file, 0);
    if (!table) {
        return Unexpected{table.error()};
    }
    if (table->count != kLeaderPoolCount || table->size != kLeaderPoolRecord) {
        return Unexpected{std::string(file) + " entry 0: " + std::to_string(table->count) + " records of " +
                          std::to_string(table->size) + " bytes, expected " + std::to_string(kLeaderPoolCount) +
                          " of " + std::to_string(kLeaderPoolRecord)};
    }
    std::vector<std::array<std::uint8_t, kLeaderPoolRecord>> out(kLeaderPoolCount);
    for (std::size_t i = 0; i < kLeaderPoolCount; ++i) {
        std::memcpy(out[i].data(), table->bytes.data() + 4 + i * table->size, kLeaderPoolRecord);
    }
    OPENMOO2_LOG_DEBUG("content", "{} leader records of {}", out.size(), file);
    return out;
}

Expected<sim::RaceTexts, std::string> load_race_texts(DataFiles& data, unsigned language) {
    constexpr std::size_t kGovernmentNames = 37;  // index of the first government name in the pick name list
    constexpr std::size_t kAndMessage = 24;       // KENTEXT1.LBX: entry 6 * 24 + language
    sim::RaceTexts out;
    const auto labels = data.entry("RACESTUF.LBX", 8 + language);
    const auto names = data.entry("RACESTUF.LBX", language);
    if (!labels) {
        return Unexpected{labels.error()};
    }
    if (!names) {
        return Unexpected{names.error()};
    }
    out.labels = formats::packed_strings(*labels);
    const std::vector<std::string> list = formats::packed_strings(*names);
    if (out.labels.size() < 32 || list.size() < kGovernmentNames + sim::kGovernments) {
        return Unexpected{"RACESTUF.LBX entries " + std::to_string(language) + " / " + std::to_string(8 + language) +
                          ": " + std::to_string(list.size()) + " names and " + std::to_string(out.labels.size()) +
                          " labels, expected at least " + std::to_string(kGovernmentNames + sim::kGovernments) +
                          " and 32"};
    }
    for (std::size_t g = 0; g < sim::kGovernments; ++g) {
        out.governments[g] = list[kGovernmentNames + g];
    }
    const std::size_t entry = 6 * kAndMessage + language;
    const auto message = data.entry("KENTEXT1.LBX", entry);
    if (!message) {
        return Unexpected{message.error()};
    }
    auto text = formats::parse_message(*message, "KENTEXT1.LBX:" + std::to_string(entry));
    if (!text) {
        return Unexpected{text.error().message};
    }
    out.and_text = *text;
    OPENMOO2_LOG_DEBUG("content", "race texts of language {}: {} labels", language, out.labels.size());
    return out;
}

Expected<std::vector<std::string>, std::string> load_pick_names(DataFiles& data, unsigned language) {
    const auto names = data.entry("RACESTUF.LBX", language);
    if (!names) {
        return Unexpected{names.error()};
    }
    std::vector<std::string> list = formats::packed_strings(*names);
    if (list.size() < kPickNameCount) {
        return Unexpected{"RACESTUF.LBX entry " + std::to_string(language) + ": " + std::to_string(list.size()) +
                          " strings, expected " + std::to_string(kPickNameCount)};
    }
    OPENMOO2_LOG_TRACE("content", "pick names of language {}: {}", language, list.size());
    return list;
}

std::string_view credits_archive(const DataFiles& data) {
    constexpr std::array<std::string_view, kDataLanguages> kArchives{"CREDITS.LBX", "GERCRDTS.LBX", "FRECRDTS.LBX",
                                                                     "SPACRDTS.LBX", "ITACRDTS.LBX"};
    const std::string_view own = kArchives[static_cast<std::size_t>(data.language())];
    return data.file_path(own) ? own : kArchives[0];
}

Expected<std::vector<std::pair<std::string, std::string>>, std::string> load_credit_rows(DataFiles& data) {
    const auto table = read_table(data, credits_archive(data), 0);
    if (!table) {
        return Unexpected{table.error()};
    }
    std::vector<std::pair<std::string, std::string>> rows;
    for (std::size_t r = 0; 2 * r + 2 < table->count; ++r) {
        rows.emplace_back(record_text(*table, 2 * r + 1), record_text(*table, 2 * r + 2));
    }
    OPENMOO2_LOG_TRACE("content", "{} credit rows", rows.size());
    return rows;
}

}  // namespace openmoo2::content
