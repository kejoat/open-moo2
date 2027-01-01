// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Whatever the campaign editor refuses, it says why in English and German (#2500): refusals of every part of it are
// brought about here, and the source is read for the ways in which one could have a single language again.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "kept_copies.hpp"
#include "made_up_galaxy.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/editor/ids.hpp"
#include "openmoo2/editor/storage.hpp"
#include "openmoo2/editor/work.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
namespace fs = std::filesystem;

namespace {

std::unique_ptr<Work> new_work(const Work::Look& look = test::made_up_look()) {
    auto work = Work::begin("en", test::unique_root("two-languages"), 100, look);
    REQUIRE(work.has_value());
    return std::move(*work);
}
JsonValue json(std::string_view text) {
    const JsonParseResult read = parse_json(text);
    REQUIRE(read.value.has_value());
    return *read.value;
}
Path in_file(std::vector<Step> more) {
    more.insert(more.begin(), std::string{"campaign.json"});
    return more;
}
void write(const fs::path& file, std::string_view text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

// A refusal cannot be made of one text, neither by itself nor as the error of a result.
template <class T>
concept TakesOneText = requires(std::string text) { T{text}; };
static_assert(!TakesOneText<Words> && !TakesOneText<Unexpected<Words>>);

// A refusal has words, and other ones in each language.
void both(std::string_view what, const Words& said) {
    INFO(what << "\n  en: " << said.en << "\n  de: " << said.de);
    CHECK_FALSE(said.en.empty());
    CHECK_FALSE(said.de.empty());
    CHECK(said.en != said.de);
}

// ---- reading the source ----

std::string squeezed(std::string_view text) {
    std::string out;
    std::ranges::copy_if(text, std::back_inserter(out),
                         [](char c) { return std::isspace(static_cast<unsigned char>(c)) == 0; });
    return out;
}
// Two languages with the same words: "{fault, fault}".
std::vector<std::string> doubled(std::string_view source) {
    std::vector<std::string> out;
    for (std::size_t at = source.find('{'); at != std::string_view::npos; at = source.find('{', at + 1)) {
        const std::size_t end = source.find_first_of("{}\";", at + 1);
        if (end == std::string_view::npos || source[end] != '}') {
            continue;  // a block, a literal, or braces inside
        }
        const std::string inside = squeezed(source.substr(at + 1, end - at - 1));
        const std::size_t half = inside.size() / 2;
        // These are no refusals: what an emptied text gets back, a span of rows, and two times yes or no.
        const bool numbers =
            std::ranges::none_of(inside, [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; });
        if (inside.size() % 2 == 1 && inside[half] == ',' && !numbers &&
            std::string_view{inside}.substr(0, half) == std::string_view{inside}.substr(half + 1) &&
            inside != "said,said" && inside != "back,back" && inside != "out[i].row,out[i].row" &&
            inside != "false,false" && inside != "true,true") {
            out.push_back(inside);
        }
    }
    return out;
}
// An error that is one text: "Expected<Plan, std::string>".
std::vector<std::string> single(std::string_view source) {
    std::vector<std::string> out;
    constexpr std::string_view kWord = "Expected<";
    for (std::size_t at = source.find(kWord); at != std::string_view::npos; at = source.find(kWord, at + 1)) {
        int depth = 1;
        std::size_t end = at + kWord.size();
        for (; end < source.size() && depth > 0; ++end) {
            depth += source[end] == '<' ? 1 : source[end] == '>' ? -1 : 0;
        }
        const std::string whole = squeezed(source.substr(at, end - at));
        if (whole.ends_with(",std::string>")) {
            out.push_back(whole);
        }
    }
    return out;
}
// A cause that is one text inside of a sentence: "format("It cannot be made: {}", fault)".
std::vector<std::string> mixed(std::string_view source) {
    std::vector<std::string> out;
    constexpr std::string_view kWord = "std::format(";
    for (std::size_t at = source.find(kWord); at != std::string_view::npos; at = source.find(kWord, at + 1)) {
        int depth = 1;
        std::size_t end = at + kWord.size();
        for (bool quoted = false; end < source.size() && depth > 0; ++end) {
            quoted = quoted != (source[end] == '"' && source[end - 1] != '\\');
            depth += quoted ? 0 : source[end] == '(' ? 1 : source[end] == ')' ? -1 : 0;
        }
        const std::string whole = squeezed(source.substr(at, end - at));
        if (whole.ends_with(",fault)") || whole.ends_with(",error)") || whole.ends_with(".error().message)")) {
            out.push_back(whole);
        }
    }
    return out;
}
// Words of the system, in whatever language it has, outside of the log: "ec.message()".
std::vector<std::string> of_the_system(std::string_view source) {
    std::vector<std::string> out;
    for (std::size_t at = source.find(".message()"); at != std::string_view::npos;
         at = source.find(".message()", at + 1)) {
        const std::size_t begin = source.find_last_of(";{}", at);
        const std::string whole = squeezed(source.substr(begin + 1, at - begin));
        // The braces of the log's own words end the search for its beginning.
        const std::size_t line = source.rfind("OPENMOO2_LOG", at);
        if (line == std::string_view::npos || source.substr(line, at - line).find(");") != std::string_view::npos) {
            out.push_back(whole + "message()");
        }
    }
    return out;
}
// A fault that is one text, and a sentence that goes to the author without its other language.
std::vector<std::string> loose(std::string_view source) {
    std::vector<std::string> out;
    std::size_t begin = 0;
    while (begin < source.size()) {
        const std::size_t end = std::min(source.find('\n', begin), source.size());
        const std::string_view line = source.substr(begin, end - begin);
        begin = end + 1;
        const bool fault = line.find("std::string fault") != std::string_view::npos &&
                           line.find("star_name_fault(") == std::string_view::npos;
        const bool step = line.find("std::string ") != std::string_view::npos &&
                          line.find("(std::string step") != std::string_view::npos &&
                          line.find("std::string ") < line.find("(std::string step");
        const bool tells = line.find("tell(\"") != std::string_view::npos;
        if (fault || step || tells) {
            out.push_back(squeezed(line));
        }
    }
    return out;
}

}  // namespace

TEST_CASE("editor refusals: the document says in both languages why it does not change", "[editor][languages]") {
    const auto work = new_work();
    Document document = work->document();
    const auto refused = [&](std::string_view what, Command command) {
        const auto done = document.change("t", {std::move(command)});
        INFO(what);
        REQUIRE_FALSE(done.has_value());
        both(what, done.error());
    };
    refused("no place", set_value({}, text_value("x")));
    refused("a place that is not there", set_value(in_file({std::string{"no"}, std::string{"way"}}), text_value("x")));
    refused("a name in a list", set_value(in_file({std::string{"nodes"}, std::string{"x"}}), text_value("x")));
    refused("a number in an object", set_value(in_file({std::string{"package"}, std::size_t{0}}), text_value("x")));
    refused("behind the end of a list", set_value(in_file({std::string{"nodes"}, std::size_t{99}}), text_value("x")));
    refused("in behind the end of a list",
            insert_value(in_file({std::string{"nodes"}, std::size_t{99}}), text_value("x")));
    refused("a second one", insert_value(in_file({std::string{"start"}}), text_value("x")));
    refused("nothing to take out", erase_value(in_file({std::string{"nothing"}})));
    refused("nothing to move", move_value(in_file({std::string{"nothing"}}), 0));
    // The limits of size, of one file and of the depth of its brackets.
    refused("a file too large", set_value({std::string{"text/en.json"}, std::string{"title"}},
                                          text_value(std::string(campaign::kMaxTextFile + 1, 'a'))));
    constexpr int kDeep = 200;
    JsonValue inner;
    inner.type = JsonValue::Type::array;
    for (int n = 0; n < kDeep; ++n) {
        JsonValue outer;
        outer.type = JsonValue::Type::array;
        outer.items.push_back(std::move(inner));
        inner = std::move(outer);
    }
    refused("brackets too deep", set_value(in_file({std::string{"deep"}}), std::move(inner)));
    refused("another format", set_value(in_file({std::string{"format"}}), text_value("something")));
    refused("a script that is none", set_value({std::string{campaign::kScriptFile}}, number_value(3)));
    // Other files in the place of all.
    const auto taken = document.take("t", campaign::PackageFiles{{{"campaign.json", "{ broken"}}});
    REQUIRE_FALSE(taken.has_value());
    both("other files", taken.error());
    // A name that is taken, and one that is none.
    for (const std::string_view to : {"end", "Not A Name", ""}) {
        const auto done = rename_id(document, IdKind::station, {}, "map", to);
        REQUIRE_FALSE(done.has_value());
        both("a name", done.error());
    }
    CHECK(document.files().files == work->document().files().files);

    // Files that are not opened at all: one that is too large, and none that is a campaign.
    for (const std::string& text :
         {std::string(campaign::kMaxTextFile + 1, ' '), std::string{"{}"}, std::string{"["}}) {
        const auto opened = Document::open(campaign::PackageFiles{{{"campaign.json", text}}});
        REQUIRE_FALSE(opened.has_value());
        both("not opened", {campaign::sentences_of(opened.error()), campaign::sentences_of(opened.error(), true)});
    }
}

TEST_CASE("editor refusals: the work on a campaign says in both languages why something cannot be",
          "[editor][languages]") {
    const auto work = new_work();
    both("a goal", work->set_field("t", Task{.id = "nobody"}, FieldKind::count));
    both("a text", work->type_text("t", {}, "x", {}));
    both("a station", work->type_title("t", "nowhere", "x"));
    both("a place", work->type_place("t", "nowhere", "gate", "x"));
    both("a star", work->type(Work::Text::place, "t", "x", "nowhere"));
    both("a language", work->type_translation("t", "title", "fr", "x"));
    REQUIRE(work->begin_language("t", "de").fault.empty());
    both("a language twice", work->begin_language("t", "de").fault);
    both("a way", work->change_chart("t", [](const ChartEdit& e) { return e.remove("nowhere"); }).fault);
    both("an event",
         work->change_rules("t", "nowhere", [](const RuleEdit& e) { return e.add_event(EventCard::help); }).fault);
    // An opponent of whom an event speaks; the last one of all cannot be taken away on the page.
    REQUIRE(
        work->change_rules("t", "map", [](const RuleEdit& e) { return e.add_event(EventCard::attack); }).fault.empty());
    Plan rivals = work->plan();
    rivals.rivals.push_back({.id = "rival_2", .race = 3});
    REQUIRE(work->change("t", rivals).empty());
    rivals = work->plan();
    rivals.rivals.erase(rivals.rivals.begin());
    both("an opponent", work->change("t", rivals));
    // The table: none there, then one that is none.
    const auto none = work->take_table("t");
    REQUIRE_FALSE(none.has_value());
    both("no table", none.error());
    const auto file = work->write_table("de", false);
    REQUIRE(file.has_value());
    write(*file, "key,de\n\"open");
    const auto broken = work->take_table("t");
    REQUIRE_FALSE(broken.has_value());
    both("a broken table", broken.error());
    // Files that another program has broken.
    REQUIRE(work->save_now());
    write(work->folder() / "campaign.json", "{ broken");
    work->look_outside();
    REQUIRE(work->lamp() == Work::Lamp::outside);
    both("broken outside", test::answer(*work, true));

    // No galaxy: neither for a new campaign nor for another plan.
    int looks = 0;
    const Work::Look once = [&](const Plan& plan, const std::string&) -> Expected<GalaxyFacts, Words> {
        if (++looks > 1) {
            return Unexpected<Words>{{"no such galaxy", "keine solche Galaxie"}};
        }
        return test::made_up_galaxy(plan);
    };
    const auto poor = new_work(once);
    both("another galaxy", poor->another_galaxy("t", 4711));
    const auto made = Work::begin("en", test::unique_root("two-languages"), 1, once);
    REQUIRE_FALSE(made.has_value());
    both("a new campaign", made.error());
    // A player by hand: no map can be made for him.
    Document document = new_work()->document();
    REQUIRE(document.change("t", {set_value(in_file({std::string{"player"}, std::string{"race"}}), json("[1, 2]"))}));
    const fs::path root = test::unique_root("two-languages"), folder = work_folder(root) / "hand";
    for (const auto& [name, text] : document.files().files) {
        write(folder / name, text);
    }
    auto hand = Work::open(folder, root, test::made_up_look());
    REQUIRE(hand.has_value());
    both("a new map", (*hand)->add_station("t", StationKind::map, "map").fault);
    both("a map by hand", (*hand)->change("t", Plan{}));
    // Without a folder for copies nothing of somebody else is written over.
    auto opened = Storage::open(folder, std::nullopt);
    REQUIRE(opened.has_value());
    write(folder / "text/en.json", "{ \"title\": \"Another\" }");
    const auto kept = opened->storage.keep_mine(opened->document);
    REQUIRE_FALSE(kept.has_value());
    both("no folder for copies", kept.error());
}

TEST_CASE("editor refusals: no source of the editor has one with a single language", "[editor][languages]") {
    // What is looked for is found, also where it is new.
    CHECK(doubled("return {.fault = {done.error(), done.error()}};").size() == 1);
    CHECK(doubled("why_ = { kept,\n     kept };").size() == 1);
    CHECK(
        doubled("std::array a{1, 1}; Words{\"a\", \"a b\"}; size{canvas.w, canvas.h}; return {false, false};").empty());
    CHECK(single("Expected<std::vector<Command>, std::string> made();").size() == 1);
    CHECK(single("Expected<std::vector<std::string>, Words> made();").empty());
    CHECK(mixed("Words{std::format(\"No (not) made: {}\",\n    fault), std::string{}}").size() == 1);
    CHECK(mixed("std::format(\"{}: {}\", name, fault.de); std::format(\"{}\", (n + 1))").empty());
    CHECK(loose("    std::string fault = put(x);\n").size() == 1);
    CHECK(loose("std::string Work::rename(std::string step, int n) {\n").size() == 1);
    CHECK(loose("        tell(\"This is not possible.\");\n").size() == 1);
    CHECK(loose("        tell(say({\"No.\", \"Nein.\"}));\n    Words fault;\n").empty());
    CHECK(of_the_system("OPENMOO2_LOG_WARN(\"x\", \"{}\", a); return fault(ec.message());").size() == 1);
    CHECK(of_the_system("OPENMOO2_LOG_WARN(\"x\", \"{}: {}\", path(a), ec.message());").empty());

    std::size_t files = 0;
    const auto look = [&](const fs::path& file, bool errors) {
        std::ifstream in(file, std::ios::binary);
        const std::string source{std::istreambuf_iterator<char>(in), {}};
        REQUIRE_FALSE(source.empty());
        ++files;
        std::vector<std::string> found = doubled(source);
        std::ranges::copy(loose(source), std::back_inserter(found));
        std::ranges::copy(mixed(source), std::back_inserter(found));
        std::ranges::copy(of_the_system(source), std::back_inserter(found));
        if (errors) {
            std::ranges::copy(single(source), std::back_inserter(found));
        }
        for (const std::string& f : found) {
            UNSCOPED_INFO(file.filename().string() << ": " << f);
        }
        CHECK(found.empty());
    };
    const fs::path root{OPENMOO2_SOURCE_DIR};
    for (const auto& entry : fs::recursive_directory_iterator(root / "src" / "editor")) {
        if (const std::string end = entry.path().extension().string(); end == ".cpp" || end == ".hpp") {
            look(entry.path(), true);
        }
    }
    CHECK(files > 30);
    for (const auto& entry : fs::directory_iterator(root / "src" / "ui" / "src")) {
        if (entry.path().filename().string().starts_with("editor_")) {
            look(entry.path(), false);
        }
    }
    CHECK(files > 50);
    // Where the galaxies come from: the rest of that file speaks the language of the program anyway.
    std::ifstream in(root / "src" / "app" / "src" / "campaign_editor.cpp", std::ios::binary);
    const std::string source{std::istreambuf_iterator<char>(in), {}};
    REQUIRE_FALSE(source.empty());
    CHECK(mixed(source).empty());
}
