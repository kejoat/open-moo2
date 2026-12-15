#pragma once
// From a parsed save to the research state the research screen reads (docs/re/research.md section 1, docs/re/formats/
// save.md "Player element"). Only reads. HOOK for #121: the research rules own this state once they are ported; the
// screen then gets it from there.
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/research_view.hpp"

namespace openmoo2::save {

// Offsets inside the player record (raw bytes).
inline constexpr std::size_t kPlayerFieldStateOffset = 0xC4;  // u8[83]: 0 unavailable, 1 locked, 2 researchable, 3 done
inline constexpr std::size_t kPlayerAppStateOffset = 0x117;   // u8[212]: 0 not available, 1 selectable, 3 known
inline constexpr std::size_t kPlayerCompletionsOffset = 0x1D1;     // u8[83], indexed by field (repeatable fields only)
inline constexpr std::size_t kPlayerResearchTargetOffset = 0x321;  // u8 target field, then u8 target app
inline constexpr std::size_t kPlayerCreativeOffset = 0x8B5;        // u8: 1 = Creative pick

// The research state of player `player`. Fails (count_out_of_range, with the offset) for a player outside the table,
// a state byte above 3, a target field above 82 or a target app above 211.
[[nodiscard]] Expected<sim::ResearchState, SaveError> to_research_state(const SaveFile& save, std::size_t player,
                                                                        std::string_view name = "<save>");

}  // namespace openmoo2::save
