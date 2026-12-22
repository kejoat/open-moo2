// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/build_plan.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace openmoo2::sim {
namespace {

bool endless(std::int16_t code) {
    return code == kQueueTradeGoods || code == kQueueHousing;
}

}  // namespace

BuildPlan plan_build_list(const BuildScreenView& view, const std::vector<std::int16_t>& items,
                          const std::function<bool(std::int16_t)>& built) {
    std::vector<std::int16_t> queue;
    std::ranges::copy_if(view.queue, std::back_inserter(queue), [](std::int16_t q) { return q != kQueueEmpty; });
    BuildPlan plan;
    // The place before the first item that never ends; a bought item keeps the first place.
    const auto place = [&] {
        std::size_t at = 0;
        while (at < queue.size() && !endless(queue[at]) && (at + 1 >= queue.size() || queue[at + 1] != kQueueRepeat)) {
            ++at;
        }
        return at == 0 && view.bought != 0 && !queue.empty() ? std::size_t{1} : at;
    };
    for (const std::int16_t code : items) {
        const bool never_ends = endless(code);
        if (std::ranges::find(queue, code) != queue.end() || (!never_ends && built(code))) {
            continue;
        }
        if (never_ends &&
            (std::ranges::any_of(queue, endless) || std::ranges::find(queue, kQueueRepeat) != queue.end())) {
            continue;  // the colony has something endless, and a second one would never have its turn
        }
        const bool possible = never_ends || std::ranges::find(view.building_ids, code) != view.building_ids.end();
        if (!possible || queue.size() >= static_cast<std::size_t>(kQueueSlots)) {
            plan.waiting.push_back(code);
            continue;
        }
        queue.insert(never_ends ? queue.end() : queue.begin() + static_cast<std::ptrdiff_t>(place()), code);
        ++plan.added;
    }
    plan.queue.fill(kQueueEmpty);
    std::ranges::copy(queue, plan.queue.begin());
    return plan;
}

}  // namespace openmoo2::sim
