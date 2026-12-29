// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Diplomacy of 1.31 (docs/re/diplomacy.md, issue #128): relation events, treaty changes, the per-turn steps, the AI's
// own initiative (planners, messages, offers, wishes, the ask of the human) and the answer to a proposal. Pure integer
// code in the original's arithmetic and order (`/` is C division), no I/O, no clock (ADR 0005). The state is the table
// of player records of the original's layout as bytes (record_table.hpp): every empire's view of every other empire is
// a per-pair array in its record (offsets in `dip`), so each function can be compared byte for byte with the models
// original/tools/diplomacy.py, diplomacy_ai.py and diplomacy_talk.py. Numbers of messages are ids only; texts never
// appear. What needs the galaxy tables (colonies near an empire, systems seen, a system to offer) is injected.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/sim/diplomacy_rules.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/turn_message.hpp"

namespace openmoo2::sim {

// Offsets inside a player record (own names). `x[o]` arrays are indexed by the other empire o.
namespace dip {
inline constexpr int kElim = 0x24, kRace = 0x25, kPers = 0x27, kCtl = 0x28, kPop = 0xA6, kGross = 0xAE, kFoodNet = 0xB0,
                     kUpkeep = 0xB4, kTreasury = 0x32, kGov = 0x1DF, kContact = 0x584, kContactNew = 0x58C,
                     kOwn = 0x595, kScore = 0x5E8, kPower = 0x5EC, kWarFlag = 0x60F, kAtt = 0x617, kAttTarget = 0x61F,
                     kTreaty = 0x627, kTrade = 0x62F, kResearch = 0x637, kTribute = 0x63F, kEvKind = 0x64F,
                     kEvPool = 0x657, kEvAmt = 0x65F, kEvX2 = 0x66F, kEvX1 = 0x67F, kRel0 = 0x68F, kV6CF = 0x6CF,
                     kRep = 0x6D7, kV6DF = 0x6DF, kV6E7 = 0x6E7, kV6EF = 0x6EF, kV6FF = 0x6FF, kV70F = 0x70F,
                     kV717 = 0x717, kRefusals = 0x71F, kV727 = 0x727, kBond = 0x72F, kV737 = 0x737, kV747 = 0x747,
                     kPrevTreaty = 0x74F, kV7E4 = 0x7E4, kV7EC = 0x7EC, kV7EE = 0x7EE, kV7F6 = 0x7F6, kV7FE = 0x7FE,
                     kV806 = 0x806, kV80E = 0x80E, kV816 = 0x816, kV817 = 0x817, kV88F = 0x88F, kPending = 0x897,
                     kPickB2 = 0x8B2, kPickCharm = 0x8B3, kPickB8 = 0x8B8, kMood = 0x60E, kPlan = 0x7C7,
                     kFluxFlag = 0x8BC, kMil = 0x60C, kWarCause = 0x787, kPlanByte9 = 0x7C9, kPlanAgainst = 0x7CA,
                     kPlanWar = 0x7CB, kOfferWord = 0x7CC, kOfferByte = 0x7DC, kMemTarget = 0x837, kMemCount = 0x847,
                     kMemValue = 0x857, kAskReason = 0x887, kV827 = 0x827, kGiftPrice = 0x78F, kGiftTech = 0x7AF,
                     kCouncilVote = 0xE72, kAppState = 0x117, kTechGov = 0x89F, kHist = 0xB9B;
inline constexpr int kRelStep = 0x10;  // the four components lie 0x10 apart
inline constexpr int kEvMessageOnly = 10000;
}  // namespace dip

// What the galaxy tables answer for the diplomacy code (the callers own them; unset = 0 / nothing).
// One colony of an empire near another's worlds: its planet, distance and worth (-1 = none).
struct NearColony {
    int planet = -1;
    int far = -1;
    int value = 0;
    int pop = 0;
};
struct DiplomacyHooks {
    std::function<int(int)> leader_bonus;  // diplomacy value of the best officer of an empire
    std::function<std::optional<NearColony>(int, int)> near_colony;
    std::function<int(int, int)> seen_systems;  // systems with a fleet of a that b can see
    std::function<int(int, int, int)>
        star_offer;  // (giver, taker, flag) -> star id or -1 (injected by the oracle checks)
    std::function<std::vector<int>(int, int)>
        star_candidates;                               // (giver, taker) -> stars the giver may offer, by population
    std::function<bool(int, int, int)> star_offer_ok;  // (star, giver, taker)
    std::function<int(int)> colony_total;              // sum of a colony value over an empire's colonies
    std::function<int(int, int)> star_overlap;
    // The whole technology gain (0xE4204) with the recalculations the original runs at once; unset: the research port
    // alone, whose effects wait in core.effects (`take_tech_effects`).
    std::function<void(int empire, int tech)> gain_tech;
    // A computer empire gives up and serves another one (0xE4D06) with the news event; unset: only in peace_talks.
    std::function<void(int empire, int to)> surrender;
    bool store_offers = false;  // an offer for the audience goes into both records (0x54CC0)
};

// What the caller has to do after a call.
enum class DipEffectKind : std::uint8_t { queue_offer };
struct DipEffect {
    DipEffectKind kind{};
    int a = 0;
    int b = 0;
    friend bool operator==(const DipEffect&, const DipEffect&) = default;
};

// The player records and the values the diplomacy code needs besides them.
struct DiplomacyState {
    ResearchState core{};  // the player table, the player count, difficulty / stardate options, the generator
    int mode = 0;          // the council's: 3 = every pair at total war, 2 = a refused own election
    int galaxy_size = 0;   // 0 small .. 4 huge
    int flux_state = 0;    // state of the hyperspace flux event (2, 4, 6 = running)
    DiplomacyHooks hooks{};
    std::vector<DipEffect> effects{};
    std::vector<std::pair<int, Message>> messages{};  // the turn summary's records: empire, record
    // The four globals the offer assembly fills.
    std::int64_t offer_bc = 0, offer_tech = 0, offer_star = 0xFFFF, offer_treaty = 0;
    // The peace talks the AI opened instead of a plain peace (AI, broker), see ai_peace.
    std::vector<std::pair<int, int>> peace_talks{};
};

// What a computer empire asks of a human (ask_choice).
struct AskChoice {
    int kind = 0;  // 0 nothing, 1..4 see docs/re/diplomacy.md 6.9
    bool has_limit = false;
    std::int64_t limit = 0;
    std::int64_t reason = 0;
};
// The answer of a computer empire in an audience: class, message and counter-offer.
struct AudienceReply {
    int cls = 0;
    bool has_message = false;
    int message = 0;
    int out_kind = 0;
    std::int64_t out_treaty = 0, out_bc = 0, out_star = 0, out_tech = 0;
};

// The AI's answer to a demand of the human (0x539D9): `accepted` and the reply message (0 = none written).
struct DemandAnswer {
    bool accepted = false;
    int message = 0;
};

// The diplomacy routines over one DiplomacyState.
class Diplomacy {
public:
    using I = std::int64_t;
    Diplomacy(DiplomacyState& state, const DiplomacyRules& rules, const ResearchRules& research)
        : s_(state), r_(rules), res_(research), tech_(state.core, research) {}

    // ---- helpers (section 5.4) ----
    // The personality that counts from a towards b (6 = a vengeful empire that was betrayed by b).
    [[nodiscard]] I temper(int a, int b) const;
    // Empires at war with a other than b, humans counting twice.
    [[nodiscard]] I war_partners(int a, int b) const;
    // One plus the empires a has contact with.
    [[nodiscard]] I contacts_plus_one(int a) const;
    // Fleet power of b as a sees it, percent of a's as b sees it, at most 800, halved per own war.
    [[nodiscard]] I strength_ratio(int a, int b) const;
    // Score and upkeep of a in percent of b's.
    [[nodiscard]] I score_ratio(int a, int b) const;
    [[nodiscard]] I upkeep_ratio(int a, int b) const;
    // b's power against a's in percent, -300..300.
    [[nodiscard]] I power_trend(int a, int b) const;
    // Difference in population in percent, then a draw up to it.
    [[nodiscard]] I pop_gap(int a, int b);
    // Difference and ratio of the trade both sides see.
    [[nodiscard]] I trade_gap(int a, int b) const;
    [[nodiscard]] I trade_volume_ratio(int a, int b) const;
    // The lowest of the four relation values from a towards b.
    [[nodiscard]] I worst_relation(int a, int b) const;
    // Whether a and b may change to treaty `kind` (7 trade, 8 research).
    [[nodiscard]] I can_change_treaty(int a, int b, I kind) const;
    // Relations stay within -200..120; a refusal costs 10 on each; relations with unmet empires are cleared.
    void clamp_rel_all();
    void refusal_penalty(int a, int b);
    void clear_unmet();

    // ---- events and treaty changes (sections 2 and 4) ----
    // `subj` judges an action of `other` (amount, kind of event); -10000 only tells a human.
    // `limits`: a big change stops at the limits of a relation also without fix.diplomacy.relation_overflow.
    void relation_event(I amount, I other, I subj, I kind, I x1 = 0, I x2 = 0, bool limits = false);
    // Who really ends an agreement: the empire named first or the other one. The original often names the person first
    // when a computer empire ends it because of something he did; only fix.diplomacy.treaty_end_penalty asks (#1568,
    // #1759).
    enum class EndedBy : std::uint8_t { first, second };
    // The statements in which an empire names the treaty it has just ended (+0x6DF of its record). A treaty it ended
    // itself is no reason to hold something against the other one afterwards.
    [[nodiscard]] static constexpr bool names_ended_treaty(I message) { return message >= 0x30 && message <= 0x38; }
    // End one agreement, with the penalty for the side that ends it.
    void end_research(int a, int b, EndedBy by = EndedBy::first);
    void end_trade(int a, int b, EndedBy by = EndedBy::first);
    void end_tribute(int a, int b, EndedBy by = EndedBy::first);
    // A campaign keeps the treaty (or the war) between a and b as it is (campaign_marks.hpp): the four routines below
    // do nothing, and the computer players do not talk of changing it.
    [[nodiscard]] bool locked(int a, int b) const;
    // Treaty changes; `pending_actions` carries out the orders the screens wrote.
    void break_treaty(int a, int b, EndedBy by = EndedBy::first);
    void declare_war(int a, int b, EndedBy by = EndedBy::first);
    void make_peace(int a, int b);
    void set_tribute(int a, int b, I amount);
    void set_treaty(int a, int b, int kind);
    void pending_actions();
    // A new game.
    void init_pair_state();

    // Turn steps in their order: pressure, drift of relations, start of turn (counters and messages), attitudes.
    // ---- per-turn steps (section 3) ----
    void pressure_on_humans();
    void relax_relations();
    void turn_begin();
    // `viewer` is the current player: changed treaties are told only when this empire knows one of the two; -1 = to
    // everybody who does, whoever is the current player.
    void turn_start(int viewer = 0);
    void treaty_messages(int viewer);
    // Step 42: what a human empire does with a new contact (the first meeting clears the treaty and adds the bond, an
    // AI subject gets a relation event, a human pair a memo; a later new contact only the event or memo).
    void first_contact();
    void attitude_drift();
    // Answer class of AI a to a proposal of b: 0 flat refusal, 2 refusal, 1 reluctant, 3 accepts.
    I answer_class(int a, int b, I hardness, int comp);

    // ---- AI initiative (section 6) ----
    // The computer initiative of section 6, one function per part (see the .cpp for each).
    void ai_react_events();
    void scare_events();
    void ally_attacked(int a, int b);
    void ally_conflict();
    void ai_treaties();
    void ai_peace();
    void war_planner();
    void war_counter_message(int a, int b, I kind);
    void react_to_event(int a, int b);
    void pact_event_message(int a, int b);
    void ally_war_message(int a, int b);
    void ally_peace_message(int a, int b);
    void ai_messages();
    // The whole planner pass of 0x252A7 in the original's order.
    void ai_planners();

    // ---- talk (sections 6.7 to 6.9) ----
    [[nodiscard]] bool council_free(int a, int i) const;
    // Trading of technologies and the choice of a partner.
    I tech_price(int app) const;
    void tech_swap();
    I peace_partner(int a);
    // Techs `b` knows that `a` could get with a's value of each, kept when lo <= value <= hi, optionally sorted.
    [[nodiscard]] std::vector<std::pair<int, I>> tech_offer_list(int a, int b, I lo, I hi, bool sort);
    // One offer from a to b; the four offer words of the state take the result.
    I offer_assembly(int a, int b, I level, I kind4, I tech_ok, I bc_ok, I star_ok);
    // War talk, wishes and demands of the computer empires.
    void war_talk(int a, int b);
    I willingness(int first, int second);
    bool wish_gate(int a, int b);
    void clear_wish_pressure(int a, int b);
    void gift_tech(int a, int b);
    void ai_wish(int a, int b);
    AskChoice ask_choice(int a, int h);
    void ai_ask_human();
    AudienceReply audience_answer(int a, int h, I kind);

    // ---- the human player's actions (docs/re/diplomacy-actions.md, issue #190) ----
    // The bonds both empires get when a trade or research treaty is signed (the first half of 0x5223F / 0x52150).
    void add_treaty_bond(int a, int b);
    // What AI `ai` does after the human `human` ended something: kind 1 / 2 a pact or alliance, 7 the trade treaty, 8
    // the research treaty, 9 the tribute (0x533F4, 0x5356C, 0x534C9, 0x5360F). Draws two numbers; returns the reply
    // message.
    int break_reaction(int kind, int human, int ai);
    // The part of an accepted counter-offer that the human pays (0x19B78): BC, a tribute, a technology. False when the
    // offer is a system (the hand-over of a system is not ported); nothing is changed then.
    bool apply_counter_offer(int human, int ai, const AudienceReply& reply);
    void gain_tech(int p, int app);
    // The effects of the technologies gained since the last call (design lists, colonies, star marks) in the order the
    // original runs them; the caller applies them (`apply_tech_gain_effects`) once the player table is back.
    [[nodiscard]] std::vector<ResearchEffect> take_tech_effects() {
        std::vector<ResearchEffect> out;
        out.swap(s_.core.effects);
        return out;
    }
    // 0x26BBD: how much empire `x` asks of `y` in an exchange of technologies, in percent (one draw rnd(150)); `mode` 1
    // is the variant the other callers use. 0x26D19 (`swap_lists`) scales the values with it.
    I swap_ratio(int x, int y, int mode = 0);
    // One line of the exchange lists: `take` is a technology of `y` that `x` may get, `give` the technology `x` gives
    // for it (0: `y` does not want anything of `x`, 1: the original's placeholder when nothing of `x` is worth as
    // much).
    struct SwapEntry {
        int take = 0;
        int give = 0;
        friend bool operator==(const SwapEntry&, const SwapEntry&) = default;
    };
    // 0x26D19: the exchange lists of `x` with `y` (draws once, in the ratio).
    [[nodiscard]] std::vector<SwapEntry> swap_lists(int x, int y);
    // Whether an empire can get a technology at all; one it knows already it cannot (`Research::may_get`).
    [[nodiscard]] bool may_get(int p, int app) const { return tech_.may_get(p, app); }
    // 0x2755F: the reply `message` of AI `ai` to `human` (one of the refusals 0x8A..0x98 or 0xAE) becomes 0xAF and the
    // pair's grudge counter is set when the AI is already angry (counter below -3).
    void grumpy_reply(int ai, int human, I& message);
    // The AI's answer to a demand of the human (0x539D9), docs/re/diplomacy-actions.md "Demand". `kind` 0 declare war
    // on `third`, 1 make peace with `third`, 2 break the alliance with `third`, 3 / 4 a tribute of 5% / 10%, 5 stop
    // spying, 6 a technology (`third` = tech id), 7 a system (`third` = star), 8 remove a fleet. The human's view of
    // the AI already lost 50 on every relation component when it returns (five refusal penalties); the handler adds one
    // more.
    DemandAnswer demand_answer(int human, int ai, int kind, int third, I star_population = 0);
    // 0x51E3B: how far b's best finished field is above a's, percent, +-300 (300 when a has none).
    [[nodiscard]] I tech_gap(int a, int b) const;
    // 0xDCAEE: cost of the dearest finished research field of an empire, divided by 25.
    [[nodiscard]] I best_field_cost(int p) const;
    // 0x53723: the AI `taker` thanks `giver` for a gift of `kind` (1 BC with `amount`, 2 a tribute with `amount` 1 or
    // 2, 3 a technology `amount`, 4 a system): lowers the grudge counters and raises reputation and attitude; returns
    // the reply message index. `star_population` is the giver's population at the system for kind 4.
    // `small`: a technology that counts less (small_technology), its worth for the mood is a quarter.
    int gift_thanks(int giver, int taker, int kind, I amount, I star_population = 0, bool small = false);
    // opt.diplomacy.small_technologies_less (#2433): a technology worth `value` to the computer empire `taker` is a
    // small one when that is less than a quarter of the middle one of those it could begin to research now, by its own
    // rating. Always false without the option, for a person, and when nothing is left to research.
    [[nodiscard]] bool small_technology(int taker, I value) const;
    // An accepted "remove fleet" demand (0x1B55C): the partner's counter for the human gets 10 + rnd(50) + rnd(50).
    void start_leave_timer(int ai, int human);
    // The swap list the original rebuilds after a technology gift (0x26D19) draws one number from the generator.
    void swap_list_draw() { (void)rnd(150); }
    // 0x276E6: the gift memory counter of a pair (both records) goes up (good = true) or down. A `small` gift makes up
    // for refusals, but lifts it to 1 at most.
    void remember_gift(int a, int b, bool good, bool small = false);
    // The offer the last offer assembly built, copied into both empires' records (0x54CC0): the treaty and technology
    // bytes at +0x75F / +0x767 and the BC and system words at +0x777 / +0x7B7, each indexed by the other empire.
    void write_offer_queue(int a, int b);

    // True after a research call the original would not have left (the models raise there); the state is unspecified.
    [[nodiscard]] bool failed() const noexcept { return failed_; }
    [[nodiscard]] DiplomacyState& state() noexcept { return s_; }

private:
    // `o` indexes an array of 1, 2 or 4 byte items, for the empires 8 to 12 always one with an entry per empire
    [[nodiscard]] I u8(int p, int off, int o = 0) const { return s_.core.players.u8_of(p, off, o); }
    [[nodiscard]] I i8(int p, int off, int o = 0) const { return s_.core.players.i8_of(p, off, o); }
    void set8(int p, int off, int o, I v) { s_.core.players.w8_of(p, off, o, v); }
    // Adds to a counter of one byte with a sign. The original lets it run over: 130 turns of protection read as -126.
    // With fix.diplomacy.counter_overflow it stops at its limit.
    void count8(int p, int off, int o, I by);
    // The four offer words, to keep the offer for one person while the next one's is built.
    struct Offer {
        std::int64_t bc = 0, tech = 0, star = 0xFFFF, treaty = 0;
    };
    [[nodiscard]] Offer offer() const { return {s_.offer_bc, s_.offer_tech, s_.offer_star, s_.offer_treaty}; }
    void set_offer(const Offer& offer);
    [[nodiscard]] I i16(int p, int off, int o = 0) const { return s_.core.players.i16_of(p, off, o); }
    void set16(int p, int off, int o, I v) { s_.core.players.w16_of(p, off, o, v); }
    [[nodiscard]] I i32(int p, int off, int o = 0) const {
        return static_cast<std::int32_t>(s_.core.players.u32_of(p, off, o));
    }
    [[nodiscard]] I ru32(int p, int off, int o = 0) const { return s_.core.players.u32_of(p, off, o); }
    void set32(int p, int off, int o, I v) { s_.core.players.w32_of(p, off, o, v); }
    [[nodiscard]] int n() const { return s_.core.num_players; }
    [[nodiscard]] I difficulty() const { return s_.core.options.difficulty; }
    [[nodiscard]] I stardate() const { return s_.core.options.stardate_x10; }
    [[nodiscard]] bool human(int p) const { return u8(p, dip::kCtl) == 100; }
    I rnd(I v) { return s_.core.rng.rnd(static_cast<std::uint32_t>(v)); }
    [[nodiscard]] I rel(int a, int j, int b) const { return i16(a, dip::kRel0 + dip::kRelStep * j, b); }
    void set_rel(int a, int j, int b, I v) { set16(a, dip::kRel0 + dip::kRelStep * j, b, v); }
    [[nodiscard]] I leader_bonus(int p) const { return s_.hooks.leader_bonus ? s_.hooks.leader_bonus(p) : 0; }
    void clamp_att(int a, int b);
    void notify_allies(I other, I subj, I x1);
    void lower_reputation(int a, int b, I amount);
    void broken_pact_penalty(int a, int b, I old, I small, I big, I code, EndedBy by);
    // With the repair: everybody else who knows `a` or `b` trusts `breaker` less (#1759, #2458).
    void others_trust_less(int a, int b, int breaker);
    // Whether the attitude falls when an agreement ends. It is one value for both sides, so with
    // fix.diplomacy.treaty_end_penalty it falls only where it is the feeling of the one who was left alone: a computer
    // empire that a person has left. Else the one who was left would be disliked for it, too.
    [[nodiscard]] bool mood_falls(int a, int b, EndedBy by) const;
    // Whether the empire named second remembers the end as a deed of the first one: the original always does, the
    // repair only when it was one.
    [[nodiscard]] bool counts_against_first(EndedBy by) const {
        return !r_.fix_treaty_end_penalty || by == EndedBy::first;
    }
    [[nodiscard]] I bond_unit(int a, int b) const;
    void mark_strong_neighbours(int i, PerEmpire<int>& kind, PerEmpire<int>& why);
    void peace_all(int a);
    void queue_offer(int a, int b) {
        s_.effects.push_back({DipEffectKind::queue_offer, a, b});
        if (s_.hooks.store_offers) {
            write_offer_queue(a, b);
        }
    }
    I build_offer(I a, I b, I ecx, I ebx, I tech_ok, I bc_ok, I star_ok) {
        return offer_assembly(static_cast<int>(a), static_cast<int>(b), ebx, ecx, tech_ok, bc_ok, star_ok);
    }
    [[nodiscard]] I table(const std::array<std::int32_t, kPersonalityValues>& t, I idx) const {
        return idx >= 0 && idx < kPersonalityValues ? t[static_cast<std::size_t>(idx)] : 0;
    }
    [[nodiscard]] I tier_rank(I f) const;
    [[nodiscard]] I hist(int p, I i);
    [[nodiscard]] I refusal_message(int a, int h);
    bool counter_offer(int a, int h, I level, I treaty_ok, I s1, I s2, I s3, AudienceReply& out);

    DiplomacyState& s_;
    const DiplomacyRules& r_;
    const ResearchRules& res_;
    Research tech_;
    bool failed_ = false;
};

}  // namespace openmoo2::sim
