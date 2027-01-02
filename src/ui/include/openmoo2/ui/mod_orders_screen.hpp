// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The note behind the orders that a mod has given for the player (#2847, docs/design/scripting.md section 13; Remake
// only): how many there were, what they cost, and the buttons SHOW, TAKE BACK and STOP. Every word in it is the
// program's. Knows neither scripts nor the game.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// All texts UTF-8.
struct ModOrdersNote {
    struct Line {
        std::string text{};
        bool given = false;  // the others stand there in grey, with the reason
    };
    std::string whose{};  // "Mod "The Loan""
    std::string when{};   // "Turn 51"
    std::string words{};  // how many orders, the money; paragraphs parted by line breaks
    std::vector<Line> lines{};
    bool can_go_back = false;
    bool can_stop = false;
};

enum class ModOrdersButton : std::uint8_t { show, back, stop, close };
inline constexpr std::size_t kModOrdersButtons = 4;
// The small note, and the one that shows the orders one by one.
inline constexpr MetalPanel kModOrdersPanel{{62, 109}, {236, -2 * kMetalPieceHeight}};
inline constexpr MetalPanel kModOrdersList{{62, 80}, {236, -kMetalPieceHeight}};

class ModOrdersScreen final : public Screen {
public:
    // Each does it and returns the note as it is then.
    struct Hooks {
        std::function<ModOrdersNote()> back{};
        std::function<ModOrdersNote()> stop{};
    };
    ModOrdersScreen(std::shared_ptr<const MetalArt> art, ModOrdersNote note, Language language, Hooks hooks);

    [[nodiscard]] std::string_view name() const noexcept override { return "mod-orders"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    // The rest at the beginning is meant for the hand, not for the picture.
    [[nodiscard]] bool scales_with_animation_speed() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void press_lost() override {
        buttons_.let_go();
        scroller_.let_go();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] MarkFields mark_fields() const override;
    // A second click that began before the note was there answers nothing, nor one from before the list was.
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override { return list_ ? 1 : 0; }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    std::int32_t scroll_list(std::int32_t lines) override;
    void draw(Surface& surface) override;

    [[nodiscard]] const ModOrdersNote& note() const noexcept { return note_; }
    [[nodiscard]] bool shows_list() const noexcept { return list_; }
    [[nodiscard]] bool rests() const noexcept { return rest_ > 0; }
    // Lines of the words that found no room when it was drawn last: none, whatever a mod has done.
    [[nodiscard]] std::size_t left_out() const noexcept { return left_out_; }
    [[nodiscard]] bool enabled(ModOrdersButton button) const {
        return buttons_.enabled(static_cast<std::size_t>(button));
    }
    [[nodiscard]] render::Rect button(ModOrdersButton button) const {
        return buttons_.rect(static_cast<std::size_t>(button));
    }

private:
    [[nodiscard]] const MetalPanel& panel() const noexcept { return list_ ? kModOrdersList : kModOrdersPanel; }
    void place_parts();
    Transition press(ModOrdersButton button);

    std::shared_ptr<const MetalArt> art_;
    ModOrdersNote note_;
    Language language_;
    Hooks hooks_;
    bool list_ = false;
    std::int32_t rest_ = 0;  // ticks in which no key and no click counts: nobody has read it yet
    ButtonRow buttons_;
    ListScroller scroller_;
    std::size_t left_out_ = 0;
};

}  // namespace openmoo2::ui
