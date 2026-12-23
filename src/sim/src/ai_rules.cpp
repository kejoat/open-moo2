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
        if (q.building < 1 || q.building > 48 || q.tech > 255 || q.pop_term > 2 || q.group > 4 || q.tech < 0 ||
            q.pop_term < 0 || q.group < 0) {
            return Unexpected{at(*f.find("ai.queue_tech"), "ai.queue_tech") + " row " + std::to_string(i + 1) +
                              ": building " + std::to_string(q.building) + ", technology " + std::to_string(q.tech) +
                              ", term " + std::to_string(q.pop_term) + ", group " + std::to_string(q.group) +
                              " outside the tables"};
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ai rules: read");
    return r;
}

}  // namespace openmoo2::sim
