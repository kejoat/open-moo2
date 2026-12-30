// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The room behind the pictures of the encyclopedia (#2632): the corner of two walls and a floor, all in squares, as in
// the original's technology review. Its picture there has one size and the turning pictures are larger, so the lines
// are our own, seen by a camera at the same place (docs/design/encyclopedia.md).
#include <cstdint>
#include <vector>

#include "openmoo2/render/geometry.hpp"

namespace openmoo2::ui {

inline constexpr render::Size kRoomSize{180, 139};  // the original's, for its still pictures
inline constexpr std::int32_t kRoomFloor = 11;      // the things on them mostly end so far above its lower edge

// How bright each dot of a room of this size is, row by row: 0 = ground, 3 = the middle of a line. The width says how
// large its squares are; a higher room shows more of the walls.
[[nodiscard]] std::vector<std::uint8_t> room_lines(render::Size size);

}  // namespace openmoo2::ui
