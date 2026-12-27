// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Sentences whose translation names other things than the English one (#1613): with fix.ui.values_in_sentences every
// place gets what it names, without it the sentence is the original's wrong one. Made-up sentences of the same shape.
#include "../../src/app/src/translated_sentences.hpp"

#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/save/sidecar.hpp"

using namespace openmoo2;

namespace {

app::Session game(bool repaired, save::SidecarMode mode) {
    app::Session s;
    s.game_mode = mode;
    s.program_mode = mode;
    save::Sidecar rules;
    rules.mode = mode;
    if (repaired) {
        rules.options = {"fix.ui.values_in_sentences"};
    }
    s.sidecar = std::move(rules);
    return s;
}

// The texts 0x205, 0x206 and 0x247 in the shape of a language.
std::string spanish(std::size_t number) {
    return number == 0x205 ? "full, %d settlers die" : number == 0x206 ? "full, %d settlers die in %d turns" : "?";
}
std::string english(std::size_t number) {
    return number == 0x205   ? "full, they die"
           : number == 0x206 ? "full, they die in %d turns"
                             : "no %d, %s, bad for %s";
}
std::string italian(std::size_t number) {
    return number == 0x247 ? "no %d, bad for %s" : english(number);
}

}  // namespace

TEST_CASE("translated sentences: settlers for a full planet, repaired and as the original asks",
          "[app][rules][language]") {
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const app::Session fixed = game(true, mode);
        CHECK(app::full_planet_question(fixed, spanish, 3, 0) == "full, 3 settlers die");
        CHECK(app::full_planet_question(fixed, spanish, 3, 5) == "full, 3 settlers die in 5 turns");
        // The original gives the turns to the first place; what it reads from outside is 0 here.
        const app::Session original = game(false, mode);
        CHECK(app::full_planet_question(original, spanish, 3, 0) == "full, 0 settlers die");
        CHECK(app::full_planet_question(original, spanish, 3, 5) == "full, 5 settlers die in 0 turns");
        for (const app::Session* s : {&fixed, &original}) {  // the other languages know no difference
            CHECK(app::full_planet_question(*s, english, 3, 0) == "full, they die");
            CHECK(app::full_planet_question(*s, english, 3, 5) == "full, they die in 5 turns");
        }
    }
}

TEST_CASE("translated sentences: the answer without money names the star, not the empire", "[app][rules][language]") {
    const app::Session fixed = game(true, save::SidecarMode::classic);
    const app::Session original = game(false, save::SidecarMode::classic);
    CHECK(app::no_money_answer(fixed, italian, 500, "Empire", "Star") == "no 500, bad for Star");
    CHECK(app::no_money_answer(original, italian, 500, "Empire", "Star") == "no 500, bad for Empire");
    CHECK(app::no_money_answer(fixed, english, 500, "Empire", "Star") == "no 500, Empire, bad for Star");
    CHECK(app::no_money_answer(original, english, 500, "Empire", "Star") == "no 500, Empire, bad for Star");
}
