// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The bag of a run (#2488, docs/design/campaign.md section 6; Remake only): what the player has at the end of a map and
// can take into a later one. Every map that ends fills it, the next map says what it takes (Bring), and what is left
// behind stays in it. A second try at a map begins with the same bag.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/campaign_fleet.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::campaign {

struct BagLeader {
    int number = 0;      // of his record
    int experience = 0;  // his level follows from it
    // General and special skills of the two whom every new game gives others (sim::kLeadersWithDrawnSkills); else none.
    std::array<std::uint32_t, 2> skills{};
    friend bool operator==(const BagLeader&, const BagLeader&) = default;
};
// The completions of a field that never ends.
struct BagLevels {
    int field = 0;
    int count = 0;
    friend bool operator==(const BagLevels&, const BagLevels&) = default;
};
struct Bag {
    std::int64_t money = 0;
    std::vector<int> technologies{};   // ascending, each once
    std::vector<int> fields{};         // of the research, finished ones; the same
    std::vector<BagLevels> levels{};   // by their field, each once
    std::vector<BagLeader> leaders{};  // by their number, each once
    std::vector<sim::FleetShip> ships{}, designs{};
    // On the map only, in the order of the bag.
    std::vector<sim::ShipPass> ship_results{}, design_results{};
    // Places in `ships` + 1, ascending: those that the starting orders of the map took away again at once.
    std::vector<int> gone{};
    // Ships that were given up at the end of the last map, because more than kMostWaiting cannot wait.
    int given_up = 0;
    int missing = 0, command_cost = 0;
    [[nodiscard]] bool empty() const noexcept { return *this == Bag{}; }
    friend bool operator==(const Bag&, const Bag&) = default;
};

// What a technology costs in the research; none = nobody can research it, it only comes from others.
[[nodiscard]] std::optional<std::int64_t> technology_cost(const sim::ResearchRules& rules, int technology);

// One attempt at a map. The bag itself stays whole, even when nobody is marked.
struct LeaderChoice {
    struct Row {
        BagLeader leader{};
        std::size_t kind = 0;
        bool available = false, marked = false;
        int ship = -1;  // a ship and its officer share one mark
    };
    // The leaders, those with the most experience first, then the ships without an officer: warships, larger ones and
    // better crews first.
    std::vector<Row> rows{};
    int limit = 0;
    std::array<int, 2> places{};
    std::vector<sim::FleetShip> ships{};
    int ship_limit = 0;
    [[nodiscard]] int ship_count() const;
    [[nodiscard]] std::array<int, 2> counts() const;
    [[nodiscard]] std::vector<int> marked() const;
    // False when there is no place for this leader.
    bool toggle(std::size_t index);
};

// Ask only when eligible ships or leaders compete for places.
[[nodiscard]] std::optional<LeaderChoice> leader_choice(const sim::TurnState& game, const sim::TurnRules& rules,
                                                        const sim::Mission& mission, const Bag& bag, const Bring& bring,
                                                        Level level);

// The beginning of a map: takes out of the bag what the map says and gives it to the human as orders of the campaign.
// `step` gets the orders for the journal. Of the leaders those with the most experience come first. What finds no place
// stays in the bag. When `marked` is given only those records may come, even if places stay empty.
// The result is what has come along; what the new game gives anyway is not named.
[[nodiscard]] Bag bring_along(sim::TurnState& game, const sim::TurnRules& rules, const sim::Mission& mission,
                              sim::MissionState& state, const Bag& bag, const Bring& bring, Level level,
                              sim::MissionStep& step, const std::vector<int>* marked = nullptr);

// Install plans after the starting technologies have settled.
void bring_plans(Bag& along, const Bag& bag, const Bring& bring, sim::TurnState& game, const sim::TurnRules& rules,
                 int who, sim::MissionStep& step);
// Whether a map on some way from this station on takes ships at this level, or designs.
[[nodiscard]] bool fleet_ahead(const Campaign& campaign, std::string_view station, Level level, bool designs = false);
// One map behind a station, as far as it decides what can ever come into it (#3017).
struct LaterMap {
    bool leaders = false, ships = false, designs = false;  // designs only with tactical battles
    int max_hull = -1;
    bool officer_alone = false;   // it takes leaders, no ships, and no map behind it takes ships
    std::vector<int> reserved{};  // leaders who are kept for its story
    std::vector<int> locked{};    // technologies that are locked at its start, ascending
};
// What some map behind this station takes at this level, the station itself not counted: what waits now has a chance.
struct TakenBehind {
    bool leaders = false, ships = false, designs = false;
    // The largest hull that one of them takes, and one that takes leaders, too; -1 = none (#2886).
    int hull = 5, officer_hull = 5;
    // One of them takes leaders when no map takes ships any more: an officer goes there without his ship.
    bool officer_alone = false;
    bool money = false, technologies = false;
    // Those maps one by one, and the rules that name the parts of a ship; none = only what stands above counts.
    std::vector<LaterMap> maps{};
    std::shared_ptr<const sim::TurnRules> rules{};
    // Whether one of them can take this ship. Its officer comes along with it or not at all.
    [[nodiscard]] bool takes(const sim::FleetShip& ship) const;
    // Whether one of them can take these plans.
    [[nodiscard]] bool takes_design(const sim::FleetShip& design) const;
    // The leader with this number, when he has no ship.
    [[nodiscard]] bool takes_leader(int number) const;
    // The officer of the ship, who waits with it: he goes on alone only when no map takes ships any more.
    [[nodiscard]] bool takes_officer(const sim::FleetShip& ship) const;
};
// Without rules the parts of a ship and what research would cost are not looked at.
[[nodiscard]] TakenBehind taken_behind(const Campaign& campaign, std::string_view station, Level level,
                                       std::shared_ptr<const sim::TurnRules> rules = {});

// Behind set_knowledge(): a technology that the map takes away again at once (`lacks`, #2502) has not come along, nor
// has its field, which is open again. The bag of the run still has both for a later map.
void drop_lost(const sim::TurnState& game, int empire, Bag& along);

// Track hires and dismissals while a leader waits. Remember whether the Guardian's officer came along.
void watch_leaders(sim::TurnState& game, int empire, const Bag& bag, const Bag& along);

// The end of a map: what stayed in the bag when it began, and what the empire has now. A leader who was hired anew
// keeps the higher experience of the two. One who died in our service or was let go is gone. `rules`: to tell the
// designs a new game begins with from those of the player, which go first; null = all count as the player's.
// A bit for each leader who serves the empire now.
[[nodiscard]] std::array<std::uint32_t, sim::kLeaderWords> serving_leaders(const sim::TurnState& game, int empire);
[[nodiscard]] Bag bag_after(const Bag& bag, const Bag& along, const sim::TurnState& game, int empire, bool ships = true,
                            bool designs = true, const sim::DesignRules* rules = nullptr);

// ---- lines of the save ----

inline constexpr std::string_view kBagWord = "bag";      // of the run: "bag money 250", "bag leader 12 340" ...
inline constexpr std::string_view kAlongWord = "along";  // of the map: what has come along into it
[[nodiscard]] std::vector<std::string> bag_lines(std::string_view word, const Bag& bag);
// Reads one such line, whatever its first word; false = it is not valid, or what it names is there already.
[[nodiscard]] bool read_bag_line(std::string_view line, Bag& bag);
// What has come along, out of the lines of a map; the other lines are passed over.
[[nodiscard]] Expected<Bag, std::string> parse_along(std::span<const std::string> lines, const Bag* before = nullptr);

}  // namespace openmoo2::campaign
