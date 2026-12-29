// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Small pictures laid over a finished one in any size: the screens over a painted scene, and the original's pointer.
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "wide_stage.hpp"

namespace openmoo2::app {

// Lays a small picture with transparency (colours multiplied by their cover) over a larger one, enlarged with sharp
// edges. `left`, `top`: where its corner stands; `scale` from 0.5 on.
void lay_sharp(render::Rgba32Image& picture, const render::Rgba32Image& layer, double left, double top, double scale);

// Lays the original's pointer in the size the player has chosen (WideStage::Pointer::percent). `left`, `top`: where the
// corner of the stage stands in `picture`; `scale`: pixels per stage pixel. The point that clicks stays where it is.
void lay_pointer(render::Rgba32Image& picture, const WideStage::Pointer& pointer, const formats::Palette& palette,
                 double left, double top, double scale);

}  // namespace openmoo2::app
