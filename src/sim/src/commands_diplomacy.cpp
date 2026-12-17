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
#include "openmoo2/sim/movement.hpp"
#include "watcom_sort.hpp"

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

bool may_hand_over(TurnState& ts, RecordTable& players, const TurnRules& rules, int star, int giver, int taker);
std::vector<int> offer_star_candidates(TurnState& ts, RecordTable& players, const TurnRules& rules, int giver,
                                       int taker);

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
    // The technologies `dip` gave an empire since the last call take effect now: the design lists, the star marks and
    // the empire's colonies and sums (0xE4204). The table and the generator go back to the turn state for it.
    void gained(const TurnRules& rules, Diplomacy& dip) {
        const std::vector<ResearchEffect> effects = dip.take_tech_effects();
        if (effects.empty()) {
            return;
        }
        DiplomacyState& d = ts_.diplomacy;
        ts_.rng = d.core.rng;
        std::swap(d.core.players, ts_.players);
        apply_tech_gain_effects(ts_, rules, effects);
        std::swap(d.core.players, ts_.players);
        d.core.rng = ts_.rng;
    }
    // The empire's counter-offers may name a system (0xE5BE3): the lookups read the galaxy tables and the table the
    // port borrowed.
    void offer_systems(const TurnRules& rules) {
        DiplomacyHooks& hooks = ts_.diplomacy.hooks;
        TurnState& ts = ts_;
        hooks.star_candidates = [&ts, &rules](int giver, int taker) {
            return offer_star_candidates(ts, ts.diplomacy.core.players, rules, giver, taker);
        };
        hooks.star_offer_ok = [&ts, &rules](int star, int giver, int taker) {
            return may_hand_over(ts, ts.diplomacy.core.players, rules, star, giver, taker);
        };
    }
    ~DiplomacyLoan() {
        DiplomacyState& d = ts_.diplomacy;
        d.hooks.star_candidates = nullptr;
        d.hooks.star_offer_ok = nullptr;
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

void hand_over(TurnState& ts, int star, int giver, int taker);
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
    int offered_star = -1;  // a counter-offer for a system: the star the player hands over
    {
        DiplomacyLoan loan(ts, officers);
        Diplomacy dip(ts.diplomacy, rules.diplomacy, rules.research);
        loan.offer_systems(rules);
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
                    return refuse(CommandRefusal::unsupported, std::format("empire {} asks for something the command "
                                                                           "cannot give (offer kind {})",
                                                                           other, reply.out_kind));
                }
                if (reply.out_kind == 2) {
                    offered_star = static_cast<int>(reply.out_star & 0xFF);
                }
                loan.gained(rules, dip);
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
    if (offered_star >= 0 && offered_star < ts.num_stars &&
        may_hand_over(ts, ts.players, rules, offered_star, a, other)) {
        hand_over(ts, offered_star, a, other);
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

constexpr std::int64_t kTechMax =
    0xC343CB00LL;  // the upper bound the original passes to the tech list: no limit in practice
constexpr int kStarOwnerMask = 0x38;
constexpr int kShipOwner = 0x63, kShipMode = 0x64, kShipPlace = 0x65;

// The list the demand's first three entries pick from (0x1A44D): empires met by both parties, other than both, that
// are not at war with the partner (kind 0), at war with it (1) or allied with it (2).
std::vector<int> demand_empires(const TurnState& ts, int human, int ai, int kind) {
    std::vector<int> out;
    for (int s = 0; s < ts.num_players; ++s) {
        if (s == human || s == ai || ts.players.u8(s, kFirstContact + ai) != 1 ||
            ts.players.u8(s, kFirstContact + human) != 1) {
            continue;
        }
        const int treaty = ts.players.i8(s, dip::kTreaty + ai);
        const bool listed = kind == 0 ? treaty < 4 : (kind == 1 ? treaty == 4 || treaty == 5 : treaty == 2);
        if (listed) {
            out.push_back(s);
        }
    }
    return out;
}

// "Remove fleet from my system" is usable while a ship of the partner stays in orbit at a star of the human that the
// partner does not share (0x1009C3).
bool partner_ship_in_my_system(const TurnState& ts, int human, int ai) {
    for (int i = ts.num_ships - 1; i >= 0; --i) {
        if (ts.ships.i8(i, kShipOwner) == ai && ts.ships.u8(i, kShipMode) == 0) {
            const int star = ts.ships.i16(i, kShipPlace);
            if (star < 0 || star >= ts.num_stars) {
                continue;
            }
            const int mask = ts.stars.u8(star, kStarOwnerMask);
            if ((mask >> human & 1) != 0 && (mask >> ai & 1) == 0) {
                return true;
            }
        }
    }
    return false;
}

// ---- the hand-over of a system (0xE4A09, 0xE4AB3, 0xE5B69, 0xFF666) ----
constexpr int kStarClaim = 0x67;  // s8 per empire: the empire that gets this empire's share of the system (-1 none)
constexpr int kStarColonized = 0x38;
constexpr int kStarOrbitsOff = 0x4A;
constexpr int kStarsPlanetColony = 0, kPlanetStar = 2, kColonyPop = 0xA, kPlayerCapital = 0x29, kPlayerRange = 0x324;

// 0xE5B69: the population of `owner`'s colonies at a star.
int star_population(const TurnState& ts, int owner, int star) {
    int sum = 0;
    for (int k = 4; k >= 0; --k) {
        const int planet = ts.stars.i16(star, kStarOrbitsOff + 2 * k);
        if (planet == -1) {
            continue;
        }
        const int colony = ts.planets.i16(planet, kStarsPlanetColony);
        if (colony != -1 && ts.colonies.i8(colony, 0) == owner) {
            sum += ts.colonies.u8(colony, kColonyPop);
        }
    }
    return sum;
}

// 0xFF666: the star is within the supply of the empire (or of an ally), range = the empire's ship range.
bool star_in_range(TurnState& ts, RecordTable& players, const TurnRules& rules, int star, int player) {
    MovementState& m = ts.movement_shell;
    m.num_stars = ts.num_stars;
    m.num_players = ts.num_players;
    std::swap(m.players, players);
    std::copy(ts.stars.bytes().begin(), ts.stars.bytes().end(), m.stars.bytes().begin());
    bool ok = false;
    {
        const Movement mv(m, rules.movement, rules.leaders);
        ok = mv.star_supplied(star, player, static_cast<int>(dipmath::s16(m.players.u16(player, kPlayerRange))));
    }
    std::swap(m.players, players);
    return ok;
}

// 0xE5CD4 and the sort of 0xE5BE3: the stars `giver` may offer to `taker` in a counter-offer, the giver's population
// there ascending (the byte sum wraps; the C library's sort decides equal ones). The stars are those the giver
// colonised, within the supply of the taker or its allies (0xFF5F8), without a colony of the giver that has the
// colony flag +0x13F; a giver with one colonised star only offers nothing. `players` is the table with the data (the
// turn state's, or the one the diplomacy port borrowed).
std::vector<int> offer_star_candidates(TurnState& ts, RecordTable& players, const TurnRules& rules, int giver,
                                       int taker) {
    constexpr int kColonyFlag = 0x13F;
    std::vector<std::pair<int, int>> list;  // (star, population byte)
    int colonised = 0;
    MovementState& m = ts.movement_shell;
    m.num_stars = ts.num_stars;
    m.num_players = ts.num_players;
    std::swap(m.players, players);
    std::copy(ts.stars.bytes().begin(), ts.stars.bytes().end(), m.stars.bytes().begin());
    {
        const Movement mv(m, rules.movement, rules.leaders);
        const int range = static_cast<int>(dipmath::s16(m.players.u16(taker, kPlayerRange)));
        for (int s = ts.num_stars - 1; s >= 0; --s) {
            if (((ts.stars.u8(s, kStarColonized) >> giver) & 1) == 0) {
                continue;
            }
            ++colonised;
            if (!mv.range_ok(s, taker, range)) {
                continue;
            }
            bool locked = false;
            int population = 0;
            for (int k = 4; k >= 0; --k) {
                const int planet = ts.stars.i16(s, kStarOrbitsOff + 2 * k);
                if (planet == -1) {
                    continue;
                }
                const int colony = ts.planets.i16(planet, kStarsPlanetColony);
                if (colony != -1 && ts.colonies.i8(colony, 0) == giver) {
                    population = (population + ts.colonies.u8(colony, kColonyPop)) & 0xFF;
                    locked = locked || ts.colonies.u8(colony, kColonyFlag) != 0;
                }
            }
            if (!locked) {
                list.emplace_back(s, population);
            }
        }
    }
    std::swap(m.players, players);
    if (colonised == 1) {
        list.clear();
    }
    watcom_sort<std::pair<int, int>>(list, [](const auto& x, const auto& y) { return x.second - y.second; }, true);
    std::vector<int> out;
    out.reserve(list.size());
    for (const auto& [star, population] : list) {
        out.push_back(star);
    }
    return out;
}

// 0xE4A09: the empire `giver` may hand the star over to `taker`: it is not the giver's home system, nothing is marked
// between the two yet, the star is in the taker's range and the giver keeps a colony somewhere else.
bool may_hand_over(TurnState& ts, RecordTable& players, const TurnRules& rules, int star, int giver, int taker) {
    const int capital = players.i16(giver, kPlayerCapital);
    if (capital != -1 && ts.planets.u8(capital, kPlanetStar) == star) {
        return false;
    }
    if (ts.stars.i8(star, kStarClaim + taker) == giver || ts.stars.i8(star, kStarClaim + giver) != -1) {
        return false;
    }
    if (!star_in_range(ts, players, rules, star, taker)) {
        return false;
    }
    for (int s = ts.num_stars - 1; s >= 0; --s) {
        if (s != star && ((ts.stars.u8(s, kStarColonized) >> giver) & 1) != 0) {
            return true;
        }
    }
    return false;
}

// 0xE4AB3: marks the star as handed over from `giver` to `taker` (the turn change moves the colonies).
void hand_over(TurnState& ts, int star, int giver, int taker) {
    const auto claim = [&](int k) { return kStarClaim + k; };
    ts.stars.w8(star, claim(giver), taker);
    for (int k = ts.num_players - 1; k >= 0; --k) {
        if (ts.stars.i8(star, claim(k)) == giver) {
            ts.stars.w8(star, claim(k), taker);
        }
    }
    if (ts.stars.i8(star, claim(taker)) != -1) {
        for (int k = ts.num_players - 1; k >= 0; --k) {
            if (ts.stars.i8(star, claim(k)) == taker) {
                ts.stars.w8(star, claim(k), ts.stars.u8(star, claim(taker)));
            }
        }
    }
}

// 0x1C417 and the system picker: the stars `giver` may hand over to `taker` (those with a colony of the giver).
std::vector<int> hand_over_stars(TurnState& ts, const TurnRules& rules, int giver, int taker) {
    std::vector<int> out;
    for (int s = 0; s < ts.num_stars; ++s) {
        if (((ts.stars.u8(s, kStarColonized) >> giver) & 1) != 0 &&
            may_hand_over(ts, ts.players, rules, s, giver, taker)) {
            out.push_back(s);
        }
    }
    return out;
}
CommandResult demand(TurnState& ts, const TurnRules& rules, PlayerId player, const Demand& o) {
    const int other = o.other;
    if (auto r = check_audience(ts, player, other); !r.ok()) {
        return r;
    }
    const int h = static_cast<int>(player);
    if (ts.players.i8(h, dip::kTreaty + other) >= 4) {
        return refuse(CommandRefusal::not_possible,
                      std::format("empire {} is at war with empire {}: no demands in an audience", h, other));
    }
    int third = 0;
    switch (o.kind) {
        case 0:
        case 1:
        case 2: {
            const auto list = demand_empires(ts, h, other, o.kind);
            if (std::ranges::find(list, static_cast<int>(o.target)) == list.end()) {
                return refuse(CommandRefusal::not_possible,
                              std::format("empire {} is not on the list of demand {} between empire {} and empire "
                                          "{} ({} empires listed)",
                                          o.target, o.kind, h, other, list.size()));
            }
            third = o.target;
            break;
        }
        case 3:
        case 4:
            if (ts.players.i16(other, dip::kTribute + 2 * h) > 0 || ts.players.i16(h, dip::kTribute + 2 * other) > 0) {
                return refuse(CommandRefusal::not_possible,
                              std::format("empires {} and {} already have a tribute arrangement", h, other));
            }
            break;
        case 5:
            break;
        case 6:
            break;  // checked below with the tech list
        case 7: {
            const auto stars = hand_over_stars(ts, rules, other, h);
            if (std::ranges::find(stars, static_cast<int>(o.target)) == stars.end()) {
                return refuse(CommandRefusal::not_possible,
                              std::format("star {} is not one empire {} may hand over to empire {} ({} stars listed)",
                                          o.target, other, h, stars.size()));
            }
            third = o.target;
            break;
        }
        case 8:
            if (!partner_ship_in_my_system(ts, h, other)) {
                return refuse(CommandRefusal::not_possible,
                              std::format("no ship of empire {} stays at a system of empire {} that it does not share",
                                          other, h));
            }
            break;
        default:
            return refuse(CommandRefusal::bad_proposal,
                          std::format("demand {} does not exist (0 war on, 1 peace with, 2 break alliance with, 3 and "
                                      "4 tribute, 5 stop spying, 6 technology, 7 system, 8 remove fleet)",
                                      o.kind));
    }
    const OfficerBonuses officers = officer_bonuses(ts, rules);
    CommandResult out;
    {
        DiplomacyLoan loan(ts, officers);
        Diplomacy dip(ts.diplomacy, rules.diplomacy, rules.research);
        if (o.kind == 6) {
            const auto list = dip.tech_offer_list(h, other, 0, kTechMax, true);
            if (std::ranges::none_of(list, [&](const auto& e) { return e.first == static_cast<int>(o.target); })) {
                return refuse(CommandRefusal::not_possible,
                              std::format("technology {} is not on the list empire {} may demand of empire {}",
                                          o.target, h, other));
            }
            third = o.target;
        }
        const DemandAnswer answer =
            dip.demand_answer(h, other, o.kind, third, o.kind == 7 ? star_population(ts, other, third) : 0);
        dip.refusal_penalty(h, other);  // the handler's own penalty after the answer
        out.answer = answer.accepted ? 1 : 0;
        out.reply = answer.message;
        if (answer.accepted) {
            switch (o.kind) {
                case 0:
                case 1:
                case 2:
                    ts.diplomacy.core.players.w8(other, dip::kPending + third, o.kind);
                    break;
                case 3:
                case 4:
                    dip.set_tribute(other, h, o.kind == 3 ? 1 : 2);
                    break;
                case 6:
                    dip.gain_tech(h, third);
                    loan.gained(rules, dip);
                    break;
                case 8:
                    dip.start_leave_timer(other, h);
                    break;
                default:
                    break;
            }
        }
    }
    if (o.kind == 7 && out.answer == 1 && may_hand_over(ts, ts.players, rules, third, other, h)) {
        hand_over(ts, third, other, h);
    }
    out.message = std::format("empire {} demanded {} (target {}) of empire {}: {}", h, o.kind, o.target, other,
                              out.answer == 1 ? "accepted" : "refused");
    return out;
}

std::int32_t treasury_of(const TurnState& ts, int p) {
    return static_cast<std::int32_t>(ts.players.u32(p, dip::kTreasury));
}

// The amounts the money gift offers (0x1D237): five choices out of the player's treasury, each shown only while the
// treasury covers it (a treasury below 100 BC offers the multiples of 20).
std::vector<int> money_gift_options(std::int64_t treasury) {
    std::int64_t t = std::min<std::int64_t>(treasury, 32000);
    const int s = static_cast<int>(dipmath::s16(t / 20)) * 20;
    std::vector<int> out;
    if (s < 100) {
        for (int k = 1; k <= s / 20; ++k) {
            out.push_back(20 * k);
        }
        return out;
    }
    out = {(s / 100) * 20, (s * 2 / 5 / 20) * 20, (s * 3 / 5 / 20) * 20, (s * 4 / 5 / 20) * 20, (s / 20) * 20};
    return out;
}

CommandResult offer_gift(TurnState& ts, const TurnRules& rules, PlayerId player, const OfferGift& o) {
    const int other = o.other;
    if (auto r = check_audience(ts, player, other); !r.ok()) {
        return r;
    }
    const int h = static_cast<int>(player);
    switch (o.kind) {
        case 0:
        case 1:
            if (ts.players.i16(other, dip::kTribute + 2 * h) > 0 || ts.players.i16(h, dip::kTribute + 2 * other) > 0) {
                return refuse(CommandRefusal::not_possible,
                              std::format("empires {} and {} already have a tribute arrangement", h, other));
            }
            break;
        case 2:
        case 3:
            break;  // checked below
        case 4: {
            const auto options = money_gift_options(treasury_of(ts, h));
            if (treasury_of(ts, h) <= 100 || std::ranges::find(options, static_cast<int>(o.amount)) == options.end()) {
                return refuse(CommandRefusal::not_possible,
                              std::format("empire {} cannot offer {} BC (treasury {}): the gift menu offers {} amounts",
                                          h, o.amount, treasury_of(ts, h), options.size()));
            }
            break;
        }
        default:
            return refuse(CommandRefusal::bad_proposal,
                          std::format("gift {} does not exist (0 tribute 5%, 1 tribute 10%, 2 technology, 3 system, 4 "
                                      "money)",
                                      o.kind));
    }
    if (o.kind == 3) {
        const auto stars = hand_over_stars(ts, rules, h, other);
        if (std::ranges::find(stars, static_cast<int>(o.amount)) == stars.end()) {
            return refuse(CommandRefusal::not_possible,
                          std::format("star {} is not one empire {} may hand over to empire {} ({} stars listed)",
                                      o.amount, h, other, stars.size()));
        }
    }
    const OfficerBonuses officers = officer_bonuses(ts, rules);
    CommandResult out;
    {
        DiplomacyLoan loan(ts, officers);
        Diplomacy dip(ts.diplomacy, rules.diplomacy, rules.research);
        switch (o.kind) {
            case 0:
            case 1:
                dip.set_tribute(h, other, o.kind == 0 ? 1 : 2);
                out.reply = dip.gift_thanks(h, other, 2, o.kind == 0 ? 1 : 2);
                dip.remember_gift(other, h, true);
                break;
            case 2: {
                const auto list = dip.tech_offer_list(other, h, 0, kTechMax, true);
                if (std::ranges::none_of(list, [&](const auto& e) { return e.first == static_cast<int>(o.amount); })) {
                    return refuse(CommandRefusal::not_possible,
                                  std::format("technology {} is not on the list empire {} may give to empire {}",
                                              o.amount, h, other));
                }
                dip.gain_tech(other, o.amount);
                loan.gained(rules, dip);
                out.reply = dip.gift_thanks(h, other, 3, o.amount);
                dip.remember_gift(other, h, true);
                dip.swap_list_draw();  // the swap list rebuilt after a gift draws once
                break;
            }
            case 3:
                out.reply = dip.gift_thanks(h, other, 4, o.amount, star_population(ts, h, o.amount));
                dip.remember_gift(other, h, true);
                break;
            default: {
                ts.diplomacy.core.players.w32(
                    h, dip::kTreasury,
                    static_cast<std::int32_t>(ts.diplomacy.core.players.u32(h, dip::kTreasury)) - o.amount);
                ts.diplomacy.core.players.w32(
                    other, dip::kTreasury,
                    static_cast<std::int32_t>(ts.diplomacy.core.players.u32(other, dip::kTreasury)) + o.amount);
                out.reply = dip.gift_thanks(h, other, 1, o.amount);
                if (o.amount >= (ts.stardate - 35000) * 5) {
                    dip.remember_gift(other, h, true);
                }
                break;
            }
        }
    }
    if (o.kind == 3 && may_hand_over(ts, ts.players, rules, o.amount, h, other)) {
        hand_over(ts, o.amount, h, other);
    }
    out.answer = 1;
    out.message = std::format("empire {} gave empire {} a gift of kind {} ({})", h, other, o.kind, o.amount);
    return out;
}

// The audience's "exchange technology" after the player agreed (0x1CB4D): `take` is a technology of the empire that the
// player may get, `give` the technology the empire wants for it (0 = nothing of the player's is worth as much: the
// empire is not interested). The lists the menu shows are built with a draw (`Diplomacy::swap_lists`), so the command
// carries the chosen line and checks only that both technologies can change hands.
CommandResult exchange_tech(TurnState& ts, const TurnRules& rules, PlayerId player, const ExchangeTech& o) {
    const int other = o.other;
    if (auto r = check_audience(ts, player, other); !r.ok()) {
        return r;
    }
    const int h = static_cast<int>(player);
    const OfficerBonuses officers = officer_bonuses(ts, rules);
    CommandResult out;
    {
        DiplomacyLoan loan(ts, officers);
        Diplomacy dip(ts.diplomacy, rules.diplomacy, rules.research);
        const auto takes = dip.tech_offer_list(h, other, 0, kTechMax, false);
        if (std::ranges::none_of(takes, [&](const auto& e) { return e.first == static_cast<int>(o.take); })) {
            return refuse(CommandRefusal::not_possible,
                          std::format("technology {} is not one empire {} may get from empire {}", o.take, h, other));
        }
        if (o.give == 0) {
            Diplomacy::I message = 0xAE;  // "not interested"
            dip.grumpy_reply(other, h, message);
            out.answer = 0;
            out.reply = static_cast<std::int32_t>(message);
        } else {
            const auto gives = dip.tech_offer_list(other, h, 0, kTechMax, false);
            if (o.give != 1 &&
                std::ranges::none_of(gives, [&](const auto& e) { return e.first == static_cast<int>(o.give); })) {
                return refuse(
                    CommandRefusal::not_possible,
                    std::format("technology {} is not one empire {} may give to empire {}", o.give, h, other));
            }
            dip.relation_event(12, h, other, 0);
            dip.gain_tech(h, o.take);
            loan.gained(rules, dip);
            dip.gain_tech(other, o.give);
            loan.gained(rules, dip);
            dip.swap_list_draw();  // the exchange lists are rebuilt
            dip.refusal_penalty(h, other);
            constexpr int kComponent = dip::kRel0 + dip::kRelStep * 2;
            ts.diplomacy.core.players.w16(h, kComponent + 2 * other,
                                          ts.diplomacy.core.players.i16(h, kComponent + 2 * other) - 20);
            out.answer = 1;
        }
    }
    out.message = std::format("empire {} exchanged technology {} for {} with empire {}: {}", h, o.give, o.take, other,
                              out.answer == 1 ? "done" : "not interested");
    return out;
}
}  // namespace

AudienceOffers audience_offers(TurnState& ts, const DiplomacyRules& diplomacy, const ResearchRules& research,
                               PlayerId player, int other) {
    AudienceOffers out;
    const int h = static_cast<int>(player);
    if (!check_audience(ts, player, other).ok()) {
        return out;
    }
    const bool war = ts.players.i8(h, dip::kTreaty + other) >= 4;
    const bool tribute_free =
        ts.players.i16(other, dip::kTribute + 2 * h) <= 0 && ts.players.i16(h, dip::kTribute + 2 * other) <= 0;
    for (int kind = 0; kind < 3; ++kind) {
        for (const int e : demand_empires(ts, h, other, kind)) {
            out.demand_empires[static_cast<std::size_t>(kind)].push_back(static_cast<std::uint8_t>(e));
        }
    }
    {
        const OfficerBonuses officers;  // the lists do not depend on the officers
        const Rng saved = ts.rng;
        DiplomacyLoan loan(ts, officers);
        Diplomacy dip(ts.diplomacy, diplomacy, research);
        for (const auto& e : dip.tech_offer_list(h, other, 0, kTechMax, true)) {
            out.demand_techs.push_back(static_cast<std::uint16_t>(e.first));
        }
        for (const auto& e : dip.tech_offer_list(other, h, 0, kTechMax, true)) {
            out.gift_techs.push_back(static_cast<std::uint16_t>(e.first));
        }
        // The audience that opened drew two numbers (the greeting) before it built the lists (verified live).
        dip.swap_list_draw();
        dip.swap_list_draw();
        for (const auto& e : dip.swap_lists(h, other)) {
            out.exchange.emplace_back(static_cast<std::uint16_t>(e.take), static_cast<std::uint16_t>(e.give));
        }
        (void)dip.take_tech_effects();
        ts.diplomacy.core.rng = saved;  // the lists are built with a draw that the game state does not keep
    }

    out.demand = {!war && !out.demand_empires[0].empty(),
                  !war && !out.demand_empires[1].empty(),
                  !war && !out.demand_empires[2].empty(),
                  !war && tribute_free,
                  !war && tribute_free,
                  !war,
                  !war && !out.demand_techs.empty(),
                  false,  // a system: the hand-over is not modelled
                  !war && partner_ship_in_my_system(ts, h, other)};
    out.gift_money = money_gift_options(treasury_of(ts, h));
    out.gift = {tribute_free, tribute_free, !out.gift_techs.empty(), false,
                treasury_of(ts, h) > 100 && !out.gift_money.empty()};
    return out;
}

bool is_diplomacy_order(const Command& command) {
    return std::holds_alternative<ProposeTreaty>(command.order) || std::holds_alternative<BreakTreaty>(command.order) ||
           std::holds_alternative<DeclareWar>(command.order) || std::holds_alternative<Surrender>(command.order) ||
           std::holds_alternative<ToggleIgnore>(command.order) || std::holds_alternative<SetSpyMode>(command.order) ||
           std::holds_alternative<Demand>(command.order) || std::holds_alternative<OfferGift>(command.order) ||
           std::holds_alternative<ExchangeTech>(command.order);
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
            } else if constexpr (std::is_same_v<T, Demand>) {
                return demand(ts, rules, command.player, order);
            } else if constexpr (std::is_same_v<T, OfferGift>) {
                return offer_gift(ts, rules, command.player, order);
            } else if constexpr (std::is_same_v<T, ExchangeTech>) {
                return exchange_tech(ts, rules, command.player, order);
            } else {
                return refuse(CommandRefusal::unsupported, "not a diplomacy order");
            }
        },
        command.order);
}

std::vector<int> systems_to_hand_over(TurnState& ts, const TurnRules& rules, int giver, int taker) {
    if (giver < 0 || taker < 0 || giver >= ts.num_players || taker >= ts.num_players || giver == taker) {
        return {};
    }
    return hand_over_stars(ts, rules, giver, taker);
}

}  // namespace openmoo2::sim
