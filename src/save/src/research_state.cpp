#include "openmoo2/save/research_state.hpp"

#include <algorithm>
#include <format>

namespace openmoo2::save {

Expected<sim::ResearchState, SaveError> to_research_state(const SaveFile& save, std::size_t player,
                                                          std::string_view name) {
    const std::size_t base = kPlayerOffset + player * kPlayerSize;
    if (player >= save.player_count || player >= save.players.size()) {
        return Unexpected{SaveError{.code = SaveErrorCode::count_out_of_range,
                                    .file = std::string{name},
                                    .offset = base,
                                    .message = std::format("{}: at offset 0x{:X}: player {} outside the {} players",
                                                           name, base, player, save.player_count)}};
    }
    const auto& raw = save.players[player].raw;
    sim::ResearchState s;
    std::copy_n(raw.begin() + kPlayerFieldStateOffset, s.field_state.size(), s.field_state.begin());
    std::copy_n(raw.begin() + kPlayerAppStateOffset, s.app_state.size(), s.app_state.begin());
    std::copy_n(raw.begin() + kPlayerCompletionsOffset, s.completions.size(), s.completions.begin());
    s.accumulated = static_cast<std::int32_t>(save.players[player].research_accumulated);
    s.target_field = raw[kPlayerResearchTargetOffset];
    s.target_app = raw[kPlayerResearchTargetOffset + 1];
    s.creative = raw[kPlayerCreativeOffset] == 1;
    const auto bad = [&](std::size_t at, const char* what, unsigned value, std::size_t limit) {
        return SaveError{.code = SaveErrorCode::count_out_of_range,
                         .file = std::string{name},
                         .offset = base + at,
                         .message = std::format("{}: at offset 0x{:X}: player {} {} {} is outside 0..{}", name,
                                                base + at, player, what, value, limit - 1)};
    };
    if (s.target_field >= sim::kTechFields) {
        return Unexpected{bad(kPlayerResearchTargetOffset, "research target field", s.target_field, sim::kTechFields)};
    }
    if (s.target_app >= sim::kTechApps) {
        return Unexpected{bad(kPlayerResearchTargetOffset + 1, "research target app", s.target_app, sim::kTechApps)};
    }
    return s;
}

}  // namespace openmoo2::save
