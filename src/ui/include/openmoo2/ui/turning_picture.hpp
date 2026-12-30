// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The turning picture of a technology (#2471): the one of the scene after a finished research field
// (docs/re/breakthrough-scene.md), cut to its size and in the colours a picture of the encyclopedia may use.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

struct TurningPicture {
    std::vector<PixelImage> frames{};  // all of one size, so that nothing jumps while it turns
    formats::PalettePart palette{};    // from colour kTurningColours on
};
inline constexpr std::uint16_t kTurningColours = 192;  // here the still pictures have theirs, too
inline constexpr std::size_t kStillFrame = 18;         // the original's picture while the animations are off

// Five of the pictures have glass: the values 0xF0 to 0xFF mix one of these colours with what lies below. Here that is
// always the dark field of the window.
using GlassColours = std::array<formats::BlendColour, formats::kFontBlendCount>;
inline constexpr formats::Vga6 kBelowGlass{6, 6, 8};

// The picture of technology `app`; nothing of its archive stays in memory. The error names the archive.
[[nodiscard]] Expected<std::shared_ptr<const TurningPicture>, std::string> load_turning_picture(Assets& assets,
                                                                                                int app);
// Makes the pictures out of the frames of an archive: cuts them to what is seen in any of them, moves their colours.
[[nodiscard]] Expected<std::shared_ptr<const TurningPicture>, std::string> make_turning_picture(
    const std::vector<std::shared_ptr<const render::Sprite>>& frames, const formats::PalettePart& palette,
    const GlassColours* glass = nullptr);

// The original's clock of 18.2 passes a second, from a screen clock of 60: true when a pass is due.
class OriginalClock {
public:
    bool tick() noexcept {
        time_ += 18207;
        if (time_ < 60000) {
            return false;
        }
        time_ -= 60000;
        return true;
    }

private:
    std::int32_t time_ = 0;
};

}  // namespace openmoo2::ui
