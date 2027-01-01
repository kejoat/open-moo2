// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Goals and events of a map as sentences with fields (#2100), without the page: every condition and every effect of the
// format, every step with its undo, parts made by hand, and one truth: whatever is done, the editor and the game's own
// reader agree whether the map can be played. No game data.
#include "openmoo2/editor/rules.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/editor/src/own_text.hpp"
#include "../../src/editor/src/rule_parts.hpp"
#include "../test_tmp.hpp"
#include "kept_copies.hpp"
#include "made_up_galaxy.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/editor/rule_edit.hpp"
#include "openmoo2/editor/text_table.hpp"
#include "openmoo2/editor/work.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
namespace fs = std::filesystem;

namespace {

const std::string kMap = "map";

std::unique_ptr<Work> new_work(std::string_view language = "en") {
    auto work = Work::begin(language, test::unique_root("rules"), 100, test::made_up_look());
    REQUIRE(work.has_value());
    return std::move(*work);
}
std::vector<Rule> rules(const Work& work, bool german = false, const std::string& map = kMap) {
    return read_rules(work.document(), map, {}, german);
}
std::string said(const Rule& rule) {
    std::string out;
    for (const RuleLine& line : rule.lines) {
        out += out.empty() ? "" : " | ";
        for (std::size_t i = 0; i < line.pieces.size(); ++i) {
            out += (i == 0 ? "" : " ") + line.pieces[i].text;
        }
    }
    return out;
}
void playable(const Document& document) {
    const auto package = campaign::open_package(document.files());
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    CHECK(package.has_value());
}
std::string bytes(const Document& document) {
    std::string out;
    for (const auto& [name, text] : document.files().files) {
        out += name + "\n" + text + "\n";
    }
    return out;
}
Work::RuleDid step(Work& work, const std::function<RuleResult(const RuleEdit&)>& make, const std::string& same = {}) {
    Work::RuleDid did = work.change_rules("step", kMap, make, same);
    INFO(did.fault.en);
    REQUIRE(did.fault.en.empty());
    return did;
}
JsonValue json(std::string_view text) {
    const JsonParseResult read = parse_json(text);
    INFO(text);
    REQUIRE(read.value.has_value());
    return *read.value;
}
Path in_file(const Work& work, Path part) {
    const ChartStation* s = work.chart().find(kMap);
    REQUIRE(s != nullptr);
    Path out{std::string{"campaign.json"}, std::string{"nodes"}, s->node};
    out.insert(out.end(), part.begin(), part.end());
    return out;
}
// Somebody has written these changes into the files by hand; the campaign is opened again.
std::unique_ptr<Work> by_hand(const Work& work, std::vector<Command> commands) {
    Document document = work.document();
    const auto done = document.change("by hand", std::move(commands));
    INFO((done ? std::string{} : done.error().en));
    REQUIRE(done.has_value());
    const fs::path root = test::own_root("rules-by-hand"), folder = work_folder(root) / "hand";
    for (const auto& [name, text] : document.files().files) {
        fs::create_directories((folder / name).parent_path());
        std::ofstream(folder / name, std::ios::binary) << text;
    }
    auto opened = Work::open(folder, root, test::made_up_look());
    REQUIRE(opened.has_value());
    return std::move(*opened);
}
// A campaign in which every kind of part has something to speak of: ships with a name, a hidden goal, a scene.
std::unique_ptr<Work> rich_work() {
    const auto base = new_work();
    auto work = by_hand(
        *base,
        {insert_value({std::string{"campaign.json"}, std::string{"scenes"}},
                      json(R"([{ "id": "talk", "room": { "scene": "council" }, "talk": [{ "text": "talk.one" }] }])")),
         insert_value({std::string{"text/en.json"}, std::string{"talk.one"}}, text_value("Listen!"))});
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::attack); });
    const Path ships{std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{1}};
    step(*work, [&](const RuleEdit& e) { return e.add_field(ships, *effect_form("create_ships")->slot("group")); });
    return work;
}
JsonValue part_at(const Work& work, const Path& at) {
    const JsonValue* v = work.document().find(in_file(work, at));
    REQUIRE(v != nullptr);
    return *v;
}
// Whether one of the points has these words.
bool told(const Work& work, std::string_view words) {
    return std::ranges::any_of(work.points(),
                               [&](const Point& p) { return p.text.en.find(words) != std::string::npos; });
}
bool good(const std::vector<Point>& points) {
    return std::ranges::none_of(points, [](const Point& p) { return p.kind == Advice::Kind::stop; });
}

}  // namespace

TEST_CASE("rules: the table has every condition and effect of the format this version plays", "[editor][rules]") {
    std::ifstream file(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/campaign.schema.json");
    const JsonValue schema = json(std::string{std::istreambuf_iterator<char>{file}, {}});
    const auto names = [&](std::string_view part, std::string_view member) {
        std::set<std::string> out;
        const JsonValue* defs = schema.find("$defs");
        REQUIRE(defs != nullptr);
        const JsonValue* list = defs->find(part)->find("properties")->find(member)->find("enum");
        REQUIRE(list != nullptr);
        for (const JsonValue& v : list->items) {
            out.insert(v.string);
        }
        return out;
    };
    // Of the start of the campaign, or not played yet: these stay as somebody has written them.
    const std::set<std::string> later{"chosen", "race_pick",      "fleet_strength",
                                      "chance", "hand_over_star", "spawn_monster"};
    std::set<std::string> conditions, effects;
    for (const Form& f : condition_forms()) {
        CHECK(conditions.insert(std::string{f.name}).second);
    }
    for (const Form& f : effect_forms()) {
        CHECK(effects.insert(std::string{f.name}).second);
    }
    for (const std::string& name : names("simpleCondition", "is")) {
        INFO(name);
        CHECK(conditions.contains(name) != later.contains(name));
    }
    for (const std::string& name : names("effect", "do")) {
        INFO(name);
        CHECK(effects.contains(name) != later.contains(name));
    }
}

TEST_CASE("rules: the schema limits leader choices and the fields of leader effects", "[editor][rules][campaign]") {
    std::ifstream file(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/campaign.schema.json");
    const JsonValue schema = json(std::string{std::istreambuf_iterator<char>{file}, {}});
    const auto member = [](const JsonValue& value, std::string_view name) -> const JsonValue& {
        const auto* part = value.find(name);
        INFO(name);
        REQUIRE(part != nullptr);
        return *part;
    };
    const auto& defs = member(schema, "$defs");
    const auto& effects = member(member(defs, "effect"), "allOf").items;
    REQUIRE(effects.size() >= 2);
    const auto fields = [&](std::size_t i) {
        return member(member(member(effects.at(i), "then"), "propertyNames"), "enum");
    };
    CHECK(same_json(fields(0), json(R"(["do","who","number"])")));
    CHECK(same_json(fields(1), json(R"(["do","kind","number"])")));
    CHECK(same_json(member(defs, "leaderLimit"), json(R"({"type":"integer","minimum":0,"maximum":67})")));
    const auto& bring = member(member(defs, "bring"), "properties");
    const auto& leaders = member(member(bring, "leaders"), "properties");
    const auto& limits = member(member(leaders, "choose"), "oneOf").items;
    REQUIRE(limits.size() == 2);
    const auto limit = json(R"({"$ref":"#/$defs/leaderLimit"})");
    CHECK(same_json(limits[0], limit));
    for (const auto* level : {"easy", "normal", "hard"}) {
        CHECK(same_json(member(member(limits[1], "properties"), level), limit));
    }
}

TEST_CASE("rules: the fleet group and ship fields are available to authors", "[editor][campaign][rules]") {
    const auto map = json(R"({"bring":{"ships":{"group":"veterans"}}})");
    CHECK(rule_parts::groups_of(map) == std::set<std::string>{"veterans"});
    std::ifstream file(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/campaign.schema.json");
    const JsonValue schema = json(std::string{std::istreambuf_iterator<char>{file}, {}});
    const auto* defs = schema.find("$defs");
    REQUIRE(defs);
    REQUIRE(defs->find("fleetSize"));
    const auto& limits = defs->find("fleetSize")->find("oneOf")->items;
    REQUIRE(limits.size() == 2);
    CHECK(same_json(limits[0], json(R"({"type":"integer","minimum":0,"maximum":500})")));
    CHECK(same_json(*limits[1].find("additionalProperties"), limits[0]));
    const auto* bring = defs->find("bring")->find("properties");
    const auto* ships = bring->find("ships");
    REQUIRE(ships->find("then"));
    CHECK(same_json(*ships->find("then"), json(R"({"required":["reserve"]})")));
    const auto* fields = ships->find("properties");
    for (const auto* key : {"choose", "at_least", "reserve", "group"}) {
        REQUIRE(fields->find(key));
        CHECK(fields->find(key)->find("$ref")->string ==
              (std::string_view{key} == "choose" || std::string_view{key} == "at_least" ? "#/$defs/fleetSize"
                                                                                        : "#/$defs/id"));
    }
    CHECK(bring->find("designs")->find("type")->string == "boolean");
}

TEST_CASE("rules: every condition is taken by the game, with every field at its limits, and undone",
          "[editor][rules]") {
    for (const Form& form : condition_forms()) {
        for (const bool german : {false, true}) {
            INFO(form.name);
            const auto work = rich_work();
            const std::string first = bytes(work->document());
            const std::size_t steps = work->document().steps();
            const Path part = [&] {
                const auto did = step(*work, [&](const RuleEdit& e) { return e.add_goal(form); });
                return Path{did.chosen[0], did.chosen[1], std::string{"when"}};
            }();
            playable(work->document());
            for (const Slot& slot : form.slots) {
                INFO(slot.member);
                if (slot.optional) {
                    step(*work, [&](const RuleEdit& e) { return e.add_field(part, slot); });
                    playable(work->document());
                }
                if (slot.kind == SlotKind::text) {
                    continue;  // its words are typed
                }
                if (slot.kind == SlotKind::amount || slot.kind == SlotKind::whole) {
                    for (const std::int64_t value : {slot.least, slot.most, slot.least - 1, slot.most + 1}) {
                        step(*work, [&](const RuleEdit& e) { return e.set_number(part, slot, {}, value); });
                        playable(work->document());
                    }
                    if (slot.kind == SlotKind::amount) {
                        step(*work, [&](const RuleEdit& e) { return e.set_levels(part, slot, true); });
                        step(*work, [&](const RuleEdit& e) { return e.set_number(part, slot, 2, slot.most); });
                    }
                    playable(work->document());
                    if (slot.share) {
                        step(*work, [&](const RuleEdit& e) { return e.set_share(part, slot, true); });
                        step(*work, [&](const RuleEdit& e) { return e.set_number(part, slot, {}, 5000); });
                        playable(work->document());
                    }
                } else {
                    const auto all = choices_for(work->document(), kMap, part, slot, {}, german);
                    REQUIRE_FALSE(all.empty());
                    for (const std::size_t i : {std::size_t{0}, all.size() / 2, all.size() - 1}) {
                        // What nobody names any more is gone from the list after a step.
                        const auto now = choices_for(work->document(), kMap, part, slot, {}, german);
                        const auto& taken = now[std::min(i, now.size() - 1)];
                        step(*work, [&](const RuleEdit& e) { return e.choose(part, slot, taken); });
                        playable(work->document());
                    }
                }
                const std::vector<Rule> now = rules(*work, german);
                const Rule& goal = now[1];
                CHECK_FALSE(goal.by_hand);
                CHECK(said(goal).find('?') == std::string::npos);
                CHECK(said(goal).find_first_of("{}[]") == std::string::npos);
            }
            while (work->document().steps() > steps) {
                REQUIRE(work->undo());
            }
            CHECK(bytes(work->document()) == first);
        }
    }
}

TEST_CASE("rules: time passed since an event, a goal or a scene, and a talk the player has opened (#2321)",
          "[editor][rules]") {
    const auto work = rich_work();  // the event 0 brings ships, and here it shows the scene, too
    step(*work, [](const RuleEdit& e) {
        return e.add_effect({std::string{"triggers"}, std::size_t{0}}, *effect_form("scene"));
    });
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::message); });
    const Path when{std::string{"triggers"}, std::size_t{1}, std::string{"when"}};
    step(*work, [&](const RuleEdit& e) { return e.add_condition(when, *condition_form("after")); });
    const Path second{when[0], when[1], when[2], std::string{"all"}, std::size_t{1}};
    const Slot& what = *condition_form("after")->slot("event");
    const auto written = [&] { return write_json(*work->document().find(in_file(*work, second))); };
    const std::string first_event =
        work->document().find(in_file(*work, {when[0], std::size_t{0}}))->find("id")->string;
    CHECK(json(written()).find("event")->string == first_event);
    CHECK(said(rules(*work).back()).find("and 5 turns or more since the event \"Turn 20: ") != std::string::npos);
    CHECK(said(rules(*work, true).back()).find("und 5 Spielzüge oder mehr seit: Ereignis \"Spielzug 20: ") !=
          std::string::npos);
    playable(work->document());
    // All that can come before is offered, but not the event that waits.
    const auto all = choices_for(work->document(), kMap, second, what, {}, false);
    REQUIRE(all.size() == 3);
    CHECK((all[0].on && all[0].member == "event" && all[1].member == "goal" && all[2].member == "scene"));
    step(*work, [&](const RuleEdit& e) { return e.choose(second, what, all[1]); });
    CHECK(json(written()).find("event") == nullptr);
    CHECK(json(written()).find("goal") != nullptr);
    CHECK(said(rules(*work).back()).find("since the goal was reached: \"the player holds") != std::string::npos);
    playable(work->document());
    step(*work, [&](const RuleEdit& e) { return e.choose(second, what, all[2]); });
    CHECK(json(written()).members.size() == 3);
    CHECK(said(rules(*work, true).back()).find("seit: Szene talk") != std::string::npos);
    playable(work->document());
    // The event it waits for goes: that is said at its place, and the condition can be taken out.
    step(*work, [&](const RuleEdit& e) { return e.choose(second, what, all[0]); });
    step(*work, [&](const RuleEdit& e) { return e.remove({when[0], std::size_t{0}}); });
    REQUIRE_FALSE(good(work->points()));
    const Point p = work->points().front();
    CHECK(p.text.en.find("no event") != std::string::npos);
    REQUIRE(p.repair == Point::Repair::rule);
    REQUIRE(work->repair("r", p).fault.en.empty());
    CHECK(good(work->points()));
    playable(work->document());

    // The talk: only the player opens it, and only with somebody else.
    const Path only_event{std::string{"triggers"}, std::size_t{0}, std::string{"when"}};
    const Form& talk = *condition_form("asked_for");
    step(*work, [&](const RuleEdit& e) { return e.add_condition(only_event, talk); });
    const Path asked{only_event[0], only_event[1], only_event[2], std::string{"all"}, std::size_t{1}};
    CHECK(said(rules(*work).back()).find("the player has opened a talk with rival in this turn") != std::string::npos);
    CHECK(said(rules(*work, true).back()).find("der Spieler hat in diesem Spielzug ein Gespräch mit rival begonnen") !=
          std::string::npos);
    for (const char* member : {"who", "whom"}) {
        const auto sides = choices_for(work->document(), kMap, asked, *talk.slot(member), {}, false);
        REQUIRE(sides.size() == 1);
        CHECK(sides[0].on);
    }
    playable(work->document());
    // Who never talks would never see it: the page says so, until the turn alone is enough.
    const auto warned = [&] {
        return std::ranges::any_of(work->points(),
                                   [](const Point& x) { return x.text.en.starts_with("Only a player who talks"); });
    };
    CHECK(warned());
    const auto joins = choices_for(work->document(), kMap, only_event, join_slot(), {}, false);
    step(*work, [&](const RuleEdit& e) { return e.choose(only_event, join_slot(), joins[1]); });
    CHECK_FALSE(warned());
    playable(work->document());
}

TEST_CASE("rules: a new condition never waits for what waits for it, and a longer circle is told (#2321)",
          "[editor][rules]") {
    auto work = new_work();
    const Form& after = *condition_form("after");
    const Slot& what = *after.slot("event");
    const auto when = [](const char* list, std::size_t n) { return Path{std::string{list}, n, std::string{"when"}}; };
    const auto second = [&](const char* list, std::size_t n) {
        Path out = when(list, n);
        out.insert(out.end(), {std::string{"all"}, std::size_t{1}});
        return out;
    };
    // The first event waits for the goal: chosen by hand, for the page never picks the goal that wins the map (#2436).
    const auto by_goal = [&] {
        const JsonValue goal = text_value(part_at(*work, {std::string{"goals"}, std::size_t{0}}).find("id")->string);
        JsonValue all = json(R"({"all": [{"is": "after", "goal": "", "turns": 5}]})");
        all.members[0].value.items[0].members[1].value = goal;
        all.members[0].value.items.insert(all.members[0].value.items.begin(), part_at(*work, when("triggers", 0)));
        work = by_hand(*work, {set_value(in_file(*work, when("triggers", 0)), std::move(all))});
        REQUIRE(part_at(*work, second("triggers", 0)).find("goal") != nullptr);
    };
    const auto refused = [&](const Path& at) {
        const auto did = work->change_rules("s", kMap, [&](const RuleEdit& e) { return e.add_condition(at, after); });
        CHECK_FALSE(did.fault.de.empty());
        return did.fault.en.find("can come before this") != std::string::npos;
    };
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::message); });
    by_goal();
    // The goal has nothing to wait for, then the second event, and never the first one.
    CHECK(refused(when("goals", 0)));
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::money); });
    step(*work, [&](const RuleEdit& e) { return e.add_condition(when("goals", 0), after); });
    const std::string other = part_at(*work, {std::string{"triggers"}, std::size_t{1}}).find("id")->string;
    CHECK(part_at(*work, second("goals", 0)).find("event")->string == other);
    CHECK(refused(when("triggers", 1)));  // the first event waits for this one through the goal
    CHECK_FALSE(told(*work, "in a circle"));
    // The author can still choose it: the map can be played, and the circle is told.
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::message); });
    step(*work, [&](const RuleEdit& e) { return e.add_condition(when("triggers", 1), after); });
    CHECK_FALSE(told(*work, "in a circle"));
    const auto all = choices_for(work->document(), kMap, second("triggers", 1), what, {}, false);
    const auto first = std::ranges::find_if(all, [](const RuleChoice& c) { return !c.on && c.member == "event"; });
    REQUIRE(first != all.end());
    step(*work, [&](const RuleEdit& e) { return e.choose(second("triggers", 1), what, *first); });
    CHECK(told(*work, "in a circle"));
    CHECK(good(work->points()));
    playable(work->document());
    // With "or" there is another way out.
    const auto joins = choices_for(work->document(), kMap, when("triggers", 1), join_slot(), {}, false);
    step(*work, [&](const RuleEdit& e) { return e.choose(when("triggers", 1), join_slot(), joins[1]); });
    CHECK_FALSE(told(*work, "in a circle"));
}

TEST_CASE("rules: what waits for the only goal of a map comes after the victory (#2436)", "[editor][rules]") {
    const auto work = new_work();  // one goal, and the player has to reach it
    const Form& after = *condition_form("after");
    const Slot& what = *after.slot("event");
    const Path when{std::string{"triggers"}, std::size_t{0}, std::string{"when"}};
    const Path second{when[0], when[1], when[2], std::string{"all"}, std::size_t{1}};
    const auto warned = [&] { return told(*work, "plays on after the victory"); };
    // The page does not pick it by itself: there is nothing else yet.
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::message); });
    const auto did = work->change_rules("s", kMap, [&](const RuleEdit& e) { return e.add_condition(when, after); });
    CHECK(did.fault.en.find("then you can choose the goal") != std::string::npos);
    CHECK(did.fault.de.find("auch das Ziel") != std::string::npos);
    // A second event is taken, not the goal; the author can choose the goal, and is told.
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::money); });
    step(*work, [&](const RuleEdit& e) { return e.add_condition(when, after); });
    CHECK(part_at(*work, second).find("event") != nullptr);
    CHECK_FALSE(warned());
    const auto all = choices_for(work->document(), kMap, second, what, {}, false);
    const auto goal = std::ranges::find(all, std::string_view{"goal"}, &RuleChoice::member);
    REQUIRE(goal != all.end());
    step(*work, [&](const RuleEdit& e) { return e.choose(second, what, *goal); });
    CHECK(warned());
    CHECK(good(work->points()));
    playable(work->document());
    // A second goal the player has to reach: the map goes on after the first one.
    const auto added = step(*work, [&](const RuleEdit& e) { return e.add_goal(*condition_form("treasury")); });
    CHECK_FALSE(warned());
    step(*work, [&](const RuleEdit& e) { return e.remove({added.chosen[0], added.chosen[1]}); });
    CHECK(warned());
    // So a new goal may wait for it.
    const auto fresh = new_work();
    const auto next = step(*fresh, [&](const RuleEdit& e) { return e.add_goal(after); });
    CHECK(part_at(*fresh, {next.chosen[0], next.chosen[1], std::string{"when"}}).find("goal") != nullptr);
    CHECK_FALSE(told(*fresh, "plays on after the victory"));
}

TEST_CASE("rules: only the scenes of this map can come before something (#2321)", "[editor][rules]") {
    const auto work = rich_work();  // nothing shows its scene
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::message); });
    const Path when{std::string{"triggers"}, std::size_t{1}, std::string{"when"}};
    step(*work, [&](const RuleEdit& e) { return e.add_condition(when, *condition_form("after")); });
    const Path second{when[0], when[1], when[2], std::string{"all"}, std::size_t{1}};
    const Slot& what = *condition_form("after")->slot("event");
    const auto scenes = [&](const Work& of) {
        const auto all = choices_for(of.document(), kMap, second, what, {}, false);
        return std::ranges::count(all, std::string_view{"scene"}, &RuleChoice::member);
    };
    CHECK(scenes(*work) == 0);
    // Written by hand it stays, and the page says that it never comes.
    const auto hand =
        by_hand(*work, {set_value(in_file(*work, second), json(R"({"is": "after", "scene": "talk", "turns": 1})"))});
    CHECK(scenes(*hand) == 1);
    CHECK(told(*hand, "never shows the scene"));
    playable(hand->document());
    step(*hand, [](const RuleEdit& e) {
        return e.add_effect({std::string{"triggers"}, std::size_t{0}}, *effect_form("scene"));
    });
    CHECK_FALSE(told(*hand, "never shows the scene"));
}

TEST_CASE("rules: a new event or goal does not take the name of one that is gone but still spoken of (#2321)",
          "[editor][rules]") {
    const auto work = rich_work();
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::message); });
    const Path when{std::string{"triggers"}, std::size_t{1}, std::string{"when"}};
    step(*work, [&](const RuleEdit& e) { return e.add_condition(when, *condition_form("after")); });
    step(*work, [](const RuleEdit& e) { return e.remove({std::string{"triggers"}, std::size_t{0}}); });
    REQUIRE(told(*work, "no event"));
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::money); });
    CHECK(told(*work, "no event"));
    step(*work, [](const RuleEdit& e) { return e.add_event(*effect_form("give_money")); });
    CHECK(told(*work, "no event"));
    // The same for goals.
    const auto goals = new_work();
    step(*goals, [](const RuleEdit& e) { return e.add_event(EventCard::new_goal); });
    step(*goals, [](const RuleEdit& e) { return e.remove({std::string{"goals"}, std::size_t{1}}); });
    REQUIRE(told(*goals, "no goal"));
    step(*goals, [](const RuleEdit& e) { return e.add_event(EventCard::new_goal); });
    CHECK(told(*goals, "no goal"));
}

TEST_CASE("rules: a goal that asks for time passed is told to need words of its own (#2321)", "[editor][rules]") {
    const auto work = new_work();
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::message); });
    CHECK_FALSE(told(*work, "own words"));
    const auto did = step(*work, [](const RuleEdit& e) { return e.add_goal(*condition_form("after")); });
    CHECK(told(*work, "own words"));
    const Path goal{did.chosen[0], did.chosen[1]};
    step(*work, [&](const RuleEdit& e) { return e.add_field(goal, *goal_form().slot("text")); });
    CHECK_FALSE(told(*work, "own words"));
}

TEST_CASE("rules: two events that wait for each other, and an \"after\" of two things written by hand (#2321)",
          "[editor][rules]") {
    const auto base = new_work();
    const JsonValue hand = json(R"([
      { "id": "a", "when": { "is": "after", "event": "b", "turns": 1 }, "then": [] },
      { "id": "b", "when": { "is": "after", "event": "a", "turns": { "easy": 3, "normal": 2, "hard": 1 } }, "then": [] },
      { "id": "c", "when": { "is": "after", "event": "a", "goal": "b", "turns": 1 }, "then": [] } ])");
    const auto work = by_hand(*base, {set_value(in_file(*base, {std::string{"triggers"}}), hand)});
    const auto now = rules(*work);
    REQUIRE(now.size() == 4);
    CHECK_FALSE(now[1].by_hand);
    CHECK(now[1].simple);
    CHECK_FALSE(now[2].simple);  // a number for each level
    CHECK(now[3].by_hand);
    CHECK(said(now[1]).find("since the event \"") != std::string::npos);
}

TEST_CASE("rules: every effect is taken by the game, in an event, at the start and behind a goal", "[editor][rules]") {
    for (const Form& form : effect_forms()) {
        for (int where = 0; where < 3; ++where) {
            INFO(form.name << ", place " << where);
            const auto work = rich_work();
            const std::string first = bytes(work->document());
            const std::size_t steps = work->document().steps();
            const auto did = step(*work, [&](const RuleEdit& e) {
                return where == 0   ? e.add_event(form)
                       : where == 1 ? e.add_at_start(form)
                                    : e.add_effect({std::string{"goals"}, std::size_t{0}}, form);
            });
            const Path part =
                where == 0 ? Path{did.chosen[0], did.chosen[1], std::string{"then"}, std::size_t{0}} : did.chosen;
            playable(work->document());
            for (const Slot& slot : form.slots) {
                INFO(slot.member);
                if (slot.optional) {
                    step(*work, [&](const RuleEdit& e) { return e.add_field(part, slot); });
                    playable(work->document());
                }
                if (slot.kind == SlotKind::amount || slot.kind == SlotKind::whole) {
                    for (const std::int64_t value : {slot.least - 1, slot.most + 1}) {
                        step(*work, [&](const RuleEdit& e) { return e.set_number(part, slot, {}, value); });
                        playable(work->document());
                    }
                    continue;
                }
                const auto all = choices_for(work->document(), kMap, part, slot, {}, false);
                CHECK((all.empty() == (slot.kind == SlotKind::text)));
                for (std::size_t i = 0; i < all.size(); i += slot.kind == SlotKind::technology ? 70 : 1) {
                    step(*work, [&](const RuleEdit& e) { return e.choose(part, slot, all[i]); });
                    // A building that is used up at once, and an empire on both sides, only the reader refuses.
                    if (slot.kind != SlotKind::building) {
                        playable(work->document());
                    }
                }
                if (slot.kind == SlotKind::building) {
                    step(*work, [&](const RuleEdit& e) { return e.choose(part, slot, all.front()); });
                }
            }
            for (const Rule& rule : rules(*work)) {
                CHECK_FALSE(rule.by_hand);
                CHECK(said(rule).find('?') == std::string::npos);
            }
            while (work->document().steps() > steps) {
                REQUIRE(work->undo());
            }
            CHECK(bytes(work->document()) == first);
        }
    }
}

TEST_CASE("rules: a planet is named by its orbit, for some of a star's five are empty (#2726)", "[editor][rules]") {
    const auto work = rich_work();
    const Form& form = *effect_form("change_planet");
    const auto did = step(*work, [&](const RuleEdit& e) { return e.add_at_start(form); });
    const Slot& orbit = *form.slot("orbit");
    for (const bool german : {false, true}) {
        const auto all = choices_for(work->document(), kMap, did.chosen, orbit, {}, german);
        REQUIRE(all.size() == 5);
        for (std::size_t k = 0; k < all.size(); ++k) {
            step(*work, [&](const RuleEdit& e) { return e.choose(did.chosen, orbit, all[k]); });
            CHECK(part_at(*work, did.chosen).find("orbit")->integer == static_cast<std::int64_t>(k));
            const std::string wanted = std::format("{} {}", german ? "Umlaufbahn" : "orbit", k + 1);
            const auto lines = rules(*work, german);
            CHECK(std::ranges::any_of(lines, [&](const Rule& r) { return said(r).find(wanted) != std::string::npos; }));
        }
    }
}

TEST_CASE("rules: the ready-made events can be played, and nothing is left of one that goes", "[editor][rules]") {
    for (const std::string_view language : {"en", "de"}) {
        for (std::size_t c = 0; c < kEventCards; ++c) {
            INFO("card " << c);
            const auto work = new_work(language);
            const JsonValue before = *work->document().find({std::string{"campaign.json"}});
            step(*work, [&](const RuleEdit& e) { return e.add_event(static_cast<EventCard>(c)); });
            playable(work->document());
            CHECK(good(work->points()));
            CHECK(work->has_map());  // the guide goes on with this map
            const std::vector<Rule> now = rules(*work, language == "de");
            const auto event = std::ranges::find(now, RuleKind::event, [](const Rule& r) { return r.ref.kind; });
            REQUIRE(event != now.end());
            CHECK(event->turn > 0);
            CHECK(event->simple);
            CHECK(said(*event).find('?') == std::string::npos);
            step(*work, [&](const RuleEdit& e) { return e.remove(event->at); });
            if (static_cast<EventCard>(c) == EventCard::new_goal) {  // the goal stays: it is the author's now
                const auto goals = rules(*work);
                step(*work, [&](const RuleEdit& e) { return e.remove(goals[1].at); });
            }
            JsonValue after = *work->document().find({std::string{"campaign.json"}});
            // Empty lists stay, and nothing else: no ships, no places, no words.
            const std::string left = write_json(after);
            CHECK(left.find("warship") == std::string::npos);
            CHECK(left.find("\"star\"") == std::string::npos);
            CHECK(work->document().find({"text/" + std::string{language} + ".json"})->members.size() == 4);
            playable(work->document());
        }
    }
}

TEST_CASE("rules: conditions are joined, turned round, grouped and taken apart", "[editor][rules]") {
    const auto work = new_work();
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::message); });
    const Path when{std::string{"triggers"}, std::size_t{0}, std::string{"when"}};
    auto did = step(*work, [&](const RuleEdit& e) { return e.add_condition(when, *condition_form("war")); });
    CHECK(did.chosen == Path{when[0], when[1], when[2], std::string{"all"}, std::size_t{1}});
    CHECK(said(rules(*work).back()).find("turn 20 is reached | and the player is at war with rival") !=
          std::string::npos);
    playable(work->document());
    // "and" becomes "or".
    const auto joins = choices_for(work->document(), kMap, when, join_slot(), {}, false);
    REQUIRE(joins.size() == 2);
    CHECK(joins[0].on);
    step(*work, [&](const RuleEdit& e) { return e.choose(when, join_slot(), joins[1]); });
    const Path second{when[0], when[1], when[2], std::string{"any"}, std::size_t{1}};
    step(*work, [&](const RuleEdit& e) { return e.turn_round(second); });
    CHECK(said(rules(*work).back()).find("or not: the player") != std::string::npos);
    playable(work->document());
    step(*work, [&](const RuleEdit& e) { return e.group(second); });
    playable(work->document());
    const auto kinds = choices_for(work->document(), kMap, second, group_slot(), {}, false);
    REQUIRE(kinds.size() == 3);
    step(*work, [&](const RuleEdit& e) { return e.choose(second, group_slot(), kinds[2]); });
    playable(work->document());
    step(*work, [&](const RuleEdit& e) { return e.set_number(second, some_slot(), {}, 9); });
    playable(work->document());
    // Deeper than the game goes is refused, in words.
    Path deep = second;
    deep.insert(deep.end(), {std::string{"some"}, std::size_t{1}});
    step(*work, [&](const RuleEdit& e) { return e.group(deep); });
    playable(work->document());
    Path deeper = deep;
    deeper.insert(deeper.end(), {std::string{"any"}, std::size_t{0}});
    const std::string before = bytes(work->document());
    CHECK_FALSE(work->change_rules("s", kMap, [&](const RuleEdit& e) { return e.group(deeper); }).fault.en.empty());
    CHECK(bytes(work->document()) == before);
    // One after the other goes; the last one takes the event along.
    for (int n = 0; n < 12 && rules(*work).size() > 1; ++n) {
        const Rule event = rules(*work).back();
        const auto line = std::ranges::find(event.lines, LineKind::condition, &RuleLine::kind);
        REQUIRE(line != event.lines.end());
        step(*work, [&](const RuleEdit& e) { return e.remove(line->outer); });
        playable(work->document());
    }
    CHECK(rules(*work).size() == 1);
    while (work->undo()) {
    }
    CHECK(rules(*work).size() == 1);
}

TEST_CASE("rules: a star is chosen; a place keeps its name, and goes with the last one that speaks of it",
          "[editor][rules]") {
    const auto work = new_work();
    const Form& holds = *condition_form("owns_star");
    step(*work, [&](const RuleEdit& e) { return e.add_goal(holds); });
    const Path when{std::string{"goals"}, std::size_t{1}, std::string{"when"}};
    const auto place = [&] { return work->document().find(in_file(*work, when))->find("place")->string; };
    const std::string id = place();
    CHECK(work->plan().tasks[1].card == Card::settle);  // the guide shows it, too
    CHECK_FALSE(work->plan().tasks[1].name.empty());
    REQUIRE(work->type_place("n", kMap, id, "Lantern").empty());
    // Moved: the same place, the same name.
    step(*work, [&](const RuleEdit& e) { return e.set_star(when, *holds.slot("place"), 11); });
    CHECK(place() == id);
    CHECK(work->plan().tasks[1].star == 11);
    CHECK(work->plan().tasks[1].name == "Lantern");
    // An event speaks of it as well: another star is another place now.
    step(*work, [&](const RuleEdit& e) { return e.add_event(*effect_form("reveal_star")); });
    const Path sees{std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{0}};
    CHECK(work->document().find(in_file(*work, sees))->find("place")->string == id);
    step(*work, [&](const RuleEdit& e) { return e.set_star(sees, *effect_form("reveal_star")->slot("place"), 13); });
    CHECK(place() == id);
    CHECK(work->document().find(in_file(*work, {std::string{"places"}}))->items.size() == 2);
    playable(work->document());
    // Without the goal its place goes with its name; the other one stays.
    step(*work, [&](const RuleEdit& e) { return e.remove({std::string{"goals"}, std::size_t{1}}); });
    CHECK(work->document().find(in_file(*work, {std::string{"places"}}))->items.size() == 1);
    CHECK(work->document().find({std::string{"text/en.json"}, "place." + id}) == nullptr);
    playable(work->document());
    // A name typed and emptied again is no name, in one step.
    const std::string other = work->document().find(in_file(*work, sees))->find("place")->string;
    const std::string before = bytes(work->document());
    const std::size_t steps = work->document().steps();
    REQUIRE(work->type_place("n", kMap, other, "Bea").empty());
    REQUIRE(work->type_place("n", kMap, other, "").empty());
    work->finish_typing();
    CHECK(bytes(work->document()) == before);
    CHECK(work->document().steps() == steps + 1);
    REQUIRE(work->undo());
    CHECK(bytes(work->document()) == before);
}

TEST_CASE("rules: names of ships, of secrets and of ends are typed, and everybody who names them follows",
          "[editor][rules]") {
    const auto work = rich_work();
    step(*work, [](const RuleEdit& e) { return e.add_defeat(*condition_form("group_lost")); });
    step(*work, [](const RuleEdit& e) { return e.add_event(*effect_form("set_flag")); });
    step(*work, [](const RuleEdit& e) { return e.add_goal(*condition_form("flag")); });
    step(*work, [](const RuleEdit& e) { return e.add_event(*effect_form("end_map")); });
    const Path ends{std::string{"triggers"}, std::size_t{2}, std::string{"then"}, std::size_t{0}};
    const Slot& outcome = *effect_form("end_map")->slot("outcome");
    const auto results = choices_for(work->document(), kMap, ends, outcome, {}, false);
    step(*work, [&](const RuleEdit& e) { return e.choose(ends, outcome, results.back()); });
    playable(work->document());
    CHECK(work->chart().find(kMap)->ways.size() == 3);  // the chart has a way for it
    CHECK_FALSE(work->chart().find(kMap)->by_hand);
    struct Named {
        IdKind kind;
        std::string now;
    };
    const std::string file_before = bytes(work->document());
    const std::size_t steps = work->document().steps();
    for (Named n :
         {Named{IdKind::group, "ships"}, Named{IdKind::variable, "secret"}, Named{IdKind::result, "another_end"}}) {
        INFO(n.now);
        for (const std::string_view words : {"B", "Be", "Bea", "", "The Beagles"}) {
            const auto did = work->type_id("name", n.kind, kMap, n.now, std::string{words});
            INFO((did ? std::string{} : did.error().en));
            REQUIRE(did.has_value());
            n.now = *did;
            playable(work->document());
        }
        CHECK(n.now == "the_beagles");
        CHECK(ids_of(work->document(), n.kind, kMap) == Ids{"the_beagles"});
        work->finish_typing();
    }
    CHECK(work->document().steps() == steps + 3);
    REQUIRE(work->undo());
    REQUIRE(work->undo());
    REQUIRE(work->undo());
    CHECK(bytes(work->document()) == file_before);
    // The end goes with its way.
    step(*work, [&](const RuleEdit& e) { return e.remove({std::string{"triggers"}, std::size_t{2}}); });
    CHECK(work->chart().find(kMap)->ways.size() == 2);
    playable(work->document());
}

TEST_CASE("rules: the guide and the page work on the same map", "[editor][rules]") {
    const auto work = new_work();
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::attack); });
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::help); });
    REQUIRE(work->plan().places.size() == 1);
    // Another galaxy: home is still home, whoever speaks of it.
    Plan to = work->plan();
    to.seed = 4242;
    to.size = 2;
    REQUIRE(work->change("galaxy", to).empty());
    CHECK(work->plan().places.front().star == home_of(work->galaxy(), 0));
    playable(work->document());
    CHECK(good(work->points()));
    // An opponent of whom an event speaks cannot go; one nobody speaks of can.
    to = work->plan();
    to.rivals.push_back({.id = "rival_2", .race = 3, .strength = Strength::strong});
    REQUIRE(work->change("two", to).empty());
    playable(work->document());
    to = work->plan();
    to.rivals.erase(to.rivals.begin());
    const std::string before = bytes(work->document());
    CHECK(work->change("one", to).en.find("opponent") != std::string::npos);
    CHECK(bytes(work->document()) == before);
    // Ships at the home of a strong opponent and an event there: one star, one place.
    step(*work, [](const RuleEdit& e) { return e.add_event(*effect_form("reveal_star")); });
    const Path sees{std::string{"triggers"}, std::size_t{2}, std::string{"then"}, std::size_t{0}};
    const int home = home_of(work->galaxy(), 2);
    step(*work, [&](const RuleEdit& e) { return e.set_star(sees, *effect_form("reveal_star")->slot("place"), home); });
    playable(work->document());
    to = work->plan();
    to.rivals.back().strength = Strength::weak;
    REQUIRE(work->change("weak", to).empty());
    playable(work->document());  // the place stays for the event
    to = work->plan();
    to.rivals.back().strength = Strength::strong;
    REQUIRE(work->change("strong", to).empty());
    playable(work->document());
    CHECK(work->plan().rivals.back().strength == Strength::strong);
    CHECK(work->plan().rivals.back().home == home);
}

TEST_CASE("rules: a place at a home follows that opponent when another one is taken away", "[editor][rules]") {
    const auto work = new_work();
    Plan to = work->plan();
    to.rivals.push_back({.id = "rival_2", .race = 3});
    REQUIRE(work->change("two", to).empty());
    const Slot& seen = *effect_form("reveal_star")->slot("place");
    const auto sees = [](std::size_t n) {
        return Path{std::string{"triggers"}, n, std::string{"then"}, std::size_t{0}};
    };
    for (const std::size_t seat : {std::size_t{1}, std::size_t{2}}) {
        step(*work, [](const RuleEdit& e) { return e.add_event(*effect_form("reveal_star")); });
        const int home = home_of(work->galaxy(), static_cast<int>(seat));
        step(*work, [&](const RuleEdit& e) { return e.set_star(sees(seat - 1), seen, home); });
    }
    const auto star = [&](std::size_t n) {
        const std::string id = work->document().find(in_file(*work, sees(n)))->find("place")->string;
        const auto& places = work->plan().places;
        const auto at = std::ranges::find(places, id, &Site::id);
        REQUIRE(at != places.end());
        return at->star;
    };
    to = work->plan();
    to.rivals.erase(to.rivals.begin());  // the second one moves up to the seat of the first
    REQUIRE(work->change("one", to).empty());
    CHECK(star(1) == home_of(work->galaxy(), 1));  // still at the second one's home
    CHECK(star(0) != home_of(work->galaxy(), 1));  // the home that went is an ordinary star, not the other one's
    CHECK(work->galaxy().stars[static_cast<std::size_t>(star(0))].home < 0);
    playable(work->document());
}

TEST_CASE("rules: an ordinary place leaves a star that becomes somebody's home", "[editor][rules]") {
    const auto work = new_work();
    step(*work, [](const RuleEdit& e) { return e.add_event(*effect_form("reveal_star")); });
    const Path sees{std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{0}};
    const int star = 14;  // where the second opponent of the made-up galaxy lives, once there is one
    step(*work, [&](const RuleEdit& e) { return e.set_star(sees, *effect_form("reveal_star")->slot("place"), star); });
    Plan to = work->plan();
    REQUIRE(to.places.front().star == star);
    to.rivals.push_back({.id = "rival_2", .race = 3});
    REQUIRE(work->change("two", to).empty());
    REQUIRE(home_of(work->galaxy(), 2) == star);
    CHECK(work->galaxy().stars[static_cast<std::size_t>(work->plan().places.front().star)].home < 0);
    playable(work->document());
}

TEST_CASE("rules: an attack or help on a galaxy that is not known leaves its place to the author", "[editor][rules]") {
    for (const EventCard card : {EventCard::attack, EventCard::help}) {
        const auto work = new_work();
        step(*work, [](const RuleEdit& e) { return e.add_event(*effect_form("reveal_star")); });  // a first place
        step(*work, [&](const RuleEdit&) { return RuleEdit{work->document(), kMap, nullptr}.add_event(card); });
        const std::size_t ships = card == EventCard::attack ? 1 : 0;
        const Path made{std::string{"triggers"}, std::size_t{1}, std::string{"then"}, ships};
        const JsonValue* part = work->document().find(in_file(*work, made));
        REQUIRE(part != nullptr);
        CHECK(part->find("do")->string == "create_ships");
        CHECK(part->find("place") == nullptr);
    }
}

TEST_CASE("rules: German sentences put the player into their case", "[editor][rules]") {
    const auto work = new_work("de");
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::attack); });
    const std::string attack = said(rules(*work, true).back());
    INFO(attack);
    CHECK(attack.find("erklärt dem Spieler den Krieg") != std::string::npos);
}

TEST_CASE("rules: what a \"not\" turns round goes with its line, inside a group of one, too", "[editor][rules]") {
    const auto base = new_work();
    step(*base, [](const RuleEdit& e) { return e.add_event(EventCard::message); });
    const Path when{std::string{"triggers"}, std::size_t{0}, std::string{"when"}};
    // A group of one stands only in a map written by hand: the page itself always puts a second one into a group.
    const auto work = by_hand(
        *base, {set_value(in_file(*base, when), json(R"({"not": {"any": [{"is": "turn_reached", "turn": 20}]}})"))});
    const Rule event = rules(*work).back();
    const auto line = std::ranges::find(event.lines, LineKind::condition, &RuleLine::kind);
    REQUIRE(line != event.lines.end());
    const std::size_t before = rules(*work).size();
    step(*work, [&](const RuleEdit& e) { return e.remove(line->outer); });
    CHECK(rules(*work).size() == before - 1);  // it was the only condition: the event goes with it
    playable(work->document());
}

namespace {

// The campaign with a scene whose answer does what `effect` does: it names what that effect names.
std::unique_ptr<Work> with_answer(const Work& work, const JsonValue& effect) {
    const std::string scenes = R"([{"id": "talk", "room": {"scene": "council"}, "talk": [{"text": "talk.one"}],
        "answers": [{"id": "yes", "text": "talk.one", "then": [)" +
                               write_json(effect) + "]}]}]";
    auto out =
        by_hand(work, {insert_value({std::string{"campaign.json"}, std::string{"scenes"}}, json(scenes)),
                       insert_value({std::string{"text/en.json"}, std::string{"talk.one"}}, text_value("Listen!"))});
    step(*out, [](const RuleEdit& e) { return e.add_event(*effect_form("scene")); });  // the map shows it
    return out;
}
std::size_t count_in(const Work& work, const std::string& list) {
    const JsonValue* v = work.document().find(in_file(work, {list}));
    return v != nullptr ? v->items.size() : std::size_t{0};
}

}  // namespace

TEST_CASE("rules: a place that only an answer of a scene still names stays", "[editor][rules]") {
    const auto base = new_work();
    step(*base, [](const RuleEdit& e) { return e.add_event(*effect_form("reveal_star")); });
    const Path sees{std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{0}};
    const Slot& seen = *effect_form("reveal_star")->slot("place");
    const auto work = with_answer(*base, part_at(*base, sees));
    const std::size_t places = count_in(*work, "places");
    const std::string id = part_at(*work, sees).find("place")->string;
    // Another star for the event: the answer keeps the old one, also when it has a name of its own.
    REQUIRE(work->type_place("n", kMap, id, "Lantern").empty());
    work->finish_typing();
    const int old = work->plan().places.front().star;
    step(*work, [&](const RuleEdit& e) { return e.set_star(sees, seen, old == 11 ? 12 : 11); });
    CHECK(part_at(*work, sees).find("place")->string != id);
    CHECK(work->plan().places.front().star == old);
    step(*work, [](const RuleEdit& e) { return e.remove({std::string{"triggers"}, std::size_t{0}}); });
    CHECK(count_in(*work, "places") == places);
    playable(work->document());
}

TEST_CASE("rules: removing an event keeps its ships' design if arrivals need it", "[editor][rules]") {
    const auto base = new_work();
    step(*base, [](const RuleEdit& e) { return e.add_event(EventCard::attack); });
    const Path ships{std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{1}};
    const auto id = part_at(*base, ships).find("design")->string;
    const auto bring = json(R"({"ships":{"at_least":1,"reserve":")" + id + R"("}})");
    const auto work = by_hand(*base, {insert_value(in_file(*base, {std::string{"bring"}}), bring)});
    step(*work, [](const RuleEdit& e) { return e.remove({std::string{"triggers"}, std::size_t{0}}); });
    const auto designs = part_at(*work, {std::string{"designs"}});
    CHECK(std::ranges::any_of(designs.items, [&](const JsonValue& d) { return d.find("id")->string == id; }));
    playable(work->document());
}

TEST_CASE("rules: a kind of ships that only an answer of a scene still names stays", "[editor][rules]") {
    const auto base = new_work();
    step(*base, [](const RuleEdit& e) { return e.add_event(EventCard::attack); });
    const Path ships{std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{1}};
    const auto work = with_answer(*base, part_at(*base, ships));
    const std::size_t designs = count_in(*work, "designs");
    REQUIRE(designs > 0);
    step(*work, [](const RuleEdit& e) { return e.remove({std::string{"triggers"}, std::size_t{0}}); });
    CHECK(count_in(*work, "designs") == designs);
    playable(work->document());
}

TEST_CASE("rules: the way of an ending that only an answer of a scene still gives stays", "[editor][rules]") {
    const auto base = new_work();
    step(*base, [](const RuleEdit& e) { return e.add_event(*effect_form("end_map")); });
    const Path ends{std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{0}};
    const Slot& outcome = *effect_form("end_map")->slot("outcome");
    const auto results = choices_for(base->document(), kMap, ends, outcome, {}, false);
    step(*base, [&](const RuleEdit& e) { return e.choose(ends, outcome, results.back()); });
    const auto work = with_answer(*base, part_at(*base, ends));
    const std::size_t links = count_in(*work, "links");
    step(*work, [](const RuleEdit& e) { return e.remove({std::string{"triggers"}, std::size_t{0}}); });
    CHECK(count_in(*work, "links") == links);
    playable(work->document());
}

TEST_CASE("rules: a way goes when the map no longer shows the scene that would give its ending", "[editor][rules]") {
    const auto base = new_work();
    step(*base, [](const RuleEdit& e) { return e.add_event(*effect_form("end_map")); });
    const Path ends{std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{0}};
    const Slot& outcome = *effect_form("end_map")->slot("outcome");
    const auto results = choices_for(base->document(), kMap, ends, outcome, {}, false);
    step(*base, [&](const RuleEdit& e) { return e.choose(ends, outcome, results.back()); });
    const auto work = with_answer(*base, part_at(*base, ends));
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::message); });
    // A condition that asks whether the scene was shown does not show it.
    const auto asked =
        by_hand(*work, {set_value(in_file(*work, {std::string{"triggers"}, std::size_t{2}, std::string{"when"}}),
                                  json(R"({"is": "after", "scene": "talk", "turns": 1})"))});
    const std::size_t links = count_in(*asked, "links");
    step(*asked, [](const RuleEdit& e) { return e.remove({std::string{"triggers"}, std::size_t{1}}); });  // the showing
    step(*asked, [](const RuleEdit& e) { return e.remove({std::string{"triggers"}, std::size_t{0}}); });
    CHECK(count_in(*asked, "links") == links - 1);
}

TEST_CASE("rules: changing a strong rival keeps the reserve design", "[editor][rules]") {
    const auto base = new_work();
    Plan to = base->plan();
    to.rivals.front().strength = Strength::strong;
    REQUIRE(base->change("strong", to).empty());
    const auto work = by_hand(*base, {insert_value(in_file(*base, {std::string{"bring"}}),
                                                   json(R"({"ships":{"at_least":1,"reserve":"settlers"}})"))});
    to = work->plan();
    to.rivals.front().strength = Strength::equal;
    REQUIRE(work->change("equal", to).empty());
    const JsonValue designs = part_at(*work, {std::string{"designs"}});
    CHECK(std::ranges::any_of(designs.items, [](const JsonValue& d) { return d.find("id")->string == "settlers"; }));
    playable(work->document());
}

TEST_CASE("rules: the guide keeps the place and the settlers that an answer of a scene names", "[editor][rules]") {
    const auto base = new_work();
    Plan to = base->plan();
    to.rivals.front().strength = Strength::strong;
    REQUIRE(base->change("strong", to).empty());
    step(*base, [](const RuleEdit& e) { return e.add_goal(*condition_form("owns_star")); });
    const std::string id =
        part_at(*base, {std::string{"goals"}, std::size_t{1}, std::string{"when"}}).find("place")->string;
    const auto work = with_answer(
        *base, json(R"({"do": "create_ships", "who": "player", "design": "settlers", "place": ")" + id + R"("})"));
    to = work->plan();
    to.tasks.pop_back();  // the goal SETTLE
    to.rivals.front().strength = Strength::weak;
    REQUIRE(work->change("less", to).empty());
    const JsonValue designs = part_at(*work, {std::string{"designs"}});
    CHECK(std::ranges::any_of(designs.items, [](const JsonValue& d) { return d.find("id")->string == "settlers"; }));
    const JsonValue places = part_at(*work, {std::string{"places"}});
    CHECK(std::ranges::any_of(places.items, [&](const JsonValue& p) { return p.find("id")->string == id; }));
    playable(work->document());
}

namespace {

// A map whose event ends it with a result of its own, and a second event that shows a scene giving the same one.
std::unique_ptr<Work> two_givers() {
    const auto base = new_work();
    step(*base, [](const RuleEdit& e) { return e.add_event(*effect_form("end_map")); });
    const Path ends{std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{0}};
    const Slot& outcome = *effect_form("end_map")->slot("outcome");
    const auto results = choices_for(base->document(), kMap, ends, outcome, {}, false);
    step(*base, [&](const RuleEdit& e) { return e.choose(ends, outcome, results.back()); });
    return with_answer(*base, part_at(*base, ends));
}
void take_out(Work& work, std::size_t trigger) {
    step(work, [&](const RuleEdit& e) { return e.remove({std::string{"triggers"}, trigger}); });
}

}  // namespace

TEST_CASE("rules: a way goes with the last one that can give its result, in either order", "[editor][rules]") {
    for (const std::size_t first : {std::size_t{0}, std::size_t{1}}) {
        INFO("first " << first);
        const auto work = two_givers();
        const std::size_t links = count_in(*work, "links");
        take_out(*work, first);
        CHECK(count_in(*work, "links") == links);  // the other one still gives it
        take_out(*work, 0);
        CHECK(count_in(*work, "links") == links - 1);
    }
}

TEST_CASE("rules: a scene that is shown again gets the way of its result back", "[editor][rules]") {
    const auto work = two_givers();
    const std::size_t links = count_in(*work, "links");
    take_out(*work, 1);  // the showing
    take_out(*work, 0);  // the ending
    REQUIRE(count_in(*work, "links") == links - 1);
    step(*work, [](const RuleEdit& e) { return e.add_event(*effect_form("scene")); });
    CHECK(count_in(*work, "links") == links);
    playable(work->document());
}

// Each way the game's check counts a scene as shown, on its own: the map then keeps the way of the answer's result.
TEST_CASE("rules: a scene counts as shown in each of five ways", "[editor][rules]") {
    enum class Shown { briefing, start, goal, answer_to, answer_effect };
    const std::string shows = R"({"do": "scene", "scene": "talk"})";
    for (const Shown way : {Shown::briefing, Shown::start, Shown::goal, Shown::answer_to, Shown::answer_effect}) {
        INFO("way " << static_cast<int>(way));
        const auto base = new_work();
        const bool led_on = way == Shown::answer_to || way == Shown::answer_effect;
        // Only "talk" gives the result; "first" leads on to it.
        std::string scenes = R"([{"id": "talk", "room": {"scene": "council"}, "talk": [{"text": "talk.one"}],
            "answers": [{"id": "yes", "text": "talk.one", "then": [{"do": "end_map", "outcome": "another_end"}]}]})";
        if (led_on) {
            const std::string answer =
                way == Shown::answer_to ? std::string{R"("to": "talk")"} : "\"then\": [" + shows + "]";
            scenes += R"(, {"id": "first", "room": {"scene": "council"}, "talk": [{"text": "talk.one"}],
                "answers": [{"id": "on", "text": "talk.one", )" +
                      answer + "}]}";
        }
        std::vector<Command> commands{
            insert_value({std::string{"campaign.json"}, std::string{"scenes"}}, json(scenes + "]")),
            insert_value({std::string{"text/en.json"}, std::string{"talk.one"}}, text_value("Listen!"))};
        if (way == Shown::briefing) {
            commands.push_back(
                set_value(in_file(*base, {std::string{"briefing"}, std::string{"scene"}}), text_value("talk")));
        } else if (way == Shown::goal) {
            commands.push_back(set_value(in_file(*base, {std::string{"goals"}, std::size_t{0}, std::string{"then"}}),
                                         json("[" + shows + "]")));
        } else {
            const std::string first = led_on ? R"({"do": "scene", "scene": "first"})" : shows;
            commands.push_back(set_value(in_file(*base, {std::string{"at_start"}}), json("[" + first + "]")));
        }
        const auto work = by_hand(*base, std::move(commands));
        step(*work, [](const RuleEdit& e) { return e.add_event(*effect_form("end_map")); });
        const Path ends{std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{0}};
        const Slot& outcome = *effect_form("end_map")->slot("outcome");
        const auto results = choices_for(work->document(), kMap, ends, outcome, {}, false);
        step(*work, [&](const RuleEdit& e) { return e.choose(ends, outcome, results.back()); });
        const std::size_t links = count_in(*work, "links");
        take_out(*work, 0);
        CHECK(count_in(*work, "links") == links);
    }
}

TEST_CASE("rules: a scene of another map does not hold the places of this one", "[editor][rules]") {
    const auto base = new_work();
    const Work::Did added = base->add_station("add", StationKind::map, "map");
    REQUIRE(added.fault.en.empty());
    const std::string second = added.station;
    const Form& holds = *condition_form("owns_star");
    const auto goal = [&](const RuleEdit& e) { return e.add_goal(holds); };
    step(*base, goal);
    REQUIRE(base->change_rules("s", second, goal).fault.en.empty());
    const Path when{std::string{"goals"}, std::size_t{1}, std::string{"when"}};
    const std::string id = part_at(*base, when).find("place")->string;
    REQUIRE(base->type_place("n", kMap, id, "Lantern").empty());
    base->finish_typing();
    // The second map shows the scene that names a place of this id.
    const auto talking = with_answer(*base, json(R"({"do": "reveal_star", "place": ")" + id + R"("})"));
    take_out(*talking, 0);
    REQUIRE(talking->change_rules("s", second, [](const RuleEdit& e) { return e.add_event(*effect_form("scene")); })
                .fault.en.empty());
    const std::size_t places = count_in(*talking, "places");
    const int old = static_cast<int>(part_at(*talking, {std::string{"places"}}).items.front().find("star")->integer);
    step(*talking, [&](const RuleEdit& e) { return e.set_star(when, *holds.slot("place"), old == 11 ? 12 : 11); });
    CHECK(part_at(*talking, when).find("place")->string == id);  // the same place moved, with its name
    CHECK(count_in(*talking, "places") == places);
}

// The same for the page of the simple view, which has a way of its own: a goal that goes takes its place along.
TEST_CASE("rules: in the plan of a map only a scene it shows holds the place of a goal that goes", "[editor][rules]") {
    for (const bool shown_here : {true, false}) {
        INFO("the map of the goal shows the scene: " << shown_here);
        const auto base = new_work();
        const Work::Did added = base->add_station("add", StationKind::map, "map");
        REQUIRE(added.fault.en.empty());
        REQUIRE(base->show_map(kMap));
        Plan plan = base->plan();
        plan.tasks.push_back(*new_task(Card::settle, plan, base->galaxy(), false));
        REQUIRE(base->change("goal", plan).empty());
        const std::string id = base->plan().tasks.back().place;
        const auto work = with_answer(*base, json(R"({"do": "reveal_star", "place": ")" + id + R"("})"));
        if (!shown_here) {
            take_out(*work, 0);
            REQUIRE(work->change_rules("s", added.station,
                                       [](const RuleEdit& e) { return e.add_event(*effect_form("scene")); })
                        .fault.en.empty());
        }
        const std::size_t places = count_in(*work, "places");
        REQUIRE(work->show_map(kMap));
        plan = work->plan();
        plan.tasks.pop_back();
        REQUIRE(work->change("goal", plan).empty());
        CHECK(count_in(*work, "places") == places - (shown_here ? 0U : 1U));
    }
}

TEST_CASE("rules: an event that wins the map is enough for a victory, a goal there must be", "[editor][rules]") {
    const auto work = new_work();
    Plan to = work->plan();
    to.tasks.front().must = false;
    REQUIRE(work->change("may", to).empty());
    CHECK_FALSE(good(work->points()));
    step(*work, [](const RuleEdit& e) { return e.add_event(*effect_form("end_map")); });
    CHECK(good(work->points()));
    CHECK(work->advice().kind != Advice::Kind::stop);
    playable(work->document());
    step(*work, [](const RuleEdit& e) { return e.remove({std::string{"goals"}, std::size_t{0}}); });
    CHECK_FALSE(good(work->points()));
    CHECK_FALSE(campaign::open_package(work->document().files()).has_value());
}

TEST_CASE("rules: what speaks of something that is gone is told at its place and can be taken out", "[editor][rules]") {
    const auto work = new_work();
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::new_goal); });
    step(*work, [](const RuleEdit& e) { return e.remove({std::string{"goals"}, std::size_t{1}}); });
    REQUIRE_FALSE(good(work->points()));
    const Point p = work->points().front();
    CHECK(p.repair == Point::Repair::rule);
    CHECK(p.at == Path{std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{0}});
    RuleRef ref;
    std::size_t line = 0;
    const auto now = rules(*work);
    REQUIRE(rule_at(now, p.at, ref, line));
    CHECK(ref == RuleRef{RuleKind::event, 0});
    CHECK(now.back().lines[line].pieces.back().missing);
    REQUIRE(work->repair("r", p).fault.en.empty());
    CHECK(good(work->points()));
    playable(work->document());
}

TEST_CASE("rules: the same field again and again is one step, and the words follow the goals", "[editor][rules]") {
    const auto work = new_work();
    const std::string first = bytes(work->document()), begin = work->plan().begin;
    step(*work, [](const RuleEdit& e) { return e.add_goal(*condition_form("treasury")); });
    CHECK(work->plan().begin != begin);
    CHECK(work->plan().begin == own_begin(work->plan()));
    CHECK(work->document().steps() == 1);
    const Path when{std::string{"goals"}, std::size_t{1}, std::string{"when"}};
    const Slot& amount = *condition_form("treasury")->slot("at_least");
    for (const std::int64_t value : {7, 70, 700}) {
        step(*work, [&](const RuleEdit& e) { return e.set_number(when, amount, {}, value); }, "money");
    }
    CHECK(work->document().steps() == 2);
    CHECK(work->plan().tasks[1].count == 700);
    REQUIRE(work->undo());
    CHECK(work->plan().tasks[1].count == 500);
    REQUIRE(work->undo());
    CHECK(bytes(work->document()) == first);
}

TEST_CASE("rules: files taken over from outside are not taken back by the next number", "[editor][rules]") {
    const auto base = new_work();
    const auto work = by_hand(*base, {});
    const Path when{std::string{"goals"}, std::size_t{0}, std::string{"when"}};
    const Slot& count = *condition_form("owns_systems")->slot("count");
    for (const bool page : {true, false}) {  // the page of all goals, and the guide
        const auto set = [&](int value) {
            if (page) {
                step(*work, [&](const RuleEdit& e) { return e.set_number(when, count, {}, value); }, "count");
            } else {
                REQUIRE(work->set_field("n", with_number(work->plan().tasks.front(), FieldKind::count, value),
                                        FieldKind::count)
                            .empty());
            }
        };
        set(page ? 2 : 3);
        REQUIRE(work->save_now());
        const fs::path words = work->folder() / "text" / "en.json";
        std::string text;
        {
            std::ifstream in(words, std::ios::binary);
            text.assign(std::istreambuf_iterator<char>(in), {});
        }
        const std::string title = page ? "From outside" : "Once more";
        const JsonValue tree = json(text);
        std::ofstream(words, std::ios::binary)
            << text.replace(text.find(tree.find("title")->string), tree.find("title")->string.size(), title);
        work->look_outside();
        REQUIRE(work->lamp() == Work::Lamp::outside);
        REQUIRE(test::answer(*work, true).empty());
        REQUIRE(work->plan().title == title);
        set(1);
        CHECK(work->plan().title == title);
    }
}

TEST_CASE("rules: leader effects leave technology locks and lists as written (#2543)", "[editor][rules]") {
    const auto base = new_work();
    const auto hand = json(R"([
      { "id": "a", "when": { "is": "turn_reached", "turn": 4 },
        "then": [{ "do": "allow", "kind": "technology", "number": 40 }] },
      { "id": "b", "when": { "is": "turn_reached", "turn": 5 },
        "then": [{ "do": "forbid", "kind": "leader", "number": [0, 66] }] },
      { "id": "c", "when": { "is": "turn_reached", "turn": 6 },
        "then": [{ "do": "give_leader", "who": "player", "number": 66 }] } ])");
    const auto work = by_hand(*base, {set_value(in_file(*base, {std::string{"triggers"}}), hand)});
    for (const bool german : {false, true}) {
        const auto now = rules(*work, german);
        REQUIRE(now.size() == 4);
        CHECK(now[1].by_hand);
        CHECK(now[2].by_hand);
        CHECK_FALSE(now[3].by_hand);
        CHECK(said(now[3]).find(german ? "kostenlos" : "for free") != std::string::npos);
    }
}

TEST_CASE("rules: parts made by hand are shown as such and stay word for word", "[editor][rules]") {
    const auto base = new_work();
    const JsonValue hand = json(R"([
      { "id": "a", "note": "mine", "when": { "all": [ { "is": "turn_reached", "turn": 3 },
        { "is": "chosen", "option": "race", "one_of": [5] } ] }, "then": [ { "do": "message", "text": "map.briefing" } ] },
      { "id": "b", "when": { "is": "fleet_strength", "who": "player", "at_least": 9 }, "then": [ { "do": "dance", "how": 3 } ] },
      { "id": "c", "colour": 7, "when": { "is": "building", "who": "player", "number": [3, 4] }, "then": [] } ])");
    const auto work = by_hand(*base, {set_value(in_file(*base, {std::string{"triggers"}}), hand)});
    const auto now = rules(*work);
    REQUIRE(now.size() == 4);
    for (std::size_t i = 1; i < now.size(); ++i) {
        CHECK(now[i].by_hand);
        CHECK_FALSE(now[i].simple);
    }
    CHECK(now[1].turn == 3);
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::attack); });
    step(*work, [](const RuleEdit& e) { return e.add_goal(*condition_form("owns_star")); });
    const Path turn{std::string{"triggers"}, std::size_t{0}, std::string{"when"}, std::string{"all"}, std::size_t{0}};
    step(*work,
         [&](const RuleEdit& e) { return e.set_number(turn, *condition_form("turn_reached")->slot("turn"), {}, 9); });
    const JsonValue& list = *work->document().find(in_file(*work, {std::string{"triggers"}}));
    CHECK(same_json(list.items[1], hand.items[1]));
    CHECK(same_json(list.items[2], hand.items[2]));
    CHECK(same_json(
        list.items[0].find("when")->items.empty() ? list.items[0].find("when")->find("all")->items[1] : JsonValue{},
        hand.items[0].find("when")->find("all")->items[1]));
    // A text another part shows, too, stays when the event goes.
    step(*work, [](const RuleEdit& e) { return e.remove({std::string{"triggers"}, std::size_t{0}}); });
    CHECK_FALSE(work->plan().begin.empty());
}

TEST_CASE("rules: a raid is a sentence of its own, and its ships follow who comes (#2928)", "[editor][rules]") {
    for (const bool german : {false, true}) {
        const auto work = rich_work();
        const Path ships{std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{1}};
        const Slot &who = *effect_form("create_ships")->slot("who"),
                   &design = *effect_form("create_ships")->slot("design");
        const auto words = [&] {
            for (const Rule& rule : read_rules(work->document(), kMap, {}, german)) {
                if (rule.ref.kind == RuleKind::event) {
                    return said(rule);
                }
            }
            return std::string{};
        };
        const auto take = [&](const Slot& slot, std::string_view value) {
            for (const RuleChoice& c : choices_for(work->document(), kMap, ships, slot, {}, german)) {
                if (c.value.is_string() && c.value.string == value) {
                    step(*work, [&](const RuleEdit& e) { return e.choose(ships, slot, c); });
                    return;
                }
            }
            FAIL(value << " is not offered");
        };
        const auto kind_now = [&] {
            const std::string id = part_at(*work, ships).find("design")->string;
            for (const JsonValue& d : part_at(*work, {std::string{"designs"}}).items) {
                if (d.find("id")->string == id) {
                    const JsonValue* kind = d.find("kind");
                    return kind != nullptr ? kind->string : std::string{"warship"};
                }
            }
            return std::string{};
        };
        const std::string before = words();
        CHECK(before.find(german ? "Überfall" : "raid") == std::string::npos);
        CHECK(kind_now() == "warship");
        for (const auto& [side, kind] : {std::pair{"invaders", "invader"}, std::pair{"monsters", "monster"}}) {
            take(who, side);
            playable(work->document());
            CHECK(kind_now() == kind);
            INFO(words());
            CHECK(words().find(german ? "ein Überfall von" : "a raid of") != std::string::npos);
            CHECK((!german || words().find("von Monster bei") == std::string::npos));
            // Only the ships of this side are offered, each of them is taken by the game.
            const auto all = choices_for(work->document(), kMap, ships, design, {}, german);
            CHECK(all.size() == 5);
            for (std::size_t i = 0; i < 5; ++i) {
                const auto now = choices_for(work->document(), kMap, ships, design, {}, german);
                step(*work, [&](const RuleEdit& e) { return e.choose(ships, design, now.at(i)); });
                CHECK(kind_now() == kind);
                playable(work->document());
            }
        }
        take(who, "player");
        CHECK(kind_now() == "warship");
        playable(work->document());
        for (const RuleChoice& c : choices_for(work->document(), kMap, ships, design, {}, german)) {
            CHECK(c.words.find(german ? "Invasoren" : "invaders") == std::string::npos);
        }
    }
}

TEST_CASE("rules: the samples are read in both languages, and every line of them can be found", "[editor][rules]") {
    std::size_t lines = 0;
    for (const char* name : {"the-watch", "the-count", "three-endings", "two-roads", "the-visitors", "the-ledger",
                             "three-ways", "one-map", "example"}) {
        const auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format" / name);
        REQUIRE(files.has_value());
        const auto document = Document::open(*files);
        REQUIRE(document.has_value());
        for (const ChartStation& s : read_chart(*document).stations) {
            for (const bool german : {false, true}) {
                for (const Rule& rule : read_rules(*document, s.id, {}, german)) {
                    INFO(name << " " << s.id << ": " << said(rule));
                    CHECK_FALSE(rule.short_words.empty());
                    const bool plays = std::string_view{name} != "example" && std::string_view{name} != "three-ways" &&
                                       std::string_view{name} != "the-count";
                    CHECK((!plays || !rule.by_hand));
                    for (const RuleLine& line : rule.lines) {
                        ++lines;
                        for (const RulePiece& p : line.pieces) {
                            CHECK_FALSE(p.text.empty());
                            CHECK((!plays || !p.missing));
                        }
                    }
                }
            }
        }
    }
    CHECK(lines > 100);
}

// ---- one truth ------------------------------------------------------------------------------------------------------

namespace {

void places_of(const JsonValue& v, Path& here, std::vector<Path>& all) {
    if (here.size() > 1) {
        all.push_back(here);
    }
    for (std::size_t i = 0; i < v.items.size(); ++i) {
        here.emplace_back(i);
        places_of(v.items[i], here, all);
        here.pop_back();
    }
    for (const auto& [name, value] : v.members) {
        here.emplace_back(name);
        places_of(value, here, all);
        here.pop_back();
    }
}

struct Judged {
    std::vector<Point> points{};
    std::vector<Rule> rules{};
    std::optional<GalaxyFacts> galaxy{};
};
Judged judged(const Document& document) {
    Judged out;
    const Chart chart = read_chart(document);
    std::vector<Plan> plans;
    for (const ChartStation& s : chart.stations) {
        if (s.kind == StationKind::map && !s.by_hand) {
            plans.push_back(std::move(*read_plan(document, s.id)));
        }
    }
    // Without the galaxy: what the guide alone knows of it (nothing to settle there) the reader cannot say.
    out.points = points_of(document, chart, document.check(), plans, [](const Plan&) { return nullptr; });
    out.rules = read_rules(document, kMap, {}, false);
    if (!plans.empty() && plans.front().rivals.size() <= 3) {
        out.galaxy = test::made_up_galaxy(plans.front());
    }
    return out;
}

}  // namespace

TEST_CASE("rules: the editor and the game agree on every map, however its goals and events were changed",
          "[editor][rules][random]") {
    int accepted = 0, refused = 0, repaired = 0, said_no = 0, slips = 0;
    for (unsigned seed = 0; seed < 260; ++seed) {
        std::minstd_rand random(seed + 1);
        const auto pick = [&](std::size_t count) {
            return static_cast<std::size_t>(random()) % std::max<std::size_t>(count, 1);
        };
        Document document = (seed % 3 == 0 ? rich_work() : new_work(seed % 3 == 1 ? "en" : "de"))->document();
        Judged now = judged(document);
        std::string did = "nothing";
        for (int step = 0; step < 24; ++step) {
            const std::string before = bytes(document);
            const std::size_t steps = document.steps();
            const RuleEdit edit{document, kMap, now.galaxy ? &*now.galaxy : nullptr};
            const Rule* rule = now.rules.empty() ? nullptr : &now.rules[pick(now.rules.size())];
            const RuleLine* line = rule != nullptr ? &rule->lines[pick(rule->lines.size())] : nullptr;
            const Form& asks = condition_forms()[pick(condition_forms().size())];
            const Form& does = effect_forms()[pick(effect_forms().size())];
            const bool offered =
                std::ranges::any_of(now.points, [](const Point& p) { return p.repair == Point::Repair::rule; });
            const std::size_t what = offered && pick(2) == 0 ? 6 : pick(20);
            RuleResult made = RuleChange{};
            bool slip = false;
            did = std::to_string(what) + (line != nullptr ? " at " + path_text(line->outer) : std::string{});
            const auto fields = [&] {  // one of the fields of the line
                std::vector<const Slot*> out;
                for (const RulePiece& p : line->pieces) {
                    if (p.slot != nullptr) {
                        out.push_back(p.slot);
                    }
                }
                return out;
            };
            if (what <= 5) {
                made = what == 0   ? edit.add_goal(asks)
                       : what == 1 ? edit.add_defeat(asks)
                       : what == 2 ? edit.add_event(does)
                       : what == 3 ? edit.add_event(static_cast<EventCard>(pick(kEventCards)))
                       : what == 4 ? edit.add_at_start(does)
                       : line != nullptr && line->kind != LineKind::head ? edit.remove(line->outer)
                                                                         : RuleResult{RuleChange{}};
            } else if (what == 6) {
                std::vector<Point> offers;
                std::ranges::copy_if(now.points, std::back_inserter(offers),
                                     [](const Point& p) { return p.repair == Point::Repair::rule; });
                if (!offers.empty()) {
                    const Point p = offers[pick(offers.size())];
                    made = edit.remove(p.at);
                    CHECK(made.has_value());
                    ++repaired;
                }
            } else if (what == 7) {
                (void)document.undo();
            } else if (what == 8) {  // by hand: something is taken out, shared or spoilt
                std::vector<Path> places;
                Path here{std::string{"campaign.json"}};
                places_of(*document.find(here), here, places);
                const Path at = places[pick(places.size())], from = places[pick(places.size())];
                did += ", by hand at " + path_text(at);
                slip = true;
                ++slips;
                const std::size_t how = pick(3);
                (void)document.change("hand", {how == 0   ? erase_value(at)
                                               : how == 1 ? set_value(at, *document.find(from))
                                                          : set_value(at, text_value("gone"))});
            } else if (line != nullptr && what <= 10) {
                const bool ask = line->kind == LineKind::condition || line->kind == LineKind::group;
                made = ask ? edit.add_condition(line->outer, asks) : edit.add_effect(line->outer, does);
            } else if (line != nullptr && what == 11 && line->kind == LineKind::condition) {
                made = pick(2) == 0 ? edit.turn_round(line->outer) : edit.group(line->outer);
            } else if (line != nullptr && what == 12 && line->kind != LineKind::head &&
                       line->kind != LineKind::extras) {
                made = edit.move(line->outer, pick(2) == 0 ? -1 : 1);
            } else if (line != nullptr && what == 13) {
                const Form& form = rule->ref.kind == RuleKind::goal     ? goal_form()
                                   : rule->ref.kind == RuleKind::defeat ? defeat_form()
                                                                        : event_form();
                if (rule->ref.kind != RuleKind::start && line->kind == LineKind::head) {
                    const Slot& slot = form.slots[pick(form.slots.size())];
                    made = pick(3) != 0 || !slot.optional ? edit.add_field(rule->at, slot)
                                                          : edit.remove_field(rule->at, slot);
                } else if (const JsonValue* part = document.find([&] {
                               Path at{std::string{"campaign.json"}, std::string{"nodes"},
                                       read_chart(document).find(kMap)->node};
                               at.insert(at.end(), line->part.begin(), line->part.end());
                               return at;
                           }());
                           part != nullptr && part->is_object()) {
                    const JsonValue* is = part->find("is") != nullptr ? part->find("is") : part->find("do");
                    const Form* of = is == nullptr || !is->is_string() ? nullptr
                                     : part->find("is") != nullptr     ? condition_form(is->string)
                                                                       : effect_form(is->string);
                    if (of != nullptr) {
                        const Slot& slot = of->slots[pick(of->slots.size())];
                        if (slot.optional) {
                            made =
                                pick(3) != 0 ? edit.add_field(line->part, slot) : edit.remove_field(line->part, slot);
                        }
                    }
                }
            } else if (line != nullptr && !fields().empty()) {
                const Slot& slot = *fields()[pick(fields().size())];
                const Path part =
                    slot.member == join_slot().member ? Path{line->outer.begin(), line->outer.end() - 2} : line->part;
                did += " " + std::string{slot.member};
                if (slot.kind == SlotKind::amount || slot.kind == SlotKind::whole) {
                    const std::int64_t value = static_cast<std::int64_t>(pick(40)) - 5;
                    made = pick(4) == 0                 ? edit.set_levels(part, slot, pick(2) == 0)
                           : slot.share && pick(3) == 0 ? edit.set_share(part, slot, pick(2) == 0)
                                                        : edit.set_number(part, slot, pick(3), value);
                } else if (slot.kind == SlotKind::place && now.galaxy) {
                    made = edit.set_star(part, slot, static_cast<int>(pick(now.galaxy->stars.size())));
                } else if (const auto all = choices_for(document, kMap, part, slot, {}, false); !all.empty()) {
                    made = edit.choose(part, slot, all[pick(all.size())]);
                }
            }
            INFO("seed " << seed << ", step " << step << ": " << did);
            if (!made) {
                CHECK_FALSE(made.error().en.empty());
                CHECK_FALSE(made.error().de.empty());
                ++said_no;
            } else if (!made->commands.empty()) {
                // What the editor offers the document takes, as one step, and undone it is the same again.
                const auto done = document.change("step", made->commands);
                INFO((done ? std::string{} : done.error().en));
                CHECK(done.has_value());
                CHECK(document.steps() == steps + 1);
                const std::string after = bytes(document);
                REQUIRE(document.undo());
                CHECK(bytes(document) == before);
                REQUIRE(document.redo());
                CHECK(bytes(document) == after);
            }
            now = judged(document);
            const auto package = campaign::open_package(document.files());
            INFO((package ? std::string{"the game takes it"} : campaign::sentences_of(package.error())));
            INFO((now.points.empty() ? std::string{"no point"} : now.points.front().text.en));
            CHECK(package.has_value() == good(now.points));
            ++(package ? accepted : refused);
            // Mostly what is wrong is taken back at once, else one mistake would hide the next.
            if ((slip || !package) && pick(3) != 0) {
                while (document.steps() > steps && document.undo()) {
                }
                now = judged(document);
            }
        }
    }
    CHECK(accepted > 2500);
    CHECK(refused > 200);
    CHECK(repaired > 5);
    CHECK(said_no > 50);
    CHECK(slips > 100);
}

TEST_CASE("rules: the time of a map is over behind its goals, and a defeat before them is told (#2887)",
          "[editor][rules]") {
    const auto work = new_work();
    Plan to = work->plan();
    auto task = new_task(Card::survive, to, work->galaxy(), false);
    REQUIRE(task.has_value());
    task->count = 120;
    to.tasks = {*task};
    REQUIRE(work->change("survive", to).empty());
    step(*work, [](const RuleEdit& e) { return e.add_event(EventCard::end); });
    const auto lost = [&] {
        return std::ranges::any_of(work->points(), [](const Point& p) {
            return p.text.en.find("The map is lost before") != std::string::npos &&
                   p.text.de.find("Die Karte ist verloren, bevor") != std::string::npos;
        });
    };
    CHECK(rules(*work).back().turn == 130);
    CHECK_FALSE(lost());
    playable(work->document());
    const Path when{std::string{"triggers"}, std::size_t{0}, std::string{"when"}};
    step(*work,
         [&](const RuleEdit& e) { return e.set_number(when, *condition_form("turn_reached")->slot("turn"), {}, 120); });
    CHECK(lost());
    // Without such a goal it is turn 80 as before; the last turn of a goal counts, too.
    const auto plain = new_work();
    step(*plain, [](const RuleEdit& e) { return e.add_event(EventCard::end); });
    const auto now = rules(*plain);
    CHECK(now.back().turn == std::max(80, now.front().until + 10));
}

TEST_CASE("rules: the words of a map that is not shown follow when its goal is repaired (#2889)", "[editor][rules]") {
    const auto work = new_work();
    const auto added = work->add_station("add", StationKind::map, kMap);
    REQUIRE(added.fault.en.empty());
    const std::string second = added.station;
    REQUIRE(work->show_map(second));
    const auto change = [&](const std::function<RuleResult(const RuleEdit&)>& make) {
        const auto did = work->change_rules("step", second, make);
        INFO(did.fault.en);
        REQUIRE(did.fault.en.empty());
    };
    const std::string simple = work->plan().begin;
    REQUIRE(simple == own_begin(work->plan()));
    change([](const RuleEdit& e) { return e.add_event(EventCard::message); });
    change([](const RuleEdit& e) {
        return e.add_condition({std::string{"goals"}, std::size_t{0}, std::string{"when"}}, *condition_form("after"));
    });
    const std::string general = work->plan().begin;
    REQUIRE(general != simple);
    REQUIRE(general == own_begin(work->plan()));
    change([](const RuleEdit& e) { return e.remove({std::string{"triggers"}, std::size_t{0}}); });
    const std::string before = bytes(work->document());
    REQUIRE(work->show_map(kMap));
    const auto& points = work->points();
    const auto point = std::ranges::find_if(
        points, [&](const Point& p) { return p.repair == Point::Repair::rule && p.station == second; });
    REQUIRE(point != points.end());
    REQUIRE(work->repair("r", Point{*point}).fault.en.empty());
    REQUIRE(work->show_map(second));
    CHECK(work->plan().begin == simple);
    CHECK(work->plan().begin == own_begin(work->plan()));
    CHECK(work->plan().end == own_end(work->plan()));
    REQUIRE(work->undo());
    CHECK(bytes(work->document()) == before);
}

TEST_CASE("rules: a count gets a name the player sees, a largest number and a bar (#2927)", "[editor][rules]") {
    for (const std::string_view name : {"counter", "add"}) {
        INFO(name);
        const auto work = rich_work();
        const bool asks = name == "counter";
        const Form& form = asks ? *condition_form(name) : *effect_form(name);
        const std::string before = bytes(work->document());
        const auto did = step(*work, [&](const RuleEdit& e) { return asks ? e.add_goal(form) : e.add_event(form); });
        const Path part = asks ? Path{did.chosen[0], did.chosen[1], std::string{"when"}}
                               : Path{did.chosen[0], did.chosen[1], std::string{"then"}, std::size_t{0}};
        const Slot &show = *form.slot("show"), &most = *form.slot("max"), &bar = *form.slot("bar");
        const auto count = [&] {
            const JsonValue* v = work->document().find({std::string{"campaign.json"}, std::string{"variables"}});
            REQUIRE(v != nullptr);
            REQUIRE(v->items.size() == 1);
            return v->items[0];
        };
        const auto sentence = [&](bool german = false) { return said(rules(*work, german)[asks ? 1 : 2]); };
        CHECK(sentence().find("shown") == std::string::npos);
        step(*work, [&](const RuleEdit& e) { return e.add_field(part, show); });
        REQUIRE(count().find("show") != nullptr);
        const std::string text = count().find("show")->string;
        const JsonValue* words = work->document().find({std::string{"text/en.json"}, text});
        REQUIRE(words != nullptr);
        CHECK(words->string == "count");  // as the author calls it, until he types something else
        CHECK(sentence().find(", shown as \"count\"") != std::string::npos);
        CHECK(sentence(true).find("zu sehen als") != std::string::npos);
        playable(work->document());
        // A bar is full somewhere, so a largest number comes with it and goes only together with it.
        step(*work, [&](const RuleEdit& e) { return e.add_field(part, bar); });
        CHECK(same_json(*count().find("bar"), json("true")));
        CHECK(same_json(*count().find("max"), json("10")));
        CHECK(sentence().find("with a bar") != std::string::npos);
        playable(work->document());
        step(*work, [&](const RuleEdit& e) { return e.set_number(part, most, {}, -5); });
        CHECK(same_json(*count().find("max"), json("1")));
        step(*work, [&](const RuleEdit& e) { return e.remove_field(part, most); });
        CHECK(count().find("bar") == nullptr);
        playable(work->document());
        step(*work, [&](const RuleEdit& e) { return e.add_field(part, bar); });
        step(*work, [&](const RuleEdit& e) { return e.remove_field(part, show); });
        CHECK(count().find("bar") == nullptr);                                         // nobody would see it
        CHECK(work->document().find({std::string{"text/en.json"}, text}) == nullptr);  // and its name is gone
        playable(work->document());
        // With the last one that names the count everything of it goes.
        step(*work, [&](const RuleEdit& e) { return e.add_field(part, show); });
        step(*work, [&](const RuleEdit& e) { return e.remove(asks ? Path{did.chosen[0], did.chosen[1]} : part); });
        CHECK(bytes(work->document()).find("count.") == std::string::npos);
        while (work->document().steps() > 0 && bytes(work->document()) != before) {
            REQUIRE(work->undo());
        }
        CHECK(bytes(work->document()) == before);
    }
    // A count that is asked for more than ten gets as far.
    const auto work = rich_work();
    const Form& form = *condition_form("counter");
    const auto did = step(*work, [&](const RuleEdit& e) { return e.add_goal(form); });
    const Path part{did.chosen[0], did.chosen[1], std::string{"when"}};
    step(*work, [&](const RuleEdit& e) { return e.set_number(part, *form.slot("at_least"), {}, 50); });
    step(*work, [&](const RuleEdit& e) { return e.add_field(part, *form.slot("max")); });
    CHECK(bytes(work->document()).find("\"max\": 50") != std::string::npos);
    // Asked for elsewhere: a goal and an event wait for it, and the bar is added where the story counts.
    for (const bool goal : {true, false}) {
        INFO("asked by a goal " << goal);
        const auto other = rich_work();
        const auto asks = goal ? step(*other, [&](const RuleEdit& e) { return e.add_goal(form); })
                               : step(*other, [&](const RuleEdit& e) { return e.add_event(*effect_form("add")); });
        Path waits = part;
        if (!goal) {
            const Path when{asks.chosen[0], asks.chosen[1], std::string{"when"}};
            const auto joined = step(*other, [&](const RuleEdit& e) { return e.add_condition(when, form); });
            waits = joined.chosen;
        }
        step(*other, [&](const RuleEdit& e) { return e.set_number(waits, *form.slot("at_least"), {}, 50); });
        const auto counts = step(*other, [&](const RuleEdit& e) { return e.add_event(*effect_form("add")); });
        const Path then{counts.chosen[0], counts.chosen[1], std::string{"then"}, std::size_t{0}};
        step(*other, [&](const RuleEdit& e) { return e.add_field(then, *effect_form("add")->slot("show")); });
        step(*other, [&](const RuleEdit& e) { return e.add_field(then, *effect_form("add")->slot("bar")); });
        CHECK(bytes(other->document()).find("\"max\": 50") != std::string::npos);
    }
    CHECK(
        where_words({std::string{"campaign.json"}, std::string{"variables"}, std::size_t{0}, std::string{"show"}}).en ==
        "count");
    // The word "show" of a step in a sequence is no name of a text.
    CHECK_FALSE(names_text(json(R"({ "show": "text", "text": "a" })"), "show"));
    CHECK(names_text(json(R"({ "id": "a", "type": "counter", "show": "b" })"), "show"));
}
