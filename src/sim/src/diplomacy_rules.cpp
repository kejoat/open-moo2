// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reads the personality and race attitude tables from the rule file.
#include "openmoo2/sim/diplomacy_rules.hpp"

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

Expected<DiplomacyRules, std::string> DiplomacyRules::from_rule_file(const RuleFile& f) {
    DiplomacyRules r;
    OPENMOO2_TRY(read_table(f, "diplomacy.personality", kPersonalityValues, 8, -1000, 1000,
                            [&r](std::uint32_t row, std::uint32_t col, std::int32_t v) {
                                std::array<std::int32_t, kPersonalityValues>* column[8] = {
                                    &r.relation_bias,        &r.threat_bias, &r.threat_cap, &r.offer_chance,
                                    &r.ask_despite_bond_pct, &r.ask_bias,    &r.bond_turns, &r.treaty_end_pct};
                                (*column[col])[row] = v;
                            }));
    OPENMOO2_TRY(read_table(
        f, "diplomacy.race_attitude", kDipRaces, kDipRaces, -128, 255,
        [&r](std::uint32_t row, std::uint32_t col, std::int32_t v) { r.race_attitude[row * kDipRaces + col] = v; }));
    OPENMOO2_TRY(row(f, "diplomacy.wish_start", r.wish_start, -1000, 1000));
    OPENMOO2_LOG_TRACE("sim", "diplomacy rules: read");
    return r;
}

}  // namespace openmoo2::sim
