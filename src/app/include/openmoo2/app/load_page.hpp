// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Remake's page LOAD (#1800, docs/design/load-page.md): the saves of the player's own folder, his backups, those of
// the original game or of any folder of the computer. It only reads, but for what the player deletes in his own folder.
#include <memory>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/ui/load_screen.hpp"

namespace openmoo2::app {

// `several`: from the set-up for several people. `over_menu`: over the main menu, whose picture fades into the game;
// else over the menu of a running game. `options` and `session` must outlive the screen. Errors name the missing data.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_load_page(const Options& options,
                                                                                Session& session, bool several,
                                                                                bool over_menu);

// What the page shows and does. A run by a machine waits for every folder. `art`: for its questions; null = a test,
// they draw nothing then.
[[nodiscard]] std::unique_ptr<ui::LoadHost> make_load_host(const Options& options, Session& session, bool several,
                                                           bool over_menu,
                                                           std::shared_ptr<const ui::LoadArt> art = nullptr);

}  // namespace openmoo2::app
