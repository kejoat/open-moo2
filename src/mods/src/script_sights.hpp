// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the rule script of a mod asks about single stars, planets, colonies, ships, designs, leaders and people on their
// way (#2951, docs/design/scripting.md section 12; not part of the public interface). Only questions: nothing here
// changes the game, and every answer is a plain value. Stars have their number from 1, planets their place at the star;
// fleets, ships and leaders are counted from 1 in lists that always have the same order. No number of a record gets
// out. What is not there is nil, false or 0, never a fault: only an empire the game does not have is one.
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/scripting/campaign_api.hpp"
#include "openmoo2/sim/settlers.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::mods {

// Answers out of the records of a game between two orders. The lists are made at the first question about them and kept
// until forget(), for all scripts of a turn together: a script may ask thousands of times.
class Sights {
public:
    Sights(const sim::TurnState& game, const sim::TurnRules& rules) : game_(game), rules_(rules) {}

    // Only for functions with scripting::is_sight(); the arguments have been checked against the list. The error is a
    // sentence for the author.
    [[nodiscard]] Expected<scripting::Value, std::string> ask(scripting::Function question,
                                                              std::span<const scripting::Value> args);
    // An order has changed the game.
    void forget();

private:
    struct Ship {
        int record = 0;
        int star = 0;  // from 1, 0 = between two stars
        int to = 0;    // from 1, 0 = it stays
        int turns = 0;
        int x = 0, y = 0;
        std::size_t fleet = 0;  // place in the list of fleets, from 1
    };
    struct Fleet {
        int star = 0, to = 0, turns = 0;
        std::int64_t ships = 0, armed = 0, settlers = 0, transports = 0;
    };
    struct Leader {
        int record = 0;
        int level = 0;
        bool governs = false;
    };
    struct StarSum {
        std::int64_t colonies = 0;
        std::int64_t armed = 0;
        bool guarded = false;
        std::array<std::int64_t, sim::kMostEmpires + 1> ships{};  // in orbit, 0 = of no empire
    };
    // One list for each empire, and at place 0 what belongs to none.
    template <class T>
    using Lists = std::array<std::vector<T>, sim::kMostEmpires + 1>;

    [[nodiscard]] scripting::Value star(int number, std::string_view what);
    [[nodiscard]] scripting::Value planet(int record, std::string_view what) const;
    [[nodiscard]] scripting::Value special(int record) const;
    [[nodiscard]] scripting::Value of_colony(scripting::Function question, int planet,
                                             std::span<const scripting::Value> args);
    [[nodiscard]] scripting::Value fleet(const Fleet* f, std::string_view what) const;
    [[nodiscard]] scripting::Value ship(const Ship* s, int empire, std::string_view what) const;
    [[nodiscard]] scripting::Value leader(const Leader* l, int empire, std::string_view what);
    [[nodiscard]] scripting::Value traveller(const sim::SettlerGroup* g, std::string_view what) const;
    [[nodiscard]] scripting::Value between(int who, int whom, std::string_view what) const;

    void need_ships();
    void need_leaders();
    void need_star_sums();
    void need_travellers();
    [[nodiscard]] int colony_on(int planet) const;  // outposts included, -1 none
    [[nodiscard]] int newest_design(int ship) const;
    [[nodiscard]] bool ship_armed(int ship) const;
    [[nodiscard]] bool is_star(int number) const noexcept { return number >= 1 && number <= game_.num_stars; }

    const sim::TurnState& game_;
    const sim::TurnRules& rules_;
    bool ships_known_ = false, leaders_known_ = false, sums_known_ = false, travellers_known_ = false;
    Lists<Ship> ships_{};
    Lists<Fleet> fleets_{};
    Lists<Leader> leaders_{};
    Lists<sim::SettlerGroup> travellers_{};
    std::vector<StarSum> sums_{};   // by star
    std::vector<int> owners_{};     // by star, -1 nobody
    std::vector<int> most_people_;  // by planet
};

// The same questions without a game, for the trial of openmoo2-tool mod check: a small galaxy, or the largest there can
// be, so that the trial finds what would be too much work there. Places without a planet, outposts and lists without an
// entry come, too: whoever does not look for nil hears of it.
[[nodiscard]] Expected<scripting::Value, std::string> made_up_sight(scripting::Function question,
                                                                    std::span<const scripting::Value> args, bool large,
                                                                    int empires);

}  // namespace openmoo2::mods
