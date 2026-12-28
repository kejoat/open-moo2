// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The question of the first start (#306, #1068): a box over the main menu asks once whether the player wants the
// tutorial, which is a campaign (docs/design/tutorial.md). Remake only; without the question nothing is drawn and no
// event is taken.
#include <functional>
#include <string>
#include <utility>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tutorial_layer.hpp"

namespace openmoo2::app {

// True for a start by a person that may be asked: no script, no screenshots, nothing opened directly.
[[nodiscard]] bool tutorial_may_offer(const Options& options, bool classic);

// The words of the question with the player's key for the list of keys, UTF-8.
[[nodiscard]] std::string tutorial_offer_text(bool german, const KeyBindings& keys);

class TutorialOffer {
public:
    // `due`: the question waits for the main menu. `answer` gets it, once. All outlive the object.
    TutorialOffer(Session& session, ui::ScreenStack& stack, bool due, std::function<void(bool yes)> answer)
        : session_(session), stack_(stack), due_(due), answer_(std::move(answer)) {}

    void tick() { layer_.tick(); }
    // True when the screens must not get the event.
    [[nodiscard]] bool key(const ui::InputEvent& event);
    [[nodiscard]] bool mouse(const ui::InputEvent& event);
    void press_lost() noexcept {  // the window has lost the focus
        layer_.press_lost();
    }
    // Puts the box over the finished picture.
    void draw(ui::Surface& surface);

    [[nodiscard]] const ui::TutorialLayer& layer() const noexcept { return layer_; }

private:
    [[nodiscard]] bool asks_now() const;  // the main menu stands still
    void load_art();
    void answer(bool yes);

    Session& session_;
    ui::ScreenStack& stack_;
    std::uint32_t moves_ = 0;  // ScreenStack::moves() at the last mouse event
    bool due_;
    std::function<void(bool yes)> answer_;
    ui::TutorialLayer layer_{};
    const ui::Assets* art_of_ = nullptr;
    bool has_art_ = false;
};

}  // namespace openmoo2::app
