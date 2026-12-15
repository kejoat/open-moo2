// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The open screens, bottom to top (docs/design/ui-screens.md): input and ticks go to the top screen, drawing starts at
// the highest opaque screen and goes up, transitions are applied after the handler returns. The app owns one stack.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

class ScreenStack {
public:
    // Fixed clock of the screens (animations, blinking); the app calls tick() this often per second of real time.
    static constexpr std::int32_t kTicksPerSecond = 60;

    void push(std::unique_ptr<Screen> screen);

    [[nodiscard]] bool empty() const noexcept { return screens_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return screens_.size(); }
    [[nodiscard]] Screen* top() noexcept { return screens_.empty() ? nullptr : screens_.back().get(); }
    // True after a screen asked to quit, or when the last screen closed.
    [[nodiscard]] bool finished() const noexcept { return quit_ || screens_.empty(); }

    void handle(const InputEvent& event);
    void tick();
    // Cursor number the top screen wants at `at` (kPointerNone with no screen).
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept;
    // Draws into `surface`; with no screen open it is filled with index 0.
    void draw(Surface& surface);

private:
    void apply(Transition transition);

    std::vector<std::unique_ptr<Screen>> screens_;
    bool quit_ = false;
};

}  // namespace openmoo2::ui
