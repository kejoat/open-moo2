// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The window Mods (#158, docs/design/mods.md section 4; Remake only) in the look of the original's dialogs
// (native-look.md): one list without groups, a switch in front of each mod, small signs that say what is in it, below
// the list what the chosen one does. The order of the list counts: a lower mod wins. A mod that does not work stands
// dimmed in the list with the reason.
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
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// One mod as the window shows it (UTF-8).
struct ModRow {
    std::string title{};
    std::string signs{};    // "Rules, Sounds"
    std::string about{};    // author, version, licence
    std::string text{};     // what it does and when it counts, or why it does not work
    std::string details{};  // for the box behind DETAILS
    bool on = false;
    bool usable = true;   // else it cannot be switched on
    std::string check{};  // first 12 signs of the SHA-256 of its file, in fours; empty = a folder (#1713)
};

inline constexpr MetalPanel kModsPanel{{62, 22}, {236, 58}};
inline constexpr std::size_t kModRowsVisible = 9;
enum class ModsButton : std::uint8_t { up, down, details, back };
inline constexpr std::size_t kModsButtons = 4;

// Where the parts are (screen pixels).
[[nodiscard]] render::Rect mod_row_rect(std::size_t visible_row) noexcept;
[[nodiscard]] render::Rect mod_switch_rect(std::size_t visible_row) noexcept;
[[nodiscard]] render::Rect mods_button_rect(ModsButton button) noexcept;
// The short check number of the chosen mod, at the right of its author and version (#1713).
[[nodiscard]] render::Rect mods_check_rect() noexcept;
// The text of the chosen mod below the list; a click on a cut one opens it (#2001).
[[nodiscard]] render::Rect mods_text_rect() noexcept;

class ModsScreen final : public Screen {
public:
    // Both change the choice and give the list as it is then; rows never leave it.
    struct Actions {
        std::function<std::vector<ModRow>(std::size_t row)> toggle{};
        // Asked before a mod is switched on: a question that comes first (its script, #2801), whose yes calls `then`.
        // Nothing = there is none.
        std::function<std::optional<Transition>(std::size_t row, std::function<void()> then)> ask{};
        std::function<std::vector<ModRow>(std::size_t row, bool down)> move{};
        // Asked at every tick: the same rows when more is known about one of them, a check number.
        std::function<std::optional<std::vector<ModRow>>()> later{};
    };
    // `nothing` is shown instead of the list when it is empty: where the folder is and what to do.
    ModsScreen(std::shared_ptr<const MetalArt> art, std::vector<ModRow> rows, std::string nothing, Language language,
               Actions actions);

    // The boxes with the whole text of the chosen mod: a text that does not fit ends in "..." over a line that says so;
    // a click on it, or R, opens them (#2001).
    using Read = std::function<Transition(const std::string& title, const std::string& text)>;
    void offer_read(Read read) { read_ = std::move(read); }
    [[nodiscard]] bool cut() const noexcept { return cut_; }  // the text shown does not fit (known once drawn)
    [[nodiscard]] std::string_view name() const noexcept override { return "mods"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    [[nodiscard]] MarkFields mark_fields() const override;  // the line its keys stand on
    void draw(Surface& surface) override;

    // The line Enter and Space switch: they may be pressed again at once.
    [[nodiscard]] std::optional<std::size_t> stepped_line() const override { return chosen_; }
    [[nodiscard]] std::optional<std::size_t> chosen() const noexcept { return chosen_; }
    [[nodiscard]] const std::vector<ModRow>& rows() const noexcept { return rows_; }

private:
    Transition key(const InputEvent& event);
    Transition press(ModsButton button);
    void choose(std::size_t row);
    Transition toggle(std::size_t row);
    void move(bool down);
    void take(std::vector<ModRow> rows);
    [[nodiscard]] bool has_check() const noexcept;  // the chosen one has a check number
    [[nodiscard]] Transition read_all() const;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;

    std::shared_ptr<const MetalArt> art_;
    std::vector<ModRow> rows_;
    std::string nothing_;
    LiveLanguage language_;
    Actions actions_;
    Read read_{};
    bool cut_ = false;
    ListScroller scroller_;
    ButtonRow buttons_;
    std::optional<std::size_t> chosen_{};
};

}  // namespace openmoo2::ui
