// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "pointer_size.hpp"

#include "openmoo2/platform/window.hpp"
#include "openmoo2/ui/plain_arrow.hpp"

namespace openmoo2::app {

void PointerSize::follow(platform::Window& window, int percent, bool classic) {
    if (const auto side = news(classic ? 0 : window.system_pointer_side(), percent, classic)) {
        window.set_pointer_picture(*side == 0 ? render::Rgba32Image{} : ui::plain_arrow(*side), {0, 0});
    }
}

}  // namespace openmoo2::app
