// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The research rules (research.hpp): first cost, chance and estimates, then completing fields and gaining technologies,
// then the AI's choice and the list of the human's choice box.
#include "openmoo2/sim/research.hpp"

#include <algorithm>

#include "economy_internal.hpp"
#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/loop_guard.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/research_view.hpp"

namespace openmoo2::sim {
namespace {

// Wraps to a signed 32-bit value like the original's registers.
constexpr std::int32_t s32(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(v)));
}

constexpr int kLastNormalField = 0x4A;

}  // namespace

// The two conditions of may_get() that are the same for everybody.
bool left_out_of_game(const ResearchOptions& options, const ResearchRules& rules, int app) noexcept {
    constexpr int kInvaderApp = 0x34;
    if (app < 0 || app >= kResearchApps) {
        return false;
    }
    return app == kInvaderApp ? options.invader_attacks == 0
                              : options.tactical_combat_off != 0 && rules.app_flag[static_cast<std::size_t>(app)] == 0;
}

std::int32_t Research::surplus_after(int player, int f, std::int32_t points) const {
    return r_.keep_surplus ? std::max(points - field_cost(player, f), 0) : 0;
}

int Research::field_cost(int player, int field) const {
    const int f = econ::s16(field);
    if (f <= 0 || f >= kResearchFields) {
        return 0;
    }
    return s32(next_field_cost(s_.players, player, f, r_));
}

// Percent above the cost, 1..100 once the cost is passed.
int Research::breakthrough_chance(std::int64_t acc_in, std::int64_t cost_in, bool whole_numbers) noexcept {
    const std::int64_t acc = s32(acc_in);
    const std::int64_t cost = s32(cost_in);
    if (cost > 0 && cost < acc) {
        // 1.31 multiplies in 32 bits: from 21.5 million points beyond the cost the chance turns negative. The Remake
        // keeps the whole product (#2082).
        const std::int64_t beyond = (acc - cost) * 100;
        const std::int64_t v = econ::tdiv(whole_numbers ? beyond : std::int64_t{s32(beyond)}, cost);
        if (v > 100) {
            return 100;
        }
        return v != 0 ? static_cast<int>(v) : 1;
    }
    return 0;
}

std::optional<int> Research::turns_until(int player, std::int64_t limit) const {
    const int f = u8(player, 0x321);
    if (field_state(player, f) == 3) {
        return 0;
    }
    return expected_turns(accumulated(player), field_cost(player, f), research_total(player), r_.fix_turns_shown, limit,
                          r_.whole_numbers);
}

std::optional<int> Research::expected_turns(std::int64_t acc, int cost, int rp, bool exact, std::int64_t limit,
                                            bool whole_numbers) noexcept {
    if (rp == 0 && acc <= cost) {
        return -1;
    }
    int n = 0;
    std::int64_t steps = 0;
    // Turns until the points pass the cost, then turns until the chances add up to 100 %.
    while (acc <= cost) {
        ++n;
        acc = s32(acc + rp);
        if (++steps > limit) {
            return std::nullopt;
        }
    }
    std::int64_t total = exact && n > 0 ? breakthrough_chance(acc, cost, whole_numbers) : 0;
    while (total < 100) {
        acc = s32(acc + rp);
        ++n;
        total += breakthrough_chance(acc, cost, whole_numbers);
        if (++steps > limit) {
            return std::nullopt;
        }
    }
    return n;
}

int Research::known_cost(int player) const {
    std::int64_t total = 0;
    // Each field counts by the share of it that is known; the repeatable fields with every completion.
    for (int f = kLastNormalField; f >= 0; --f) {
        int n = field_state(player, f) == 3 ? 1 : 0;
        int d = 1;
        for (int slot = 3; slot >= 0; --slot) {
            const int a = r_.field_apps[static_cast<std::size_t>(f)][static_cast<std::size_t>(slot)];
            if (a > 0) {
                ++d;
                if (app_state(player, a) == 3) {
                    ++n;
                }
            }
        }
        total += econ::tdiv(static_cast<std::int64_t>(r_.field_cost[static_cast<std::size_t>(f)]) * n, d);
    }
    for (int f = kFirstRepeatField; f < 0x53; ++f) {
        const int c = u8(player, 0x1D1 + f);
        if (c > 0) {
            total += r_.cost_of(f, c - 1);
        }
    }
    return s32(total);
}

bool Research::may_get(int player, int a) const {
    if (a < 0 || a >= kResearchApps) {
        return false;
    }
    if (app_state(player, a) == 3 || technology_locked(s_.players, player, a)) {
        return false;
    }
    // Some apps exist only for one government or one game option.
    const int gov = u8(player, 0x89F);
    if (a < 0x34) {
        if (a < 0x20) {
            if (a == 0) {
                return false;
            }
        } else if (a == 0x20) {
            return false;
        } else if (a == 0x2A) {
            return gov == 0;
        }
    } else if (a == 0x34) {
        return s_.options.invader_attacks != 0;
    } else if (a < 0x4D) {
        if (a == 0x41) {
            return gov == 4;
        }
    } else if (a == 0x4D) {
        return gov == 6;
    } else if (a == 0x5C) {
        return gov == 2;
    }
    const auto k = static_cast<std::size_t>(a);
    if (s_.options.tactical_combat_off != 0 && r_.app_flag[k] == 0) {
        return false;
    }
    return a < 0xCC && r_.app_field[k] != -1;
}

}  // namespace openmoo2::sim

namespace openmoo2::sim {
namespace {

// Offsets in the player record.
constexpr int kOffPending = 0x30, kOffFieldState = 0xC4, kOffAppState = 0x117, kOffHyper = 0x1D1, kOffAcc = 0x1EB,
              kOffTarget = 0x321, kOffTargetApp = 0x322, kOffGainFlag = 0x323, kOffAiDone = 0x59D,
              kOffGovernment = 0x89F, kOffRandomResearch = 0x8B4, kOffFreeResearch = 0x8B5, kOffSelfRepair = 0x8B0,
              kOffNoFood = 0x8B1, kOffPollutionProof = 0x8B6;
constexpr int kRepairApp = 4;  // does what the pick +0x8B0 does
constexpr int kGovernmentField = 6;

}  // namespace

bool start_technology(int app) noexcept {
    return app == 0x20 || app == 0x91 || app == 0xA6;
}
bool government_technology(int app) noexcept {
    return app == 0x2A || app == 0x41 || app == 0x4D || app == 0x5C;
}
bool field_gives_all(int field) noexcept {
    return field == 0x16 || field == 0x17 || field == 0x1C || field == 0x1D || field == 0x37 || field == 0x39;
}
bool Research::is_special_field(int f) const {
    return field_gives_all(f);
}

// opt.research.repeat_each_tech (#1692): the ordinary fields of every race that does not get all their technologies.
bool Research::gives_one_by_one(int player, int f) const {
    return r_.repeat_each_tech && u8(player, kOffFreeResearch) == 0 && f > 0 && f < kUnreachableField &&
           !is_special_field(f);
}

namespace {
// The rows of newgame.excluded_apps: what the start of a game never offers this empire.
bool race_has_no_use(const RecordTable& players, const ResearchRules& rules, int player, int a) {
    const auto listed = [&](std::size_t row) {
        const auto& ids = rules.excluded_apps[row];
        return std::find(ids.begin(), ids.end(), a) != ids.end();
    };
    constexpr int kUnited = 3;  // governments 6 and 7
    return (players.u8(player, kOffGovernment) / 2 == kUnited && listed(0)) ||
           (players.u8(player, kOffPollutionProof) != 0 && listed(1)) ||
           (players.u8(player, kOffNoFood) != 0 && listed(2));
}
}  // namespace

bool Research::race_excludes(int player, int a) const {
    return race_has_no_use(s_.players, r_, player, a);
}

bool never_offered(const ResearchState& state, const ResearchRules& rules, int player, int app) {
    return left_out_of_game(state.options, rules, app) || race_has_no_use(state.players, rules, player, app) ||
           (app == kRepairApp && state.players.u8(player, kOffSelfRepair) != 0);
}

bool Research::advance_chain(int player, int field, int keep) {
    if (field > 0 && field < kUnreachableField && research_noted(s_.players, player)) {
        if (keep == 0) {
            set_u8(player, kOffFieldState + field, 3);
            if (r_.fix_research_prices) {
                effect(ResearchEffectKind::reprice_designs, player, field);
            }
        }
        return settle_branch(player, field);
    }
    int f = field;
    int local = 0;
    int selectable = 0;
    core::LoopGuard guard{"research.field_chain", kResearchFields + 1};
    for (;;) {
        if (!guard.step()) {
            // The original would loop for ever (only the self-loop field 0x4A can do that). Fix: the walk ends where
            // it stands; without it the caller gets the error.
            OPENMOO2_LOG_WARN("sim", "empire {}: the research chain from field {} does not end (fixed={})", player,
                              field, r_.fix_chain_self_loop);
            return r_.fix_chain_self_loop;
        }
        if (keep == 0 || local != 0) {
            set_u8(player, kOffFieldState + f, 3);
            // fix.design.research_prices: a finished field makes the parts before it cheaper, also when no new design
            // list comes after it.
            if (r_.fix_research_prices) {
                effect(ResearchEffectKind::reprice_designs, player, f);
            }
            const int from = f;
            f = econ::s16(r_.field_next[static_cast<std::size_t>(f)]);
            if (f == 0 && from > 0 && from < kFirstRepeatField) {
                // A mod's branch without a repeatable field (kept by a running game, research_rules.cpp) is finished.
                OPENMOO2_LOG_DEBUG("sim", "empire {}: the research chain from field {} ends", player, field);
                return true;
            }
            set_u8(player, kOffFieldState + f, 2);
        }
        for (int slot = 3; slot >= 0; --slot) {
            const int a = r_.field_apps[static_cast<std::size_t>(f)][static_cast<std::size_t>(slot)];
            if (a > 0 && app_state(player, a) == 1) {
                ++selectable;
            }
        }
        ++local;
        if (selectable != 0 || f >= kFirstRepeatField) {
            OPENMOO2_LOG_TRACE("sim", "empire {}: research chain from field {} now stands at field {}", player, field,
                               f);
            return true;
        }
    }
}

bool can_reveal(const RecordTable& players, const ResearchOptions& options, const ResearchRules& rules, int player,
                int field, int app) {
    constexpr int kInvaderApp = 0x34;
    return app > 0 && app < kResearchApps && field != kGovernmentField && !technology_locked(players, player, app) &&
           !(rules.fix_repair_tech_offer && app == kRepairApp && players.u8(player, kOffSelfRepair) != 0) &&
           !(rules.repeat_each_tech && race_has_no_use(players, rules, player, app)) &&
           (options.invader_attacks != 0 || app != kInvaderApp) &&
           (options.tactical_combat_off == 0 || rules.app_flag[static_cast<std::size_t>(app)] != 0);
}

void Research::reveal_app(int player, int f) {
    if (f < 0 || f >= kResearchFields) {
        return;
    }
    int pick = -1;
    int avail = 0;
    int cand = 0;
    for (int slot = 3; slot >= 0; --slot) {
        const int a = r_.field_apps[static_cast<std::size_t>(f)][static_cast<std::size_t>(slot)];
        if (a <= 0) {
            continue;
        }
        const int state = app_state(player, a);
        if (state == 1) {
            ++avail;
        } else if (state == 0 && can_reveal(s_.players, s_.options, r_, player, f, a)) {
            ++cand;
            if (s_.rng.rnd(static_cast<std::uint32_t>(cand)) == 1) {
                pick = a;
            }
        }
    }
    if (avail == 0 && cand > 0) {
        OPENMOO2_LOG_DEBUG("sim", "empire {}: technology {} of field {} revealed ({} hidden)", player, pick, f, cand);
        set_u8(player, kOffAppState + pick, 1);
    }
}

int Research::artifact_count() {
    return static_cast<int>(s_.rng.rnd(4)) / 4 + 1;
}

bool Research::artifact_gain_one(int player, int* gained) {
    int candidates = 0;
    int pick = 0;
    for (int a = 1; a < 0xCC; ++a) {
        const int field = r_.app_field[static_cast<std::size_t>(a)];
        if (u8(player, kOffFieldState + field) == 2 && may_get(player, a)) {
            ++candidates;
            if (s_.rng.rnd(static_cast<std::uint32_t>(candidates)) == 1) {
                pick = a;
            }
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {}: artifacts give technology {} of {} candidates", player, pick, candidates);
    if (gained != nullptr && candidates != 0) {
        *gained = pick;
    }
    return candidates == 0 || gain_app(player, pick);
}

std::array<int, 2> Research::artifact_technologies(int player) {
    std::array<int, 2> gained{};
    for (int count = artifact_count(); count != 0; --count) {
        (void)artifact_gain_one(player, &gained[static_cast<std::size_t>(count - 1)]);
    }
    return gained;
}

bool Research::gain_app(int player, int a) {
    if (a < 0 || a >= kResearchApps) {
        return true;
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {} gains technology {}", player, a);
    set_u8(player, kOffAppState + a, 3);
    set_u8(player, kOffGainFlag, 1);
    // The government technologies change the government; the rest asks the owners of colonies and designs.
    if (a == 0x5C) {
        set_u8(player, kOffGovernment, 3);
    } else if (a < 0x5C) {
        if (a == 0x2A) {
            set_u8(player, kOffGovernment, 1);
        } else if (a == 0x41) {
            set_u8(player, kOffGovernment, 5);
        } else if (a == 0x4D) {
            set_u8(player, kOffGovernment, 7);
        } else if (a == 0x18) {
            if (may_get(player, 0xE) && !gain_app(player, 0xE)) {
                return false;
            }
        } else {
            effect(ResearchEffectKind::recalc_design_lists, player, a);
        }
    } else if (a == 0x63 || a == 0xAA || a == 0xB0 || a == 0xB4) {
        effect(ResearchEffectKind::all_colonies_update, player, a);
    } else {
        effect(ResearchEffectKind::recalc_design_lists, player, a);
    }
    // fix.design.research_prices: the governments and the four technologies of the star marks send no design list. The
    // second feudal government pays less for ships, and a known technology of an open field can make parts cheaper.
    if (r_.fix_research_prices && (a == 0x2A || a == 0x41 || a == 0x4D || a == 0x5C || a == 0x18 || a == 0x63 ||
                                   a == 0xAA || a == 0xB0 || a == 0xB4)) {
        effect(ResearchEffectKind::reprice_designs, player, a);
    }
    effect(ResearchEffectKind::recalc_colonies, player, 0);
    // The research target itself was gained another way: aim at another app of the field or move on.
    const int tf = u8(player, kOffTarget);
    const int ta = u8(player, kOffTargetApp);
    if (a == ta && field_state(player, tf) == 2) {
        bool found = true;
        if (u8(player, kOffFreeResearch) != 0 || is_special_field(tf)) {
            for (int slot = 0; slot < 4 && tf < kResearchFields; ++slot) {
                const int b = r_.field_apps[static_cast<std::size_t>(tf)][static_cast<std::size_t>(slot)];
                if (b != a && app_state(player, b) == 1) {
                    set_u8(player, kOffTargetApp, b & 0xFF);
                    found = false;
                }
            }
        }
        if (found) {
            // The field stays open while something of it is left; a race that cannot choose gets the next one by lot.
            if (gives_one_by_one(player, tf) && u8(player, kOffRandomResearch) != 0) {
                reveal_app(player, tf);
            }
            if (!advance_chain(player, tf, 1)) {
                return false;
            }
            set_u8(player, kOffTarget, 0);
            s_.players.w32(player, kOffAcc, 0);
        }
        return true;
    }
    const int f = r_.app_field[static_cast<std::size_t>(a)];
    if (u8(player, kOffRandomResearch) != 0) {
        reveal_app(player, f);
    }
    if (f >= 0 && field_state(player, f) == 2) {
        return advance_chain(player, f, 1);
    }
    return true;
}

bool Research::drop_excluded(int player) {
    for (int f = 1; f < kUnreachableField; ++f) {
        if (!gives_one_by_one(player, f) || field_state(player, f) == 3) {
            continue;
        }
        bool dropped = false;
        for (const std::int32_t a : r_.field_apps[static_cast<std::size_t>(f)]) {
            if (a <= 0 || app_state(player, a) != 1 || !race_excludes(player, a)) {
                continue;
            }
            OPENMOO2_LOG_DEBUG("sim", "empire {}: its race has no use for technology {} of field {}", player, a, f);
            set_u8(player, kOffAppState + a, 0);
            dropped = true;
            if (u8(player, kOffTarget) == f && u8(player, kOffTargetApp) == a) {
                set_u8(player, kOffTarget, 0);
                set_u8(player, kOffTargetApp, 0);
            }
        }
        if (dropped && u8(player, kOffRandomResearch) != 0) {
            reveal_app(player, f);
        }
        if (dropped && field_state(player, f) == 2 && !advance_chain(player, f, 1)) {
            return false;
        }
    }
    return true;
}

bool Research::complete_field(int player, int f, int every_in) {
    if (r_.repeat_each_tech && f <= 0) {
        return true;  // the breakthrough of this turn left no target: nothing to finish
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {} completes field {}", player, f);
    if (f >= kFirstRepeatField) {
        // One byte: the original begins again at the first level after 256 (#1794).
        const int level = u8(player, kOffHyper + f) + 1;
        const int kept = r_.whole_numbers ? std::min(level, 0xFF) : level & 0xFF;
        const bool changed = kept != u8(player, kOffHyper + f);
        set_u8(player, kOffHyper + f, kept);
        // fix.design.research_prices: the new level makes parts cheaper, and the stored designs say so.
        if (r_.fix_research_prices && changed) {
            effect(ResearchEffectKind::reprice_designs, player, f);
        }
        return true;
    }
    // One technology a breakthrough: gain_app closes the field after the last one and leaves no target, so the empire
    // chooses again. An event that gives the whole field does so for a race that chooses; one that cannot has only one
    // technology on offer.
    if (gives_one_by_one(player, f) && f == u8(player, kOffTarget) && field_state(player, f) == 2 &&
        (every_in == 0 || u8(player, kOffRandomResearch) != 0)) {
        return gain_app(player, u8(player, kOffTargetApp));
    }
    if (!advance_chain(player, f, 0)) {
        return false;
    }
    bool every = u8(player, kOffFreeResearch) != 0 || every_in != 0;
    bool extra = false;
    if (is_special_field(f)) {
        every = true;
        extra = f == 0x16 || f == 0x37 || f == 0x39;
    }
    if (every) {
        for (int slot = 0; slot < 4; ++slot) {
            const int a = r_.field_apps[static_cast<std::size_t>(f)][static_cast<std::size_t>(slot)];
            if (a > 0 && app_state(player, a) == 1 && !gain_app(player, a)) {
                return false;
            }
        }
        if (extra) {
            effect(ResearchEffectKind::extra_recalc, player, f);
        }
        return true;
    }
    return gain_app(player, u8(player, kOffTargetApp));
}

bool Research::bring_field(int player, int f, int levels, bool behind) {
    OPENMOO2_LOG_DEBUG("sim", "empire {} brings field {} along, {} levels{}", player, f, levels,
                       behind ? ", behind an open one" : "");
    if (behind) {  // the branch is no plain chain any more: settle_branch() keeps the open one open
        s_.players.set_mark(research_mark(player, kResearchNoted), 1);
    }
    if (f >= kFirstRepeatField) {
        const int now = u8(player, kOffHyper + f), kept = std::clamp(levels, now, 0xFF);
        set_u8(player, kOffHyper + f, kept);
        if (r_.fix_research_prices && kept != now) {
            effect(ResearchEffectKind::reprice_designs, player, f);
        }
        return true;
    }
    if (is_special_field(f)) {
        return complete_field(player, f, 1);
    }
    if (!advance_chain(player, f, 0)) {
        return false;
    }
    if (u8(player, kOffTarget) == f) {
        set_u8(player, kOffTarget, 0);
        set_u8(player, kOffTargetApp, 0);
        s_.players.w32(player, kOffAcc, 0);
    }
    return true;
}

// ---- what a campaign locks (#2502) ----

namespace {
// An existing draw stands until the empire gets it or loses the offer.
bool single_offer(const RecordTable& players, int player, int field) {
    return field > 0 && field < kUnreachableField && field != kGovernmentField && !field_gives_all(field) &&
           players.u8(player, kOffRandomResearch) != 0 && players.u8(player, kOffFreeResearch) == 0;
}
}  // namespace

bool tidy_campaign_offers(RecordTable& players, int player, const ResearchRules& rules) {
    if (!research_noted(players, player)) {
        return false;
    }
    bool changed = false;
    for (int f = 1; f < kUnreachableField; ++f) {
        if (!single_offer(players, player, f) || players.u8(player, kOffFieldState + f) == 3) {
            continue;
        }
        const int project = players.u8(player, kOffTarget) == f ? players.u8(player, kOffTargetApp) : 0;
        int kept = 0;
        for (const int a : rules.field_apps[static_cast<std::size_t>(f)]) {
            if (a <= 0 || players.u8(player, kOffAppState + a) != 1) {
                continue;
            }
            if (kept == 0) {
                kept = a;
                continue;
            }
            if (a == project) {
                players.w8(player, kOffAppState + kept, 0);
                kept = a;
            } else {
                players.w8(player, kOffAppState + a, 0);
            }
            changed = true;
        }
    }
    return changed;
}

bool Research::settle_branch(int player, int field) {
    const auto next = [&](int f) { return r_.field_next[static_cast<std::size_t>(f)]; };
    const auto apps = [&](int f) -> const auto& { return r_.field_apps[static_cast<std::size_t>(f)]; };
    for (const int start : r_.column_chain_start) {
        bool here = false;
        for (int f = start, steps = 0; f > 0 && f < kResearchFields && steps < kResearchFields; f = next(f), ++steps) {
            here = here || f == field;
            if (f >= kFirstRepeatField) {
                break;
            }
        }
        for (int f = start, steps = 0; here && f > 0 && f < kResearchFields && steps < kResearchFields;
             f = next(f), ++steps) {
            if (f >= kFirstRepeatField) {
                const bool shut = technology_locked(s_.players, player, apps(f)[0]);
                set_u8(player, kOffFieldState + f, shut ? 0 : 2);
                return true;
            }
            if (field_state(player, f) == 3) {
                continue;
            }
            const auto on_offer = [&] {
                return std::ranges::any_of(apps(f), [&](int a) { return a > 0 && app_state(player, a) == 1; });
            };
            if (!on_offer() && u8(player, kOffRandomResearch) != 0) {
                reveal_app(player, f);  // the one that was drawn at the start is locked or gone
            }
            if (on_offer()) {
                set_u8(player, kOffFieldState + f, 2);
                return true;
            }
            const bool shut = std::ranges::any_of(
                apps(f), [&](int a) { return app_state(player, a) != 3 && technology_locked(s_.players, player, a); });
            set_u8(player, kOffFieldState + f, shut ? 0 : 3);
        }
        if (here) {
            return true;
        }
    }
    return true;  // a field no branch leads to
}

bool Research::lock_app(int player, int a, bool locked) {
    if (a <= 0 || a >= kResearchApps || player < 0 || player >= kLockRow ||
        technology_locked(s_.players, player, a) == locked) {
        return true;
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {}: technology {} is {}", player, a, locked ? "locked" : "free");
    const std::uint32_t bit = std::uint32_t{1} << (a % 32);
    const int lock = research_mark(player, a / 32), offer = research_mark(player, kTechnologyWords + a / 32);
    const auto put = [&](int mark, bool on) {
        const std::uint32_t old = s_.players.mark(mark);
        s_.players.set_mark(mark, on ? old | bit : old & ~bit);
    };
    s_.players.set_mark(research_mark(player, kResearchNoted), 1);
    const int f = r_.app_field[static_cast<std::size_t>(a)];
    const bool field = f > 0 && f < kUnreachableField;
    if (locked) {
        put(offer, app_state(player, a) == 1);
        put(lock, true);
        if (app_state(player, a) == 1) {
            set_u8(player, kOffAppState + a, 0);
        }
        if (u8(player, kOffTargetApp) == a) {
            set_u8(player, kOffTarget, 0);
            set_u8(player, kOffTargetApp, 0);
            set_u8(player, kOffGainFlag, 1);  // a computer player looks for another one
        }
    } else {
        const bool offered = (s_.players.mark(offer) & bit) != 0;
        put(lock, false);
        put(offer, false);
        // Leave the freed technology hidden while the previous draw is still on offer.
        if (single_offer(s_.players, player, f) && field_state(player, f) != 3 &&
            std::ranges::any_of(r_.field_apps[static_cast<std::size_t>(f)],
                                [&](int other) { return other > 0 && app_state(player, other) == 1; })) {
            return settle_branch(player, f);
        }
        const bool hidden = u8(player, kOffRandomResearch) != 0 && may_get(player, a);
        // What the empire passed over in a field that opened once more was off the list when it was locked, though
        // neither the race nor the game leaves it out (#2518). Asked here and not when it is locked, so that it holds
        // for the locks of an older save, too.
        const bool passed = field && u8(player, kOffRandomResearch) == 0 && !government_technology(a) &&
                            !never_offered(s_, r_, player, a);
        if (app_state(player, a) == 0 && (offered || hidden || passed)) {
            set_u8(player, kOffAppState + a, 1);
            if (field && field_state(player, f) == 3) {
                // The field was finished without it: it opens for this one, not for those that were passed over.
                for (const int other : r_.field_apps[static_cast<std::size_t>(f)]) {
                    if (other > 0 && other != a && app_state(player, other) == 1) {
                        set_u8(player, kOffAppState + other, 0);
                    }
                }
                set_u8(player, kOffFieldState + f, 0);
            }
            set_u8(player, kOffAiDone, 0);
            set_u8(player, kOffGainFlag, 1);
        }
    }
    return settle_branch(player, f);
}

bool Research::take_app(int player, int a) {
    if (a <= 0 || a >= kResearchApps || player < 0 || player >= kLockRow || app_state(player, a) != 3) {
        return true;
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {} does not know technology {} any more", player, a);
    s_.players.set_mark(research_mark(player, kResearchNoted), 1);
    const bool locked = technology_locked(s_.players, player, a);
    const int f = r_.app_field[static_cast<std::size_t>(a)];
    const bool field = f > 0 && f < kUnreachableField;
    // A race that draws keeps the offer it has; this one can be drawn again later (#2696).
    const bool other_draw = single_offer(s_.players, player, f) &&
                            std::ranges::any_of(r_.field_apps[static_cast<std::size_t>(f)], [&](int other) {
                                return other > 0 && other != a && app_state(player, other) == 1;
                            });
    set_u8(player, kOffAppState + a, field && !locked && !other_draw ? 1 : 0);
    if (field && locked) {
        const int offer = research_mark(player, kTechnologyWords + a / 32);
        s_.players.set_mark(offer, s_.players.mark(offer) | (std::uint32_t{1} << (a % 32)));
    }
    if (field && field_state(player, f) == 3) {
        set_u8(player, kOffFieldState + f, 0);
    }
    if (!settle_branch(player, f)) {
        return false;
    }
    set_u8(player, kOffAiDone, 0);
    set_u8(player, kOffGainFlag, 1);
    // What hangs on it is worked out anew: the designs a game begins with, the lists, the marks of the stars, the sums.
    effect(ResearchEffectKind::extra_recalc, player, f);
    effect(ResearchEffectKind::recalc_design_lists, player, a);
    effect(ResearchEffectKind::all_colonies_update, player, a);
    effect(ResearchEffectKind::recalc_colonies, player, 0);
    return true;
}

std::optional<bool> Research::check_breakthrough(int player) {
    const bool had_target = u8(player, kOffTarget) != 0;
    if (r_.repeat_each_tech && !drop_excluded(player)) {
        return std::nullopt;
    }
    const int tgt = u8(player, kOffTarget);
    if (tgt == 0) {
        // 1.31 loses the points of such a turn: the first of a new game, which asks for a field only after it.
        if ((r_.fix_first_turn_points || had_target) && research_total(player) > 0) {
            s_.players.w32(player, kOffAcc,
                           s32(static_cast<std::int64_t>(accumulated(player)) + research_total(player)));
        }
        if (r_.repeat_each_tech) {  // a breakthrough leaves no target here, and its report is one turn old now
            set_u8(player, kOffPending, 0);
        }
        OPENMOO2_LOG_TRACE("sim", "empire {}: no research target, {} points", player, accumulated(player));
        return false;
    }
    const std::int64_t acc_new = s32(static_cast<std::int64_t>(accumulated(player)) + research_total(player));
    const int cost = field_cost(player, tgt);
    const int chance = breakthrough_chance(acc_new, cost, r_.whole_numbers);
    set_u8(player, kOffPending, 0);
    s_.players.w32(player, kOffAcc, acc_new);
    OPENMOO2_LOG_DEBUG("sim", "empire {}: field {} has {} of {} points, chance {} %", player, tgt, acc_new, cost,
                       chance);
    if (static_cast<int>(s_.rng.rnd(100)) <= chance) {
        set_u8(player, kOffPending, 1);
        s_.players.w32(player, kOffAcc, 0);
        if (!complete_field(player, tgt, 0)) {
            return std::nullopt;
        }
        if (r_.keep_surplus) {  // opt.research.keep_surplus: waits for the next target (at most one breakthrough a
                                // turn)
            s_.players.w32(player, kOffAcc, acc_new - cost);
            OPENMOO2_LOG_DEBUG("sim", "empire {}: {} points beyond field {} are kept", player, acc_new - cost, tgt);
        }
        return true;
    }
    return false;
}

}  // namespace openmoo2::sim

namespace openmoo2::sim {
namespace {

// The AI's choice: player offsets, the kinds that are compared with the other empires.
constexpr int kOffPersonality = 0x28, kOffGoalA = 0x205, kOffGoalB = 0x206;
constexpr int kFirstLevelApp = 0xCC;  // of the repeatable fields
constexpr std::array<int, 12> kRivalOrder = {0x19, 0x12, 0x0A, 0x13, 0x0C, 0x10, 0x0F, 0x1C, 0x18, 0x1A, 0x15, 0x21};
constexpr std::uint64_t kMask = 0xFFFFFFFFULL;

constexpr int sb(int v) noexcept {  // signed byte
    return v >= 128 ? v - 256 : v;
}
constexpr bool one_of(int v, std::initializer_list<int> list) noexcept {
    return std::find(list.begin(), list.end(), v) != list.end();
}

}  // namespace

std::vector<int> Research::selectable_apps(int player) const {
    std::vector<int> out;
    for (int a = 1; a < kResearchApps; ++a) {
        const int f = r_.app_field[static_cast<std::size_t>(a)];
        if (app_state(player, a) == 1 &&
            (s_.options.tactical_combat_off == 0 || r_.app_flag[static_cast<std::size_t>(a)] != 0) && f >= 0 &&
            f < kFirstRepeatField && field_state(player, f) == 2) {
            out.push_back(a);
        }
    }
    return out;
}

int Research::hyper_app() {
    const int r = static_cast<int>(s_.rng.rnd(0x14));
    if (r < 0xC) {
        if (r > 1) {
            return r > 6 ? 0xCE : 0xCD;
        }
        return r == 1 ? 0xCC : -1;
    }
    if (r < 0xE) {
        return 0xCF;
    }
    if (r < 0x12) {
        return 0xD0;
    }
    switch (r) {
        case 0x12:
            return 0xD1;
        case 0x13:
            return 0xD2;
        case 0x14:
            return 0xD3;
        default:
            return -1;
    }
}

int Research::own_best_tier(int player, int kind) const {
    int best = 0;
    for (int a = 0; a < kFirstRepeatField; ++a) {
        if (r_.app_kind[static_cast<std::size_t>(a)] == kind && app_state(player, a) == 3) {
            best = std::max(best, tier_of_field(r_.app_field[static_cast<std::size_t>(a)]));
        }
    }
    return best;
}

std::array<int, 12> Research::rival_tiers(int player) const {
    std::array<int, 12> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        int best = 0;
        for (int q = 0; q < s_.num_players; ++q) {
            if (q != player) {
                best = std::max(best, own_best_tier(q, kRivalOrder[i]));
            }
        }
        out[i] = best;
    }
    return out;
}

// The weight of a kind after the empire's two goals, personality and race picks (+0x8A0..+0x8BB) had their say.
int Research::kind_bonus(int p, int kind, int app, int w) const {
    const int ga = u8(p, kOffGoalA);
    const int gb = u8(p, kOffGoalB);
    const int pers = u8(p, kOffPersonality);
    if (ga == 0) {
        if (one_of(kind, {0x1A, 0x1B, 0x19})) {
            w = 100;
        }
    } else if (ga == 1) {
        if (kind == 0x1A) {
            w = 50;
        } else if (kind == 0x13 || kind == 0x1E) {
            w = 100;
        } else if (kind == 0x19) {
            w = 20;
        }
    } else if (ga == 2) {
        if (one_of(kind, {0x15, 0x1D, 0x18})) {
            w = 100;
        }
    } else if (ga == 3) {
        if (kind == 0x24) {
            w = 50;
        } else if (kind == 0x26) {
            w = 100;
        }
    }
    if (gb == 0) {
        if (kind == 0x12 || kind == 0x17) {
            w = 50;
        }
    } else if (gb == 1) {
        if (kind == 0x0F || kind == 0x10) {
            w = 20;
        } else if (kind == 0x20) {
            w = 50;
        } else if (kind == 0x23) {
            w = 100;
        }
    } else if (gb == 2) {
        if (kind == 0x12) {
            w = 50;
        } else if (kind == 0x14) {
            w = 100;
        }
    } else if (gb == 3) {
        if (kind == 0x1C) {
            w = 100;
        } else if (kind == 0x1A) {
            w = 20;
        }
    } else if (gb == 4) {
        if (kind == 0x25) {
            w = 100;
        }
    } else if (gb == 5) {
        if (kind == 0x20 || kind == 0x1F) {
            w = 100;
        }
    } else if (gb == 6) {
        if (kind == 0x21 || kind == 0x22) {
            w = 100;
        }
    }
    if (pers == 0) {
        if (one_of(kind, {0x0C, 0x03, 0x0B})) {
            w = 100;
        }
    } else if (pers == 1) {
        if (kind == 0x11 || kind == 0x21) {
            w = 100;
        }
    } else if (pers == 2) {
        if (kind == 0x27) {
            w = 50;
        } else if (kind == 0x09 || kind == 0x0A) {
            w = 100;
        }
    } else if (pers == 3) {
        if (kind == 0x02) {
            w = 100;
        }
    } else if (pers == 4) {
        if (kind == 0x01 || kind == 0x04) {
            w = 100;
        }
    } else if (pers == 5) {
        if (kind == 0x00 || kind == 0x04) {
            w = 100;
        }
    }
    // Race picks: a bonus or penalty of the race changes what the kind is worth to it.
    const auto b = [&](int off) { return sb(u8(p, off)); };
    const int gov_half = econ::td(sb(u8(p, kOffGovernment)), 2);
    switch (kind) {
        case 0:
            if (b(0x8A1) < 0) {
                w = 100;
            } else if (b(0x8A1) > 0) {
                w = 10;
            }
            if (u8(p, 0x8B1) != 0) {
                w = 1;
            } else if (u8(p, 0x8B0) != 0) {
                w = 20;
            }
            break;
        case 1:
            if (b(0x8A2) < 0) {
                w = 100;
            }
            break;
        case 2:
            if (b(0x8A3) != 0) {
                w = 100;
            }
            break;
        case 3:
            if (b(0x8A4) < 0) {
                w = 100;
            } else if (b(0x8A4) > 0) {
                w = 20;
            }
            break;
        case 4:
            if (b(0x8A2) > 0) {
                w = 100;
            }
            if (u8(p, 0x8B6) != 0) {
                w = 1;
            }
            break;
        case 6:
            if (u8(p, 0x8AC) != 0) {
                w = 20;
            }
            if (b(0x8A0) < 0) {
                w = 100;
            } else if (b(0x8A0) > 0) {
                w = 5;
            }
            break;
        case 0x0C:
            if (u8(p, 0x8A8) != 0) {
                w = 50;
            }
            if (gov_half == 2) {
                w = 50;
            }
            break;
        case 0x10:
            if (b(0x8A7) < 0) {
                w = 20;
            }
            break;
        case 0x12:
            if (b(0x8A5) < 0) {
                w = 50;
            }
            break;
        case 0x19:
            if (b(0x8A6) < 0) {
                w = 100;
            }
            break;
        case 0x1B:
            if (b(0x8A6) > 0) {
                w = 100;
            }
            break;
        case 0x1C:
            if (b(0x8A5) > 0) {
                w = 100;
            }
            break;
        case 0x25:
            if (u8(p, 0x8BB) != 0) {
                w = 1;
            }
            break;
        case 0x28:
            if (gov_half == 3) {
                w = 1;
            }
            break;
        default:
            break;
    }
    if (app == 5) {
        if (u8(p, 0x8B8) != 0) {
            w = 1;
        }
    } else if (app == 0x83) {
        if (u8(p, 0x8AA) != 0) {
            w = 1;
        } else if (u8(p, 0x8A9) != 0) {
            w = 50;
        }
    }
    return w;
}

std::uint32_t Research::tech_value(int p, int a, const std::array<int, 12>& g) const {
    const int pers = u8(p, kOffPersonality);
    if (!may_get(p, a) || app_state(p, a) == 3 || (pers != 100 && a == 0x34)) {
        return 0;
    }
    const auto k = static_cast<std::size_t>(a);
    const int kind = r_.app_kind[k];
    const int field = r_.app_field[k];
    const bool stack = r_.kind_stack[static_cast<std::size_t>(kind)] != 0;
    const int tier = tier_of_field(field);
    const int tier_c = std::min(tier, 0x16);
    const std::int64_t ef = r_.tier_factor[static_cast<std::size_t>(tier_c)];
    // Weight of the kind, times the factor of the tier; a kind that does not stack loses against what is known.
    std::int64_t w = kind_bonus(p, kind, a, r_.kind_weight[static_cast<std::size_t>(kind)]);
    if (pers == 100) {
        w = static_cast<std::int64_t>(s_.options.difficulty) * s_.options.difficulty * 25 + 50;
        if (one_of(kind, {0x1A, 0x1B, 0x1D, 0x1E, 0x21, 0x15})) {
            w *= 4;
        }
    }
    if (stack) {
        w = s32(w * ef);
    } else {
        int prior = 0;
        for (int i = 0; i < 0xCC; ++i) {
            if (r_.app_kind[static_cast<std::size_t>(i)] == kind && app_state(p, i) == 3) {
                prior = tier_of_field(r_.app_field[static_cast<std::size_t>(i)]);
            }
        }
        w = s32(w * ef);
        if (prior + 3 <= tier_c) {
            w = econ::tdiv(s32((tier_c - prior) * w), 3);
        } else if (one_of(kind, {0x0E, 0x10, 0x12, 0x18, 0x19, 0x20, 0x27})) {
            w = 0;
        } else {
            w = econ::tdiv(s32(w * 2), prior + 3 - tier_c);
        }
    }
    // The comparisons below put the tier WEIGHT against a tier of the other players: faithful to the original. Fix:
    // the tier of the technology.
    const std::int64_t own_tier = r_.fix_ai_quirks ? tier_c : ef;
    const auto scale = [&](int gv) {
        if (own_tier < gv) {
            w = s32(w * (gv - own_tier));
        }
    };
    if (kind == 0x19) {
        scale(g[1]);
    }
    if (kind == 0x12) {
        scale(g[0]);
    }
    if (kind == 0x13) {
        scale(g[2]);
    }
    if (kind == 0x0A) {
        scale(g[3]);
    }
    if (kind == 0x0C) {
        scale(g[4]);
    }
    if (kind == 0x0F) {
        scale(g[6]);
    }
    if (kind == 8) {
        if (own_best_tier(p, 0x0F) + own_best_tier(p, 0x10) <
            static_cast<std::int64_t>((static_cast<std::uint64_t>(g[6]) * 2U) & kMask)) {
            w = s32(w * 2);
        }
    }
    const int ga = u8(p, kOffGoalA);
    if (ga == 2 && kind == 0x18) {
        scale(g[7]);
    }
    if (ga == 0) {
        if (kind == 0x1A) {
            scale(g[11]);
        }
    } else if (ga == 1) {
        if (kind == 0x1A) {
            scale(g[11]);
        }
        if (kind == 0x13) {
            scale(g[11]);
        }
    } else if (ga == 2) {
        if (kind == 0x15) {
            scale(g[11]);
        }
    }
    if (s32(s_.options.stardate_x10 - 35000) < 150 && kind == 0x12) {
        w = s32(w * 2);
    }
    // A known field counts a quarter more; the last app of a field is never worth nothing.
    std::uint64_t u = static_cast<std::uint64_t>(w) & kMask;
    if (field_state(p, field) == 3) {
        u = ((u * 5) & kMask) >> 2;
    }
    if (u == 0 && field_state(p, field) == 2) {
        bool other = false;
        for (int i = 0; i < 0xCC && !other; ++i) {
            other = i != a && r_.app_field[static_cast<std::size_t>(i)] == field && app_state(p, i) != 3;
        }
        if (!other) {
            u = static_cast<std::uint64_t>(ef * 10) & kMask;
        }
    }
    return static_cast<std::uint32_t>(u);
}

std::optional<int> Research::ai_choose_target_app(int p) {
    const auto rival = rival_tiers(p);
    bool all_done = true;
    // A field that a campaign's locks hold shut is never finished (#2502): the empire must not wait for it. Nothing in
    // it is on offer, and for a race that cannot choose nothing is hidden there that could still be drawn.
    const auto shut = [&](int f) {
        return research_noted(s_.players, p) &&
               std::ranges::none_of(r_.field_apps[static_cast<std::size_t>(f)], [&](int a) {
                   const bool hidden = u8(p, kOffRandomResearch) != 0 && a > 0 && app_state(p, a) == 0 &&
                                       !technology_locked(s_.players, p, a) && !left_out_of_game(s_.options, r_, a);
                   return a > 0 && (app_state(p, a) == 1 || hidden);
               });
    };
    for (const int f : {0x16, 0x17, 0x1C, 0x1D, 0x37, 0x39}) {
        all_done = all_done && (field_state(p, f) == 3 || shut(f));
    }
    // The value of every selectable app; once the special fields are done, some are pushed up.
    std::array<std::uint64_t, kResearchApps> base{};
    bool any_cand = false;
    for (int a = 1; a < kResearchApps; ++a) {
        const int f = r_.app_field[static_cast<std::size_t>(a)];
        if (app_state(p, a) == 1 &&
            (s_.options.tactical_combat_off == 0 || r_.app_flag[static_cast<std::size_t>(a)] != 0) &&
            f < kFirstRepeatField && field_state(p, f) == 2) {
            std::int64_t v = tech_value(p, a, rival);
            if (all_done) {
                if (f == 4) {
                    v = s32(v * 2);
                }
                if (a == 0x72) {
                    v = s32(v * 2);
                }
                if (a == 0x33) {
                    v = s32(v * 5);
                }
                if (f == 0x49) {
                    v = s32(v * 2);
                }
                if (v == 0) {
                    v = 1;
                }
            } else {
                v = is_special_field(f) ? v + 1 : 0;
            }
            any_cand = true;
            base[static_cast<std::size_t>(a)] = static_cast<std::uint64_t>(v) & kMask;
        }
    }
    std::uint64_t best = 0;
    std::array<std::uint64_t, kResearchApps> weights{};
    if (any_cand) {
        std::uint64_t rp = static_cast<std::uint32_t>(research_total(r_.fix_ai_quirks ? p : 0));
        if (rp == 0) {
            rp = 1;
        }
        // opt.research.keep_surplus: what the empire has kept pays a part of the next field, so one that is nearly paid
        // weighs more. The limit below stays with the whole price: with the kept points in it dearer fields come within
        // reach, win nearly always, and the empire falls back (#2585, measured in docs/design/balance.md).
        const std::int64_t kept = r_.keep_surplus ? std::max<std::int64_t>(accumulated(p), 0) : 0;
        // Only apps finishable within `limit` turns get a weight; the limit grows by half until one has.
        std::int64_t limit = 15;
        core::LoopGuard passes{"research.ai_pick_limit", 80};
        bool found = false;
        while (!found) {
            if (!passes.step()) {
                // No tech finishable at any limit: the original would hang. Fix: the AI picks nothing (as when no
                // tech has a weight, below); without it the caller gets the error.
                OPENMOO2_LOG_WARN("sim", "empire {}: no technology is finishable at any limit (fixed={})", p,
                                  r_.fix_ai_pick_nothing_finishable);
                if (r_.fix_ai_pick_nothing_finishable) {
                    return -1;
                }
                return std::nullopt;
            }
            for (int a = 1; a < kResearchApps; ++a) {
                const auto k = static_cast<std::size_t>(a);
                if (base[k] == 0) {
                    weights[k] = 0;
                    continue;
                }
                const int field = r_.app_field[k];
                const std::int64_t price = r_.half_further ? next_field_cost(s_.players, p, field, r_)
                                                           : r_.field_cost[static_cast<std::size_t>(field)];
                std::uint64_t turns = (static_cast<std::uint64_t>(price) / rp) & kMask;
                if (turns == 0) {
                    turns = 1;
                }
                if (limit < static_cast<std::int64_t>(turns)) {
                    weights[k] = 0;
                    continue;
                }
                if (kept > 0) {
                    turns = static_cast<std::uint64_t>(std::max<std::int64_t>(price - kept, 0)) / rp;
                    turns = std::max<std::uint64_t>(turns, 1);
                }
                const std::uint64_t v = ((base[k] * static_cast<std::uint64_t>(limit)) & kMask) / turns;
                best = std::max(best, v);
                found = true;
                weights[k] = v;
            }
            limit = econ::tdiv(limit * 3, 2);
        }
    }
    // Above the easiest level the personality drops the weights far below the best.
    if (s_.options.difficulty != 0 && best != 0) {
        const int pers = u8(p, kOffPersonality);
        for (int a = 1; a < kResearchApps; ++a) {
            auto& w = weights[static_cast<std::size_t>(a)];
            bool keep = true;
            if (pers == 0 || pers == 5) {
                keep = ((w * 2) & kMask) >= best;
            } else if (pers == 1 || pers == 2) {
                keep = ((w * 6) & kMask) >= best;
            } else if (pers == 3 || pers == 4) {
                keep = ((w * 5) & kMask) >= ((best << 2) & kMask);
            }
            if (!keep) {
                w = 0;
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "empire {}: best research weight {}", p, best);
    if (best == 0) {
        if (!research_noted(s_.players, p)) {
            return hyper_app();
        }
        // Of the endless levels only those a campaign leaves open: the one that is drawn, else the first.
        const auto open = [&](int a) { return !technology_locked(s_.players, p, a); };
        int first = -1;
        for (int a = kResearchApps - 1; a >= kFirstLevelApp; --a) {
            first = open(a) ? a : first;
        }
        const int drawn = first < 0 ? -1 : hyper_app();
        return drawn > 0 && open(drawn) ? drawn : first;
    }
    // Weighted pick over all apps.
    std::uint64_t total = 0;
    for (const auto w : weights) {
        total += w;
    }
    total &= kMask;
    if (total == 0) {
        return -1;
    }
    std::uint64_t r = s_.rng.rnd(static_cast<std::uint32_t>(total));
    std::size_t i = 0;
    while (i + 1 < weights.size() && weights[i] < r) {
        r -= weights[i];
        ++i;
    }
    return static_cast<int>(i);
}

std::optional<bool> Research::ai_select_target(int p) {
    const bool again = field_state(p, u8(p, kOffTarget)) == 3 || u8(p, kOffGainFlag) != 0;
    set_u8(p, kOffGainFlag, 0);
    if (!again) {
        return false;
    }
    const auto pick = ai_choose_target_app(p);
    if (!pick) {
        return std::nullopt;
    }
    const bool nothing_left = *pick < 0 && research_noted(s_.players, p) && selectable_apps(p).empty();
    if (*pick < 0 && (nothing_left || r_.fix_ai_pick_nothing_finishable)) {
        set_u8(p, kOffAiDone, nothing_left ? 1 : u8(p, kOffAiDone));  // its people do something else then
        // Nothing can be finished now: no target, as between two fields, and the empire looks again next turn. The
        // numbers below would say for ever that it knows everything (#1267).
        set_u8(p, kOffTargetApp, 0);
        set_u8(p, kOffTarget, 0);
        OPENMOO2_LOG_DEBUG("sim", "computer empire {} finds nothing to research in this turn", p);
        return true;
    }
    const int app = *pick & 0xFF;
    set_u8(p, kOffTargetApp, app);
    set_u8(p, kOffTarget, app < kResearchApps ? r_.app_field[static_cast<std::size_t>(app)] & 0xFF : 0xFF);
    OPENMOO2_LOG_DEBUG("sim", "computer empire {} now researches technology {} of field {}", p, app, u8(p, kOffTarget));
    if (u8(p, kOffTarget) > 0x4A) {
        set_u8(p, kOffAiDone, 1);
    }
    return true;
}

std::optional<std::vector<Research::HumanChoice>> Research::human_choices(int p) const {
    OPENMOO2_LOG_TRACE("sim", "empire {}: research choices beside field {}", p, u8(p, kOffTarget));
    std::vector<HumanChoice> out;
    const int target = u8(p, kOffTarget);
    for (const int col : r_.column_order) {
        int f = r_.column_chain_start[static_cast<std::size_t>(col - 1)];
        int steps = 0;
        while (f != 0 && !(field_state(p, f) == 2 && f != target)) {
            f = r_.field_next[static_cast<std::size_t>(f)];
            if (++steps > kResearchFields) {
                return std::nullopt;
            }
        }
        if (f == 0) {
            continue;
        }
        HumanChoice c{col, f, {}};
        if (f < kFirstRepeatField) {
            for (const int a : r_.field_apps[static_cast<std::size_t>(f)]) {
                if (app_state(p, a) == 1 && c.apps.size() < 4) {
                    c.apps.push_back(a);
                }
            }
            if (c.apps.empty()) {
                c.apps.push_back(0);
            }
        } else {
            c.apps.push_back(f + 0x81);
        }
        out.push_back(std::move(c));
    }
    return out;
}

}  // namespace openmoo2::sim
