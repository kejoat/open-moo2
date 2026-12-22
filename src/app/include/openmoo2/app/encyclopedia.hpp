// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The encyclopedia (#305, docs/design/encyclopedia.md): the book is filled from the player's own data (names, texts,
// pictures) and the rule tables of the running game (numbers), and opened from the map or from a help box. Remake only.
// No command, no draw, nothing of a save; nothing of another empire.
#include <cstdint>
#include <memory>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/ui/encyclopedia_book.hpp"
#include "openmoo2/ui/tech_tree_screen.hpp"

namespace openmoo2::app {

// Errors name what of the data is missing. A page whose own text or picture cannot be read is left out or has none.
[[nodiscard]] Expected<std::shared_ptr<const ui::Book>, std::string> make_book(Session& session);

// The window, at the page of help record `record` when there is one (0 = the first page).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_encyclopedia(Session& session,
                                                                                   std::uint16_t record = 0);
// The branches of the technology tree with the viewer's own research; needs `session.assets` and `session.rules`.
[[nodiscard]] std::vector<ui::TreeBranch> tree_branches(Session& session, const ui::Book& book);
// Whether a help record has a page of its own (the button under a help box).
[[nodiscard]] bool has_book_page(std::uint16_t record) noexcept;
// Gives the help box of `record` its button to the encyclopedia, when the switch is on and the record has a page.
void add_book_button(Session& session, ui::Screen* box, std::size_t record);

}  // namespace openmoo2::app
