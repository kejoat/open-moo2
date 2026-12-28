// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The texts of the fleets screen (docs/re/fleets-screen.md): the line under the small map (the scanned star, the trip
// of the selected ships or the scanned fleet), the data panel of the scanned ship with its officer, and the box that
// lists what a scrapped ship taught.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/fleets_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// What the fleets screen needs to write its texts: fonts, string tables and tech names of the player's data.
struct FleetsTexts {
    std::shared_ptr<const render::FontSet> fonts{};
    std::shared_ptr<const formats::StringTable> h{}, e{};
    std::shared_ptr<const std::vector<std::string>> tech{};
    std::array<std::string, 5> support{};  // by ship kind 1, 2, 4: what the support ship is for
    std::array<std::string, 4> arcs{};     // the short names of the first four arc bits
    unsigned language = 0;                 // Assets::language()
    [[nodiscard]] std::string h_string(std::size_t number) const;
    [[nodiscard]] std::string e_string(std::size_t number) const;
    [[nodiscard]] std::string tech_name(std::size_t number) const;
    [[nodiscard]] std::string format(std::size_t h_number, std::initializer_list<FormatArg> args) const;
};
[[nodiscard]] Expected<FleetsTexts, std::string> load_fleets_texts(Assets& assets);

// An officer as the original names it in a sentence: rank, name and title.
[[nodiscard]] std::string fleets_officer_name(const FleetsTexts& texts, const sim::ShipDetails& ship);

// The line under the small map for the scanned star. `plan` is the trip of the selected ships there, empty when no ship
// is selected. `original`: with no range left at all it tells a distance of 0, as Classic does.
void draw_fleets_star_line(Surface& surface, const FleetsTexts& texts, const sim::FleetsView& view, std::size_t star,
                           const std::optional<sim::MovePlan>& plan, bool original = true);
[[nodiscard]] std::string fleets_trip_words(const FleetsTexts& texts, const sim::FleetsView& view, std::size_t star,
                                            const sim::MovePlan& plan, bool original);
// The same place for a scanned fleet icon.
void draw_fleets_icon_line(Surface& surface, const FleetsTexts& texts, const sim::FleetsView& view, std::size_t icon,
                           render::Rect box = {0x43, 0xF8, 0xC7, 0x15});

// The data panel of a ship; `portrait` is its officer's picture (null = none), `taller` the rows the panel is longer.
void draw_fleets_ship_panel(Surface& surface, const FleetsTexts& texts, const sim::FleetsView& view,
                            const sim::FleetsShip& ship, const render::Sprite* portrait, std::int32_t taller = 0);

// After SCRAP: one box per foreign ship with the technologies it taught, a click or a key shows the next one.
struct ScrapReport {
    std::string title{};
    std::string text{};
};
[[nodiscard]] std::unique_ptr<Screen> make_scrap_reports(std::shared_ptr<const NoticeBoxArt> box,
                                                         std::shared_ptr<const render::FontSet> fonts,
                                                         std::vector<ScrapReport> reports);

}  // namespace openmoo2::ui
