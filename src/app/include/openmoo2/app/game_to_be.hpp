// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A new game for people at several computers that has not been made yet (#2877, docs/design/network-step-5.md): how
// many people it has, and what each has chosen. Everybody chooses race, name and banner at their own computer, so the
// galaxy is made when all have done that. The computer that decides holds it and checks every choice, its own ones,
// too.
//
// A seat has a number that stays the same until the game is made. Then the people are its first empires, in the order
// of these numbers.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/custom_race.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/race_rules.hpp"

namespace openmoo2::app {

// How the lines of the numbers that mods change in the tables of the races begin (rule_changes.hpp).
inline constexpr std::string_view kRaceTables = "race.";

class GameToBe {
public:
    // Makes the game with these people and puts it into the session, as start_new_game(); its first screen comes back.
    using Made = Expected<std::unique_ptr<ui::Screen>, std::string>;
    using Make = std::function<Made(std::span<const NewGameChoices>)>;
    // What a choice is measured by: the rules the game will have.
    struct Measure {
        sim::RaceRules costs{};
        sim::RaceLimits limits{};
        std::vector<sim::PickBlock> races{};      // the picks of the premade races
        std::vector<std::string> race_changes{};  // the lines of `costs` that the mods of the game have changed
    };
    // What came of a choice. Only `taken` changes something.
    enum class Verdict : std::uint8_t {
        taken,
        race_gone,    // somebody else has this race
        banner_gone,  // or this banner
        impossible,   // no new game could have it
        no_seat,
    };
    static constexpr std::size_t kLeastSeats = 2;

    // With two seats, the first of which is that of the person at the computer that decides.
    GameToBe(const sim::NewGameSettings& settings, Measure measure, Make make);

    [[nodiscard]] const sim::NewGameSettings& settings() const noexcept { return settings_; }
    [[nodiscard]] const Measure& measure() const noexcept { return measure_; }
    [[nodiscard]] bool has(int seat) const noexcept;
    [[nodiscard]] std::vector<sim::PlayerId> seats() const;
    // Null = nothing chosen yet, or no such seat.
    [[nodiscard]] const NewGameChoices* choice(sim::PlayerId seat) const noexcept;
    [[nodiscard]] bool all_chosen() const noexcept;
    // What everybody but this seat has chosen.
    [[nodiscard]] std::vector<NewGameChoices> others(sim::PlayerId seat) const;
    // How many computer players the game will have at most; with a random number nobody is told (#705).
    [[nodiscard]] int computers() const noexcept;

    // One more seat in the place of a computer player; nothing = there is none to take.
    std::optional<sim::PlayerId> add();
    [[nodiscard]] bool can_add() const noexcept;
    // A computer player in the place of a seat. Not the first one, and two people stay.
    bool remove(sim::PlayerId seat);
    [[nodiscard]] bool can_remove(sim::PlayerId seat) const noexcept;

    // The choice of the person on this seat, as often as they like until the game is made.
    Verdict choose(sim::PlayerId seat, const NewGameChoices& choice);
    // Somebody else gets the seat: nothing is chosen.
    void forget(sim::PlayerId seat);

    // By number of the seat: the empire it will be.
    [[nodiscard]] std::map<sim::PlayerId, sim::PlayerId> empires() const;
    // Everybody has chosen.
    [[nodiscard]] Made make() const;

private:
    [[nodiscard]] bool possible(const NewGameChoices& choice) const;
    [[nodiscard]] std::size_t most_seats() const noexcept;
    sim::NewGameSettings settings_;
    Measure measure_;
    Make make_;
    std::map<sim::PlayerId, std::optional<NewGameChoices>> seats_{};
};

}  // namespace openmoo2::app
