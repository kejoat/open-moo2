// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The notice about a leader after a turn (docs/re/turn-reports.md section 1, check 9, issue #269): the hire popup
// without its buttons, with the leader's portrait and skills, his full name in the top row and one sentence below: a
// new level, a leader who joins the empire, or one who leaves because there is no room. A click or a key closes it.
#include <functional>
#include <memory>
#include <string>

#include "openmoo2/ui/leader_offer_screen.hpp"

namespace openmoo2::ui {

// A popup telling about one leader; any key or click closes it.
class LeaderNoticeScreen final : public Screen {
public:
    // `closed` is called once when the popup closes.
    LeaderNoticeScreen(std::shared_ptr<const LeaderOfferArt> art, sim::LeaderRow row, std::string title,
                       std::string text, std::function<void()> closed = {});
    [[nodiscard]] std::string_view name() const noexcept override { return "leader-notice"; }
    // The original's field has no sound (docs/re/game-audio.md).
    [[nodiscard]] ClickSound click_sound(render::Point /*at*/) const override { return ClickSound::none; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    // A click counts where and when the button is let go, as in the original.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    void draw(Surface& surface) override;

private:
    std::shared_ptr<const LeaderOfferArt> art_;
    sim::LeaderRow row_;
    std::string title_, text_;
    std::function<void()> closed_;
};

}  // namespace openmoo2::ui
