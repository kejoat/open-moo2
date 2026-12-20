// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Pictures of the tactical screen that are composed once (docs/re/tactical-combat-screen.md): the frames of these
// archives are changes to the frame before, and the defender's ships use other colours.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/assets.hpp"

namespace openmoo2::ui {

inline constexpr std::int32_t kTacticalDefenderShift = 0x40;  // colours 32..63 -> 96..127

struct TacticalSpriteChange {
    bool flip_x = false;
    bool flip_y = false;
    std::int32_t shift = 0;  // added to the colours from .. from + count - 1
    std::int32_t from = 32;
    std::int32_t count = 32;
    // As the original copies a picture into a bitmap: over the frames before it, even if each frame is a whole picture.
    bool over_earlier = false;
};

// Frame `frame` of a picture as the game shows it, as a raw sprite (value 0 is transparent).
[[nodiscard]] Expected<std::shared_ptr<const render::Sprite>, std::string> tactical_sprite(
    Assets& assets, std::string_view archive, std::size_t entry, std::size_t frame, TacticalSpriteChange change);

}  // namespace openmoo2::ui
