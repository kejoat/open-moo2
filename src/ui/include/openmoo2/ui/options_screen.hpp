// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The options screen of the Remake (#539, docs/design/menus.md): the original's screen for several players with six
// buttons that lead to the pages of the settings, and CANCEL, which only leaves it. Classic has no such screen.
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/frame_sides.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/menu_letters.hpp"
#include "openmoo2/ui/menu_pictures.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The letter that presses a button of the game menu or of the options screen; the same in both languages. '\0' = none.
[[nodiscard]] char menu_key(MenuWord word) noexcept;
// The button an arrow key leads to in rows of two (`last_alone`: the last button stands in the middle below them);
// nothing chosen yet: the first or the last one. `usable`: whether a button can be pressed.
[[nodiscard]] std::optional<std::size_t> next_menu_button(std::optional<std::size_t> from, Key arrow, std::size_t count,
                                                          bool last_alone,
                                                          const std::function<bool(std::size_t)>& usable);

struct OptionsScreenArt {
    MultiplayerArt base{};  // console picture behind it, palette, pointer
    std::shared_ptr<const render::Sprite> console{};
    std::array<MenuFaces<std::shared_ptr<const render::Sprite>>, kOptionsWords.size()> buttons{};
    Language language{};  // of its words
};
[[nodiscard]] Expected<std::shared_ptr<const OptionsScreenArt>, std::string> load_options_screen_art(Assets& assets,
                                                                                                     Language language);

class OptionsScreen final : public Screen {
public:
    // Opens the page behind a button; it comes back to this screen.
    using Open = std::function<Transition(MenuWord page)>;
    // The help box of a button (right click); unset = none.
    using Explain = std::function<Transition(MenuWord word)>;
    OptionsScreen(std::shared_ptr<const OptionsScreenArt> art, Open open, Explain explain = {});
    [[nodiscard]] std::string_view name() const noexcept override { return "options"; }
    Transition handle(const InputEvent& event) override;
    // Classic: a held button is drawn here.
    [[nodiscard]] PressUse press_use(render::Point /*at*/, MouseButton button) const override {
        return button == MouseButton::left ? PressUse::own : PressUse::waits;
    }
    void press_lost() override {
        holding_ = false;
        pressed_.reset();
    }
    [[nodiscard]] bool gives_place() const noexcept override { return true; }  // to a page of settings
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    void draw(Surface& surface) override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }
    // The pictures again, for another language of the windows (it can change on one of the pages).
    void set_art_source(std::function<std::shared_ptr<const OptionsScreenArt>()> source) {
        source_ = std::move(source);
    }
    void pictures_changed() override;
    // The button under a point; its word is what the tooltip explains.
    [[nodiscard]] std::optional<MenuWord> word_at(render::Point at) const;
    // The button that is held or was chosen with the arrow keys.
    [[nodiscard]] std::optional<std::size_t> active() const noexcept { return pressed_ ? pressed_ : chosen_; }
    [[nodiscard]] std::optional<render::Point> lit_point() const override;  // the button the arrows have chosen

private:
    [[nodiscard]] std::optional<std::size_t> button_at(render::Point at) const;
    Transition press(std::size_t button);
    Transition key(const InputEvent& event);
    std::shared_ptr<const OptionsScreenArt> art_;
    Open open_;
    Explain explain_;
    std::function<std::shared_ptr<const OptionsScreenArt>()> source_{};
    std::optional<std::size_t> pressed_{};
    std::optional<std::size_t> chosen_{};
    bool holding_ = false;
    FrameSides sides_;
};

}  // namespace openmoo2::ui
