// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The page of the keys (#299, docs/design/key-bindings.md): every action with its two keys. A click on a key waits for
// the new one, a right click gives the action its own keys back, a key used twice is shown with both actions. The three
// buttons are those of every page (page_buttons.hpp); Cancel brings back the keys the page opened with.
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/key_bindings.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/page_buttons.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kKeyPageLines = 17;
[[nodiscard]] render::Rect key_page_line_rect(std::size_t visible_line) noexcept;
[[nodiscard]] render::Rect key_page_cell_rect(std::size_t visible_line, std::size_t slot) noexcept;

// A key as its cell shows it: with the short word for Shift, so that both cells have room.
[[nodiscard]] std::string key_cell_text(const KeyChord& chord, Language language);
inline constexpr std::int32_t kKeyPageNameLeft = 30;  // the names of the actions, from the panel's left

// The settings page that binds keys to the actions.
class KeyPageScreen final : public Screen {
public:
    using Handler = std::function<void(const KeyBindings&)>;
    KeyPageScreen(std::shared_ptr<const MetalArt> art, const KeyBindings& bindings, Language language, Handler handler);
    [[nodiscard]] std::string_view name() const noexcept override;
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
    }
    // A row or line counts where the button is let go (docs/re/input-fields.md): the whole screen is one field.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    [[nodiscard]] MarkFields mark_fields() const override;  // the line its keys stand on
    void draw(Surface& surface) override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;

    [[nodiscard]] const KeyBindings& bindings() const noexcept { return bindings_; }
    // The cell that waits for a key: (action, slot).
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> waiting() const noexcept { return waiting_; }
    // The marked cell: under the pointer or chosen with the arrows.
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> focus() const noexcept { return focus_; }
    [[nodiscard]] const ListScroller& scroller() const noexcept { return scroller_; }
    // The text under the list: what to do, what else a key used twice does, or a refused key.
    [[nodiscard]] std::string note() const;

private:
    void choose(const KeyChord& chord);
    void reset_action(std::size_t action);
    [[nodiscard]] std::vector<std::string_view> rivals(std::size_t action, std::size_t slot) const;
    void changed();
    void focus_in_sight();
    Transition key(const InputEvent& event);
    Transition press(PageButton button);
    Transition cancel();
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> cell_at(render::Point at) const noexcept;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;

    std::shared_ptr<const MetalArt> art_;
    KeyBindings bindings_;
    KeyBindings opened_;
    LiveLanguage language_;
    Handler handler_;
    ListScroller scroller_;
    ButtonRow buttons_;
    std::optional<std::pair<std::size_t, std::size_t>> waiting_{};
    std::optional<std::pair<std::size_t, std::size_t>> focus_{};
    bool refused_ = false;
};

}  // namespace openmoo2::ui
