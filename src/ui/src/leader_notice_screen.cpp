// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/leader_notice_screen.hpp"

#include <utility>

namespace openmoo2::ui {

LeaderNoticeScreen::LeaderNoticeScreen(std::shared_ptr<const LeaderOfferArt> art, sim::LeaderRow row, std::string title,
                                       std::string text, std::function<void()> closed)
    : art_(std::move(art)),
      row_(std::move(row)),
      title_(std::move(title)),
      text_(std::move(text)),
      closed_(std::move(closed)) {}

Transition LeaderNoticeScreen::handle(const InputEvent& event) {
    const bool click = event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left;
    if (!click && event.type != InputEvent::Type::key_down) {
        return Transition::stay();
    }
    if (closed_) {
        closed_();
    }
    return Transition::pop();
}

void LeaderNoticeScreen::draw(Surface& surface) {
    if (art_) {
        draw_leader_card(surface, *art_, row_, title_, text_);
    }
}

}  // namespace openmoo2::ui
