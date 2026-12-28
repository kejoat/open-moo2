// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// When a click of the left button is heard (#1827). In the original a field counts and sounds when the button is let
// go, for whatever lies under the pointer then (docs/re/game-audio.md); the Remake answers the press at once.
#include <cstdint>
#include <optional>

#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {

class ClickSounds {
public:
    // The sound of a mouse event, told before the screens get it.
    [[nodiscard]] ui::ClickSound heard(const ui::InputEvent& event, ui::ScreenStack& stack, bool classic) {
        if (event.button != ui::MouseButton::left) {
            return ui::ClickSound::none;
        }
        const bool counts = !stack.empty() && !stack.fading() && stack.top()->name() != "video";
        if (event.type == ui::InputEvent::Type::mouse_down) {
            pressed_.reset();
            if (!counts) {
                return ui::ClickSound::none;
            }
            const ui::ClickSound sound = stack.click_sound(event.pos);
            pressed_ = Press{.window = stack.window_number(), .sound = sound};
            return classic ? ui::ClickSound::none : sound;
        }
        if (event.type != ui::InputEvent::Type::mouse_up || !classic || !pressed_) {
            return ui::ClickSound::none;
        }
        const Press press = *pressed_;
        pressed_.reset();
        if (stack.empty() || stack.window_number() != press.window) {
            return press.sound;  // the press has closed the window already: what lies below was not clicked
        }
        return counts && !stack.box_pulled() ? stack.click_sound(event.pos) : ui::ClickSound::none;
    }
    // The window has lost the focus: the release does nothing any more, so it is silent, too.
    void forget_press() noexcept { pressed_.reset(); }

private:
    struct Press {
        std::uint64_t window = 0;
        ui::ClickSound sound = ui::ClickSound::none;
    };
    std::optional<Press> pressed_{};
};

}  // namespace openmoo2::app
