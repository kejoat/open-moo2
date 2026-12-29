// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A plain arrow of our own for the mouse in any size (#2425): SDL gives the system's arrow in one size only.
#include <cstdint>

#include "openmoo2/render/framebuffer.hpp"

namespace openmoo2::ui {

// White with a black edge, on transparent ground; its tip is the corner {0, 0}. `side`: the side of the square a system
// counts as the size of its pointer (32 on Windows at 100 %); the arrow itself fills the upper left part of it.
[[nodiscard]] render::Rgba32Image plain_arrow(std::int32_t side);

}  // namespace openmoo2::ui
