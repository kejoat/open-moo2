// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/picks_again_screen.hpp"

#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/key_sounds.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kTexts = "KENTEXT.LBX";
constexpr std::size_t kIntroduction = 77;  // and the message after it
// CustomRaceArt::refusals
constexpr std::size_t kRefusedFood = 0, kRefusedPenalties = 1, kRefusedAccept = 2;
constexpr std::size_t kFoodGroup = 1, kRockEater = 9;

// How a pick of the sheet looks here.
RaceOptionLook look_of(const sim::PicksAgain& state, const sim::RaceRules& rules, const CustomOption& o) {
    switch (o.kind) {
        case CustomOptionKind::stat: {
            const sim::PickLook look = state.stat_look(rules, o.group, o.index);
            const bool closed = o.group == kFoodGroup && state.race().ability[kRockEater];
            return {.text = look, .box = closed ? sim::PickLook::disabled : look};
        }
        case CustomOptionKind::government:  // never open, so every box is empty
            return {.text = state.government_look(rules, o.index), .box = sim::PickLook::disabled};
        case CustomOptionKind::ability: {
            const sim::PickLook look = state.ability_look(rules, o.index);
            return {.text = look, .box = look};
        }
    }
    return {};
}

}  // namespace

// The sheet's pictures, the message box and the introduction.
Expected<std::shared_ptr<const PicksAgainArt>, std::string> load_picks_again_art(Assets& assets,
                                                                                 const sim::RaceRules& rules) {
    auto sheet = load_custom_race_art(assets, rules, 0, false);
    if (!sheet) {
        return Unexpected<std::string>{sheet.error()};
    }
    auto notice = load_notice_box_art(assets);
    if (!notice) {
        return Unexpected<std::string>{notice.error()};
    }
    auto art = std::make_shared<PicksAgainArt>();
    art->sheet = std::move(*sheet);
    art->notice = std::move(*notice);
    for (std::size_t i = 0; i < 2; ++i) {
        auto text = assets.language_message(kTexts, kIntroduction + i);
        if (!text) {
            return Unexpected<std::string>{text.error()};
        }
        art->introduction += *text;
    }
    return std::shared_ptr<const PicksAgainArt>{std::move(art)};
}

// Choosing the race picks again, starting from those owned.
PicksAgainScreen::PicksAgainScreen(std::shared_ptr<const PicksAgainArt> art, const sim::CustomRace& owned,
                                   Accept accept, bool fix_owned_price)
    : art_(std::move(art)),
      accept_(std::move(accept)),
      state_(art_->sheet->rules, owned, fix_owned_price),
      // The original leaves the box where the map's boxes are.
      introduction_(std::make_unique<NoticeBoxScreen>(art_->notice, art_->sheet->fonts, art_->introduction,
                                                      kNoticeTextBaseMap, kNoticeMapShift)),
      sides_(pipe_frame_sides(art_->sheet->background, PipeDevice::buttons)) {}

// Whether a point is on the accept button.
bool PicksAgainScreen::on_accept(render::Point at) const {
    const render::Size size = art_->sheet->buttons[1]->size;
    return render::Rect{kCustomAcceptAt.x, kCustomAcceptAt.y, size.w, size.h}.contains(at);
}

// Shows a refusal with its warning box.
void PicksAgainScreen::warn(std::size_t message) {
    warning_ = art_->sheet->refusals[message];
    warning_frame_ = 0;
    warning_step_ = 1;
}

MarkFields PicksAgainScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::green;
    if (introduction_ || !warning_.empty()) {
        return out;
    }
    for (const CustomOption& o : custom_options()) {
        if (o.kind != CustomOptionKind::government) {  // it stays as it is
            out.places.push_back(custom_option_field(o));
            out.lit_rows.push_back(custom_option_line(o));
        }
    }
    const render::Size size = art_->sheet->buttons[1]->size;
    out.places.push_back({kCustomAcceptAt.x, kCustomAcceptAt.y, size.w, size.h});
    return out;
}

// The introduction and a refusal are one field with the key Escape; the sheet has no key.
ClickSound PicksAgainScreen::key_sound(const InputEvent& event) const {
    const bool box = introduction_ || !warning_.empty();
    return box && field_key(event) == kEscapeKey ? ClickSound::field : ClickSound::none;
}

// The introduction or a warning first; then picks and the accept button.
Transition PicksAgainScreen::handle(const InputEvent& event) {
    if (introduction_) {
        if (introduction_->handle(event).kind == Transition::Kind::pop) {
            OPENMOO2_LOG_DEBUG("ui", "picks again: introduction closed");
            introduction_.reset();
        }
        return Transition::stay();
    }
    if (!warning_.empty()) {
        if (event.type == InputEvent::Type::mouse_down || event.type == InputEvent::Type::key_down) {
            warning_.clear();
        }
        return Transition::stay();
    }
    if (event.button != MouseButton::left) {
        return Transition::stay();
    }
    const sim::RaceRules& rules = art_->sheet->rules;
    if (event.type == InputEvent::Type::mouse_up) {
        if (std::exchange(pressed_, false) && on_accept(event.pos)) {
            if (state_.acceptable(rules)) {
                OPENMOO2_LOG_DEBUG("ui", "picks again: accepted");
                return accept_ ? accept_(state_.race().to_picks()) : Transition::pop();
            }
            shown_ = state_;
            if (state_.begin_again_if_stuck(rules)) {
                OPENMOO2_LOG_DEBUG("ui", "picks again: no way back by clicks, the owned race again");
            }
            warn(kRefusedAccept);
            OPENMOO2_LOG_DEBUG("ui", "picks again: refused, not acceptable");
        }
        return Transition::stay();
    }
    if (event.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    pressed_ = on_accept(event.pos);
    const CustomOption* option = custom_option_at(event.pos);
    if (option == nullptr) {
        return Transition::stay();
    }
    shown_ = state_;
    auto result = sim::CustomRace::Click::done;
    if (option->kind == CustomOptionKind::stat) {
        result = state_.click_stat(rules, option->group, option->index);
    } else if (option->kind == CustomOptionKind::ability) {
        result = state_.click_ability(rules, option->index);
    }
    OPENMOO2_LOG_DEBUG("ui", "picks again: option {}/{} clicked, result {}", option->group, option->index,
                       static_cast<int>(result));
    if (result == sim::CustomRace::Click::refused_rock_eater) {
        warn(kRefusedFood);
    } else if (result == sim::CustomRace::Click::refused_penalties) {
        warn(kRefusedPenalties);
    }
    return Transition::stay();
}

// Runs the warning box's lights.
Transition PicksAgainScreen::tick() {
    if (passes_.tick() && !warning_.empty()) {
        // The lights step 0..6 and back, one step per pass.
        if (warning_frame_ == 0) {
            warning_step_ = 1;
        } else if (warning_frame_ == static_cast<std::int32_t>(kWarningBoxFrames) - 1) {
            warning_step_ = -1;
        }
        warning_frame_ += warning_step_;
    }
    return Transition::stay();
}

// The introduction or the open refusal, for "Larger boxes".
std::function<void(Surface&)> PicksAgainScreen::inner_box() const {
    if (!warning_.empty()) {
        return [this](Surface& to) {
            draw_warning_box(to, *art_->sheet->warning_box, *art_->sheet->fonts, warning_,
                             static_cast<std::size_t>(warning_frame_));
        };
    }
    if (introduction_) {
        return [this](Surface& to) { introduction_->draw(to); };
    }
    return {};
}

// The race sheet with introduction and warning on top.
void PicksAgainScreen::draw(Surface& surface) {
    const CustomRaceArt& sheet = *art_->sheet;
    const sim::PicksAgain& shown = warning_.empty() ? state_ : shown_;
    draw_race_sheet(
        surface, sheet, [&](const CustomOption& o) { return look_of(shown, sheet.rules, o); },
        shown.picks_left(sheet.rules), shown.score_percent(sheet.rules), &sides_);
    if (introduction_) {
        introduction_->draw(surface);
    }
    if (!warning_.empty()) {
        draw_warning_box(surface, *sheet.warning_box, *sheet.fonts, warning_, static_cast<std::size_t>(warning_frame_));
    }
}

}  // namespace openmoo2::ui
