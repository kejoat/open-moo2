// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// No text of an author is lost, whatever he does and whoever else works on the files (#2738): many steps at random on
// small campaigns, and after each of them every text is looked for at the place where the player reads it
// (text_walk.hpp). What a step may do with a text stands in docs/design/campaign-editor-steps.md section 3.17.
#include "text_walk.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstdlib>

#include "openmoo2/content/paths.hpp"

using namespace openmoo2;
using namespace openmoo2::test;

TEST_CASE("text walk: an author does anything at random, and no text is lost", "[editor][texts][walk]") {
    constexpr unsigned kSeeds = 24;
    std::map<std::string, int> done;
    for (unsigned seed = 1; seed <= kSeeds; ++seed) {
        INFO("seed " << seed);
        TextWalk walk(seed);
        const std::string lost = walk.go(60);
        INFO(lost);
        CHECK(lost.empty());
        for (const auto& [what, times] : walk.done()) {
            done[what] += times;
        }
    }
    // Every kind of step was there, so the walk does not pass over anything.
    CHECK(done.size() >= 20);
    for (const auto* what : {"ships come along", "a leader is reserved", "a leader of the story"}) {
        INFO(what);
        CHECK(done[what] > 0);
    }
}

// Many of them: OPENMOO2_WALK="FIRST COUNT STEPS", else 1 300 150. Each kind of loss is told once, with its first seed.
// A 1 behind them: each step is said while it is done.
TEST_CASE("text walk: many of them", "[.text-walk]") {
    unsigned first = 1, count = 300;
    int steps = 150;
    bool tell = false;
    if (const std::string said = content::environment_variable("OPENMOO2_WALK"); !said.empty()) {
        char* at = nullptr;
        first = static_cast<unsigned>(std::strtoul(said.c_str(), &at, 10));
        count = static_cast<unsigned>(std::strtoul(at, &at, 10));
        steps = static_cast<int>(std::strtol(at, &at, 10));
        tell = std::strtol(at, nullptr, 10) == 1;
    }
    std::map<std::string, std::pair<int, std::string>> kinds;
    int lost = 0;
    for (unsigned seed = first; seed < first + count; ++seed) {
        TextWalk walk(seed, tell);
        const std::string fault = walk.go(steps);
        if (fault.empty()) {
            continue;
        }
        ++lost;
        // The same kind: the same step, whatever the names and the words.
        std::string kind;
        for (const char c : fault.substr(0, std::min(fault.find('\n'), fault.find('"')))) {
            kind += c >= '0' && c <= '9' ? '#' : c;
        }
        auto& [times, example] = kinds[kind];
        if (++times == 1) {
            example = std::format("seed {}: {}", seed, fault);
        }
    }
    for (const auto& [kind, told] : kinds) {
        std::printf("%d times: %s\n", told.first, told.second.c_str());
    }
    std::printf("%d of %u walks of %d steps lost a text, %zu kinds\n", lost, count, steps, kinds.size());
    CHECK(lost == 0);
}
