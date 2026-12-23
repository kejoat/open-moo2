// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Our lettering beside the original's painted words (#537), with the player's data (MOO2_LBX_DIR, owner's PC only): our
// word on a wiped button is much nearer to the painted one than the game's font was, in place, size and colour. With
// OPENMOO2_PICTURES_DIR the same pictures are written enlarged, with all labels of our own windows before and after.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;

namespace {

// Writes a part of a surface as PNG, every pixel `zoom` times; nothing without OPENMOO2_PICTURES_DIR.
void picture(const ui::Surface& surface, render::Rect part, std::int32_t zoom, const std::string& name) {
    const std::string dir = content::environment_variable("OPENMOO2_PICTURES_DIR");
    if (dir.empty()) {
        return;
    }
    const formats::Palette pal = surface.rgb_palette();
    std::vector<std::uint8_t> rgb;
    for (std::int32_t y = 0; y < part.h * zoom; ++y) {
        for (std::int32_t x = 0; x < part.w * zoom; ++x) {
            const auto& c = pal.colors[surface.pixels().at({part.x + x / zoom, part.y + y / zoom})];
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

// The button as it was before #537: the label in the game's font.
void draw_old_button(ui::NativePainter& painter, const ui::ButtonArt& art, render::Rect r, std::string_view label,
                     std::size_t face) {
    painter.image(ui::with_width(art.faces.at(face), r.w), {r.x, r.y});
    const ui::TextLook& look = face == 2 ? art.dim_label : (face == 1 ? art.pressed_label : art.label);
    const std::int32_t down = face == 1 ? 1 : 0;
    painter.text(look, {r.x + r.w / 2 + down, r.y + art.label_top.at(static_cast<std::size_t>(down))},
                 ui::upper_utf8(label), ui::TextPlace::centre);
}

// How far two equally large parts of the surface differ in brightness, summed up.
std::int64_t difference(const ui::Surface& s, render::Point a, render::Point b, render::Size size) {
    std::int64_t sum = 0;
    for (std::int32_t y = 0; y < size.h; ++y) {
        for (std::int32_t x = 0; x < size.w; ++x) {
            const auto& ca = s.palette()[s.pixels().at({a.x + x, a.y + y})];
            const auto& cb = s.palette()[s.pixels().at({b.x + x, b.y + y})];
            sum += std::abs(ca.r + ca.g + ca.b - cb.r - cb.g - cb.b);
        }
    }
    return sum;
}

}  // namespace

TEST_CASE("lettering: our words look like the painted ones beside them (needs MOO2_LBX_DIR)", "[ui][lettering][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    ui::Assets assets(files);
    const auto metal = ui::load_metal_art(assets);
    REQUIRE(metal);
    const auto console = ui::load_console_art(assets);
    REQUIRE(console);

    // The buttons with a painted word that our faces are made of.
    struct Model {
        const ui::ButtonArt* art;
        const formats::Vga6Palette* palette;
        const render::FontSet* fonts;
        std::string_view archive;
        std::size_t entry;
        std::string_view word;
        std::string name;
    };
    const std::array<Model, 3> models{
        {{&(*metal)->button, &(*metal)->palette, (*metal)->fonts.get(), "GAME.LBX", 10, "Accept", "metal"},
         {&(*console)->button, &(*console)->palette, (*console)->fonts.get(), "RACEOPT.LBX", 2, "Clear", "console"},
         {&(*console)->button, &(*console)->palette, (*console)->fonts.get(), "RACEOPT.LBX", 3, "Accept", "console2"}}};
    for (const Model& model : models) {
        ui::Surface surface;
        surface.set_palette(*model.palette);
        ui::NativePainter painter(surface, *model.palette, model.fonts);
        render::Size size;
        for (std::size_t held = 0; held < 2; ++held) {
            const auto sprite = assets.sprite(model.archive, model.entry, held);
            REQUIRE(sprite);
            const ui::PixelImage painted = ui::to_pixels(**sprite);
            size = painted.size;
            const std::int32_t y = 10 + static_cast<std::int32_t>(held) * (size.h + 4);
            const std::int32_t step = size.w + 6;
            painter.image(painted, {10, y});
            ui::draw_button(painter, *model.art, {10 + step, y, size.w, size.h}, model.word, held == 1, true);
            draw_old_button(painter, *model.art, {10 + 2 * step, y, size.w, size.h}, model.word, held);
            const std::int64_t now = difference(surface, {10, y}, {10 + step, y}, size);
            const std::int64_t before = difference(surface, {10, y}, {10 + 2 * step, y}, size);
            INFO(model.name << ", held " << held << ": now " << now << ", with the game's font " << before);
            CHECK(now < before);
        }
        const render::Rect all{4, 4, 3 * size.w + 24, 2 * size.h + 16};
        picture(surface, all, 1, "beside-" + model.name + "-1x");
        picture(surface, all, 6, "beside-" + model.name + "-6x");
    }

    // The two further kinds of painted words the method is made for (#538, #539): a new word beside a painted one, on
    // the same button with its word wiped.
    const ui::LetterLook dark{.body = {0, 3, 0}, .glow_percent = 12};
    const ui::LetterLook held{.body = {63, 34, 0}, .lit = formats::Vga6{63, 41, 10}};
    const ui::LetterLook green{.body = {7, 13, 5}, .opaque_percent = 92};
    const ui::LetterLook dim{.body = {7, 13, 5}, .opaque_percent = 65};
    {
        ui::Surface surface;
        surface.set_palette((*metal)->palette);
        ui::NativePainter painter(surface, (*metal)->palette, nullptr);
        std::int32_t y = 4;
        for (const std::string_view word : {"SAVE GAME", "GRAPHICS", "CONTROLS", "INTERFACE", "ACCESSIBILITY", "MODS",
                                            "GRAFIK", "TON", "SPIELWEISE", "STEUERUNG", "OBERFLÄCHE", "BEDIENHILFEN"}) {
            for (std::size_t state = 0; state < 2; ++state) {
                const auto sprite = assets.sprite("GAME.LBX", 1, state);
                REQUIRE(sprite);
                const ui::PixelImage painted = ui::to_pixels(**sprite);
                const std::int32_t down = state == 0 ? 0 : 2;
                const std::int32_t x = 4 + static_cast<std::int32_t>(state) * 2 * (painted.size.w + 4);
                painter.image(painted, {x, y});
                const std::int32_t mine = x + painted.size.w + 4;
                painter.image(ui::blank_face(painted, {14, 8 + down, 62, 12}, (*metal)->palette), {mine, y});
                const ui::LetterWord drawn = ui::fitted_word(word, ui::kMenuLetters, 66);
                CHECK(drawn.size.w <= 74);
                ui::draw_word(painter, drawn, state == 0 ? dark : held,
                              {mine + (painted.size.w - drawn.size.w) / 2 + down / 2, y + 9 + down});
            }
            y += 30;
        }
        picture(surface, {0, 0, 392, y}, 1, "further-game-menu-1x");
        picture(surface, {0, 0, 392, y}, 4, "further-game-menu-4x");
    }
    {
        const auto base = assets.font_palette(5);
        const auto menu = assets.picture("MAINMENU.LBX", 1);
        REQUIRE(base);
        REQUIRE(menu);
        ui::Surface surface;
        surface.set_palette((*base)->colours);
        REQUIRE((*menu)->palette);
        surface.apply(*(*menu)->palette);
        ui::NativePainter painter(surface, surface.palette(), nullptr);
        std::int32_t y = 4;
        for (const std::string_view word : {"CONTINUE", "OPTIONS", "OPTIONEN"}) {
            for (std::size_t state = 0; state < 3; ++state) {  // normal, lit, dimmed
                const auto sprite = assets.sprite("MAINMENU.LBX", 3 + state, 0);
                REQUIRE(sprite);
                ui::PixelImage face = ui::to_pixels(**sprite);
                constexpr std::int32_t kX = 4;
                painter.image(face, {kX, y});
                ui::fill_with_tile(face, {12, 5, 133, 13}, {5, 5, 7, 13});
                const std::int32_t mine = kX + face.size.w + 2;
                painter.image(face, {mine, y});
                const ui::LetterWord drawn = ui::filled_word(word, ui::kMonitorLetters, 127);
                CHECK(drawn.size.w == 127);
                ui::draw_word(painter, drawn, state == 2 ? dim : green, {mine + 12, y + 7});
                y += 26;
            }
        }
        picture(surface, {0, 0, 320, y}, 1, "further-monitor-1x");
        picture(surface, {0, 0, 320, y}, 4, "further-monitor-4x");
    }

    // A sheet of the labels of our own windows: the game's font, ours, ours held, ours dimmed.
    struct Label {
        std::string_view word;
        std::int32_t width;
    };
    const auto sheet = [&](const Model& model, const std::vector<Label>& labels, const std::string& name) {
        ui::Surface surface;
        surface.set_palette(*model.palette);
        ui::NativePainter painter(surface, *model.palette, model.fonts);
        render::Point at{4, 4};
        for (const Label& label : labels) {
            const std::int32_t height = model.art->faces[0].size.h;
            draw_old_button(painter, *model.art, {at.x, at.y, label.width, height}, label.word, 0);
            for (std::int32_t k = 0; k < 3; ++k) {
                ui::draw_button(painter, *model.art, {at.x + (k + 1) * (label.width + 3), at.y, label.width, height},
                                label.word, k == 1, k != 2);
            }
            at.y += height + 3;
        }
        picture(surface, {0, 0, 4 * 150 + 20, at.y + 2}, 1, name + "-1x");
        picture(surface, {0, 0, 4 * 150 + 20, at.y + 2}, 3, name + "-3x");
    };
    const std::vector<Label> metal_words{
        {"Defaults", 92},    {"Accept", 92},        {"Standard", 92},      {"Annehmen", 92},     {"New note", 110},
        {"Neue Notiz", 110}, {"Close", 110},        {"Schließen", 110},    {"All kinds", 110},   {"Alle Arten", 110},
        {"Tech tree", 110},  {"Encyclopedia", 144}, {"Enzyklopädie", 144}, {"Skip step", 100},   {"End guide", 100},
        {"Auslassen", 100},  {"Beenden", 100},      {"Reset all", 130},    {"Alle zurück", 130}, {"Abbrechen", 100}};
    const std::vector<Label> console_words{{"Back", 92},     {"Zurück", 92}, {"Accept", 92},  {"Weiter", 92},
                                           {"Original", 92}, {"Galaxy", 92}, {"Galaxie", 92}, {"Clear", 68}};
    sheet(models[0], metal_words, "sheet-metal");
    sheet(models[1], console_words, "sheet-console");
}
