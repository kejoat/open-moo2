// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The question before a turn (#234, #433): what it says, and that it says nothing when nothing was forgotten. So far
// only its silence was tested (#1167). A made-up new game, no game data.
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kQueue = 0x115, kAutobuild = 0x129, kOutpost = 6;  // colony record
// Player record: the field researched now (0 = none), and + field its state (3 = done).
constexpr std::size_t kTargetField = 0x321, kFieldState = 0xC4;
constexpr std::int16_t kNothing = -1, kSpy = -7;

// What the home colony of the player builds, whether it builds by itself, and whether something is researched.
struct Orders {
    std::int16_t item = kNothing;
    bool autobuild = false;
    bool research = false;
    int colonies = 1;  // copies of the home colony, each with the same orders
};

app::Session session_with(const Orders& orders) {
    auto built = save::build_new_game_save(test::make_input(5, 1, 1, 0x13572468), "test");
    REQUIRE(built.has_value());
    save::SaveFile& game = *built;
    std::size_t home = game.colonies.size();
    for (std::size_t c = 0; c < game.colonies.size(); ++c) {
        if (game.colonies[c].used() && game.colonies[c].owner == 0) {
            home = c;
            break;
        }
    }
    REQUIRE(home < game.colonies.size());
    const auto give = [&orders](save::Colony& c) {
        const auto word = static_cast<std::uint16_t>(orders.item);
        c.raw[kQueue] = static_cast<std::uint8_t>(word & 0xFFU);
        c.raw[kQueue + 1] = static_cast<std::uint8_t>(word >> 8U);
        c.raw[kAutobuild] = orders.autobuild ? 1 : 0;
        REQUIRE(c.raw[kOutpost] == 0);
    };
    give(game.colonies[home]);
    for (int more = 1; more < orders.colonies; ++more) {  // colonies of computer players change hands
        for (save::Colony& c : game.colonies) {
            if (c.used() && c.owner != 0) {
                c.owner = 0;
                c.raw[0] = 0;
                give(c);
                break;
            }
        }
    }
    auto& player = game.players[0].raw;
    std::uint8_t open = 1;  // a field that is not done yet
    while (open < 82 && player[kFieldState + open] == 3) {
        ++open;
    }
    player[kTargetField] = orders.research ? open : std::uint8_t{0};
    app::Session s;
    s.rules = std::make_shared<const content::GameRules>(test::rules());
    s.save = std::make_shared<const save::SaveFile>(std::move(game));
    s.viewer = 0;
    s.comforts = ComfortFeatures{};
    return s;
}

std::string asked(const Orders& orders, Language language) {
    app::Session s = session_with(orders);
    s.language = language;
    return app::forgotten_orders(s);
}

bool has(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

}  // namespace

TEST_CASE("question before the turn: a colony without a project and no research are named", "[app][comforts]") {
    const std::string both = asked({}, Language::english);
    INFO(both);
    CHECK(has(both, " builds nothing."));
    CHECK(has(both, "No research is chosen."));
    CHECK(has(both, "microscope"));  // where to click (#1525)
    CHECK(both.ends_with("End the turn anyway?"));
    const std::string german = asked({}, Language::german);
    INFO(german);
    CHECK(has(german, " baut nichts."));
    CHECK(has(german, "Es wird nichts erforscht."));
    CHECK(has(german, "Mikroskop"));
    CHECK_FALSE(has(german, "\xC3"));  // no letter of UTF-8: the box draws the letters of the font
    CHECK(german.ends_with("Spielzug trotzdem beenden?"));

    const std::string two = asked({.research = true, .colonies = 2}, Language::english);
    INFO(two);
    CHECK(has(two, "2 colonies build nothing."));
    CHECK_FALSE(has(two, "research"));
    CHECK_FALSE(has(two, "microscope"));
    const std::string research = asked({.item = kSpy}, Language::english);
    INFO(research);
    CHECK(has(research, "No research is chosen."));
    CHECK_FALSE(has(research, "nothing"));
}

TEST_CASE("question before the turn: nobody is asked when nothing was forgotten", "[app][comforts]") {
    CHECK(asked({.item = kSpy, .research = true}, Language::english).empty());
    CHECK(asked({.autobuild = true, .research = true}, Language::english).empty());  // it builds by itself
    CHECK(app::forgotten_orders(app::Session{}).empty());
}
