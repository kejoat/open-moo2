// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The list of functions for scripts and the check of every call. Needs no Lua: these are the values a script can send.
#include "openmoo2/scripting/campaign_api.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdint>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "fake_campaign.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/scripting/lua_engine.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace openmoo2;
using namespace openmoo2::scripting;
using openmoo2::scripting::test::FakeCampaign;

namespace {

Value number(std::int64_t value) {
    return Value{value};
}
Value text(std::string value) {
    return Value{std::move(value)};
}

// Whose script may call the function; those for several are tried as a campaign's.
Owner owner_of(const FunctionInfo& row) {
    return row.is_for(Owner::campaign) ? Owner::campaign : row.is_for(Owner::mod) ? Owner::mod : Owner::window;
}
std::string called(const FunctionInfo& row) {
    return std::string{table_of(row)} + "." + std::string(row.name);
}

// A valid value for a parameter, so that one argument at a time can be broken.
Value valid(const Param& param, Owner owner) {
    switch (param.kind) {
        case Kind::empire:
            return owner == Owner::mod ? Value{std::int64_t{1}} : text("name");
        case Kind::boolean:
            return Value{true};
        case Kind::integer:
            return Value{param.max};
        case Kind::choice:
            return text(std::string(param.choices.front()));
        case Kind::answers:
            return Value{Answers{.keys = {"name", "other"}, .closed = "other"}};
        default:
            return text("name");
    }
}

std::vector<Value> valid_args(const FunctionInfo& row, Owner owner) {
    std::vector<Value> args;
    for (const Param& param : row.params) {
        args.push_back(valid(param, owner));
    }
    return args;
}
std::vector<Value> valid_args(const FunctionInfo& row) {
    return valid_args(row, owner_of(row));
}
// A session of whoever may call the function.
ApiSession session_for(const FunctionInfo& row, const GameAccess& game) {
    return ApiSession(game, kMaxMessages, kMaxCommands, owner_of(row));
}

}  // namespace

TEST_CASE("script functions: the list is complete and its names are unique", "[scripting]") {
    std::set<std::string> names;  // each kind of script has its own list
    for (const FunctionInfo& row : functions()) {
        for (std::size_t o = 0; o < kOwnerCount; ++o) {
            if (row.is_for(static_cast<Owner>(o))) {
                CHECK(names.insert(std::format("{} {}", o, called(row))).second);
            }
        }
        CHECK_FALSE(row.help.empty());
        for (const Param& param : row.params) {
            CHECK((param.kind != Kind::integer || param.min < param.max));
            CHECK((param.kind != Kind::choice || !param.choices.empty()));
        }
    }
    CHECK(functions().size() == kFunctionCount);
}

TEST_CASE("script functions: every argument of every function is checked", "[scripting][security]") {
    // Parts are for a window, which has a place for them (page_test.cpp).
    std::vector<Value> never{Value{},
                             text(""),
                             text("Upper"),
                             text("../x"),
                             text("a b"),
                             text("a\nb"),
                             text(std::string("a\0b", 3)),
                             text("1a"),
                             text("_a"),
                             text("\xC3\xA4"),
                             text(std::string(121, 'a')),
                             text("a..b"),
                             text(".a"),
                             text("a."),
                             number(std::numeric_limits<std::int64_t>::min()),
                             number(std::numeric_limits<std::int64_t>::max())};
    // Tables of answers that are none (#2845); everywhere else a table is wrong whatever stands in it.
    never.insert(never.end(),
                 {Value{Answers{}}, Value{Answers{.keys = {"a"}}}, Value{Answers{.keys = {}, .closed = "a"}},
                  Value{Answers{.keys = {"a", "b"}, .closed = "c"}}, Value{Answers{.keys = {"a", "a"}, .closed = "a"}},
                  Value{Answers{.keys = {"a", "B"}, .closed = "a"}},
                  Value{Answers{.keys = {"a", "b", "c", "d", "e"}, .closed = "a"}}});
    for (const FunctionInfo& row : functions()) {
        INFO(row.name);
        FakeCampaign campaign;
        for (std::size_t i = 0; i < row.params.size(); ++i) {
            for (const Value& wrong : never) {
                if (row.params[i].or_nil && std::holds_alternative<std::monostate>(wrong)) {
                    continue;
                }
                std::vector<Value> args = valid_args(row);
                // The two texts that start wrongly for an id only are fine as the key of a text.
                const bool key = row.params[i].kind == Kind::text_key;
                if (key && (wrong == text("1a") || wrong == text("_a"))) {
                    continue;
                }
                args[i] = wrong;
                ApiSession session = session_for(row, campaign);
                const auto answer = session.call(row.function, args);
                REQUIRE_FALSE(answer);
                CHECK_THAT(answer.error(), ContainsSubstring(std::string(row.name)));
                CHECK(answer.error().find('\n') == std::string::npos);
                CHECK(answer.error().size() < 400);
                CHECK(session.commands().empty());
            }
        }
        // Too few and too many arguments.
        std::vector<Value> args = valid_args(row);
        args.push_back(Value{true});
        ApiSession session = session_for(row, campaign);
        CHECK_FALSE(session.call(row.function, args));
        if (!row.params.empty()) {
            args.resize(row.params.size() - 1);
            CHECK_FALSE(session.call(row.function, args));
        }
        CHECK(campaign.questions == 0);  // the campaign never saw one of these
        // And the valid call reaches it.
        // A window needs its moment for an order: window_orders_test.cpp.
        if (row.command && !row.part && !row.is_for(Owner::window)) {
            CHECK(session.call(row.function, valid_args(row)));
            CHECK(session.commands().size() == 1);
        }
    }
}

// #2801: a mod names empires by number and a campaign by id, and neither gets a function of the other.
TEST_CASE("script functions: campaigns and mods have each their own", "[scripting][security]") {
    FakeCampaign game;
    std::size_t campaigns = 0, mods = 0;
    for (const FunctionInfo& row : functions()) {
        INFO(row.name);
        campaigns += row.is_for(Owner::campaign) ? 1U : 0U;
        mods += row.is_for(Owner::mod) ? 1U : 0U;
        for (const Owner owner : {Owner::campaign, Owner::mod}) {
            const Owner other = owner == Owner::mod ? Owner::campaign : Owner::mod;
            const bool names_empire =
                std::ranges::any_of(row.params, [](const Param& p) { return p.kind == Kind::empire; });
            ApiSession session(game, kMaxMessages, kMaxCommands, owner);
            if (row.command && !row.is_for(Owner::window)) {
                CHECK(session.call(row.function, valid_args(row, owner)).has_value() == row.is_for(owner));
            } else if (!row.is_for(owner)) {
                CHECK(session.call(row.function, valid_args(row, owner)).error().find("not for such a script") !=
                      std::string::npos);
            }
            if (names_empire && row.is_for(owner)) {
                CHECK_FALSE(session.call(row.function, valid_args(row, other)).has_value());
            }
        }
    }
    CHECK(campaigns == 37);  // what a campaign's script has does not change by what mods get
    CHECK(mods == 51);
}

// #2804: everything each kind of script can call and listen to, by name. A kind that is not named for a function does
// not have it: a third kind once got all that is "not for mods", and that was everything of the campaigns.
TEST_CASE("script functions: what each kind of script has, name by name", "[scripting][security]") {
    using Names = std::vector<std::string>;
    const Names all{"game.turn"};
    const Names both{"game.turn",       "game.flag",           "game.counter",        "game.eliminated",
                     "game.treasury",   "game.income",         "game.colonies",       "game.population",
                     "game.systems",    "game.fleet_strength", "game.buildings",      "game.has_technology",
                     "game.in_contact", "game.at_war",         "game.treaty",         "act.set_flag",
                     "act.add",         "act.give_money",      "act.give_technology", "act.change_relation"};
    const Names only_campaigns{"game.map",          "game.difficulty", "game.goal_state", "game.owns_star",
                               "game.explored",     "game.ships_at",   "game.has_leader", "act.message",
                               "act.show_goal",     "act.end_goal",    "act.end_map",     "act.give_leader",
                               "act.give_building", "act.reveal_star", "act.set_treaty",  "act.lock_treaty",
                               "act.declare_war"};
    const Names only_mods{"game.empires", "game.person", "act.tell", "act.show", "game.random", "act.give_research",
                          "act.add_people", "act.set_special", "act.ask",
                          // Single things (#2951); several names are those of a window, each its own question.
                          "game.stars", "game.star", "game.explored", "game.ships_at", "game.planet", "game.special",
                          "game.colony", "game.people", "game.people_of", "game.has_building", "game.item",
                          "game.fleets", "game.fleet", "game.ships", "game.ship", "game.design", "game.leaders",
                          "game.leader", "game.has_leader", "game.dealings", "game.travellers", "game.traveller"};
    const Names only_windows{
        "game.shown",       "game.own",         "game.own_at",       "game.colony",  "game.met_empires",
        "game.relation",    "game.dealings",    "page.heading",      "page.text",    "page.table",
        "page.column",      "page.row",         "page.bar",          "page.number",  "page.word",
        "page.empire_name", "page.colony_name", "game.tax",          "game.choices", "game.choice",
        "game.item",        "game.can_build",   "game.has_building", "game.price",   "game.people",
        "game.fleets",      "game.fleet",       "game.stars",        "game.star",    "game.leaders",
        "game.leader",      "act.tax",          "act.research",      "act.build",    "act.unbuild",
        "act.buy",          "act.people",       "act.send",          "act.post",     "act.declare_war",
        "act.scrap",        "act.sell",         "act.dismiss",       "page.button",  "page.choice_name",
        "page.item_name",   "page.star_name",   "page.leader_name"};
    const auto sorted = [](Names a, const Names& b) {
        a.insert(a.end(), b.begin(), b.end());
        std::ranges::sort(a);
        return a;
    };
    const std::vector<std::pair<Names, Names>> expected{
        {sorted(both, only_campaigns), {"turn_start", "turn_end", "battle_start", "battle_round", "goal_reached"}},
        {sorted(both, only_mods),
         {"turn_start", "turn_end", "answered", "colony_founded", "colony_lost", "technology_known", "battle_fought"}},
        {sorted(all, only_windows), {"page", "panel", "press", "my_turn"}}};
    REQUIRE(expected.size() == kOwnerCount);
    FakeCampaign game;
    for (std::size_t o = 0; o < kOwnerCount; ++o) {
        const auto owner = static_cast<Owner>(o);
        INFO("kind of script " << o);
        Names has, listens;
        for (const FunctionInfo& row : functions()) {
            const std::string name = called(row);
            if (row.is_for(owner)) {
                has.push_back(name);
                continue;
            }
            // And the check of every call holds it, whatever the room has shown to the script.
            ApiSession session(game, kMaxMessages, kMaxCommands, owner);
            const auto answer = session.call(row.function, valid_args(row, owner));
            INFO(name);
            REQUIRE_FALSE(answer);
            CHECK_THAT(answer.error(), ContainsSubstring("not for such a script"));
        }
        for (std::size_t e = 0; e < kEventCount; ++e) {
            if (has_event(owner, static_cast<Event>(e))) {
                listens.emplace_back(to_string(static_cast<Event>(e)));
            }
        }
        std::ranges::sort(has);
        CHECK(has == expected[o].first);
        CHECK(listens == expected[o].second);
    }
    CHECK(game.questions == 0);
}

// A saved game keeps the version of the list it began with: nothing of a later one is there, and the check of every
// call holds it, too. Whoever adds a function for mods has to say since when.
TEST_CASE("script functions: an older version of the list is the list of then", "[scripting][security]") {
    FakeCampaign game;
    std::vector<std::string> later;
    for (const FunctionInfo& row : functions()) {
        CHECK(row.since >= 1);
        for (std::size_t o = 0; o < kOwnerCount; ++o) {
            const auto owner = static_cast<Owner>(o);
            CHECK(row.is_for(owner) == row.is_for(owner, newest_version(owner)));
        }
        if (!row.is_for(Owner::mod) || row.is_for(Owner::mod, 1)) {
            continue;
        }
        later.push_back(called(row));
        const auto engine = make_lua_engine();
        for (int version = 1; version < row.since; ++version) {
            ApiSession old(game, kMaxMessages, kMaxCommands, Owner::mod, version);
            const auto answer = old.call(row.function, valid_args(row, Owner::mod));
            REQUIRE_FALSE(answer);
            CHECK_THAT(answer.error(), ContainsSubstring("not for such a script"));
            const std::string text = "assert(" + called(row) + " == nil and API_VERSION == " + std::to_string(version);
            CHECK(engine->load(text + ")", {.owner = Owner::mod, .version = version}).fault == Fault::none);
        }
        CHECK(engine->load("assert(" + called(row) + " ~= nil and API_VERSION == 4)", {.owner = Owner::mod}).fault ==
              Fault::none);
    }
    std::vector<std::string> expected{"game.random",    "act.show",        "act.give_research",
                                      "act.add_people", "act.set_special", "act.ask"};
    for (const FunctionInfo& row : functions()) {  // the fourth list is those of the third and the single things
        if (is_sight(row.function)) {
            CHECK(row.since == 4);
            expected.push_back(called(row));
        }
    }
    CHECK(expected.size() == 6 + 22);
    CHECK(later == expected);
    // The moments, too: on() says the same to an older script as it always did.
    for (std::size_t e = 0; e < kEventCount; ++e) {
        const auto event = static_cast<Event>(e);
        const bool first = event == Event::turn_start || event == Event::turn_end;
        const std::string text = "on('" + std::string(to_string(event)) + "', function() end)";
        for (const int version : {1, 2}) {
            CHECK(has_event(Owner::mod, event, version) == first);
            const EngineResult result = make_lua_engine()->load(text, {.owner = Owner::mod, .version = version});
            CHECK((result.fault == Fault::none) == first);
            CHECK((first || result.message.find("there is no event with this name") != std::string::npos));
        }
        CHECK(has_event(Owner::mod, event, 4) == has_event(Owner::mod, event, 3));
        CHECK(has_event(Owner::mod, event, 3) == (first || is_happening(event) || event == Event::answered));
    }
}

// The room itself: what a script sees in `game`, `act` and `page`, and what on() takes.
TEST_CASE("script functions: the room shows a script only what is there for its kind", "[scripting][security]") {
    const auto engine = make_lua_engine();
    for (std::size_t o = 0; o < kOwnerCount; ++o) {
        const auto owner = static_cast<Owner>(o);
        const Limits limits{.owner = owner};
        for (const FunctionInfo& row : functions()) {
            // A kind of script without any function of a table does not even have the table.
            const std::string table{table_of(row)};
            // Two kinds can have a function of the same name, each its own (declaring a war).
            const bool has = std::ranges::any_of(functions(), [&](const FunctionInfo& other) {
                return other.is_for(owner) && called(other) == called(row);
            });
            const std::string text =
                "assert((" + table + " ~= nil and " + called(row) + " ~= nil) == " + (has ? "true" : "false") + ")";
            INFO(o << ": " << text);
            CHECK(engine->load(text, limits).fault == Fault::none);
        }
        for (std::size_t e = 0; e < kEventCount; ++e) {
            const auto event = static_cast<Event>(e);
            const std::string text = "on(\"" + std::string(to_string(event)) + "\", function() end)";
            INFO(o << ": " << text);
            const EngineResult result = engine->load(text, limits);
            CHECK((result.fault == Fault::none) == has_event(owner, event));
            CHECK(result.events == (has_event(owner, event) ? 1U << e : 0U));
        }
    }
}

TEST_CASE("script functions: numbers just outside their range are refused", "[scripting][security]") {
    FakeCampaign campaign;
    for (const FunctionInfo& row : functions()) {
        for (std::size_t i = 0; i < row.params.size(); ++i) {
            if (row.params[i].kind != Kind::integer) {
                continue;
            }
            INFO(row.name << " " << row.params[i].name);
            for (const std::int64_t outside : {row.params[i].min - 1, row.params[i].max + 1}) {
                std::vector<Value> args = valid_args(row);
                args[i] = number(outside);
                ApiSession session = session_for(row, campaign);
                CHECK_FALSE(session.call(row.function, args));
            }
        }
    }
}

TEST_CASE("script functions: one event has limits for commands and messages", "[scripting][security]") {
    FakeCampaign campaign;
    ApiSession session(campaign);
    const std::vector<Value> message{text("story.start")};
    for (std::size_t i = 0; i < kMaxMessages; ++i) {
        REQUIRE(session.call(Function::message, message));
    }
    CHECK_FALSE(session.call(Function::message, message));
    const std::vector<Value> flag{text("seen"), Value{true}};
    for (std::size_t i = kMaxMessages; i < kMaxCommands; ++i) {
        REQUIRE(session.call(Function::set_flag, flag));
    }
    const auto answer = session.call(Function::set_flag, flag);
    REQUIRE_FALSE(answer);
    CHECK_THAT(answer.error(), ContainsSubstring("more than 64 commands"));
    CHECK(session.commands().size() == kMaxCommands);
    CHECK(campaign.applied.empty());  // only collected
}

TEST_CASE("script functions: a refused command says why and is not collected", "[scripting]") {
    FakeCampaign campaign;
    campaign.refuse = "the empire is out of the game";
    ApiSession session(campaign);
    const auto answer = session.call(Function::give_money, std::vector<Value>{text("rival"), number(50)});
    REQUIRE(answer);
    CHECK(*answer == Value{false});
    CHECK(session.refused() == "the game refuses it now");
    CHECK(session.commands().empty());
}

TEST_CASE("script functions: a script gets the same words whatever the game says", "[scripting][determinism]") {
    std::vector<std::string> heard;
    for (const char* words : {"the empire is out of the game", "Das Reich ist nicht mehr im Spiel", "C:/Users/x"}) {
        class Speaking final : public GameAccess {
        public:
            std::string said;
            bool wrong = false;
            Expected<Value, std::string> ask(Function, std::span<const Value>) const override {
                return wrong ? Expected<Value, std::string>{Value{said}} : Unexpected{said};
            }
            std::string refusal(const Command&) const override { return said; }
            std::string apply(const Command&) override { return said; }
        } campaign;
        campaign.said = words;
        ApiSession session(campaign);
        const std::vector<Value> rival{text("rival"), number(5)};
        heard.push_back(session.call(Function::buildings, rival).error());
        campaign.wrong = true;
        heard.push_back(session.call(Function::buildings, rival).error());
        CHECK(*session.call(Function::give_money, rival) == Value{false});
        heard.push_back(session.refused());
    }
    REQUIRE(heard.size() == 9);
    CHECK(heard[0] == "game.buildings: the game has no answer to ('rival', 5)");
    CHECK(heard[1] == "game.buildings: the game gave no valid answer");
    for (std::size_t i = 3; i < heard.size(); ++i) {
        CHECK(heard[i] == heard[i - 3]);
    }
}

// Every order after end_map gives false, also when a limit of the event is reached already: an error would stop the
// script, and the map would not end.
TEST_CASE("script functions: an order after the end of the map is no error", "[scripting]") {
    const std::vector<Value> won{text("won")};
    const std::vector<Value> key{text("story.end")};
    const std::vector<Value> counter{text("n"), number(1)};
    FakeCampaign campaign;
    {
        ApiSession session(campaign);
        for (std::size_t i = 0; i < kMaxMessages; ++i) {
            REQUIRE(*session.call(Function::message, key) == Value{true});
        }
        REQUIRE(*session.call(Function::end_map, won) == Value{true});
        const auto after = session.call(Function::message, key);
        REQUIRE(after);
        CHECK(*after == Value{false});
        CHECK(session.refused() == "the map ends with this event");
        CHECK(session.commands().size() == kMaxMessages + 1);
    }
    ApiSession session(campaign);
    for (std::size_t i = 0; i + 1 < kMaxCommands; ++i) {
        REQUIRE(*session.call(Function::add, counter) == Value{true});
    }
    REQUIRE(*session.call(Function::end_map, won) == Value{true});
    for (const auto& [function, args] : {std::pair{Function::add, counter}, std::pair{Function::end_map, won}}) {
        const auto after = session.call(function, args);
        REQUIRE(after);
        CHECK(*after == Value{false});
    }
    CHECK(session.commands().size() == kMaxCommands);
}

// What a campaign may write into its file, a script may name.
TEST_CASE("script functions: names are as long as those of a campaign", "[scripting]") {
    CHECK(kMaxTextKeyLength == campaign::kMaxKeyLength);
    CHECK(kMaxIdLength == campaign::kMaxIdLength);
    FakeCampaign campaign;
    ApiSession session(campaign);
    const auto longest =
        session.call(Function::message, std::vector<Value>{text(std::string(campaign::kMaxKeyLength, 'a'))});
    REQUIRE(longest);
    CHECK(*longest == Value{true});
}

TEST_CASE("script functions: a wrong answer of the game is not handed on", "[scripting]") {
    FakeCampaign campaign;
    ApiSession session(campaign);
    CHECK(*session.call(Function::treasury, std::vector<Value>{text("player")}) == number(120));
    CHECK_THAT(session.call(Function::treasury, std::vector<Value>{text("nobody")}).error(),
               ContainsSubstring("no answer to ('nobody')"));
    campaign.wrong_answers = true;
    CHECK_THAT(session.call(Function::treasury, std::vector<Value>{text("player")}).error(),
               ContainsSubstring("no valid answer"));
}

TEST_CASE("script functions: the list in the documentation is current", "[scripting][docs]") {
    std::ifstream in(OPENMOO2_SOURCE_DIR "/docs/design/scripting.md", std::ios::binary);
    REQUIRE(in.good());
    std::string page((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::erase(page, '\r');
    INFO(functions_markdown());
    CHECK(page.find(functions_markdown()) != std::string::npos);
    INFO(functions_markdown(Owner::mod));
    CHECK(page.find(functions_markdown(Owner::mod)) != std::string::npos);
    INFO(functions_markdown(Owner::window));
    CHECK(page.find(functions_markdown(Owner::window)) != std::string::npos);
    // What authors have to know about fractions; the room does it in the test "powers and fractions as the design
    // says".
    CHECK(page.find("NaN or infinity for `%a`, `%e`, `%f` and `%g`") != std::string::npos);
    CHECK(page.find("whole powers are repeated multiplications") != std::string::npos);
}

TEST_CASE("script functions: the pages for authors name every question, order and moment", "[scripting]") {
    for (const char* name : {"/docs/modding/scripts.md", "/docs/modding/scripts.de.md"}) {
        INFO(name);
        std::ifstream in(std::string(OPENMOO2_SOURCE_DIR) + name, std::ios::binary);
        const std::string page{std::istreambuf_iterator<char>(in), {}};
        REQUIRE_FALSE(page.empty());
        // The yes is for a text and not for a campaign (app/campaign_script_test.cpp), and where others' campaigns go.
        CHECK((page.find("The yes is for exactly this") != page.npos ||
               page.find("Das Ja gilt für genau diesen") != page.npos));
        CHECK(page.find("`campaigns`,**") != std::string::npos);
        for (const FunctionInfo& row : functions()) {
            if (!row.is_for(Owner::campaign)) {
                continue;
            }
            std::string call = called(row) + "(";
            for (const Param& param : row.params) {
                call += (call.ends_with('(') ? "" : ", ") + std::string(param.name);
            }
            INFO(call);
            CHECK(page.find("| `" + call + ")` |") != std::string::npos);
        }
        for (std::size_t e = 0; e < kEventCount; ++e) {
            if (!has_event(Owner::campaign, static_cast<Event>(e))) {
                continue;
            }
            CHECK(page.find("| `" + std::string(to_string(static_cast<Event>(e))) + "` |") != std::string::npos);
        }
    }
}
