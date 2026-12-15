// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// `openmoo2-tool import detect|run|verify` (issue #30): find the player's own game, recognise the edition, copy the
// data files into the OpenMOO2 data folder and verify them. Documented in docs/tools/import.md.
#include "openmoo2/cli/tool.hpp"

namespace openmoo2::cli {

void register_import_commands(Tool& tool);

}  // namespace openmoo2::cli
