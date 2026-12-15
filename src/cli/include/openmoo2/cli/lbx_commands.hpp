// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// `openmoo2-tool lbx list|info|extract` (issue #29; documented in docs/tools/lbx.md).
#include "openmoo2/cli/tool.hpp"

namespace openmoo2::cli {

void register_lbx_commands(Tool& tool);

}  // namespace openmoo2::cli
