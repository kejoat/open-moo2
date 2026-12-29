// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The ground combat screen of an invasion (issue #229, docs/re/ground-combat-screen.md): the colony's landscape with
// its buildings, the title line, the two summary boxes (items, bonuses, one column per troop class) and the fight of
// the troops (ground_model.hpp). The fight is replayed from the generator state before it on copies of the two side
// blocks, so the screen can never change the game.
// A click or key first fast-forwards the fight, a second one (or one after the fight) ends the screen.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/colony_attack.hpp"
#include "openmoo2/sim/ground.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/ground_model.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/wide_scenes.hpp"

namespace openmoo2::ui {

inline constexpr std::int32_t kGroundTitleCentreX = 319;
inline constexpr std::int32_t kGroundTitleY = 10;
inline constexpr std::int32_t kGroundBoxY = 40;
inline constexpr std::array<std::int32_t, 2> kGroundBoxX{1, 378};  // attack box, defence box (the frame picture's x)
inline constexpr std::int32_t kGroundBoxW = 261;
inline constexpr std::int32_t kGroundBoxH = 149;
inline constexpr std::int32_t kGroundHeadingY = 50;
inline constexpr std::int32_t kGroundItemPitch = 11;
// No troop's picture reaches above this row: they appear from row 361 on and rise at most to the landscape's edge.
inline constexpr std::int32_t kGroundTroopsTop = 330;
inline constexpr std::int32_t kGroundOpeningPasses = 16;  // the first picture stands for that long before the fight

// The class names, formats and titles as texts of the player's own data (E strings), formatted by the app.
struct GroundTexts {
    std::string title_fight{};             // both sides still fight
    std::string title_attacker_lost{};     // after the fight, the attacker has no troops left
    std::string title_attacker_won{};      // after the fight, the colony changed hands
    std::array<std::string, 2> heading{};  // attack, defence
    std::string combat_format{}, count_format{}, hit_one_format{}, hit_many_format{};  // "%+d ...", "%d %s", "%d ..."
    std::array<std::array<std::string, 4>, 2> class_names{};                           // side, troop class
    bool name_first = false;                                                           // GroundFacts
    // fix.ui.troop_numbers: the strength the fight uses. The original leaves the computer's bonus of the level out.
    bool whole_strength = false;
};

// The facts the texts need; names come from the player's own data.
struct GroundFacts {
    std::string planet_name{};
    std::string race{};  // the attacker's race
    // The race variants of the class names (the original tests a byte of the player record: tank / infantry names).
    std::array<bool, 2> alt_armour_name{};
    std::array<bool, 2> alt_infantry_name{};
    bool whole_strength = false;  // GroundTexts
    // Italian data: the troops of a column are written "name: number", in a format of the original's program (#1565).
    bool name_first = false;
};

// The line of a troop column: how many of which class.
[[nodiscard]] std::string troop_count_text(const GroundTexts& texts, int count, std::string_view name);

// The ground combat screen's texts for one fight.
[[nodiscard]] GroundTexts ground_texts(const formats::StringTable& e_strings, const GroundFacts& facts);

// One item line of a summary box.
struct GroundLine {
    std::string name{};
    std::int32_t value = 0;
};

// What a side's pictures depend on.
struct GroundSideArt {
    std::uint8_t colour = 0;    // the empire's colour number 0..12
    std::uint8_t race = 0;      // picture race (player byte +0x25) of the troop icons
    bool alt_armour = false;    // player byte +0x12F is 3: the other armour pictures and icon
    bool alt_infantry = false;  // player byte +0x1A7 is 3: the other infantry icon
};

// The picture of a summary box and the icons of the four troop classes (also for the garrison box).
struct GroundFrame {
    std::shared_ptr<const render::Sprite> sprite{};
    std::optional<formats::PalettePart> palette{};
};
using TroopIcons = std::array<std::shared_ptr<const render::Sprite>, 4>;
// The backdrop's frame and a side's troop icons.
[[nodiscard]] Expected<GroundFrame, std::string> load_ground_frame(Assets& assets);
[[nodiscard]] Expected<TroopIcons, std::string> load_troop_icons(Assets& assets, const GroundSideArt& side);

// All pictures of the screen.
struct GroundArt {
    std::shared_ptr<const ColonyScreenArt> colony{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::shared_ptr<const render::Sprite> frame{};  // COLGCBT.LBX 21
    std::optional<formats::PalettePart> frame_palette{};
    // [side][class][state - 1] -> frames; state 1 death, 2 stand, 3 fire, 4 walk, 5 hit (class 0..3)
    std::array<std::array<std::array<std::vector<std::shared_ptr<const render::Sprite>>, 5>, 4>, 2> units{};
    std::vector<std::shared_ptr<const render::Sprite>> explosion{};  // COLONY.LBX 7
    std::array<TroopIcons, 2> icons{};                               // RACEICON.LBX, [side][class]
    BuildingSprites buildings{};
    std::array<ColonyScreenArt::EdgePart, 2> edge_buildings{};
    std::array<std::uint8_t, 2> colour{};
    bool new_colours = false;  // an empire beyond the eighth fights: the palette gets its colours
    bool alt_armour = false;   // the defender's
};

// Loads them for one colony and two sides.
[[nodiscard]] Expected<std::shared_ptr<const GroundArt>, std::string> load_ground_art(
    Assets& assets, std::shared_ptr<const ColonyScreenArt> colony, const sim::ColonyView& view,
    const std::array<GroundSideArt, 2>& sides);

// Rank word and name of the officer of a side; `level` 0..5, a ship officer (the attacker's) or a colony leader.
[[nodiscard]] std::string ground_officer_name(const formats::StringTable& e_strings, bool ship_officer, int level,
                                              const std::string& name);

// The item lines of a side's summary box from its block: armour, shield, rifle by tech numbers (the name of tech
// number t is entry 83 + t of the name list), the race bonus lines, the computer's bonus of the level and the officer
// whose skill helps the side. With `whole_strength` a bonus below 0 has its line, too, as the strength counts it.
[[nodiscard]] std::vector<GroundLine> ground_item_lines(const sim::ground::Block& block,
                                                        const std::vector<std::string>& tech_names,
                                                        const formats::StringTable& e_strings,
                                                        const std::string& officer, bool whole_strength = false);
// The record of the officer a box names, -1 = none.
[[nodiscard]] int ground_officer(const sim::ground::Block& block, bool whole_strength) noexcept;

// One troop class of a summary box: the icon, and below it number, hits and strength centred at `at`.
struct TroopColumn {
    const sim::ground::Block& block;
    std::size_t side = 0;  // whose class names
    std::size_t cls = 0;
};
// One column of a summary box with its icon.
void draw_troop_column(Surface& surface, const render::FontSet& fonts, std::uint8_t colour, const GroundTexts& texts,
                       const TroopColumn& column, const std::shared_ptr<const render::Sprite>& icon, render::Point at);

// The static part: backdrop, boxes with headings, item lines, the columns, the colony's buildings and the title. On a
// larger surface `places` says where everything stands and the colony's art is colony_landscape_art for that place.
void draw_ground_scene(Surface& surface, const GroundArt& art, const GroundTexts& texts, const GroundModel& model,
                       const std::array<std::vector<GroundLine>, 2>& lines, const ScenePlaces& places = {});
// The troops, beams and explosions of the model's last pass.
void draw_ground_troops(Surface& surface, const GroundArt& art, const GroundModel& model,
                        const ScenePlaces& places = {});

// Shows the fight round by round and ends on a click after it.
class GroundScreen final : public Screen {
public:
    // `done` runs when the screen ends (the notice or the next screen of the invasion follows).
    using Done = std::function<Transition()>;
    using Sound = std::function<void(const audio::EffectOrder&)>;
    GroundScreen(std::shared_ptr<const GroundArt> art, GroundTexts texts, std::array<std::vector<GroundLine>, 2> lines,
                 const sim::InvasionResult& replay, Done done, Sound sound = {}, std::int32_t horizon = kGroundHorizon);

    [[nodiscard]] std::string_view name() const noexcept override { return "ground-combat"; }
    // The fight ends by itself; from then on Enter leaves.
    [[nodiscard]] std::int64_t shown_page() const override { return model_.fight_over() ? 1 : 0; }
    [[nodiscard]] ScreenHelp help() const override { return places_.ground_help(); }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kLandscapeLargest; }
    Transition handle(const InputEvent& event) override;
    // Classic: press and release both count while the fight runs (docs/re/ground-combat-screen.md).
    [[nodiscard]] PressUse press_use(render::Point /*at*/, MouseButton /*button*/) const override {
        return PressUse::own;
    }
    void press_lost() override { pressed_at_.reset(); }
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    // Any click and Escape count, letters do not; the function keys leave after the fight (during it nobody has tried).
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return one_field_key(key, model_.fight_over());
    }
    // The original counts a click twice, when the button goes down and when it is let go, unless both fall into one
    // pass: a press during the fight decides it and its release leaves. Off (Remake): such a release does nothing.
    void set_original_clicks(bool on) noexcept { original_clicks_ = on; }
    Transition tick() override;
    void draw(Surface& surface) override;
    [[nodiscard]] const GroundModel& model() const noexcept { return model_; }

protected:
    void canvas_changed() override;

private:
    std::shared_ptr<const GroundArt> given_;  // for 640x480
    std::shared_ptr<const GroundArt> art_;    // the same with the landscape at its place on the canvas
    ScenePlaces places_{};
    GroundTexts texts_;
    std::array<std::vector<GroundLine>, 2> lines_;
    GroundModel model_;
    Done done_;
    Sound sound_;
    std::int64_t ticks_ = 0;
    std::int64_t passes_done_ = 0;
    bool finished_ = false;
    bool original_clicks_ = false;
    std::optional<std::int64_t> pressed_at_{};  // the pass in which the button went down; its release still counts
    Transition leave();
};

}  // namespace openmoo2::ui
