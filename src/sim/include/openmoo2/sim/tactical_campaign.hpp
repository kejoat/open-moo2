// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A tactical battle of the campaign (docs/re/tactical-ai.md section 13, issue #187): the set-up of the battle state
// from the campaign tables (the original's combat routine before its round loop: ship and colony records, orbital
// bases, special devices, the defender's net, the "no battle" shortcut, the deployment), the end of combat (the records
// written back to the campaign ships, destroyed, captured and retreated ships, officers, relations, the colony) and the
// whole battle with AUTO for both sides (set-up, TacticalBattle::play, end) that the turn uses when no screen plays it.
//
// Pure integer code in the original's order on the original's record layout, no I/O (ADR 0005). Routines of other
// areas are functions of TacticalCampaignEnv; screen texts (the planet and base names) are hooks too.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/colony_attack.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/tactical_rules.hpp"

namespace openmoo2::sim {

// A default that gives an object back is a named function, not a lambda: in a debug build of MSVC the lambda of such a
// default gave nothing back (seen 2026-12-25 with base_name; taken for a mix-up with a lambda of another file).
[[nodiscard]] inline std::string no_text(int /*number*/) {
    return {};
}

// Routines of other areas the set-up and the end call (the turn wires them; the defaults do nothing).
struct TacticalCampaignEnv {
    std::function<bool(int x, int y)> in_nebula = [](int, int) { return false; };
    // fix.galaxy.nebula_mark: the mark in the star's record says whether the battle is in a nebula, not in_nebula.
    bool nebula_by_star_mark = false;
    std::function<void(int ship)> remove_ship = [](int) {};       // a destroyed campaign ship
    std::function<void(int leader)> officer_pool = [](int) {};    // an officer goes back to the hire pool
    std::function<void(int leader)> officer_remove = [](int) {};  // an officer leaves the game
    std::function<void(int player, int leader, int amount)> experience = [](int, int, int) {};
    std::function<void(int amount, int a, int b, int kind, int star, int flag)> relations = [](int, int, int, int, int,
                                                                                               int) {};
    // the biological weapon penalty (0x4B11E), a lost defence building with the colony recalculation (0x145EA) and
    // colony destruction (0xDCDAC): ColonyLoss in the turn; stand-ins: the monster state, the Antaran counters
    std::function<void(int attacker, int star, int amount)> bio_penalty = [](int, int, int) {};
    std::function<void(int colony, int kind)> building_lost = [](int, int) {};
    std::function<void(int colony)> destroy_colony = [](int) {};
    std::function<void(int side, int x, int other)> monster = [](int, int, int) {};
    std::function<void(int hull, bool defence)> antaran = [](int, bool) {};
    // texts of the screen: the planet slot's name and an orbital base's name (kind 6..8); empty by default
    std::function<std::string(int planet)> planet_name = no_text;
    std::function<std::string(int kind)> base_name = no_text;
};

// Sets the two text hooks from lists of the player's own texts: `planets` by planet slot, `bases` by kind - 6. A slot
// or kind outside the lists gives an empty text. The lists must outlive the hooks' env.
void set_screen_texts(TacticalCampaignEnv& hooks, const std::vector<std::string>& planets,
                      const std::vector<std::string>& bases);

// What the rules read besides the tables.
struct TacticalCampaign {
    const CombatRules* combat = nullptr;
    const TacticalRules* tactical = nullptr;
    const DesignRules* design = nullptr;
    const TacticalSetupRules* setup = nullptr;
    int num_stars = 0;
    int num_players = 0;
    int viewer = 0;        // the current player: the deployment and the first view depend on it
    int tactical_off = 0;  // the "Tactical Combat off" byte (0 here; kept in the state)
    int stardate = 0;
    std::array<int, 9> home_ships{};  // the extra star's ships by hull class (classes 0..4 fight)
    TacticalSettings settings{};
    EffectPictures pictures{};
    TacticalOptions options{};
    bool story_map = false;
};

// The battle state at the head of the round loop and what the end needs.
struct TacticalSetup {
    TacticalState state;
    int result = 0;              // the result so far: 1 (no defender), -1 (the net), else the winner check
    bool screen = true;          // false: decided before the screen (the shortcut, or the net destroyed every ship)
    int population = 0;          // the colony's population at the start (the end subtracts the population left)
    std::vector<int> attackers;  // the fleets sorted by hull class as the original sorts its arguments in place
    std::vector<int> defenders;
    std::string unsupported;  // a path that is not ported (network play, a monster's control step): nothing was changed
    std::string fault;        // the end of combat met a state the original never leaves (a loop guard ended it)
    ColonyHits colony_hits;   // who applies the hits that strike the colony during the battle (the turn sets it)
};

// The set-up of the original's combat routine (0x47939 up to its round loop) from the campaign tables. The tables are
// only read; the random state is the tables' (the net draws), it moves into the state.
[[nodiscard]] TacticalSetup tactical_setup(const EconomyState& tables, const BattleFight& fight,
                                           const TacticalCampaign& campaign, const TacticalCampaignEnv& env);

// The combat record of one campaign ship (0x4954A), as a battle starts with it: a table with one record.
[[nodiscard]] RecordTable campaign_ship_record(const EconomyState& tables, int ship, const TacticalCampaign& campaign);

// The bombardment of a beaten colony with Tactical Combat on (0x42781): the fleet's warships fire ten volleys at the
// planet; the record (attacker and colony given) gets the bomb and biological hits, which the caller applies. Changes
// the random state and takes defences the colony still has. Returns "" or the path that is not ported (no change).
[[nodiscard]] std::string tactical_bombardment(EconomyState& tables, const std::vector<int>& fleet, BombRecord& rec,
                                               const TacticalCampaign& campaign, const TacticalCampaignEnv& env);

// The end of combat (after the round loop, 0x4B184 and what follows it): the state's campaign tables and random state
// move back into `tables`, the records are written back, the officers, relations and the colony are updated. Returns
// the routine's result (666, nobody left, becomes 0).
int tactical_end_of_combat(EconomyState& tables, TacticalSetup& setup, const BattleFight& fight, int result,
                           const TacticalCampaign& campaign, const TacticalCampaignEnv& env);

// A whole battle with AUTO for both sides: set-up, TacticalBattle::play, end. Nothing when the battle reaches a path
// that is not ported (TacticalBattle::unsupported(), the set-up's unsupported): then the tables are unchanged and the
// reason is in `why`.
[[nodiscard]] std::optional<int> campaign_tactical_battle(EconomyState& tables, const BattleFight& fight,
                                                          const TacticalCampaign& campaign,
                                                          const TacticalCampaignEnv& env, std::string* why = nullptr);

}  // namespace openmoo2::sim
