// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test (issue #35): replays a recording of the running original's random draws against the C++ RNG.
// Runs only when OPENMOO2_RNG_RECORDING names a recording file; without it the test is skipped (CI never has one).
//
// The recording holds RNG values only (no game data) and is made on the owner's PC with the headless runner and
//   py -3 -I original/tools/rng_record.py install | dump <file>      (method: docs/re/rng.md)
// Lines: "R <n> <result> <state_after>" for every rnd(n) call and "S <seed>" for every srand call, all hex.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

#include "openmoo2/sim/rng.hpp"

namespace {
// The value of an environment variable, empty when it is not set.
std::string env_value(const char* name) {
#ifdef _WIN32
    char* buffer = nullptr;
    std::size_t length = 0;
    std::string value;
    if (_dupenv_s(&buffer, &length, name) == 0 && buffer != nullptr) {
        value = buffer;
        std::free(buffer);  // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    }
    return value;
#else
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once in a test
    return v == nullptr ? std::string{} : std::string{v};
#endif
}

// A hex number of the recording.
std::uint32_t hex32(const std::string& s) {
    return static_cast<std::uint32_t>(std::stoul(s, nullptr, 16));
}
}  // namespace

TEST_CASE("rng parity: recorded draws of the original are reproduced (needs OPENMOO2_RNG_RECORDING)",
          "[sim][rng][data]") {
    const std::string path = env_value("OPENMOO2_RNG_RECORDING");
    if (path.empty()) {
        SKIP("OPENMOO2_RNG_RECORDING is not set");
    }
    std::ifstream in(path);
    REQUIRE(in.good());

    openmoo2::sim::Rng rng;
    bool synced = false;  // the state before the first recorded call is unknown: start from its state after
    std::uint64_t matched = 0;
    std::uint64_t reseeds = 0;
    std::uint64_t draws = 0;
    std::string kind;
    while (in >> kind) {
        if (kind == "S") {
            std::string seed;
            in >> seed;
            rng.set_seed(hex32(seed));
            synced = true;
            ++reseeds;
            continue;
        }
        REQUIRE(kind == "R");
        std::string n_s;
        std::string result_s;
        std::string state_s;
        in >> n_s >> result_s >> state_s;
        const std::uint32_t n = hex32(n_s);
        const std::uint32_t result = hex32(result_s);
        const std::uint32_t state = hex32(state_s);
        ++draws;
        if (!synced) {
            rng.set_seed(state);
            synced = true;
            continue;
        }
        INFO("draw " << draws << " n=" << n << " recorded result " << result << " state " << state);
        REQUIRE(rng.rnd(n) == result);
        REQUIRE(rng.seed() == state);
        ++matched;
    }
    std::cout << "rng parity: " << matched << " of " << draws << " recorded draws matched (" << reseeds
              << " srand calls, " << rng.calls() << " drawing calls, " << rng.steps() << " steps)\n";
    CHECK(matched >= 10000U);
}
