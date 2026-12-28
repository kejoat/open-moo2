// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the Remake adds to the fleet panel: a letter on each exploring ship (#301) and a strip beside the box with their
// number and a STOP button, and the battle forecast for the star under the pointer (#303).
#include <algorithm>
#include <format>
#include <memory>

#include "openmoo2/app/forecast.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::app {
namespace {

constexpr ui::TextLook kWords{.font = 2, .shade = {0, 14, 0}, .body = {18, 36, 14}};
constexpr formats::Vga6 kEdgeGrey{22, 22, 24};  // a grey edge like the boxes'
constexpr std::int32_t kStripWidth = 210, kLine = 16, kTextLine = 12, kEdge = 6, kButtonHeight = 23, kButtonWidth = 90;

// The exploring ships among those of the panel.
std::vector<std::uint16_t> exploring_of(const Session& session, const ui::FleetPanel& panel) {
    std::vector<std::uint16_t> out;
    if (!session.comforts.scouts) {
        return out;  // switched off nobody explores, and STOP could do nothing (#1585)
    }
    // Asked several times for each picture: with many of both not every ship goes through the whole list (#1955).
    std::vector<std::uint16_t> exploring;
    for (const Scout& s : session.scouts) {
        if (s.empire == session.viewer) {
            exploring.push_back(s.ship);
        }
    }
    if (exploring.empty()) {
        return out;
    }
    std::ranges::sort(exploring);
    for (const std::uint16_t ship : panel.slots()) {
        if (std::ranges::binary_search(exploring, ship)) {
            out.push_back(ship);
        }
    }
    return out;
}

void draw_frame(ui::Surface& surface, const ui::NativePainter& painter, render::Rect r) {
    surface.pixels().fill_rect(r, painter.colour(kEdgeGrey));
    surface.pixels().fill_rect({r.x + 2, r.y + 2, r.w - 4, r.h - 4}, painter.colour({0, 0, 0}));
}

// The forecast's lines are in the fonts' codes (they carry names from the player's data) and may need two rows each.
std::vector<std::string> wrapped(const ui::NativePainter& painter, const std::vector<std::string>& lines,
                                 std::int32_t width) {
    std::vector<std::string> out;
    for (const std::string& line : lines) {
        std::size_t start = 0;
        while (start < line.size()) {
            std::size_t end = line.size();
            while (painter.line_width(kWords, std::string_view{line}.substr(start, end - start)) > width) {
                const std::size_t space = line.rfind(' ', end - 1);
                if (space == std::string::npos || space <= start) {
                    break;
                }
                end = space;
            }
            out.push_back(line.substr(start, end - start));
            start = end < line.size() ? end + 1 : end;
        }
    }
    return out;
}

// The panel's last forecast, kept until the game, the star, the marks or the language change.
struct ForecastCache {
    std::uint64_t revision = 0;
    std::size_t star = 0;
    std::vector<std::uint16_t> marked{};
    Language language = Language::english;  // of `lines` (#1455)
    std::vector<std::string> lines{};
    bool filled = false;
};

}  // namespace

// Draws the forecast under the "attack which target" dialog; empty when there is none.
ui::TargetFooter forecast_footer(Session& session, ForecastWords words, render::Point origin) {
    // More rows below the window would lie over its CLOSE.
    constexpr std::size_t kRowsBelowWindow = 8;
    if (words.lines.empty() || !session.assets) {
        return {};
    }
    OPENMOO2_LOG_TRACE("app", "forecast footer, {} lines", words.lines.size());
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        OPENMOO2_LOG_WARN("app", "battle forecast: {}", art.error());
        return {};
    }
    const std::shared_ptr<const ui::MetalArt> metal = std::move(*art);
    constexpr std::int32_t kWidth = 347;  // as wide as the star window
    // Counted as drawn: with names that wrap, eight lines would be many more rows (#1843).
    ui::Surface scratch;
    const ui::NativePainter measure(scratch, metal->palette, metal->fonts.get());
    words = fit_rows(session, std::move(words), kRowsBelowWindow, [&measure](const std::vector<std::string>& lines) {
        return wrapped(measure, lines, kWidth - 2 * kEdge).size();
    });
    if (words.lines.empty()) {
        return {};
    }
    const auto place = std::make_shared<render::Rect>();
    const auto draw = [metal, lines = std::move(words.lines), origin, place](ui::Surface& surface) {
        constexpr std::int32_t kWindowHeight = 273;
        surface.clear_clip();
        const ui::NativePainter painter(surface, metal->palette, metal->fonts.get());
        const std::vector<std::string> rows = wrapped(painter, lines, kWidth - 2 * kEdge);
        const std::int32_t height = 2 * kEdge + static_cast<std::int32_t>(rows.size()) * kTextLine;
        const render::Rect r{origin.x, std::min(origin.y + kWindowHeight, ui::kScreenSize.h - height), kWidth, height};
        *place = r;
        draw_frame(surface, painter, r);
        for (std::size_t i = 0; i < rows.size(); ++i) {
            painter.line(kWords, {r.x + kEdge + 2, r.y + kEdge + static_cast<std::int32_t>(i) * kTextLine}, rows[i]);
        }
    };
    return {.draw = draw, .place = place, .tip = std::move(words.parts)};
}

// Hooks the scout letters and the footer strip into the fleet panel.
void add_panel_extras(Session& session, ui::FleetPanelHooks& hooks) {
    if ((!session.comforts.scouts && !session.comforts.battle_forecast) || !session.assets) {
        return;
    }
    OPENMOO2_LOG_TRACE("app", "fleet panel extras added");
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        OPENMOO2_LOG_WARN("app", "fleet panel extras: {}", art.error());
        return;
    }
    const std::shared_ptr<const ui::MetalArt> metal = std::move(*art);
    hooks.cell_mark = [&session, metal](ui::Surface& surface, render::Point cell, std::uint16_t ship) {
        if (!session.comforts.scouts || !is_scout(session, ship)) {
            return;
        }
        const ui::NativePainter painter(surface, metal->palette, metal->fonts.get());
        surface.pixels().fill_rect({cell.x + 3, cell.y + 3, 11, 12}, painter.colour({0, 0, 0}));
        painter.text(kWords, {cell.x + 9, cell.y + 5}, "E", ui::TextPlace::centre);
    };
    auto cache = std::make_shared<ForecastCache>();
    hooks.footer = [&session, metal, cache](const ui::FleetPanel& panel,
                                            std::optional<std::size_t> star) -> std::optional<ui::PanelFooter> {
        const std::vector<std::uint16_t> ships = exploring_of(session, panel);
        std::vector<std::string> forecast;
        if (star && session.comforts.battle_forecast && panel.view().own()) {
            const std::vector<std::uint16_t> marked = panel.marked_slots();
            if (!cache->filled || cache->revision != session.revision || cache->star != *star ||
                cache->marked != marked || cache->language != session.language) {
                *cache = {
                    session.revision, *star, marked, session.language, panel_forecast(session, marked, *star), true};
            }
            forecast = cache->lines;
        }
        if (ships.empty() && forecast.empty()) {
            return std::nullopt;
        }
        const bool de = session.language == Language::german;
        std::string words;
        if (!ships.empty()) {
            words = ships.size() == 1 ? std::string{de ? "1 Schiff erkundet selbst" : "1 ship exploring by itself"}
                                      : std::format("{} {}", ships.size(),
                                                    de ? "Schiffe erkunden selbst" : "ships exploring by themselves");
        }
        const std::int32_t scout_height = ships.empty() ? 0 : kLine + kButtonHeight;
        // Two rows per line at most; the frame is drawn as high as the rows need.
        const std::int32_t forecast_height = static_cast<std::int32_t>(forecast.size()) * 2 * kTextLine;
        ui::PanelFooter strip{.size = {kStripWidth, 2 * kEdge + scout_height + forecast_height}};
        strip.draw = [metal, words, forecast, de, scout_height](ui::Surface& surface, render::Rect r) {
            const ui::NativePainter measure(surface, metal->palette, metal->fonts.get());
            const std::vector<std::string> rows = wrapped(measure, forecast, r.w - 2 * kEdge);
            r.h = 2 * kEdge + scout_height + static_cast<std::int32_t>(rows.size()) * kTextLine;
            ui::NativePainter painter(surface, metal->palette, metal->fonts.get());
            draw_frame(surface, painter, r);
            std::int32_t y = r.y + kEdge;
            if (scout_height > 0) {
                painter.text(kWords, {r.x + r.w / 2, y}, words, ui::TextPlace::centre);
                const render::Rect button{r.x + (r.w - kButtonWidth) / 2, y + kLine, kButtonWidth, kButtonHeight};
                ui::draw_socket(painter, *metal, button);
                ui::draw_button(painter, metal->button, button, de ? "STOPP" : "STOP", false, true);
                y += scout_height;
            }
            for (const std::string& row : rows) {
                painter.line(kWords, {r.x + kEdge + 2, y}, row);
                y += kTextLine;
            }
        };
        if (!ships.empty()) {
            strip.open = [&session, ships](ui::FleetPanel&) {
                OPENMOO2_LOG_DEBUG("app", "fleet panel: STOP for {} exploring ships", ships.size());
                (void)toggle_scouts(session, ships);
                return ui::Transition::stay();
            };
        }
        return strip;
    };
}

}  // namespace openmoo2::app
