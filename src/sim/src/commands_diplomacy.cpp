// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Player commands of the diplomacy screen and the audience scene (docs/re/diplomacy-actions.md, issue #190): treaty
// proposals, ending treaties, declaring war, surrender, the ignore and spy-mode buttons. The rules are the ported
// diplomacy code; this file is the glue the original's audience handlers contain: which routine runs after which, the
// extra relation penalties, and the checks of the menu's dim entries.
#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "command_support.hpp"
#include "diplomacy_math.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/leaders.hpp"

namespace openmoo2::sim {

namespace {

constexpr int kEliminated = 0x24;
constexpr int kIgnoreMask = 0xE60;  // u8: bit o = the empire o is ignored
constexpr int kSpies = 0xE57;       // u8 per empire: low 6 bits the spy count, top two bits the mode
constexpr int kFirstContact = dip::kContact;
constexpr int kGovernment = 0x89F;
constexpr int kTradePick = 0x8B7;
constexpr int kColonyCount = 0x5A2;     // s16: counter the treaty values scale with (trade)
constexpr int kTradeValue = 0x5A4;      // s16 per empire: the trade treaty's value
constexpr int kTradeValueNow = 0x5B4;   // s16 per empire
constexpr int kResearchCount = 0x5C4;   // s16: counter the research values scale with
constexpr int kResearchValue = 0x5C6;   // s16 per empire
constexpr int kResearchValue2 = 0x5D6;  // s16 per empire
constexpr int kLeaderOwner = 0x3A, kLeaderStatus = 0x39, kLeaderSkills = 0x26;

CommandResult refuse(CommandRefusal why, std::string message) {
    CommandResult r;
    r.refusal = why;
    r.message = std::move(message);
    return r;
}

// The bonuses of the best officer of every empire: the diplomacy value added to the AI's answer score (callee of the
// answer routine, docs/re/leaders.md skills 4 and 5) and the treaty factor (skills 50 and 51, 0x101BA4). They only
// depend on the leader table, which no diplomacy command changes.
struct OfficerBonuses {
    std::array<int, 8> diplomacy{};
    std::array<int, 8> treaty{};
};

OfficerBonuses officer_bonuses(TurnState& ts, const TurnRules& rules) {
    OfficerBonuses out;
    LeaderState& st = ts.leader_state;
    std::swap(st.leaders, ts.leaders);
    std::swap(st.players, ts.players);
    const Leaders leaders(st, rules.leaders);
    for (int lid = 0; lid < kLeaderSlotCount; ++lid) {
        const int owner = st.leaders.i8(lid, kLeaderOwner);
        if (owner < 0 || owner >= 8) {
            continue;
        }
        const int status = st.leaders.u8(lid, kLeaderStatus);
        const int skills_hi = st.leaders.u8(lid, kLeaderSkills);
        const int skills_treaty = st.leaders.u8(lid, kLeaderSkills + 2);
        const auto idx = static_cast<std::size_t>(owner);
        if (status <= 1 && (skills_hi & 0x30) != 0) {
            const int per = (skills_hi & 0x20) != 0 ? 15 : 10;
            out.diplomacy[idx] = std::max(out.diplomacy[idx], (leaders.officer_level(lid) + 1) * per);
        }
        if (status < 3 && (skills_treaty & 0x0C) != 0) {
            const int per = (skills_treaty & 0x08) != 0 ? 15 : 10;
            out.treaty[idx] = std::max(out.treaty[idx], (leaders.officer_level(lid) + 1) * per);
        }
    }
    std::swap(st.leaders, ts.leaders);
    std::swap(st.players, ts.players);
    return out;
}

// The diplomacy port borrows the turn state's player table and generator for one command (no copy of the table).
class DiplomacyLoan {
public:
    DiplomacyLoan(TurnState& ts, const OfficerBonuses& officers) : ts_(ts) {
        DiplomacyState& d = ts.diplomacy;
        std::swap(d.core.players, ts.players);
        d.core.num_players = ts.num_players;
        d.core.options = ts.options;
        d.core.options.difficulty = ts.difficulty;
        d.core.options.stardate_x10 = ts.stardate;
        d.galaxy_size = ts.galaxy_size;
        d.core.rng = ts.rng;
        saved_hook_ = d.hooks.leader_bonus;
        if (!d.hooks.leader_bonus) {
            d.hooks.leader_bonus = [officers](int p) {
                return p >= 0 && p < 8 ? officers.diplomacy[static_cast<std::size_t>(p)] : 0;
            };
        }
    }
    DiplomacyLoan(const DiplomacyLoan&) = delete;
    DiplomacyLoan& operator=(const DiplomacyLoan&) = delete;
    ~DiplomacyLoan() {
        DiplomacyState& d = ts_.diplomacy;
        ts_.rng = d.core.rng;
        d.core.rng.set_log(nullptr);
        std::swap(d.core.players, ts_.players);
        d.hooks.leader_bonus = saved_hook_;
        d.effects.clear();
    }

private:
    TurnState& ts_;
    std::function<int(int)> saved_hook_{};
};

// The empire numbers of a diplomacy command: the player must be in the game, `other` a different living empire.
CommandResult check_pair(const TurnState& ts, PlayerId player, int other) {
    if (static_cast<int>(player) >= ts.num_players || ts.players.u8(player, kEliminated) != 0) {
        return refuse(CommandRefusal::unknown_player,
                      std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
    }
    if (other < 0 || other >= ts.num_players || other == static_cast<int>(player) ||
        ts.players.u8(other, kEliminated) != 0) {
        return refuse(
            CommandRefusal::unknown_player,
            std::format("empire {} is no other living empire of the game ({} empires)", other, ts.num_players));
    }
    return {};
}

// The audience: a met AI empire that is willing to talk.
CommandResult check_audience(const TurnState& ts, PlayerId player, int other) {
    if (auto r = check_pair(ts, player, other); !r.ok()) {
        return r;
    }
    if (ts.players.u8(player, kFirstContact + other) == 0) {
        return refuse(CommandRefusal::no_contact, std::format("empire {} has not met empire {}", player, other));
    }
    if (ts.players.u8(other, 0x28) == 100) {
        return refuse(CommandRefusal::unsupported,
                      std::format("empire {} is a human: audiences between humans (network "
                                  "games) are not modelled",
                                  other));
    }
    int worst = 0x7FFF;
    for (int j = 0; j < 4; ++j) {
        worst = std::min(worst, static_cast<int>(ts.players.i16(player, dip::kRel0 + dip::kRelStep * j + 2 * other)));
    }
    if (worst < -99 || ts.diplomacy.mode == 2 || ts.diplomacy.mode == 3) {
        return refuse(CommandRefusal::will_not_talk,
                      std::format("empire {} will not talk to empire {} (worst relation {}, diplomacy mode {})", other,
                                  player, worst, ts.diplomacy.mode));
    }
    return {};
}

// The treaty values a new trade or research treaty gets (0x101EE3 and 0x101F82 with their callees).
int treaty_halves(int a_count, int b_count) {
    return (std::min(a_count, b_count)) / 2;
}

int research_value(int count, int government) {
    switch (government) {
        case 0:
            return count / 2;
        case 1:
            return (count * 3) / 4;
        case 4:
            return (count * 3) / 2;
        case 5:
            return (count * 7) / 4;
        default:
            return count;
    }
}

void sign_trade(RecordTable& pl, const OfficerBonuses& officers, int a, int b) {
    const int x = static_cast<int>(dipmath::s16(treaty_halves(pl.i16(a, kColonyCount), pl.i16(b, kColonyCount))));
    for (const auto& [p, q] : {std::pair{a, b}, std::pair{b, a}}) {
        const int gov = pl.u8(p, kGovernment);
        int factor = 100;
        if (gov > 3) {
            factor = gov < 5 ? 150 : (gov == 5 ? 175 : 100);
        }
        if (pl.u8(p, kTradePick) != 0) {
            factor += 50;
        }
        pl.w8(p, dip::kTrade + q, 1);
        pl.w16(p, kTradeValue + 2 * q, -x);
        pl.w16(p, kTradeValueNow + 2 * q, (x * (factor + officers.treaty[static_cast<std::size_t>(p)])) / 100);
    }
}

void sign_research(RecordTable& pl, int a, int b) {
    const int y = static_cast<int>(dipmath::s16(treaty_halves(pl.i16(a, kResearchCount), pl.i16(b, kResearchCount))));
    for (const auto& [p, q] : {std::pair{a, b}, std::pair{b, a}}) {
        pl.w8(p, dip::kResearch + q, 1);
        pl.w16(p, kResearchValue + 2 * q, -y);
        pl.w16(p, kResearchValue2 + 2 * q, research_value(y, pl.u8(p, kGovernment)));
    }
}

// Recalculates both empires' sums (0xE2710) after a treaty changed the trade or research they get.
void recalc_empires(TurnState& ts, const TurnRules& rules, int a, int b) {
    cmd::EconomyLoan loan(ts);
    Economy economy(ts.economy_shell, rules.economy);
    economy.player_stats(a);
    economy.player_stats(b);
}

constexpr std::array<int, 5> kProposals{1, 2, 3, 7, 8};

CommandResult propose_treaty(TurnState& ts, const TurnRules& rules, PlayerId player, const ProposeTreaty& o) {
    const int other = o.other;
    if (auto r = check_audience(ts, player, other); !r.ok()) {
        return r;
    }
    if (std::ranges::find(kProposals, static_cast<int>(o.kind)) == kProposals.end()) {
        return refuse(
            CommandRefusal::bad_proposal,
            std::format("treaty proposal {} does not exist (1 pact, 2 alliance, 3 peace, 7 trade, 8 research)",
                        o.kind));
    }
    const OfficerBonuses officers = officer_bonuses(ts, rules);
    const RecordTable players_before = ts.players;  // restored when a later check refuses after the answer drew numbers
    const Rng rng_before = ts.rng;
    const int a = static_cast<int>(player);
    CommandResult out;
    bool bond_pair = false;
    {
        DiplomacyLoan loan(ts, officers);
        Diplomacy dip(ts.diplomacy, rules.diplomacy, rules.research);
        if (dip.can_change_treaty(a, other, o.kind) != 1) {
            return refuse(CommandRefusal::not_possible,
                          std::format("empire {} cannot propose treaty {} to empire {} now (nothing to change or not "
                                      "allowed in the current state)",
                                      a, o.kind, other));
        }
        const AudienceReply reply = dip.audience_answer(other, a, o.kind);
        const bool plain_accept = reply.cls == 3;
        const bool refused = reply.cls == 0;
        const bool counter = !plain_accept && !refused;
        bool accepted = plain_accept;
        out.reply = reply.has_message ? reply.message : 0;
        if (counter) {
            dip.write_offer_queue(other, a);  // the empire queued its offer in both records before it asked
            out.offer_kind = reply.out_kind;
            out.offer_bc = static_cast<std::int32_t>(dipmath::s16(reply.out_bc));
            out.offer_tech = static_cast<std::int32_t>(reply.out_tech);
            out.offer_star = static_cast<std::int32_t>(reply.out_star);
            out.offer_tribute = static_cast<std::int32_t>(dipmath::s16(reply.out_treaty));
            if (o.accept_counter) {
                if (!dip.apply_counter_offer(a, other, reply)) {
                    // Nothing may change on a refusal: the loan hands the restored table and generator back.
                    ts.diplomacy.core.players = players_before;
                    ts.diplomacy.core.rng = rng_before;
                    return refuse(
                        CommandRefusal::unsupported,
                        std::format("empire {} asks for a system in exchange; the hand-over of a system is not "
                                    "modelled yet",
                                    other));
                }
                accepted = true;
                static constexpr std::array<int, 9> kAccepted{0, 0x83, 0x84, 0x87, 0, 0, 0, 0x85, 0x86};
                out.reply = kAccepted[o.kind];
            } else {
                out.reply = 0x8A;
            }
        }
        dip.refusal_penalty(a, other);
        const int comp = (o.kind == 7 || o.kind == 8) ? 1 : (o.kind == 3 ? 3 : 0);
        const int off = dip::kRel0 + dip::kRelStep * comp;
        ts.diplomacy.core.players.w16(a, off + 2 * other, ts.diplomacy.core.players.i16(a, off + 2 * other) - 20);
        out.answer = accepted ? 1 : 0;
        if (accepted) {
            if (o.kind == 7 || o.kind == 8) {
                dip.add_treaty_bond(a, other);
                bond_pair = true;
            } else if (o.kind == 3) {
                dip.make_peace(a, other);
            } else {
                dip.set_treaty(a, other, o.kind);
            }
        }
        if (dip.failed()) {
            out.message = "a research call the original would not leave";
        }
    }
    if (bond_pair) {
        if (o.kind == 7) {
            sign_trade(ts.players, officers, a, other);
        } else {
            sign_research(ts.players, a, other);
        }
        recalc_empires(ts, rules, a, other);
    }
    out.message = std::format("empire {} proposed treaty {} to empire {}: {}{}", a, o.kind, other,
                              out.answer == 1 ? "accepted" : "not accepted",
                              out.offer_kind != 0 ? std::format(" (counter-offer kind {})", out.offer_kind) : "");
    return out;
}

CommandResult break_treaty(TurnState& ts, const TurnRules& rules, PlayerId player, const BreakTreaty& o) {
    const int other = o.other;
    if (auto r = check_audience(ts, player, other); !r.ok()) {
        return r;
    }
    const int a = static_cast<int>(player);
    const RecordTable& pl = ts.players;
    bool possible = false;
    switch (o.which) {
        case 1:
            possible = pl.u8(a, dip::kTreaty + other) == 1;
            break;
        case 2:
            possible = pl.u8(a, dip::kTreaty + other) == 2;
            break;
        case 7:
            possible = pl.u8(a, dip::kTrade + other) == 1;
            break;
        case 8:
            possible = pl.u8(a, dip::kResearch + other) == 1;
            break;
        case 9:
            possible = pl.i16(a, dip::kTribute + 2 * other) > 0;
            break;
        default:
            return refuse(
                CommandRefusal::bad_proposal,
                std::format("ending {} does not exist (1 pact, 2 alliance, 7 trade, 8 research, 9 tribute)", o.which));
    }
    if (!possible) {
        return refuse(CommandRefusal::not_possible,
                      std::format("empire {} has nothing of kind {} with empire {} to end", a, o.which, other));
    }
    const OfficerBonuses officers = officer_bonuses(ts, rules);
    CommandResult out;
    {
        DiplomacyLoan loan(ts, officers);
        Diplomacy dip(ts.diplomacy, rules.diplomacy, rules.research);
        switch (o.which) {
            case 1:
            case 2:
                dip.break_treaty(a, other);
                break;
            case 7:
                dip.end_trade(a, other);
                break;
            case 8:
                dip.end_research(a, other);
                break;
            default:
                dip.end_tribute(a, other);
                break;
        }
        out.reply = dip.break_reaction(o.which, a, other);
    }
    // The sums of the two empires are not recalculated here: the original does it with its next economy pass.
    out.message = std::format("empire {} ended {} with empire {}", a, o.which, other);
    return out;
}

CommandResult declare_war(TurnState& ts, const TurnRules& rules, PlayerId player, const DeclareWar& o) {
    const int other = o.other;
    const int a = static_cast<int>(player);
    CommandResult checked = o.at_once ? check_audience(ts, player, other) : check_pair(ts, player, other);
    if (!checked.ok()) {
        return checked;
    }
    if (!o.at_once && ts.players.u8(a, kFirstContact + other) == 0) {
        return refuse(CommandRefusal::no_contact, std::format("empire {} has not met empire {}", a, other));
    }
    if (ts.players.u8(a, dip::kTreaty + other) >= 4) {
        return refuse(CommandRefusal::not_possible,
                      std::format("empire {} is already at war with empire {}", a, other));
    }
    if (!o.at_once) {
        ts.players.w8(a, dip::kPending + other, 0);
        CommandResult out;
        out.message = std::format("empire {} will declare war on empire {} when the turn ends", a, other);
        return out;
    }
    CommandResult out;
    // The reply text is chosen before the war starts (it looks at the pair's treaty then).
    const bool grudge = ts.players.u8(other, dip::kPers) == 4 && ts.players.u8(a, 0x727 + other) == 0 &&
                        (ts.players.u8(other, dip::kTreaty + a) == 1 || ts.players.u8(other, dip::kTreaty + a) == 2);
    out.reply = grudge ? 0x42 : 0xA0;
    const OfficerBonuses officers = officer_bonuses(ts, rules);
    {
        DiplomacyLoan loan(ts, officers);
        Diplomacy dip(ts.diplomacy, rules.diplomacy, rules.research);
        dip.declare_war(a, other);
        dip.refusal_penalty(a, other);
    }
    out.message = std::format("empire {} declared war on empire {}", a, other);
    return out;
}

CommandResult surrender(TurnState& ts, const TurnRules& rules, PlayerId player, const Surrender& o) {
    const int other = o.other;
    if (auto r = check_audience(ts, player, other); !r.ok()) {
        return r;
    }
    const int a = static_cast<int>(player);
    CouncilState& cs = ts.council;
    std::swap(cs.players, ts.players);
    cs.num_players = ts.num_players;
    Council council(cs, rules.council);
    CommandResult out;
    if (!council.may_surrender(a, other)) {
        out = refuse(CommandRefusal::not_possible,
                     std::format("empire {} cannot surrender to empire {} (it serves somebody already, or empire {} "
                                 "serves empire {})",
                                 a, other, other, a));
    } else {
        council.surrender(a, other);
        out.message = std::format("empire {} surrendered to empire {}", a, other);
    }
    std::swap(cs.players, ts.players);
    return out;
}

CommandResult toggle_ignore(TurnState& ts, PlayerId player, const ToggleIgnore& o) {
    if (auto r = check_pair(ts, player, o.other); !r.ok()) {
        return r;
    }
    if (ts.players.u8(player, kFirstContact + o.other) == 0) {
        return refuse(CommandRefusal::no_contact, std::format("empire {} has not met empire {}", player, o.other));
    }
    const int mask = ts.players.u8(player, kIgnoreMask) ^ (1 << o.other);
    ts.players.w8(player, kIgnoreMask, mask);
    CommandResult out;
    out.message = std::format("empire {} {} empire {}", player,
                              (mask >> o.other & 1) != 0 ? "ignores" : "no longer ignores", o.other);
    return out;
}

CommandResult set_spy_mode(TurnState& ts, PlayerId player, const SetSpyMode& o) {
    if (auto r = check_pair(ts, player, o.other); !r.ok()) {
        return r;
    }
    if (ts.players.u8(player, kFirstContact + o.other) == 0) {
        return refuse(CommandRefusal::no_contact, std::format("empire {} has not met empire {}", player, o.other));
    }
    if (o.mode > 2) {
        return refuse(CommandRefusal::bad_proposal, std::format("spy mode {} does not exist (0 espionage, 1 sabotage, "
                                                                "2 hide)",
                                                                o.mode));
    }
    const int old = ts.players.u8(player, kSpies + o.other);
    ts.players.w8(player, kSpies + o.other, (old & 0x3F) | (o.mode << 6));
    CommandResult out;
    out.message = std::format("empire {}: spies at empire {} set to mode {}", player, o.other, o.mode);
    return out;
}

}  // namespace

bool is_diplomacy_order(const Command& command) {
    return std::holds_alternative<ProposeTreaty>(command.order) || std::holds_alternative<BreakTreaty>(command.order) ||
           std::holds_alternative<DeclareWar>(command.order) || std::holds_alternative<Surrender>(command.order) ||
           std::holds_alternative<ToggleIgnore>(command.order) || std::holds_alternative<SetSpyMode>(command.order);
}

CommandResult apply_diplomacy_command(TurnState& ts, const TurnRules& rules, const Command& command) {
    return std::visit(
        [&](const auto& order) -> CommandResult {
            using T = std::decay_t<decltype(order)>;
            if constexpr (std::is_same_v<T, ProposeTreaty>) {
                return propose_treaty(ts, rules, command.player, order);
            } else if constexpr (std::is_same_v<T, BreakTreaty>) {
                return break_treaty(ts, rules, command.player, order);
            } else if constexpr (std::is_same_v<T, DeclareWar>) {
                return declare_war(ts, rules, command.player, order);
            } else if constexpr (std::is_same_v<T, Surrender>) {
                return surrender(ts, rules, command.player, order);
            } else if constexpr (std::is_same_v<T, ToggleIgnore>) {
                return toggle_ignore(ts, command.player, order);
            } else if constexpr (std::is_same_v<T, SetSpyMode>) {
                return set_spy_mode(ts, command.player, order);
            } else {
                return refuse(CommandRefusal::unsupported, "not a diplomacy order");
            }
        },
        command.order);
}

}  // namespace openmoo2::sim
