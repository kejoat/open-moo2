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
#include "diplomacy_galaxy.hpp"
#include "diplomacy_math.hpp"
#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "turn_campaign.hpp"
#include "watcom_sort.hpp"

namespace openmoo2::sim {

namespace {

// Offsets in the player record.
constexpr int kEliminated = 0x24;
constexpr int kIgnoreMask = 0xE60;  // u8: bit o = the empire o is ignored
constexpr int kSpies = 0xE57;       // u8 per empire: low 6 bits the spy count, top two bits the mode
constexpr int kFirstContact = dip::kContact;
constexpr int kGovernment = 0x89F;
constexpr int kTradePick = 0x8B7;
constexpr int kTradeValue = 0x5A4;      // s16 per empire: the trade treaty's value
constexpr int kTradeValueNow = 0x5B4;   // s16 per empire
constexpr int kResearchCount = 0x5C4;   // s16: counter the research values scale with
constexpr int kResearchValue = 0x5C6;   // s16 per empire
constexpr int kResearchValue2 = 0x5D6;  // s16 per empire

// A refused order: the reason and the message for the player.
CommandResult refuse(CommandRefusal why, std::string message) {
    OPENMOO2_LOG_DEBUG("sim", "diplomacy order refused ({}): {}", to_string(why), message);
    CommandResult r;
    r.refusal = why;
    r.message = std::move(message);
    return r;
}

// The audience has the small menu of four entries: one of the two empires has that race pick (0x16C4E).
bool small_menu(const RecordTable& players, int a, int b) {
    return players.u8(a, dip::kPickB2) == 1 || players.u8(b, dip::kPickB2) == 1;
}

// The diplomacy port borrows the turn state's player table and generator for one command (no copy of the table).
class DiplomacyLoan {
public:
    // With the rules the port can ask the galaxy tables (officers, fleets, the systems an empire may offer).
    explicit DiplomacyLoan(TurnState& ts, const TurnRules* rules = nullptr) : ts_(ts) {
        DiplomacyState& d = ts.diplomacy;
        std::swap(d.core.players, ts.players);
        d.core.num_players = ts.num_players;
        d.core.options = ts.options;
        d.core.options.difficulty = ts.difficulty;
        d.core.options.stardate_x10 = ts.stardate;
        d.galaxy_size = ts.galaxy_size;
        d.core.rng = ts.rng;
        saved_hooks_ = d.hooks;
        if (rules != nullptr) {
            set_galaxy_lookups(d.hooks, ts, *rules);
            // The empire's ship designs are renewed inside the gain: an AI's design rolls come before the draws that
            // the rest of the gain makes (0xE4204, #192, #270).
            d.core.on_design_lists = [this, rules](int player) {
                apply_gain(*rules, {{ResearchEffectKind::recalc_design_lists, player, 0}});
            };
        }
    }
    DiplomacyLoan(const DiplomacyLoan&) = delete;
    DiplomacyLoan& operator=(const DiplomacyLoan&) = delete;
    // What else the technologies change that `dip` gave an empire since the last call: the star marks and the empire's
    // colonies and sums (0xE4204).
    void gained(const TurnRules& rules, Diplomacy& dip) {
        std::vector<ResearchEffect> effects = dip.take_tech_effects();
        std::erase_if(effects,
                      [](const ResearchEffect& e) { return e.kind == ResearchEffectKind::recalc_design_lists; });
        if (!effects.empty()) {
            apply_gain(rules, effects);
        }
    }
    ~DiplomacyLoan() {
        DiplomacyState& d = ts_.diplomacy;
        ts_.rng = d.core.rng;
        d.core.rng.set_log(nullptr);
        d.core.on_design_lists = nullptr;
        std::swap(d.core.players, ts_.players);
        d.hooks = std::move(saved_hooks_);
        d.effects.clear();
    }

private:
    // The table and the generator go back to the turn state for it.
    void apply_gain(const TurnRules& rules, const std::vector<ResearchEffect>& effects) {
        DiplomacyState& d = ts_.diplomacy;
        ts_.rng = d.core.rng;
        std::swap(d.core.players, ts_.players);
        apply_tech_gain_effects(ts_, rules, effects);
        std::swap(d.core.players, ts_.players);
        d.core.rng = ts_.rng;
    }

    TurnState& ts_;
    DiplomacyHooks saved_hooks_;
};

// The same question while the player table is lent to the diplomacy port.
bool is_human_record(const TurnState& ts, int player) {
    return ts.diplomacy.core.players.u8(player, 0x28) == 100;
}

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

// A campaign keeps the treaty between the two as it is: no war, no peace, no pact.
CommandResult check_lock(const TurnState& ts, int player, int other) {
    if (treaty_locked(ts.players, player, other, ts.stardate)) {
        return refuse(CommandRefusal::not_possible,
                      std::format("the campaign keeps the treaty between the empires {} and {} as it is until stardate "
                                  "{}",
                                  player, other, turn_text(ts.players.mark(player * kLockRow + other))));
    }
    return {};
}

// The lowest of the four parts of `player`'s relation to `other`.
int worst_relation(const TurnState& ts, PlayerId player, int other) {
    int worst = 0x7FFF;
    for (int j = 0; j < 4; ++j) {
        worst = std::min(worst, static_cast<int>(ts.players.i16_of(player, dip::kRel0 + dip::kRelStep * j, other)));
    }
    return worst;
}

// Player byte 0x28 == 100 marks a human.
bool is_human(const TurnState& ts, int player) {
    return ts.players.u8(player, 0x28) == 100;
}

// What the other human at the same computer said (Command::consent); unset for a computer player.
using Consent = std::optional<bool>;

// The audience: a met empire that is willing to talk. Another human has to sit at the same computer and have answered.
CommandResult check_audience(const TurnState& ts, PlayerId player, int other, Consent consent) {
    if (auto r = check_pair(ts, player, other); !r.ok()) {
        return r;
    }
    if (ts.players.u8_of(player, kFirstContact, other) == 0) {
        return refuse(CommandRefusal::no_contact, std::format("empire {} has not met empire {}", player, other));
    }
    if (is_human(ts, other) && (ts.game_mode != kHotseatMode || !consent)) {
        return refuse(CommandRefusal::unsupported,
                      std::format("empire {} is a human: the order needs his answer, at the same computer", other));
    }
    if (!empire_talks(ts, player, other)) {
        return refuse(CommandRefusal::will_not_talk,
                      std::format("empire {} will not talk to empire {} (worst relation {}, diplomacy mode {})", other,
                                  player, worst_relation(ts, player, other), ts.diplomacy.mode));
    }
    return {};
}

// The base of a new research treaty (0x101F82 with its callees).
int treaty_halves(int a_count, int b_count) {
    return (std::min(a_count, b_count)) / 2;
}

// What a research treaty brings under the government (half to 7/4 of the count).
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

// A new trade treaty: both start at minus its base (half the smaller count of citizens, less with pirates) and grow to
// the value with bonuses.
void sign_trade(TurnState& ts, const OfficerBonuses& officers, int a, int b) {
    RecordTable& pl = ts.players;
    const int x = static_cast<int>(dipmath::s16(trade_treaty_base(ts, a, b)));
    for (const auto& [p, q] : {std::pair{a, b}, std::pair{b, a}}) {
        const int gov = pl.u8(p, kGovernment);
        int factor = 100;
        if (gov > 3) {
            factor = gov < 5 ? 150 : (gov == 5 ? 175 : 100);
        }
        if (pl.u8(p, kTradePick) != 0) {
            factor += 50;
        }
        pl.w8_of(p, dip::kTrade, q, 1);
        pl.w16_of(p, kTradeValue, q, -x);
        pl.w16_of(p, kTradeValueNow, q, (x * (factor + officers.treaty[static_cast<std::size_t>(p)])) / 100);
        OPENMOO2_LOG_DEBUG("sim", "trade treaty of empire {} with {}: base {}, factor {}", p, q, x, factor);
    }
}

// The same for a research treaty, from the other counter.
void sign_research(RecordTable& pl, int a, int b) {
    const int y = static_cast<int>(dipmath::s16(treaty_halves(pl.i16(a, kResearchCount), pl.i16(b, kResearchCount))));
    for (const auto& [p, q] : {std::pair{a, b}, std::pair{b, a}}) {
        pl.w8_of(p, dip::kResearch, q, 1);
        pl.w16_of(p, kResearchValue, q, -y);
        pl.w16_of(p, kResearchValue2, q, research_value(y, pl.u8(p, kGovernment)));
        OPENMOO2_LOG_DEBUG("sim", "research treaty of empire {} with {}: base {}", p, q, y);
    }
}

// Recalculates both empires' sums (0xE2710) after a treaty changed the trade or research they get.
void recalc_empires(TurnState& ts, const TurnRules& rules, int a, int b) {
    cmd::EconomyLoan loan(ts);
    Economy economy(ts.economy_shell, rules.economy);
    economy.player_stats(a);
    economy.player_stats(b);
}

// The audience scene picks the wording of a message when it shows it (verified live: one draw per message). Returns the
// generator before the pick.
std::uint32_t draw_wording(Rng& rng) {
    const std::uint32_t state = rng.seed();
    (void)rng.next_raw();
    return state;
}

// The audience builds the exchange lines again (0x26D19, one draw): after an accepted treaty, a technology gift and an
// exchange, and only then.
void rebuild_exchange_lines(Diplomacy& dip, int player, int other, CommandResult& out) {
    auto& lines = out.exchange_lines.emplace();
    for (const auto& e : dip.swap_lists(player, other)) {
        lines.emplace_back(static_cast<std::uint16_t>(e.take), static_cast<std::uint16_t>(e.give));
    }
}

// Helpers of the orders that are defined further down.
constexpr std::int64_t kTechMax =
    0xC343CB00LL;  // the upper bound the original passes to the tech list: no limit in practice
std::vector<int> hand_over_stars(TurnState& ts, const TurnRules& rules, int giver, int taker);
std::vector<int> money_gift_options(std::int64_t treasury);
std::int32_t treasury_of(const TurnState& ts, int p);
constexpr std::array<int, 5> kProposals{1, 2, 3, 7, 8};
constexpr std::array<int, 9> kAcceptedReply{0, 0x83, 0x84, 0x87, 0, 0, 0, 0x85, 0x86};  // by proposal
constexpr int kDeclinedReply = 0x8A;

// The audience's treaty proposal: the answer, a possible counter-offer, the penalty and the treaty itself.
CommandResult propose_treaty(TurnState& ts, const TurnRules& rules, PlayerId player, const ProposeTreaty& o,
                             Consent consent) {
    const int other = o.other;
    if (auto r = check_audience(ts, player, other, consent); !r.ok()) {
        return r;
    }
    if (std::ranges::find(kProposals, static_cast<int>(o.kind)) == kProposals.end()) {
        return refuse(
            CommandRefusal::bad_proposal,
            std::format("treaty proposal {} does not exist (1 pact, 2 alliance, 3 peace, 7 trade, 8 research)",
                        o.kind));
    }
    // A human's better offer (kind 1 money, 2 system, 4 technology): paid when he takes it, nothing when he does not.
    if (o.pay_kind != 0 && (!is_human(ts, other) || (o.pay_kind != 1 && o.pay_kind != 2 && o.pay_kind != 4))) {
        return refuse(CommandRefusal::bad_proposal,
                      std::format("a better offer (kind {}) needs a human on the other side", o.pay_kind));
    }
    const bool pays = o.pay_kind != 0 && consent.value_or(false);
    if (pays) {
        const int h = static_cast<int>(player);
        if (o.pay_kind == 1) {
            const auto options = money_gift_options(treasury_of(ts, h));
            if (treasury_of(ts, h) <= 100 ||
                std::ranges::find(options, static_cast<int>(o.pay_value)) == options.end()) {
                return refuse(CommandRefusal::not_possible, std::format("empire {} cannot offer {} BC (treasury {})", h,
                                                                        o.pay_value, treasury_of(ts, h)));
            }
        } else if (o.pay_kind == 2) {
            const auto stars = hand_over_stars(ts, rules, h, other);
            if (std::ranges::find(stars, static_cast<int>(o.pay_value)) == stars.end()) {
                return refuse(
                    CommandRefusal::not_possible,
                    std::format("star {} is not one empire {} may hand over to empire {}", o.pay_value, h, other));
            }
        }
    }
    const OfficerBonuses officers = officer_bonuses(ts, ts.players, rules);
    const RecordTable players_before = ts.players;  // restored when a later check refuses after the answer drew numbers
    const Rng rng_before = ts.rng;
    const int a = static_cast<int>(player);
    CommandResult out;
    bool bond_pair = false;
    int offered_star = -1;  // a counter-offer for a system: the star the player hands over
    {
        DiplomacyLoan loan(ts, &rules);
        Diplomacy dip(ts.diplomacy, rules.diplomacy, rules.research);
        if (dip.can_change_treaty(a, other, o.kind) != 1) {
            return refuse(CommandRefusal::not_possible,
                          std::format("empire {} cannot propose treaty {} to empire {} now (nothing to change or not "
                                      "allowed in the current state)",
                                      a, o.kind, other));
        }
        const bool human = ts.diplomacy.core.players.u8(other, 0x28) == 100;
        AudienceReply reply{};
        if (human) {
            reply.cls = *consent ? 3 : 0;
            reply.has_message = true;
            reply.message = *consent ? kAcceptedReply[o.kind] : kDeclinedReply;
        } else {
            reply = dip.audience_answer(other, a, o.kind);
        }
        OPENMOO2_LOG_DEBUG("sim", "empire {} proposes treaty {} to empire {}: answer class {}, message {:#x}", a,
                           o.kind, other, reply.cls, reply.message);
        // Class 3 = yes, 0 = no, anything else = a counter-offer.
        const bool plain_accept = reply.cls == 3;
        const bool refused = reply.cls == 0;
        const bool counter = !plain_accept && !refused;
        bool accepted = plain_accept;
        out.reply = reply.has_message ? reply.message : 0;
        if (pays && accepted) {
            AudienceReply pay;
            pay.out_kind = o.pay_kind;
            pay.out_bc = o.pay_value;
            pay.out_tech = o.pay_value;
            if (o.pay_kind == 4) {
                const auto list = dip.tech_offer_list(other, a, 0, kTechMax, true);
                if (std::ranges::none_of(list,
                                         [&](const auto& e) { return e.first == static_cast<int>(o.pay_value); })) {
                    return refuse(CommandRefusal::not_possible,
                                  std::format("technology {} is not on the list empire {} may give to empire {}",
                                              o.pay_value, a, other));
                }
            }
            dip.apply_counter_offer(a, other, pay);
            if (o.pay_kind == 2) {
                offered_star = o.pay_value;
            }
            loan.gained(rules, dip);
        }
        if (counter) {
            OPENMOO2_LOG_DEBUG("sim", "empire {} counter-offers: kind {}, {} BC, technology {}, star {}, taken={}",
                               other, reply.out_kind, reply.out_bc, reply.out_tech, reply.out_star, o.accept_counter);
            dip.write_offer_queue(other, a);  // the empire queued its offer in both records before it asked
            out.offer_kind = reply.out_kind;
            out.offer_bc = static_cast<std::int32_t>(dipmath::s16(reply.out_bc));
            out.offer_tech = static_cast<std::int32_t>(reply.out_tech);
            out.offer_star = static_cast<std::int32_t>(reply.out_star);
            out.offer_tribute = static_cast<std::int32_t>(dipmath::s16(reply.out_treaty));
            // The question of the counter-offer draws its heading, then its message is shown (0x19B78).
            out.offer_heading = ts.diplomacy.core.rng.rnd(2) == 1 ? 0 : 1;
            out.offer_wording = draw_wording(ts.diplomacy.core.rng);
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
                out.reply = kAcceptedReply[o.kind];
            } else {
                out.reply = kDeclinedReply;
            }
        }
        // An empire that remembers too little kindness says so instead, and its memory of gifts starts anew.
        Diplomacy::I message = out.reply;
        if (!human) {
            dip.grumpy_reply(other, a, message);
        }
        out.reply = static_cast<std::int32_t>(message);
        dip.refusal_penalty(a, other);
        // The small menu's peace treaty stops here (0x17485); every proposal of the full menu costs one part more.
        if (o.kind != 3 || !small_menu(ts.diplomacy.core.players, a, other)) {
            const int comp = (o.kind == 7 || o.kind == 8) ? 1 : (o.kind == 3 ? 3 : 0);
            const int off = dip::kRel0 + dip::kRelStep * comp;
            ts.diplomacy.core.players.w16_of(a, off, other, ts.diplomacy.core.players.i16_of(a, off, other) - 20);
        }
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
            if (!human) {
                rebuild_exchange_lines(dip, a, other, out);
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
            sign_trade(ts, officers, a, other);
        } else {
            sign_research(ts.players, a, other);
        }
        recalc_empires(ts, rules, a, other);
    }
    out.message = std::format("empire {} proposed treaty {} to empire {}: {} (message {:#x}){}", a, o.kind, other,
                              out.answer == 1 ? "accepted" : "not accepted", out.reply,
                              out.offer_kind != 0 ? std::format(" (counter-offer kind {})", out.offer_kind) : "");
    return out;
}

// What a second person at the same computer says to the end of a treaty (the end of 0x18309): the words a computer
// empire has for it, but he never answers with a war of his own.
int human_break_reply(int which) {
    switch (which) {
        case 7:
            return 0x9C;
        case 8:
            return 0x9E;
        case 9:
            return 0xAB;
        default:  // pact, alliance
            return 0x99;
    }
}

// Ending a pact, alliance, trade, research or tribute; the other empire may react with a message.
CommandResult break_treaty(TurnState& ts, const TurnRules& rules, PlayerId player, const BreakTreaty& o,
                           Consent consent) {
    const int other = o.other;
    if (auto r = check_audience(ts, player, other, consent); !r.ok()) {
        return r;
    }
    const int a = static_cast<int>(player);
    const RecordTable& pl = ts.players;
    bool possible = false;
    switch (o.which) {
        case 1:
            possible = pl.u8_of(a, dip::kTreaty, other) == 1;
            break;
        case 2:
            possible = pl.u8_of(a, dip::kTreaty, other) == 2;
            break;
        case 7:
            possible = pl.u8_of(a, dip::kTrade, other) == 1;
            break;
        case 8:
            possible = pl.u8_of(a, dip::kResearch, other) == 1;
            break;
        case 9:
            possible = pl.i16_of(a, dip::kTribute, other) > 0;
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
    if (o.which == 1 || o.which == 2) {
        if (auto r = check_lock(ts, a, other); !r.ok()) {
            return r;
        }
    }
    CommandResult out;
    {
        DiplomacyLoan loan(ts, &rules);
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
        out.reply = is_human_record(ts, other) ? human_break_reply(o.which) : dip.break_reaction(o.which, a, other);
    }
    // The sums of the two empires are not recalculated here: the original does it with its next economy pass.
    out.message = std::format("empire {} ended {} with empire {}", a, o.which, other);
    return out;
}

// War from the races screen (when the turn ends) or in the audience (at once).
CommandResult declare_war(TurnState& ts, const TurnRules& rules, PlayerId player, const DeclareWar& o,
                          Consent consent) {
    const int other = o.other;
    const int a = static_cast<int>(player);
    CommandResult checked = o.at_once ? check_audience(ts, player, other, consent) : check_pair(ts, player, other);
    if (!checked.ok()) {
        return checked;
    }
    if (!o.at_once && ts.players.u8_of(a, kFirstContact, other) == 0) {
        return refuse(CommandRefusal::no_contact, std::format("empire {} has not met empire {}", a, other));
    }
    if (ts.players.u8_of(a, dip::kTreaty, other) >= 4) {
        return refuse(CommandRefusal::not_possible,
                      std::format("empire {} is already at war with empire {}", a, other));
    }
    if (auto r = check_lock(ts, a, other); !r.ok()) {
        return r;
    }
    if (!o.at_once) {
        ts.players.w8_of(a, dip::kPending, other, 0);
        CommandResult out;
        out.message = std::format("empire {} will declare war on empire {} when the turn ends", a, other);
        return out;
    }
    CommandResult out;
    // The reply text is chosen before the war starts (it looks at the pair's treaty then).
    // Only a computer empire has a character; a person always has the plain answer (0x179F4).
    const bool grudge =
        !is_human(ts, other) && ts.players.u8(other, dip::kPers) == 4 && ts.players.u8_of(a, 0x727, other) == 0 &&
        (ts.players.u8_of(other, dip::kTreaty, a) == 1 || ts.players.u8_of(other, dip::kTreaty, a) == 2);
    out.reply = grudge ? 0x42 : 0xA0;
    {
        DiplomacyLoan loan(ts, &rules);
        Diplomacy dip(ts.diplomacy, rules.diplomacy, rules.research);
        dip.declare_war(a, other);
        dip.refusal_penalty(a, other);
    }
    out.message = std::format("empire {} declared war on empire {}", a, other);
    return out;
}

// The player's empire gives itself up to the other one (council code decides whether it may).
CommandResult surrender(TurnState& ts, const TurnRules& rules, PlayerId player, const Surrender& o, Consent consent) {
    const int other = o.other;
    if (auto r = check_audience(ts, player, other, consent); !r.ok()) {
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

// The IGNORE button: the other empire's messages are suppressed or heard again.
CommandResult toggle_ignore(TurnState& ts, PlayerId player, const ToggleIgnore& o) {
    if (auto r = check_pair(ts, player, o.other); !r.ok()) {
        return r;
    }
    if (ts.players.u8_of(player, kFirstContact, o.other) == 0) {
        return refuse(CommandRefusal::no_contact, std::format("empire {} has not met empire {}", player, o.other));
    }
    const int mask = ts.players.mask(player, kIgnoreMask) ^ (1 << o.other);
    ts.players.set_mask(player, kIgnoreMask, mask);
    CommandResult out;
    out.message = std::format("empire {} {} empire {}", player,
                              (mask >> o.other & 1) != 0 ? "ignores" : "no longer ignores", o.other);
    return out;
}

// The spy buttons: the mode sits in the top two bits above the spy count.
CommandResult set_spy_mode(TurnState& ts, PlayerId player, const SetSpyMode& o) {
    if (auto r = check_pair(ts, player, o.other); !r.ok()) {
        return r;
    }
    if (ts.players.u8_of(player, kFirstContact, o.other) == 0) {
        return refuse(CommandRefusal::no_contact, std::format("empire {} has not met empire {}", player, o.other));
    }
    if (o.mode > 2) {
        return refuse(CommandRefusal::bad_proposal, std::format("spy mode {} does not exist (0 espionage, 1 sabotage, "
                                                                "2 hide)",
                                                                o.mode));
    }
    const int old = ts.players.u8_of(player, kSpies, o.other);
    ts.players.w8_of(player, kSpies, o.other, (old & 0x3F) | (o.mode << 6));
    CommandResult out;
    out.message = std::format("empire {}: spies at empire {} set to mode {}", player, o.other, o.mode);
    return out;
}

// Spies go from one place to another, home being one of them: two bytes change, the task bits of both stay (compared
// with saves of the original, docs/re/diplomacy-screen.md). The original has a row, and so a way, only for living
// empires the player knows.
CommandResult send_spies(TurnState& ts, PlayerId player, const SendSpies& o) {
    if (o.from == o.to) {
        return refuse(CommandRefusal::bad_spies,
                      std::format("empire {}: spies cannot go from place {} to itself", player, o.from));
    }
    for (const int place : {int{o.from}, int{o.to}}) {
        if (place == static_cast<int>(player)) {
            continue;
        }
        if (auto r = check_pair(ts, player, place); !r.ok()) {
            return r;
        }
        if (ts.players.u8_of(player, kFirstContact, place) == 0) {
            return refuse(CommandRefusal::no_contact, std::format("empire {} has not met empire {}", player, place));
        }
    }
    const int left = ts.players.u8_of(player, kSpies, o.from);
    const int joined = ts.players.u8_of(player, kSpies, o.to);
    const int there = left & kMostSpies, room = kMostSpies - (joined & kMostSpies);
    if (o.count == 0 || o.count > there || o.count > room) {
        return refuse(CommandRefusal::bad_spies,
                      std::format("empire {}: {} spies cannot go from place {} to place {} ({} are there, {} fit in)",
                                  player, o.count, o.from, o.to, there, room));
    }
    ts.players.w8_of(player, kSpies, o.from, left - o.count);  // the count is in the low bits: no borrow, no carry
    ts.players.w8_of(player, kSpies, o.to, joined + o.count);
    CommandResult out;
    out.message = std::format("empire {}: {} spies go from place {} to place {}", player, o.count, o.from, o.to);
    return out;
}

// Star and ship fields of the demand checks.
constexpr int kStarOwnerMask = 0x38;
constexpr int kShipOwner = 0x63, kShipMode = 0x64, kShipPlace = 0x65, kShipX = 0x67, kShipY = 0x69;
constexpr int kStarX = 0x0F, kStarY = 0x11;
constexpr int kControl = 0x28, kControlHuman = 100;  // player byte: who plays the empire
constexpr int kShipOrdered = 2;                      // still at its star, leaves when the turn runs

// The list the demand's first three entries pick from (0x1A44D): empires met by both parties, other than both, that
// are not at war with the partner (kind 0), at war with it (1) or allied with it (2). Not one whose treaty with the
// partner a campaign keeps: a yes would change nothing.
std::vector<int> demand_empires(const TurnState& ts, int human, int ai, int kind) {
    std::vector<int> out;
    for (int s = 0; s < ts.num_players; ++s) {
        if (s == human || s == ai || treaty_locked(ts.players, ai, s, ts.stardate) ||
            ts.players.u8_of(s, kFirstContact, ai) != 1 || ts.players.u8_of(s, kFirstContact, human) != 1) {
            continue;
        }
        const int treaty = ts.players.i8_of(s, dip::kTreaty, ai);
        const bool listed = kind == 0 ? treaty < 4 : (kind == 1 ? treaty == 4 || treaty == 5 : treaty == 2);
        if (listed) {
            out.push_back(s);
        }
    }
    return out;
}

// "Remove fleet from my system" is usable while a ship of the partner stays in orbit at a star of the human that the
// partner does not share (0x1009C3). `with_ordered`: ships another human has sent off in this turn still count where
// they stand, as the map of the Remake shows them (ViewOptions::orders_of_others_hidden).
bool partner_ship_in_my_system(const TurnState& ts, int human, int ai, bool with_ordered) {
    with_ordered = with_ordered && ts.players.u8(ai, kControl) == kControlHuman;
    const auto star_below = [&ts](int ship) {
        for (int s = 0; s < ts.num_stars; ++s) {
            if (ts.stars.u16(s, kStarX) == ts.ships.u16(ship, kShipX) &&
                ts.stars.u16(s, kStarY) == ts.ships.u16(ship, kShipY)) {
                return s;
            }
        }
        return -1;
    };
    for (int i = ts.num_ships - 1; i >= 0; --i) {
        const int mode = ts.ships.u8(i, kShipMode);
        if (ts.ships.i8(i, kShipOwner) == ai && (mode == 0 || (with_ordered && mode == kShipOrdered))) {
            const int star = mode == 0 ? int{ts.ships.i16(i, kShipPlace)} : star_below(i);
            if (star < 0 || star >= ts.num_stars) {
                continue;
            }
            const int mask = ts.stars.mask(star, kStarOwnerMask);
            if ((mask >> human & 1) != 0 && (mask >> ai & 1) == 0) {
                return true;
            }
        }
    }
    return false;
}

// ---- the hand-over of a system (0xE4A09, 0xE4AB3, 0xE5B69, 0xFF666) ----
constexpr int kStarColonized = 0x38;
constexpr int kStarOrbitsOff = 0x4A;
constexpr int kStarsPlanetColony = 0, kColonyPop = 0xA;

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

// 0x1C417 and the system picker: the stars `giver` may hand over to `taker` (those with a colony of the giver).
std::vector<int> hand_over_stars(TurnState& ts, const TurnRules& rules, int giver, int taker) {
    std::vector<int> out;
    for (int s = 0; s < ts.num_stars; ++s) {
        if (ts.stars.mask_has(s, kStarColonized, giver) && may_hand_over(ts, ts.players, rules, s, giver, taker)) {
            out.push_back(s);
        }
    }
    return out;
}
// The audience's demand: each kind has its own list of valid targets; the other empire answers, a yes is done at once.
CommandResult demand(TurnState& ts, const TurnRules& rules, PlayerId player, const Demand& o, Consent consent) {
    const int other = o.other;
    if (auto r = check_audience(ts, player, other, consent); !r.ok()) {
        return r;
    }
    const int h = static_cast<int>(player);
    if (ts.players.i8_of(h, dip::kTreaty, other) >= 4) {
        return refuse(CommandRefusal::not_possible,
                      std::format("empire {} is at war with empire {}: no demands in an audience", h, other));
    }
    // `third` = the empire, technology or star the demand names.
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
            if (ts.players.i16_of(other, dip::kTribute, h) > 0 || ts.players.i16_of(h, dip::kTribute, other) > 0) {
                return refuse(CommandRefusal::not_possible,
                              std::format("empires {} and {} already have a tribute arrangement", h, other));
            }
            break;
        case 5:
            third = rules.diplomacy.fix_spy_truce_pair ? h : 0;  // the original always names empire 0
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
            // Between two humans nothing is asked: his ships may have been sent off or scrapped in this turn, and a
            // refusal would tell that. The menu alone says when the demand can be made.
            if (ts.players.u8(other, kControl) != kControlHuman && !partner_ship_in_my_system(ts, h, other, false)) {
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
    CommandResult out;
    {
        DiplomacyLoan loan(ts, &rules);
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
        DemandAnswer answer{};
        if (is_human_record(ts, other)) {
            answer.accepted = *consent;
            answer.message = *consent ? 0xA9 : 0xA8;
        } else {
            answer = dip.demand_answer(h, other, o.kind, third, o.kind == 7 ? star_population(ts, other, third) : 0);
        }
        dip.refusal_penalty(h, other);  // the handler's own penalty after the answer
        out.answer = answer.accepted ? 1 : 0;
        out.reply = answer.message;
        if (answer.accepted) {
            switch (o.kind) {
                case 0:
                case 1:
                case 2: {
                    RecordTable& players = ts.diplomacy.core.players;
                    // A promised war already ends the alliance with that empire.
                    if (rules.diplomacy.fix_promised_war && o.kind == 2 &&
                        players.u8_of(other, dip::kPending, third) == 0) {
                        break;
                    }
                    players.w8_of(other, dip::kPending, third, o.kind);
                    break;
                }
                case 3:
                case 4:
                    dip.set_tribute(other, h, o.kind == 3 ? 1 : 2);
                    break;
                case 6: {
                    const auto knows = [&](int app) {
                        return ts.diplomacy.core.players.u8(h, dip::kAppState + app) == 3;
                    };
                    std::vector<std::uint16_t> brought;  // what he does not know yet
                    for (int app = 0; app < kResearchApps; ++app) {
                        if (!knows(app)) {
                            brought.push_back(static_cast<std::uint16_t>(app));
                        }
                    }
                    dip.gain_tech(h, third);
                    loan.gained(rules, dip);
                    if (rules.diplomacy.fix_exchange_demanded_tech) {
                        std::erase_if(brought, [&](int app) { return !knows(app); });
                        out.exchange_lines_gone = std::move(brought);
                    }
                    break;
                }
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
    out.message = std::format("empire {} demanded {} (target {}) of empire {}: {} (message {:#x})", h, o.kind, o.target,
                              other, out.answer == 1 ? "accepted" : "refused", out.reply);
    return out;
}

// The empire's BC.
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

// The audience's gift: tribute, technology, system or money; a computer empire thanks and remembers it.
CommandResult offer_gift(TurnState& ts, const TurnRules& rules, PlayerId player, const OfferGift& o, Consent consent) {
    const int other = o.other;
    if (auto r = check_audience(ts, player, other, consent); !r.ok()) {
        return r;
    }
    const int h = static_cast<int>(player);
    switch (o.kind) {
        case 0:
        case 1:
            if (ts.players.i16_of(other, dip::kTribute, h) > 0 || ts.players.i16_of(h, dip::kTribute, other) > 0) {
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
    // The gift itself, per kind (systems change hands after the loan).
    CommandResult out;
    {
        DiplomacyLoan loan(ts, &rules);
        Diplomacy dip(ts.diplomacy, rules.diplomacy, rules.research);
        const bool human = is_human_record(ts, other);
        switch (o.kind) {
            case 0:
            case 1:
                dip.set_tribute(h, other, o.kind == 0 ? 1 : 2);
                out.reply = 0xA2;
                if (!human) {
                    out.reply = dip.gift_thanks(h, other, 2, o.kind == 0 ? 1 : 2);
                    dip.remember_gift(other, h, true);
                }
                break;
            case 2: {
                const auto list = dip.tech_offer_list(other, h, 0, kTechMax, true);
                const auto line =
                    std::ranges::find(list, static_cast<int>(o.amount), [](const auto& e) { return e.first; });
                if (line == list.end()) {
                    return refuse(CommandRefusal::not_possible,
                                  std::format("technology {} is not on the list empire {} may give to empire {}",
                                              o.amount, h, other));
                }
                const bool small = dip.small_technology(other, line->second);  // before the empire has it
                dip.gain_tech(other, o.amount);
                loan.gained(rules, dip);
                out.reply = 0xA1;
                if (!human) {
                    out.reply = dip.gift_thanks(h, other, 3, o.amount, 0, small);
                    dip.remember_gift(other, h, true, small);
                    rebuild_exchange_lines(dip, h, other, out);
                }
                break;
            }
            case 3:
                out.reply = 0xA4;
                if (!human) {
                    out.reply = dip.gift_thanks(h, other, 4, o.amount, star_population(ts, h, o.amount));
                    dip.remember_gift(other, h, true);
                }
                break;
            default: {
                ts.diplomacy.core.players.w32(
                    h, dip::kTreasury,
                    static_cast<std::int32_t>(ts.diplomacy.core.players.u32(h, dip::kTreasury)) - o.amount);
                ts.diplomacy.core.players.w32(
                    other, dip::kTreasury,
                    static_cast<std::int32_t>(ts.diplomacy.core.players.u32(other, dip::kTreasury)) + o.amount);
                if (human) {
                    out.reply = 0xA3;  // the thanks of a human change nothing
                    break;
                }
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
// carries the chosen line and checks only that both technologies can change hands. The original does not look again: a
// line whose technology the player demanded a moment before still costs him the other one, for nothing (#1227).
CommandResult exchange_tech(TurnState& ts, const TurnRules& rules, PlayerId player, const ExchangeTech& o,
                            Consent consent) {
    const int other = o.other;
    if (auto r = check_audience(ts, player, other, consent); !r.ok()) {
        return r;
    }
    const int h = static_cast<int>(player);
    CommandResult out;
    {
        DiplomacyLoan loan(ts, &rules);
        Diplomacy dip(ts.diplomacy, rules.diplomacy, rules.research);
        const auto takes = dip.tech_offer_list(h, other, 0, kTechMax, false);
        const auto knows = [&](int empire) {
            return o.take < kResearchApps && ts.diplomacy.core.players.u8(empire, dip::kAppState + o.take) == 3;
        };
        // The line can be older than a demand: 0x1CB4D does not ask what the technology is worth by now.
        const bool line = !is_human_record(ts, other) && o.give != 0 && knows(other) &&
                          (dip.may_get(h, o.take) || (!rules.diplomacy.fix_exchange_demanded_tech && knows(h)));
        if (!line && std::ranges::none_of(takes, [&](const auto& e) { return e.first == static_cast<int>(o.take); })) {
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
            const auto given =
                std::ranges::find(gives, static_cast<int>(o.give), [](const auto& e) { return e.first; });
            if (o.give != 1 && given == gives.end()) {
                return refuse(
                    CommandRefusal::not_possible,
                    std::format("technology {} is not one empire {} may give to empire {}", o.give, h, other));
            }
            // The empire likes an exchange, a small technology less (opt.diplomacy.small_technologies_less).
            constexpr int kPleased = 12;
            const bool small = dip.small_technology(other, given != gives.end() ? given->second : 0);
            dip.relation_event(small ? kPleased / kSmallTechnologyShare : kPleased, h, other, 0);
            dip.gain_tech(h, o.take);
            loan.gained(rules, dip);
            dip.gain_tech(other, o.give);
            loan.gained(rules, dip);
            // With a human there are no lines to build (that draws) and no patience is lost (docs/re/hotseat.md).
            if (!is_human_record(ts, other)) {
                rebuild_exchange_lines(dip, h, other, out);
                dip.refusal_penalty(h, other);
                constexpr int kComponent = dip::kRel0 + dip::kRelStep * 2;
                ts.diplomacy.core.players.w16_of(h, kComponent, other,
                                                 ts.diplomacy.core.players.i16_of(h, kComponent, other) - 20);
            }
            out.answer = 1;
        }
    }
    out.message = std::format("empire {} exchanged technology {} for {} with empire {}: {}", h, o.give, o.take, other,
                              out.answer == 1 ? "done" : "not interested");
    return out;
}
}  // namespace

// The entries of the audience menus that are usable, and their lists; the game state is left as it was.
AudienceOffers audience_offers(TurnState& ts, const TurnRules& rules, PlayerId player, int other, bool orders_hidden) {
    OPENMOO2_LOG_TRACE("sim", "audience menus of empire {} with empire {}", player, other);
    AudienceOffers out;
    const int h = static_cast<int>(player);
    if (!check_audience(ts, player, other, true).ok()) {
        return out;
    }
    const bool war = ts.players.i8_of(h, dip::kTreaty, other) >= 4;
    const bool tribute_free =
        ts.players.i16_of(other, dip::kTribute, h) <= 0 && ts.players.i16_of(h, dip::kTribute, other) <= 0;
    for (int kind = 0; kind < 3; ++kind) {
        if (kind == 1 && ts.game_mode != 0) {
            continue;  // "make peace with" is offered in a game of one human only
        }
        for (const int e : demand_empires(ts, h, other, kind)) {
            out.demand_empires[static_cast<std::size_t>(kind)].push_back(static_cast<std::uint8_t>(e));
        }
    }
    {
        const Rng saved = ts.rng;
        DiplomacyLoan loan(ts, &rules);  // the officers count in the lines of the exchange (#1719)
        Diplomacy dip(ts.diplomacy, rules.diplomacy, rules.research);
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
                  !war && partner_ship_in_my_system(ts, h, other, orders_hidden)};
    out.gift_money = money_gift_options(treasury_of(ts, h));
    out.gift = {tribute_free, tribute_free, !out.gift_techs.empty(), false,
                treasury_of(ts, h) > 100 && !out.gift_money.empty()};
    return out;
}

namespace {

// One routine of the diplomacy port on the turn state's tables.
template <typename Body>
void with_diplomacy(TurnState& ts, const TurnRules& rules, Body body) {
    DiplomacyLoan loan(ts, &rules);
    Diplomacy dip(ts.diplomacy, rules.diplomacy, rules.research);
    body(dip, loan);
}

// Whether the empire knows the technology.
bool knows_tech(const RecordTable& players, int empire, int tech) {
    return players.u8(empire, dip::kAppState + tech) == 3;
}

// Whether `taker` may get the technology `giver` promised: not what it knows by now, not what its government cannot.
bool may_take(Diplomacy& dip, const RecordTable& players, int giver, int taker, int tech) {
    return knows_tech(players, giver, tech) && dip.may_get(taker, tech);
}

// `may_take` outside of a diplomacy routine.
bool may_still_take(TurnState& ts, const TurnRules& rules, int giver, int taker, int tech) {
    bool out = false;
    with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan&) {
        out = may_take(dip, ts.diplomacy.core.players, giver, taker, tech);
    });
    return out;
}

// 0x1AEB5: what `giver` has queued for `taker` changes hands: a tribute, a technology, money or a system.
void deliver_offer(TurnState& ts, const TurnRules& rules, int giver, int taker) {
    int star = -1;
    with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan& loan) {
        // The queued offer, per pair of records: 0x75F tribute, 0x767 technology, 0x777 BC, 0x7B7 star.
        RecordTable& pl = ts.diplomacy.core.players;
        OPENMOO2_LOG_DEBUG("sim", "empire {} hands its offer to empire {}: tribute {}, technology {}, {} BC, star {}",
                           giver, taker, pl.u8_of(giver, 0x75F, taker), pl.u8_of(giver, 0x767, taker),
                           pl.i16_of(giver, 0x777, taker), pl.i16_of(giver, 0x7B7, taker));
        if (const int tribute = pl.u8_of(giver, 0x75F, taker); tribute != 0) {
            dip.set_tribute(giver, taker, tribute == 1 ? 1 : 2);
        } else if (const int tech = pl.u8_of(giver, 0x767, taker); tech != 0) {
            // The original hands over what the giver never had (#1714) and what the taker has or cannot have (#2040).
            if (rules.diplomacy.fix_only_own_goods && !may_take(dip, pl, giver, taker, tech)) {
                return;
            }
            dip.gain_tech(taker, tech);
            loan.gained(rules, dip);
        } else if (int bc = pl.i16_of(giver, 0x777, taker); bc != 0) {
            const auto treasury = [&pl](int p) { return static_cast<std::int32_t>(pl.u32(p, dip::kTreasury)); };
            if (rules.diplomacy.fix_only_own_goods) {  // the original pays the whole sum out of an emptier treasury
                bc = std::min(bc, std::max(treasury(giver), 0));
            }
            pl.w32(taker, dip::kTreasury, static_cast<std::int64_t>(treasury(taker)) + bc);
            pl.w32(giver, dip::kTreasury, std::max<std::int64_t>(static_cast<std::int64_t>(treasury(giver)) - bc, 0));
        } else {
            star = pl.i16_of(giver, 0x7B7, taker);
        }
    });
    if (star >= 0 && star < ts.num_stars && may_hand_over(ts, ts.players, rules, star, giver, taker)) {
        hand_over(ts, star, giver, taker);
    }
}

// The empire ends everything that binds it to the player; the original names the player as the one who does it.
void end_all_treaties(Diplomacy& dip, int player, int empire) {
    dip.end_trade(player, empire, Diplomacy::EndedBy::second);
    dip.end_research(player, empire, Diplomacy::EndedBy::second);
    dip.end_tribute(player, empire, Diplomacy::EndedBy::second);
    dip.break_treaty(player, empire, Diplomacy::EndedBy::second);
}

// The scene of an empire that asks something draws its music (one of three), the wording of the message (prepared, not
// shown yet), the one of the greeting and, after the greeting, the one of the question (0x1B92E, 0x17C07, 0x16F00).
void open_request_scene(Rng& rng) {
    (void)rng.rnd(3);
    for (int text = 0; text < 3; ++text) {
        (void)draw_wording(rng);
    }
}

}  // namespace

void sign_agreement(TurnState& ts, const TurnRules& rules, int a, int b, bool research) {
    if (research) {
        sign_research(ts.players, a, b);
    } else {
        sign_trade(ts, officer_bonuses(ts, ts.players, rules), a, b);
    }
    recalc_empires(ts, rules, a, b);
}

// What a statement of another empire does once the player has heard it (the end of 0x1A5A0). The original names the
// player as the one who ends the treaties or starts the war. With fix.diplomacy.treaty_end_penalty it is the empire.
void hear_empire_message(TurnState& ts, const TurnRules& rules, int player, int empire, int message) {
    OPENMOO2_LOG_DEBUG("sim", "empire {} hears the statement {:#x} of empire {}", player, message, empire);
    if (message >= 0x30 && message <= 0x33) {
        with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan&) { end_all_treaties(dip, player, empire); });
    } else if (message == 0x39 || message == 0x3A) {
        with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan&) {
            dip.declare_war(player, empire, Diplomacy::EndedBy::second);
        });
    } else if (message == 0x60 || message == 0x6B) {
        deliver_offer(ts, rules, empire, player);
    }
    // The statement has named the treaty the empire ended itself: from now on that is no reason against the player.
    if (rules.diplomacy.fix_treaty_end_penalty && Diplomacy::names_ended_treaty(message)) {
        ts.players.w8_of(empire, dip::kV6DF, player, 0);
    }
}

namespace {

// The wishes of an empire that asks by itself: what happens when the player agrees (0x1A755). Returns the empire's
// answer, 0 = the scene just ends.
int agree_with_empire(TurnState& ts, const TurnRules& rules, int player, int empire, int message,
                      std::uint32_t& wording) {
    const int third = ts.players.i8_of(empire, 0x787, player);
    const auto peace = [&] {
        with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan&) { dip.make_peace(player, empire); });
    };
    const auto war_on_third = [&] {
        with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan&) { dip.declare_war(player, third); });
    };
    // 0x1ABBE: the empire is pleased and its counter of refusals starts anew.
    const auto pleased = [&] {
        with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan&) {
            RecordTable& pl = ts.diplomacy.core.players;
            const int amount = static_cast<int>(ts.diplomacy.core.rng.rnd(13)) + 11;
            dip.relation_event(amount, player, empire, 0);
            pl.w8_of(player, 0x71F, empire, 0);
            pl.w8_of(empire, 0x71F, player, 0);
        });
    };
    OPENMOO2_LOG_DEBUG("sim", "empire {} agrees with empire {} (message {:#x}, third empire {})", player, empire,
                       message, third);
    if ((message >= 0x1C && message <= 0x24) || message == 0x69 || message == 0x6A) {  // a demand: the player pays
        wording = draw_wording(ts.rng);
        pleased();
        deliver_offer(ts, rules, player, empire);
        return 0x26;
    }
    switch (message) {
        case 0x53:
            peace();
            break;
        case 0x54:  // peace, for a price the player pays
            deliver_offer(ts, rules, player, empire);
            peace();
            pleased();
            break;
        case 0x55:  // peace, with an offer of the empire
            deliver_offer(ts, rules, empire, player);
            peace();
            break;
        case 0x56:  // an ally asks for help in his war
            war_on_third();
            wording = draw_wording(ts.rng);
            return 0x58;
        case 0x61:
        case 0x62:
            with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan&) {
                dip.set_treaty(player, empire, message == 0x61 ? 1 : 2);
            });
            break;
        case 0x63:
        case 0x64: {
            const OfficerBonuses officers = officer_bonuses(ts, ts.players, rules);
            with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan&) { dip.add_treaty_bond(player, empire); });
            if (message == 0x63) {
                sign_trade(ts, officers, player, empire);
            } else {
                sign_research(ts.players, player, empire);
            }
            recalc_empires(ts, rules, player, empire);
            break;
        }
        case 0x67:  // war against a third empire, for a price
            deliver_offer(ts, rules, empire, player);
            war_on_third();
            break;
        case 0x66:
            war_on_third();
            break;
        case 0x68:  // end the treaty with a third empire
            with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan&) { dip.break_treaty(player, third); });
            break;
        default:
            break;
    }
    return 0;
}

// What happens when the player refuses (0x1AA0E).
int refuse_empire(TurnState& ts, const TurnRules& rules, int player, int empire, int message, std::uint32_t& wording) {
    OPENMOO2_LOG_DEBUG("sim", "empire {} refuses empire {} (message {:#x})", player, empire, message);
    if (message >= 0x1C && message <= 0x24) {  // the demand was an ultimatum
        with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan&) { end_all_treaties(dip, player, empire); });
        wording = draw_wording(ts.rng);
        return 0x25;
    }
    switch (message) {
        case 0x56:
        case 0x68:
            with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan&) {
                dip.break_treaty(player, empire, Diplomacy::EndedBy::second);
            });
            if (message == 0x68) {
                return 0;
            }
            wording = draw_wording(ts.rng);
            return 0x57;
        case 0x69:  // (the original also asks for a worse attitude of the human, which changes nothing)
            wording = draw_wording(ts.rng);
            return 0x25;
        case 0x6A: {
            const int target = ts.players.i16_of(empire, 0x837, player);
            if (target != -1) {  // the planet it had asked for is the goal of its next war
                ts.players.w16(empire, 0x7C7, target);
                ts.players.w8(empire, 0x7C9, ts.players.u8_of(empire, 0x887, player));
                if (rules.diplomacy.fix_secret_attacks) {  // the original never notes whom the plan is against
                    ts.players.w8(empire, dip::kPlanAgainst, player);
                }
                return 0;
            }
            if (treaty_locked(ts.players, player, empire, ts.stardate)) {
                return 0;  // a campaign keeps the peace: no words about a war that does not come
            }
            with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan&) { dip.declare_war(empire, player); });
            wording = draw_wording(ts.rng);
            return 0xB3;
        }
        default:
            return 0;
    }
}

// Whether a yes to the wish changes a treaty that a campaign keeps as it is. Trade and research are never locked.
bool wish_locked(const TurnState& ts, int player, int empire, int message) {
    switch (message) {
        case 0x53:  // peace, also for a price of either side
        case 0x54:
        case 0x55:
        case 0x61:  // a pact, an alliance
        case 0x62:
            return treaty_locked(ts.players, player, empire, ts.stardate);
        case 0x56:  // war against a third empire, the end of the treaty with it
        case 0x66:
        case 0x67:
        case 0x68:
            return treaty_locked(ts.players, player, ts.players.i8_of(empire, 0x787, player), ts.stardate);
        default:
            return false;
    }
}

constexpr int kExchangeRequest = 0x65;  // the empire wants one technology and lets the player choose another for it
constexpr int kMessage = 0x657;         // what an empire says to each of the others, 0 = nothing

// Whether the request still fits what is between the two and a third empire: something can have come between it and
// the answer, another request in the same turn or the order of another person. A lock is asked about by `wish_locked`.
bool request_fits(TurnState& ts, const TurnRules& rules, int player, int empire, int message) {
    const RecordTable& pl = ts.players;
    constexpr int kFirstWar = 4, kPact = 1, kAllied = 2;
    const int treaty = pl.u8_of(player, dip::kTreaty, empire);
    if (message >= 0x53 && message <= 0x55) {
        return treaty >= kFirstWar;  // peace
    }
    if (treaty >= kFirstWar) {
        return false;  // nobody asks an enemy for anything else
    }
    const int third = pl.i8_of(empire, 0x787, player);
    const bool lives =
        third >= 0 && third < ts.num_players && third != player && third != empire && pl.u8(third, kEliminated) == 0;
    const int with_third = lives ? pl.u8_of(player, dip::kTreaty, third) : 0;
    switch (message) {
        case 0x56:  // help in the war of an ally
            return lives && treaty == kAllied && with_third < kFirstWar &&
                   pl.u8_of(empire, dip::kTreaty, third) >= kFirstWar;
        case 0x61:
            return treaty != kPact && treaty != kAllied;
        case 0x62:
            return treaty == kPact;
        case 0x63:
            return pl.u8_of(player, dip::kTrade, empire) == 0;
        case 0x64:
            return pl.u8_of(player, dip::kResearch, empire) == 0;
        case kExchangeRequest: {
            const int wanted = pl.u8_of(empire, 0x7AF, player);
            // Nobody can agree when nothing is left to choose for it (#2280).
            return may_still_take(ts, rules, player, empire, wanted) &&
                   !empire_request_techs(ts, rules.diplomacy, rules.research, static_cast<PlayerId>(player), empire)
                        .empty();
        }
        case 0x66:
        case 0x67:
            return lives && with_third < kFirstWar;
        case 0x68:
            return lives && with_third > 0 && with_third < kFirstWar;
        default:
            return true;
    }
}

// Whether `giver` still has something of what is written down for `taker`; money is cut to what is left of it.
bool goods_left(TurnState& ts, const TurnRules& rules, int giver, int taker) {
    RecordTable& pl = ts.players;
    if (const int tribute = pl.u8_of(giver, 0x75F, taker); tribute != 0) {
        // Not while the taker pays the giver, and only for more than runs already: the new one replaces it (#2661).
        return pl.i16_of(taker, dip::kTribute, giver) <= 0 && tribute > pl.i16_of(giver, dip::kTribute, taker);
    }
    if (const int tech = pl.u8_of(giver, 0x767, taker); tech != 0) {
        return may_still_take(ts, rules, giver, taker, tech);
    }
    if (const int bc = pl.i16_of(giver, 0x777, taker); bc != 0) {
        const int left = std::min(bc, std::max(treasury_of(ts, giver), 0));
        if (left < bc) {
            OPENMOO2_LOG_DEBUG("sim", "empire {} has only {} of the {} BC for empire {}", giver, left, bc, taker);
            pl.w16_of(giver, 0x777, taker, left);
            pl.w16_of(taker, 0x777, giver, left);
        }
        return left > 0;
    }
    const int star = pl.i16_of(giver, 0x7B7, taker);
    return star >= 0 && star < ts.num_stars && may_hand_over(ts, pl, rules, star, giver, taker);
}

// What `empire` asks `player` or gives him, as it stands by now: a request that fits no more is taken back, one whose
// goods are gone, too, or it goes on without them.
void settle_request(TurnState& ts, const TurnRules& rules, int player, int empire) {
    const int message = ts.players.u8_of(empire, kMessage, player);
    int now = message;
    if (rules.diplomacy.fix_outdated_requests && is_proposal_message(message) &&
        !request_fits(ts, rules, player, empire, message)) {
        now = 0;
    }
    const bool demand = (now >= 0x1C && now <= 0x24) || now == 0x69 || now == 0x6A;
    const bool player_gives = demand || now == 0x54;
    const bool empire_gives = now == 0x55 || now == 0x60 || now == 0x67 || now == 0x6B;
    if (rules.diplomacy.fix_only_own_goods && (player_gives || empire_gives) &&
        !(player_gives ? goods_left(ts, rules, player, empire) : goods_left(ts, rules, empire, player))) {
        switch (now) {
            case 0x54:
            case 0x55:
                now = 0x53;  // a plain peace
                break;
            case 0x60:
                now = 0x5F;  // the same thanks without a present
                break;
            case 0x67:
                now = 0x66;  // the same war without a price
                break;
            default:
                now = 0;
                break;
        }
    }
    if (now != message) {
        OPENMOO2_LOG_DEBUG("sim", "the message {:#x} of empire {} to empire {} is out of date: {:#x}", message, empire,
                           player, now);
        ts.players.w8_of(empire, kMessage, player, now);
    }
}

// The technologies the player may offer in exchange, up to the worth the empire stored.
std::vector<std::pair<int, int>> request_exchange_list(TurnState& ts, Diplomacy& dip, int player, int empire) {
    const auto most = static_cast<std::int32_t>(ts.diplomacy.core.players.u32_of(empire, 0x78F, player));
    std::vector<std::pair<int, int>> out;
    for (const auto& e : dip.tech_offer_list(player, empire, 0, most, true)) {
        out.emplace_back(static_cast<int>(e.first), static_cast<int>(e.second));
    }
    return out;
}

}  // namespace

void settle_requests(TurnState& ts, const TurnRules& rules) {
    if (!rules.diplomacy.fix_outdated_requests && !rules.diplomacy.fix_only_own_goods) {
        return;
    }
    for (int player = 0; player < ts.num_players; ++player) {
        for (int empire = 0; empire < ts.num_players && is_human(ts, player); ++empire) {
            if (empire != player && !is_human(ts, empire)) {
                settle_request(ts, rules, player, empire);
            }
        }
    }
}

void drop_requests(TurnState& ts) {
    for (int player = 0; player < ts.num_players; ++player) {
        for (int empire = 0; empire < ts.num_players; ++empire) {
            if (is_proposal_message(ts.players.u8_of(empire, kMessage, player))) {
                OPENMOO2_LOG_DEBUG("sim", "the request of empire {} to empire {} is dropped", empire, player);
                ts.players.w8_of(empire, kMessage, player, 0);
            }
        }
    }
}

// That list for the screen; the generator is put back.
std::vector<std::uint16_t> empire_request_techs(TurnState& ts, const DiplomacyRules& diplomacy,
                                                const ResearchRules& research, PlayerId player, int empire) {
    OPENMOO2_LOG_TRACE("sim", "exchange list of empire {} for empire {}'s request", player, empire);
    std::vector<std::uint16_t> out;
    const Rng saved = ts.rng;
    {
        DiplomacyLoan loan(ts);
        Diplomacy dip(ts.diplomacy, diplomacy, research);
        for (const auto& e : request_exchange_list(ts, dip, static_cast<int>(player), empire)) {
            out.push_back(static_cast<std::uint16_t>(e.first));
        }
    }
    ts.rng = saved;
    return out;
}

// The end of 0x1A5A0 for a message that asks something.
CommandResult apply_empire_answer(TurnState& ts, const TurnRules& rules, PlayerId player, const AnswerEmpire& o) {
    if (auto r = check_pair(ts, player, o.empire); !r.ok()) {
        return r;
    }
    const int h = static_cast<int>(player);
    const int empire = o.empire;
    const int asked = ts.players.u8_of(empire, kMessage, h);
    if (!is_proposal_message(asked)) {
        return refuse(CommandRefusal::not_possible,
                      std::format("empire {} asks empire {} nothing (message {})", empire, h, asked));
    }
    settle_request(ts, rules, h, empire);  // a game saved before the repair can hold one that is out of date
    const int message = ts.players.u8_of(empire, kMessage, h);
    if (message == 0) {
        CommandResult out;
        open_request_scene(ts.rng);
        finish_turn_reports(ts, rules);
        out.message = std::format("the request of empire {} (message {:#x}) is out of date", empire, asked);
        return out;
    }
    if (o.accept && wish_locked(ts, h, empire, message)) {
        // The lock came after the wish: it is void, before anything of its price changes hands.
        CommandResult out;
        open_request_scene(ts.rng);
        ts.players.w8_of(empire, kMessage, h, 0);
        finish_turn_reports(ts, rules);
        out.treaty_kept = true;
        out.message = std::format("the wish of empire {} (message {:#x}) is void: the campaign keeps the treaty",
                                  empire, message);
        return out;
    }
    const bool exchange = message == kExchangeRequest && o.accept;
    std::size_t line = 0;
    if (exchange) {
        const auto list = empire_request_techs(ts, rules.diplomacy, rules.research, player, empire);
        const auto at = std::ranges::find(list, o.take);
        if (at == list.end()) {
            return refuse(CommandRefusal::not_possible,
                          std::format("technology {} is not one empire {} offers empire {} ({} offered)", o.take,
                                      empire, h, list.size()));
        }
        line = static_cast<std::size_t>(at - list.begin());
    }
    CommandResult out;
    open_request_scene(ts.rng);
    if (exchange) {
        with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan& loan) {
            dip.gain_tech(h, o.take);
            loan.gained(rules, dip);
            dip.gain_tech(empire, ts.diplomacy.core.players.u8_of(empire, 0x7AF, h));
            loan.gained(rules, dip);
        });
    }
    // The original takes the number of the chosen line for the answer: only the first line counts as a yes. With
    // fix.diplomacy.exchange_is_yes every line does.
    const bool agreed = o.accept && message != 0x7D && (!exchange || line == 0 || rules.diplomacy.fix_exchange_is_yes);
    with_diplomacy(ts, rules, [&](Diplomacy& dip, DiplomacyLoan&) { dip.remember_gift(empire, h, agreed); });
    out.reply = agreed ? agree_with_empire(ts, rules, h, empire, message, out.reply_wording)
                       : refuse_empire(ts, rules, h, empire, message, out.reply_wording);
    out.answer = agreed || exchange ? 1 : 0;
    ts.players.w8_of(empire, kMessage, h, 0);
    finish_turn_reports(ts, rules);
    OPENMOO2_LOG_DEBUG("sim", "empire {} answered empire {}'s message {:#x}: agreed={}, reply {:#x}", h, empire,
                       message, agreed, out.reply);
    out.message = std::format("empire {} {} empire {} (message {:#x}, answer {:#x})", h,
                              out.answer == 1 ? "agreed with" : "refused", empire, message, out.reply);
    return out;
}

bool empire_talks(const TurnState& ts, PlayerId player, int other) {
    const int mode = ts.diplomacy.mode;
    return mode != council_human_elected && mode != council_other_elected && worst_relation(ts, player, other) >= -99;
}

// The full menu of a computer player who talks: neither empire has the race pick of the restricted menu.
bool audience_builds_lists(const TurnState& ts, PlayerId player, int other) {
    if (static_cast<int>(player) >= ts.num_players || other < 0 || other >= ts.num_players) {
        return false;
    }
    return !is_human(ts, other) && !small_menu(ts.players, static_cast<int>(player), other) &&
           empire_talks(ts, player, other);
}

// The orders that apply_diplomacy_command handles.
bool is_diplomacy_order(const Command& command) {
    return std::holds_alternative<ProposeTreaty>(command.order) || std::holds_alternative<BreakTreaty>(command.order) ||
           std::holds_alternative<DeclareWar>(command.order) || std::holds_alternative<Surrender>(command.order) ||
           std::holds_alternative<ToggleIgnore>(command.order) || std::holds_alternative<SetSpyMode>(command.order) ||
           std::holds_alternative<SendSpies>(command.order) || std::holds_alternative<Demand>(command.order) ||
           std::holds_alternative<OfferGift>(command.order) || std::holds_alternative<ExchangeTech>(command.order) ||
           std::holds_alternative<TalkScene>(command.order);
}

namespace {

// The draws of the audience's scene (0x1B92E, 0x17C07): the music of the room every time it is built; when it opens
// also the greeting's wording, first prepared and then shown, and in between the lists of the exchange where there are
// some.
CommandResult talk_scene(TurnState& ts, PlayerId player, const TalkScene& o) {
    if (auto r = check_pair(ts, player, o.other); !r.ok()) {
        return r;
    }
    const bool human = is_human(ts, o.other);
    if (human && ts.game_mode != kHotseatMode) {
        return refuse(CommandRefusal::unsupported,
                      std::format("empire {} is no human at the same computer (game mode {})", o.other, ts.game_mode));
    }
    if (!human && !o.opens) {
        return refuse(CommandRefusal::unsupported,
                      std::format("the scene with computer empire {} never changes sides", o.other));
    }
    constexpr std::uint32_t kRoomMusic = 3;
    (void)ts.rng.rnd(kRoomMusic);
    if (o.opens) {
        (void)draw_wording(ts.rng);
        if (audience_builds_lists(ts, player, o.other)) {
            (void)draw_wording(ts.rng);  // the lists' own draw: one step of the generator
        }
        (void)draw_wording(ts.rng);
    }
    CommandResult out;
    out.message = std::format("talk of empires {} and {}: {}", player, o.other, o.opens ? "opens" : "changes sides");
    return out;
}

// Whether the audience shows a message of the empire after the command (and draws its wording).
bool shows_reply(const Command& command, const CommandResult& out) {
    if (!out.ok()) {
        return false;
    }
    if (const auto* war = std::get_if<DeclareWar>(&command.order)) {
        return war->at_once;
    }
    if (std::holds_alternative<ExchangeTech>(command.order)) {
        return out.answer == 0;  // an agreed exchange has a fixed text
    }
    return std::holds_alternative<ProposeTreaty>(command.order) || std::holds_alternative<BreakTreaty>(command.order) ||
           std::holds_alternative<Demand>(command.order) || std::holds_alternative<OfferGift>(command.order);
}

// The empire an order of the audience is about; -1 for the orders of the races screen.
int partner_of(const Command& command) {
    return std::visit(
        [](const auto& order) -> int {
            using T = std::decay_t<decltype(order)>;
            if constexpr (std::is_same_v<T, ProposeTreaty> || std::is_same_v<T, BreakTreaty> ||
                          std::is_same_v<T, Demand> || std::is_same_v<T, OfferGift> ||
                          std::is_same_v<T, ExchangeTech>) {
                return order.other;
            } else {
                return -1;
            }
        },
        command.order);
}

// Sends the order to its routine.
CommandResult apply_order(TurnState& ts, const TurnRules& rules, const Command& command) {
    return std::visit(
        [&](const auto& order) -> CommandResult {
            using T = std::decay_t<decltype(order)>;
            if constexpr (std::is_same_v<T, ProposeTreaty>) {
                return propose_treaty(ts, rules, command.player, order, command.consent);
            } else if constexpr (std::is_same_v<T, BreakTreaty>) {
                return break_treaty(ts, rules, command.player, order, command.consent);
            } else if constexpr (std::is_same_v<T, DeclareWar>) {
                return declare_war(ts, rules, command.player, order, command.consent);
            } else if constexpr (std::is_same_v<T, Surrender>) {
                return surrender(ts, rules, command.player, order, command.consent);
            } else if constexpr (std::is_same_v<T, ToggleIgnore>) {
                return toggle_ignore(ts, command.player, order);
            } else if constexpr (std::is_same_v<T, SetSpyMode>) {
                return set_spy_mode(ts, command.player, order);
            } else if constexpr (std::is_same_v<T, SendSpies>) {
                return send_spies(ts, command.player, order);
            } else if constexpr (std::is_same_v<T, Demand>) {
                return demand(ts, rules, command.player, order, command.consent);
            } else if constexpr (std::is_same_v<T, OfferGift>) {
                return offer_gift(ts, rules, command.player, order, command.consent);
            } else if constexpr (std::is_same_v<T, ExchangeTech>) {
                return exchange_tech(ts, rules, command.player, order, command.consent);
            } else if constexpr (std::is_same_v<T, TalkScene>) {
                return talk_scene(ts, command.player, order);
            } else {
                return refuse(CommandRefusal::unsupported, "not a diplomacy order");
            }
        },
        command.order);
}

}  // namespace

CommandResult apply_diplomacy_command(TurnState& ts, const TurnRules& rules, const Command& command) {
    CommandResult out = apply_order(ts, rules, command);
    const int partner = partner_of(command);
    if (shows_reply(command, out)) {
        out.reply_wording = draw_wording(ts.rng);
        // Two refusals name a star, that of the last quarrel (0x67F of the empire that speaks).
        constexpr int kShipsNearUs = 0x92, kColonyAttacked = 0x97, kQuarrelStar = 0x67F;
        if (partner >= 0 && out.offer_kind == 0 && (out.reply == kShipsNearUs || out.reply == kColonyAttacked)) {
            const int star = ts.players.i16_of(partner, kQuarrelStar, command.player);
            out.offer_star = star >= 0 && star < ts.num_stars ? star : -1;
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "diplomacy: {} (done {}, answer {}, reply {:#x})", out.message, out.ok(), out.answer,
                       out.reply);
    // A demand or proposal that brings the relations to the bottom ends the talks: the empire says so after its reply.
    if (out.ok() && partner >= 0 && !is_human(ts, partner) && worst_relation(ts, command.player, partner) < -99) {
        out.farewell_wording = draw_wording(ts.rng);
    }
    return out;
}

std::vector<int> systems_to_hand_over(TurnState& ts, const TurnRules& rules, int giver, int taker) {
    OPENMOO2_LOG_TRACE("sim", "systems empire {} may hand over to empire {}", giver, taker);
    if (giver < 0 || taker < 0 || giver >= ts.num_players || taker >= ts.num_players || giver == taker) {
        return {};
    }
    return hand_over_stars(ts, rules, giver, taker);
}

}  // namespace openmoo2::sim
