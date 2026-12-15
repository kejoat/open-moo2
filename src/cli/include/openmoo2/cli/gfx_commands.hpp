// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// `openmoo2-tool image info|export`, `palette export` and `font info|render` (issue #49; documented in
// docs/tools/image.md, palette.md and font.md). The exported PNGs are game data.
#include "openmoo2/cli/tool.hpp"

namespace openmoo2::cli {

void register_gfx_commands(Tool& tool);

}  // namespace openmoo2::cli
