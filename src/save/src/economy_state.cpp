// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A save's record tables as sim::EconomyState, and a changed state written back byte by byte.
#include "openmoo2/save/economy_state.hpp"

#include <algorithm>
#include <cstring>
#include <format>
#include <span>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/game_state.hpp"
#include "table_bytes.hpp"

namespace openmoo2::save {
namespace {

// Every refusal of this file.
SaveError error(SaveErrorCode code, std::string_view file, std::uint64_t offset, const std::string& detail) {
    OPENMOO2_LOG_DEBUG("save", "{}: economy state refused ({}) at offset 0x{:X}: {}", log::untrusted(file),
                       to_string(code), offset, detail);
    return {.code = code,
            .file = std::string{file},
            .offset = offset,
            .message = std::format("{}: at offset 0x{:X}: {}", file, offset, detail)};
}

// Copies the raw records into a table of the simulation.
template <class Rec>
void fill(sim::RecordTable& table, const std::vector<Rec>& records) {
    const auto size = static_cast<std::size_t>(table.record_size());
    const auto slots = static_cast<std::size_t>(table.count());
    for (std::size_t i = 0; i < records.size() && i < slots; ++i) {
        std::copy(records[i].raw.begin(), records[i].raw.end(),
                  table.bytes().begin() + static_cast<std::ptrdiff_t>(i * size));
    }
}

}  // namespace

Expected<sim::EconomyState, SaveError> to_economy_state(const SaveFile& save, std::string_view name) {
    constexpr std::size_t kEventBytes = static_cast<std::size_t>(sim::kEventRecord) * sim::kEventSlotCount;
    if (save.original_end() < kEventOffset + kEventBytes) {
        return Unexpected{error(SaveErrorCode::too_short, name, save.original_end(),
                                std::format("the file has {} bytes; the economy needs {} (a 1.31 save has {})",
                                            save.original_end(), kEventOffset + kEventBytes, kStandardSize))};
    }
    // Refuse counts and settings the simulation would index out of range with.
    const std::uint8_t difficulty = save.header.raw[kDifficultyOffset];
    if (difficulty > 4) {
        return Unexpected{error(SaveErrorCode::count_out_of_range, name, kDifficultyOffset,
                                std::format("difficulty {} outside 0..4", difficulty))};
    }
    if (save.header.colony_slot_high_water > save.colonies.size() || save.player_count > save.players.size() ||
        save.ship_count > save.ships.size()) {
        return Unexpected{error(SaveErrorCode::count_out_of_range, name, kColonyOffset,
                                std::format("counts colonies {}, players {}, ships {} exceed the tables {}, {}, {}",
                                            save.header.colony_slot_high_water, save.player_count, save.ship_count,
                                            save.colonies.size(), save.players.size(), save.ships.size()))};
    }
    sim::EconomyState s;
    // A larger Remake galaxy (#163) has more star and planet slots: the tables take the save's slot counts.
    if (save.planets.size() != static_cast<std::size_t>(s.planets.count())) {
        s.planets = sim::RecordTable(sim::kPlanetRecord, static_cast<int>(save.planets.size()));
    }
    // A game for 13 empires has more player slots and wide records.
    const SaveLayout l = SaveLayout::of(save);
    if (save.stars.size() != static_cast<std::size_t>(s.stars.count()) || l.wide) {
        s.stars = sim::RecordTable(static_cast<int>(l.star_size()), static_cast<int>(save.stars.size()));
    }
    if (l.wide) {
        s.players = sim::RecordTable(static_cast<int>(l.player_size()), static_cast<int>(l.player_slots()));
    }
    if (l.wide || l.more_room()) {
        s.colonies = sim::RecordTable(static_cast<int>(l.colony_size()), static_cast<int>(l.colony_slots));
        s.ships = sim::RecordTable(static_cast<int>(kShipSize), static_cast<int>(l.ship_slots));
    }
    fill(s.colonies, save.colonies);
    fill(s.planets, save.planets);
    fill(s.stars, save.stars);
    fill(s.players, save.players);
    fill(s.ships, save.ships);
    s.ships.set_marks(save.campaign_marks.ships);
    s.players.set_marks(save.campaign_marks.players);
    // Leaders and events have no typed tables: taken from the unnamed parts.
    const std::size_t gap = kLeaderOffset - kStarGapOffset;
    std::copy_n(save.star_gap.begin() + static_cast<std::ptrdiff_t>(gap),
                std::min<std::size_t>(s.leaders.bytes().size(), save.star_gap.size() - gap), s.leaders.bytes().begin());
    std::copy_n(save.tail.begin() + static_cast<std::ptrdiff_t>(kEventOffset - kTailOffset), kEventBytes,
                s.events.bytes().begin());
    s.num_colonies = save.header.colony_slot_high_water;
    s.num_players = save.player_count;
    s.num_ships = save.ship_count;
    s.difficulty = difficulty;
    s.rng.set_seed(save.header.rng_seed);
    return s;
}

namespace {

// Little-endian u16 into the file image.
void put_u16(Bytes& bytes, std::size_t offset, std::uint32_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value & 0xFF);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
}

// Copies the bytes of `after` that differ from `before` to the file image at `offset`. Nearly all records are equal.
void patch_table(Bytes& image, std::size_t offset, const sim::RecordTable& before, const sim::RecordTable& after) {
    const std::span<const std::uint8_t> b{before.bytes()};
    const std::span<const std::uint8_t> a{after.bytes()};
    const std::size_t size = std::min(a.size(), b.size());
    constexpr std::size_t kBlock = 256;
    for (std::size_t at = 0; at < size; at += kBlock) {
        const std::size_t end = std::min(at + kBlock, size);
        if (std::memcmp(a.data() + at, b.data() + at, end - at) == 0) {
            continue;
        }
        for (std::size_t i = at; i < end; ++i) {
            if (a[i] != b[i]) {
                image[offset + i] = a[i];
            }
        }
    }
}

// See write_tables: the tables and counts have the same names in both states.
template <class State>
std::optional<SaveError> write_state(SaveFile& save, const State& before, const State& after, std::string_view name) {
    if (after.num_colonies < 0 || after.num_players < 0 || after.num_ships < 0 ||
        static_cast<std::size_t>(after.num_colonies) > save.colonies.size() ||
        static_cast<std::size_t>(after.num_players) > save.players.size() ||
        static_cast<std::size_t>(after.num_ships) > save.ships.size()) {
        return error(SaveErrorCode::count_out_of_range, name, kColonyOffset,
                     std::format("counts colonies {}, players {}, ships {} exceed the tables {}, {}, {}",
                                 after.num_colonies, after.num_players, after.num_ships, save.colonies.size(),
                                 save.players.size(), save.ships.size()));
    }
    // Patch the changed bytes and counts into the file image, then parse it again.
    auto image = serialize_save(save, name);
    if (!image) {
        return image.error();
    }
    Bytes& b = *image;
    const SaveLayout l = SaveLayout::of(save);
    if (after.planets.count() != before.planets.count() || after.stars.count() != before.stars.count()) {
        return error(
            SaveErrorCode::bad_table_size, name, l.star_count_offset(),
            std::format("the turn changed the table sizes: {} planet and {} star slots, the save has {} and {}",
                        after.planets.count(), after.stars.count(), before.planets.count(), before.stars.count()));
    }
    if (after.players.bytes().size() != before.players.bytes().size() ||
        after.stars.record_size() != before.stars.record_size() ||
        after.colonies.record_size() != before.colonies.record_size()) {
        return error(SaveErrorCode::bad_table_size, name, l.at(kPlayerOffset),
                     std::format("the turn changed the number of player slots: {}, the save has {}",
                                 after.players.count(), before.players.count()));
    }
    patch_table(b, kColonyOffset, before.colonies, after.colonies);
    patch_table(b, l.at(kPlanetOffset), before.planets, after.planets);
    patch_table(b, l.star_offset(), before.stars, after.stars);
    patch_table(b, l.at(kLeaderOffset), before.leaders, after.leaders);
    patch_table(b, l.at(kPlayerOffset), before.players, after.players);
    patch_table(b, l.at(kShipOffset), before.ships, after.ships);
    patch_table(b, l.at(kEventOffset), before.events, after.events);
    if (after.num_colonies != before.num_colonies) {
        put_u16(b, 0x25B, static_cast<std::uint32_t>(after.num_colonies));
    }
    if (after.num_players != before.num_players) {
        put_u16(b, l.at(kPlayerCountOffset), static_cast<std::uint32_t>(after.num_players));
    }
    if (after.num_ships != before.num_ships) {
        put_u16(b, l.at(kShipCountOffset), static_cast<std::uint32_t>(after.num_ships));
    }
    if (after.rng.seed() != before.rng.seed()) {
        const std::uint32_t seed = after.rng.seed();
        put_u16(b, kRngSeedOffset, seed & 0xFFFF);
        put_u16(b, kRngSeedOffset + 2, seed >> 16);
    }
    auto parsed = parse_save(b, name, l);
    if (!parsed) {
        return parsed.error();
    }
    parsed->before_orders = std::move(save.before_orders);  // beside the image, like the marks
    save = std::move(*parsed);
    save.campaign_marks = {.ships = after.ships.marks(), .players = after.players.marks()};
    OPENMOO2_LOG_TRACE("save", "{}: economy state written back: {} colonies, {} empires, {} ships",
                       log::untrusted(name), after.num_colonies, after.num_players, after.num_ships);
    return std::nullopt;
}

}  // namespace

std::optional<SaveError> detail::write_tables(SaveFile& save, const sim::EconomyState& before,
                                              const sim::EconomyState& after, std::string_view name) {
    return write_state(save, before, after, name);
}
std::optional<SaveError> detail::write_tables(SaveFile& save, const sim::TurnState& before, const sim::TurnState& after,
                                              std::string_view name) {
    return write_state(save, before, after, name);
}

std::optional<SaveError> apply_economy_state(SaveFile& save, const sim::EconomyState& after, std::string_view name) {
    const auto before = to_economy_state(save, name);
    return before ? detail::write_tables(save, *before, after, name) : std::optional{before.error()};
}

void apply_load_fixups(SaveFile& save) {
    show_whole_galaxy(save);
    auto state = to_economy_state(save);
    if (!state) {
        OPENMOO2_LOG_WARN("save", "the repairs after loading are skipped: {}", state.error().message);
        return;
    }
    state->apply_load_fixups();
    (void)apply_economy_state(save, *state);  // cannot fail: the state comes from this save
}

}  // namespace openmoo2::save
