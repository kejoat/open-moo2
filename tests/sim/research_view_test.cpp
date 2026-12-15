// The tech tree numbers and the research box list (docs/re/research-screen.md) with the shipped Classic rule table and
// hand-made states; no game data.
#include "openmoo2/sim/research_view.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "openmoo2/sim/tech_tree.hpp"

using namespace openmoo2;

namespace {

sim::TechTree classic_tree() {
    const std::filesystem::path file =
        std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules" / "classic-1.31" / "techtree.rules";
    std::ifstream in(file);
    REQUIRE(in);
    std::stringstream text;
    text << in.rdbuf();
    auto rules = RuleFile::parse(text.str(), "techtree.rules");
    REQUIRE(rules);
    auto tree = sim::TechTree::from_rule_file(*rules);
    REQUIRE(tree);
    return *tree;
}

// A start-like state: every chain's first researchable field is state 2 with its apps selectable.
sim::ResearchState start_state(const sim::TechTree& t) {
    sim::ResearchState s;
    for (const std::int32_t start : t.chain_start) {
        s.field_state[static_cast<std::size_t>(start)] = 2;
    }
    for (std::size_t f = 1; f < sim::kTechFields; ++f) {
        for (const std::uint16_t app : t.field_apps[f]) {
            if (app != 0 && s.field_state[f] == 2) {
                s.app_state[app] = 1;
            }
        }
    }
    return s;
}

}  // namespace

TEST_CASE("tech tree: the Classic table is read with its derived app lists", "[sim][research]") {
    const sim::TechTree t = classic_tree();
    CHECK(t.cost[4] == 80);
    CHECK(t.next[4] == 3);
    CHECK(t.cost[75] == 15000);
    CHECK(t.first_repeat_field == 75);
    CHECK(t.repeat_step == 10000);
    CHECK(t.chain_start == std::array<std::int32_t, 8>{18, 55, 57, 29, 7, 22, 28, 10});
    CHECK(t.column_order == std::array<std::int32_t, 8>{4, 2, 6, 8, 7, 1, 3, 5});
    CHECK(t.is_special(22));
    CHECK(t.is_special(57));
    CHECK_FALSE(t.is_special(4));
    CHECK(t.is_repeatable(75));
    CHECK(t.is_repeatable(82));
    CHECK_FALSE(t.is_repeatable(74));
    CHECK(t.field_apps[4] == std::array<std::uint16_t, 4>{13, 56, 66, 0});  // ascending app ids
    CHECK(t.app_field[13] == 4);
}

TEST_CASE("tech tree: a table with a broken value is an error naming the entry", "[sim][research]") {
    const std::filesystem::path file =
        std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules" / "classic-1.31" / "techtree.rules";
    std::ifstream in(file);
    std::stringstream text;
    text << in.rdbuf();
    std::string broken = text.str();
    const std::size_t at = broken.find("value techtree.first_repeat_field 75");
    REQUIRE(at != std::string::npos);
    broken.replace(at, std::string("value techtree.first_repeat_field 75").size(),
                   "value techtree.first_repeat_field 99");
    auto rules = RuleFile::parse(broken, "techtree.rules");
    REQUIRE(rules);
    auto tree = sim::TechTree::from_rule_file(*rules);
    REQUIRE_FALSE(tree);
    CHECK(tree.error().find("techtree.first_repeat_field") != std::string::npos);
    CHECK(tree.error().find("99") != std::string::npos);
}

TEST_CASE("research box list: one slot per column in screen order, the target field included", "[sim][research]") {
    const sim::TechTree t = classic_tree();
    sim::ResearchState s = start_state(t);
    s.target_field = 7;  // column 5's start field (not special): screen position 7
    s.target_app = static_cast<std::uint8_t>(t.field_apps[7][1]);
    auto v = sim::research_box_view(s, t);
    REQUIRE(v);
    for (std::size_t pos = 0; pos < sim::kResearchColumns; ++pos) {
        const sim::ResearchSlot& slot = v->slots[pos];
        REQUIRE(slot.present);
        CHECK(slot.column == t.column_order[pos]);
        CHECK(slot.field == t.chain_start[static_cast<std::size_t>(slot.column) - 1]);
        CHECK(slot.remaining == t.cost[slot.field]);
    }
    CHECK(v->slots[7].target);
    CHECK_FALSE(v->slots[0].target);
    REQUIRE(v->slots[7].lines.size() >= 2);
    CHECK_FALSE(v->slots[7].lines[0].bright);
    CHECK(v->slots[7].lines[1].bright);        // the target app
    CHECK_FALSE(v->slots[0].lines[0].bright);  // not the target's slot
    CHECK_FALSE(v->slots[7].all_lines);
    // The advisor dialog skips the target field: the chain moves on to the next researchable field of the column.
    s.field_state[static_cast<std::size_t>(t.next[7])] = 2;
    auto advisor = sim::research_box_view(s, t, false);
    REQUIRE(advisor);
    CHECK(advisor->slots[7].field == t.next[7]);
}

TEST_CASE("research box list: costs, empty columns, placeholder and Creative / special targets", "[sim][research]") {
    const sim::TechTree t = classic_tree();
    sim::ResearchState s = start_state(t);
    s.accumulated = 100;
    auto v = sim::research_box_view(s, t);
    REQUIRE(v);
    // Remaining cost never goes below 0.
    for (const sim::ResearchSlot& slot : v->slots) {
        CHECK(slot.remaining == std::max(t.cost[slot.field] - 100, 0));
    }
    // Column 8 (screen position 3) emptied: no researchable field in its chain.
    s.field_state[static_cast<std::size_t>(t.chain_start[7])] = 1;
    // Column 3 (position 6): its field has no selectable app -> one placeholder line.
    for (const std::uint16_t app : t.field_apps[static_cast<std::size_t>(t.chain_start[2])]) {
        if (app != 0) {
            s.app_state[app] = 0;
        }
    }
    v = sim::research_box_view(s, t);
    REQUIRE(v);
    CHECK_FALSE(v->slots[3].present);
    REQUIRE(v->slots[6].lines.size() == 1);
    CHECK(v->slots[6].lines[0].placeholder);
    CHECK(v->slots[6].lines[0].app == 0);
    // A Creative player's target slot highlights every line; so does a special field being the target.
    s.target_field = static_cast<std::uint8_t>(t.chain_start[4]);  // column 5 (position 7)
    s.target_app = 0;
    s.creative = true;
    v = sim::research_box_view(s, t);
    REQUIRE(v);
    CHECK(v->slots[7].all_lines);
    for (const sim::ResearchLine& line : v->slots[7].lines) {
        CHECK(line.bright);
    }
    s.creative = false;
    s.target_field = 22;  // a special field: column 6's start field (screen position 2)
    v = sim::research_box_view(s, t);
    REQUIRE(v);
    CHECK(v->slots[2].target);
    CHECK(v->slots[2].all_lines);
}

TEST_CASE("research box list: a repeatable field counts one completion more while the box is open", "[sim][research]") {
    const sim::TechTree t = classic_tree();
    sim::ResearchState s = start_state(t);
    // Column 1's chain is done: its first researchable field is the repeatable field 75.
    for (std::int32_t f = t.chain_start[0]; f != 0 && f < 75; f = t.next[static_cast<std::size_t>(f)]) {
        s.field_state[static_cast<std::size_t>(f)] = 3;
    }
    s.field_state[75] = 2;
    s.completions[75] = 2;
    s.accumulated = 20000;
    s.target_field = 75;
    s.target_app = 75 + 0x81;
    auto v = sim::research_box_view(s, t);
    REQUIRE(v);
    const sim::ResearchSlot& slot = v->slots[5];  // column 1 is at screen position 5
    REQUIRE(slot.present);
    CHECK(slot.field == 75);
    CHECK(slot.repeatable);
    CHECK(slot.repeat_number == 3);
    CHECK(slot.remaining == 15000 + 10000 * 3 - 20000);  // verified against the original: 25000
    REQUIRE(slot.lines.size() == 1);
    CHECK(slot.lines[0].app == 75 + 0x81);
    CHECK_FALSE(slot.lines[0].bright);  // the numeral makes its text differ from the target app's
    CHECK(slot.target);
    // The advisor dialog does not bump the counter.
    auto advisor = sim::research_box_view(s, t, false);
    REQUIRE(advisor);
    CHECK(advisor->slots[5].present == false);  // the target field itself is skipped, the chain has no other field
}

TEST_CASE("research box list: a chain that never ends is an error", "[sim][research]") {
    sim::TechTree t = classic_tree();
    sim::ResearchState s;
    t.next[18] = 1;
    t.next[1] = 18;  // a loop without a researchable field
    auto v = sim::research_box_view(s, t);
    REQUIRE_FALSE(v);
    CHECK(v.error().find("column 1") != std::string::npos);
}
