#pragma once
// Research system of 1.31 (docs/re/research.md, issue #121): cost and breakthrough chance of a field, the turn step of
// one player, completing fields and gaining techs, the AI's choice of the next target and the list the human choice
// dialog offers. Pure integer code in the original's arithmetic and order (`/` is C division, truncating toward zero),
// no I/O and no clock (ADR 0005). The state is the player record of the original's layout as bytes (record_table.hpp),
// so every field can be compared with the model (original/tools/research.py) byte for byte. A field is one research
// slot (ids 0..82), an app one concrete technology (ids 0..211); texts never appear, only ids.
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/research_rules.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

// Game-wide switches the research code reads.
struct ResearchOptions {
    int tactical_combat_off = 0;  // only apps with the flag are available
    int invader_attacks = 0;      // race 13 attacks option: app 0x34 only available when set
    int civilization_level = 0;   // 0 pre-warp, 1 average, 2 advanced
    int difficulty = 0;           // 0 Tutor .. 4 Impossible
    std::int64_t stardate_x10 = 35000;
};

// Side effects of gaining techs that are not changes of the player record (the callers that own the colonies and the
// ship design lists handle them). `value` is the app or field id (0 when the kind has none).
enum class ResearchEffectKind : std::uint8_t {
    recalc_design_lists,
    all_colonies_update,
    recalc_colonies,
    extra_recalc
};
struct ResearchEffect {
    ResearchEffectKind kind{};
    int player = 0;
    int value = 0;
    friend bool operator==(const ResearchEffect&, const ResearchEffect&) = default;
};

struct ResearchState {
    RecordTable players{kPlayerRecord, kPlayerSlotCount};
    int num_players = 0;
    ResearchOptions options{};
    Rng rng{};
    std::vector<ResearchEffect> effects{};
};

class Research {
public:
    Research(ResearchState& state, const ResearchRules& rules) : s_(state), r_(rules) {}

    // ---- cost, chance, estimates (docs/re/research.md section 3.1) ----
    // Cost of a field (0 for a field <= 0); a repeatable field costs `hyper_step` more per completion so far.
    [[nodiscard]] int field_cost(int player, int field) const;
    // Percent chance 0..100 of completing from the points `acc` collected including this turn; 0 when they do not
    // exceed the cost. (A wrapped 32-bit product can make the original's result negative; that is kept.)
    [[nodiscard]] static int breakthrough_chance(std::int64_t acc, std::int64_t cost) noexcept;
    // Turns shown for the current target: -1 never, 0 already done; nullopt when the original would not terminate
    // within `limit` steps.
    [[nodiscard]] std::optional<int> turns_until(int player, std::int64_t limit = 1'000'000) const;
    // Statistic stored at player +0x224: cost of the known techs.
    [[nodiscard]] int known_cost(int player) const;
    // Can the player still obtain app `app` (trade, steal, gift)?
    [[nodiscard]] bool may_get(int player, int app) const;

    // ---- completing fields and gaining techs (section 3.2, 3.3); false = the original would not terminate ----
    // Completes field `f` (unless `keep` and nothing was counted yet) and moves on along the chain while the new
    // current field has no selectable app and is below 0x4B.
    [[nodiscard]] bool advance_chain(int player, int f, int keep);
    // Uncreative race: when field `f` has no selectable app left, one hidden app of it becomes selectable (one draw per
    // hidden candidate).
    void reveal_app(int player, int f);
    // An app becomes known (research, trade, theft, gifts, events); keeps the research target consistent.
    [[nodiscard]] bool gain_app(int player, int app);
    // A field is researched: repeatable fields only count up, others complete and give the target app (or every
    // selectable app for Creative players and the special fields).
    [[nodiscard]] bool complete_field(int player, int f, int every);
    // One turn of research of one player: collects the points and draws once when a target is set. nullopt = the
    // original would not terminate; otherwise true on a breakthrough.
    [[nodiscard]] std::optional<bool> check_breakthrough(int player);

private:
    void set_u8(int p, int off, int v) { s_.players.w8(p, off, v); }
    [[nodiscard]] bool is_special_field(int f) const;
    void effect(ResearchEffectKind kind, int player, int value) { s_.effects.push_back({kind, player, value}); }
    [[nodiscard]] int u8(int p, int off) const { return s_.players.u8(p, off); }
    [[nodiscard]] int field_state(int p, int f) const { return s_.players.u8(p, 0xC4 + f); }
    [[nodiscard]] int app_state(int p, int a) const { return s_.players.u8(p, 0x117 + a); }
    [[nodiscard]] int research_total(int p) const { return s_.players.i16(p, 0xAC); }
    [[nodiscard]] int accumulated(int p) const { return static_cast<std::int32_t>(s_.players.u32(p, 0x1EB)); }

    ResearchState& s_;
    const ResearchRules& r_;
};

}  // namespace openmoo2::sim
