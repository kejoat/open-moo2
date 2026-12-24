// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Repairs of the original's faults of movement, boarding and display in a battle (docs/re/original-bugs.md 2.5). Each
// does something only with its option of TacticalOptions; without it the original's rule stays as it is.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/tactical.hpp"

namespace openmoo2::sim {}  // namespace openmoo2::sim
