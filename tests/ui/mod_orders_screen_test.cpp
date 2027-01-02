// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The note behind the orders of a mod, its buttons on a page and on a panel (#2847), without the player's data: what a
// click and a key do, that a hasty one does nothing, and that a dim button is pressed all the same, for it answers.
#include "openmoo2/ui/mod_orders_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "lost_press.hpp"
#include "openmoo2/ui/game_scripts_screen.hpp"
#include "openmoo2/ui/mod_page_screen.hpp"
#include "openmoo2/ui/mod_panels.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

namespace {

using Type = InputEvent::Type;
using B = ModOrdersButton;

InputEvent hit(Key k, char c = 0, bool shift = false) {
    InputEvent e;
    e.type = Type::key_down;
    e.key = k;
    e.character = c;
    e.shift = shift;
    return e;
}
InputEvent at(Type type, render::Point p) {
    InputEvent e;
    e.type = type;
    e.button = MouseButton::left;
    e.pos = p;
    return e;
}
render::Point middle(const render::Rect& r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

struct Note {
    int backs = 0, stops = 0;
    ModOrdersScreen screen;
    explicit Note(ModOrdersNote note)
        : screen(std::make_shared<const MetalArt>(), note, Language::english,
                 {.back =
                      [this, note]() mutable {
                          ++backs;
                          note.can_go_back = false;
                          note.lines.clear();
                          return note;
                      },
                  .stop =
                      [this, note]() mutable {
                          ++stops;
                          note.can_stop = false;
                          return note;
                      }}) {}
    Transition click(B button) {
        (void)screen.handle(at(Type::mouse_down, middle(screen.button(button))));
        return screen.handle(at(Type::mouse_up, middle(screen.button(button))));
    }
    void rest() {
        while (screen.rests()) {
            (void)screen.tick();
        }
    }
};
ModOrdersNote three() {
    return {.whose = "Mod \"One\"",
            .when = "Turn 7",
            .words = "3 orders were given.",
            .lines = {{"a", true}, {"b", true}, {"c", true}},
            .can_go_back = true,
            .can_stop = true};
}

}  // namespace

TEST_CASE("orders of a mod, the note: show, take back, stop, close", "[ui][mods][orders]") {
    Note n(three());
    n.rest();
    CHECK(n.click(B::show).kind == Transition::Kind::stay);
    CHECK(n.screen.shows_list());
    CHECK(n.click(B::stop).kind == Transition::Kind::stay);
    CHECK(n.stops == 1);
    CHECK_FALSE(n.screen.enabled(B::stop));
    (void)n.click(B::stop);
    CHECK(n.stops == 1);
    CHECK(n.click(B::back).kind == Transition::Kind::stay);
    CHECK(n.backs == 1);
    CHECK_FALSE(n.screen.shows_list());
    CHECK_FALSE(n.screen.enabled(B::back));
    CHECK_FALSE(n.screen.enabled(B::show));
    CHECK(n.click(B::close).kind == Transition::Kind::pop);
}

TEST_CASE("orders of a mod, the note: keys alone, and the mark begins on the button that only closes",
          "[ui][mods][orders]") {
    Note n(three());
    n.rest();
    (void)n.screen.handle(hit(Key::character, 's'));
    CHECK(n.screen.shows_list());
    (void)n.screen.handle(hit(Key::character, 'u'));
    CHECK(n.backs == 1);
    CHECK(n.screen.handle(hit(Key::escape)).kind == Transition::Kind::pop);
    CHECK(n.screen.handle(hit(Key::enter)).kind == Transition::Kind::pop);
    Note other(three());
    const MarkFields marks = other.screen.mark_fields();
    REQUIRE(marks.places.size() == 4);
    CHECK(marks.first == 3);
    CHECK(marks.places[3].contains(middle(other.screen.button(B::close))));
}

TEST_CASE("orders of a mod, the note: Home and End go to the ends of the list (#3041)", "[ui][mods][orders]") {
    ModOrdersNote many = three();
    many.lines.resize(64, {.text = "Order", .given = true});
    Note n(many);
    n.rest();
    (void)n.screen.handle(hit(Key::end));  // without the list there is nothing to move
    (void)n.screen.handle(hit(Key::character, 's'));
    REQUIRE(n.screen.shows_list());
    // How far it can still go back tells where it stood.
    const auto above = [&n] { return -n.screen.scroll_list(-64); };
    CHECK(above() == 0);
    (void)n.screen.handle(hit(Key::end));
    const std::int32_t whole = above();
    CHECK(whole > 0);
    CHECK(n.screen.scroll_list(64) == whole);
    (void)n.screen.handle(hit(Key::home));
    CHECK(above() == 0);
}

TEST_CASE("orders of a mod, the note: nobody answers before he can have read it", "[ui][mods][orders]") {
    Note n(three());
    CHECK(n.screen.rests());
    (void)n.click(B::back);
    (void)n.click(B::stop);
    (void)n.screen.handle(hit(Key::character, 'u'));
    CHECK(n.screen.handle(hit(Key::enter)).kind == Transition::Kind::stay);
    CHECK(n.screen.handle(hit(Key::escape)).kind == Transition::Kind::stay);
    CHECK(n.backs + n.stops == 0);
    CHECK(n.screen.binding_question().has_value());  // the second half of a double click answers nothing either
}

TEST_CASE("orders of a mod: the note and a button of the page forget a press when the window loses the focus (#1507)",
          "[ui][mods][orders][lost-press]") {
    int acts = 0;
    const auto count = [&acts](const ModOrdersNote& note) {
        ++acts;
        return note;
    };
    lost_press::check<ModOrdersScreen>(
        [&]() -> std::unique_ptr<Screen> {
            auto made = std::make_unique<ModOrdersScreen>(
                std::make_shared<const MetalArt>(), three(), Language::english,
                ModOrdersScreen::Hooks{.back = [&] { return count(three()); }, .stop = [&] { return count(three()); }});
            while (made->rests()) {
                (void)made->tick();
            }
            return made;
        },
        {.acts = [&acts] { return acts; }});
    ModPage page{.may_press = true};
    page.parts.push_back({.kind = ModPagePart::Kind::button, .text = "b", .button = "go"});
    lost_press::check<ModPageScreen>(
        [&]() -> std::unique_ptr<Screen> {
            auto made = std::make_unique<ModPageScreen>(std::make_shared<const MetalArt>(), page, Language::english);
            made->set_hooks({.press = [&acts](const std::string& /*name*/, std::int64_t /*number*/) {
                ++acts;
                return Transition::stay();
            }});
            return made;
        },
        {.acts = [&acts] { return acts; }});
}

TEST_CASE("orders of a mod, the page: a button by mouse and by Tab and Enter", "[ui][mods][orders][page]") {
    ModPage page{.whose = "Mod \"One\"", .may_press = true};
    page.parts.push_back({.kind = ModPagePart::Kind::text, .text = "a"});
    page.parts.push_back({.kind = ModPagePart::Kind::button, .text = "b", .button = "go", .number = 4});
    page.parts.push_back({.kind = ModPagePart::Kind::button, .text = "c", .button = "stay", .number = -1});
    std::vector<std::string> pressed;
    ModPageScreen screen(std::make_shared<const MetalArt>(), page, Language::english);
    bool changed = false;
    screen.set_hooks({.press =
                          [&pressed](const std::string& name, std::int64_t number) {
                              pressed.push_back(std::format("{} {}", name, number));
                              return Transition::stay();
                          },
                      .again = [&]() -> std::optional<ModPage> {
                          return std::exchange(changed, false) ? std::optional{ModPage{}} : std::nullopt;
                      }});
    Surface surface;
    screen.draw(surface);  // the rows are laid out now
    (void)screen.handle(hit(Key::tab));
    (void)screen.handle(hit(Key::enter));
    // The Enter that follows is meant to close the note or the page: it presses nothing again.
    CHECK(screen.handle(hit(Key::enter)).kind == Transition::Kind::pop);
    (void)screen.handle(hit(Key::tab));
    (void)screen.handle(hit(Key::tab));
    (void)screen.handle(hit(Key::enter));
    (void)screen.handle(hit(Key::tab));
    (void)screen.handle(hit(Key::tab));
    (void)screen.handle(hit(Key::tab, 0, true));
    InputEvent held = hit(Key::enter);
    held.repeat = true;
    (void)screen.handle(held);
    CHECK(pressed.size() == 2);  // a key that is held down is no press
    (void)screen.handle(hit(Key::enter));
    CHECK(pressed == std::vector<std::string>{"go 4", "stay -1", "go 4"});
    // The mouse: both halves of the click on the button.
    const auto& rows = screen.rows();
    const auto row = std::ranges::find_if(rows, [](const ModPageRow& r) { return !r.buttons.empty(); });
    REQUIRE(row != rows.end());
    REQUIRE(row->buttons.size() == 2);
    CHECK(row->buttons[1].x >= row->buttons[0].x + row->buttons[0].width + 8);
    const render::Rect field = screen.layout().rows;
    const std::int32_t y = field.y + static_cast<std::int32_t>(row - rows.begin()) * kModPagePitch + 16;
    const render::Point second{field.x + row->buttons[1].x + 5, y};
    (void)screen.handle(at(Type::mouse_down, second));
    (void)screen.handle(at(Type::mouse_up, {second.x, 5}));
    CHECK(pressed.size() == 3);
    (void)screen.handle(at(Type::mouse_down, second));
    (void)screen.handle(at(Type::mouse_up, second));
    CHECK(pressed.back() == "stay -1");
    CHECK(pressed.size() == 4);
    // Without a chosen button Enter closes as ever, and a page that is filled again forgets the press.
    (void)screen.handle(at(Type::mouse_down, second));
    changed = true;
    (void)screen.tick();
    (void)screen.handle(at(Type::mouse_up, second));
    CHECK(pressed.size() == 4);
    CHECK(screen.handle(hit(Key::enter)).kind == Transition::Kind::pop);
}

TEST_CASE("orders of a mod, a panel: a button by mouse and by Shift + Tab and Enter", "[ui][mods][orders][panel]") {
    ModPanels panels;
    panels.set_art(std::make_shared<const MetalArt>());
    const auto look = [&panels](bool free = true) { panels.look("galaxy-map", true, free, {1280, 540}, 1); };
    std::vector<std::size_t> pressed;
    panels.on_press([&pressed](std::size_t page, std::size_t part) { pressed.push_back(page * 10 + part); });
    const auto page = [](bool button) {
        ModPage out{.whose = "Mod \"One\"", .may_press = true};
        out.parts.push_back({.kind = ModPagePart::Kind::text, .text = "a"});
        if (button) {
            out.parts.push_back({.kind = ModPagePart::Kind::button, .text = "b", .button = "go"});
        }
        return out;
    };
    look();
    panels.set_pages({page(true), page(false), page(true)}, 1);
    CHECK_FALSE(panels.key(hit(Key::enter)));  // no button is chosen: the key is the map's
    CHECK(panels.key(hit(Key::tab, 0, true)));
    CHECK(panels.key(hit(Key::enter)));
    CHECK_FALSE(panels.key(hit(Key::enter)));  // one press, one time
    CHECK(panels.key(hit(Key::tab, 0, true)));
    CHECK(panels.key(hit(Key::tab, 0, true)));
    CHECK(panels.key(hit(Key::enter)));
    CHECK(pressed == std::vector<std::size_t>{1, 21});
    // He turns to the map with the mouse: a later Enter is meant for it.
    CHECK(panels.key(hit(Key::tab, 0, true)));
    CHECK_FALSE(panels.mouse(at(Type::mouse_down, {900, 300}), {900, 300}, {686, 300}));
    CHECK_FALSE(panels.mouse(at(Type::mouse_up, {900, 300}), {900, 300}, {686, 300}));
    CHECK_FALSE(panels.key(hit(Key::enter)));
    CHECK(pressed.size() == 2);
    CHECK_FALSE(panels.key(hit(Key::character, 't')));  // another key is the map's, and the button is left
    CHECK_FALSE(panels.key(hit(Key::enter)));
    // The mouse, on the button of the first panel.
    const ModPanelBlock& block = panels.blocks().at(0);
    REQUIRE(block.lines.size() == 2);
    const render::Point p{kModPanelPad + 5, 10 + block.lines[1].y + 10};
    const auto click = [&](render::Point down, render::Point up) {
        const InputEvent d = at(Type::mouse_down, down), u = at(Type::mouse_up, up);
        CHECK(panels.mouse(d, down, {-500, down.y}));
        CHECK(panels.mouse(u, up, {-500, up.y}));
    };
    click(p, p);
    CHECK(pressed.size() == 3);
    CHECK(pressed.back() == 1);
    click(p, {p.x, 400});
    CHECK(pressed.size() == 3);
    // A box opens: neither the mouse nor the keys reach a button.
    look(false);
    CHECK_FALSE(panels.key(hit(Key::tab, 0, true)));
    (void)panels.mouse(at(Type::mouse_down, p), p, {-500, p.y});
    (void)panels.mouse(at(Type::mouse_up, p), p, {-500, p.y});
    CHECK(pressed.size() == 3);
    // A button that the keys had chosen is not chosen any more when the box is closed.
    look();
    CHECK(panels.key(hit(Key::tab, 0, true)));
    look(false);
    look();
    CHECK_FALSE(panels.key(hit(Key::enter)));
    CHECK(pressed.size() == 3);
}

TEST_CASE("orders of a mod, a panel: on another sheet no button of the one before is pressed (#2847)",
          "[ui][mods][orders][panel]") {
    ModPanels panels;
    panels.set_art(std::make_shared<const MetalArt>());
    panels.look("galaxy-map", true, true, {1280, 540}, 1);
    int pressed = 0;
    panels.on_press([&pressed](std::size_t /*page*/, std::size_t /*part*/) { ++pressed; });
    std::vector<ModPage> pages;
    for (int n = 0; n < 4; ++n) {
        ModPage page{.whose = "Mod", .may_press = true};
        if (n == 0) {
            page.parts.push_back({.kind = ModPagePart::Kind::button, .text = "b", .button = "go"});
        }
        for (int line = 0; line < 9; ++line) {
            page.parts.push_back({.kind = ModPagePart::Kind::text, .text = "a"});
        }
        pages.push_back(std::move(page));
    }
    panels.set_pages(std::move(pages), 1);
    CHECK(panels.key(hit(Key::tab, 0, true)));
    REQUIRE(panels.sheets() > 1);
    CHECK(panels.next());
    REQUIRE(panels.sheet() == 1);
    CHECK_FALSE(panels.key(hit(Key::enter)));
    CHECK(pressed == 0);
}

TEST_CASE("orders of a mod, a panel: a row of buttons is higher than a line, and the next part keeps its distance",
          "[ui][mods][orders][panel]") {
    const LookWidth six = [](const TextLook& /*look*/, std::string_view text) {
        return static_cast<std::int32_t>(text.size()) * 6;
    };
    ModPage page{.whose = "Mod"};
    page.parts.push_back({.kind = ModPagePart::Kind::button, .text = "b"});
    page.parts.push_back({.kind = ModPagePart::Kind::text, .text = "a"});
    const ModPanelBlock block = mod_panel_block(page, six);
    REQUIRE(block.lines.size() == 2);
    CHECK(block.lines[1].y - block.lines[0].y >= kModPageButtonHeight + 6);
    // Two long ones have a row each, and none is wider than the panel.
    page.parts.insert(page.parts.begin(), {.kind = ModPagePart::Kind::button, .text = std::string(80, 'w')});
    const ModPanelBlock more = mod_panel_block(page, six);
    REQUIRE(more.lines.size() == 3);
    CHECK(more.lines[0].row.buttons.at(0).width <= kModPanelText);
}

TEST_CASE("orders of a mod, the list: each of the two switches has its key and its line", "[ui][mods][orders]") {
    std::vector<std::size_t> asked;
    GameScriptRow row{.title = "One", .runs = true};
    row.orders = {false, std::nullopt};
    GameScriptsScreen screen(std::make_shared<const MetalArt>(), Language::english,
                             {.rows = [&row] { return std::vector{row}; },
                              .orders =
                                  [&asked](std::size_t /*script*/, std::size_t which) {
                                      asked.push_back(which);
                                      return Transition::stay();
                                  }});
    (void)screen.handle(hit(Key::character, '5'));
    (void)screen.handle(hit(Key::character, '6'));  // the mod does not ask for it
    CHECK(asked == std::vector<std::size_t>{0});
    row.orders[1] = false;
    (void)screen.handle(hit(Key::character, '6'));
    (void)screen.handle(at(Type::mouse_down, middle(game_scripts_orders_rect(0))));
    (void)screen.handle(at(Type::mouse_down, middle(game_scripts_orders_rect(1))));
    CHECK(asked == std::vector<std::size_t>{0, 1, 0, 1});
    // Both lines lie inside of the field, below the panels and apart from the buttons.
    const render::Rect field = kGameScriptsPanel.list();
    for (std::size_t w = 0; w < 2; ++w) {
        const render::Rect r = game_scripts_orders_rect(w);
        CHECK(render::intersect(r, field) == r);
        CHECK(render::intersect(r, game_scripts_panel_rect(0)).empty());
    }
}
