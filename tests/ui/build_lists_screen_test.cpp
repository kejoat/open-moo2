// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows of the build lists (#295): choosing, editing, the new colonies, several colonies at once. No game data:
// without pictures the windows work the same and draw nothing.
#include "openmoo2/ui/build_lists_screen.hpp"

#include <catch2/catch_test_macros.hpp>

#include "field_stack.hpp"
#include "lost_press.hpp"
#include "openmoo2/ui/comfort_keys.hpp"

using namespace openmoo2;
using Items = std::vector<std::int16_t>;
using Kind = ui::Transition::Kind;

namespace {

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Rect r) {
    ui::InputEvent e;
    e.type = type;
    e.pos = {r.x + r.w / 2, r.y + r.h / 2};
    return e;
}
// Press and release on a rectangle.
template <class Screen>
ui::Transition click(Screen& screen, render::Rect r) {
    ui::Transition down = screen.handle(mouse(ui::InputEvent::Type::mouse_down, r));
    if (down.kind != Kind::stay) {
        return down;
    }
    return screen.handle(mouse(ui::InputEvent::Type::mouse_up, r));
}
// Input events for the screen under test.
ui::InputEvent key(ui::Key k, char c = 0, bool shift = false) {
    ui::InputEvent e;
    e.key = k;
    e.character = c;
    e.shift = shift;
    return e;
}

// Art of the build lists screen with made-up names.
ui::BuildListsArt art() {
    ui::BuildListsArt a;
    a.names = {{kListTradeGoods, "Goods"}, {kListHousing, "Homes"}, {1, "Zoo"}, {2, "Barn"}, {3, "Mill"}, {4, ""}};
    return a;
}

// What the screen asked to be stored, used and forgotten.
struct Lists {
    std::vector<std::vector<BuildList>> stored{};
    std::vector<std::string> used{};
    int forgotten = 0;
    ui::BuildListsScreen screen;
    explicit Lists(std::vector<BuildList> lists, Items waiting = {})
        : screen(art(), std::move(lists), {.where = "Here", .queue = {3, -50, 1}, .waiting = std::move(waiting)},
                 {.changed = [this](const std::vector<BuildList>& l) { stored.push_back(l); },
                  .use =
                      [this](const BuildList& l) {
                          used.push_back(l.name);
                          return ui::Transition::pop();
                      },
                  .forget = [this] { ++forgotten; }}) {}
};

}  // namespace

TEST_CASE("build lists window: a list is chosen, used, and given to new colonies", "[ui][build-lists]") {
    Lists f({{"one", BuildListStart::every, {1}}, {"two", {}, {2}}, {"none", {}, {}}});
    CHECK(f.screen.selected() == 0U);
    click(f.screen, ui::build_lists_start_rect(1));  // selects and steps on: every new colony
    CHECK(f.screen.selected() == 1U);
    REQUIRE(f.stored.size() == 1);
    CHECK(f.stored.back()[0].start == BuildListStart::none);
    CHECK(f.stored.back()[1].start == BuildListStart::every);
    CHECK(click(f.screen, ui::build_lists_button_rect(0)).kind == Kind::pop);
    CHECK(f.used == std::vector<std::string>{"two"});
    f.screen.handle(key(ui::Key::down));  // the empty list cannot be used
    CHECK(f.screen.handle(key(ui::Key::enter)).kind == Kind::stay);
    CHECK(f.used.size() == 1);
    CHECK(f.screen.handle(key(ui::Key::character, 'q')).kind == Kind::pop);
}

TEST_CASE("build lists window: a double click on a list is USE (#2203)", "[ui][build-lists]") {
    Lists f({{"one", {}, {1}}, {"two", {}, {2}}, {"none", {}, {}}});
    const auto press = [&](render::Rect r, int clicks) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_down;
        e.pos = {r.x + 2, r.y + 2};
        e.clicks = clicks;
        return f.screen.handle(e);
    };
    const auto twice = [&](render::Rect r) {
        press(r, 1);
        return press(r, 2);
    };
    // Two quick clicks on two different lists, or one in the column and one on the name, use nothing.
    press(ui::build_lists_row_rect(0), 1);
    CHECK(press(ui::build_lists_row_rect(1), 2).kind == Kind::stay);
    press(ui::build_lists_start_rect(2), 1);
    CHECK(press(ui::build_lists_row_rect(2), 2).kind == Kind::stay);
    CHECK(f.used.empty());
    f.stored.clear();
    CHECK(twice(ui::build_lists_row_rect(1)).kind == Kind::pop);
    CHECK(f.used == std::vector<std::string>{"two"});
    CHECK(twice(ui::build_lists_row_rect(2)).kind == Kind::stay);    // the empty list
    CHECK(twice(ui::build_lists_start_rect(0)).kind == Kind::stay);  // the column for new colonies cycles as ever
    CHECK(f.used.size() == 1);
    CHECK(f.stored.size() == 2);
}

TEST_CASE("build lists window: deleting needs a second press", "[ui][build-lists]") {
    Lists f({{"one", {}, {1}}, {"two", {}, {2}}});
    click(f.screen, ui::build_lists_button_rect(3));
    CHECK(f.screen.lists().size() == 2);
    f.screen.handle(key(ui::Key::down));  // something else in between: not sure any more
    click(f.screen, ui::build_lists_button_rect(3));
    CHECK(f.screen.lists().size() == 2);
    click(f.screen, ui::build_lists_button_rect(3));
    REQUIRE(f.screen.lists().size() == 1);
    CHECK(f.screen.lists()[0].name == "one");
    CHECK(f.stored.size() == 1);
}

TEST_CASE("build lists window: what waits at the colony can be forgotten", "[ui][build-lists]") {
    Lists f({{"one", {}, {1}}}, {2, 3});
    f.screen.handle(key(ui::Key::down));
    CHECK(f.screen.selected() == 1U);
    click(f.screen, ui::build_lists_button_rect(3));  // no list, nothing to delete
    click(f.screen, ui::build_lists_button_rect(0));
    CHECK(f.forgotten == 1);
    CHECK(f.used.empty());
    CHECK(f.screen.lists().size() == 1);
    f.screen.handle(key(ui::Key::down));
    CHECK(f.screen.selected() == 0U);  // the line is gone
}

// "From queue" reads what waits when the editor opens: forgotten items are gone from it as well (#2022).
TEST_CASE("build lists window: from queue takes what waits, and not what was forgotten (#2022)", "[ui][build-lists]") {
    Lists f({{"one", {}, {1}}}, {2});
    const auto from_queue = [&f] {
        ui::Transition next = f.screen.handle(key(ui::Key::character, 'n'));
        REQUIRE(next.kind == Kind::push);
        auto* edit = dynamic_cast<ui::BuildListEditScreen*>(next.next.get());
        REQUIRE(edit != nullptr);
        click(*edit, ui::build_edit_button_rect(0));
        return edit->list().items;
    };
    CHECK(from_queue() == Items{3, 1, 2});
    f.screen.handle(key(ui::Key::down));  // the waiting line
    click(f.screen, ui::build_lists_button_rect(0));
    REQUIRE(f.forgotten == 1);
    CHECK(from_queue() == Items{3, 1});
}

TEST_CASE("build lists window: a new list from the queue, with its own name", "[ui][build-lists]") {
    Lists f({{"List 2", {}, {1}}});
    ui::Transition next = f.screen.handle(key(ui::Key::character, 'n'));
    REQUIRE(next.kind == Kind::push);
    auto* edit = dynamic_cast<ui::BuildListEditScreen*>(next.next.get());
    REQUIRE(edit != nullptr);
    CHECK(edit->list().name == "List 3");  // the name that is free
    click(*edit, ui::build_edit_button_rect(0));
    CHECK(edit->list().items == Items{3, 1});  // the ship is left out
    for (int i = 0; i < 6; ++i) {
        edit->handle(key(ui::Key::backspace));
    }
    CHECK(edit->handle(key(ui::Key::enter)).kind == Kind::stay);  // a list needs a name
    edit->handle(key(ui::Key::character, 'c', true));
    edit->handle(key(ui::Key::character, 'o'));
    edit->handle(key(ui::Key::space));
    edit->handle(key(ui::Key::character, '1'));
    CHECK(edit->handle(key(ui::Key::enter)).kind == Kind::pop);
    REQUIRE(f.screen.lists().size() == 2);
    CHECK(f.screen.lists()[1] == BuildList{"Co 1", {}, {3, 1}});
    CHECK(f.screen.selected() == 1U);
}

TEST_CASE("build lists window: a name takes umlauts and is cut at whole characters", "[ui][build-lists]") {
    BuildList done;
    ui::BuildListEditScreen edit(art(), {"", {}, {1}}, {}, [&](BuildList l) { done = std::move(l); });
    const auto umlaut = [&edit](int latin1, bool shift = false) {
        edit.handle(key(ui::Key::other, static_cast<char>(latin1), shift));
    };
    umlaut(0xE4, true);  // Shift: the capital
    umlaut(0xF6);
    umlaut(0xFC);
    umlaut(0xDF, true);  // no capital of its own
    CHECK(edit.list().name == "\xC3\x84\xC3\xB6\xC3\xBC\xC3\x9F");
    edit.handle(key(ui::Key::backspace));  // a whole letter
    CHECK(edit.list().name == "\xC3\x84\xC3\xB6\xC3\xBC");
    edit.handle(key(ui::Key::character, 'x'));
    for (int i = 0; i < 20; ++i) {
        umlaut(0xE4);
    }
    // 7 bytes and 8 whole umlauts of two bytes: the ninth would not fit into 24.
    CHECK(edit.list().name.size() == kBuildListNameMax - 1);
    CHECK(edit.handle(key(ui::Key::enter)).kind == Kind::pop);
    CHECK(done.name == edit.list().name);
    const auto again = parse_build_list(format_build_list(done));  // as the settings file keeps it
    REQUIRE(again.has_value());
    CHECK(*again == done);
}

TEST_CASE("build list editor: buildings go in and out, entries move", "[ui][build-lists]") {
    BuildList done;
    ui::BuildListEditScreen edit(art(), {"x", BuildListStart::rich, {}}, {}, [&](BuildList l) { done = std::move(l); });
    CHECK(edit.all() == Items{kListTradeGoods, kListHousing, 2, 3, 1});  // by name, nothing without a name
    click(edit, ui::build_edit_all_rect(1));                             // homes
    click(edit, ui::build_edit_all_rect(4));
    click(edit, ui::build_edit_all_rect(2));
    click(edit, ui::build_edit_all_rect(3));
    CHECK(edit.list().items == Items{1, 2, 3, kListHousing});
    click(edit, ui::build_edit_item_rect(2));  // the third entry goes to the first place
    click(edit, ui::build_edit_item_rect(0));
    CHECK(edit.list().items == Items{3, 1, 2, kListHousing});
    click(edit, ui::build_edit_item_rect(1));  // twice on the same: out
    click(edit, ui::build_edit_item_rect(1));
    CHECK(edit.list().items == Items{3, 2, kListHousing});
    click(edit, ui::build_edit_item_rect(1));  // a new one before the entry that is picked up
    click(edit, ui::build_edit_all_rect(4));
    CHECK(edit.list().items == Items{3, 1, 2, kListHousing});
    click(edit, ui::build_edit_all_rect(0));  // only one endless item, the last chosen
    CHECK(edit.list().items == Items{3, 1, 2, kListTradeGoods});
    CHECK(click(edit, ui::build_edit_button_rect(2)).kind == Kind::pop);
    CHECK(done == BuildList{"x", BuildListStart::rich, {3, 1, 2, kListTradeGoods}});
}

TEST_CASE("build targets: the marked colonies get the list", "[ui][build-lists]") {
    std::vector<std::uint16_t> put;
    ui::BuildTargetsScreen screen(art(), "one", {{7, "A", "Zoo"}, {2, "B", ""}, {9, "C", ""}},
                                  [&](const std::vector<std::uint16_t>& on) {
                                      put = on;
                                      return ui::Transition::pop();
                                  });
    CHECK(click(screen, ui::build_targets_button_rect(2)).kind == Kind::stay);  // none marked
    click(screen, ui::build_targets_button_rect(0));
    CHECK(screen.chosen().size() == 3);
    click(screen, ui::build_lists_row_rect(1));
    CHECK(click(screen, ui::build_targets_button_rect(2)).kind == Kind::pop);
    CHECK(put == std::vector<std::uint16_t>{7, 9});
}

TEST_CASE("build lists: Q opens them where a colony builds, behind their switch", "[ui][build-lists][comforts]") {
    for (const std::string_view screen : {"build", "colony", "colonies-list"}) {
        CHECK(ui::comfort_action(screen, key(ui::Key::character, 'q'), {}) == ui::ComfortAction::build_lists);
        CHECK_FALSE(ui::comfort_action(screen, key(ui::Key::character, 'q'), ComfortFeatures::none()));
    }
    CHECK_FALSE(ui::comfort_action("galaxy-map", key(ui::Key::character, 'q'), {}));
}

TEST_CASE("build list editor: the other endless item counts while an entry is picked up (#1349)", "[ui][build-lists]") {
    ui::BuildListEditScreen edit(art(), {"x", {}, {3, 1, kListTradeGoods}}, {}, nullptr);
    click(edit, ui::build_edit_item_rect(0));
    click(edit, ui::build_edit_all_rect(1));  // homes
    CHECK(edit.list().items == Items{3, 1, kListHousing});
}

TEST_CASE("build list editor: a list can be made with the keyboard alone (#1352)", "[ui][build-lists]") {
    ui::BuildListEditScreen edit(art(), {"x", {}, {}}, {}, nullptr);
    const auto press = [&edit](ui::Key k, bool shift = false) { edit.handle(key(k, 0, shift)); };
    press(ui::Key::space);  // the name still takes a space
    CHECK(edit.list().name == "x ");
    press(ui::Key::tab);  // all there is: goods, homes, 2, 3, 1
    press(ui::Key::end);
    press(ui::Key::space);
    press(ui::Key::up);
    press(ui::Key::space);
    press(ui::Key::home);
    press(ui::Key::space);
    CHECK(edit.list().items == Items{1, 3, kListTradeGoods});
    CHECK(edit.list().name == "x ");
    press(ui::Key::tab);  // this list: the second entry goes to the first place
    press(ui::Key::down);
    press(ui::Key::space);
    press(ui::Key::up);
    press(ui::Key::space);
    CHECK(edit.list().items == Items{3, 1, kListTradeGoods});
    press(ui::Key::space);  // twice on the same: out
    press(ui::Key::space);
    CHECK(edit.list().items == Items{1, kListTradeGoods});
    press(ui::Key::tab, true);  // back
    press(ui::Key::tab, true);
    press(ui::Key::space);
    edit.handle(key(ui::Key::character, 'y'));
    CHECK(edit.list().name == "x  y");
    CHECK(edit.handle(key(ui::Key::enter)).kind == Kind::pop);
}

TEST_CASE("build list editor: Shift + Enter on an empty list does not accept", "[ui][build-lists][mark]") {
    using ui::Key;
    std::vector<BuildList> kept;
    test::FieldStack f(false);
    f.open<ui::BuildListEditScreen>(art(), BuildList{"x", {}, {}}, Items{},
                                    [&kept](BuildList changed) { kept.push_back(std::move(changed)); });
    f.key(Key::tab);
    f.key(Key::tab);
    for (int n = 0; n < ui::kMarkRestTicks; ++n) {
        f.stack.tick();
    }
    f.key(Key::enter, true);
    REQUIRE(kept.empty());
    f.key(Key::enter);
    CHECK(kept.size() == 1);

    ui::BuildListEditScreen typing(art(), {"x", {}, {}}, {}, nullptr);
    auto answer = key(Key::enter);
    answer.shift = true;
    CHECK(typing.handle(answer).kind == Kind::pop);  // still typing the name
}

TEST_CASE("build list editor: Escape puts a picked entry back, the next one leaves (#2556)", "[ui][build-lists]") {
    ui::BuildListEditScreen edit(art(), {"x", {}, {1, 2}}, {}, nullptr);
    for (const ui::Key k : {ui::Key::tab, ui::Key::tab, ui::Key::space}) {
        edit.handle(key(k));
    }
    CHECK(edit.handle(key(ui::Key::escape)).kind == Kind::stay);
    CHECK(edit.list().items == Items{1, 2});
    edit.handle(key(ui::Key::space));  // picked up anew, not taken out
    edit.handle(key(ui::Key::down));
    edit.handle(key(ui::Key::space));
    CHECK(edit.list().items == Items{2, 1});
    CHECK(edit.handle(key(ui::Key::escape)).kind == Kind::pop);
}

TEST_CASE("build list editor: FROM QUEUE, CLEAR and the other buttons work with keys (#2559)",
          "[ui][build-lists][mark]") {
    using ui::Key;
    std::vector<BuildList> kept;
    test::FieldStack f(false);
    auto& edit = f.open<ui::BuildListEditScreen>(art(), BuildList{"x", {}, {}}, Items{3, 1},
                                                 [&kept](BuildList changed) { kept.push_back(std::move(changed)); });
    const auto lit = [&edit] { return edit.mark_fields().chosen; };
    const auto button = [](std::size_t b) { return std::optional{ui::build_edit_button_rect(b)}; };
    f.key(Key::tab, true);  // back from the name: the last part, with the first button that can be pressed
    CHECK(lit() == button(0));
    f.key(Key::enter, true);  // Shift + Enter presses nothing
    CHECK(edit.list().items.empty());
    f.key(Key::enter);
    CHECK(edit.list().items == Items{3, 1});
    CHECK(lit() != button(0));  // it is dim now: the light is on the list
    CHECK(lit().has_value());
    f.key(Key::tab);
    CHECK(lit() == button(1));
    f.key(Key::right);
    CHECK(lit() == button(2));
    f.key(Key::right);
    CHECK(lit() == button(3));
    f.key(Key::right);  // round, past the dim one
    CHECK(lit() == button(1));
    f.key(Key::space);
    CHECK(edit.list().items.empty());
    CHECK(edit.list().name == "x");
    CHECK(lit() != button(1));
    // Without a name there is no ACCEPT to stand on.
    f.key(Key::tab, true);
    f.key(Key::tab, true);
    CHECK(lit() == button(0));
    f.key(Key::right);
    CHECK(lit() == button(2));
    f.key(Key::backspace);
    CHECK(edit.list().name.empty());
    CHECK_FALSE(lit());
    f.type("y");
    f.key(Key::tab, true);
    f.key(Key::left);
    CHECK(lit() == button(3));
    f.key(Key::left);
    CHECK(lit() == button(2));
    f.key(Key::enter);
    CHECK(f.stack.finished());
    REQUIRE(kept.size() == 1);
    CHECK(kept.front().name == "y");
}

TEST_CASE("build list editor: once the mouse has put the light out, Enter is ACCEPT and presses no button (#2559)",
          "[ui][build-lists][mark]") {
    using ui::Key;
    for (const int steps : {0, 1, 2, 3}) {  // FROM QUEUE, CLEAR, ACCEPT, CANCEL
        CAPTURE(steps);
        std::vector<BuildList> kept;
        test::FieldStack f(false);
        auto& edit =
            f.open<ui::BuildListEditScreen>(art(), BuildList{"x", {}, {2}}, Items{3, 1},
                                            [&kept](BuildList changed) { kept.push_back(std::move(changed)); });
        f.key(Key::tab, true);
        for (int n = 0; n < steps; ++n) {
            f.key(Key::right);
        }
        REQUIRE(edit.mark_fields().chosen ==
                std::optional{ui::build_edit_button_rect(static_cast<std::size_t>(steps))});
        const render::Rect row = ui::build_edit_all_rect(2);  // the first building behind the two endless items
        f.click({row.x + 5, row.y + 5});
        CHECK_FALSE(edit.mark_fields().chosen);
        const Items made = edit.list().items;
        CHECK(made != Items{2});
        f.key(Key::enter);
        CHECK(f.stack.finished());
        REQUIRE(kept.size() == 1);
        CHECK(kept.front().items == made);
    }
}

TEST_CASE("build list editor: Space held or pressed twice on a button changes nothing after it (#2559)",
          "[ui][build-lists][mark]") {
    using ui::Key;
    for (const bool clear : {false, true}) {
        CAPTURE(clear);
        test::FieldStack f(false);
        auto& edit = f.open<ui::BuildListEditScreen>(art(), BuildList{"x", {}, clear ? Items{2} : Items{}}, Items{3, 1},
                                                     [](BuildList) {});
        f.key(Key::tab, true);
        if (clear) {
            f.key(Key::right);
        }
        const Items after = clear ? Items{} : Items{3, 1};
        f.key(Key::space);
        REQUIRE(edit.list().items == after);
        for (int n = 0; n < 60; ++n) {
            f.stack.tick();
            f.key(Key::space, false, false, true);  // held
        }
        CHECK(edit.list().items == after);
        f.key(Key::space);  // let go and pressed again at once: too soon
        f.key(Key::escape);
        CHECK(f.stack.finished());  // so no entry was picked up that Escape would put back
    }
    // After the rest time, or after an arrow, Space is a press of its own; held it is one press only.
    test::FieldStack f(false);
    auto& edit = f.open<ui::BuildListEditScreen>(art(), BuildList{"x", {}, {}}, Items{3, 1}, [](BuildList) {});
    f.key(Key::tab, true);
    f.key(Key::space);
    for (int n = 0; n < ui::kMarkRestTicks; ++n) {
        f.stack.tick();
    }
    f.key(Key::space);
    f.key(Key::space, false, false, true);
    f.key(Key::down);
    f.key(Key::space);
    CHECK(edit.list().items == Items{1, 3});
    f.key(Key::tab, true);
    f.key(Key::tab, true);
    f.key(Key::space);  // in the name a held Space writes on
    f.key(Key::space, false, false, true);
    CHECK(edit.list().name == "x  ");
}

TEST_CASE("build lists window: Page Up, Page Down, Home and End move the choice (#2563)", "[ui][build-lists]") {
    std::vector<BuildList> many;
    for (int i = 0; i < 40; ++i) {
        many.push_back({"list " + std::to_string(i), {}, {1}});
    }
    Lists f(many);
    const auto after = [&f](ui::Key k) {
        f.screen.handle(key(k));
        CHECK(f.screen.mark_fields().chosen);  // in sight
        return f.screen.selected().value_or(1000);
    };
    CHECK(after(ui::Key::end) == 39);
    CHECK(after(ui::Key::home) == 0);
    CHECK(after(ui::Key::page_down) == ui::kBuildListRows - 1);
    CHECK(after(ui::Key::down) == ui::kBuildListRows);
    CHECK(after(ui::Key::page_up) == 1);
    CHECK(after(ui::Key::up) == 0);
    CHECK(after(ui::Key::up) == 0);
    // The choice stays, and is seen, when the mouse goes on: Enter uses it.
    CHECK(after(ui::Key::end) == 39);
    f.screen.handle(mouse(ui::InputEvent::Type::mouse_move, ui::build_lists_row_rect(2)));
    CHECK(f.screen.selected() == 39U);
    CHECK(f.screen.handle(key(ui::Key::enter)).kind == Kind::pop);
    CHECK(f.used == std::vector<std::string>{"list 39"});
    Lists none(std::vector<BuildList>{});
    none.screen.handle(key(ui::Key::end));
    CHECK_FALSE(none.screen.selected());
}

TEST_CASE("build targets: the arrows and Space mark single colonies (#1352)", "[ui][build-lists]") {
    std::vector<ui::BuildTargetsScreen::Colony> many;
    for (std::uint16_t i = 0; i < 40; ++i) {
        many.push_back({.colony = i, .name = "C"});
    }
    ui::BuildTargetsScreen screen(art(), "one", many, nullptr);
    screen.handle(key(ui::Key::space));  // nothing is marked yet
    CHECK(screen.chosen().empty());
    screen.handle(key(ui::Key::down));
    screen.handle(key(ui::Key::space));
    screen.handle(key(ui::Key::down));
    screen.handle(key(ui::Key::down));
    screen.handle(key(ui::Key::space));
    screen.handle(key(ui::Key::end));
    screen.handle(key(ui::Key::space));
    CHECK(screen.chosen() == std::vector<std::uint16_t>{0, 2, 39});
    screen.handle(key(ui::Key::space));
    CHECK(screen.chosen() == std::vector<std::uint16_t>{0, 2});
}

TEST_CASE("build list editor: the name is a text field, Tab still leads to the lists (#1459)",
          "[ui][build-lists][text-edit]") {
    test::FieldStack f(false);
    auto& edit = f.open<ui::BuildListEditScreen>(art(), BuildList{"ore", {}, {1}}, Items{}, [](BuildList) {});
    f.key(ui::Key::home);
    f.type("C");
    CHECK(edit.list().name == "Core");
    f.ctrl('a');
    f.clipboard = "Who?\n";
    f.ctrl('v');
    CHECK(edit.list().name == "Who?");
    f.key(ui::Key::tab);
    f.key(ui::Key::home);  // the list's now
    f.key(ui::Key::space);
    CHECK(edit.list().name == "Who?");
    CHECK(edit.list().items.size() == 2);
}

TEST_CASE("lost press: the windows of the build lists (#1507)", "[ui][lost-press]") {
    int acts = 0;
    const lost_press::More more{.acts = [&acts] { return acts; }};
    std::vector<BuildList> many;
    for (int i = 0; i < 40; ++i) {
        many.push_back({"list " + std::to_string(i), {}, {1}});
    }
    lost_press::check<ui::BuildListsScreen>(
        [&] {
            return std::make_unique<ui::BuildListsScreen>(
                art(), many, ui::BuildListsScreen::Place{.where = "Here"},
                ui::BuildListsScreen::Hooks{.changed = [&acts](const std::vector<BuildList>&) { ++acts; },
                                            .use =
                                                [&acts](const BuildList&) {
                                                    ++acts;
                                                    return ui::Transition::pop();
                                                }});
        },
        more);
    lost_press::check<ui::BuildListEditScreen>(
        [&] {
            return std::make_unique<ui::BuildListEditScreen>(art(), BuildList{"some name", {}, Items(30, 1)}, Items{},
                                                             [&acts](const BuildList&) { ++acts; });
        },
        more);
    std::vector<ui::BuildTargetsScreen::Colony> colonies;
    for (std::uint16_t c = 0; c < 40; ++c) {
        colonies.push_back({c, "Colony", ""});
    }
    lost_press::check<ui::BuildTargetsScreen>(
        [&] {
            return std::make_unique<ui::BuildTargetsScreen>(art(), "one", colonies,
                                                            [&acts](const std::vector<std::uint16_t>&) {
                                                                ++acts;
                                                                return ui::Transition::pop();
                                                            });
        },
        more);
}
