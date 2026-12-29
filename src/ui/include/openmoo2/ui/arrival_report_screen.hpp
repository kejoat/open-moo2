// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The report of a star where a ship of the empire arrived first (docs/re/colonise-question.md "The arrival report",
// issue #257): the star system popup in the middle of the screen and, when the ship found something, a box over it with
// a picture, the name of the find and its description. The first click or key takes that box away, then the popup works
// as usual; it closes with CLOSE.
#include <memory>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/star_system_popup.hpp"

namespace openmoo2::ui {

// Picture and texts of a find.
struct FindBoxArt {
    std::shared_ptr<const render::Sprite> frame{};    // MAINPUPS.LBX 0
    std::shared_ptr<const render::Sprite> picture{};  // MAINPUPS.LBX `special` + 4
    std::shared_ptr<const render::FontSet> fonts{};
    std::string title{};  // E string 697 + `special`
    std::string text{};   // MAINTEXT entry `special`
};
// The box of the planet special `special` (2 .. 7, 10, 11). Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const FindBoxArt>, std::string> load_find_box_art(Assets& assets, int special);
void draw_find_box(Surface& surface, const FindBoxArt& art, render::Point popup_origin);

// The box at a star a fleet has reached.
class ArrivalReportScreen final : public Screen {
public:
    // `find` null = nothing was found.
    ArrivalReportScreen(std::shared_ptr<const StarSystemPopupArt> popup, std::shared_ptr<const FindBoxArt> find,
                        StarSystemPopup::OpenColony open_colony);
    // A box over the report that comes first (the leader who was found there).
    void set_first(std::unique_ptr<Screen> box) { first_ = std::move(box); }

    // The original's keys (Classic): a right click anywhere shows the facts of the planet drawn last, Escape does
    // nothing, also at a find's picture box. Without it Escape closes and a right click asks about the planet under it.
    void set_original(bool on) { original_ = on; }
    void set_planet_facts(StarSystemPopup::PlanetFacts facts) {
        planet_facts_ = facts;
        popup_.set_planet_facts(std::move(facts));
    }

    [[nodiscard]] std::string_view name() const noexcept override { return "arrival-report"; }
    // The original's field has no sound (docs/re/game-audio.md).
    [[nodiscard]] ClickSound click_sound(render::Point /*at*/) const override { return ClickSound::none; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void set_remake_input(bool on) noexcept override {
        Screen::set_remake_input(on);
        if (first_) {
            first_->set_remake_input(on);
        }
    }
    void press_lost() override {
        if (first_) {
            first_->press_lost();
        }
    }
    // No letter does anything (docs/re/input-fields.md "Boxes").
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override { return original_letters(key, ""); }
    // A click counts where and when the button is let go, as in the original.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    // By keys: the skill lines of the notice about a leader.
    [[nodiscard]] MarkFields mark_fields() const override { return first_ ? first_->mark_fields() : MarkFields{}; }
    Transition tick() override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;

private:
    [[nodiscard]] Transition facts_of_last_planet() const;
    StarSystemPopup popup_;
    std::shared_ptr<const StarSystemPopupArt> popup_art_;
    std::shared_ptr<const FindBoxArt> find_;
    StarSystemPopup::PlanetFacts planet_facts_{};
    bool original_ = false;
    std::unique_ptr<Screen> first_{};
};

}  // namespace openmoo2::ui
