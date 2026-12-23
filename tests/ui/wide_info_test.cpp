// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The information screen, the race report and the race relations on a canvas wider than 640 columns (issue #164,
// docs/design/widescreen.md), with pictures and lists made here.
#include "openmoo2/ui/wide_info.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <vector>

#include "held_walk.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/races_screen.hpp"
#include "openmoo2/ui/report_screen.hpp"
#include "width_change.hpp"

using namespace openmoo2;

namespace {

constexpr std::array<std::int32_t, 6> kWidths{704, 854, 960, 1066, 1120, 1280};

// Made-up pictures, art and screen of the information screen.
std::shared_ptr<const render::Sprite> picture(std::int32_t w, std::int32_t h) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    return s;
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

// Five groups of 15 technologies: in the original's layout every group fills a page of its own.
std::vector<ui::ReportListGroup> five_pages() {
    std::vector<ui::ReportListGroup> groups(5);
    for (ui::ReportListGroup& g : groups) {
        g.entries.resize(15);
    }
    return groups;
}

ui::InfoListEntry entry(std::size_t page, std::int32_t y) {
    return {.text = "x", .page = page, .y = y, .height = 17};
}

std::shared_ptr<ui::InfoArt> info_art() {
    auto art = std::make_shared<ui::InfoArt>();
    art->more_button = {picture(56, 18), picture(56, 18)};
    art->back_button = art->more_button;
    art->arrows = {picture(13, 15), picture(13, 15)};
    art->arrow_buttons = art->arrows;
    art->summary.messages = {entry(0, 96), entry(1, 96)};
    art->reference.categories = {{"a", {entry(0, 96), entry(1, 96), entry(2, 96), entry(2, 113)}}};
    art->reference.topics = {entry(0, 0), entry(0, 0)};
    art->technology.lists[0] = five_pages();
    return art;
}

ui::InfoScreen info_on(ui::InfoPage page, std::size_t empires = 2) {
    sim::InfoView view;
    view.page = static_cast<std::size_t>(page);
    view.stat_empires.resize(empires);
    return {view, info_art()};
}

// Every column of the picture has its own colour, so a wider one shows where each came from.
std::shared_ptr<const render::Sprite> columns() {
    auto s = std::make_shared<render::Sprite>();
    s->size = {640, 480};
    s->coding = render::Sprite::Coding::raw;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            s->bytes.push_back(static_cast<std::uint8_t>(1 + (x * 3 + y * 5) % 250));
        }
    }
    return s;
}

}  // namespace

TEST_CASE("wide information: the places fill the canvas and are the original's at 640 columns", "[ui][info][wide]") {
    CHECK(ui::TechnologyPlaces::for_width(640, 5) == ui::TechnologyPlaces{});
    CHECK(ui::InfoPlaces::for_width(640) == ui::InfoPlaces{});
    for (std::int32_t w = 640; w <= 1280; w += 2) {
        CAPTURE(w);
        const auto p = ui::InfoPlaces::for_width(w);
        REQUIRE(p.card_columns() >= 2);
        REQUIRE(p.card_pitch() >= 196);
        REQUIRE(223 + p.card_columns() * p.card_pitch() - 9 <= 606 + p.extra());
        REQUIRE(p.entry_text(p.entry_columns(1)) >= 186);
        REQUIRE(p.entry_text(p.entry_columns(3)) >= 186);
        REQUIRE(p.topic_text() >= 381);
        for (const int pages : {1, 2, 3, 6}) {
            const auto t = ui::TechnologyPlaces::for_width(w, pages);
            REQUIRE(t.columns <= pages);
            REQUIRE(t.details() >= 0);
            REQUIRE((t.columns == 1 || t.column_x(1) >= 200));
        }
    }
    CHECK(ui::InfoPlaces::for_width(854).cards() == 6);
    CHECK(ui::InfoPlaces::for_width(1280).entry_columns(1) == 1);
    CHECK(ui::InfoPlaces::for_width(1280).entry_columns(2) == 2);
    CHECK(ui::InfoPlaces::for_width(1066).cards() == 8);
    CHECK(ui::TechnologyPlaces::for_width(854, 5).columns == 2);
    CHECK(ui::TechnologyPlaces::for_width(1280, 5).columns == 3);
}

TEST_CASE("wide race report: the pages of the list stand side by side", "[ui][report][wide]") {
    auto art = std::make_shared<ui::ReportArt>();
    art->lists[0] = five_pages();
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        ui::ReportScreen screen(sim::ReportView{}, art);
        openmoo2::test::walk_held(screen);
        REQUIRE(screen.wide());
        screen.set_canvas_width(w);
        const ui::TechnologyPlaces& p = screen.state().places;
        for (int column = 0; column < p.columns; ++column) {  // the second entry of every column
            screen.handle(move(240 + p.column_x(column), 64 + 16 + 13 + 5));
            CHECK(screen.state().chosen[0] == 15 * column + 1);
        }
        screen.handle(click(415 + p.list, 400));
        CHECK(screen.state().page[0] == 2);
        CHECK(screen.state().chosen[0] == 15 * p.columns);
        screen.handle(click(415 + p.list, 70));
        CHECK(screen.state().page[0] == 1);
        for (int k = 0; k < 10; ++k) {
            screen.handle(click(415 + p.list, 400));
        }
        CHECK(screen.state().page[0] == (5 + p.columns - 1) / p.columns);
        // Another width shows the page with the chosen entry: the last group's, or the first one of its page.
        screen.handle(move(240, 64 + 16 + 5));
        const int chosen = screen.state().chosen[0];
        screen.set_canvas_width(640);
        CHECK(screen.state().chosen[0] == chosen);
        CHECK(screen.state().page[0] == chosen / 15 + 1);
        screen.set_canvas_width(w);
        CHECK(screen.help().record_at({w - 1, 479}).has_value());
        CHECK(screen.handle(click(579, 450)).kind == ui::Transition::Kind::stay);
        CHECK(screen.handle(click(580 + w - 640, 450)).kind == ui::Transition::Kind::pop);
    }
}

TEST_CASE("wide information: clicks and the pointer follow the pages", "[ui][info][wide]") {
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const std::int32_t e = w - 640;
        ui::InfoScreen races = info_on(ui::InfoPage::races, 8);
        races.set_canvas_width(w);
        races.handle(click(410 + e / 2, 438));
        CHECK(races.state().race_page == (races.state().places.cards() < 8 ? 1U : 0U));
        CHECK(races.handle(click(580 + e, 448)).kind == ui::Transition::Kind::pop);

        ui::InfoScreen summary = info_on(ui::InfoPage::summary);
        summary.set_canvas_width(w);
        summary.handle(click(596 + e, 401));
        CHECK(summary.state().summary_page == 1);
        summary.handle(move(560 + e, 100));  // a message reaches over the whole width
        CHECK(summary.state().chosen_messages == std::vector<int>{0, 1});
        summary.handle(click(596 + e, 90));
        CHECK(summary.state().summary_page == 0);

        ui::InfoScreen reference = info_on(ui::InfoPage::reference);
        reference.set_canvas_width(w);
        const ui::InfoPlaces& p = reference.state().places;
        const int columns = p.entry_columns(3);
        reference.handle(move(421 + e / 2, 120));
        CHECK(reference.state().hovered == ui::kInfoTopicHover + 1);
        reference.handle(click(411 + e / 2, 105));
        REQUIRE(reference.state().category == 0);
        if (columns == 2) {
            reference.handle(move(230 + p.entries(columns), 100));
            CHECK(reference.state().chosen_entry == 1);
        }
        for (int k = 0; k < 5; ++k) {
            reference.handle(click(403 + p.entries(columns), 400));
        }
        CHECK(reference.state().category_page == (columns == 2 ? 1U : 2U));
        CHECK(reference.state().chosen_entry == 2);
        reference.handle(move(230, 120));
        CHECK(reference.state().chosen_entry == 3);
        reference.handle(click(390 + e / 2, 430));
        CHECK(reference.state().category == -1);
        CHECK(reference.help().record_at({w - 1, 300}) == reference.help().record_at({300, 300}));
    }
}

TEST_CASE("wide information: the frame is continued, its ends stay", "[ui][info][wide]") {
    const auto original = columns();
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const render::Sprite wide = ui::make_wide_info_background(*original, {w, 480}, ui::InfoFrame::report);
        render::Framebuffer8 out(wide.size, 0);
        render::draw_sprite(out, wide, {0, 0}, nullptr);
        bool same = true;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                const std::uint8_t value = original->bytes[static_cast<std::size_t>(y * 640 + x)];
                same = same && (x >= 400 || out.at({x, y}) == value) && (x < 420 || out.at({x + w - 640, y}) == value);
            }
            for (std::int32_t x = 0; x < w; ++x) {
                same = same && out.at({x, y}) != 0;
            }
        }
        CHECK(same);
    }
}

TEST_CASE("wide races: every field moves with its picture", "[ui][races][wide]") {
    auto art = std::make_shared<ui::RacesArt>();
    for (auto& panel : art->mode_buttons) {
        panel = {{{picture(75, 13), nullptr}, {picture(72, 14), nullptr}, {picture(40, 13), nullptr}}};
    }
    sim::RacesView view;
    for (std::uint8_t k = 0; k < 7; ++k) {
        sim::RaceRow row;
        row.empire = k;
        row.contact = true;
        view.rows.push_back(row);
    }
    CHECK(ui::RacesPlaces::for_width(640) == ui::RacesPlaces{});
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const std::int32_t e = w - 640;
        ui::RacesScreen screen(view, art);
        openmoo2::test::walk_held(screen);
        REQUIRE(screen.wide());
        std::vector<int> met;
        screen.set_report_handler([&](const sim::RaceRow& row) {
            met.push_back(row.empire);
            return ui::Transition::stay();
        });
        std::pair<int, int> spies{-1, -1};
        screen.set_spy_mode_handler([&](std::uint8_t empire, std::uint8_t mode) { spies = {int{empire}, int{mode}}; });
        screen.set_canvas_width(w);
        const ui::RacesPlaces& p = screen.state().places;

        screen.handle(move(108, 100));
        CHECK(screen.state().hover == 0);
        screen.handle(move(531 + e, 100));
        CHECK(screen.state().hover == 4);
        for (const auto& [x, empire] : {std::pair{50, 0}, std::pair{580 + e, 4}}) {
            screen.handle(click(440 + e / 2, 430));
            REQUIRE(screen.state().mode == ui::RacesMode::report);
            screen.handle(click(x, 90));
            REQUIRE_FALSE(met.empty());
            CHECK(met.back() == empire);
        }
        for (std::size_t mode = 0; mode < 3; ++mode) {
            const std::int32_t dx = std::array{10, 86, 159}[mode];
            screen.handle(click(120 + dx + p.mode_x(1, mode), 236));
            CHECK(spies == std::pair{1, static_cast<int>(mode)});
            screen.handle(click(332 + dx + p.mode_x(6, mode), 341));
            CHECK(spies == std::pair{6, static_cast<int>(mode)});
            CHECK(120 + dx + p.mode_x(1, mode) < 310 + e / 2);
            CHECK(332 + dx + p.mode_x(6, mode) < 520 + e);
        }
        // A held mode button counts at once, and so does the next one the pointer comes to; let go, none does.
        screen.handle(click(130 + p.mode_x(1, 0), 236));
        screen.handle(move(120 + 86 + p.mode_x(1, 1), 236));
        CHECK(spies == std::pair{1, 1});
        ui::InputEvent up = move(5, 5);
        up.type = ui::InputEvent::Type::mouse_up;
        screen.handle(up);
        screen.handle(move(120 + 159 + p.mode_x(1, 2), 236));
        CHECK(spies == std::pair{1, 1});
        const ui::ScreenHelp wide = screen.help();
        const ui::ScreenHelp narrow = ui::help::races();
        for (const auto& [there, here] : {std::pair{render::Point{319 + e / 2, 100}, render::Point{319, 100}},
                                          std::pair{render::Point{320 + e / 2, 100}, render::Point{320, 100}},
                                          std::pair{render::Point{w - 1, 479}, render::Point{639, 479}},
                                          std::pair{render::Point{430 + e / 2, 450}, render::Point{430, 450}}}) {
            CHECK(wide.record_at(there) == narrow.record_at(here));
        }
        CHECK(screen.handle(click(570 + e, 442)).kind == ui::Transition::Kind::pop);
    }
}

TEST_CASE("wide races: the background is continued without gaps, its ends stay", "[ui][races][wide]") {
    const auto original = columns();
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const auto p = ui::RacesPlaces::for_width(w);
        const render::Sprite wide = ui::make_wide_races_background(*original, p);
        REQUIRE(wide.size == render::Size{w, 480});
        render::Framebuffer8 out(wide.size, 0);
        render::draw_sprite(out, wide, {0, 0}, nullptr);
        const auto pixel = [&](std::int32_t x, std::int32_t y) {
            return original->bytes[static_cast<std::size_t>(y * 640 + x)];
        };
        bool same = true;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < w; ++x) {
                same = same && out.at({x, y}) != 0;
            }
            const bool bonuses = y >= 366 && y < 386;  // these two values stand in plates of their own
            for (std::int32_t x = 0; x < 119; ++x) {   // the portraits with their bars
                same =
                    same && out.at({x, y}) == pixel(x, y) && (bonuses || out.at({w - 1 - x, y}) == pixel(639 - x, y));
            }
        }
        CHECK(same);
        CHECK(out.at({320 + p.half(), 25}) == pixel(320, 25));  // the title's lettering
        CHECK(out.at({430 + p.buttons_x(), 450}) == pixel(430, 450));
    }
}

TEST_CASE("width change: the information pages", "[ui][wide]") {
    for (const ui::InfoPage page :
         {ui::InfoPage::history, ui::InfoPage::races, ui::InfoPage::summary, ui::InfoPage::reference}) {
        sim::InfoView view;
        view.page = static_cast<std::size_t>(page);
        view.stat_empires.resize(2);
        const auto art = info_art();
        for (auto& button : art->page_buttons) {
            button = {picture(160, 24), picture(160, 24)};
        }
        for (auto& button : art->graph_buttons) {
            button = {picture(50, 18), picture(50, 18)};
        }
        art->background = columns();
        art->fonts = std::make_shared<render::FontSet>();  // the loader always makes one
        art->technology.fonts = art->fonts;
        test::check_width_change([&] { return std::make_unique<ui::InfoScreen>(view, art); });
    }
}

TEST_CASE("width change: the race report", "[ui][wide]") {
    auto report = std::make_shared<ui::ReportArt>();
    report->lists[0] = five_pages();
    report->background = test::patterned_painting();
    test::check_width_change([&] { return std::make_unique<ui::ReportScreen>(sim::ReportView{}, report); });
}

TEST_CASE("width change: race relations", "[ui][wide]") {
    auto races = std::make_shared<ui::RacesArt>();
    races->background = columns();
    test::check_width_change([&] { return std::make_unique<ui::RacesScreen>(sim::RacesView{}, races); });
}
