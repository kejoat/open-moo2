// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What happens on the ground combat screen, pass by pass (issue #229, docs/re/ground-combat-screen.md section 5): the
// fight replayed round by round from the generator state before it, and the troops of both sides walking, firing and
// dying around it. One pass = one tick of the original's 18.2 Hz timer. The model is a port of the original's logic
// slot for slot and draw for draw.
//
// The troops draw from the fight's own generator, as in the original, which puts the state of the pass start back after
// drawing. That generator is a copy: nothing here reaches the game.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/sim/colony_attack.hpp"
#include "openmoo2/sim/ground.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kGroundSlots = 40;  // unit records per side
inline constexpr int kGroundStartUnits = 10;
inline constexpr int kGroundPassesPerRound = 6;  // a round every 6th pass (about 3 a second)
inline constexpr int kGroundNoClass = -1;

enum class UnitState : std::uint8_t { none = 0, dying, standing, firing, walking, hit };

// Size and frame count of a unit's picture. The model decides with them, so they are constants of the original's
// pictures; the data test checks them against the player's files.
struct GroundAnim {
    std::int32_t w = 0;
    std::int32_t h = 0;
    std::int32_t frames = 0;
};
// `alt_armour`: the defender's other armour pictures (player byte +0x12F is 3).
[[nodiscard]] GroundAnim ground_anim(int side, UnitState state, int cls, bool alt_armour) noexcept;

// A unit record (the original's 25 bytes, own layout). Free slots keep their old values: some are read again.
struct GroundUnit {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t dy = 0;
    std::int32_t frame = 0;
    std::int32_t beam = 0;  // passes since the shot began
    UnitState state = UnitState::none;
    std::int8_t cls = 0;
    std::uint8_t side = 0;
    bool targeted = false;
    std::int32_t target = -1;  // slot of the other side; it stays with the slot when the records are sorted
    std::optional<audio::Effect> beam_sound{};  // of the running shot
    bool walk_sound = false;                    // the engine of a walking armour unit sounds
};

struct GroundBeam {
    render::Point from{};
    render::Point to{};
    std::uint8_t rifle = 0;  // technology number of the side's rifle
    std::uint32_t seed = 0;  // generator state the flicker of the beam is drawn from
};
struct BeamPixel {
    render::Point at{};
    std::uint8_t colour = 0;
};
// The pixels of a beam inside the picture of `width` columns.
[[nodiscard]] std::vector<BeamPixel> ground_beam_pixels(const GroundBeam& beam, std::int32_t width = 640);

// A shot: where it starts and ends, and how many passes it is old. The beam is a part of this line.
struct GroundShot {
    render::Point muzzle{};
    render::Point aim{};
    std::int32_t passes = 0;
    std::uint8_t rifle = 0;
    std::uint32_t seed = 0;
};
[[nodiscard]] GroundBeam ground_beam(const GroundShot& shot);

// One picture of a pass, in drawing order.
struct GroundDraw {
    enum class Kind : std::uint8_t { unit, beam, explosion };
    Kind kind = Kind::unit;
    render::Point at{};     // top left corner (unit, explosion)
    std::uint8_t side = 0;  // an explosion has the side of the one who fell
    std::int8_t cls = 0;
    UnitState state = UnitState::none;
    std::int32_t frame = 0;
    GroundShot shot{};
};

class GroundModel {
public:
    struct Setup {
        std::int32_t horizon = 381;  // y the troops stay below (ground_horizon_y)
        bool alt_armour = false;     // the defender's armour pictures
        std::int16_t counter = 0;    // the pass counter when the screen opens (the original does not reset it here)
    };
    // Places the first troops and does the pass that is drawn before the screen fades in.
    GroundModel(const sim::InvasionResult& replay, const Setup& setup);

    void pass();
    // Every round still missing is calculated in the next pass.
    void fast_forward() noexcept { fast_ = true; }
    [[nodiscard]] bool fast() const noexcept { return fast_; }
    [[nodiscard]] bool fight_over() const noexcept { return blocks_[0][0x16] >= 4 || blocks_[1][0x16] >= 4; }
    [[nodiscard]] int rounds() const noexcept { return rounds_; }
    [[nodiscard]] std::int16_t counter() const noexcept { return counter_; }
    [[nodiscard]] std::uint32_t generator() const noexcept { return rng_.seed(); }
    [[nodiscard]] const sim::ground::Block& block(int side) const noexcept {
        return blocks_[static_cast<std::size_t>(side)];
    }

    // ---- the picture of the last pass ----
    // The side blocks the summary boxes show: the boxes are only drawn again when a soldier falls or the fight ends.
    [[nodiscard]] const sim::ground::Block& shown(int side) const noexcept {
        return shown_[static_cast<std::size_t>(side)];
    }
    [[nodiscard]] bool end_title() const noexcept { return end_title_; }
    [[nodiscard]] const std::vector<GroundDraw>& picture() const noexcept { return picture_; }
    [[nodiscard]] const std::vector<audio::EffectOrder>& sounds() const noexcept { return sounds_; }
    [[nodiscard]] const std::array<GroundUnit, kGroundSlots>& units(int side) const noexcept {
        return units_[static_cast<std::size_t>(side)];
    }

private:
    struct Explosion {
        render::Point at{};
        std::int32_t frame = 0;
        std::uint8_t side = 0;
    };
    using Units = std::array<GroundUnit, kGroundSlots>;

    [[nodiscard]] Units& of(int side) noexcept { return units_[static_cast<std::size_t>(side)]; }
    [[nodiscard]] GroundAnim anim(const GroundUnit& u) const noexcept {
        return ground_anim(u.side, u.state, u.cls, setup_.alt_armour);
    }
    [[nodiscard]] std::int32_t draw(std::uint32_t n) noexcept { return static_cast<std::int32_t>(rng_.rnd(n)); }
    [[nodiscard]] int next_class(int side) const noexcept;
    [[nodiscard]] int free_slots(int side) const noexcept;
    [[nodiscard]] GroundUnit& free_unit(int side) noexcept;
    void place_first(int side);
    void reinforce(int side);
    void sort(int side);
    void beaten_classes_die();
    void take_hits(GroundUnit& u, std::size_t slot);
    void unit_turn(int side, std::size_t slot);
    void choose_target(GroundUnit& u, std::size_t slot);
    void add_beam(const GroundUnit& u);
    void shot_sounds(GroundUnit& u);
    void next_action(GroundUnit& u);
    void keep_on_field(GroundUnit& u);
    void stop_walk_sound(GroundUnit& u);
    void step(GroundUnit& u) const noexcept;
    void pair_the_dying();
    void explosions();
    void draw_pass();

    Setup setup_;
    sim::Rng rng_;
    std::array<sim::ground::Block, 2> blocks_{};
    std::array<sim::ground::Block, 2> shown_{};
    std::array<Units, 2> units_{};
    std::vector<Explosion> explosions_{};
    std::vector<GroundDraw> picture_{};
    std::vector<audio::EffectOrder> sounds_{};
    std::int16_t counter_ = 0;
    int rounds_ = 0;
    bool started_ = false;
    bool fast_ = false;
    bool redraw_ = true;
    bool end_title_ = false;
};

}  // namespace openmoo2::ui
