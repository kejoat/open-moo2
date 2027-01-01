// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The panels of mods beside a screen (#2846, docs/design/scripting.md section 13; Remake only). The widened screens use
// every column they get, so a panel never lies on one: in a wide window it has a strip of its own at the left, and the
// screen is laid out for the rest. Where the rest would be narrower than 4:3 there is only a tab on the screen's left
// frame; the panel opens over the picture then, as a box does, and closes with the same key. It gets finished parts, as
// the page of a mod does. Knows neither scripts nor the game.
// In a campaign mods have no panels, and the same strip shows its open goals beside the map (#2927): all the height, a
// button to the window of the goals, and its words stay while a box is open. It is there in a wide window only.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/ui/box_scale.hpp"
#include "openmoo2/ui/input.hpp"
#include "openmoo2/ui/mod_page_screen.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// The screens that can have a panel: their names (Screen::name), and the tab's place on the left frame of each, in rows
// from the top. Between the rows 140 and 440 none of them has anything there.
struct ModPanelScreen {
    std::string_view screen{};
    std::int32_t tab_y = 0;
};
inline constexpr std::array<ModPanelScreen, 4> kModPanelScreens{
    {{"galaxy-map", 198}, {"colony", 198}, {"colonies-list", 198}, {"fleets", 198}}};
// Its place in that list; nullopt = no panel stands beside this screen.
[[nodiscard]] std::optional<std::size_t> mod_panel_screen(std::string_view screen) noexcept;

// One width everywhere, so a panel has the same lines in every window: 854 columns (16:9) leave 640 beside it.
inline constexpr std::int32_t kModPanelWidth = 214;
inline constexpr std::int32_t kModPanelPad = 12;  // from the edge of the panel to what is read
inline constexpr std::int32_t kModPanelText = kModPanelWidth - 2 * kModPanelPad;
inline constexpr std::size_t kModPanelLines = 12;   // of one panel, without the line that says whose it is
inline constexpr render::Size kModPanelTab{8, 48};  // as wide as the narrowest left frame (the colonies list)

// The sign that a mod may act by itself (#2847): on the left frame of the map, above the tab, where nothing else is.
inline constexpr render::Rect kModSign{0, 174, 8, 18};
void draw_mod_sign(Surface& picture, std::int32_t factor, const MetalArt& art);

// The columns at the left of a window's picture that panels take for themselves, 0 = no room: the screen beside them
// keeps at least 640 columns and 4:3. `factor`: dots of the picture per dot of a box (BoxScale).
[[nodiscard]] std::int32_t mod_panel_strip(render::Size stage, std::int32_t factor) noexcept;

// One panel laid out: at most kModPanelLines lines, the last one is "..." when there would be more.
struct ModPanelBlock {
    struct Line {
        std::int32_t y = 0;  // from the top of the block
        ModPageRow row{};
    };
    std::string whose{};  // "Mod "The Loan"", the program's words
    ModPageRow head{};    // the same as it is drawn, cut for its room
    std::vector<Line> lines{};
    std::int32_t height = 0;
};
// `height`: so many pixels instead of so many lines; 0 = the lines.
[[nodiscard]] ModPanelBlock mod_panel_block(const ModPage& page, const LookWidth& measure, std::int32_t height = 0);
// Which blocks stand together in a height, one sheet after the other. A block never goes on to the next one.
[[nodiscard]] std::vector<std::vector<std::size_t>> mod_panel_sheets(const std::vector<ModPanelBlock>& blocks,
                                                                     std::int32_t height);

// The panels of the screen that is shown.
class ModPanels {
public:
    void set_art(std::shared_ptr<const MetalArt> art);

    // ---- once per picture ----

    // What is on the window: the screen that fills the picture, the whole picture of the window and how large boxes
    // are. `on`: this screen has a panel that the player has switched on. `free`: nothing lies over the screen and no
    // turn runs; else no word of a mod is seen and no click is taken.
    void look(std::string_view screen, bool on, bool free, render::Size stage, std::int32_t factor);
    // The strip is that of the goals, and this stands on its button (UTF-8); empty = it is that of the mods. Before
    // look().
    void set_goals(std::string button);
    // Whether that button was clicked since the last question.
    [[nodiscard]] bool take_goals_click() noexcept { return std::exchange(goals_click_, false); }
    // The columns of the stage that the panels have now; 0 = none.
    [[nodiscard]] std::int32_t strip() const noexcept { return strip_; }
    // Whether the words of a panel are to be seen, so that they have to be filled.
    [[nodiscard]] bool wants_pages() const noexcept { return on_ && (free_ || goals()) && open(); }
    // False = they were forgotten, as the panels had no room for a while: they have to be filled again.
    [[nodiscard]] bool has_pages() const noexcept { return number_ != 0; }
    // Another `number` for other pages.
    void set_pages(std::vector<ModPage> pages, std::uint64_t number);

    // ---- input ----

    // The key: opens, goes through the sheets, closes. False = this screen has no panel.
    bool next();
    // Escape closes a panel that lies over the picture. Shift + Tab goes from one button of the panels to the next, and
    // Enter presses the one it stands on (#2847); any other key leaves it.
    bool key(const InputEvent& event);
    // What a press of a button does: the page it stands on, in the order of set_pages(), and the button's part.
    void on_press(std::function<void(std::size_t page, std::size_t part)> press) { press_ = std::move(press); }
    // `stage`: the place in the whole picture of the window, `picture`: in that of the screens. True = the event is the
    // panel's.
    bool mouse(const InputEvent& event, render::Point stage, render::Point picture);
    void press_lost() noexcept;
    // Whether a panel or its tab lies under this point, so that nothing of the screen does (places as for mouse()).
    [[nodiscard]] bool covers(render::Point stage, render::Point picture) const noexcept;
    // The sound of an event that mouse() is about to take; nullopt = it is the screen's.
    [[nodiscard]] std::optional<ClickSound> sound(const InputEvent& event, render::Point stage,
                                                  render::Point picture) const noexcept;

    // All of a text that was cut, under the pointer (places as for mouse()).
    [[nodiscard]] std::string tooltip(render::Point stage, render::Point picture) const;

    // ---- drawing ----

    // The strip into the finished picture of the window. `fade_level` as ScreenStack::fade_level().
    void draw_strip(render::Rgba32Image& stage, std::int32_t fade_level);
    // The tab, or the panel over the picture.
    void draw_over_picture(Surface& picture);

    [[nodiscard]] bool open() const noexcept { return strip_room_ > 0 ? !folded_ : over_; }
    [[nodiscard]] bool folded() const noexcept { return folded_; }  // the strip, by the player
    [[nodiscard]] std::size_t sheet() const noexcept { return sheet_; }
    [[nodiscard]] std::size_t sheets() const noexcept { return sheets_.size(); }
    [[nodiscard]] const std::vector<ModPanelBlock>& blocks() const noexcept { return blocks_; }
    // The places that take a click now, in dots of the boxes: of the strip, or of the picture.
    [[nodiscard]] std::optional<render::Rect> tab() const noexcept;
    [[nodiscard]] std::optional<render::Rect> body() const noexcept;
    [[nodiscard]] render::Rect fold_button() const noexcept;
    [[nodiscard]] render::Rect more_button() const noexcept;   // empty with one sheet
    [[nodiscard]] render::Rect goals_button() const noexcept;  // empty for the mods
    // How often the strip has been drawn anew, for the tests.
    [[nodiscard]] std::uint32_t drawings() const noexcept { return drawings_; }

private:
    enum class Part : std::uint8_t { body, fold, next, tab, beside, goals, button };
    [[nodiscard]] bool goals() const noexcept { return !goals_button_.empty(); }
    struct PageButton {
        std::size_t page = 0, part = 0;
        friend bool operator==(const PageButton&, const PageButton&) = default;
    };
    [[nodiscard]] std::optional<PageButton> button_at(render::Point at) const noexcept;
    void choose_button();
    [[nodiscard]] std::optional<Part> part_at(render::Point at) const noexcept;
    // A place as the panels count: in dots of the boxes, of the strip or of the picture.
    [[nodiscard]] render::Point in_dots(render::Point stage, render::Point picture) const noexcept;
    void lay_out();
    void close() noexcept;
    void draw_panel(NativePainter& painter, const render::Rect& box, bool words) const;

    std::shared_ptr<const MetalArt> art_{};
    std::string screen_{};
    bool on_ = false, free_ = false;
    bool folded_ = false;  // the strip was closed by the player: the tab stands in its place
    bool over_ = false;    // the panel lies over the picture
    std::size_t sheet_ = 0;
    render::Size stage_{};
    render::Size picture_{kScreenSize};  // of the screens, as it was drawn last
    std::int32_t factor_ = 1;
    std::int32_t strip_room_ = 0;  // what the window has for a strip
    std::int32_t strip_ = 0;       // what the panels have of it
    std::int32_t tab_y_ = 0;
    std::vector<ModPage> pages_{};
    std::uint64_t number_ = 0;
    std::vector<ModPanelBlock> blocks_{};
    std::vector<std::vector<std::size_t>> sheets_{};
    bool stale_ = true;           // the blocks are laid out anew
    std::optional<Part> held_{};  // the press was the panel's, on this part
    std::optional<PageButton> held_button_{}, chosen_{};
    std::function<void(std::size_t page, std::size_t part)> press_{};
    bool other_press_ = false;  // a button went down elsewhere: its drag is not disturbed
    Surface canvas_{};          // the strip in the colours of its own pictures
    bool dirty_ = true;         // and has to be drawn
    std::uint32_t drawings_ = 0;
    std::string goals_button_{};
    bool goals_click_ = false;
};

}  // namespace openmoo2::ui
