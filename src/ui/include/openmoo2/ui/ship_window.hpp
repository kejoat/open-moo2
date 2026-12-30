// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The window with all data of one ship (docs/re/ship-window.md, issue #268). It opens with a right click on an own ship
// of the fleet panel, the fleets screen or the leaders screen and with the scan of a battle; a click closes it. Outside
// a battle a click on the name starts typing a new one, which the ship gets when the window closes.
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/fleet_orders.hpp"
#include "openmoo2/sim/ship_window.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/battle_portrait.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/text_edit.hpp"

namespace openmoo2::ui {

// Pictures and texts of the ship window.
struct ShipWindowArt {
    std::shared_ptr<const render::FontSet> fonts{};
    TacticalTexts texts{};
    std::shared_ptr<const render::Sprite> box{};
    std::shared_ptr<const render::Sprite> ship{};       // the ship; in a battle the planet or ship as it flies there
    std::shared_ptr<const BattlePortraitArt> battle{};  // in a battle only
    std::shared_ptr<const render::Sprite> portrait{};   // the officer, else the race's emblem; null = none
    // The colours of a battle the window was made for: on the other screens it gets the closest ones they have.
    std::optional<formats::PalettePart> colours{};
};

// `battle_picture` is the picture of the ship or planet in a battle (null elsewhere). The error names the entry.
[[nodiscard]] Expected<std::shared_ptr<const ShipWindowArt>, std::string> load_ship_window_art(
    Assets& assets, const sim::ShipWindowView& view, std::shared_ptr<const render::Sprite> battle_picture = nullptr);

// The part of the box that takes a click on the name.
inline constexpr render::Rect kShipNameField{0x106, 0x32, 0x67, 0x0C};

// `typing` = the text of the name field while a name is typed, with the blinking line when `cursor`. `centred_name`:
// the name in the middle of its dark field, and that and the headings below in the middle of the box (Remake, #1888,
// #2430), and the right field for the officer or emblem as wide as the left one, its picture in the middle (#2593);
// there a name, a weapon or a list of modifications too wide for its place is squeezed, too (#1871).
void draw_ship_window(Surface& surface, const ShipWindowArt& art, const sim::ShipWindowView& view,
                      const std::optional<std::string>& typing = std::nullopt, bool cursor = false,
                      const TextEdit& edit = {}, bool centred_name = false);

// The box with a ship's values; over the map its ship can be renamed.
class ShipWindowScreen final : public Screen {
public:
    using Rename = std::function<void(const std::string& name)>;
    // `rename` gets the new name when the window closes; without it the name cannot be changed.
    ShipWindowScreen(sim::ShipWindowView view, std::shared_ptr<const ShipWindowArt> art, Rename rename = {});

    [[nodiscard]] std::string_view name() const noexcept override { return "ship-window"; }
    [[nodiscard]] bool takes_text() const noexcept override { return typing_.has_value(); }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override { edit_.end_drag(); }
    // Remake: the name's field stands in the middle of the box and the name in its middle, on the map and in a battle;
    // the four gaps beside the fields below it are equal. Classic keeps the original's places (#1888, #2430, #2593).
    void centre_name() noexcept { centred_name_ = true; }
    // The part of the box that takes a click on the name, where this window draws it.
    [[nodiscard]] render::Rect name_field() const noexcept;
    // The original's window has no key, not even Escape; only its name field takes some.
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return typing_ ? KeyUse::own : original_letters(key, "", false);
    }
    // A click counts where and when the button is let go, as in the original.
    // Remake: in the open field the mouse sets the cursor and marks letters.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override {
        return typing_ && text_tools() != nullptr
                   ? std::vector{HeldButton{.field = name_field(), .own = true}, held_everywhere()}
                   : std::vector{held_everywhere()};
    }
    [[nodiscard]] bool drag_from(render::Point press) const override {
        return typing_ && text_tools() != nullptr && name_field().contains(press);
    }
    // The name; in a window without one to change every key of the mark closes it, as a click does.
    [[nodiscard]] MarkFields mark_fields() const override {
        if (typing_) {
            return {};
        }
        MarkFields out{.anywhere = !rename_};
        if (rename_) {
            out.add_button(name_field());
        }
        return out;
    }
    Transition tick() override;
    void draw(Surface& surface) override;

    void other_opens() override { edit_.end_drag(); }
    [[nodiscard]] const sim::ShipWindowView& view() const noexcept { return view_; }
    [[nodiscard]] const std::optional<std::string>& typing() const noexcept { return typing_; }

private:
    void type(const InputEvent& event);
    bool edit_name(const InputEvent& event);  // Remake: false = not the field's
    TextEdit edit_{};
    void stop_typing(bool keep);
    Transition close();

    sim::ShipWindowView view_;
    std::shared_ptr<const ShipWindowArt> art_;
    Rename rename_;
    std::string name_;
    std::optional<std::string> typing_{};
    bool centred_name_ = false;  // Remake (#1888)
    bool fresh_ = false;         // nothing was typed yet: the first Backspace empties the field
    int ticks_ = 0;
};

// The window of record `index` (0 = the planet) of a running battle, for its scan. The error says why there is none.
[[nodiscard]] Expected<std::unique_ptr<ShipWindowScreen>, std::string> battle_ship_window(
    Assets& assets, const sim::TacticalState& state, const sim::CombatRules& combat, const sim::DesignRules& design,
    int index, int fast_ships_bonus = 0);

}  // namespace openmoo2::ui
