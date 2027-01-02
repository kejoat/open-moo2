// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The numbers of the palette that a mod's picture may have (formats/picture_place.hpp) beside what the screens do with
// them (#2945): those that hold the colours of the empires 9 to 13, and those that the lists of the colony do not turn
// into greys. Two lists in two modules, so this test holds them together. And a map frame made of very many runs.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>

#include "openmoo2/formats/picture_place.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/map_bar.hpp"
#include "openmoo2/ui/refit_popup.hpp"

using namespace openmoo2;

namespace {

// Whether no picture may have the number unless the data's has it.
bool taken(std::string_view archive, std::size_t entry, int number) {
    return std::ranges::any_of(formats::shown_with(archive, entry), [number](const formats::ShownWith& way) {
        return std::ranges::any_of(
            way.taken, [number](const formats::NumberRange& r) { return number >= r.first && number <= r.last; });
    });
}

}  // namespace

TEST_CASE("own picture numbers: none that holds the colour of an empire from the ninth on (#2945)",
          "[ui][own-picture]") {
    struct Shown {
        std::string_view archive;
        std::size_t entry;
        const ui::EmpireScreen* screen;
    };
    const auto all = std::to_array<Shown>({
        {"BUFFER0.LBX", 0, &ui::kMapEmpires},        {"STARBG.LBX", 9, &ui::kMapEmpires},
        {"GSTAR.LBX", 1, &ui::kMapEmpires},          {"OFFICER.LBX", 0, &ui::kMapEmpires},
        {"FLEET.LBX", 0, &ui::kMapEmpires},          {"PLNTSUM.LBX", 0, &ui::kPlanetsEmpires},
        {"PLNTSUM.LBX", 83, &ui::kPlanetsEmpires},   {"COLSUM.LBX", 0, &ui::kColoniesEmpires},
        {"COLONY2.LBX", 27, &ui::kColoniesEmpires},  {"COLONY2.LBX", 52, &ui::kColoniesEmpires},
        {"GSTAR.LBX", 23, &ui::kColoniesEmpires},    {"RACEICON.LBX", 0, &ui::kColoniesEmpires},
        {"COLONY.LBX", 6, &ui::kColonyEmpires},      {"PLANETS.LBX", 0, &ui::kColonyEmpires},
        {"BLDG0.LBX", 0, &ui::kColonyEmpires},       {"COLPUPS.LBX", 1, &ui::kColonyEmpires},
        {"COLGCBT.LBX", 0, &ui::kGroundEmpires},     {"RACEICON.LBX", 0, &ui::kGroundEmpires},
        {"RACES.LBX", 0, &ui::kRacesEmpires},        {"RACES.LBX", 63, &ui::kRacesEmpires},
        {"RACES.LBX", 32, &ui::kReportEmpires},      {"RACERPRT.LBX", 0, &ui::kReportEmpires},
        {"APP_PICS.LBX", 0, &ui::kReportEmpires},    {"INFO.LBX", 0, &ui::kInfoEmpires},
        {"DIPLOMAT.LBX", 13, &ui::kAudienceEmpires}, {"DIPLOMAT.LBX", 38, &ui::kAudienceEmpires},
        {"MULTIGM.LBX", 0, &ui::kSeatEmpires},       {"MULTIGM.LBX", 260, &ui::kSeatEmpires},
        {"RACEOPT.LBX", 0, &ui::kBannerEmpires},     {"RACEOPT.LBX", 4, &ui::kBannerEmpires},
        {"RACESEL.LBX", 32, &ui::kBannerEmpires},    {"RACESEL.LBX", 137, &ui::kBannerEmpires},
    });
    for (const Shown& s : all) {
        CHECK_FALSE(s.screen->spare.empty());
        for (const ui::SpareEntry& spare : s.screen->spare) {
            INFO(s.archive << " " << s.entry << ", number " << int{spare.entry});
            CHECK(taken(s.archive, s.entry, spare.entry));
        }
    }
}

TEST_CASE("own picture numbers: a ship has only those that the lists of the colony turn into greys (#2945)",
          "[ui][own-picture]") {
    for (const std::size_t ship : std::to_array<std::size_t>({0, 48, 50, 148, 350, 398})) {
        int offered = 0;
        for (int n = 1; n < 256; ++n) {
            if (taken("SHIPS.LBX", ship, n)) {
                continue;
            }
            ++offered;
            render::Sprite dot{.size = {1, 1}, .coding = render::Sprite::Coding::raw};
            dot.bytes = {static_cast<std::uint8_t>(n)};
            const int shown = ui::ship_icon_sprite(dot).bytes.front();
            INFO("ship " << ship << ", number " << n << " becomes " << shown);
            CHECK(shown > 0x50);
            CHECK(shown < 0x70);
        }
        CHECK(offered == 63);  // all of them that do
    }
}

TEST_CASE("own picture numbers: a bar that is not grey metal is known (#3029)", "[ui][own-picture]") {
    render::Sprite frame{.size = {640, 480}, .coding = render::Sprite::Coding::raw};
    frame.bytes.assign(std::size_t{640} * 480, 12);
    const auto put = [&frame](std::size_t x, std::size_t y, std::uint8_t n) { frame.bytes[y * 640 + x] = n; };
    CHECK(ui::is_grey_bar(frame));
    put(300, 426, 100);  // above the bar, below it and right of it a mod may paint what it likes
    put(300, 474, 100);
    put(600, 450, 100);
    CHECK(ui::is_grey_bar(frame));
    for (const auto& [x, y] : {std::pair{16, 427}, std::pair{526, 472}, std::pair{271, 446}}) {
        put(static_cast<std::size_t>(x), static_cast<std::size_t>(y), 32);
        CHECK_FALSE(ui::is_grey_bar(frame));
        put(static_cast<std::size_t>(x), static_cast<std::size_t>(y), 31);
        CHECK(ui::is_grey_bar(frame));
    }
    render::Sprite runs{.size = {640, 480}};
    runs.bytes = {1, 2, 40};
    runs.runs = {{.row = 440, .skip_from = 0, .column = 20, .offset = 0, .count = 3}};
    CHECK_FALSE(ui::is_grey_bar(runs));
    runs.runs.front().count = 2;
    CHECK(ui::is_grey_bar(runs));
}

TEST_CASE("own picture numbers: a map frame of very many runs takes no longer (#2945)", "[ui][own-picture]") {
    render::Sprite frame{.size = {640, 480}};
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 1; x < 640; x += 2) {  // every second dot is clear
            frame.runs.push_back({.row = y,
                                  .skip_from = x == 1 ? 0 : x - 1,
                                  .column = x,
                                  .offset = static_cast<std::uint32_t>(frame.bytes.size()),
                                  .count = 1});
            frame.bytes.push_back(static_cast<std::uint8_t>(1 + (x + y) % 255));
        }
    }
    const auto dots = ui::dots_of(frame, {0, 0});
    REQUIRE(dots(3, 2) != nullptr);
    CHECK(*dots(3, 2) == 6);
    CHECK(dots(2, 2) == nullptr);
    CHECK(dots(3, 480) == nullptr);
    const auto begin = std::chrono::steady_clock::now();
    for (int n = 0; n < 20; ++n) {
        CHECK(ui::without_bar_words(frame, {0, 0}).runs.size() == frame.runs.size());
    }
    const auto took = std::chrono::steady_clock::now() - begin;
    // 5 seconds when each dot looks through all runs. A build that is not optimised takes 2 seconds on a server of
    // GitHub as it is, and minutes with the fault.
#ifdef NDEBUG
    constexpr std::chrono::milliseconds kMost{1500};
#else
    constexpr std::chrono::milliseconds kMost{20'000};
#endif
    CHECK(took < kMost);
}
