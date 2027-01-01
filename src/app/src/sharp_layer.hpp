// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Small pictures laid over a finished one in any size: the screens over a painted scene.
#include "openmoo2/render/framebuffer.hpp"

namespace openmoo2::app {

// Lays a small picture with transparency (colours multiplied by their cover) over a larger one, enlarged with sharp
// edges. `left`, `top`: where its corner stands; `scale` from 0.5 on.
void lay_sharp(render::Rgba32Image& picture, const render::Rgba32Image& layer, double left, double top, double scale);

}  // namespace openmoo2::app
