// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The message log window (#293) and the box of a run of turns (#294): filter, scrolling, jumps, keys. No game data:
// without pictures the screens work the same and draw nothing.
#include "openmoo2/ui/message_log_screen.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/run_status_screen.hpp"

using namespace openmoo2;
using Kind = ui::Transition::Kind;

namespace {

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point p, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = p;
    e.button = button;
    return e;
}
// Input events for the screen under test.
ui::InputEvent key(ui::Key k, char c = 0) {
    ui::InputEvent e;
    e.key = k;
    e.character = c;
    return e;
}
// The middle of a rectangle.
render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}
// Made-up events, newest first.
std::vector<TurnEvent> events(int count) {
    std::vector<TurnEvent> out;
    for (int i = 0; i < count; ++i) {  // newest first
        TurnEvent e;
        e.kind = static_cast<EventKind>(i % static_cast<int>(kEventKindCount));
        e.turn = count - i;
        e.text = "message " + std::to_string(i);
        e.place = i % 2 == 0 ? EventPlace::star : EventPlace::none;
        e.number = i;
        out.push_back(e);
    }
    return out;
}

// The screen and what it reported.
struct Fixture {
    std::vector<TurnEvent> jumped{};
    std::vector<std::uint8_t> filters{};
    ui::MessageLogScreen screen;
    explicit Fixture(int count = 40, std::uint8_t mask = kAllEventKinds)
        : screen(
              nullptr, events(count), Language::english, mask,
              [this](const TurnEvent& e) {
                  jumped.push_back(e);
                  return ui::Transition::push(std::make_unique<ui::RunStatusScreen>(nullptr, "", "", nullptr, nullptr));
              },
              [this](std::uint8_t m) { filters.push_back(m); }) {}
};

}  // namespace

TEST_CASE("message log window: the filter shows only the chosen kinds", "[ui][log]") {
    Fixture f(70);
    CHECK(f.screen.shown().size() == 70);
    f.screen.handle(key(ui::Key::character, '3'));  // hide the third kind (fleets)
    CHECK(f.screen.shown().size() == 60);
    CHECK(f.screen.mask() == (kAllEventKinds & ~(1U << 2)));
    for (const TurnEvent& e : f.screen.shown()) {
        CHECK(e.kind != EventKind::fleet);
    }
    REQUIRE(f.filters.size() == 1);
    f.screen.handle(key(ui::Key::character, '0'));  // all kinds again
    CHECK(f.screen.shown().size() == 70);
    CHECK(f.filters.size() == 2);
    // The switch of a kind is a click on it.
    f.screen.handle(mouse(ui::InputEvent::Type::mouse_down, middle(ui::log_chip_rect(0))));
    CHECK(f.screen.shown().size() == 60);
    CHECK(f.screen.shown().front().kind != EventKind::colony);
}

TEST_CASE("message log window: a click on a message with a place goes there, one without does not", "[ui][log]") {
    Fixture f;
    // Row 0 has a star, row 1 has none.
    ui::Transition none = f.screen.handle(mouse(ui::InputEvent::Type::mouse_down, middle(ui::log_row_rect(1))));
    CHECK(none.kind == Kind::stay);
    CHECK(f.jumped.empty());
    ui::Transition go = f.screen.handle(mouse(ui::InputEvent::Type::mouse_down, middle(ui::log_row_rect(0))));
    CHECK(go.kind == Kind::replace);  // the log makes room for the place
    REQUIRE(f.jumped.size() == 1);
    CHECK(f.jumped.front().text == "message 0");
    CHECK(f.jumped.front().place == EventPlace::star);
}

TEST_CASE("message log window: the wheel, the keys and the filter scroll the list", "[ui][log]") {
    Fixture f(60);
    CHECK(f.screen.scroller().first() == 0);
    ui::InputEvent wheel = mouse(ui::InputEvent::Type::mouse_wheel, middle(ui::log_row_rect(3)));
    wheel.wheel = -1;
    wheel.button = ui::MouseButton::middle;
    f.screen.handle(wheel);
    CHECK(f.screen.scroller().first() == 3);
    f.screen.handle(key(ui::Key::end));
    CHECK(f.screen.scroller().first() == 60 - ui::kLogRowsVisible);
    f.screen.handle(key(ui::Key::home));
    CHECK(f.screen.scroller().first() == 0);
    f.screen.handle(mouse(ui::InputEvent::Type::mouse_move, middle(ui::log_row_rect(0))));
    REQUIRE(f.screen.focus());
    CHECK(*f.screen.focus() == 0);
    f.screen.handle(key(ui::Key::down));
    CHECK(*f.screen.focus() == 1);
    // Enter goes to the message with the focus when it has a place; this one has none: it closes.
    CHECK(f.screen.handle(key(ui::Key::enter)).kind == Kind::pop);
    f.screen.handle(key(ui::Key::up));
    CHECK(f.screen.handle(key(ui::Key::enter)).kind == Kind::replace);  // the first one has a star
}

TEST_CASE("message log window: Escape, M, a right click and a click beside close it", "[ui][log]") {
    Fixture f;
    CHECK(f.screen.handle(key(ui::Key::escape)).kind == Kind::pop);
    CHECK(f.screen.handle(key(ui::Key::character, 'm')).kind == Kind::pop);
    CHECK(f.screen.handle(mouse(ui::InputEvent::Type::mouse_down, {5, 5})).kind == Kind::pop);
    CHECK(f.screen.handle(mouse(ui::InputEvent::Type::mouse_down, middle(ui::log_row_rect(0)), ui::MouseButton::right))
              .kind == Kind::pop);
}

TEST_CASE("message log window: a full stop before the hint, no blank before a line (#1445)", "[ui][log]") {
    TurnEvent e;
    e.place = EventPlace::star;
    e.text = "Ships arrive at a star";
    CHECK(ui::log_message_help(e, Language::english) == "Ships arrive at a star. Click: go to the star.");
    CHECK(ui::log_message_help(e, Language::german) == "Ships arrive at a star. Klick: zum Stern.");
    e.text = "Ships arrive! ";
    CHECK(ui::log_message_help(e, Language::english) == "Ships arrive! Click: go to the star.");
    e.place = EventPlace::none;
    e.text = "An empire has grown";
    CHECK(ui::log_message_help(e, Language::english) == "An empire has grown");
    // Logs of older programs hold texts that begin with a blank.
    e.text = " An empire has grown";
    const ui::MessageLogScreen screen(nullptr, {e}, Language::english, kAllEventKinds, nullptr, nullptr);
    REQUIRE(screen.shown().size() == 1);
    CHECK(screen.shown().front().text == "An empire has grown");
}

TEST_CASE("message log window: the buttons", "[ui][log]") {
    Fixture f(10, static_cast<std::uint8_t>(0b0000011));
    CHECK(f.screen.shown().size() < 10);
    // ALL KINDS acts on the release.
    f.screen.handle(mouse(ui::InputEvent::Type::mouse_down, middle(ui::log_button_rect(0))));
    f.screen.handle(mouse(ui::InputEvent::Type::mouse_up, middle(ui::log_button_rect(0))));
    CHECK(f.screen.shown().size() == 10);
    f.screen.handle(mouse(ui::InputEvent::Type::mouse_down, middle(ui::log_button_rect(1))));
    CHECK(f.screen.handle(mouse(ui::InputEvent::Type::mouse_up, middle(ui::log_button_rect(1)))).kind == Kind::pop);
}

TEST_CASE("message log window: an empty log is a window with nothing in it", "[ui][log]") {
    Fixture f(0);
    CHECK(f.screen.shown().empty());
    f.screen.handle(key(ui::Key::down));
    CHECK_FALSE(f.screen.focus());
    CHECK(f.screen.handle(key(ui::Key::escape)).kind == Kind::pop);
}

TEST_CASE("run box: it waits one tick, then takes the step; any key or click stops it", "[ui][run]") {
    int steps = 0;
    int stops = 0;
    ui::RunStatusScreen box(
        nullptr, "t", "x",
        [&] {
            ++steps;
            return ui::Transition::pop();
        },
        [&] { ++stops; });
    CHECK(box.handle(mouse(ui::InputEvent::Type::mouse_move, {10, 10})).kind == Kind::stay);
    CHECK(stops == 0);
    CHECK(box.tick().kind == Kind::pop);  // without pictures nothing is drawn, so nothing waits for a picture
    CHECK(steps == 1);

    ui::RunStatusScreen other(
        nullptr, "t", "x",
        [&] {
            ++steps;
            return ui::Transition::pop();
        },
        [&] { ++stops; });
    CHECK(other.handle(key(ui::Key::space)).kind == Kind::pop);
    CHECK(stops == 1);
    ui::RunStatusScreen click(nullptr, "t", "x", nullptr, [&] { ++stops; });
    CHECK(click.handle(mouse(ui::InputEvent::Type::mouse_down, {1, 1})).kind == Kind::pop);
    CHECK(stops == 2);
}

TEST_CASE("message log: the last switch of the first row ends with the dark field (#2432)", "[ui][log][mark]") {
    const render::Rect list = ui::kLogPanel.list();
    const render::Rect last = ui::log_chip_rect(3), before = ui::log_chip_rect(2);
    REQUIRE(last.y == before.y);
    CHECK(last.x == before.x + before.w);
    CHECK(last.x + last.w == list.x + list.w);
}

TEST_CASE("message log: the buttons are wide enough for the German words", "[ui][log]") {
    for (std::size_t i = 0; i < 2; ++i) {
        CHECK(ui::log_button_rect(i).w >= 140);
    }
    CHECK(ui::log_button_rect(0).x + ui::log_button_rect(0).w < ui::log_button_rect(1).x);  // the plates do not touch
}

TEST_CASE("message log window: the letter of the kind stands on the row of its text (needs MOO2_LBX_DIR)",
          "[ui][native][data][log]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    auto art = ui::load_metal_art(assets);
    REQUIRE(art.has_value());
    // The window with one message and without any: what differs in the first line is the letter and the turn.
    const auto drawn = [&](int count) {
        ui::MessageLogScreen screen(*art, events(count), Language::english, kAllEventKinds, nullptr, nullptr);
        ui::Surface surface;
        screen.draw(surface);
        return surface;
    };
    const ui::Surface with = drawn(1), without = drawn(0);
    const render::Rect row = ui::log_row_rect(0);
    // First and last row with a pixel of its own between two columns of the window.
    const auto rows = [&](std::int32_t from, std::int32_t to) {
        std::pair<std::int32_t, std::int32_t> out{9999, -1};
        for (std::int32_t y = row.y - 6; y < row.y + row.h + 6; ++y) {
            for (std::int32_t x = from; x < to; ++x) {
                if (with.pixels().at({x, y}) != without.pixels().at({x, y})) {
                    out = {std::min(out.first, y), std::max(out.second, y)};
                }
            }
        }
        return out;
    };
    const render::Rect panel = ui::kLogPanel.rect();
    const auto sign = rows(panel.x + 30, panel.x + 54);  // the capital C
    const auto turn = rows(panel.x + 56, panel.x + 94);  // T1
    REQUIRE(sign.second > 0);
    REQUIRE(turn.second > 0);
    CHECK(sign.second == turn.second);              // both stand on the same row
    CHECK(std::abs(sign.first - turn.first) <= 1);  // the letter is a row taller at most
}

TEST_CASE("message log window: the paging keys take the mark along (#1348)", "[ui][log]") {
    Fixture f(60);
    const auto seen = [&f] {
        const std::size_t first = f.screen.scroller().first();
        return f.screen.focus() && *f.screen.focus() >= first && *f.screen.focus() < first + ui::kLogRowsVisible;
    };
    constexpr std::size_t kPage = ui::kLogRowsVisible - 1;
    f.screen.handle(key(ui::Key::page_down));  // nothing marked: the first message that is seen
    CHECK(f.screen.scroller().first() == kPage);
    CHECK(f.screen.focus() == kPage);
    f.screen.handle(key(ui::Key::down));
    CHECK(f.screen.focus() == kPage + 1);
    f.screen.handle(key(ui::Key::page_down));
    CHECK(f.screen.focus() == 2 * kPage + 1);
    CHECK(seen());
    f.screen.handle(key(ui::Key::page_up));
    f.screen.handle(key(ui::Key::page_up));
    CHECK(f.screen.focus() == 1U);
    CHECK(seen());
    f.screen.handle(key(ui::Key::end));
    CHECK(f.screen.focus() == 59U);
    CHECK(seen());
    f.screen.handle(key(ui::Key::up));  // message 58 has a star
    CHECK(f.screen.handle(key(ui::Key::enter)).kind == Kind::replace);
    REQUIRE(f.jumped.size() == 1);
    CHECK(f.jumped[0].number == 58);
    f.screen.handle(key(ui::Key::home));
    CHECK(f.screen.focus() == 0U);
    CHECK(seen());
    // The bar pulled to its end takes the mark along, too.
    const render::Point thumb = middle(f.screen.scroller().thumb());
    f.screen.handle(mouse(ui::InputEvent::Type::mouse_down, thumb));
    f.screen.handle(mouse(ui::InputEvent::Type::mouse_move, {thumb.x, thumb.y + 400}));
    f.screen.handle(mouse(ui::InputEvent::Type::mouse_up, {thumb.x, thumb.y + 400}));
    CHECK(f.screen.scroller().first() == 60 - ui::kLogRowsVisible);
    CHECK(seen());
    Fixture none(0);
    for (const ui::Key k : {ui::Key::page_down, ui::Key::end, ui::Key::page_up, ui::Key::home}) {
        none.screen.handle(key(k));
    }
    CHECK(none.screen.handle(key(ui::Key::enter)).kind == Kind::pop);
}

TEST_CASE("message log window: the mark scrolls the list, stays with its message and switches kinds (#1441)",
          "[ui][log][mark]") {
    using ui::Key;
    std::vector<std::string> jumped;
    auto made = std::make_unique<ui::MessageLogScreen>(nullptr, events(40), Language::english, kAllEventKinds,
                                                       [&](const TurnEvent& e) {
                                                           jumped.push_back(e.text);
                                                           return ui::Transition::stay();
                                                       });
    const auto& screen = *made;
    openmoo2::test::KeyWalk walk(std::move(made));
    const auto marked = [&] { return screen.focus() ? screen.shown()[*screen.focus()].text : std::string{}; };
    CHECK(openmoo2::test::arrows_reach_all(screen.mark_fields()));
    walk.press({Key::tab});
    for (int i = 0; i < 20; ++i) {
        CHECK(marked() == "message " + std::to_string(i));
        walk.press({Key::down});
    }
    CHECK(marked() == "message 20");
    walk.letter('1');  // hides 0, 7, 14, 21: the message that is marked stays marked
    walk.wait(1);
    CHECK(marked() == "message 20");
    walk.wait(ui::kMarkRestTicks);
    walk.press({Key::enter});
    CHECK(jumped == std::vector<std::string>{"message 20"});
    walk.explain();  // a right click would close the log
    CHECK_FALSE(walk.stack.finished());
    walk.press({Key::end});
    CHECK(marked() == "message 39");
    // The switch of the first kind shows it again.
    const auto places = screen.mark_fields().places;
    const auto chip = std::ranges::find(places, ui::log_chip_rect(0));
    REQUIRE(chip != places.end());
    walk.choose(static_cast<std::size_t>(chip - places.begin()));
    CHECK(screen.mask() == kAllEventKinds);
    walk.press({Key::escape});
    CHECK(walk.stack.finished());
}

TEST_CASE("lost press: message log (#1507)", "[ui][lost-press]") {
    lost_press::check<ui::MessageLogScreen>([] {
        return std::make_unique<ui::MessageLogScreen>(nullptr, events(60), Language::english, kAllEventKinds, nullptr,
                                                      nullptr);
    });
}

TEST_CASE("message log window: the explanation shows all of the longest message (needs MOO2_LBX_DIR)",
          "[ui][log][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    ui::Assets assets(files);
    const auto art = ui::load_metal_art(assets);
    REQUIRE(art);
    ui::Surface surface;
    surface.set_palette((*art)->palette);
    const ui::NativePainter painter(surface, (*art)->palette, (*art)->fonts.get());
    const std::int32_t field_bottom = ui::kLogPanel.list().y + ui::kLogPanel.list().h;
    const std::int32_t help_top =
        ui::log_row_rect(ui::kLogRowsVisible - 1).y + ui::kMetalRowPitch + 11;  // as the window places it
    for (const std::string_view word : {"Schadensfehler, ", "Combat damage slips, ", "WMWM mwmw, "}) {
        TurnEvent e{.place = EventPlace::star};
        while (e.text.size() + word.size() < kEventTextMax) {
            e.text += word;
        }
        e.text += "END.";
        for (const Language language : {Language::english, Language::german}) {
            const ui::LogHelp help = ui::log_help(painter, ui::log_message_help(e, language), e.text);
            INFO(word << help.lines.size() << " lines, font " << help.look.font);
            REQUIRE_FALSE(help.lines.empty());
            CHECK_FALSE(help.lines.back().ends_with(" ..."));
            std::string all;
            for (const std::string& line : help.lines) {
                all += line + ' ';
                CHECK(painter.line_width(help.look, line) <= 448);
            }
            CHECK(all.find("END.") != std::string::npos);
            CHECK(help_top + static_cast<std::int32_t>(help.lines.size()) * help.pitch <= field_bottom);
        }
    }
}

TEST_CASE("message log window: a part that goes on does not end in a comma and a full stop (#1843)", "[ui][log]") {
    const TurnEvent e{.place = EventPlace::star, .text = "Technologies captured: A, B,"};
    CHECK(ui::log_message_help(e, Language::english) == "Technologies captured: A, B, ... Click: go to the star.");
}

TEST_CASE("message log window: a part without a comma does not look finished either (#2224)", "[ui][log]") {
    std::string text;
    while (text.size() < 2 * kEventTextMax) {
        text += "words and more words ";
    }
    text += "END.";
    MessageLog log;
    log.add({.turn = 2, .place = EventPlace::star, .number = 1, .text = "an older one"});
    log.add({.turn = 3, .place = EventPlace::star, .number = 4, .text = text});
    const std::vector<TurnEvent> shown = log.newest_first();
    REQUIRE(shown.size() > 3);
    const std::size_t last = shown.size() - 2;  // the last part of the long one, above the older message
    for (const Language language : {Language::english, Language::german}) {
        for (std::size_t row = 0; row < shown.size(); ++row) {
            INFO(row << ": " << shown[row].text);
            CHECK(ui::log_part_goes_on(shown, row) == (row < last));
            const std::string help = ui::log_message_help(shown[row], language, ui::log_part_goes_on(shown, row));
            CHECK((help.find(" ... ") != std::string::npos) == (row < last));
        }
    }
    CHECK(ui::log_message_help({.text = "Half a"}, Language::english, true) == "Half a ...");  // no place to go to
}
