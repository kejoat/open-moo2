// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The document of the campaign editor (#1498): it keeps what the author wrote, every change can be undone, and the
// mistakes of the game's reader come with their place.
#include "openmoo2/editor/document.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <vector>

#include "../campaign/campaign_support.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/editor/ids.hpp"
#include "openmoo2/editor/plain_words.hpp"
#include "random_commands.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
using campaign::Fault;
using campaign::PackageFiles;
using test::with;

namespace {

constexpr std::size_t k0 = 0, k1 = 1;

// Every campaign that comes with the program, and every sample.
std::vector<PackageFiles> all_campaigns() {
    const auto root = std::filesystem::path{OPENMOO2_SOURCE_DIR};
    std::vector<PackageFiles> out;
    for (const auto& list : {root / "data" / "campaigns", root / "docs" / "design" / "campaign-format"}) {
        for (const auto& entry : std::filesystem::directory_iterator(list)) {
            if (!std::filesystem::exists(entry.path() / "campaign.json")) {
                continue;
            }
            const auto files = campaign::read_folder(entry.path());
            INFO(entry.path().string());
            REQUIRE(files);
            out.push_back(*files);
        }
    }
    CHECK(out.size() >= 5);
    return out;
}

Document opened(const PackageFiles& files) {
    auto d = Document::open(files);
    if (!d) {
        INFO(campaign::sentences_of(d.error()));
        REQUIRE(d);
    }
    return std::move(*d);
}

// A path from the main file.
Path in_main(std::vector<Step> steps) {
    steps.insert(steps.begin(), std::string{"campaign.json"});
    return steps;
}
Step s(const char* key) {
    return std::string{key};
}

ChangeResult one(Document& d, Command c) {
    std::vector<Command> list;
    list.push_back(std::move(c));
    return d.change("step", std::move(list));
}

std::string string_at(const Document& d, const Path& path) {
    const JsonValue* v = d.find(path);
    return v == nullptr ? "(none)" : v->string;
}

std::vector<std::string> sentences(const std::vector<Finding>& findings) {
    std::vector<std::string> out;
    for (const Finding& f : findings) {
        out.push_back(f.problem.file + f.problem.station + f.problem.text);
    }
    return out;
}

}  // namespace

TEST_CASE("editor document: every campaign goes through read, write, read and is the same", "[editor]") {
    for (const PackageFiles& files : all_campaigns()) {
        Document d = opened(files);
        INFO(string_at(d, in_main({s("package"), s("id")})));
        CHECK(d.files().files == files.files);  // opening alone changes nothing
        const auto before = sentences(d.check());
        d.tidy();
        const PackageFiles tidy = d.files();
        for (const auto& [name, text] : files.files) {
            if (name == "script/main.lua") {
                CHECK(*tidy.find(name) == text);  // no JSON: nothing of it is tidied
                continue;
            }
            const auto a = parse_json(text), b = parse_json(*tidy.find(name));
            REQUIRE((a.value && b.value));
            CHECK(same_json(*a.value, *b.value));
        }
        CHECK(sentences(d.check()) == before);  // the game says the same about it
        Document again = opened(tidy);
        again.tidy();
        CHECK(again.files().files == tidy.files);
    }
}

TEST_CASE("editor document: each command and its undo", "[editor]") {
    const PackageFiles files = test::small_files();
    Document d = opened(files);
    const Path goals = in_main({s("nodes"), k0, s("goals")});
    const auto goal = [&](std::size_t i) {
        Path p = goals;
        p.emplace_back(i);
        p.emplace_back(s("id"));
        return string_at(d, p);
    };
    const auto at = [&](std::size_t i) {
        Path p = goals;
        p.emplace_back(i);
        return p;
    };
    REQUIRE(one(d, move_value(at(1), 0)));
    CHECK((goal(0) == "rich" && goal(1) == "hold"));
    REQUIRE(one(d, insert_value(at(2), *d.find(at(0)))));
    CHECK(goal(2) == "rich");
    REQUIRE(one(d, erase_value(at(0))));
    CHECK((goal(0) == "hold" && goal(1) == "rich"));
    REQUIRE(one(d, set_value(in_main({s("player"), s("banner")}), number_value(6))));
    REQUIRE(one(d, set_value(in_main({s("saving")}), text_value("never"))));  // a new member, at the end
    CHECK(d.find(in_main({}))->members.back().key == "saving");
    REQUIRE(one(d, insert_value(in_main({s("note")}), text_value("x"), 1)));
    CHECK(d.find(in_main({}))->members[1].key == "note");
    REQUIRE(one(d, move_value(in_main({s("note")}), 3)));
    CHECK(d.find(in_main({}))->members[3].key == "note");
    REQUIRE(one(d, insert_value({s("text/de.json")}, JsonValue{.type = JsonValue::Type::object, .members = {}})));
    REQUIRE(one(d, set_value({s("text/de.json"), s("title")}, text_value("Klein"))));
    CHECK(d.steps() == 9);
    const PackageFiles last = d.files();
    CHECK(last.files.size() == 3);
    std::size_t undone = 0;
    while (d.undo()) {
        ++undone;
    }
    CHECK(undone == 9);
    CHECK(d.files().files == files.files);
    while (d.redo()) {
    }
    CHECK(d.files().files == last.files);
}

TEST_CASE("editor document: what makes no sense is refused and changes nothing", "[editor]") {
    const PackageFiles files = test::small_files();
    Document d = opened(files);
    JsonValue deep;
    for (int i = 0; i < 70; ++i) {
        JsonValue outer;
        outer.type = JsonValue::Type::array;
        outer.items.push_back(std::move(deep));
        deep = std::move(outer);
    }
    JsonValue twice;
    twice.type = JsonValue::Type::object;
    twice.members = {{"a", number_value(1)}, {"a", number_value(2)}};
    JsonValue no_number;
    no_number.type = JsonValue::Type::number;
    no_number.string = "1, \"b\": 2";
    const Path title = in_main({s("nodes"), k0, s("title")});
    const std::vector<Command> bad{
        set_value({}, number_value(1)),
        set_value(in_main({s("nothing"), s("here")}), number_value(1)),
        set_value(in_main({s("nodes"), std::size_t{9}}), number_value(1)),
        set_value(in_main({k0}), number_value(1)),
        insert_value(in_main({s("start")}), number_value(1)),
        insert_value(in_main({s("nodes"), std::size_t{9}}), number_value(1)),
        erase_value(in_main({s("nothing")})),
        move_value(in_main({s("nodes"), std::size_t{9}}), 0),
        erase_value(in_main({})),
        insert_value({s("notes.txt")}, text_value("x")),
        insert_value({s("text/../../x.json")}, text_value("x")),
        set_value(title, text_value("\xFF")),
        set_value(title, text_value(std::string(1024 * 1024, 'x'))),
        set_value(title, std::move(deep)),
        set_value(title, std::move(twice)),
        set_value(title, std::move(no_number)),
        set_value(in_main({s("format")}), text_value("another")),
        set_value(in_main({s("format_version")}), text_value("2.0")),
    };
    for (const Command& c : bad) {
        INFO(path_text(c.at));
        // A good command before it goes back, too.
        const auto done = d.change("step", {set_value(title, text_value("other")), c});
        REQUIRE_FALSE(done);
        CHECK_FALSE(done.error().empty());
        CHECK(d.files().files == files.files);
        CHECK(d.steps() == 0);
    }
}

TEST_CASE("editor document: random commands with undo lead back byte for byte", "[editor]") {
    std::uint64_t start = 1498;
    std::size_t taken = 0, refused = 0;
    for (const PackageFiles& files : all_campaigns()) {
        for (int round = 0; round < 2; ++round) {
            Document d = opened(files);
            test::RandomCommands random{start++};
            for (int i = 0; i < 300; ++i) {
                std::vector<Command> commands;
                for (std::size_t n = random.number(2) + 1; n > 0; --n) {
                    commands.push_back(random.command(d));
                }
                (d.change("step", std::move(commands)) ? taken : refused) += 1;
                if (random.number(20) == 0) {  // back and forth on the way
                    const auto now = d.files();
                    const bool back = d.undo();
                    CHECK(back == d.redo());
                    CHECK(d.files().files == now.files);
                }
            }
            const PackageFiles last = d.files();
            CHECK(Document::open(last));
            while (d.undo()) {
            }
            CHECK(d.files().files == files.files);
            while (d.redo()) {
            }
            CHECK(d.files().files == last.files);
        }
    }
    CHECK(taken > 1000);
    CHECK(refused > 300);
}

TEST_CASE("editor document: typing in one field is one step", "[editor]") {
    Document d = opened(test::small_files());
    const Path title{s("text/en.json"), s("title")}, hello{s("text/en.json"), s("hello")};
    for (const char* text : {"S", "Sm", "Smo"}) {
        REQUIRE(d.type("title", title, text_value(text)));
    }
    CHECK(d.steps() == 1);
    REQUIRE(d.type("message", hello, text_value("Hi")));
    CHECK(d.steps() == 2);
    d.finish_typing();
    REQUIRE(d.type("message", hello, text_value("Hi!")));
    CHECK(d.steps() == 3);
    CHECK(d.undo_name() == "message");
    d.undo();
    CHECK(string_at(d, hello) == "Hi");
    CHECK(d.redo_name() == "message");
    d.undo();
    d.undo();
    CHECK(string_at(d, title) == "Small");
    CHECK_FALSE(d.undo());
    d.redo();
    CHECK(string_at(d, title) == "Smo");
    REQUIRE(d.type("title", title, text_value("New")));  // what was undone is gone now
    CHECK(d.redo_name().empty());
}

TEST_CASE("editor document: parts of a newer version stay, one of another major format is not opened", "[editor]") {
    std::string text = with(test::small_campaign(), "\"1.0\"", "\"1.9\"");
    text = with(text, "\"start\":", "\"weather\": { \"rain\": [1.5, \"\\u00e4\"] }, \"start\":");
    Document d = opened(test::small_files(text));
    REQUIRE(one(d, set_value(in_main({s("player"), s("banner")}), number_value(4))));
    const std::string written = d.file_text("campaign.json");
    CHECK(written.find("\"weather\": { \"rain\": [1.5, \"\xC3\xA4\"] }") != std::string::npos);
    CHECK(written.find("\"format_version\": \"1.9\"") != std::string::npos);
    const auto findings = d.check();
    CHECK(std::ranges::any_of(findings, [](const Finding& f) { return f.problem.fault == Fault::newer_format; }));

    const auto newer = Document::open(test::small_files(with(test::small_campaign(), "\"1.0\"", "\"2.0\"")));
    REQUIRE_FALSE(newer);
    REQUIRE(newer.error().size() == 1);
    CHECK(newer.error()[0].fault == Fault::other_format);
    for (const char* none : {"{}", "[1]", "{ \"format\": 5 }", "{ \"format\": \"else\" }"}) {
        INFO(none);
        const auto other = Document::open(test::small_files(none));
        REQUIRE_FALSE(other);
        CHECK(other.error().size() == 1);
    }
    // A file that is broken says where.
    const auto broken = Document::open(test::small_files("{\n\"format\": \"openmoo2-campaign\",\n,}"));
    REQUIRE_FALSE(broken);
    CHECK(broken.error()[0].line == 3);
}

TEST_CASE("editor document: a mistake comes with its value, also where a line holds many", "[editor]") {
    Document d = opened(test::small_files());
    const Path count = in_main({s("nodes"), k0, s("goals"), k0, s("when"), s("count")});
    const Path star = in_main({s("nodes"), k0, s("places"), k0, s("star")});
    REQUIRE(d.change("two", {set_value(count, number_value(0)), set_value(star, number_value(999))}));
    const auto findings = d.check();
    REQUIRE(findings.size() == 2);
    CHECK(findings[0].at == star);
    CHECK(findings[1].at == count);
    CHECK(path_text(count) == "campaign.json: nodes[0].goals[0].when.count");
    // The line is the one of the file as it will be written.
    const std::string text = d.file_text("campaign.json");
    std::size_t at = 0;
    for (std::uint32_t line = 1; line < findings[0].problem.line; ++line) {
        at = text.find('\n', at) + 1;
    }
    CHECK(text.substr(at, text.find('\n', at) - at).find("999") != std::string::npos);
    CHECK(plain_words(findings[0].problem, false) ==
          "999 does not fit here (star): it is a whole number from 0 to 253.");
}

TEST_CASE("editor document: other files take the place of all, and it can be undone", "[editor]") {
    Document d = opened(test::small_files());
    PackageFiles other = test::small_files(with(test::small_campaign(), "\"banner\": 2", "\"banner\": 5"));
    other.files.emplace_back("text/de.json", "{ \"title\": \"Klein\" }");
    REQUIRE(d.take("an older copy", other));
    std::ranges::sort(other.files);
    CHECK(d.files().files == other.files);
    CHECK_FALSE(d.take("no campaign", test::small_files("{}")));
    CHECK(d.files().files == other.files);
    REQUIRE(d.undo());
    CHECK(d.file_names().size() == 2);
    CHECK(d.find(in_main({s("player"), s("banner")}))->integer == 2);
}

TEST_CASE("editor document: undo after other files were taken gives the author's bytes back", "[editor]") {
    const PackageFiles files = test::small_files();
    // Theirs: another value, another layout, other ends of the lines, and a file more.
    PackageFiles other = files;
    other.files[0].second = "\r\n" + with(test::small_campaign(), "\"banner\": 2", "\"banner\": 5");
    other.files[1].second = "\r\n" + test::small_texts();  // only the layout
    other.files.insert(other.files.begin() + 1, {"text/de.json", "{\r\n\"title\":\"Klein\"}"});
    PackageFiles layout = files;
    layout.files[1].second += "\r\n";
    for (const PackageFiles& taken : {other, layout}) {
        Document d = opened(files);
        REQUIRE(one(d, set_value({s("text/en.json"), s("title")}, text_value("Mine"))));
        const PackageFiles mine = d.files();
        REQUIRE(d.take("theirs", taken));
        CHECK(d.files().files == taken.files);
        for (int i = 0; i < 2; ++i) {
            REQUIRE(d.undo());
            CHECK(d.files().files == mine.files);
            REQUIRE(d.undo());
            CHECK(d.files().files == files.files);
            REQUIRE(d.redo());
            CHECK(d.files().files == mine.files);
            REQUIRE(d.redo());
            CHECK(d.files().files == taken.files);
        }
        // The same files once more are no step; tidied, no old layout comes back.
        const std::size_t steps = d.steps();
        REQUIRE(d.take("the same", taken));
        CHECK(d.steps() == steps);
        d.tidy();
        while (d.undo()) {
        }
        Document plain = opened(files);
        plain.tidy();
        CHECK(d.files().files == plain.files().files);
    }
}

TEST_CASE("editor document: files that together become too large in our layout are not opened", "[editor]") {
    PackageFiles files = test::small_files();
    files.files.pop_back();
    std::string text = "{";
    constexpr int kTexts = 2500;
    for (int i = 0; i < kTexts; ++i) {
        text += (i == 0 ? "\"k" : ",\"k") + std::to_string(i) + "\":\"" + std::string(322, 'x') + "\"";
    }
    text += "}";
    for (const char* language : {"da", "de", "en", "es", "fr"}) {
        files.files.emplace_back(campaign::text_file_name(language), text);
    }
    REQUIRE(campaign::fault_of_files(files).empty());
    const auto d = Document::open(files);
    REQUIRE_FALSE(d);
    CHECK(d.error()[0].text.find("written tidily") != std::string::npos);
    CHECK_FALSE(d.error()[0].text_de.empty());
}

TEST_CASE("editor document: a file keeps the ends of its lines", "[editor]") {
    PackageFiles files = test::small_files();
    files.files[1].second = "{\r\n\"title\":\"Small\\nline\"}";
    Document d = opened(files);
    REQUIRE(one(d, set_value({s("text/en.json"), s("new")}, text_value("x"))));
    CHECK(d.file_text("text/en.json") == "{\r\n  \"title\": \"Small\\nline\",\r\n  \"new\": \"x\"\r\n}\r\n");
    d.tidy();
    CHECK(d.file_text("campaign.json").find('\r') == std::string::npos);
    Document again = opened(d.files());
    again.tidy();
    CHECK(again.files().files == d.files().files);
    REQUIRE(d.take("others", test::small_files()));
    CHECK(d.files().files == test::small_files().files);
}

TEST_CASE("editor document: the oldest steps are forgotten, never the state", "[editor]") {
    Document d = opened(test::small_files());
    for (std::size_t i = 0; i < kMaxSteps + 5; ++i) {
        REQUIRE(one(d, set_value({s("text/en.json"), s("title")}, text_value(std::to_string(i)))));
    }
    CHECK(d.steps() == kMaxSteps);
    while (d.undo()) {
    }
    CHECK(string_at(d, {s("text/en.json"), s("title")}) == "4");
}

// ---- ids ----

TEST_CASE("editor ids: made from words", "[editor]") {
    CHECK(id_from("The envoy is safe!") == "the_envoy_is_safe");
    CHECK(id_from("  Gr\xC3\xBC\xC3\x9F Gott ") == "gruess_gott");
    CHECK(id_from("3 systems") == "n3_systems");
    CHECK(id_from("don't") == "dont");
    CHECK(id_from("") == "part");
    CHECK(id_from("\xE6\x98\x9F") == "part");
    CHECK(id_from("gate", {"gate", "gate_2"}) == "gate_3");
    CHECK(shown_id("the_envoy") == "the envoy");
    Ids taken;
    for (int i = 0; i < 12; ++i) {
        const std::string id = id_from(std::string(39, 'a') + " word", taken);
        CHECK(campaign::is_id(id));
        CHECK(taken.insert(id).second);
    }
}

TEST_CASE("editor ids: renamed everywhere, the game finds no new mistake", "[editor]") {
    using enum IdKind;
    std::size_t renamed = 0;
    for (const PackageFiles& files : all_campaigns()) {
        Document d = opened(files);
        d.tidy();
        const PackageFiles before = d.files();
        const auto there_and_back = [&](IdKind kind, const std::string& map) {
            for (const std::string& id : ids_of(d, kind, map)) {
                INFO(map << " " << id);
                const auto there = rename_id(d, kind, map, id, "quite_another");
                INFO((there ? "" : there.error().en));
                REQUIRE(there);
                CHECK(ids_of(d, kind, map).contains("quite_another"));
                REQUIRE(d.undo());
                CHECK(d.files().files == before.files);
                ++renamed;
            }
        };
        for (const std::string& map : ids_of(d, station)) {
            for (const IdKind kind : {empire, place, goal, design, group, failure, trigger, guide_step}) {
                there_and_back(kind, map);
            }
        }
        there_and_back(variable, {});
        there_and_back(station, {});
    }
    CHECK(renamed > 40);
}

TEST_CASE("editor ids: an empire that speaks in a scene of two maps keeps its name, with a sentence", "[editor]") {
    std::string json = test::with(test::small_campaign(), "\"nodes\": [",
                                  R"("scenes": [{ "id": "offer", "talk": [{ "by": "rival", "text": "hello" }] }],
"nodes": [)");
    json = test::with(json, R"({ "do": "message", "from": "rival", "text": "hello" })",
                      R"({ "do": "scene", "scene": "offer" })");
    Document one = opened(test::small_files(json));
    REQUIRE(rename_id(one, IdKind::empire, "first", "rival", "enemy"));
    CHECK(string_at(one, in_main({s("scenes"), k0, s("talk"), k0, s("by")})) == "enemy");
    // The same map once more behind the first one.
    Document two = opened(test::small_files(json));
    const JsonValue map = *two.find(in_main({s("nodes"), k0}));
    REQUIRE(two.change("second map",
                       {insert_value(in_main({s("nodes"), k1}), map),
                        set_value(in_main({s("nodes"), k1, s("id")}), text_value("second")),
                        set_value(in_main({s("nodes"), k0, s("links"), k0, s("to")}), text_value("second"))}));
    const std::size_t steps = two.steps();
    const auto refused = rename_id(two, IdKind::empire, "first", "rival", "enemy");
    REQUIRE_FALSE(refused);
    CHECK(refused.error().en ==
          "rival speaks in the scene offer, which second shows, too: make a scene of its own for one of them first");
    CHECK(refused.error().de ==
          "rival spricht in der Szene offer, die auch second zeigt: Mach zuerst für eine der Karten eine eigene Szene");
    CHECK(two.steps() == steps);
    CHECK(rename_id(two, IdKind::empire, "first", "third", "fourth"));  // who says nothing there

    // What an answer asks for and does belongs to the map that shows the talk, also when another answer leads there.
    std::string main = test::with(test::small_campaign(), "\"nodes\": [", R"("scenes": [
{ "id": "offer", "talk": [{ "by": "rival", "text": "hello" }], "answers": [{ "id": "on", "text": "hello", "to": "more" }] },
{ "id": "more", "talk": [{ "text": "hello" }], "answers": [
{ "id": "yes", "text": "hello", "needs": { "is": "after", "event": "hello", "turns": 1 }, "needs_text": "hello",
"then": [{ "do": "reveal_star", "who": "third", "place": "gate" }, { "do": "end_goal", "goal": "rich", "state": "failed" }] },
{ "id": "no", "text": "hello" }] }],
"nodes": [)");
    main = test::with(main, R"({ "do": "message", "from": "rival", "text": "hello" })",
                      R"({ "do": "scene", "scene": "offer" })");
    Document d = opened(test::small_files(main));
    REQUIRE(rename_id(d, IdKind::trigger, "first", "hello", "greeting"));
    REQUIRE(rename_id(d, IdKind::empire, "first", "third", "fourth"));
    REQUIRE(rename_id(d, IdKind::place, "first", "gate", "door"));
    REQUIRE(rename_id(d, IdKind::goal, "first", "rich", "wealth"));
    REQUIRE(rename_id(d, IdKind::station, {}, "good", "fine"));
    CHECK(campaign::open_package(d.files()));
}

TEST_CASE("editor ids: a renaming reaches the texts, and one that breaks something is refused", "[editor]") {
    Document d = opened(test::small_files());
    REQUIRE(rename_id(d, IdKind::place, "first", "gate", "door"));
    CHECK(string_at(d, {s("text/en.json"), s("hello")}) == "We, {empire:rival}, saw {ruler} at {place:door}.");
    CHECK(string_at(d, in_main({s("nodes"), k0, s("failures"), k0, s("when"), s("place")})) == "door");
    CHECK(d.steps() == 1);
    CHECK_FALSE(rename_id(d, IdKind::place, "first", "gate", "other"));      // is not there any more
    CHECK_FALSE(rename_id(d, IdKind::empire, "first", "rival", "third"));    // is taken
    CHECK_FALSE(rename_id(d, IdKind::empire, "first", "rival", "A rival"));  // is no id
    CHECK_FALSE(rename_id(d, IdKind::empire, "nowhere", "rival", "x"));
    CHECK(d.steps() == 1);
    // Two maps show the same text, which names a place of each.
    const JsonValue map = *d.find(in_main({s("nodes"), k0}));
    REQUIRE(
        d.change("second map", {insert_value(in_main({s("nodes"), k1}), map),
                                set_value(in_main({s("nodes"), k1, s("id")}), text_value("second")),
                                set_value(in_main({s("nodes"), k0, s("links"), k0, s("to")}), text_value("second"))}));
    const auto shared = rename_id(d, IdKind::place, "first", "door", "gate");
    REQUIRE_FALSE(shared);
    CHECK(shared.error().en.find("names something that is not there") != std::string::npos);
    CHECK(shared.error().de.find("nennt etwas, das es nicht gibt") != std::string::npos);
    CHECK(d.steps() == 2);
}

TEST_CASE("editor ids: a renaming reaches what is told behind the map, through a sequence and a choice (#1778)",
          "[editor]") {
    PackageFiles files = test::small_files();
    files.files[0].second = with(
        with(files.files[0].second, "{ \"on\": \"won\", \"to\": \"good\" }", "{ \"on\": \"won\", \"to\": \"tale\" }"),
        "{ \"id\": \"good\"",
        "{ \"id\": \"tale\", \"kind\": \"sequence\", \"title\": \"title\", \"steps\": [{ \"show\": \"text\", \"text\": "
        "\"tale\" }], \"links\": [{ \"to\": \"fork\" }] }, "
        "{ \"id\": \"fork\", \"kind\": \"choice\", \"title\": \"title\", \"options\": ["
        "{ \"id\": \"a\", \"text\": \"fork.a\", \"to\": \"good\" }, "
        "{ \"id\": \"b\", \"text\": \"fork.b\", \"needs\": { \"is\": \"flag\", \"variable\": \"met\" }, "
        "\"needs_text\": \"fork.b\", \"to\": \"bad\" }] }, { \"id\": \"good\"");
    files.files[1].second = with(files.files[1].second, "{ ",
                                 "{ \"tale\": \"At {place:gate}\", \"fork.a\": \"To {place:gate}\", \"fork.b\": "
                                 "\"From {place:gate}\", ");
    Document d = opened(files);
    REQUIRE(rename_id(d, IdKind::place, "first", "gate", "door"));
    CHECK(string_at(d, {s("text/en.json"), s("tale")}) == "At {place:door}");
    CHECK(string_at(d, {s("text/en.json"), s("fork.a")}) == "To {place:door}");
    CHECK(string_at(d, {s("text/en.json"), s("fork.b")}) == "From {place:door}");
    REQUIRE(rename_id(d, IdKind::station, {}, "fork", "question"));
    REQUIRE(rename_id(d, IdKind::variable, {}, "met", "seen"));
    CHECK(d.file_text("campaign.json").find("\"to\": \"question\"") != std::string::npos);
    CHECK(d.file_text("campaign.json").find("\"variable\": \"seen\" }") != std::string::npos);
}

TEST_CASE("editor ids: what a new name breaks is seen behind any number of other warnings", "[editor]") {
    PackageFiles files = test::small_files();
    // 60 texts without a German version, and all of them in use.
    std::string words, messages;
    for (int i = 0; i < 60; ++i) {
        const std::string key = "page." + std::to_string(i);
        words += "\"" + key + "\": \"x\", ";
        messages += ", { \"do\": \"message\", \"text\": \"" + key + "\" }";
    }
    files.files[0].second = with(files.files[0].second, "\"text\": \"hello\" }", "\"text\": \"hello\" }" + messages);
    files.files[1].second = with(files.files[1].second, "{ ", "{ " + words);
    files.files.emplace_back("text/de.json", "{ \"title\": \"Klein\" }");
    std::ranges::sort(files.files);
    Document d = opened(files);
    REQUIRE(d.check().size() > campaign::kMaxProblems);  // each of them is there, to be counted (#2515)
    const JsonValue map = *d.find(in_main({s("nodes"), k0}));
    REQUIRE(
        d.change("second map", {insert_value(in_main({s("nodes"), k1}), map),
                                set_value(in_main({s("nodes"), k1, s("id")}), text_value("second")),
                                set_value(in_main({s("nodes"), k0, s("links"), k0, s("to")}), text_value("second"))}));
    const auto shared = rename_id(d, IdKind::place, "first", "gate", "door");
    REQUIRE_FALSE(shared);
    CHECK(shared.error().en.find("names something that is not there") != std::string::npos);
    CHECK(shared.error().de.find("nennt etwas, das es nicht gibt") != std::string::npos);
    CHECK(rename_id(d, IdKind::goal, "first", "hold", "keep"));  // this one breaks nothing
}

// ---- plain words ----

TEST_CASE("editor words: every mistake an author can make has a sentence in both languages", "[editor]") {
    for (int i = 1; i <= static_cast<int>(Fault::not_playable_yet); ++i) {
        campaign::Problem p{.text = "the reader's own", .fault = static_cast<Fault>(i)};
        p.station = "the_gate";
        p.values = {"v_1", "v_2", "v_3", "v_4"};
        const std::string en = plain_words(p, false), de = plain_words(p, true);
        INFO(i << " " << en << " " << de);
        CHECK(en != de);
        for (const std::string& words : {en, de}) {
            CHECK(words.find("reader") == std::string::npos);
            CHECK(words.find('%') == std::string::npos);
            CHECK(words.find('?') == std::string::npos);
            CHECK(words.find("the_gate") == std::string::npos);
        }
    }
    // A place, not a goal; and every reason why a star cannot have a name.
    CHECK(plain_words({.fault = Fault::place_without_galaxy}, false).starts_with("A place"));
    CHECK(plain_words({.fault = Fault::star_name}, false).find("blank at an end and none of ][{}$#|") !=
          std::string::npos);
    CHECK(plain_words({.fault = Fault::star_name}, true).find("Leerzeichen am Rand und keines von ][{}$#|") !=
          std::string::npos);
    const campaign::Problem by_hand{.text = "expected ':'"};
    CHECK(plain_words(by_hand, false).find("expected ':'") == 0);
    CHECK(plain_words(by_hand, true).find("nicht mit dem Editor") != std::string::npos);
}

TEST_CASE("editor words: the reader names the mistakes", "[editor]") {
    struct Case {
        const char* from;
        const char* to;
        Fault fault;
    };
    for (const Case& c : {
             Case{"\"start\": \"first\"", "\"start\": \"gone\"", Fault::no_such_station},
             Case{"\"to\": \"good\"", "\"to\": \"gone\"", Fault::no_such_station},
             Case{"\"to\": \"good\"", "\"to\": \"first\"", Fault::circle},
             Case{"{ \"on\": \"lost\", \"to\": \"bad\" }", "{ \"on\": \"lost\", \"to\": \"good\" }",
                  Fault::never_reached},
             Case{"\"need\": \"required\"", "\"need\": \"optional\"", Fault::nothing_wins},
             Case{"{ \"on\": \"won\", \"to\": \"good\" }, ", "", Fault::victory_leads_nowhere},
             Case{"\"on\": \"lost\"", "\"on\": \"fled\"", Fault::no_such_result},
             Case{"\"who\": \"rival\"", "\"who\": \"nobody\"", Fault::no_such_empire},
             Case{"\"place\": \"gate\"", "\"place\": \"door\"", Fault::no_such_place},
             Case{"\"seed\": 7", "\"seed\": \"random\"", Fault::place_without_galaxy},
             Case{"\"id\": \"rival\", \"control\": \"computer\"",
                  "\"id\": \"rival\", \"control\": \"computer\", \"race\": 3", Fault::race_taken},
             Case{"\"id\": \"rival\", \"control\": \"computer\"",
                  "\"id\": \"rival\", \"control\": \"computer\", \"banner\": 2", Fault::banner_taken},
             Case{"{ \"id\": \"gate\", \"star\": 3 }",
                  "{ \"id\": \"gate\", \"star\": 3 }, { \"id\": \"b\", \"star\": 3 }", Fault::star_taken},
             Case{"\"text\": \"hello\"", "\"text\": \"gone\"", Fault::text_missing},
             Case{"\"default_language\": \"en\"", "\"default_language\": \"fr\"", Fault::no_default_language},
             Case{"\"points\": 100", "\"points\": -1", Fault::number_out_of_range},
             Case{"\"licence\": \"CC0\"", "\"licence\": \"\"", Fault::text_length},
             Case{"[{ \"name\": \"A\" }]", "[]", Fault::list_length},
             Case{"\"do\": \"message\"", "\"do\": \"hand_over_star\"", Fault::not_playable_yet},
             Case{"\"star\": 3 }", "\"star\": 3, \"name\": \"long\" }", Fault::star_name},
         }) {
        PackageFiles files = test::small_files(with(test::small_campaign(), c.from, c.to));
        files.files[1].second = with(files.files[1].second, "{ ", "{ \"long\": \"Much too long for a star\", ");
        const Document d = opened(files);
        const auto findings = d.check();
        INFO(c.to);
        const auto found = std::ranges::find_if(findings, [&](const Finding& f) { return f.problem.fault == c.fault; });
        REQUIRE(found != findings.end());
        CHECK_FALSE(found->at.empty());
        CHECK(plain_words(found->problem, true).find('?') == std::string::npos);
    }
}

TEST_CASE("editor: the script of a campaign goes along, letter by letter (#159)", "[editor][campaign][script]") {
    const std::string script = "-- \xC3\xA4\r\non(\"turn_end\", function() end)\n";
    PackageFiles files = test::small_files(
        with(test::small_campaign(), "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": ["));
    files.files.emplace_back("script/main.lua", script);
    std::ranges::sort(files.files);
    Document d = opened(files);
    CHECK(d.files().files == files.files);
    d.tidy();
    CHECK(d.file_text("script/main.lua") == script);
    // The whole text is one value, so a change of it can be undone like any other.
    REQUIRE(d.change("script", {set_value({"script/main.lua"}, text_value("on("))}));
    CHECK(d.file_text("script/main.lua") == "on(");
    CHECK_FALSE(d.change("script", {set_value({"script/main.lua"}, number_value(5))}));
    CHECK(d.undo());
    CHECK(d.file_text("script/main.lua") == script);
    // Its mistakes are told with their line, those of the other files keep their places.
    REQUIRE(d.change("script", {set_value({"script/main.lua"}, text_value("-- one\n\x01"))}));
    const std::vector<Finding> found = d.check();
    const auto mistake = std::ranges::find_if(found, [](const Finding& f) { return !f.problem.warning; });
    REQUIRE(mistake != found.end());
    CHECK(mistake->problem.file == "script/main.lua");
    CHECK(mistake->problem.line == 2);
    REQUIRE(d.undo());
    REQUIRE(d.change("script away", {erase_value({"script/main.lua"})}));
    CHECK(std::ranges::any_of(d.check(), [](const Finding& f) { return !f.problem.warning; }));
}
