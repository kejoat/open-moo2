// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Council and end of the game (issue #129): rule tables and the C++ ports against the generated cases of the models.
#include "openmoo2/sim/council.hpp"

#include <filesystem>
#include <string>

#include "council_cases.inc"
#include "endgame_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/endgame.hpp"
#include "world_cases.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::world_cases;

namespace {

// The classic rule file from data/rules, loaded once.
const RuleFile& classic_file() {
    static const RuleFile file = [] {
        const auto f = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                              content::kClassicRuleSet);
        REQUIRE(f.has_value());
        return *f;
    }();
    return file;
}
// The classic rules from data/rules.
CouncilRules classic_council_rules() {
    const auto r = CouncilRules::from_rule_file(classic_file());
    REQUIRE(r.has_value());
    return *r;
}
// The classic rules from data/rules.
EndgameRules classic_endgame_rules() {
    const auto r = EndgameRules::from_rule_file(classic_file());
    REQUIRE(r.has_value());
    return *r;
}

// Runs the operations of a generated case on the council and on the end-of-game port.
struct CouncilAdapter {
    const CouncilRules& rules;

    CouncilState make(const Case& c) const {
        CouncilState s;
        const auto& p = c.params;
        s.num_players = static_cast<int>(p[0]);
        s.session = static_cast<int>(p[1]);
        s.winner = static_cast<int>(p[2]);
        s.next_turn = static_cast<int>(p[3]);
        s.cand = {static_cast<int>(p[4]), static_cast<int>(p[5])};
        s.side = static_cast<int>(p[6]);
        s.state = static_cast<int>(p[7]);
        s.chosen = static_cast<int>(p[8]);
        s.voter = static_cast<int>(p[9]);
        s.weight = static_cast<int>(p[10]);
        s.total = static_cast<int>(p[11]);
        s.tally = {static_cast<int>(p[12]), static_cast<int>(p[13])};
        s.cand_votes = {static_cast<int>(p[14]), static_cast<int>(p[15])};
        s.dip_mode = static_cast<int>(p[16]);
        s.current = static_cast<int>(p[17]);
        s.difficulty = static_cast<int>(p[18]);
        s.mode = static_cast<int>(p[19]);
        s.suppress_end = static_cast<int>(p[20]);
        s.star_count = static_cast<int>(p[21]);
        s.marked_stars = static_cast<int>(p[22]);
        s.orion_owner = static_cast<int>(p[23]);
        s.stardate = p[24];
        const int nv = static_cast<int>(p[25]);
        const int ns = static_cast<int>(p[26]);
        s.rng.set_seed(c.seed);
        load_chunks(s.players, c.tables[0]);
        RecordTable aux(24 + 80, 1);
        load_chunks(aux, c.tables[1]);
        for (int i = 0; i < nv; ++i) {
            s.voters.push_back(aux.u8(0, i));
            s.votes.push_back(aux.i16(0, 8 + 2 * i));
        }
        for (int k = 0; k < ns; ++k) {
            PerEmpire<std::uint8_t> row{};
            for (int e = 0; e < 8; ++e) {
                row[static_cast<std::size_t>(e)] = static_cast<std::uint8_t>(aux.u8(0, 24 + 8 * k + e));
            }
            s.star_marks.push_back(row);
        }
        return s;
    }
    static std::vector<const RecordTable*> tables(const CouncilState& s) { return {&s.players}; }
    static std::uint32_t rng(const CouncilState& s) { return s.rng.seed(); }
    static std::vector<std::vector<std::int32_t>> effects(const CouncilState& s) {
        std::vector<std::vector<std::int32_t>> out;
        for (const auto& e : s.effects) {
            std::vector<std::int32_t> v{static_cast<std::int32_t>(e.kind)};
            v.insert(v.end(), e.v.begin(), e.v.end());
            out.push_back(std::move(v));
        }
        return out;
    }
    static std::vector<std::int32_t> state_list(const CouncilState& s) {
        std::vector<std::int32_t> o{s.session,
                                    s.winner,
                                    s.next_turn,
                                    s.cand[0],
                                    s.cand[1],
                                    s.side,
                                    s.state,
                                    s.chosen,
                                    s.voter,
                                    s.weight,
                                    s.total,
                                    s.tally[0],
                                    s.tally[1],
                                    s.cand_votes[0],
                                    s.cand_votes[1],
                                    s.dip_mode,
                                    static_cast<std::int32_t>(s.voters.size())};
        o.insert(o.end(), s.voters.begin(), s.voters.end());
        o.insert(o.end(), s.votes.begin(), s.votes.end());
        for (const auto& row : s.star_marks) {
            o.insert(o.end(), row.begin(), row.begin() + kLayout8.slots);
        }
        return o;
    }
    Outcome run(CouncilState& s, const Op& op) const {
        Council c(s, rules);
        Outcome out;
        const int a = static_cast<int>(op.a);
        const int b = static_cast<int>(op.b);
        const int d = static_cast<int>(op.c);
        switch (op.code) {
            case 0:
                out.result = c.alive_count();
                break;
            case 1:
                out.result = c.humans_alive();
                break;
            case 2:
                out.result = c.votes_of(a);
                break;
            case 3:
                out.result = c.ceil_votes(a);
                break;
            case 4:
                out.result = c.trigger() ? 1 : 0;
                break;
            case 5: {
                std::array<std::array<int, 2>, 5> orbits{};
                for (int i = 0; i < 5; ++i) {
                    orbits[static_cast<std::size_t>(i)] = {((a >> (4 * i)) & 15) - 1, ((b >> (4 * i)) & 15) - 1};
                }
                out.result = Council::orion_owner_of(orbits);
                break;
            }
            case 6:
                out.result = c.leaning_score(a, b, d);
                break;
            case 7:
                out.result = c.leans(a, b, d) ? 1 : 0;
                break;
            case 8:
                c.cast_vote(a, b);
                break;
            case 9:
                c.setup();
                break;
            case 10:
                c.ai_votes();
                break;
            case 11:
                c.human_vote(a);
                break;
            case 12:
                c.count_votes();
                break;
            case 13:
                out.result = c.may_surrender(a, b) ? 1 : 0;
                break;
            case 14:
                c.surrender(a, b);
                break;
            case 15:
                c.answer_result(a);
                break;
            case 16:
                c.absorb_vassals();
                break;
            case 17:
                c.init_council();
                break;
            case 18:
                out.result = c.last_winner();
                break;
            case 19:
                out.result = c.end_check() ? 1 : 0;
                break;
            case 20:
                c.hold_council(a, b);
                break;
            default:
                FAIL("council operation " << static_cast<int>(op.code) << " is not ported");
        }
        out.list = state_list(s);
        return out;
    }
};

struct EndAdapter {
    const EndgameRules& rules;

    EndgameState make(const Case& c) const {
        EndgameState s;
        s.num_players = static_cast<int>(c.params[0]);
        s.num_colonies = static_cast<int>(c.params[1]);
        s.num_ships = static_cast<int>(c.params[2]);
        s.num_stars = static_cast<int>(c.params[3]);
        s.current = static_cast<int>(c.params[4]);
        s.galaxy_size = static_cast<int>(c.params[5]);
        s.stardate = c.params[6];
        const int gate_mod = static_cast<int>(c.params[7]);
        s.may_get = [gate_mod](int m, int t) { return gate_mod == 0 || (m + t) % gate_mod != 0; };
        load_chunks(s.players, c.tables[0]);
        load_chunks(s.colonies, c.tables[1]);
        load_chunks(s.planets, c.tables[2]);
        load_chunks(s.stars, c.tables[3]);
        load_chunks(s.leaders, c.tables[4]);
        load_chunks(s.ships, c.tables[5]);
        RecordTable aux(64, 1);
        load_chunks(aux, c.tables[6]);
        for (int i = 0; i < 64; ++i) {
            s.race_costs[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(aux.u8(0, i));
        }
        return s;
    }
    static std::vector<const RecordTable*> tables(const EndgameState& s) {
        return {&s.players, &s.colonies, &s.planets, &s.stars, &s.leaders, &s.ships};
    }
    static std::uint32_t rng(const EndgameState&) { return 0; }
    static std::vector<std::vector<std::int32_t>> effects(const EndgameState& s) {
        std::vector<std::vector<std::int32_t>> out;
        for (const auto& e : s.effects) {
            std::vector<std::int32_t> v{static_cast<std::int32_t>(e.kind)};
            v.insert(v.end(), e.v.begin(), e.v.end());
            out.push_back(std::move(v));
        }
        return out;
    }
    Outcome run(EndgameState& s, const Op& op) const {
        Endgame g(s, rules);
        Outcome out;
        const int a = static_cast<int>(op.a);
        const int b = static_cast<int>(op.b);
        const int c = static_cast<int>(op.c);
        const auto picks_of = [&s](int e) {
            std::array<std::uint8_t, 31> picks{};
            for (int i = 0; i < 31; ++i) {
                picks[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(s.players.u8(e, 0x89F + i));
            }
            return picks;
        };
        switch (op.code) {
            case 0: {
                const auto v = g.pick_states(picks_of(a));
                out.list.assign(v.begin(), v.end());
                break;
            }
            case 1: {
                const auto v = Endgame::pick_flags(picks_of(a));
                out.list.assign(v.begin(), v.end());
                break;
            }
            case 2:
                out.result = g.race_modifier(a);
                break;
            case 3:
                out.result = g.colony_population(a);
                break;
            case 4:
                out.result = g.conquest_points(a);
                break;
            case 5: {
                const auto v = g.tech_counts(a);
                out.list.assign(v.begin(), v.end());
                break;
            }
            case 6: {
                const auto f = g.final_score(a);
                out.list = {f.conquest, f.tech, f.antares, f.orion,   f.council, f.captured,
                            f.people,   f.time, f.total,   f.percent, f.score};
                break;
            }
            case 7: {
                const auto v = g.star_colony_counts(a, b != 0);
                out.list.assign(v.begin(), v.begin() + kLayout8.slots);
                break;
            }
            case 8:
                out.result = g.star_mark(a);
                break;
            case 9:
                g.ship_icons_update();
                break;
            case 10:
                out.result = g.marked_stars();
                break;
            case 11:
                out.result = g.spy_count(a, b);
                break;
            case 12:
                g.spy_set_count(a, b, c);
                break;
            case 13:
                g.spy_return_home(a, b);
                break;
            case 14:
                g.empire_eliminate(a);
                break;
            case 15:
                g.absorb_empire(a, b);
                break;
            case 16:
                g.star_handover(a, b, c);
                break;
            default:
                FAIL("end-of-game operation " << static_cast<int>(op.code) << " is not ported");
        }
        return out;
    }
};

template <class Adapter, class Rules>
int count_bad(const std::vector<Case>& cases, const Rules& rules, bool report) {
    Adapter ad{rules};
    int bad = 0;
    for (const auto& c : cases) {
        bad += replay_case(c, ad, report);
    }
    return bad;
}

}  // namespace

TEST_CASE("council rules: the classic set loads and the values are right", "[council]") {
    const CouncilRules r = classic_council_rules();
    CHECK(r.first_turn == 25);
    CHECK(r.vote_roll == 200);
    CHECK(r.ally_score == 200);
    const EndgameRules e = classic_endgame_rules();
    CHECK(e.antares_points == 250);
    CHECK(e.pick_codes[0][0] == -50);
}

TEST_CASE("council rules: a damaged value is an error that names the entry", "[council]") {
    auto parsed = RuleFile::parse("openmoo2-rules 1\nruleset t\nvalue council.start_stardate 35000\n", "t.rules");
    REQUIRE(parsed.has_value());
    const auto rules = CouncilRules::from_rule_file(*parsed);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("council.") != std::string::npos);
    auto bad = RuleFile::parse("openmoo2-rules 1\nruleset t\ntable endgame.pick_codes 2 2\n 1 2\n 3 4\n", "t.rules");
    REQUIRE(bad.has_value());
    const auto bad_rules = EndgameRules::from_rule_file(*bad);
    REQUIRE_FALSE(bad_rules.has_value());
    CHECK(bad_rules.error().find("endgame.") != std::string::npos);
}

TEST_CASE("council: a galaxy with more stars waits for no more settled ones than usual (#1430)", "[council]") {
    CouncilRules rules = classic_council_rules();
    // Does it meet with so many settled stars in turn 60, four empires alive?
    const auto meets = [&rules](int stars, int size, int settled) {
        CouncilState s;
        s.num_players = 4;
        s.stardate = 35060;
        s.star_count = stars;
        s.galaxy_size = size;
        s.marked_stars = settled;
        return Council(s, rules).trigger();
    };
    for (const auto& [stars, size, off, on] :
         {std::array{20, 0, 10, 10}, std::array{36, 1, 18, 18}, std::array{54, 2, 27, 27}, std::array{71, 3, 35, 35},
          std::array{61, 0, 30, 10}, std::array{108, 1, 54, 18}, std::array{165, 2, 82, 27},
          std::array{217, 3, 108, 35}, std::array{254, 3, 127, 35}, std::array{12, 3, 6, 6}, std::array{10, 0, 5, 5},
          std::array{18, 1, 9, 9}, std::array{27, 2, 13, 13}, std::array{35, 3, 17, 17}, std::array{71, 4, 35, 35}}) {
        INFO(stars << " stars, size " << size);
        for (const bool early : {false, true}) {
            rules.as_early_as_usual = early;
            const int needed = early ? on : off;
            CHECK(council_stars_needed(stars, size, early) == needed);
            CHECK_FALSE(meets(stars, size, needed - 1));
            CHECK(meets(stars, size, needed));
        }
    }
}

TEST_CASE("council: the port reproduces the model on the generated cases", "[council]") {
    const CouncilRules rules = classic_council_rules();
    CHECK(!council_cases::all().empty());
    CHECK(count_bad<CouncilAdapter>(council_cases::all(), rules, true) == 0);
}

TEST_CASE("end of the game: the port reproduces the model on the generated cases", "[council]") {
    const EndgameRules rules = classic_endgame_rules();
    CHECK(!endgame_cases::all().empty());
    CHECK(count_bad<EndAdapter>(endgame_cases::all(), rules, true) == 0);
}

TEST_CASE("council: a changed rule value is noticed by the cases (negative control)", "[council]") {
    const CouncilRules good = classic_council_rules();
    REQUIRE(count_bad<CouncilAdapter>(council_cases::all(), good, false) == 0);
    const auto changed = [&](auto edit) {
        CouncilRules r = good;
        edit(r);
        return count_bad<CouncilAdapter>(council_cases::all(), r, false);
    };
    CHECK(changed([](CouncilRules& r) { r.first_turn += 3; }) > 0);
    CHECK(changed([](CouncilRules& r) { r.vote_roll += 11; }) > 0);
    CHECK(changed([](CouncilRules& r) { r.like_plus += 1; }) > 0);
    CHECK(changed([](CouncilRules& r) { r.last_vote_bonus += 5; }) > 0);
    CHECK(changed([](CouncilRules& r) { r.vote_divisor += 1; }) > 0);
    CHECK(changed([](CouncilRules& r) { r.need_add += 1; }) > 0);
    CHECK(changed([](CouncilRules& r) { r.trade_bonus += 1; }) > 0);
}

TEST_CASE("end of the game: a changed rule value is noticed by the cases (negative control)", "[council]") {
    const EndgameRules good = classic_endgame_rules();
    REQUIRE(count_bad<EndAdapter>(endgame_cases::all(), good, false) == 0);
    const auto changed = [&](auto edit) {
        EndgameRules r = good;
        edit(r);
        return count_bad<EndAdapter>(endgame_cases::all(), r, false);
    };
    CHECK(changed([](EndgameRules& r) { r.area_points += 1; }) > 0);
    CHECK(changed([](EndgameRules& r) { r.flag_points += 1; }) > 0);
    CHECK(changed([](EndgameRules& r) { r.conquest_points += 1; }) > 0);
    CHECK(changed([](EndgameRules& r) { r.antares_points += 1; }) > 0);
    CHECK(changed([](EndgameRules& r) { r.time_base += 1; }) > 0);
    CHECK(changed([](EndgameRules& r) { r.pick_budget += 1; }) > 0);
    CHECK(changed([](EndgameRules& r) { r.max_spies -= 10; }) > 0);
    CHECK(changed([](EndgameRules& r) { r.pick_codes[1][1] += 1; }) > 0);
}
