// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/screen_chain.hpp"

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {

// Shows screens one after the other; stages that give none are skipped.
ScreenChain::ScreenChain(std::vector<Stage> stages, Finish finish)
    : stages_(std::move(stages)), finish_(std::move(finish)) {
    while (!current_ && next_ < stages_.size()) {
        current_ = stages_[next_++]();
        if (current_) {
            ++started_;
        }
    }
}

// On to the next stage, or to the end.
Transition ScreenChain::advance() {
    current_.reset();
    while (!current_ && next_ < stages_.size()) {
        current_ = stages_[next_++]();
        if (current_) {
            ++started_;
        }
    }
    if (current_) {
        OPENMOO2_LOG_DEBUG("ui", "screen chain: stage {} of {}", next_, stages_.size());
        share_canvas(*current_);
        current_->set_remake_input(remake_input());
        return Transition::stay();
    }

    OPENMOO2_LOG_DEBUG("ui", "screen chain: finished");
    return finish_ ? finish_() : Transition::pop();
}

// A pop of the current screen advances the chain.
Transition ScreenChain::after(Transition t) {
    return t.kind == Transition::Kind::pop ? advance() : std::move(t);
}

bool ScreenChain::opaque() const noexcept {
    return current_ ? current_->opaque() : true;
}

// The left button is not held any more, and nothing was clicked.
void ScreenChain::press_lost() {
    if (current_) {
        current_->press_lost();
    }
}

Transition ScreenChain::handle(const InputEvent& event) {
    if (leave_ && event.type == InputEvent::Type::key_down && event.key == Key::escape) {
        OPENMOO2_LOG_DEBUG("ui", "screen chain: left at stage {} of {}", next_, stages_.size());
        return leave_();
    }
    return current_ ? after(current_->handle(event)) : advance();  // an empty chain is done at the first input
}

Transition ScreenChain::tick() {
    return current_ ? after(current_->tick()) : advance();
}

bool ScreenChain::scales_with_animation_speed() const noexcept {
    return current_ ? current_->scales_with_animation_speed() : true;
}

int ScreenChain::pointer_cursor(render::Point at) const noexcept {
    return current_ ? current_->pointer_cursor(at) : kPointerNormal;
}

void ScreenChain::canvas_changed() {
    if (current_) {
        share_canvas(*current_);
    }
}

void ScreenChain::draw(Surface& surface) {
    if (current_) {
        current_->draw(surface);
    }
}

}  // namespace openmoo2::ui
