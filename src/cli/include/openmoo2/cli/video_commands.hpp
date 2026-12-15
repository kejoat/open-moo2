// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// `openmoo2-tool video info|frame|export` (issue #57; documented in docs/tools/video.md). The exports are game data.
#include "openmoo2/cli/tool.hpp"

namespace openmoo2::cli {

void register_video_commands(Tool& tool);

}  // namespace openmoo2::cli
