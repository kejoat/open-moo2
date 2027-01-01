// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a review of the campaign editor's guide found (#1638), without its pages: saving, promises, stars that move.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

#include "../test_tmp.hpp"
#include "kept_copies.hpp"
#include "made_up_galaxy.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/work.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
namespace fs = std::filesystem;

namespace {

std::unique_ptr<Work> new_work(const fs::path& folder = {}) {
    auto work = Work::begin("en", folder, 100, test::made_up_look());
    REQUIRE(work.has_value());
    return std::move(*work);
}
Plan with(const Work& work, Card card) {
    Plan to = work.plan();
    auto task = new_task(card, to, work.galaxy(), false);
    REQUIRE(task.has_value());
    to.tasks.push_back(*task);
    return to;
}

}  // namespace

TEST_CASE("guide: a value that is set back is saved, too", "[editor][guide][review]") {
    const fs::path root = test::unique_root("guide-back");
    const auto work = new_work(root);
    Task t = work->plan().tasks.front();
    const auto set = [&](bool must) {
        t.must = must;
        REQUIRE(work->set_field("must", t, FieldKind::must).empty());
        CHECK(work->lamp() == Work::Lamp::saving);
        work->tick(3000);
        REQUIRE(work->lamp() == Work::Lamp::saved);
        const auto on_disk = Work::open(work->folder(), root, test::made_up_look());
        REQUIRE(on_disk.has_value());
        CHECK((*on_disk)->plan() == work->plan());
    };
    set(false);
    set(true);  // back at the beginning: the document is the same, the file was not
}

TEST_CASE("guide: a campaign with the name of a device gets a folder that every system makes (#2145)",
          "[editor][guide]") {
    const fs::path root = test::unique_root("guide-device");
    fs::create_directories(root / "work" / "con_2");
    for (const auto& [title, folder] :
         {std::pair{"CON", "con_3"}, std::pair{"lpt9", "lpt9_2"}, std::pair{"Com", "com"}}) {
        CAPTURE(title);
        const auto work = new_work(root);
        REQUIRE(work->type(Work::Text::title, "t", title).empty());
        REQUIRE(work->save_now());
        CHECK(work->folder().filename() == folder);
        const auto on_disk = Work::open(work->folder(), root, test::made_up_look());
        REQUIRE(on_disk.has_value());
        CHECK((*on_disk)->plan().title == title);
    }
    fs::remove_all(root);
}

// A full disk: the folder is made, no file gets into it, and it is the same one at every try: nothing is taken away,
// for somebody else may have put something there. Once this was a path too long for Windows, which the program can use
// now (#2094).
TEST_CASE("guide: a folder in which nothing can be written stays the only one", "[editor][guide][review]") {
    const fs::path root = test::unique_root("guide-disk-full");
    const auto work = new_work(root);
    REQUIRE(work->type(Work::Text::title, "t", "Mine").empty());
    {
        const DiskFullAfter full{0};
        for (int n = 0; n < 4; ++n) {
            work->tick(5000);
            CHECK(work->lamp() == Work::Lamp::not_saved);
        }
        CHECK(std::distance(fs::directory_iterator(root / "work"), fs::directory_iterator()) == 1);
        CHECK(fs::is_empty(fs::directory_iterator(root / "work")->path()));
    }
    CHECK(work->save_now());
    CHECK(std::distance(fs::directory_iterator(root / "work"), fs::directory_iterator()) == 1);
    fs::remove_all(root);
}

TEST_CASE("guide: less time than the way takes is no promise", "[editor][guide][review]") {
    const auto work = new_work();
    CHECK(work->advice().text.en == "No mistake found.");  // only what was looked at
    CHECK(work->advice().text.de == "Kein Fehler gefunden.");
    Plan to = work->plan();
    to.tasks = {{.id = "hold", .card = Card::hold, .count = 4, .hold = 1, .until = 1}};
    REQUIRE(work->change("c", to).empty());
    CHECK(work->advice().kind == Advice::Kind::look);
    REQUIRE(work->advice().repaired.has_value());
    REQUIRE(work->change("c", *work->advice().repaired).empty());
    CHECK(work->advice().kind == Advice::Kind::fine);
}

// The count of systems may be 1: the sentence names the number behind the thing (#1936).
TEST_CASE("guide: too many systems to hold are told without a wrong plural", "[editor][guide][review]") {
    const auto work = new_work();
    Plan to = work->plan();
    to.tasks = {{.id = "hold", .card = Card::hold, .count = 72, .hold = 1, .until = 400}};
    REQUIRE(work->change("c", to).empty());
    CHECK(work->advice().text.en.starts_with("Systems you can settle in this galaxy: "));
    CHECK(work->advice().text.de.starts_with("Besiedelbare Systeme in dieser Galaxie: "));
    CHECK(work->advice().text.de.ends_with("Das Ziel verlangt 72."));
}

// An open race reads as words of the sentence, not as "with random" (review of #1936).
TEST_CASE("guide: a treaty with a race that is left open reads as a sentence", "[editor][guide][review]") {
    Plan plan;
    plan.rivals = {{.id = "r", .race = -1}};
    Task t;
    t.card = Card::ally;
    t.rival = "r";
    const auto words = [&](bool german) {
        std::string out;
        for (const Piece& p : sentence_of(t, plan, {"random"}, german)) {
            out += p.text + " ";
        }
        return out;
    };
    CHECK(words(false).find("with a random race") != std::string::npos);
    CHECK(words(true).find("mit einem zufälligen Volk") != std::string::npos);
}

TEST_CASE("guide: a star the author chose stays when only the peoples change", "[editor][guide][review]") {
    const auto work = new_work();
    REQUIRE(work->change("c", with(*work, Card::settle)).empty());
    const GalaxyFacts& galaxy = work->galaxy();
    int far = -1;
    for (int s = 0; s < static_cast<int>(galaxy.stars.size()); ++s) {
        const StarFact& f = galaxy.stars[static_cast<std::size_t>(s)];
        far = f.can_be_settled() && f.home < 0 && s != work->plan().tasks.back().star ? s : far;
    }
    REQUIRE(far >= 0);
    Task moved = work->plan().tasks.back();
    moved.star = far;
    REQUIRE(work->set_field("s", moved, FieldKind::star).empty());
    Plan to = work->plan();
    to.race = 3;
    REQUIRE(work->change("r", to).empty());
    CHECK(work->plan().tasks.back().star == far);
    to = work->plan();
    to.rivals.front().race = 4;
    REQUIRE(work->change("r", to).empty());
    CHECK(work->plan().tasks.back().star == far);
}

TEST_CASE("guide: more goals than the page has room for are kept by every change", "[editor][guide][review]") {
    const auto work = new_work();
    Plan to = work->plan();
    for (std::size_t n = 0; n < kMostTasks; ++n) {
        to.tasks.push_back(*new_task(Card::survive, to, work->galaxy(), false));
    }
    const auto document = new_document(to);
    REQUIRE(document.has_value());
    const auto plan = read_plan(*document);
    REQUIRE(plan.has_value());
    CHECK(plan->tasks.size() == kMostTasks + 1);
    Document changed = *document;
    Plan other = *plan;
    other.tasks.front().must = false;
    REQUIRE(change_plan(changed, "c", other).has_value());
    CHECK(read_plan(changed)->tasks == other.tasks);
}

TEST_CASE("guide: a blank at the end of a star's name goes, the name stays", "[editor][guide][review]") {
    const auto work = new_work();
    REQUIRE(work->change("c", with(*work, Card::settle)).empty());
    const std::string place = work->plan().tasks.back().place;
    const std::size_t steps = work->document().steps();
    for (const char* name : {"Lantern", "Lantern "}) {
        REQUIRE(work->type(Work::Text::place, "n", name, place).empty());
        CHECK(work->advice().kind != Advice::Kind::stop);  // the next word may follow
    }
    work->finish_typing();
    CHECK(work->plan().tasks.back().name == "Lantern");
    CHECK(work->document().steps() == steps + 1);
    CHECK(campaign::open_package(work->document().files()).has_value());
}

TEST_CASE("guide: a treaty with a people that signs none is no goal", "[editor][guide][review]") {
    const auto work = new_work();
    REQUIRE(work->change("c", with(*work, Card::ally)).empty());
    CHECK(work->advice().kind == Advice::Kind::fine);
    const auto rival_is = [&](std::size_t rival, int race) {
        Plan to = work->plan();
        to.rivals[rival].race = race;
        REQUIRE(work->change("r", to).empty());
    };
    const auto repair = [&] {
        REQUIRE(work->advice().kind == Advice::Kind::look);
        REQUIRE(work->advice().repaired.has_value());
        REQUIRE(work->change("c", *work->advice().repaired).empty());
        CHECK(work->advice().kind == Advice::Kind::fine);
        CHECK(campaign::open_package(work->document().files()).has_value());
    };
    rival_is(0, 11);
    // Nobody else is there: an enemy then. And the card offers nobody.
    CHECK_FALSE(new_task(Card::ally, work->plan(), work->galaxy(), false).has_value());
    repair();
    CHECK(work->plan().tasks.back().card == Card::destroy);
    REQUIRE(work->undo());
    // With another opponent the treaty goes to that one.
    Plan to = work->plan();
    to.rivals.push_back({.id = "b", .race = 2});
    REQUIRE(work->change("r", to).empty());
    CHECK(new_task(Card::ally, work->plan(), work->galaxy(), false)->rival == "b");
    repair();
    CHECK(work->plan().tasks.back().rival == "b");
    // The player's own people can be the one that signs nothing.
    to = work->plan();
    to.race = 11;
    to.rivals.front().race = 3;
    REQUIRE(work->change("r", to).empty());
    repair();
    CHECK(work->plan().tasks.back().card == Card::destroy);
}

TEST_CASE("guide: at the end the own version of files changed outside is kept beside them", "[editor][guide][review]") {
    const fs::path root = test::unique_root("guide-rescue");
    const auto work = new_work(root);
    REQUIRE(work->type(Work::Text::title, "t", "Mine").empty());
    REQUIRE(work->rescue());
    CHECK(work->lamp() == Work::Lamp::saved);
    REQUIRE(work->type(Work::Text::title, "t", "Mine and better").empty());
    const std::string theirs = R"({"title": "Theirs", "map.briefing": "a", "end.title": "b", "end.text": "c"})";
    std::ofstream(work->folder() / "text" / "en.json", std::ios::binary) << theirs;
    CHECK(work->rescue());
    CHECK(work->rescue());  // once is enough
    CHECK(*campaign::read_folder(work->folder())->find("text/en.json") == theirs);
    const auto state = read_version(Copies{copies_folder(root) / work->folder().filename()}.state());
    REQUIRE(state);
    int mine = state->files.find("text/en.json")->find("Mine and better") != std::string::npos ? 1 : 0;
    for (const test::Copy& copy : test::copies_in(copies_folder(root) / work->folder().filename())) {
        const std::string* text = copy.version.files.find("text/en.json");
        mine += text->find("Mine and better") != std::string::npos ? 1 : 0;
    }
    CHECK(mine == 1);
}
