// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The replacement boxes of the ship design screen (docs/re/ship-design-screen.md "Editing", issue #246): shield,
// computer, special system and weapon. Each box is a plain model with its layout, its picture and the test which part
// of it a point hits; the screen (ship_design_screen.hpp) owns the open box and applies the choice to the design.
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/design_sort.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

struct ShipDesignTexts;
struct DesignSpecialBox;
struct DesignWeaponBox;

using DesignSprite = std::shared_ptr<const render::Sprite>;

// The pictures of the three boxes.
struct DesignBoxArt {
    DesignSprite system_top{}, system_mid{}, system_bottom{}, system_bar{};
    DesignSprite weapon_top{}, weapon_mid{}, weapon_bottom{}, weapon_bar{};
    std::array<DesignSprite, 2> system_cancel{}, weapon_cancel{}, accept{};  // frames normal, pressed
    std::array<DesignSprite, 2> up{}, down{};
    std::array<std::array<DesignSprite, 2>, 4> filters{};    // beam, missile, bomb, special; frames off, on
    DesignSprite marker{};                                   // left of the chosen weapon
    DesignSprite arc_box{}, no_mods{};                       // backgrounds of the two lower panels
    std::array<DesignSprite, 5> arc_pictures{};              // by arc bit; racks use the last
    std::array<std::array<DesignSprite, 2>, 5> arc_texts{};  // frames normal, chosen
    std::array<std::array<DesignSprite, 2>, 5> rack_texts{};
    std::array<std::array<DesignSprite, 2>, 18> mods{};              // frames off, on
    std::shared_ptr<const std::vector<std::string>> weapon_notes{};  // by weapon id
    // Remake (#2989): the ends of the boxes that look like the weapon box, put together from its pictures.
    PixelImage own_top{}, own_strip{};
};
[[nodiscard]] Expected<DesignBoxArt, std::string> load_design_box_art(Assets& assets);

// The original's list scrolling: the first row and the bar, whose centre is counted from the bottom of its track. The
// bar moves by rounded steps of its own, so it is part of the state.
class DesignListScroll {
public:
    static constexpr int kVisible = 10;
    DesignListScroll() = default;
    DesignListScroll(int rows, int track);
    void show(int row);  // scrolled so that `row` is visible, as the weapon box opens
    // Another list in the same box (a filter was switched): the first row stays when it can.
    void refill(int rows, int chosen);
    void up();
    void down();
    // The bar's centre, counted from the bottom of the track; the list follows once it moved more than half its height.
    void drag_to(int from_bottom);
    [[nodiscard]] int first() const noexcept { return first_; }
    [[nodiscard]] int rows() const noexcept { return rows_; }
    [[nodiscard]] bool scrolls() const noexcept { return rows_ > kVisible; }
    [[nodiscard]] int bar_height() const noexcept { return height_; }
    [[nodiscard]] int bar_top() const noexcept { return track_ - (height_ / 2 + pos_); }  // from the track's top

private:
    void clamp();
    void place_bar(int chosen);
    int rows_ = 0;
    int track_ = 1;
    int height_ = 1;
    int pos_ = 0;
    int committed_ = 0;  // the bar's place when the list last followed it
    int first_ = 0;
};

// The track of a list's scroll bar in the weapon box and in the boxes that look like it, and in the original's box of
// the special systems.
inline constexpr int kDesignWeaponTrack = 120;
inline constexpr int kDesignSpecialTrack = 140;

// What a point of an open box hits.
struct DesignBoxHit {
    enum class Kind : std::uint8_t {
        outside,  // beside the box: closes it like CANCEL
        none,     // the box itself
        row,      // index = option number
        cancel,
        accept,
        up,
        down,
        bar,
        filter,   // index 0..3
        rack,     // a line of the arc or rack list, index 0..4
        mod,      // index = modification bit
        panel,    // index 0 the arc panel, 1 the modification panel, beside their lines
        heading,  // Remake (#2988): index = the column it sorts by
    };
    Kind kind = Kind::none;
    int index = 0;
    friend bool operator==(const DesignBoxHit&, const DesignBoxHit&) = default;
};

// A place of an open box and what a click there does; where two share a pixel the first one counts.
struct DesignBoxField {
    render::Rect rect{};
    DesignBoxHit hit{};
};

// A box that looks like the weapon box: all of it, and the field of its list up to the scroll bar.
struct DesignBoxPlace {
    render::Rect box{};
    render::Rect list{};
};
[[nodiscard]] DesignBoxPlace own_box_place(const DesignSpecialBox& box);
[[nodiscard]] DesignBoxPlace own_box_place(const DesignWeaponBox& box);

// How a box is drawn besides its model.
struct DesignBoxLook {
    DesignBoxHit hover{};
    DesignBoxHit pressed{};
    int pulse = 0;  // added to the colours of the hovered row (-2..3)
};

// The shield or the computer box.
struct DesignPartBox {
    bool own = false;  // Remake (#2989): it looks like the weapon box
    bool computer = false;
    int current = 0;  // the design's type (its row is bright)
    std::vector<sim::DesignPartOption> options{};

    [[nodiscard]] std::vector<DesignBoxField> fields() const;
    [[nodiscard]] DesignBoxHit hit(render::Point at) const;
    [[nodiscard]] ScreenHelp help() const;
    void draw(Surface& surface, const DesignBoxArt& art, const render::FontSet& fonts, const ShipDesignTexts& texts,
              const DesignBoxLook& look) const;
};

// The number of the first line of both lists that fills the rest of the ship (#1053): no weapon and no system.
inline constexpr int kDesignFillLine = -1;

// The box of the special systems.
struct DesignSpecialBox {
    bool own = false;  // Remake (#2989): it looks like the weapon box, and its headings sort (#2988)
    DesignSort sort{};
    int slot = 0;
    int current = 0;  // the system of the slot: its line has the marker in the Remake
    std::vector<sim::DesignSpecialOption> options{};
    DesignListScroll scroll{};

    [[nodiscard]] bool fill_line() const { return !options.empty() && options.front().special == kDesignFillLine; }
    [[nodiscard]] std::vector<DesignBoxField> fields() const;
    [[nodiscard]] DesignBoxHit hit(render::Point at) const;
    [[nodiscard]] ScreenHelp help() const;
    void draw(Surface& surface, const DesignBoxArt& art, const render::FontSet& fonts, const ShipDesignTexts& texts,
              const DesignBoxLook& look) const;

private:
    void draw_own(Surface& surface, const DesignBoxArt& art, const render::FontSet& fonts, const ShipDesignTexts& texts,
                  const DesignBoxLook& look) const;
};

// One row of the weapon box as it is printed.
struct DesignWeaponRow {
    int weapon = 0;
    bool fits = true;
    int cost = 0;
    int space = 0;
    sim::DesignDamage damage{};
};

// The weapon box with filters, arcs or racks and modifications.
struct DesignWeaponBox {
    bool own = false;  // Remake (#2988): its headings sort
    DesignSort sort{};
    int slot = 0;
    sim::DesignWeaponFilter filter{};
    sim::DesignWeaponChoice choice{};  // weapon 0 = the "no weapon" row
    int kind = 0;                      // of the chosen weapon
    int allowed_mods = 0;
    std::array<std::int32_t, 5> rack_shots = sim::kDesignRacks;
    std::vector<DesignWeaponRow> rows{};
    DesignListScroll scroll{};

    [[nodiscard]] bool racks() const noexcept { return choice.weapon > 0 && kind == 1; }
    [[nodiscard]] bool fill_line() const { return !rows.empty() && rows.front().weapon == kDesignFillLine; }
    [[nodiscard]] std::vector<DesignBoxField> fields() const;
    [[nodiscard]] DesignBoxHit hit(render::Point at) const;
    [[nodiscard]] ScreenHelp help() const;
    void draw(Surface& surface, const DesignBoxArt& art, const render::FontSet& fonts, const ShipDesignTexts& texts,
              const DesignBoxLook& look) const;
};

// The style of the original's two-colour call: the first colour, the second one and the step between them.
[[nodiscard]] render::TextStyle design_text_style(std::size_t font, int dark, int light, std::int32_t spacing = -1,
                                                  int pulse = 0);

}  // namespace openmoo2::ui
