// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Espionage and sabotage of 1.31 (docs/re/espionage.md, issue #128): spy counts and modes, the yearly contest of every
// empire's spies against the others, technology theft and sabotage, the AI's spy plan and the leaders that hunt spies.
// Pure integer code in the original's arithmetic and order, no I/O, no clock (ADR 0005). The state is the player
// records, the leader records (67 x 59 bytes) and the colony records (0x169 bytes each) as bytes, so everything can be
// compared with original/tools/espionage.py byte for byte. Screens and messages are reported as effects (numbers only).
#include <array>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/economy_rules.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/espionage_rules.hpp"

namespace openmoo2::sim {

inline constexpr int kLeaderCount = kLeaderSlotCount;
inline constexpr int kMaxSpies = 63;

// What the routines report instead of doing it: a technology gained, news items, a building destroyed, messages.
enum class EspEffectKind : std::uint8_t { gain_tech, news, destroy_building, message, message_leader };
struct EspEffect {
    EspEffectKind kind{};
    std::vector<std::int64_t> v{};  // gain_tech: empire, tech; news: the bytes; destroy_building: colony, building;
                                    // message: empire, bytes; message_leader: empire, record bytes
    friend bool operator==(const EspEffect&, const EspEffect&) = default;
};

// Diplomacy state plus what spying adds.
struct EspionageState {
    DiplomacyState dip{};  // the player table, the generator and the diplomacy globals
    RecordTable leaders{kLeaderRecord, kLeaderSlotCount};
    RecordTable colonies{kColonyRecord, 0};
    int colony_count = 0;
    std::array<std::int64_t, std::size_t{2} * kMostEmpires>
        skills{};                         // [2p] attack value, [2p + 1] defence value (s16)
    PerEmpire<std::int64_t> star_stat{};  // the AI starts spying only if > 0
    std::function<bool(int)> blackout;    // leader on a mission at a blacked-out star (injected)
    // The deeds take effect at once (0xE4204, 0x145EA); unset: they are only listed in the effects.
    std::function<void(int empire, int tech)> gain_tech;
    std::function<void(int colony, int building)> destroy_building;
    std::vector<EspEffect> effects{};
};

// The espionage step over an EspionageState.
class Espionage {
public:
    using I = std::int64_t;
    Espionage(EspionageState& state, const EspionageRules& rules, const DiplomacyRules& dip_rules,
              const ResearchRules& research, const EconomyRules& economy)
        : s_(state),
          r_(rules),
          res_(research),
          eco_(economy),
          dip_(state.dip, dip_rules, research),
          tech_(state.dip.core, research) {}

    // spy counts and modes
    [[nodiscard]] I spies(int p, int o) const;
    [[nodiscard]] I mode(int p, int o) const;
    void set_spies(int p, int o, I n);
    void set_mode(int p, int o, I m);
    I add_spy(int p, int o);
    void return_spies(int a, int b);
    void release_lost_contacts();
    // strength values
    [[nodiscard]] static I spy_power(I n);
    [[nodiscard]] I tech_bonus(int p) const;
    [[nodiscard]] I leader_level(int lid) const;
    // false when the model rejects the input (government outside its table)
    bool skills_of(int p, I& attack, I& defence);
    // helpers with the generator
    I weighted_pick(const std::vector<I>& weights);
    void shuffle(std::vector<I>& items);
    // the deeds
    std::pair<bool, int> pick_framed(int a, int v, I tech, int framed);
    void steal_tech(int a, int v, int flag);
    void sabotage(int a, int v, int framed);
    void counter_intel(int me);
    void leader_spy_event(int lid);
    void leader_pass();
    void ai_spies(int p);
    // the step of a turn; false when skills_of rejected an input
    bool turn();

    [[nodiscard]] bool failed() const noexcept { return dip_.failed(); }
    [[nodiscard]] EspionageState& state() noexcept { return s_; }

private:
    // Player record access and small helpers.
    [[nodiscard]] I u8(int p, int off, int o = 0) const { return s_.dip.core.players.u8_of(p, off, o); }
    void set8(int p, int off, int o, I v) { s_.dip.core.players.w8_of(p, off, o, v); }
    [[nodiscard]] int n() const { return s_.dip.core.num_players; }
    [[nodiscard]] I difficulty() const { return s_.dip.core.options.difficulty; }
    I rnd(I v) { return s_.dip.core.rng.rnd(static_cast<std::uint32_t>(v)); }
    [[nodiscard]] I cost_at(I field) const;
    void effect(EspEffectKind kind, std::vector<I> v) { s_.effects.push_back({kind, std::move(v)}); }

    EspionageState& s_;
    const EspionageRules& r_;
    const ResearchRules& res_;
    const EconomyRules& eco_;
    Diplomacy dip_;
    Research tech_;
};

}  // namespace openmoo2::sim
