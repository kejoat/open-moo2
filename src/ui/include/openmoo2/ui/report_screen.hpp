// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The race report screen (the "tech review" of the REPORT button of the diplomacy screen; issue #189, milestone M8),
// read-only, Classic presentation (docs/re/diplomacy-report.md): the empire's portrait with its leader, its title
// (personality and objective), the active spies line, the alliances and wars lists, the four tabs and the RETURN
// button.
// **Not drawn yet:** the technology lists of the tabs and the detail box (names, picture and description of the chosen
// technology): the area stays empty (docs/re/diplomacy-report.md "Open").
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/report_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kReportTabs = 4;  // achievements, colony, weapons, equipment

struct ReportArt {
    std::optional<formats::PalettePart> palette{};
    std::shared_ptr<const render::Sprite> background{};                                    // RACERPRT.LBX 0
    std::shared_ptr<const render::Sprite> portrait{};                                      // RACES.LBX 32 + race
    std::shared_ptr<const render::Sprite> arrow_up{};                                      // RACERPRT.LBX 2
    std::shared_ptr<const render::Sprite> arrow_down{};                                    // 3
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, kReportTabs> tabs{};  // 6..9: normal, chosen
    std::shared_ptr<const render::FontSet> fonts{};
    std::string header{};  // the screen's title
    std::string title{};   // "<personality> <objective>" (the human has the objective only)
    std::string spies{};   // the active spies line
    std::string allies{};  // "<label>\r<races>\r\r<label>\r<races>" block at the bottom left
};

// Loads the pictures and texts for the report described by `view`; `viewer_race` is unused for now.
[[nodiscard]] Expected<std::shared_ptr<const ReportArt>, std::string> load_report_art(Assets& assets,
                                                                                      const sim::ReportView& view);

struct ReportState {
    std::size_t tab = 0;  // the chosen tab
};

void draw_report(Surface& surface, const ReportArt& art, const sim::ReportView& view, const ReportState& state);

class ReportScreen final : public Screen {
public:
    ReportScreen(sim::ReportView view, std::shared_ptr<const ReportArt> art);

    [[nodiscard]] std::string_view name() const noexcept override { return "report"; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;

    [[nodiscard]] const ReportState& state() const noexcept { return state_; }

private:
    sim::ReportView view_;
    std::shared_ptr<const ReportArt> art_;
    ReportState state_{};
};

}  // namespace openmoo2::ui
