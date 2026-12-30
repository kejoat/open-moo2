// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The field list of a research branch and the advisor form of the research dialog with synthetic data
// (research_fixture.hpp). Data-gated comparison with captures: research_screen_data_test.cpp.
#include "openmoo2/ui/research_list.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <memory>
#include <utility>
#include <vector>

#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/research_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "research_fixture.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// A group of the research list.
sim::ResearchListGroup group_of(std::uint8_t field, std::size_t entries, sim::ResearchListState state) {
    sim::ResearchListGroup g;
    g.field = field;
    g.state = state;
    for (std::size_t i = 0; i < entries; ++i) {
        g.entries.push_back({static_cast<std::uint16_t>(field + i), state});
    }
    return g;
}

// Branch 3 at screen position 0 with six fields of four apps (two pages), nothing anywhere else.
struct Dialog {
    content::DataFiles files;
    ui::Assets assets;
    sim::ResearchBoxView view;
    std::shared_ptr<const ui::ResearchBoxArt> art;
    Dialog(const std::string& name, ui::ResearchMode mode) : files(test::make_research_data(name)), assets(files) {
        view.columns = {3, 2, 1, 4, 5, 6, 7, 8};
        for (std::size_t i = 0; i < 6; ++i) {
            view.lists[0].push_back(group_of(static_cast<std::uint8_t>(10 + i), 4,
                                             i == 0 ? sim::ResearchListState::target : sim::ResearchListState::open));
        }
        sim::ResearchSlot& slot = view.slots[0];
        slot.present = true;
        slot.field = 10;
        slot.lines = {{10, false, false}};
        auto a = mode == ui::ResearchMode::advisor ? ui::load_research_advisor_art(assets, view, 0)
                                                   : ui::load_research_box_art(assets, view);
        INFO((a ? std::string{} : a.error()));
        REQUIRE(a);
        art = *a;
    }
};

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    return e;
}
// Click on the research box, and ticks to let it react.
void click(ui::ResearchBoxScreen& screen, render::Point at) {
    (void)screen.handle(mouse(ui::InputEvent::Type::mouse_down, at));
    (void)screen.handle(mouse(ui::InputEvent::Type::mouse_up, at));
}
void wait(ui::ResearchBoxScreen& screen, int ticks) {
    for (int i = 0; i < ticks; ++i) {
        (void)screen.tick();
    }
}

}  // namespace

TEST_CASE("research list: texts and pages", "[ui][research]") {
    const Dialog d("research-list-pages", ui::ResearchMode::box);
    const ui::ResearchListArt& list = d.art->lists[0];
    CHECK(list.title == "B3 LIST");
    REQUIRE(list.groups.size() == 6);
    CHECK(list.groups[0].title == "F10");
    CHECK(list.groups[0].entries[1].text == "^A11");
    // Groups of 87 rows from row 73; what would end below row 424 goes to the next page.
    CHECK(list.groups[0].y == 73);
    CHECK(list.groups[3].y == 73 + 3 * 87);
    CHECK(list.groups[3].page == 0);
    CHECK(list.groups[4].page == 1);
    CHECK(list.groups[4].y == 73);
    CHECK(list.pages == 2);
    ui::ResearchListState state;
    CHECK_FALSE(ui::research_list_entry_at(list, ui::ResearchMode::box, state, {300, 72}));
    CHECK(ui::research_list_entry_at(list, ui::ResearchMode::box, state, {301, 73}) ==
          std::pair<std::size_t, std::size_t>{0, 0});
    CHECK(ui::research_list_entry_at(list, ui::ResearchMode::box, state, {514, 73 + 34}) ==
          std::pair<std::size_t, std::size_t>{0, 1});
    CHECK_FALSE(ui::research_list_entry_at(list, ui::ResearchMode::box, state, {515, 73 + 34}));
    state.page = 1;
    CHECK(ui::research_list_entry_at(list, ui::ResearchMode::box, state, {301, 73}) ==
          std::pair<std::size_t, std::size_t>{4, 0});
}

TEST_CASE("research list: a header click opens it, arrows turn pages, a click outside closes it", "[ui][research]") {
    const Dialog d("research-list-input", ui::ResearchMode::box);
    ui::ResearchBoxScreen screen(d.art, d.view);
    const render::Point header{102, 31};
    (void)screen.handle(mouse(ui::InputEvent::Type::mouse_down, header));
    REQUIRE(screen.state().header_pressed == std::size_t{0});
    CHECK(screen.click_sound(header) == ui::ClickSound::button);
    CHECK(screen.click_sound({102, 60}) == ui::ClickSound::none);  // a field of research
    ui::Surface surface;
    screen.draw(surface);
    CHECK(surface.pixels().at(header) == 50);                               // the pressed picture
    (void)screen.handle(mouse(ui::InputEvent::Type::mouse_up, {102, 60}));  // let go beside it
    CHECK_FALSE(screen.state().header_pressed);
    CHECK_FALSE(screen.state().list);
    click(screen, header);
    REQUIRE(screen.state().list);
    CHECK(screen.state().header_pressed == std::size_t{0});
    screen.draw(surface);
    CHECK(surface.pixels().at({285, 36}) == 33);  // the list box over the right half
    CHECK(surface.pixels().at({286, 36}) == 0);
    CHECK(surface.pixels().at({532, 77}) == 71);
    CHECK(surface.pixels().at({533, 398}) == 72);
    CHECK(screen.click_sound({533, 398}) == ui::ClickSound::button);
    CHECK(screen.click_sound({300, 300}) == ui::ClickSound::none);  // recorded in the original, 2026-12-26 (#1402)
    // The up arrow does nothing on the first page, a line neither.
    click(screen, {534, 80});
    click(screen, {320, 80});
    CHECK(screen.state().list->page == 0);
    CHECK(screen.state().list->hover);
    (void)screen.handle(mouse(ui::InputEvent::Type::mouse_down, {534, 400}));
    screen.draw(surface);
    CHECK(surface.pixels().at({533, 398}) == 82);
    (void)screen.handle(mouse(ui::InputEvent::Type::mouse_up, {534, 400}));
    CHECK(screen.state().list->page == 1);
    click(screen, {534, 400});
    CHECK(screen.state().list->page == 1);
    click(screen, {534, 80});
    CHECK(screen.state().list->page == 0);
    // Anywhere else: RETURN is shown pressed for a moment, then the dialog is back.
    click(screen, {20, 20});
    REQUIRE(screen.state().list);
    screen.draw(surface);
    CHECK(surface.pixels().at({472, 434}) == 80);
    wait(screen, 13);
    CHECK_FALSE(screen.state().list);
    CHECK_FALSE(screen.state().header_pressed);
    // Escape closes the list first, then the box.
    click(screen, header);
    ui::InputEvent esc;
    esc.key = ui::Key::escape;
    CHECK(screen.handle(esc).kind == ui::Transition::Kind::stay);
    wait(screen, 13);
    CHECK_FALSE(screen.state().list);
    CHECK(screen.handle(esc).kind == ui::Transition::Kind::pop);
}

TEST_CASE("research box: a right click on a technology opens its help (#274)", "[ui][research]") {
    const auto right = [](render::Point at) {
        ui::InputEvent e = mouse(ui::InputEvent::Type::mouse_down, at);
        e.button = ui::MouseButton::right;
        return e;
    };
    Dialog d("research-help", ui::ResearchMode::box);
    d.view.slots[0].cost = 80;
    CHECK_FALSE(ui::ResearchBoxScreen(d.art, d.view).handle(right({200, 75})).next);  // no help in the data
    auto art = std::make_shared<ui::ResearchBoxArt>(*d.art);
    auto help = std::make_shared<ui::ResearchHelpArt>();
    help->texts = {{10, {.title = "Ten", .text = "A"}}, {11, {.title = "Eleven", .text = "B"}}};
    art->help = help;
    art->lists[0].groups[0].cost = 250;
    ui::ResearchBoxScreen screen(art, d.view);

    // Anywhere in the slot: the help of its current line with the cost of the whole project.
    ui::Transition t = screen.handle(right({200, 75}));
    REQUIRE(t.kind == ui::Transition::Kind::push);
    const auto& box = dynamic_cast<const ui::ResearchHelpBox&>(*t.next);
    CHECK(box.app() == 10);
    CHECK(box.cost() == 80);
    CHECK_FALSE(box.opaque());
    CHECK(t.next->handle(mouse(ui::InputEvent::Type::mouse_move, {1, 1})).kind == ui::Transition::Kind::stay);
    CHECK(t.next->handle(mouse(ui::InputEvent::Type::mouse_down, {1, 1})).kind == ui::Transition::Kind::pop);
    ui::InputEvent esc;
    esc.key = ui::Key::escape;
    CHECK(t.next->handle(esc).kind == ui::Transition::Kind::pop);

    // The field list: the entry gets the mark while its help is open; a technology without a help text stays silent.
    click(screen, {102, 31});
    REQUIRE(screen.state().list);
    std::optional<std::uint16_t> second;
    for (std::int32_t y = 60; y < 200 && second != std::uint16_t{11}; ++y) {
        t = screen.handle(right({320, y}));
        if (t.next) {
            second = dynamic_cast<const ui::ResearchHelpBox&>(*t.next).app();
            CHECK(dynamic_cast<const ui::ResearchHelpBox&>(*t.next).cost() == 250);
            CHECK(screen.state().list->marked);
        }
    }
    CHECK(second == std::uint16_t{11});
    (void)screen.tick();
    CHECK_FALSE(screen.state().list->marked);
    CHECK_FALSE(screen.handle(right({20, 20})).next);
    CHECK(screen.state().list);  // a right click beside the list does not close it
}

TEST_CASE("research list: Shift + Enter explains an entry, Enter does nothing there (#2561)", "[ui][research][mark]") {
    using ui::Key;
    Dialog d("research-list-keys", ui::ResearchMode::box);
    auto art = std::make_shared<ui::ResearchBoxArt>(*d.art);
    auto help = std::make_shared<ui::ResearchHelpArt>();
    help->texts = {{10, {.title = "Ten", .text = "A"}}, {11, {.title = "Eleven", .text = "B"}}};
    art->help = help;
    auto made = std::make_unique<ui::ResearchBoxScreen>(art, d.view);
    const auto& screen = *made;
    openmoo2::test::KeyWalk walk(std::move(made));
    walk.choose(0);  // the head of the first column
    REQUIRE(screen.state().list);
    const auto entries = [&] {
        return ui::research_list_fields(art->lists[0], ui::ResearchMode::box, *screen.state().list);
    };
    // Every entry has its own field, and the arrow for the next page comes before them.
    const auto shown = entries();
    REQUIRE(shown.size() >= 4);
    std::vector<std::pair<std::size_t, std::size_t>> met;
    for (const render::Rect& r : shown) {
        const auto at = ui::research_list_entry_at(art->lists[0], ui::ResearchMode::box, *screen.state().list,
                                                   {r.x + r.w / 2, r.y + r.h / 2});
        REQUIRE(at);
        met.push_back(*at);
    }
    CHECK(std::ranges::adjacent_find(met) == met.end());
    CHECK(std::ranges::is_sorted(met));
    CHECK(screen.mark_fields().places.size() == shown.size() + 1);
    CHECK(openmoo2::test::arrows_reach_all(screen.mark_fields()));
    for (const std::uint16_t app : {std::uint16_t{10}, std::uint16_t{11}}) {
        walk.go_to(app - 9U);
        walk.explain();
        REQUIRE(walk.stack.size() == 2);
        CHECK(dynamic_cast<const ui::ResearchHelpBox&>(*walk.stack.top()).app() == app);
        walk.press({Key::escape});
        REQUIRE(walk.stack.size() == 1);
    }
    walk.press({Key::enter});
    REQUIRE(screen.state().list);
    CHECK(screen.state().list->page == 0);
    // The mouse takes the light away: the next key only brings it back.
    walk.point({5, 5});
    walk.explain();
    CHECK(walk.stack.size() == 1);
    walk.explain();
    CHECK(walk.stack.size() == 2);
    walk.press({Key::escape});
    REQUIRE(walk.stack.size() == 1);
    // The other page has entries of its own; there the arrow back comes first.
    walk.press({Key::page_down});
    REQUIRE(screen.state().list->page == 1);
    CHECK(screen.marked() == 0);
    CHECK(screen.mark_fields().places.size() == entries().size() + 1);
}

TEST_CASE("research advisor: the dialog stands beside the scientist and wants an answer", "[ui][research]") {
    const Dialog d("research-advisor", ui::ResearchMode::advisor);
    ui::ResearchBoxScreen screen(d.art, d.view);
    CHECK(screen.name() == "research-advisor");
    CHECK(screen.opaque());
    ui::Surface surface;
    surface.fill(99);
    screen.draw(surface);
    CHECK(surface.pixels().at({0, 0}) == 34);
    CHECK(surface.pixels().at({100, 100}) == 0);
    CHECK(surface.pixels().at({161, 5}) == 32);
    CHECK(surface.pixels().at({182, 30}) == 40);  // the first header, 81 columns further right than in the box
    CHECK(surface.palette()[10].r == 11);
    CHECK(surface.palette()[240].r == 7);
    CHECK(surface.palette()[250].r == 14);
    ui::InputEvent esc;
    esc.key = ui::Key::escape;
    CHECK(screen.handle(esc).kind == ui::Transition::Kind::stay);
    click(screen, {300, 460});  // where the box has its cancel button
    CHECK_FALSE(screen.state().cancel_pressed);
    std::uint16_t app = 0;
    screen.set_pick_handler([&](std::uint8_t, std::uint16_t a) {
        app = a;
        return ui::Transition::pop();
    });
    click(screen, {200, 60});
    wait(screen, 39);
    CHECK(app == 10);
    // Without anything to choose it closes by itself.
    ui::ResearchBoxScreen empty(d.art, sim::ResearchBoxView{});
    CHECK(empty.tick().kind == ui::Transition::Kind::pop);
}

TEST_CASE("research box: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][research][speed]") {
    const Dialog d("research-speed", ui::ResearchMode::box);
    speed_test::check_screen_speed([&d] { return std::make_unique<ui::ResearchBoxScreen>(d.art, d.view); });
}

TEST_CASE("lost press: research box, its list and the advisor (#1507)", "[ui][lost-press]") {
    const Dialog box("research-lost-box", ui::ResearchMode::box);
    for (const bool list : {false, true}) {
        INFO("list open " << list);
        lost_press::check<ui::ResearchBoxScreen>(
            [&] {
                auto out = std::make_unique<ui::ResearchBoxScreen>(box.art, box.view);
                if (list) {
                    click(*out, {102, 31});
                    REQUIRE(out->state().list.has_value());
                }
                return out;
            },
            {.points = {{102, 31}}});
    }
}

TEST_CASE("research advisor: the second half of a double click chooses nothing", "[ui][research]") {
    const Dialog d("research-double", ui::ResearchMode::advisor);
    struct Below final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "below"; }
        ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
        void draw(ui::Surface& s) override { s.fill(0); }
    };
    std::uint16_t app = 0;
    ui::ScreenStack stack;
    stack.push(std::make_unique<Below>());
    const auto click_as = [&stack](render::Point at, int clicks) {
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e = mouse(type, at);
            e.clicks = clicks;
            stack.handle(e);
        }
        for (int i = 0; i < 80; ++i) {
            stack.tick();
        }
    };
    click_as({200, 60}, 1);  // what opened the advisor
    auto screen = std::make_unique<ui::ResearchBoxScreen>(d.art, d.view);
    screen->set_pick_handler([&app](std::uint8_t, std::uint16_t a) {
        app = a;
        return ui::Transition::pop();
    });
    stack.push(std::move(screen));
    click_as({200, 60}, 2);
    CHECK(app == 0);
    click_as({200, 60}, 1);
    CHECK(app == 10);
}

TEST_CASE("research advisor: a field takes the click as soon as the list is closed (#2479)", "[ui][research]") {
    const Dialog d("research-after-list", ui::ResearchMode::advisor);
    const bool by_escape = GENERATE(false, true);
    CAPTURE(by_escape);
    std::uint16_t app = 0;
    auto made = std::make_unique<ui::ResearchBoxScreen>(d.art, d.view);
    made->set_pick_handler([&app](std::uint8_t, std::uint16_t a) {
        app = a;
        return ui::Transition::stay();
    });
    const ui::ResearchBoxScreen& screen = *made;
    ui::ScreenStack stack;
    stack.push(std::move(made));
    const auto tick = [&stack](int count) {
        for (int i = 0; i < count; ++i) {
            stack.tick();
        }
    };
    const auto click_at = [&stack](render::Point at) {
        stack.handle(mouse(ui::InputEvent::Type::mouse_down, at));
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, at));
    };
    tick(60);
    click_at({183, 31});  // the head of the column
    REQUIRE(screen.state().list);
    tick(60);
    if (by_escape) {
        stack.handle({.key = ui::Key::escape});
    } else {
        click_at({20, 20});
    }
    for (int n = 0; n < 60 && screen.state().list; ++n) {
        tick(1);
    }
    REQUIRE_FALSE(screen.state().list);
    click_at({200, 60});
    tick(80);
    CHECK(app == 10);
}
