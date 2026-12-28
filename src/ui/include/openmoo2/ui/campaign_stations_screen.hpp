// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The stations a player has reached in a campaign (#2103, docs/design/campaign.md section 24; Remake only), in the look
// of the original's dialogs (native-look.md): each run with the place where it stands, then its stations, the last one
// first. The chosen one is gone on with, or is the beginning of a new run beside the old one.
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// One line of the window (UTF-8).
struct StationRow {
    std::string title{};
    std::string date{};   // when it was played last; only where the run stands
    std::string about{};  // what was behind the player there, a line for each map and choice
    bool go_on = false;   // where the run stands: going on, else beginning again
};

inline constexpr std::size_t kStationRowsVisible = 11;
[[nodiscard]] render::Rect station_row_rect(std::size_t visible_row) noexcept;
// 0 go on or begin again, 1 back.
[[nodiscard]] render::Rect station_button_rect(std::size_t index) noexcept;

class CampaignStationsScreen final : public Screen {
public:
    using Take = std::function<Transition(std::size_t row)>;
    CampaignStationsScreen(std::shared_ptr<const MetalArt> art, std::string title, std::vector<StationRow> rows,
                           Language language, Take take);

    [[nodiscard]] std::string_view name() const noexcept override { return "campaign-stations"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    [[nodiscard]] MarkFields mark_fields() const override;
    void draw(Surface& surface) override;

    [[nodiscard]] std::size_t chosen() const noexcept { return chosen_; }
    [[nodiscard]] const std::vector<StationRow>& rows() const noexcept { return rows_; }

private:
    [[nodiscard]] Transition press(std::size_t button) const;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;
    void choose(std::size_t row);

    std::shared_ptr<const MetalArt> art_;
    std::string title_;
    std::vector<StationRow> rows_;
    LiveLanguage language_;
    Take take_;
    ListScroller scroller_;
    ButtonRow buttons_;
    std::size_t chosen_ = 0;
};

}  // namespace openmoo2::ui
