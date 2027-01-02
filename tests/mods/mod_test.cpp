// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading a mod (#158): the numbers with their limits, every sentence once, and the order of several. No game data.
#include "openmoo2/mods/mod.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../formats/flac_builder.hpp"
#include "../formats/wav_builder.hpp"
#include "../work_time.hpp"
#include "mod_support.hpp"
#include "openmoo2/core/rule_changes.hpp"
#include "openmoo2/mods/order.hpp"

using namespace openmoo2;
using test::mod_files;

namespace {

// The first mistake, "" = none. Every sentence has its German.
std::string mistake(const mods::ReadMod& read, Language language = Language::english) {
    for (const package::Problem& p : read.problems) {
        CHECK_FALSE(p.text.de.empty());
    }
    const auto found = std::ranges::find(read.problems, false, &package::Problem::warning);
    CHECK((read.mod == nullptr) == (found != read.problems.end()));
    return found == read.problems.end() ? std::string{} : found->sentence(language);
}
bool says(const std::string& text, std::string_view part) {
    INFO(text);
    return text.find(part) != std::string::npos;
}
std::string of_numbers(const std::string& set) {
    return mistake(test::read_mod(mod_files("test.numbers", set)));
}

std::shared_ptr<const mods::Mod> mod(const std::string& id, const std::string& set = {}, const std::string& more = {},
                                     const std::string& version = "1.0.0", const std::string& head = {}) {
    const auto read = test::read_mod(mod_files(id, set, more, version, head));
    INFO(id << ": " << (read.problems.empty() ? std::string{} : read.problems.front().sentence(Language::english)));
    REQUIRE(read.mod);
    return read.mod;
}
using Wish = std::vector<std::shared_ptr<const mods::Mod>>;
std::vector<std::string> ids(const Wish& wish, const mods::LoadOrder& order) {
    std::vector<std::string> out;
    for (const std::size_t i : order.order) {
        out.push_back(wish[i]->head.id);
    }
    return out;
}

// A mod of which only what the order looks at is there, for the many cases below (#2957). Its title is "T:<id>".
struct Made {
    std::string id{};
    std::vector<std::string> replaces{}, needs{}, not_with{}, after{};
    std::string sha256{};    // of its file
    std::string need_sha{};  // of the first need, empty = any file
};
std::shared_ptr<const mods::Mod> made(const Made& m) {
    auto out = std::make_shared<mods::Mod>();
    out->head.id = m.id;
    out->head.version = package::PackageVersion{{1, 0, 0}};
    out->head.title = "T:" + m.id;
    for (const std::string& id : m.needs) {
        out->head.needs_mods.push_back({.id = id, .version = package::PackageVersion{{1, 0, 0}}});
    }
    if (!m.need_sha.empty() && !out->head.needs_mods.empty()) {
        out->head.needs_mods.front().sha256 = m.need_sha;
    }
    out->replaces = m.replaces;
    for (const std::string& id : m.not_with) {
        out->not_with.push_back({.id = id});
    }
    out->after = m.after;
    out->sha256 = m.sha256;
    return out;
}
Wish made_all(const std::vector<Made>& list) {
    Wish out;
    for (const Made& m : list) {
        out.push_back(made(m));
    }
    return out;
}
// The ids that count, sorted.
std::vector<std::string> counting(const std::vector<Made>& list) {
    const Wish wish = made_all(list);
    auto out = ids(wish, mods::load_order(wish));
    std::ranges::sort(out);
    return out;
}
// Why the mod with this id is left out, "" = it is not.
std::string why_out(const std::vector<Made>& list, std::string_view id, Language language = Language::english) {
    const Wish wish = made_all(list);
    for (const mods::LeftOut& l : mods::load_order(wish).left_out) {
        if (wish[l.mod]->head.id == id) {
            return l.why.in(language);
        }
    }
    return {};
}
// The ids whose place mod i takes, worked out the plain way: what it names, and what those that are on name.
std::set<std::string> plain_places(const Wish& wish, std::size_t i) {
    std::set<std::string> out(wish[i]->replaces.begin(), wish[i]->replaces.end());
    for (std::size_t before = 0; before != out.size();) {
        before = out.size();
        std::set<std::string> seen;  // of two files of one id the upper one speaks
        for (const auto& m : wish) {
            if (seen.insert(m->head.id).second && out.contains(m->head.id)) {
                out.insert(m->replaces.begin(), m->replaces.end());
            }
        }
    }
    return out;
}
}  // namespace

TEST_CASE("weapon mods: shipped battle defaults preserve older rule hashes", "[mods][rules][weapon-mods]") {
    const RuleFile& base = *test::shipped_rules().numbers;
    RuleFile old = base;
    for (const auto& entry : battle_rule_defaults::rows) {
        REQUIRE(old.tables.erase(std::string{entry.name}) == 1);
    }
    CHECK(rule_set_hash(old) == rule_set_hash(base));
    const auto legacy = content::game_rules_of(old);
    REQUIRE(legacy);
    CHECK(legacy->combat == test::shipped_rules().combat);
    CHECK(legacy->design.rack_shots == test::shipped_rules().design.rack_shots);
    const auto changed = with_rule_changes(base, std::array{std::string{"design.rack_shots 0 1 13"}});
    REQUIRE(changed);
    CHECK(rule_set_hash(*changed) != rule_set_hash(old));
}

TEST_CASE("review 3028: a boarding shuttle may make exactly one attempt", "[mods][rules]") {
    const auto read = test::read_mod(mod_files("test.boarding", R"("combat.fighter_shots.0": 2)"));
    CHECK(says(mistake(read), "\"combat.fighter_shots.0\" must be 1, not 2"));
    CHECK(says(mistake(read, Language::german), "\"combat.fighter_shots.0\" muss 1 sein, nicht 2"));
    CHECK(of_numbers(R"("combat.fighter_shots.0": 1, "combat.fighter_shots.1": 3)").empty());

    const auto changed =
        with_rule_changes(*test::shipped_rules().numbers, std::array{std::string{"combat.fighter_shots 0 0 2"}});
    REQUIRE(changed);
    CHECK_FALSE(content::game_rules_of(*changed));
    const sim::KeptNumbers saved;
    const auto resumed = content::game_rules_of(*changed);
    REQUIRE(resumed);
    CHECK(resumed->combat.fighter_shots[0] == 1);
}

TEST_CASE("weapon mods: check names bad values and a mismatched drive pair", "[mods][rules][weapon-mods]") {
    for (const auto& row : battle_rule_defaults::rows) {
        const auto limit = test::shipped_limits().at(std::string{row.name});
        const auto key = rule_place(row.name, limit.rows, limit.cols, 0, 0);
        const auto json = std::format("\"{}\": {}", key, limit.highest + 1);
        CHECK(says(of_numbers(json), key));
    }
    const auto read = test::read_mod(mod_files("test.drive-pair", R"("movement.drive.0.1": 8)"));
    REQUIRE(read.mod);
    REQUIRE(read.problems.size() == 1);
    CHECK(says(read.problems.front().sentence(Language::english), "design.drive.1.25"));
    CHECK(says(read.problems.front().sentence(Language::german), "design.drive.1.25"));
}

TEST_CASE("mods: every table the program reads has limits, and every number can be named", "[mods][rules]") {
    const RuleFile& base = *test::shipped_rules().numbers;
    const sim::RuleLimits& limits = test::shipped_limits();
    REQUIRE(base.tables.size() > 300);
    for (const auto& [name, table] : base.tables) {
        INFO(name);
        const auto limit = limits.find(name);
        REQUIRE(limit != limits.end());
        CHECK(limit->second.rows == table.rows);
        CHECK(limit->second.cols == table.cols);
        CHECK(std::ranges::all_of(
            table.values, [&](std::int32_t v) { return v >= limit->second.lowest && v <= limit->second.highest; }));
    }
    CHECK(limits.size() == base.tables.size());
}

TEST_CASE("mods: numbers by name and place", "[mods][rules]") {
    const auto read = test::read_mod(
        mod_files("test.places", R"("economy.building_cost.7": 45, "design.hull.2.0": 300, "council.interval": 20)"));
    CHECK(mistake(read).empty());
    REQUIRE(read.mod);
    const mods::Mod& m = *read.mod;
    REQUIRE(m.numbers.size() == 3);
    CHECK(m.tables == 3);
    CHECK(m.numbers[0].table == "council.interval");
    CHECK(m.numbers[1].table == "design.hull");
    CHECK(m.numbers[1].row == 2);
    CHECK(m.numbers[1].col == 0);
    CHECK(m.numbers[2].table == "economy.building_cost");
    CHECK(m.numbers[2].col == 7);
    CHECK(m.title("de") == "Titel von test.places");
    CHECK(m.title("fr") == "Title of test.places");
    CHECK(m.sha256.size() == 64);
    CHECK(m.content.size() == 64);
    CHECK(m.content != m.sha256);
    // The number of the content is that of what is used, whatever the archive looks like.
    auto files = mod_files("test.places", R"("council.interval": 20)");
    const auto before = test::read_mod(files);
    files.emplace_back("readme.txt", "hello");
    const auto after = test::read_mod(files);
    REQUIRE(before.mod);
    REQUIRE(after.mod);
    CHECK(before.mod->content == after.mod->content);
    CHECK(before.mod->sha256 != after.mod->sha256);
}

TEST_CASE("mods: a wrong number is told with file, line and what is allowed", "[mods][rules]") {
    CHECK(says(of_numbers(R"("economy.building_costs.7": 45)"), "rules/numbers.json, line 1: there is no rule"));
    CHECK(says(of_numbers(R"("economy.building_cost.49": 45)"), "economy.building_cost.0 to economy.building_cost.48"));
    CHECK(says(of_numbers(R"("economy.building_cost": 45)"), "no place of this table"));
    CHECK(says(of_numbers(R"("economy.building_cost.0.7": 45)"), "no place of this table"));
    CHECK(says(of_numbers(R"("economy.building_cost.07": 45)"), "there is no rule"));
    CHECK(says(of_numbers(R"("council.interval.0": 45)"), "no place of this table"));
    CHECK(says(of_numbers(R"("design.hull.2": 45)"), "design.hull.0.0 to design.hull.8.8"));
    CHECK(says(of_numbers(R"("economy.building_cost.7": 30001)"), "a whole number from 0 to 30000, not 30001"));
    CHECK(says(of_numbers(R"("economy.building_cost.7": 1.5)"), "a whole number"));
    CHECK(says(of_numbers(R"("economy.building_cost.7": "45")"), "a whole number"));
    CHECK(says(of_numbers(R"("economy.building_cost.7": 99999999999999)"), "a whole number"));
    CHECK(says(of_numbers(R"("economy.building_cost.7": 1, "economy.building_cost.7": 2)"), "for the second time"));
    CHECK(says(of_numbers(R"("../../x": 1)"), "there is no rule"));
    // The same number in two files.
    auto files = mod_files("test.twice", R"("council.interval": 20)");
    files.emplace_back("rules/second.json", R"({"set": {"council.interval": 21}})");
    CHECK(says(mistake(test::read_mod(files)), "stands in rules/numbers.json too"));
    // One wrong number, and nothing of the mod is used.
    CHECK_FALSE(test::read_mod(mod_files("test.half", R"("council.interval": 20, "council.nothing": 1)")).mod);
    CHECK(says(mistake(test::read_mod(mod_files("test.de", R"("council.nothing": 1)")), Language::german),
               "Zeile 1: eine Regel"));
}

TEST_CASE("mods: what is wrong with the other files", "[mods]") {
    const auto changed = [](const std::string& name, const std::string& text) {
        auto files = mod_files("test.files", R"("council.interval": 20)");
        const auto at = std::ranges::find(files, name, &std::pair<std::string, std::string>::first);
        if (at == files.end()) {
            files.emplace_back(name, text);
        } else {
            at->second = text;
        }
        return test::read_mod(files);
    };
    CHECK(says(mistake(changed("mod.json", "{")), "is still open"));
    CHECK(says(mistake(changed("mod.json", R"({"format": "openmoo2-campaign", "format_version": "1.0"})")),
               "\"format\" must be"));
    CHECK(says(mistake(changed("text/en.json", "{}")), "the text \"title\" is missing"));
    CHECK(says(mistake(changed("text/en.json", R"({"title": "a\nb"})")), "one line"));
    CHECK(says(mistake(changed("rules/numbers.json", "[]")), "one object"));
    CHECK(says(mistake(changed("rules/numbers.json", "{}")), "\"set\" is missing"));
    CHECK(says(mistake(changed("rules/numbers.json", R"({"set": {}, "add": {}})")), "there is no \"add\""));
    CHECK(says(mistake(changed("scripts/main.lua", "x")), "are script/main.lua and script/window.lua"));
    CHECK(says(mistake(changed("save.omsave", "x")), "does not belong"));
    // A language nobody named, and what a later version can use, are only told.
    for (const char* name : {"text/fr.json", "sounds/33.wav", "names/fr.json", "pictures/buffer0/1-2.png"}) {
        const auto read = changed(name, "{}");
        INFO(name);
        CHECK(read.mod);
        CHECK(read.problems.size() == 1);
    }
    CHECK(changed("sounds/33.wav", "x").mod->sounds.empty());
    CHECK(says(changed("sounds/33.wav", "x").problems.front().sentence(Language::english),
               "the game has no sound of this name"));
    CHECK(says(changed("music/click.wav", "x").problems.front().sentence(Language::english),
               "the game has no music of this name"));
    // One of a known name must be playable, or nothing of the mod counts.
    const auto text = [](const std::vector<std::uint8_t>& bytes) { return std::string{bytes.begin(), bytes.end()}; };
    CHECK(says(mistake(changed("sounds/click.wav", "x")), "sounds/click.wav: the content is no WAV, FLAC or OGG file"));
    CHECK(says(mistake(changed("sounds/click.wav", text(test::wav({.bits = 24})))), "24 bit, 1 channels, 22050 Hz"));
    CHECK(says(mistake(changed("music/map-1.wav", text(test::wav({})))), "at least one second"));
    const auto with_sound = changed("sounds/click.wav", text(test::wav({.rate = 44100, .channels = 2})));
    REQUIRE(with_sound.mod);
    CHECK(with_sound.problems.empty());
    REQUIRE(with_sound.mod->sounds.size() == 1);
    CHECK(with_sound.mod->sounds[0].place->name == "click");
    CHECK(with_sound.mod->sounds[0].shape.rate == 44100);
    // It is no part of the rules, so the number that a save keeps stays the same.
    CHECK(with_sound.mod->content == changed("readme.txt", "x").mod->content);
    CHECK(says(mistake(test::read_mod(mod_files("test.new", "", {}, "1.0.0", R"("needs_game": "99.0.0")"))),
               "this mod needs OpenMOO2 99.0.0"));
    CHECK(says(mistake(test::read_mod(mod_files("test.self", "", R"("after": ["test.self"])"))),
               "the id of another mod"));
}

TEST_CASE("mods: one of two numbers with the same meaning is told", "[mods][rules]") {
    const auto warnings = [](const std::string& set) {
        const auto read = test::read_mod(mod_files("test.pairs", set));
        CHECK(read.mod);
        return read.problems.size();
    };
    CHECK(warnings(R"("combat.weapons.1.4": 9)") == 1);
    CHECK(warnings(R"("design.weapon.1.5": 9)") == 1);
    CHECK(warnings(R"("combat.weapons.1.4": 9, "design.weapon.1.5": 9)") == 0);
    CHECK(warnings(R"("combat.weapons.1.4": 9, "design.weapon.1.5": 8)") == 2);
    CHECK(warnings(R"("movement.drive.0.1": 3)") == 1);
    CHECK(warnings(R"("movement.drive.0.1": 3, "design.drive.1.25": 3)") == 0);
    CHECK(warnings(R"("economy.climate_food.4": 3)") == 2);  // two others have it
    CHECK(warnings(R"("economy.building_cost.7": 45)") == 0);
}

TEST_CASE("mods: the later mod wins, number by number", "[mods][rules]") {
    const Wish wish{mod("a.one", R"("council.interval": 20, "economy.building_cost.7": 45)"),
                    mod("a.two", R"("council.interval": 30, "economy.building_cost.8": 46)"),
                    mod("a.three", R"("economy.building_cost.8": 46)")};
    const RuleFile& base = *test::shipped_rules().numbers;
    const auto order = mods::load_order(wish);
    CHECK(ids(wish, order) == std::vector<std::string>{"a.one", "a.two", "a.three"});
    CHECK(order.left_out.empty());
    const auto changed = mods::apply_mods(base, wish, order.order, test::shipped_limits());
    CHECK(changed.numbers.find("council.interval")->at(0, 0) == 30);
    CHECK(changed.numbers.find("economy.building_cost")->at(0, 7) == 45);
    CHECK(changed.numbers.find("economy.building_cost")->at(0, 8) == 46);
    REQUIRE(changed.contests.size() == 1);  // the same value is no contest
    CHECK(changed.contests[0].place == "council.interval");
    CHECK(changed.contests[0].loser == 0);
    CHECK(changed.contests[0].winner == 1);
    CHECK(rule_set_hash(mods::apply_mods(base, wish, {}, test::shipped_limits()).numbers) == rule_set_hash(base));
}

TEST_CASE("mods: needs, hints and the player's order", "[mods]") {
    const auto needs = [](const std::string& id, const std::string& version) {
        return R"("needs_mods": [{"id": ")" + id + R"(", "version": ")" + version + R"("}])";
    };
    // What another one needs comes first, wherever the player has put it; a hint does the same.
    Wish wish{mod("t.a", "", "", "1.0.0", needs("t.c", "1.0.0")), mod("t.b", "", R"("after": ["t.d", "t.none"])"),
              mod("t.c"), mod("t.d")};
    auto order = mods::load_order(wish);
    CHECK(order.left_out.empty());
    CHECK(ids(wish, order) == std::vector<std::string>{"t.c", "t.a", "t.d", "t.b"});
    // Too old, of another first number, missing, exactly another file; and who needs one of those.
    wish = {mod("t.old", "", "", "1.1.0"), mod("t.a", "", "", "1.0.0", needs("t.old", "1.2.0")),
            mod("t.b", "", "", "1.0.0", needs("t.a", "1.0.0")), mod("t.c", "", "", "1.0.0", needs("t.none", "1.0.0")),
            mod("t.d", "", "", "1.0.0",
                R"("needs_mods": [{"id": "t.old", "version": "1.0.0", "sha256": ")" + std::string(64, 'a') + "\"}]")};
    order = mods::load_order(wish);
    CHECK(ids(wish, order) == std::vector<std::string>{"t.old"});
    CHECK(order.left_out.size() == 4);
    // Hints in a circle are no harm, needs in a circle leave their mods out, and whoever needs those.
    wish = {mod("t.a", "", R"("after": ["t.b"])"), mod("t.b", "", R"("after": ["t.a"])")};
    CHECK(ids(wish, mods::load_order(wish)) == std::vector<std::string>{"t.a", "t.b"});
    wish = {mod("t.a", "", "", "1.0.0", needs("t.b", "1.0.0")), mod("t.b", "", "", "1.0.0", needs("t.a", "1.0.0")),
            mod("t.c", "", "", "1.0.0", needs("t.b", "1.0.0")), mod("t.d")};
    order = mods::load_order(wish);
    CHECK(ids(wish, order) == std::vector<std::string>{"t.d"});
    REQUIRE(order.left_out.size() == 3);
    CHECK(says(order.left_out[0].why.en, "t.a > t.b > t.a"));
}

TEST_CASE("mods: a mod takes the place of older ones (#2957)", "[mods][replaces]") {
    using Ids = std::vector<std::string>;
    const Made old{.id = "t.old"}, young{.id = "t.new", .replaces = {"t.old"}};
    // In either order only the new one counts, and the old one is told why.
    CHECK(counting({old, young}) == Ids{"t.new"});
    CHECK(counting({young, old}) == Ids{"t.new"});
    CHECK(why_out({old, young}, "t.old") == "T:t.new takes its place");
    CHECK(why_out({old, young}, "t.old", Language::german) == "T:t.new tritt an seine Stelle");
    CHECK(counting({old}) == Ids{"t.old"});  // alone it counts as ever
    CHECK(counting({young}) == Ids{"t.new"});
    // The new one falls out for another reason: the old one counts again.
    const Made broken{.id = "t.new", .replaces = {"t.old"}, .needs = {"t.none"}};
    CHECK(counting({old, broken}) == Ids{"t.old"});
    CHECK(says(why_out({old, broken}, "t.new"), "t.none"));
    CHECK(counting({old, {.id = "t.new", .replaces = {"t.old"}, .not_with = {"t.z"}}, {.id = "t.z"}}) ==
          Ids{"t.old", "t.z"});
    // What else the old one has against it says nothing any more.
    CHECK(why_out({{.id = "t.old", .needs = {"t.none"}}, young}, "t.old") == "T:t.new takes its place");
    CHECK(counting({{.id = "t.old", .not_with = {"t.z"}}, young, {.id = "t.z"}}) == Ids{"t.new", "t.z"});
    // Through a chain: C does not come back through A, whether B itself could count or not.
    const Made a{.id = "t.a", .replaces = {"t.b"}}, b{.id = "t.b", .replaces = {"t.c"}}, c{.id = "t.c"};
    CHECK(counting({c, b, a}) == Ids{"t.a"});
    CHECK(counting({c, {.id = "t.b", .replaces = {"t.c"}, .needs = {"t.none"}}, a}) == Ids{"t.a"});
    CHECK(why_out({c, b, a}, "t.c") == "T:t.a takes its place");
    CHECK(counting({c, b, {.id = "t.a", .replaces = {"t.b"}, .needs = {"t.none"}}}) == Ids{"t.b"});
    CHECK(counting({c, a}) == Ids{"t.a", "t.c"});  // B is not switched on: nobody has said that A takes C's place
    // What needs the old one is content with the new one, which comes before it; an exact file is only itself.
    const Made needy{.id = "t.needy", .needs = {"t.old"}};
    const Wish wish = made_all({needy, old, young});
    CHECK(ids(wish, mods::load_order(wish)) == Ids{"t.new", "t.needy"});
    const std::string digits(64, 'a');
    const std::vector<Made> exact{
        {.id = "t.needy", .needs = {"t.old"}, .need_sha = digits}, {.id = "t.old", .sha256 = digits}, young};
    CHECK(counting(exact) == Ids{"t.new"});
    CHECK(says(why_out(exact, "t.needy"), "exactly the file aaaaaaaaaaaaaaaa of the mod t.old, in whose place"));
    CHECK(says(why_out(exact, "t.needy", Language::german), "an dessen Stelle T:t.new steht"));
    // A hint for the order and "does not go together" that name the old one hold for the new one.
    const Wish hinted = made_all({{.id = "t.later", .after = {"t.old"}}, young});
    CHECK(ids(hinted, mods::load_order(hinted)) == Ids{"t.new", "t.later"});
    CHECK(counting({{.id = "t.z", .not_with = {"t.old"}}, young}) == Ids{"t.new"});
    CHECK(counting({young, {.id = "t.z", .not_with = {"t.old"}}}) == Ids{"t.new"});
    // Both say so about each other: the upper one stays, as ever.
    const Made shy{.id = "t.new", .replaces = {"t.old"}, .not_with = {"t.z"}};
    CHECK(counting({{.id = "t.z", .not_with = {"t.old"}}, shy}) == Ids{"t.z"});
    CHECK(counting({shy, {.id = "t.z", .not_with = {"t.old"}}}) == Ids{"t.new"});
    // Two mods that take each other's place are out, and so is every one of a longer circle; one from outside counts.
    const Made x{.id = "t.x", .replaces = {"t.y"}}, y{.id = "t.y", .replaces = {"t.x"}};
    CHECK(counting({x, y}).empty());
    CHECK(why_out({x, y}, "t.x") == "these mods take each other's place in a circle: t.x, t.y");
    CHECK(why_out({x, y}, "t.y", Language::german) == "diese Mods treten im Kreis an die Stelle voneinander: t.x, t.y");
    const std::vector<Made> three{
        {.id = "t.a", .replaces = {"t.b"}}, {.id = "t.b", .replaces = {"t.c"}}, {.id = "t.c", .replaces = {"t.a"}}};
    CHECK(counting(three).empty());
    CHECK(says(why_out(three, "t.b"), "t.a, t.b, t.c"));
    CHECK(counting({x, y, {.id = "t.z", .replaces = {"t.x"}}}) == Ids{"t.z"});
    // A need of what it takes the place of through another one is met by the mod itself.
    CHECK(counting({{.id = "t.a", .replaces = {"t.b"}, .needs = {"t.c"}}, b}) == Ids{"t.a"});
    // Needs that only close a circle because of the new one: it goes, and the old one serves again.
    const std::vector<Made> round{
        {.id = "t.new", .replaces = {"t.old"}, .needs = {"t.k"}}, {.id = "t.k", .needs = {"t.old"}}, old};
    CHECK(counting(round) == Ids{"t.k", "t.old"});
    CHECK(says(why_out(round, "t.new"), "in a circle"));
    // The new one needs something that needs exactly the old file: it cannot take that place.
    const std::vector<Made> held{{.id = "t.new", .replaces = {"t.old"}, .needs = {"t.k"}},
                                 {.id = "t.k", .needs = {"t.old"}, .need_sha = digits},
                                 {.id = "t.old", .sha256 = digits}};
    CHECK(counting(held) == Ids{"t.k", "t.old"});
    CHECK(why_out(held, "t.new") == "it takes the place of T:t.old, but cannot count without that mod");
    CHECK(says(why_out(held, "t.new", Language::german), "kommt aber ohne diesen Mod nicht aus"));
    // A mod that needs itself is a circle as before.
    CHECK(says(why_out({{.id = "t.a", .needs = {"t.a"}}}, "t.a"), "in a circle: t.a > t.a"));
    // Both with the same title: the id tells them apart.
    auto first = made_all({old, young});
    auto same = std::make_shared<mods::Mod>(*first[1]);
    same->head.title = first[0]->head.title;
    first[1] = same;
    CHECK(mods::load_order(first).left_out.at(0).why.en == "T:t.old (t.new) takes its place");
}

// Every state of three mods: which of the others each one takes the place of, which one cannot count for another
// reason, which are switched on and in which order, against the plain rule: of those that can count, one counts unless
// another of them takes its place.
TEST_CASE("mods: three that take each other's place, in every state (#2957)", "[mods][replaces]") {
    const std::array<std::string, 3> name{"t.a", "t.b", "t.c"};
    std::size_t faults = 0, states = 0;
    for (unsigned takes = 0; takes < 64; ++takes) {
        for (unsigned broken = 0; broken < 8; ++broken) {
            std::array<std::shared_ptr<const mods::Mod>, 3> mod_of;
            for (std::size_t i = 0; i < 3; ++i) {
                Made m{.id = name[i]};
                for (std::size_t n = 0; n < 2; ++n) {
                    if ((takes >> (2 * i + n) & 1U) != 0) {
                        m.replaces.push_back(name[(i + 1 + n) % 3]);
                    }
                }
                if ((broken >> i & 1U) != 0) {
                    m.needs = {"t.none"};
                }
                mod_of[i] = made(m);
            }
            for (unsigned on = 0; on < 8; ++on) {
                std::vector<std::size_t> order;
                for (std::size_t i = 0; i < 3; ++i) {
                    if ((on >> i & 1U) != 0) {
                        order.push_back(i);
                    }
                }
                do {
                    ++states;
                    Wish wish;
                    for (const std::size_t i : order) {
                        wish.push_back(mod_of[i]);
                    }
                    const mods::LoadOrder got = mods::load_order(wish);
                    const auto places = [&](std::size_t k) { return plain_places(wish, k); };
                    const auto circle = [&](std::size_t k) { return places(k).contains(wish[k]->head.id); };
                    const auto fit = [&](std::size_t k) { return !circle(k) && wish[k]->head.needs_mods.empty(); };
                    // The first mod that counts and takes the place of k.
                    const auto taker = [&](std::size_t k) -> std::optional<std::size_t> {
                        for (std::size_t j = 0; j < wish.size(); ++j) {
                            bool counts = fit(j);
                            for (std::size_t x = 0; x < wish.size(); ++x) {
                                counts = counts && !(fit(x) && places(x).contains(wish[j]->head.id));
                            }
                            if (counts && places(j).contains(wish[k]->head.id)) {
                                return j;
                            }
                        }
                        return std::nullopt;
                    };
                    bool good = got.order.size() + got.left_out.size() == wish.size();
                    for (std::size_t k = 0; k < wish.size(); ++k) {
                        const bool counts = std::ranges::find(got.order, k) != got.order.end();
                        good = good && counts == (fit(k) && !taker(k));
                    }
                    for (const mods::LeftOut& l : got.left_out) {
                        const auto by = taker(l.mod);
                        good = good && (by              ? l.why.en == wish[*by]->head.title + " takes its place"
                                        : circle(l.mod) ? l.why.en.find("in a circle") != std::string::npos
                                                        : l.why.en.find("t.none") != std::string::npos);
                    }
                    faults += good ? std::size_t{0} : std::size_t{1};
                } while (std::ranges::next_permutation(order).found);
            }
        }
    }
    CHECK(states == 64U * 8U * 16U);
    CHECK(faults == 0);
}

// Sets made by dice of five mods with every kind of word about each other. What must always hold: nobody counts beside
// a mod that takes its place, a place is only given up to a mod that counts, every need of a counting mod is met before
// it, and no two counting mods say that they do not go together.
TEST_CASE("mods: any words of several mods about each other leave a sound order (#2957)", "[mods][replaces]") {
    std::mt19937 dice{2957};
    const auto up_to = [&dice](std::size_t n) { return static_cast<std::size_t>(dice() % n); };
    const std::array<std::string, 6> name{"t.a", "t.b", "t.c", "t.d", "t.e", "t.f"};
    std::size_t faults = 0, taken = 0;
    std::string first_fault;
    for (int game = 0; game < 20'000; ++game) {
        std::vector<Made> list(2 + up_to(5));
        std::string told;
        for (std::size_t i = 0; i < list.size(); ++i) {
            Made& m = list[i];
            m.id = name[up_to(6)];
            m.sha256 = std::string(64, static_cast<char>('a' + i));
            const auto some = [&](std::vector<std::string>& out, std::size_t most) {
                for (std::size_t n = up_to(most + 1); n > 0; --n) {
                    if (const std::string& id = name[up_to(6)]; id != m.id) {
                        out.push_back(id);
                    }
                }
            };
            some(m.replaces, up_to(2) == 0 ? 2 : 0);
            some(m.needs, up_to(3) == 0 ? 2 : 0);
            some(m.not_with, up_to(3) == 0 ? 2 : 0);
            some(m.after, 1);
            std::erase_if(
                m.needs, [&m](const std::string& id) { return std::ranges::find(m.replaces, id) != m.replaces.end(); });
            if (!m.needs.empty() && up_to(4) == 0) {
                m.need_sha = std::string(64, static_cast<char>('a' + up_to(6)));
            }
            told += std::format("{} r:", m.id);
            for (const auto* words : {&m.replaces, &m.needs, &m.not_with}) {
                for (const std::string& id : *words) {
                    told += id.substr(2);
                }
                told += " ";
            }
            told += m.need_sha.substr(0, 1) + "; ";
        }
        const Wish wish = made_all(list);
        const mods::LoadOrder got = mods::load_order(wish);
        std::vector<bool> counts(wish.size(), false);
        for (const std::size_t i : got.order) {
            counts[i] = true;
        }
        const auto stands = [&](std::size_t k, const std::string& id) { return plain_places(wish, k).contains(id); };
        bool good = got.order.size() + got.left_out.size() == wish.size();
        for (std::size_t p = 0; p < got.order.size(); ++p) {
            const mods::Mod& m = *wish[got.order[p]];
            for (std::size_t q = 0; q < got.order.size(); ++q) {
                const std::size_t k = got.order[q];
                if (q == p) {
                    continue;
                }
                good = good && wish[k]->head.id != m.head.id && !stands(got.order[p], wish[k]->head.id);
                for (const mods::NotWith& n : m.not_with) {
                    good = good && n.id != wish[k]->head.id && !stands(k, n.id);
                }
            }
            for (const package::Need& n : m.head.needs_mods) {
                bool met = n.sha256.empty() && stands(got.order[p], n.id);
                for (std::size_t q = 0; q < p; ++q) {
                    const std::size_t k = got.order[q];
                    met = met || (n.sha256.empty() && stands(k, n.id)) ||
                          (wish[k]->head.id == n.id && (n.sha256.empty() || wish[k]->sha256 == n.sha256));
                }
                good = good && met;
            }
        }
        for (const mods::LeftOut& l : got.left_out) {
            bool taker = false;
            for (const std::size_t k : got.order) {
                taker = taker || stands(k, wish[l.mod]->head.id);
            }
            good = good && !counts[l.mod] && taker == l.why.en.ends_with(" takes its place");
            taken += taker ? std::size_t{1} : std::size_t{0};
        }
        if (!good) {
            ++faults;
            first_fault = first_fault.empty() ? told : first_fault;
        }
    }
    INFO(first_fault);
    CHECK(faults == 0);
    CHECK(taken > 2000);  // the dice do make the case that is tried
}

TEST_CASE("mods: what is wrong with \"replaces\" (#2957)", "[mods][replaces]") {
    const auto read = [](const std::string& more, const std::string& head = {}) {
        return test::read_mod(mod_files("test.new", "", more, "1.0.0", head));
    };
    const auto both = [](const mods::ReadMod& r, std::string_view en, std::string_view de) {
        CHECK(says(mistake(r), en));
        CHECK(says(mistake(r, Language::german), de));
        CHECK(says(mistake(r), "mod.json"));  // with its file
    };
    const auto good = read(R"("replaces": ["test.old", "test.older"])");
    REQUIRE(good.mod);
    CHECK(good.mod->replaces == std::vector<std::string>{"test.old", "test.older"});
    CHECK(good.problems.empty());
    both(read(R"("replaces": ["test.new"])"), "the id of another mod", "die id eines anderen Mods");
    both(read(R"("replaces": [7])"), "the id of another mod", "die id eines anderen Mods");
    both(read(R"("replaces": ["test.old", "test.old"])"), R"("test.old" stands twice in "replaces")",
         R"("test.old" steht zweimal in "replaces")");
    both(read(R"("replaces": ["test.old"])", R"("needs_mods": [{"id": "test.old", "version": "1.0.0"}])"),
         "cannot take the place of one it needs", "den er braucht");
    const auto many = [](int n) {
        std::string list;
        for (int k = 0; k < n; ++k) {
            list += std::format("{}\"test.old{}\"", k == 0 ? "" : ", ", k);
        }
        return "\"replaces\": [" + list + "]";
    };
    CHECK(read(many(50)).mod);
    CHECK_FALSE(read(many(51)).mod);
    CHECK(says(mistake(read(many(51))), "replaces"));
}

TEST_CASE("mods: two that do not go together, and one mod twice", "[mods]") {
    const Wish wish{mod("t.a", "", R"("not_with": [{"id": "t.b", "why": "title"}])"), mod("t.b"),
                    mod("t.b", "", "", "1.1.0")};
    const auto order = mods::load_order(wish);
    CHECK(ids(wish, order) == std::vector<std::string>{"t.b"});  // the one that says so goes, the other stays
    REQUIRE(order.left_out.size() == 2);
    CHECK(order.left_out[0].mod == 2);
    CHECK(says(order.left_out[0].why.en, "version 1.0.0"));
    CHECK(order.left_out[1].mod == 0);
    CHECK(says(order.left_out[1].why.de, "verträgt sich nicht mit Titel von t.b: Titel von t.a"));

    // Both say so: the upper one of the player's order stays.
    const auto not_with = [](const std::string& id) { return R"("not_with": [{"id": ")" + id + "\"}]"; };
    Wish both{mod("t.a", "", not_with("t.b")), mod("t.b", "", not_with("t.a"))};
    CHECK(ids(both, mods::load_order(both)) == std::vector<std::string>{"t.a"});
    std::swap(both[0], both[1]);
    CHECK(ids(both, mods::load_order(both)) == std::vector<std::string>{"t.b"});
    // The upper one does not count for another reason: then the lower one does.
    both = {mod("t.a", "", R"("not_with": [{"id": "t.b"}, {"id": "t.c"}])"), mod("t.b", "", not_with("t.a")),
            mod("t.c")};
    CHECK(ids(both, mods::load_order(both)) == std::vector<std::string>{"t.b", "t.c"});
}

TEST_CASE("mods: a number that only a window shows is told, and the first date cannot be changed", "[mods]") {
    const auto warnings = [](const std::string& set) {
        const mods::ReadMod read = test::read_mod(test::mod_files("t.a", set));
        CHECK(read.mod != nullptr);
        return std::ranges::count_if(read.problems, [](const package::Problem& p) {
            return p.sentence(Language::english).find("only what the window of the leaders shows") != std::string::npos;
        });
    };
    CHECK(warnings(R"("leaders.skill.4.2": 300)") == 1);
    CHECK(warnings(R"("leaders.skill.22.2": 200)") == 0);  // it trains the crews
    CHECK(warnings(R"("leaders.skill.4.5": 1)") == 0);
    for (const char* date : {"council.start_stardate", "events.start_stardate", "newgame.start_stardate_x10"}) {
        INFO(date);
        CHECK(test::read_mod(test::mod_files("t.a", std::string{"\""} + date + "\": 36000")).mod == nullptr);
    }
}

TEST_CASE("mods: the reason for not going together is one short line", "[mods]") {
    const auto with_reason = [](const std::string& reason) {
        test::ModFiles files =
            test::mod_files("t.a", R"("council.interval": 20)", R"("not_with": [{"id": "t.b", "why": "why"}])");
        for (auto& [name, text] : files) {
            if (name.starts_with("text/")) {
                text = R"({"title": "A", "why": ")" + reason + "\"}";
            }
        }
        return test::read_mod(files).mod != nullptr;
    };
    CHECK(with_reason(std::string(200, 'x')));
    CHECK_FALSE(with_reason(std::string(201, 'x')));
    CHECK_FALSE(with_reason("one\\ntwo"));
}

TEST_CASE("mods: no armour of an empire may take away all hit points", "[mods][rules]") {
    const RuleFile& base = *test::shipped_rules().numbers;
    CHECK(content::game_rules_of(*with_rule_changes(base, std::vector<std::string>{"combat.armour_bonus 0 1 -99"})));
    const auto none =
        content::game_rules_of(*with_rule_changes(base, std::vector<std::string>{"combat.armour_bonus 0 1 -100"}));
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error().find("combat.armour_bonus") != std::string::npos);
}

TEST_CASE("mods: the example of the project is without a mistake or a warning", "[mods]") {
    const auto archive = package::Archive::open(
        mods::mod_format(), std::filesystem::path(OPENMOO2_SOURCE_DIR) / "examples" / "mods" / "busy-yards");
    REQUIRE(archive.has_value());
    const auto read = mods::read_mod(**archive, *test::shipped_rules().numbers, test::shipped_limits());
    CHECK(read.problems.empty());
    REQUIRE(read.mod);
    CHECK(read.mod->numbers.size() == 9);
    CHECK(read.mod->tables == 4);
    CHECK(read.mod->title("de") == "Fleißige Werften");
    // Every number of it changes something.
    const RuleFile& base = *test::shipped_rules().numbers;
    const auto changed = mods::apply_mods(base, {read.mod}, {0}, test::shipped_limits());
    CHECK(rule_change_lines(base, changed.numbers).size() == 9);
    CHECK(content::game_rules_of(changed.numbers).has_value());
}

TEST_CASE("mods: the example with other prices of the race picks is allowed and changes them (#1886)", "[mods]") {
    const auto archive = package::Archive::open(
        mods::mod_format(), std::filesystem::path(OPENMOO2_SOURCE_DIR) / "examples" / "mods" / "fair-picks");
    REQUIRE(archive.has_value());
    const auto read = mods::read_mod(**archive, *test::shipped_rules().numbers, test::shipped_limits());
    CHECK(read.problems.empty());
    REQUIRE(read.mod);
    CHECK(read.mod->numbers.size() == 17);
    CHECK(read.mod->tables == 3);
    CHECK(read.mod->title("de") == "Faire Picks");
    const RuleFile& base = *test::shipped_rules().numbers;
    const auto changed = mods::apply_mods(base, {read.mod}, {0}, test::shipped_limits());
    CHECK(rule_change_lines(base, changed.numbers).size() == 17);  // every number changes something
    const auto rules = content::game_rules_of(changed.numbers);
    REQUIRE(rules.has_value());
}

TEST_CASE("mods: every two tables with the same meaning are a pair (#1663)", "[mods][rules]") {
    const auto notes = [](const std::string& numbers) {
        const auto read = test::read_mod(mod_files("test.pairs", numbers));
        CHECK(read.mod);
        std::string out;
        for (const package::Problem& p : read.problems) {
            out += p.sentence(Language::english) + "\n";
        }
        return out;
    };
    struct Pair {
        const char *one, *other;
    };
    for (const Pair& pair :
         {Pair{"economy.maintenance_percent.3", "galaxy.advanced_climate_upkeep.3"},
          Pair{"newgame.skill_kind.4", "leaders.skill.4.0"}, Pair{"newgame.skill_mask.4", "leaders.skill.4.1"},
          Pair{"movement.fuel_cell.0.0", "design.fuel.1.0"}, Pair{"movement.fuel_cell.0.1", "design.fuel.1.1"},
          Pair{"combat.component.3.0", "design.special.3.19"}, Pair{"combat.component.3.1", "design.special.3.20"}}) {
        INFO(pair.one);
        const std::string one = std::string{"\""} + pair.one + "\": ", other = std::string{"\""} + pair.other + "\": ";
        // One of the two values is another one than today's.
        CHECK(says(notes(one + "1") + notes(one + "2"), pair.other));
        CHECK(says(notes(other + "1") + notes(other + "2"), pair.one));
        CHECK(notes(one + "1, " + other + "1").empty());
    }
    // The tables really hold the same numbers, or the note would be wrong.
    const RuleFile& base = *test::shipped_rules().numbers;
    const RuleTable &cells = *base.find("movement.fuel_cell"), &fuel = *base.find("design.fuel");
    const RuleTable &parts = *base.find("combat.component"), &special = *base.find("design.special");
    for (std::uint32_t r = 0; r < cells.rows; ++r) {
        CHECK((cells.at(r, 0) == fuel.at(r + 1, 0) && cells.at(r, 1) == fuel.at(r + 1, 1)));
    }
    for (std::uint32_t r = 0; r < parts.rows; ++r) {
        CHECK((parts.at(r, 0) == special.at(r, 19) && parts.at(r, 1) == special.at(r, 20)));
    }
}

// Whatever check a reader of the tables has: each column alone at the lowest and the highest value a mod may write, in
// the first and the last row. What is refused must be found in the mod, so no check can be forgotten.
TEST_CASE("mods: numbers that do not go together are found in the mod (#1658)", "[mods][rules]") {
    const RuleFile& base = *test::shipped_rules().numbers;
    const sim::RuleLimits& limits = test::shipped_limits();
    // Below it stands a mod that has nothing to do with it.
    const auto wish_of = [](const std::string& table, std::uint32_t row, std::uint32_t col, std::int32_t value) {
        const auto bad = std::make_shared<mods::Mod>();
        bad->numbers = {{.table = "council.interval", .value = 20, .file = "rules/a.json", .line = 1},
                        {.table = table, .row = row, .col = col, .value = value, .file = "rules/b.json", .line = 7}};
        const auto other = std::make_shared<mods::Mod>();
        other->numbers = {{.table = "economy.building_cost", .col = 7, .value = 45, .file = "rules/c.json", .line = 3}};
        return Wish{bad, other};
    };
    std::set<std::string> tables;
    std::size_t looked = 0;
    for (const auto& [name, limit] : limits) {
        for (const std::uint32_t row : std::set<std::uint32_t>{0, limit.rows - 1}) {
            for (std::uint32_t col = 0; col < limit.cols; ++col) {
                for (const std::int32_t value : {limit.lowest, limit.highest}) {
                    const std::string place = mods::place_name(name, limit, row, col);
                    if (value == base.find(name)->at(row, col) || place == "council.interval" ||
                        place == "economy.building_cost.7") {
                        continue;
                    }
                    ++looked;
                    RuleFile numbers = base;
                    numbers.tables.at(name).values[(std::size_t{row} * limit.cols) + col] = value;
                    const auto read = content::game_rules_of(std::move(numbers));
                    if (read) {
                        continue;
                    }
                    tables.insert(name);
                    const mods::Clash clash =
                        mods::clash_of(read.error(), wish_of(name, row, col, value), {0, 1}, limits);
                    INFO(place << " = " << value << ": " << read.error());
                    CHECK(clash.mod == std::size_t{0});
                    CHECK(clash.problem.file == "rules/b.json");
                    CHECK(clash.problem.line == 7);
                    CHECK_FALSE(says(clash.problem.text.en, ".rules:"));  // the program's own file
                }
            }
        }
    }
    INFO(looked << " numbers, refused in " << tables.size() << " tables");
    CHECK(tables.size() >= 18);
    CHECK(tables.contains("turn.invader_cost"));
    // Who only stands beside it is not blamed: the first armour may have any value.
    const Wish two{mod("test.guilty", R"("combat.armour_bonus.3": -100)"),
                   mod("test.innocent", R"("combat.armour_bonus.0": -50)")};
    const auto armour = content::game_rules_of(mods::apply_mods(base, two, {0, 1}, limits).numbers);
    REQUIRE_FALSE(armour.has_value());
    CHECK(mods::clash_of(armour.error(), two, {0, 1}, limits).mod == std::size_t{0});
    // A whole column of weights: any of them will do.
    std::string zeros;
    for (std::uint32_t r = 0; r < base.find("galaxy.climate_weights")->rows; ++r) {
        zeros += std::string{r == 0 ? "" : ",\n"} + "\"galaxy.climate_weights." + std::to_string(r) + ".1\": 0";
    }
    const Wish wish{mod("test.zeros", zeros)};
    const auto read = content::game_rules_of(mods::apply_mods(base, wish, {0}, test::shipped_limits()).numbers);
    REQUIRE_FALSE(read.has_value());
    CHECK(says(read.error(), "'galaxy.climate_weights.N.1'"));
    CHECK(mods::clash_of(read.error(), wish, {0}, test::shipped_limits()).mod == std::size_t{0});
    // Nobody's number: the sentence stays, without a line.
    const auto nobody = mods::clash_of("x.rules:3: 'council.interval': no", wish, {0}, test::shipped_limits());
    CHECK_FALSE(nobody.mod);
    CHECK(nobody.problem.line == 0);
    CHECK(says(nobody.problem.text.en, "do not go together: 'council.interval': no"));
}

TEST_CASE("mods: an empty title is a mistake, signs the game cannot show are a warning (#2001)", "[mods]") {
    const auto read = [](const std::string& en, const std::string& de) {
        test::ModFiles files = test::mod_files("t.a", R"("council.interval": 20)");
        for (auto& [name, text] : files) {
            if (name == "text/en.json") {
                text = R"({"title": ")" + en + "\"}";
            } else if (name == "text/de.json") {
                text = R"({"title": ")" + de + "\"}";
            }
        }
        return test::read_mod(files);
    };
    for (const auto& [en, de] : {std::pair{"", "Titel"}, std::pair{"Title", "   "}, std::pair{"", ""}}) {
        INFO('"' << en << "\" \"" << de << '"');
        const auto empty = read(en, de);
        CHECK_FALSE(empty.mod);
        CHECK(says(mistake(empty), "the text \"title\" is empty"));
    }
    const auto cyrillic = read("\xD0\x9C\xD0\xBE\xD0\xB4", "Sch\xC3\xB6ner Titel");
    CHECK(cyrillic.mod);
    REQUIRE(std::ranges::count_if(cyrillic.problems, [](const package::Problem& p) { return p.warning; }) == 1);
    const auto warning = std::ranges::find(cyrillic.problems, true, &package::Problem::warning);
    CHECK(warning->file == "text/en.json");
    CHECK(says(warning->sentence(Language::english), "do not have"));
}

TEST_CASE("mods: a sign that the game draws as another one is a stroke in every text of a mod (#3024)", "[mods]") {
    test::ModFiles files = test::mod_files("t.a", R"("council.interval": 20)");
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = R"({"title": "A @ B", "page": "x^y~z {1} {money} {research} {9}", "box": "[1] #2"})";
        }
    }
    for (const bool whole : {true, false}) {  // the tool and the game
        const auto read = test::read_mod(files, whole);
        REQUIRE(read.mod);
        CHECK(read.mod->title("en") == "A - B");
        CHECK(read.mod->words.find("page", "en", "en") == "x-y-z {1} {money} {research} {9}");
        CHECK(read.mod->words.find("box", "en", "en") == "[1] #2");
        const auto noted = [&read](std::string_view name, std::string_view what) {
            return std::ranges::any_of(read.problems, [&](const package::Problem& p) {
                return p.warning && p.file == "text/en.json" &&
                       p.text.en.find(std::format("\"{}\"", name)) != std::string::npos &&
                       p.text.en.find(what) != std::string::npos;
            });
        };
        CHECK(noted("title", "a stroke stands in their place: @"));
        CHECK(noted("page", "a stroke stands in their place: ^ ~"));
        CHECK(noted("box", "umlauts") == whole);  // of the other texts only the author is told
        CHECK_FALSE(noted("page", "umlauts"));    // the places that the game fills are no signs
    }
}

TEST_CASE("mods: the full stop of a reason is not doubled (#2001)", "[mods]") {
    const auto told = [](const std::string& reason) {
        test::ModFiles other = test::mod_files("t.b", "");
        test::ModFiles files = test::mod_files("t.a", "", R"("not_with": [{"id": "t.b", "why": "why"}])");
        for (auto& [name, text] : files) {
            if (name.starts_with("text/")) {
                text = R"({"title": "A", "why": ")" + reason + "\"}";
            }
        }
        const Wish wish{test::read_mod(files).mod, test::read_mod(other).mod};
        const mods::LoadOrder order = mods::load_order(wish);
        REQUIRE(order.left_out.size() == 1);
        return order.left_out[0].why.en;
    };
    CHECK(told("Both change ships.") == told("Both change ships"));
    CHECK(told("Both change ships.").ends_with("Both change ships"));
}

TEST_CASE("mods: an empty reason drops out, and a warning names the file the text stands in (#2012, #2013)", "[mods]") {
    test::ModFiles files = test::mod_files("t.a", "", R"("not_with": [{"id": "t.b", "why": "why"}])");
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = R"({"title": "A", "why": ""})";
        } else if (name == "text/de.json") {
            text = R"({"title": "A"})";
        }
    }
    const auto read = test::read_mod(files);
    REQUIRE(read.mod);
    const Wish wish{read.mod, test::read_mod(test::mod_files("t.b", "")).mod};
    const mods::LoadOrder order = mods::load_order(wish);
    REQUIRE(order.left_out.size() == 1);
    CHECK(order.left_out[0].why.en.ends_with("Title of t.b"));

    test::ModFiles only_english = test::mod_files("t.c", "");
    for (auto& [name, text] : only_english) {
        if (name == "text/en.json") {
            text = R"({"title": "\u041c\u043e\u0434"})";
        } else if (name == "text/de.json") {
            text = "{}";
        }
    }
    const auto cyrillic = test::read_mod(only_english);
    REQUIRE(cyrillic.mod);
    for (const package::Problem& p : cyrillic.problems) {
        if (p.warning) {
            CHECK(p.file != "text/de.json");
        }
    }
}

TEST_CASE("mods: the game looks at the head of a packed sound, the tool at all of it (#1883)", "[mods][own]") {
    auto files = mod_files("test.packed", "");
    const auto wav = test::wav({});
    files.emplace_back("sounds/click.wav", std::string{wav.begin(), wav.end()});
    auto bytes = test::mod_bytes(files, true);
    // One bit behind the head: the sum is wrong.
    const std::string name = "sounds/click.wav";
    const auto at = std::ranges::search(bytes, name).end() + 5000;
    *at ^= 4;
    const auto archive = package::Archive::read_bytes(mods::mod_format(), bytes, "test");
    REQUIRE(archive);
    const RuleFile& base = *test::shipped_rules().numbers;
    CHECK(mods::read_mod(**archive, base, test::shipped_limits()).mod);
    CHECK(says(mistake(mods::read_mod(**archive, base, test::shipped_limits(), true)), "sounds/click.wav: damaged"));
    // A FLAC file: the look at its head sees nothing of a damaged block, the tool goes through it.
    auto packed = test::flac({});
    packed[packed.size() / 2] ^= 1;
    files.back() = {"sounds/click.flac", std::string{packed.begin(), packed.end()}};
    const auto flac = package::Archive::read_bytes(mods::mod_format(), test::mod_bytes(files), "test");
    REQUIRE(flac);
    REQUIRE(mods::read_mod(**flac, base, test::shipped_limits()).mod);
    CHECK(says(mistake(mods::read_mod(**flac, base, test::shipped_limits(), true)),
               "sounds/click.flac: the file is damaged"));
    packed = test::flac({.says_length = false});
    files.back().second.assign(packed.begin(), packed.end());
    const auto good = package::Archive::read_bytes(mods::mod_format(), test::mod_bytes(files), "test");
    REQUIRE(good);
    const auto whole = mods::read_mod(**good, base, test::shipped_limits(), true);
    REQUIRE(whole.mod);
    CHECK(whole.mod->sounds[0].shape.kind == formats::SoundKind::flac);
    CHECK(whole.mod->sounds[0].shape.frames() == 11025);  // its head does not say it
    // Two files for one sound: nobody knows which one is meant.
    files.emplace_back("sounds/click.wav", std::string{wav.begin(), wav.end()});
    const auto both = package::Archive::read_bytes(mods::mod_format(), test::mod_bytes(files), "test");
    REQUIRE(both);
    CHECK(says(mistake(mods::read_mod(**both, base, test::shipped_limits())),
               "sounds/click.wav: sounds/click.flac is for the same sound"));
    files.pop_back();
    // An OGG file, whose length only its end tells.
    std::ifstream in(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "tests/fuzz/sound-seeds/ogg-tone-mono.seed",
                     std::ios::binary);
    files.back() = {"sounds/click.ogg", std::string{std::istreambuf_iterator<char>(in), {}}};
    const auto ogg = package::Archive::read_bytes(mods::mod_format(), test::mod_bytes(files), "test");
    REQUIRE(ogg);
    const auto tone = mods::read_mod(**ogg, base, test::shipped_limits(), true);
    REQUIRE(tone.mod);
    CHECK(tone.mod->sounds[0].shape.kind == formats::SoundKind::ogg);
    CHECK(tone.mod->sounds[0].shape.frames() == 4000);
    // A sound of 4 MiB and more is none.
    files.back().second.resize(mods::kMostSoundBytes + 1);
    CHECK_FALSE(test::read_mod(files).mod);
}

TEST_CASE("mods: every value that does not count lost against the one that does (#2157)", "[mods][rules]") {
    const RuleFile& base = *test::shipped_rules().numbers;
    const auto contests = [&base](int first, int second, int third) {
        const auto with = [](const std::string& id, int value) {
            return mod(id, "\"council.interval\": " + std::to_string(value));
        };
        const Wish wish{with("t.a", first), with("t.b", second), with("t.c", third)};
        std::vector<std::pair<std::size_t, std::size_t>> out;
        for (const mods::Contest& c : mods::apply_mods(base, wish, {0, 1, 2}, test::shipped_limits()).contests) {
            out.emplace_back(c.loser, c.winner);
        }
        return out;
    };
    using Pairs = std::vector<std::pair<std::size_t, std::size_t>>;
    CHECK(contests(20, 30, 40) == Pairs{{0, 2}, {1, 2}});
    CHECK(contests(20, 30, 20) == Pairs{{1, 2}});
    CHECK(contests(30, 30, 30) == Pairs{});
}

TEST_CASE("mods: no mod is left out because of one that does not count either (#2157)", "[mods]") {
    const auto not_with = [](const std::string& id) { return R"("not_with": [{"id": ")" + id + "\"}]"; };
    const auto counting = [](const Wish& wish) {
        auto out = ids(wish, mods::load_order(wish));
        std::ranges::sort(out);
        return out;
    };
    using Ids = std::vector<std::string>;
    // A not with B, B not with C: B is out, so nothing stands against A, in whatever order.
    Wish chain{mod("t.a", "", not_with("t.b")), mod("t.b", "", not_with("t.c")), mod("t.c")};
    std::vector<std::size_t> order{0, 1, 2};
    do {
        const Wish wish{chain[order[0]], chain[order[1]], chain[order[2]]};
        CHECK(counting(wish) == Ids{"t.a", "t.c"});
    } while (std::ranges::next_permutation(order).found);
    // The one in the way falls because something it needs gives way.
    const Wish needy{mod("t.a", "", not_with("t.k")),
                     mod("t.k", "", "", "1.0.0", R"("needs_mods": [{"id": "t.n", "version": "1.0.0"}])"),
                     mod("t.n", "", not_with("t.c")), mod("t.c")};
    CHECK(counting(needy) == Ids{"t.a", "t.c"});
    // In a circle the upper one stays; in one of four, every second one.
    const Wish circle{mod("t.a", "", not_with("t.b")), mod("t.b", "", not_with("t.c")),
                      mod("t.c", "", not_with("t.a"))};
    CHECK(counting(circle) == Ids{"t.a"});
    const Wish four{mod("t.a", "", not_with("t.b")), mod("t.b", "", not_with("t.c")), mod("t.c", "", not_with("t.d")),
                    mod("t.d", "", not_with("t.a"))};
    CHECK(counting(four) == Ids{"t.a", "t.c"});
    // One that needs the mod it is against, through that mod, does not run for ever.
    const Wish itself{mod("t.a", "", not_with("t.k")),
                      mod("t.k", "", "", "1.0.0", R"("needs_mods": [{"id": "t.a", "version": "1.0.0"}])")};
    CHECK(counting(itself) == Ids{"t.a"});
    const auto told = mods::load_order(itself);  // the one that is left out is named in the circle
    REQUIRE(told.left_out.size() == 1);
    CHECK(says(told.left_out[0].why.en, "in a circle: t.a > t.k > t.a"));
}

// Every number of a pair of tables looked through all numbers of the mod: a mod with as many as are allowed took many
// times as long as eleven small ones with as many together.
TEST_CASE("mod: many numbers do not make it slow", "[mods]") {
    const auto files = [](int parts) {  // each part has the same places, so most are told as written twice
        test::ModFiles out = mod_files("test.many", "");
        for (int part = 0; part < parts; ++part) {
            std::string set;
            for (int row = 1; row < 46; ++row) {
                set += std::format("{}\"combat.weapons.{}.4\": {}", row == 1 ? "" : ", ", row, 200);
            }
            out.emplace_back(std::format("rules/part{}.json", part), "{\"set\": {" + set + "}}");
        }
        return out;
    };
    constexpr int kSmall = 11;
    const auto few = files(40), many = files(40 * kSmall);  // 45 numbers in each: 19,800 of 20,000
    (void)test::read_mod(few);                              // the tables are read once
    double less = 1e9, more = 1e9;
    for (int n = 0; n < 3; ++n) {
        less = std::min(less, test::worked_seconds_of([&] {
                            for (int k = 0; k < kSmall; ++k) {
                                (void)test::read_mod(few);
                            }
                        }));
        more = std::min(more, test::worked_seconds_of([&] { (void)test::read_mod(many); }));
    }
    INFO(less << " s and " << more << " s");
    CHECK(more < 3 * less + 0.05);
}
