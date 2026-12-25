// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The list of functions for scripts and the check of every call. Needs no Lua: these are the values a script can send.
#include "openmoo2/scripting/campaign_api.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>
#include <string>
#include <vector>

#include "fake_campaign.hpp"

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

// A valid value for a parameter, so that one argument at a time can be broken.
Value valid(const Param& param) {
    switch (param.kind) {
        case Kind::boolean:
            return Value{true};
        case Kind::integer:
            return Value{param.max};
        case Kind::choice:
            return text(std::string(param.choices.front()));
        default:
            return text("name");
    }
}

std::vector<Value> valid_args(const FunctionInfo& row) {
    std::vector<Value> args;
    std::ranges::transform(row.params, std::back_inserter(args), valid);
    return args;
}

}  // namespace

TEST_CASE("script functions: the list is complete and its names are unique", "[scripting]") {
    std::set<std::string> names;
    bool commands = false;
    for (const FunctionInfo& row : functions()) {
        CHECK(names.insert(std::string(row.name)).second);
        CHECK_FALSE(row.help.empty());
        CHECK(row.command >= commands);  // questions first
        commands = row.command;
        for (const Param& param : row.params) {
            CHECK((param.kind != Kind::integer || param.min < param.max));
            CHECK((param.kind != Kind::choice || !param.choices.empty()));
        }
    }
    CHECK(names.size() == kFunctionCount);
}

TEST_CASE("script functions: every argument of every function is checked", "[scripting][security]") {
    const std::vector<Value> never{Value{},
                                   text(""),
                                   text("Upper"),
                                   text("../x"),
                                   text("a b"),
                                   text("a\nb"),
                                   text(std::string("a\0b", 3)),
                                   text("1a"),
                                   text("_a"),
                                   text("\xC3\xA4"),
                                   text(std::string(81, 'a')),
                                   text("a..b"),
                                   text(".a"),
                                   text("a."),
                                   number(std::numeric_limits<std::int64_t>::min()),
                                   number(std::numeric_limits<std::int64_t>::max())};
    for (const FunctionInfo& row : functions()) {
        INFO(row.name);
        FakeCampaign campaign;
        for (std::size_t i = 0; i < row.params.size(); ++i) {
            for (const Value& wrong : never) {
                std::vector<Value> args = valid_args(row);
                // The two texts that start wrongly for an id only are fine as the key of a text.
                const bool key = row.params[i].kind == Kind::text_key;
                if (key && (wrong == text("1a") || wrong == text("_a"))) {
                    continue;
                }
                args[i] = wrong;
                ApiSession session(campaign);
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
        ApiSession session(campaign);
        CHECK_FALSE(session.call(row.function, args));
        if (!row.params.empty()) {
            args.resize(row.params.size() - 1);
            CHECK_FALSE(session.call(row.function, args));
        }
        CHECK(campaign.questions == 0);  // the campaign never saw one of these
        // And the valid call reaches it.
        if (row.command) {
            CHECK(session.call(row.function, valid_args(row)));
            CHECK(session.commands().size() == 1);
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
                ApiSession session(campaign);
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
        class Speaking final : public CampaignAccess {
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
}
