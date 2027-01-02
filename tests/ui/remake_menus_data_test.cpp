// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pictures of the Remake's menus with the player's data (MOO2_LBX_DIR, owner's PC only): Classic draws the
// original's pictures pixel for pixel, the painted words stay, our words have the painted ones' colours. With
// OPENMOO2_PICTURES_DIR the painted and the new buttons are written enlarged, one above the other.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/options_screen.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;

namespace {

// Writes a surface's upper left part as PNG, every pixel `zoom` times; nothing without OPENMOO2_PICTURES_DIR.
void picture(const ui::Surface& surface, render::Size part, std::int32_t zoom, const std::string& name) {
    const std::string dir = content::environment_variable("OPENMOO2_PICTURES_DIR");
    if (dir.empty()) {
        return;
    }
    const formats::Palette pal = surface.rgb_palette();
    std::vector<std::uint8_t> rgb;
    for (std::int32_t y = 0; y < part.h * zoom; ++y) {
        for (std::int32_t x = 0; x < part.w * zoom; ++x) {
            const auto& c = pal.colors[surface.pixels().at({x / zoom, y / zoom})];
            rgb.insert(rgb.end(), {c.r, c.g, c.b});
        }
    }
    const auto png = formats::encode_png_rgb(static_cast<std::uint32_t>(part.w * zoom),
                                             static_cast<std::uint32_t>(part.h * zoom), rgb);
    std::filesystem::create_directories(content::from_utf8(dir));
    std::ofstream(content::from_utf8(dir) / (name + ".png"), std::ios::binary)
        .write(reinterpret_cast<const char*>(png.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
               static_cast<std::streamsize>(png.size()));
}

std::string data_dir() {
    return content::environment_variable("MOO2_LBX_DIR");
}

// Buttons below each other; a row is one button: plain, dimmed, active.
class Sheet {
public:
    explicit Sheet(const formats::Vga6Palette& palette) {
        surface_.set_size({640, 900});
        surface_.set_palette(palette);
    }
    void row(const ui::MenuFaces<std::shared_ptr<const render::Sprite>>& faces, std::int32_t gap) {
        std::int32_t x = 2;
        const render::Size size = faces[0]->size;
        for (const std::size_t look : {0U, 2U, 1U}) {
            if (faces[look]) {
                surface_.draw(*faces[look], {x, y_});
            }
            x += size.w + 3;
        }
        width_ = std::max(width_, x);
        y_ += size.h + gap;
    }
    void write(const std::string& name, std::int32_t zoom) const { picture(surface_, {width_, y_}, zoom, name); }

private:
    ui::Surface surface_{};
    std::int32_t y_ = 2;
    std::int32_t width_ = 0;
};

// How many pixels of the first `rows` rows differ.
int different(const ui::Surface& a, const ui::Surface& b, std::int32_t rows) {
    int out = 0;
    for (std::int32_t y = 0; y < rows; ++y) {
        for (std::int32_t x = 0; x < a.width(); ++x) {
            out += a.pixels().at({x, y}) == b.pixels().at({x, y}) ? 0 : 1;
        }
    }
    return out;
}

constexpr std::int32_t kVersionRow = 430;  // of the main menu: below stands a text

// The version text of the main menu by hand: font 1, two colours, at the original's place (docs/re/new-game.md).
void draw_version(ui::Surface& surface, const render::FontSet& fonts, const std::string& text, std::int32_t extra = 0) {
    render::TextStyle style;
    style.font = 1;
    style.colours[0] = 208;
    style.colours[1] = 215;
    render::draw_text(surface.pixels(), fonts, style, {492 + extra, 433}, text, nullptr);
}

}  // namespace

TEST_CASE("Classic menus: the original's pictures and nothing else (needs MOO2_LBX_DIR)", "[ui][menus][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(data_dir())};
    ui::Assets assets(files);
    const auto sprite = [&](std::string_view archive, std::size_t entry, std::size_t frame = 0) {
        const auto s = assets.sprite(archive, entry, frame);
        REQUIRE(s);
        return *s;
    };
    const auto menu = ui::load_main_menu_art(assets);
    REQUIRE(menu);
    CHECK((*menu)->remake == nullptr);
    // The painting, the fifty pictures of the monitor, the six buttons at the original's places; no saved game.
    ui::MainMenuScreen screen(*menu, nullptr);
    ui::Surface drawn;
    screen.draw(drawn);
    ui::Surface by_hand;
    by_hand.set_palette((*menu)->base_palette);
    REQUIRE((*menu)->palette_part);
    by_hand.apply(*(*menu)->palette_part);
    by_hand.draw(*sprite("MAINMENU.LBX", 1), {0, 0});
    for (std::size_t f = 0; f < 50; ++f) {
        by_hand.draw(*sprite("MAINMENU.LBX", 0, f), {0, 0});
    }
    constexpr std::array<std::int32_t, 6> kRows{172, 195, 217, 240, 262, 285};
    for (std::size_t b = 0; b < kRows.size(); ++b) {
        by_hand.draw(*sprite("MAINMENU.LBX", 3 + 3 * b + (b < 2 ? 2 : 0)), {415, kRows[b]});
    }
    draw_version(by_hand, *(*menu)->fonts, "Version 1.31");  // Classic keeps the original's number (#2642)
    CHECK(different(drawn, by_hand, 480) == 0);
    CHECK(std::ranges::equal(drawn.palette(), by_hand.palette()));

    // The game menu: the panel of the data; the volumes at nothing.
    const auto game = ui::load_game_menu_art(assets, false);
    REQUIRE(game);
    CHECK((*game)->remake == nullptr);
    const auto asked = ui::load_game_menu_art(assets, false, std::nullopt, true);  // whatever the setting says (#2978)
    REQUIRE(asked);
    CHECK((*asked)->remake == nullptr);
    ui::Surface map;
    map.set_palette(*(*game)->made_for);
    ui::GameMenuState state;
    state.music = -1;
    state.effects = -1;
    ui::draw_game_menu(map, **game, state);
    ui::Surface panel;
    panel.set_palette(*(*game)->made_for);
    panel.draw(*sprite("GAME.LBX", 0), ui::kGameMenuAt);
    CHECK(different(map, panel, 480) == 0);

    // The load list stands before the original's main menu.
    const auto list = ui::load_game_menu_art(assets, true);
    REQUIRE(list);
    CHECK((*list)->backdrop == sprite("MAINMENU.LBX", 21));
}

TEST_CASE("Remake menus: buttons and panels from the player's pictures (needs MOO2_LBX_DIR)", "[ui][menus][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(data_dir())};
    ui::Assets assets(files);
    for (const Language language : {Language::english, Language::german}) {
        const std::string name = language == Language::english ? "en" : "de";
        INFO(name);
        const auto menu = ui::load_main_menu_art(assets, language);
        REQUIRE(menu);
        REQUIRE((*menu)->remake);
        const ui::RemakeMainMenu& own = *(*menu)->remake;
        ui::Surface colours;
        colours.set_palette((*menu)->base_palette);
        colours.apply(*(*menu)->palette_part);
        for (std::size_t row = 0; row < own.pixels.size(); ++row) {
            for (std::size_t look = 0; look < ui::kMenuLooks; ++look) {
                std::int32_t paint = 0;
                std::int32_t darkest = 0;
                for (const std::int16_t v : own.pixels[row][look].pixels) {
                    const formats::Vga6 c = v < 0 ? formats::Vga6{} : colours.palette()[static_cast<std::size_t>(v)];
                    paint += c == formats::Vga6{8, 14, 6} ? 1 : 0;
                    darkest += c == formats::Vga6{7, 12, 5} ? 1 : 0;
                }
                INFO("row " << row << ", look " << look << ": " << paint << " and " << darkest);
                CHECK(paint > 150);
                CHECK(darkest < paint);  // mostly the lighter paint, as in the painted words
            }
        }
        if (language == Language::english) {
            CHECK(own.pixels[1][0].pixels == ui::to_pixels(*(*menu)->buttons[1][0]).pixels);  // LOAD GAME as painted
        }
        // A painted word above each of ours.
        Sheet main(colours.palette());
        constexpr std::array<std::size_t, 9> kBeside{0, 1, 2, 1, 3, 0, 2, 4, 5};
        for (std::size_t row = 0; row < own.buttons.size(); ++row) {
            main.row((*menu)->buttons[kBeside[row]], 1);
            main.row(own.buttons[row], 5);
        }
        main.write("main-" + name, 4);

        const auto game = ui::load_game_menu_art(assets, false, language);
        REQUIRE(game);
        REQUIRE((*game)->remake);
        CHECK((*game)->remake->panel->size == render::Size{307, 378});
        Sheet buttons(*(*game)->made_for);
        constexpr std::array<std::size_t, 12> kModel{0, 1, 2, 3, 0, 5, 2, 1, 4, 0, 4, 5};
        for (std::size_t b = 0; b < kModel.size(); ++b) {
            const auto& faces = (*game)->remake->buttons[b];
            CHECK(faces[0]->size.w == 105);
            const auto& model = (*game)->main_buttons[kModel[b]];
            buttons.row({model[0], model[1], nullptr}, 1);
            buttons.row(faces, 5);
        }
        buttons.write("game-" + name, 4);
        ui::Surface panel;
        panel.set_palette(*(*game)->made_for);
        panel.draw(*(*game)->remake->panel, {0, 0});
        picture(panel, {307, 378}, 2, "panel-" + name);
        // The second lettering (#2978), plain, held and dimmed; each dot as one pixel.
        const auto second = ui::load_game_menu_art(assets, false, language, true);
        REQUIRE(second);
        REQUIRE((*second)->remake);
        Sheet different_words(*(*second)->made_for);
        for (std::size_t b = 0; b < kModel.size(); ++b) {
            different_words.row((*second)->remake->buttons[b], 5);
            CHECK(ui::to_pixels(*(*second)->remake->buttons[b][0]).pixels !=
                  ui::to_pixels(*(*game)->remake->buttons[b][0]).pixels);
        }
        different_words.write("game-different-" + name, 1);
        ui::Surface different_panel;
        different_panel.set_palette(*(*second)->made_for);
        different_panel.draw(*(*second)->remake->panel, {0, 0});
        picture(different_panel, {307, 378}, 1, "panel-different-" + name);

        const auto options = ui::load_options_screen_art(assets, language);
        REQUIRE(options);
        CHECK((*options)->console->size == render::Size{482, 268});
        const auto several = ui::load_multiplayer_setup_art(assets);
        REQUIRE(several);
        Sheet console((*options)->base.palette);
        for (std::size_t b = 0; b < (*options)->buttons.size(); ++b) {
            const auto& model = (*several)->modes[b % ui::kMultiplayerModes];
            console.row({model[0], model[1], nullptr}, 1);
            console.row((*options)->buttons[b], 5);
        }
        console.write("options-" + name, 4);
    }
}

TEST_CASE("Remake main menu: the program's own number stands where Classic has 1.31 (needs MOO2_LBX_DIR, #2642)",
          "[ui][menus][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(data_dir())};
    ui::Assets assets(files);
    const Version own = version();
    const std::string text =
        "Version " + std::to_string(own.major) + "." + std::to_string(own.minor) + "." + std::to_string(own.patch);
    for (const Language language : {Language::english, Language::german}) {
        const auto menu = ui::load_main_menu_art(assets, language);
        REQUIRE(menu);
        auto bare_art = std::make_shared<ui::MainMenuArt>(**menu);
        bare_art->version_text.clear();
        for (const std::int32_t width : {640, 854, 1280}) {
            INFO("language " << static_cast<int>(language) << ", width " << width);
            const auto draw = [width](const std::shared_ptr<const ui::MainMenuArt>& art) {
                ui::MainMenuScreen screen(art, nullptr);
                screen.set_canvas_width(width);
                ui::Surface out;
                out.set_width(width);
                screen.draw(out);
                return out;
            };
            const ui::Surface shown = draw(*menu);
            ui::Surface expected = draw(bare_art);
            CHECK(different(shown, expected, 480) > 100);
            draw_version(expected, *(*menu)->fonts, text, width - 640);  // it moves with the monitor to the right edge
            CHECK(different(shown, expected, 480) == 0);
        }
    }
}

TEST_CASE("Remake main menu: the opening ends in the finished menu at every width (needs MOO2_LBX_DIR)",
          "[ui][menus][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(data_dir())};
    ui::Assets assets(files);
    const auto menu = ui::load_main_menu_art(assets, Language::english);
    REQUIRE(menu);
    for (const std::int32_t width : {640, 854, 1280}) {
        INFO("width " << width);
        ui::MainMenuScreen screen(*menu, nullptr);
        screen.set_canvas_width(width);
        screen.start_opening({}, true);
        ui::Surface surface;
        surface.set_width(width);
        std::size_t shown = ui::kMenuTitleFrames;
        for (int n = 0; n < 1000 && screen.state().opening; ++n) {
            if (*screen.state().opening != shown) {
                shown = *screen.state().opening;
                screen.draw(surface);
                if (width == 640) {
                    picture(surface, ui::kScreenSize, 1, "opening-" + std::to_string(shown));
                }
            }
            screen.tick();
        }
        REQUIRE_FALSE(screen.state().opening);
        const ui::Surface last = surface;
        screen.draw(surface);
        picture(surface, {width, ui::kScreenSize.h}, 1, "menu-" + std::to_string(width));
        // The last picture has the buttons already where they stay: hardly a pixel changes.
        CHECK(different(last, surface, kVersionRow) < 2500);
    }
}
