// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The ground combat screen of an invasion (issue #229, docs/re/ground-combat-screen.md): the colony's backdrop and
// buildings, the title line, the two summary boxes (items, bonuses, one column per troop class) and the troops of both
// sides walking, firing and dying while the fight is replayed round by round from the generator state before it. The
// replay is a pure copy of the sim's fight (`ground::fight_round` on copies of the two side blocks with an own
// generator), so the screen can never change the game; the troops' movements use an own animation generator.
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
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr std::int32_t kGroundTitleCentreX = 319;
inline constexpr std::int32_t kGroundTitleY = 10;
inline constexpr std::int32_t kGroundBoxY = 40;
inline constexpr std::array<std::int32_t, 2> kGroundBoxX{1, 378};  // attack box, defence box (the frame picture's x)
inline constexpr std::int32_t kGroundBoxW = 261;
inline constexpr std::int32_t kGroundBoxH = 149;
inline constexpr std::int32_t kGroundHeadingY = 50;
inline constexpr std::int32_t kGroundItemPitch = 11;
inline constexpr std::int32_t kGroundMaxUnits = 40;  // records per side
inline constexpr std::int32_t kGroundStartUnits = 10;
inline constexpr std::int32_t kGroundPassesPerRound = 6;  // a round every 6th pass (about 3 a second)

// The class names, formats and titles as texts of the player's own data (E strings), formatted by the app.
struct GroundTexts {
    std::string title_fight{};             // both sides still fight
    std::string title_attacker_lost{};     // after the fight, the attacker has no troops left
    std::string title_attacker_won{};      // after the fight, the colony changed hands
    std::array<std::string, 2> heading{};  // attack, defence
    std::string combat_format{}, count_format{}, hit_one_format{}, hit_many_format{};  // "%+d ...", "%d %s", "%d ..."
    std::array<std::array<std::string, 4>, 2> class_names{};                           // side, troop class
};

// The facts the texts need; names come from the player's own data.
struct GroundFacts {
    std::string planet_name{};
    std::string race{};  // the attacker's race
    // The race variants of the class names (the original tests a byte of the player record: tank / infantry names).
    std::array<bool, 2> alt_armour_name{};
    std::array<bool, 2> alt_infantry_name{};
};

[[nodiscard]] GroundTexts ground_texts(const formats::StringTable& e_strings, const GroundFacts& facts);

// One item line of a summary box.
struct GroundLine {
    std::string name{};
    std::int32_t value = 0;
};

struct GroundSideArt {
    std::uint8_t colour = 0;  // the empire's colour number 0..7
    bool alt_armour = false;  // the armour picture set of races whose player byte +0x12F is 3
};

struct GroundArt {
    std::shared_ptr<const ColonyScreenArt> colony{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::shared_ptr<const render::Sprite> frame{};  // COLGCBT.LBX 21
    std::optional<formats::PalettePart> frame_palette{};
    // [side][class][state - 1] -> frames; state 1 death, 2 stand, 3 fire, 4 walk, 5 hit (class 0..3)
    std::array<std::array<std::array<std::vector<std::shared_ptr<const render::Sprite>>, 5>, 4>, 2> units{};
    std::vector<std::shared_ptr<const render::Sprite>> explosion{};  // COLONY.LBX 7
    std::array<std::uint8_t, 2> colour{};
};

[[nodiscard]] Expected<std::shared_ptr<const GroundArt>, std::string> load_ground_art(
    Assets& assets, std::shared_ptr<const ColonyScreenArt> colony, const std::array<GroundSideArt, 2>& sides);

// A unit record of the screen (the original's 25 bytes, own layout).
struct GroundUnit {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t frame = 0;
    std::int32_t dy = 0;
    std::uint8_t state = 0;  // 0 free, 1 dying, 2 standing, 3 firing, 4 walking, 5 hit
    std::uint8_t cls = 0xFF;
    bool targeted = false;
    int target = -1;  // index in the other side's array
};

// The model: the replay of the fight and the troops, stepped one timer tick at a time (passes of the original).
class GroundModel {
public:
    GroundModel(const sim::InvasionResult& replay, std::int32_t horizon);

    // One pass of the original's loop (18.2 a second): the troops, then the round when due.
    void pass();
    // Fast forward: every following pass calculates a round until the fight is over.
    void fast_forward() noexcept { fast_ = true; }
    [[nodiscard]] bool fast() const noexcept { return fast_; }
    [[nodiscard]] bool fight_over() const noexcept { return over_; }
    [[nodiscard]] const sim::ground::Block& block(int side) const noexcept {
        return blocks_.at(static_cast<std::size_t>(side));
    }
    [[nodiscard]] const std::vector<GroundUnit>& units(int side) const noexcept {
        return units_.at(static_cast<std::size_t>(side));
    }
    [[nodiscard]] std::int64_t counter() const noexcept { return counter_; }
    // The fight itself needs no help to be checked: the number of rounds and the final blocks.
    [[nodiscard]] int rounds() const noexcept { return rounds_; }
    // The boxes must be drawn again (a class count changed or the fight ended).
    [[nodiscard]] bool summary_changed() const noexcept { return summary_changed_; }
    void summary_drawn() noexcept { summary_changed_ = false; }

private:
    void round();
    void unit_turn(int side, int index);
    void next_action(int side, int index);
    void add_unit(int side, std::uint8_t cls, bool initial);
    [[nodiscard]] int troops_left(int side, int cls) const noexcept;
    [[nodiscard]] int units_alive(int side, int cls) const noexcept;
    void totals_check(int side);
    void sort_units(int side);
    [[nodiscard]] int pick_target(int side);
    [[nodiscard]] static std::int32_t picture_height(int side, int cls) noexcept;

    sim::Rng fight_;
    sim::Rng anim_;
    std::array<sim::ground::Block, 2> blocks_{};
    std::array<std::vector<GroundUnit>, 2> units_{};
    std::int32_t horizon_ = 461;
    std::int64_t counter_ = 0;
    int rounds_ = 0;
    bool fast_ = false;
    bool over_ = false;
    bool summary_changed_ = true;
    std::array<std::array<int, 4>, 2> shown_{};
};

// The y limit of the troops by the colony's buildings (docs/re/ground-combat-screen.md "Top line"); `occupied(cell)`
// says whether a cell of the 6x6 building grid holds a building.
[[nodiscard]] std::int32_t ground_horizon_y(const ColonyScreenArt& colony) noexcept;

// The item lines of a side's summary box from its block: armour, shield, rifle by tech numbers (the name of tech
// number t is entry 83 + t of the name list) and the race bonus lines.
[[nodiscard]] std::vector<GroundLine> ground_item_lines(const sim::ground::Block& block,
                                                        const std::vector<std::string>& tech_names,
                                                        const formats::StringTable& e_strings);

// The static part: backdrop, boxes with headings, item lines, the columns.
void draw_ground_scene(Surface& surface, const GroundArt& art, const GroundTexts& texts, const GroundModel& model,
                       const std::array<std::vector<GroundLine>, 2>& lines);

class GroundScreen final : public Screen {
public:
    // `done` runs when the screen ends (the notice or the next screen of the invasion follows).
    using Done = std::function<Transition()>;
    GroundScreen(std::shared_ptr<const GroundArt> art, GroundTexts texts, std::array<std::vector<GroundLine>, 2> lines,
                 const sim::InvasionResult& replay, Done done);

    [[nodiscard]] std::string_view name() const noexcept override { return "ground-combat"; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void draw(Surface& surface) override;
    [[nodiscard]] const GroundModel& model() const noexcept { return model_; }

private:
    std::shared_ptr<const GroundArt> art_;
    GroundTexts texts_;
    std::array<std::vector<GroundLine>, 2> lines_;
    GroundModel model_;
    Done done_;
    std::int64_t ticks_ = 0;
    std::int64_t passes_done_ = 0;
    bool finished_ = false;
};

}  // namespace openmoo2::ui
