// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reads the computer players' tables from the rule file.
#include "openmoo2/sim/ai_rules.hpp"

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

Expected<AiRules, std::string> AiRules::from_rule_file(const RuleFile& f) {
    AiRules r;
    OPENMOO2_TRY(row(f, "ai.building_tech", r.building_tech, 0, 255));
    OPENMOO2_TRY(technologies(f, "ai.building_tech", r.building_tech));
    OPENMOO2_TRY(row(f, "ai.hull_weight", r.hull_weight, 0, 1000));
    OPENMOO2_TRY(row(f, "ai.strength_bias", r.strength_bias, 0, 1000));
    OPENMOO2_TRY(row(f, "ai.drive_defence", r.drive_defence, 0, 100));
    OPENMOO2_TRY(row(f, "ai.monster_structure", r.monster_structure, 0, 10000));
    OPENMOO2_TRY(read_table(f, "ai.queue_tech", kAiQueueRows, 6, -1, 1000,
                            [&r](std::uint32_t rw, std::uint32_t col, std::int32_t v) {
                                AiQueueRow& q = r.queue_tech[rw];
                                (col == 0   ? q.building
                                 : col == 1 ? q.tech
                                 : col == 2 ? q.weight
                                 : col == 3 ? q.min_pop
                                 : col == 4 ? q.pop_term
                                            : q.group) = v;
                            }));
    OPENMOO2_TRY(row(f, "ai.queue_gravity", r.queue_gravity, 0, 1000));
    OPENMOO2_TRY(scalar(f, "ai.queue_nothing", r.queue_nothing, 0, 1000));
    OPENMOO2_TRY(row(f, "ai.base_hits", r.base_hits, 0, 10000));
    // Every queue row must point into the building, technology and group tables.
    for (std::size_t i = 0; i < kAiQueueRows; ++i) {
        const AiQueueRow& q = r.queue_tech[i];
        struct Index {
            std::size_t col;
            std::int32_t value, lowest, highest;
        };
        OPENMOO2_TRY(technology(f, "ai.queue_tech", i, 1, r.queue_tech[i].tech));
        for (const Index& x : {Index{0, q.building, 1, 48}, Index{4, q.pop_term, 0, 2}, Index{5, q.group, 0, 4}}) {
            if (x.value < x.lowest || x.value > x.highest) {
                return rule_outside(f, "ai.queue_tech", i, x.col, x.value, x.lowest, x.highest);
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ai rules: read");
    return r;
}

}  // namespace openmoo2::sim
