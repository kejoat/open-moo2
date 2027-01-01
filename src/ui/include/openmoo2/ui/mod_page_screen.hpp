// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The page of a mod in a running game (#2804, docs/design/scripting.md section 13; Remake only): headings, sentences,
// tables and bars, one below the other, in the metal frame and the soft greens of the encyclopedia. It gets finished
// parts and places them itself: whoever fills them names no place and no colour. The frame, its title and the line that
// says whose page it is are the program's and never scroll away. Knows neither scripts nor the game.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// One part of the page (UTF-8, each text one line).
struct ModPagePart {
    enum class Kind : std::uint8_t { heading, text, table, bar, button };
    struct Cell {
        std::string text{};
        bool number = false;  // right in its column
    };
    Kind kind = Kind::heading;
    std::string text{};
    std::vector<std::string> columns{};
    std::vector<std::vector<Cell>> rows{};
    std::optional<std::int64_t> value{};  // of a bar; empty = not known: a dash and no bar
    std::int64_t most = 1;                // fills the bar
    // Of the goals of a campaign (#2927).
    std::string state{};  // of a text: how it stands, behind it in the green of values, on a line of its own if need be
    bool pale = false;    // that one in the grey of labels: nothing good
    bool plain = false;   // of a bar: only its number
    bool named = false;   // of a bar: its name has room before the bar has
    bool follows = false;  // no empty line before it
    std::string button{};  // what goes back to whoever filled the page when it is pressed (#2847)
    std::int64_t number = 0;
};
struct ModPage {
    std::string whose{};  // "Mod "The Loan"", the program's words
    std::string when{};   // "Turn 51", at the right of the same line
    std::vector<ModPagePart> parts{};
    std::string instead{};   // a sentence of the program in place of the parts
    bool large = false;      // of the goals: larger letters, for players who have switched on larger boxes (#2927)
    bool may_press = false;  // he has allowed that the buttons give orders (#2847); else they are dim
};

// How wide a text is in a look, in pixels.
using LookWidth = std::function<std::int32_t(const TextLook& look, std::string_view utf8)>;

inline constexpr std::int32_t kModPagePitch = 14;  // from one row to the next
[[nodiscard]] constexpr std::int32_t mod_page_pitch(bool large) noexcept {
    constexpr std::int32_t kLargePitch = 18;
    return large ? kLargePitch : kModPagePitch;
}
inline constexpr std::size_t kModPageButtons = 2;  // the scripts of this game, close

// Where the parts of the window stand on a canvas.
struct ModPageLayout {
    MetalPanel panel{};
    render::Point whose{};    // the line that says whose page it is; `when` ends at the right edge of `rows`
    std::int32_t rule_y = 0;  // below it
    render::Rect rows{};      // what scrolls
    std::size_t visible = 0;  // rows of it
    render::Rect bar{};       // the scroll bar beside it
    render::Rect scripts{};   // the buttons
    render::Rect close{};
};
[[nodiscard]] ModPageLayout mod_page_layout(render::Size canvas, bool large = false) noexcept;

// A row as it is drawn; places count from the left edge of ModPageLayout::rows.
struct ModPageRow {
    enum class Kind : std::uint8_t { gap, heading, text, columns, cells, bar, buttons, rest };  // rest: below buttons
    struct Button {
        std::int32_t x = 0, width = 0;
        std::string text{};
        std::size_t part = 0;  // place in ModPage::parts
    };
    struct Piece {
        std::int32_t x = 0;  // its left edge, or its right one
        std::string text{};
        bool right = false;
        bool value = false;      // in the green of values, else in the grey of what is read
        bool pale = false;       // in the grey of labels
        std::string whole{};     // all of a text that was cut: the hint at the pointer; empty = it is whole
        std::int32_t width = 0;  // of what stands there, for that hint
    };
    Kind kind = Kind::gap;
    std::vector<Piece> pieces{};
    std::vector<Button> buttons{};
    // A bar: its ground, and how much of it is full from `zero` on, to the right or, below 0, to the left and in
    // another colour. Bars that follow each other have one zero line; it is 0 where none of them is below 0.
    std::int32_t bar_x = 0, bar_width = 0, zero = 0, full = 0;
    bool below_zero = false;
    bool small = false;  // of a table too wide for the usual letters
    bool large = false;  // ModPage::large
};
// The page as rows of this width. A text that finds no room ends with "...". A number is never cut, which would make
// another one of it: a table of too many long ones gets small letters, and where even they are too wide, "..." stands
// in the place of the whole number.
[[nodiscard]] std::vector<ModPageRow> mod_page_rows(const ModPage& page, std::int32_t width, const LookWidth& measure);

// A text at the left of its row in a room of so many pixels: cut with dots when it is longer.
[[nodiscard]] ModPageRow::Piece text_in_room(std::string text, const TextLook& look, std::int32_t width,
                                             const LookWidth& measure);
// All of the cut text under a point, which counts from the upper left corner of the row; empty = nothing is cut there.
[[nodiscard]] std::string_view whole_text_at(const ModPageRow& row, render::Point at) noexcept;
// A row of buttons is higher than a line: the row behind it (`rest`) belongs to it.
inline constexpr std::int32_t kModPageButtonHeight = 20;
// The button under a point that counts from the upper left corner of its row: the place of its part.
[[nodiscard]] std::optional<std::size_t> mod_page_button_at(const ModPageRow& row, render::Point at) noexcept;
// How the buttons stand: which one is held down, which one the keys have chosen.
struct ModPageButtons {
    const ButtonArt* art = nullptr;
    bool may_press = false;
    std::optional<std::size_t> held{}, chosen{};  // parts
};
// The next part with a button behind `from` (or before it), round the ends; nothing = the page has none.
[[nodiscard]] std::optional<std::size_t> next_mod_page_button(const ModPage& page, std::optional<std::size_t> from,
                                                              bool back);
// Draws a row with its upper left corner at `at`.
void draw_mod_page_row(NativePainter& painter, const ModPageRow& row, render::Point at,
                       const ModPageButtons& buttons = {});

// The window of the goals of a campaign (key O, #2927) is the same one with another head and CLOSE alone, in the
// middle.
struct GoalsWindow {
    std::function<Transition()> then{};  // what comes when it closes; null = nothing
};

class ModPageScreen final : public Screen {
public:
    // `scripts` opens the list of this game's scripts; null = it lies below this window, and the button goes back.
    ModPageScreen(std::shared_ptr<const MetalArt> art, ModPage page, Language language,
                  std::function<Transition()> scripts = {});
    // The page again, for another language of the windows, which can be chosen over this one (F10).
    void set_page_source(std::function<ModPage()> source) { source_ = std::move(source); }
    ModPageScreen(std::shared_ptr<const MetalArt> art, ModPage page, Language language, GoalsWindow goals);
    // What a press of a button does (#2847), and the page again when the game has changed since; nothing = it has not.
    struct Hooks {
        std::function<Transition(const std::string& button, std::int64_t number)> press{};
        std::function<std::optional<ModPage>()> again{};
    };
    void set_hooks(Hooks hooks) { hooks_ = std::move(hooks); }

    [[nodiscard]] std::string_view name() const noexcept override { return goals_ ? "campaign-goals" : "mod-page"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override;
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
        held_.reset();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] bool left_by_right_click(render::Point /*at*/) const override { return true; }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    std::int32_t scroll_list(std::int32_t lines) override;
    void draw(Surface& surface) override;

    [[nodiscard]] const ModPage& page() const noexcept { return page_; }
    [[nodiscard]] const ModPageLayout& layout() const noexcept { return layout_; }
    [[nodiscard]] const ListScroller& scroller() const noexcept { return scroller_; }
    // All of a text that was cut, under a point of the picture.
    [[nodiscard]] std::string tooltip(render::Point at) const;
    // The rows as they were drawn last.
    [[nodiscard]] const std::vector<ModPageRow>& rows() const noexcept { return rows_; }

private:
    void canvas_changed() override;
    void place_parts();
    void look_at_language();
    Transition key(const InputEvent& event);
    Transition press(std::size_t button);
    [[nodiscard]] Transition leave() const;
    [[nodiscard]] ButtonRow button_row() const;
    Transition press_part(std::size_t part);
    void choose_button(bool back);
    [[nodiscard]] std::optional<std::size_t> part_at(render::Point at) const;

    std::shared_ptr<const MetalArt> art_;
    Hooks hooks_{};
    std::optional<std::size_t> held_{}, chosen_{};  // buttons of the page, by their parts
    ModPage page_;
    LiveLanguage language_;
    Language shown_language_ = language_;  // that of `page_`
    std::function<Transition()> scripts_;
    std::function<ModPage()> source_{};
    std::optional<GoalsWindow> goals_{};
    ModPageLayout layout_;
    ListScroller scroller_;
    ButtonRow buttons_;
    std::vector<ModPageRow> rows_{};
    bool stale_ = true;  // the rows are laid out at the next drawing, when the letters are known
};

}  // namespace openmoo2::ui
