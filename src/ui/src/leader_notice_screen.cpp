// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/leader_notice_screen.hpp"

#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {

// A notice about one leader in the hire box's card.
LeaderNoticeScreen::LeaderNoticeScreen(std::shared_ptr<const LeaderOfferArt> art, sim::LeaderRow row, std::string title,
                                       std::string text, std::function<void()> closed)
    : art_(std::move(art)),
      row_(std::move(row)),
      title_(std::move(title)),
      text_(std::move(text)),
      closed_(std::move(closed)) {}

std::vector<render::Rect> LeaderNoticeScreen::skill_rects() const {
    return art_ ? leader_card_skill_rects(*art_, row_) : std::vector<render::Rect>{};
}

MarkFields LeaderNoticeScreen::mark_fields() const {
    MarkFields out;
    for (const render::Rect& line : skill_help_.open ? skill_rects() : std::vector<render::Rect>{}) {
        out.add_button(line);
    }
    out.anywhere = !out.places.empty();
    return out;
}

// A left click or a key closes it and calls the handler.
Transition LeaderNoticeScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right && skill_help_.open && art_) {
        return explain_skill(skill_help_, skill_rects(), event.pos, art_->rules, art_->texts, row_, kind_);
    }
    const bool click = event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left;
    if (!click && event.type != InputEvent::Type::key_down) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "leader notice: closed");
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
