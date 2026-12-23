// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a widescreen window shows around the screen picture instead of black bars (docs/design/widescreen.md): the
// player's own star field, darkened, with a soft shadow towards the screen. It has colours of its own, so it does not
// change with the palette of the screen in front of it.
#include <array>
#include <memory>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/assets.hpp"

namespace openmoo2::ui {

// The star field around a screen that does not fill the window.
class Backdrop {
public:
    // Loads the star field once; on a problem (logged) the backdrop stays black.
    void load(Assets& assets);
    [[nodiscard]] bool loaded() const noexcept { return loaded_; }
    // The picture for a window of `stage` pixels with the screen at `hole`; kept until one of them changes.
    [[nodiscard]] const render::Rgba32Image& picture(render::Size stage, render::Rect hole);

private:
    bool loaded_ = false;
    std::array<std::shared_ptr<const render::Sprite>, 3> layers_{};
    formats::Palette palette_{};
    render::Rect hole_{};
    render::Rgba32Image picture_{};
};

// Brightness in percent of a backdrop pixel `distance` pixels away from the screen (1 = beside it).
[[nodiscard]] std::int32_t backdrop_brightness(std::int32_t distance) noexcept;

}  // namespace openmoo2::ui
