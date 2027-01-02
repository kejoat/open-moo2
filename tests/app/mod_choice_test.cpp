// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The mods of the player (#158): the choice and its order, what a new game gets, that a game keeps its numbers without
// the mod, and that Classic never looks into the folder. Made-up mods, no game data.
#include "openmoo2/app/mod_choice.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../formats/wav_builder.hpp"
#include "../held_file.hpp"
#include "../held_folder.hpp"
#include "../long_folder.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/saved_rules.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/core/long_path.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"

using namespace openmoo2;
using test::mod_files;
namespace fs = std::filesystem;

namespace {

// A mod as its author has it while he works on it: a folder.
void write_folder(const fs::path& folder, const test::ModFiles& files) {
    for (const auto& [name, text] : files) {
        fs::create_directories((folder / name).parent_path());
        std::ofstream(folder / name, std::ios::binary) << text;
    }
}

// A folder with mods and a session of the Remake with the shipped tables.
struct Player {
    fs::path root = test::unique_root("openmoo2-mods");
    app::Options options{};
    app::Session session{};
    int remembered = 0;

    Player() {
        options.mods_dir = root.string();
        session.rules = std::make_shared<const content::GameRules>(test::shipped_rules());
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        session.remember_mods = [this](const std::vector<std::string>&) { ++remembered; };
    }
    ~Player() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    void add(const std::string& file, const test::ModFiles& files) const { test::write_mod(root / file, files); }
    // The first digits of the number of the file, as the choice holds them.
    [[nodiscard]] std::string entry(const std::string& file) const {
        for (const app::ModFile& f : app::look_at_mods(options, session).files) {
            if (f.name == file) {
                return f.read.head.id + ":" + f.digits();
            }
        }
        return "missing";
    }
};
std::int32_t interval(const app::Session& s) {
    return app::play_rules(s)->council.interval;
}

}  // namespace

TEST_CASE("mod choice: the entries of the settings", "[app][mods]") {
    const auto on = app::ModWish::read("example.a:1a2b3c4d");
    REQUIRE(on);
    CHECK(on->on);
    CHECK(on->text() == "example.a:1a2b3c4d");
    const auto off = app::ModWish::read("-example.a-b:folder");
    REQUIRE(off);
    CHECK_FALSE(off->on);
    CHECK(off->id == "example.a-b");
    CHECK(off->text() == "-example.a-b:folder");
    for (const char* bad :
         {"", "-", "example.a", "example:1a2b3c4d", "example.a:1a2b", "example.a:1A2B3C4D", ":folder"}) {
        INFO(bad);
        CHECK_FALSE(app::ModWish::read(bad));
    }
}

TEST_CASE("mod choice: a new game gets the numbers of the switched-on mods", "[app][mods]") {
    Player p;
    p.add("one.ommod", mod_files("test.one", R"("council.interval": 20)"));
    p.add("two.ommod", mod_files("test.two", R"("council.interval": 30, "economy.building_cost.7": 45)"));
    p.session.mods = {p.entry("one.ommod"), p.entry("two.ommod")};
    CHECK(app::take_mods(p.options, p.session).empty());
    CHECK(p.session.new_game_mods.changes.lines().size() == 2);
    REQUIRE(p.session.new_game_mods.mods.size() == 2);
    CHECK(p.session.new_game_mods.mods[0].id == "test.one");
    CHECK(app::new_game_mod_names(p.session) == "Title of test.one 1.0.0, Title of test.two 1.0.0");
    const auto fresh = app::new_game_rules(p.session);
    CHECK(fresh->council.interval == 30);
    CHECK(fresh->economy.building_cost[7] == 45);
    // The other way round the first one wins, and the running game never hears of it.
    std::swap(p.session.mods[0], p.session.mods[1]);
    CHECK(app::take_mods(p.options, p.session).empty());
    CHECK(app::new_game_rules(p.session)->council.interval == 20);
    CHECK(fresh->council.interval == 30);
    CHECK(interval(p.session) == test::shipped_rules().council.interval);
    // --mod uses just these, --no-mods none.
    app::Options run = p.options;
    run.mods = {(p.root / "two.ommod").string()};
    CHECK(app::take_mods(run, p.session).empty());
    CHECK(app::new_game_rules(p.session)->council.interval == 30);
    run.mods.clear();
    run.no_mods = true;
    CHECK(app::take_mods(run, p.session).empty());
    CHECK(p.session.new_game_mods.changes.empty());
}

TEST_CASE("mod choice: a sign that the game draws as another one switches no mod off (#2874)", "[app][mods]") {
    Player p;
    auto files = mod_files("test.signs", R"("council.interval": 20)");
    files.emplace_back("names/en.json", R"({"building:7": "Yard ~"})");
    p.add("signs.ommod", files);
    p.session.mods = {p.entry("signs.ommod")};
    for (int game = 0; game < 2; ++game) {  // neither the first nor the next new game says a word or leaves it out
        CHECK(app::take_mods(p.options, p.session).empty());
        REQUIRE(p.session.new_game_mods.mods.size() == 1);
        CHECK(p.session.new_game_mods.changes.lines().size() == 1);
        REQUIRE(p.session.mods.size() == 1);
        CHECK(p.session.mods.front() == p.entry("signs.ommod"));
    }
    // In the window it is a mod like any other, which can be switched off and on.
    const auto folder = app::look_at_mods(p.options, p.session);
    REQUIRE(folder.files.size() == 1);
    REQUIRE(folder.files.front().read.mod);
    CHECK(folder.files.front().read.mod->names.at("en").at("building:7") == "Yard -");
}

TEST_CASE("mod choice: what does not count is told, and the rest goes on", "[app][mods]") {
    Player p;
    p.add("one.ommod", mod_files("test.one", R"("council.interval": 20)"));
    p.add("needy.ommod", mod_files("test.needy", R"("economy.building_cost.7": 45)", {}, "1.0.0",
                                   R"("needs_mods": [{"id": "test.none", "version": "1.0.0"}])"));
    p.session.mods = {p.entry("one.ommod"), p.entry("needy.ommod"), "test.gone:12345678"};
    const std::string told = app::take_mods(p.options, p.session);
    CHECK(told.find("test.gone") != std::string::npos);
    CHECK(told.find("Title of test.needy: it needs the mod test.none 1.0.0") != std::string::npos);
    CHECK(app::new_game_rules(p.session)->council.interval == 20);
    CHECK(app::new_game_rules(p.session)->economy.building_cost[7] == test::shipped_rules().economy.building_cost[7]);
    // The file has changed since: it does not count until the player switches it on again.
    p.add("one.ommod", mod_files("test.one", R"("council.interval": 21)"));
    CHECK_FALSE(app::take_mods(p.options, p.session).empty());
    CHECK(p.session.new_game_mods.changes.empty());
    // A changed one is told before every new game until the player decides about it, one that is gone only once: the
    // window cannot show it, so nobody could switch it off there.
    const int remembered = p.remembered;
    const std::string again = app::take_mods(p.options, p.session);
    CHECK(again.find("The mod test.one has changed since you switched it on.") != std::string::npos);
    CHECK(again.find("test.gone") == std::string::npos);
    CHECK(p.remembered == remembered);
    CHECK(std::ranges::find(p.session.mods, p.entry("needy.ommod")) != p.session.mods.end());  // the others stay
    p.session.language = Language::german;
    p.session.mods.emplace_back("test.gone:12345678");
    CHECK(app::take_mods(p.options, p.session).find("hat sich geändert") != std::string::npos);
    CHECK(p.remembered == remembered + 1);
}

TEST_CASE("mod choice: the words of a stranger never fill a box or hide those of the program", "[app][mods]") {
    Player p;
    std::string lines;
    for (int k = 0; k < 90; ++k) {
        lines += "line " + std::to_string(k) + "\\n";
    }
    std::string authors;
    for (int k = 0; k < 50; ++k) {
        authors += std::string{k == 0 ? "" : ", "} + R"({"name": "Author )" + std::to_string(k) + "\"}";
    }
    test::ModFiles files =
        mod_files("test.long", R"("council.interval": 20)", {}, "1.0.0",
                  R"("summary": "summary", "needs_mods": [{"id": "test.none", "version": "1.0.0"}])");
    for (auto& [name, text] : files) {
        if (name.starts_with("text/")) {
            text = R"({"title": "Long", "summary": ")" + lines + "\"}";
        } else if (name == "mod.json") {
            const std::string one = R"([{"name": "Test"}])";
            const std::size_t at = text.find(one);
            REQUIRE(at != std::string::npos);
            text.replace(at, one.size(), "[" + authors + "]");
        }
    }
    p.add("long.ommod", files);
    p.session.mods = {p.entry("long.ommod")};
    const auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    REQUIRE(rows.size() == 1);
    REQUIRE(rows[0].usable);
    CHECK(rows[0].text.starts_with("Switched on, but has no effect: it needs the mod test.none 1.0.0"));
    CHECK(rows[0].text.find("\nThe author says: line 0 line 1 ") != std::string::npos);
    CHECK(std::ranges::count(rows[0].text, '\n') == 1);
    CHECK(rows[0].details.find("and 47 more") != std::string::npos);
    CHECK(rows[0].details.find("The author says: line 0 ") != std::string::npos);
    CHECK(std::ranges::count(rows[0].details, '\n') < 12);
    // A box before a new game: three mods by name, then how many more, and always the program's last sentence.
    for (const char* id : {"a", "b", "c", "d", "e"}) {
        p.session.mods.push_back("test.gone-" + std::string{id} + ":12345678");
    }
    const std::string told = app::take_mods(p.options, p.session);
    CHECK(told.find("test.gone-c") != std::string::npos);
    CHECK(told.find("test.gone-d") == std::string::npos);
    CHECK(told.find("And 3 more.") != std::string::npos);
    CHECK(told.ends_with("The new game begins without these changes."));
}

TEST_CASE("mod choice: the title of a faulty mod is one short line (#2001)", "[app][mods]") {
    Player p;
    test::ModFiles files = mod_files("test.huge", R"("council.interval": 20)");
    std::string title;
    for (int k = 0; k < 400; ++k) {
        title += "very long\\n";
    }
    for (auto& [name, text] : files) {
        if (name.starts_with("text/")) {
            text = R"({"title": ")" + title + "\"}";
        }
    }
    p.add("huge.ommod", files);
    const auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    REQUIRE(rows.size() == 1);
    CHECK_FALSE(rows[0].usable);
    CHECK(rows[0].title.size() <= 65);  // sixty signs and the mark of what is left out
    CHECK(rows[0].title.find('\n') == std::string::npos);
    CHECK(rows[0].details.find("must be one line") != std::string::npos);
}

TEST_CASE("mod choice: a file of a mod may be called .OMMOD", "[app][mods]") {
    Player p;
    p.add("BIG.OMMOD", mod_files("test.big", R"("council.interval": 20)"));
    p.add("none.OMMO", mod_files("test.none", R"("council.interval": 20)"));
    const app::ModShelf shelf = app::look_at_mods(p.options, p.session);
    REQUIRE(shelf.files.size() == 1);
    CHECK(shelf.files[0].read.head.id == "test.big");
    CHECK(shelf.files[0].read.mod != nullptr);
}

TEST_CASE("mod choice: numbers that are allowed one by one but not together", "[app][mods]") {
    Player p;
    // Every weight of a column that is drawn from: nothing could ever be drawn.
    const RuleTable& weights = *test::shipped_rules().numbers->find("galaxy.climate_weights");
    std::string all;
    for (std::uint32_t row = 0; row < weights.rows; ++row) {
        all += std::string{all.empty() ? "" : ", "} + "\"galaxy.climate_weights." + std::to_string(row) + ".0\": 0";
    }
    p.add("zero.ommod", mod_files("test.zero", all));
    p.session.mods = {p.entry("zero.ommod")};
    const std::string told = app::take_mods(p.options, p.session);
    CHECK(told.find("do not go together") != std::string::npos);
    CHECK(p.session.new_game_mods.changes.empty());
}

TEST_CASE("mod choice: a game keeps its numbers in its save, without the mod", "[app][mods][save]") {
    Player p;
    p.add("one.ommod", mod_files("test.one", R"("council.interval": 20)"));
    p.session.mods = {p.entry("one.ommod")};
    CHECK(app::take_mods(p.options, p.session).empty());
    const std::string base = p.session.rules.identity().rules_hash;
    // As start_new_game() does it.
    p.session.sidecar = save::Sidecar{};
    p.session.sidecar->mode = save::SidecarMode::modern;
    p.session.sidecar->rule_changes = p.session.new_game_mods.changes;
    p.session.sidecar->mods = p.session.new_game_mods.mods;
    CHECK(interval(p.session) == 20);
    CHECK(app::rules_identity(p.session).rules_hash != base);
    CHECK_FALSE(app::rules_identity(p.session).own);

    // The mod is gone, and another player loads the game.
    fs::remove_all(p.root);
    save::LoadedSave loaded;
    loaded.format = save::SaveFormat::remake;
    loaded.sidecar = p.session.sidecar;
    loaded.sidecar->remake_version = "0.0.1";
    loaded.sidecar->rules_hash = app::rules_identity(p.session).rules_hash;
    Player other;
    const auto check = [&] {
        return app::check_saved_rules(loaded, other.session.rules, Language::english, false).answer;
    };
    CHECK(check() == app::RulesAnswer::silent);
    other.session.sidecar = loaded.sidecar;
    CHECK(interval(other.session) == 20);
    other.session.sidecar.reset();
    CHECK(interval(other.session) == test::shipped_rules().council.interval);
    // Another number of the rules is noticed as before; numbers that do not fit are refused.
    loaded.sidecar->rules_hash = base;
    CHECK(check() == app::RulesAnswer::log);
    loaded.sidecar->rule_changes = RuleChangeLines{{"council.interval 0 0 2000000000"}};
    CHECK(check() == app::RulesAnswer::refuse);
    loaded.sidecar->rule_changes = RuleChangeLines{{"council.nothing 0 0 1"}};
    CHECK(check() == app::RulesAnswer::refuse);
}

TEST_CASE("mod choice: Classic never opens the folder, and the Remake only when a mod is on", "[app][mods]") {
    Player p;
    p.add("one.ommod", mod_files("test.one", R"("council.interval": 20)"));
    const std::string entry = p.entry("one.ommod");
    const int before = app::mod_folder_looks();
    // The Remake with nothing switched on.
    CHECK(app::take_mods(p.options, p.session).empty());
    p.session.mods = {"-" + entry};
    CHECK(app::take_mods(p.options, p.session).empty());
    CHECK(app::mod_folder_looks() == before);
    // Classic, whatever is switched on.
    p.session.mods = {entry};
    p.session.program_mode = p.session.game_mode = save::SidecarMode::classic;
    CHECK(app::take_mods(p.options, p.session).empty());
    CHECK(p.session.new_game_mods.changes.empty());
    CHECK(app::look_at_mods(p.options, p.session).files.empty());
    CHECK_FALSE(app::open_mods(p.options, p.session));
    CHECK(app::mod_folder_looks() == before);
    p.session.program_mode = p.session.game_mode = save::SidecarMode::modern;
    CHECK(app::take_mods(p.options, p.session).empty());
    CHECK(app::mod_folder_looks() == before + 1);
}

TEST_CASE("mod choice: the rows of the window", "[app][mods]") {
    Player p;
    p.add("a.ommod", mod_files("test.a", R"("council.interval": 20, "economy.building_cost.7": 45)"));
    p.add("b.ommod", mod_files("test.b", R"("council.interval": 30)"));
    p.add("c.ommod", {{"mod.json", "{"}});
    fs::create_directories(p.root / "folder-mod");
    test::write_mod(p.root / "notes.zip", {});  // another file does no harm
    p.session.mods = {p.entry("b.ommod"), p.entry("a.ommod")};
    const app::ModShelf shelf = app::look_at_mods(p.options, p.session);
    const auto rows = app::mod_rows(shelf, p.session);
    REQUIRE(rows.size() == 3);
    CHECK(rows[0].title == "Title of test.b");  // the player's order, then the others by name
    CHECK(rows[0].on);
    CHECK(rows[0].signs == "Rules");
    CHECK(rows[0].about == "Test, version 1.0.0, CC0-1.0");
    CHECK(rows[0].text.find("Title of test.a stands lower and decides 1 of them.") != std::string::npos);
    CHECK(rows[1].text.find("Changes 2 numbers of the rules in 2 tables.") != std::string::npos);
    CHECK(rows[1].text.find("Title of test.b also changes 1 of them") != std::string::npos);
    CHECK(rows[1].details.find("Check number of the file: ") != std::string::npos);
    // Beside author and version stands the start of that number (#1713).
    REQUIRE(rows[1].check.size() == 14);
    CHECK(rows[1].details.find("Check number of the file: " + rows[1].check + " ") != std::string::npos);
    CHECK_FALSE(rows[2].usable);
    CHECK_FALSE(rows[2].on);
    CHECK(rows[2].title == "c.ommod");
    CHECK(rows[2].text.find("mod.json, line 1") != std::string::npos);
    // In a running game the row says that this one goes on with its own rules.
    p.session.in_game = true;
    p.session.language = Language::german;
    CHECK(app::mod_rows(shelf, p.session)[0].text.find("dieses Spiel geht mit seinen eigenen Regeln weiter") !=
          std::string::npos);
}

TEST_CASE("mod choice: a mod takes the place of an older one (#2957)", "[app][mods][replaces]") {
    Player p;
    auto sounding = mod_files("test.old", R"("council.interval": 20, "economy.building_cost.7": 45)");
    sounding.emplace_back("names/en.json", R"({"building:7": "Old Yard"})");
    p.add("old.ommod", sounding);
    p.add("new.ommod", mod_files("test.new", R"("council.interval": 30)", R"("replaces": ["test.old"])"));
    p.add("needy.ommod", mod_files("test.needy", R"("economy.building_cost.8": 46)", {}, "1.0.0",
                                   R"("needs_mods": [{"id": "test.old", "version": "1.0.0"}])"));
    const std::vector<std::string> chosen{p.entry("old.ommod"), p.entry("new.ommod"), p.entry("needy.ommod")};
    p.session.mods = chosen;
    // The box before the new game names both, and the old mod's numbers and names are gone at once.
    const std::string told = app::take_mods(p.options, p.session);
    CHECK(told.find("Title of test.old: Title of test.new takes its place.") != std::string::npos);
    CHECK(told.find("until you switch it off in the window Mods") != std::string::npos);
    CHECK(told.find("test.needy") == std::string::npos);  // it is content with the new one
    CHECK(app::new_game_mod_names(p.session) == "Title of test.new 1.0.0, Title of test.needy 1.0.0");
    const auto rules = app::new_game_rules(p.session);
    CHECK(rules->council.interval == 30);
    CHECK(rules->economy.building_cost[7] == test::shipped_rules().economy.building_cost[7]);
    CHECK(rules->economy.building_cost[8] == 46);
    CHECK(p.session.new_game_mods.mods.size() == 2);
    // The player's switch and place stay as they are, and the box comes again before the next game.
    CHECK(p.session.mods == chosen);
    CHECK(app::take_mods(p.options, p.session) == told);
    p.session.language = Language::german;
    CHECK(app::take_mods(p.options, p.session).find("Titel von test.old: Titel von test.new tritt an seine Stelle.") !=
          std::string::npos);
    p.session.language = Language::english;
    // The window: why at the old one, and in the details of the new one whose place it takes.
    const auto shelf = app::look_at_mods(p.options, p.session);
    CHECK(shelf.order.size() == 2);
    CHECK(shelf.contests.empty());  // what does not count is not in anybody's way
    const auto rows = app::mod_rows(shelf, p.session);
    REQUIRE(rows.size() == 3);
    const auto row = [&rows](std::string_view title) -> const ui::ModRow& {
        const auto at = std::ranges::find(rows, title, &ui::ModRow::title);
        REQUIRE(at != rows.end());
        return *at;
    };
    CHECK(row("Title of test.old").on);
    CHECK(row("Title of test.old").text.find("Switched on, but has no effect: Title of test.new takes its place.") !=
          std::string::npos);
    CHECK(row("Title of test.new").details.find("Takes the place of: test.old.") != std::string::npos);
    p.session.language = Language::german;
    const auto german = app::mod_rows(shelf, p.session);
    CHECK(std::ranges::any_of(german, [](const ui::ModRow& r) {
        return r.details.find("Tritt an die Stelle von: test.old.") != std::string::npos;
    }));
    CHECK(std::ranges::any_of(german, [](const ui::ModRow& r) {
        return r.text.find("Eingeschaltet, aber ohne Wirkung: Titel von test.new tritt an seine Stelle.") !=
               std::string::npos;
    }));
    // Switched off, the new one leaves the old one as it was.
    p.session.language = Language::english;
    p.session.mods[1] = "-" + p.session.mods[1];
    CHECK(app::take_mods(p.options, p.session).empty());
    CHECK(app::new_game_rules(p.session)->economy.building_cost[7] == 45);
    // Classic runs none of it: no folder is looked into, and nothing of a mod is taken.
    p.session.mods = chosen;
    p.session.program_mode = p.session.game_mode = save::SidecarMode::classic;
    const int looks = app::mod_folder_looks();
    CHECK(app::take_mods(p.options, p.session).empty());
    CHECK(app::mod_folder_looks() == looks);
    CHECK(p.session.new_game_mods.changes.empty());
}

TEST_CASE("mod choice: a mod that only takes the place of others says so (#2957)", "[app][mods][replaces]") {
    Player p;
    auto files = mod_files("test.empty", "", R"("replaces": ["test.a", "test.b", "test.c", "test.d", "test.e"])");
    std::erase_if(files, [](const auto& file) { return file.first.starts_with("rules/"); });
    p.add("empty.ommod", files);
    p.session.mods = {p.entry("empty.ommod")};
    const auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].text.find("Takes the place of: test.a, test.b, test.c and 2 more.") != std::string::npos);
    CHECK(rows[0].text.find("Changes nothing") == std::string::npos);
}

TEST_CASE("mod choice: a switched-on mod with a mistake is told before every new game (#1657)", "[app][mods]") {
    Player p;
    // The author's folder, as it stands in the settings, with a rule that does not exist.
    write_folder(p.root / "often", mod_files("test.often", "\n\"council.intervall\": 10"));
    p.session.mods = {"test.often:folder"};
    const std::string told = app::take_mods(p.options, p.session);
    CHECK(told.starts_with("often: rules/numbers.json, line 2: there is no rule"));
    CHECK(told.ends_with("The new game begins without these changes."));
    CHECK(p.session.new_game_mods.changes.empty());
    CHECK(p.remembered == 0);
    // It stays switched on, so the repaired one counts; and the window can switch it off.
    auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].on);
    CHECK_FALSE(rows[0].usable);
    p.session.language = Language::german;
    CHECK(app::take_mods(p.options, p.session).find("rules/numbers.json, Zeile 2: eine Regel") != std::string::npos);
    const auto shelf = std::make_shared<app::ModShelf>(app::look_at_mods(p.options, p.session));
    rows = app::mod_actions(p.session, shelf).toggle(0);
    CHECK_FALSE(rows[0].on);
    CHECK(p.session.mods == std::vector<std::string>{"-test.often:folder"});
    CHECK(app::take_mods(p.options, p.session).empty());
    p.session.mods = {"test.often:folder"};
    write_folder(p.root / "often", mod_files("test.often", "\"council.interval\": 10"));
    CHECK(app::take_mods(p.options, p.session).empty());
    CHECK(app::new_game_rules(p.session)->council.interval == 10);
}

TEST_CASE("mod choice: a switched-on folder whose mod.json cannot be read is told until it is repaired (#1657)",
          "[app][mods]") {
    Player p;
    const auto good = mod_files("test.often", "\"council.interval\": 10");
    write_folder(p.root / "often", good);
    p.add("other.ommod", mod_files("test.other", R"("economy.building_cost.7": 45)"));
    p.add("damaged.ommod", {{"mod.json", "{"}});  // never switched on: nobody has to hear of it
    const std::vector<std::string> wished{"test.often:folder", p.entry("other.ommod")};
    p.session.mods = wished;
    const auto broken = [&](const std::string& what) {
        INFO(what);
        for (int game = 0; game < 3; ++game) {
            const std::string told = app::take_mods(p.options, p.session);
            INFO(told);
            CHECK(told.starts_with("often: mod.json"));
            CHECK(told.find("gone") == std::string::npos);
            CHECK(told.find("damaged") == std::string::npos);
            CHECK(app::new_game_rules(p.session)->economy.building_cost[7] == 45);
        }
        CHECK(p.session.mods == wished);
        // A click on another mod changes nothing of it.
        const auto shelf = std::make_shared<app::ModShelf>(app::look_at_mods(p.options, p.session));
        REQUIRE(shelf->files[0].name == "often");
        const auto actions = app::mod_actions(p.session, shelf);
        CHECK(actions.toggle(1)[0].on);
        (void)actions.toggle(1);
        CHECK(p.session.mods == wished);
        write_folder(p.root / "often", good);
        CHECK(app::take_mods(p.options, p.session).empty());
        CHECK(app::new_game_rules(p.session)->council.interval == 10);
    };
    write_folder(p.root / "often", {{"mod.json", "{\n\"format\": \"openmoo2-mod\"\n\"x\": 1}"}});
    broken("a comma is missing");
    fs::remove(p.root / "often" / "mod.json");
    broken("the file is missing");
    write_folder(p.root / "often", mod_files("Often", "\"council.interval\": 10"));
    broken("no id");
    // Switched off in the window, it is told no more.
    write_folder(p.root / "often", {{"mod.json", "{"}});
    const auto shelf = std::make_shared<app::ModShelf>(app::look_at_mods(p.options, p.session));
    CHECK_FALSE(app::mod_actions(p.session, shelf).toggle(0)[0].on);
    CHECK(app::take_mods(p.options, p.session).empty());
    CHECK(p.session.mods.front() == "-test.often:folder");
    // A folder that is deleted is told once.
    p.session.mods = wished;
    fs::remove_all(p.root / "often");
    CHECK(app::take_mods(p.options, p.session).find("The mod test.often is gone") != std::string::npos);
    CHECK(p.session.mods == std::vector<std::string>{wished[1]});
    CHECK(app::take_mods(p.options, p.session).empty());
}

TEST_CASE("mod choice: with --mod the name of the file does not matter, nor that of a folder (#1659)", "[app][mods]") {
    Player p;
    const auto files = mod_files("test.zip", "\"council.interval\": 20");
    p.add("a.ommod.zip", files);
    write_folder(p.root / "b.ommod.zip", mod_files("test.b", "\"council.interval\": 21"));
    for (const char* name : {"a.ommod.zip", "b.ommod.zip"}) {
        INFO(name);
        app::Options run = p.options;
        run.mods = {(p.root / name).string()};
        CHECK(app::take_mods(run, p.session).empty());
        CHECK_FALSE(p.session.new_game_mods.changes.empty());
    }
    const auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    REQUIRE(rows.size() == 2);
    CHECK_FALSE(rows[0].usable);
    CHECK(rows[1].usable);
}

TEST_CASE("mod choice: a file that this version cannot read is not called changed (#1657)", "[app][mods]") {
    Player p;
    p.add("one.ommod", mod_files("test.one", R"("council.nothing": 20)"));
    p.session.mods = {p.entry("one.ommod")};
    CHECK_FALSE(p.session.mods[0].ends_with(":folder"));  // the number of the file, though it has a mistake
    const std::string told = app::take_mods(p.options, p.session);
    CHECK(told.find("there is no rule") != std::string::npos);
    CHECK(told.find("has changed") == std::string::npos);
}

TEST_CASE("mod choice: numbers that do not go together name the mod and its line (#1658)", "[app][mods]") {
    Player p;
    const std::int32_t highest = test::shipped_rules().numbers->find("combat.weapons")->at(2, 4);
    p.add("a.ommod", mod_files("test.a", "\n\"combat.weapons.2.3\": " + std::to_string(highest + 1)));
    p.add("b.ommod", mod_files("test.b", R"("combat.weapons.2.1": 3)"));
    p.session.mods = {p.entry("a.ommod"), p.entry("b.ommod")};
    const std::string told = app::take_mods(p.options, p.session);
    INFO(told);
    CHECK(told.starts_with("Title of test.a: rules/numbers.json, line 2: these numbers do not go together: "));
    CHECK(told.find("'combat.weapons.2.3'") != std::string::npos);
    CHECK(told.find("'combat.weapons.2.4'") != std::string::npos);
    CHECK(told.find(".rules:") == std::string::npos);
    p.session.language = Language::german;
    CHECK(app::take_mods(p.options, p.session)
              .starts_with("Titel von test.a: rules/numbers.json, Zeile 2: diese Zahlen passen nicht zusammen"));
}

TEST_CASE("mod choice: a changed mod is told also after a click in the window, and keeps its place (#1662)",
          "[app][mods]") {
    Player p;
    p.add("a.ommod", mod_files("test.a", R"("council.interval": 20)"));
    p.add("b.ommod", mod_files("test.b", R"("council.interval": 30)"));
    p.session.mods = {p.entry("a.ommod"), p.entry("b.ommod")};
    p.add("a.ommod", mod_files("test.a", R"("council.interval": 21)", {}, "1.1.0"));
    const auto open = [&] { return std::make_shared<app::ModShelf>(app::look_at_mods(p.options, p.session)); };
    auto shelf = open();
    auto rows = app::mod_rows(*shelf, p.session);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].title == "Title of test.a");  // where the older version stood: the lower one of two wins
    CHECK_FALSE(rows[0].on);
    CHECK(rows[0].text.starts_with("This is no longer the file you switched on."));
    CHECK(rows[1].on);
    const auto actions = app::mod_actions(p.session, shelf);
    (void)actions.toggle(1);
    (void)actions.toggle(1);
    CHECK(app::take_mods(p.options, p.session).find("The mod test.a has changed") != std::string::npos);
    CHECK(app::take_mods(p.options, p.session).find("The mod test.a has changed") != std::string::npos);
    // Its place is kept, also when the window was never opened.
    shelf = open();
    CHECK(shelf->files[0].read.head.id == "test.a");
    rows = app::mod_actions(p.session, shelf).toggle(0);
    CHECK(rows[0].on);
    CHECK(app::take_mods(p.options, p.session).empty());
    CHECK(app::new_game_rules(p.session)->council.interval == 30);
    // Switched on again in the window before any new game: nothing is left to tell.
    p.add("a.ommod", mod_files("test.a", R"("council.interval": 22)", {}, "1.2.0"));
    shelf = open();
    rows = app::mod_actions(p.session, shelf).toggle(0);
    CHECK(rows[0].text.starts_with("Changes 1 number of the rules."));
    CHECK(app::take_mods(p.options, p.session).empty());
    // A mod that is simply deleted is told after a click, too, and then forgotten.
    fs::remove(p.root / "a.ommod");
    (void)app::mod_actions(p.session, open()).toggle(0);
    CHECK(app::take_mods(p.options, p.session).find("The mod test.a is gone") != std::string::npos);
    CHECK(p.session.mods.size() == 1);
}

TEST_CASE("mod choice: with --mod the window says that its switches do nothing (#1664)", "[app][mods]") {
    Player p;
    p.add("a.ommod", mod_files("test.a", R"("council.interval": 20)"));
    app::Options run = p.options;
    run.mods = {(p.root / "a.ommod").string()};
    const auto shelf = std::make_shared<app::ModShelf>(app::look_at_mods(run, p.session));
    const auto rows = app::mod_actions(p.session, shelf).toggle(0);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].on);
    CHECK(rows[0].text.starts_with("Chosen with --mod for this run: "));
    CHECK(p.session.mods.empty());
    CHECK_FALSE(app::mod_rows(app::look_at_mods(p.options, p.session), p.session)[0].text.starts_with("Chosen"));
}

TEST_CASE("mod choice: two folders with one id are told (#1665)", "[app][mods]") {
    Player p;
    write_folder(p.root / "yards", mod_files("test.yards", R"("council.interval": 20)"));
    const auto rows = [&] { return app::mod_rows(app::look_at_mods(p.options, p.session), p.session); };
    CHECK(rows().at(0).text.starts_with("Changes 1 number"));
    write_folder(p.root / "yards-2", mod_files("test.yards", R"("council.interval": 21)"));
    CHECK(rows().at(0).text.starts_with("Two folders have the id test.yards"));
    CHECK(rows().at(1).text.starts_with("Two folders have the id test.yards"));
}

TEST_CASE("mod choice: names that Windows and zip programs make stand in the list with their mistake (#1659)",
          "[app][mods]") {
    Player p;
    p.add("c.ommod.zip", mod_files("test.c", R"("council.interval": 20)"));
    write_folder(p.root / "d", {{"mod.json.txt", "{}"}});
    write_folder(p.root / "e", mod_files("test.e", ""));
    write_folder(p.root / "e", {{"rules/more.json.txt", "{}"}});
    const auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    REQUIRE(rows.size() == 3);
    CHECK(rows[0].title == "c.ommod.zip");
    CHECK(rows[0].text.find("the name must end in .ommod") != std::string::npos);
    CHECK(rows[1].title == "d");
    CHECK(rows[1].text.find("here lies \"mod.json.txt\", which must be called mod.json") != std::string::npos);
    CHECK(rows[2].text.find("Changes nothing") != std::string::npos);
    CHECK(rows[2].details.find("Left out, no file of a mod: rules/more.json.txt") != std::string::npos);
}

TEST_CASE("mod choice: a mod that cannot be read for a moment stays switched on, and the player is told (#1728)",
          "[app][mods][files]") {
    Player p;
    p.add("one.ommod", mod_files("test.one", R"("council.interval": 20)"));
    p.add("two.ommod", mod_files("test.two", R"("economy.building_cost.7": 45)"));
    p.add("off.ommod", mod_files("test.off", R"("council.interval": 30)"));
    const std::vector<std::string> wished{p.entry("one.ommod"), "-" + p.entry("off.ommod"), p.entry("two.ommod")};
    p.session.mods = wished;
    const auto open = [&] { return std::make_shared<app::ModShelf>(app::look_at_mods(p.options, p.session)); };
    {
        const test::HeldFile held(p.root / "one.ommod");
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        const InsteadOfWaiting at_once([] { return false; });
        for (int game = 0; game < 2; ++game) {  // told every time, forgotten never
            const std::string told = app::take_mods(p.options, p.session);
            INFO(told);
            CHECK(
                told.starts_with("The mod test.one was not found: one.ommod cannot be read now and may be its file. "
                                 "It stays switched on."));
            CHECK(told.find("gone") == std::string::npos);
            CHECK(app::new_game_rules(p.session)->economy.building_cost[7] == 45);
        }
        CHECK(p.session.mods == wished);
        CHECK(p.remembered == 0);
        // The window shows it in its place, switched on; a click on another one takes nothing from it.
        const auto shelf = open();
        auto rows = app::mod_rows(*shelf, p.session);
        REQUIRE(rows.size() == 4);  // the file that is held has a line of its own
        CHECK(rows[0].title == "test.one");
        CHECK(rows[0].on);
        CHECK_FALSE(rows[0].usable);
        CHECK(rows[0].text.starts_with("This mod was not found: one.ommod cannot be read now"));
        CHECK(rows[3].title == "one.ommod");
        const auto actions = app::mod_actions(p.session, shelf);
        CHECK(actions.toggle(1)[1].on);
        CHECK_FALSE(actions.toggle(1)[1].on);
        CHECK(p.session.mods == wished);
        p.session.language = Language::german;
        CHECK(app::take_mods(p.options, p.session)
                  .starts_with("Der Mod test.one wurde nicht gefunden: one.ommod lässt sich gerade nicht lesen und "
                               "könnte seine Datei sein. Er bleibt eingeschaltet."));
        p.session.language = Language::english;
    }
    CHECK(app::take_mods(p.options, p.session).empty());
    CHECK(app::new_game_rules(p.session)->council.interval == 20);
    // One that is off keeps its place, too, and is no matter for a new game.
    {
        const test::HeldFile held(p.root / "off.ommod");
        const InsteadOfWaiting at_once([] { return false; });
        CHECK(app::take_mods(p.options, p.session).empty());
        const auto actions = app::mod_actions(p.session, open());
        (void)actions.toggle(2);
        (void)actions.toggle(2);
        CHECK(p.session.mods == wished);
    }
    // Switched off while its file is held: told no more.
    {
        const test::HeldFile held(p.root / "one.ommod");
        const InsteadOfWaiting at_once([] { return false; });
        CHECK_FALSE(app::mod_actions(p.session, open()).toggle(0)[0].on);
        CHECK(app::take_mods(p.options, p.session).empty());
        CHECK(p.session.mods.front() == "-" + wished[0]);
    }
    // A damaged file may be the mod, too; one that was taken out of the folder is gone.
    p.session.mods = wished;
    p.add("one.ommod", {{"mod.json", "{"}});
    CHECK(app::take_mods(p.options, p.session)
              .starts_with("The mod test.one was not found: one.ommod cannot be used and may be its file."));
    CHECK(p.session.mods == wished);
    fs::remove(p.root / "one.ommod");
    CHECK(app::take_mods(p.options, p.session).starts_with("The mod test.one is gone"));
    CHECK(p.session.mods == std::vector<std::string>{wished[1], wished[2]});
    CHECK(app::take_mods(p.options, p.session).empty());
}

TEST_CASE("mod choice: a folder of mods that cannot be read takes no mod away (#1728)", "[app][mods][files]") {
    Player p;
    p.add("one.ommod", mod_files("test.one", R"("council.interval": 20)"));
    write_folder(p.root / "often", mod_files("test.often", R"("economy.building_cost.7": 45)"));
    const std::vector<std::string> wished{p.entry("one.ommod"), "test.often:folder"};
    p.session.mods = wished;
    {
        const test::HeldFolder held(p.root);
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        const std::string told = app::take_mods(p.options, p.session);
        INFO(told);
        CHECK(told.starts_with("The mod test.one was not found: the folder of the mods cannot be read now. It stays"));
        CHECK(told.find("The mod test.often was not found") != std::string::npos);
        CHECK(p.session.mods == wished);
        const auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
        REQUIRE(rows.size() == 2);
        CHECK(rows[0].on);
        CHECK(rows[1].on);
    }
    CHECK(app::take_mods(p.options, p.session).empty());
    // The folder of an author, and one inside it: its numbers are never left out without a word.
    for (const fs::path& folder : {p.root / "often", p.root / "often" / "rules"}) {
        INFO(folder.string());
        {
            const test::HeldFolder held(folder);
            const std::string told = app::take_mods(p.options, p.session);
            INFO(told);
            CHECK(told.starts_with("often: "));
            CHECK(told.find("the folder cannot be read now") != std::string::npos);
            CHECK(app::new_game_rules(p.session)->council.interval == 20);
            CHECK(p.session.mods == wished);
        }
        CHECK(app::take_mods(p.options, p.session).empty());
    }
    // A named folder that is not there is on a drive that is not connected.
    const fs::path away = p.root.parent_path() / (p.root.filename().string() + "-away");
    fs::rename(p.root, away);
    CHECK(app::take_mods(p.options, p.session).find("the folder of the mods is not there") != std::string::npos);
    CHECK(p.session.mods == wished);
    fs::rename(away, p.root);
    CHECK(app::take_mods(p.options, p.session).empty());
}

TEST_CASE("mod choice: a folder of the mods with too long a path is not called missing (#2150)", "[app][mods]") {
    Player p;
    const std::filesystem::path deep = test::long_folder(p.root.parent_path() / "far");  // never made
    const LongPathsAssumedOff off;
    p.options.mods_dir = content::to_utf8(deep);
    const app::ModShelf shelf = app::look_at_mods(p.options, p.session);
    CHECK(shelf.not_all.en.find("too long") != std::string::npos);
    CHECK(shelf.not_all.de.find("zu lang") != std::string::npos);
}

TEST_CASE("mod choice: a mod with too long a path stays on the player's list (#2150)", "[app][mods]") {
    for (const bool folder : {true, false}) {
        INFO(folder);
        Player p;
        const std::size_t have = p.root.native().size() + 1;
        if (have >= 200) {
            SKIP("the temporary folder is too deep for this case");
        }
        const std::string name = folder ? "one" : "one.ommod";
        if (folder) {
            write_folder(p.root / name, mod_files("test.one", R"("council.interval": 20)"));
        } else {
            p.add(name, mod_files("test.one", R"("council.interval": 20)"));
        }
        p.session.mods = {p.entry(name)};
        const std::vector<std::string> wished = p.session.mods;
        REQUIRE(app::take_mods(p.options, p.session).empty());
        // The folder of the mods stays short; the mod file, or mod.json in the mod's folder, passes the limit.
        const std::string deep = std::string(256 - have, 'a') + (folder ? "" : ".ommod");
        fs::rename(p.root / name, test::past_the_limit(p.root / deep));
        {
            const LongPathsAssumedOff off;
            for (int game = 0; game < 2; ++game) {
                const std::string told = app::take_mods(p.options, p.session);
                INFO(told);
                CHECK(told.find("the path of a mod is too long") != std::string::npos);
                CHECK(p.session.mods == wished);
            }
        }
        fs::remove_all(test::past_the_limit(p.root / deep));
    }
}

TEST_CASE("mod choice: a mod for a newer OpenMOO2 says so and stays switched on (#1728)", "[app][mods]") {
    Player p;
    p.add("one.ommod", mod_files("test.one", R"("council.interval": 20)", {}, "1.0.0", R"("needs_game": "99.0.0")"));
    const std::vector<std::string> wished{p.entry("one.ommod")};
    p.session.mods = wished;
    for (int game = 0; game < 2; ++game) {
        const std::string told = app::take_mods(p.options, p.session);
        INFO(told);
        CHECK(told.find("99.0.0") != std::string::npos);
        CHECK(p.session.mods == wished);
    }
}

namespace {

// What has become of a mod since the player chose it. `*_beside`: another version of it lies there, too, which he has
// never switched on; for a folder that is its packed file.
enum class Fate : std::uint8_t {
    there,
    held,
    damaged,        // nobody can say whose it is
    changed,        // a file of another content
    changed_wrong,  // the same, and it cannot be used
    beside,
    held_beside,
    damaged_beside,
    gone_beside,
    gone,
    count
};
bool is(Fate fate, std::initializer_list<Fate> any) {
    return std::ranges::find(any, fate) != any.end();
}

// One of the two mods of the walk: how it was chosen, and what lies in the folder.
struct Subject {
    std::string name;   // "a": the id test.a, the file a.ommod or the folder a
    std::string place;  // the number it changes
    bool folder = false, on = false;
    Fate fate = Fate::there;
    std::string wish{};  // its entry, without the minus
    std::optional<test::HeldFile> held{};

    [[nodiscard]] std::string id() const { return "test." + name; }
    [[nodiscard]] fs::path path(const Player& p) const { return p.root / (folder ? name : name + ".ommod"); }
    [[nodiscard]] test::ModFiles files(const std::string& value, const std::string& version) const {
        return mod_files(id(), "\"" + place + "\": " + value, {}, version);
    }
    void choose(const Player& p) {
        if (folder) {
            write_folder(path(p), files("45", "1.0.0"));
            wish = id() + ":folder";
        } else {
            test::write_mod(path(p), files("45", "1.0.0"));
            wish = p.entry(name + ".ommod");
        }
    }
    // Lets it happen.
    void meet(const Player& p) {
        if (is(fate, {Fate::damaged, Fate::damaged_beside})) {
            if (folder) {
                std::ofstream(path(p) / "mod.json", std::ios::binary | std::ios::trunc) << "{";
            } else {
                p.add(name + ".ommod", {{"mod.json", "{"}});
            }
        } else if (fate == Fate::changed) {
            p.add(name + ".ommod", files("46", "2.0.0"));
        } else if (fate == Fate::changed_wrong) {
            p.add(name + ".ommod", mod_files(id(), R"("council.nothing": 1)"));
        } else if (is(fate, {Fate::gone, Fate::gone_beside})) {
            fs::remove_all(path(p));
        }
        if (is(fate, {Fate::beside, Fate::held_beside, Fate::damaged_beside, Fate::gone_beside})) {
            p.add(name + "-2.ommod", files("46", "2.0.0"));
        }
        if (is(fate, {Fate::held, Fate::held_beside})) {
            held.emplace(folder ? path(p) / "mod.json" : path(p));
        }
    }
    [[nodiscard]] bool counts() const { return on && is(fate, {Fate::there, Fate::beside}); }
    // Whether a file lies there that does not say whose it is.
    [[nodiscard]] bool nameless() const {
        return is(fate, {Fate::held, Fate::held_beside, Fate::damaged, Fate::damaged_beside});
    }
};

bool has(const std::vector<std::string>& list, const std::string& entry) {
    return std::ranges::find(list, entry) != list.end();
}
bool says(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

// The one rule (docs/design/held-files.md), looked at from outside: what the player has switched on stays so until he
// switches it off or takes it out of the folder.
void walk(std::array<Subject, 2>& mods, bool folder_held) {
    Player p;
    p.add("z.ommod", mod_files("test.z", R"("council.interval": 20)"));  // always there and on
    const std::string z = p.entry("z.ommod");
    for (Subject& s : mods) {
        s.choose(p);
    }
    for (const Subject& s : mods) {
        p.session.mods.push_back((s.on ? "" : "-") + s.wish);
    }
    p.session.mods.push_back(z);
    for (Subject& s : mods) {
        s.meet(p);
    }
    std::optional<test::HeldFolder> closed;
    if (folder_held) {
        closed.emplace(p.root);
    }
    const auto open = [&] { return std::make_shared<app::ModShelf>(app::look_at_mods(p.options, p.session)); };
    // A deleted one is only known to be gone when no other file may be it.
    const auto known_gone = [&](const Subject& s) {
        return s.fate == Fate::gone && !folder_held && std::ranges::none_of(mods, [&](const Subject& other) {
                   return other.folder == s.folder && other.nameless();
               });
    };
    const auto new_game = [&](bool first) {
        const std::string told = app::take_mods(p.options, p.session);
        INFO((first ? "first" : "second") << " new game: " << told);
        const auto rules = app::new_game_rules(p.session);
        CHECK((rules->council.interval == 20) == !folder_held);
        bool all_count = !folder_held;
        for (const Subject& s : mods) {
            INFO(s.id());
            const bool counts = s.counts() && !folder_held;
            const std::string place = s.place.substr(s.place.rfind('.') + 1);
            CHECK((rules->economy.building_cost[std::stoul(place)] == 45) == counts);
            CHECK(rules->economy.building_cost[std::stoul(place)] != 46);  // never a version he did not choose
            CHECK(says(told, s.id() + " is gone") == (s.on && known_gone(s) && first));
            if (!s.on) {
                CHECK_FALSE(has(p.session.mods, s.wish));  // never switched on by itself
                continue;
            }
            CHECK(has(p.session.mods, s.wish) == !known_gone(s));
            all_count = all_count && (counts || (known_gone(s) && !first));
            if (!counts && !known_gone(s)) {
                CHECK((says(told, s.id()) || says(told, s.name + ": ")));  // by id, or the folder with its mistake
                CHECK(says(told, "in the window Mods"));                   // how it ends
            }
            const bool version = is(s.fate, {Fate::changed, Fate::changed_wrong, Fate::gone_beside});
            if (!version && s.fate != Fate::damaged_beside) {
                CHECK_FALSE(says(told, s.id() + " has changed"));
            }
        }
        CHECK(told.empty() == all_count);
    };
    new_game(true);
    // A look into the window, and a click on another mod: nothing is lost and nothing is switched.
    {
        const auto shelf = open();
        app::make_mods_folder(*shelf, p.session);
        const auto row = std::ranges::find(shelf->files, "test.z", &app::ModFile::id);
        REQUIRE(row != shelf->files.end());
        const auto at = static_cast<std::size_t>(row - shelf->files.begin());
        const auto actions = app::mod_actions(p.session, shelf);
        if (!folder_held) {  // what cannot be read can only be switched off
            (void)actions.toggle(at);
            (void)actions.toggle(at);
        }
        if (at > 0) {
            (void)actions.move(at, false);
            (void)actions.move(at - 1, true);
        }
        for (const Subject& s : mods) {
            CHECK(has(p.session.mods, s.wish) == (s.on && !known_gone(s)));
        }
    }
    new_game(false);
    // Whatever is told before every new game can be ended in the window, with the clicks the window allows.
    for (const Subject& s : mods) {
        const auto shelf = open();
        const auto actions = app::mod_actions(p.session, shelf);
        for (std::size_t i = 0; i < shelf->files.size(); ++i) {
            const app::ModFile& f = shelf->files[i];
            if (f.id() != s.id()) {
                continue;
            }
            if (!app::mod_rows(*shelf, p.session)[i].on) {
                if (!app::mod_rows(*shelf, p.session)[i].usable) {
                    continue;
                }
                (void)actions.toggle(i);
            }
            CHECK_FALSE(actions.toggle(i)[i].on);
        }
        CHECK_FALSE(has(p.session.mods, s.wish));
    }
    const std::string rest = app::take_mods(p.options, p.session);
    INFO("after switching off: " << rest);
    CHECK(rest.empty() == !folder_held);
    for (Subject& s : mods) {
        CHECK_FALSE(says(rest, s.id()));
        s.held.reset();  // before the folder is taken away
    }
}

// The part `part` of `parts` of every state of two mods: each `parts`th walk of all of them.
void walk_every_state(int part, int parts) {
    {
        Player p;
        p.add("try.ommod", mod_files("test.try", R"("council.interval": 20)"));
        const test::HeldFile file(p.root / "try.ommod");
        const test::HeldFolder folder(p.root);
        if (!file.holds() || !folder.holds()) {
            SKIP("this user may read everything");
        }
    }
    const InsteadOfWaiting at_once([] { return false; });
    const auto fates = [](bool folder) {
        std::vector<Fate> out;
        for (int f = 0; f < static_cast<int>(Fate::count); ++f) {
            const auto fate = static_cast<Fate>(f);
            if (!folder || !is(fate, {Fate::changed, Fate::changed_wrong})) {  // a folder is never another one
                out.push_back(fate);
            }
        }
        return out;
    };
    int walked = 0;  // all states, also those of the other parts
    // Two files, two folders, and one of each.
    for (const auto& [a_folder, b_folder] : {std::pair{false, false}, std::pair{true, true}, std::pair{true, false}}) {
        for (const Fate a : fates(a_folder)) {
            for (const Fate b : fates(b_folder)) {
                for (int on = 0; on < 4; ++on) {
                    std::array<Subject, 2> mods{};
                    mods[0].name = "a";
                    mods[0].place = "economy.building_cost.7";
                    mods[0].folder = a_folder;
                    mods[0].on = (on & 1) != 0;
                    mods[0].fate = a;
                    mods[1].name = "b";
                    mods[1].place = "economy.building_cost.8";
                    mods[1].folder = b_folder;
                    mods[1].on = (on & 2) != 0;
                    mods[1].fate = b;
                    INFO("a: " << (a_folder ? "folder " : "file ") << static_cast<int>(a) << ", on " << mods[0].on
                               << "; b: " << (b_folder ? "folder " : "file ") << static_cast<int>(b) << ", on "
                               << mods[1].on);
                    if (walked++ % parts == part) {
                        walk(mods, false);
                    }
                }
            }
        }
        for (const Fate a : fates(a_folder)) {  // and the folder of the mods cannot be read
            for (int on = 0; on < 4; ++on) {
                std::array<Subject, 2> mods{};
                mods[0].name = "a";
                mods[0].place = "economy.building_cost.7";
                mods[0].folder = a_folder;
                mods[0].on = (on & 1) != 0;
                mods[0].fate = a;
                mods[1].name = "b";
                mods[1].place = "economy.building_cost.8";
                mods[1].folder = b_folder;
                mods[1].on = (on & 2) != 0;
                INFO("the folder is held; a: " << static_cast<int>(a) << ", on " << mods[0].on << "; b on "
                                               << mods[1].on);
                if (walked++ % parts == part) {
                    walk(mods, true);
                }
            }
        }
    }
    CHECK(walked == 4 * (100 + 64 + 80 + 10 + 8 + 8));
}

}  // namespace

// In ten cases (#2337), so that ctest walks the states side by side.
TEMPLATE_TEST_CASE_SIG(
    "mod choice: what is switched on stays on until the player ends it, in every state of two mods (#1728)",
    "[app][mods][files]", ((int Part), Part), 0, 1, 2, 3, 4, 5, 6, 7, 8, 9) {
    walk_every_state(Part, 10);
}

TEST_CASE("mod choice: a look into the window makes no empty folder in the place of one that is away (#1728)",
          "[app][mods][files]") {
    Player p;
    p.add("one.ommod", mod_files("test.one", R"("council.interval": 20)"));
    const std::vector<std::string> wished{p.entry("one.ommod")};
    const fs::path away = p.root.parent_path() / (p.root.filename().string() + "-off");
    fs::rename(p.root, away);
    // Nothing is remembered: the player is sent to this folder, so it is made.
    app::make_mods_folder(app::look_at_mods(p.options, p.session), p.session);
    CHECK(fs::exists(p.root));
    fs::remove(p.root);
    p.session.mods = wished;
    for (int game = 0; game < 2; ++game) {
        const std::string told = app::take_mods(p.options, p.session);
        INFO(told);
        CHECK(told.starts_with("The mod test.one was not found: the folder of the mods is not there."));
        app::make_mods_folder(app::look_at_mods(p.options, p.session), p.session);
        CHECK_FALSE(fs::exists(p.root));
        CHECK(p.session.mods == wished);
    }
    fs::rename(away, p.root);
    CHECK(app::take_mods(p.options, p.session).empty());
}

TEST_CASE("mod choice: the box says how its notice ends, and every deleted mod is named once (#1728)", "[app][mods]") {
    Player p;
    p.add("one.ommod", mod_files("test.one", R"("council.interval": 20)"));
    p.session.mods = {p.entry("one.ommod")};
    p.add("one.ommod", mod_files("test.one", R"("council.interval": 21)"));
    CHECK(says(app::take_mods(p.options, p.session), "switch a changed mod on to use it, and off again to do without"));
    // It needs a newer program: the reason stands there, and the row can be switched off.
    p.add("one.ommod", mod_files("test.one", R"("council.interval": 21)", {}, "2.0.0", R"("needs_game": "99.0.0")"));
    const std::string told = app::take_mods(p.options, p.session);
    INFO(told);
    CHECK(told.starts_with("The mod test.one has changed and cannot be used: "));
    CHECK(says(told, "99.0.0"));
    CHECK(says(told, "until you switch it off in the window Mods."));
    p.session.language = Language::german;
    CHECK(says(app::take_mods(p.options, p.session), "bis du es im Fenster Mods ausschaltest."));
    p.session.language = Language::english;
    const auto shelf = std::make_shared<app::ModShelf>(app::look_at_mods(p.options, p.session));
    CHECK(app::mod_rows(*shelf, p.session)[0].on);
    CHECK_FALSE(app::mod_actions(p.session, shelf).toggle(0)[0].on);
    CHECK(app::take_mods(p.options, p.session).empty());
    // Two versions were on, and the old one is deleted: he has decided already.
    p.add("one.ommod", mod_files("test.one", R"("council.interval": 20)"));
    p.session.mods = {p.entry("one.ommod"), "test.one:12345678"};
    CHECK(app::take_mods(p.options, p.session).starts_with("The mod test.one is gone"));
    CHECK(app::take_mods(p.options, p.session).empty());
    // Five are gone: three to a box, and nobody is forgotten unnamed.
    p.session.mods.clear();
    for (const char* id : {"a", "b", "c", "d", "e"}) {
        p.session.mods.push_back("test.gone-" + std::string{id} + ":12345678");
    }
    CHECK(says(app::take_mods(p.options, p.session), "test.gone-c is gone"));
    CHECK(says(app::take_mods(p.options, p.session), "test.gone-e is gone"));
    CHECK(app::take_mods(p.options, p.session).empty());
}

TEST_CASE("mod choice: DETAILS says our sentence about a pair of numbers whole (#1785)", "[app][mods]") {
    Player p;
    p.add("short.ommod", mod_files("test.short", R"("movement.drive.0.1": 5)"));
    p.add("long.ommod", mod_files("test.long", R"("galaxy.advanced_climate_percent.0": 1)"));
    for (const Language language : {Language::english, Language::german}) {
        p.session.language = language;
        const auto shelf = app::look_at_mods(p.options, p.session);
        const auto rows = app::mod_rows(shelf, p.session);
        REQUIRE(rows.size() == 2);
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const auto& problems = shelf.files[i].read.problems;
            REQUIRE_FALSE(problems.empty());
            INFO(rows[i].details);
            CHECK(rows[i].details.find(problems.front().sentence(language)) != std::string::npos);
        }
    }
}

TEST_CASE("mod choice: the window says what a mod replaces and which one wins (#1883)", "[app][mods][own]") {
    Player p;
    p.session.comforts = ComfortFeatures{};
    const auto text = [](const std::vector<std::uint8_t>& bytes) { return std::string{bytes.begin(), bytes.end()}; };
    auto one = mod_files("test.one", "");
    one.emplace_back("sounds/click.wav", text(test::wav({})));
    one.emplace_back("sounds/button.wav", text(test::wav({})));
    one.emplace_back("music/map-1.wav", text(test::wav({.seconds = 1.0})));
    auto two = mod_files("test.two", R"("council.interval": 20)");
    two.emplace_back("sounds/click.wav", text(test::wav({.rate = 44100})));
    p.add("one.ommod", one);
    p.add("two.ommod", two);
    p.session.mods = {p.entry("one.ommod"), p.entry("two.ommod")};
    auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].signs == "Sounds");
    CHECK(rows[0].text ==
          "Replaces 1 piece of music and 2 sounds. Sounds take effect as soon as this window is closed.\n"
          "Title of test.two stands lower and decides 1 of them.");
    CHECK(rows[1].signs == "Rules, Sounds");
    CHECK(rows[1].text.find("Changes 1 number of the rules.") != std::string::npos);
    CHECK(rows[1].text.find("\nReplaces 1 sound. ") != std::string::npos);
    CHECK(rows[0].details.find("Replaces 1 piece of music and 2 sounds.") != std::string::npos);
    p.session.language = Language::german;
    p.session.comforts.own_sounds = false;
    rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    CHECK(
        rows[0].text.starts_with("Ersetzt 1 Musikstück und 2 Töne. Aber \"Eigene Töne\" ist in den Optionen auf der "
                                 "Seite Audio aus."));
}

TEST_CASE("mod choice: the window says how many things a mod names and which one wins (#2490)", "[app][mods][names]") {
    Player p;
    auto one = mod_files("test.one", "");
    one.emplace_back("names/en.json", R"({"computer:1": "One", "computer:2": "Second"})");
    one.emplace_back("names/de.json", R"({"computer:1": "Eins", "hull:1": "Kahn"})");
    auto two = mod_files("test.two", R"("council.interval": 20)");
    two.emplace_back("names/en.json", R"({"computer:1": "Two"})");
    p.add("one.ommod", one);
    p.add("two.ommod", two);
    p.session.mods = {p.entry("one.ommod"), p.entry("two.ommod")};
    auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].signs == "Names");
    CHECK(rows[0].text ==
          "Gives 2 things of the game their own names. Names take effect as soon as this window is closed.\n"
          "Title of test.two stands lower and decides 1 of them.");
    CHECK(rows[0].details.find("Gives 2 things of the game their own names.") != std::string::npos);
    CHECK(rows[1].signs == "Rules, Names");
    CHECK(rows[1].text.find("Changes 1 number of the rules.") != std::string::npos);
    CHECK(rows[1].text.find("\nGives one thing of the game its own name. ") != std::string::npos);
    p.session.language = Language::german;
    rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    CHECK(
        rows[0].text.starts_with("Gibt 2 Dingen des Spiels einen eigenen Namen. Namen gelten, sobald dieses Fenster "
                                 "geschlossen ist.\n"));
    // A new game gets nothing of them: its save names only the mod with a number.
    CHECK(app::take_mods(p.options, p.session).empty());
    REQUIRE(p.session.new_game_mods.mods.size() == 1);
    CHECK(p.session.new_game_mods.mods[0].id == "test.two");
}

TEST_CASE("mod choice: only names for the player's copy of the game are counted (#2490)", "[app][mods][names]") {
    Player p;  // English data
    auto one = mod_files("test.one", "");
    one.emplace_back("names/de.json", R"({"computer:1": "Eins", "hull:1": "Kahn"})");
    auto two = mod_files("test.two", "");
    two.emplace_back("names/de.json", R"({"computer:1": "Zwei"})");
    p.add("one.ommod", one);
    p.add("two.ommod", two);
    p.session.mods = {p.entry("one.ommod"), p.entry("two.ommod")};
    const auto shelf = app::look_at_mods(p.options, p.session);
    CHECK(shelf.contests.empty());  // nobody sees either of the two names
    for (const ui::ModRow& row : app::mod_rows(shelf, p.session)) {
        CHECK(row.signs == "Names");
        CHECK(row.text == "Changes nothing here: its names are for a copy of the game in another language.");
    }
}

TEST_CASE("mod choice: a list too long for the settings gives up what is off, never what is on (#2157)",
          "[app][mods]") {
    Player p;
    p.add("z.ommod", mod_files("test.z", R"("council.interval": 20)"));
    const std::string z = p.entry("z.ommod");
    p.session.mods = {z};
    // 200 files, all of them listed, and one more that is on and no longer there: 201 entries to remember.
    const std::string away = "test.away:12345678";
    p.session.mods.push_back(away);
    for (int i = 0; i < 199; ++i) {
        p.add(std::format("m{:03}.ommod", i), mod_files(std::format("test.m{:03}", i), ""));
    }
    const auto click = [&p](std::size_t row) {
        const auto shelf = std::make_shared<app::ModShelf>(app::look_at_mods(p.options, p.session));
        (void)app::mod_actions(p.session, shelf).toggle(row);
    };
    const auto holds = [&p](const std::string& entry) { return std::ranges::count(p.session.mods, entry) == 1; };
    const auto read_back = [&p] {
        PlayerConfig config;
        config.comfort.mods = p.session.mods;
        return parse_config(format_config(config)).config.comfort.mods;
    };
    click(1);  // the first after the one that is on
    CHECK(p.session.mods.size() == 200);
    CHECK(holds(z));
    CHECK(holds(away));
    CHECK(std::ranges::count_if(p.session.mods, [](const std::string& m) { return m.starts_with("test.m000:"); }) == 1);
    CHECK(read_back() == p.session.mods);

    // The one that is on has another file now.
    p.add("z.ommod", mod_files("test.z", R"("council.interval": 30)", {}, "1.1.0"));
    click(5);
    CHECK(p.session.mods.size() == 200);
    CHECK(holds(z));
    CHECK(holds(away));
    CHECK(app::take_mods(p.options, p.session).find("The mod test.z has changed") != std::string::npos);
}

TEST_CASE("mod choice: with three mods for one number the window names the one that decides (#2157)", "[app][mods]") {
    Player p;
    const auto text = [](const std::vector<std::uint8_t>& bytes) { return std::string{bytes.begin(), bytes.end()}; };
    for (const auto& [name, value] : {std::pair{"a", 20}, std::pair{"b", 30}, std::pair{"c", 40}}) {
        auto files = mod_files(std::string{"test."} + name, std::format("\"council.interval\": {}", value));
        files.emplace_back("sounds/click.wav", text(test::wav({})));
        p.add(std::string{name} + ".ommod", files);
    }
    p.session.mods = {p.entry("a.ommod"), p.entry("b.ommod"), p.entry("c.ommod")};
    const auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    REQUIRE(rows.size() == 3);
    for (std::size_t i = 0; i < 2; ++i) {  // the number and the sound
        CHECK(rows[i].text.find("Title of test.c stands lower and decides 2 of them.") != std::string::npos);
        CHECK(rows[i].text.find("this one stands lower") == std::string::npos);
    }
    CHECK(rows[1].text.find("Title of test.a") == std::string::npos);
    CHECK(rows[2].text.find("Title of test.a also changes 2 of them; this one stands lower") != std::string::npos);
    CHECK(rows[2].text.find("Title of test.b also changes 2 of them; this one stands lower") != std::string::npos);
}

TEST_CASE("mod choice: a mod that counts later although it stands higher is not called the lower one (#2157)",
          "[app][mods]") {
    Player p;
    p.add("a.ommod", mod_files("test.a", R"("council.interval": 20)", {}, "1.0.0",
                               R"("needs_mods": [{"id": "test.b", "version": "1.0.0"}])"));
    p.add("b.ommod", mod_files("test.b", R"("council.interval": 30)"));
    p.session.mods = {p.entry("a.ommod"), p.entry("b.ommod")};
    auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].text.find("Title of test.b also changes 1 of them; this one counts after it and decides.") !=
          std::string::npos);
    CHECK(rows[1].text.find("Title of test.a counts after this one and decides 1 of them.") != std::string::npos);
    p.session.language = Language::german;
    rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    CHECK(rows[0].text.find("Titel von test.b ändert auch 1 davon; dieser hier zählt danach und bestimmt.") !=
          std::string::npos);
    CHECK(rows[1].text.find("Titel von test.a zählt nach diesem hier und bestimmt 1 davon.") != std::string::npos);
}

// ---- the switches of the rules (#2942) ----

namespace {

test::ModFiles switching(const std::string& id, const std::string& list) {
    auto files = mod_files(id, {});
    files.back().second = std::format("{{\"switches\": {{{}}}}}", list);
    return files;
}

}  // namespace

TEST_CASE("mod choice: a new game gets the switches of the switched-on mods, Classic none (#2942)",
          "[app][mods][classic]") {
    Player p;
    p.add("a.ommod", switching("test.a", R"("opt.galaxy.no_wormholes": true, "opt.galaxy.shape_16_9": true)"));
    p.add("b.ommod", switching("test.b", R"("opt.galaxy.shape_21_9": true)"));
    p.session.mods = {p.entry("a.ommod"), p.entry("b.ommod")};
    CHECK(app::take_mods(p.options, p.session).empty());
    const std::vector<sim::ModLine>& set = p.session.new_game_mods.switches;
    REQUIRE(set.size() == 2);
    CHECK(set[0].id == "opt.galaxy.no_wormholes");
    CHECK(set[0].name == "Title of test.a");
    CHECK(set[1].id == "opt.galaxy.shape_21_9");
    CHECK(set[1].mod == "test.b");
    // A save names mods for their numbers only: these games have none.
    CHECK(p.session.new_game_mods.mods.empty());
    CHECK(p.session.new_game_mods.changes.empty());
    // The window Mods says what they do and who decides.
    const auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].signs == "Rules");
    CHECK(rows[0].text.find("Sets 2 switches of the rules. Applies from the next new game on.") != std::string::npos);
    CHECK(rows[0].text.find("Title of test.b stands lower and decides 1 of them.") != std::string::npos);
    CHECK(rows[1].details.find("Sets 1 switch of the rules.") != std::string::npos);
    p.session.language = Language::german;
    CHECK(app::mod_rows(app::look_at_mods(p.options, p.session), p.session)[0].text.find(
              "Stellt 2 Schalter der Regeln.") != std::string::npos);
    // Classic reads nothing, whatever is switched on.
    p.session.program_mode = p.session.game_mode = save::SidecarMode::classic;
    CHECK(app::take_mods(p.options, p.session).empty());
    CHECK(p.session.new_game_mods.switches.empty());
}

TEST_CASE("mod choice: the decisions against a mod stand in the settings file (#2942)", "[app][mods][config]") {
    PlayerConfig config;
    config.comfort.rules_against_mods = {"test.a:-opt.galaxy.no_wormholes", "test.b:opt.galaxy.shape_21_9"};
    const std::string text = format_config(config);
    CHECK(parse_config(text).config.comfort.rules_against_mods == config.comfort.rules_against_mods);
    // A line by hand that makes no sense is told, and nothing of it counts.
    const ConfigParse bad = parse_config("[remembered]\nrules_against_mods = What is this?\n");
    CHECK_FALSE(bad.mistakes.empty());
    CHECK(bad.config.comfort.rules_against_mods.empty());
}
