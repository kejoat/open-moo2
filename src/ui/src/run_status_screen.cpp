// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/run_status_screen.hpp"

#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {

// A box that stays while work runs in steps; any input stops it.
RunStatusScreen::RunStatusScreen(std::shared_ptr<const HelpBoxArt> art, std::string title, std::string text, Step step,
                                 std::function<void()> stopped)
    : art_(std::move(art)),
      title_(std::move(title)),
      text_(std::move(text)),
      step_(std::move(step)),
      stopped_(std::move(stopped)) {}

Transition RunStatusScreen::handle(const InputEvent& e) {
    // Any key or click ends the run; mouse movement and the wheel do not.
    if (e.type == InputEvent::Type::key_down || e.type == InputEvent::Type::mouse_down) {
        OPENMOO2_LOG_DEBUG("ui", "run status: stopped by input");
        if (stopped_) {
            stopped_();
        }
        return Transition::pop();
    }
    return Transition::stay();
}

Transition RunStatusScreen::tick() {
    // The first tick passes before anything happens, so the box is on the screen while the turn is worked out. Without
    // game data nothing is drawn, so the step does not wait for a picture.
    if (!drawn_ && art_ && art_->box && art_->fonts) {
        return Transition::stay();
    }
    ++ticks_;
    return step_ ? step_() : Transition::pop();
}

// The box with title and text.
void RunStatusScreen::draw(Surface& surface) {
    if (!art_ || !art_->box || !art_->fonts) {
        return;
    }
    NativePainter painter(surface, surface.palette(), art_->fonts.get());
    const auto lines = painter.wrap(kHelpBoxText, text_, kHelpBoxTextWidth);
    render::Point at = draw_help_box(surface, painter, *art_->box, title_, lines.size());
    for (const auto& line : lines) {
        painter.line(kHelpBoxText, at, line);
        at.y += kHelpBoxPitch;
    }
    drawn_ = true;
}

}  // namespace openmoo2::ui
