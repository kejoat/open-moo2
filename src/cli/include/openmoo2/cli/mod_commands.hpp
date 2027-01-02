// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// `openmoo2-tool mod check|pack|rules|switches|sounds|picture` (#158, #160; documented in docs/tools/mod.md).
#include "openmoo2/cli/tool.hpp"

namespace openmoo2::cli {

void register_mod_commands(Tool& tool);

}  // namespace openmoo2::cli
