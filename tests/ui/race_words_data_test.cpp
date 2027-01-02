// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated (MOO2_LBX_DIR): our words beside the painted ones of the race choice (#1439), and who gets them: only the
// Remake with German data. With OPENMOO2_PICTURES_DIR the pictures are written, enlarged beside each other.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../app/new_game_walk.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/button_words.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/map_bar.hpp"
#include "openmoo2/ui/menu_pictures.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/race_words.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"
#include "openmoo2/ui/wide_design.hpp"
#include "openmoo2/ui/wide_lists.hpp"

using namespace openmoo2;

namespace {

// Writes a part of a surface, every pixel `zoom` times; nothing without OPENMOO2_PICTURES_DIR.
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

// The letters on a button: how many pixels are less than half as bright as the plate, in which rows.
struct Ink {
    std::int32_t pixels = 0;
    std::int32_t top = 45;
    std::int32_t bottom = 0;
};
Ink ink(const ui::PixelImage& button, const formats::Vga6Palette& palette) {
    Ink out;
    for (std::int32_t y = 12; y < 33; ++y) {
        for (std::int32_t x = 13; x < 108; ++x) {
            const auto& c = palette[static_cast<std::size_t>(std::max<std::int16_t>(button.at(x, y), 0))];
            if (c.r + c.g + c.b < 36) {
                ++out.pixels;
                out.top = std::min(out.top, y);
                out.bottom = std::max(out.bottom, y);
            }
        }
    }
    return out;
}

// The race choice of a session in this mode, opened with clicks and keys as a player does; `custom` = the pictures.
ui::Surface shown(const std::string& dir, save::SidecarMode mode, bool custom, bool natural = true) {
    new_game_walk::Menu game(dir, mode);
    game.session.comforts.natural_names = natural && mode == save::SidecarMode::modern;
    (void)game.session.assets->set_natural_names(game.session.comforts.natural_names);
    new_game_walk::press(game.stack, ui::Key::character, 'n');
    new_game_walk::click(game.stack, {480, 403});
    new_game_walk::press(game.stack, ui::Key::enter);
    if (custom) {
        new_game_walk::click(game.stack, {537, 398});
    }
    REQUIRE(game.stack.top()->name() == "race-select");
    ui::Surface out;
    game.stack.draw(out);
    return out;
}

constexpr render::Rect kOverButtons{356, 40, 240, 50};  // the title

std::int32_t changed(const ui::Surface& a, const ui::Surface& b, render::Rect part) {
    std::int32_t n = 0;
    for (std::int32_t y = part.y; y < part.y + part.h; ++y) {
        for (std::int32_t x = part.x; x < part.x + part.w; ++x) {
            n += a.pixels().at({x, y}) != b.pixels().at({x, y}) ? 1 : 0;
        }
    }
    return n;
}
render::Rect button_rect(std::size_t b) {
    const render::Point o = ui::race_button_origin(b);
    return {o.x, o.y, 123, 45};
}

}  // namespace

TEST_CASE("race words: ours look like the painted ones with the same word (needs MOO2_LBX_DIR)",
          "[ui][race_words][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    ui::Assets assets(files);
    auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto art = ui::load_race_select_art(assets, rules->race);
    REQUIRE(art);
    const auto english = assets.english_e_strings();
    REQUIRE(english);
    // The painted words are the names of the English data or their plural: the nearer one is taken.
    ui::RaceWords one, more;
    for (std::size_t r = 0; r + 1 < ui::kRaceButtons; ++r) {
        const auto name = (*english)->at(645 + r);
        REQUIRE(name);
        one.buttons[r] = std::string{*name};
        more.buttons[r] = one.buttons[r] + "s";
    }
    one.buttons.back() = more.buttons.back() = "Custom";
    one.title = more.title = "SELECT RACE";
    const auto singular = ui::with_race_words(*art, one);
    const auto plural = ui::with_race_words(*art, more);
    const auto bare = ui::bare_race_buttons(**art);
    ui::Surface sheet;
    sheet.set_palette((*art)->base_palette);
    sheet.apply(*(*art)->frame_palette);
    const formats::Vga6Palette palette = sheet.palette();
    std::array<ui::Surface, 2> page{sheet, sheet};
    for (std::size_t b = 0; b < ui::kRaceButtons; ++b) {
        const Ink painted = ink(ui::to_pixels(*(*art)->buttons[b][0]), palette);
        const Ink with_one = ink(ui::to_pixels(*singular->buttons[b][0]), palette);
        const Ink with_more = ink(ui::to_pixels(*plural->buttons[b][0]), palette);
        const bool other = std::abs(with_more.pixels - painted.pixels) < std::abs(with_one.pixels - painted.pixels);
        const Ink& now = other ? with_more : with_one;
        const auto& ours = other ? plural->buttons[b] : singular->buttons[b];
        INFO("button " << b << ": painted " << painted.pixels << " in " << painted.top << ".." << painted.bottom
                       << ", ours " << now.pixels << " in " << now.top << ".." << now.bottom);
        CHECK(ink(bare[b], palette).pixels == 0);  // nothing of the old word is left
        CHECK(now.pixels * 4 > painted.pixels * 3);
        CHECK(now.pixels * 4 < painted.pixels * 5);
        CHECK(std::abs(now.top - painted.top) <= 1);
        CHECK(std::abs(now.bottom - painted.bottom) <= 1);
        const auto y = static_cast<std::int32_t>(b % 7) * 47 + 2;
        for (std::int32_t lit = 0; lit < 2; ++lit) {
            for (std::int32_t k = 0; k < 2; ++k) {
                const auto& row = k == 0 ? (*art)->buttons[b] : ours;
                const render::Point at{2 + (2 * lit + k) * 126, y};
                page[b / 7].draw(*row[0], at);
                if (lit == 1) {
                    page[b / 7].draw(*row[1], at);
                }
            }
        }
    }
    for (std::size_t k = 0; k < page.size(); ++k) {
        picture(page[k], {0, 0, 506, 332}, 3, "beside-" + std::to_string(k));
    }
    // Words to choose from for the button of a race of one's own and of the last one (#1682).
    ui::Surface choices = sheet;
    constexpr std::array<std::array<const char*, 2>, 4> kPairs{
        {{"Eigenes", "Letztes"}, {"Frei", "Zuletzt"}, {"Neues", "Voriges"}, {"Eigenes Volk", "Letztes Volk"}}};
    for (std::size_t k = 0; k < kPairs.size(); ++k) {
        for (std::size_t n = 0; n < 2; ++n) {
            ui::RaceWords words;
            words.buttons.back() = kPairs[k][n];
            const auto pair = ui::with_race_words(*art, words);
            for (std::int32_t lit = 0; lit < 2; ++lit) {
                const render::Point at{2 + (2 * static_cast<std::int32_t>(n) + lit) * 126,
                                       2 + static_cast<std::int32_t>(k) * 47};
                choices.draw(*pair->buttons.back()[0], at);
                if (lit == 1) {
                    choices.draw(*pair->buttons.back()[1], at);
                }
            }
        }
    }
    picture(choices, {0, 0, 506, 190}, 3, "choices");
    ui::Surface titles = sheet;
    titles.draw(*(*art)->title, {10, 10});
    titles.draw(*singular->title, {9, 46});
    picture(titles, {0, 0, 250, 90}, 4, "beside-title");
}

TEST_CASE("letters on painted buttons: four steps from hard to soft (needs MOO2_LBX_DIR)", "[ui][race_words][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    ui::Assets assets(files);
    auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto art = ui::load_race_select_art(assets, rules->race);
    REQUIRE(art);
    const auto english = assets.english_e_strings();
    (void)assets.set_natural_names(true);  // the names a player sees
    const auto german = ui::german_race_words(assets);
    REQUIRE(english);
    REQUIRE(german);
    const bool own = assets.language() == static_cast<unsigned>(formats::Language::german);
    ui::RaceWords words = *german;
    for (std::size_t r = 0; !own && r + 1 < ui::kRaceButtons; ++r) {
        words.buttons[r] = std::string{*(*english)->at(645 + r)};
    }
    if (!own) {
        words.buttons.back() = "Custom";
    }
    // A row for each button; columns: painted, then the four steps, first dark, then lit.
    ui::Surface sheet;
    sheet.set_size({1280, 14 * 47 + 4});
    sheet.set_palette((*art)->base_palette);
    sheet.apply(*(*art)->frame_palette);
    std::array<std::shared_ptr<const ui::RaceSelectArt>, 5> steps{*art};
    for (std::int32_t s = 0; s <= ui::kSoftest; ++s) {
        steps.at(static_cast<std::size_t>(s) + 1) = ui::with_race_words(*art, words, s);
    }
    for (std::size_t b = 0; b < ui::kRaceButtons; ++b) {
        for (std::size_t k = 0; k < steps.size(); ++k) {
            for (std::size_t lit = 0; lit < 2; ++lit) {
                const render::Point at{static_cast<std::int32_t>(lit * 5 + k) * 126 + 2,
                                       static_cast<std::int32_t>(b) * 47 + 2};
                sheet.draw(*steps.at(k)->buttons[b][0], at);
                if (lit == 1) {
                    sheet.draw(*steps.at(k)->buttons[b][1], at);
                }
            }
        }
    }
    picture(sheet, {0, 0, 1262, 14 * 47 + 2}, 1, own ? "race-steps-de" : "race-steps-en");
    // The game menu the same way: a column of the panel for each step, and one with a held look of every button.
    const auto menu = ui::load_game_menu_art(assets, false);
    REQUIRE(menu);
    ui::GameMenuSource source;
    source.panel = ui::to_pixels(*(*menu)->panels[0]);
    for (std::size_t b = 0; b < source.buttons.size(); ++b) {
        for (std::size_t f = 0; f < 2; ++f) {
            source.buttons.at(b).at(f) = ui::to_pixels(*(*menu)->main_buttons[b][f]);
        }
    }
    for (std::size_t k = 0; k < 2; ++k) {
        const auto dimmed = assets.sprite("GAME.LBX", 27 + k, 0);
        REQUIRE(dimmed);
        source.dimmed.at(k) = ui::to_pixels(**dimmed);
    }
    const formats::Vga6Palette colours = (*menu)->made_for.value_or((*menu)->palette);
    for (const Language language : {Language::english, Language::german}) {
        ui::Surface panels;
        panels.set_size({4 * 310, 2 * 380});
        panels.set_palette(colours);
        for (std::int32_t s = 0; s <= ui::kSoftest; ++s) {
            const ui::GameMenuPictures made = ui::make_game_menu_pictures(source, colours, language, s);
            for (std::int32_t held = 0; held < 2; ++held) {
                panels.draw(*ui::to_sprite(made.panel), {s * 310, held * 380});
                for (std::size_t b = 0; held == 1 && b < made.buttons.size(); ++b) {
                    const render::Point at = ui::game_menu_button_at(b);
                    panels.draw(*ui::to_sprite(made.buttons.at(b).at(static_cast<std::size_t>(ui::MenuLook::active))),
                                {s * 310 + at.x, 380 + at.y});
                }
            }
        }
        picture(panels, {0, 0, 4 * 310, 2 * 380}, 1, language == Language::german ? "menu-steps-de" : "menu-steps-en");
    }
}

// The metal where a word was is as even as the painted one beside the words (#2431): in the middle of a painted button
// all rows from the first of the word to its last have one colour.
TEST_CASE("race words: no bright lines behind our words (needs MOO2_LBX_DIR)", "[ui][race_words][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    ui::Assets assets(files);
    auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto art = ui::load_race_select_art(assets, rules->race);
    REQUIRE(art);
    ui::Surface sheet;
    sheet.set_size({2 * 126 + 2, 7 * 47 + 2});
    sheet.set_palette((*art)->base_palette);
    sheet.apply(*(*art)->frame_palette);
    const formats::Vga6Palette palette = sheet.palette();
    const auto bare = ui::bare_race_buttons(**art);
    for (std::size_t b = 0; b < bare.size(); ++b) {
        CAPTURE(b);
        const auto light = [&](std::int32_t x, std::int32_t y) {
            const auto& c = palette[static_cast<std::size_t>(std::max<std::int16_t>(bare[b].at(x, y), 0))];
            return c.r + c.g + c.b;
        };
        std::int32_t least = 1000, most = 0;
        for (std::int32_t y = 15; y < 29; ++y) {
            for (std::int32_t x = 38; x < 86; ++x) {
                least = std::min(least, light(x, y));
                most = std::max(most, light(x, y));
            }
        }
        CHECK(most - least <= 4);  // of 189, less than a shade of this metal
        sheet.draw(*ui::to_sprite(bare[b]),
                   {2 + static_cast<std::int32_t>(b / 7) * 126, 2 + static_cast<std::int32_t>(b % 7) * 47});
    }
    picture(sheet, {0, 0, 254, 331}, 1, "race-bare");
}

// The other buttons with a word of ours on the original's metal, beside the painted ones they are made of (#2431).
TEST_CASE("race words: the metal of other buttons with a word of ours (needs MOO2_LBX_DIR)", "[ui][race_words][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    ui::Assets assets(files);
    const auto base = ui::galaxy_map_palette(assets);
    REQUIRE(base);
    struct Model {
        std::string_view archive;
        std::size_t entry = 0, frame = 0;
        ui::ButtonWordKind word{};
        std::int32_t step = 0;   // the largest step in light from row to row beside the new word, of 189
        std::int32_t off = 0;    // the farthest from an even way down between the new letters
        bool over = false;       // the held picture lies over the one at rest
        render::Rect under_f{};  // right of the foot of the F: metal
    };
    // The limits lie just above what was measured (#2431). With the rows above and below repeated instead, the first
    // four had steps of 12, 54, 42 and 103. The soft edges of the letters of build_fill count as metal here.
    constexpr std::array<Model, 4> kModels{{
        {"BUFFER0.LBX", 2, 0, ui::ButtonWordKind::map_run, 10, 10},
        {"BUFFER0.LBX", 2, 1, ui::ButtonWordKind::map_run_held, 10, 11, true},
        {"COLBLDG.LBX", 5, 0, ui::ButtonWordKind::build_fill, 7, 40, false, {16, 12, 4, 1}},
        {"COLBLDG.LBX", 5, 1, ui::ButtonWordKind::build_fill_held, 13, 9, true, {18, 13, 4, 3}},
    }};
    std::size_t number = 0;
    for (const Model& m : kModels) {
        CAPTURE(number);
        ui::Surface sheet;
        sheet.set_size({220, 50});
        sheet.set_palette(*base);
        if (const auto frame = assets.picture(m.archive, 0); frame && (*frame)->palette) {
            sheet.apply(*(*frame)->palette);
        }
        const auto rest = assets.sprite(m.archive, m.entry, m.over ? 0 : m.frame);
        const auto top = assets.sprite(m.archive, m.entry, m.frame);
        REQUIRE(rest);
        REQUIRE(top);
        const ui::ButtonWord word = ui::button_word(m.word);
        const formats::Vga6Palette colours = sheet.palette();
        const auto made = ui::respelled(*rest, m.over ? *top : nullptr, word, &colours);
        REQUIRE(made);
        const ui::PixelImage painted = ui::to_pixels(**top);
        const ui::PixelImage face = ui::to_pixels(*made);
        const render::Rect& box = word.letters;
        // The colours of the letters: those in the old word's place that the metal around it does not have.
        std::array<bool, 256> metal{}, ink{};
        for (std::int32_t y = 0; y < painted.size.h; ++y) {
            for (std::int32_t x = 0; x < painted.size.w; ++x) {
                const bool in_box = x >= box.x && x < box.x + box.w && y >= box.y && y < box.y + box.h;
                if (const std::int16_t v = painted.at(x, y); v >= 0) {
                    (in_box ? ink : metal).at(static_cast<std::size_t>(v)) = true;
                }
            }
        }
        const auto light_of = [&](const ui::PixelImage& image, std::int32_t x, std::int32_t y) {
            const auto& c = colours[static_cast<std::size_t>(std::max<std::int16_t>(image.at(x, y), 0))];
            return c.r + c.g + c.b;
        };
        // The light at a place of the word if the metal went evenly from the row above it to the row below.
        const auto even = [&](const ui::PixelImage& image, std::int32_t x, std::int32_t y) {
            const std::int32_t from = light_of(image, x, box.y - 1), to = light_of(image, x, box.y + box.h);
            return from + (to - from) * (y - box.y + 1) / (box.h + 1);
        };
        // Some letters have a colour that shines at the ends of the button, too: there the distance from the metal
        // tells.
        std::array<bool, 256> letter{};
        for (std::size_t v = 0; v < letter.size(); ++v) {
            letter.at(v) = ink.at(v) && !metal.at(v);
        }
        for (const ui::LetterPiece& p : word.pieces) {
            constexpr std::int32_t kFar = 40;
            for (std::int32_t y = p.from.y; y < p.from.y + p.from.h; ++y) {
                for (std::int32_t x = p.from.x; x < p.from.x + p.from.w; ++x) {
                    if (std::abs(light_of(painted, x, y) - even(painted, x, y)) > kFar) {
                        letter.at(static_cast<std::size_t>(std::max<std::int16_t>(painted.at(x, y), 0))) = true;
                    }
                }
            }
        }
        const auto index = [&](std::int32_t x, std::int32_t y) {
            return static_cast<std::size_t>(std::max<std::int16_t>(face.at(x, y), 0));
        };
        const auto is_ink = [&](std::int32_t x, std::int32_t y) { return letter.at(index(x, y)); };
        const auto near_ink = [&](std::int32_t x, std::int32_t y) {
            for (std::int32_t v = std::max(y - 1, 0); v <= std::min(y + 1, face.size.h - 1); ++v) {
                for (std::int32_t u = std::max(x - 1, 0); u <= std::min(x + 1, face.size.w - 1); ++u) {
                    if (is_ink(u, v)) {
                        return true;
                    }
                }
            }
            return false;
        };
        const auto light = [&](std::int32_t x, std::int32_t y) { return light_of(face, x, y); };
        // Beside the new word nothing of the old one is left, and no row is much lighter than the one above it, the
        // first row below the word included. Between the letters the metal stays near the even way down.
        std::int32_t left_over = 0, step = 0, off = 0;
        for (std::int32_t x = box.x; x < box.x + box.w; ++x) {
            const bool beside = std::ranges::none_of(
                word.pieces, [&](const ui::LetterPiece& p) { return x >= p.to.x && x < p.to.x + p.from.w; });
            for (std::int32_t y = box.y; y <= box.y + box.h; ++y) {
                const bool under_word = y < box.y + box.h;
                left_over += beside && under_word && ink.at(index(x, y)) && !metal.at(index(x, y)) ? 1 : 0;
                if (beside) {
                    step = std::max(step, std::abs(light(x, y) - light(x, y - 1)));
                }
                if (under_word && !near_ink(x, y)) {
                    off = std::max(off, std::abs(light(x, y) - even(face, x, y)));
                }
            }
        }
        // An F has two arms: beside its foot there is nothing of the letter (#2431).
        std::int32_t third_arm = 0;
        for (std::int32_t y = m.under_f.y; y < m.under_f.y + m.under_f.h; ++y) {
            for (std::int32_t x = m.under_f.x; x < m.under_f.x + m.under_f.w; ++x) {
                third_arm += is_ink(x, y) ? 1 : 0;
            }
        }
        CHECK(third_arm == 0);
        CHECK(left_over == 0);
        CHECK(step <= m.step);
        CHECK(off <= m.off);
        sheet.draw(**rest, {2, 2});
        sheet.draw(**top, {2, 2});
        sheet.draw(*made, {110, 2});
        picture(sheet, {0, 0, 220, 50}, 1, "other-" + std::to_string(number++));
    }
    // The long bar: the painted one above, ours below, and with a button down.
    const auto frame = assets.sprite("BUFFER0.LBX", 0, 0);
    REQUIRE(frame);
    constexpr std::array<std::size_t, ui::kPaintedBar> kPainted{2, 3, 4, 7, 8, 9};
    std::array<std::shared_ptr<const render::Sprite>, ui::kPaintedBar> pressed;
    std::array<render::Point, ui::kPaintedBar> at;
    for (std::size_t k = 0; k < kPainted.size(); ++k) {
        pressed.at(k) = ui::pressed_picture(assets, "BUFFER0.LBX", 1 + kPainted.at(k));
        at.at(k) = ui::kMapButtonPictureAt.at(kPainted.at(k));
    }
    const auto parts = ui::BarParts::from(frame->get(), pressed, at);
    REQUIRE(parts);
    ui::Surface bars;
    bars.set_size({960, 4 * 60});
    bars.set_palette(*base);
    bars.draw(**frame, {0, -ui::kBarRow});
    bars.draw(*ui::to_sprite(parts->bar(960)), {0, 60});
    bars.draw(*ui::to_sprite(parts->bar(960, 3)), {0, 120});
    bars.draw(*ui::to_sprite(parts->bar(960, 1)), {0, 180});
    picture(bars, {0, 0, 960, 240}, 1, "other-bar");
}

// DEFAULT, in German Standard, on the button of the ship design screen (#3049): in the middle of the metal, as high as
// the painted word, and every colour of it on the way from the metal to the ink: no scraps of other letters.
TEST_CASE("race words: the word of a cleared ship stands in the middle of its button (needs MOO2_LBX_DIR)",
          "[ui][race_words][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    ui::Assets assets(files);
    const auto art = ui::load_ship_design_art(assets, {sim::ShipDesignView{}});
    REQUIRE(art);
    ui::Surface sheet;
    sheet.set_size({150, 54});
    sheet.set_palette((*art)->base_palette);
    if ((*art)->ship_palettes[0]) {
        sheet.apply(*(*art)->ship_palettes[0]);
    }
    const formats::Vga6Palette colours = sheet.palette();
    const ui::PixelImage clear = ui::cropped(ui::to_pixels(*(*art)->background), ui::kDesignClearPlate);
    sheet.draw(*ui::to_sprite(clear), {2, 2});
    sheet.draw(*(*art)->clear, {2, 28});
    for (const bool held : {false, true}) {
        CAPTURE(held);
        const auto& made = held ? (*art)->preset_down : (*art)->preset;
        REQUIRE(made);
        const ui::PixelImage old = held ? ui::to_pixels(*(*art)->clear) : clear;
        const ui::PixelImage face = ui::to_pixels(*made);
        const auto colour = [&](std::int32_t x, std::int32_t y) {
            return colours[static_cast<std::size_t>(std::max<std::int16_t>(face.at(x, y), 0))];
        };
        // Ink: nearly black at rest, orange while held.
        const auto is_ink = [&](std::int32_t x, std::int32_t y) {
            const formats::Vga6 c = colour(x, y);
            return held ? c.r > c.b + 30 : c.r + c.g + c.b < 30;
        };
        constexpr render::Rect kMetal{4, 5, 61, 13};
        std::int32_t first = 100, last = -1, top = 100, low = -1, reddish = 0;
        for (std::int32_t y = kMetal.y; y < kMetal.y + kMetal.h; ++y) {
            for (std::int32_t x = kMetal.x; x < kMetal.x + kMetal.w; ++x) {
                reddish += !held && colour(x, y).r > colour(x, y).b + 2 ? 1 : 0;
                if (is_ink(x, y)) {
                    first = std::min(first, x);
                    last = std::max(last, x);
                    top = std::min(top, y);
                    low = std::max(low, y);
                }
            }
        }
        CHECK(std::abs((first - kMetal.x) - (kMetal.x + kMetal.w - 1 - last)) <= 1);
        CHECK(top == (held ? 10 : 7));
        CHECK(low == (held ? 17 : 14));
        CHECK(reddish == 0);
        // The rim is the painted one.
        std::int32_t changed = 0;
        for (std::int32_t y = 0; y < face.size.h; ++y) {
            for (std::int32_t x = 0; x < face.size.w; ++x) {
                const bool inside =
                    x >= kMetal.x && x < kMetal.x + kMetal.w && y >= kMetal.y && y < kMetal.y + kMetal.h;
                changed += !inside && face.at(x, y) != old.at(x, y) ? 1 : 0;
            }
        }
        CHECK(changed == 0);
        sheet.draw(*made, {76, held ? 28 : 2});
    }
    picture(sheet, {0, 0, 150, 54}, 4, "design-button");
}

TEST_CASE("race words: German data and the Remake only (needs MOO2_LBX_DIR)", "[ui][race_words][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    ui::Assets assets(files);
    const bool german = assets.language() == static_cast<unsigned>(formats::Language::german);
    CAPTURE(german);
    for (const bool custom : {false, true}) {
        CAPTURE(custom);
        const std::size_t buttons = custom ? ui::kRaceButtons - 1 : ui::kRaceButtons;
        const ui::Surface classic = shown(dir, save::SidecarMode::classic, custom);
        const ui::Surface remake = shown(dir, save::SidecarMode::modern, custom);
        // Classic is the painted picture, pixel by pixel.
        auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        const auto art = ui::load_race_select_art(assets, rules->race);
        REQUIRE(art);
        ui::Surface painted;
        ui::draw_race_select(painted, **art, {.highlight = ui::kRaceButtons - 1, .picture_mode = custom});
        for (std::size_t b = 0; b + 1 < ui::kRaceButtons; ++b) {
            CAPTURE(b);
            // Which button is lit differs between the two ways here; the lit one is looked at by itself.
            if (changed(classic, painted, button_rect(b)) != 0) {
                CHECK(b == ui::kDefaultRaceHighlight);
            }
        }
        CHECK(changed(classic, painted, kOverButtons) == 0);
        for (std::size_t b = 0; b < buttons; ++b) {
            CAPTURE(b);
            const render::Rect r = button_rect(b);
            CHECK((changed(classic, remake, r) > 0) == german);
            // The rim of the button is the original's.
            CHECK(changed(classic, remake, {r.x, r.y, r.w, 10}) == 0);
            CHECK(changed(classic, remake, {r.x, r.y, 11, r.h}) == 0);
        }
        CHECK((changed(classic, remake, kOverButtons) > 0) == german);
        CHECK(changed(classic, remake, {0, 0, 350, 480}) == 0);
        const std::string name = std::string{german ? "de" : "en"} + (custom ? "-pictures" : "-races");
        picture(classic, {0, 0, 640, 480}, 1, name + "-classic");
        picture(remake, {0, 0, 640, 480}, 1, name + "-remake");
        picture(remake, {350, 40, 256, 390}, 4, name + "-remake-4x");
    }
    if (german) {
        // The switch for the natural names changes the three peoples it knows and no other button.
        const ui::Surface natural = shown(dir, save::SidecarMode::modern, false, true);
        const ui::Surface data = shown(dir, save::SidecarMode::modern, false, false);
        std::int32_t other = 0;
        for (std::size_t b = 0; b < ui::kRaceButtons; ++b) {
            other += changed(natural, data, button_rect(b)) > 0 ? 1 : 0;
        }
        CHECK(other == 3);
        const auto words = ui::german_race_words(assets);
        REQUIRE(words);
        for (const std::string& word : words->buttons) {
            CAPTURE(word);
            CHECK(ui::can_letter(word));
            CHECK(ui::race_name_tier(word) <= ui::kNarrowestName);  // none is squeezed (#1682)
        }
    }
}
