// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// `openmoo2-tool save info|dump|sidecar|convert` (issues #50, #124, #157; documented in docs/tools/save.md).
#include "openmoo2/cli/tool.hpp"

namespace openmoo2::cli {

void register_save_commands(Tool& tool);

}  // namespace openmoo2::cli
