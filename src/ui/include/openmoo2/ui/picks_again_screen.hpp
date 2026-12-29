// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The screen on which an empire chooses race picks again after technology #62 (issue #261, docs/re/new-game.md "Race
// picks chosen again"): the sheet of the custom race screen with four more picks, without a name, without CLEAR and
// without a way back. A notice box explains it first.
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/picks_again.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/frame_sides.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// Pictures and texts for choosing the picks again.
struct PicksAgainArt {
    std::shared_ptr<const CustomRaceArt> sheet{};
    std::shared_ptr<const NoticeBoxArt> notice{};
    std::string introduction{};  // messages 77 and 78 of KENTEXT.LBX
};
[[nodiscard]] Expected<std::shared_ptr<const PicksAgainArt>, std::string> load_picks_again_art(
    Assets& assets, const sim::RaceRules& rules);

// Choosing a race's picks anew.
class PicksAgainScreen final : public Screen {
public:
    // ACCEPT with the 31 pick bytes (CustomRace::to_picks). `fix_owned_price`: sim::PicksAgain.
    using Accept = std::function<Transition(const std::array<std::int8_t, sim::kPickBytes>& picks)>;
    PicksAgainScreen(std::shared_ptr<const PicksAgainArt> art, const sim::CustomRace& owned, Accept accept,
                     bool fix_owned_price = true);

    [[nodiscard]] std::string_view name() const noexcept override { return "picks-again"; }
    // None while the introduction or a warning is open (docs/re/help-areas.md).
    [[nodiscard]] ScreenHelp help() const override {
        return introduction_ || !warning_.empty() ? ScreenHelp{} : help::custom_race();
    }
    Transition handle(const InputEvent& event) override;
    void set_remake_input(bool on) noexcept override {
        Screen::set_remake_input(on);
        if (introduction_) {
            introduction_->set_remake_input(on);
        }
    }
    void press_lost() override { pressed_ = false; }
    // The introduction and a warning go when the button is let go, wherever; the sheet follows the button itself.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override {
        return introduction_ || !warning_.empty() ? std::vector{held_everywhere()} : std::vector<HeldButton>{};
    }
    // ACCEPT is for good; the introduction and a warning only tell.
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        return introduction_ || !warning_.empty() ? std::nullopt : std::optional<std::int64_t>{0};
    }
    Transition tick() override;
    // The introduction hears Escape and Enter, a refusal F1 to F10 as well; the sheet itself has no key.
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        if (introduction_ || !warning_.empty()) {
            return one_field_key(key, !introduction_);
        }
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] ClickSound key_sound(const InputEvent& event) const override;
    // The lines that can be changed and ACCEPT; none while the introduction or a warning is open.
    [[nodiscard]] MarkFields mark_fields() const override;
    void draw(Surface& surface) override;
    [[nodiscard]] std::function<void(Surface&)> inner_box() const override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }
    // The name plate stays on the upper rail, the buttons on the lower one.
    [[nodiscard]] FrameRows frame_rows() const noexcept override { return kNamePlateRows; }
    [[nodiscard]] const sim::PicksAgain& state() const noexcept { return state_; }
    [[nodiscard]] std::string_view warning() const noexcept { return warning_; }

private:
    [[nodiscard]] bool on_accept(render::Point at) const;
    void warn(std::size_t message);

    std::shared_ptr<const PicksAgainArt> art_;
    Accept accept_;
    sim::PicksAgain state_{};
    std::unique_ptr<NoticeBoxScreen> introduction_;
    std::string warning_{};    // the refusal box over the sheet, empty = closed
    sim::PicksAgain shown_{};  // what the sheet below the refusal box shows
    PassClock passes_{PassClock::kHalfTimerPasses};
    std::int32_t warning_frame_ = 0;
    std::int32_t warning_step_ = 1;
    bool pressed_ = false;
    FrameSides sides_;
};

}  // namespace openmoo2::ui
