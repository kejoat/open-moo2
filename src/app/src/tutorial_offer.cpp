// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The question of the first start (tutorial_offer.hpp).
#include "openmoo2/app/tutorial_offer.hpp"

#include <optional>
#include <string_view>

#include "openmoo2/core/key_texts.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/new_game_screens.hpp"

namespace openmoo2::app {

bool tutorial_may_offer(const Options& o, bool classic) {
    if (o.tutorial_offer) {
        return !classic;  // a test asks for it (--tutorial-offer)
    }
    return !classic && !run_by_machine(o) && o.load.empty() && o.tactical.empty() && o.campaign.empty() &&
           !o.settings_screen && o.settings_page.empty();
}

std::string tutorial_offer_text(bool german, const KeyBindings& keys) {
    const std::string_view text =
        german ? "Möchtest du ein kurzes Übungsspiel, das dir zeigt, wie man spielt? Es dauert etwa fünfzehn "
                 "Minuten. Diese Frage kommt nur einmal; später findest du es im Hauptmenü unter KAMPAGNE. "
                 "In jedem Spiel erklärt ein Rechtsklick fast alles, und {help} zeigt die Tasten."
               : "Would you like a short practice game that shows you how to play? It takes about fifteen "
                 "minutes. This is asked only once; later you find it in the main menu under CAMPAIGN. "
                 "In every game a right click explains almost everything, and {help} lists the keys.";
    return with_keys(text, keys, german ? Language::german : Language::english);
}

bool TutorialOffer::asks_now() const {
    if (!due_ || stack_.finished() || stack_.empty() || stack_.fading()) {
        return false;
    }
    const auto* menu = dynamic_cast<const ui::MainMenuScreen*>(stack_.top());
    return menu != nullptr && !menu->state().opening;  // the monitor with the buttons has moved in
}

void TutorialOffer::load_art() {
    if (!session_.assets || session_.assets->pictures_number() == art_of_) {
        return;
    }
    art_of_ = session_.assets->pictures_number();
    auto art = ui::load_metal_art(*session_.assets);
    has_art_ = art.has_value();
    if (!art) {
        OPENMOO2_LOG_WARN("app", "tutorial: not offered: {}", art.error());
    }
    layer_.set_art(art ? std::move(*art) : nullptr);
}

void TutorialOffer::answer(bool yes) {
    due_ = false;
    layer_.hide();
    OPENMOO2_LOG_INFO("app", "tutorial: offer {}", yes ? "accepted" : "refused");
    answer_(yes);
}

// Enter and Escape answer; no other key gets past the question.
bool TutorialOffer::key(const ui::InputEvent& event) {
    if (event.type != ui::InputEvent::Type::key_down || !layer_.shown()) {
        return false;
    }
    if (ui::mark_explains(event)) {
        return true;  // Shift + Enter explains, it says neither yes nor no (#2688)
    }
    if (event.key == ui::Key::enter || event.key == ui::Key::escape) {
        if (stands_ < kReadTicks || layer_.too_soon()) {
            OPENMOO2_LOG_DEBUG("app", "tutorial: a key {} ticks after the question came does not answer it", stands_);
            return true;
        }
        answer(event.key == ui::Key::enter);
        stack_.rest_keys();
    }
    return true;
}

bool TutorialOffer::mouse(const ui::InputEvent& event) {
    if (std::exchange(moves_, stack_.moves()) != stack_.moves()) {
        press_lost();  // the box stands elsewhere now (#1920)
    }
    if (layer_.second_click(event)) {  // what comes after the answer has buttons there, too
        return true;
    }
    const bool shown = layer_.shown().has_value();
    const ui::TutorialLayer::Answer got = layer_.handle(event);
    if (press_ && shown && stands_ >= kReadTicks && got.taken && event.type == ui::InputEvent::Type::mouse_down &&
        event.button == ui::MouseButton::left && layer_.covers(event.pos)) {
        press_();
    }
    if (got.button && layer_.shown() && stands_ >= kReadTicks) {
        answer(*got.button == 0);
    }
    return got.taken;
}

void TutorialOffer::draw(ui::Surface& surface) {
    if (due_) {
        load_art();
    }
    const bool asks = has_art_ && asks_now();
    if (auto* menu = stack_.empty() ? nullptr : dynamic_cast<ui::MainMenuScreen*>(stack_.top())) {
        menu->rest_credits(asks);  // the rolling credits rest under the box (#528)
    }
    if (!asks) {
        layer_.hide();
        return;
    }
    if (!layer_.shown()) {
        OPENMOO2_LOG_INFO("app", "tutorial: offered over the main menu");
        stands_ = 0;
    }
    const bool german = session_.language == Language::german;
    const render::Size picture = surface.pixels().size();
    ui::TutorialBox box;
    box.title = german ? "Einführung" : "Tutorial";
    box.text = tutorial_offer_text(german, session_.keys);
    box.buttons = ui::tutorial_offer_labels(german);
    box.keep.inside = ui::tutorial_inside(stack_.top()->name(), picture);
    box.modal = true;
    layer_.show(std::move(box), picture, stack_.box_scale());
    layer_.draw(surface);
}

}  // namespace openmoo2::app
