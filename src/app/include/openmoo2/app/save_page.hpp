// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Remake's window SAVE (#2975, docs/design/load-page.md "Saving"): the slots of the player's own folder, more than
// ten when they are needed, and deleting one of them. Classic keeps the page of the original's menu.
#include <functional>
#include <memory>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/ui/save_screen.hpp"

namespace openmoo2::app {

// Over the GAME menu. `written` is called when the game was saved, as the window closes. `session` must outlive the
// screen. Errors name the missing data.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_save_page(Session& session,
                                                                                std::function<void()> written);

// What the window shows and does. `art`: for its questions; null = a test, they draw nothing then.
[[nodiscard]] std::unique_ptr<ui::SaveHost> make_save_host(Session& session, std::function<void()> written,
                                                           std::shared_ptr<const ui::LoadArt> art = nullptr);

}  // namespace openmoo2::app
