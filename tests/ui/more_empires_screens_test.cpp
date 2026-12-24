// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The small screens with 9 to 13 empires (#632, docs/design/more-empires.md "What step 10 built"): number of players,
// banners, humans at one computer, next player, race report, score, star box. With OPENMOO2_LOOK_DIR the hidden case
// writes pictures of them in several sizes: game data, never published.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/report_screen.hpp"
#include "openmoo2/ui/score_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/star_system_popup.hpp"

using namespace openmoo2;

namespace {

constexpr std::array<render::Size, 4> kLookSizes{{{640, 480}, {854, 480}, {1280, 480}, {960, 600}}};

// Writes a picture of the surface as PNG.
void write_look(const std::string& to, const std::string& name, const ui::Surface& s) {
    const formats::Palette pal = s.rgb_palette();
    const render::Size size = s.pixels().size();
    std::vector<std::uint8_t> rgb;
    for (std::int32_t y = 0; y < size.h; ++y) {
        for (std::int32_t x = 0; x < size.w; ++x) {
            const formats::Rgb c = pal.colors[s.pixels().at({x, y})];
            rgb.insert(rgb.end(), {c.r, c.g, c.b});
        }
    }
    const auto png =
        formats::encode_png_rgb(static_cast<std::uint32_t>(size.w), static_cast<std::uint32_t>(size.h), rgb);
    std::ofstream out(std::filesystem::path(content::from_utf8(to)) / (name + ".png"), std::ios::binary);
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));  // NOLINT
    CHECK(out.good());
}

}  // namespace

TEST_CASE("more empires: pictures of the small screens for the eye (OPENMOO2_LOOK_DIR)", "[.][empire-screens]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string to = content::environment_variable("OPENMOO2_LOOK_DIR");
    if (dir.empty() || to.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_LOOK_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto data = content::load_new_game_data(files);
    REQUIRE(data);
    const auto strings = assets.e_strings();
    REQUIRE(strings);
    const auto race_name = [&](std::size_t r) {
        const auto text = (*strings)->at(ui::kEStringRaceName + r % 13);
        return text ? std::string{*text} : std::string{};
    };
    const auto ruler = [&](std::size_t r) { return data->ruler_names[(r % 13) * content::kRulerNamesPerRace + 1]; };
    // Every screen in all sizes; `make` gives a new one.
    const auto look = [&](const std::string& name, const auto& make) {
        for (const render::Size size : kLookSizes) {
            ui::ScreenStack stack;
            stack.set_canvas(size);
            stack.push(make());
            stack.tick();
            ui::Surface s;
            stack.draw(s);
            write_look(to, std::format("{}-{}x{}", name, size.w, size.h), s);
        }
    };

    SECTION("number of players") {
        const auto art = ui::load_new_game_options_art(assets);
        REQUIRE(art);
        for (const int players : {8, 9, 10, 11, 12, 13}) {
            ui::Surface s;
            ui::NewGameOptionsState state;
            state.settings.players = static_cast<std::uint8_t>(players);
            ui::draw_new_game_options(s, **art, state);
            write_look(to, std::format("options-{}", players), s);
        }
    }
    SECTION("banners") {
        for (const bool signs : {false, true}) {
            AccessSettings access;
            access.signs = signs;
            ui::set_access_look(access);
            const auto art = ui::load_banner_art(assets, 7, false, 13);
            REQUIRE(art);
            look(signs ? "banners-signs" : "banners",
                 [&] { return std::make_unique<ui::BannerScreen>(*art, nullptr); });
        }
        ui::set_access_look(AccessSettings{});
        const auto art = ui::load_banner_art(assets, 11, true, 13);
        REQUIRE(art);
        look("banners-taken", [&] {
            auto screen = std::make_unique<ui::BannerScreen>(*art, nullptr);
            screen->set_seat({true, false, false, false, false, true, false, false, true}, nullptr);
            return screen;
        });
    }
    SECTION("humans") {
        const auto art = ui::load_hotseat_setup_art(assets);
        REQUIRE(art);
        for (const int players : {8, 9, 13}) {
            look(std::format("humans-{}", players),
                 [&] { return std::make_unique<ui::HotseatSetupScreen>(*art, 3, players, nullptr); });
        }
    }
    SECTION("next player") {
        for (const std::size_t humans : {std::size_t{8}, std::size_t{10}, std::size_t{11}, std::size_t{13}}) {
            std::vector<ui::SeatRow> rows;
            for (std::size_t r = 0; r < humans; ++r) {
                rows.push_back({.empire = static_cast<std::uint16_t>(r),
                                .race = static_cast<std::uint8_t>(r),
                                .banner = static_cast<std::uint8_t>(r),
                                .done = r == 2 || r == 9,
                                .text = std::format("{}, {}", ruler(r), race_name(r))});
            }
            const auto art = ui::load_next_player_art(assets, rows);
            REQUIRE(art);
            look(std::format("next-{}", humans), [&] {
                auto screen = std::make_unique<ui::NextPlayerScreen>(*art, rows, nullptr);
                screen->set_hover(4);
                return screen;
            });
        }
    }
    SECTION("race report") {
        for (const std::size_t names : {std::size_t{3}, std::size_t{7}, std::size_t{8}, std::size_t{12}}) {
            sim::ReportView view;
            view.race = 4;
            view.colour = 9;
            view.leader = ruler(4);
            view.objective = 2;
            for (std::size_t k = 0; k < names; ++k) {
                (k < names / 2 ? view.allies : view.wars).push_back(race_name(k < 4 ? k : k + 1));
            }
            const auto art = ui::load_report_art(assets, view);
            REQUIRE(art);
            look(std::format("report-{}", names), [&] { return std::make_unique<ui::ReportScreen>(view, *art); });
        }
    }
    SECTION("score") {
        const auto art = ui::load_score_art(assets);
        REQUIRE(art);
        for (const int dead : {7, 8, 9, 12}) {
            sim::ScoreView view;
            view.parts = {.conquest = 50 * dead,
                          .tech = 320,
                          .captured = 60,
                          .people = 214,
                          .time = 90,
                          .total = 934,
                          .percent = 150,
                          .score = 1401};
            view.turns = 212;
            view.people = 214;
            view.captured_colonists = 15;
            view.council_part = dead == 12 ? 1 : 0;
            for (std::size_t k = 0; k < 16; ++k) {
                view.people_icons.push_back({.race = static_cast<std::uint8_t>(k % 13)});
                view.captured_icons.push_back(static_cast<std::uint8_t>(k % 13));
            }
            for (int k = 0; k < dead; ++k) {
                view.eliminated.push_back({.empire = k + 1,
                                           .race = (k + 1) % 13,
                                           .stamp = 35400 + 77 * k,
                                           .leader = ruler(static_cast<std::size_t>(k) + 1)});
            }
            look(std::format("score-{}", dead), [&] { return std::make_unique<ui::ScoreScreen>(view, *art); });
        }
    }
    SECTION("star box") {
        for (const std::size_t empires : {std::size_t{8}, std::size_t{13}}) {
            sim::StarSystemView view;
            view.name = "Alpha";
            view.star_class = 2;
            view.explored = true;
            view.gate_first = view.gate_second = true;
            view.stardate_x10 = 35400;
            for (std::size_t k = 0; k < empires; ++k) {
                view.races.push_back(race_name(k));
                view.leaders.push_back(ruler(k));
                view.gate_first_empires = static_cast<sim::EmpireMask>(view.gate_first_empires | (1U << k));
                sim::SystemFleet fleet{.owner = static_cast<std::uint8_t>(k),
                                       .picture = static_cast<std::uint8_t>(sim::colour_picture(static_cast<int>(k)))};
                fleet.counts.by_hull[k % 5] = 3;
                view.fleets.push_back(fleet);
            }
            view.gate_second_empires = view.gate_first_empires;
            for (std::size_t o = 0; o < 5; ++o) {
                sim::SystemSlot& slot = view.slots[o];
                slot = {.present = true, .planet_type = static_cast<std::uint8_t>(3 + o), .size = 3};
                slot.colony = static_cast<std::uint16_t>(o);
                slot.owner = static_cast<std::uint8_t>(empires - 1 - o);
                slot.owner_colour = static_cast<std::uint8_t>(slot.owner);
                slot.owner_race = race_name(slot.owner);
            }
            const auto art = ui::load_star_system_popup_art(assets, view);
            REQUIRE(art);
            for (int gate = -1; gate < 2; ++gate) {
                ui::Surface s;
                s.set_palette((*assets.font_palette(0))->colours);
                ui::PopupHover hover;
                if (gate >= 0) {
                    hover.gate = static_cast<std::size_t>(gate);
                }
                ui::draw_star_system_popup(s, **art, {147, 104}, 0, hover);
                write_look(to, std::format("star-{}-{}", empires, gate + 1), s);
            }
        }
    }
}
