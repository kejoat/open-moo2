// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The two popups of the build screen's REFIT button (docs/re/build-screen.md "REFIT"), Classic presentation: "select
// ship to refit" (a 5 x 3 grid of the ships waiting at the star, a scroll bar, CANCEL) and "pick design" (the empire's
// design slots with their hull class names, "go to design screen", CANCEL). Both show the design data of the thing
// under the pointer in the text box below. The popups only choose; the choice becomes a sim::RefitOrder in the build
// queue editor and the SetBuildQueue command applies it.
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/build_screen_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/scroll_bar.hpp"

namespace openmoo2::ui {

// Positions of the popups (640 x 480, the original's coordinates).
inline constexpr render::Point kRefitFrameAt{147, 6};
inline constexpr render::Point kRefitCancelAt{274, 440};
inline constexpr render::Point kRefitGridAt{161, 49};  // first cell
inline constexpr std::int32_t kRefitCellPitchX = 60;
inline constexpr std::int32_t kRefitCellPitchY = 61;
inline constexpr std::int32_t kRefitCellWidth = 55;
inline constexpr std::int32_t kRefitCellHeight = 56;
inline constexpr std::int32_t kRefitColumns = 5;
inline constexpr std::int32_t kRefitRows = 3;
inline constexpr render::Point kRefitShipCentre{188, 77};  // centre of the picture in the first cell
inline constexpr render::Rect kRefitScrollUp{468, 46, 11, 20};
inline constexpr render::Rect kRefitScrollDown{469, 407, 9, 19};
inline constexpr std::int32_t kRefitBarX1 = 468;  // the bar's thumb x range
inline constexpr std::int32_t kRefitBarX2 = 478;
inline constexpr std::int32_t kRefitBarTop = 69;
inline constexpr std::int32_t kRefitBarSpan = 335;
inline constexpr render::Rect kRefitBarField{468, 69, 12, 337};  // its mouse field
inline constexpr render::Point kRefitInfoAt{168, 248};
inline constexpr std::int32_t kRefitInfoWidth = 305;
inline constexpr std::int32_t kRefitInfoHeight = 169;
inline constexpr std::int32_t kRefitShipInfoWidth = 283;  // the first popup prints its text narrower (0xC147F)
inline constexpr std::int32_t kRefitDesignRowX = 161;     // mouse field x range 161..478
inline constexpr std::int32_t kRefitDesignNameX = 183;
inline constexpr int kRefitDesignLineField = 6;  // field index of the "design screen" line
inline constexpr std::int32_t kRefitDesignColonX = 320;
inline constexpr std::int32_t kRefitDesignHullX = 458;  // right edge of the hull class name

// Pictures and texts of the two refit popups.
struct RefitPopupArt {
    std::shared_ptr<const render::Sprite> ship_box_frame{};  // REFITPUP.LBX 0
    std::shared_ptr<const render::Sprite> design_frame{};    // REFITPUP.LBX 4
    std::array<std::shared_ptr<const render::Sprite>, 2> cancel{};
    std::shared_ptr<const render::Sprite> up_pressed{}, down_pressed{};
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> ships{};  // by SHIPS.LBX entry, colours remapped
    std::shared_ptr<const render::FontSet> fonts{};
    BuildScreenTexts texts{};
    std::vector<std::string> hull_names{};  // the five hull class names (player data)
    std::shared_ptr<const ConfirmBoxArt> confirm{};
    std::shared_ptr<const NoticeBoxArt> notice{};
};

// Loads the art for the ships and designs `view` lists. Errors name the archive, entry and problem.
[[nodiscard]] Expected<std::shared_ptr<const RefitPopupArt>, std::string> load_refit_popup_art(
    Assets& assets, const sim::BuildScreenView& view);

// The small ship picture the original draws (REFIT popup cells, the build screen's item picture): the picture's colours
// 1..31 and the two 16-colour ranges at 0xC0 and 0xD0 are replaced by the gray ramp from 0x51 on.
[[nodiscard]] render::Sprite ship_icon_sprite(const render::Sprite& raw);

// SHIPS.LBX entry of a ship picture: its empire's block * 50 + the picture byte. `colour`: a picture number
// (sim::colour_picture, 8 = nobody's); a new colour has the drawings of an old one.
[[nodiscard]] std::size_t refit_ship_entry(std::uint8_t colour, std::uint8_t picture) noexcept;

// The line above a pointed design that names the price of the refit (opt.ui.refit_price_shown, #776), in the codes of
// the fonts; empty without the
// option or when the design does not fit the ship.
[[nodiscard]] std::string refit_price_line(const sim::BuildScreenView& view, std::size_t ship, std::size_t design);

// State of the ship list: scroll position, pointed ship, pulse frame.
struct RefitShipState {
    std::size_t first = 0;    // index of the first ship shown (a multiple of 5)
    int hover = -1;           // index into the view's ship list (the pointer is over its cell), -1 none
    std::uint32_t frame = 0;  // screen ticks (60 Hz) since the popup opened: the outline of the cell pulses
    bool outline = true;      // false while a notice or a question lies over the popup
};
// State of the design choice: the ship and the pointed line.
struct RefitDesignState {
    std::size_t ship = 0;  // index into the view's ship list
    int hover = -1;        // 0..4 a design row, 5 the "design screen" line, -1 none
};

// Draws a popup over what is on the surface (the build screen); separate from the screens for tests and captures.
// The colour of the outline around the cell under the pointer: it goes up and down between (19, 16, 9) and (32, 40,
// 21).
[[nodiscard]] formats::Vga6 refit_pulse(std::uint32_t frame) noexcept;
void draw_refit_ship_popup(Surface& surface, const RefitPopupArt& art, const sim::BuildScreenView& view,
                           const RefitShipState& state);
void draw_refit_design_popup(Surface& surface, const RefitPopupArt& art, const sim::BuildScreenView& view,
                             const RefitDesignState& state);

// The field of grid cell `k` (0..14) of the page.
[[nodiscard]] render::Rect refit_cell_rect(int k) noexcept;
// The mouse field of design row `row` (0..4) or of the "design screen" line (kRefitDesignLineField). The line sits in
// the field below the sixth (scratch) slot's, where its text is drawn (y 205), not in the sixth slot's own field.
[[nodiscard]] render::Rect refit_design_row_rect(int row) noexcept;

// First popup: a click on a ship runs the original's checks (notices, the question about the ship's leader) and then
// calls `chosen(ship index, officer_to_pool)`; the popup closes. CANCEL / Escape / right click close it too.
class RefitShipScreen final : public Screen {
public:
    using Chosen = std::function<Transition(std::size_t ship, bool officer_to_pool)>;
    RefitShipScreen(std::shared_ptr<const sim::BuildScreenView> view, std::shared_ptr<const RefitPopupArt> art,
                    Chosen chosen);
    [[nodiscard]] std::string_view name() const noexcept override { return "refit-ships"; }
    [[nodiscard]] ScreenHelp help() const override { return help::refit(); }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    // Classic: the scroll bar follows the button.
    [[nodiscard]] PressUse press_use(render::Point at, MouseButton button) const override;
    void press_lost() override { bar_hold_.let_go(); }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter    ? KeyUse::click
               : key.key == Key::escape ? KeyUse::nothing  // CANCEL has no key
                                        : KeyUse::own;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    Transition tick() override;
    [[nodiscard]] MarkFields mark_fields() const override;  // the ships in sight and CANCEL
    std::int32_t scroll_list(std::int32_t lines) override;
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override { return bar_hold_.held(); }
    void draw(Surface& surface) override;
    [[nodiscard]] const RefitShipState& state() const noexcept { return state_; }

private:
    void scroll(bool down);
    void point_at(render::Point at) noexcept;  // the ship under the pointer
    std::shared_ptr<const sim::BuildScreenView> view_;
    std::shared_ptr<const RefitPopupArt> art_;
    Chosen chosen_;
    RefitShipState state_{};
    render::Point pointer_{-1, -1};
    BarHold bar_hold_{};
    std::optional<std::pair<std::size_t, bool>> pending_{};  // the answer to the question about the ship's leader
};

// Second popup: a click on a design of the ship's hull class calls `chosen(slot)`; another hull class answers with the
// notice; the "design screen" line calls `design_screen()`. Only CANCEL leaves (in the Remake Escape too); a right
// click opens a box about the place under the pointer.
class RefitDesignScreen final : public Screen {
public:
    using Chosen = std::function<Transition(int slot)>;
    RefitDesignScreen(std::shared_ptr<const sim::BuildScreenView> view, std::shared_ptr<const RefitPopupArt> art,
                      std::size_t ship, Chosen chosen, std::function<Transition()> design_screen = {});
    [[nodiscard]] std::string_view name() const noexcept override { return "refit-designs"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter    ? KeyUse::click
               : key.key == Key::escape ? KeyUse::nothing  // CANCEL has no key
                                        : KeyUse::own;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] MarkFields mark_fields() const override;  // the designs, the line below them and CANCEL
    void draw(Surface& surface) override;
    [[nodiscard]] const RefitDesignState& state() const noexcept { return state_; }

private:
    [[nodiscard]] Transition explain(render::Point at) const;
    std::shared_ptr<const sim::BuildScreenView> view_;
    std::shared_ptr<const RefitPopupArt> art_;
    Chosen chosen_;
    std::function<Transition()> design_screen_;
    RefitDesignState state_{};
};

}  // namespace openmoo2::ui
