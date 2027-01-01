// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The campaign editor where there is hardly any room left, and where a saving was cut off in a way that needs more than
// the note about it (#2783 to #2793): nothing an author has written goes without a word, and what cannot be is said.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "kept_copies.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/editor/copies.hpp"
#include "openmoo2/editor/ids.hpp"
#include "openmoo2/editor/storage.hpp"
#include "text_bench.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
using namespace openmoo2::test;
namespace fs = std::filesystem;

namespace {

struct Stopped : std::runtime_error {
    Stopped() : std::runtime_error("the program ends here") {}
};
// Something that writes, and the program ends before its step `at` on the disk. False = it was through before.
bool stopped_at(int at, const std::function<void()>& act) {
    try {
        const BeforeEachStep end{[&at] {
            if (--at == 0) {
                throw Stopped{};
            }
        }};
        act();
    } catch (const Stopped&) {
        return true;
    }
    return false;
}

std::string bytes_of_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void write_file(const fs::path& file, std::string_view text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
}
fs::path copies_of(const Bench& b) {
    const bool named = b.work != nullptr && !b.work->folder().empty();  // a new campaign has the name of its title
    return copies_folder(b.root) / (named ? b.work->folder() : b.folder()).filename();
}
// Whether a copy has these words somewhere in this file.
bool a_copy_has(const Bench& b, const std::string& file, std::string_view words) {
    const auto list = test::copies_in(copies_of(b));
    return std::ranges::any_of(list, [&](const test::Copy& c) {
        const std::string* text = c.version.files.find(file);
        return text != nullptr && text->find(words) != std::string::npos;
    });
}
// Somebody saves two new titles and is stopped at that step; empty = he was through, or nothing of it was in a file
// yet.
bool stopped_between_files(const Bench& b, const std::string& title, int at) {
    auto theirs = Work::open(b.folder(), b.root, made_up_look());
    REQUIRE(theirs.has_value());
    REQUIRE((*theirs)->type_title("t", {}, "New").empty());
    REQUIRE((*theirs)->type_translation("t", title, "de", "Neu").empty());
    const bool cut = stopped_at(at, [&] { (void)(*theirs)->save_now(); });
    return cut && (b.on_disk(kEn, title) == "New") != (b.on_disk(kDe, title) == "Neu");
}

}  // namespace

// ---- a saving that was cut off --------------------------------------------------------------------------------------

TEST_CASE("text limits: after a failed saving the version of somebody else is known as his (#2784)",
          "[editor][texts][limits][files]") {
    std::size_t halves = 0;
    for (int at = 1; at <= 24; ++at) {
        INFO("the other one is stopped before step " << at);
        Bench b;
        const std::string title = b.key(kTitle);
        b.by_hand({words(kEn, title, "Old"), words(kDe, title, "Alt")});
        // The copy of the day is made, so what fails next is the state alone.
        REQUIRE(b.work->type(Work::Text::begin, "t", "Mine").empty());
        REQUIRE(b.work->save_now());
        REQUIRE(b.work->type(Work::Text::begin, "t", "Mine too").empty());
        REQUIRE(b.work->type_translation("t", b.key(b.begin()), "de", "Meins").empty());
        {
            const DiskFullAfter full{0, "saved.omcampaign"};
            CHECK_FALSE(b.work->save_now());
        }
        CHECK(b.work->lamp() == Work::Lamp::not_saved);
        if (!stopped_between_files(b, title, at)) {
            continue;
        }
        ++halves;
        b.work->look_outside();
        REQUIRE(b.work->lamp() == Work::Lamp::outside);
        REQUIRE(test::answer(*b.work, true).empty());
        CHECK(b.at(kEn, title) == "New");
        CHECK(b.at(kDe, title) == "Neu");
        CHECK(a_copy_has(b, kDe, "Meins"));
    }
    CHECK(halves >= 1);
}

TEST_CASE("text limits: the first saving takes no name that somebody else has, and removes nothing of his (#2785)",
          "[editor][texts][limits][files]") {
    const std::string theirs = R"({ "noted": "By somebody else" })";
    SECTION("his file was there before") {
        Bench b;
        fs::path file;
        {
            const BeforeEachStep first{[&] {
                if (file.empty()) {
                    file = fs::directory_iterator(work_folder(b.root))->path() / "text" / "de.json";
                    write_file(file, theirs);
                }
            }};
            CHECK(b.work->save_now());  // in the state it is whole
        }
        REQUIRE_FALSE(file.empty());
        CHECK(bytes_of_file(file) == theirs);
        b.work->tick(60'000);
        CHECK(b.work->lamp() == Work::Lamp::outside);
        b.work->tick(60'000);
        CHECK(bytes_of_file(file) == theirs);
        // The campaign is there whole already, and his file is a copy before it is written over.
        const auto state = read_version(Copies{copies_of(b)}.state());
        REQUIRE(state);
        CHECK(test::same_files(state->files, b.work->document().files()));
        REQUIRE(test::answer(*b.work, false).empty());
        CHECK(b.work->lamp() == Work::Lamp::saved);
        CHECK(a_copy_has(b, kDe, "By somebody else"));
    }
    SECTION("he changes one, and then the saving fails") {
        Bench b;
        fs::path file;
        {
            const DiskFullAfter full{0, "campaign.json"};
            const BeforeEachStep then{[&] {
                const fs::path german = fs::directory_iterator(work_folder(b.root))->path() / "text" / "de.json";
                if (file.empty() && fs::exists(german)) {  // it is written, the next one is not
                    file = german;
                    write_file(file, theirs);
                }
            }};
            CHECK(b.work->save_now());  // in the state it is whole
        }
        REQUIRE_FALSE(file.empty());
        CHECK(bytes_of_file(file) == theirs);
        b.work->tick(60'000);
        CHECK(b.work->lamp() == Work::Lamp::outside);
        CHECK(bytes_of_file(file) == theirs);
    }
    SECTION("a file has the name of the folder for the texts") {
        Bench b;
        fs::path file;
        {
            const BeforeEachStep first{[&] {
                if (file.empty()) {
                    file = fs::directory_iterator(work_folder(b.root))->path() / "text";
                    write_file(file, "a letter");
                }
            }};
            CHECK(b.work->save_now());
        }
        CHECK(b.work->lamp() == Work::Lamp::not_saved);
        CHECK(bytes_of_file(file) == "a letter");
    }
}

TEST_CASE("text limits: a saving of a very large campaign that was cut off goes on (#2788)",
          "[editor][texts][limits][files]") {
    Bench b;
    // Four languages, together nearly as much as a campaign may have. Then German grows and English shrinks.
    const auto of_size = [](std::size_t size) {
        JsonValue all;
        all.type = JsonValue::Type::object;
        for (std::size_t n = 0; size > 0; ++n) {
            const std::size_t part = std::min<std::size_t>(size, 3900);
            all.members.push_back({std::format("draft.{}", n), text_value(std::string(part, 'd'))});
            size -= part;
        }
        return all;
    };
    constexpr std::size_t kMuch = 1'000'000, kLess = 700'000;
    Document document = b.work->document();
    const auto put = [&](const std::string& file, std::size_t size) {
        JsonValue all = of_size(size);
        for (const JsonMember& m :
             document.find({file}) != nullptr ? document.find({file})->members : std::vector<JsonMember>{}) {
            if (!m.key.starts_with("draft.")) {
                all.members.push_back(m);
            }
        }
        const auto done = document.change("large", {set_value({file}, std::move(all))});
        INFO((done ? std::string{} : done.error().en));
        REQUIRE(done.has_value());
    };
    put(kEn, kMuch);
    put(kDe, kLess);
    put("text/fr.json", kMuch);
    put("text/it.json", kMuch);
    std::size_t room = campaign::kMaxPackedSize;
    for (const auto& [name, text] : document.files().files) {
        room -= text.size();
    }
    REQUIRE(room > 0);
    REQUIRE(room < campaign::kMaxPackedSize / 4);
    put("text/es.json", room - 60'000);  // too little for German to grow before English has shrunk
    std::vector<Command> all;
    for (const std::string& file : document.file_names()) {
        if (file.starts_with("text/")) {
            all.push_back(set_value({file}, *document.find({file})));
        }
    }
    b.by_hand(std::move(all));
    b.work.reset();
    const auto pristine = document.files().files;
    std::size_t halves = 0;
    for (int at = 1; at <= 30 && halves == 0; ++at) {
        fs::remove_all(copies_of(b));
        for (const auto& [name, text] : pristine) {
            write_file(b.folder() / name, text);
        }
        auto opened = Storage::open(b.folder(), copies_of(b));
        REQUIRE(opened.has_value());
        document = opened->document;
        put(kEn, kLess);  // first: else there is no room for more German
        put(kDe, kMuch);
        if (!stopped_at(at, [&] { (void)opened->storage.save(document, now()); })) {
            break;
        }
        // The new German beside the old English: together they are too much.
        if (bytes_of_file(b.folder() / kDe) == document.file_text(kDe) &&
            bytes_of_file(b.folder() / kEn) != document.file_text(kEn)) {
            ++halves;
            CHECK_FALSE(campaign::read_folder(b.folder()).has_value());
            const auto again = Storage::open(b.folder(), copies_of(b));
            INFO((again ? std::string{} : campaign::sentences_of(again.error())));
            REQUIRE(again.has_value());
            CHECK(again->document.files().files == document.files().files);
        }
    }
    CHECK(halves == 1);
}

TEST_CASE("text limits: who types on and on is saved after ten seconds all the same (#2840)",
          "[editor][texts][limits]") {
    Bench b;
    REQUIRE(b.work->save_now());
    int passed = 0;
    std::string words;
    for (; passed < 60'000 && b.work->folder().empty() == false; passed += 500) {
        words += "a";
        REQUIRE(b.work->type(Work::Text::begin, "t", words).empty());
        b.work->tick(500);  // never a second without a letter
        if (b.work->lamp() == Work::Lamp::saved) {
            break;
        }
    }
    CHECK(passed <= 10'000);
    CHECK(b.work->lamp() == Work::Lamp::saved);
}

// ---- hardly any room ------------------------------------------------------------------------------------------------

TEST_CASE("text limits: Undo in an emptied field takes one step back, not two (#2786)", "[editor][texts][limits]") {
    Bench b;
    const std::string begin = b.key(b.begin()), title = b.key(kTitle);
    b.fill(kEn, 40, {words(kEn, begin, "X")});
    REQUIRE(b.work->type_translation("a title", title, "de", "Titel").empty());
    b.work->finish_typing();
    REQUIRE(b.work->type(Work::Text::begin, "t", "").empty());
    REQUIRE(b.work->undo());
    CHECK(b.at(kEn, begin) == "X");
    CHECK(b.at(kDe, title) == "Titel");
    CHECK(b.work->undo_name() == "a title");
    CHECK_FALSE(b.work->take_note().empty());
    // The next one is that of the title.
    REQUIRE(b.work->undo());
    CHECK(b.at(kDe, title) == "-");
    REQUIRE(b.work->redo());
    CHECK(b.at(kDe, title) == "Titel");
}

TEST_CASE("text limits: a campaign gets no more languages than the game reads (#2787)",
          "[editor][texts][limits][files]") {
    Bench b;
    std::vector<Command> more;
    std::vector<std::string> codes;
    for (char second = 'a'; second <= 'z' && codes.size() < 28; ++second) {
        codes.push_back(std::string{"x"} + second);
    }
    for (char second = 'a'; second <= 'z' && codes.size() < 28; ++second) {
        codes.push_back(std::string{"y"} + second);
    }
    for (const std::string& code : codes) {
        more.push_back(set_value({"text/" + code + ".json"}, json("{}")));
    }
    b.by_hand(std::move(more));  // thirty with English and German
    const auto before = b.work->document().files().files;
    const auto did = b.work->begin_language("one more", "fr");
    CHECK(did.fault.en.find("more than 30 languages") != std::string::npos);
    CHECK(did.fault.de.find("mehr als 30 Sprachen") != std::string::npos);
    CHECK(b.work->document().files().files == before);
    // One whose file is there already is another matter.
    CHECK(b.work->begin_language("one of them", codes.front()).fault.empty());
    REQUIRE(b.work->save_now());
    CHECK(Work::open(b.folder(), b.root, made_up_look()).has_value());
    // The number is that of the game's reader.
    CHECK(campaign::read_folder(b.folder()).has_value());
    write_file(b.folder() / "text" / "fr.json", "{}");
    CHECK_FALSE(campaign::read_folder(b.folder()).has_value());
}

TEST_CASE("text limits: a letter without room leaves the name as it was typed so far (#2790)",
          "[editor][rules][limits]") {
    Bench b;
    REQUIRE(
        b.work->change_rules("secret", "map", [](const RuleEdit& e) { return e.add_event(*effect_form("set_flag")); })
            .fault.empty());
    const Ids known = ids_of(b.work->document(), IdKind::variable, "map");
    REQUIRE_FALSE(known.empty());
    const std::string first = *known.begin(), begin = b.key(b.begin());
    std::string many;
    for (int n = 0; n < 100; ++n) {
        many += "{counter:" + first + "} ";
    }
    b.fill(kEn, 400, {words(kEn, begin, many)});
    const auto now = [&] { return *ids_of(b.work->document(), IdKind::variable, "map").begin(); };
    const auto type = [&](const std::string& from, const std::string& said) {
        return b.work->type_id("a name", IdKind::variable, "map", from, said);
    };
    const std::string some = first + "ab", more = first + "abcdefgh";  // 200 letters more, 800 letters more
    REQUIRE(type(first, some).has_value());
    CHECK(now() == some);
    const auto refused = type(some, more);
    REQUIRE_FALSE(refused.has_value());
    CHECK_FALSE(refused.error().de.empty());
    CHECK(now() == some);
    CHECK(b.at(kEn, begin).starts_with("{counter:" + some + "}"));
    // It goes on from there, and all of it is one step.
    REQUIRE(type(some, first + "a").has_value());
    CHECK(now() == first + "a");
    b.work->finish_typing();
    REQUIRE(b.work->undo());
    CHECK(now() == first);
    CHECK(b.at(kEn, begin) == many);
}

TEST_CASE("text limits: the goals and the words about them change together or not at all (#2793)",
          "[editor][rules][limits]") {
    Bench b;
    b.fill(kEn, 20, {});
    REQUIRE(b.work->plan().end == own_end(b.work->plan()));
    // Something that can be done again stays so, whatever is refused.
    REQUIRE(b.work->type_translation("a title", b.key(kTitle), "de", "Titel").empty());
    REQUIRE(b.work->undo());
    REQUIRE(b.work->redo_name() == "a title");
    const auto before = b.work->document().files().files;
    std::size_t refused = 0;
    for (const char* name : {"treasury", "eliminated", "colonies", "owns_star"}) {
        const std::string again = b.work->redo_name();
        const auto did =
            b.work->change_rules("goal", "map", [&](const RuleEdit& e) { return e.add_goal(*condition_form(name)); });
        if (did.fault.empty()) {  // it needs no other words
            CHECK(b.work->plan().end == own_end(b.work->plan()));
            REQUIRE(b.work->undo());
            continue;
        }
        ++refused;
        CHECK_FALSE(did.fault.de.empty());
        CHECK(b.work->document().files().files == before);
        CHECK(b.work->plan().end == own_end(b.work->plan()));
        CHECK(b.work->redo_name() == again);
    }
    CHECK(refused >= 1);
}

TEST_CASE("text limits: a refused step leaves the one before, which was about the same (#2841)",
          "[editor][rules][limits]") {
    Bench b;
    const auto add = [](const RuleEdit& e) { return e.add_goal(*condition_form("colonies")); };
    REQUIRE(b.work->change_rules("a goal", "map", add, "the same").fault.empty());
    const auto files = b.work->document().files().files;
    const auto refuse = [](const RuleEdit&) { return RuleResult{Unexpected{Words{"no room", "kein Platz"}}}; };
    for (int n = 0; n < 2; ++n) {
        CHECK(b.work->change_rules("a goal", "map", refuse, "the same").fault.de == "kein Platz");
        CHECK(b.work->document().files().files == files);
        CHECK(b.work->undo_name() == "a goal");
    }
    // The next one goes on from where the first one began.
    REQUIRE(b.work->change_rules("a goal", "map", add, "the same").fault.empty());
    CHECK(b.work->document().files().files == files);
}

TEST_CASE("text limits: what was typed and has no room does not take Redo along (#2844)", "[editor][texts][limits]") {
    Bench b;
    const std::string begin = b.key(b.begin()), title = b.key(kTitle);
    b.fill(kEn, 40, {words(kEn, begin, "X")});
    REQUIRE(b.work->type_translation("a title", title, "de", "Titel").empty());
    REQUIRE(b.work->undo());
    REQUIRE(b.work->redo_name() == "a title");
    REQUIRE(b.work->type(Work::Text::begin, "t", "").empty());
    CHECK(b.work->redo_name().empty());
    CHECK(b.work->finish_typing());
    CHECK(b.at(kEn, begin) == "X");
    CHECK(b.work->redo_name() == "a title");
    REQUIRE(b.work->redo());
    CHECK(b.at(kDe, title) == "Titel");
}

// ---- damaged files, and words of the program ------------------------------------------------------------------------

TEST_CASE("text limits: a choice with thousands of long answers is a picture of a hundred short ones (#2789)",
          "[editor][chart][limits]") {
    Bench b;
    const auto choice = b.work->add_station("add", StationKind::choice, "map");
    REQUIRE(choice.fault.empty());
    JsonValue options = json("[]");
    for (int n = 0; n < 3000; ++n) {
        options.items.push_back(json(std::format(R"({{ "id": "o{}", "text": "long" }})", n)));
    }
    const std::size_t node = b.work->chart().find(choice.station)->node;
    b.by_hand({words(kEn, "long", std::string(500'000, 'x')),
               set_value({kMainFile, std::string{"nodes"}, node, std::string{"options"}}, options)});
    const ChartStation& s = *b.work->chart().find(choice.station);
    CHECK(s.by_hand);
    CHECK(s.ways.size() <= 100);
    CHECK(std::ranges::all_of(s.ways, [](const ChartWay& w) { return w.name.size() < 400; }));
    CHECK(std::ranges::all_of(b.work->points(), [](const Point& p) { return p.text.en.size() < 2000; }));
    CHECK(b.at(kEn, "long").size() == 500'000);  // the file is what it was
}

TEST_CASE("text limits: a station that only the hundred and first answer leads to is reached, and stays (#2843)",
          "[editor][chart][limits]") {
    Bench b;
    const std::string old = b.work->chart().find("map")->ways.front().to;
    const auto choice = b.work->add_station("add", StationKind::choice, "map");
    REQUIRE(choice.fault.empty());
    const auto more = b.work->add_station("add", StationKind::scene, choice.station);
    REQUIRE(more.fault.empty());
    REQUIRE(more.station != old);
    const std::size_t node = b.work->chart().find(choice.station)->node;
    JsonValue options = json("[]");
    for (int n = 0; n < 101; ++n) {
        options.items.push_back(
            json(std::format(R"({{ "id": "o{}", "text": "o", "to": "{}" }})", n, n == 100 ? more.station : old)));
    }
    b.by_hand({words(kEn, "o", "Go on"),
               set_value({kMainFile, std::string{"nodes"}, node, std::string{"options"}}, options)});
    const auto& all = b.work->chart().stations;
    const auto at = std::ranges::find(all, more.station, &ChartStation::id);
    REQUIRE(at != all.end());
    CHECK(reached(b.work->chart())[static_cast<std::size_t>(at - all.begin())]);
    const auto files = b.work->document().files().files;
    const auto did = b.work->change_chart("remove", [&](const ChartEdit& e) { return e.remove(more.station); });
    CHECK(did.fault.en.find("that is not shown here leads to it") != std::string::npos);
    CHECK(did.fault.de.find("die hier nicht gezeigt wird, führt dorthin") != std::string::npos);
    CHECK_FALSE(
        b.work
            ->change_chart("before", [&](const ChartEdit& e) { return e.add_before(StationKind::scene, more.station); })
            .fault.empty());
    CHECK(b.work->chart().find(more.station)->behind_map);
    CHECK(b.work->document().files().files == files);
}

TEST_CASE("text limits: the words of an ending that were written twice are those of the author (#2842)",
          "[editor][texts][limits]") {
    Bench b;
    const std::string own = own_end(b.work->plan()), none = "It is done.", between = "\n\n";
    CHECK(is_own_end(own, false));
    CHECK(is_own_end(none, false));
    CHECK_FALSE(is_own_end(own + between + own, false));
    CHECK_FALSE(is_own_end(none + between + none, false));
    CHECK_FALSE(is_own_end(own + between + none, false));
    CHECK_FALSE(is_own_end(own + between, false));
    CHECK_FALSE(is_own_end("", false));
    Plan two = b.work->plan();
    two.tasks.push_back(two.tasks.front());
    two.tasks.back().card = two.tasks.front().card == Card::hold ? Card::settle : Card::hold;
    two.tasks.back().must = true;
    CHECK(own_end(two).find(between) != std::string::npos);
    CHECK(is_own_end(own_end(two), false));
}

TEST_CASE("text limits: a defeat is not told as a victory, on no page of the ending (#2791)",
          "[editor][texts][limits]") {
    Bench b;
    const std::string end = b.work->chart().find("map")->ways.front().to;
    REQUIRE(b.work->plan().end == own_end(b.work->plan()));  // the guide has written it, about the goals
    REQUIRE(b.work->change_chart("page", [&](const ChartEdit& e) { return e.add_page(end); }).fault.empty());
    REQUIRE(b.work->change_chart("page", [&](const ChartEdit& e) { return e.add_page(end); }).fault.empty());
    const auto page = [&](std::size_t n) { return page_of(b.work->document(), *b.work->chart().find(end), n); };
    REQUIRE(b.work->type_text("t", page(1).named, "My own page", {}).empty());
    REQUIRE(b.work->type_translation("t", b.key(page(2).named), "de", "Eine Seite").empty());
    b.work->finish_typing();
    for (const bool victory : {false, true, false}) {
        const auto did = b.work->change_chart("turn", [&](const ChartEdit& e) { return e.set_victory(end, victory); });
        INFO(did.fault.en);
        REQUIRE(did.fault.empty());
        const std::string wanted = own_page(StationKind::ending, victory).en;
        CHECK(page(0).words == wanted);
        CHECK(page(1).words == "My own page");
        CHECK(page(2).words == wanted);
        CHECK(b.said(page(2).named, kDe) == "Eine Seite");
    }
}

TEST_CASE("text limits: a repair pressed while typing gives the ending to the answer of that line (#2792)",
          "[editor][chart][limits]") {
    Bench b;
    const auto choice = b.work->add_station("add", StationKind::choice, "map");
    REQUIRE(choice.fault.empty());
    const std::size_t node = b.work->chart().find(choice.station)->node;
    b.by_hand({words(kEn, "same", "We go on."),
               set_value({kMainFile, std::string{"nodes"}, node, std::string{"options"}},
                         json(R"([{ "id": "a", "text": "same" }, { "id": "b", "text": "same" }])"))});
    std::vector<Point> lines;
    std::ranges::copy_if(b.work->points(), std::back_inserter(lines), [&](const Point& p) {
        return p.repair == Point::Repair::ending && p.station == choice.station;
    });
    INFO(b.points());
    REQUIRE(lines.size() == 2);
    REQUIRE(lines[0].text.en == lines[1].text.en);
    REQUIRE(b.work->type(Work::Text::begin, "t", "Somewhere else").empty());
    REQUIRE(b.work->repair("r", lines[1]).fault.empty());
    const ChartStation& s = *b.work->chart().find(choice.station);
    REQUIRE(s.ways.size() == 2);
    CHECK(s.ways[0].to.empty());
    CHECK_FALSE(s.ways[1].to.empty());
}
