#include "openmoo2/sim/tech_tree.hpp"

#include <algorithm>
#include <format>

#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

bool TechTree::is_special(std::int32_t field) const noexcept {
    return std::ranges::find(special_fields, field) != special_fields.end();
}

Expected<TechTree, std::string> TechTree::from_rule_file(const RuleFile& f) {
    TechTree t;
    OPENMOO2_TRY(read_table(f, "techtree.field", kTechFields, 3, 0, 1'000'000,
                            [&t](std::uint32_t r, std::uint32_t c, std::int32_t v) {
                                (c == 0 ? t.cost : c == 1 ? t.next : t.tier)[r] = v;
                            }));
    OPENMOO2_TRY(read_table(
        f, "techtree.app", kTechApps, 2, -1, 1000,
        [&t](std::uint32_t r, std::uint32_t c, std::int32_t v) { (c == 0 ? t.app_field : t.app_flag)[r] = v; }));
    OPENMOO2_TRY(row(f, "techtree.chain_start", t.chain_start, 0, static_cast<std::int32_t>(kTechFields) - 1));
    OPENMOO2_TRY(row(f, "techtree.column_order", t.column_order, 1, static_cast<std::int32_t>(kResearchColumns)));
    OPENMOO2_TRY(row(f, "techtree.special_fields", t.special_fields, 0, static_cast<std::int32_t>(kTechFields) - 1));
    OPENMOO2_TRY(
        scalar(f, "techtree.first_repeat_field", t.first_repeat_field, 1, static_cast<std::int32_t>(kTechFields) - 1));
    OPENMOO2_TRY(scalar(f, "techtree.repeat_step", t.repeat_step, 0, 1'000'000));
    for (std::size_t i = 0; i < kTechFields; ++i) {
        if (t.next[i] >= static_cast<std::int32_t>(kTechFields)) {
            return Unexpected{std::format("techtree.field row {}: next field {} is outside 0..{}", i + 1, t.next[i],
                                          kTechFields - 1)};
        }
    }
    for (std::size_t a = 0; a < kTechApps; ++a) {
        const std::int32_t field = t.app_field[a];
        if (field >= static_cast<std::int32_t>(kTechFields)) {
            return Unexpected{
                std::format("techtree.app row {}: field {} is outside -1..{}", a + 1, field, kTechFields - 1)};
        }
        if (field <= 0 || field == kUnusedField) {
            continue;
        }
        auto& slots = t.field_apps[static_cast<std::size_t>(field)];
        const auto free_slot = std::ranges::find(slots, std::uint16_t{0});
        if (free_slot == slots.end()) {
            return Unexpected{
                std::format("techtree.app row {}: field {} has more than {} apps", a + 1, field, kAppsPerField)};
        }
        *free_slot = static_cast<std::uint16_t>(a);
    }
    return t;
}

}  // namespace openmoo2::sim
