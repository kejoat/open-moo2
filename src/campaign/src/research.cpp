// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What research may do on a map of a campaign (research.hpp).
#include "openmoo2/campaign/research.hpp"

#include <algorithm>
#include <string>

#include "openmoo2/core/log.hpp"

namespace openmoo2::campaign {
namespace {

using sim::CampaignOrder;
using sim::CampaignOrderKind;

}  // namespace

ResearchLimits research_on(const Campaign& campaign, const Map& map) {
    ResearchLimits out = map.research;
    out.endless = out.endless ? out.endless : campaign.research.endless;
    out.max_cost = out.max_cost ? out.max_cost : campaign.research.max_cost;
    out.locked = out.locked ? out.locked : campaign.research.locked;
    return out;
}

bool locked_by_name(const ResearchLimits& limits, int technology) {
    return limits.locked && std::ranges::find(*limits.locked, technology) != limits.locked->end();
}

namespace {
// Carries out one order; a refusal is for the log of the author.
void carry_out(sim::TurnState& game, const sim::TurnRules& rules, const sim::Mission& mission, sim::MissionState& state,
               sim::MissionStep& step, const CampaignOrder& order) {
    if (const std::string why = sim::carry_out_order(game, mission, state, order, step, &rules); !why.empty()) {
        OPENMOO2_LOG_WARN("campaign", "research: {}: {}", sim::campaign_order_text(order), why);
    }
}
}  // namespace

void limit_research(sim::TurnState& game, const sim::TurnRules& rules, const sim::Mission& mission,
                    sim::MissionState& state, const ResearchLimits& limits, Level level, sim::MissionStep& step) {
    const bool no_levels = limits.endless && !*limits.endless;
    if (limits.max_cost || no_levels) {
        carry_out(game, rules, mission, state, step,
                  {.kind = CampaignOrderKind::limit_research,
                   .amount = limits.max_cost ? limits.max_cost->at(level) : -1,
                   .hold = no_levels});
    }
    for (const int technology : limits.locked.value_or(std::vector<int>{})) {
        carry_out(game, rules, mission, state, step,
                  {.kind = CampaignOrderKind::lock_technology, .number = technology, .hold = true});
    }
}

void set_knowledge(sim::TurnState& game, const sim::TurnRules& rules, const sim::Mission& mission,
                   sim::MissionState& state, const Map& map, sim::MissionStep& step) {
    for (const Empire& e : map.empires) {
        const int who = empire_number(map, e.id);
        for (const int technology : e.knows) {
            carry_out(game, rules, mission, state, step,
                      {.kind = CampaignOrderKind::give_technology, .who = who, .number = technology});
        }
        // A gift can teach another technology too.
        for (const int technology : e.lacks) {
            carry_out(game, rules, mission, state, step,
                      {.kind = CampaignOrderKind::take_technology, .who = who, .number = technology});
        }
    }
}

}  // namespace openmoo2::campaign
