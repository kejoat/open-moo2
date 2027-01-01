// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The input of the information screen (docs/re/info-screen.md, #237) with pictures of the original's sizes and lists
// made by hand; what it draws is compared in info_screen_data_test.cpp.
#include "openmoo2/ui/info_screen.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "held_walk.hpp"
#include "key_walk.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/render/blend.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/summary_messages.hpp"
#include "openmoo2/ui/access.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// Made-up pictures, list entries, art and view of the information screen.
ui::InfoSprite picture(std::int32_t w, std::int32_t h) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    return s;
}

ui::InfoListEntry entry(std::size_t page, std::int32_t y, int colony = -1) {
    return {.text = "x", .page = page, .y = y, .height = 17, .record = 0, .colony = colony};
}

std::shared_ptr<ui::InfoArt> hand_made_art() {
    auto art = std::make_shared<ui::InfoArt>();
    for (auto& button : art->page_buttons) {
        button = {picture(160, 24), picture(160, 24)};
    }
    for (auto& button : art->graph_buttons) {
        button = {picture(50, 18), picture(50, 18)};
    }
    art->more_button = {picture(56, 18), picture(56, 18)};
    art->back_button = art->more_button;
    art->arrows = {picture(13, 15), picture(13, 15)};
    art->arrow_buttons = art->arrows;
    art->summary.messages = {entry(0, 96), entry(0, 121, 7), entry(1, 96)};
    art->reference.records = {{"t", "x"}};
    art->reference.categories = {{"a", {entry(0, 96), entry(0, 113), entry(1, 96)}},
                                 {"b", {entry(0, 96), entry(0, 113)}}};
    art->reference.topics = {entry(0, 0), entry(0, 0)};
    return art;
}

sim::InfoView view_on(ui::InfoPage page, std::size_t empires = 2) {
    sim::InfoView view;
    view.page = static_cast<std::size_t>(page);
    view.graphs = {true, false, false, false};
    view.stat_empires.resize(empires);
    return view;
}

// Input events for the screen under test.
ui::InputEvent at(ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = type;
    e.button = ui::MouseButton::left;
    e.pos = {x, y};
    return e;
}
// Input events for the screen under test.
ui::InputEvent click(std::int32_t x, std::int32_t y) {
    return at(ui::InputEvent::Type::mouse_down, x, y);
}
ui::InputEvent move(std::int32_t x, std::int32_t y) {
    return at(ui::InputEvent::Type::mouse_move, x, y);
}

}  // namespace

TEST_CASE("information screen: it opens on the kept page with the kept graphs", "[ui][info]") {
    CHECK(ui::initial_info_state(view_on(ui::InfoPage::races)).page == ui::InfoPage::races);
    sim::InfoView view = view_on(ui::InfoPage::history);
    CHECK(ui::initial_info_state(view).graphs == std::array<bool, 4>{true, false, false, false});
    view.graphs = {};  // the history page never opens without a graph, the other pages leave them off
    CHECK(ui::initial_info_state(view).graphs == std::array<bool, 4>{true, true, true, true});
    view.page = static_cast<std::size_t>(ui::InfoPage::races);
    CHECK(ui::initial_info_state(view).graphs == std::array<bool, 4>{});
}

TEST_CASE("information screen: the page buttons, RETURN and Escape", "[ui][info]") {
    std::array<bool, 4> graphs{};
    std::optional<ui::InfoPage> kept;
    ui::InfoScreen screen(view_on(ui::InfoPage::history), hand_made_art());
    openmoo2::test::walk_held(screen);
    screen.set_keep({.graphs = [&graphs](const std::array<bool, 4>& now, bool /*clicked*/) { graphs = now; },
                     .page = [&kept](ui::InfoPage page) { kept = page; }});
    for (const auto& [y, page] : {std::pair{90, ui::InfoPage::technology}, std::pair{115, ui::InfoPage::races},
                                  std::pair{141, ui::InfoPage::summary}, std::pair{167, ui::InfoPage::reference},
                                  std::pair{63, ui::InfoPage::history}}) {
        CHECK(screen.handle(click(100, y)).kind == ui::Transition::Kind::stay);
        CHECK(screen.state().page == page);
    }
    // The graphs switch on and off and are kept at once, the page when the screen is left.
    screen.handle(click(340, 438));
    CHECK(graphs == std::array<bool, 4>{true, true, false, false});
    screen.handle(click(250, 438));
    CHECK(graphs == std::array<bool, 4>{false, true, false, false});
    // With none switched on the page still shows none, until the player turns to it again.
    screen.handle(click(340, 438));
    CHECK(graphs == std::array<bool, 4>{});
    screen.handle(click(100, 90));
    CHECK(graphs == std::array<bool, 4>{});
    screen.handle(click(100, 63));
    CHECK(graphs == std::array<bool, 4>{true, true, true, true});
    CHECK_FALSE(kept);
    CHECK(screen.handle(click(580, 448)).kind == ui::Transition::Kind::pop);
    CHECK(kept == ui::InfoPage::history);
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::pop);
}

TEST_CASE("information screen: the second page of the statistics needs more than four empires", "[ui][info]") {
    ui::InfoScreen few(view_on(ui::InfoPage::races, 4), hand_made_art());
    few.handle(click(410, 438));
    CHECK(few.state().race_page == 0);
    ui::InfoScreen many(view_on(ui::InfoPage::races, 5), hand_made_art());
    many.handle(click(410, 438));
    CHECK(many.state().race_page == 1);
    many.handle(click(410, 438));
    CHECK(many.state().race_page == 0);
}

TEST_CASE("information screen: the turn summary follows the pointer, pages and opens a colony", "[ui][info]") {
    ui::InfoScreen screen(view_on(ui::InfoPage::summary), hand_made_art());
    int opened = -1;
    screen.set_colony_handler([&](int colony) {
        opened = colony;
        return ui::Transition::stay();
    });
    CHECK(screen.state().chosen_messages == std::vector<int>{0});
    screen.handle(move(300, 125));
    CHECK(screen.state().chosen_messages == std::vector<int>{1});
    screen.handle(move(300, 300));  // nothing there: the last one stays chosen
    CHECK(screen.state().chosen_messages == std::vector<int>{1});
    screen.handle(click(300, 100));
    CHECK(opened == -1);
    screen.handle(click(300, 125));
    CHECK(opened == 7);
    screen.handle(click(596, 90));  // the first page: nothing above
    CHECK(screen.state().summary_page == 0);
    screen.handle(click(596, 401));
    CHECK(screen.state().summary_page == 1);
    screen.handle(click(596, 401));
    CHECK(screen.state().summary_page == 1);
    screen.handle(move(300, 100));
    CHECK(screen.state().chosen_messages == std::vector<int>{1, 2});
    screen.handle(click(596, 90));
    CHECK(screen.state().summary_page == 0);
}

TEST_CASE("information screen: the reference opens categories and topics", "[ui][info]") {
    ui::InfoScreen screen(view_on(ui::InfoPage::reference), hand_made_art());
    screen.handle(move(300, 107));
    CHECK(screen.state().hovered == 0);
    screen.handle(move(500, 127));
    CHECK(screen.state().hovered == ui::kInfoTopicHover + 1);
    screen.handle(move(300, 160));  // below the last category
    CHECK(screen.state().hovered == -1);
    screen.handle(move(300, 20));
    CHECK(screen.state().hovered == -1);

    screen.handle(click(300, 107));
    CHECK(screen.state().category == 0);
    screen.handle(move(300, 115));
    CHECK(screen.state().chosen_entry == 1);
    screen.handle(click(404, 402));
    CHECK(screen.state().category_page == 1);
    CHECK(screen.state().chosen_entry == 2);
    screen.handle(click(404, 402));
    CHECK(screen.state().category_page == 1);
    screen.handle(click(404, 100));
    CHECK(screen.state().category_page == 0);
    CHECK(screen.state().chosen_entry == 0);
    screen.handle(click(410, 438));  // BACK
    CHECK(screen.state().category == -1);

    screen.handle(click(500, 107));
    CHECK(screen.state().topic == 0);
    screen.handle(click(300, 107));  // the text has nothing to click
    CHECK(screen.state().topic == 0);
    CHECK(screen.state().category == -1);
    screen.handle(click(100, 167));  // the page's button starts with the lists again
    CHECK(screen.state().topic == -1);
}

// Seen in the original (2026-12-29): the fields are 21 lines high and stand 20 apart, and the first one counts.
TEST_CASE("information screen: the line two rows of the reference share is the upper one's (#2424)", "[ui][info]") {
    ui::InfoScreen screen(view_on(ui::InfoPage::reference), hand_made_art());
    for (const auto& [x, first] : {std::pair{300, 0}, std::pair{500, ui::kInfoTopicHover}}) {
        CAPTURE(x);
        for (const auto& [y, row] : {std::pair{98, 0}, std::pair{118, 0}, std::pair{119, 1}}) {
            CAPTURE(y);
            screen.handle(move(x, y));
            CHECK(screen.state().hovered == first + row);
        }
    }
    screen.handle(move(300, 97));
    CHECK(screen.state().hovered == -1);
    // An open category: 17 apart, 18 high.
    screen.handle(click(300, 107));
    REQUIRE(screen.state().category == 0);
    for (const auto& [y, entry] : {std::pair{114, 1U}, std::pair{113, 0U}}) {
        CAPTURE(y);
        screen.handle(move(300, y));
        CHECK(screen.state().chosen_entry == entry);
    }
    // It opens with the entry under the resting pointer.
    ui::InfoScreen opened(view_on(ui::InfoPage::reference), hand_made_art());
    opened.handle(click(300, 118));
    CHECK(opened.state().category == 0);
    CHECK(opened.state().chosen_entry == 1);
}

TEST_CASE("information screen: a too long entry of the reference stays in its column (#2140)", "[ui][info]") {
    // Letters that are boxes: in font 3 forty of them are too wide with the closest spacing, in font 2 they fit.
    auto fonts = std::make_shared<render::FontSet>();
    for (std::size_t f = 0; f < fonts->faces.size(); ++f) {
        render::FontFace& face = fonts->faces[f];
        const std::uint8_t wide = f < 3 ? std::uint8_t{3} : std::uint8_t{8};
        face.height = 8;
        face.hspace = 2;
        face.advance.fill(wide);
        for (std::uint8_t x = 0; x < wide; ++x) {
            face.glyphs['m'].push_back({x, 3, 1});
        }
    }
    // The page with the second entry of the first category as named.
    const auto drawn = [&fonts](const std::string& text) {
        auto art = hand_made_art();
        art->fonts = fonts;
        art->reference.categories[0].entries[1].text = text;
        ui::InfoScreen screen(view_on(ui::InfoPage::reference), art);
        screen.handle(click(300, 107));
        REQUIRE(screen.state().category == 0);
        ui::Surface surface;
        screen.draw(surface);
        const auto now = surface.pixels().pixels();
        return std::vector<std::uint8_t>{now.begin(), now.end()};
    };
    const auto without = drawn("");
    const auto with = drawn(std::string(40, 'm'));
    REQUIRE(with.size() == without.size());
    std::size_t left = 640;
    std::size_t right = 0;
    for (std::size_t k = 0; k < with.size(); ++k) {
        if (with[k] != without[k]) {
            left = std::min(left, k % 640);
            right = std::max(right, k % 640);
        }
    }
    CHECK(left >= 222);  // an outline may reach one pixel further
    CHECK(left <= 224);
    CHECK(right > 370);
    CHECK(right <= 398);
}

TEST_CASE("technology list: turning a page chooses its first entry", "[ui][info]") {
    ui::ReportArt art;
    ui::ReportState state;
    for (std::size_t g = 0; g < 4; ++g) {
        art.lists[0].push_back({"h", std::vector<ui::ReportEntry>(10)});
    }
    const int pages = ui::page_report_groups({10, 10, 10, 10}).pages;
    REQUIRE(pages == 2);
    state.chosen[0] = 3;
    ui::click_technology_lists(art, state, {415, 400});
    CHECK(state.page[0] == 2);
    CHECK(state.chosen[0] == 20);
    ui::click_technology_lists(art, state, {415, 400});
    CHECK(state.page[0] == 2);
    ui::click_technology_lists(art, state, {415, 70});
    CHECK(state.page[0] == 1);
    CHECK(state.chosen[0] == 0);
}

TEST_CASE("information screen: the wheel turns the pages of the lists", "[ui][info]") {
    const auto wheel = [](int by) {
        ui::InputEvent e = at(ui::InputEvent::Type::mouse_wheel, 300, 100);
        e.wheel = by;
        return e;
    };
    ui::InfoScreen summary(view_on(ui::InfoPage::summary), hand_made_art());
    summary.handle(wheel(-1));
    CHECK(summary.state().summary_page == 1);
    CHECK(summary.state().chosen_messages == std::vector<int>{0, 2});  // the one under the pointer
    summary.handle(wheel(1));
    CHECK(summary.state().summary_page == 0);
    ui::InfoScreen reference(view_on(ui::InfoPage::reference), hand_made_art());
    reference.handle(wheel(-1));  // the two lists of the main page have no pages
    CHECK(reference.state().category_page == 0);
    reference.handle(click(300, 107));
    reference.handle(wheel(-1));
    CHECK(reference.state().category_page == 1);
}

TEST_CASE("information screen: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][info][speed]") {
    for (const auto page : {ui::InfoPage::history, ui::InfoPage::races, ui::InfoPage::summary, ui::InfoPage::technology,
                            ui::InfoPage::reference}) {
        speed_test::check_screen_speed([page] {
            auto art = hand_made_art();
            // draw_info needs the fonts and a list of trait lines for each empire, which the loader always makes
            art->fonts = std::make_shared<render::FontSet>();
            art->technology.fonts = art->fonts;
            art->traits.resize(2);
            return std::make_unique<ui::InfoScreen>(view_on(page), art);
        });
    }
}

TEST_CASE("information screen: a race with many traits shows all of them only with the repair (#858)", "[ui][info]") {
    render::FontSet fonts;
    fonts.faces[1].height = 9;
    fonts.faces[1].vspace = 2;
    fonts.faces[2].height = 11;
    fonts.faces[2].vspace = 2;
    constexpr std::int32_t kRoom = 142;  // of the card, below its heading
    constexpr std::size_t kMost = 14;    // lines a race can have
    for (std::size_t count = 1; count <= kMost; ++count) {
        CAPTURE(count);
        const auto original = ui::race_trait_places(fonts, count, 0, false);
        CHECK(original.font == 2);
        CHECK(original.pitch == 13);
        const auto places = ui::race_trait_places(fonts, count, 0, true);
        const std::int32_t height = fonts.faces[places.font].height;
        CHECK(places.pitch * static_cast<std::int32_t>(count - 1) + height <= kRoom);
        CHECK(places.pitch >= height);  // no line touches the next
        if (count <= 11) {              // these the original shows whole, too: nothing changes
            CHECK(places.font == original.font);
            CHECK(places.pitch == original.pitch);
        }
    }
    CHECK(ui::race_trait_places(fonts, 12, 0, true).font == 2);  // closer lines are enough
    CHECK(ui::race_trait_places(fonts, 14, 0, true).font == 1);
    CHECK(ui::race_trait_places(fonts, 14, 200, true).pitch == 13);  // a larger card has room
}

// The help of a line has to follow the lines when the repair of #858 moves them closer together (#1159).
TEST_CASE("information screen: a right click on a trait explains the trait that stands there", "[ui][info][help]") {
    auto art = hand_made_art();
    auto fonts = std::make_shared<render::FontSet>();
    fonts->faces[1].height = 9;
    fonts->faces[1].vspace = 2;
    fonts->faces[2].height = 11;
    fonts->faces[2].vspace = 2;
    art->fonts = fonts;
    sim::InfoView view = view_on(ui::InfoPage::races);
    auto& picks = view.stat_empires.front().picks;
    picks.fill(0);
    std::fill_n(picks.begin() + 16, 13, std::int8_t{1});  // 14 lines: the government and the picks 16 to 28
    for (const bool all : {false, true}) {
        CAPTURE(all);
        ui::InfoScreen screen(view, art);
        screen.set_all_traits(all);
        const std::int32_t pitch = ui::race_trait_places(*fonts, 14, 0, all).pitch;
        const ui::ScreenHelp help = screen.help();
        CHECK(screen.has_field_at({540, 440}));  // RETURN
        // The first line of the first card stands at row 86; the record of pick k from 16 on is 443 + k.
        for (std::int32_t line = 1; line < 11; ++line) {
            CAPTURE(line);
            const render::Point on_line{230, 86 + line * pitch + 4};
            CHECK(help.record_at(on_line) == static_cast<std::size_t>(443 + 15 + line));
            CHECK_FALSE(screen.has_field_at(on_line));  // only the buttons are fields of this page (#2473)
        }
    }
}

// The program's own sentences of the turn summary (#1301), in both languages of the game's data.
TEST_CASE("turn summary: lost settlers have a sentence of the program", "[ui][info]") {
    const auto told = [](int part, std::int32_t count, bool german) {
        const sim::SummaryPart p{part, {{.kind = sim::SummaryValue::Kind::number, .value = count}, {}}};
        const std::array<FormatArg, 2> args{count, std::string_view{"Test II"}};
        return render::font_text_to_utf8(format_game_text(ui::own_summary_format(p, german), args),
                                         german ? DataLanguage::german : DataLanguage::english);
    };
    CHECK(told(sim::kOwnSettlersStarClosed, 3, false) ==
          "3 settlers were lost on the way to Test II: a space anomaly closes the system.");
    CHECK(told(sim::kOwnSettlersColonyGone, 1, false) ==
          "1 settler was lost on the way to Test II: the colony there is no longer yours.");
    CHECK(told(sim::kOwnSettlersStarClosed, 1, true) ==
          "1 Siedler ist auf dem Weg nach Test II verloren gegangen: Eine Raumanomalie verschließt das System.");
    CHECK(told(sim::kOwnSettlersColonyGone, 3, true) ==
          "3 Siedler sind auf dem Weg nach Test II verloren gegangen: Die Kolonie dort gehört dir nicht mehr.");
}

TEST_CASE("turn summary: a spy without room has a sentence of the program (#2667)", "[ui][info]") {
    const auto told = [](bool german) {
        const sim::SummaryPart p{sim::kOwnSpyWithoutRoom, {{}}};
        const std::array<FormatArg, 1> args{std::string_view{"Test II"}};
        return render::font_text_to_utf8(format_game_text(ui::own_summary_format(p, german), args),
                                         german ? DataLanguage::german : DataLanguage::english);
    };
    CHECK(told(false) ==
          "Test II: no room for another spy. The production was sold and the spies left the build list.");
    CHECK(told(true) ==
          "Test II: Kein Platz für einen weiteren Spion. Die Produktion wurde verkauft, und die Spione sind aus der "
          "Bauliste gestrichen.");
}

TEST_CASE("information screen: the keys of the curves are the Remake's (#1560)", "[ui][info][classic]") {
    using ui::Key;
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        sim::InfoView view = view_on(ui::InfoPage::history);
        view.graph_empires.resize(9);
        auto made = std::make_unique<ui::InfoScreen>(view, hand_made_art());
        const auto& state = made->state();
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        const int before = state.lit;
        walk.press({Key::page_down});
        CHECK((state.lit == before) == classic);
        const int after = state.lit;
        walk.press({Key::right, Key::down, Key::up});  // the arrows belong to the mark (#1970)
        CHECK(state.lit == after);
        walk.press({Key::escape});
        CHECK(walk.stack.finished());
    }
}

// A key waits over a button or a line only (the original, 2026-12-30, #2473).
TEST_CASE("information screen: Classic's keys do not wait beside its fields", "[ui][info][classic][clicks]") {
    const ui::InfoScreen shown(view_on(ui::InfoPage::reference), hand_made_art());
    CHECK_FALSE(shown.has_field_at({200, 400}));
    CHECK_FALSE(shown.has_field_at({5, 5}));
    const ui::MarkFields fields = shown.mark_fields();
    const auto field = std::ranges::find_if(fields.places, [](const render::Rect& r) { return r.w > 0 && r.h > 0; });
    REQUIRE(field != fields.places.end());
    CHECK(shown.has_field_at({field->x, field->y}));
    // The arrow that turns the page is one, the other is off on the first page.
    const ui::InfoScreen messages(view_on(ui::InfoPage::summary), hand_made_art());
    CHECK(messages.has_field_at({596, 401}));
    CHECK_FALSE(messages.has_field_at({596, 90}));
}

TEST_CASE("information screen: the Remake's income line reads like the lines below and cuts nothing (#1890)",
          "[ui][info]") {
    render::FontSet fonts;
    for (auto& face : fonts.faces) {
        face.advance.fill(5);
    }
    // What the line takes, from the line's left edge: the amount's last column and the word's first and last one.
    const auto checked = [&fonts](std::int32_t income, std::string_view suffix) {
        const ui::IncomeLine line = ui::income_line(fonts, income, suffix, ',');
        render::TextStyle style;
        style.font = 2;
        style.hspace = line.hspace == 0 ? style.hspace : line.hspace;
        const std::int32_t amount_end = ui::kIncomeAmountAt + render::text_width(fonts, style, line.amount);
        const std::int32_t wide = render::text_width(fonts, style, line.word);
        CAPTURE(income, line.amount, line.word, line.hspace, line.word_middle);
        CHECK(line.word_middle - wide / 2 >= amount_end);
        CHECK(line.word_middle + wide / 2 <= ui::kIncomeLineEnd);
        return line;
    };
    CHECK(checked(0, " BC INCOME").amount == "  0 BC");  // the number stands where a percentage's does
    CHECK(checked(10, " BC INCOME").amount == " 10 BC");
    CHECK(checked(10, " BC INCOME").word == "INCOME");
    CHECK(checked(10, " BC INCOME").word_middle == 108);  // as the names below
    CHECK(checked(32767, " BC INCOME").amount == "32,767 BC");
    CHECK(checked(-32768, " BC INCOME").amount == "-32,768 BC");
    // A long word of a language: first closer letters, then thousands, then without the unit; the word stays whole.
    CHECK(checked(32767, " BC EINKOMMENSTEUER").word == "EINKOMMENSTEUER");
    CHECK(checked(32767, " BC ABCDEFGHIJKLMNOPQ").amount.starts_with("32k"));
}

// With an income of 0 the original's centring counts one bar too few; the Remake centres the bars it draws (#2297).
TEST_CASE("information screen: with an income of 0 every maintenance bar has its place", "[ui][info][classic]") {
    using Places = std::array<std::optional<std::int32_t>, sim::kInfoChartValues>;
    const auto of = [](const std::array<std::int32_t, sim::kInfoChartValues>& values, bool remake) {
        return ui::maintenance_bar_places(sim::info_chart(values), remake);
    };
    constexpr std::nullopt_t no = std::nullopt;
    CHECK(of({0, 0, 0, 5, 0, 0, 0}, true) == Places{no, no, no, 108, no, no, no});
    CHECK(of({0, 4, 0, 5, 0, 0, 0}, true) == Places{no, 99, no, 117, no, no, no});
    CHECK(of({0, 0, 0, 0, 0, 0, 0}, true) == Places{});
    // With an income both modes place them alike.
    for (const bool remake : {false, true}) {
        CHECK(of({9, 0, 0, 5, 0, 0, 0}, remake) == Places{no, no, no, 108, no, no, no});
        CHECK(of({9, 4, 0, 5, 0, 0, 0}, remake) == Places{no, 99, no, 117, no, no, no});
    }
    // Classic keeps the original's centring also with an income of 0 (not watched there: a hypothesis).
    CHECK(of({0, 0, 0, 5, 0, 0, 0}, false) == Places{});
    CHECK(of({0, 4, 0, 5, 0, 0, 0}, false) == Places{no, 90, no, 108, no, no, no});
}

// Thirteen curves that end on one spot: every sign has a spot of its own inside the graph (#2297).
TEST_CASE("information screen: the signs of curves that end together do not cover each other", "[ui][info]") {
    // Four side by side, three where the page ends (#2514).
    constexpr std::int32_t kTop = 140, kBottom = 390, kX = 400, kFarX = 596, kRight = 615;
    for (const auto& [x, y] : {std::pair{kX, kBottom}, {kX, kTop}, {kX, 265}, {kFarX, kBottom}, {kFarX, 265}}) {
        CAPTURE(x, y);
        const std::vector<render::Point> ends(13, render::Point{x, y});
        const std::vector<render::Point> signs = ui::history_sign_places(ends, kTop, kBottom, kRight);
        REQUIRE(signs.size() == 13);
        for (std::size_t a = 0; a < signs.size(); ++a) {
            CHECK((signs[a].x >= x && signs[a].x <= std::min(x + 3 * ui::kSignBox, kRight)));
            CHECK((signs[a].y >= kTop && signs[a].y <= kBottom));
            CHECK(std::abs(signs[a].y - y) <= 4 * ui::kSignBox);
            for (std::size_t b = a + 1; b < signs.size(); ++b) {
                CHECK((std::abs(signs[a].x - signs[b].x) >= ui::kSignBox ||
                       std::abs(signs[a].y - signs[b].y) >= ui::kSignBox));
            }
        }
    }
    // Signs that cover nothing stay where they were: side by side in fours.
    const std::vector<render::Point> apart{{kX, 390}, {kX, 390}, {kX, 390}, {kX, 390}, {kX, 300}};
    CHECK(ui::history_sign_places(apart, kTop, kBottom, kRight) ==
          std::vector<render::Point>{{kX, 390}, {kX + 9, 390}, {kX + 18, 390}, {kX + 27, 390}, {kX, 300}});
}

// The screen itself goes by maintenance_bar_places: every bar is there, and where two meet the left one lies on top.
TEST_CASE("information screen: the maintenance bars are drawn at their places, the left one on top", "[ui][info]") {
    const auto art = hand_made_art();
    art->fonts = std::make_shared<render::FontSet>();
    for (const std::size_t k : {std::size_t{1}, std::size_t{3}}) {
        auto bar = std::make_shared<render::Sprite>();
        bar->size = {24, 108};
        bar->coding = render::Sprite::Coding::raw;
        bar->bytes.assign(std::size_t{24} * 108, static_cast<std::uint8_t>(10 + k));
        art->bars[k] = std::move(bar);
    }
    sim::InfoView view = view_on(ui::InfoPage::history);
    view.chart = {0, 4, 0, 5, 0, 0, 0};
    ui::InfoState state = ui::initial_info_state(view);
    const auto pixel = [&](std::int32_t x, bool remake) {
        state.income_in_column = remake;
        ui::Surface surface;
        ui::draw_info(surface, *art, view, state);
        return static_cast<int>(surface.pixels().at({x, 260}));
    };
    CHECK(pixel(118, true) == 11);  // the bars at 99 and 117: the left one covers the start of the right one
    CHECK(pixel(130, true) == 13);
    CHECK(pixel(110, false) == 11);  // the original's centring: 90 and 108
    CHECK(pixel(130, false) == 13);
    view.chart = {0, 0, 0, 5, 0, 0, 0};
    CHECK(pixel(118, true) == 13);  // the only bar, which the original's centring leaves out
    CHECK(pixel(118, false) != 13);
}

// The screen itself goes by history_sign_places: all thirteen shapes can be seen; a lit curve's stands at its own end.
TEST_CASE("information screen: thirteen curves at one spot show thirteen shapes", "[ui][info]") {
    const AccessSettings before = ui::access_look();
    ui::set_access_look({.signs = true});
    const auto art = hand_made_art();
    art->fonts = std::make_shared<render::FontSet>();
    sim::InfoView view = view_on(ui::InfoPage::history, 13);
    view.stardate = 35004;
    view.scale = {1, 1, 1, 1};
    view.graph_empires.resize(13);
    for (std::size_t k = 0; k < view.graph_empires.size(); ++k) {
        view.graph_empires[k].colour = static_cast<std::uint8_t>(k);
    }
    ui::InfoState state = ui::initial_info_state(view);
    // Whether the shape of `colour` stands in white with its centre at (x, y).
    const auto shape_at = [](const ui::Surface& surface, std::size_t colour, std::int32_t x, std::int32_t y) {
        const std::uint8_t white = render::closest_colour(surface.palette(), 63, 63, 63);
        for (std::int32_t dy = 0; dy < ui::kSignSize; ++dy) {
            for (std::int32_t dx = 0; dx < ui::kSignSize; ++dx) {
                if (ui::sign_pixel(colour, dx, dy) && surface.pixels().at({x - 3 + dx, y - 3 + dy}) != white) {
                    return false;
                }
            }
        }
        return true;
    };
    // Four turns of value 0 end in column 268, with the shadow 269. Then come three dots, the last one the black rim,
    // and the shape is seven wide (#2514).
    constexpr std::int32_t kEnd = 269 + 3 + 4, kAxis = 390;
    ui::Surface all;
    ui::draw_info(all, *art, view, state);
    for (std::int32_t k = 0; k < 13; ++k) {
        CAPTURE(k);
        CHECK(shape_at(all, static_cast<std::size_t>(k), kEnd + k % 4 * ui::kSignBox, kAxis - k / 4 * ui::kSignBox));
    }
    // The same three dots between a sign of the list and its name: the names begin in column 238, 77 columns apart.
    for (std::int32_t k = 0; k < 13; ++k) {
        CAPTURE(k);
        CHECK(shape_at(all, static_cast<std::size_t>(k), 238 - 3 - 4 + k / 3 * 77, 71 + k % 3 * 19));
    }
    state.lit = 11;
    ui::Surface lit;
    ui::draw_info(lit, *art, view, state);
    CHECK(shape_at(lit, 11, kEnd + 3 * ui::kSignBox, kAxis));
    ui::set_access_look(before);
}

// An own race may have a name of 152 dots (kCustomNameMaxWidth); the sign of the next column begins earlier.
TEST_CASE("information screen: a long name ends before the sign on its right", "[ui][info]") {
    const AccessSettings before = ui::access_look();
    const auto art = hand_made_art();
    auto fonts = std::make_shared<render::FontSet>();
    constexpr std::array<std::uint8_t, 6> kAdvance{4, 5, 6, 8, 10, 12};
    for (std::size_t f = 0; f < fonts->faces.size(); ++f) {
        fonts->faces[f].advance.fill(kAdvance.at(f));
    }
    art->fonts = fonts;
    sim::InfoView view = view_on(ui::InfoPage::history, 7);
    view.graph_empires.resize(7);
    for (std::size_t k = 0; k < view.graph_empires.size(); ++k) {
        view.graph_empires[k].colour = static_cast<std::uint8_t>(k);
        view.graph_empires[k].race = "ABCDEFGHIJKLMN";
    }
    // Where the frame round the lit name ends, two columns behind its last letter.
    const auto end_of = [&](std::size_t k, bool signs) {
        ui::set_access_look({.signs = signs});
        ui::InfoState state = ui::initial_info_state(view);
        ui::Surface plain;
        ui::draw_info(plain, *art, view, state);
        state.lit = static_cast<int>(k);
        ui::Surface lit;
        ui::draw_info(lit, *art, view, state);
        std::int32_t last = 0;
        const std::int32_t row = 63 + static_cast<std::int32_t>(k % 3) * 19;  // the frame's upper line
        for (std::int32_t x = 0; x < 640; ++x) {
            last = plain.pixels().at({x, row}) != lit.pixels().at({x, row}) ? x : last;
        }
        return last;
    };
    constexpr std::int32_t kFirst = 233, kStep = 122, kWide = 140 + 2;
    CHECK(end_of(0, false) == kFirst + kWide);         // without signs as in the original
    CHECK(end_of(0, true) == kFirst + 84 + 2);         // smaller letters
    CHECK(end_of(0, true) < kFirst + kStep - 11);      // the black rim of the next sign
    CHECK(end_of(5, true) == kFirst + kStep + kWide);  // middle column, third row: no name on its right
    CHECK(end_of(6, true) == kFirst + 2 * kStep + kWide);
    ui::set_access_look(before);
}

// RETURN: its plate alone, in the light of its own metal, wherever the page is wider and higher (#2517).
TEST_CASE("information screen: the light of RETURN lies on its plate", "[ui][info][mark]") {
    ui::InfoScreen screen(view_on(ui::InfoPage::history), hand_made_art());
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 540}}) {
        CAPTURE(canvas.w);
        screen.set_canvas(canvas);
        const ui::MarkFields fields = screen.mark_fields();
        const auto part = std::ranges::find(fields.parts, fields.places.size() - 1, &ui::LitPart::place);
        REQUIRE(part != fields.parts.end());
        const render::Rect& field = fields.places.back();
        CHECK(part->area == render::Rect{field.x + 11, field.y + 5, 65, 20});
        CHECK(part->light == ui::MarkLight::metal);
        CHECK(part->plate);
        CHECK(part->strong == 1);
    }
}

// A click and the light of the keyboard take a name with its own sign, not with that of the next column (#2514).
TEST_CASE("information screen: the place of a name holds its own sign and no other", "[ui][info][mark]") {
    const AccessSettings before = ui::access_look();
    ui::set_access_look({.signs = true});
    const auto art = hand_made_art();
    art->fonts = std::make_shared<render::FontSet>();
    sim::InfoView view = view_on(ui::InfoPage::history, 13);
    view.graph_empires.resize(13);
    const ui::InfoScreen screen(view, art);
    const ui::MarkFields fields = screen.mark_fields();
    const auto sign = [](std::int32_t k) { return render::Rect{228 + k / 3 * 77, 68 + k % 3 * 19, 7, 7}; };
    for (std::int32_t k = 0; k < 13; ++k) {
        CAPTURE(k);
        const auto field = std::ranges::find_if(
            fields.places, [&](const render::Rect& r) { return render::intersect(r, sign(k)) == sign(k); });
        REQUIRE(field != fields.places.end());
        CHECK(render::intersect(*field, sign(k + 3)).w <= 0);
    }
    ui::set_access_look(before);
}

namespace {

// The information screen in a stack; `state` is what it shows.
struct InfoWalk {
    int colony = -1;
    const ui::InfoScreen* screen = nullptr;
    openmoo2::test::KeyWalk keys;
    explicit InfoWalk(ui::InfoPage page, std::size_t empires = 2, bool classic = false,
                      const std::shared_ptr<const ui::InfoArt>& art = hand_made_art())
        : keys(make_screen(page, empires, art), classic) {}
    [[nodiscard]] const ui::InfoState& state() const { return screen->state(); }

private:
    std::unique_ptr<ui::Screen> make_screen(ui::InfoPage page, std::size_t empires,
                                            const std::shared_ptr<const ui::InfoArt>& art) {
        sim::InfoView view = view_on(page, empires);
        view.graph_empires.resize(empires);
        auto made = std::make_unique<ui::InfoScreen>(view, art);
        made->set_colony_handler([this](int n) {
            colony = n;
            return ui::Transition::stay();
        });
        screen = made.get();
        return made;
    }
};

}  // namespace

TEST_CASE("information screen with keys: the five pages, graphs and RETURN (#1970)", "[ui][info][mark]") {
    using ui::Key;
    InfoWalk w(ui::InfoPage::history, 9);
    w.keys.press({Key::tab});
    CHECK(w.keys.area() == 0);
    w.keys.press({Key::tab, Key::enter});  // the name beside the first curve
    CHECK(w.state().lit == 0);
    w.keys.press({Key::tab, Key::right, Key::enter});
    CHECK(w.state().graphs == std::array<bool, 4>{true, true, false, false});
    w.keys.to_area(0);
    for (const ui::InfoPage page :
         {ui::InfoPage::technology, ui::InfoPage::races, ui::InfoPage::summary, ui::InfoPage::reference}) {
        w.keys.press({Key::down, Key::enter});
        CHECK(w.state().page == page);
        CHECK(openmoo2::test::arrows_reach_areas(w.screen->mark_fields()));
    }
    w.keys.press({Key::tab, Key::tab, Key::enter});
    CHECK(w.keys.stack.finished());
}

TEST_CASE("information screen with keys: up and down go through all pages of the messages (#1970)",
          "[ui][info][mark]") {
    using ui::Key;
    InfoWalk w(ui::InfoPage::summary);
    w.keys.to_area(1);
    CHECK(w.state().chosen_messages == std::vector<int>{0});
    w.keys.press({Key::down, Key::enter});
    CHECK(w.colony == 7);
    w.keys.press({Key::down});
    CHECK(w.state().summary_page == 1);
    CHECK(w.state().chosen_messages == std::vector<int>{1, 2});
    w.keys.press({Key::down});  // round the end
    CHECK(w.state().summary_page == 0);
    w.keys.press({Key::up});
    CHECK(w.state().summary_page == 1);
    w.keys.press({Key::page_up});
    CHECK(w.state().summary_page == 0);
    CHECK(w.keys.area() == 1);
    CHECK(w.keys.stack.marked_place().has_value());
}

TEST_CASE("information screen with keys: the reference and back to the row it came from (#1970)", "[ui][info][mark]") {
    using ui::Key;
    InfoWalk w(ui::InfoPage::reference);
    w.keys.to_area(1);
    w.keys.press({Key::down, Key::up, Key::enter});
    REQUIRE(w.state().category == 0);
    w.keys.press({Key::down});
    CHECK(w.state().chosen_entry == 1);
    w.keys.press({Key::down});
    CHECK(w.state().category_page == 1);
    CHECK(w.state().chosen_entry == 2);
    w.keys.press({Key::tab, Key::enter});  // BACK
    CHECK(w.state().category == -1);
    CHECK(w.state().hovered == 0);
    w.keys.press_quickly(Key::enter);  // not RETURN, and not at once
    CHECK(w.state().category == -1);
    CHECK_FALSE(w.keys.stack.finished());
    w.keys.press({Key::right, Key::down, Key::enter});
    CHECK(w.state().topic == 1);
    CHECK(w.keys.stack.marked_place()->x == 386);  // a text: only BACK and RETURN
    w.keys.press({Key::enter});
    CHECK(w.state().topic == -1);
    CHECK(w.state().hovered == ui::kInfoTopicHover + 1);
}

// Enter is sent as a click into the middle of the row, but no pointer rests there.
TEST_CASE("information screen with keys: a category opens with its first entry (#2424)", "[ui][info][mark]") {
    using ui::Key;
    InfoWalk w(ui::InfoPage::reference);
    w.keys.to_area(1);
    w.keys.press({Key::down, Key::enter});
    REQUIRE(w.state().category == 1);
    CHECK(w.state().chosen_entry == 0);
    w.keys.press({Key::down});
    CHECK(w.state().chosen_entry == 1);
}

TEST_CASE("information screen with keys: the technologies, tab by tab (#1970)", "[ui][info][mark]") {
    using ui::Key;
    auto art = std::make_shared<ui::InfoArt>(*hand_made_art());
    for (auto& tab : art->technology.tabs) {
        tab = {picture(60, 16), picture(60, 16)};
    }
    for (std::size_t g = 0; g < 4; ++g) {
        art->technology.lists[0].push_back({"h", std::vector<ui::ReportEntry>(10)});
    }
    art->technology.lists[1].push_back({"h", std::vector<ui::ReportEntry>(2)});
    InfoWalk w(ui::InfoPage::technology, 2, false, art);
    w.keys.to_area(1);
    for (int n = 0; n < 20; ++n) {
        w.keys.press({Key::down});
    }
    CHECK(w.state().technology.page[0] == 2);
    CHECK(w.state().technology.chosen[0] == 20);
    w.keys.press({Key::page_up});
    CHECK(w.state().technology.page[0] == 1);
    CHECK(w.state().technology.chosen[0] == 0);
    w.keys.press({Key::tab, Key::right, Key::enter});
    CHECK(w.state().technology.tab == 1);
    w.keys.press({Key::tab, Key::tab, Key::down});
    CHECK(w.state().technology.chosen[1] == 1);
}

TEST_CASE("information screen with keys: Classic knows none of it (#1970)", "[ui][info][mark][classic]") {
    using ui::Key;
    for (const ui::InfoPage page : {ui::InfoPage::history, ui::InfoPage::technology, ui::InfoPage::races,
                                    ui::InfoPage::summary, ui::InfoPage::reference}) {
        InfoWalk w(page, 9, true);
        w.keys.press({Key::tab, Key::down, Key::right, Key::page_down, Key::space, Key::tab, Key::up, Key::enter});
        CHECK_FALSE(w.keys.stack.marked_place());
        CHECK(w.state().page == page);
        CHECK(w.state().category == -1);
        CHECK(w.state().summary_page == 0);
        CHECK(w.state().lit == -1);
        CHECK(w.keys.stack.size() == 1);
    }
}

TEST_CASE("turn summary: the war after a refused election has a sentence of the program (#2326)", "[ui][info]") {
    const auto told = [](bool german) {
        const sim::SummaryPart p{sim::kOwnElectionWar, {{}}};
        const std::array<FormatArg, 1> args{std::string_view{"Testers"}};
        return render::font_text_to_utf8(format_game_text(ui::own_summary_format(p, german), args),
                                         german ? DataLanguage::german : DataLanguage::english);
    };
    CHECK(told(false) == "Testers: the war has begun, because you refused to be elected by the council.");
    CHECK(told(true) == "Testers: Der Krieg hat begonnen, weil du deine Wahl durch den Rat abgelehnt hast.");
}
