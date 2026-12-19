// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The facts of a planet on a right click in the star system popup (docs/re/star-system-popup.md "Facts of a planet").
#include <cstddef>
#include <cstdint>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// The box for the planet in this orbit of the star; stays when there is nothing to show.
[[nodiscard]] ui::Transition planet_facts_box(Session& session, std::size_t star, std::uint8_t orbit);

}  // namespace openmoo2::app
