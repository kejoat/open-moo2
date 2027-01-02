// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Screens shown one after the other as one unit (issue #207: the ending clips, the score screen, the hall of fame).
// Each stage is made when it is due (a factory returns null to skip it); when a stage pops itself the next one takes
// its place; when the last one is done the chain answers with `finish` (default: pop). Pushes, replaces and quits of
// a stage are passed on to the stack unchanged.
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// Several screens in a row as one.
class ScreenChain final : public Screen {
public:
    using Stage = std::function<std::unique_ptr<Screen>()>;
    using Finish = std::function<Transition()>;
    ScreenChain(std::vector<Stage> stages, Finish finish = {});

    // Escape ends the whole chain with this instead of the present stage alone.
    void set_leave(Finish leave) { leave_ = std::move(leave); }

    // The name of the running stage (the music cues and the video checks go by screen name), "chain" when none runs.
    [[nodiscard]] std::string_view name() const noexcept override { return current_ ? current_->name() : "chain"; }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override {
        return current_ ? current_->click_sound(at) : ClickSound::none;
    }
    [[nodiscard]] bool opaque() const noexcept override;
    Transition handle(const InputEvent& event) override;
    void set_remake_input(bool on) noexcept override {
        Screen::set_remake_input(on);
        if (current_) {
            current_->set_remake_input(on);
        }
    }
    [[nodiscard]] PressUse press_use(render::Point at, MouseButton button) const override {
        return current_ ? current_->press_use(at, button) : PressUse::waits;
    }
    [[nodiscard]] bool has_field_at(render::Point at) const override { return !current_ || current_->has_field_at(at); }
    void press_lost() override;
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        return current_ ? current_->binding_question() : std::nullopt;
    }
    void sound_device_came() override {
        if (current_) {
            current_->sound_device_came();
        }
    }
    void pictures_changed() override {
        if (current_) {
            current_->pictures_changed();
        }
    }
    Transition tick() override;
    [[nodiscard]] bool scales_with_animation_speed() const noexcept override;
    [[nodiscard]] bool black_surround() const noexcept override { return current_ && current_->black_surround(); }
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override;
    [[nodiscard]] std::int32_t pointer_hot(int number) const noexcept override {
        return current_ ? current_->pointer_hot(number) : 0;
    }
    [[nodiscard]] ScreenHelp help() const override { return current_ ? current_->help() : ScreenHelp{}; }
    void draw(Surface& surface) override;
    void pass_unseen() override {
        if (current_) {
            current_->pass_unseen();
        }
    }
    [[nodiscard]] std::function<void(Surface&)> inner_box() const override {
        return current_ ? current_->inner_box() : std::function<void(Surface&)>{};
    }
    [[nodiscard]] bool wide() const noexcept override { return current_ && current_->wide(); }
    [[nodiscard]] render::Size largest_canvas() const noexcept override {
        return current_ ? current_->largest_canvas() : Screen::largest_canvas();
    }
    [[nodiscard]] bool shows_more(render::Size canvas, render::Size than) const override {
        return current_ && current_->shows_more(canvas, than);
    }
    [[nodiscard]] const FrameSides* sides() const noexcept override { return current_ ? current_->sides() : nullptr; }
    [[nodiscard]] FrameRows frame_rows() const noexcept override {
        return current_ ? current_->frame_rows() : FrameRows{};
    }
    [[nodiscard]] bool framed() const noexcept override { return current_ && current_->framed(); }
    [[nodiscard]] TrueScene true_scene(const SceneFrame& frame) override {
        return current_ ? current_->true_scene(frame) : TrueScene{};
    }
    void set_scene_hole(std::uint8_t colour) override {
        if (current_) {
            current_->set_scene_hole(colour);
        }
    }
    [[nodiscard]] std::optional<FilmFrame> film() const override { return current_ ? current_->film() : std::nullopt; }
    [[nodiscard]] bool fills_height() const noexcept override { return current_ && current_->fills_height(); }

    [[nodiscard]] bool reads_on() const noexcept override { return current_ && current_->reads_on(); }
    // Every stage is a window of its own for the keys, also when it has the name of the one before.
    [[nodiscard]] std::int64_t shown_page() const override {
        constexpr std::int64_t kPagesOfStage = 1'000'000;
        return static_cast<std::int64_t>(started_) * kPagesOfStage + (current_ ? current_->shown_page() : 0);
    }

    [[nodiscard]] const Screen* current() const noexcept { return current_.get(); }
    [[nodiscard]] std::size_t stages_started() const noexcept { return started_; }

protected:
    void canvas_changed() override;

private:
    Transition advance();
    Transition after(Transition t);

    std::vector<Stage> stages_;
    Finish finish_;
    Finish leave_{};
    std::size_t next_ = 0;
    std::size_t started_ = 0;
    std::unique_ptr<Screen> current_;
};

}  // namespace openmoo2::ui
