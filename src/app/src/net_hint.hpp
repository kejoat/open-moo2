// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a person reads once before the first game over a network is opened or joined (S53, #2595): that it is encrypted,
// who sees what, and that the system may ask. Afterwards it stands in the help. Remake only.
#include <functional>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// UTF-8, the whole hint.
[[nodiscard]] std::string network_hint_text(Language language);

// `then` opens the pages behind START, LOAD or JOIN: at once when the hint was read before, else from its button, in
// the place of its box. When this computer cannot take part at all, a sentence says so instead of both.
[[nodiscard]] ui::Transition after_network_hint(Session& session, std::function<ui::Transition()> then);

}  // namespace openmoo2::app
