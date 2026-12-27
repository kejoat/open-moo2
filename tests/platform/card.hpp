// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The tests tagged [card] need a graphics card and a desktop, so every silent run (ctest, build.ps1, CI) skips them
// (#1549). Before a release they run on a PC with a card, SDL_VIDEO_DRIVER unset and OPENMOO2_CARD_TESTS=1: then what
// would be skipped is a failure (docs/release.md).
#include "openmoo2/content/paths.hpp"

namespace openmoo2::test {

// Whether this run has to reach the card.
[[nodiscard]] inline bool card_required() {
    return !content::environment_variable("OPENMOO2_CARD_TESTS").empty();
}

}  // namespace openmoo2::test
