// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The mods with a script in the running game (#2804, docs/design/scripting.md section 13; Remake only): how each
// stands, the way to its page, and the button that ends its script in this game. In the look of the window Mods, which
// its third button opens. The screen knows neither mods nor scripts.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/mod_panels.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// One script as the window shows it (UTF-8).
struct GameScriptRow {
    std::string title{};
    std::string state{};  // "runs", "ended", "runs, page"
    std::string about{};  // what that means, below the list
    bool page = false;    // it has one that can be opened now
    bool runs = false;    // so it can be ended
    // Its panels beside the four screens (kModPanelScreens): on, off, or empty = it has none there (#2846).
    std::array<std::optional<bool>, kModPanelScreens.size()> panels{};
    // Whether it may give orders for the player (#2847): behind its buttons, and by itself at the start of his turn.
    // Empty = the mod does not ask for it.
    std::array<std::optional<bool>, 2> orders{};
    [[nodiscard]] bool has_orders() const noexcept { return orders[0].has_value() || orders[1].has_value(); }
    [[nodiscard]] bool has_panels() const noexcept {
        return std::ranges::any_of(panels, [](const std::optional<bool>& p) { return p.has_value(); });
    }
};

inline constexpr MetalPanel kGameScriptsPanel{{62, 51}, {236, 0}};
inline constexpr std::size_t kGameScriptRows = 8;  // as many as a game can have
enum class GameScriptsButton : std::uint8_t { page, end, mods, back };
inline constexpr std::size_t kGameScriptsButtons = 4;
[[nodiscard]] render::Rect game_script_row_rect(std::size_t row) noexcept;
[[nodiscard]] render::Rect game_scripts_button_rect(GameScriptsButton button) noexcept;
// The switch of a panel of the chosen script, with its word.
[[nodiscard]] render::Rect game_scripts_panel_rect(std::size_t screen) noexcept;

// The same for the two switches of the orders: each has a line of its own.
[[nodiscard]] render::Rect game_scripts_orders_rect(std::size_t which) noexcept;

class GameScriptsScreen final : public Screen {
public:
    struct Actions {
        std::function<std::vector<GameScriptRow>()> rows{};                // as they stand now; asked at every look
        std::function<Transition(std::size_t row)> open{};                 // its page
        std::function<Transition(std::size_t row)> end{};                  // the question before its script ends
        std::function<Transition()> mods{};                                // the window Mods; null = no button
        std::function<void(std::size_t row, std::size_t screen)> panel{};  // switches a panel on or off
        // Allows or forbids orders; the second one asks first.
        std::function<Transition(std::size_t row, std::size_t which)> orders{};
    };
    GameScriptsScreen(std::shared_ptr<const MetalArt> art, Language language, Actions actions);

    [[nodiscard]] std::string_view name() const noexcept override { return "game-scripts"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void press_lost() override { buttons_.let_go(); }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_); }
    [[nodiscard]] MarkFields mark_fields() const override;
    [[nodiscard]] bool left_by_right_click(render::Point /*at*/) const override { return true; }
    void draw(Surface& surface) override;

    [[nodiscard]] const std::vector<GameScriptRow>& rows() const noexcept { return rows_; }
    [[nodiscard]] std::size_t chosen() const noexcept { return chosen_; }
    [[nodiscard]] bool enabled(GameScriptsButton button) const {
        return buttons_.enabled(static_cast<std::size_t>(button));
    }

private:
    void look();
    Transition press(GameScriptsButton button);
    Transition key(const InputEvent& event);
    void switch_panel(std::size_t screen);
    Transition switch_orders(std::size_t which);

    std::shared_ptr<const MetalArt> art_;
    LiveLanguage language_;
    Actions actions_;
    std::vector<GameScriptRow> rows_{};
    std::size_t chosen_ = 0;
    ButtonRow buttons_;
};

}  // namespace openmoo2::ui
