// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The relations of 3 to 13 empires over many turns (#1709): people and computer players, random answers and orders in
// the audience, empires that fall, a council, and the game saved and loaded at random points. After every order and
// every turn both sides of each pair must say the same, no treaty lives on in a war or with a fallen empire, every
// counter stays in its range, and nobody hands over what he does not have. Made-up games, no data of the player.
// The short games run with every test; the long ones (13 sizes, 420 turns each) by hand:
//     openmoo2_tests "[.relations-long]"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_windows.hpp"

using namespace openmoo2;

namespace {

namespace dip = sim::dip;

constexpr int kMessage = 0x657, kHumanControl = 100, kMaster = 0xE72, kKnown = 3, kFirstWar = 4;
constexpr int kStarOwnerMark = 0x14;
constexpr std::array<sim::HumanSetup, 4> kPeople{{{5, 0}, {2, 3}, {7, 1}, {11, 6}}};

// The rules of a whole turn, battles included, with what the Remake recommends; not `repaired`: without the four
// switches this test is about.
const sim::TurnRules& rules_of(bool repaired) {
    static const auto made = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto rules = sim::TurnRules::from_rule_file(*file);
        REQUIRE(rules.has_value());
        std::array<std::unique_ptr<sim::TurnRules>, 2> out{std::make_unique<sim::TurnRules>(*rules),
                                                           std::make_unique<sim::TurnRules>(*rules)};
        auto switches =
            sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
        sim::apply_rule_fixes(*out[1], switches);
        for (const char* id : {"fix.diplomacy.counter_overflow", "fix.diplomacy.growth_after_350",
                               "fix.diplomacy.only_own_goods", "fix.diplomacy.outdated_requests"}) {
            REQUIRE(std::erase(switches, id) == 1);
        }
        sim::apply_rule_fixes(*out[0], switches);
        return out;
    }();
    return *made[repaired ? 1 : 0];
}

// One game to play.
struct Plan {
    int empires = 0;
    int people = 0;
    int turns = 0;
    std::uint32_t seed = 0;
    int first_turn = 0;  // the game starts as late as this, so that a short one sees the years behind it, too
};

// Plays a game and collects what must never be.
class Play {
public:
    Play(const Plan& plan, const sim::TurnRules& rules) : plan_(plan), rules_(rules), dice_(plan.seed) {
        sim::NewGameSettings s;
        s.players = static_cast<std::uint8_t>(plan.empires);
        s.galaxy_size = static_cast<std::uint8_t>(plan.empires > 8 ? 2 : 1);
        s.tech_level = 1;
        s.difficulty = static_cast<std::uint8_t>(plan.seed % 5);
        auto built =
            save::build_new_game_save(test::make_input(s, plan.seed * 2654435761U, test::plain_picks(),
                                                       std::span{kPeople}.first(static_cast<std::size_t>(plan.people))),
                                      "relations");
        INFO((built ? std::string{} : built.error().message));
        REQUIRE(built.has_value());
        game_ = std::move(*built);
        load();
        if (plan.first_turn != 0) {
            t().stardate += plan.first_turn;
            t().history_index = static_cast<std::uint16_t>(plan.first_turn % 350);
        }
        opinions_.assign(static_cast<std::size_t>(plan.empires * plan.empires), 0);
    }

    void run() {
        for (turn_ = 1; turn_ <= plan_.turns; ++turn_) {
            bool anybody = false;
            for (int p = 0; p < t().num_players; ++p) {
                if (person(p) && lives(p)) {
                    anybody = true;
                    sit_down(p);
                }
            }
            if (!anybody) {
                break;
            }
            if (chance(60)) {  // a computer player gives up and serves somebody: it falls in this turn
                const int e = pick(plan_.empires), to = pick(plan_.empires);
                if (e != to && lives(e) && lives(to) && !person(e) && living() > 3) {
                    t().players.w8(e, kMaster, to);
                }
            }
            stir();
            const auto report = sim::run_turn(t(), rules_, hooks());
            INFO("turn " << turn_ << ": " << report.error);
            REQUIRE(report.ok);
            look("the turn");
            if (t().council.session <= sim::council_in_session) {  // a refused ruling takes all requests back
                still_there("the turn");
            }
            if (chance(12)) {
                save_and_load();
            }
        }
    }

    [[nodiscard]] const std::vector<std::string>& faults() const { return faults_; }
    [[nodiscard]] int answers() const { return answers_; }
    [[nodiscard]] int orders() const { return orders_; }

private:
    sim::TurnState& t() { return *state_; }
    [[nodiscard]] bool person(int p) { return t().players.u8(p, dip::kCtl) == kHumanControl; }
    [[nodiscard]] bool lives(int p) { return t().players.u8(p, dip::kElim) == 0; }
    int living() {
        int n = 0;
        for (int p = 0; p < t().num_players; ++p) {
            n += lives(p) ? 1 : 0;
        }
        return n;
    }
    // The test's own dice; the game's generator stays its own.
    int pick(int n) { return static_cast<int>(dice_.rnd0(static_cast<std::uint32_t>(n))); }
    bool chance(int one_in) { return pick(one_in) == 0; }
    std::int64_t money(int p) { return static_cast<std::int32_t>(t().players.u32(p, dip::kTreasury)); }

    void fault(const std::string& what) {
        faults_.push_back(std::format("seed {}, {} empires, {} people, turn {}: {}", plan_.seed, plan_.empires,
                                      plan_.people, turn_, what));
    }
    void need(bool good, const std::string& after, const std::function<std::string()>& what) {
        if (!good) {
            fault(std::format("{} (after {})", what(), after));
        }
    }

    void load() {
        auto state = save::to_turn_state(game_, "relations");
        REQUIRE(state.has_value());
        const auto prices = state_ ? state_->invaders.prices : state->invaders.prices;  // only in the program's memory
        state_ = std::make_unique<sim::TurnState>(std::move(*state));
        state_->invaders.prices = prices;
    }

    // Through the file of the Remake and back.
    void save_and_load() {
        const auto error = save::apply_turn_state(game_, t(), "relations");
        INFO((error ? error->message : std::string{}));
        REQUIRE_FALSE(error);
        const auto remake = save::from_original_save(game_, std::nullopt, save::kOriginNewGame, "", "relations");
        REQUIRE(remake.has_value());
        const auto bytes = save::serialize_remake_save(*remake, "relations");
        REQUIRE(bytes.has_value());
        const auto read = save::parse_remake_save(*bytes, "relations");
        REQUIRE(read.has_value());
        auto back = save::to_game_save(*read, "relations");
        REQUIRE(back.has_value());
        game_ = std::move(*back);
        load();
    }

    // A request of a computer empire that waits for a person's answer.
    struct Waiting {
        int empire = 0, person = 0, message = 0;
    };

    // Whether the request can be asked as things stand, told anew from what each message says, not from the program.
    bool can_be_asked(sim::TurnState& s, const Waiting& w) {
        const sim::RecordTable& pl = s.players;
        const auto gone = [&](int e) { return e < 0 || e >= s.num_players || pl.u8(e, dip::kElim) != 0; };
        if (gone(w.empire) || gone(w.person)) {
            return false;
        }
        const int treaty = pl.u8_of(w.person, dip::kTreaty, w.empire);
        const bool war = treaty >= kFirstWar;
        const int third = pl.i8_of(w.empire, 0x787, w.person), wanted = pl.u8_of(w.empire, 0x7AF, w.person);
        switch (w.message) {
            case 0x53:
            case 0x54:
            case 0x55:
                return war;
            case 0x56:
                return treaty == 2 && !gone(third) && pl.u8_of(w.empire, dip::kTreaty, third) >= kFirstWar &&
                       pl.u8_of(w.person, dip::kTreaty, third) < kFirstWar;
            case 0x61:
                return treaty == 0 || treaty == 3;
            case 0x62:
                return treaty == 1;
            case 0x63:
                return !war && pl.u8_of(w.person, dip::kTrade, w.empire) == 0;
            case 0x64:
                return !war && pl.u8_of(w.person, dip::kResearch, w.empire) == 0;
            case 0x65:
                return !war && pl.u8(w.person, dip::kAppState + wanted) == kKnown &&
                       pl.u8(w.empire, dip::kAppState + wanted) != kKnown && !choices(s, w).empty();
            case 0x7D:
                return !war;
            default:
                return !war && has_goods(s, w.person, w.empire);
        }
    }

    // What the person may choose in an exchange the empire asks for.
    std::vector<std::uint16_t> choices(sim::TurnState& s, const Waiting& w) {
        return sim::empire_request_techs(s, rules_.diplomacy, rules_.research, static_cast<sim::PlayerId>(w.person),
                                         w.empire);
    }

    // Whether `giver` has something of what is written down for `taker`.
    bool has_goods(sim::TurnState& s, int giver, int taker) {
        const sim::RecordTable& pl = s.players;
        if (const int tribute = pl.u8_of(giver, 0x75F, taker); tribute != 0) {
            return pl.i16_of(taker, dip::kTribute, giver) <= 0 && tribute > pl.i16_of(giver, dip::kTribute, taker);
        }
        if (const int tech = pl.u8_of(giver, 0x767, taker); tech != 0) {
            // Nobody is asked for what the other one has by now (#2047).
            return pl.u8(giver, dip::kAppState + tech) == kKnown && pl.u8(taker, dip::kAppState + tech) != kKnown;
        }
        if (pl.i16_of(giver, 0x777, taker) != 0) {
            return static_cast<std::int32_t>(pl.u32(giver, dip::kTreasury)) > 0;
        }
        const auto systems = sim::systems_to_hand_over(s, rules_, giver, taker);
        return std::ranges::find(systems, pl.i16_of(giver, 0x7B7, taker)) != systems.end();
    }

    // Writes down the requests that can be asked now ...
    void note_requests(sim::TurnState& s) {
        waiting_.clear();
        for (int e = 0; e < s.num_players; ++e) {
            for (int p = 0; p < s.num_players; ++p) {
                const Waiting w{.empire = e, .person = p, .message = s.players.u8_of(e, kMessage, p)};
                if (e != p && sim::is_proposal_message(w.message) && can_be_asked(s, w)) {
                    waiting_.push_back(w);
                }
            }
        }
    }
    // ... and finds one that is gone although it still can be asked. `answered`: that one is gone for a good reason.
    void still_there(const std::string& after, std::pair<int, int> answered = {-1, -1}) {
        for (const Waiting& w : waiting_) {
            if (std::pair{w.empire, w.person} != answered) {
                need(t().players.u8_of(w.empire, kMessage, w.person) != 0 || !can_be_asked(t(), w), after, [&] {
                    return std::format("the valid request {:#x} of empire {} to {} is gone", w.message, w.empire,
                                       w.person);
                });
            }
        }
        waiting_.clear();
    }

    // Brings into one turn what a game spreads over many: computer players who have long not spoken do so soon, some
    // like or dislike a person very much, and wars begin among them. No treaty is written here, only what leads to one.
    void stir() {
        sim::RecordTable& pl = t().players;
        for (int e = 0; e < t().num_players; ++e) {
            if (person(e) || !lives(e)) {
                continue;
            }
            for (int o = 0; o < t().num_players; ++o) {
                if (o == e || !lives(o)) {
                    continue;
                }
                if (!person(o)) {
                    if (chance(15)) {
                        pl.w8_of(e, dip::kPending, o, 0);  // war at the start of the turn
                    }
                    continue;
                }
                if (chance(3)) {
                    pl.w16_of(e, dip::kV817, o, 250);
                    pl.w8_of(e, dip::kV88F, o, 200);
                }
                if (chance(4)) {
                    const int mood = chance(3) ? -80 : 90;
                    for (const auto& [a, b] : {std::pair{e, o}, std::pair{o, e}}) {
                        pl.w8_of(a, dip::kAtt, b, mood);
                        pl.w8_of(a, dip::kAttTarget, b, mood);
                        pl.w8_of(a, dip::kRep, b, mood);
                        for (int part = 0; part < 4; ++part) {
                            pl.w16_of(a, dip::kRel0 + dip::kRelStep * part, b, 0);
                        }
                    }
                }
            }
        }
    }

    // Everybody knows everybody: the homes of a made-up galaxy lie too far apart for a few turns.
    sim::TurnHooks hooks() {
        sim::TurnHooks h;
        h.before_step = [this](sim::TurnState& s, int step) {
            if (step == sim::kStepDiplomacyFirstContact) {
                for (int a = 0; a < s.num_players; ++a) {
                    for (int b = 0; b < s.num_players; ++b) {
                        if (s.players.u8(a, dip::kElim) == 0 && s.players.u8(b, dip::kElim) == 0) {
                            s.players.w8_of(a, dip::kContact, b, 1);
                            s.players.w8_of(a, dip::kOwn, b, 1);
                        }
                    }
                }
            }
            if (step == sim::kStepDiplomacyAiMessages) {  // the turn has cost somebody most of his money
                for (int p = 0; p < s.num_players; ++p) {
                    if (s.players.u8(p, dip::kElim) == 0 && chance(3)) {
                        s.players.w32(p, dip::kTreasury, pick(60));
                    } else if (chance(6)) {
                        s.players.w32(p, dip::kTreasury, 500 + pick(3000));
                    }
                }
            }
            if (step == sim::kStepCouncilTrigger && plan_.people == 1 && turn_ == plan_.turns * 3 / 4) {
                for (int star = 0; star < s.num_stars; ++star) {
                    s.stars.w8(star, kStarOwnerMark, 0);  // enough stars are settled: the council may meet
                }
            }
        };
        h.after_step = [this](sim::TurnState& s, const sim::StepRun& run) {
            if (run.step == sim::kStepDiplomacyAiMessages) {
                note_requests(s);
            }
        };
        h.council_vote = [this](const sim::CouncilState&, const sim::CouncilRules&) {
            return sim::CouncilPlan{.vote = pick(3), .answer = 1};
        };
        return h;
    }

    // One person's part of the turn: every message is answered, then some talks.
    void sit_down(int me) {
        if (plan_.people > 1) {
            note_requests(t());
            sim::take_seat(t(), rules_, static_cast<sim::PlayerId>(me));
            still_there(std::format("empire {} sat down", me));
        }
        for (int k = 0; k < 40; ++k) {
            const auto message = sim::next_empire_message(t(), static_cast<sim::PlayerId>(me));
            if (!message) {
                break;
            }
            hear(me, message->empire, message->message);
        }
        for (int k = pick(5); k > 0; --k) {
            talk(me, pick(plan_.empires));
        }
        // An ally is what draws people into the wars of others: a pact and then an alliance with whoever wants to.
        if (const int friend_of = pick(plan_.empires); friend_of != me && lives(friend_of) && chance(2)) {
            for (const std::uint8_t kind : {std::uint8_t{1}, std::uint8_t{2}}) {
                order(me, sim::ProposeTreaty{.other = narrow(friend_of), .kind = kind}, friend_of,
                      std::format("empire {} looks for an ally in {}", me, friend_of));
            }
        }
    }

    // What the message is about must still be there when it is read; the answer may not make anything out of nothing.
    void hear(int me, int empire, int message) {
        const bool question = sim::is_proposal_message(message);
        const int treaty = t().players.u8_of(me, dip::kTreaty, empire);
        const std::string name = std::format("message {:#x} of empire {} to {}", message, empire, me);
        const bool demand = (message >= 0x1C && message <= 0x24) || message == 0x69 || message == 0x6A;
        if (demand || message == 0x54 || message == 0x55 || message == 0x60) {
            const int giver = message == 0x55 || message == 0x60 ? empire : me;
            const int taker = giver == me ? empire : me;
            const int tribute = t().players.u8_of(giver, 0x75F, taker), tech = t().players.u8_of(giver, 0x767, taker);
            const int sum = t().players.i16_of(giver, 0x777, taker);
            need(tribute != 0 || tech == 0 || t().players.u8(giver, dip::kAppState + tech) == kKnown, name,
                 [&] { return std::format("empire {} does not know technology {}", giver, tech); });
            need(tribute != 0 || tech == 0 || t().players.u8(taker, dip::kAppState + tech) != kKnown, name,
                 [&] { return std::format("empire {} knows technology {} already", taker, tech); });
            need(tribute != 0 || tech != 0 || sum <= std::max<std::int64_t>(money(giver), 0), name,
                 [&] { return std::format("empire {} has {} of {} BC", giver, money(giver), sum); });
            if (tribute == 0 && tech == 0 && sum == 0) {
                need(has_goods(t(), giver, taker), name,
                     [&] { return std::format("empire {} may not hand over the system asked for", giver); });
            }
        }
        need(!question || (treaty >= kFirstWar) == (message >= 0x53 && message <= 0x55), name,
             [&] { return std::format("the request does not fit treaty {}", treaty); });
        need(message != 0x65 || !choices(t(), {.empire = empire, .person = me, .message = message}).empty(), name,
             [] { return std::string{"nothing is left to choose in the exchange"}; });
        bool taken = false;
        note_requests(t());
        if (!question) {
            taken = order(me, sim::ReadReport{.kind = sim::ReadReport::Kind::message, .number = narrow(empire)}, empire,
                          name);
        } else {
            sim::AnswerEmpire a{.empire = narrow(empire), .accept = !chance(3)};
            if (message == 0x65 && a.accept) {
                const auto list = sim::empire_request_techs(t(), rules_.diplomacy, rules_.research,
                                                            static_cast<sim::PlayerId>(me), empire);
                a.accept = !list.empty();
                a.take =
                    list.empty() ? std::uint16_t{0} : list[static_cast<std::size_t>(pick(narrow_size(list.size())))];
            }
            taken = order(me, a, empire, name);
        }
        ++answers_;
        still_there(name, {empire, me});
        const bool left = t().players.u8_of(empire, kMessage, me) != 0;
        need(taken && !left, name, [] { return std::string{"the answer is refused, the window would come for ever"}; });
        if (left) {
            t().players.w8_of(empire, kMessage, me, 0);  // the test itself goes on
        }
    }

    static std::uint8_t narrow(int v) { return static_cast<std::uint8_t>(v); }
    static int narrow_size(std::size_t v) { return static_cast<int>(v); }

    // One order in an audience; what the rules refuse changes nothing.
    void talk(int me, int other) {
        if (other == me || !lives(other) || !lives(me)) {
            return;
        }
        const std::uint8_t with = narrow(other);
        const std::string name = std::format("a talk of {} with {}", me, other);
        switch (pick(10)) {
            case 0:
            case 1:
            case 2:
            case 3: {
                constexpr std::array<std::uint8_t, 5> kKinds{1, 2, 3, 7, 8};
                order(
                    me,
                    sim::ProposeTreaty{
                        .other = with, .kind = kKinds[static_cast<std::size_t>(pick(5))], .accept_counter = chance(2)},
                    other, name);
                break;
            }
            case 4: {
                constexpr std::array<std::uint8_t, 5> kEnds{1, 2, 7, 8, 9};
                order(me, sim::BreakTreaty{.other = with, .which = kEnds[static_cast<std::size_t>(pick(5))]}, other,
                      name);
                break;
            }
            case 5:
                if (chance(3)) {
                    order(me, sim::DeclareWar{.other = with, .at_once = chance(2)}, other, name);
                }
                break;
            case 6: {
                const int kind = pick(9);
                const auto offers = sim::audience_offers(t(), rules_, static_cast<sim::PlayerId>(me), other);
                int target = 0;
                if (kind < 3 && !offers.demand_empires[static_cast<std::size_t>(kind)].empty()) {
                    target = offers.demand_empires[static_cast<std::size_t>(kind)].front();
                } else if (kind == 6 && !offers.demand_techs.empty()) {
                    target =
                        offers.demand_techs[static_cast<std::size_t>(pick(narrow_size(offers.demand_techs.size())))];
                }
                order(me,
                      sim::Demand{.other = with, .kind = narrow(kind), .target = static_cast<std::uint16_t>(target)},
                      other, name);
                break;
            }
            case 7:
            case 8: {
                const int kind = pick(5);
                const auto offers = sim::audience_offers(t(), rules_, static_cast<sim::PlayerId>(me), other);
                int amount = 0;
                if (kind == 2 && !offers.gift_techs.empty()) {
                    amount = offers.gift_techs[static_cast<std::size_t>(pick(narrow_size(offers.gift_techs.size())))];
                } else if (kind == 4 && !offers.gift_money.empty()) {
                    amount = offers.gift_money.front();
                }
                order(me,
                      sim::OfferGift{.other = with, .kind = narrow(kind), .amount = static_cast<std::uint16_t>(amount)},
                      other, name);
                break;
            }
            default: {
                const auto offers = sim::audience_offers(t(), rules_, static_cast<sim::PlayerId>(me), other);
                if (!offers.exchange.empty()) {
                    const auto& line =
                        offers.exchange[static_cast<std::size_t>(pick(narrow_size(offers.exchange.size())))];
                    order(me, sim::ExchangeTech{.other = with, .give = line.second, .take = line.first}, other, name);
                }
                break;
            }
        }
    }

    // Gives an order; money may only change hands by it. False = the rules refuse it.
    template <typename Order>
    bool order(int me, const Order& what, int other, const std::string& name) {
        std::int64_t before = 0, after = 0;
        for (int p = 0; p < t().num_players; ++p) {
            before += money(p);
        }
        sim::Command command{.player = static_cast<sim::PlayerId>(me), .order = what};
        if (person(other)) {
            command.consent = !chance(3);
        }
        const bool taken = sim::apply_command(t(), rules_, command).ok();
        orders_ += taken ? 1 : 0;
        for (int p = 0; p < t().num_players; ++p) {
            after += money(p);
        }
        need(after <= before, name, [&] { return std::format("{} BC out of nothing", after - before); });
        look(name);
        return taken;
    }

    // Everything that lies between two empires.
    void look(const std::string& after) {
        const sim::RecordTable& pl = t().players;
        const int n = t().num_players;
        for (int a = 0; a < n; ++a) {
            for (int b = 0; b < n; ++b) {
                if (a == b) {
                    continue;
                }
                const auto pair = [&](const char* what, int one, int two) {
                    return [=] { return std::format("empires {} and {}: {} {} and {}", a, b, what, one, two); };
                };
                const int treaty = pl.u8_of(a, dip::kTreaty, b);
                for (const auto& [at, what] : {std::pair{dip::kTreaty, "treaty"}, std::pair{dip::kTrade, "trade"},
                                               std::pair{dip::kResearch, "research"}}) {
                    const int one = pl.u8_of(a, at, b), two = pl.u8_of(b, at, a);
                    need(one == two, after, pair(what, one, two));
                }
                const int trade = pl.u8_of(a, dip::kTrade, b), research = pl.u8_of(a, dip::kResearch, b);
                need(treaty <= 6, after, pair("no such treaty", treaty, treaty));
                need(treaty < kFirstWar || (trade == 0 && research == 0), after,
                     pair("trade or research in a war", trade, research));
                if (!lives(a) || !lives(b)) {
                    // In the last war of a refused council everybody counts as at war with everybody.
                    need(treaty == 0 || treaty == 6, after, pair("a treaty with a fallen empire", treaty, treaty));
                    need(trade == 0 && research == 0 && pl.i16_of(a, dip::kTribute, b) == 0, after,
                         pair("trade, research or tribute with a fallen empire", trade, research));
                }
                const int tribute = pl.i16_of(a, dip::kTribute, b);
                need(tribute >= 0 && tribute <= 2, after, pair("tribute", tribute, 0));
                const int bond = pl.i8_of(a, dip::kBond, b), refusals = pl.i8_of(a, dip::kRefusals, b);
                need(bond >= 0, after, pair("protection", bond, 0));
                need(refusals >= 0, after, pair("refusals", refusals, 0));
                const int attitude = pl.i8_of(a, dip::kAtt, b);
                need(attitude >= -100 && attitude <= 100, after, pair("attitude", attitude, 0));
                const int target = pl.i8_of(a, dip::kAttTarget, b), reputation = pl.i8_of(a, dip::kRep, b);
                need(std::abs(target) <= 100 && std::abs(reputation) <= 100, after,
                     pair("lasting attitude and reputation", target, reputation));  // with the repair of #1568
                for (const int at : {dip::kV717, dip::kV88F}) {
                    need(pl.u8_of(a, at, b) <= 250, after, pair("a counter of turns", at, pl.u8_of(a, at, b)));
                }
                need(pl.i16_of(a, dip::kV817, b) >= 0 && pl.i16_of(a, dip::kV817, b) <= 250, after,
                     pair("turns since the last wish", pl.i16_of(a, dip::kV817, b), 0));
                // Nothing raises what the others think of whoever broke a treaty.
                auto& seen = opinions_[static_cast<std::size_t>(a * n + b)];
                const int opinion = pl.i8_of(a, dip::kV7EE, b);
                need(opinion <= seen, after, pair("the opinion rises from and to", seen, opinion));
                seen = opinion;
            }
        }
    }

    Plan plan_;
    const sim::TurnRules& rules_;
    sim::Rng dice_;
    save::SaveFile game_{};
    std::unique_ptr<sim::TurnState> state_{};
    std::vector<int> opinions_{};
    std::vector<Waiting> waiting_{};
    std::vector<std::string> faults_{};
    int turn_ = 0, answers_ = 0, orders_ = 0;
};

// Short games: every number of empires once, some of them late enough for the turns 150 and 350. Every `round` has
// other dice.
std::vector<Plan> short_games(int round = 0) {
    std::vector<Plan> out;
    for (int empires = 3; empires <= 13; ++empires) {
        const std::array<int, 3> starts{0, 145, 335};
        out.push_back({.empires = empires,
                       .people = 1 + empires % 4 % empires,
                       .turns = 30,
                       .seed = static_cast<std::uint32_t>(1709 + 31 * empires + 1000 * round),
                       .first_turn = starts[static_cast<std::size_t>(empires % 3)]});
    }
    return out;
}

// Whether a fault is of this kind.
bool tells(const std::string& fault, const char* what) {
    return fault.find(what) != std::string::npos;
}

// The first few faults as one text.
std::string shown(const std::vector<std::string>& faults) {
    std::string out = std::format("{} faults\n", faults.size());
    for (std::size_t k = 0; k < std::min<std::size_t>(faults.size(), 12); ++k) {
        out += faults[k] + '\n';
    }
    return out;
}

}  // namespace

TEST_CASE("relations: 3 to 13 empires, people and computers, random talks, saved and loaded (#1709)",
          "[save][diplomacy][turn][wide]") {
    int answers = 0, orders = 0;
    for (const Plan& plan : short_games()) {
        Play play(plan, rules_of(true));
        play.run();
        INFO(shown(play.faults()));
        CHECK(play.faults().empty());
        answers += play.answers();
        orders += play.orders();
    }
    CHECK(answers > 200);  // else nothing was tested
    CHECK(orders > 400);
}

TEST_CASE("relations: such games find what 1.31 lets happen (#1714, #1715, #1718)", "[save][diplomacy][turn][wide]") {
    std::size_t goods = 0, war = 0, counters = 0;
    constexpr int kMostRounds = 8;  // the dice decide how soon each of the three comes
    for (int round = 0; round < kMostRounds && (goods == 0 || war == 0 || counters == 0); ++round) {
        for (const Plan& plan : short_games(round)) {
            Play play(plan, rules_of(false));
            play.run();
            for (const std::string& f : play.faults()) {
                goods += tells(f, "out of nothing") || tells(f, "does not know") ? std::size_t{1} : std::size_t{0};
                war += tells(f, "in a war") || tells(f, "does not fit") ? std::size_t{1} : std::size_t{0};
                counters += tells(f, "protection") || tells(f, "opinion") ? std::size_t{1} : std::size_t{0};
                // Both sides of a pair agree in the original, too.
                CHECK_FALSE(tells(f, ": treaty"));
            }
        }
    }
    CHECK(goods > 0);
    CHECK(war > 0);
    CHECK(counters > 0);
}

TEST_CASE("relations: every number of empires over 420 turns", "[.relations-long]") {
    for (int empires = 3; empires <= 13; ++empires) {
        for (std::uint32_t seed = 1; seed <= 4; ++seed) {
            const int people = 1 + static_cast<int>((seed + static_cast<std::uint32_t>(empires)) % 4) % (empires - 1);
            const Plan plan{.empires = empires, .people = people, .turns = 420, .seed = seed * 7919U};
            Play play(plan, rules_of(true));
            play.run();
            INFO(shown(play.faults()));
            CHECK(play.faults().empty());
        }
    }
}
