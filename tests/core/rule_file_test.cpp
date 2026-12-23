// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The reader of the rule table files (core/rule_file.hpp): values, tables, overlays and error messages.
#include "openmoo2/core/rule_file.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

using openmoo2::RuleFile;

namespace {
const char* kBase =
    "openmoo2-rules 1\n"
    "ruleset base-x   # comment\n"
    "value a.one 7\n"
    "table a.grid 2 3\n"
    "  1 2 3\n"
    "  -4 5 6\n";
}

TEST_CASE("rule file: values and tables parse", "[rules]") {
    const auto f = RuleFile::parse(kBase, "x.rules");
    REQUIRE(f.has_value());
    CHECK(f->ruleset == "base-x");
    CHECK(f->find("a.one")->at(0, 0) == 7);
    const auto* g = f->find("a.grid");
    REQUIRE(g != nullptr);
    CHECK(g->rows == 2);
    CHECK(g->cols == 3);
    CHECK(g->at(1, 0) == -4);
    CHECK(f->find("nope") == nullptr);
}

TEST_CASE("rule file: errors name file, line and value", "[rules]") {
    auto err = [](const std::string& text) {
        const auto f = RuleFile::parse(text, "t.rules");
        REQUIRE_FALSE(f.has_value());
        return f.error();
    };
    CHECK(err("").find("empty file") != std::string::npos);
    CHECK(err("hello\n").find("t.rules:1") != std::string::npos);
    CHECK(err("openmoo2-rules 2\n").find("newer") != std::string::npos);
    CHECK(err("openmoo2-rules 1\nvalue a 1\nvalue a 2\n").find("t.rules:3: 'a' is defined twice") != std::string::npos);
    CHECK(err("openmoo2-rules 1\ntable t 2 2\n1 2\n3\n").find("t.rules:4: table 't' row 2 has 1 values, expected 2") !=
          std::string::npos);
    CHECK(err("openmoo2-rules 1\ntable t 2 2\n1 2\n").find("ends after 1 of 2 rows") != std::string::npos);
    CHECK(err("openmoo2-rules 1\nvalue a 12x\n").find("'12x' is not a 32-bit integer") != std::string::npos);
    CHECK(err("openmoo2-rules 1\nvalue a 99999999999\n").find("not a 32-bit integer") != std::string::npos);
    CHECK(err("openmoo2-rules 1\nvalue Upper 1\n").find("expected 'value <name> <number>'") != std::string::npos);
    CHECK(err("openmoo2-rules 1\nfoo bar\n").find("unknown keyword 'foo'") != std::string::npos);
    CHECK(err("openmoo2-rules 1\ntable t 0 2\n").find("rows and columns") != std::string::npos);
}

TEST_CASE("rule file: overlays replace existing entries of the same shape only", "[rules]") {
    auto base = RuleFile::parse(kBase, "base.rules");
    REQUIRE(base.has_value());
    const auto good = RuleFile::parse("openmoo2-rules 1\nruleset opt\nextends base-x\nvalue a.one 9\n", "o.rules");
    REQUIRE(good.has_value());
    REQUIRE(base->apply_overlay(*good).has_value());
    CHECK(base->find("a.one")->at(0, 0) == 9);

    const auto unknown = RuleFile::parse("openmoo2-rules 1\nvalue a.two 1\n", "o2.rules");
    const auto r1 = base->apply_overlay(*unknown);
    REQUIRE_FALSE(r1.has_value());
    CHECK(r1.error().find("does not define") != std::string::npos);

    const auto shape = RuleFile::parse("openmoo2-rules 1\ntable a.grid 1 1\n5\n", "o3.rules");
    const auto r2 = base->apply_overlay(*shape);
    REQUIRE_FALSE(r2.has_value());
    CHECK(r2.error().find("1 x 1, the base has 2 x 3") != std::string::npos);

    const auto other = RuleFile::parse("openmoo2-rules 1\nruleset z\nextends other-set\nvalue a.one 1\n", "o4.rules");
    CHECK_FALSE(base->apply_overlay(*other).has_value());
}

TEST_CASE("rule file: a base file cannot redefine a name", "[rules]") {
    auto a = RuleFile::parse(kBase, "a.rules");
    const auto b = RuleFile::parse("openmoo2-rules 1\nvalue a.one 1\n", "b.rules");
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    const auto r = a->add_base(*b);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().find("already defined in a.rules:3") != std::string::npos);
}

TEST_CASE("rule file: the rule-set hash depends on the values only", "[rules]") {
    const auto a = RuleFile::parse(kBase, "a.rules");
    const auto b = RuleFile::parse(
        "openmoo2-rules 1\nruleset other-name\n# other layout\ntable a.grid 2 3\n1 2 3\n-4   5 6\nvalue a.one 7\n",
        "b.rules");
    const auto c = RuleFile::parse("openmoo2-rules 1\nruleset base-x\nvalue a.one 8\ntable a.grid 2 3\n1 2 3\n-4 5 6\n",
                                   "c.rules");
    REQUIRE(a);
    REQUIRE(b);
    REQUIRE(c);
    const std::string h = openmoo2::rule_set_hash(*a);
    CHECK(h.size() == 64);
    CHECK(h == openmoo2::rule_set_hash(*b));
    CHECK(h != openmoo2::rule_set_hash(*c));
}
