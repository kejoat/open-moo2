// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the fleet panel shows of the exploring ships (#301): a letter on each of them and a strip with a STOP button.
#include <algorithm>
#include <format>
#include <memory>

#include "openmoo2/app/scouts.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::app {
namespace {

constexpr ui::TextLook kWords{.font = 2, .shade = {0, 14, 0}, .body = {18, 36, 14}};
constexpr std::int32_t kStripWidth = 210, kLine = 16, kEdge = 6, kButtonHeight = 23, kButtonWidth = 90;

std::vector<std::uint16_t> exploring_of(const Session& session, const ui::FleetPanel& panel) {
    std::vector<std::uint16_t> out;
    for (const std::uint16_t ship : panel.slots()) {
        if (is_scout(session, ship)) {
            out.push_back(ship);
        }
    }
    return out;
}

}  // namespace

void add_panel_extras(Session& session, ui::FleetPanelHooks& hooks) {
    if (!session.comforts.scouts || !session.assets) {
        return;
    }
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        OPENMOO2_LOG_WARN("app", "exploring ships: {}", art.error());
        return;
    }
    const std::shared_ptr<const ui::MetalArt> metal = std::move(*art);
    hooks.cell_mark = [&session, metal](ui::Surface& surface, render::Point cell, std::uint16_t ship) {
        if (!is_scout(session, ship)) {
            return;
        }
        ui::NativePainter painter(surface, metal->palette, metal->fonts.get());
        surface.pixels().fill_rect({cell.x + 3, cell.y + 3, 11, 12}, painter.colour({0, 0, 0}));
        painter.text(kWords, {cell.x + 9, cell.y + 5}, "E", ui::TextPlace::centre);
    };
    hooks.footer = [&session, metal](const ui::FleetPanel& panel,
                                     std::optional<std::size_t>) -> std::optional<ui::PanelFooter> {
        const std::vector<std::uint16_t> ships = exploring_of(session, panel);
        if (ships.empty()) {
            return std::nullopt;
        }
        const bool de = session.language == Language::german;
        const std::string words =
            ships.size() == 1
                ? std::string{de ? "1 Schiff erkundet selbst" : "1 ship exploring by itself"}
                : std::format("{} {}", ships.size(), de ? "Schiffe erkunden selbst" : "ships exploring by themselves");
        ui::PanelFooter strip{.size = {kStripWidth, kEdge * 2 + kLine + kButtonHeight}};
        strip.draw = [&session, metal, words](ui::Surface& surface, render::Rect r) {
            ui::NativePainter painter(surface, metal->palette, metal->fonts.get());
            surface.pixels().fill_rect(r, painter.colour({22, 22, 24}));  // a grey edge like the boxes'
            surface.pixels().fill_rect({r.x + 2, r.y + 2, r.w - 4, r.h - 4}, painter.colour({0, 0, 0}));
            painter.text(kWords, {r.x + r.w / 2, r.y + kEdge}, words, ui::TextPlace::centre);
            const bool german = session.language == Language::german;
            const render::Rect button{r.x + (r.w - kButtonWidth) / 2, r.y + kEdge + kLine, kButtonWidth, kButtonHeight};
            ui::draw_socket(painter, *metal, button);
            ui::draw_button(painter, metal->button, button, german ? "STOPP" : "STOP", false, true);
        };
        strip.open = [&session, ships](ui::FleetPanel&) {
            (void)toggle_scouts(session, ships);
            return ui::Transition::stay();
        };
        return strip;
    };
}

}  // namespace openmoo2::app
