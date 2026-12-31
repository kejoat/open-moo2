// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of diplomacy, built from data/rules/<set>/diplomacy.rules (docs/re/diplomacy.md,
// docs/tools/rule-tables.md). Plain data, no I/O; see research_rules.hpp for the pattern. The personality value is the
// AI's personality byte 0..5; 6 stands in for 4 while a pair is "provoked", 7 is unused.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2::sim {

// opt.diplomacy.small_technologies_less: below this part (one fourth) of the middle one an empire could begin to
// research a technology is a small one, and then it counts this part for the mood.
inline constexpr int kSmallTechnologyShare = 4;

inline constexpr int kPersonalityValues = 8;
inline constexpr int kDipRaces = 14;

// Numbers of the diplomacy personalities (diplomacy.*).
struct DiplomacyRules {
    std::array<std::int32_t, kPersonalityValues> relation_bias{};
    std::array<std::int32_t, kPersonalityValues> threat_bias{};
    std::array<std::int32_t, kPersonalityValues> threat_cap{};    // divisor of the refusal pressure the AI asks with
    std::array<std::int32_t, kPersonalityValues> offer_chance{};  // percent
    // Percent: a computer empire asks a person for something although a treaty still protects him.
    std::array<std::int32_t, kPersonalityValues> ask_despite_bond_pct{};
    std::array<std::int32_t, kPersonalityValues> ask_bias{};
    std::array<std::int32_t, kPersonalityValues> bond_turns{};  // treaty protection unit in turns
    // Percent, by the personality byte 0..5: how it takes the end of a treaty (war, or the end of the pact).
    std::array<std::int32_t, kPersonalityValues> treaty_end_pct{};
    std::array<std::int32_t, kDipRaces * kDipRaces> race_attitude{};  // [race of holder * 14 + race of other]
    std::array<std::int32_t, 6> wish_start{};                         // by personality 0..5

    // Set per game, not read from files (rule_fixes.hpp).
    bool fix_relation_overflow = false;    // fix.diplomacy.relation_overflow: a big change stops at the limit (#820)
    bool fix_spy_truce_pair = false;       // fix.diplomacy.spy_truce_pair: the truce is with the one who asked (#832)
    bool fix_human_exchange_list = false;  // fix.diplomacy.human_exchange_list: humans see every technology (#869)
    bool fix_secret_attacks = false;       // fix.ai.secret_attacks: a plan notes the empire it is against (#985)
    bool fix_revenge_plan = false;         // fix.ai.revenge_plan: a plan made out of anger lasts (#2583)
    bool fix_joint_war_price = false;      // fix.diplomacy.joint_war_price: by the strength of the right empire (#1266)
    bool fix_treaty_end_penalty = false;   // fix.diplomacy.treaty_end_penalty: it costs reputation (#1568)
    bool fix_demand_dear_tech = false;     // fix.diplomacy.demand_dear_tech: a very high price stays a price (#1226)
    bool fix_exchange_demanded_tech =
        false;  // fix.diplomacy.exchange_demanded_tech: no exchange for what was just demanded (#1227)
    bool fix_counter_overflow = false;  // fix.diplomacy.counter_overflow: a counter stops at its limit (#1718)
    bool fix_growth_after_350 = false;  // fix.diplomacy.growth_after_350: always the last 40 turns (#1717)
    bool fix_only_own_goods = false;    // fix.diplomacy.only_own_goods: nobody hands over what he does not have (#1714)
    bool fix_outdated_requests = false;  // fix.diplomacy.outdated_requests: a request that no longer fits (#1715)
    bool fix_exchange_is_yes = false;    // fix.diplomacy.exchange_is_yes: every line of the list is a yes (#2278)
    bool fix_right_names = false;        // fix.diplomacy.right_names: messages name the right empire and star (#2398)
    bool fix_person_anywhere = false;    // fix.diplomacy.person_after_computer: people behind a computer empire (#2400)
    bool fix_promised_war = false;       // fix.diplomacy.promised_war: keep war when asked to end an alliance (#2663)
    bool small_technologies_less =
        false;  // opt.diplomacy.small_technologies_less: see Diplomacy::small_technology (#2433)

    bool fix_plan_owner = false;  // fix.ai.plan_owner: asks later whose the planet of a plan is (#2668)

    // Whether whoever makes a secret plan notes whom it is against. The original never does (Q23), and each of the
    // three repairs of the plans goes wrong without it.
    [[nodiscard]] bool plans_note_victim() const noexcept {
        return fix_secret_attacks || fix_revenge_plan || fix_plan_owner;
    }

    // Reads and validates every diplomacy.* entry; the error names the entry, file and line.
    [[nodiscard]] static Expected<DiplomacyRules, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
