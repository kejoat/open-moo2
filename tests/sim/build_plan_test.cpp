// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A build list meets the seven places of the original's queue (#295).
#include "openmoo2/sim/build_plan.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;
using Items = std::vector<std::int16_t>;

namespace {

constexpr std::int16_t kNo = sim::kQueueEmpty;

// A build screen view with that queue and those possible items.
sim::BuildScreenView view_of(const Items& queue, Items possible) {
    sim::BuildScreenView v;
    v.queue.fill(kNo);
    std::ranges::copy(queue, v.queue.begin());
    v.building_ids = std::move(possible);
    return v;
}

// The filled places of a plan.
Items queue_of(const sim::BuildPlan& plan) {
    Items out;
    std::ranges::copy_if(plan.queue, std::back_inserter(out), [](std::int16_t q) { return q != kNo; });
    return out;
}

// No item is excluded.
bool nothing(std::int16_t /*code*/) {
    return false;
}

}  // namespace

TEST_CASE("build plan: what is possible is ordered, the rest waits in its order", "[sim][build-lists]") {
    const auto plan = sim::plan_build_list(view_of({30}, {1, 2, 3, 30}), {1, 40, 2, 41, 30, 3},
                                           [](std::int16_t code) { return code == 3; });
    CHECK(queue_of(plan) == Items{30, 1, 2});  // 3 stands already, 30 is ordered already
    CHECK(plan.added == 2);
    CHECK(plan.waiting == Items{40, 41});
}

TEST_CASE("build plan: the limit of seven stays", "[sim][build-lists]") {
    const Items eight{1, 2, 3, 4, 5, 6, 7, 8};
    const auto plan = sim::plan_build_list(view_of({}, eight), eight, nothing);
    CHECK(queue_of(plan) == Items{1, 2, 3, 4, 5, 6, 7});
    CHECK(plan.waiting == Items{8});
    const auto full = sim::plan_build_list(view_of({1, 2, 3, 4, 5, 6, 7}, eight), {8, sim::kQueueHousing}, nothing);
    CHECK(full.added == 0);
    CHECK(full.waiting == Items{8, sim::kQueueHousing});
}

TEST_CASE("build plan: new items go before what never ends", "[sim][build-lists]") {
    const Items some{1, 2};
    CHECK(queue_of(sim::plan_build_list(view_of({sim::kQueueTradeGoods}, some), {1, 2, sim::kQueueHousing}, nothing)) ==
          Items{1, 2, sim::kQueueTradeGoods});
    // A repeated ship: the item and its marker stay together.
    CHECK(queue_of(sim::plan_build_list(view_of({30, -50, sim::kQueueRepeat}, some), {1, sim::kQueueHousing},
                                        nothing)) == Items{30, 1, -50, sim::kQueueRepeat});
    CHECK(queue_of(sim::plan_build_list(view_of({}, some), {1, 40, sim::kQueueHousing}, nothing)) ==
          Items{1, sim::kQueueHousing});
    // A repeated item that was bought this turn keeps the first place.
    sim::BuildScreenView bought = view_of({-50, sim::kQueueRepeat}, some);
    bought.bought = 20;
    CHECK(sim::plan_build_list(bought, {1}, nothing).queue[0] == -50);
    // The bought item is gone, the repeated one only gets its production: the list goes before it as ever (#1180).
    bought.bought_gone = true;
    CHECK(queue_of(sim::plan_build_list(bought, {1}, nothing)) == Items{1, -50, sim::kQueueRepeat});
    // An item bought this turn without a mark keeps the first place, the new one comes behind it.
    sim::BuildScreenView single = view_of({30, -50, sim::kQueueRepeat}, some);
    single.bought = 20;
    CHECK(queue_of(sim::plan_build_list(single, {1}, nothing)) == Items{30, 1, -50, sim::kQueueRepeat});
}

TEST_CASE("build plan: a repeated item bought this turn keeps its mark, the list waits a turn (#932)",
          "[sim][build-lists]") {
    sim::BuildScreenView view = view_of({-50, sim::kQueueRepeat}, {5, 6});
    view.bought = 100;
    const auto closed = sim::plan_build_list(view, {5, 40, 6, sim::kQueueHousing}, nothing, true);
    CHECK(queue_of(closed) == Items{-50, sim::kQueueRepeat});
    CHECK(closed.added == 0);
    CHECK(closed.waiting == Items{5, 40, 6});
    // The next turn nothing is bought any more: the waiting items go before the repeated one.
    view.bought = 0;
    const auto later = sim::plan_build_list(view, closed.waiting, nothing);
    CHECK(queue_of(later) == Items{5, 6, -50, sim::kQueueRepeat});
    CHECK(later.waiting == Items{40});
}

TEST_CASE("build plan: the list's closing item replaces the other endless one at the end", "[sim][build-lists]") {
    const Items some{1, 2};
    const Items list{1, sim::kQueueHousing};
    const auto fresh = sim::plan_build_list(view_of({sim::kQueueTradeGoods}, some), list, nothing, true);
    CHECK(queue_of(fresh) == Items{1, sim::kQueueHousing});
    CHECK(fresh.added == 2);
    CHECK(fresh.replaced == 1);
    CHECK(fresh.waiting.empty());
    // A full queue needs no free place for it.
    const auto full = sim::plan_build_list(view_of({1, 2, 3, 4, 5, 6, sim::kQueueTradeGoods}, some),
                                           {sim::kQueueHousing}, nothing, true);
    CHECK(queue_of(full) == Items{1, 2, 3, 4, 5, 6, sim::kQueueHousing});
    // Something waits behind it, or it repeats: the queue stays.
    const auto behind =
        sim::plan_build_list(view_of({sim::kQueueTradeGoods, 2}, some), {sim::kQueueHousing}, nothing, true);
    CHECK(queue_of(behind) == Items{sim::kQueueTradeGoods, 2});
    CHECK(behind.replaced == 0);
    const auto repeated =
        sim::plan_build_list(view_of({-50, sim::kQueueRepeat}, some), {sim::kQueueHousing}, nothing, true);
    CHECK(queue_of(repeated) == Items{-50, sim::kQueueRepeat});
    // What waited from an earlier turn replaces nothing.
    CHECK(queue_of(sim::plan_build_list(view_of({sim::kQueueTradeGoods}, some), list, nothing)) ==
          Items{1, sim::kQueueTradeGoods});
}

TEST_CASE("build plan: what a bigger building has replaced is known (#1350)", "[sim][build-lists]") {
    const auto with = [](int standing) { return [standing](int id) { return id == standing; }; };
    CHECK(sim::building_replaced(0x28, with(8)));  // a base in orbit by either bigger one
    CHECK(sim::building_replaced(0x28, with(0x29)));
    CHECK(sim::building_replaced(8, with(0x29)));
    CHECK_FALSE(sim::building_replaced(8, with(0x28)));  // the smaller one replaces nothing
    CHECK_FALSE(sim::building_replaced(0x29, with(8)));
    CHECK_FALSE(sim::building_replaced(0x28, with(0x28)));
    const auto plan = sim::plan_build_list(view_of({}, {2}), {0x28, 2, 0x29},
                                           [&](std::int16_t code) { return sim::building_replaced(code, with(8)); });
    CHECK(queue_of(plan) == Items{2});
    CHECK(plan.waiting == Items{0x29});  // the biggest one still waits for its technology
}
