// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The window "find by name" (#298): matching without case and umlauts, typing, choosing, and the keys. No game data:
// without pictures the screen works the same and draws nothing.
#include "openmoo2/ui/find_screen.hpp"

#include <catch2/catch_test_macros.hpp>

#include "field_stack.hpp"
#include "lost_press.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/text_input.hpp"

using namespace openmoo2;
using Kind = ui::Transition::Kind;

namespace {

// Input events for the screen under test.
ui::InputEvent key(ui::Key k, char c = 0, bool shift = false) {
    ui::InputEvent e;
    e.key = k;
    e.character = c;
    e.shift = shift;
    return e;
}
// Input events for the screen under test.
ui::InputEvent letter(char c, bool shift = false) {
    return key(ui::Key::character, c, shift);
}
ui::InputEvent click(render::Point p, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = p;
    e.button = button;
    return e;
}

// Made-up things to find.
std::vector<ui::FindEntry> entries() {
    using ui::FindKind;
    return {{.kind = FindKind::star, .name = "Borealis", .place = EventPlace::star, .number = 4},
            {.kind = FindKind::star, .name = "Alnor", .place = EventPlace::star, .number = 1},
            {.kind = FindKind::fleet, .name = "Scout", .detail = "1 ship, Alnor", .place = EventPlace::fleet},
            {.kind = FindKind::leader, .name = "Jürgen Weiß", .detail = "no post"}};
}

}  // namespace

TEST_CASE("find: upper and lower case and umlauts do not matter", "[ui][find]") {
    CHECK(ui::text_matches("Jürgen", "jurg"));
    CHECK(ui::text_matches("Jürgen", "JUERG"));
    CHECK(ui::text_matches("Juergen", "jürg"));
    CHECK(ui::text_matches("Weiß", "weiss"));
    CHECK(ui::text_matches("ÄÖÜ", "äöü"));
    CHECK(ui::text_matches("Alnor", "LNO"));
    CHECK_FALSE(ui::text_matches("Alnor", "alnor x"));
    CHECK(ui::text_starts_with("Éole", "eo"));
    CHECK_FALSE(ui::text_starts_with("Alnor", "ln"));
}

TEST_CASE("find: typing makes a line, with capitals, umlauts and whole characters removed", "[ui][find]") {
    ui::FindScreen screen(nullptr, entries(), Language::english, "Find", {});
    screen.handle(letter('a', true));
    screen.handle(key(ui::Key::other, static_cast<char>(0xFC)));
    screen.handle(key(ui::Key::other, static_cast<char>(0xC4 + 0x20), true));
    screen.handle(key(ui::Key::space));
    CHECK(screen.query() == "AüÄ ");
    screen.handle(key(ui::Key::backspace));
    screen.handle(key(ui::Key::backspace));
    CHECK(screen.query() == "Aü");
    screen.handle(key(ui::Key::other));
    CHECK(screen.query() == "Aü");
}

TEST_CASE("find: names that begin with the text come first, then by kind and name", "[ui][find]") {
    const auto all = entries();
    CHECK(ui::find_matches(all, "") == std::vector<std::size_t>{1, 0, 2, 3});
    CHECK(ui::find_matches(all, "al") == std::vector<std::size_t>{1, 0, 2});  // Alnor, Borealis, the fleet at Alnor
    CHECK(ui::find_matches(all, "zz").empty());
    // Another spelling of a name counts as the name (#1051).
    auto spelled = all;
    spelled[2].also = "Zzscout";
    CHECK(ui::find_matches(spelled, "zz") == std::vector<std::size_t>{2});
    CHECK(ui::find_matches(spelled, "scout") == std::vector<std::size_t>{2});
}

TEST_CASE("find window: typing narrows, Enter chooses, Escape closes", "[ui][find]") {
    std::vector<ui::FindEntry> chosen;
    ui::FindScreen screen(nullptr, entries(), Language::english, "Find", [&](const ui::FindEntry& e) {
        chosen.push_back(e);
        return ui::Transition::stay();
    });
    CHECK(screen.shown().size() == 4);
    screen.handle(letter('b'));
    screen.handle(letter('o'));
    CHECK(screen.query() == "bo");
    REQUIRE(screen.shown().size() == 1);
    CHECK(screen.handle(key(ui::Key::enter)).kind == Kind::pop);
    REQUIRE(chosen.size() == 1);
    CHECK(chosen[0].number == 4);
    screen.handle(key(ui::Key::backspace));
    screen.handle(key(ui::Key::backspace));
    screen.handle(key(ui::Key::down));
    CHECK(screen.focus() == 1);
    screen.handle(click({ui::find_row_rect(2).x + 30, ui::find_row_rect(2).y + 3}));
    REQUIRE(chosen.size() == 2);
    CHECK(chosen[1].name == "Scout");
    CHECK(screen.handle(key(ui::Key::escape)).kind == Kind::pop);
    CHECK(screen.handle(click({5, 5})).kind == Kind::pop);
}

TEST_CASE("comfort keys: J finds, B the notes; each with its switch, none in Classic", "[ui][comforts][find]") {
    ComfortFeatures on;
    CHECK(ui::comfort_action("galaxy-map", letter('j'), on) == ui::ComfortAction::find);
    CHECK(ui::comfort_action("galaxy-map", letter('b'), on) == ui::ComfortAction::notes);
    CHECK(ui::comfort_action("star-system-popup", letter('b'), on) == ui::ComfortAction::star_note);
    CHECK_FALSE(ui::comfort_action("find", letter('j'), on));  // typed there
    CHECK_FALSE(ui::comfort_action("note-edit", letter('b'), on));
    on.find_by_name = false;
    on.map_notes = false;
    CHECK_FALSE(ui::comfort_action("galaxy-map", letter('j'), on));
    CHECK_FALSE(ui::comfort_action("galaxy-map", letter('b'), on));
    CHECK_FALSE(ui::comfort_action("star-system-popup", letter('b'), on));
    const ComfortFeatures classic = ComfortFeatures::none();
    CHECK_FALSE(ui::comfort_action("galaxy-map", letter('j'), classic));
    CHECK_FALSE(ui::comfort_action("galaxy-map", letter('b'), classic));
}

TEST_CASE("find window: after the wheel Enter goes to the entry under the pointer, never to an unseen one (#1346)",
          "[ui][find]") {
    std::vector<ui::FindEntry> many;
    for (int i = 0; i < 40; ++i) {
        many.push_back({.kind = ui::FindKind::star,
                        .name = std::string(1, static_cast<char>('A' + i / 10)) + static_cast<char>('0' + i % 10),
                        .place = EventPlace::star,
                        .number = i});
    }
    std::vector<std::int32_t> chosen;
    ui::FindScreen screen(nullptr, many, Language::english, "Find", [&](const ui::FindEntry& e) {
        chosen.push_back(e.number);
        return ui::Transition::stay();
    });
    ui::InputEvent wheel;
    wheel.type = ui::InputEvent::Type::mouse_wheel;
    wheel.pos = {ui::find_row_rect(3).x + 30, ui::find_row_rect(3).y + 3};
    wheel.wheel = -2;
    screen.handle(wheel);
    screen.handle(key(ui::Key::enter));
    CHECK(chosen == std::vector<std::int32_t>{9});  // six rows on, the fourth one that is seen
    wheel.pos = {ui::kFindPanel.rect().x + 5, ui::kFindPanel.rect().y + 5};
    screen.handle(wheel);
    screen.handle(key(ui::Key::enter));
    CHECK(chosen == std::vector<std::int32_t>{9, 12});  // the mark went to the first row that is seen
}

TEST_CASE("find window: the line is a text field, Home and End stay with the list (#1459)", "[ui][find][text-edit]") {
    test::FieldStack f(false);
    auto& find = f.open<ui::FindScreen>(nullptr, entries(), Language::english, "Find", ui::FindScreen::Pick{});
    f.type("lnor");
    f.key(ui::Key::left, false, true);  // to the beginning of the word
    f.type("A");
    CHECK(find.query() == "Alnor");
    REQUIRE(find.shown().size() == 2);
    f.key(ui::Key::end);
    CHECK(find.focus() == 1);
    f.key(ui::Key::end, true);  // with Shift it marks
    f.ctrl('x');
    CHECK(find.query() == "A");
    CHECK(f.clipboard == "lnor");
    f.ctrl('v');
    CHECK(find.query() == "Alnor");
    CHECK(find.shown().size() == 2);
}

TEST_CASE("lost press: search window (#1507)", "[ui][lost-press]") {
    int acts = 0;
    lost_press::check<ui::FindScreen>(
        [&] {
            std::vector<ui::FindEntry> many(40, ui::FindEntry{.kind = ui::FindKind::star, .name = "Aa"});
            auto out = std::make_unique<ui::FindScreen>(nullptr, std::move(many), Language::english, "Find",
                                                        [&acts](const ui::FindEntry&) {
                                                            ++acts;
                                                            return ui::Transition::stay();
                                                        });
            (void)out->handle(letter('a'));
            return out;
        },
        {.acts = [&acts] { return acts; }});
}
