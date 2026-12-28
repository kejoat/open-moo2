// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of the research system, built from data/rules/<set>/research.rules (docs/re/research.md,
// docs/tools/rule-tables.md). Plain data, no I/O; see economy_rules.hpp for the pattern. A field is one research slot,
// an app one concrete technology; the tables only hold numbers (ids), never texts.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2::sim {

inline constexpr int kResearchFields = 83;      // field ids 0..82
inline constexpr int kResearchApps = 212;       // app ids 0..211
inline constexpr int kResearchKinds = 42;       // technology kinds 0..41
inline constexpr int kResearchTiers = 23;       // tier weights 0..22
inline constexpr int kFirstRepeatField = 0x4B;  // fields 0x4B..0x52 are the repeatable ones that end every chain
inline constexpr int kUnreachableField = 0x4A;  // no branch leads to it: its technologies come only from others
inline constexpr int kResearchColumns = 8;      // branches of the human choice dialog

// The research.* tables.
struct ResearchRules {
    std::array<std::int32_t, kResearchFields> field_cost{};  // research points
    std::array<std::int32_t, kResearchFields> field_next{};  // next field of the chain
    std::array<std::int32_t, kResearchFields> field_tier{};
    std::array<std::int32_t, kResearchApps> app_field{};  // -1 = never researchable, 0 = start tech
    std::array<std::int32_t, kResearchApps> app_flag{};   // 1 = also available with Tactical Combat off
    std::array<std::int32_t, kResearchApps> app_kind{};
    std::array<std::int32_t, kResearchKinds> kind_weight{};
    std::array<std::int32_t, kResearchKinds> kind_stack{};  // 1 = no "better than what I have" scaling
    std::array<std::int32_t, kResearchTiers> tier_factor{};
    std::array<std::int32_t, kResearchColumns> column_chain_start{};  // first field of the chain of branch 1..8
    std::array<std::int32_t, kResearchColumns> column_order{};        // branch shown at screen position 1..8
    // Rule fixes (#194, docs/design/rule-options.md): off = the original 1.31; set per game by apply_rule_fixes, never
    // read from the rule files (so they are not part of the rule set hash).
    bool fix_chain_self_loop = false;             // fix.research.chain_self_loop
    bool fix_ai_pick_nothing_finishable = false;  // fix.research.ai_pick_nothing_finishable
    bool fix_ai_quirks = false;                   // fix.research.ai_quirks
    // fix.research.first_turn_points: the research of a turn without a chosen field is kept (#778).
    bool fix_first_turn_points = false;
    // fix.research.repair_tech_offer: a race whose ships repair themselves gets no hidden repair technology either; the
    // start of the game is advanced_start.cpp (#781, #1238).
    bool fix_repair_tech_offer = false;
    // fix.ui.repeat_cost_shown: a repeatable field shows the cost it really has (#779).
    bool fix_repeat_cost_shown = false;
    // fix.design.research_prices: a repeat of a repeatable field and the government that research changes give the
    // stored designs of a person their new price at once (#2082).
    bool fix_research_prices = false;
    // fix.ui.research_turns: the estimate counts the turn that passes the cost once (#780).
    bool fix_turns_shown = false;
    // opt.research.keep_surplus: what lies beyond the cost waits for the next field (#706).
    bool keep_surplus = false;
    // opt.research.repeat_each_tech: a field stays open until a race without the Free-research pick has all of its
    // technologies; every breakthrough gives one, then the empire chooses again (#1692).
    bool repeat_each_tech = false;
    // opt.research.repeat_each_tech_half, with the one above: every further technology of a field costs half its price.
    bool half_further = false;
    // opt.research.dearer_late_fields: every level of a repeatable field costs `hyper_step` more (#1016).
    bool dearer_late_fields = false;
    bool whole_numbers = false;   // use_whole_numbers: the level of a repeatable field stops at 255
    std::int32_t hyper_step = 0;  // extra cost of a repeatable field per completion
    // Derived like the original's start-up code: the apps of every field in ascending app id order, 4 slots, 0 = empty.
    std::array<std::array<std::int32_t, 4>, kResearchFields> field_apps{};
    // newgame.excluded_apps, the technologies an empire is never offered: rows government 6, pollution-proof, no food;
    // 0 = unused. Only repeat_each_tech asks here; without the table (a set of research tables alone) all zero.
    std::array<std::array<std::int32_t, 6>, 3> excluded_apps{};

    // The points a field takes with the rules of the game, a repeatable one after `completions` levels. The one place
    // for this number: the turn step, the estimates, the history and every window ask here.
    [[nodiscard]] std::int64_t cost_of(int field, int completions = 0) const noexcept {
        const std::int64_t base = field_cost[static_cast<std::size_t>(field)];
        if (field < kFirstRepeatField) {
            return base;
        }
        return base + static_cast<std::int64_t>(completions + (dearer_late_fields ? 1 : 0)) * hyper_step;
    }
    // What 1.31 shows beyond the cost of a repeatable field; with the dearer levels its number is the right one.
    [[nodiscard]] std::int32_t shown_too_much() const noexcept {
        return fix_repeat_cost_shown || dearer_late_fields ? 0 : hyper_step;
    }

    // Reads and validates every research.* entry; the error names the entry, file and line.
    [[nodiscard]] static Expected<ResearchRules, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
