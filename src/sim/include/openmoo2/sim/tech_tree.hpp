// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The technologies as a tree (#305, docs/design/encyclopedia.md): the eight branches of the research box, each a chain
// of fields with their applications, and what one empire has of them. Read-only, pure; it reads the player's own record
// only, nothing of another empire.
#include <array>
#include <cstdint>
#include <vector>

#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/research_rules.hpp"

namespace openmoo2::sim {

// How the research tree shows a technology.
enum class TreeAppState : std::uint8_t {
    open,         // not yet obtained, the field not finished
    known,        // the empire has it
    researching,  // the running project gives it
    passed_over,  // the field is finished without it: it comes only from others now
    never,        // research never gives it to this empire: its race, its government or the choices of the game (#1237)
    locked,       // a campaign has locked it on this map (#2502)
};
// One technology of a field.
struct TreeApp {
    int app = 0;
    TreeAppState state = TreeAppState::open;
    friend bool operator==(const TreeApp&, const TreeApp&) = default;
};
// One field of a column.
struct TreeStep {
    int field = 0;
    std::int32_t cost = 0;  // research points; a repeatable field: the next level
    bool repeatable = false;
    int completions = 0;    // how often a repeatable field was finished
    bool finished = false;  // never set for a repeatable field
    bool target = false;    // the running project
    std::vector<TreeApp> apps{};
    friend bool operator==(const TreeStep&, const TreeStep&) = default;
};

// The branches in the order of the research box's places. Without `state` (no game open) every field is open.
[[nodiscard]] std::array<std::vector<TreeStep>, kResearchColumns> tech_tree(const ResearchRules& rules,
                                                                            const ResearchState* state, int player);

// How far one empire is from a technology (#2418): it has it, from wherever; or its field can be researched now or was
// finished; or not even that. The advanced forms of government are never called future: everybody knows of them.
enum class TechReach : std::uint8_t { have, reachable, future };
[[nodiscard]] TechReach tech_reach(const ResearchRules& rules, const ResearchState& state, int player, int app);

// Whether locks alone keep this branch from going on (#2502): something in it is locked and nothing is open.
[[nodiscard]] bool held_by_locks(const std::vector<TreeStep>& branch) noexcept;

}  // namespace openmoo2::sim
