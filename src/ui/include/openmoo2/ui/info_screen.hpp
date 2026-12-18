// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The information screen of the galaxy map's INFO button (issue #237), read-only, Classic presentation
// (docs/re/info-screen.md): the income chart at the left and one of five pages at the right: the history graph, the
// technology lists, the race statistics, the turn's messages and the reference texts. Every text and picture comes
// from the player's own data.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/info_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/report_screen.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

enum class InfoPage : std::uint8_t { history, technology, races, summary, reference };

using InfoSprite = std::shared_ptr<const render::Sprite>;

struct InfoArt {
    std::optional<formats::PalettePart> palette{};                  // the screen's 256 colours
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the screen's own pointer picture
    InfoSprite background{};
    std::array<std::array<InfoSprite, 2>, sim::kInfoPages> page_buttons{};  // normal, chosen
    std::array<std::array<InfoSprite, 2>, sim::kHistoryGraphs> graph_buttons{};
    std::array<InfoSprite, 2> more_button{};
    std::array<InfoSprite, sim::kInfoChartValues> bars{};  // null = not shown
    std::array<InfoSprite, sim::kInfoChartValues> legends{};
    std::shared_ptr<const render::FontSet> fonts{};
    char date_separator = '.';  // between the year and its tenth
    std::array<std::string, sim::kInfoPages> titles{};
    std::string income_label{};
    std::string maintenance_label{};
    std::array<std::string, sim::kInfoChartValues> value_names{};
    std::string net_income{};  // with the number filled in
    std::string eliminated{};
    std::string no_contact{};
    std::vector<std::vector<std::string>> traits{};  // per statistics empire: its lines
    ReportArt technology{};                          // the lists of the technology page
};

[[nodiscard]] Expected<std::shared_ptr<const InfoArt>, std::string> load_info_art(Assets& assets,
                                                                                  const sim::InfoView& view);

struct InfoState {
    InfoPage page = InfoPage::reference;
    std::array<bool, sim::kHistoryGraphs> graphs{true, true, true, true};
    std::size_t race_page = 0;  // 0: the first four empires, 1: the others
    ReportState technology{};
};
// What the screen opens with: the page and the graphs of the save (all four when none is switched on).
[[nodiscard]] InfoState initial_info_state(const sim::InfoView& view);

void draw_info(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state);

class InfoScreen final : public Screen {
public:
    // `remembered` (optional) holds the state of the last opening: the original writes the page and the graphs into the
    // player record; the read-only screen keeps them with the session.
    InfoScreen(sim::InfoView view, std::shared_ptr<const InfoArt> art,
               std::shared_ptr<std::optional<InfoState>> remembered = nullptr);

    [[nodiscard]] std::string_view name() const noexcept override { return "info"; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void draw(Surface& surface) override;

    [[nodiscard]] const InfoState& state() const noexcept { return state_; }

private:
    void click(render::Point at);
    Transition leave();

    sim::InfoView view_;
    std::shared_ptr<const InfoArt> art_;
    InfoState state_{};
    std::shared_ptr<std::optional<InfoState>> remembered_{};
    int pulse_ = 0;
};

}  // namespace openmoo2::ui
