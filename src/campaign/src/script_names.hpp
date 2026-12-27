// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The author's names in what a script asks and orders, looked up in the campaign (not part of the public interface).
// The running game and the trial of the tools use the same functions, so both say the same about a wrong name.
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/scripting/campaign_api.hpp"
#include "openmoo2/sim/mission.hpp"

namespace openmoo2::campaign {

// A sentence for the author in both languages.
struct BothWords {
    std::string en{};
    std::string de{};
};
template <class T>
using Named = Expected<T, BothWords>;

struct ScriptNames {
    const Package& package;
    const Station& station;

    [[nodiscard]] Named<int> empire(std::string_view id) const;
    [[nodiscard]] Named<int> star(std::string_view place) const;
    [[nodiscard]] Named<int> goal(std::string_view id) const;  // -1: the answers at the start have taken it away
    [[nodiscard]] Named<int> variable(std::string_view id, bool counter) const;
    [[nodiscard]] Named<int> number(scripting::Function function, std::int64_t number) const;
};

// A question about the game as the condition of the simulation that answers it, for every question with arguments.
[[nodiscard]] Named<sim::MissionCondition> condition_of(const ScriptNames& names, scripting::Function question,
                                                        std::span<const scripting::Value> args);
// An order as one of the campaign.
[[nodiscard]] Named<sim::CampaignOrder> order_of(const ScriptNames& names, const scripting::Command& command);

}  // namespace openmoo2::campaign
