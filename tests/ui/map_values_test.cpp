// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The right panel's values (#240) with a test font whose glyphs are solid blocks: font f has 4 + f wide and 8 + f high
// glyphs for every code, so places and colours can be read from the canvas.
#include "openmoo2/ui/map_values.hpp"

#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <memory>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/more_overlays.hpp"
#include "openmoo2/ui/research_screen.hpp"

using namespace openmoo2;

namespace {

// Fonts whose glyphs are solid blocks, so that pixels can be counted.
render::FontSet block_fonts() {
    render::FontSet fonts;
    for (std::size_t f = 0; f < fonts.faces.size(); ++f) {
        render::FontFace& face = fonts.faces[f];
        const auto width = static_cast<std::int16_t>(4 + f);
        face.height = static_cast<std::int32_t>(8 + f);
        face.hspace = 1;
        for (std::size_t code = 33; code < 127; ++code) {
            face.advance[code] = static_cast<std::uint8_t>(width);
            for (std::int16_t y = 0; y < face.height; ++y) {
                for (std::int16_t x = 0; x < width; ++x) {
                    face.glyphs[code].push_back({x, y, 1});
                }
            }
        }
        face.advance[' '] = static_cast<std::uint8_t>(width);
    }
    return fonts;
}

// Made-up unit words and values of the readouts.
ui::MapValueTexts words() {
    return {.money_unit = "BC",
            .research_unit = "RP",
            .thousands = ',',
            .pending = "pending",
            .no_target = "none",
            .one_turn = "%d x",
            .turns = "%d y"};
}

sim::MapValues plain() {
    sim::MapValues v;
    v.treasury = 50;
    v.income = 4;
    v.command_points = 6;
    v.command_used = 3;
    v.food = 1;
    v.freighters = 2;
    v.freighters_free = 2;
    v.research = 9;
    v.has_target = true;
    v.research_turns = 5;
    return v;
}

// Pixels of one colour in an area.
int count(const ui::Surface& s, render::Rect area, std::uint8_t colour) {
    int n = 0;
    for (std::int32_t y = area.y; y < area.y + area.h; ++y) {
        for (std::int32_t x = area.x; x < area.x + area.w; ++x) {
            n += s.pixels().at({x, y}) == colour ? 1 : 0;
        }
    }
    return n;
}

// The readouts drawn on an empty canvas.
ui::Surface drawn(const sim::MapValues& v, std::uint8_t pulse = 0, render::Point shift = {}) {
    ui::Surface s;
    s.fill(0);
    ui::draw_map_values(s, block_fonts(), words(), v, pulse, shift);
    return s;
}

}  // namespace

TEST_CASE("map values: numbers are grouped by thousands", "[ui][galaxy][values]") {
    CHECK(ui::grouped_number(0, ',') == "0");
    CHECK(ui::grouped_number(999, ',') == "999");
    CHECK(ui::grouped_number(1234, ',') == "1,234");
    CHECK(ui::grouped_number(-1234567, ' ') == "-1 234 567");
    CHECK(ui::grouped_number(-999, ',') == "-999");
    CHECK(ui::grouped_number(std::numeric_limits<std::int32_t>::min(), ',') == "-2,147,483,648");
}

TEST_CASE("map values: the red numbers glow up and down", "[ui][galaxy][values]") {
    CHECK(ui::value_pulse(0) == 0);
    CHECK(ui::value_pulse(8) == 8);
    CHECK(ui::value_pulse(9) == 7);
    CHECK(ui::value_pulse(15) == 1);
    CHECK(ui::value_pulse(16) == 0);
}

TEST_CASE("map values: a long text gets a tighter spacing, then a smaller font", "[ui][galaxy][values]") {
    const render::FontSet fonts = block_fonts();
    // Font 2: 6 wide; below 67 with spacing 2 up to 8 letters, with spacing 1 up to 9.
    CHECK(ui::fit_value_text(fonts, "12345678", 1).spacing == 2);
    const ui::ValueFit nine = ui::fit_value_text(fonts, "123456789", 1);
    CHECK(nine.font == 2);
    CHECK(nine.spacing == 1);
    const ui::ValueFit ten = ui::fit_value_text(fonts, "1234567890", 1);  // font 1: 5 wide, 10 x 6 = 60
    CHECK(ten.font == 1);
    CHECK(ten.spacing == 1);
    const ui::ValueFit longest = ui::fit_value_text(fonts, std::string(40, '1'), 1);
    CHECK(longest.font == 1);
    CHECK(longest.spacing == 1);
    CHECK(ui::fit_value_text(fonts, std::string(40, '1'), 0).font == 0);
}

TEST_CASE("map values: every box gets its lines, negative numbers are red", "[ui][galaxy][values]") {
    constexpr std::uint8_t kPlain = 23;
    constexpr std::uint8_t kRed = 77;
    ui::Surface s = drawn(plain());
    for (const render::Rect& box : ui::kValueBoxes) {
        CHECK(count(s, box, kPlain) > 0);
        CHECK(count(s, box, kRed) == 0);
    }
    const render::Rect money{545, 90, 69, 29};
    const render::Rect command{545, 175, 69, 17};
    const render::Rect food{545, 250, 69, 17};
    const render::Rect freighters{545, 325, 69, 16};

    sim::MapValues v = plain();
    v.treasury = -5;
    v.income = -7;
    v.command_used = 9;
    v.food = -2;
    v.freighters_free = -1;
    s = drawn(v);
    CHECK(count(s, money, kPlain) == 0);
    CHECK(count(s, money, kRed) > 0);
    CHECK(count(s, food, kPlain) == 0);
    CHECK(count(s, food, kRed) > 0);
    // The totals behind stay in the normal colour.
    CHECK(count(s, command, kRed) > 0);
    CHECK(count(s, command, kPlain) > 0);
    CHECK(count(s, freighters, kRed) > 0);
    CHECK(count(s, freighters, kPlain) > 0);
    // The glow adds up to four steps to the colour.
    CHECK(count(drawn(v, 8), food, kRed + 4) == count(s, food, kRed));
    // A wider canvas moves everything.
    CHECK(count(drawn(v, 0, {-100, 0}), {445, 250, 69, 17}, kRed) == count(s, food, kRed));
}

// #701: one small line above the coins; without the setting (and in Classic) no pixel changes.
TEST_CASE("map values: the tax rate stands above the money when it is asked for", "[ui][galaxy][values]") {
    sim::MapValues v = plain();
    v.tax_rate = 40;
    const render::Rect box = ui::kValueBoxes[0];
    const render::Rect strip{box.x, box.y, box.w, 12};
    // Pixels that differ outside `except`.
    const auto differ = [](const ui::Surface& a, const ui::Surface& b, render::Rect except) {
        int n = 0;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                n += !except.contains({x, y}) && a.pixels().at({x, y}) != b.pixels().at({x, y}) ? 1 : 0;
            }
        }
        return n;
    };
    const ui::Surface off = drawn(v);
    CHECK(differ(off, drawn(plain()), {}) == 0);
    v.show_tax_rate = true;
    const ui::Surface on = drawn(v);
    CHECK(count(off, strip, 23) == 0);
    CHECK(count(on, strip, 23) > 0);
    CHECK(differ(on, off, strip) == 0);
}

TEST_CASE("map values: the research box shows what the choice allows", "[ui][galaxy][values]") {
    const auto rows = [](const sim::MapValues& v) {
        const ui::Surface s = drawn(v);
        int n = 0;
        bool inside = false;
        for (std::int32_t y = 345; y < 425; ++y) {
            const bool text = count(s, {545, y, 69, 1}, 23) > 0;
            n += text && !inside ? 1 : 0;
            inside = text;
        }
        return n;
    };
    sim::MapValues v = plain();
    // The fonts here are solid: lines that touch count once, so look at the first row with text instead.
    const auto top = [](const sim::MapValues& values) {
        const ui::Surface s = drawn(values);
        std::int32_t y = 345;
        while (y < 425 && count(s, {545, y, 69, 1}, 23) == 0) {
            ++y;
        }
        return y;
    };
    CHECK(rows(v) >= 1);
    CHECK(top(v) == 393);  // turns above the points: 403 - font height
    v.research_chance = 12;
    CHECK(top(v) == 383);
    v.research_turns = -1;
    CHECK(top(v) == 403);
    v.research_turns = 0;
    CHECK(top(v) == 391);
    v.has_target = false;
    CHECK(top(v) == 403);
    v.research_pending = true;
    CHECK(top(v) == 403);
}

TEST_CASE("map values: a stardate has the separator of the data's language (#873)", "[ui][values]") {
    CHECK(ui::stardate_words(35002, 0) == "3500.2");
    CHECK(ui::stardate_words(35002, 1) == "3500,2");
    CHECK(ui::stardate_words(35010, 2) == "3501,0");
    CHECK(ui::stardate_words(35010, 4) == "3501.0");
}

TEST_CASE("map values: the panel of a wide canvas is the panel of 640 columns moved to the right",
          "[ui][galaxy][values]") {
    ui::GalaxyMapArt art;
    art.fonts = std::make_shared<const render::FontSet>(block_fonts());
    art.value_texts = words();
    sim::GalaxyView view;
    view.values = plain();
    const ui::MapViewport viewport = ui::MapViewport::whole_galaxy(15, 1);
    ui::Surface narrow;
    ui::draw_galaxy_map(narrow, art, view, viewport);
    ui::Surface wide;
    wide.set_width(854);
    ui::draw_galaxy_map(wide, art, view, viewport);
    int drawn_pixels = 0;
    int moved_wrong = 0;
    for (std::int32_t y = 24; y < 420; ++y) {
        for (std::int32_t x = 535; x < 625; ++x) {
            const std::uint8_t colour = narrow.pixels().at({x, y});
            drawn_pixels += colour != 0 ? 1 : 0;
            moved_wrong += wide.pixels().at({x + 214, y}) != colour ? 1 : 0;
        }
    }
    CHECK(drawn_pixels > 0);
    CHECK(moved_wrong == 0);
    // The click targets of the panel move with it.
    CHECK(ui::MapLayout::for_width(854).place(ui::kResearchReadout).x == ui::kResearchReadout.x + 214);
}

// #701, #703: our words have room with the player's own fonts, English and German.
TEST_CASE("map values: tax rate and chance of a breakthrough have room (needs MOO2_LBX_DIR)", "[ui][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto fonts = assets.fonts();
    REQUIRE(fonts);
    const auto texts = ui::load_map_value_texts(assets);
    REQUIRE(texts);
    CHECK(texts->tax == (assets.language() == 1 ? "Steuer" : "Tax"));
    CHECK(texts->percent == (assets.language() == 1 ? " %" : "%"));
    const auto width = [&](std::size_t font, std::int32_t spacing, const std::string& text) {
        return render::text_width(**fonts, {.font = font, .hspace = spacing}, text);
    };
    CHECK(width(1, 1, "Steuer 50 %") < 62);
    CHECK(width(1, 1, "Tax 50%") < 62);
    // The chance stands at the left edge of the dark field beside the plate with the branch's name, the points at the
    // right: the usual ones as they are, beside many points the chance is squeezed; the two never touch.
    const std::string unit{ui::research_unit_text(assets.language())};
    render::TextStyle style;
    style.font = ui::kResearchTextFont;
    for (const auto& [chance, points] :
         {std::pair{"100%", "0 "}, std::pair{"99%", "999 "}, std::pair{"100%", "9999 "}, std::pair{"100%", "42767 "}}) {
        CAPTURE(chance, points);
        const std::int32_t room = ui::research_chance_room(**fonts, points + unit);
        const render::TextStyle fitted = render::squeezed_style(**fonts, style, chance, room);
        CHECK(render::text_width(**fonts, fitted, chance) <= room);
        CHECK((std::string_view{points}.size() > 5 || fitted.font >= 1));  // not below the numbers of the map
        CHECK((std::string_view{points}.size() > 4 || fitted.font == style.font));
    }
}
