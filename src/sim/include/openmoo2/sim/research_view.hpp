#pragma once
// What the research screen shows (docs/re/research-screen.md): the player's research state as the box reads it and the
// view the box draws from it. Read-only. The rules of research itself (turn step, completion, AI choice) are not here:
// they are ported to sim in #121; this only reads the state. HOOK for #121: build `ResearchState` from the research
// rules' player record instead of from the save (save::to_research_state), the view function stays.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/tech_tree.hpp"

namespace openmoo2::sim {

// Player record fields the research box reads (docs/re/research.md section 1).
struct ResearchState {
    std::array<std::uint8_t, kTechFields> field_state{};  // 0 unavailable, 1 locked, 2 researchable now, 3 done
    std::array<std::uint8_t, kTechApps> app_state{};      // 0 not available, 1 selectable, 3 known
    std::array<std::uint8_t, kTechFields> completions{};  // repeatable fields: completions so far (index = field)
    std::int32_t accumulated = 0;                         // points collected for the current target
    std::uint8_t target_field = 0;
    std::uint8_t target_app = 0;
    bool creative = false;  // the Creative pick: all apps of a researched field are given
};

struct ResearchLine {
    std::uint16_t app = 0;     // the app id; 0 with `placeholder` for a field without a selectable app
    bool placeholder = false;  // the "nothing to pick" line
    bool bright = false;       // drawn in the target colours (see research-screen.md section 3)
};

// One of the eight slots of the box (screen position order).
struct ResearchSlot {
    bool present = false;     // false: the column has no researchable field, only its header is drawn
    std::uint8_t column = 0;  // 1..8
    std::uint8_t field = 0;
    bool repeatable = false;
    std::uint32_t repeat_number = 0;  // repeatable fields: the completion counter + 1 the box shows (Roman numeral)
    std::int32_t remaining = 0;       // research points still needed, never below 0
    bool target = false;              // the slot's field is the current research target
    bool all_lines = false;           // hover brackets on every line (Creative / special field being the target)
    std::vector<ResearchLine> lines{};
};

struct ResearchBoxView {
    std::array<ResearchSlot, kResearchColumns> slots{};
};

// Builds the box's list. `box_mode` true = the box opened from the galaxy map (the current target is listed in its
// column and the completion counters count one higher, as the original bumps them while the box is open); false = the
// advisor dialog (the current target field is skipped, no counter bump). The error names the chain that never ends.
[[nodiscard]] Expected<ResearchBoxView, std::string> research_box_view(const ResearchState& state, const TechTree& tree,
                                                                       bool box_mode = true);

}  // namespace openmoo2::sim
