// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Long names and full designs in their windows (#1871), with the texts of every language of a copy. Needs the player's
// data; no text of them is written down here.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/design_info.hpp"
#include "openmoo2/ui/refit_popup.hpp"
#include "openmoo2/ui/ship_window.hpp"

using namespace openmoo2;

namespace {

// The `count` widest of the names from `first` on, by their place behind it; place 0 is "none".
std::vector<std::size_t> widest(const render::FontSet& fonts, const std::vector<std::string>& names, std::size_t first,
                                std::size_t places, std::size_t count) {
    render::TextStyle style;
    style.font = 1;
    std::vector<std::pair<std::int32_t, std::size_t>> found;
    for (std::size_t k = 1; k < places; ++k) {
        found.emplace_back(-render::text_width(fonts, style, names.at(first + k)), k);
    }
    std::ranges::sort(found);
    std::vector<std::size_t> out;
    for (std::size_t k = 0; k < count; ++k) {
        out.push_back(found.at(k).second);
    }
    return out;
}

constexpr std::size_t kWeapons = 46, kSpecials = 39;

}  // namespace

TEST_CASE("languages: every one of the data keeps full designs in the refit windows (needs MOO2_LBX_DIR)",
          "[ui][language][refit][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const DataLanguage language : content::DataFiles(dir).languages()) {
        INFO(data_language_word(language).code);
        content::DataFiles files(dir);
        files.choose_language(language);
        ui::Assets assets(files);
        const auto fonts = assets.fonts();
        const auto e = assets.e_strings();
        const auto tech = assets.tech_names();
        REQUIRE(fonts);
        REQUIRE(e);
        REQUIRE(tech);
        ui::BuildScreenTexts texts;
        texts.e = *e;
        texts.tech = *tech;
        // Eight times one of the longest weapons, with a modification before its name, and the eight longest specials.
        std::array<std::uint8_t, 99> d{};
        d[0x12] = d[0x13] = d[0x15] = d[0x16] = 5;
        const auto weapons = widest(**fonts, **tech, ui::kInfoNameWeaponPlural, kWeapons, 2);
        for (std::size_t k = 0; k < 8; ++k) {
            d[0x1C + 8 * k] = static_cast<std::uint8_t>(weapons[k % 2]);
            d[0x1C + 8 * k + 2] = 99;
            d[0x1C + 8 * k + 5] = 2;
        }
        for (const std::size_t k : widest(**fonts, **tech, ui::kInfoNameSpecial, kSpecials, 8)) {
            d[0x17 + k / 8] |= static_cast<std::uint8_t>(1U << (k % 8));
        }
        const ui::DesignInfoHeader header{"WWWWWWWWWWWWWW : Wwwwww Wwwwwwwwwwwwww - Wwwww-Wwwww Wwww"};
        struct Room {
            render::Size size{};
            const ui::DesignInfoHeader* header = nullptr;
        };
        for (const Room& room :
             {Room{{ui::kRefitShipInfoWidth, ui::kRefitInfoHeight}, &header},
              Room{{ui::kRefitInfoWidth, ui::kRefitInfoHeight}, &header}, Room{{248, 186}, nullptr}}) {
            CAPTURE(room.size.w);
            const auto l = ui::design_info_paragraph(**fonts, texts, d, room.header, room.size, true);
            CHECK(l.lines.size() > 16);
            CHECK(l.height() <= room.size.h);
            render::TextStyle style;
            style.font = l.style.font;
            style.hspace = l.style.hspace;
            style.space_width = l.style.space_width;
            for (const render::ParagraphLine& line : l.lines) {
                for (const render::ParagraphRun& run : line.runs) {
                    CHECK(run.x + render::text_width(**fonts, style, run.text) <= room.size.w + 3);  // with its spacing
                }
            }
        }
    }
}

// The colony screen prints the name of the leader who serves there without a limit, in both modes, on a dark field of
// 73 columns. No repair was needed: every name of a colony leader is narrower.
TEST_CASE("languages: every one of the data has colony leaders whose names fit their dark field (needs MOO2_LBX_DIR)",
          "[ui][language][colony][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    constexpr std::size_t kNameLetters = 15, kKind = 35;  // places of a leader's record; kind 1: a colony leader
    constexpr std::int32_t kField = 73;
    for (const DataLanguage language : content::DataFiles(dir).languages()) {
        INFO(data_language_word(language).code);
        content::DataFiles files(dir);
        files.choose_language(language);
        ui::Assets assets(files);
        const auto fonts = assets.fonts();
        const auto leaders = content::load_leader_pool(files, assets.language());
        REQUIRE(fonts);
        REQUIRE(leaders);
        render::TextStyle style;
        style.font = 2;
        int seen = 0;
        for (const auto& leader : *leaders) {
            if (leader[kKind] != 1) {
                continue;
            }
            std::string name;
            for (std::size_t k = 0; k < kNameLetters && leader[k] != 0; ++k) {
                name.push_back(static_cast<char>(leader[k]));
            }
            CHECK(render::text_width(**fonts, style, name) <= kField);
            ++seen;
        }
        CHECK(seen > 20);
    }
}

TEST_CASE("languages: every one of the data keeps each weapon in its column of the ship window (needs MOO2_LBX_DIR)",
          "[ui][language][ship-window][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    int original_runs_over = 0;
    bool has_long_names = false;
    for (const DataLanguage language : content::DataFiles(dir).languages()) {
        has_long_names = has_long_names || language == DataLanguage::french || language == DataLanguage::german ||
                         language == DataLanguage::spanish;
        INFO(data_language_word(language).code);
        content::DataFiles files(dir);
        files.choose_language(language);
        ui::Assets assets(files);
        for (int first = 1; first < static_cast<int>(kWeapons); first += 8) {
            sim::ShipWindowView view;
            for (int k = 0; k < 8 && first + k < static_cast<int>(kWeapons); ++k) {
                view.record.w16(0, sim::sf::weapon(k, sim::sf::w_id), first + k);
                view.record.w8(0, sim::sf::weapon(k, sim::sf::w_count), 99);
                view.record.w8(0, sim::sf::weapon(k, sim::sf::w_arc), 15);
            }
            const auto art = ui::load_ship_window_art(assets, view);
            REQUIRE(art);
            ui::ShipWindowArt bare = **art;
            bare.texts.names = std::make_shared<const std::vector<std::string>>(600);
            // Whether a letter stands in the two columns before the ammunition.
            const auto over = [&](bool remake) {
                ui::Surface with;
                ui::Surface without;
                ui::draw_ship_window(with, **art, view, std::nullopt, false, {}, remake);
                ui::draw_ship_window(without, bare, view, std::nullopt, false, {}, remake);
                for (std::int32_t y = 46 + 193 + 13; y < 46 + 193 + 13 + 90; ++y) {
                    for (const std::int32_t x : {159 + 156, 159 + 157}) {
                        if (with.pixels().at({x, y}) != without.pixels().at({x, y})) {
                            return true;
                        }
                    }
                }
                return false;
            };
            CAPTURE(first);
            CHECK_FALSE(over(true));
            original_runs_over += over(false) ? 1 : 0;
        }
    }
    // The test can see it: French, German and Spanish have such names, English data alone has none.
    CHECK((original_runs_over > 0 || !has_long_names));
}
