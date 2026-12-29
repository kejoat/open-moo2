// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The build screen's working copy of the queue (docs/re/build-screen.md "Editing"): the clicks of the original's input
// handler, verified there against the running game (appending, toggling buildings, moving, deleting, the bought slot).
#include "openmoo2/ui/build_queue_editor.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;
using Queue = ui::BuildQueueEditor::Queue;

namespace {

// A build screen view with that queue.
sim::BuildScreenView view_with(Queue queue, std::uint16_t bought = 0) {
    sim::BuildScreenView v;
    v.colony = 3;
    v.queue = queue;
    v.bought = bought;
    v.free_planets = 2;
    v.free_ship_records = 10;
    v.ships = {{sim::kQueueFreighters, false}, {-50, true}, {sim::kQueueColonyShip, false}};
    return v;
}

constexpr std::int16_t kE = sim::kQueueEmpty;
constexpr std::int16_t kTG = sim::kQueueTradeGoods;
constexpr std::int16_t kHouse = sim::kQueueHousing;
constexpr std::int16_t kSpy = sim::kQueueSpy;
constexpr std::int16_t kRep = sim::kQueueRepeat;

}  // namespace

TEST_CASE("build queue editor: a building entry is appended and removed again (toggle)", "[ui][build]") {
    ui::BuildQueueEditor e(view_with({kTG, kE, kE, kE, kE, kE, kE}));
    CHECK(e.click_building(kHouse) == ui::BuildNotice::none);
    CHECK(e.queue() == Queue{kTG, kHouse, kE, kE, kE, kE, kE});
    CHECK(e.click_building(5) == ui::BuildNotice::none);
    CHECK(e.queue() == Queue{kTG, kHouse, 5, kE, kE, kE, kE});
    CHECK(e.click_building(kHouse) == ui::BuildNotice::none);  // in the queue: removed, the rest moves up
    CHECK(e.queue() == Queue{kTG, 5, kE, kE, kE, kE, kE});
}

TEST_CASE("build queue editor: ship list entries repeat; a full queue gives a notice", "[ui][build]") {
    ui::BuildQueueEditor e(view_with({kSpy, kE, kE, kE, kE, kE, kE}));
    for (int i = 0; i < 6; ++i) {
        CHECK(e.click_ship(sim::kQueueFreighters) == ui::BuildNotice::none);
    }
    CHECK(e.queue()[6] == sim::kQueueFreighters);
    CHECK(e.click_ship(kSpy) == ui::BuildNotice::queue_full);
    CHECK(e.first_empty() == -1);
}

TEST_CASE("build queue editor: slots are moved before another slot or deleted by two clicks", "[ui][build]") {
    ui::BuildQueueEditor e(view_with({kSpy, 7, 9, kE, kE, kE, kE}));
    CHECK(e.click_slot(2) == ui::BuildNotice::none);
    CHECK(e.picked() == 2);
    CHECK(e.click_slot(0) == ui::BuildNotice::none);  // slot 2 moved before slot 0
    CHECK(e.queue() == Queue{9, kSpy, 7, kE, kE, kE, kE});
    CHECK(e.picked() == -1);
    CHECK(e.click_slot(1) == ui::BuildNotice::none);
    CHECK(e.click_slot(1) == ui::BuildNotice::none);  // the same slot twice: removed
    CHECK(e.queue() == Queue{9, 7, kE, kE, kE, kE, kE});
}

TEST_CASE("build queue editor: an empty slot can be picked up, the next click only ends that", "[ui][build]") {
    const Queue one{7, kE, kE, kE, kE, kE, kE};
    ui::BuildQueueEditor e(view_with(one));
    CHECK(e.click_slot(2) == ui::BuildNotice::none);
    CHECK(e.picked() == 2);
    CHECK(e.click_slot(0) == ui::BuildNotice::none);  // not a pick of slot 0: what is added now goes to the end
    CHECK(e.picked() == -1);
    CHECK(e.queue() == one);
    CHECK(e.click_slot(3) == ui::BuildNotice::none);
    CHECK(e.click_slot(3) == ui::BuildNotice::none);
    CHECK(e.picked() == -1);
    CHECK(e.queue() == one);
    CHECK(e.click_slot(5) == ui::BuildNotice::none);
    CHECK(e.click_ship(kSpy) == ui::BuildNotice::none);  // the empty places in front are closed up
    CHECK(e.picked() == -1);
    CHECK(e.queue() == Queue{7, kSpy, kE, kE, kE, kE, kE});
}

TEST_CASE("build queue editor: a repeat marker follows its item and is removed with it", "[ui][build]") {
    ui::BuildQueueEditor e(view_with({kSpy, kRep, 7, kE, kE, kE, kE}));
    e.click_slot(0);
    e.click_slot(0);  // delete the spy: its marker goes with it
    CHECK(e.queue() == Queue{7, kE, kE, kE, kE, kE, kE});

    ui::BuildQueueEditor m(view_with({kSpy, kRep, 7, kE, kE, kE, kE}));
    m.click_slot(2);
    m.click_slot(0);  // 7 before the spy
    CHECK(m.queue() == Queue{7, kSpy, kRep, kE, kE, kE, kE});
    m.click_slot(1);
    m.click_slot(0);  // the spy with its marker before 7
    CHECK(m.queue() == Queue{kSpy, kRep, 7, kE, kE, kE, kE});
}

TEST_CASE("build queue editor: a move with a repeat marker, whole and as the original does it (#235)", "[ui][build]") {
    // The original's results come from its own routine (0xB230D), run for every queue of up to seven slots.
    constexpr std::int16_t a = 20, b = 21, c = 22, d = 23, no = sim::kQueueEmpty;
    struct Move {
        Queue before{};
        int from = 0;
        int to = 0;
        Queue original{};
        Queue whole{};
    };
    const std::vector<Move> moves = {
        {{a, b, kRep, d, no, no, no}, 0, 2, {b, a, kRep, d, no, no, no}, {b, kRep, a, d, no, no, no}},
        {{a, kRep, c, no, no, no, no}, 0, 2, {a, kRep, no, no, no, no, no}, {c, a, kRep, no, no, no, no}},
        {{a, kRep, c, d, no, no, no}, 1, 2, {d, a, kRep, no, no, no, no}, {c, a, kRep, d, no, no, no}},
        {{a, b, kRep, d, no, no, no}, 1, 0, {b, kRep, a, no, no, no, no}, {b, kRep, a, d, no, no, no}},
        {{a, kRep, c, d, no, no, no}, 3, 1, {d, a, kRep, c, no, no, no}, {d, a, kRep, c, no, no, no}},
        {{a, b, c, d, no, no, no}, 0, 2, {b, c, a, d, no, no, no}, {b, c, a, d, no, no, no}},
    };
    for (const Move& m : moves) {
        for (const bool whole : {false, true}) {
            CAPTURE(m.before, m.from, m.to, whole);
            sim::BuildScreenView v = view_with(m.before);
            v.whole_moves = whole;
            ui::BuildQueueEditor e(v);
            e.click_slot(m.from);
            e.click_slot(m.to);
            CHECK(e.queue() == (whole ? m.whole : m.original));
        }
    }
    // A removal takes the item and its marker only, in both.
    for (const bool whole : {false, true}) {
        sim::BuildScreenView v = view_with({a, kRep, c, d, no, no, no});
        v.whole_moves = whole;
        ui::BuildQueueEditor e(v);
        e.click_slot(0);
        e.click_slot(0);
        CHECK(e.queue() == Queue{c, d, no, no, no, no, no});
    }
}

TEST_CASE("build queue editor: REPEAT BUILD adds the next item followed by a marker", "[ui][build]") {
    ui::BuildQueueEditor e(view_with({kE, kE, kE, kE, kE, kE, kE}));
    e.start_repeat();
    CHECK(e.repeat_mode());
    CHECK(e.click_ship(kSpy) == ui::BuildNotice::none);
    CHECK(e.queue() == Queue{kSpy, kRep, kE, kE, kE, kE, kE});
    CHECK(!e.repeat_mode());
}

TEST_CASE("build queue editor: the bought first item cannot be changed", "[ui][build]") {
    ui::BuildQueueEditor e(view_with({kSpy, 7, kE, kE, kE, kE, kE}, 100));
    CHECK(e.click_slot(0) == ui::BuildNotice::bought_locked);
    CHECK(e.click_building(7) == ui::BuildNotice::none);  // not first: removed (toggle) ...
    CHECK(e.click_building(7) == ui::BuildNotice::none);  // ... and appended again
    CHECK(e.click_slot(1) == ui::BuildNotice::none);
    CHECK(e.picked() == 1);
    CHECK(e.click_slot(0) == ui::BuildNotice::bought_locked);  // nothing may move before it
    CHECK(e.picked() == -1);
    CHECK(e.queue() == Queue{kSpy, 7, kE, kE, kE, kE, kE});
    ui::BuildQueueEditor b(view_with({5, 7, kE, kE, kE, kE, kE}, 10));
    CHECK(b.click_building(5) == ui::BuildNotice::bought_locked);  // removing building 5 = slot 0
}

TEST_CASE("build queue editor: the original's ship list keeps building 11 one click too long", "[ui][build]") {
    sim::BuildScreenView v = view_with({7, kE, kE, kE, kE, kE, kE});  // 2 free planets
    v.whole_moves = false;
    v.ships = {{sim::kQueueFreighters, false}, {sim::kQueueColonyShip, false}};
    ui::BuildQueueEditor e(v);
    CHECK(e.click_ship(sim::kColonyBaseBuilding) == ui::BuildNotice::none);
    CHECK(e.click_ship(sim::kColonyBaseBuilding) == ui::BuildNotice::none);
    CHECK(e.building11_listed());  // no planet is left
    CHECK(e.click_ship(sim::kColonyBaseBuilding) == ui::BuildNotice::none);
    CHECK(!e.building11_listed());
    CHECK(e.queue() == Queue{7, sim::kColonyBaseBuilding, sim::kColonyBaseBuilding, sim::kQueueFreighters, kE, kE, kE});
    e.click_slot(2);
    e.click_slot(2);  // one is taken out: the entry does not come back
    CHECK(!e.building11_listed());

    v.whole_moves = true;
    ui::BuildQueueEditor fixed(v);
    CHECK(fixed.click_ship(sim::kColonyBaseBuilding) == ui::BuildNotice::none);
    CHECK(fixed.building11_listed());
    CHECK(fixed.click_ship(sim::kColonyBaseBuilding) == ui::BuildNotice::none);
    CHECK(!fixed.building11_listed());
}

TEST_CASE("build queue editor: building 11 is limited by the free planets; new ships are queued as their code",
          "[ui][build]") {
    ui::BuildQueueEditor e(view_with({kE, kE, kE, kE, kE, kE, kE}));
    CHECK(e.click_ship(sim::kColonyBaseBuilding) == ui::BuildNotice::none);
    CHECK(e.click_ship(sim::kColonyBaseBuilding) == ui::BuildNotice::none);
    CHECK(e.click_ship(sim::kColonyBaseBuilding) == ui::BuildNotice::enough_bases);  // 2 free planets
    CHECK(e.count_of(sim::kColonyBaseBuilding) == 2);
    CHECK(e.click_ship(sim::kQueueColonyShip) == ui::BuildNotice::none);  // the sim creates the ship record on OK
    CHECK(e.click_ship(sim::kQueueColonyShip) == ui::BuildNotice::none);  // repeatable
    CHECK(e.count_of(sim::kQueueColonyShip) == 2);
    CHECK(e.click_ship(-50) == ui::BuildNotice::not_buildable);  // dim design slot
    CHECK(e.click_ship(sim::kQueueGap) == ui::BuildNotice::none);
}

TEST_CASE("build queue editor: OK asks about markers that stand before another item", "[ui][build]") {
    ui::BuildQueueEditor e(view_with({kTG, kHouse, kSpy, kE, kE, kE, kE}));
    CHECK(e.first_marker_before_item() == 0);
    e.delete_markers_before_items();  // the one that moves up is left for a second question (#235)
    CHECK(e.queue() == Queue{kHouse, kSpy, kE, kE, kE, kE, kE});
    CHECK(e.first_marker_before_item() == 0);
    e.delete_markers_before_items();
    CHECK(e.queue() == Queue{kSpy, kE, kE, kE, kE, kE, kE});
    CHECK(e.first_marker_before_item() == -1);
    ui::BuildQueueEditor repeated(view_with({kHouse, kRep, kTG, 7, kE, kE, kE}));  // the marker goes with it
    repeated.delete_markers_before_items();
    CHECK(repeated.queue() == Queue{kTG, 7, kE, kE, kE, kE, kE});
    ui::BuildQueueEditor last(view_with({kSpy, kTG, kE, kE, kE, kE, kE}));
    CHECK(last.first_marker_before_item() == -1);  // trade goods last: nothing stands behind it
    const sim::SetBuildQueue c = e.command();
    CHECK(c.colony == 3);
    CHECK(c.items == Queue{kSpy, kE, kE, kE, kE, kE, kE});
}

TEST_CASE("build queue editor: in 1.31 YES also takes the endless item at the end when another one is left (#1827)",
          "[ui][build]") {
    // Recorded in a game of the original: one question, and housing is gone though nothing stood behind it.
    sim::BuildScreenView v = view_with({-15, 15, kSpy, kRep, kTG, kHouse, kE});
    v.whole_moves = false;
    ui::BuildQueueEditor original(v);
    original.delete_markers_before_items();
    CHECK(original.queue() == Queue{-15, 15, kSpy, kTG, kE, kE, kE});
    CHECK(original.first_marker_before_item() == -1);
    v.whole_moves = true;  // fix.ui.queue_moves: only what stands before an item goes, then the next question comes
    ui::BuildQueueEditor repaired(v);
    repaired.delete_markers_before_items();
    CHECK(repaired.queue() == Queue{-15, 15, kSpy, kTG, kHouse, kE, kE});
    CHECK(repaired.first_marker_before_item() == 3);
    repaired.delete_markers_before_items();
    CHECK(repaired.queue() == Queue{-15, 15, kSpy, kHouse, kE, kE, kE});
}

TEST_CASE("build queue editor: a new ship item needs a free ship record (the notice at the click, #198)",
          "[ui][build]") {
    sim::BuildScreenView v = view_with({kE, kE, kE, kE, kE, kE, kE});
    v.free_ship_records = 1;
    ui::BuildQueueEditor e(v);
    CHECK(e.click_ship(sim::kQueueColonyShip) == ui::BuildNotice::none);
    CHECK(e.click_ship(sim::kQueueColonyShip) == ui::BuildNotice::no_free_ship);
    CHECK(e.count_of(sim::kQueueColonyShip) == 1);
    CHECK(e.click_ship(kSpy) == ui::BuildNotice::none);  // not a ship record
    // A ship that already holds a record gives it back when the item is dropped.
    sim::BuildScreenView full = view_with({-120, kE, kE, kE, kE, kE, kE});
    full.free_ship_records = 0;
    ui::BuildQueueEditor f(full);
    CHECK(f.click_ship(sim::kQueueColonyShip) == ui::BuildNotice::no_free_ship);
    f.click_slot(0);
    f.click_slot(0);  // pick and click again: removed
    CHECK(f.click_ship(sim::kQueueColonyShip) == ui::BuildNotice::none);
}

TEST_CASE("build queue editor: a refit takes a slot and no new ship record; taken out again its ship is lost",
          "[ui][build]") {
    sim::BuildScreenView v = view_with({kTG, kE, kE, kE, kE, kE, kE});
    v.free_ship_records = 0;
    ui::BuildQueueEditor e(v);
    const sim::RefitOrder refit{.ship = 6, .design_slot = 2, .officer_to_pool = true};
    CHECK(e.add_refit(refit) == ui::BuildNotice::none);
    CHECK(e.queue() == Queue{kTG, -106, kE, kE, kE, kE, kE});
    REQUIRE(e.command().refits.size() == 1);
    CHECK(e.command().refits[0] == refit);
    // A new ship still has no record to take, the refit did not use one.
    CHECK(e.click_ship(sim::kQueueColonyShip) == ui::BuildNotice::no_free_ship);
    CHECK(e.refits_in_queue());
    // Taking the item out of the queue keeps the order: the ship is refitted and lost, its record is free then.
    CHECK(e.removal_at(1) == -1);
    e.click_slot(1);
    CHECK(e.removal_at(1) == 1);
    e.click_slot(1);
    CHECK(e.queue() == Queue{kTG, kE, kE, kE, kE, kE, kE});
    CHECK_FALSE(e.refits_in_queue());
    REQUIRE(e.command().refits.size() == 1);
    CHECK(e.click_ship(sim::kQueueColonyShip) == ui::BuildNotice::none);
    // CANCEL sends the old queue with the lost refit.
    const auto cancel = e.cancel_command();
    REQUIRE(cancel.has_value());
    CHECK(cancel->items == Queue{kTG, kE, kE, kE, kE, kE, kE});
    CHECK(cancel->refits.size() == 1);
    CHECK_FALSE(ui::BuildQueueEditor(v).cancel_command().has_value());
}

// fix.colony.refit_taken_back (#996): until OK the game hears nothing of a refit.
TEST_CASE("build queue editor: with the rule a refit taken back is forgotten and CANCEL sends nothing",
          "[ui][build][refit_back]") {
    sim::BuildScreenView v = view_with({kTG, kE, kE, kE, kE, kE, kE});
    v.free_ship_records = 0;
    v.refit_kept = true;
    ui::BuildQueueEditor e(v);
    const sim::RefitOrder refit{.ship = 6, .design_slot = 2, .officer_to_pool = true};
    REQUIRE(e.add_refit(refit) == ui::BuildNotice::none);
    CHECK(e.refit_waits(-106));
    CHECK_FALSE(e.cancel_command().has_value());
    REQUIRE(e.command().refits.size() == 1);
    e.click_slot(1);
    e.click_slot(1);
    CHECK(e.queue() == Queue{kTG, kE, kE, kE, kE, kE, kE});
    CHECK_FALSE(e.refit_waits(-106));
    CHECK(e.command().refits.empty());
    // No record becomes free: the ship is still there.
    CHECK(e.click_ship(sim::kQueueColonyShip) == ui::BuildNotice::no_free_ship);
    // The same ship can be ordered again.
    REQUIRE(e.add_refit(refit) == ui::BuildNotice::none);
    CHECK(e.command().refits.size() == 1);
}

TEST_CASE("build queue editor: with the rule BUY orders the refit it buys and no other", "[ui][build][refit_back]") {
    for (const bool kept : {false, true}) {
        CAPTURE(kept);
        sim::BuildScreenView v = view_with({5, kE, kE, kE, kE, kE, kE});
        v.refit_kept = kept;
        ui::BuildQueueEditor e(v);
        e.start_repeat();
        REQUIRE(e.add_refit({.ship = 6}) == ui::BuildNotice::none);
        e.click_building(7);
        REQUIRE(e.queue() == Queue{5, -106, kRep, 7, kE, kE, kE});
        const sim::SetBuildQueue order = e.buy_command();
        CHECK(order.items == (kept ? Queue{5, 7, kE, kE, kE, kE, kE} : e.queue()));
        CHECK(order.refits.size() == (kept ? 0U : 1U));
        // The game has the queue of the order now; the screen shows the one of the player.
        sim::BuildScreenView after = v;
        after.queue = order.items;
        after.bought = 40;
        e.after_buy(after);
        CHECK(e.queue() == Queue{5, -106, kRep, 7, kE, kE, kE});
        CHECK(e.refit_waits(-106) == kept);
        CHECK_FALSE(e.cancel_command().has_value());
        CHECK(e.command().refits.size() == (kept ? 1U : 0U));
        CHECK(e.command().items == Queue{5, -106, kRep, 7, kE, kE, kE});
    }
    // As the first item the refit itself is bought, so it is ordered.
    sim::BuildScreenView v = view_with({kE, kE, kE, kE, kE, kE, kE});
    v.refit_kept = true;
    ui::BuildQueueEditor e(v);
    REQUIRE(e.add_refit({.ship = 6}) == ui::BuildNotice::none);
    REQUIRE(e.add_refit({.ship = 9}) == ui::BuildNotice::none);
    const sim::SetBuildQueue order = e.buy_command();
    CHECK(order.items == Queue{-106, kE, kE, kE, kE, kE, kE});
    REQUIRE(order.refits.size() == 1);
    CHECK(order.refits[0].ship == 6);
    sim::BuildScreenView after = v;
    after.queue = order.items;
    after.bought = 40;
    e.after_buy(after);
    CHECK(e.queue() == Queue{-106, -109, kE, kE, kE, kE, kE});
    CHECK_FALSE(e.refit_waits(-106));
    CHECK(e.refit_waits(-109));
}

TEST_CASE("build queue editor: the other half of a repeated item, and NO at the question of a special pop",
          "[ui][build]") {
    ui::BuildQueueEditor e(view_with({kSpy, sim::kQueueRepeat, kTG, kE, kE, kE, kE}));
    e.click_slot(0);
    CHECK(e.removal_at(0) == 0);
    CHECK(e.removal_at(1) == 0);
    CHECK(e.removal_at(2) == -1);
    e.decline_add();
    CHECK(e.picked() == -1);
    ui::BuildQueueEditor r(view_with({kSpy, kE, kE, kE, kE, kE, kE}));
    r.start_repeat();
    r.decline_add();
    CHECK_FALSE(r.repeat_mode());
    CHECK(r.queue() == Queue{kSpy, sim::kQueueRepeat, kE, kE, kE, kE, kE});
}

// NO with REPEAT BUILD on: the original adds the marker whatever stands before it (seen live 2026-12-24, #878).
TEST_CASE("build queue editor: NO leaves a lone repeat marker, unless a rule leaves it out", "[ui][build]") {
    for (const bool original : {true, false}) {
        CAPTURE(original);
        for (const Queue& before : {Queue{kE, kE, kE, kE, kE, kE, kE}, Queue{kTG, kE, kE, kE, kE, kE, kE},
                                    Queue{kSpy, kRep, kE, kE, kE, kE, kE}}) {
            sim::BuildScreenView v = view_with(before);
            v.lone_repeat = original;
            ui::BuildQueueEditor e(v);
            const auto slot = static_cast<std::size_t>(e.first_empty());
            e.start_repeat();
            e.decline_add();
            CHECK_FALSE(e.repeat_mode());
            Queue after = before;
            after[slot] = original ? kRep : kE;
            CHECK(e.queue() == after);
        }
    }
    // Items behind it can be added, and two clicks take the lone marker out.
    ui::BuildQueueEditor e(view_with({kRep, kE, kE, kE, kE, kE, kE}));
    CHECK(e.click_building(5) == ui::BuildNotice::none);
    CHECK(e.queue() == Queue{kRep, 5, kE, kE, kE, kE, kE});
    CHECK(e.first_marker_before_item() == 0);
    (void)e.click_slot(0);
    (void)e.click_slot(0);
    CHECK(e.queue() == Queue{5, kE, kE, kE, kE, kE, kE});
}

TEST_CASE("build queue editor: BUY names the old designs by the places of its own order (#1258)",
          "[ui][build][refit_back]") {
    sim::BuildScreenView v = view_with({kE, kE, kE, kE, kE, kE, kE});
    v.refit_kept = true;
    v.free_ship_records = 3;
    v.ships = {{-50, false}, {-51, false}};
    ui::BuildQueueEditor e(v);
    CHECK(e.keep_design(0, {}) == std::nullopt);  // nothing waits
    REQUIRE(e.click_ship(-51) == ui::BuildNotice::none);
    REQUIRE(e.add_refit({.ship = 6, .design_slot = 2}) == ui::BuildNotice::none);
    REQUIRE(e.click_ship(-50) == ui::BuildNotice::none);
    sim::DesignRecordBytes old{};
    old[0] = 'Q';
    const auto code = e.keep_design(0, old);
    REQUIRE(code.has_value());
    CHECK(e.queue() == Queue{-51, -106, *code, kE, kE, kE, kE});
    REQUIRE(e.click_ship(-50) == ui::BuildNotice::none);
    CHECK(e.click_ship(-50) == ui::BuildNotice::no_free_ship);  // the kept one takes a record as well
    const sim::SetBuildQueue buy = e.buy_command();
    CHECK(buy.items == Queue{-51, -50, -50, kE, kE, kE, kE});  // the refit waits for OK
    REQUIRE(buy.kept.size() == 1);
    CHECK(buy.kept[0].item == 1);
    CHECK(buy.kept[0].design == old);
    const sim::SetBuildQueue ok = e.command();
    CHECK(ok.items == Queue{-51, -106, -50, -50, kE, kE, kE});
    REQUIRE(ok.kept.size() == 1);
    CHECK(ok.kept[0].item == 2);
}

// A queue names ship record n as -100 - n: record 900 of a large game is -1000, the last one -2099.
TEST_CASE("build queue editor: a ship under construction keeps its record when a design is changed (#2022)",
          "[ui][build][refit_back]") {
    for (const std::int16_t first : {std::int16_t{-1000}, std::int16_t{-1001}, std::int16_t{-2099}}) {
        CAPTURE(first);
        sim::BuildScreenView v = view_with({first, kE, kE, kE, kE, kE, kE});
        v.free_ship_records = 2;
        v.ships = {{-50, false}};
        ui::BuildQueueEditor e(v);
        // It has its record already: both free records take new ships.
        REQUIRE(e.click_ship(-50) == ui::BuildNotice::none);
        REQUIRE(e.click_ship(-50) == ui::BuildNotice::none);
        CHECK(e.click_ship(-50) == ui::BuildNotice::no_free_ship);
        const auto code = e.keep_design(0, {});
        REQUIRE(code.has_value());
        CHECK(*code != first);
        const sim::SetBuildQueue ok = e.command();
        CHECK(ok.items == Queue{first, -50, -50, kE, kE, kE, kE});
        REQUIRE(ok.kept.size() == 2);
        CHECK(ok.kept[0].item == 1);
        CHECK(ok.kept[1].item == 2);
    }
}

TEST_CASE("build queue editor: a refit with a full queue answers with its own notice", "[ui][build]") {
    ui::BuildQueueEditor e(view_with({kTG, kSpy, kHouse, 5, 6, 7, 8}));
    CHECK(e.add_refit({.ship = 1, .design_slot = 0, .officer_to_pool = false}) == ui::BuildNotice::refit_queue_full);
    CHECK(e.command().refits.empty());
}

// The original stays on the screen after BUY and keeps the picked line, so an item gets before the bought one (#719).
TEST_CASE("build queue editor: after BUY the picked first line takes an item before it, unless a rule locks it",
          "[ui][build]") {
    for (const bool locked : {false, true}) {
        CAPTURE(locked);
        ui::BuildQueueEditor e(view_with({5, 7, kE, kE, kE, kE, kE}));
        CHECK(e.click_slot(0) == ui::BuildNotice::none);
        e.toggle_autobuild();
        CHECK_FALSE(e.buy_command().autobuild);  // OK stores the switch, BUY does not
        sim::BuildScreenView v = view_with({5, 7, kE, kE, kE, kE, kE}, 40);
        v.bought_locked = locked;
        e.after_buy(v);
        CHECK(e.picked() == (locked ? -1 : 0));
        CHECK(e.autobuild());
        CHECK(e.click_building(9) == ui::BuildNotice::none);
        CHECK(e.queue() == (locked ? Queue{5, 7, 9, kE, kE, kE, kE} : Queue{9, 5, 7, kE, kE, kE, kE}));
        CHECK(e.click_slot(0) == ui::BuildNotice::bought_locked);  // whatever stands first now
    }
    // Another picked line and REPEAT BUILD stay in both cases.
    ui::BuildQueueEditor e(view_with({5, 7, kE, kE, kE, kE, kE}));
    CHECK(e.click_slot(1) == ui::BuildNotice::none);
    e.start_repeat();
    sim::BuildScreenView v = view_with({5, 7, kE, kE, kE, kE, kE}, 40);
    v.bought_locked = true;
    e.after_buy(v);
    CHECK(e.picked() == 1);
    CHECK(e.repeat_mode());
}

// The bought item has left the queue by itself: nothing is locked, a wrong click can be taken back (#1180).
TEST_CASE("build queue editor: nothing is locked when the bought item is gone", "[ui][build]") {
    for (const std::int16_t first : {kE, kTG, kSpy}) {
        CAPTURE(first);
        sim::BuildScreenView v = view_with({first, kE, kE, kE, kE, kE, kE}, 375);
        v.bought_locked = true;
        v.bought_gone = true;
        ui::BuildQueueEditor e(v);
        CHECK(e.click_building(5) == ui::BuildNotice::none);
        CHECK(e.click_building(5) == ui::BuildNotice::none);
        CHECK_FALSE(e.in_queue(5));
        CHECK(e.click_slot(0) == ui::BuildNotice::none);
        CHECK(e.click_slot(0) == ui::BuildNotice::none);
        CHECK(e.first_empty() == 0);
    }
    // Without the rule the first place stays closed, as in 1.31.
    ui::BuildQueueEditor none(view_with({kTG, kE, kE, kE, kE, kE, kE}, 375));
    CHECK(none.click_slot(0) == ui::BuildNotice::bought_locked);
}

// The repeat marker belongs to its item: through it the bought item could be taken out or moved (#694).
TEST_CASE("build queue editor: the repeat marker of the bought first item is locked like the item", "[ui][build]") {
    const Queue queue{kSpy, kRep, 7, 9, kE, kE, kE};
    for (const bool whole : {false, true}) {
        CAPTURE(whole);
        sim::BuildScreenView v = view_with(queue, 40);
        v.whole_moves = whole;
        v.repeat_locked = true;
        ui::BuildQueueEditor e(v);
        CHECK(e.click_slot(1) == ui::BuildNotice::bought_locked);  // twice would take both out
        CHECK(e.picked() == -1);
        CHECK(e.click_slot(2) == ui::BuildNotice::none);
        CHECK(e.removal_at(1) == -1);
        CHECK(e.click_slot(1) == ui::BuildNotice::bought_locked);  // would go before the bought item
        CHECK(e.queue() == queue);
        CHECK(e.click_slot(3) == ui::BuildNotice::none);  // the others still move
        CHECK(e.click_slot(2) == ui::BuildNotice::none);
        CHECK(e.queue() == Queue{kSpy, kRep, 9, 7, kE, kE, kE});
    }
}

TEST_CASE("build queue editor: without the rule the marker of a bought item is as in 1.31 (#694)", "[ui][build]") {
    sim::BuildScreenView v = view_with({kSpy, kRep, 7, kE, kE, kE, kE}, 40);
    v.whole_moves = false;
    ui::BuildQueueEditor e(v);
    CHECK(e.click_slot(0) == ui::BuildNotice::bought_locked);
    CHECK(e.click_slot(1) == ui::BuildNotice::none);  // only the first slot is looked at
    CHECK(e.picked() == 1);
    CHECK(e.click_slot(1) == ui::BuildNotice::none);
    CHECK(e.queue() == Queue{7, kE, kE, kE, kE, kE, kE});
    // The picked number stays where it was when the list takes out an item before it (#695).
    sim::BuildScreenView plain = view_with({5, 7, 9, kSpy, kE, kE, kE});
    plain.whole_moves = false;
    ui::BuildQueueEditor list(plain);
    CHECK(list.click_slot(1) == ui::BuildNotice::none);
    CHECK(list.click_building(5) == ui::BuildNotice::none);
    CHECK(list.picked() == 1);
}

TEST_CASE("build queue editor: the picked item stays picked when the list takes out one before it (#695)",
          "[ui][build]") {
    ui::BuildQueueEditor e(view_with({5, 7, 9, kSpy, kE, kE, kE}));
    CHECK(e.click_slot(1) == ui::BuildNotice::none);  // 7
    CHECK(e.click_building(5) == ui::BuildNotice::none);
    CHECK(e.picked() == 0);
    CHECK(e.click_slot(1) == ui::BuildNotice::none);  // 7 goes to the place of 9, nothing is taken out
    CHECK(e.queue() == Queue{9, 7, kSpy, kE, kE, kE, kE});

    ui::BuildQueueEditor pair(view_with({5, kRep, 7, 9, kE, kE, kE}));
    CHECK(pair.click_slot(3) == ui::BuildNotice::none);  // 9
    CHECK(pair.click_building(5) == ui::BuildNotice::none);
    CHECK(pair.picked() == 1);
    CHECK(pair.click_slot(0) == ui::BuildNotice::none);
    CHECK(pair.queue() == Queue{9, 7, kE, kE, kE, kE, kE});
}

// Classic (#2128): the order tells every click that took or freed a ship record, as the original does it at once.
TEST_CASE("build queue editor: in Classic the order tells when each new ship was made and taken out (#2128)",
          "[ui][build]") {
    using Kind = sim::ShipClick::Kind;
    constexpr std::int16_t kArk = sim::kQueueColonyShip;
    sim::BuildScreenView v = view_with({-120, 7, kE, kE, kE, kE, kE});
    v.ships = {{-50, false}, {kArk, false}};
    v.free_ship_records = 3;
    v.ships_at_click = true;
    v.whole_moves = false;
    const auto made = [](std::int16_t item, int place) {
        return sim::ShipClick{.item = item, .place = static_cast<std::uint8_t>(place)};
    };
    const auto out = [](int number) {
        return sim::ShipClick{.kind = Kind::out, .number = static_cast<std::uint16_t>(number)};
    };
    const auto twice = [](ui::BuildQueueEditor& e, int slot) {
        (void)e.click_slot(slot);
        (void)e.click_slot(slot);
    };
    using Clicks = std::vector<sim::ShipClick>;
    ui::BuildQueueEditor e(v);
    CHECK_FALSE(e.cancel_command().has_value());
    REQUIRE(e.click_ship(-50) == ui::BuildNotice::none);
    REQUIRE(e.click_ship(kArk) == ui::BuildNotice::none);
    CHECK(e.command().clicks == Clicks{made(-50, 2), made(kArk, 3)});
    SECTION("moved to the front") {
        (void)e.click_slot(3);
        (void)e.click_slot(0);
        CHECK(e.command().items == Queue{kArk, -120, 7, -50, kE, kE, kE});
        CHECK(e.command().clicks == Clicks{made(-50, 3), made(kArk, 0)});
        CHECK(e.made_before(0) == std::vector<std::int16_t>{-50});
        CHECK(e.made_before(1) == std::nullopt);
        CHECK(e.made_before(3) == std::vector<std::int16_t>{});
    }
    SECTION("the first out, a third") {
        twice(e, 2);
        REQUIRE(e.click_ship(-50) == ui::BuildNotice::none);
        CHECK(e.command().items == Queue{-120, 7, kArk, -50, kE, kE, kE});
        CHECK(e.command().clicks == Clicks{made(-50, 7), made(kArk, 2), out(0), made(-50, 3)});
        CHECK(e.made_before(3) == std::vector<std::int16_t>{-50, kArk});
        const auto cancel = e.cancel_command();
        REQUIRE(cancel.has_value());
        CHECK(cancel->items == v.queue);
        CHECK(cancel->clicks == Clicks{made(-50, 7), made(kArk, 7), out(0), made(-50, 7), out(1), out(2)});
    }
    SECTION("a ship of the list keeps its record until OK") {
        REQUIRE(e.click_ship(kArk) == ui::BuildNotice::none);
        CHECK(e.click_ship(kArk) == ui::BuildNotice::no_free_ship);
        twice(e, 0);
        CHECK(e.click_ship(kArk) == ui::BuildNotice::no_free_ship);
        twice(e, 1);  // one of this visit gives it back at once
        CHECK(e.click_ship(kArk) == ui::BuildNotice::none);
    }
    SECTION("a refit taken out gives its record back at the click") {
        REQUIRE(e.click_ship(kArk) == ui::BuildNotice::none);
        REQUIRE(e.add_refit({.ship = 6, .design_slot = 2}) == ui::BuildNotice::none);
        CHECK(e.click_ship(kArk) == ui::BuildNotice::no_free_ship);
        twice(e, 5);
        CHECK(e.command().clicks.back() == sim::ShipClick{.kind = Kind::refit_out, .number = 6});
        CHECK(e.click_ship(kArk) == ui::BuildNotice::none);
    }
    SECTION("the ship lost behind a moved pair is not given back") {
        twice(e, 3);
        twice(e, 2);
        e.start_repeat();
        REQUIRE(e.click_ship(-50) == ui::BuildNotice::none);
        REQUIRE(e.click_ship(kArk) == ui::BuildNotice::none);
        REQUIRE(e.queue() == Queue{-120, 7, -50, kRep, kArk, kE, kE});
        (void)e.click_slot(2);
        (void)e.click_slot(0);
        REQUIRE(e.queue() == Queue{-50, kRep, -120, 7, kE, kE, kE});
        CHECK(e.command().clicks == Clicks{made(-50, 7), made(kArk, 7), out(1), out(0), made(-50, 0), made(kArk, 7)});
        // The ship is lost, its record not free: one of three is left.
        REQUIRE(e.click_ship(kArk) == ui::BuildNotice::none);
        CHECK(e.click_ship(kArk) == ui::BuildNotice::no_free_ship);
    }
    SECTION("a refit lost there says so, and its record is not free") {
        twice(e, 3);
        twice(e, 2);
        e.start_repeat();
        REQUIRE(e.click_ship(kArk) == ui::BuildNotice::none);
        REQUIRE(e.add_refit({.ship = 6, .design_slot = 2}) == ui::BuildNotice::none);
        REQUIRE(e.queue() == Queue{-120, 7, kArk, kRep, -106, kE, kE});
        (void)e.click_slot(2);
        (void)e.click_slot(0);
        REQUIRE(e.queue() == Queue{kArk, kRep, -120, 7, kE, kE, kE});
        CHECK(e.command().clicks.back() == sim::ShipClick{.kind = Kind::refit_lost, .number = 6});
        CHECK(e.command().refits.size() == 1);
        REQUIRE(e.click_ship(kArk) == ui::BuildNotice::none);
        REQUIRE(e.click_ship(kArk) == ui::BuildNotice::none);
        CHECK(e.click_ship(kArk) == ui::BuildNotice::no_free_ship);  // three free records, three ships
    }
    SECTION("out by the marker of its repeat") {
        e.start_repeat();
        REQUIRE(e.click_ship(kArk) == ui::BuildNotice::none);
        twice(e, 5);
        CHECK(e.command().clicks == Clicks{made(-50, 2), made(kArk, 3), made(kArk, 7), out(2)});
    }
    SECTION("BUY tells the game everything, the visit goes on from there") {
        CHECK(e.buy_command().clicks.size() == 2);
        sim::BuildScreenView now = v;
        now.queue = {-120, 7, -121, -122, kE, kE, kE};
        now.free_ship_records = 1;
        e.after_buy(now);
        CHECK(e.command().clicks.empty());
        twice(e, 2);
        REQUIRE(e.click_ship(kArk) == ui::BuildNotice::none);
        CHECK(e.click_ship(kArk) == ui::BuildNotice::no_free_ship);  // the bought list's ship has its record until OK
    }
    SECTION("another design in the slot since: the click keeps the old one, also of a ship that is out") {
        twice(e, 2);
        sim::DesignRecordBytes old{};
        old[0] = 'Q';
        const auto code = e.keep_design(0, old);
        REQUIRE(code.has_value());
        CHECK(e.holds(*code));
        CHECK_FALSE(e.in_queue(*code));
        const sim::SetBuildQueue order = e.command();
        CHECK(order.kept.empty());
        CHECK(order.clicks[0].item == -50);
        CHECK(order.clicks[0].design == old);
        CHECK_FALSE(order.clicks[1].design.has_value());
    }
    SECTION("hundreds of clicks fit into the longest text of an order") {
        for (int i = 0; i < 1500; ++i) {
            REQUIRE(e.click_ship(kArk) == ui::BuildNotice::none);
            twice(e, 4);
        }
        const sim::Command order{.player = 0, .order = e.command()};
        const std::string text = sim::to_text(order);
        CHECK(text.size() <= sim::kMostOrderText);
        const auto back = sim::parse_command(text);
        REQUIRE(back.has_value());
        CHECK(*back == order);
        const auto& clicks = std::get<sim::SetBuildQueue>(order.order).clicks;
        CHECK(clicks[0] == made(-50, 2));
        CHECK(clicks[1] == made(kArk, 3));
        CHECK(clicks[2] == made(kArk, 7));
        CHECK(clicks[3] == out(2));
        CHECK(clicks.back().kind == Kind::out);
    }
    SECTION("another design in the slot after many clicks: the order still fits") {
        v.free_ship_records = 200;
        ui::BuildQueueEditor many(v);
        REQUIRE(many.click_ship(kArk) == ui::BuildNotice::none);
        for (int i = 0; i < 100; ++i) {
            REQUIRE(many.click_ship(-50) == ui::BuildNotice::none);
            twice(many, 3);
        }
        REQUIRE(many.click_ship(-50) == ui::BuildNotice::none);
        sim::DesignRecordBytes old{};
        old[0] = 'Q';
        REQUIRE(many.keep_design(0, old).has_value());
        const sim::Command order{.player = 0, .order = many.command()};
        const std::string text = sim::to_text(order);
        CHECK(text.size() <= sim::kMostOrderText);
        const auto back = sim::parse_command(text);
        REQUIRE(back.has_value());
        CHECK(*back == order);
        const auto& sent = std::get<sim::SetBuildQueue>(order.order);
        CHECK(sent.clicks.front() == made(kArk, 2));
        CHECK(sent.clicks.back().place == 3);
        CHECK(sent.clicks.back().design == old);
    }
    SECTION("hundreds of clicks where no ship is taken out right after its own click") {
        v.free_ship_records = 200;
        ui::BuildQueueEditor many(v);
        REQUIRE(many.click_ship(-50) == ui::BuildNotice::none);
        for (int i = 0; i < 1000; ++i) {
            REQUIRE(many.click_ship(i % 2 == 0 ? kArk : std::int16_t{-50}) == ui::BuildNotice::none);
            twice(many, 2);  // the one before it
        }
        const sim::Command order{.player = 0, .order = many.command()};
        const std::string text = sim::to_text(order);
        CHECK(text.size() <= sim::kMostOrderText);
        const auto back = sim::parse_command(text);
        REQUIRE(back.has_value());
        CHECK(*back == order);
        // Every `out` still names a ship that was made before it, once, and the list holds the last one.
        std::vector<int> out_of;
        int count = 0;
        for (const sim::ShipClick& c : std::get<sim::SetBuildQueue>(order.order).clicks) {
            if (c.kind == Kind::made) {
                ++count;
                CHECK((c.place == 2) == (c.place != sim::kQueueSlots));
            } else {
                CHECK(c.number < count);
                CHECK(std::ranges::find(out_of, static_cast<int>(c.number)) == out_of.end());
                out_of.push_back(c.number);
            }
        }
        CHECK(static_cast<int>(out_of.size()) == count - 1);
    }
    SECTION("the Remake tells nothing: its ships get their numbers at OK, by the list") {
        v.ships_at_click = false;
        ui::BuildQueueEditor remake(v);
        REQUIRE(remake.click_ship(-50) == ui::BuildNotice::none);
        CHECK(remake.command().clicks.empty());
        CHECK(remake.made_before(2) == std::nullopt);
        twice(remake, 2);
        CHECK_FALSE(remake.cancel_command().has_value());
        for (int i = 0; i < 3; ++i) {
            REQUIRE(remake.click_ship(kArk) == ui::BuildNotice::none);
        }
        CHECK(remake.click_ship(kArk) == ui::BuildNotice::no_free_ship);
        twice(remake, 0);
        CHECK(remake.click_ship(kArk) == ui::BuildNotice::none);  // the listed ship's record is taken over
    }
}
