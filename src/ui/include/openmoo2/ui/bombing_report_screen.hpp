// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The box with the results of a bombing of a human's colony (issue #278, docs/re/turn-reports.md section 9): the notice
// frame with the heading in its top picture and the lines of the results left aligned below, CLOSE under them.
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The box that lists what a bombing destroyed.
class BombingReportScreen final : public Screen {
public:
    BombingReportScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                        std::string title, std::vector<std::string> lines, bool after_film = false);
    [[nodiscard]] std::string_view name() const noexcept override { return "bombing-report"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool renews_map() const noexcept override { return true; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    void draw(Surface& surface) override;

private:
    std::shared_ptr<const NoticeBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    std::string title_;
    std::vector<std::string> lines_;
    bool after_film_ = false;  // the title's outline is true black then, else the nearest dark colour of the screen
};

}  // namespace openmoo2::ui
