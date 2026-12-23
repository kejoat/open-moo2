// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The build screen's colony search for the '<' and '>' keys (docs/re/build-screen.md "Other colony").
#include <catch2/catch_test_macros.hpp>

#include "openmoo2/save/build_screen.hpp"

using namespace openmoo2;

namespace {

// A save whose colony slots have the given owners; some slots are outposts.
save::SaveFile colonies_of(std::initializer_list<std::uint8_t> owners,
                           std::initializer_list<std::size_t> outposts = {}) {
    save::SaveFile s;
    s.colonies.resize(save::kColonySlots);
    s.header.colony_slot_high_water = static_cast<std::uint16_t>(owners.size());
    std::size_t i = 0;
    for (const std::uint8_t owner : owners) {
        s.colonies[i].raw[0] = owner;
        ++i;
    }
    for (const std::size_t i_out : outposts) {
        s.colonies[i_out].raw[6] = 1;  // colony byte +6 set: skipped by the search
    }
    // The slots past the colonies are free: another owner byte.
    for (std::size_t k = owners.size(); k < s.colonies.size(); ++k) {
        s.colonies[k].raw[0] = 0xFF;
    }
    return s;
}

}  // namespace

TEST_CASE("colony step: the next colony of the same owner, wrapping, skipping others and flagged ones",
          "[save][build]") {
    const save::SaveFile s = colonies_of({0, 1, 0, 0, 1, 0}, {3});
    CHECK(save::next_colony_of_owner(s, 0, true) == 2);
    CHECK(save::next_colony_of_owner(s, 2, true) == 5);  // 3 is flagged
    CHECK(save::next_colony_of_owner(s, 5, true) == 0);  // wraps
    CHECK(save::next_colony_of_owner(s, 2, false) == 0);
    CHECK(save::next_colony_of_owner(s, 0, false) == 5);  // back from 0 passes the free slot 6, then 5
    CHECK(save::next_colony_of_owner(s, 1, true) == 4);
    CHECK(save::next_colony_of_owner(s, 4, true) == 1);
}

TEST_CASE("colony step: a lone colony stays, an empty table stays", "[save][build]") {
    const save::SaveFile lone = colonies_of({2, 1, 1});
    CHECK(save::next_colony_of_owner(lone, 0, true) == 0);
    CHECK(save::next_colony_of_owner(lone, 0, false) == 0);
    const save::SaveFile none = colonies_of({});
    CHECK(save::next_colony_of_owner(none, 0, true) == 0);
}
