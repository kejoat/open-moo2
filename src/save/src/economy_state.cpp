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
    if (save.file_size() < kEventOffset + kEventBytes) {
        return Unexpected{error(SaveErrorCode::too_short, name, save.file_size(),
                                std::format("the file has {} bytes; the economy needs {} (a 1.31 save has {})",
                                            save.file_size(), kEventOffset + kEventBytes, kStandardSize))};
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
    s.apply_load_fixups();
    return s;
}

}  // namespace openmoo2::save
