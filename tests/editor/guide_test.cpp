// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The guide of the campaign editor without its pages (#1638): the plan of a campaign and its document, numbers that fit
// the galaxy, texts by themselves, repairs, saving. Every campaign goes through the game's own reader.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "../held_file.hpp"
#include "../test_tmp.hpp"
#include "kept_copies.hpp"
#include "made_up_galaxy.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/editor/work.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
namespace fs = std::filesystem;

namespace {

std::unique_ptr<Work> new_work(const fs::path& folder = {}, std::string_view language = "en") {
    auto work = Work::begin(language, folder, 100, test::made_up_look());
    INFO((work ? std::string{} : work.error().en));
    REQUIRE(work.has_value());
    return std::move(*work);
}

// The game can play it; gives the campaign.
std::shared_ptr<const campaign::Package> played(const Work& work) {
    auto package = campaign::open_package(work.document().files());
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    return *package;
}

Plan with(const Work& work, Card card) {
    Plan to = work.plan();
    auto task = new_task(card, to, work.galaxy(), false);
    REQUIRE(task.has_value());
    to.tasks.push_back(*task);
    return to;
}

std::string bytes(const Work& work) {
    std::string out;
    for (const auto& [name, text] : work.document().files().files) {
        out += name + "\n" + text + "\n";
    }
    return out;
}

}  // namespace

TEST_CASE("guide: the good planets of a star are said to be those before what happens at the start (#2727)",
          "[editor][guide]") {
    GalaxyFacts galaxy;
    galaxy.stars = {{.x = 0, .y = 0, .home = 0, .bodies = 2, .good = 1}, {.x = 90, .y = 0, .bodies = 3, .good = 2}};
    CHECK(star_words(galaxy, 1, false).ends_with("2 good planets."));
    CHECK(star_words(galaxy, 1, false, true).ends_with("2 good planets before what happens at the start."));
    CHECK(star_words(galaxy, 1, true, true).ends_with("2 gute Planeten vor dem, was am Anfang passiert."));
    CHECK(star_words(galaxy, 0, false, true) == star_words(galaxy, 0, false));  // a home is told without planets
    // Only an effect at the start of this map that changes a planet counts.
    auto work = Work::begin("en", test::unique_root("before-start"), 100, test::made_up_look());
    REQUIRE(work.has_value());
    const std::string map = (*work)->plan().map;
    CHECK_FALSE((*work)->changes_planets_at_start(map));
    const auto add = [&](std::string_view effect) {
        const auto did = (*work)->change_rules(
            "step", map, [&](const RuleEdit& e) { return e.add_at_start(*effect_form(effect)); }, {});
        INFO(did.fault.en);
        REQUIRE(did.fault.en.empty());
    };
    add("create_colony");
    CHECK_FALSE((*work)->changes_planets_at_start(map));
    add("change_planet");
    CHECK((*work)->changes_planets_at_start(map));
    CHECK_FALSE((*work)->changes_planets_at_start("another"));
}

TEST_CASE("guide: a new campaign can be played before anything is touched", "[editor][guide]") {
    for (const std::string_view language : {"en", "de"}) {
        const auto work = new_work({}, language);
        CHECK(work->advice().kind == Advice::Kind::fine);
        CHECK(work->undo_name().empty());
        CHECK(work->lamp() == Work::Lamp::untouched);
        const auto package = played(*work);
        CHECK(package->warnings.empty());
        CHECK(package->campaign.languages == std::vector<std::string>{std::string{language}});
        CHECK(package->texts.find(package->campaign.title, language) == own_title(language));
        REQUIRE(package->campaign.stations.size() == 2);
        const campaign::Map& map = package->campaign.stations.front().map;
        CHECK(map.empires.size() == 2);
        CHECK(map.goals.size() == 1);
        CHECK(map.fingerprint == work->galaxy().fingerprint);
        CHECK_FALSE(package->texts.find(map.briefing.front().text, language).empty());
    }
}

TEST_CASE("guide: every card makes a goal the game accepts, and the plan reads it back", "[editor][guide]") {
    for (std::size_t c = 0; c < kCards; ++c) {
        const auto work = new_work();
        const Plan to = with(*work, static_cast<Card>(c));
        INFO("card " << c);
        CHECK(work->change("a goal", to).empty());
        CHECK(work->plan().tasks == to.tasks);
        CHECK(work->advice().kind == Advice::Kind::fine);
        CHECK(played(*work)->campaign.stations.front().map.goals.size() == 2);
        // Every field of its sentence can be changed, and goes back again.
        for (const Piece& piece : sentence_of(to.tasks.back(), to, {"One"}, false)) {
            if (piece.field == FieldKind::none || piece.field == FieldKind::star) {
                continue;
            }
            const std::string before = bytes(*work);
            const Task changed = stepped(work->plan().tasks.back(), piece.field, 1, false, work->plan());
            CHECK(work->set_field("a field", changed, piece.field).empty());
            (void)played(*work);
            if (changed != to.tasks.back()) {
                CHECK(work->plan().tasks.back() != to.tasks.back());
                CHECK(work->undo());
            }
            CHECK(bytes(*work) == before);
        }
    }
}

TEST_CASE("guide: every change is one step, and undoing all of them gives the same bytes", "[editor][guide]") {
    const auto work = new_work();
    const std::string first = bytes(*work);
    std::vector<std::string> states{first};
    const auto step = [&](Plan to) {
        INFO("step " << states.size());
        REQUIRE(work->change("step", std::move(to)).empty());
        (void)played(*work);
        states.push_back(bytes(*work));
        CHECK(work->document().steps() == states.size() - 1);
    };
    for (std::size_t c = 1; c < 5; ++c) {
        step(with(*work, static_cast<Card>(c)));
    }
    Plan to = work->plan();
    to.rivals.push_back({.id = "rival_2", .race = 3, .strength = Strength::strong});
    step(to);
    to = work->plan();
    to.rivals.front().strength = Strength::weak;
    step(to);
    to = work->plan();
    to.rivals.front().strength = Strength::strong;
    to.size = 2;
    step(to);
    to = work->plan();
    to.seed = 4242;
    step(to);
    to = work->plan();
    to.rivals.erase(to.rivals.begin());  // the goals about it go, too
    step(to);
    CHECK(work->plan().rivals.size() == 1);
    CHECK(std::ranges::none_of(work->plan().tasks, [](const Task& t) { return t.rival == "rival"; }));
    to = work->plan();
    to.tasks.erase(to.tasks.begin() + 1);
    to.race = 12;
    step(to);
    while (states.size() > 1) {
        states.pop_back();
        REQUIRE(work->undo());
        CHECK(bytes(*work) == states.back());
        CHECK(work->galaxy().fingerprint == work->plan().fingerprint);  // the galaxy follows
    }
    CHECK(bytes(*work) == first);
    int again = 0;
    while (work->redo()) {
        ++again;
    }
    CHECK(again == 10);
    (void)played(*work);
}

TEST_CASE("guide: strengths are what they say", "[editor][guide]") {
    const auto work = new_work();
    Plan to = work->plan();
    to.rivals.front().strength = Strength::strong;
    REQUIRE(work->change("s", to).empty());
    CHECK(work->plan().rivals.front().home == home_of(work->galaxy(), 1));
    const campaign::Map strong = played(*work)->campaign.stations.front().map;
    REQUIRE(strong.at_start.size() == 2);
    CHECK(strong.at_start[0].kind == sim::CampaignOrderKind::give_money);
    CHECK(strong.at_start[1].kind == sim::CampaignOrderKind::create_ships);
    CHECK(strong.places.front().star == home_of(work->galaxy(), 1));
    to = work->plan();
    to.rivals.front().strength = Strength::weak;
    REQUIRE(work->change("s", to).empty());
    const campaign::Map weak = played(*work)->campaign.stations.front().map;
    REQUIRE(weak.at_start.size() == 1);
    CHECK(weak.at_start[0].kind == sim::CampaignOrderKind::remove_ships);
    CHECK(weak.places.empty());
    CHECK(weak.designs.empty());
}

TEST_CASE("guide: numbers and texts follow until somebody changes them", "[editor][guide]") {
    const auto work = new_work();
    const std::string words = work->plan().begin;
    // A larger number needs more time: the limit follows.
    Task t = work->plan().tasks.front();
    const int until = t.until;
    t.count += 2;
    REQUIRE(work->set_field("n", t, FieldKind::count).empty());
    CHECK(work->plan().tasks.front().until > until);
    // The author's own limit stays, on another galaxy too.
    t = work->plan().tasks.front();
    t.until = 77;
    REQUIRE(work->set_field("n", t, FieldKind::until).empty());
    REQUIRE(work->another_galaxy("g", 555).empty());
    CHECK(work->plan().tasks.front().until == 77);
    CHECK(work->plan().tasks.front().count == t.count);
    // The text tells of the goals, until it is an own one.
    REQUIRE(work->change("c", with(*work, Card::destroy)).empty());
    CHECK(work->plan().begin != words);
    CHECK(work->plan().begin == own_begin(work->plan()));
    REQUIRE(work->type(Work::Text::begin, "w", "Who stole the sun?").empty());
    REQUIRE(work->change("c", with(*work, Card::money)).empty());
    CHECK(work->plan().begin == "Who stole the sun?");
    CHECK(work->plan().end == own_end(work->plan()));
    // An empty one gets the program's again.
    REQUIRE(work->type(Work::Text::begin, "w", "").empty());
    work->finish_typing();
    CHECK(work->plan().begin == own_begin(work->plan()));
}

TEST_CASE("guide: the same field again and again is one step", "[editor][guide]") {
    const auto work = new_work();
    const std::size_t steps = work->document().steps();
    const std::string before = bytes(*work);
    for (int n = 0; n < 5; ++n) {
        const Task t = stepped(work->plan().tasks.front(), FieldKind::count, 1, false, work->plan());
        REQUIRE(work->set_field("n", t, FieldKind::count).empty());
    }
    CHECK(work->document().steps() == steps + 1);
    const int until = work->plan().tasks.front().until;
    CHECK(until > 5 * 20);  // it has followed all the way
    REQUIRE(work->undo());
    CHECK(bytes(*work) == before);
    // Typing a text is one step, too; another field ends it.
    for (const char* text : {"W", "Wh", "Who"}) {
        REQUIRE(work->type(Work::Text::title, "t", text).empty());
    }
    REQUIRE(work->type(Work::Text::end, "t", "E").empty());
    CHECK(work->document().steps() == steps + 2);
}

TEST_CASE("guide: what cannot come true is said, and the button repairs it", "[editor][guide]") {
    const auto work = new_work();
    const auto repaired = [&](Advice::Kind kind) {
        CHECK(work->advice().kind == kind);
        CHECK_FALSE(work->advice().text.en.empty());
        CHECK_FALSE(work->advice().text.de.empty());
        REQUIRE(work->advice().repaired.has_value());
        INFO(work->advice().text.en);
        REQUIRE(work->change("repair", *work->advice().repaired).empty());
        CHECK(work->advice().kind == Advice::Kind::fine);
        (void)played(*work);
    };
    // More systems than there are.
    Task t = with_number(work->plan().tasks.front(), FieldKind::count, 60);
    REQUIRE(work->set_field("n", t, FieldKind::count).empty());
    repaired(Advice::Kind::look);
    // Less time than it has to be held.
    t = work->plan().tasks.front();
    t.until = 3;
    REQUIRE(work->set_field("n", t, FieldKind::until).empty());
    repaired(Advice::Kind::look);
    // Nothing that must be reached, then nothing at all.
    t = work->plan().tasks.front();
    t.must = false;
    REQUIRE(work->set_field("n", t, FieldKind::must).empty());
    repaired(Advice::Kind::stop);
    Plan to = work->plan();
    to.tasks.clear();
    REQUIRE(work->change("n", to).empty());
    CHECK_FALSE(campaign::open_package(work->document().files()).has_value());  // the game says so, too
    repaired(Advice::Kind::stop);
    // A star without a name, one with nothing to settle, one that is far. The home of an opponent can be conquered.
    REQUIRE(work->change("n", with(*work, Card::settle)).empty());
    const Task settle = work->plan().tasks.back();
    REQUIRE(work->type(Work::Text::place, "n", "", settle.place).empty());
    work->tick(300);  // the repair appears after the pause, with the cursor still in the field
    repaired(Advice::Kind::stop);
    Task moved = settle;
    moved.star = home_of(work->galaxy(), 1);
    REQUIRE(work->set_field("n", moved, FieldKind::star).empty());
    CHECK(work->advice().kind == Advice::Kind::fine);
    moved.star = 7;
    REQUIRE(work->set_field("n", moved, FieldKind::star).empty());
    repaired(Advice::Kind::stop);
    t = work->plan().tasks.back();
    t.until = 1;
    REQUIRE(work->set_field("n", t, FieldKind::until).empty());
    repaired(Advice::Kind::look);
    // Two goals about one star.
    REQUIRE(work->change("n", with(*work, Card::settle)).empty());
    CHECK(work->advice().kind == Advice::Kind::fine);
    t = work->plan().tasks.back();
    t.star = work->plan().tasks[1].star;
    REQUIRE(work->set_field("n", t, FieldKind::star).empty());
    repaired(Advice::Kind::stop);
    // No name for the campaign.
    REQUIRE(work->type(Work::Text::title, "n", "").empty());
    work->tick(300);
    repaired(Advice::Kind::stop);
}

TEST_CASE("guide: the program's own names fit a star, and its texts are there for every card", "[editor][guide]") {
    for (const std::string_view language : {"en", "de"}) {
        const auto work = new_work({}, language);
        std::set<std::string> names, begins, ends;
        Plan plan = work->plan();
        plan.tasks.clear();
        for (std::size_t n = 0; n < kMostTasks; ++n) {
            const auto t = new_task(Card::settle, plan, work->galaxy(), language == "de");
            REQUIRE(t.has_value());
            CHECK(campaign::star_name_fault(t->name).empty());
            CHECK(names.insert(t->name).second);
            plan.tasks.push_back(*t);
        }
        for (std::size_t c = 0; c < kCards; ++c) {
            plan.tasks = {*new_task(static_cast<Card>(c), work->plan(), work->galaxy(), false)};
            CHECK(begins.insert(own_begin(plan)).second);
            CHECK(ends.insert(own_end(plan)).second);
        }
    }
}

TEST_CASE("guide: a campaign with more in it is not opened, and one with foreign parts keeps them", "[editor][guide]") {
    const fs::path samples = fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format";
    for (const char* name : {"one-map", "the-watch", "three-ways", "three-endings", "the-visitors"}) {
        const auto files = campaign::read_folder(samples / name);
        REQUIRE(files.has_value());
        const auto document = Document::open(*files);
        REQUIRE(document.has_value());
        INFO(name);
        CHECK_FALSE(read_plan(*document).has_value());
    }
    // A goal of another kind, and members the guide does not know, stay through every change.
    const auto work = new_work();
    campaign::PackageFiles files = work->document().files();
    for (auto& [name, text] : files.files) {
        const auto at = text.find("\"goals\": [");
        if (name == "campaign.json" && at != std::string::npos) {
            text.insert(at + 10, R"({ "id": "wise", "need": "optional", "points": 7, "when": { "is": "technology", )"
                                 R"("who": "player", "number": 40 } },)");
        }
    }
    auto document = Document::open(files);
    REQUIRE(document.has_value());
    auto plan = read_plan(*document);
    REQUIRE(plan.has_value());
    REQUIRE(plan->tasks.size() == 2);
    CHECK(plan->tasks.front().card == Card::by_hand);
    plan->tasks.back().count = 4;
    plan->race = 2;
    REQUIRE(change_plan(*document, "c", *plan).has_value());
    CHECK(read_plan(*document)->tasks == plan->tasks);
    CHECK(document->file_text("campaign.json").find("\"number\": 40") != std::string::npos);
    CHECK(campaign::open_package(document->files()).has_value());
}

// The part of a file from `from` up to and with `to`, without its layout: the editor writes files in its own.
static std::string piece(const std::string& text, std::string_view from, std::string_view to) {
    const std::size_t at = text.find(from), end = text.find(to, at);
    INFO("not there: " << from);
    REQUIRE(end != std::string::npos);
    std::string out = text.substr(at, end + to.size() - at);
    std::erase_if(out, [](char c) { return c == ' ' || c == '\n'; });
    return out;
}

TEST_CASE("guide: sequences and choices round the one map stay word for word (#1778)", "[editor][guide]") {
    const auto work = new_work();
    campaign::PackageFiles files = work->document().files();
    for (auto& [name, text] : files.files) {
        if (name == "campaign.json") {
            const std::size_t to = text.find("\"to\": \"");
            REQUIRE(to != std::string::npos);
            const std::size_t id = to + 7, end = text.find('"', id);
            const std::string goal = text.substr(id, end - id);
            text.replace(id, end - id, "tale");
            const std::size_t nodes = text.find("\"nodes\": [");
            REQUIRE(nodes != std::string::npos);
            text.insert(
                nodes + 10,
                R"({ "id": "tale", "kind": "sequence", "title": "tale.title", "steps": [{ "show": "text", "text": "tale.one" }], )"
                R"("links": [{ "to": "fork" }] }, { "id": "fork", "kind": "choice", "title": "fork.title", "options": [)"
                R"({ "id": "a", "text": "fork.a", "to": ")" +
                    goal + R"(" }, { "id": "b", "text": "fork.b", "to": "other" }] }, )");
            const std::size_t close = text.rfind(']');
            text.insert(close, R"(, { "id": "other", "kind": "ending", "title": "other.title", "result": "defeat" })");
        } else {
            text.insert(text.find('{') + 1,
                        R"("tale.title": "Tale", "tale.one": "One", "fork.title": "Fork", "fork.a": "A", )"
                        R"("fork.b": "B", "other.title": "Other",)");
        }
    }
    const auto package = campaign::open_package(files);
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    auto document = Document::open(files);
    REQUIRE(document.has_value());
    const std::string before = document->file_text("campaign.json");
    auto plan = read_plan(*document);
    REQUIRE(plan.has_value());
    plan->race = plan->race == 2 ? 3 : 2;
    plan->end = "Another end.";
    REQUIRE(change_plan(*document, "c", *plan).has_value());
    const std::string after = document->file_text("campaign.json");
    CHECK(after != before);
    for (const std::string_view from : {"\"id\": \"tale\"", "\"id\": \"fork\"", "\"id\": \"other\""}) {
        CHECK(piece(after, from, "\"title\"") == piece(before, from, "\"title\""));
    }
    CHECK(piece(after, "\"kind\": \"choice\"", "\"other\"") == piece(before, "\"kind\": \"choice\"", "\"other\""));
    CHECK(campaign::open_package(document->files()).has_value());
}

TEST_CASE("guide: saved by itself, in a folder with the campaign's name, and opened again", "[editor][guide]") {
    const fs::path root = test::unique_root("guide-save");
    const auto work = new_work(root);
    CHECK_FALSE(fs::exists(root));
    work->tick(10'000);
    CHECK_FALSE(fs::exists(root));  // whoever only looks leaves nothing behind
    REQUIRE(work->type(Work::Text::title, "t", "Who stole the sun?").empty());
    CHECK(work->lamp() == Work::Lamp::saving);
    work->tick(1000);
    CHECK(work->lamp() == Work::Lamp::saving);  // somebody may still be typing the name
    work->tick(2000);
    REQUIRE(work->lamp() == Work::Lamp::saved);
    CHECK(work->folder() == root / "work" / "who_stole_the_sun");
    REQUIRE(work->another_galaxy("g", 9).empty());
    work->tick(1000);
    CHECK(work->lamp() == Work::Lamp::saved);
    const std::string now = bytes(*work);
    const auto again = Work::open(work->folder(), root, test::made_up_look());
    REQUIRE(again.has_value());
    CHECK((*again)->plan() == work->plan());
    CHECK(bytes(**again) == now);
    // Another one with the same name gets a folder of its own.
    const auto second = new_work(root);
    REQUIRE(second->type(Work::Text::title, "t", "Who stole the sun?").empty());
    CHECK(second->save_now());
    CHECK(second->folder().filename() == "who_stole_the_sun_2");
    // Another program changes the file: nothing is written over it, and both ways out work.
    const auto outside = [&](const char* title) {
        std::ofstream(work->folder() / "text" / "en.json", std::ios::binary)
            << R"({"title": ")" << title << R"(", "map.briefing": "a", "end.title": "b", "end.text": "c"})";
        work->look_outside();
        CHECK(work->lamp() == Work::Lamp::outside);
        CHECK_FALSE(work->save_now());
    };
    outside("Theirs");
    CHECK(test::answer(*work, true).empty());
    CHECK(work->plan().title == "Theirs");
    CHECK(work->lamp() == Work::Lamp::saved);
    outside("Again");
    CHECK(test::answer(*work, false).empty());
    CHECK(work->lamp() == Work::Lamp::saved);
    CHECK(campaign::read_folder(work->folder())->find("text/en.json")->find("Theirs") != std::string::npos);
    fs::remove_all(root);
}

TEST_CASE("guide: a folder that cannot be made is told, and nothing is lost", "[editor][guide]") {
    const fs::path root = test::unique_root("guide-full");
    fs::create_directories(root);
    std::ofstream(root / "work") << "a file in the way";
    const auto work = new_work(root);
    REQUIRE(work->type(Work::Text::title, "t", "Mine").empty());
    CHECK_FALSE(work->save_now());
    CHECK(work->lamp() == Work::Lamp::not_saved);
    CHECK_FALSE(work->why().en.empty());
    CHECK_FALSE(work->why().de.empty());
    fs::remove(root / "work");
    work->tick(5000);  // it is tried again
    CHECK(work->lamp() == Work::Lamp::saved);
    fs::remove_all(root);
}

TEST_CASE("guide: a new galaxy and the one before it", "[editor][guide]") {
    const auto work = new_work();
    const std::uint32_t first = work->plan().seed;
    CHECK_FALSE(work->has_galaxy_before());
    REQUIRE(work->another_galaxy("g", 7).empty());
    REQUIRE(work->another_galaxy("g", 8).empty());
    CHECK(work->galaxy_before("b").empty());
    CHECK(work->plan().seed == 7);
    CHECK(work->galaxy_before("b").empty());
    CHECK(work->plan().seed == first);
    CHECK_FALSE(work->has_galaxy_before());
}

TEST_CASE("guide: arrows walk over the stars, and every star can be reached", "[editor][guide]") {
    Plan plan;
    plan.rivals.push_back({.id = "rival", .race = 1});
    const GalaxyFacts galaxy = test::made_up_galaxy(plan);
    std::set<int> seen{0};
    for (std::size_t before = 0; before != seen.size();) {
        before = seen.size();
        for (const int s : std::set<int>{seen}) {
            for (const auto& [x, y] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                seen.insert(star_beside(galaxy, s, x, y));
            }
        }
    }
    CHECK(seen.size() == galaxy.stars.size());
    CHECK(star_beside(galaxy, 0, 1, 0) == 1);
    CHECK(star_beside(galaxy, 0, 0, 1) == 5);
    CHECK(star_beside(galaxy, 0, -1, 0) == 0);
}

TEST_CASE("guide: a plan of any map makes a document of its own (#2820)", "[editor][guide]") {
    // As the program looks at the galaxy of a map: a campaign with this one map, that the game can begin.
    int refused = 0;
    const Work::Look look = [&](const Plan& plan, const std::string&) -> Expected<GalaxyFacts, Words> {
        const auto document = new_document(galaxy_plan(plan));  // its map has its own id, "map_2" for example
        if (!document || !campaign::open_package(document->files())) {
            ++refused;
            return Unexpected<Words>{document ? Words{"not playable", "nicht spielbar"} : document.error()};
        }
        return test::made_up_galaxy(plan);
    };
    for (std::size_t story = 0; story < kStories; ++story) {
        INFO("story " << story);
        auto begun = Work::begin("en", {}, 100, look);
        REQUIRE(begun.has_value());
        Work& work = **begun;
        REQUIRE(work.tell_story("s", static_cast<Story>(story)).fault.empty());
        REQUIRE(work.add_station("m", StationKind::map, work.plan().map).fault.empty());
        std::size_t maps = 0;
        for (const ChartStation& s : std::vector(work.chart().stations)) {
            if (s.kind != StationKind::map) {
                continue;
            }
            ++maps;
            INFO("map " << s.id);
            REQUIRE(work.show_map(s.id));
            CHECK_FALSE(work.galaxy().stars.empty());
            const Words fault = work.another_galaxy("g", work.plan().seed + 1);
            INFO(fault.en);
            CHECK(fault.empty());
        }
        CHECK(maps >= 2);
        CHECK(refused == 0);
    }
}

TEST_CASE("guide: more systems than any galaxy has are told, however large the number (#2821)", "[editor][guide]") {
    const auto work = new_work();
    const auto file = [&](std::int64_t count) {
        campaign::PackageFiles files = work->document().files();
        auto document = Document::open(files);
        REQUIRE(document.has_value());
        const Path goal{std::string{"campaign.json"}, std::string{"nodes"}, std::size_t{0},
                        std::string{"goals"},         std::size_t{0},       std::string{"when"},
                        std::string{"count"}};
        REQUIRE(document->change("c", {set_value(goal, number_value(count))}).has_value());
        return *document;
    };
    for (const std::int64_t count : {60, 72, 73, 99, 100, 9999}) {
        INFO(count);
        const Document document = file(count);
        const auto plan = read_plan(document);
        REQUIRE(plan.has_value());
        REQUIRE(plan->tasks.front().card == Card::hold);
        CHECK(plan->tasks.front().count == count);
        const std::vector<Advice> all = all_advice(*plan, work->galaxy());
        REQUIRE(all.size() == 1);
        CHECK(all.front().about == Advice::About::goal);
        CHECK(all.front().field == FieldKind::count);
        // The guide's own steps stay within what a galaxy can have.
        CHECK(stepped(plan->tasks.front(), FieldKind::count, 1, false, *plan).count <= kMostSystems);
        const auto same = plan_changes(document, *plan);
        REQUIRE(same.has_value());
        CHECK(same->empty());
    }
}

TEST_CASE("guide: the galaxy of a map does not depend on the names of its empires (#2820)", "[editor][guide]") {
    const auto work = new_work();
    Plan plan = work->plan();
    // The player of the map is called "pilot" in the file, so an opponent may be called "player".
    plan.rivals = {{.id = "player", .race = 3, .strength = Strength::strong, .home = 4, .place = "gate"},
                   {.id = "map", .race = 4}};
    plan.places = {{.id = "gate", .star = 4}, {.id = "rival_1", .star = 4}};
    const auto document = new_document(galaxy_plan(plan));
    INFO((document ? std::string{} : document.error().en));
    REQUIRE(document.has_value());
    const auto package = campaign::open_package(document->files());
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    const auto seen = read_plan(*document);
    REQUIRE(seen.has_value());
    CHECK(seen->seed == plan.seed);
    CHECK(seen->size == plan.size);
    REQUIRE(seen->rivals.size() == 2);
    CHECK(seen->rivals[0].race == 3);
    CHECK(seen->rivals[1].race == 4);
}

TEST_CASE("guide: the galaxies a map has left go with it, and come back with Undo (#2820)", "[editor][guide]") {
    const auto work = new_work();
    const auto add = [&] {
        const auto did = work->add_station("add", StationKind::map, "map");
        REQUIRE(did.fault.empty());
        REQUIRE(work->show_map(did.station));
        return did.station;
    };
    const std::string first = add();
    CHECK_FALSE(work->has_galaxy_before());
    const std::uint32_t begun = work->plan().seed;
    REQUIRE(work->another_galaxy("g", 71).empty());
    REQUIRE(work->another_galaxy("g", 72).empty());
    REQUIRE(work->change_chart("remove", [&](const ChartEdit& e) { return e.remove(first); }).fault.empty());
    REQUIRE(add() == first);  // another map with the same name in the file
    CHECK_FALSE(work->has_galaxy_before());
    REQUIRE(work->undo());  // the new one is gone ...
    REQUIRE(work->undo());  // ... and the old one there again, with its own galaxies
    REQUIRE(work->show_map(first));
    REQUIRE(work->plan().seed == 72);
    CHECK(work->has_galaxy_before());
    REQUIRE(work->galaxy_before("b").empty());
    CHECK(work->plan().seed == 71);
    REQUIRE(work->galaxy_before("b").empty());
    CHECK(work->plan().seed == begun);
    CHECK_FALSE(work->has_galaxy_before());
    // A galaxy that is taken back by Undo leads no further than before it came.
    REQUIRE(work->another_galaxy("g", 73).empty());
    REQUIRE(work->undo());
    CHECK_FALSE(work->has_galaxy_before());
    REQUIRE(work->redo());
    CHECK(work->has_galaxy_before());
}

TEST_CASE("guide: while two versions wait for an answer the work is kept every five minutes (#2888)",
          "[editor][guide]") {
    const fs::path root = test::own_root("guide-beside");
    const auto work = new_work(root);
    REQUIRE(work->type(Work::Text::title, "t", "Mine").empty());
    REQUIRE(work->save_now());
    const fs::path file = work->folder() / "text" / "en.json";
    std::ofstream(file, std::ios::binary)
        << R"({"title": "Theirs", "map.briefing": "a", "end.title": "b", "end.text": "c"})";
    work->look_outside();
    REQUIRE(work->lamp() == Work::Lamp::outside);
    const auto kept_title = [&] {  // as the editor finds it after a crash
        const auto again = Work::open(work->folder(), root, test::made_up_look());
        REQUIRE(again.has_value());
        CHECK((*again)->lamp() == Work::Lamp::outside);  // and it asks again
        return (*again)->plan().title;
    };
    REQUIRE(work->type(Work::Text::title, "t", "An hour of work").empty());
    work->tick(299'000);
    REQUIRE(work->type(Work::Text::title, "t", "An hour of work and more").empty());  // typing on does not put it off
    work->tick(1000);
    CHECK(kept_title() == "An hour of work and more");
    CHECK(work->lamp() == Work::Lamp::outside);
    CHECK(campaign::read_folder(work->folder())->find("text/en.json")->find("Theirs") != std::string::npos);
    REQUIRE(work->type(Work::Text::title, "t", "Another hour").empty());
    work->tick(300'000);
    CHECK(kept_title() == "Another hour");
    // One copy of the state before the question, none for each time.
    CHECK(test::copies_in(copies_folder(root) / work->folder().filename()).size() == 1);
    REQUIRE(test::answer(*work, false).empty());
    CHECK(work->lamp() == Work::Lamp::saved);
}

TEST_CASE("guide: a damaged saving is told, also when the files cannot be read at that moment (#2890)",
          "[editor][guide]") {
    const fs::path root = test::own_root("guide-two-notes");
    const auto work = new_work(root);
    REQUIRE(work->type(Work::Text::title, "t", "Mine").empty());
    REQUIRE(work->save_now());
    const fs::path file = work->folder() / "text" / "en.json";
    std::ofstream(file, std::ios::binary) << R"({"title": "Theirs"})";
    work->look_outside();
    REQUIRE(work->lamp() == Work::Lamp::outside);
    std::ofstream(Copies{copies_folder(root) / work->folder().filename()}.state(), std::ios::binary) << "damaged";
    (void)work->take_note();
    test::HeldFile held{file};
    if (std::ifstream{file}) {
        SKIP("this user reads every file");
    }
    CHECK_FALSE(work->question());
    CHECK_FALSE(work->question());  // the same reason once more is said once
    const Words told = work->take_note();
    INFO(told.en << "\n" << told.de);
    CHECK(told.en.find("saved-damaged.omcampaign") != std::string::npos);
    CHECK(told.de.find("saved-damaged.omcampaign") != std::string::npos);
    const std::size_t first = told.en.find("en.json");
    REQUIRE(first != std::string::npos);
    CHECK(told.de.find("en.json") != std::string::npos);
    CHECK(told.en.find("en.json", first + 1) == std::string::npos);
}
