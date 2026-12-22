// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The text looks of the lists in the metal look, as in the message log (#293).
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui::metal_list {

inline constexpr TextLook kLabel{.font = 2,
                                 .shade = {15, 5, 0},
                                 .body = {63, 34, 0},
                                 .outline = 4,
                                 .shade_outline = formats::Vga6{15, 5, 0},
                                 .hspace = 1};
inline constexpr TextLook kDim{.font = 2,
                               .shade = {8, 8, 9},
                               .body = {34, 34, 36},
                               .outline = 4,
                               .shade_outline = formats::Vga6{8, 8, 9},
                               .hspace = 1};
inline constexpr TextLook kHint{.font = 2, .shade = {0, 14, 0}, .body = {18, 36, 14}};
inline constexpr TextLook kLit = kHint;

}  // namespace openmoo2::ui::metal_list
