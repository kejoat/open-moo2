// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Unit tests of the RNG (issue #35). Vectors come from the reference implementation original/tools/moo2rng.py
// (see rng_vectors.hpp for the regeneration command); the data-gated parity test is in rng_parity_test.cpp.
#include "openmoo2/sim/rng.hpp"

#include <catch2/catch_test_macros.hpp>

#include "rng_vectors.hpp"

using openmoo2::sim::Rng;

TEST_CASE("rng: step constants and wrapping", "[sim][rng]") {
    CHECK(openmoo2::sim::rng_step(0) == 0x3039U);
    CHECK(openmoo2::sim::rng_step(1) == 0x41C64E6DU + 0x3039U);
    // 0xFFFFFFFF * m + c wraps: -m + c mod 2^32
    CHECK(openmoo2::sim::rng_step(0xFFFFFFFFU) == 0x3039U - 0x41C64E6DU);
    static_assert(openmoo2::sim::rng_step(0) == 0x3039U);
}

TEST_CASE("rng: n = 0 gives 1 and keeps the state", "[sim][rng]") {
    Rng r{0x6B1ED3F1U};
    CHECK(r.rnd(0) == 1U);
    CHECK(r.seed() == 0x6B1ED3F1U);
    CHECK(r.steps() == 0U);
    CHECK(r.calls() == 0U);
}

TEST_CASE("rng: n = 1 always gives 1 but consumes a step", "[sim][rng]") {
    Rng r{5};
    CHECK(r.rnd(1) == 1U);
    CHECK(r.seed() == openmoo2::sim::rng_step(5));
    CHECK(r.steps() == 1U);
}

TEST_CASE("rng: results are in 1..n", "[sim][rng]") {
    Rng r{12345};
    for (const std::uint32_t n : {2U, 3U, 6U, 100U, 829U, 65536U, 0x80000001U, 0xFFFFFFFFU}) {
        for (int i = 0; i < 200; ++i) {
            const std::uint32_t v = r.rnd(n);
            CHECK(v >= 1U);
            CHECK(v <= n);
        }
    }
}

TEST_CASE("rng: matches the reference vectors", "[sim][rng]") {
    bool saw_rejection = false;
    for (const auto& v : openmoo2::sim::vectors::kVectors) {
        Rng r{v.seed};
        for (int i = 0; i < openmoo2::sim::vectors::kCount; ++i) {
            INFO("seed " << v.seed << " n " << v.n << " draw " << i);
            REQUIRE(r.rnd(v.n) == v.results[static_cast<std::size_t>(i)]);
        }
        CHECK(r.seed() == v.state_after);
        CHECK(r.steps() == static_cast<std::uint64_t>(v.steps));
        saw_rejection = saw_rejection || (v.n != 0U && v.steps > openmoo2::sim::vectors::kCount);
    }
    CHECK(saw_rejection);  // the vector set must cover the rejection path
}

TEST_CASE("rng: seed get/set restores the stream", "[sim][rng]") {
    Rng r{777};
    (void)r.rnd(10);
    const std::uint32_t saved = r.seed();
    const std::uint32_t a = r.rnd(1000);
    const std::uint32_t b = r.rnd(1000);
    r.set_seed(saved);
    CHECK(r.rnd(1000) == a);
    CHECK(r.rnd(1000) == b);
}

TEST_CASE("rng: counters and rnd0", "[sim][rng]") {
    Rng r{1};
    (void)r.rnd(6);
    (void)r.rnd0(6);
    CHECK(r.calls() == 2U);
    CHECK(r.steps() >= 2U);
    r.reset_counters();
    CHECK(r.calls() == 0U);
    CHECK(r.steps() == 0U);
    CHECK(Rng{9}.rnd0(1) == 0U);
}

TEST_CASE("rng: galaxy seed rebuilds the same stream", "[sim][rng]") {
    Rng r{0x6B1ED453U};
    const std::uint32_t galaxy = r.begin_galaxy();
    const std::uint32_t first = r.rnd(829);
    (void)r.rnd(3);
    r.restore_galaxy(galaxy);
    CHECK(r.rnd(829) == first);
}
