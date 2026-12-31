// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The build screen's input handling and numbers on synthetic art (no game data); the pixel comparison with captures is
// the data-gated build_screen_data_test.cpp.
#include "openmoo2/ui/build_screen.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "../sim/economy_support.hpp"
#include "click_parts.hpp"
#include "held_walk.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/sim/build_time.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/refit_popup.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/wide_build.hpp"

using namespace openmoo2;

namespace {

// A one-colour picture.
std::shared_ptr<const render::Sprite> block(std::int32_t w, std::int32_t h) {
    render::Sprite s;
    s.size = {w, h};
    s.coding = render::Sprite::Coding::raw;
    s.bytes.assign(static_cast<std::size_t>(w * h), 7);
    return std::make_shared<const render::Sprite>(std::move(s));
}

// Made-up art and a made-up colony's lists.
std::shared_ptr<const ui::BuildScreenArt> synthetic_art() {
    auto art = std::make_shared<ui::BuildScreenArt>();
    art->cancel = block(62, 19);
    art->ok = block(64, 19);
    art->auto_build = block(134, 22);
    art->repeat = block(113, 21);
    art->texts.tech = std::make_shared<const std::vector<std::string>>(std::vector<std::string>(400, "bld"));
    return art;
}

// A made-up colony's build screen.
sim::BuildScreenView view() {
    sim::BuildScreenView v;
    v.colony = 4;
    v.queue = {sim::kQueueTradeGoods, sim::kQueueEmpty, sim::kQueueEmpty, sim::kQueueEmpty,
               sim::kQueueEmpty,      sim::kQueueEmpty, sim::kQueueEmpty};
    v.building_ids = {5, 9};
    v.ships = {{sim::kQueueFreighters, false}, {sim::kQueueGap, false}, {sim::kQueueSpy, false}};
    return v;
}

// Input: a press and a typed character.
ui::InputEvent click(std::int32_t x, std::int32_t y, ui::MouseButton b = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {x, y};
    e.button = b;
    return e;
}

// A button: it acts when the mouse button is let go on it.
ui::Transition press(ui::Screen& screen, std::int32_t x, std::int32_t y) {
    CHECK(screen.handle(click(x, y)).kind == ui::Transition::Kind::stay);
    ui::InputEvent up = click(x, y);
    up.type = ui::InputEvent::Type::mouse_up;
    return screen.handle(up);
}

}  // namespace

TEST_CASE("build screen: the build time is cost / industry + 1, once when the industry covers the cost",
          "[ui][build]") {
    CHECK(ui::build_time_turns(100, 6) == 17);  // a spy at industry 6 (verified in the running original)
    CHECK(ui::build_time_turns(0, 6) == 1);
    CHECK(ui::build_time_turns(6, 6) == 1);
    CHECK(ui::build_time_turns(7, 6) == 2);
    CHECK(ui::build_time_turns(50, 0) == 10000);
    CHECK(ui::build_time_turns(50, -3) == 10000);
}

TEST_CASE("build screen: the build time is the turns until the item is done with fix.ui.build_time (#1706)",
          "[ui][build]") {
    sim::BuildScreenView v;
    v.industry = 50;
    CHECK(ui::shown_build_time(v, 100) == 3);  // the original
    v.industry_upkeep = 10;
    CHECK(ui::shown_build_time(v, 149) == 3);  // it does not know the upkeep: with 40 a turn it takes 4
    v.real_build_time = true;
    CHECK(ui::shown_build_time(v, 149) == 4);
    CHECK(ui::shown_build_time(v, 100) == 3);
    v.industry_upkeep = 0;
    CHECK(ui::shown_build_time(v, 100) == 2);
    CHECK(ui::shown_build_time(v, 101) == 3);
    CHECK(ui::shown_build_time(v, 50) == 1);
    CHECK(ui::shown_build_time(v, 0) == 1);
    v.industry_upkeep = 50;
    CHECK(ui::shown_build_time(v, 1) == 10000);
    // At a blackout nothing is built, also not what is bought (#2204).
    v.industry_upkeep = 0;
    v.bought = 100;
    CHECK(ui::shown_turns_left(v, 100) == 1);
    v.blackout = true;
    CHECK(ui::shown_turns_left(v, 100) == 10000);
    v.blackout = false;
    v.bought = 0;
    // The same number as "turns left" while nothing is stored.
    v.industry_upkeep = 7;
    for (std::int32_t cost = 1; cost < 500; ++cost) {
        CHECK(ui::shown_build_time(v, cost) == ui::shown_turns_left(v, cost));
    }
}

// Every item in every generated colony, with its own industry and with others: the turn in which the production step
// really finishes it is the number the screens say.
TEST_CASE("build screen: the time told is the turn in which the item is finished (#1706)", "[ui][build][economy]") {
    constexpr int kPeopleStay = 0x12F, kPops = 0x0A, kGrowth = 0xC8, kIndustry = 0xE9, kUpkeep = 0xF0, kQueue = 0x115,
                  kBuilt = 0x123, kProgress = 0x125, kAutobuild = 0x129, kCarry = 0x12C;
    constexpr int kMostTurns = 400;  // longer ones only cost time
    const sim::EconomyRules rules = sim::test::classic_economy_rules();
    std::vector<std::int16_t> items{-7, -11, -12, -15, -17};  // spy, transport, colony ship, freighters, outpost ship
    for (std::int16_t building = 1; building <= 0x30; ++building) {
        items.push_back(building);
    }
    int looked_at = 0;
    int original_wrong = 0;
    std::set<std::int32_t> times;
    for (const auto& c : sim::economy_cases::all()) {
        const sim::EconomyState start = [&] {
            sim::EconomyState s = sim::test::make_state(c);
            sim::Economy(s, rules).all_colony_calculations();
            return s;
        }();
        const std::vector<int> colonies = [&] {
            sim::EconomyState s = start;
            return sim::Economy(s, rules).live_colonies();
        }();
        sim::EconomyState s = start;
        for (const int col : colonies) {
            if (s.colonies.u8(col, kPops) == 0 || sim::Economy(s, rules).production_blackout(col)) {
                continue;
            }
            const int own = s.colonies.i16(col, kIndustry);
            const int own_upkeep = s.colonies.u8(col, kUpkeep);
            for (const auto& [industry, upkeep] : {std::pair{own, own_upkeep}, std::pair{20, 0}, std::pair{50, 4}}) {
                for (const std::int16_t item : items) {
                    for (const int stored : {0, 30}) {
                        // Back to the start: a finished building changes the colony.
                        s = start;
                        s.colonies.w16(col, kIndustry, industry);
                        s.colonies.w8(col, kUpkeep, upkeep);
                        for (int slot = 0; slot < 7; ++slot) {
                            s.colonies.w16(col, kQueue + 2 * slot, 0xFFFF);
                        }
                        s.colonies.w16(col, kQueue, static_cast<std::uint16_t>(item));
                        s.colonies.w8(col, kAutobuild, 0);
                        s.colonies.w16(col, kProgress, stored);
                        s.colonies.w16(col, kCarry, 0);
                        s.colonies.w8(col, kPeopleStay, 4);  // nobody is taken away, born or dies: the output stays
                        for (int kind = 0; kind < 10; ++kind) {
                            s.colonies.w16(col, kGrowth + 2 * kind, 0);
                        }
                        sim::Economy economy(s, rules);
                        const int cost = economy.item_cost(col, item);
                        sim::BuildScreenView v;
                        v.industry = static_cast<std::int16_t>(industry);
                        v.industry_upkeep = static_cast<std::int16_t>(upkeep);
                        v.progress = static_cast<std::int16_t>(stored);
                        v.real_build_time = true;
                        const std::int32_t told =
                            stored == 0 ? ui::shown_build_time(v, cost) : ui::shown_turns_left(v, cost);
                        if (told > kMostTurns) {
                            CHECK((told < sim::kNoTurns || industry <= upkeep));
                            continue;
                        }
                        std::int32_t turns = 0;
                        do {
                            economy.apply_colony_changes(col);
                            ++turns;
                        } while (s.colonies.u16(col, kBuilt) == 0xFFFF && turns <= kMostTurns);
                        INFO(c.name << ", colony " << col << ", item " << item << ", cost " << cost << ", industry "
                                    << industry << ", upkeep " << upkeep << ", stored " << stored);
                        REQUIRE(turns == told);
                        ++looked_at;
                        times.insert(turns);
                        v.real_build_time = false;
                        original_wrong += stored == 0 && ui::shown_build_time(v, cost) != turns ? 1 : 0;
                    }
                }
            }
        }
    }
    CHECK(looked_at > 1000);
    CHECK(times.size() > 20);
    CHECK(original_wrong > 0);
}

TEST_CASE("build screen: names and descriptions of queue codes", "[ui][build]") {
    CHECK(ui::build_item_name_string(-2) == 0x21D);
    CHECK(ui::build_item_name_string(-7) == 0x1EC);
    CHECK(ui::build_item_name_string(5) == 0);
    CHECK(ui::build_item_help_record(1) == 5);
    CHECK(ui::build_item_help_record(40) == 168);
    CHECK(ui::build_item_help_record(-7) == 166);
    CHECK(ui::build_item_help_record(-2) == -1);
}

TEST_CASE("build screen: OK sends the working copy, CANCEL and a right click send nothing", "[ui][build]") {
    int sent = 0;
    sim::SetBuildQueue last;
    ui::BuildScreen ok(view(), synthetic_art(), [&](const sim::SetBuildQueue& c) -> std::optional<std::size_t> {
        ++sent;
        last = c;
        return std::nullopt;
    });
    openmoo2::test::walk_held(ok);
    // a click on the building list entry 2 (id 5 after trade goods and housing; names are equal, order by id)
    ok.handle(click(20, 20 + 19 * 2));
    CHECK(ok.editor().in_queue(5));
    ok.handle(click(20, 20 + 19 * 3));
    CHECK(ok.editor().in_queue(9));
    // the ship list: freighters in row 0
    ok.handle(click(490, 21));
    CHECK(ok.editor().in_queue(sim::kQueueFreighters));
    // the gap row does nothing, spy is row 2
    ok.handle(click(490, 20 + 19));
    ok.handle(click(490, 20 + 19 * 2));
    CHECK(ok.editor().in_queue(sim::kQueueSpy));
    CHECK(sent == 0);
    const auto t = press(ok, 570, 455);  // OK
    CHECK(t.kind == ui::Transition::Kind::stay);
    CHECK(sent == 1);
    CHECK(last.colony == 4);
    CHECK(last.items[0] == sim::kQueueTradeGoods);
    CHECK(ok.tick().kind == ui::Transition::Kind::pop);

    int cancelled = 0;
    ui::BuildScreen cancel(view(), synthetic_art(), [&](const sim::SetBuildQueue&) -> std::optional<std::size_t> {
        ++cancelled;
        return std::nullopt;
    });
    cancel.handle(click(20, 20 + 19 * 2));
    press(cancel, 500, 455);  // CANCEL
    CHECK(cancel.tick().kind == ui::Transition::Kind::pop);
    ui::BuildScreen right(view(), synthetic_art(), [&](const sim::SetBuildQueue&) -> std::optional<std::size_t> {
        ++cancelled;
        return std::nullopt;
    });
    right.handle(click(100, 100, ui::MouseButton::right));
    CHECK(right.tick().kind == ui::Transition::Kind::pop);
    CHECK(cancelled == 0);
}

namespace {

// A typed character.
ui::InputEvent key(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}

}  // namespace

TEST_CASE("build screen: Escape first leaves a picked slot or a mode, then the screen", "[ui][build]") {
    ui::BuildScreen screen(view(), synthetic_art(), nullptr);
    screen.handle(click(300, 345));  // slot 0 picked
    REQUIRE(screen.editor().picked() == 0);
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    screen.handle(escape);
    CHECK(screen.editor().picked() == -1);
    CHECK(screen.tick().kind == ui::Transition::Kind::stay);
    press(screen, 550, 420);  // REPEAT BUILD: a mode
    REQUIRE(screen.editor().repeat_mode());
    screen.handle(click(100, 100, ui::MouseButton::right));
    CHECK(!screen.editor().repeat_mode());
    screen.handle(key('e'));  // the key of REPEAT BUILD
    CHECK(screen.editor().repeat_mode());
    screen.handle(click(100, 100, ui::MouseButton::right));
    CHECK(!screen.editor().repeat_mode());
    CHECK(screen.tick().kind == ui::Transition::Kind::stay);
    screen.handle(escape);
    CHECK(screen.tick().kind == ui::Transition::Kind::pop);
}

TEST_CASE("build screen: '<' and '>' commit the queue and hand over to the other colony", "[ui][build]") {
    int sent = 0;
    std::vector<std::pair<std::uint16_t, bool>> asked;
    for (const char way : {'<', '>'}) {
        ui::BuildScreen screen(
            view(), synthetic_art(),
            [&](const sim::SetBuildQueue&) -> std::optional<std::size_t> {
                ++sent;
                return std::nullopt;
            },
            nullptr,
            [&](std::uint16_t colony, bool forward) {
                asked.emplace_back(colony, forward);
                return ui::Transition::pop();
            });
        CHECK(screen.handle(key(way)).kind == ui::Transition::Kind::pop);
    }
    CHECK(sent == 2);
    REQUIRE(asked.size() == 2);
    CHECK(asked[0] == std::pair<std::uint16_t, bool>{4, true});
    CHECK(asked[1] == std::pair<std::uint16_t, bool>{4, false});
    // A refused command keeps the screen.
    ui::BuildScreen refused(
        view(), synthetic_art(), [](const sim::SetBuildQueue&) -> std::optional<std::size_t> { return 0x1B0; }, nullptr,
        [](std::uint16_t, bool) { return ui::Transition::pop(); });
    CHECK(refused.handle(key('<')).kind == ui::Transition::Kind::stay);
}

TEST_CASE("build screen: DESIGN then a design slot opens the design screen, nothing else does anything",
          "[ui][build]") {
    sim::BuildScreenView v = view();
    v.design_buttons = true;
    v.ships = {{sim::kQueueFreighters, false}, {-50, false}, {-52, false}};
    auto art = std::const_pointer_cast<ui::BuildScreenArt>(synthetic_art());
    art->refit = block(62, 19);
    art->design = block(62, 19);
    std::vector<int> opened;
    ui::BuildScreen screen(v, art, nullptr, nullptr, nullptr, [&](int slot) {
        opened.push_back(slot);
        return ui::Transition::stay();
    });
    press(screen, 570, 385);  // DESIGN
    CHECK(screen.design_mode());
    screen.handle(click(490, 21));          // freighters: nothing
    screen.handle(click(20, 20 + 19 * 2));  // the building list is ignored
    CHECK(!screen.editor().in_queue(sim::kQueueFreighters));
    CHECK(!screen.editor().in_queue(5));
    CHECK(screen.design_mode());
    ui::InputEvent over = click(490, 20 + 19 * 2);
    over.type = ui::InputEvent::Type::mouse_move;
    screen.handle(over);
    CHECK(screen.state().hover_code == -52);
    screen.handle(click(490, 20 + 19 * 2));  // design slot -52 = slot 2
    REQUIRE(opened.size() == 1);
    CHECK(opened[0] == 2);
    CHECK(screen.state().hover_code == ui::BuildScreenState::kNoHover);  // it comes back as it opens (#2127)
    CHECK(screen.state().after_design);
    CHECK_FALSE(screen.state().redrawn);
    screen.look_back({490, 21});  // and shows what lies under the pointer that has not moved
    CHECK(screen.state().hover_code == sim::kQueueFreighters);
    CHECK(!screen.design_mode());
    // A click on a line of the queue, also an empty one, ends the mode and picks nothing (#2042).
    for (const std::int32_t line : {0, 5}) {
        press(screen, 570, 385);
        REQUIRE(screen.design_mode());
        const auto before = screen.editor().queue();
        screen.handle(click(300, 340 + 20 * line));
        CHECK(!screen.design_mode());
        CHECK(screen.editor().picked() == -1);
        CHECK(screen.editor().queue() == before);
    }
    // Without Tactical Combat the buttons do not exist.
    ui::BuildScreen plain(view(), art, nullptr);
    press(plain, 570, 385);
    CHECK(!plain.design_mode());
}

TEST_CASE("build screen: after the design screen the landscape is mixed with the colony's own colours (#2127, #2225)",
          "[ui][build]") {
    // A gray colour 1 on the ground and a glass road over it that mixes it half with black. Colour 2 is that darker
    // gray in the colony's palette; the screen this one was opened from has a brighter one at another place.
    const auto drawn = [](bool from_list, bool after_design) {
        auto colony = std::make_shared<ui::ColonyScreenArt>();
        colony->base_palette[1] = {40, 40, 40};
        colony->base_palette[2] = {20, 20, 20};
        colony->base_palette[3] = {60, 60, 60};
        render::Sprite ground;
        ground.size = {640, 480};
        ground.coding = render::Sprite::Coding::raw;
        ground.bytes.assign(std::size_t{640} * 480, 1);
        colony->backdrop = std::make_shared<const render::Sprite>(ground);
        ground.bytes.assign(std::size_t{640} * 480, 0xF0);
        ground.translucent = true;
        colony->roads = {std::make_shared<const render::Sprite>(ground)};
        auto art = std::const_pointer_cast<ui::BuildScreenArt>(synthetic_art());
        art->colony = colony;
        art->fonts = std::make_shared<const render::FontSet>();
        if (from_list) {  // its colours 2 and 3 are changed over
            art->opener_palette = formats::PalettePart{.start = 2, .colours = {{60, 60, 60}, {20, 20, 20}}};
        }
        sim::BuildScreenView v = view();
        v.design_buttons = true;
        v.ships = {{-50, false}};
        art->refit = block(62, 19);
        art->design = block(62, 19);
        ui::BuildScreen screen(v, art, nullptr, nullptr, nullptr, [](int) { return ui::Transition::stay(); });
        if (after_design) {
            press(screen, 570, 385);  // DESIGN and the slot
            screen.handle(click(490, 21));
            REQUIRE(screen.state().after_design);
        }
        CHECK_FALSE(screen.state().redrawn);
        ui::Surface surface;
        screen.draw(surface);
        return surface.pixels().at({4, 240});
    };
    const std::uint8_t own = drawn(false, false);
    const std::uint8_t others = drawn(true, false);
    REQUIRE(own != others);
    CHECK(drawn(true, true) == own);
    CHECK(drawn(false, true) == own);
}

TEST_CASE("build screen: a deleted item gives way to what stands under the resting pointer now (#2127)",
          "[ui][build]") {
    sim::BuildScreenView v = view();
    v.queue.fill(sim::kQueueEmpty);
    v.queue[0] = sim::kQueueFreighters;
    v.queue[1] = sim::kQueueHousing;
    ui::BuildScreen screen(v, synthetic_art(), nullptr);
    screen.handle(click(300, 340));
    screen.handle(click(300, 340));  // the second click on the line takes the item out
    REQUIRE(screen.editor().queue()[0] == sim::kQueueHousing);
    CHECK(screen.state().hover_code == sim::kQueueHousing);
    CHECK(screen.state().queue_slot == 0);
    screen.handle(click(300, 340));
    screen.handle(click(300, 340));
    CHECK(screen.state().hover_code == ui::BuildScreenState::kNoHover);
}

TEST_CASE("build screen: when a ship leaves the list the landscape is drawn anew (#2127)", "[ui][build]") {
    // A building, a ship under construction, a ship chosen on this visit.
    for (const std::int16_t code : {std::int16_t{5}, std::int16_t{-105}, std::int16_t{-51}}) {
        CAPTURE(code);
        sim::BuildScreenView v = view();
        v.queue.fill(sim::kQueueEmpty);
        v.queue[0] = code;
        v.queue_ships = {{.code = -105}};
        ui::BuildScreen screen(v, synthetic_art(), nullptr);
        screen.handle(click(300, 340));
        CHECK_FALSE(screen.state().redrawn);
        screen.handle(click(300, 340));
        REQUIRE(screen.editor().queue()[0] == sim::kQueueEmpty);
        CHECK(screen.state().redrawn == (code != 5));
    }
}

TEST_CASE("build screen: a refit deleted with YES gives way to what stands under the resting pointer (#2127)",
          "[ui][build][refit]") {
    sim::BuildScreenView v = view();
    v.queue.fill(sim::kQueueEmpty);
    v.queue[0] = -107;
    v.queue[1] = sim::kQueueHousing;
    v.queue_ships = {{.code = -107, .refit = true}};
    auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
    art->confirm = std::make_shared<ui::ConfirmBoxArt>();
    ui::BuildScreen screen(v, art, nullptr);
    screen.handle(click(300, 340));
    const ui::Transition question = screen.handle(click(300, 340));
    REQUIRE(question.kind == ui::Transition::Kind::push);
    CHECK(screen.state().hover_code == -107);
    question.next->handle(click(250, 310));  // YES
    REQUIRE(screen.editor().queue()[0] == sim::kQueueHousing);
    screen.look_back({300, 340});  // the box is gone, the mouse has not moved on the line
    CHECK(screen.state().hover_code == sim::kQueueHousing);
}

TEST_CASE("build screen: the largest warship is what stood in its slot at the click (#2071)", "[ui][build]") {
    sim::BuildScreenView v = view();
    v.queue.fill(sim::kQueueEmpty);
    v.ships = {{sim::kQueueColonyShip, false}, {sim::kQueueLargestHull, false}};
    v.free_ship_records = 5;
    sim::DesignRecordBytes warship{};
    warship[0] = 'W';
    v.new_ships.push_back({.code = sim::kQueueLargestHull, .design = warship});
    const auto played = [&](bool from_slot, bool colony_first, bool move) {
        v.largest_from_slot = from_slot;
        sim::SetBuildQueue sent;
        ui::BuildScreen screen(v, synthetic_art(), [&](const sim::SetBuildQueue& c) -> std::optional<std::size_t> {
            sent = c;
            return std::nullopt;
        });
        screen.handle(click(490, colony_first ? 21 : 20 + 19));
        screen.handle(click(490, colony_first ? 20 + 19 : 21));
        if (move) {  // the second line in front of the first
            screen.handle(click(300, 360));
            screen.handle(click(300, 340));
        }
        press(screen, 570, 455);  // OK
        return sent;
    };
    for (const bool move : {false, true}) {
        INFO("moved " << move);
        const auto first = static_cast<std::size_t>(move ? 1 : 0);
        // The warship first: it brings its design along, wherever it stands.
        const sim::SetBuildQueue a = played(true, false, move);
        CHECK(a.items[first] == sim::kQueueLargestHull);
        CHECK(a.items[1 - first] == sim::kQueueColonyShip);
        REQUIRE(a.kept.size() == 1);
        CHECK(a.kept[0].item == first);
        CHECK(a.kept[0].design == warship);
        // The colony ship first: the original builds two of them.
        const sim::SetBuildQueue b = played(true, true, move);
        CHECK(b.items[0] == sim::kQueueColonyShip);
        CHECK(b.items[1] == sim::kQueueColonyShip);
        CHECK(b.kept.empty());
        // With fix.design.largest_class_simple, or with battles by hand, the code says it all.
        const sim::SetBuildQueue c = played(false, true, move);
        CHECK(std::ranges::count(c.items, sim::kQueueLargestHull) == 1);
        CHECK(c.kept.empty());
    }
    // Without a yard the largest class is dim and refused, until a support ship stands in the slot (2026-12-29, #2128).
    v.largest_from_slot = true;
    v.ships[1].dim = true;
    ui::BuildScreen no_yard(v, synthetic_art(), nullptr);
    no_yard.handle(click(490, 20 + 19));
    CHECK(no_yard.editor().first_empty() == 0);
    no_yard.handle(click(490, 21));
    CHECK_FALSE(no_yard.view().ships[1].dim);
    no_yard.handle(click(490, 20 + 19));
    CHECK(no_yard.editor().count_of(sim::kQueueColonyShip) == 2);
    v.ships[1].dim = false;
    // REPEAT BUILD with one free line: the colony ship stays although its marker finds no room, so it counts, too.
    v.largest_from_slot = true;
    v.queue = {sim::kQueueSpy, sim::kQueueSpy,   sim::kQueueSpy,  sim::kQueueSpy,
               sim::kQueueSpy, sim::kQueueEmpty, sim::kQueueEmpty};
    sim::SetBuildQueue sent;
    ui::BuildScreen screen(v, synthetic_art(), [&](const sim::SetBuildQueue& c) -> std::optional<std::size_t> {
        sent = c;
        return std::nullopt;
    });
    screen.handle(click(490, 20 + 19));  // the warship
    screen.handle(key('e'));             // REPEAT BUILD
    screen.handle(click(490, 21));       // the colony ship
    REQUIRE(screen.editor().count_of(sim::kQueueColonyShip) == 1);
    press(screen, 570, 455);
    REQUIRE(sent.kept.size() == 1);
    CHECK(sent.kept[0].item == 5);
}

TEST_CASE("build screen: queue slot clicks pick, move and delete; the toggles set the flags", "[ui][build]") {
    ui::BuildScreen screen(view(), synthetic_art(), nullptr);
    screen.handle(click(300, 345));  // slot 0 picked
    CHECK(screen.editor().picked() == 0);
    screen.handle(click(300, 345));  // the same slot again: deleted
    CHECK(screen.editor().queue()[0] == sim::kQueueEmpty);
    press(screen, 550, 350);  // AUTO BUILD
    CHECK(screen.editor().autobuild());
    press(screen, 550, 420);  // REPEAT BUILD
    CHECK(screen.editor().repeat_mode());
}

TEST_CASE("build screen: after two items changed places the one under the pointer is described (#1756)",
          "[ui][build]") {
    sim::BuildScreenView v = view();
    v.queue[1] = 5;  // a building behind the trade goods
    ui::BuildScreen screen(v, synthetic_art(), nullptr);
    screen.handle(click(300, 345));  // the first line is picked
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    move.pos = {300, 365};
    screen.handle(move);
    CHECK(screen.state().hover_code == 5);
    screen.handle(click(300, 365));
    REQUIRE(screen.editor().queue()[1] == sim::kQueueTradeGoods);
    CHECK(screen.state().hover_code == sim::kQueueTradeGoods);
    CHECK(screen.state().queue_slot == 1);
    // A line that is empty now: the first item of the list is described, as with the pointer beside the lines.
    screen.handle(click(300, 365));
    screen.handle(click(300, 365));
    CHECK(screen.editor().queue()[1] == sim::kQueueEmpty);
    CHECK(screen.state().hover_code == ui::BuildScreenState::kNoHover);
}

TEST_CASE("build screen: hovering an item selects it for the panel", "[ui][build]") {
    ui::BuildScreen screen(view(), synthetic_art(), nullptr);
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    move.pos = {20, 20 + 19};  // housing
    screen.handle(move);
    CHECK(screen.state().hover_code == sim::kQueueHousing);
    move.pos = {300, 100};
    screen.handle(move);
    CHECK(screen.state().hover_code == ui::BuildScreenState::kNoHover);
}

TEST_CASE("build screen: a held button shows pressed only under the pointer and acts when it is let go on it",
          "[ui][build]") {
    ui::BuildScreen screen(view(), synthetic_art(), nullptr);
    ui::InputEvent e = click(550, 350);  // AUTO BUILD
    screen.handle(e);
    CHECK(screen.state().pressed == ui::BuildButton::autobuild);
    CHECK(!screen.editor().autobuild());
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = {300, 200};
    screen.handle(e);
    CHECK(screen.state().pressed == ui::BuildButton::none);
    e.type = ui::InputEvent::Type::mouse_up;
    screen.handle(e);
    CHECK(!screen.editor().autobuild());
}

TEST_CASE("build screen: an android the planet has no room for is asked for first", "[ui][build]") {
    sim::BuildScreenView v = view();
    v.ships = {{sim::kQueueSpecialPopFirst, false}};
    v.population = 8;
    v.max_population = 10;
    auto art = std::const_pointer_cast<ui::BuildScreenArt>(synthetic_art());
    art->confirm = std::make_shared<ui::ConfirmBoxArt>();
    ui::BuildScreen screen(v, art, nullptr);
    CHECK(screen.handle(click(500, 25)).kind == ui::Transition::Kind::stay);  // 8 of 10: room for one
    REQUIRE(screen.editor().queue()[1] == sim::kQueueSpecialPopFirst);
    ui::Transition ask = screen.handle(click(500, 25));
    REQUIRE(ask.kind == ui::Transition::Kind::push);
    CHECK(ask.next->handle(click(360, 310)).kind == ui::Transition::Kind::pop);  // NO
    CHECK(screen.editor().queue()[2] == sim::kQueueEmpty);
    CHECK(!screen.state().redrawn);
    ask = screen.handle(click(500, 25));
    CHECK(screen.state().redrawn);  // a window was open over the screen
    REQUIRE(ask.kind == ui::Transition::Kind::push);
    ask.next->handle(click(250, 310));  // YES
    CHECK(screen.editor().queue()[2] == sim::kQueueSpecialPopFirst);
}

// A key waits over a button or a line only (the original, 2026-12-30, #2473).
TEST_CASE("build screen: Classic's keys do not wait beside its fields", "[ui][build][classic][clicks]") {
    const ui::BuildScreen screen(view(), synthetic_art(), nullptr);
    CHECK_FALSE(screen.has_field_at({300, 250}));
    CHECK(screen.has_field_at({300, 340}));  // the first place of the queue
    CHECK(screen.has_field_at({550, 350}));  // AUTO BUILD
    const ui::ConfirmBoxScreen question(std::make_shared<ui::ConfirmBoxArt>(), nullptr, "?", [](bool) {});
    CHECK(question.has_field_at({250, 310}));
    CHECK_FALSE(question.has_field_at({300, 100}));
    const ui::NoticeBoxScreen notice(std::make_shared<ui::NoticeBoxArt>(), nullptr, "text");
    CHECK(notice.has_field_at({5, 5}));
}

TEST_CASE("boxes: the notice box is sized for its text; the question box answers", "[ui][build]") {
    // Two lines of 15 pixels give a text height of 29 and a box of 114: the box (x 130, y 183) and its CLOSE button
    // were compared with a capture of the original.
    const ui::NoticeLayout g = ui::notice_layout(29);
    CHECK(g.at.x == 130);
    CHECK(g.at.y == 183);
    CHECK(g.close_at.x == 288);
    CHECK(g.close_at.y == 270);

    auto confirm = std::make_shared<ui::ConfirmBoxArt>();
    int answers = 0;
    bool last = false;
    ui::ConfirmBoxScreen box(confirm, nullptr, "?", [&](bool yes) {
        ++answers;
        last = yes;
    });
    CHECK(!box.opaque());
    CHECK(box.handle(click(300, 100)).kind == ui::Transition::Kind::stay);  // outside the buttons
    CHECK(answers == 0);
    CHECK(box.handle(click(250, 310)).kind == ui::Transition::Kind::pop);  // YES
    CHECK(last);
    ui::ConfirmBoxScreen no(confirm, nullptr, "?", [&](bool yes) { last = yes; });
    CHECK(no.handle(click(360, 310)).kind == ui::Transition::Kind::pop);  // NO
    CHECK(!last);
    ui::NoticeBoxScreen notice(std::make_shared<ui::NoticeBoxArt>(), nullptr, "text");
    CHECK(notice.handle(click(5, 5)).kind == ui::Transition::Kind::pop);
}

TEST_CASE("refit popup 2: the design screen line is hovered and clicked where its text is drawn",
          "[ui][build][refit]") {
    auto shared_view = std::make_shared<sim::BuildScreenView>();
    shared_view->refit_ships.resize(1);
    shared_view->refit_designs[0].named = true;
    auto art = std::make_shared<ui::RefitPopupArt>();
    bool design_screen_opened = false;
    ui::RefitDesignScreen popup(
        shared_view, art, 0, [](int) { return ui::Transition::pop(); },
        [&] {
            design_screen_opened = true;
            return ui::Transition::pop();
        });
    openmoo2::test::walk_held(popup);
    const auto move = [&](std::int32_t x, std::int32_t y) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_move;
        e.pos = {x, y};
        (void)popup.handle(e);
        return popup.state().hover;
    };
    CHECK(popup.held_buttons().size() == 3);  // CANCEL, the line and the named design wait for the release
    CHECK(move(333, 219) == 5);               // below the text's top line (y 205), inside the line's field
    CHECK(move(333, 206) == 5);
    CHECK(move(333, 190) == -1);  // the sixth slot's empty field above it
    CHECK(move(333, 240) == -1);  // the hint box below
    CHECK(move(300, 72) == 0);    // a named design row
    CHECK(move(300, 94) == -1);   // an unnamed row
    CHECK(popup.handle(click(333, 190)).kind == ui::Transition::Kind::stay);
    CHECK_FALSE(design_screen_opened);
    CHECK(popup.handle(click(333, 219)).kind == ui::Transition::Kind::pop);
    CHECK(design_screen_opened);
}

TEST_CASE("refit popup 2: the price of the refit is named only with the option (#776)", "[ui][build][refit]") {
    sim::BuildScreenView v;
    v.refit_ships.resize(1);
    v.refit_ships[0].price = {748, -1, -1, -1, -1};
    CHECK(ui::refit_price_line(v, 0, 0).empty());  // as the original
    v.refit_price_words = {"costs {} production", "kostet {} Produktion"};
    CHECK(ui::refit_price_line(v, 0, 0) == "costs 748 production");
    CHECK(ui::refit_price_line(v, 0, 1).empty());  // another hull class
    CHECK(ui::refit_price_line(v, 3, 0).empty());
}

// With French, Spanish and Italian data { and } have other codes in a finished text, and no price came (#2674).
TEST_CASE("refit popup 2: the price is named with the signs of any data", "[ui][build][refit]") {
    sim::BuildScreenView v;
    v.refit_ships.resize(1);
    v.refit_ships[0].price = {748, -1, -1, -1, -1};
    v.refit_price_words = {"costs {} production", "Umr\xC3\xBCsten kostet {}"};
    render::use_own_signs(true);
    const std::string english = ui::refit_price_line(v, 0, 0);
    ui::set_access_look({}, Language::german);
    const std::string german = ui::refit_price_line(v, 0, 0);
    ui::set_access_look({});
    render::use_own_signs(false);
    CHECK(english == "costs 748 production");
    CHECK(german == "Umr\xFCsten kostet 748");
}

TEST_CASE("refit popup 2: long names stay in their places in the Remake (#2679)", "[ui][build][refit][classic]") {
    constexpr std::size_t kPickDesign = 0x321;
    auto fonts = std::make_shared<render::FontSet>();
    for (std::size_t f = 0; f < fonts->faces.size(); ++f) {
        fonts->faces[f].height = static_cast<std::int32_t>(6 + 2 * f);
        for (const char c : std::string_view{"NCT"}) {  // the colon has no picture: only the names are seen
            fonts->faces[f].advance[static_cast<std::uint8_t>(c)] = static_cast<std::uint8_t>(3 + 2 * f);
            for (std::int16_t x = 0; x < static_cast<std::int16_t>(3 + 2 * f); ++x) {
                fonts->faces[f].glyphs[static_cast<std::uint8_t>(c)].push_back({x, 1, 1});
            }
        }
    }
    auto strings = std::make_shared<formats::StringTable>();
    strings->strings.resize(kPickDesign + 1);
    strings->strings[kPickDesign] = "TTTTTTTTTT%s";
    ui::RefitPopupArt art;
    art.fonts = fonts;
    art.texts.e = strings;
    art.hull_names = {"CCCCCCCCCCCCCCC", "C"};
    // The first and last column with a letter's colour in these rows.
    const auto ink = [&](const sim::BuildScreenView& view, std::int32_t from, std::int32_t to) {
        ui::Surface surface;
        ui::draw_refit_design_popup(surface, art, view, {});
        std::pair<std::int32_t, std::int32_t> out{640, -1};
        for (std::int32_t y = from; y < to; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                if (surface.pixels().at({x, y}) == 0xFD) {
                    out = {std::min(out.first, x), std::max(out.second, x)};
                }
            }
        }
        return out;
    };
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        sim::BuildScreenView view;
        view.as_original = classic;
        view.refit_ships.resize(1);
        view.refit_ships[0].name = std::string(26, 'N');
        view.refit_designs[0].named = true;
        view.refit_designs[0].name = std::string(15, 'N');
        view.refit_designs[0].hull = 1;
        view.refit_ships[0].hull = 1;
        const std::int32_t row = 2 * 179 / 8 + 49 - 22;  // of the first design
        const auto title = ink(view, 15, 45);
        CHECK((title.first >= 160 && title.second <= 480) == !classic);
        view.refit_designs[0].hull = 6;  // no class name
        view.refit_ships[0].hull = 6;
        const auto name = ink(view, row, row + 20);
        CHECK(name.first == ui::kRefitDesignNameX);
        CHECK((name.second < ui::kRefitDesignColonX - 2) == !classic);
        view.refit_designs[0].name.clear();
        view.refit_designs[0].hull = 0;
        view.refit_ships[0].hull = 0;
        const auto hull = ink(view, row, row + 20);
        CHECK(hull.second <= ui::kRefitDesignHullX);
        CHECK((hull.first > ui::kRefitDesignColonX + 2) == !classic);
        art.hull_names[0] = std::string(60, 'C');  // out of a mod: too wide for the smallest letters
        CHECK((ink(view, row, row + 20).first > ui::kRefitDesignColonX + 2) == !classic);
        art.hull_names[0] = std::string(15, 'C');
    }
}

TEST_CASE("refit popup 1: no outline of the pointed cell while a box lies over the popup", "[ui][build][refit]") {
    auto shared_view = std::make_shared<sim::BuildScreenView>();
    shared_view->refit_ships.push_back({.ship = 1, .name = "One"});
    auto art = std::make_shared<ui::RefitPopupArt>();
    art->fonts = std::make_shared<render::FontSet>();
    ui::RefitShipScreen popup(shared_view, art, [](std::size_t, bool) { return ui::Transition::pop(); });
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    move.pos = ui::kRefitShipCentre;
    (void)popup.handle(move);
    const render::Rect cell = ui::refit_cell_rect(0);
    const auto corner = [&] {
        ui::Surface surface;
        popup.draw(surface);
        return surface.pixels().row(cell.y)[static_cast<std::size_t>(cell.x)];
    };
    const ui::NoticeBoxScreen notice(std::make_shared<ui::NoticeBoxArt>(), nullptr, "text");
    CHECK(corner() == 0xFF);
    popup.set_box_above(&notice);
    CHECK(corner() != 0xFF);
    popup.set_box_above(nullptr);
    CHECK(corner() == 0xFF);
}

TEST_CASE("refit popup 1: after scrolling the ship under the resting pointer is pointed at", "[ui][build][refit]") {
    auto shared_view = std::make_shared<sim::BuildScreenView>();
    shared_view->refit_ships.resize(23);
    auto art = std::make_shared<ui::RefitPopupArt>();
    art->fonts = std::make_shared<render::FontSet>();
    ui::RefitShipScreen popup(shared_view, art, [](std::size_t, bool) { return ui::Transition::pop(); });
    const render::Rect cell = ui::refit_cell_rect(11);  // in the lowest row
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = {cell.x + 20, cell.y + 20};
    (void)popup.handle(e);
    CHECK(popup.state().hover == 11);
    e.type = ui::InputEvent::Type::mouse_wheel;
    e.button = ui::MouseButton::middle;
    e.wheel = -1;
    (void)popup.handle(e);
    CHECK(popup.state().first == 5);
    CHECK(popup.state().hover == 16);
    ui::InputEvent back;
    back.type = ui::InputEvent::Type::key_down;
    back.key = ui::Key::character;
    back.character = '-';
    (void)popup.handle(back);
    CHECK(popup.state().first == 0);
    CHECK(popup.state().hover == 11);
    // No outline below the grid, over the ship's values.
    ui::Surface surface;
    popup.draw(surface);
    const render::Rect below = ui::refit_cell_rect(16);
    CHECK(surface.pixels().at({below.x, below.y}) != 0xFF);
    // On a cell that has no ship after scrolling nothing is pointed at.
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = {ui::refit_cell_rect(14).x + 20, ui::refit_cell_rect(14).y + 20};
    (void)popup.handle(e);
    e.type = ui::InputEvent::Type::mouse_wheel;
    (void)popup.handle(e);
    (void)popup.handle(e);
    CHECK(popup.state().first == 10);
    CHECK(popup.state().hover == -1);
}

TEST_CASE("refit popup 1: the question about a leader names the rank word and the name", "[ui][build][refit]") {
    auto shared_view = std::make_shared<sim::BuildScreenView>();
    shared_view->refit_ships.push_back(
        {.ship = 1, .name = "One", .officer = 2, .officer_level = 3, .officer_name = "Who"});
    auto table = std::make_shared<formats::StringTable>();
    table->strings.resize(800);
    table->strings[0x212] = "Send %s away?";  // the question
    table->strings[776 + 3] = "Rank3";        // the ship ranks start at 776
    auto art = std::make_shared<ui::RefitPopupArt>();
    art->fonts = std::make_shared<render::FontSet>();
    art->confirm = std::make_shared<ui::ConfirmBoxArt>();
    art->texts.e = table;
    ui::RefitShipScreen popup(shared_view, art, [](std::size_t, bool) { return ui::Transition::pop(); });
    const ui::Transition ask = popup.handle(click(ui::kRefitShipCentre.x, ui::kRefitShipCentre.y));
    REQUIRE(ask.kind == ui::Transition::Kind::push);
    const auto* box = dynamic_cast<const ui::ConfirmBoxScreen*>(ask.next.get());
    REQUIRE(box != nullptr);
    CHECK(box->text() == "Send Rank3 Who away?");
}

TEST_CASE("build screen: REFIT without a design of the hull class goes to the design screen, its design is ordered",
          "[ui][build][refit]") {
    const auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    sim::BuildScreenView v = view();
    v.design_buttons = true;
    v.refit_known = true;
    v.refit_ships.push_back({.ship = 7, .name = "Old", .hull = 1});
    auto art = std::const_pointer_cast<ui::BuildScreenArt>(synthetic_art());
    art->refit = block(62, 19);
    art->refit_popups = std::make_shared<ui::RefitPopupArt>();
    std::vector<sim::RefitOrder> sent;
    ui::BuildScreen screen(v, art, [&](const sim::SetBuildQueue& order) -> std::optional<std::size_t> {
        sent = order.refits;
        return std::nullopt;
    });
    int asked = -1;
    ui::BuildScreen::DesignChosen build;
    screen.set_refit_design([&](std::uint16_t ship, ui::BuildScreen::DesignChosen chosen) {
        asked = ship;
        build = std::move(chosen);
        return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(nullptr, nullptr, ""));
    });
    ui::Transition popup = press(screen, 500, 385);
    REQUIRE(popup.kind == ui::Transition::Kind::push);
    const ui::Transition next = popup.next->handle(click(ui::kRefitShipCentre.x, ui::kRefitShipCentre.y));
    CHECK(next.kind == ui::Transition::Kind::replace);
    REQUIRE(asked == 7);

    sim::DesignState state;
    state.num_players = 1;
    state.num_ships = 8;
    state.players = sim::RecordTable(sim::kDesignPlayerRecord, 8);
    state.ships = sim::RecordTable(sim::kDesignShipRecord, 8);
    state.ships.w8(7, 0x10, 1);
    sim::DesignEditor design = sim::DesignEditor::refit(rules->design, rules->combat, std::move(state), 0, 7);
    design.set_name("Anew");
    build(design);
    CHECK(screen.editor().in_queue(-107));
    art->confirm = std::make_shared<ui::ConfirmBoxArt>();
    // CANCEL asks while a new refit stands in the queue; NO keeps the screen.
    ui::Transition ask = press(screen, 520, 455);
    REQUIRE(ask.kind == ui::Transition::Kind::push);
    CHECK(ask.next->handle(click(360, 310)).kind == ui::Transition::Kind::pop);
    CHECK(screen.editor().in_queue(-107));
    CHECK(sent.empty());
    // Escape asks, too; the panel tells about the first item then, not about the line under the pointer (#2348).
    screen.look_back({300, 365});
    REQUIRE(screen.state().queue_slot == 1);
    const ui::InputEvent escape{.type = ui::InputEvent::Type::key_down, .key = ui::Key::escape};
    REQUIRE(screen.handle(escape).kind == ui::Transition::Kind::push);
    CHECK(screen.state().hover_code == ui::BuildScreenState::kNoHover);
    CHECK(screen.state().queue_slot == -1);
    art->confirm = nullptr;         // OK would ask about the trade goods at the head
    (void)press(screen, 590, 455);  // OK
    REQUIRE(sent.size() == 1);
    CHECK(sent[0].ship == 7);
    REQUIRE(sent[0].design.has_value());
    CHECK(sent[0].design->name == "Anew");
    CHECK(sent[0].design->hull == 1);
}

// Every way out of the screen after a refit was ordered (#996).
TEST_CASE("build screen: with the rule a refit taken back keeps the ship, without a question",
          "[ui][build][refit_back]") {
    enum class Way { cancel, escape, right_click, taken_out };
    for (const bool kept : {false, true}) {
        for (const Way way : {Way::cancel, Way::escape, Way::right_click, Way::taken_out}) {
            CAPTURE(kept, static_cast<int>(way));
            sim::BuildScreenView v = view();
            v.design_buttons = true;
            v.refit_known = true;
            v.refit_kept = kept;
            v.queue.fill(sim::kQueueEmpty);
            v.refit_ships = {{.ship = 7, .name = "Old", .hull = 1, .crew_level = 2},
                             {.ship = 9, .name = "Last", .hull = 1}};
            v.refit_designs[0] = {.named = true, .name = "New", .hull = 1};
            auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
            art->refit = block(62, 19);
            art->refit_popups = std::make_shared<ui::RefitPopupArt>();
            art->confirm = std::make_shared<ui::ConfirmBoxArt>();
            std::vector<sim::SetBuildQueue> sent;
            ui::BuildScreen screen(v, art, [&](const sim::SetBuildQueue& order) -> std::optional<std::size_t> {
                sent.push_back(order);
                return std::nullopt;
            });
            const auto order_refit = [&screen] {  // through both popups: the first ship, the first design
                const ui::Transition ship = press(screen, 500, 385);
                REQUIRE(ship.kind == ui::Transition::Kind::push);
                const ui::Transition design = ship.next->handle(click(ui::kRefitShipCentre.x, ui::kRefitShipCentre.y));
                REQUIRE(design.kind == ui::Transition::Kind::replace);
                const render::Rect row = ui::refit_design_row_rect(0);
                CHECK(design.next->handle(click(row.x + 5, row.y + 5)).kind == ui::Transition::Kind::pop);
            };
            order_refit();
            REQUIRE(screen.editor().in_queue(-107));
            CHECK(screen.view().refit_ships.size() == 1);
            ui::Transition t;
            if (way == Way::taken_out) {
                screen.handle(click(300, 345));
                t = screen.handle(click(300, 345));
            } else if (way == Way::escape) {
                ui::InputEvent key;
                key.type = ui::InputEvent::Type::key_down;
                key.key = ui::Key::escape;
                t = screen.handle(key);
            } else if (way == Way::right_click) {
                t = screen.handle(click(400, 300, ui::MouseButton::right));
            } else {
                t = press(screen, 520, 455);
            }
            CHECK((t.kind == ui::Transition::Kind::push) == !kept);  // 1.31 asks, the rule needs no question
            if (!kept) {
                CHECK(t.next->handle(click(250, 310)).kind == ui::Transition::Kind::pop);  // YES
            }
            if (way == Way::taken_out) {
                CHECK_FALSE(screen.editor().in_queue(-107));
                CHECK(screen.view().refit_ships.size() == (kept ? 2U : 1U));
                if (kept) {  // at its old place, as it was, and it can be ordered again
                    CHECK(screen.view().refit_ships[0].ship == 7);
                    CHECK(screen.view().refit_ships[0].crew_level == 2);
                    order_refit();
                    CHECK(screen.editor().in_queue(-107));
                    screen.handle(click(300, 345));
                    screen.handle(click(300, 345));
                }
                (void)press(screen, 590, 455);  // OK
            }
            CHECK(screen.tick().kind == ui::Transition::Kind::pop);
            CHECK(sent.size() == (kept && way != Way::taken_out ? 0U : 1U));
            for (const sim::SetBuildQueue& order : sent) {
                CHECK(order.refits.size() == (kept ? 0U : 1U));
                CHECK(order.items[0] == sim::kQueueEmpty);
            }
        }
    }
}

// The price of a refit in the first place is asked for before anything is ordered (#996).
TEST_CASE("build screen: with the rule B orders a refit with the YES only", "[ui][build][refit_back]") {
    for (const bool yes : {false, true}) {  // no: the answer NO, or a notice such as "not enough money"
        CAPTURE(yes);
        sim::BuildScreenView v = view();
        v.design_buttons = true;
        v.refit_known = true;
        v.refit_kept = true;
        v.queue.fill(sim::kQueueEmpty);
        v.refit_ships = {{.ship = 7, .name = "Old", .hull = 1}};
        v.refit_designs[0] = {.named = true, .name = "New", .hull = 1};
        auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
        art->refit = block(62, 19);
        art->refit_popups = std::make_shared<ui::RefitPopupArt>();
        art->confirm = std::make_shared<ui::ConfirmBoxArt>();
        int sent = 0;
        std::vector<sim::SetBuildQueue> with_price;
        ui::BuildScreen screen(
            v, art,
            [&](const sim::SetBuildQueue&) -> std::optional<std::size_t> {
                ++sent;
                return std::nullopt;
            },
            [&](std::uint16_t) {
                FAIL_CHECK("the queue would have been ordered before the question");
                return ui::Transition::stay();
            });
        screen.set_buy_with([&](const sim::SetBuildQueue& queue) {
            with_price.push_back(queue);
            return ui::Transition::stay();
        });
        screen.set_refresh([&](ui::BuildScreen& shown) {
            sim::BuildScreenView now = v;
            if (yes) {
                now.queue = with_price.back().items;
                now.bought = 40;
                now.queue_ships = {{.code = -107, .refit = true}};
                now.refit_ships.clear();
            }
            shown.bought(now, art);
        });
        const ui::Transition ship = press(screen, 500, 385);
        REQUIRE(ship.kind == ui::Transition::Kind::push);
        const ui::Transition design = ship.next->handle(click(ui::kRefitShipCentre.x, ui::kRefitShipCentre.y));
        REQUIRE(design.kind == ui::Transition::Kind::replace);
        const render::Rect row = ui::refit_design_row_rect(0);
        CHECK(design.next->handle(click(row.x + 5, row.y + 5)).kind == ui::Transition::Kind::pop);
        ui::InputEvent key;
        key.type = ui::InputEvent::Type::key_down;
        key.key = ui::Key::character;
        key.character = 'b';
        CHECK(screen.handle(key).kind == ui::Transition::Kind::stay);
        CHECK(sent == 0);  // the game has heard nothing yet
        REQUIRE(with_price.size() == 1);
        CHECK(with_price[0].items[0] == -107);
        CHECK(with_price[0].refits.size() == 1);
        CHECK(screen.tick().kind == ui::Transition::Kind::stay);
        CHECK(screen.editor().in_queue(-107));  // it still stands in the player's queue
        CHECK(screen.editor().refit_waits(-107) == !yes);
        CHECK(screen.view().refit_ships.empty());
        // CANCEL: nothing to lose and nothing to send, whatever the answer was.
        key.key = ui::Key::escape;
        CHECK(screen.handle(key).kind == ui::Transition::Kind::stay);
        CHECK(screen.tick().kind == ui::Transition::Kind::pop);
        CHECK(sent == 0);
        CHECK_FALSE(screen.editor().cancel_command().has_value());
    }
}

TEST_CASE("build screen: a refit of an earlier visit still asks before its ship is lost", "[ui][build][refit_back]") {
    sim::BuildScreenView v = view();
    v.refit_kept = true;
    v.queue.fill(sim::kQueueEmpty);
    v.queue[0] = -107;
    v.queue_ships = {{.code = -107, .refit = true}};
    auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
    art->confirm = std::make_shared<ui::ConfirmBoxArt>();
    ui::BuildScreen screen(v, art, nullptr);
    screen.handle(click(300, 345));
    CHECK(screen.handle(click(300, 345)).kind == ui::Transition::Kind::push);
}

TEST_CASE("build screen: OK asks about an endless order before another item, with the switch on it just goes (#259)",
          "[ui][build]") {
    sim::BuildScreenView v = view();
    v.queue[0] = sim::kQueueTradeGoods;
    v.queue[1] = 5;
    auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
    art->confirm = std::make_shared<ui::ConfirmBoxArt>();
    for (const bool drop : {false, true}) {
        std::optional<sim::SetBuildQueue> sent;
        ui::BuildScreen screen(v, art, [&](const sim::SetBuildQueue& c) -> std::optional<std::size_t> {
            sent = c;
            return std::nullopt;
        });
        screen.set_drop_endless(drop);
        const ui::Transition t = press(screen, 592, 457);
        if (!drop) {
            REQUIRE(t.kind == ui::Transition::Kind::push);
            CHECK_FALSE(sent);
            CHECK(t.next->handle(click(250, 310)).kind == ui::Transition::Kind::pop);  // YES
            REQUIRE(sent);
            CHECK(sent->items[0] == 5);
            // Two of them: YES at the first question asks again (#235), NO keeps what is left.
            sim::BuildScreenView two = v;
            two.queue = {sim::kQueueTradeGoods, sim::kQueueHousing, 5, sim::kQueueEmpty, sim::kQueueEmpty,
                         sim::kQueueEmpty,      sim::kQueueEmpty};
            sent.reset();
            ui::BuildScreen twice(two, art, [&](const sim::SetBuildQueue& c) -> std::optional<std::size_t> {
                sent = c;
                return std::nullopt;
            });
            const ui::Transition first = press(twice, 592, 457);
            REQUIRE(first.kind == ui::Transition::Kind::push);
            const ui::Transition second = first.next->handle(click(250, 310));  // YES
            REQUIRE(second.kind == ui::Transition::Kind::replace);
            CHECK_FALSE(sent);
            CHECK(second.next->handle(click(360, 310)).kind == ui::Transition::Kind::pop);  // NO
            REQUIRE(sent);
            CHECK(sent->items[0] == sim::kQueueHousing);
            CHECK(sent->items[1] == 5);
            continue;
        }
        CHECK(t.kind == ui::Transition::Kind::stay);
        REQUIRE(sent);
        CHECK(sent->items[0] == 5);
        CHECK(sent->items[1] == sim::kQueueEmpty);
        CHECK(screen.tick().kind == ui::Transition::Kind::pop);
    }
}

TEST_CASE("build screen: another queue replaces the edits (#295)", "[ui][build][build-lists]") {
    ui::BuildScreen screen(view(), synthetic_art(), nullptr);
    screen.handle(click(300, 345));  // slot 0 picked, deleted
    screen.handle(click(300, 345));
    screen.handle(click(300, 345));
    sim::BuildScreenView next = view();
    next.queue[0] = 5;
    screen.queue_changed(next);
    CHECK(screen.editor().queue() == next.queue);
    CHECK(screen.editor().picked() == -1);
    CHECK(screen.editor().cancel_command() == std::nullopt);  // leaving with CANCEL takes nothing back
}

// A design stored on the design screen changes what the colony can build; the click must ask the new list
// (#692).
TEST_CASE("build screen: after a design was changed the click follows the new list", "[ui][build]") {
    sim::BuildScreenView before = view();
    before.free_ship_records = 10;
    before.ships = {{-50, true}, {-51, false}};  // the first design is too large for the colony
    sim::BuildScreenView after = before;
    after.ships = {{-50, false}, {-51, true}, {-52, false}};  // ... now the second one is, and a third one is new
    ui::BuildScreen screen(before, synthetic_art(), nullptr);
    const auto choose = [&screen](std::size_t entry, std::size_t entries) {
        const render::Point at = screen.layout().ships(entries).at(entry);
        (void)screen.handle(click(at.x + 5, at.y + 5));
    };
    choose(0, 2);
    CHECK_FALSE(screen.editor().in_queue(-50));
    screen.designs_changed(after, synthetic_art());
    choose(0, 3);
    CHECK(screen.editor().in_queue(-50));
    choose(1, 3);
    CHECK_FALSE(screen.editor().in_queue(-51));
    choose(2, 3);
    CHECK(screen.editor().in_queue(-52));
}

// What waits in the list keeps the design it was chosen with, its price and its picture; an entry chosen afterwards
// takes the new one (#1258). In 1.31 as with the rule that gives refits back.
TEST_CASE("build screen: another design in a slot changes nothing that is in the list already (#1258)",
          "[ui][build][refit_back]") {
    for (const bool refit_kept : {false, true}) {
        CAPTURE(refit_kept);
        const auto design = [](char name, int hull, std::uint8_t picture) {
            sim::RefitDesign d{.named = true, .name = std::string(1, name), .hull = static_cast<std::uint8_t>(hull)};
            d.record[0] = static_cast<std::uint8_t>(name);
            d.record[0x10] = d.hull;
            d.record[0x5C] = picture;
            return d;
        };
        const auto with = [](sim::BuildScreenView v, const sim::RefitDesign& d, std::int32_t cost) {
            v.refit_designs[0] = d;
            v.design_names[0] = d.name;
            v.new_ships = {{.code = -50, .picture = d.record[0x5C], .design = d.record}};
            v.facts = {{.code = -50, .cost = cost}};
            return v;
        };
        sim::BuildScreenView base = view();
        base.design_buttons = true;
        base.refit_known = true;
        base.refit_kept = refit_kept;
        base.queue.fill(sim::kQueueEmpty);
        base.free_ship_records = 10;
        base.ships = {{-50, false}};
        base.refit_ships = {{.ship = 7, .name = "Old", .hull = 1, .price = {25, -1, -1, -1, -1}}};
        const sim::RefitDesign one = design('A', 1, 8);
        const sim::RefitDesign two = design('B', 2, 16);
        const sim::RefitDesign three = design('C', 1, 9);
        const auto art = [&](std::size_t icon) {
            auto a = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
            a->refit = block(62, 19);
            a->refit_popups = std::make_shared<ui::RefitPopupArt>();
            a->ship_icons.emplace(icon, block(4, 4));
            return a;
        };
        std::vector<sim::SetBuildQueue> sent;
        ui::BuildScreen screen(with(base, one, 100), art(8),
                               [&](const sim::SetBuildQueue& order) -> std::optional<std::size_t> {
                                   sent.push_back(order);
                                   return std::nullopt;
                               });
        const auto choose = [&screen] {
            const render::Point at = screen.layout().ships(1).at(0);
            (void)screen.handle(click(at.x + 5, at.y + 5));
        };
        choose();
        const ui::Transition ship = press(screen, 500, 385);
        REQUIRE(ship.kind == ui::Transition::Kind::push);
        const ui::Transition popup = ship.next->handle(click(ui::kRefitShipCentre.x, ui::kRefitShipCentre.y));
        REQUIRE(popup.kind == ui::Transition::Kind::replace);
        const render::Rect row = ui::refit_design_row_rect(0);
        CHECK(popup.next->handle(click(row.x + 5, row.y + 5)).kind == ui::Transition::Kind::pop);
        REQUIRE(screen.editor().in_queue(-107));

        screen.designs_changed(with(base, one, 100), art(8));  // the same design: nothing to keep
        CHECK(screen.editor().command().kept.empty());
        CHECK(screen.editor().command().refits[0].kept == std::nullopt);

        screen.designs_changed(with(base, two, 300), art(16));  // another hull class
        choose();
        screen.designs_changed(with(base, three, 500), art(9));  // and again: each ship keeps its own
        choose();
        const auto& items = screen.editor().queue();
        const auto name = [&](std::size_t slot) { return screen.art().texts.queue_name(screen.view(), items, slot); };
        CHECK(name(0) == "A");
        CHECK(name(1).ends_with("A"));  // the refit
        CHECK(name(2) == "B");
        CHECK(name(3) == "C");
        CHECK(screen.view().find_facts(items[0])->cost == 100);
        CHECK(screen.view().find_facts(items[1])->cost == 25);
        CHECK(screen.view().find_facts(items[2])->cost == 300);
        CHECK(screen.view().find_facts(items[3])->cost == 500);
        for (const std::size_t icon : {std::size_t{8}, std::size_t{16}, std::size_t{9}}) {
            CHECK(screen.art().ship_icons.contains(icon));  // the picture is still there to be drawn
        }
        // A kept item is an item like any other: moved to the end of the list, its design goes with it.
        screen.handle(click(300, 345));
        screen.handle(click(300, 345 + 2 * 20));

        CHECK(press(screen, 575, 455).kind == ui::Transition::Kind::stay);  // OK
        REQUIRE(sent.size() == 1);
        const sim::SetBuildQueue& order = sent[0];
        CHECK(order.items == std::array<std::int16_t, sim::kQueueSlots>{-107, -50, -50, -50, -1, -1, -1});
        REQUIRE(order.kept.size() == 2);
        const auto kept_of = [&](std::uint8_t item) {
            const auto at = std::ranges::find(order.kept, item, &sim::KeptDesign::item);
            return at == order.kept.end() ? sim::DesignRecordBytes{} : at->design;
        };
        CHECK(kept_of(1) == two.record);
        CHECK(kept_of(2) == one.record);
        REQUIRE(order.refits.size() == 1);
        CHECK(order.refits[0].kept == one.record);
        // CANCEL in 1.31 loses the ship with the design it was chosen with; with the rule nothing is sent.
        const auto cancelled = screen.editor().cancel_command();
        CHECK(cancelled.has_value() == !refit_kept);
        if (cancelled) {
            CHECK(cancelled->refits[0].kept == one.record);
            CHECK(cancelled->kept.empty());
        }
    }
}

// BUY orders the first item only, with the rule that gives refits back; what waits behind it keeps its picture (#1258).
TEST_CASE("build screen: a refit that waits keeps the picture of its old design over a purchase", "[ui][build]") {
    sim::BuildScreenView v = view();
    v.design_buttons = true;
    v.refit_known = true;
    v.refit_kept = true;
    v.queue.fill(sim::kQueueEmpty);
    v.queue[0] = 5;
    v.refit_ships = {{.ship = 7, .name = "Old", .hull = 1}};
    v.refit_designs[0] = {.named = true, .name = "A", .hull = 1};
    v.refit_designs[0].record[0x5C] = 8;
    const auto art = [](std::size_t icon) {
        auto a = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
        a->refit = block(62, 19);
        a->refit_popups = std::make_shared<ui::RefitPopupArt>();
        a->ship_icons.emplace(icon, block(4, 4));
        return a;
    };
    ui::BuildScreen screen(v, art(8), nullptr);
    const ui::Transition ship = press(screen, 500, 385);
    REQUIRE(ship.kind == ui::Transition::Kind::push);
    const ui::Transition popup = ship.next->handle(click(ui::kRefitShipCentre.x, ui::kRefitShipCentre.y));
    REQUIRE(popup.kind == ui::Transition::Kind::replace);
    const render::Rect row = ui::refit_design_row_rect(0);
    CHECK(popup.next->handle(click(row.x + 5, row.y + 5)).kind == ui::Transition::Kind::pop);
    sim::BuildScreenView other = v;
    other.refit_designs[0].record[0x5C] = 9;
    screen.designs_changed(other, art(9));
    REQUIRE(screen.art().ship_icons.contains(8));
    sim::BuildScreenView paid = other;
    paid.bought = 40;
    screen.bought(paid, art(9));
    CHECK(screen.editor().refit_waits(-107));
    REQUIRE(screen.view().queue_ships.size() == 1);
    CHECK(screen.view().queue_ships[0].design[0x5C] == 8);
    CHECK(screen.art().ship_icons.contains(8));
    CHECK(screen.art().ship_icons.contains(9));
}

// The order without the marker of the item bought this turn is refused with the bug fix on, so OK keeps it (#693).
TEST_CASE("build screen: BUY keeps the screen open and reads the colony anew when the box is gone (#719)",
          "[ui][build]") {
    sim::BuildScreenView v = view();
    v.queue = {
        5, sim::kQueueEmpty, sim::kQueueEmpty, sim::kQueueEmpty, sim::kQueueEmpty, sim::kQueueEmpty, sim::kQueueEmpty};
    int sent = 0;
    int bought = 0;
    ui::BuildScreen screen(
        v, synthetic_art(),
        [&](const sim::SetBuildQueue&) -> std::optional<std::size_t> {
            ++sent;
            return std::nullopt;
        },
        [&](std::uint16_t colony) {
            CHECK(colony == v.colony);
            ++bought;
            return ui::Transition::stay();
        });
    screen.set_refresh([&](ui::BuildScreen& shown) {
        sim::BuildScreenView now = v;
        now.bought = 40;
        shown.bought(now, synthetic_art());
    });
    ui::InputEvent key;
    key.type = ui::InputEvent::Type::key_down;
    key.key = ui::Key::character;
    key.character = 'b';
    CHECK(screen.handle(key).kind == ui::Transition::Kind::stay);
    CHECK(sent == 1);
    CHECK(bought == 1);
    CHECK(screen.tick().kind == ui::Transition::Kind::stay);  // the screen does not close
    ui::BuildQueueEditor editor = screen.editor();
    CHECK(editor.click_slot(0) == ui::BuildNotice::bought_locked);  // it knows the purchase
}

TEST_CASE("build screen: OK keeps the repeat marker of a bought item only where a rule locks it", "[ui][build]") {
    sim::BuildScreenView v = view();
    v.queue = {sim::kQueueSpy,   sim::kQueueRepeat, sim::kQueueHousing, 5,
               sim::kQueueEmpty, sim::kQueueEmpty,  sim::kQueueEmpty};
    v.bought = 40;
    auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
    art->confirm = std::make_shared<ui::ConfirmBoxArt>();
    for (const bool locked : {false, true}) {
        CAPTURE(locked);
        v.repeat_locked = locked;
        std::optional<sim::SetBuildQueue> sent;
        const auto commit = [&](const sim::SetBuildQueue& c) -> std::optional<std::size_t> {
            sent = c;
            return std::nullopt;
        };
        // Deleted without a question: the housing goes in both cases.
        ui::BuildScreen screen(v, art, commit);
        screen.set_drop_endless(true);
        (void)press(screen, 592, 457);
        REQUIRE(sent);
        CHECK(sent->items[0] == sim::kQueueSpy);
        CHECK(sent->items[1] == (locked ? sim::kQueueRepeat : std::int16_t{5}));
        CHECK(sent->items[2] == (locked ? std::int16_t{5} : sim::kQueueEmpty));
        // With the question: for the housing, without the lock for the marker first (Classic "None" as before).
        ui::BuildScreen asks(v, art, commit);
        CHECK(asks.editor().first_marker_before_item() == (locked ? 2 : 1));
        const ui::Transition question = press(asks, 592, 457);
        REQUIRE(question.kind == ui::Transition::Kind::push);
        if (locked) {
            sent.reset();
            (void)question.next->handle(click(250, 310));  // YES
            REQUIRE(sent);
            CHECK(sent->items[1] == sim::kQueueRepeat);
            CHECK(sent->items[2] == 5);
        }
    }
}

TEST_CASE("build screen: R and D are the keys of REFIT and DESIGN, only where the buttons are (#1036)", "[ui][build]") {
    sim::BuildScreenView v = view();
    v.design_buttons = true;
    v.refit_known = true;
    auto art = std::const_pointer_cast<ui::BuildScreenArt>(synthetic_art());
    art->refit_popups = std::make_shared<ui::RefitPopupArt>();
    ui::BuildScreen screen(v, art, nullptr);
    screen.handle(key('d'));
    CHECK(screen.design_mode());
    (void)screen.handle(key('r'));  // the choice of the ship ends the choice of a design
    CHECK_FALSE(screen.design_mode());
    ui::BuildScreen plain(view(), synthetic_art(), nullptr);  // Tactical Combat off: no buttons, no keys
    plain.handle(key('d'));
    CHECK_FALSE(plain.design_mode());
}

TEST_CASE("build screen: with Shift the button for designs fills the free ones (#1053, S142)",
          "[ui][build][design_fill]") {
    auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
    art->design = art->fill = block(61, 19);
    art->refit = block(61, 19);
    sim::BuildScreenView v = view();
    v.design_buttons = true;
    ui::BuildScreen screen(v, art, {});
    const std::int32_t x = ui::kBuildDesignAt.x + 5;
    const std::int32_t y = ui::kBuildDesignAt.y + 5;
    ui::InputEvent move = click(x, y);
    move.type = ui::InputEvent::Type::mouse_move;
    int filled = 0;
    // Nobody offers it (Classic, or the switch is off): the button is what it was, with and without Shift.
    screen.handle(move);
    screen.offer_fill(true, "line");
    CHECK_FALSE(screen.state().fill);
    CHECK(screen.state().fill_line.empty());
    CHECK_FALSE(screen.press_fill());
    press(screen, x, y);
    CHECK(screen.design_mode());

    screen.set_fill([&filled] { ++filled; });
    screen.offer_fill(false, "line");
    CHECK_FALSE(screen.state().fill);
    CHECK(screen.state().fill_line == "line");  // the pointer rests on the button
    press(screen, x, y);
    CHECK(filled == 0);
    screen.offer_fill(true, "line");
    CHECK(screen.state().fill);
    press(screen, x, y);
    CHECK(filled == 1);
    CHECK_FALSE(screen.design_mode());
    CHECK(screen.press_fill());  // the key
    CHECK(filled == 2);
    move.pos = {100, 100};
    screen.handle(move);
    screen.offer_fill(true, "line");
    CHECK(screen.state().fill_line.empty());
    // With simple battles there is no such button.
    ui::BuildScreen simple(view(), art, {});
    simple.set_fill([&filled] { ++filled; });
    simple.offer_fill(true, "line");
    CHECK_FALSE(simple.state().fill);
    CHECK_FALSE(simple.press_fill());
    CHECK(filled == 2);
}

// The free designs are filled while a refit waits for OK: it stays the refit that was ordered, by way of #1258.
TEST_CASE("build screen: filling the free designs changes no ship that waits in the list (#1053, #1258)",
          "[ui][build][design_fill]") {
    sim::BuildScreenView v = view();
    v.design_buttons = true;
    v.refit_known = true;
    v.queue.fill(sim::kQueueEmpty);
    v.free_ship_records = 10;
    v.ships = {{-50, false}};
    v.refit_ships = {{.ship = 7, .name = "Old", .hull = 1, .price = {25, -1, -1, -1, -1}}};
    v.refit_designs[0] = {.named = true, .name = "A", .hull = 1};
    v.refit_designs[0].record[0] = 'A';
    v.refit_designs[0].record[0x10] = 1;
    auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
    art->refit = block(62, 19);
    art->refit_popups = std::make_shared<ui::RefitPopupArt>();
    std::optional<sim::SetBuildQueue> sent;
    ui::BuildScreen screen(v, art, [&](const sim::SetBuildQueue& order) -> std::optional<std::size_t> {
        sent = order;
        return std::nullopt;
    });
    // Filling puts a ship of another hull class into the slot, as a new technology does.
    sim::BuildScreenView filled = v;
    filled.refit_designs[0] = {.named = true, .name = "B", .hull = 2};
    filled.refit_designs[0].record[0] = 'B';
    filled.refit_designs[0].record[0x10] = 2;
    screen.set_designs_reader([&] { screen.designs_changed(filled, art); });
    screen.set_fill([&] { screen.show_designs(); });

    const render::Point ship_row = screen.layout().ships(1).at(0);
    (void)screen.handle(click(ship_row.x + 5, ship_row.y + 5));  // a new ship of the design
    const ui::Transition ship = press(screen, 500, 385);
    REQUIRE(ship.kind == ui::Transition::Kind::push);
    const ui::Transition popup = ship.next->handle(click(ui::kRefitShipCentre.x, ui::kRefitShipCentre.y));
    REQUIRE(popup.kind == ui::Transition::Kind::replace);
    const render::Rect row = ui::refit_design_row_rect(0);
    CHECK(popup.next->handle(click(row.x + 5, row.y + 5)).kind == ui::Transition::Kind::pop);

    CHECK(screen.press_fill());
    CHECK(screen.view().refit_designs[0].name == "B");
    (void)press(screen, 570, 455);  // OK
    REQUIRE(sent);
    REQUIRE(sent->refits.size() == 1);
    REQUIRE(sent->refits[0].kept);
    CHECK((*sent->refits[0].kept)[0] == 'A');
    REQUIRE(sent->kept.size() == 1);
    CHECK(sent->kept[0].design[0] == 'A');
}

TEST_CASE("lost press: build screen and the ships to refit (#1507)", "[ui][lost-press]") {
    int acts = 0;
    lost_press::More more{.acts = [&acts] { return acts; }, .shows = lost_press::nothing};
    lost_press::check<ui::BuildScreen>(
        [&] {
            return std::make_unique<ui::BuildScreen>(view(), synthetic_art(),
                                                     [&acts](const sim::SetBuildQueue&) -> std::optional<std::size_t> {
                                                         ++acts;
                                                         return std::nullopt;
                                                     });
        },
        more);
    more.shows = nullptr;
    auto ships = std::make_shared<sim::BuildScreenView>();
    for (std::int16_t k = 0; k < 40; ++k) {
        ships->refit_ships.push_back({.ship = static_cast<std::uint16_t>(k), .name = "One"});
    }
    auto art = std::make_shared<ui::RefitPopupArt>();
    art->fonts = std::make_shared<render::FontSet>();
    lost_press::check<ui::RefitShipScreen>(
        [&] {
            return std::make_unique<ui::RefitShipScreen>(ships, art, [&acts](std::size_t, bool) {
                ++acts;
                return ui::Transition::pop();
            });
        },
        more);
}

TEST_CASE("build screen with keys: items, the queue and OK (#1788)", "[ui][build][mark]") {
    using ui::Key;
    std::vector<sim::SetBuildQueue> sent;
    const auto open = [&sent](bool classic) {
        return std::make_unique<test::KeyWalk>(
            std::make_unique<ui::BuildScreen>(view(), synthetic_art(),
                                              [&sent](const sim::SetBuildQueue& c) -> std::optional<std::size_t> {
                                                  sent.push_back(c);
                                                  return std::nullopt;
                                              }),
            classic);
    };
    auto walk = open(false);
    const auto& screen = dynamic_cast<const ui::BuildScreen&>(*walk->stack.top());
    walk->press({Key::tab});
    CHECK(screen.state().hover_code == sim::kQueueTradeGoods);  // the panel tells about the marked item
    CHECK(test::arrows_reach_all(screen.mark_fields()));
    walk->press({Key::down, Key::down, Key::enter});
    CHECK(screen.editor().in_queue(5));
    CHECK(screen.state().hover_code == 5);
    const std::vector<render::Rect> places = screen.mark_fields().places;
    const auto place_at = [&places](std::int32_t x, std::int32_t y) {
        const auto it =
            std::ranges::find_if(places, [x, y](const render::Rect& r) { return r.contains(render::Point{x, y}); });
        return static_cast<std::size_t>(it - places.begin());
    };
    CHECK(place_at(490, 20 + 19 + 5) == places.size());  // the gap between the ships is no place
    walk->choose(place_at(490, 25));
    CHECK(screen.editor().in_queue(sim::kQueueFreighters));
    // The empty places of the queue are none until something is picked up.
    const std::size_t before = screen.mark_fields().places.size();
    walk->choose(place_at(300, 345));
    CHECK(screen.editor().picked() == 0);
    CHECK(screen.mark_fields().places.size() > before);
    walk->press({Key::escape});
    CHECK(screen.editor().picked() == -1);
    CHECK(walk->stack.size() == 1);
    walk->explain();  // a right click leaves the screen: this key does not
    CHECK(walk->stack.size() == 1);
    walk->choose(screen.mark_fields().places.size() - 1);  // OK
    walk->wait(1);
    REQUIRE(sent.size() == 1);
    CHECK(std::ranges::find(sent[0].items, std::int16_t{5}) != sent[0].items.end());
    CHECK(walk->stack.finished());

    walk = open(true);
    walk->point({300, 100});
    const auto& old = dynamic_cast<const ui::BuildScreen&>(*walk->stack.top());
    for (const Key k : {Key::tab, Key::down, Key::right, Key::space, Key::page_down, Key::home}) {
        walk->press_quickly(k);
    }
    CHECK_FALSE(walk->stack.marked_place());
    CHECK(old.state().hover_code == ui::BuildScreenState::kNoHover);
    CHECK_FALSE(old.editor().in_queue(5));
    CHECK(sent.size() == 1);
}

TEST_CASE("refit with keys: every ship, a design, and Classic without it (#1970)", "[ui][build][refit][mark]") {
    using ui::Key;
    auto shared_view = std::make_shared<sim::BuildScreenView>();
    shared_view->refit_ships.resize(23);
    for (sim::RefitShip& s : shared_view->refit_ships) {
        s.buildable = true;
        s.officer = -1;
        s.hull = 2;
    }
    shared_view->refit_designs[1].named = true;
    shared_view->refit_designs[3].named = true;
    shared_view->refit_designs[3].hull = 2;
    auto art = std::make_shared<ui::RefitPopupArt>();
    art->fonts = std::make_shared<render::FontSet>();
    art->cancel = {block(90, 24), block(90, 24)};
    art->notice = std::make_shared<ui::NoticeBoxArt>();
    std::vector<std::size_t> chosen;
    const auto ships = [&](bool classic) {
        return openmoo2::test::KeyWalk(std::make_unique<ui::RefitShipScreen>(shared_view, art,
                                                                             [&chosen](std::size_t ship, bool) {
                                                                                 chosen.push_back(ship);
                                                                                 return ui::Transition::pop();
                                                                             }),
                                       classic);
    };
    for (std::size_t want = 0; want < shared_view->refit_ships.size(); ++want) {
        auto walk = ships(false);
        const auto* popup = dynamic_cast<const ui::RefitShipScreen*>(walk.stack.top());
        walk.press({Key::down});
        for (std::size_t n = 0; n < want / 5; ++n) {
            walk.press({Key::down});
        }
        for (std::size_t n = 0; n < want % 5; ++n) {
            walk.press({Key::right});
        }
        CHECK(popup->state().hover == static_cast<int>(want));  // its values are shown
        walk.press({Key::enter});
        CHECK(chosen == std::vector<std::size_t>{want});
        chosen.clear();
    }
    auto walk = ships(false);
    walk.press({Key::end, Key::down});
    const auto cancel = walk.stack.marked_place();
    REQUIRE(cancel);
    CHECK(cancel->y == ui::kRefitCancelAt.y);
    walk.press({Key::enter});
    CHECK(walk.stack.finished());
    CHECK(chosen.empty());

    // The second popup begins on the design that fits.
    std::vector<int> designs;
    int design_screens = 0;
    const auto open = [&](bool classic) {
        return openmoo2::test::KeyWalk(std::make_unique<ui::RefitDesignScreen>(
                                           shared_view, art, 0,
                                           [&designs](int slot) {
                                               designs.push_back(slot);
                                               return ui::Transition::pop();
                                           },
                                           [&design_screens] {
                                               ++design_screens;
                                               return ui::Transition::pop();
                                           }),
                                       classic);
    };
    auto fits = open(false);
    fits.press({Key::down, Key::enter});
    CHECK(designs == std::vector<int>{3});
    auto line = open(false);
    line.press({Key::down, Key::down, Key::enter});
    CHECK(design_screens == 1);
    auto other = open(false);
    other.press({Key::down, Key::up, Key::enter});
    CHECK(other.stack.top()->name() == "notice-box");  // another size
    for (const auto& make : {std::function<openmoo2::test::KeyWalk(bool)>(ships), {open}}) {
        auto classic = make(true);
        classic.press({Key::tab, Key::down, Key::end, Key::space});
        CHECK_FALSE(classic.stack.marked_place());
        CHECK(classic.stack.size() == 1);
    }
    CHECK(chosen.empty());
    CHECK(designs.size() == 1);
}

TEST_CASE("build screen: the refit price is in the language chosen while the popup is open (#1920)", "[ui][build]") {
    sim::BuildScreenView v;
    v.refit_ships.resize(1);
    v.refit_ships[0].price = {748, -1, -1, -1, -1};
    v.refit_price_words = {"costs {} production", "kostet {} Produktion"};
    CHECK(ui::refit_price_line(v, 0, 0) == "costs 748 production");
    ui::set_access_look({}, Language::german);
    CHECK(ui::refit_price_line(v, 0, 0) == "kostet 748 Produktion");
    ui::set_access_look({});
}

// Looked up in the original (2026-12-28): six right clicks, a box each time.
TEST_CASE("refit popup 2: a right click explains the place and never leaves (#2058)", "[ui][build][refit]") {
    auto view = std::make_shared<sim::BuildScreenView>();
    view->refit_ships.resize(1);
    view->refit_designs[0].named = true;
    auto art = std::make_shared<ui::RefitPopupArt>();
    art->cancel.fill(std::make_shared<render::Sprite>(render::Sprite{.size = {88, 21}}));
    art->notice = std::make_shared<ui::NoticeBoxArt>();
    art->fonts = std::make_shared<render::FontSet>();
    for (const bool classic : {false, true}) {
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        stack.push(std::make_unique<ui::RefitDesignScreen>(view, art, 0, [](int) { return ui::Transition::pop(); }));
        for (const render::Point at :
             {render::Point{250, 83}, {250, 105}, {320, 215}, {318, 450}, {60, 300}, {300, 350}}) {
            CAPTURE(classic, at.x, at.y);
            ui::InputEvent e = click(at.x, at.y);
            e.button = ui::MouseButton::right;
            stack.handle(e);
            CHECK(stack.size() == (classic ? 1U : 2U));  // Classic: at the release (#2437)
            e.type = ui::InputEvent::Type::mouse_up;
            stack.handle(e);
            REQUIRE(stack.size() == 2);
            CHECK(stack.top()->name() == "titled-box");
            ui::InputEvent escape;
            escape.key = ui::Key::escape;
            stack.handle(escape);
            REQUIRE(stack.size() == 1);
            CHECK(stack.top()->name() == "refit-designs");
        }
    }
}

// Seen in the original (2026-12-29): a ship's name gets its number at the click, and a ship taken out has used one.
TEST_CASE("build screen: in Classic the number in a new ship's name counts the clicks, in the Remake the list (#2128)",
          "[ui][build]") {
    constexpr std::size_t kNameFormat = 0x2A;
    auto strings = std::make_shared<formats::StringTable>();
    strings->strings.resize(0x50);
    strings->strings[kNameFormat] = "%s %d";
    auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
    art->texts.e = strings;
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        sim::BuildScreenView v = view();
        v.queue.fill(sim::kQueueEmpty);
        v.free_ship_records = 9;
        v.ships = {{-50, false}};
        v.new_ships = {{.code = -50}};
        v.new_ships[0].design[0] = 'A';
        v.numbered_ships = true;
        v.ship_numbers[0] = 4;
        v.ships_at_click = classic;
        ui::BuildScreen screen(v, art, nullptr);
        const auto name = [&](std::size_t slot) {
            const ui::BuildQueueEditor& e = screen.editor();
            return screen.art().texts.queue_name(screen.view(), e.queue(), slot, e.made_before(static_cast<int>(slot)));
        };
        const render::Point entry = screen.layout().ships(1).at(0);
        const auto add = [&] { (void)screen.handle(click(entry.x + 5, entry.y + 5)); };
        add();
        add();
        CHECK(name(0) == "A 4");
        CHECK(name(1) == "A 5");
        (void)screen.handle(click(300, 340));  // the first one out
        (void)screen.handle(click(300, 340));
        add();
        CHECK(name(0) == (classic ? "A 5" : "A 4"));
        CHECK(name(1) == (classic ? "A 6" : "A 5"));
    }
}

// Seen in the original (2026-12-29): under the notice the picked line stays, behind it 1.31 goes on as if the ship had
// been added.
TEST_CASE("build screen: a ship that is refused ends the pick in Classic and leaves the marker of REPEAT BUILD (#2128)",
          "[ui][build]") {
    auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
    art->notice = std::make_shared<ui::NoticeBoxArt>();
    art->fonts = std::make_shared<render::FontSet>();
    constexpr std::int16_t kEnd = sim::kQueueEmpty;
    for (const bool classic : {true, false}) {
        enum class Why { full, no_yard, largest };  // no free record; a design, the largest hull class without a yard
        for (const Why why : {Why::full, Why::no_yard, Why::largest}) {
            CAPTURE(classic, static_cast<int>(why));
            sim::BuildScreenView v = view();
            v.queue = {sim::kQueueSpy, 7, kEnd, kEnd, kEnd, kEnd, kEnd};
            v.free_ship_records = why == Why::full ? 0 : 5;
            v.ships = {
                {.code = why == Why::largest ? sim::kQueueLargestHull : std::int16_t{-50}, .dim = why != Why::full}};
            const bool goes_on = classic && why != Why::largest;  // that notice alone changes nothing
            v.ships_at_click = classic;
            v.as_original = classic;
            v.lone_repeat = classic;
            ui::BuildScreen screen(v, art, nullptr);
            const render::Point entry = screen.layout().ships(1).at(0);
            (void)screen.handle(click(300, 360));
            REQUIRE(screen.editor().picked() == 1);
            const ui::Transition notice = screen.handle(click(entry.x + 5, entry.y + 5));
            REQUIRE(notice.kind == ui::Transition::Kind::push);
            CHECK(notice.next->name() == "notice-box");
            CHECK(screen.editor().picked() == 1);
            (void)screen.tick();  // the box is gone
            CHECK(screen.editor().picked() == (goes_on ? -1 : 1));
            CHECK(screen.editor().queue() == v.queue);

            ui::BuildScreen again(v, art, nullptr);
            (void)press(again, 510, 420);  // REPEAT BUILD
            REQUIRE(again.editor().repeat_mode());
            REQUIRE(again.handle(click(entry.x + 5, entry.y + 5)).kind == ui::Transition::Kind::push);
            (void)again.tick();
            CHECK(again.editor().repeat_mode() == (classic && !goes_on));
            CHECK(again.editor().queue()[2] == (classic && why == Why::no_yard ? sim::kQueueRepeat : kEnd));
        }
    }
}

TEST_CASE("build screen: CANCEL leaves the screen also when its order is refused (#2128)", "[ui][build]") {
    sim::BuildScreenView v = view();
    v.free_ship_records = 5;
    v.ships = {{sim::kQueueColonyShip, false}};
    v.ships_at_click = true;
    int sent = 0;
    ui::BuildScreen screen(v, synthetic_art(), [&](const sim::SetBuildQueue& order) -> std::optional<std::size_t> {
        ++sent;
        CHECK(order.items == v.queue);
        CHECK(order.clicks.size() == 2);
        return 0x1B0;
    });
    (void)screen.handle(click(490, 21));
    REQUIRE(screen.editor().in_queue(sim::kQueueColonyShip));
    (void)press(screen, 500, 455);  // CANCEL
    CHECK(sent == 1);
    CHECK(screen.tick().kind == ui::Transition::Kind::pop);
}

// A slow machine still works on the order when the next input comes: it must not give a second one.
TEST_CASE("build screen: after OK or CANCEL nothing is heard until the screen has closed (#2128)", "[ui][build]") {
    sim::BuildScreenView v = view();
    v.queue.fill(sim::kQueueEmpty);
    v.free_ship_records = 5;
    v.ships = {{sim::kQueueColonyShip, false}};
    v.ships_at_click = true;
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    for (const bool ok : {true, false}) {
        CAPTURE(ok);
        std::vector<sim::SetBuildQueue> sent;
        ui::BuildScreen screen(
            v, synthetic_art(),
            [&](const sim::SetBuildQueue& order) -> std::optional<std::size_t> {
                sent.push_back(order);
                return std::nullopt;
            },
            [](std::uint16_t) { return ui::Transition::stay(); });
        (void)screen.handle(click(490, 21));
        (void)press(screen, ok ? 575 : 500, 455);
        REQUIRE(sent.size() == 1);
        (void)screen.handle(escape);
        (void)screen.handle(click(300, 200, ui::MouseButton::right));
        (void)press(screen, 575, 455);
        (void)screen.handle(key('b'));
        CHECK(sent.size() == 1);
        CHECK((sent[0].items[0] == sim::kQueueColonyShip) == ok);
        CHECK(screen.tick().kind == ui::Transition::Kind::pop);
    }
}

// The line is only there with the technology, so the Remake names the yard; 1.31 says the technology is missing.
TEST_CASE("build screen: without a yard the Remake says so for the largest hull class, too (#2128)", "[ui][build]") {
    constexpr std::size_t kNoTechnology = 0x245, kNoYard = 0x237;
    auto strings = std::make_shared<formats::StringTable>();
    strings->strings.resize(0x250);
    strings->strings[kNoTechnology] = "technology";
    strings->strings[kNoYard] = "yard";
    auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
    art->texts.e = strings;
    art->notice = std::make_shared<ui::NoticeBoxArt>();
    art->fonts = std::make_shared<render::FontSet>();
    sim::BuildScreenView v = view();
    v.ships = {{sim::kQueueLargestHull, true}};
    for (const bool remake : {false, true}) {
        ui::BuildScreen screen(v, art, nullptr);
        screen.set_remake(remake);
        const ui::Transition t = screen.handle(click(490, 21));
        REQUIRE(t.kind == ui::Transition::Kind::push);
        const auto* box = dynamic_cast<const ui::NoticeBoxScreen*>(t.next.get());
        REQUIRE(box != nullptr);
        CHECK(box->text() == (remake ? "yard" : "technology"));
    }
}

namespace {

// Art with letters to be seen (every letter a dot of its own place in its cell) and made-up words by their numbers;
// it holds the ship picture 9 of the empire colour 0.
std::shared_ptr<ui::BuildScreenArt> panel_art(const std::map<std::size_t, std::string>& words) {
    auto fonts = std::make_shared<render::FontSet>();
    std::uint8_t width = 2;  // the smaller fonts are narrower
    for (render::FontFace& face : fonts->faces) {
        face.height = 7;
        face.hspace = 1;
        face.advance.fill(width++);
        for (std::size_t c = '!'; c < 127; ++c) {
            face.glyphs[c].push_back({static_cast<std::int16_t>(c % 5), static_cast<std::int16_t>(c / 5 % 7), 1});
        }
    }
    auto strings = std::make_shared<formats::StringTable>();
    strings->strings.resize(0x300);
    for (const auto& [number, text] : words) {
        strings->strings[number] = text;
    }
    auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
    art->colony = std::make_shared<ui::ColonyScreenArt>();
    art->fonts = std::move(fonts);
    art->texts.e = std::move(strings);
    art->ship_icons.emplace(ui::refit_ship_entry(0, 9), block(20, 20));
    return art;
}

// The whole picture of the screen with the pointer at `at`.
std::vector<std::uint8_t> drawn(ui::BuildScreen& screen, render::Point at) {
    screen.look_back(at);
    ui::Surface surface;
    screen.draw(surface);
    std::vector<std::uint8_t> out;
    for (std::int32_t y = 0; y < surface.height(); ++y) {
        const auto row = surface.pixels().row(y);
        out.insert(out.end(), row.begin(), row.end());
    }
    return out;
}

// How many pixels of a part of the screen two pictures do not share.
int differing(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b, const render::Rect& part) {
    int n = 0;
    for (std::int32_t y = part.y; y < part.y + part.h; ++y) {
        for (std::int32_t x = part.x; x < part.x + part.w; ++x) {
            const auto at = static_cast<std::size_t>(y * 640 + x);
            n += a[at] != b[at] ? 1 : 0;
        }
    }
    return n;
}

}  // namespace

// Seen in the original (2026-12-29): the line of the largest hull class shows the design in its slot like any other.
TEST_CASE("build screen: the panel tells about the largest hull class as about a design (#2346)", "[ui][build]") {
    constexpr std::size_t kCost = 0xF2, kTime = 0xD3, kLargest = 0x10F;
    const auto art = panel_art({{kCost, "C %d"}, {kTime, "T %d"}, {kLargest, "Qf"}});
    art->texts.support.colony = "Qf";
    sim::BuildScreenView v = view();
    v.queue.fill(sim::kQueueEmpty);
    v.free_ship_records = 5;
    v.ships = {{-50, false}, {sim::kQueueLargestHull, false}, {sim::kQueueColonyShip, false}};
    v.design_names[0] = "Qf";
    v.refit_designs[0].named = true;
    v.refit_designs[0].name = "Qf";
    v.refit_designs[0].record[0] = 'Q';
    v.refit_designs[0].record[1] = 'f';
    v.refit_designs[0].record[0x5C] = 9;
    v.new_ships = {{.code = sim::kQueueLargestHull, .picture = 9, .design = v.refit_designs[0].record},
                   {.code = sim::kQueueColonyShip, .picture = 9, .design = v.refit_designs[0].record}};
    v.facts = {{.code = -50, .cost = 345}, {.code = sim::kQueueLargestHull, .cost = 345}};
    const auto line = [](const ui::BuildScreen& screen, std::size_t row) {
        const render::Point at = screen.layout().ships(3).at(row);
        return render::Point{at.x + 5, at.y + 5};
    };
    constexpr render::Rect kPicture{204, 10, 80, 90}, kPanel{204, 10, 260, 290};
    for (const bool from_slot : {true, false}) {
        CAPTURE(from_slot);
        v.largest_from_slot = from_slot;
        ui::BuildScreen screen(v, art, nullptr);
        const auto nothing = drawn(screen, {400, 250});
        const auto design = drawn(screen, line(screen, 0));
        CHECK(differing(drawn(screen, line(screen, 1)), design, kPanel) == 0);
        CHECK(differing(design, nothing, kPicture) == 400);  // the ship
    }
    // A colony ship clicked before stands in the slot (1.31): the panel tells about that one, its price too.
    v.facts.push_back({.code = sim::kQueueColonyShip, .cost = 500});
    for (const bool from_slot : {true, false}) {
        CAPTURE(from_slot);
        v.largest_from_slot = from_slot;
        v.facts[0].cost = from_slot ? 500 : 345;
        ui::BuildScreen screen(v, art, nullptr);
        (void)screen.handle(click(line(screen, 2).x, line(screen, 2).y));
        REQUIRE(screen.editor().in_queue(sim::kQueueColonyShip));
        const auto design = drawn(screen, line(screen, 0));
        CHECK(differing(drawn(screen, line(screen, 1)), design, kPanel) == 0);
    }
    // With a name of its own: 1.31 prints it over the name of the class, the repaired screen names the class only.
    art->texts.support.colony = "Xy";
    for (const bool from_slot : {true, false}) {
        CAPTURE(from_slot);
        v.largest_from_slot = from_slot;
        ui::BuildScreen screen(v, art, nullptr);
        (void)screen.handle(click(line(screen, 2).x, line(screen, 2).y));
        const auto design = drawn(screen, line(screen, 0));
        constexpr render::Rect kTitle{300, 15, 160, 20};
        CHECK((differing(drawn(screen, line(screen, 1)), design, kTitle) > 0) == from_slot);
    }
    // A mod's name for that ship stands there in place of the data's, over the name of the class as before (#2769).
    v.largest_from_slot = true;
    const auto title = [&] {
        ui::BuildScreen screen(v, art, nullptr);
        (void)screen.handle(click(line(screen, 2).x, line(screen, 2).y));
        return drawn(screen, line(screen, 1));
    };
    constexpr render::Rect kTitle{300, 15, 160, 20};
    const auto data = title();
    art->texts.queued.own.colony = "Zz";
    const auto own = title();
    CHECK(differing(own, data, kTitle) > 0);
    art->texts.queued = {};
    art->texts.support.colony = "Zz";
    CHECK(differing(own, title(), kTitle) == 0);
}

// A mod's name may be wider than the panel even in the smallest letters: it ends at the edge (#2769).
TEST_CASE("build screen: a name of a mod that is too wide ends at the edge", "[ui][build][names]") {
    const auto art = panel_art({});
    sim::BuildScreenView v = view();
    v.queue.fill(sim::kQueueEmpty);
    v.queue[0] = 5;
    v.ships = {{sim::kQueueColonyShip, false}};
    v.building_ids = {5};
    const auto shown = [&](std::size_t letters) {
        art->texts.queued.own.colony = std::string(letters, 'M');
        auto tech = std::make_shared<std::vector<std::string>>(400);
        (*tech)[sim::kBuildingNameBase + 5] = std::string(letters, 'M');
        art->texts.tech = tech;
        ui::BuildScreen screen(v, art, nullptr);
        const render::Point at = screen.layout().ships(1).at(0);
        return drawn(screen, {at.x + 5, at.y + 5});
    };
    const auto few = shown(3), many = shown(60);
    const ui::BuildLayout layout;
    const auto beyond = [](const auto& list) {
        const render::Point at = list.at(0);
        return render::Rect{at.x + list.width + 2, at.y - 2, 12, 24};
    };
    constexpr render::Rect kTitle{ui::kBuildPanelX, ui::kBuildPanelTop, ui::kBuildPanelTitleWidth, 12};
    constexpr render::Rect kBehind{ui::kBuildPanelX + ui::kBuildPanelTitleWidth + 2, ui::kBuildPanelTop, 14, 12};
    CHECK(differing(few, many, kTitle) > 0);
    CHECK(differing(few, many, kBehind) == 0);
    CHECK(differing(few, many, beyond(layout.ships(1))) == 0);
}

// Seen in the original (2026-12-29, Spanish data): the name of the transport runs into the frame.
TEST_CASE("build screen: Classic squeezes only the titles the original squeezes (#2423)", "[ui][build]") {
    constexpr std::size_t kTransport = 0x21E, kOutpost = 0x195, kFreighters = 0x12D, kSpy = 0x1EC;
    const std::string wide(26, 'M');  // 182 pixels, squeezed 156
    const auto art = panel_art({{kTransport, wide}, {kOutpost, wide}, {kFreighters, wide}, {kSpy, wide}});
    art->texts.support.outpost = wide;
    sim::BuildScreenView v = view();
    v.queue.fill(sim::kQueueEmpty);
    v.queue[0] = 5;  // a short name
    v.queue[1] = sim::kQueueOutpostShip;
    v.new_ships = {{.code = sim::kQueueOutpostShip}};
    v.ships = {{sim::kQueueTransport, false},
               {sim::kQueueOutpostShip, false},
               {-50, false},
               {sim::kQueueFreighters, false},
               {sim::kQueueSpy, false}};
    v.design_names[0] = wide;
    constexpr render::Rect kBeyond{ui::kBuildPanelX + ui::kBuildPanelTitleWidth + 4, ui::kBuildPanelTop, 14, 8};
    for (const bool classic : {true, false}) {
        v.as_original = classic;
        ui::BuildScreen screen(v, art, nullptr);
        const auto nothing = drawn(screen, {400, 250});
        // The same ship as an item of the list is a ship like any other.
        CHECK((differing(drawn(screen, {300, 365}), nothing, kBeyond) > 0) == classic);
        for (std::size_t row = 0; row < v.ships.size(); ++row) {
            CAPTURE(classic, row);
            const render::Point at = screen.layout().ships(v.ships.size()).at(row);
            const bool runs_on = differing(drawn(screen, {at.x + 5, at.y + 5}), nothing, kBeyond) > 0;
            CHECK(runs_on == (classic && row != 1));  // the outpost ship's is squeezed there, too
        }
    }
}

// Seen in the original (2026-12-29).
TEST_CASE("build screen: a repeat marker has no price, its name stands in the place of the picture (#2347)",
          "[ui][build]") {
    constexpr std::size_t kCost = 0xF2, kTime = 0xD3, kMarker = 0x88, kFormat = 0x54, kWords = 0xF3, kSpecial = 0x1EA;
    std::map<std::size_t, std::string> words{{kCost, "C %d"},     {kTime, "T %d"}, {kMarker, "RR"},
                                             {kFormat, "%s: %s"}, {kWords, "W"},   {kSpecial, "S"}};
    sim::BuildScreenView v = view();
    v.queue.fill(sim::kQueueEmpty);
    v.queue[0] = sim::kQueueSpy;
    v.queue[1] = sim::kQueueRepeat;
    const auto shown = [&](render::Point at) {
        ui::BuildScreen screen(v, panel_art(words), nullptr);
        return drawn(screen, at);
    };
    constexpr render::Point kMarkerLine{300, 365}, kSpyLine{300, 345};
    constexpr render::Rect kPicture{204, 10, 80, 90}, kLines{300, 40, 160, 60};
    const auto marker = shown(kMarkerLine);
    CHECK(differing(marker, shown(kSpyLine), kPicture) > 0);
    words[kCost] = "other %d";
    words[kTime] = "words %d";
    CHECK(differing(marker, shown(kMarkerLine), kLines) == 0);  // neither a price nor a time
    words[kSpecial] = "Z";
    CHECK(differing(marker, shown(kMarkerLine), kLines) > 0);
}

// Seen in the original (2026-12-29): it looks for the line under the pointer only after the keys.
TEST_CASE("build screen: under a box opened by a key the panel tells about the first item (#2348)", "[ui][build]") {
    sim::BuildScreenView v = view();
    v.queue.fill(sim::kQueueEmpty);
    v.queue[0] = -107;
    v.queue[1] = sim::kQueueHousing;
    v.queue_ships = {{.code = -107, .refit = true}};
    v.ships = {{sim::kQueueFreighters, false}, {-50, true}};
    v.design_buttons = true;
    auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
    art->confirm = std::make_shared<ui::ConfirmBoxArt>();
    art->notice = std::make_shared<ui::NoticeBoxArt>();
    art->fonts = std::make_shared<render::FontSet>();
    bool asks = true;
    ui::BuildScreen screen(v, art, nullptr, [&](std::uint16_t) {
        return asks ? ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(art->notice, art->fonts, "x"))
                    : ui::Transition::stay();
    });
    constexpr render::Point kSecond{300, 365};
    for (const char pressed : {'b', 'r'}) {  // BUY; REFIT without its technologies
        CAPTURE(pressed);
        screen.look_back(kSecond);
        REQUIRE(screen.state().queue_slot == 1);
        REQUIRE(screen.handle(key(pressed)).kind == ui::Transition::Kind::push);
        CHECK(screen.state().hover_code == ui::BuildScreenState::kNoHover);
        CHECK(screen.state().queue_slot == -1);
        screen.look_back(kSecond);  // the box is gone
        CHECK(screen.state().hover_code == sim::kQueueHousing);
    }
    asks = false;  // no box: the line stays pointed at
    REQUIRE(screen.handle(key('b')).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().hover_code == sim::kQueueHousing);
    // The notice of a click belongs to the line that was clicked.
    const render::Point design = screen.layout().ships(2).at(1);
    screen.look_back({design.x + 5, design.y + 5});
    REQUIRE(screen.handle(click(design.x + 5, design.y + 5)).kind == ui::Transition::Kind::push);
    CHECK(screen.state().hover_code == -50);
}

// Seen in the original (2026-12-29): the mode ends with the notice, its pointer stays.
TEST_CASE("build screen: without a free record Classic keeps the pointer of REPEAT BUILD (#2348)", "[ui][build]") {
    constexpr int kAsks = 16;
    constexpr render::Point kAnywhere{400, 250};
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        sim::BuildScreenView v = view();
        v.queue[1] = 7;
        v.free_ship_records = 0;
        v.ships = {{-50, false}, {sim::kQueueFreighters, false}};
        v.as_original = classic;
        ui::BuildScreen screen(v, synthetic_art(), nullptr);
        const auto ship = [&](std::size_t row) {
            const render::Point at = screen.layout().ships(2).at(row);
            (void)screen.handle(click(at.x + 5, at.y + 5));
            (void)screen.tick();
        };
        const auto pointer = [&] { return screen.pointer_cursor(kAnywhere); };
        ship(0);
        CHECK(pointer() == ui::kPointerNormal);  // without the mode there is nothing to keep
        const auto refused = [&] {
            (void)screen.handle(key('e'));  // REPEAT BUILD
            REQUIRE(pointer() == kAsks);
            ship(0);
            REQUIRE_FALSE(screen.editor().repeat_mode());
            CHECK(pointer() == (classic ? kAsks : ui::kPointerNormal));
        };
        refused();
        ship(0);
        ship(1);
        CHECK(pointer() == (classic ? kAsks : ui::kPointerNormal));  // neither a notice nor a new item ends it
        (void)screen.handle(click(300, 360));                        // a line of the list does
        (void)screen.handle(click(300, 360));
        CHECK(pointer() == ui::kPointerNormal);
        refused();
        (void)screen.handle(key('e'));
        ship(1);  // the mode ends as it should
        CHECK(pointer() == ui::kPointerNormal);
        // With a picked line the original puts it down, and the pointer with it.
        (void)screen.handle(click(300, 340));
        (void)screen.handle(key('e'));
        ship(0);
        CHECK(pointer() == ui::kPointerNormal);
    }
}

// Seen in the original (2026-12-29): the notice about the bought item ends the pointer behind a click in the building
// list, not behind one on its line of the queue; REFIT ends it, too.
TEST_CASE("build screen: what else ends the kept pointer of REPEAT BUILD in Classic (#2348)", "[ui][build]") {
    enum class By { building, line, refit };
    for (const By by : {By::building, By::line, By::refit}) {
        CAPTURE(static_cast<int>(by));
        sim::BuildScreenView v = view();
        v.queue.fill(sim::kQueueEmpty);
        v.queue[0] = 5;
        v.bought = 40;
        v.ships = {{-50, false}};
        v.as_original = true;
        v.design_buttons = true;
        v.refit_known = true;
        auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
        art->refit_popups = std::make_shared<ui::RefitPopupArt>();
        ui::BuildScreen screen(v, art, nullptr);
        const auto at = [](render::Point p) { return click(p.x + 5, p.y + 5); };
        (void)screen.handle(key('e'));
        (void)screen.handle(at(screen.layout().ships(1).at(0)));
        REQUIRE(screen.pointer_cursor({400, 250}) == 16);
        if (by == By::building) {
            (void)screen.handle(at(screen.layout().buildings(4).at(2)));  // behind trade goods and housing
        } else if (by == By::line) {
            (void)screen.handle(click(300, 340));
        } else {
            (void)screen.handle(key('r'));
        }
        REQUIRE(screen.editor().in_queue(5));
        CHECK(screen.pointer_cursor({400, 250}) == (by == By::line ? 16 : ui::kPointerNormal));
    }
}

// Seen in the original (2026-12-29): with seven items the list is "full" for a ship without a record or a yard, too.
TEST_CASE("build screen: a full list is told before every other refusal (#2423)", "[ui][build]") {
    for (const bool classic : {true, false}) {
        for (const bool dim : {true, false}) {
            CAPTURE(classic, dim);
            sim::BuildScreenView v = view();
            v.queue.fill(sim::kQueueSpy);
            v.free_ship_records = 0;
            v.ships = {{-50, dim}};
            v.ships_at_click = classic;
            ui::BuildQueueEditor editor(v);
            editor.start_repeat();
            CHECK(editor.click_ship(-50) == ui::BuildNotice::queue_full);
            CHECK_FALSE(editor.repeat_mode());
            CHECK(editor.queue() == v.queue);
        }
    }
}

// Read in the original (0xB2542): the refit is added in the next pass, before the line under the pointer is looked for.
TEST_CASE("build screen: the notice about a refit without room is over the panel of the first item (#2423)",
          "[ui][build][refit]") {
    auto art = std::make_shared<ui::BuildScreenArt>(*synthetic_art());
    art->notice = std::make_shared<ui::NoticeBoxArt>();
    art->fonts = std::make_shared<render::FontSet>();
    ui::BuildScreen screen(view(), art, nullptr);
    screen.tell_refused(0x189);
    const render::Point building = screen.layout().buildings(4).at(2);
    screen.look_back({building.x + 5, building.y + 5});  // the popup is gone
    REQUIRE(screen.state().hover_code == 5);
    REQUIRE(screen.tick().kind == ui::Transition::Kind::push);
    CHECK(screen.state().hover_code == ui::BuildScreenState::kNoHover);
    CHECK(screen.state().queue_slot == -1);
}

TEST_CASE("build screen: a new ship is called as the texts of the data say, the largest one by its class (#2423)",
          "[ui][build]") {
    constexpr std::size_t kLargestClass = 547;
    ui::BuildScreenTexts texts;
    texts.support = {.colony = "C", .outpost = "O", .transport = "T"};
    auto tech = std::make_shared<std::vector<std::string>>(600, "list");
    (*tech)[kLargestClass] = "Own Name";  // of a mod: the list is for the screen, no record gets a name of it (#2490)
    texts.tech = tech;
    texts.largest_class = "Largest";
    const auto name = [&](std::int16_t code) { return texts.record_name({.code = code}); };
    CHECK(name(sim::kQueueColonyShip) == "C");
    CHECK(name(sim::kQueueOutpostShip) == "O");
    CHECK(name(sim::kQueueTransport) == "T");
    CHECK(name(sim::kQueueLargestHull) == "Largest");  // the view's own simple design has no name
    sim::QueueShip named{.code = sim::kQueueLargestHull};
    named.design[0] = 'W';
    CHECK(texts.record_name(named) == "W");
}

// Seen in the original (2026-12-29): after BUY and NO the picked line under the pointer still offers to be deleted.
TEST_CASE("build screen: after BUY the line under the resting pointer has its new code (#2348)", "[ui][build]") {
    sim::BuildScreenView v = view();
    v.queue.fill(sim::kQueueEmpty);
    v.queue[0] = 5;
    v.queue[1] = -50;
    ui::BuildScreen screen(v, synthetic_art(), nullptr);
    screen.look_back({300, 365});
    REQUIRE(screen.state().hover_code == -50);
    v.queue[1] = -107;  // BUY has ordered the ship: it is record 7
    screen.bought(v, synthetic_art());
    CHECK(screen.state().hover_code == -107);
    CHECK(screen.state().queue_slot == 1);
}

TEST_CASE("build screen: BUY keeps the line of the largest hull class bright behind a colony ship (#2346)",
          "[ui][build]") {
    sim::BuildScreenView v = view();
    v.queue.fill(sim::kQueueEmpty);
    v.free_ship_records = 5;
    v.largest_from_slot = true;
    v.ships = {{sim::kQueueColonyShip, false}, {sim::kQueueLargestHull, true}};
    v.new_ships = {{.code = sim::kQueueLargestHull}};
    ui::BuildScreen screen(v, synthetic_art(), nullptr);
    const auto dim = [&] { return screen.view().ships[1].dim; };
    screen.bought(v, synthetic_art());
    CHECK(dim());
    (void)screen.handle(click(490, 21));
    REQUIRE_FALSE(dim());
    screen.bought(v, synthetic_art());
    CHECK_FALSE(dim());
}

// By the kind of its field; not looked at (#2437).
TEST_CASE("refit popup 1: Classic's bar takes a held button", "[ui][build][refit][classic][clicks]") {
    auto view = std::make_shared<sim::BuildScreenView>();
    view->refit_ships.resize(60);
    openmoo2::test::bar_takes_hold("bar",
                                   [&view](ui::ScreenStack& stack) {
                                       auto made = std::make_unique<ui::RefitShipScreen>(
                                           view, std::make_shared<ui::RefitPopupArt>(),
                                           [](std::size_t, bool) { return ui::Transition::pop(); });
                                       const ui::RefitShipScreen& s = *made;
                                       stack.push(std::move(made));
                                       return [&s] { return std::to_string(s.state().first); };
                                   },
                                   {5, 470}, {ui::kRefitBarField.x + 5, ui::kRefitBarField.y + 300});
}

TEST_CASE("build screen: its boxes go with the middle panel when the window changes its size (#2574)",
          "[ui][build][refit][wide]") {
    sim::BuildScreenView v = view();
    v.design_buttons = true;
    v.refit_known = true;
    v.refit_ships.push_back({.ship = 7, .name = "Old", .hull = 1});
    auto art = std::const_pointer_cast<ui::BuildScreenArt>(synthetic_art());
    art->refit = block(62, 19);
    art->refit_popups = std::make_shared<ui::RefitPopupArt>();
    ui::BuildScreen screen(v, art, [](const sim::SetBuildQueue&) { return std::optional<std::size_t>{}; });
    const ui::Transition popup = press(screen, 500, 385);
    REQUIRE(popup.next);
    ui::NoticeBoxScreen notice(std::make_shared<ui::NoticeBoxArt>(), nullptr, "text");
    popup.next->share_frame_place(notice);  // a box over that box
    for (const std::int32_t width : {640, 1280, 854, 1138, 640}) {
        CAPTURE(width);
        const std::int32_t place = ui::frame_left(width, ui::BuildLayout::for_width(width).box_shift());
        popup.next->set_canvas({width, 480});
        CHECK(popup.next->frame_x() == place);
        notice.set_canvas({width, 480});
        CHECK(notice.frame_x() == place);
    }
}
