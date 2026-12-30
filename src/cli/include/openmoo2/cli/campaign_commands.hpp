// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// `openmoo2-tool campaign check|info|pack|format|numbers` (docs/tools/campaign.md): for authors who write their
// campaign by hand.
#include "openmoo2/cli/tool.hpp"

namespace openmoo2::cli {

void register_campaign_commands(Tool& tool);
void register_campaign_numbers(Tool& tool);

}  // namespace openmoo2::cli
