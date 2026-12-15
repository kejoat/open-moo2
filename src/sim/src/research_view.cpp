#include "openmoo2/sim/research_view.hpp"

#include <algorithm>
#include <format>

namespace openmoo2::sim {

namespace {
constexpr std::uint8_t kResearchable = 2;
constexpr std::uint8_t kSelectable = 1;
}  // namespace

Expected<ResearchBoxView, std::string> research_box_view(const ResearchState& state, const TechTree& tree,
                                                         bool box_mode) {
    ResearchBoxView view;
    // The box lists the target field too (the original clears the target while it builds the list); the advisor dialog
    // skips it.
    const std::int32_t skip = box_mode ? -1 : state.target_field;
    for (std::size_t pos = 0; pos < kResearchColumns; ++pos) {
        const std::int32_t column = tree.column_order[pos];
        std::int32_t field = tree.chain_start[static_cast<std::size_t>(column) - 1];
        std::size_t steps = 0;
        while (field != 0 && !(state.field_state[static_cast<std::size_t>(field)] == kResearchable && field != skip)) {
            field = tree.next[static_cast<std::size_t>(field)];
            if (++steps > kTechFields) {
                return Unexpected{std::format("research box: the chain of column {} does not end", column)};
            }
        }
        if (field == 0) {
            continue;
        }
        ResearchSlot& slot = view.slots[pos];
        const auto f = static_cast<std::size_t>(field);
        slot.present = true;
        slot.column = static_cast<std::uint8_t>(column);
        slot.field = static_cast<std::uint8_t>(field);
        slot.repeatable = tree.is_repeatable(field);
        slot.target = field == state.target_field;
        std::int32_t cost = tree.cost[f];
        if (slot.repeatable) {
            slot.repeat_number = static_cast<std::uint32_t>(state.completions[f]) + (box_mode ? 1U : 0U);
            cost += tree.repeat_step * static_cast<std::int32_t>(slot.repeat_number);
            slot.lines.push_back({static_cast<std::uint16_t>(field + 0x81), false, false});
        } else {
            for (const std::uint16_t app : tree.field_apps[f]) {
                if (app != 0 && state.app_state[app] == kSelectable) {
                    slot.lines.push_back({app, false, false});
                }
            }
            if (slot.lines.empty()) {
                slot.lines.push_back({0, true, false});
            }
        }
        slot.remaining = std::max(cost - state.accumulated, 0);
        slot.all_lines = slot.target && (state.creative || tree.is_special(field));
        for (ResearchLine& line : slot.lines) {
            // A repeatable field's line carries the numeral, so it never equals the target app's plain name.
            line.bright = slot.target &&
                          (slot.all_lines || (!slot.repeatable && !line.placeholder && line.app == state.target_app));
        }
    }
    return view;
}

}  // namespace openmoo2::sim
