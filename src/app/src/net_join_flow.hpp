// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Joining a network game out of the menu (#2877, docs/design/network-step-5.md section 1; Remake only): the page with
// the address and the places joined last, one try, and why it did not work. Nobody is called before somebody has
// pressed a button there.
#include <memory>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// `address`: what the field holds first; empty = that of the place used last. Needs Session::join_net_game.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_join_page(Session& session,
                                                                                const std::string& address = {});
// The same over the main menu that `menu` leads to.
[[nodiscard]] ui::Transition with_join_page(Session& session, ui::Transition menu, const std::string& address);

}  // namespace openmoo2::app
