// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's build lists (build_plan.hpp): what of a wished list goes into a colony's queue and where.
#include "openmoo2/sim/build_plan.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>

#include "openmoo2/core/log.hpp"

namespace openmoo2::sim {
namespace {

// Trade goods and housing never finish.
bool endless(std::int16_t code) {
    return code == kQueueTradeGoods || code == kQueueHousing;
}

}  // namespace

// Adds what is new and possible before the first endless item; the rest is reported as waiting. With
// `replace_endless` a list's closing item takes the place of the endless item at the end of the queue.
BuildPlan plan_build_list(const BuildScreenView& view, const std::vector<std::int16_t>& items,
                          const std::function<bool(std::int16_t)>& built, bool replace_endless) {
    std::vector<std::int16_t> queue;
    std::ranges::copy_if(view.queue, std::back_inserter(queue), [](std::int16_t q) { return q != kQueueEmpty; });
    BuildPlan plan;
    // The place before the first item that never ends (what never ends cannot be bought, so a bought one stays first).
    const auto place = [&] {
        std::size_t at = 0;
        while (at < queue.size() && !endless(queue[at]) && (at + 1 >= queue.size() || queue[at + 1] != kQueueRepeat)) {
            ++at;
        }
        return at;
    };
    // The repeated item was bought this turn: it stays first and its mark behind it, so nothing has a place (#932).
    const bool closed = view.bought != 0 && !view.bought_gone && queue.size() > 1 && queue[1] == kQueueRepeat;
    for (const std::int16_t code : items) {
        const bool never_ends = endless(code);
        if (std::ranges::find(queue, code) != queue.end() || (!never_ends && built(code))) {
            continue;
        }
        // The closing item takes the place of the endless item that is last, so nothing behind it moves (#460).
        if (never_ends && replace_endless && !queue.empty() && endless(queue.back()) &&
            std::ranges::find(queue, kQueueRepeat) == queue.end()) {
            queue.back() = code;
            ++plan.added;
            ++plan.replaced;
            continue;
        }
        if (never_ends &&
            (std::ranges::any_of(queue, endless) || std::ranges::find(queue, kQueueRepeat) != queue.end())) {
            continue;  // the colony has something endless, and a second one would never have its turn
        }
        const bool possible = never_ends || std::ranges::find(view.building_ids, code) != view.building_ids.end();
        if (!possible || closed || queue.size() >= static_cast<std::size_t>(kQueueSlots)) {
            plan.waiting.push_back(code);
            continue;
        }
        queue.insert(never_ends ? queue.end() : queue.begin() + static_cast<std::ptrdiff_t>(place()), code);
        ++plan.added;
    }
    plan.queue.fill(kQueueEmpty);
    std::ranges::copy(queue, plan.queue.begin());
    OPENMOO2_LOG_TRACE("sim", "build list for colony {}: {} items added, {} wait", view.colony, plan.added,
                       plan.waiting.size());
    return plan;
}

}  // namespace openmoo2::sim
