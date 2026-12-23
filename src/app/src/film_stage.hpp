// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Films that fill the window in the Remake (#520, docs/design/videos.md section 5b): makes the window's picture of the
// film's frame, once for every frame and window size.
#include <cstdint>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

class FilmStage {
public:
    struct Shown {
        const render::Rgba32Image* picture = nullptr;  // null = the window is black
        render::Rect place{};                          // where the picture goes, in window pixels
        bool fresh = false;                            // another picture than that of the last call
    };
    // The picture lives until the next call.
    [[nodiscard]] Shown compose(const ui::FilmFrame& film, render::Size window);
    // Another screen is shown: the next film starts anew.
    void forget() noexcept { factor_ = 0; }

private:
    std::uint64_t number_ = 0;
    render::Size size_{};
    std::int32_t factor_ = 0;  // 0 = nothing made yet
    render::Rgba32Image frame_;
    render::Rgba32Image enlarged_;
};

}  // namespace openmoo2::app
