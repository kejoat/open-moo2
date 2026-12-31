// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The audience scene without game data: the placeholders of the texts, the entrance and the loop, the menu selection
// and leaving (docs/re/diplomacy-audience.md). Data-gated comparison with captures: audience_screen_data_test.cpp.
#include "openmoo2/ui/audience_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "held_walk.hpp"
#include "key_walk.hpp"
#include "openmoo2/ui/guide_places.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// A made-up audience view.
sim::AudienceView view() {
    sim::AudienceView v;
    v.leader = "Speaker";
    v.viewer_leader = "Viewer";
    v.enabled = {true, false, true, true, false, true, true, true};
    return v;
}

std::shared_ptr<const ui::AudienceArt> art() {
    return std::make_shared<ui::AudienceArt>();  // no pictures or fonts: the logic only
}

// Mouse events at a canvas position: a move, and a left press.
ui::InputEvent move_to(std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = {x, y};
    return e;
}

// Input events for the screen under test.
ui::InputEvent click_at(std::int32_t x, std::int32_t y) {
    ui::InputEvent e = move_to(x, y);
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    return e;
}

// A key press ends the entrance.
void skip_entrance(ui::AudienceScreen& screen) {
    ui::InputEvent key;
    key.type = ui::InputEvent::Type::key_down;
    key.key = ui::Key::space;
    screen.handle(key);
    for (int i = 0; i < ui::AudienceScreen::kTicksPerFrame; ++i) {
        screen.tick();
    }
}

}  // namespace

TEST_CASE("audience scene: placeholders of the greeting", "[ui][audience]") {
    const sim::AudienceView v = view();
    CHECK(ui::fill_audience_text("Hi \x80 of the \x81s, I am \x83 of the \x82.\x8e", v, "Mrr", "Psi") ==
          "Hi Viewer of the Mrrs, I am Speaker of the Psi.");
    CHECK(ui::fill_audience_text("\x86 title", v, "Mrr", "Psi") == "Psi title");
}

TEST_CASE("audience scene: the entrance runs once, then the hologram loops", "[ui][audience]") {
    ui::AudienceScreen screen(view(), art());
    openmoo2::test::walk_held(screen);
    CHECK(screen.state().frame == 0);
    for (int tick = 0; tick < 3 * ui::AudienceScreen::kTicksPerFrame; ++tick) {
        screen.tick();
    }
    CHECK(screen.state().frame == 3);  // 21 ticks of 1/60 s are 3.2 pictures of two 18.2 Hz ticks
    for (int tick = 0; tick < 40 * ui::AudienceScreen::kTicksPerFrame; ++tick) {
        screen.tick();
    }
    CHECK(screen.state().frame >= static_cast<std::int32_t>(ui::kAudienceEntranceFrames));
    const std::int32_t loop = screen.state().frame - static_cast<std::int32_t>(ui::kAudienceEntranceFrames);
    CHECK(loop >= 0);
    CHECK(loop < static_cast<std::int32_t>(ui::kAudienceLoopFrames));
    for (std::size_t steps = 0; steps < ui::kAudienceLoopFrames;) {
        const std::int32_t before = screen.state().frame;
        screen.tick();
        if (screen.state().frame != before) {
            ++steps;
        }
    }
    CHECK(screen.state().frame - static_cast<std::int32_t>(ui::kAudienceEntranceFrames) ==
          loop + static_cast<std::int32_t>(ui::kAudienceLoopFrames));
    // The whole first round, then the frames 1..31 over what it left.
    CHECK(ui::audience_loop_picture(0) == 0);
    CHECK(ui::audience_loop_picture(31) == 31);
    CHECK(ui::audience_loop_picture(32) == 32);
    CHECK(ui::audience_loop_picture(62) == 62);
    CHECK(ui::audience_loop_picture(63) == 32);
}

TEST_CASE("audience scene: with the animations off the menu is there at once and nothing moves",
          "[ui][audience][settings-switches]") {
    ui::AudienceScreen screen(view(), art());
    screen.stand_still();
    const std::int32_t frame = screen.state().frame;
    CHECK(frame == static_cast<std::int32_t>(ui::kAudienceEntranceFrames));
    for (int tick = 0; tick < 10 * ui::AudienceScreen::kTicksPerFrame; ++tick) {
        screen.tick();
    }
    CHECK(screen.state().frame == frame);
}

TEST_CASE("audience scene: the menu follows the pointer over usable entries, only good bye acts", "[ui][audience]") {
    ui::AudienceScreen screen(view(), art());
    CHECK(screen.state().selected == 0);  // the first usable entry
    screen.handle(move_to(60, 190));      // before the entrance is over the menu does not exist
    CHECK(screen.state().selected == 0);
    skip_entrance(screen);
    screen.handle(move_to(60, 190));  // third entry (demand)
    CHECK(screen.state().selected == 2);
    screen.handle(move_to(60, 160));  // second entry: dim, the highlight stays
    CHECK(screen.state().selected == 2);
    CHECK(screen.handle(click_at(60, 190)).kind == ui::Transition::Kind::stay);  // nothing is sent
    CHECK(screen.handle(click_at(60, 286)).kind == ui::Transition::Kind::pop);   // good bye
}

TEST_CASE("audience scene: a click or key skips the entrance, escape leaves", "[ui][audience]") {
    ui::AudienceScreen screen(view(), art());
    CHECK(screen.handle(click_at(300, 300)).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().frame == static_cast<std::int32_t>(ui::kAudienceEntranceFrames) - 1);
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    screen.set_escape_leaves(false);  // the original ignores the key
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::stay);
    screen.set_escape_leaves(true);
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::pop);
}

namespace {

// Art with the submenu texts and a few replies (no pictures); the view with the usable treaty entries.
std::shared_ptr<const ui::AudienceArt> art_with_menus() {
    auto a = std::make_shared<ui::AudienceArt>();
    a->treaty_menu = {"propose", {"trade", "research", "peace", "pact", "alliance", "cancel"}};
    a->break_menu = {"break", {"trade", "research", "tribute", "pact", "alliance", "cancel"}};
    a->war_confirm = {"sure?", {"yes", "cancel"}};
    a->surrender_confirm = {"sure?", {"yes", "cancel"}};
    a->counter_menu = {"think", {"agree", "forget"}};
    a->counter_heading_2 = "consider";
    a->replies = {
        {0x82, {"leave"}}, {0x83, {"pact signed"}}, {0x85, {"trade signed"}}, {0x8A, {"no"}}, {0xAA, {"pay \x90 now"}}};
    a->offer_tribute_text = "\x82% tribute";
    a->offer_system_text = "\x81 system";
    a->tech_names.assign(90, "tech");
    a->tech_names[85] = "drive";
    return a;
}

// The view of a talk between two empires.
sim::AudienceView talking_view() {
    sim::AudienceView v = view();
    v.viewer = 0;
    v.empire = 2;
    v.enabled = {true, true, true, true, true, true, true, true};
    v.treaty_enabled = {true, true, false, true, false};
    v.break_enabled = {false, false, false, false, false};
    return v;
}

// Canvas y inside the menu entry `i`.
constexpr std::int32_t entry_y(int i) {
    return 139 + 21 * i + 4;
}

}  // namespace

TEST_CASE("audience scene: the entries send commands through the handlers", "[ui][audience][diplomacy]") {
    ui::AudienceScreen screen(talking_view(), art_with_menus());
    std::vector<std::string> sent;
    ui::AudienceHandlers h;
    h.send = [&](const sim::Command& c, bool preview) {
        if (!preview) {
            sent.push_back(sim::to_text(c));
        }
        sim::CommandResult r;
        r.answer = 1;
        r.reply = 0x85;
        return r;
    };
    h.refresh = [] { return std::optional<sim::AudienceView>{talking_view()}; };
    screen.set_handlers(h);
    CHECK(screen.held_buttons().size() == 1);  // Classic: a click during the entrance skips it at the release
    screen.set_remake_input(true);
    CHECK(screen.held_buttons().empty());  // the Remake: at once
    screen.set_remake_input(false);
    skip_entrance(screen);
    // only the lines that can be used are fields; they act when the button is let go (ScreenStack)
    const auto fields = screen.held_buttons();
    CHECK_FALSE(fields.empty());
    for (const ui::HeldButton& f : fields) {
        CHECK(f.picture == nullptr);
    }
    CHECK(fields.front().field.contains({60, entry_y(0)}));
    // propose a treaty -> the submenu -> the trade treaty
    screen.handle(click_at(60, entry_y(0)));
    CHECK(screen.state().level == ui::AudienceLevel::treaty);
    screen.handle(click_at(60, entry_y(2)));  // peace is dim: nothing happens
    CHECK(sent.empty());
    screen.handle(click_at(60, entry_y(0)));
    REQUIRE(sent.size() == 1);
    CHECK(sent[0] == "propose 0 2 7 0");
    CHECK(screen.state().level == ui::AudienceLevel::main);
    CHECK(screen.state().message == "trade signed");
    // cancel leaves the submenu; escape backs out too
    screen.handle(click_at(60, entry_y(0)));
    screen.handle(click_at(60, entry_y(5)));
    CHECK(screen.state().level == ui::AudienceLevel::main);
    screen.handle(click_at(60, entry_y(0)));
    ui::InputEvent esc;
    esc.type = ui::InputEvent::Type::key_down;
    esc.key = ui::Key::escape;
    CHECK(screen.handle(esc).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().level == ui::AudienceLevel::main);
    // the same reply twice in a row becomes the plain refusal
    screen.handle(click_at(60, entry_y(0)));
    screen.handle(click_at(60, entry_y(0)));
    CHECK(screen.state().message == "no");
}

TEST_CASE("audience scene: an ally accepts two treaties in the same words (#2660)", "[ui][audience][diplomacy]") {
    auto texts = std::make_shared<ui::AudienceArt>(*art_with_menus());
    texts->replies[0x88] = {"yes, ally"};
    for (const bool remake : {false, true}) {
        CAPTURE(remake);
        ui::AudienceScreen screen(talking_view(), texts);
        screen.set_remake_input(remake);
        ui::AudienceHandlers h;
        std::vector<int> proposed;
        h.send = [&](const sim::Command& c, bool preview) {
            if (!preview) {
                proposed.push_back(std::get<sim::ProposeTreaty>(c.order).kind);
            }
            return sim::CommandResult{.answer = 1, .reply = 0x88};
        };
        screen.set_handlers(h);
        skip_entrance(screen);
        for (const int line : {0, 1}) {
            screen.handle(click_at(60, entry_y(0)));
            screen.handle(click_at(60, entry_y(line)));
            CHECK(screen.state().message == (line == 0 || remake ? "yes, ally" : "no"));
        }
        CHECK(proposed == std::vector<int>{7, 8});
    }
}

TEST_CASE("audience scene: hostile words play another music than friendly ones (#1004)", "[ui][audience][diplomacy]") {
    auto texts = std::make_shared<ui::AudienceArt>(*art_with_menus());
    texts->friendly = {{0x80, true}, {0x81, false}, {0x85, true}, {0x82, false}};
    texts->replies[0x82] = {"never"};
    sim::AudienceView v = talking_view();
    v.race = 2;
    v.hostile_theme = 15;
    CHECK(ui::AudienceScreen(v, texts).music_theme() == 3);  // the theme of the race
    sim::AudienceView enemy = v;
    enemy.dislikes = true;  // the greeting 0x81
    CHECK(ui::AudienceScreen(enemy, texts).music_theme() == 15);
    sim::AudienceView statement = v;  // an empire that comes by itself
    statement.statement = true;
    statement.talks = false;
    statement.refusal_message = 0x82;
    CHECK(ui::AudienceScreen(statement, texts).music_theme() == 15);
    // It changes in the middle of a talk with the empire's words, and only then.
    ui::AudienceScreen screen(v, texts);
    std::uint8_t reply = 0x85;
    ui::AudienceHandlers h;
    h.send = [&](const sim::Command&, bool) {
        sim::CommandResult r;
        r.answer = 1;
        r.reply = reply;
        return r;
    };
    h.refresh = [&] {
        sim::AudienceView fresh = v;
        fresh.hostile_theme = 16;  // looked up again later: the scene keeps its own
        return std::optional<sim::AudienceView>{fresh};
    };
    screen.set_handlers(h);
    skip_entrance(screen);
    const auto propose = [&] {
        screen.handle(click_at(60, entry_y(0)));
        screen.handle(click_at(60, entry_y(0)));
    };
    propose();
    CHECK(screen.state().message == "trade signed");
    CHECK(screen.music_theme() == 3);
    reply = 0x82;
    propose();
    CHECK(screen.state().message == "never");
    CHECK(screen.music_theme() == 15);
    screen.handle(click_at(60, entry_y(0)));  // another menu: the line is empty, the music stays
    CHECK(screen.music_theme() == 15);
}

TEST_CASE("audience scene: a counter-offer is asked before it is sent", "[ui][audience][diplomacy]") {
    ui::AudienceScreen screen(talking_view(), art_with_menus());
    std::vector<std::string> sent;
    ui::AudienceHandlers h;
    h.send = [&](const sim::Command& c, bool preview) {
        sim::CommandResult r;
        if (preview) {
            r.offer_kind = 1;
            r.offer_bc = 400;
            r.offer_heading = static_cast<int>(sent.size());  // the second question has the other wording
        } else {
            sent.push_back(sim::to_text(c));
            r.answer = std::get<sim::ProposeTreaty>(c.order).accept_counter ? 1 : 0;
            r.reply = r.answer == 1 ? 0x83 : 0;
        }
        return r;
    };
    h.refresh = [] { return std::optional<sim::AudienceView>{talking_view()}; };
    screen.set_handlers(h);
    skip_entrance(screen);
    screen.handle(click_at(60, entry_y(0)));
    screen.handle(click_at(60, entry_y(3)));  // the pact
    CHECK(sent.empty());
    CHECK(screen.state().level == ui::AudienceLevel::counter);
    CHECK(screen.state().message == "pay 400 BC now");
    CHECK_FALSE(screen.state().second_heading);
    screen.handle(click_at(60, entry_y(1)));  // forget it
    REQUIRE(sent.size() == 1);
    CHECK(sent[0] == "propose 0 2 1 0");
    CHECK(screen.state().message == "no");
    screen.handle(click_at(60, entry_y(0)));
    screen.handle(click_at(60, entry_y(3)));
    CHECK(screen.state().second_heading);
    screen.handle(click_at(60, entry_y(0)));  // agree
    REQUIRE(sent.size() == 2);
    CHECK(sent[1] == "propose 0 2 1 1");
    CHECK(screen.state().message == "pact signed");
    // Escape is "forget it": the proposal is made and refused, the audience goes on (#1155).
    screen.handle(click_at(60, entry_y(0)));
    screen.handle(click_at(60, entry_y(3)));
    REQUIRE(screen.state().level == ui::AudienceLevel::counter);
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::stay);
    REQUIRE(sent.size() == 3);
    CHECK(sent[2] == "propose 0 2 1 0");
    CHECK(screen.state().level == ui::AudienceLevel::main);
}

TEST_CASE("audience scene: a refusal names the system it is about, an agreement its year (#2401)",
          "[ui][audience][diplomacy]") {
    sim::AudienceView v = talking_view();
    v.star_names = {"first", "second", "third"};
    CHECK(ui::fill_audience_text("in \x93", v, "Mrr", "Psi") == "in \x93");  // filled when the empire answers
    v.facts = {{0x8E, "3506.0"}};
    CHECK(ui::fill_audience_text("the year \x8e", v, "Mrr", "Psi") == "the year 3506.0");
    auto texts = std::make_shared<ui::AudienceArt>(*art_with_menus());
    texts->replies[0x92] = {"leave \x93 now"};
    for (const auto& [star, said] : std::initializer_list<std::pair<int, std::string>>{
             {2, "leave third now"}, {0, "leave first now"}, {-1, "leave  now"}, {3, "leave  now"}}) {
        CAPTURE(star);
        ui::AudienceScreen screen(v, texts);
        ui::AudienceHandlers h;
        h.send = [named = star](const sim::Command&, bool) {
            sim::CommandResult r;
            r.reply = 0x92;
            r.offer_star = named;
            return r;
        };
        h.refresh = [&v] { return std::optional<sim::AudienceView>{v}; };
        screen.set_handlers(h);
        skip_entrance(screen);
        screen.handle(click_at(60, entry_y(0)));
        screen.handle(click_at(60, entry_y(0)));
        CHECK(screen.state().message == said);
    }
}

TEST_CASE("audience scene: a demand with no reply after an agreement (#2659)", "[ui][audience][diplomacy]") {
    sim::AudienceView v = talking_view();
    v.offers.demand = {false, false, false, false, false, true, false, false, false};
    auto texts = std::make_shared<ui::AudienceArt>(*art_with_menus());
    texts->demand_menu = {"actions", {"a", "b", "c", "d", "e", "stop spying", "g", "h", "i", "cancel"}};
    texts->replies[0xA9] = {"agreed"};
    texts->replies[0xA8] = {"no"};
    for (const bool remake : {false, true}) {
        CAPTURE(remake);
        ui::AudienceScreen screen(v, texts);
        screen.set_remake_input(remake);
        int demands = 0;
        ui::AudienceHandlers h;
        h.send = [&](const sim::Command& c, bool) {
            REQUIRE(std::holds_alternative<sim::Demand>(c.order));
            return ++demands == 1 ? sim::CommandResult{.answer = 1, .reply = 0xA9} : sim::CommandResult{};
        };
        screen.set_handlers(h);
        skip_entrance(screen);
        for (int n = 1; n <= 2; ++n) {
            screen.handle(click_at(60, entry_y(2)));
            screen.handle(click_at(60, entry_y(5)));
            REQUIRE(demands == n);
            CHECK(screen.state().message == (n == 2 && remake ? "no" : "agreed"));
        }
    }
}

TEST_CASE("audience scene: a demand without an answer names the system of the last refusal again (#2399, #2401)",
          "[ui][audience][diplomacy]") {
    sim::AudienceView v = talking_view();
    v.star_names = {"first", "second", "third"};
    v.offers.demand = {false, false, false, false, false, true, false, false, false};
    auto texts = std::make_shared<ui::AudienceArt>(*art_with_menus());
    texts->replies[0x92] = {"leave \x93 now"};
    texts->demand_menu = {"actions", {"a", "b", "c", "d", "e", "stop spying", "g", "h", "i", "cancel"}};
    ui::AudienceScreen screen(v, texts);
    int demands = 0;
    ui::AudienceHandlers h;
    h.send = [&demands](const sim::Command& c, bool) {
        sim::CommandResult r;
        if (std::holds_alternative<sim::Demand>(c.order)) {
            ++demands;  // its score was exactly 0: no new message, and no star comes with it
        } else {
            r.reply = 0x92;
            r.offer_star = 2;
        }
        return r;
    };
    h.refresh = [&v] { return std::optional<sim::AudienceView>{v}; };
    screen.set_handlers(h);
    skip_entrance(screen);
    screen.handle(click_at(60, entry_y(0)));
    screen.handle(click_at(60, entry_y(0)));
    REQUIRE(screen.state().message == "leave third now");
    for (int n = 1; n <= 2; ++n) {
        screen.handle(click_at(60, entry_y(2)));  // demand
        REQUIRE(screen.state().level == ui::AudienceLevel::demand);
        screen.handle(click_at(60, entry_y(5)));  // stop spying
        REQUIRE(demands == n);
        CHECK(screen.state().message == "leave third now");
    }
}

TEST_CASE("audience scene: war and surrender end the audience after a click", "[ui][audience][diplomacy]") {
    ui::AudienceScreen screen(talking_view(), art_with_menus());
    std::vector<std::string> sent;
    ui::AudienceHandlers h;
    h.send = [&](const sim::Command& c, bool) {
        sent.push_back(sim::to_text(c));
        return sim::CommandResult{};
    };
    h.refresh = [] { return std::optional<sim::AudienceView>{talking_view()}; };
    screen.set_handlers(h);
    skip_entrance(screen);
    screen.handle(click_at(60, entry_y(5)));  // declare war: asks first
    CHECK(screen.state().level == ui::AudienceLevel::confirm_war);
    CHECK(sent.empty());
    screen.handle(click_at(60, entry_y(1)));  // cancel
    CHECK(sent.empty());
    screen.handle(click_at(60, entry_y(5)));
    screen.handle(click_at(60, entry_y(0)));
    REQUIRE(sent.size() == 1);
    CHECK(sent[0] == "war 0 2 1");
    CHECK(screen.closing());
    CHECK(screen.handle(click_at(300, 300)).kind == ui::Transition::Kind::pop);

    // Surrender: its question keeps the message on screen, the scene closes without another word.
    ui::AudienceScreen second(talking_view(), art_with_menus());
    second.set_handlers(h);
    skip_entrance(second);
    second.handle(click_at(60, entry_y(6)));
    CHECK(second.state().level == ui::AudienceLevel::confirm_surrender);
    CHECK(second.state().message.empty());
    CHECK(second.handle(click_at(60, entry_y(0))).kind == ui::Transition::Kind::pop);
    CHECK(sent.back() == "surrender 0 2");
}

TEST_CASE("audience scene: the empire leaves when its relations are at the bottom", "[ui][audience][diplomacy]") {
    ui::AudienceHandlers h;
    h.send = [&](const sim::Command&, bool) { return sim::CommandResult{.reply = 0x85}; };
    h.refresh = [] {
        sim::AudienceView v = talking_view();
        v.talks = false;
        return std::optional<sim::AudienceView>{v};
    };
    sim::AudienceView with_break = talking_view();
    with_break.break_enabled = {true, false, false, false, false};
    ui::AudienceScreen screen2(with_break, art_with_menus());
    screen2.set_handlers(h);
    skip_entrance(screen2);
    screen2.handle(click_at(60, entry_y(1)));          // break
    screen2.handle(click_at(60, entry_y(0)));          // the trade treaty
    CHECK(screen2.state().message == "trade signed");  // the reply first, then the last words, each with a click
    CHECK(screen2.closing());
    CHECK(screen2.handle(click_at(300, 300)).kind == ui::Transition::Kind::stay);
    CHECK(screen2.state().message == "leave");
    CHECK(screen2.handle(click_at(300, 300)).kind == ui::Transition::Kind::pop);
}

TEST_CASE("audience scene: an empire that refuses to talk leaves its room empty", "[ui][audience][diplomacy]") {
    sim::AudienceView v = talking_view();
    v.talks = false;
    ui::AudienceScreen screen(v, art_with_menus());
    CHECK(screen.state().empty_room);  // no entrance, no hologram, no movement
    const std::int32_t frame = screen.state().frame;
    for (int i = 0; i < 100; ++i) {
        (void)screen.tick();
    }
    CHECK(screen.state().frame == frame);
    CHECK(screen.handle(click_at(60, entry_y(0))).kind == ui::Transition::Kind::pop);
}

TEST_CASE("audience scene: demands and gifts pick their target from a list and send it", "[ui][audience][diplomacy]") {
    auto a = std::make_shared<ui::AudienceArt>(*art_with_menus());
    a->demand_menu = {"actions",
                      {"war on", "peace with", "break", "5%", "10%", "spying", "tech", "system", "fleet", "cancel"}};
    a->gift_menu = {"offer", {"5%", "10%", "tech", "system", "money", "cancel"}};
    a->demand_pick_headings = {"who war", "who peace", "who break"};
    a->money_heading = "how much";
    a->previous_page = "previous";
    a->next_page = "next";
    a->cancel = "cancel";
    a->tech_names.assign(83 + 20, "t");
    a->replies[0xA9] = {"agreed"};
    a->replies[0xA3] = {"thanks"};
    sim::AudienceView v = talking_view();
    v.offers.demand = {true, false, false, true, false, true, true, false, false};
    v.offers.demand_empires[0] = {1, 4};
    v.offers.demand_techs = {5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17};  // two pages
    v.offers.gift = {true, true, false, false, true};
    v.offers.gift_money = {200, 400};
    v.empire_names = {"A", "B", "C", "D", "E"};
    ui::AudienceScreen screen(v, a);
    std::vector<std::string> sent;
    ui::AudienceHandlers h;
    h.send = [&](const sim::Command& c, bool) {
        sent.push_back(sim::to_text(c));
        sim::CommandResult r;
        r.reply = std::holds_alternative<sim::Demand>(c.order) ? 0xA9 : 0xA3;
        return r;
    };
    h.refresh = [v] { return std::optional<sim::AudienceView>{v}; };
    screen.set_handlers(h);
    skip_entrance(screen);
    screen.handle(click_at(60, entry_y(2)));  // demand
    CHECK(screen.state().level == ui::AudienceLevel::demand);
    screen.handle(click_at(60, entry_y(1)));  // peace with: dim
    CHECK(screen.state().level == ui::AudienceLevel::demand);
    screen.handle(click_at(60, entry_y(0)));  // war on -> the empires
    REQUIRE(screen.state().level == ui::AudienceLevel::pick);
    CHECK(screen.state().pick.heading == "who war");
    REQUIRE(screen.state().pick.entries.size() == 3);  // B, E, cancel
    CHECK(screen.state().pick.entries[1] == "  E");
    screen.handle(click_at(60, entry_y(1)));
    REQUIRE(sent.size() == 1);
    CHECK(sent[0] == "demand 0 2 0 4");
    CHECK(screen.state().message == "agreed");
    CHECK(screen.state().level == ui::AudienceLevel::main);
    // the technology list has two pages: previous page appears on the second
    screen.handle(click_at(60, entry_y(2)));
    screen.handle(click_at(60, entry_y(6)));
    REQUIRE(screen.state().level == ui::AudienceLevel::pick);
    CHECK(screen.state().pick.entries.size() == 11 + 1 + 1);  // 11 items, next page, cancel
    screen.handle(click_at(60, entry_y(11)));                 // next page
    CHECK(screen.state().pick.entries.front() == "previous");
    CHECK(screen.state().pick.entries.size() == 1 + 2 + 1);  // previous, 2 items, cancel
    screen.handle(click_at(60, entry_y(2)));                 // the second item of the page = tech 17
    REQUIRE(sent.size() == 2);
    CHECK(sent[1] == "demand 0 2 6 17");
    // a gift: tribute directly, money from the list
    screen.handle(click_at(60, entry_y(3)));
    screen.handle(click_at(60, entry_y(0)));
    CHECK(sent[2] == "gift 0 2 0 0");
    CHECK(screen.state().message == "thanks");
    screen.handle(click_at(60, entry_y(3)));
    screen.handle(click_at(60, entry_y(4)));  // money -> amounts
    REQUIRE(screen.state().level == ui::AudienceLevel::pick);
    CHECK(screen.state().pick.heading == "how much");
    screen.handle(click_at(60, 135 + 17 * 1 + 4));  // 400: the money amounts are 17 pixels apart
    CHECK(sent[3] == "gift 0 2 4 400");
}

TEST_CASE("audience scene: the exchange of technology picks a line, asks, then sends or forgets it",
          "[ui][audience][diplomacy]") {
    auto a = std::make_shared<ui::AudienceArt>(*art_with_menus());
    a->exchange_heading = "what tech";
    a->exchange_question = "a trade?";
    a->exchange_offer = "\x80 gives \x85 for \x83.";
    a->exchange_agreed = "agreed";
    a->cancel = "cancel";
    a->tech_names.assign(83 + 20, "t");
    a->tech_names[83 + 5] = "five";
    a->tech_names[83 + 7] = "seven";
    sim::AudienceView v = talking_view();
    v.offers.exchange = {{5, 7}, {6, 0}};  // the second line: the empire is not interested
    ui::AudienceScreen screen(v, a);
    std::vector<std::string> sent;
    ui::AudienceHandlers h;
    h.send = [&](const sim::Command& c, bool) {
        sent.push_back(sim::to_text(c));
        sim::CommandResult r;
        r.answer = std::get<sim::ExchangeTech>(c.order).give != 0 ? 1 : 0;
        return r;
    };
    h.refresh = [v] { return std::optional<sim::AudienceView>{v}; };
    screen.set_handlers(h);
    skip_entrance(screen);
    screen.handle(click_at(60, entry_y(4)));  // exchange technology
    REQUIRE(screen.state().level == ui::AudienceLevel::pick);
    CHECK(screen.state().pick.heading == "what tech");
    REQUIRE(screen.state().pick.entries.size() == 3);  // two lines, cancel
    CHECK(screen.state().pick.entries[0] == "  five");
    screen.handle(click_at(60, entry_y(0)));  // the first line: is it a trade?
    REQUIRE(screen.state().level == ui::AudienceLevel::exchange_ask);
    CHECK(screen.state().pick.heading == "a trade?");
    CHECK(screen.state().message == "Speaker gives five for seven.");
    screen.handle(click_at(60, entry_y(1)));  // forget it: nothing is sent
    CHECK(sent.empty());
    CHECK(screen.state().level == ui::AudienceLevel::main);
    const std::string empty_line = screen.state().message;
    CHECK(empty_line == " ");
    screen.handle(click_at(60, entry_y(4)));
    screen.handle(click_at(60, entry_y(0)));
    REQUIRE(screen.state().message == "Speaker gives five for seven.");
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    screen.handle(escape);  // the same, also for the line at the bottom (#2580)
    CHECK(sent.empty());
    CHECK(screen.state().level == ui::AudienceLevel::main);
    CHECK(screen.state().message == empty_line);
    screen.handle(click_at(60, entry_y(4)));
    screen.handle(click_at(60, entry_y(0)));
    screen.handle(click_at(60, entry_y(0)));  // agree
    REQUIRE(sent.size() == 1);
    CHECK(sent[0] ==
          sim::to_text(sim::Command{.player = 0, .order = sim::ExchangeTech{.other = 2, .give = 7, .take = 5}}));
    CHECK(screen.state().message == "agreed");
    screen.handle(click_at(60, entry_y(4)));
    screen.handle(click_at(60, entry_y(1)));  // a line the empire is not interested in is sent at once
    REQUIRE(sent.size() == 2);
    CHECK(sent[1] ==
          sim::to_text(sim::Command{.player = 0, .order = sim::ExchangeTech{.other = 2, .give = 0, .take = 6}}));
}

// 1.31 keeps the line of a technology that was demanded a moment before; with the repair the result names it (#1227).
TEST_CASE("audience scene: a demanded technology leaves the list of the exchange", "[ui][audience][diplomacy]") {
    for (const bool fix : {false, true}) {
        CAPTURE(fix);
        auto a = std::make_shared<ui::AudienceArt>(*art_with_menus());
        a->demand_menu = {
            "actions", {"war on", "peace with", "break", "5%", "10%", "spying", "tech", "system", "fleet", "cancel"}};
        a->exchange_heading = "what tech";
        a->cancel = "cancel";
        a->tech_names.assign(83 + 20, "t");
        sim::AudienceView v = talking_view();
        v.offers.demand = {false, false, false, false, false, false, true, false, false};
        v.offers.demand_techs = {5, 6};
        v.offers.exchange = {{5, 7}, {6, 8}};
        ui::AudienceScreen screen(v, a);
        ui::AudienceHandlers h;
        h.send = [&](const sim::Command& c, bool) {
            sim::CommandResult r;
            r.answer = 1;
            r.reply = 0xA9;
            if (fix) {
                r.exchange_lines_gone = {std::get<sim::Demand>(c.order).target};
            }
            return r;
        };
        h.refresh = [v] { return std::optional<sim::AudienceView>{v}; };
        screen.set_handlers(h);
        skip_entrance(screen);
        screen.handle(click_at(60, entry_y(2)));  // demand
        screen.handle(click_at(60, entry_y(6)));  // a technology
        screen.handle(click_at(60, entry_y(0)));  // the first one
        screen.handle(click_at(60, entry_y(4)));  // exchange technology
        REQUIRE(screen.state().level == ui::AudienceLevel::pick);
        CHECK(screen.state().pick.entries.size() == (fix ? 2 : 3));  // with cancel
    }
}

TEST_CASE("audience scene: the system demand and gift list the stars the save layer found",
          "[ui][audience][diplomacy]") {
    auto a = std::make_shared<ui::AudienceArt>(*art_with_menus());
    a->demand_menu = {"actions",
                      {"war on", "peace with", "break", "5%", "10%", "spying", "tech", "system", "fleet", "cancel"}};
    a->gift_menu = {"offer", {"5%", "10%", "tech", "system", "money", "cancel"}};
    a->system_demand_heading = "give \x84 a system";
    a->system_gift_heading = "offer \x80 a system";
    a->cancel = "cancel";
    sim::AudienceView v = talking_view();
    v.offers.demand = {false, false, false, false, false, false, false, true, false};
    v.offers.gift = {false, false, false, true, false};
    v.offers.demand_systems = {3, 5};
    v.offers.gift_systems = {4};
    v.star_names = {"s0", "s1", "s2", "s3", "s4", "s5"};
    ui::AudienceScreen screen(v, a);
    std::vector<std::string> sent;
    ui::AudienceHandlers h;
    h.send = [&](const sim::Command& c, bool) {
        sent.push_back(sim::to_text(c));
        return sim::CommandResult{};
    };
    h.refresh = [v] { return std::optional<sim::AudienceView>{v}; };
    screen.set_handlers(h);
    skip_entrance(screen);
    screen.handle(click_at(60, entry_y(2)));  // demand
    screen.handle(click_at(60, entry_y(7)));  // surrender system
    REQUIRE(screen.state().level == ui::AudienceLevel::pick);
    CHECK(screen.state().pick.heading == "give Speaker a system");
    REQUIRE(screen.state().pick.entries.size() == 3);
    CHECK(screen.state().pick.entries[1] == "  s5");
    screen.handle(click_at(60, entry_y(1)));
    REQUIRE(sent.size() == 1);
    CHECK(sent[0] == "demand 0 2 7 5");
    screen.handle(click_at(60, entry_y(3)));  // gift
    screen.handle(click_at(60, entry_y(3)));  // system
    REQUIRE(screen.state().level == ui::AudienceLevel::pick);
    CHECK(screen.state().pick.heading == "offer Speaker a system");
    screen.handle(click_at(60, entry_y(0)));
    REQUIRE(sent.size() == 2);
    CHECK(sent[1] == "gift 0 2 3 4");
}

TEST_CASE("audience scene: with star dots the system picker is a map, a click near a candidate star picks it",
          "[ui][audience][diplomacy]") {
    auto a = std::make_shared<ui::AudienceArt>(*art_with_menus());
    a->demand_menu = {"actions",
                      {"war on", "peace with", "break", "5%", "10%", "spying", "tech", "system", "fleet", "cancel"}};
    a->system_demand_heading = "give \x84 a system";
    a->map_heading = "choose";
    a->cancel = "cancel";
    sim::AudienceView v = talking_view();
    v.offers.demand = {false, false, false, false, false, false, false, true, false};
    v.offers.demand_systems = {1};
    v.star_names = {"s0", "s1", "s2"};
    v.star_dots = {{20, 200, -1}, {100, 220, 2}, {102, 222, -1}};
    ui::AudienceScreen screen(v, a);
    std::vector<std::string> sent;
    ui::AudienceHandlers h;
    h.send = [&](const sim::Command& c, bool) {
        sent.push_back(sim::to_text(c));
        return sim::CommandResult{};
    };
    h.refresh = [v] { return std::optional<sim::AudienceView>{v}; };
    screen.set_handlers(h);
    skip_entrance(screen);
    screen.handle(click_at(60, entry_y(2)));  // demand
    screen.handle(click_at(60, entry_y(7)));  // system
    REQUIRE(screen.state().map_pick);
    CHECK(screen.state().pick.heading == "choose");
    CHECK(screen.state().message == "give Speaker a system");
    screen.handle(click_at(20, 200));  // a star that is no candidate: nothing happens
    CHECK(sent.empty());
    screen.handle(click_at(102, 222));  // that one neither (the nearest candidate is 2 pixels away: the pick takes it)
    REQUIRE(sent.size() == 1);
    CHECK(sent[0] == "demand 0 2 7 1");
    CHECK_FALSE(screen.state().map_pick);
}

TEST_CASE("audience scene: the counter-offer names its item (BC, tribute, technology, system)",
          "[ui][audience][diplomacy]") {
    const auto text_for = [](std::int32_t kind, std::int32_t bc, std::int32_t tech, std::int32_t star,
                             std::int32_t tribute) {
        sim::AudienceView v = talking_view();
        v.star_names = {"star-a", "star-b", "star-c"};
        ui::AudienceScreen screen(v, art_with_menus());
        ui::AudienceHandlers h;
        h.send = [=](const sim::Command&, bool) {
            sim::CommandResult r;
            r.offer_kind = kind;
            r.offer_bc = bc;
            r.offer_tech = tech;
            r.offer_star = star;
            r.offer_tribute = tribute;
            return r;
        };
        h.refresh = [v] { return std::optional<sim::AudienceView>{v}; };
        screen.set_handlers(h);
        skip_entrance(screen);
        screen.handle(click_at(60, entry_y(0)));
        screen.handle(click_at(60, entry_y(3)));
        return screen.state().message;
    };
    CHECK(text_for(1, 800, 0, 0, 0) == "pay 800 BC now");
    CHECK(text_for(3, 0, 0, 0, 2) == "pay 10% tribute now");
    CHECK(text_for(3, 0, 0, 0, 1) == "pay 5% tribute now");
    CHECK(text_for(4, 0, 2, 0, 0) == "pay drive now");
    CHECK(text_for(2, 0, 0, 1, 0) == "pay star-b system now");
}

TEST_CASE("audience scene: the statement of an empire that comes by itself", "[ui][audience][reports]") {
    sim::AudienceView v = view();
    v.statement = true;
    v.refusal_message = 1;
    v.facts = {{0x87, "third"}, {0x82, "fact"}};
    CHECK(ui::fill_audience_text("\x87 \x82 \x83", v, "Mrr", "Psi") == "third fact Speaker");
    ui::AudienceScreen screen(v, art());
    // Moving the pointer does nothing, the first click skips the entrance, the next one ends the scene: no menu.
    CHECK(screen.handle(move_to(320, 300)).kind == ui::Transition::Kind::stay);
    CHECK(screen.handle(click_at(320, 300)).kind == ui::Transition::Kind::stay);
    CHECK(screen.handle(click_at(320, 300)).kind == ui::Transition::Kind::pop);
}

TEST_CASE("audience scene: the exchange lines stay as they are until a command builds them again",
          "[ui][audience][diplomacy]") {
    auto a = std::make_shared<ui::AudienceArt>(*art_with_menus());
    a->cancel = "cancel";
    a->tech_names.assign(83 + 20, "t");
    for (std::size_t k = 0; k < 20; ++k) {
        a->tech_names[83 + k] = std::to_string(k);
    }
    sim::AudienceView v = talking_view();
    v.offers.exchange = {{5, 7}};
    ui::AudienceScreen screen(v, a);
    std::optional<std::vector<std::pair<std::uint16_t, std::uint16_t>>> lines;
    bool war = false;
    ui::AudienceHandlers h;
    h.send = [&](const sim::Command&, bool) { return sim::CommandResult{.reply = 0x85, .exchange_lines = lines}; };
    h.refresh = [&] {  // the game would find other lines now
        sim::AudienceView fresh = talking_view();
        fresh.offers.exchange = {{9, 1}};
        fresh.enabled[static_cast<std::size_t>(sim::AudienceEntry::demand)] = !war;
        return std::optional<sim::AudienceView>{fresh};
    };
    screen.set_handlers(h);
    skip_entrance(screen);
    const auto first_line = [&] {
        screen.handle(click_at(60, entry_y(4)));
        return screen.state().level == ui::AudienceLevel::pick ? screen.state().pick.entries.at(0) : std::string{"dim"};
    };
    const auto propose = [&] {
        screen.handle(click_at(60, entry_y(0)));
        screen.handle(click_at(60, entry_y(0)));
    };
    propose();
    CHECK(first_line() == "  5");
    screen.handle(click_at(60, entry_y(1)));  // cancel
    lines = {{8, 2}, {3, 4}};
    propose();
    CHECK(first_line() == "  8");
    screen.handle(click_at(60, entry_y(2)));
    lines.emplace();
    propose();
    CHECK(first_line() == "dim");  // nothing to exchange any more
    lines = {{8, 2}};
    war = true;
    propose();
    CHECK(first_line() == "dim");  // nor in a war
}

namespace {

// The changed columns given as ranges first..last.
ui::AudienceColumns columns(std::initializer_list<std::pair<int, int>> spans) {
    ui::AudienceColumns out;
    for (const auto& [first, last] : spans) {
        for (int x = first; x <= last; ++x) {
            out.set(static_cast<std::size_t>(x));
        }
    }
    return out;
}

// A change of one row: its range and the pixels inside it.
ui::AudienceRowChange drawn(int first, int last) {
    return {.first = first, .last = last, .pixels = columns({{first, last}})};
}

}  // namespace

TEST_CASE("audience scene: the outline above a message shows where its row was copied to the screen",
          "[ui][audience]") {
    constexpr auto kStart = static_cast<std::int32_t>(ui::kAudienceEntranceFrames);
    ui::AudienceArt art;
    art.loop_changes.resize(ui::kAudienceLoopPictures);
    art.entrance_changes.resize(ui::kAudienceEntranceFrames);
    art.loop_changes[0][100] = drawn(160, 167);
    art.loop_changes[1][100] = drawn(169, 174);
    art.loop_changes[2][100] = {.first = 240, .last = 250, .pixels = columns({{240, 240}, {250, 250}})};  // with a hole
    ui::AudienceState state;
    state.room = 20;
    state.cut = true;  // a click ended the entrance: the hologram starts with its first frame
    state.frame = 10;
    std::vector<ui::AudienceRowText> texts{{.first = 0, .last = 90, .outline = columns({{100, 400}})}};
    const auto outline = [&] { return ui::audience_outline(art, state, 100, texts); };
    CHECK(outline().none());  // the entrance: no text yet
    state.frame = kStart;
    CHECK(outline() == columns({{160, 167}}));
    ++state.frame;
    CHECK(outline() == columns({{160, 175}}));  // groups of four pixels are copied
    ++state.frame;
    CHECK(outline() == columns({{160, 175}, {240, 251}}));
    CHECK(ui::audience_outline(art, state, 99, texts).none());

    SECTION(
        "a complete entrance: the hologram starts with its second frame, the entrance's last one was marked twice") {
        state.cut = false;
        state.room = kStart - 1;
        art.entrance_changes.back()[100] = drawn(120, 123);
        state.frame = kStart;
        CHECK(outline() == columns({{120, 123}}));
        ++state.frame;  // one span from the first to the last mark
        CHECK(outline() == columns({{120, 175}}));
    }
    SECTION("the outline of a message that is gone stays in the holes of the hologram's pictures") {
        texts = {{.first = 1, .last = 90, .outline = columns({{100, 400}})}, {.first = 0, .last = 0}};
        CHECK(outline() == columns({{160, 175}, {241, 249}, {251, 251}}));
    }
    SECTION("a text that covers the row clears it, and the next one is copied as a whole") {
        texts = {{.first = 1, .last = 90, .covers = true, .left = 80},
                 {.first = 0, .last = 0, .outline = columns({{100, 400}})}};
        CHECK(outline() == columns({{100, 400}}));
    }
    SECTION("the pointer marks its rectangle too") {
        state.pointer = {{.age = 0, .at = {300, 90}}};
        CHECK(outline() == columns({{160, 175}, {240, 327}}));
        state.pointer = {{.age = 0, .at = {300, 101}}};
        CHECK(outline() == columns({{160, 175}, {240, 251}}));
    }
    SECTION("the round's last frame takes the row back from the background, so an old outline goes there") {
        art.loop_changes[31][100] = drawn(200, 243);
        state.frame = kStart + 40;
        texts = {{.first = 35, .last = 90, .outline = columns({{100, 400}})}, {.first = 0, .last = 34}};
        CHECK(outline() == columns({{160, 175}, {244, 251}}));
    }
    SECTION("many rounds later nothing is different") {
        art.loop_changes[31][100] = drawn(200, 243);
        for (std::size_t n = 32; n < ui::kAudienceLoopPictures; ++n) {
            art.loop_changes[n] = art.loop_changes[n - 31];
        }
        texts = {{.first = 10, .last = 5000, .outline = columns({{100, 400}})},
                 {.first = 0, .last = 9, .outline = columns({{50, 90}, {210, 230}})}};
        for (std::int32_t n = 100; n < 131; ++n) {
            state.frame = kStart + n;
            const auto near = outline();
            state.frame += 31 * 40;
            CHECK(outline() == near);
        }
    }
}

TEST_CASE("audience scene: a click during the entrance leaves the room as far as it was drawn", "[ui][audience]") {
    auto a = std::make_shared<ui::AudienceArt>();
    render::Framebuffer8 room(ui::kScreenSize);
    for (std::size_t n = 0; n < ui::kAudienceEntranceFrames; ++n) {
        room.fill(static_cast<std::uint8_t>(100 + n));
        a->entrance.push_back(room);
    }
    room.put({1, 0}, 7);  // the hologram's first picture covers one pixel, the second one two
    a->loop.push_back(room);
    room.put({2, 0}, 8);
    a->loop.push_back(room);
    a->hologram_since.assign(static_cast<std::size_t>(ui::kScreenSize.w * ui::kScreenSize.h), 255);
    a->hologram_since[1] = 0;
    a->hologram_since[2] = 1;
    ui::AudienceScreen screen(view(), a);
    while (screen.state().frame < 5) {
        (void)screen.tick();
    }
    (void)screen.handle(click_at(400, 300));
    CHECK(screen.state().room == 5);
    while (screen.state().frame < static_cast<std::int32_t>(ui::kAudienceEntranceFrames)) {
        (void)screen.tick();
    }
    ui::Surface surface;
    screen.draw(surface);
    CHECK(surface.pixels().at({0, 0}) == 105);
    CHECK(surface.pixels().at({1, 0}) == 7);
    CHECK(surface.pixels().at({2, 0}) == 105);
    ui::AudienceState state = screen.state();
    state.room = static_cast<std::int32_t>(ui::kAudienceEntranceFrames) - 1;  // not cut
    ui::draw_audience(surface, *a, view(), state);
    CHECK(surface.pixels().at({0, 0}) == 137);
}

TEST_CASE("audience scene: a click during the entrance's last picture only ends the entrance", "[ui][audience]") {
    auto v = view();
    v.statement = true;
    v.talks = false;
    ui::AudienceScreen screen(v, std::make_shared<ui::AudienceArt>());
    while (screen.state().frame + 1 < static_cast<std::int32_t>(ui::kAudienceEntranceFrames)) {
        (void)screen.tick();
    }
    CHECK(screen.handle(click_at(400, 300)).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().cut);
    CHECK(screen.state().room + 1 == static_cast<std::int32_t>(ui::kAudienceEntranceFrames));
    CHECK(screen.handle(click_at(400, 300)).kind == ui::Transition::Kind::pop);
}

TEST_CASE("audience scene: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][audience][speed]") {
    speed_test::check_screen_speed([] { return std::make_unique<ui::AudienceScreen>(view(), art()); });
}

TEST_CASE("audience scene: another human who wants more is offered what the first one can give",
          "[ui][audience][hotseat]") {
    auto art = std::make_shared<ui::AudienceArt>(*art_with_menus());
    art->better_menu = {"more", {"system", "technology", "money", "cancel"}};
    art->better_wanted = "wants more";
    sim::AudienceView talk = talking_view();
    talk.offers.gift_systems = {4};  // no technology, no money: their lines are left out
    art->friendly[0x8A] = false;
    ui::AudienceScreen screen(talk, art);
    std::vector<std::string> sent;
    ui::HumanAnswer answered;
    ui::AudienceHandlers h;
    h.send = [&](const sim::Command& c, bool) {
        sent.push_back(sim::to_text(c));
        return sim::CommandResult{.reply = 0x8A};
    };
    h.refresh = [&] { return std::optional<sim::AudienceView>{talk}; };
    h.ask_human = [&](const sim::Command&, const std::vector<std::uint16_t>&, render::Point, ui::HumanAnswer answer) {
        answered = std::move(answer);
        return std::unique_ptr<ui::Screen>{std::make_unique<ui::AudienceScreen>(talk, art)};
    };
    int changes = 0;
    h.sides_changed = [&]() -> std::uint8_t {
        ++changes;
        return static_cast<std::uint8_t>(14 + changes % 3);
    };
    h.describe_system = [](std::int32_t) {
        return ui::AudienceSystem{
            .name = "star", .heading = "ask", .accept = "yes", .reject = "no", .question = "this?"};
    };
    screen.set_handlers(h);
    skip_entrance(screen);
    const auto ask_for_more = [&] {
        screen.handle(click_at(60, entry_y(0)));
        CHECK(screen.handle(click_at(60, entry_y(0))).kind == ui::Transition::Kind::push);
        REQUIRE(answered);
        answered(2, {60, entry_y(1)});
        CHECK(screen.state().level == ui::AudienceLevel::better);
        CHECK(screen.state().message == "wants more");
        CHECK(screen.state().pick.entries == std::vector<std::string>{"system", "cancel"});
        CHECK(screen.state().selected == 1);  // the entry under the pointer
    };
    ask_for_more();
    screen.handle(click_at(60, entry_y(1)));  // cancel: the proposal is refused
    REQUIRE(sent.size() == 1);
    CHECK(sent[0] == "declined propose 0 2 7 0");
    CHECK(changes == 2);                    // to the other human and back (#411)
    CHECK(screen.music_theme() == 14 + 2);  // a hostile answer plays the theme drawn when the sides changed back
    CHECK(screen.state().level == ui::AudienceLevel::main);
    ask_for_more();
    screen.handle(click_at(60, entry_y(0)));
    const ui::Transition asked = screen.handle(click_at(60, entry_y(0)));  // the only star
    CHECK(asked.kind == ui::Transition::Kind::renew);  // the scene fades out first and does not fade in (#291)
    CHECK(asked.fade_out);
    CHECK_FALSE(asked.fade_in);
    CHECK(screen.state().level != ui::AudienceLevel::system_ask);
    screen.renewed();
    CHECK(screen.state().level == ui::AudienceLevel::system_ask);
    CHECK(screen.state().message == "this?");
    screen.handle(click_at(60, 123 + 4));  // the two answers stand higher than the other menus
    REQUIRE(sent.size() == 2);
    CHECK(sent[1] == "agreed propose 0 2 7 0 2 4");
    CHECK(changes == 5);  // there, back, and to the question about the system: nothing changes back after it
    CHECK_FALSE(screen.state().system.has_value());
}

TEST_CASE("audience scene: with the repair the one who offers a system asks, in his own scene (#1384)",
          "[ui][audience][hotseat]") {
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        auto art = std::make_shared<ui::AudienceArt>(*art_with_menus());
        art->better_menu = {"more", {"system", "technology", "money", "cancel"}};
        auto asker = std::make_shared<ui::AudienceArt>(*art);
        asker->header = "the one who offers";
        sim::AudienceView talk = talking_view();
        talk.offers.gift_systems = {4};
        ui::AudienceScreen screen(talk, art);
        ui::HumanAnswer answered;
        int changes = 0;
        std::vector<std::string> sent;
        ui::AudienceHandlers h;
        h.send = [&](const sim::Command& c, bool) {
            sent.push_back(sim::to_text(c));
            return sim::CommandResult{.reply = 0x8A};
        };
        h.refresh = [&] { return std::optional<sim::AudienceView>{talk}; };
        h.ask_human = [&](const sim::Command&, const std::vector<std::uint16_t>&, render::Point,
                          ui::HumanAnswer answer) {
            answered = std::move(answer);
            return std::unique_ptr<ui::Screen>{std::make_unique<ui::AudienceScreen>(talk, art)};
        };
        h.sides_changed = [&]() -> std::uint8_t {
            ++changes;
            return 14;
        };
        h.describe_system = [&](std::int32_t) {
            ui::AudienceSystem out{.accept = "yes", .reject = "no", .question = "this?"};
            if (repaired) {
                out.asks = asker;
            }
            return out;
        };
        screen.set_handlers(h);
        skip_entrance(screen);
        screen.handle(click_at(60, entry_y(0)));
        (void)screen.handle(click_at(60, entry_y(0)));
        REQUIRE(answered);
        answered(2, {60, entry_y(1)});
        screen.handle(click_at(60, entry_y(0)));
        (void)screen.handle(click_at(60, entry_y(0)));
        CHECK(&screen.art_shown() == art.get());
        screen.renewed();
        REQUIRE(screen.state().level == ui::AudienceLevel::system_ask);
        CHECK(&screen.art_shown() == (repaired ? asker.get() : art.get()));
        CHECK(screen.state().message == "this?");
        (void)screen.handle(click_at(60, 123 + 4));
        // The answer, its reply and the draws at every change of sides are the same with and without it.
        CHECK(&screen.art_shown() == art.get());
        CHECK(sent == std::vector<std::string>{"agreed propose 0 2 7 0 2 4"});
        CHECK(changes == 3);
    }
}

TEST_CASE("audience scene: money is a better offer only where the gift menu has it, too (#1155)",
          "[ui][audience][hotseat]") {
    for (const bool enough : {false, true}) {
        CAPTURE(enough);
        auto art = std::make_shared<ui::AudienceArt>(*art_with_menus());
        art->better_menu = {"more", {"system", "technology", "money", "cancel"}};
        sim::AudienceView talk = talking_view();
        talk.offers.gift_systems = {4};
        talk.offers.gift_money = {20, 40,
                                  60};  // the amounts are there for any treasury, the rules take more than 100 BC
        talk.offers.gift[4] = enough;
        ui::AudienceScreen screen(talk, art);
        ui::HumanAnswer answered;
        ui::AudienceHandlers h;
        h.send = [](const sim::Command&, bool) { return sim::CommandResult{.reply = 0x8A}; };
        h.refresh = [&] { return std::optional<sim::AudienceView>{talk}; };
        h.ask_human = [&](const sim::Command&, const std::vector<std::uint16_t>&, render::Point,
                          ui::HumanAnswer answer) {
            answered = std::move(answer);
            return std::unique_ptr<ui::Screen>{std::make_unique<ui::AudienceScreen>(talk, art)};
        };
        screen.set_handlers(h);
        skip_entrance(screen);
        screen.handle(click_at(60, entry_y(0)));
        (void)screen.handle(click_at(60, entry_y(0)));
        REQUIRE(answered);
        answered(2, {60, entry_y(1)});
        CHECK(screen.state().pick.entries == (enough ? std::vector<std::string>{"system", "money", "cancel"}
                                                     : std::vector<std::string>{"system", "cancel"}));
    }
}

TEST_CASE("audience scene: Escape at the question about a system gives the computer back (#691)",
          "[ui][audience][hotseat]") {
    for (const bool escape : {false, true}) {
        CAPTURE(escape);
        auto art = std::make_shared<ui::AudienceArt>(*art_with_menus());
        art->better_menu = {"more", {"system", "technology", "money", "cancel"}};
        sim::AudienceView talk = talking_view();
        talk.offers.gift_systems = {4};
        ui::AudienceScreen screen(talk, art);
        ui::HumanAnswer answered;
        std::weak_ptr<void> other_sits;
        ui::AudienceHandlers h;
        h.send = [](const sim::Command&, bool) { return sim::CommandResult{.reply = 0x8A}; };
        h.refresh = [&] { return std::optional<sim::AudienceView>{talk}; };
        h.ask_human = [&](const sim::Command&, const std::vector<std::uint16_t>&, render::Point,
                          ui::HumanAnswer answer) {
            answered = std::move(answer);
            return std::unique_ptr<ui::Screen>{std::make_unique<ui::AudienceScreen>(talk, art)};
        };
        h.describe_system = [](std::int32_t) { return ui::AudienceSystem{.accept = "yes", .reject = "no"}; };
        h.other_answers = [&]() -> std::shared_ptr<void> {
            auto seat = std::make_shared<int>(1);
            other_sits = seat;
            return seat;
        };
        screen.set_handlers(h);
        skip_entrance(screen);
        screen.handle(click_at(60, entry_y(0)));
        (void)screen.handle(click_at(60, entry_y(0)));
        REQUIRE(answered);
        answered(2, {60, entry_y(1)});
        screen.handle(click_at(60, entry_y(0)));
        (void)screen.handle(click_at(60, entry_y(0)));
        screen.renewed();
        REQUIRE(screen.state().level == ui::AudienceLevel::system_ask);
        CHECK_FALSE(other_sits.expired());
        ui::InputEvent e = click_at(60, 123 + 4);
        if (escape) {
            e = {};
            e.type = ui::InputEvent::Type::key_down;
            e.key = ui::Key::escape;
        }
        (void)screen.handle(e);
        CHECK(screen.state().level == ui::AudienceLevel::main);
        CHECK(other_sits.expired());
    }
}

TEST_CASE("audience scene: the lines of the menu touch each other and are as wide as the original's (#971)",
          "[ui][audience]") {
    ui::AudienceScreen screen(talking_view(), art_with_menus());
    ui::AudienceHandlers h;
    h.send = [](const sim::Command&, bool) { return sim::CommandResult{}; };
    h.refresh = [] { return std::optional<sim::AudienceView>{talking_view()}; };
    screen.set_handlers(h);
    skip_entrance(screen);
    // The table of the running original: line i has x 10..255, y 138 + 21 i .. 159 + 21 i, the first hit counts.
    const auto lit = [&screen](std::int32_t x, std::int32_t y) {
        screen.handle(move_to(x, y));
        return screen.state().selected;
    };
    REQUIRE(lit(60, entry_y(2)) == 2);
    CHECK(lit(255, 138) == 0);
    CHECK(lit(255, 201) == 2);  // the row it shares with the next line
    CHECK(lit(10, 202) == 3);
    CHECK(lit(220, 264) == 5);
    CHECK(lit(220, 265) == 6);
    CHECK(lit(256, 145) == 6);  // beside the lines the last one stays lit
    CHECK(lit(60, 137) == 6);
}

TEST_CASE("audience scene: only Classic wants the pointer on the star itself in the small map", "[ui][audience]") {
    auto a = std::make_shared<ui::AudienceArt>(*art_with_menus());
    a->demand_menu = {"actions",
                      {"war on", "peace with", "break", "5%", "10%", "spying", "tech", "system", "fleet", "cancel"}};
    a->map_heading = "choose";
    a->cancel = "cancel";
    sim::AudienceView v = talking_view();
    v.offers.demand = {false, false, false, false, false, false, false, true, false};
    v.offers.demand_systems = {0, 1};
    v.star_names = {"s0", "s1", "s2"};
    v.star_dots = {{20, 200, -1, 18, 198}, {100, 220, 2, 98, 218}, {60, 240, -1, 58, 238}};
    for (const bool original : {true, false}) {
        CAPTURE(original);
        ui::AudienceScreen screen(v, a);
        screen.set_original_map(original);
        std::vector<std::string> sent;
        ui::AudienceHandlers h;
        h.send = [&](const sim::Command& c, bool) {
            sent.push_back(sim::to_text(c));
            return sim::CommandResult{};
        };
        h.refresh = [v] { return std::optional<sim::AudienceView>{v}; };
        screen.set_handlers(h);
        skip_entrance(screen);
        screen.handle(click_at(60, entry_y(2)));
        screen.handle(click_at(60, entry_y(7)));
        REQUIRE(screen.state().map_pick);
        screen.handle(click_at(60, 240));  // no candidate
        CHECK(sent.empty());
        screen.handle(click_at(104, 220));  // one pixel beside the field of star 1
        CHECK(sent.size() == (original ? 0U : 1U));
        if (original) {
            screen.handle(click_at(103, 223));
            REQUIRE(sent.size() == 1);
        }
        CHECK(sent[0] == "demand 0 2 7 1");
    }
}

// Seen in the original (2026-12-27, #1560): letters, the space bar and Escape do nothing, Enter is a click.
TEST_CASE("audience scene: Classic knows no key but Enter", "[ui][audience][classic]") {
    using ui::Key;
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        auto made = std::make_unique<ui::AudienceScreen>(view(), art());
        made->set_escape_leaves(!classic);
        const auto& state = made->state();
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        walk.point({300, 300});
        walk.letter('x');
        CHECK(state.cut == !classic);
        if (classic) {
            walk.press_quickly(Key::space);
            walk.press_quickly(Key::escape);
            for (const int number : {1, 3, 10}) {
                walk.function(static_cast<std::uint8_t>(number));  // the entrance goes on as well (#2063)
            }
            CHECK_FALSE(state.cut);
            walk.press_quickly(Key::enter);
            CHECK(state.cut);
            CHECK(walk.stack.size() == 1);
        }
        // In the menu a function key is Good Bye in the original (seen 2026-12-27, #1560).
        walk.wait(2 * ui::AudienceScreen::kTicksPerFrame);
        walk.function(3);
        walk.wait(60);  // the fade
        CHECK(walk.stack.finished() == classic);
    }
}

TEST_CASE("audience scene: Escape with a line held chooses nothing in the menu that comes back", "[ui][audience]") {
    auto owned = std::make_unique<ui::AudienceScreen>(talking_view(), art_with_menus());
    ui::AudienceScreen& screen = *owned;
    ui::AudienceHandlers h;
    h.send = [](const sim::Command&, bool) { return sim::CommandResult{}; };
    screen.set_handlers(h);
    skip_entrance(screen);
    ui::ScreenStack stack;
    stack.push(std::move(owned));
    const auto mouse = [&stack](ui::InputEvent::Type type) {
        ui::InputEvent e = click_at(60, entry_y(0));
        e.type = type;
        stack.handle(e);
    };
    mouse(ui::InputEvent::Type::mouse_down);
    mouse(ui::InputEvent::Type::mouse_up);
    REQUIRE(screen.state().level != ui::AudienceLevel::main);  // the submenu of the treaties
    mouse(ui::InputEvent::Type::mouse_down);
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    stack.handle(escape);
    REQUIRE(screen.state().level == ui::AudienceLevel::main);
    mouse(ui::InputEvent::Type::mouse_up);
    CHECK(screen.state().level == ui::AudienceLevel::main);
}

// The guide of the tutorial and of campaigns: it shuts out other clicks as soon as it marks a line (#2406).
TEST_CASE("audience scene: the guide marks Good Bye only when the menu is there", "[ui][audience][tutorial]") {
    for (const bool original : {false, true}) {
        CAPTURE(original);
        auto lettered = std::make_shared<ui::AudienceArt>(*art_with_menus());
        lettered->fonts = std::make_shared<render::FontSet>();  // the mark stands round the words
        auto made = std::make_unique<ui::AudienceScreen>(talking_view(), std::move(lettered));
        ui::AudienceScreen& screen = *made;
        ui::ScreenStack stack;
        stack.set_original_keys([original] { return original; });
        stack.push(std::move(made));
        CHECK(screen.remake_input() == !original);  // before any input
        const auto marked = [&screen] {
            ui::GuideAnswer out;
            screen.guide_place({.part = ui::GuidePart::button, .button = ui::GuideButton::leave}, out);
            return out.mark.has_value();
        };
        CHECK_FALSE(marked());
        skip_entrance(screen);
        CHECK(marked());
    }
}
