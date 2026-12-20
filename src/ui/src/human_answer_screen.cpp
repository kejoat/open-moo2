// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/human_answer_screen.hpp"

#include <utility>

namespace openmoo2::ui {
namespace {

// The menu of the audience (audience_screen.cpp): entries every 21 pixels.
constexpr std::int32_t kEntryTop = 137, kEntryPitch = 21;
constexpr render::Rect kEntry{10, 0, 180, 19};

}  // namespace

HumanAnswerScreen::HumanAnswerScreen(sim::AudienceView view, std::shared_ptr<const AudienceArt> art,
                                     std::string message, std::function<void(bool)> answered)
    : view_(std::move(view)), art_(std::move(art)), answered_(std::move(answered)) {
    state_.frame = static_cast<std::int32_t>(kAudienceEntranceFrames);  // the scene is there at once, the room as it
    state_.room = 0;                                                    // starts to build up
    state_.cut = true;
    state_.level = AudienceLevel::counter;
    state_.message = std::move(message);
    state_.closing = art_->counter_menu.entries.empty();
}

Transition HumanAnswerScreen::close(bool yes) {
    if (!std::exchange(told_, true) && answered_) {
        answered_(yes);
    }
    return Transition::pop().fading(true, true);
}

void HumanAnswerScreen::select(render::Point at) {
    for (std::size_t i = 0; i < art_->counter_menu.entries.size(); ++i) {
        const std::int32_t top = kEntryTop + kEntryPitch * static_cast<std::int32_t>(i);
        if (render::Rect{kEntry.x, top, kEntry.w, kEntry.h}.contains(at)) {
            state_.selected = static_cast<std::int32_t>(i);
        }
    }
}

Transition HumanAnswerScreen::handle(const InputEvent& e) {
    const auto entries = static_cast<std::int32_t>(art_->counter_menu.entries.size());
    const bool key = e.type == InputEvent::Type::key_down;
    const bool click = e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left;
    if (entries == 0) {
        return key || click ? close(true) : Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_move) {
        select(e.pos);
    } else if (click) {
        for (std::int32_t i = 0; i < entries; ++i) {
            if (render::Rect{kEntry.x, kEntryTop + kEntryPitch * i, kEntry.w, kEntry.h}.contains(e.pos)) {
                return close(i == 0);
            }
        }
    } else if (key && (e.key == Key::up || e.key == Key::down)) {
        state_.selected = (state_.selected + (e.key == Key::down ? 1 : entries - 1)) % entries;
    } else if (key && e.key == Key::enter) {
        return close(state_.selected == 0);
    }
    return Transition::stay();
}

Transition HumanAnswerScreen::tick() {
    if (++ticks_ % AudienceScreen::kTicksPerFrame == 0) {
        ++state_.frame;
        ++state_.message_frames;
    }
    return Transition::stay();
}

const render::Framebuffer8* HumanAnswerScreen::side_picture() const {
    draw_audience_room(side_, *art_, state_);
    return &side_;
}

void HumanAnswerScreen::draw(Surface& surface) {
    draw_audience(surface, *art_, view_, state_);
}

}  // namespace openmoo2::ui
