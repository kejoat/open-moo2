// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Ways in which the campaign editor lost or mixed up a text of its author, or refused a step it should have done, each
// by itself (#2751 to #2764): names that only look like those of texts, slips by hand, other programs in the same
// moment, a file that is nearly full. text_rule_test.cpp has the rule itself, text_walk_test.cpp looks at all of it at
// random.
#include <algorithm>
#include <array>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "kept_copies.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/editor/copies.hpp"
#include "openmoo2/editor/ids.hpp"
#include "text_bench.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
using namespace openmoo2::test;
namespace fs = std::filesystem;

namespace {

struct Stopped : std::runtime_error {
    Stopped() : std::runtime_error("the program ends here") {}
};

// The versions of a text that lie among the copies of the campaign.
std::vector<std::string> copied(const Bench& b, const std::string& file, const std::string& name) {
    std::vector<std::string> out;
    for (const test::Copy& c : test::copies_in(copies_folder(b.root) / b.folder().filename())) {
        const std::string* text = c.version.files.find(file);
        const JsonValue* words = nullptr;
        const JsonValue all = text != nullptr ? json(*text) : JsonValue{};
        words = all.is_object() ? all.find(name) : nullptr;
        out.push_back(words != nullptr ? words->string : std::string{"-"});
    }
    return out;
}
bool has(const std::vector<std::string>& list, std::string_view word) {
    return std::ranges::find(list, word) != list.end();
}

}  // namespace

// ---- what goes with a part ------------------------------------------------------------------------------------------

TEST_CASE("text loss: a draft that is called like a word of the file stays when a station goes (#2751)",
          "[editor][texts][loss]") {
    Bench b;
    b.by_hand({words(kDe, "sequence", "My draft"), words(kEn, "victory", "Another draft"),
               words(kDe, "text", "A third one")});
    const auto scene = b.work->add_station("add", StationKind::scene, "map");
    REQUIRE(scene.fault.empty());
    REQUIRE(b.work->change_chart("remove", [&](const ChartEdit& e) { return e.remove(scene.station); }).fault.empty());
    CHECK(b.work->chart().find(scene.station) == nullptr);
    const std::string end = b.work->chart().find("map")->ways.front().to;
    REQUIRE(b.work->change_chart("remove", [&](const ChartEdit& e) { return e.remove(end); }).fault.empty());
    REQUIRE(b.work->tell_story("story", Story::two_maps).fault.empty());
    CHECK(b.at(kDe, "sequence") == "My draft");
    CHECK(b.at(kEn, "victory") == "Another draft");
    CHECK(b.at(kDe, "text") == "A third one");
}

TEST_CASE("text loss: a list in the place of a translation stays when its page goes (#2752)", "[editor][texts][loss]") {
    Bench b;
    const auto scene = b.work->add_station("add", StationKind::scene, "map");
    REQUIRE(scene.fault.empty());
    REQUIRE(b.work->change_chart("page", [&](const ChartEdit& e) { return e.add_page(scene.station); }).fault.empty());
    const auto page = [&](std::size_t n) {
        return b.key(page_of(b.work->document(), *b.work->chart().find(scene.station), n).named);
    };
    const std::string first = page(0), second = page(1);
    b.by_hand({set_value({kDe, first}, json(R"(["keep"])")), words(kDe, second, "Zwei")});
    REQUIRE(b.work->change_chart("page", [&](const ChartEdit& e) { return e.remove_page(scene.station, 0); })
                .fault.empty());
    CHECK(page(0) == second);
    CHECK(b.at(kEn, first) == "-");
    const JsonValue* slip = b.work->document().find({kDe, first});
    REQUIRE(slip != nullptr);
    CHECK(slip->is_array());
    CHECK(b.at(kDe, second) == "Zwei");
    // The same for the name of a star that is left empty, and for a whole station.
    REQUIRE(b.work->change_chart("remove", [&](const ChartEdit& e) { return e.remove(scene.station); }).fault.empty());
    CHECK(b.work->document().find({kDe, first}) != nullptr);
    CHECK(b.at(kDe, second) == "-");
}

TEST_CASE("text loss: an event goes whose message is also the title of its map (#2761)", "[editor][rules][loss]") {
    Bench b;
    REQUIRE(b.work->change_rules("e", "map", [](const RuleEdit& e) { return e.add_event(EventCard::message); })
                .fault.empty());
    const Path title = b.in_map({std::string{"title"}});
    const Path message =
        b.in_map({std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{0}, std::string{"text"}});
    const std::string shared = b.key(message);
    REQUIRE_FALSE(shared.empty());
    b.by_hand({set_value(title, text_value(shared)), words(kDe, shared, "Beides")});
    const std::string before = b.said(title, kEn);
    const auto did = b.work->change_rules(
        "remove", "map", [](const RuleEdit& e) { return e.remove({std::string{"triggers"}, std::size_t{0}}); });
    INFO(did.fault.en);
    CHECK(did.fault.empty());
    CHECK(b.work->document().find(message) == nullptr);
    CHECK(b.said(title, kEn) == before);
    CHECK(b.said(title, kDe) == "Beides");
}

// ---- texts that several parts show ----------------------------------------------------------------------------------

TEST_CASE("text loss: a scene that shows the second text of a guide gets one of its own (#2756)",
          "[editor][texts][loss]") {
    Bench b;
    const auto scene = b.work->add_station("add", StationKind::scene, "map");
    REQUIRE(scene.fault.empty());
    const auto page = [&] { return page_of(b.work->document(), *b.work->chart().find(scene.station)).named; };
    b.by_hand({set_value(b.in_map({std::string{"guide"}}), json(R"({ "steps": [
                   { "id": "one", "pages": [{ "text": "lead" }], "way": [{ "on": "galaxy-map" }] }] })")),
               words(kEn, "lead", "Look"), words(kEn, "lead.light", "Look at the light"),
               words(kDe, "lead.light", "Schau zum Licht"), set_value(page(), text_value("lead.light"))});
    REQUIRE(b.work->type_text("t", page(), "In the dark", {}).empty());
    b.work->finish_typing();
    CHECK(b.at(kEn, "lead.light") == "Look at the light");
    CHECK(b.key(page()) != "lead.light");
    CHECK(b.said(page(), kEn) == "In the dark");
    CHECK(b.said(page(), kDe) == "Schau zum Licht");
    // And it stays for the guide when the scene goes.
    b.by_hand({set_value(page(), text_value("lead.light"))});
    REQUIRE(b.work->change_chart("remove", [&](const ChartEdit& e) { return e.remove(scene.station); }).fault.empty());
    CHECK(b.at(kEn, "lead.light") == "Look at the light");
    CHECK(b.at(kDe, "lead.light") == "Schau zum Licht");
}

TEST_CASE("text loss: an ending called like the campaign keeps its title (#2757)", "[editor][texts][loss]") {
    Bench b;
    const std::string title = b.key(kTitle);
    const Path of_map = b.in_map({std::string{"title"}});
    Path of_end = b.end();
    of_end.resize(3);  // campaign.json, nodes, its number
    of_end.emplace_back(std::string{"title"});
    b.by_hand(
        {words(kEn, title, "The long way"), words(kDe, title, "Der lange Weg"), set_value(of_end, text_value(title))});
    REQUIRE(b.key(of_map) == title);
    REQUIRE(b.work->type_title("t", {}, "The other way").empty());
    b.work->finish_typing();
    CHECK(b.said(kTitle, kEn) == "The other way");
    CHECK(b.said(of_map, kEn) == "The other way");  // it has no name of its own
    CHECK(b.said(of_end, kEn) == "The long way");
    for (const Path& at : {kTitle, of_map, of_end}) {
        CHECK(b.said(at, kDe) == "Der lange Weg");
    }
}

// ---- words of the program -------------------------------------------------------------------------------------------

TEST_CASE("text loss: the words of an ending follow the goals, whoever wrote those before the map (#2762)",
          "[editor][rules][loss]") {
    Bench b;
    REQUIRE(b.work->type(Work::Text::begin, "t", "My own words").empty());
    b.work->finish_typing();
    REQUIRE(b.work->plan().end == own_end(b.work->plan()));
    const std::string before = b.work->plan().end;
    const auto step = [&](const std::function<RuleResult(const RuleEdit&)>& make) {
        const auto did = b.work->change_rules("goal", "map", make);
        INFO(did.fault.en);
        REQUIRE(did.fault.empty());
        CHECK(b.work->plan().begin == "My own words");
        CHECK(b.work->plan().end == own_end(b.work->plan()));
    };
    for (const char* name : {"eliminated", "treasury", "owns_systems"}) {
        step([&](const RuleEdit& e) { return e.add_goal(*condition_form(name)); });
    }
    step([](const RuleEdit& e) { return e.remove({std::string{"goals"}, std::size_t{0}}); });
    CHECK(b.work->plan().end != before);
}

TEST_CASE("text loss: the program's words on one of several pages of an ending follow the goals, too (#2798)",
          "[editor][rules][loss]") {
    Bench b;
    const std::string end = b.work->chart().find("map")->ways.front().to;
    REQUIRE(b.work->change_chart("page", [&](const ChartEdit& e) { return e.add_page(end); }).fault.empty());
    REQUIRE(b.work->change_chart("page", [&](const ChartEdit& e) { return e.add_page(end); }).fault.empty());
    const auto page = [&](std::size_t n) { return page_of(b.work->document(), *b.work->chart().find(end), n); };
    REQUIRE(b.work->type_text("t", page(1).named, "My own page", {}).empty());
    b.work->finish_typing();
    const std::string before = page(0).words, last = page(2).words;
    REQUIRE(before == own_end(b.work->plan()));
    REQUIRE_FALSE(b.work->plan().ends);  // the guide shows no such ending
    const auto follows = [&] {
        CHECK(page(0).words == own_end(b.work->plan()));
        CHECK(page(1).words == "My own page");
        CHECK(page(2).words == last);
    };
    SECTION("a goal of the page of the rules") {
        for (const char* name : {"eliminated", "treasury"}) {
            const auto did = b.work->change_rules("goal", "map",
                                                  [&](const RuleEdit& e) { return e.add_goal(*condition_form(name)); });
            INFO(did.fault.en);
            REQUIRE(did.fault.empty());
            follows();
        }
        const auto did = b.work->change_rules(
            "goal", "map", [](const RuleEdit& e) { return e.remove({std::string{"goals"}, std::size_t{0}}); });
        REQUIRE(did.fault.empty());
        follows();
        CHECK(page(0).words != before);
        for (int n = 0; n < 3; ++n) {  // one step each
            REQUIRE(b.work->undo());
        }
        CHECK(page(0).words == before);
    }
    SECTION("a goal of the guide") {
        Plan to = b.work->plan();
        to.tasks.push_back(to.tasks.front());
        to.tasks.back().id = "conquest";
        to.tasks.back().card = Card::destroy;
        to.tasks.back().rival = to.rivals.front().id;
        to.tasks.back().must = true;
        const Words fault = b.work->change("goal", to);
        INFO(fault.en);
        REQUIRE(fault.empty());
        follows();
        CHECK(page(0).words != before);
        REQUIRE(b.work->undo());
        CHECK(page(0).words == before);
    }
    SECTION("words that another part shows, too, stay there") {
        const Path map_title = b.in_map({std::string{"title"}});
        b.by_hand({set_value(map_title, text_value(b.key(page(0).named)))});
        const auto did = b.work->change_rules(
            "goal", "map", [&](const RuleEdit& e) { return e.add_goal(*condition_form("eliminated")); });
        INFO(did.fault.en);
        REQUIRE(did.fault.empty());
        follows();
        CHECK(page(0).words != before);
        CHECK(b.said(map_title, kEn) == before);
    }
    SECTION("words of the author on the first page stay") {
        REQUIRE(b.work->type_text("t", page(0).named, "My end", {}).empty());
        b.work->finish_typing();
        const auto did = b.work->change_rules(
            "goal", "map", [&](const RuleEdit& e) { return e.add_goal(*condition_form("eliminated")); });
        REQUIRE(did.fault.empty());
        CHECK(page(0).words == "My end");
    }
}

TEST_CASE("text loss: what has no room in the file leaves the text as it was, and the page says so (#2758)",
          "[editor][texts][loss]") {
    Bench b;
    const std::string begin = b.key(b.begin());
    Document document = b.work->document();
    REQUIRE(document.change("one letter", {words(kEn, begin, "X")}).has_value());
    for (int n = 0;; ++n) {  // drafts until only a few letters more have room
        constexpr std::size_t kLeft = 40, kRound = 32;
        const std::size_t now = document.file_text(kEn).size();
        if (now + kLeft + kRound >= campaign::kMaxTextFile) {
            break;
        }
        const std::size_t room = std::min<std::size_t>(campaign::kMaxTextFile - now - kLeft - kRound, 4000);
        REQUIRE(document.change("fill", {words(kEn, std::format("draft.{}", n), std::string(room, 'd'))}).has_value());
    }
    std::vector<Command> all;
    all.push_back(set_value({kEn}, *document.find({kEn})));
    b.by_hand(std::move(all));
    REQUIRE(b.work->take_note().empty());
    REQUIRE(own_begin(b.work->plan()).size() > 80);
    REQUIRE(b.work->type(Work::Text::begin, "t", "").empty());
    b.work->finish_typing();
    CHECK(b.at(kEn, begin) == "X");
    CHECK(b.work->plan().begin == "X");
    const Words note = b.work->take_note();
    CHECK(note.en.starts_with("The text says again what it said before"));
    CHECK(note.de.starts_with("Der Text sagt wieder, was er vorher sagte"));
    CHECK(b.work->take_note().empty());  // once
    CHECK(b.work->undo_name().empty());
    CHECK(b.work->redo_name().empty());
    REQUIRE(b.work->save_now());
    CHECK(b.on_disk(kEn, begin) == "X");
}

// ---- other programs in the same moment ------------------------------------------------------------------------------

TEST_CASE("text loss: nobody goes on with half of what another program was saving (#2753)",
          "[editor][texts][loss][files]") {
    std::size_t halves = 0;
    for (int stop = 1; stop <= 24; ++stop) {
        for (const bool take : {true, false}) {
            INFO("stopped before step " << stop << (take ? ", TAKE IT" : ", KEEP MINE"));
            Bench b;
            const std::string title = b.key(kTitle);
            b.by_hand({words(kEn, title, "Old"), words(kDe, title, "Alt")});
            bool cut = false;
            {
                auto theirs = Work::open(b.folder(), b.root, made_up_look());
                REQUIRE(theirs.has_value());
                REQUIRE((*theirs)->type_title("t", {}, "New").empty());
                REQUIRE((*theirs)->type_translation("t", title, "de", "Neu").empty());
                int left = stop;
                try {
                    const BeforeEachStep end{[&left] {
                        if (--left == 0) {
                            throw Stopped{};
                        }
                    }};
                    (void)(*theirs)->save_now();  // no macro: it would catch what ends the program
                } catch (const Stopped&) {
                    cut = true;
                }
            }
            if (!cut) {
                continue;
            }
            const bool half = (b.on_disk(kEn, title) == "New") != (b.on_disk(kDe, title) == "Neu");
            halves += half ? std::size_t{1} : std::size_t{0};
            REQUIRE(b.work->type(Work::Text::begin, "t", "Mine").empty());
            b.work->look_outside();
            if (b.work->lamp() != Work::Lamp::outside) {  // nothing shows yet, but it may be noted what was to come
                (void)b.work->save_now();
            }
            if (b.work->lamp() == Work::Lamp::outside) {
                const Words fault = test::answer(*b.work, take);
                INFO(fault.en);
                REQUIRE(fault.empty());
            }
            const std::string en = b.at(kEn, title), de = b.at(kDe, title);
            CHECK((en == "New") == (de == "Neu"));
            // Once a file was changed the other one has got a state, and what it says is not lost.
            const bool theirs_there = en == "New" || has(copied(b, kEn, title), "New");
            const bool theirs_whole = de == "Neu" || has(copied(b, kDe, title), "Neu");
            CHECK(theirs_there == theirs_whole);
            if (half) {
                CHECK(theirs_there);
            }
        }
    }
    CHECK(halves >= 2);  // the case was there
}

TEST_CASE("text loss: two programs that close in the same second keep two versions (#2754)",
          "[editor][texts][loss][files]") {
    for (int step = 1; step <= 2; ++step) {
        INFO("the second one begins before step " << step << " of the first one");
        Bench b;
        const std::string title = b.key(kTitle);
        b.by_hand({words(kEn, title, "Old")});
        auto opened = Work::open(b.folder(), b.root, made_up_look());
        REQUIRE(opened.has_value());
        Work& theirs = **opened;
        REQUIRE(b.work->type_title("t", {}, "Mine").empty());
        REQUIRE(theirs.type_title("t", {}, "Theirs").empty());
        std::ofstream(b.folder() / "text" / "de.json", std::ios::binary) << R"({ "noted": "By a third one" })";
        b.work->look_outside();
        theirs.look_outside();
        std::atomic<bool> done{false};
        std::thread second;
        const std::thread::id here = std::this_thread::get_id();
        int left = step;
        bool mine = false, other = false;
        {
            const BeforeEachStep then{[&] {
                if (std::this_thread::get_id() != here || --left != 0) {
                    return;
                }
                second = std::thread([&] {
                    other = theirs.rescue();
                    done = true;
                });
                for (int n = 0; n < 100 && !done; ++n) {
                    std::this_thread::sleep_for(std::chrono::milliseconds{1});
                }
            }};
            mine = b.work->rescue();
            REQUIRE(second.joinable());
            second.join();
        }
        CHECK(mine);
        CHECK(other);
        std::vector<std::string> all = copied(b, kEn, title);
        const auto state =
            read_version(Copies{copies_folder(b.root) / b.folder().filename()}.state());  // one of the two is there
        REQUIRE(state);
        const JsonValue texts = json(*state->files.find(kEn));
        all.push_back(texts.find(title)->string);
        CHECK(has(all, "Mine"));
        CHECK(has(all, "Theirs"));
    }
}

TEST_CASE("text loss: the first saving of a new campaign sees what somebody else writes there (#2755)",
          "[editor][texts][loss][files]") {
    Bench b;
    fs::path file;
    {
        const BeforeEachStep other{[&] {
            const fs::path folder = fs::directory_iterator(work_folder(b.root))->path();
            if (file.empty() && fs::exists(folder / "campaign.json")) {  // everything is there, just now
                file = folder / "text" / "de.json";
                std::ofstream(file, std::ios::binary) << R"({ "noted": "By somebody else" })";
            }
        }};
        (void)b.work->save_now();
    }
    REQUIRE_FALSE(file.empty());
    b.work->look_outside();
    CHECK(b.work->lamp() == Work::Lamp::outside);
    b.work->tick(60'000);
    REQUIRE(fs::exists(file));
    CHECK(b.on_disk(kDe, "noted") == "By somebody else");
    REQUIRE(test::answer(*b.work, false).empty());
    CHECK(b.on_disk(kDe, "noted") == "-");
    std::vector<std::string> notes;
    for (const test::Copy& c : test::copies_in(copies_folder(b.root) / b.work->folder().filename())) {
        const std::string* german = c.version.files.find(kDe);
        notes.push_back(german != nullptr ? *german : std::string{});
    }
    CHECK(std::ranges::any_of(notes,
                              [](const std::string& n) { return n.find("By somebody else") != std::string::npos; }));
}

// ---- what else ------------------------------------------------------------------------------------------------------

TEST_CASE("text loss review: another people is refused while a map by hand gives the player technologies (#2759)",
          "[editor][plan][loss]") {
    for (const char* member : {"knows", "lacks"}) {
        INFO(member);
        Bench b;
        const std::string end = b.work->chart().find("map")->ways.front().to;
        const auto second = b.work->add_station("add", StationKind::map, end);
        REQUIRE(second.fault.empty());
        const auto in_second = [&](std::vector<Step> more) {
            more.insert(more.begin(), {kMainFile, std::string{"nodes"}, b.work->chart().find(second.station)->node});
            return more;
        };
        b.by_hand({set_value(in_second({std::string{"empires"}, std::size_t{0}, std::string{member}}), json("[40]")),
                   erase_value(in_second({std::string{"galaxy"}, std::string{"fingerprint"}}))});
        REQUIRE(b.work->plan_of(second.station) == nullptr);
        REQUIRE(b.work->show_map("map"));
        Plan plan = b.work->plan();
        plan.race = plan.race == 3 ? 4 : 3;
        const auto before = b.work->document().files().files;
        const Words fault = b.work->change("race", plan);
        CHECK(fault.en.find("was made by hand and fits this race only") != std::string::npos);
        CHECK(fault.de.find("wurde von Hand gemacht und gilt nur für dieses Volk") != std::string::npos);
        CHECK(b.work->document().files().files == before);
    }
}

TEST_CASE("text loss review: a repair pressed while typing mends the line that was pressed (#2763)",
          "[editor][chart][loss]") {
    Bench b;
    b.by_hand(
        {set_value(b.in_map({std::string{"places"}}),
                   json(R"([{ "id": "one", "star": 3, "name": "one" }, { "id": "two", "star": 4, "name": "two" }])")),
         words(kEn, "one", "Sol "), words(kEn, "two", "Farol "),
         set_value(b.in_map({std::string{"at_start"}}), json(R"([
                   { "do": "change_planet", "place": "one", "orbit": 1, "climate": 8, "minerals": 2 },
                   { "do": "change_planet", "place": "two", "orbit": 1, "climate": 8, "minerals": 2 }])"))});
    const auto second = std::ranges::find(b.work->points(), "two", &Point::text_key);
    INFO(b.points());
    REQUIRE(second != b.work->points().end());
    const Point pressed = *second;
    REQUIRE(b.work->type(Work::Text::begin, "t", "Somewhere else").empty());
    REQUIRE(b.work->repair("r", pressed).fault.empty());
    CHECK(b.at(kEn, "two") == "Farol");
    CHECK(b.at(kEn, "one") == "Sol ");
}

TEST_CASE("text loss review: a letter of a name asks the game once more than any other letter (#2765)",
          "[editor][rules][loss]") {
    Bench b;
    const auto secret = [](const RuleEdit& e) { return e.add_event(*effect_form("set_flag")); };
    REQUIRE(b.work->change_rules("secret", "map", secret).fault.empty());
    const std::string page =
        b.key(b.in_map({std::string{"briefing"}, std::string{"pages"}, std::size_t{0}, std::string{"text"}}));
    const Ids known = ids_of(b.work->document(), IdKind::variable, "map");
    REQUIRE_FALSE(known.empty());
    const std::string first = *known.begin();
    b.by_hand({words(kEn, page, "So many: {counter:" + first + "}!"),
               words(kDe, page, "So viele: {counter:" + first + "}!")});
    // What the page itself asks after every letter: twice when a mistake has a line.
    std::size_t before = times_judged();
    (void)b.work->document().check();
    const std::size_t shown = times_judged() - before;
    std::string now = first;
    const auto type = [&](const std::string& said) {
        before = times_judged();
        const auto done = b.work->type_id("a name", IdKind::variable, "map", now, said);
        REQUIRE(done.has_value());
        now = *done;
        CHECK(ids_of(b.work->document(), IdKind::variable, "map") == Ids{now});
        CHECK(b.at(kEn, page) == "So many: {counter:" + now + "}!");
        CHECK(b.at(kDe, page) == "So viele: {counter:" + now + "}!");
        return times_judged() - before;
    };
    CHECK(type("The") == shown + 2);  // and once for the name of before
    CHECK(type("The blue") == shown + 1);
    CHECK(type("The blue ones") == shown + 1);
    CHECK(now == "the_blue_ones");
    CHECK(type("") == shown);  // it is what it was
    CHECK(now == first);
    CHECK(type("Red") == shown + 1);
    b.work->finish_typing();
    REQUIRE(b.work->undo());  // all of it is one step
    CHECK(ids_of(b.work->document(), IdKind::variable, "map") == Ids{first});
    CHECK(b.at(kDe, page) == "So viele: {counter:" + first + "}!");
}

TEST_CASE("text loss review: SHOW ME finds the number that stands as a share in the file (#2764)",
          "[editor][showme][loss]") {
    Bench b;
    b.by_hand(
        {insert_value(b.in_map({std::string{"goals"}, std::size_t{0}}), json(R"({ "id": "share", "need": "optional",
        "when": { "is": "owns_systems", "who": "player", "of_start": 1001 } })"))});
    const auto point = std::ranges::find(b.work->points(), Advice::Kind::stop, &Point::kind);
    INFO(b.points());
    REQUIRE(point != b.work->points().end());
    const Target target = b.work->target_of(*point);
    CHECK(target.where == Target::Where::rule);
    CHECK(target.member == "count");
}
