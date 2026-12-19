// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the original's function keys on the galaxy map do in Classic (docs/re/galaxy-map.md "Keys").
#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

namespace openmoo2::app {

[[nodiscard]] ui::GalaxyMapScreen::OriginalKeys original_map_keys(Session& session);

}  // namespace openmoo2::app
