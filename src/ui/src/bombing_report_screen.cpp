// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/bombing_report_screen.hpp"

#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"

namespace openmoo2::ui {

namespace {
constexpr std::size_t kLineFont = 3;
constexpr std::size_t kTitleFont = 5;
constexpr std::int32_t kTitleTop = 11;  // as in the combat report: the heading's origin below the box top
constexpr std::int32_t kTextTop = 42;   // the first line's origin below the box top (as in the combat report)
constexpr std::int32_t kTitleSpacing = 2;
constexpr std::int32_t kCentre = 320;
}  // namespace

BombingReportScreen::BombingReportScreen(std::shared_ptr<const NoticeBoxArt> art,
                                         std::shared_ptr<const render::FontSet> fonts, std::string title,
                                         std::vector<std::string> lines, bool after_film)
    : art_(std::move(art)),
      fonts_(std::move(fonts)),
      title_(std::move(title)),
      lines_(std::move(lines)),
      after_film_(after_film) {}

Transition BombingReportScreen::handle(const InputEvent& event) {
    // Verified in the original: Enter, Escape and the left button close it; a letter and the space bar do not.
    if ((event.type == InputEvent::Type::key_down && (event.key == Key::enter || event.key == Key::escape)) ||
        (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left)) {
        OPENMOO2_LOG_DEBUG("ui", "bombing report closed");
        return Transition::pop();
    }
    return Transition::stay();
}

void BombingReportScreen::draw(Surface& surface) {
    if (!art_ || !fonts_) {
        return;
    }
    // A line wider than the box goes on in the next row, as in the original's notice box (0xA5EBF). The lines of the
    // player's data bring their own end.
    std::string text;
    for (const std::string& line : lines_) {
        text += line;
        if (!line.ends_with('\r') && !line.ends_with('\n')) {
            text += '\n';
        }
    }
    render::ParagraphStyle style;
    style.font = kLineFont;
    style.outline_style = 0;
    render::ParagraphLayout body = render::fitted_paragraph(*fonts_, style, text, kNoticeTextWidth);
    const std::int32_t text_height = static_cast<std::int32_t>(body.lines.size()) * kCombatReportLinePitch - 1;
    const NoticeLayout geo = draw_notice_frame(surface, *art_, text_height);
    render::TextStyle ts;
    ts.font = kLineFont;
    ts.colours = notice_text_ramp(*art_, surface, kNoticeTextBaseMap);
    ts.outline_style = 0;
    render::TextStyle title = ts;
    title.font = kTitleFont;
    title.hspace = kTitleSpacing;
    title.colours = notice_title_ramp(*art_, surface, kNoticeTextBaseMap);
    if (after_film_) {
        title.colours[0] = 0;  // the film leaves a black among the colours that are searched
    }
    const std::int32_t title_w = render::text_width(*fonts_, title, title_);
    render::draw_text(surface.pixels(), *fonts_, title, {kCentre - title_w / 2, geo.at.y + kTitleTop}, title_, nullptr);
    body.style.colours.fill(ts.colours);
    body.pitch = kCombatReportLinePitch;
    render::draw_paragraph(surface.pixels(), *fonts_, body, {kCombatReportTextLeft, geo.at.y + kTextTop}, nullptr);
}

}  // namespace openmoo2::ui
