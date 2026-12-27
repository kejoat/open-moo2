// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// `openmoo2-tool campaign format` (#1498, docs/tools/campaign.md): for authors who write their campaign by hand.
#include "openmoo2/cli/tool.hpp"

namespace openmoo2::cli {

void register_campaign_commands(Tool& tool);

}  // namespace openmoo2::cli
