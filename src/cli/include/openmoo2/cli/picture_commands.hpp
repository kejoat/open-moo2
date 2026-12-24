// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// `openmoo2-tool picture windows` (#904, docs/tools/picture.md): the file that lies beside a picture of the player's
// own and tells the game where its windows are.
#include "openmoo2/cli/tool.hpp"

namespace openmoo2::cli {

void register_picture_commands(Tool& tool);

}  // namespace openmoo2::cli
