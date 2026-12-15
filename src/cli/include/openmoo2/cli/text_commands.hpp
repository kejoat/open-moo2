// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// `openmoo2-tool text list|dump` and `sound list|export|track` (issue #54; documented in docs/tools/text.md and
// sound.md). Exported texts and sounds are game data.
#include "openmoo2/cli/tool.hpp"

namespace openmoo2::cli {

void register_text_commands(Tool& tool);

}  // namespace openmoo2::cli
