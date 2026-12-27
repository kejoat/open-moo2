// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Work on a stack of a stated size (#159).
#include "openmoo2/core/run_on_stack.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <stdexcept>
#include <thread>

using namespace openmoo2;

namespace {

// Takes about 1 KB of the stack for every level.
std::size_t deep(std::size_t levels) {
    volatile char room[1024] = {};  // NOLINT(*-avoid-c-arrays): it is about the stack
    room[levels % sizeof(room)] = 1;
    return levels == 0 ? 0 : deep(levels - 1) + static_cast<std::size_t>(room[levels % sizeof(room)]);
}

}  // namespace

TEST_CASE("run on a stack: it runs once, elsewhere, with as much room as it was given", "[core]") {
    int runs = 0;
    std::thread::id where;
    std::size_t levels = 0;
    CHECK(run_on_stack(std::size_t{16} * 1024 * 1024, [&] {
              ++runs;
              where = std::this_thread::get_id();
              levels = deep(5000);  // more than the 1 MB a thread of Windows has when nobody says a size
          }).empty());
    CHECK(runs == 1);
    CHECK(where != std::this_thread::get_id());
    CHECK(levels == 5000);
}

TEST_CASE("run on a stack: what is thrown there arrives here, whatever it is", "[core]") {
    struct Left {
        int number = 0;
    };
    try {
        (void)run_on_stack(1 << 20, [] { throw Left{7}; });
        FAIL("nothing was thrown");
    } catch (const Left& left) {
        CHECK(left.number == 7);
    }
    CHECK_THROWS_AS(run_on_stack(1 << 20, [] { throw std::runtime_error("x"); }), std::runtime_error);
}
