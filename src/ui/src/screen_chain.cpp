// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/screen_chain.hpp"

namespace openmoo2::ui {

ScreenChain::ScreenChain(std::vector<Stage> stages, Finish finish)
    : stages_(std::move(stages)), finish_(std::move(finish)) {
    while (!current_ && next_ < stages_.size()) {
        current_ = stages_[next_++]();
        if (current_) {
            ++started_;
        }
    }
}

Transition ScreenChain::advance() {
    current_.reset();
    while (!current_ && next_ < stages_.size()) {
        current_ = stages_[next_++]();
        if (current_) {
            ++started_;
        }
    }
    if (current_) {
        current_->set_canvas_width(canvas_width());
        return Transition::stay();
    }

    return finish_ ? finish_() : Transition::pop();
}

Transition ScreenChain::after(Transition t) {
    return t.kind == Transition::Kind::pop ? advance() : std::move(t);
}

bool ScreenChain::opaque() const noexcept {
    return current_ ? current_->opaque() : true;
}

Transition ScreenChain::handle(const InputEvent& event) {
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
        current_->set_canvas_width(canvas_width());
    }
}

void ScreenChain::draw(Surface& surface) {
    if (current_) {
        current_->draw(surface);
    }
}

}  // namespace openmoo2::ui
