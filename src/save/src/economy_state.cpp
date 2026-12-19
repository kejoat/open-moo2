// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/save/economy_state.hpp"

#include <algorithm>
#include <format>

namespace openmoo2::save {
namespace {

SaveError error(SaveErrorCode code, std::string_view file, std::uint64_t offset, const std::string& detail) {
    return {.code = code,
            .file = std::string{file},
            .offset = offset,
            .message = std::format("{}: at offset 0x{:X}: {}", file, offset, detail)};
}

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
    const std::uint8_t difficulty = save.header.raw[kDifficultyOffset];
    if (difficulty > 4) {
        return Unexpected{error(SaveErrorCode::count_out_of_range, name, kDifficultyOffset,
                                std::format("difficulty {} outside 0..4", difficulty))};
    }
    if (save.header.colony_slot_high_water > kColonySlots || save.player_count > kPlayerSlots ||
        save.ship_count > kShipSlots) {
        return Unexpected{error(SaveErrorCode::count_out_of_range, name, kColonyOffset,
                                std::format("counts colonies {}, players {}, ships {} exceed the tables {}, {}, {}",
                                            save.header.colony_slot_high_water, save.player_count, save.ship_count,
                                            kColonySlots, kPlayerSlots, kShipSlots))};
    }
    sim::EconomyState s;
    // A larger Remake galaxy (#163) has more star and planet slots: the tables take the save's slot counts.
    if (save.planets.size() != static_cast<std::size_t>(s.planets.count())) {
        s.planets = sim::RecordTable(sim::kPlanetRecord, static_cast<int>(save.planets.size()));
    }
    if (save.stars.size() != static_cast<std::size_t>(s.stars.count())) {
        s.stars = sim::RecordTable(sim::kStarRecord, static_cast<int>(save.stars.size()));
    }
    fill(s.colonies, save.colonies);
    fill(s.planets, save.planets);
    fill(s.stars, save.stars);
    fill(s.players, save.players);
    fill(s.ships, save.ships);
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

void put_u16(Bytes& bytes, std::size_t offset, std::uint32_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value & 0xFF);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
}

// Copies the bytes of `after` that differ from `before` to the file image at `offset`.
void patch_table(Bytes& image, std::size_t offset, const sim::RecordTable& before, const sim::RecordTable& after) {
    const auto b = before.bytes();
    const auto a = after.bytes();
    for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) {
        if (a[i] != b[i]) {
            image[offset + i] = a[i];
        }
    }
}

}  // namespace

std::optional<SaveError> apply_economy_state(SaveFile& save, const sim::EconomyState& after, std::string_view name) {
    if (after.num_colonies < 0 || after.num_players < 0 || after.num_ships < 0 ||
        static_cast<std::size_t>(after.num_colonies) > kColonySlots ||
        static_cast<std::size_t>(after.num_players) > kPlayerSlots ||
        static_cast<std::size_t>(after.num_ships) > kShipSlots) {
        return error(
            SaveErrorCode::count_out_of_range, name, kColonyOffset,
            std::format("counts colonies {}, players {}, ships {} exceed the tables {}, {}, {}", after.num_colonies,
                        after.num_players, after.num_ships, kColonySlots, kPlayerSlots, kShipSlots));
    }
    auto before = to_economy_state(save, name);
    if (!before) {
        return before.error();
    }
    auto image = serialize_save(save, name);
    if (!image) {
        return image.error();
    }
    Bytes& b = *image;
    const SaveLayout l = SaveLayout::of(save);
    if (after.planets.count() != before->planets.count() || after.stars.count() != before->stars.count()) {
        return error(
            SaveErrorCode::bad_table_size, name, l.star_count_offset(),
            std::format("the turn changed the table sizes: {} planet and {} star slots, the save has {} and {}",
                        after.planets.count(), after.stars.count(), before->planets.count(), before->stars.count()));
    }
    patch_table(b, kColonyOffset, before->colonies, after.colonies);
    patch_table(b, kPlanetOffset, before->planets, after.planets);
    patch_table(b, l.star_offset(), before->stars, after.stars);
    patch_table(b, l.at(kLeaderOffset), before->leaders, after.leaders);
    patch_table(b, l.at(kPlayerOffset), before->players, after.players);
    patch_table(b, l.at(kShipOffset), before->ships, after.ships);
    patch_table(b, l.at(kEventOffset), before->events, after.events);
    if (after.num_colonies != before->num_colonies) {
        put_u16(b, 0x25B, static_cast<std::uint32_t>(after.num_colonies));
    }
    if (after.num_players != before->num_players) {
        put_u16(b, l.at(kPlayerCountOffset), static_cast<std::uint32_t>(after.num_players));
    }
    if (after.num_ships != before->num_ships) {
        put_u16(b, l.at(kShipCountOffset), static_cast<std::uint32_t>(after.num_ships));
    }
    if (after.rng.seed() != before->rng.seed()) {
        const std::uint32_t seed = after.rng.seed();
        put_u16(b, kRngSeedOffset, seed & 0xFFFF);
        put_u16(b, kRngSeedOffset + 2, seed >> 16);
    }
    auto parsed = parse_save(b, name, l);
    if (!parsed) {
        return parsed.error();
    }
    save = std::move(*parsed);
    return std::nullopt;
}

void apply_load_fixups(SaveFile& save) {
    auto state = to_economy_state(save);
    if (!state) {
        return;
    }
    state->apply_load_fixups();
    (void)apply_economy_state(save, *state);  // cannot fail: the state comes from this save
}

}  // namespace openmoo2::save
