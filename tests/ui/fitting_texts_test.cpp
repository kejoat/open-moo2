// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Long names and full designs stay inside their windows (#1871), without game data. The same with the texts of every
// language: fitting_texts_data_test.cpp.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lettered_fonts.hpp"
#include "openmoo2/ui/bombing_report_screen.hpp"
#include "openmoo2/ui/design_info.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/refit_popup.hpp"
#include "openmoo2/ui/ship_window.hpp"

using namespace openmoo2;

namespace {

// The box of the pixels in which two pictures differ; w = 0 when they are equal.
render::Rect changed(const ui::Surface& a, const ui::Surface& b, std::int32_t from = 0, std::int32_t to = 479) {
    std::int32_t x1 = 640;
    std::int32_t y1 = 480;
    std::int32_t x2 = -1;
    std::int32_t y2 = -1;
    for (std::int32_t y = from; y <= to; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            if (a.pixels().at({x, y}) != b.pixels().at({x, y})) {
                x1 = std::min(x1, x);
                y1 = std::min(y1, y);
                x2 = std::max(x2, x);
                y2 = std::max(y2, y);
            }
        }
    }
    return x2 < 0 ? render::Rect{} : render::Rect{x1, y1, x2 - x1 + 1, y2 - y1 + 1};
}

// The formats of the design data as the player's files have them, with words of our own, and names of one length.
ui::BuildScreenTexts design_texts(std::size_t letters) {
    auto e = std::make_shared<formats::StringTable>();
    e->strings.resize(800);
    for (const std::size_t fact : {0x77U, 0x62U, 0x5BU, 0x68U}) {
        e->strings[fact] = "%sfact: %s%s\n";
    }
    e->strings[0x63] = "%scost: %s%d\n";
    e->strings[0x82] = "\n%sguns:\n";
    e->strings[0x81] = "\n%sextras: \n";
    e->strings[0x57] = "%s\t%d %s";
    e->strings[0x58] = "%s\t%d %s\n";
    e->strings[0x59] = "%s\t%s";
    e->strings[0x5A] = "%s\t%s\n";
    ui::BuildScreenTexts texts;
    texts.e = std::move(e);
    texts.tech = std::make_shared<const std::vector<std::string>>(560, std::string(letters, 'w'));
    return texts;
}

// A design with so many weapons and specials.
std::array<std::uint8_t, 99> design(int weapons, int specials, int count = 9) {
    std::array<std::uint8_t, 99> d{};
    for (int k = 0; k < weapons; ++k) {
        d[static_cast<std::size_t>(0x1C + 8 * k)] = 3;
        d[static_cast<std::size_t>(0x1C + 8 * k + 2)] = static_cast<std::uint8_t>(count);
    }
    for (int k = 1; k <= specials; ++k) {
        d[static_cast<std::size_t>(0x17 + k / 8)] |= static_cast<std::uint8_t>(1 << (k % 8));
    }
    return d;
}

constexpr render::Size kShipRoom{ui::kRefitShipInfoWidth, ui::kRefitInfoHeight};

}  // namespace

TEST_CASE("design data: a full design gets the smallest font, a small one keeps its own (#1871)", "[ui][refit]") {
    const auto fonts = test::lettered_fonts();
    const ui::BuildScreenTexts texts = design_texts(8);
    const ui::DesignInfoHeader header{"Ship : crew"};
    const auto small = ui::design_info_paragraph(*fonts, texts, design(2, 2), &header, kShipRoom);
    CHECK(small.style.font == 1);
    CHECK(small.style.outline_style == 1);
    CHECK(small.lines.size() == 13);  // name, blank, five facts, blank, heading, one line; blank, heading, one line
    REQUIRE(small.lines[9].runs.size() == 2);
    CHECK(small.lines[9].runs[0].x == 5);
    CHECK(small.lines[9].runs[1].x == 124);
    CHECK(small.lines[2].runs.back().x == 124);  // the cost
    const auto full = ui::design_info_paragraph(*fonts, texts, design(8, 8), &header, kShipRoom);
    CHECK(full.style.font == 0);
    CHECK(full.style.outline_style == 0);
    CHECK(full.height() <= kShipRoom.h);
}

TEST_CASE("design data: the longest design is whole in the Remake, Classic lets it run on (#1871)",
          "[ui][refit][classic]") {
    const auto fonts = test::lettered_fonts();
    const ui::BuildScreenTexts texts = design_texts(20);  // too long for two on a line
    const ui::DesignInfoHeader header{"Ship : crew"};
    const auto classic = ui::design_info_paragraph(*fonts, texts, design(8, 8), &header, kShipRoom, false);
    const auto remake = ui::design_info_paragraph(*fonts, texts, design(8, 8), &header, kShipRoom, true);
    CHECK(classic.height() > kShipRoom.h);
    CHECK(remake.height() <= kShipRoom.h);
    CHECK(remake.lines.size() == classic.lines.size() - 3);  // the empty ones
}

TEST_CASE("design data: a large count pushes the second weapon on instead of standing under it (#1871)",
          "[ui][refit][classic]") {
    const auto fonts = test::lettered_fonts();
    // 18 letters are 108 columns: narrow enough for a pair, but not with "99 " before them.
    const std::string one = "99 " + std::string(18, 'w');
    // The first one ends behind the last tab stop: the second follows it in the same piece, as in the original.
    const auto classic = ui::design_info_paragraph(*fonts, design_texts(18), design(2, 0, 99), nullptr, kShipRoom);
    REQUIRE(classic.lines.size() == 8);
    REQUIRE(classic.lines[7].runs.size() == 1);
    CHECK(classic.lines[7].runs[0].text == one + one);
    // In the Remake each has a line of its own.
    const auto remake = ui::design_info_paragraph(*fonts, design_texts(18), design(2, 0, 99), nullptr, kShipRoom, true);
    REQUIRE(remake.lines.size() == 9);
    for (const std::size_t line : {std::size_t{7}, std::size_t{8}}) {
        REQUIRE(remake.lines[line].runs.size() == 1);
        CHECK(remake.lines[line].runs[0].text == one);
        CHECK(remake.lines[line].runs[0].x == 5);
    }
    // With a count of one digit they stand side by side in both.
    for (const bool whole : {false, true}) {
        CAPTURE(whole);
        const auto pair =
            ui::design_info_paragraph(*fonts, design_texts(16), design(2, 0, 9), nullptr, kShipRoom, whole);
        REQUIRE(pair.lines.size() == 8);
        REQUIRE(pair.lines[7].runs.size() == 2);
        CHECK(pair.lines[7].runs[1].x == 124);
    }
}

TEST_CASE("refit popups: a full design ends above the window's lower edge (#1871)", "[ui][build][refit][classic]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        ui::RefitPopupArt art;
        art.fonts = test::lettered_fonts();
        art.texts = design_texts(8);
        sim::BuildScreenView view;
        view.as_original = classic;
        view.refit_ships.push_back({.ship = 1, .name = "One"});
        view.refit_ships[0].design = design(8, 8);
        ui::Surface with;
        ui::Surface without;
        ui::draw_refit_ship_popup(with, art, view, {.hover = 0, .outline = false});
        ui::draw_refit_ship_popup(without, art, view, {.outline = false});
        const render::Rect box = changed(with, without, ui::kRefitInfoAt.y);
        CHECK(box.y + box.h <= ui::kRefitInfoAt.y + ui::kRefitInfoHeight);
        CHECK(box.x + box.w <= ui::kRefitInfoAt.x + ui::kRefitInfoWidth);
        CHECK(box.h > 100);
    }
}

TEST_CASE("bombing report: a long line goes on in the next row (#1871)", "[ui][battle]") {
    const auto draw = [](std::vector<std::string> lines) {
        ui::Surface surface;
        formats::Vga6Palette greys{};
        for (std::size_t k = 0; k < greys.size(); ++k) {
            const auto grey = static_cast<std::uint8_t>(k / 4);
            greys[k] = {grey, grey, grey};
        }
        surface.set_palette(greys);
        ui::BombingReportScreen screen(ui::plain_notice_box_art(), test::lettered_fonts(), "Report", std::move(lines),
                                       false);
        screen.draw(surface);
        return surface;
    };
    const std::string line = "wwwwwwwwwwwwwww wwwwwwwwwwwwwww";  // 15 letters of 10 columns, twice
    const ui::Surface empty;
    const render::Rect two = changed(draw({"a", "b"}), empty);
    const render::Rect three = changed(draw({"a", "b", "c"}), empty);
    const render::Rect fits = changed(draw({"a", line}), empty);
    const render::Rect wrapped = changed(draw({"a", line + "wwwwwwwww"}), empty);
    CHECK(fits.h == two.h);
    CHECK(wrapped.h == three.h);  // the box grows by the row
    CHECK(wrapped.w == two.w);    // and nothing stands out of it
    // The lines of the player's data end with a line break of their own, which gives no empty row.
    CHECK(changed(draw({"a\r", "b\r", "c\r"}), empty).h == three.h);
    CHECK(changed(draw({"a\r", line + "wwwwwwwww\r"}), empty).h == wrapped.h);
}

TEST_CASE("ship window: a name of wide letters stays in its window in the Remake (#1871)",
          "[ui][ship-window][classic]") {
    auto art = std::make_shared<ui::ShipWindowArt>();
    art->fonts = test::lettered_fonts();
    const auto columns = [&art](std::string_view name, bool battle, bool remake, bool typing) {
        sim::ShipWindowView named;
        named.battle = battle;
        const sim::ShipWindowView nameless = named;
        for (std::size_t k = 0; k < name.size(); ++k) {
            named.record.w8(0, static_cast<int>(k), static_cast<unsigned char>(name[k]));
        }
        ui::Surface with;
        ui::Surface without;
        const auto typed = typing ? std::optional{std::string{name}} : std::nullopt;
        ui::draw_ship_window(with, *art, named, typed, typing, {}, remake);
        ui::draw_ship_window(without, *art, nameless, std::nullopt, false, {}, remake);
        return changed(with, without, 46, 68);
    };
    constexpr std::int32_t kLeft = 264, kRight = 379;  // the Remake's window
    const std::string wide(14, 'W');
    for (const bool battle : {false, true}) {
        CAPTURE(battle);
        const render::Rect remake = columns(wide, battle, true, false);
        CHECK(remake.x >= kLeft);
        CHECK(remake.x + remake.w - 1 <= kRight);
        CHECK(columns(wide, battle, false, false).w > kRight - kLeft + 1);  // as the original
        CHECK(columns("Wide", battle, true, false).w >= 4 * 13 - 2);        // a short one keeps the large letters
    }
    const render::Rect typed = columns(wide, false, true, true);
    CHECK(typed.x >= kLeft);
    CHECK(typed.x + typed.w - 1 <= kRight);
}

TEST_CASE("ship window: a long weapon does not run into the ammunition in the Remake (#1871)",
          "[ui][ship-window][classic]") {
    auto art = std::make_shared<ui::ShipWindowArt>();
    art->fonts = test::lettered_fonts();
    const auto drawn = [&art](std::size_t letters, bool remake) {
        sim::ShipWindowView view;
        view.record.w16(0, sim::sf::weapon(0, sim::sf::w_id), 3);
        view.record.w8(0, sim::sf::weapon(0, sim::sf::w_count), 99);
        view.record.w8(0, sim::sf::weapon(0, sim::sf::w_arc), 15);
        ui::ShipWindowArt told = *art;
        told.texts.names = std::make_shared<const std::vector<std::string>>(560, std::string(letters, 'w'));
        ui::Surface surface;
        ui::draw_ship_window(surface, told, view, std::nullopt, false, {}, remake);
        return surface;
    };
    // 26 letters are 156 columns alone; the column has 147 for them, "99 " and the arc.
    constexpr std::int32_t kList = 46 + 193, kEnd = kList + 40, kColumnEnd = 159 + 8 + 147;
    const render::Rect remake = changed(drawn(26, true), drawn(0, true), kList, kEnd);
    CHECK(remake.w > 100);
    CHECK(remake.x + remake.w <= kColumnEnd);
    const render::Rect classic = changed(drawn(26, false), drawn(0, false), kList, kEnd);
    CHECK(classic.x + classic.w > kColumnEnd);
}
