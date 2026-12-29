// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How large the system shows its own mouse pointer (#2425).
#include <cstdint>

namespace openmoo2::platform::detail {

// The side of the pointer's square: the size the player has chosen in Windows, or XCURSOR_SIZE; the usual size when
// nothing is known. `scaled`: it counts at a display scale of 100 %; on X11 the variable counts real pixels.
struct PointerSide {
    std::int32_t side = 0;
    bool scaled = true;
};
// Asked once.
[[nodiscard]] PointerSide chosen_pointer_side();

}  // namespace openmoo2::platform::detail
