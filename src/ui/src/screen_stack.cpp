// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/screen_stack.hpp"

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {

void ScreenStack::push(std::unique_ptr<Screen> screen) {
    if (!screen) {
        return;
    }
    OPENMOO2_LOG_INFO("ui", "screen '{}' opened ({} open)", screen->name(), screens_.size() + 1);
    screens_.push_back(std::move(screen));
}

void ScreenStack::handle(const InputEvent& event) {
    if (finished()) {
        return;
    }
    apply(screens_.back()->handle(event));
}

void ScreenStack::tick() {
    if (!finished()) {
        apply(screens_.back()->tick());
    }
}

void ScreenStack::draw(Surface& surface) {
    if (screens_.empty()) {
        surface.fill(0);
        return;
    }
    std::size_t first = screens_.size() - 1;
    while (first > 0 && !screens_[first]->opaque()) {
        --first;
    }
    for (std::size_t i = first; i < screens_.size(); ++i) {
        screens_[i]->draw(surface);
    }
}

int ScreenStack::pointer_cursor(render::Point at) const noexcept {
    return screens_.empty() ? kPointerNone : screens_.back()->pointer_cursor(at);
}

void ScreenStack::apply(Transition t) {
    switch (t.kind) {
        case Transition::Kind::stay:
            return;
        case Transition::Kind::push:
            push(std::move(t.next));
            return;
        case Transition::Kind::pop:
        case Transition::Kind::replace:
            OPENMOO2_LOG_INFO("ui", "screen '{}' closed", screens_.back()->name());
            screens_.pop_back();
            if (t.kind == Transition::Kind::replace) {
                push(std::move(t.next));
            }
            return;
        case Transition::Kind::quit:
            OPENMOO2_LOG_INFO("ui", "screen '{}' asked to quit", screens_.back()->name());
            quit_ = true;
            return;
    }
}

}  // namespace openmoo2::ui
