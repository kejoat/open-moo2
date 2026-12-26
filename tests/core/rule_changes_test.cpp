// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The changed numbers of a game as lines (#158).
#include "openmoo2/core/rule_changes.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

using namespace openmoo2;

namespace {
RuleFile base() {
    const auto file =
        RuleFile::parse("openmoo2-rules 1\nruleset base\nvalue a.one 5\ntable b.two 2 3\n1 2 3\n4 5 6\n", "b");
    REQUIRE(file.has_value());
    return *file;
}
}  // namespace

TEST_CASE("rule changes: only what differs has a line, and the lines give the same tables back", "[core][rules]") {
    const RuleFile shipped = base();
    CHECK(rule_change_lines(shipped, shipped).empty());
    RuleFile changed = shipped;
    changed.tables.at("a.one").values[0] = -7;
    changed.tables.at("b.two").values[5] = 60;
    const auto lines = rule_change_lines(shipped, changed);
    CHECK(lines == std::vector<std::string>{"a.one 0 0 -7", "b.two 1 2 60"});
    CHECK(rule_changes_fault(lines).empty());
    const auto again = with_rule_changes(shipped, lines);
    REQUIRE(again.has_value());
    CHECK(rule_set_hash(*again) == rule_set_hash(changed));
    CHECK(rule_set_hash(*again) != rule_set_hash(shipped));
    CHECK(rule_set_hash(*with_rule_changes(shipped, {})) == rule_set_hash(shipped));
}

TEST_CASE("rule changes: a line has one written form", "[core][rules]") {
    CHECK(parse_rule_change("a.one 0 0 -7").value() == RuleChange{.table = "a.one", .value = -7});
    for (const char* bad : {"", "a.one", "a.one 0 0", "a.one 0 0 1 2", "a.one 0 0 1 ", " a.one 0 0 1", "a.one 00 0 1",
                            "a.one 0 0 +1", "a.one 0 0 01", "a.one 0 0 -0", "a.one 0 0 1.5", "a.one 0 0 2147483648",
                            "a.one -1 0 1", "A.one 0 0 1", "a.one  0 0 1", "a.one 0 0 1\n"}) {
        INFO(bad);
        CHECK_FALSE(parse_rule_change(bad));
    }
    const std::string line = "a." + std::string(500, 'b') + " 0 0 1";
    CHECK_FALSE(parse_rule_change(line));
}

TEST_CASE("rule changes: one line for a number, in order, and only places the tables have", "[core][rules]") {
    const auto fault = [](std::vector<std::string> lines) { return rule_changes_fault(lines); };
    CHECK(fault({"a.one 0 0 1", "b.two 0 1 1", "b.two 1 0 1"}).empty());
    CHECK_FALSE(fault({"a.one 0 0 1", "a.one 0 0 2"}).empty());
    CHECK_FALSE(fault({"b.two 1 0 1", "b.two 0 1 1"}).empty());
    CHECK_FALSE(fault({"nonsense"}).empty());
    CHECK_FALSE(fault(std::vector<std::string>(kMostRuleChanges + 1, "a.one 0 0 1")).empty());
    for (const char* bad : {"a.two 0 0 1", "a.one 0 1 1", "b.two 2 0 1", "b.two 0 3 1", "b.two 4294967295 0 1"}) {
        INFO(bad);
        const std::vector<std::string> lines{bad};
        const auto changed = with_rule_changes(base(), lines);
        REQUIRE_FALSE(changed.has_value());
        CHECK(changed.error().find(bad) != std::string::npos);
    }
}

TEST_CASE("rule changes: copies are the same object, equal lines are equal", "[core][rules]") {
    const RuleChangeLines none, empty{std::vector<std::string>{}};
    CHECK(none == empty);
    CHECK(none.empty());
    CHECK(none.lines().empty());
    const RuleChangeLines one{{"a.one 0 0 1"}}, other{{"a.one 0 0 1"}}, third{{"a.one 0 0 2"}};
    const RuleChangeLines copy = one;
    CHECK(copy.same_object(one));
    CHECK_FALSE(other.same_object(one));
    CHECK(other == one);
    CHECK_FALSE(third == one);
    CHECK_FALSE(one == none);
}
