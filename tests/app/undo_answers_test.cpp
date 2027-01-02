// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What U has to leave behind on the map (#2245): an answer given after the last turn and taken back is asked for again
// (#2255), an order given by a comfort key is a step of its own (#2257), the colonists left in hand are found again
// (#2259), and many looks at the same screens are repeated once (#2268). Made-up data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/app/src/settings_effects.hpp"
#include "../../src/app/src/turn_windows.hpp"
#include "../save/wide_game.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/running_rules.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "two_tables.hpp"

using namespace openmoo2;
using namespace two_tables;

namespace {

constexpr int kPeople = 0x0A, kPeopleList = 0x0C, kFate = 0x12F, kBreakthroughByte = 0x30, kTargetField = 0x321;
constexpr std::uint32_t kEmployed = 0x200, kConqueredBit = 0x400, kWorker = 1U << 7;
constexpr int kNobodyAsked = 4;

// Changes the game of a session outside every order.
template <class Change>
void rework(app::Session& s, Change change) {
    auto next = std::make_shared<save::SaveFile>(*s.save);
    sim::TurnState state = state_of(*next);
    change(state);
    REQUIRE_FALSE(save::apply_turn_state(*next, state, "answers").has_value());
    s.save = std::move(next);
}

// The places of the player's colonies in the table.
std::vector<std::uint16_t> own_colonies(const app::Session& s) {
    std::vector<std::uint16_t> out;
    for (std::size_t c = 0; c < s.save->colonies.size(); ++c) {
        if (s.save->colonies[c].owner == s.viewer) {
            out.push_back(static_cast<std::uint16_t>(c));
        }
    }
    return out;
}

// A field to research, and one of its applications.
sim::ChooseResearch some_field(const app::Session& s) {
    auto research = save::to_research_state(*s.save, "answers");
    REQUIRE(research.has_value());
    const auto choices = sim::Research(*research, app::play_rules(s)->research).human_choices(s.viewer);
    REQUIRE(choices.has_value());
    REQUIRE_FALSE(choices->empty());
    const auto& pick = choices->front();
    return {.field = static_cast<std::uint8_t>(pick.field), .app = static_cast<std::uint16_t>(pick.apps.front())};
}

// A game some turns on, of one person or several, where the reports of the first one are not through: `conquered`
// colonies ask for the fate of their people. Nothing else waits.
struct Asked {
    std::unique_ptr<app::Session> s;
    std::vector<std::uint16_t> colonies{};
    std::unique_ptr<ui::Screen> screen{};

    Asked(const std::string& name, std::size_t conquered, std::size_t humans = 1)
        : s(program(test::make_galaxy_data(name), game_of(humans))) {
        s->viewer = 0;
        const sim::ChooseResearch field = some_field(*s);
        rework(*s, [&](sim::TurnState& state) {
            state.stardate = 35060;
            state.reports_done = 0;
            state.players.w8(0, kTargetField, field.field);
            state.players.w8(0, kBreakthroughByte, 0);
            for (int c = 0; c < state.num_colonies; ++c) {
                state.colonies.w16(c, 0x115, sim::kQueueTradeGoods);
                if (state.colonies.u8(c, 6) != 0 || colonies.size() == conquered) {
                    continue;
                }
                REQUIRE(state.colonies.u8(c, kPeople) > 0);
                state.colonies.w8(c, 0, 0);
                state.colonies.w8(c, kFate, kNobodyAsked);
                state.colonies.w32(c, kPeopleList, state.colonies.u32(c, kPeopleList) | kConqueredBit);
                colonies.push_back(static_cast<std::uint16_t>(c));
            }
        });
        REQUIRE(colonies.size() == conquered);
        s->undo.observe(*s);
        REQUIRE(app::turn_windows_wait(*s));
    }
    ui::GalaxyMapScreen& map() {
        auto built = app::build_galaxy_map(*s, "answers");
        INFO((built ? std::string{} : built.error()));
        REQUIRE(built.has_value());
        screen = std::move(*built);
        return dynamic_cast<ui::GalaxyMapScreen&>(*screen);
    }
    template <class Order>
    void order(Order what) {
        const auto r = app::issue_command(*s, {.player = 0, .order = std::move(what)});
        INFO(r.message);
        REQUIRE(r.ok());
        s->undo.observe(*s);
    }
    void answer(std::size_t n, bool annihilate) {
        order(sim::TreatConquered{.colony = colonies.at(n), .annihilate = annihilate});
    }
    // After the last window everything is read.
    void windows_through() {
        app::finish_turn_windows(*s);
        REQUIRE_FALSE(app::turn_windows_wait(*s));
        REQUIRE_FALSE(app::rules_fixed_now(*s, true).has_value());
    }
    [[nodiscard]] int fate(std::size_t n) const { return s->save->colonies[colonies.at(n)].raw[kFate]; }
    // TURN on the map: whether it asks instead of ending the turn.
    bool turn_asks() {
        const auto date = s->save->header.stardate_x10;
        ui::GalaxyMapScreen& shown = map();
        REQUIRE_FALSE(shown.has_start_prompt());
        const bool stays = shown.press_turn().kind == ui::Transition::Kind::stay && shown.has_start_prompt();
        return stays && s->save->header.stardate_x10 == date;
    }
};

bool says(const std::optional<ui::Bilingual>& fixed, std::string_view words) {
    return fixed && fixed->en.find(words) != std::string_view::npos;
}

// The records of a colony and of its empire.
std::pair<std::vector<std::uint8_t>, std::vector<std::uint8_t>> sums(const save::SaveFile& game, std::uint16_t colony) {
    const auto& c = game.colonies.at(colony).raw;
    const auto& p = game.players.at(0).raw;
    return {{c.begin(), c.end()}, {p.begin(), p.end()}};
}

}  // namespace

TEST_CASE("undo: TURN asks again about conquered people after the answer was taken back (#2255)", "[app][undo]") {
    Asked g("openmoo2-undo-conquered", 1);
    g.answer(0, false);
    REQUIRE(g.fate(0) == 3);
    g.windows_through();
    REQUIRE(g.s->undo.take_back(*g.s) == app::UndoWhat::conquered);
    REQUIRE(g.fate(0) == kNobodyAsked);
    SECTION("the page of the rules says what it waits for") {
        const auto fixed = app::rules_fixed_now(*g.s, true);
        CHECK(says(fixed, "conquered people again"));
        REQUIRE(fixed.has_value());
        CHECK(fixed->de.find("Besiegten") != std::string_view::npos);
    }
    SECTION("TURN asks") {
        CHECK(g.turn_asks());
    }
    SECTION("also when the comfort is switched off meanwhile") {
        g.s->comforts.undo_orders = false;
        g.s->undo.observe(*g.s);
        CHECK(g.turn_asks());
    }
    SECTION("the other answer holds, and the turn runs") {
        g.answer(0, true);
        CHECK_FALSE(app::answer_taken_back(*g.s));
        const std::string error = app::end_turn(*g.s);
        INFO(error);
        REQUIRE(error.empty());
        CHECK(g.fate(0) != 3);
        CHECK_FALSE(g.s->undo.conquered_back());
    }
}

// Nobody hands over with an answer taken back: the own TURN asks first (#2941).
TEST_CASE("undo: with two people at one computer TURN asks the one who took the answer back", "[app][undo][hotseat]") {
    Asked g("openmoo2-undo-two-people", 1, 2);
    REQUIRE(app::hotseat_game(*g.s));
    g.answer(0, false);
    g.windows_through();
    REQUIRE(g.s->undo.take_back(*g.s) == app::UndoWhat::conquered);
    CHECK(g.turn_asks());
    CHECK(g.s->viewer == 0);
    g.answer(0, false);
    g.windows_through();
    ui::GalaxyMapScreen& shown = g.map();
    REQUIRE_FALSE(shown.has_start_prompt());
    (void)shown.press_turn();
    CHECK_FALSE(shown.has_start_prompt());  // nothing is asked any more: the part of this person is over
    CHECK_FALSE(g.s->undo.conquered_back());
}

TEST_CASE("undo: an answer given again without TURN closes the reports of the turn (#2255)", "[app][undo]") {
    SECTION("conquered people of two colonies") {
        Asked g("openmoo2-undo-conquered-two", 2);
        g.answer(0, false);
        g.answer(1, false);
        g.windows_through();
        REQUIRE(g.s->undo.take_back(*g.s) == app::UndoWhat::conquered);
        REQUIRE(g.s->undo.take_back(*g.s) == app::UndoWhat::conquered);
        ui::GalaxyMapScreen& map = g.map();
        (void)map.tick();
        CHECK(app::turn_windows_wait(*g.s));
        g.answer(1, true);
        (void)map.tick();
        CHECK(says(app::rules_fixed_now(*g.s, true), "conquered people again"));  // the other colony still asks
        g.answer(0, true);
        (void)map.tick();
        CHECK_FALSE(app::turn_windows_wait(*g.s));
        CHECK_FALSE(app::rules_fixed_now(*g.s, true).has_value());
        const auto lines = g.s->journal.size();
        (void)map.tick();
        CHECK(g.s->journal.size() == lines);  // the mark is made once
        // And taken back once more it is asked once more.
        REQUIRE(g.s->undo.take_back(*g.s) == app::UndoWhat::conquered);
        CHECK(g.turn_asks());
    }
    SECTION("the next field of research") {
        Asked g("openmoo2-undo-field", 0);
        const sim::ChooseResearch field = some_field(*g.s);
        g.order(field);
        g.windows_through();
        rework(*g.s, [&](sim::TurnState& state) {  // the reports of a turn that has finished a field
            state.reports_done = 0;
            state.players.w8(0, kTargetField, 0);
        });
        g.s->undo.end_chain(app::UndoEnd::turn);
        g.s->undo.observe(*g.s);
        g.order(field);
        g.windows_through();
        REQUIRE(g.s->undo.take_back(*g.s) == app::UndoWhat::research);
        CHECK(says(app::rules_fixed_now(*g.s, true), "choose your research again"));
        ui::GalaxyMapScreen& map = g.map();
        g.order(field);  // in the research box
        (void)map.tick();
        CHECK_FALSE(app::turn_windows_wait(*g.s));
        CHECK_FALSE(app::rules_fixed_now(*g.s, true).has_value());
    }
}

TEST_CASE("undo: Classic takes nothing back and asks nothing again before TURN (#2255)", "[app][undo][classic]") {
    Asked g("openmoo2-undo-conquered-classic", 1);
    g.s->game_mode = save::SidecarMode::classic;
    g.s->program_mode = save::SidecarMode::classic;
    app::apply_settings(*g.s, effective_comfort_settings({}, true));
    REQUIRE_FALSE(g.s->comforts.undo_orders);
    g.answer(0, false);
    CHECK_FALSE(g.s->undo.take_back(*g.s).has_value());
    CHECK(g.fate(0) == 3);
    CHECK_FALSE(app::answer_taken_back(*g.s));
}

TEST_CASE("undo: an order given by a comfort key is a step of its own (#2257)", "[app][undo][comforts]") {
    auto s = program(test::make_galaxy_data("openmoo2-undo-key"), game_of(1));
    s->viewer = 0;
    auto next = std::make_shared<save::SaveFile>(*s->save);
    constexpr std::size_t kExplored = 0x33, kColonies = 0x38;
    for (save::Star& star : next->stars) {  // he has been at no star but his own
        star.raw[kExplored] &= static_cast<std::uint8_t>(0xFEU | (star.raw[kColonies] & 1U));
    }
    s->save = std::move(next);
    s->undo.observe(*s);
    const auto ship = std::ranges::find_if(
        s->save->ships, [](const save::Ship& x) { return x.owner == 0 && x.mode == 0 && x.raw[kShipKind] == 0; });
    REQUIRE(ship != s->save->ships.end());
    sim::FleetPanelView view;
    view.ships.resize(1);
    view.ships[0].slot = static_cast<std::uint16_t>(ship - s->save->ships.begin());
    ui::ScreenStack stack;
    stack.push(std::make_unique<ui::FleetPanel>(view, std::make_shared<ui::FleetPanelArt>(), render::Point{100, 100},
                                                ui::FleetPanelHooks{}));
    const ComfortSettings settings;
    const app::Options options;
    app::Comforts comforts(options, *s, stack, settings);
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = 'e';
    REQUIRE(comforts.key(e));
    REQUIRE(s->scouts.size() == 1);
    // The next input comes before the next tick.
    REQUIRE(app::issue_command(*s, {.player = 0, .order = sim::SetTaxRate{.percent = 40}}).ok());
    s->undo.observe(*s);
    CHECK(s->undo.size() == 2);
    CHECK(s->undo.take_back(*s) == app::UndoWhat::tax);
    CHECK(s->scouts.size() == 1);
    CHECK(s->undo.take_back(*s) == app::UndoWhat::exploring);
    CHECK(s->scouts.empty());
}

TEST_CASE("undo: the colonists left in hand are found again after an order before was taken back (#2259)",
          "[app][undo]") {
    auto s = program(test::make_galaxy_data("openmoo2-undo-hand"), game_of(1));
    s->viewer = 0;
    const std::uint16_t colony = own_colonies(*s).front();
    rework(*s, [&](sim::TurnState& state) {  // two farmers and a worker
        const std::uint32_t kind = state.colonies.u32(colony, kPeopleList) & 0x7FU;
        state.colonies.w8(colony, kPeople, 3);
        for (int k = 0; k < 3; ++k) {
            state.colonies.w32(colony, kPeopleList + 4 * k, kind | kEmployed | (k == 2 ? kWorker : 0U));
        }
    });
    app::calculate_colony(*s, colony);
    s->undo.observe(*s);
    const save::SaveFile before = *s->save;
    const auto left = [&](std::uint8_t pop) {
        const auto game = save::with_colonists_put_back(before, *app::play_rules(*s), 0, colony, pop, "answers");
        REQUIRE(game.has_value());
        return sums(*game, colony);
    };
    REQUIRE(left(2) != left(0));
    REQUIRE(
        app::issue_command(*s, {.player = 0, .order = sim::MoveColonists{.colony = colony, .pop = 0, .job = 1}}).ok());
    s->undo.observe(*s);
    REQUIRE(s->undo.size() == 1);
    app::leave_colonists_in_hand(*s, colony, 0);  // the workers
    s->undo.observe(*s);
    REQUIRE(s->undo.take_back(*s) == app::UndoWhat::colonists);
    CHECK(sums(*s->save, colony) == left(2));  // the worker, not the farmers who stand at that place now
}

TEST_CASE("undo: many looks at the same screens are one to repeat (#2268)", "[app][undo]") {
    using Own = app::UndoHistory::Own;
    auto s = program(test::make_galaxy_data("openmoo2-undo-repeats"), game_of(1));
    s->viewer = 0;
    s->undo.observe(*s);
    std::string made;
    for (const std::uint8_t percent : {std::uint8_t{30}, std::uint8_t{40}}) {
        REQUIRE(app::issue_command(*s, {.player = 0, .order = sim::SetTaxRate{.percent = percent}}).ok());
        s->undo.observe(*s);
        for (int n = 0; n < 50; ++n) {
            s->undo.absorb(*s, [&made](app::Session&) { made += 'f'; }, {.own = Own::empty_list, .number = 1});
            s->undo.absorb(*s, [&made](app::Session&) { made += 'a'; }, {.own = Own::mark, .number = 1});
            s->undo.absorb(*s, [&made](app::Session&) { made += 'b'; }, {.own = Own::mark, .number = 2});
        }
    }
    for (int n = 0; n < 2; ++n) {
        made.clear();
        REQUIRE(s->undo.take_back(*s) == app::UndoWhat::tax);
        CHECK(made == "fab");
    }
}

TEST_CASE("undo: a second look at a colony does not leave the reports of the turn open after U (#2268)",
          "[app][undo]") {
    Asked g("openmoo2-undo-second-look", 0);
    app::Session& s = *g.s;
    const std::uint16_t colony = own_colonies(s).front();
    const auto list = [colony](std::int16_t item) {
        sim::SetBuildQueue out{.colony = colony};
        out.items.fill(sim::kQueueEmpty);
        out.items[0] = item;
        return out;
    };
    rework(s, [&](sim::TurnState& state) { state.colonies.w16(colony, 0x115, sim::kQueueEmpty); });
    s.undo.end_chain(app::UndoEnd::turn);
    s.undo.observe(s);
    // As the colony's screen does when it closes: an empty list gets trade goods.
    const auto leave_colony = [&] {
        const auto fill = [colony, list](app::Session& on) {
            const auto& raw = on.save->colonies[colony].raw;
            if (static_cast<std::int16_t>(raw[0x115] | (raw[0x116] << 8)) == sim::kQueueEmpty) {
                (void)app::issue_command(on, {.player = 0, .order = list(sim::kQueueTradeGoods)});
            }
        };
        s.undo.observe(s);
        fill(s);
        s.undo.absorb(s, fill, {.own = app::UndoHistory::Own::empty_list, .number = colony});
    };
    g.order(list(sim::kQueueHousing));
    leave_colony();
    g.windows_through();
    leave_colony();  // a second look, later in the turn
    REQUIRE(s.undo.take_back(s) == app::UndoWhat::build_list);
    CHECK_FALSE(app::turn_windows_wait(s));
    CHECK_FALSE(app::rules_fixed_now(s, true).has_value());
}

TEST_CASE("undo: a conquered colony whose screen cannot be shown keeps no other from asking (#2255)", "[app][undo]") {
    constexpr int kPlanetType = 0xE2;
    Asked g("openmoo2-undo-broken-colony", 2);
    g.answer(0, false);
    g.answer(1, false);
    g.windows_through();
    REQUIRE(g.s->undo.take_back(*g.s) == app::UndoWhat::conquered);
    REQUIRE(g.s->undo.take_back(*g.s) == app::UndoWhat::conquered);
    const auto damage = [&](std::uint16_t colony) {
        rework(*g.s, [&](sim::TurnState& state) { state.colonies.w8(colony, kPlanetType, 200); });
    };
    damage(std::max(g.colonies[0], g.colonies[1]));  // the one that is asked first
    CHECK_FALSE(app::conquered_window(*g.s).has_value());
    CHECK(g.s->windows_held);  // the other one was tried: these data lack its pictures
    CHECK(app::answer_taken_back(*g.s));
    // Nobody is left who could be asked: TURN does not wait for ever.
    g.s->windows_held = false;
    damage(std::min(g.colonies[0], g.colonies[1]));
    CHECK_FALSE(app::conquered_window(*g.s).has_value());
    CHECK_FALSE(g.s->windows_held);
    CHECK_FALSE(app::answer_taken_back(*g.s));
}

// Only a measurement, which it prints: a game of 13 empires, with everything a look at a colony leaves.
TEST_CASE("undo: measurement of a hundred orders with many looks between them (#2268)", "[app][undo]") {
    auto s = program(test::make_galaxy_data("openmoo2-undo-looks"), test::many_empires(game_of(2)));
    s->viewer = 0;
    const auto colonies = own_colonies(*s);
    REQUIRE_FALSE(colonies.empty());
    using Clock = std::chrono::steady_clock;
    const auto ms = [](Clock::duration d) { return std::chrono::duration_cast<std::chrono::milliseconds>(d).count(); };
    constexpr int kOrders = 100, kLooks = 200;
    for (const bool calculated : {false, true}) {  // the build screen does, with the switches of the old ways
        s->undo.end_chain(app::UndoEnd::turn);
        s->undo.observe(*s);
        const auto start = Clock::now();
        int looks = 0;
        for (int n = 0; n < kOrders; ++n) {
            const auto percent = static_cast<std::uint8_t>(10 * (1 + n % 2));
            REQUIRE(app::issue_command(*s, {.player = 0, .order = sim::SetTaxRate{.percent = percent}}).ok());
            s->undo.observe(*s);
            for (; looks < (n + 1) * kLooks / kOrders; ++looks) {
                const std::uint16_t colony = colonies[static_cast<std::size_t>(looks) % colonies.size()];
                app::note_colony_opened(*s, colony);
                app::clear_colony_notice(*s, colony);
                if (calculated) {
                    app::calculate_colony(*s, colony);
                }
            }
        }
        const auto given = Clock::now();
        REQUIRE(s->undo.size() == kOrders);
        Clock::duration slowest{};
        for (int n = 0; n < kOrders; ++n) {
            const auto pressed = Clock::now();
            REQUIRE(s->undo.take_back(*s) == app::UndoWhat::tax);
            slowest = std::max(slowest, Clock::now() - pressed);
        }
        WARN((calculated ? "with calculations: " : "marks only: ")
             << "orders and looks " << ms(given - start) << " ms, 100 times U " << ms(Clock::now() - given)
             << " ms, the slowest " << ms(slowest) << " ms");
    }
}
