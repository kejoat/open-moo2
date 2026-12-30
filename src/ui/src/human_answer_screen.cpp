// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A human player's answer to another human's audience: the menu of the audience with a list of items.
#include "openmoo2/ui/human_answer_screen.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

// The menu of the audience (AudienceScreen::entry_field): entries every 21 pixels, 22 rows high, x 10 .. 255.
constexpr std::int32_t kEntryTop = 138, kEntryPitch = 21;
constexpr render::Rect kEntry{10, 0, 246, 22};
constexpr std::int32_t kMarkTop = 135, kMarkHeight = 19, kMarkWidth = 180;  // the light round the letters
constexpr std::size_t kPickPage = 11;                                       // as in the audience's lists
constexpr std::int32_t kOverMap = 16;  // so much higher stand the answers over the map of a system

}  // namespace

// The scene without its entrance, with the answer menu or the item list.
HumanAnswerScreen::HumanAnswerScreen(sim::AudienceView view, std::shared_ptr<const AudienceArt> art,
                                     std::string message, render::Point pointer, HumanAnswer answered, bool picker)
    : view_(std::move(view)), art_(std::move(art)), answered_(std::move(answered)), pointer_(pointer), picker_(picker) {
    state_.frame = static_cast<std::int32_t>(kAudienceEntranceFrames);  // the scene is there at once, the room as it
    state_.room = 0;                                                    // starts to build up
    state_.cut = true;
    state_.restarted = true;
    state_.level = picker_ ? AudienceLevel::pick : AudienceLevel::counter;
    state_.message = std::move(message);
    state_.closing = art_->counter_menu.entries.empty();
    if (picker_) {
        fill_page();
    }
    select(pointer_);
}

void HumanAnswerScreen::show_system(AudienceSystem system) {
    OPENMOO2_LOG_DEBUG("ui", "human answer: the map shows the system, {} planets", system.planets.size());
    state_.system = std::move(system);
    state_.selected = 0;  // the rows have moved
    select(pointer_);
}

// Rows by which the answers stand higher than usual.
std::int32_t HumanAnswerScreen::moved_up() const noexcept {
    return state_.system ? kOverMap : 0;
}

// One page of the list: "previous page" after the first page, the items, "next page", then cancel.
void HumanAnswerScreen::fill_page() {
    OPENMOO2_LOG_DEBUG("ui", "answer list: page {}", page_);
    const auto& all = art_->counter_menu.entries;  // the items, then the cancel
    const std::size_t items = all.empty() ? 0 : all.size() - 1;
    AudienceMenuText& menu = state_.pick;
    menu.heading = art_->counter_menu.heading;
    menu.entries.clear();
    page_values_.clear();
    const std::size_t first = page_ * kPickPage;
    if (page_ > 0) {
        menu.entries.push_back(art_->previous_page);
        page_values_.push_back(-2);
    }
    for (std::size_t k = first; k < std::min(first + kPickPage, items); ++k) {
        menu.entries.push_back(all[k]);  // (the texts start with two blanks)
        page_values_.push_back(static_cast<std::int32_t>(k));
    }
    if (first + kPickPage < items) {
        menu.entries.push_back(art_->next_page);
        page_values_.push_back(-3);
    }
    menu.entries.push_back(all.empty() ? art_->cancel : all.back());
    page_values_.push_back(-1);
    state_.selected = 0;
    select(pointer_);
}

// Entries of the menu shown.
std::int32_t HumanAnswerScreen::entries() const {
    return static_cast<std::int32_t>(picker_ ? state_.pick.entries.size() : art_->counter_menu.entries.size());
}

// Reports the answer once and leaves the screen.
Transition HumanAnswerScreen::close(int entry) {
    if (!std::exchange(told_, true) && answered_) {
        answered_(entry, pointer_);
        OPENMOO2_LOG_DEBUG("ui", "human answer: entry {}", entry);
    }
    return Transition::pop().fading(true, false);  // as in the original: the first scene stands there at once
}

// The entry under a point; of the row two of them share the upper one has it, as the first field of the original's
// table.
std::optional<std::int32_t> HumanAnswerScreen::entry_at(render::Point at) const {
    for (std::int32_t i = 0; i < entries(); ++i) {
        if (render::Rect{kEntry.x, kEntryTop - moved_up() + kEntryPitch * i, kEntry.w, kEntry.h}.contains(at)) {
            return i;
        }
    }
    return std::nullopt;
}

// The entry under a point is marked.
void HumanAnswerScreen::select(render::Point at) {
    state_.selected = entry_at(at).value_or(state_.selected);
}

MarkFields HumanAnswerScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::green;
    constexpr std::int64_t kFirstName = 10;  // the page lines and the cancel have the numbers below it
    const std::int32_t width =
        audience_mark_width(*art_, picker_ ? state_.pick.entries : art_->counter_menu.entries, kMarkWidth);
    for (std::int32_t i = 0; i < entries(); ++i) {
        const render::Rect line{kEntry.x, kMarkTop - moved_up() + kEntryPitch * i, width, kMarkHeight};
        const std::int64_t value = picker_ ? page_values_[static_cast<std::size_t>(i)] : i;
        out.add(line, value + kFirstName);
        out.lit_rows.push_back(line);
        if (value == -2) {
            out.page_up = line;
        } else if (value == -3) {
            out.page_down = line;
        }
    }
    if (!out.places.empty()) {
        out.first = picker_ ? out.places.size() - 1 : std::min<std::size_t>(1, out.places.size() - 1);
    }
    return out;
}

// Arrows, Enter and clicks choose; the picker pages its list.
Transition HumanAnswerScreen::handle(const InputEvent& e) {
    const std::int32_t count = entries();
    if (e.type == InputEvent::Type::mouse_move || e.type == InputEvent::Type::mouse_down) {
        pointer_ = e.pos;
    }
    const bool key = e.type == InputEvent::Type::key_down;
    const bool click = e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left;
    if (count == 0) {
        return key || click ? close(0) : Transition::stay();
    }
    const auto chosen = [this](std::int32_t i) -> Transition {
        if (!picker_) {
            return close(i);
        }
        const std::int32_t value = page_values_[static_cast<std::size_t>(i)];
        if (value == -2 || value == -3) {
            page_ = value == -3 ? page_ + 1 : page_ - 1;
            fill_page();
            return Transition::stay();
        }
        return close(value);
    };
    if (e.type == InputEvent::Type::mouse_move) {
        select(e.pos);
    } else if (click) {
        if (const auto entry = entry_at(e.pos)) {
            return chosen(*entry);
        }
    } else if (key && (e.key == Key::up || e.key == Key::down)) {
        state_.selected = (state_.selected + (e.key == Key::down ? 1 : count - 1)) % count;
    } else if (key && e.key == Key::enter) {
        return chosen(state_.selected);
    }
    return Transition::stay();
}

// Animates the scene.
Transition HumanAnswerScreen::tick() {
    if (AudienceScreen::next_frame(ticks_)) {
        ++state_.frame;
        ++state_.message_frames;
    }
    return Transition::stay();
}

// Draws the scene and menu.
void HumanAnswerScreen::draw(Surface& surface) {
    draw_audience(surface, *art_, view_, state_, own_.shown() ? std::optional{own_.hole()} : std::nullopt);
}

}  // namespace openmoo2::ui
