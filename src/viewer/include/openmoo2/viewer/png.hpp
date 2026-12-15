// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// PNG for the viewer's comparison mode: the codec lives in formats (formats/png.hpp, shared with the game since #61);
// these names keep the viewer's code and tests unchanged.
#include "openmoo2/formats/png.hpp"

namespace openmoo2::viewer {

using formats::decode_png;
using formats::encode_png_rgb;
using formats::inflate_zlib;
using formats::kMaxPngSide;
using formats::RgbImage;

}  // namespace openmoo2::viewer
