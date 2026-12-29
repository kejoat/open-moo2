// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The galaxy map's numbers (money, command points, food, freighters, research) from a save.
#include "openmoo2/save/map_values.hpp"

#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/research.hpp"

namespace openmoo2::save {
namespace {

// Player record fields (docs/re/economy.md "Empire sums and upkeep", docs/re/research.md).
constexpr int kResearchPending = 0x30;
constexpr int kTaxRate = 0x31;
constexpr int kTreasury = 0x32;
constexpr int kFreighters = 0x36;
constexpr int kFreightersFree = 0x38;
constexpr int kCommandPoints = 0x3A;
constexpr int kCommandUsed = 0x3C;
constexpr int kResearch = 0xAC;
constexpr int kFoodNet = 0xB0;
constexpr int kNetBc = 0xB2;
constexpr int kResearchPoints = 0x1EB;
constexpr int kTargetField = 0x321;

}  // namespace

Expected<sim::MapValues, SaveError> to_map_values(const SaveFile& save, sim::PlayerId viewer,
                                                  const sim::ResearchRules& research, std::string_view name) {
    auto state = to_research_state(save, name);
    if (!state) {
        return Unexpected{state.error()};
    }
    if (viewer >= save.player_count || viewer >= save.players.size()) {
        return Unexpected{
            SaveError{.code = SaveErrorCode::count_out_of_range,
                      .file = std::string{name},
                      .offset = kPlayerCountOffset,
                      .message = std::format("{}: viewer {} outside the {} players", name, viewer, save.player_count)}};
    }
    const sim::RecordTable& p = state->players;
    sim::MapValues out;
    out.treasury = static_cast<std::int32_t>(p.u32(viewer, kTreasury));
    out.income = static_cast<std::int16_t>(p.i16(viewer, kNetBc));
    out.tax_rate = static_cast<std::uint8_t>(p.u8(viewer, kTaxRate));
    out.command_points = static_cast<std::int16_t>(p.i16(viewer, kCommandPoints));
    out.command_used = static_cast<std::int16_t>(p.i16(viewer, kCommandUsed));
    out.food = static_cast<std::int16_t>(p.i16(viewer, kFoodNet));
    out.freighters = static_cast<std::int16_t>(p.i16(viewer, kFreighters));
    out.freighters_free = static_cast<std::int16_t>(p.i16(viewer, kFreightersFree));
    out.freighters_to_scrap = sim::freighters_to_scrap(p, viewer);
    out.research = static_cast<std::int16_t>(p.i16(viewer, kResearch));
    out.research_pending = p.u8(viewer, kResearchPending) != 0;
    const int field = p.u8(viewer, kTargetField);
    out.has_target = field != 0;
    if (out.has_target) {
        const sim::Research r(*state, research);
        out.research_turns = static_cast<std::int16_t>(r.turns_until(viewer).value_or(-1));
        out.research_chance = sim::Research::breakthrough_chance(
            static_cast<std::int64_t>(static_cast<std::int32_t>(p.u32(viewer, kResearchPoints))) + out.research,
            r.field_cost(viewer, field), research.whole_numbers);
    }
    OPENMOO2_LOG_TRACE("save", "map values of empire {}: {} BC ({:+}), command {}/{}, food {}, research {}", viewer,
                       out.treasury, out.income, out.command_used, out.command_points, out.food, out.research);
    return out;
}

}  // namespace openmoo2::save
