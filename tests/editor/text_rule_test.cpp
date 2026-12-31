// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The rule that keeps the texts of an author (#2738, docs/design/campaign-editor-steps.md section 3.17): what it says
// of one step, that nothing writes past it, and the ways in which a text was lost, each by itself (#2739 to #2749).
// text_walk_test.cpp looks at the same from outside, with steps at random.
#include "../../src/editor/src/text_rule.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "made_up_galaxy.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/text_table.hpp"
#include "openmoo2/editor/work.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
using Where = Target::Where;
namespace fs = std::filesystem;

namespace {

const std::string kEn = "text/en.json", kDe = "text/de.json", kMainFile = "campaign.json";

JsonValue json(std::string_view text) {
    const JsonParseResult read = parse_json(text);
    INFO(text);
    REQUIRE(read.value.has_value());
    return *read.value;
}
Command words(const std::string& file, const std::string& key, std::string_view said) {
    return set_value({file, key}, text_value(said));
}

struct Bench {
    fs::path root = test::unique_root("text-rule");
    std::unique_ptr<Work> work{};
    Bench() {
        fs::remove_all(root);
        fs::create_directories(root);
        auto made = Work::begin("en", root, 100, test::made_up_look());
        REQUIRE(made.has_value());
        work = std::move(*made);
        REQUIRE(work->begin_language("l", "de").fault.empty());
    }
    [[nodiscard]] fs::path folder() const { return work_folder(root) / "hand"; }
    // Somebody has changed the files by hand, and the campaign is opened again.
    void by_hand(std::vector<Command> commands) {
        Document document = work->document();
        const auto done = document.change("by hand", std::move(commands));
        INFO((done ? std::string{} : done.error().en));
        REQUIRE(done.has_value());
        fs::remove_all(folder());
        for (const auto& [name, text] : document.files().files) {
            fs::create_directories((folder() / name).parent_path());
            std::ofstream(folder() / name, std::ios::binary) << text;
        }
        auto opened = Work::open(folder(), root, test::made_up_look());
        REQUIRE(opened.has_value());
        work = std::move(*opened);
    }
    // The name of the text a part shows; "" = it names none.
    [[nodiscard]] std::string key(const Path& named) const {
        const JsonValue* v = work->document().find(named);
        return v != nullptr ? v->string : std::string{};
    }
    // What the player reads there in a language; "-" = nothing.
    [[nodiscard]] std::string said(const Path& named, const std::string& file) const { return at(file, key(named)); }
    [[nodiscard]] std::string at(const std::string& file, const std::string& name) const {
        const JsonValue* v = work->document().find({file, name});
        return v != nullptr ? v->string : std::string{"-"};
    }
    [[nodiscard]] TextRow row(const Path& named) const {
        const TextTable all = work->text_table();
        const auto found = std::ranges::find(all.rows, named, &TextRow::named);
        REQUIRE(found != all.rows.end());
        return *found;
    }
    [[nodiscard]] Path in_map(std::vector<Step> more) const {
        const ChartStation* s = work->chart().find("map");
        REQUIRE(s != nullptr);
        more.insert(more.begin(), {kMainFile, std::string{"nodes"}, s->node});
        return more;
    }
    [[nodiscard]] Path begin() const { return begin_named(work->document(), "map"); }
    [[nodiscard]] Path end() const { return end_named(work->document(), "map"); }
    [[nodiscard]] std::string on_disk(const std::string& file, const std::string& name) const {
        const auto files = campaign::read_folder(work->folder());
        REQUIRE(files.has_value());
        const std::string* text = files->find(file);
        REQUIRE(text != nullptr);
        const JsonValue all = json(*text);
        const JsonValue* v = all.find(name);
        return v != nullptr ? v->string : std::string{"-"};
    }
    [[nodiscard]] std::string points() const {
        std::string out;
        for (const Point& p : work->points()) {
            out += p.text.en + "\n";
        }
        return out;
    }
    [[nodiscard]] bool stops() const {
        return std::ranges::any_of(work->points(), [](const Point& p) { return p.kind == Advice::Kind::stop; });
    }
};
const Path kTitle{kMainFile, std::string{"package"}, std::string{"title"}};

}  // namespace

// ---- the rule by itself ---------------------------------------------------------------------------------------------

TEST_CASE("text rule: which texts a step may take", "[editor][texts][rule]") {
    Bench b;
    const std::string begin = b.key(b.begin());
    b.by_hand({words(kDe, begin, "Guten Tag"), words(kDe, "left.over", "Von früher"),
               set_value({kEn, std::string{"slip"}}, json(R"(["a slip"])")),
               words(kEn, "gate", "To {place:gate}, {empire:rival}!")});
    const Document& before = b.work->document();
    const auto lost = [&](std::vector<Command> commands, const Meant& meant = {}) {
        Document after = before;
        REQUIRE(after.change("t", std::move(commands)).has_value());
        const auto found = lost_text(before, after, meant);
        return found ? found->first + " " + found->second : std::string{};
    };
    CHECK(lost({}).empty());
    CHECK(lost({words(kEn, "a.new.one", "Hello")}).empty());
    // Other words, or none, only when they are meant; in one language that says nothing of the other.
    CHECK(lost({words(kEn, begin, "Else")}) == kEn + " " + begin);
    CHECK(lost({words(kEn, begin, "Else")}, {.words = {{kEn, begin}}}).empty());
    CHECK(lost({words(kDe, begin, "Else")}, {.words = {{kEn, begin}}}) == kDe + " " + begin);
    CHECK(lost({erase_value({kDe, begin})}) == kDe + " " + begin);
    CHECK(lost({erase_value({kDe, begin})}, {.words = {{kDe, begin}}}).empty());
    CHECK(lost({erase_value({kDe})}) == kDe + " " + begin);
    CHECK(lost({set_value({kDe}, json("[]"))}) == kDe + " " + begin);
    // Something else than a text goes in no way.
    CHECK(lost({words(kEn, "slip", "x")}, {.words = {{kEn, "slip"}}}) == kEn + " slip");
    CHECK(lost({erase_value({kEn, std::string{"slip"}})}, {.words = {{kEn, "slip"}}}) == kEn + " slip");
    // An id in braces may get another name, and nothing beside it.
    CHECK(lost({words(kEn, "gate", "To {place:door}, {empire:them}!")}).empty());
    CHECK(lost({words(kEn, "gate", "To {place:door}, {empire:them}?")}) == kEn + " gate");
    // With the part that showed it a text may go, but not while another part shows it, and not when there is a script.
    const Path briefing = b.in_map({std::string{"briefing"}});
    CHECK(lost({erase_value(briefing), erase_value({kEn, begin}), erase_value({kDe, begin})}).empty());
    CHECK(lost({erase_value(briefing), set_value(kTitle, text_value(begin)), erase_value({kDe, begin})}) ==
          kDe + " " + begin);
    CHECK(lost({erase_value(briefing), erase_value({kDe, begin}),
                set_value({std::string{campaign::kScriptFile}}, text_value("local none = 1\n"))}) == kDe + " " + begin);
    // What nobody showed must not speak for a part that is new.
    CHECK(lost({set_value(b.begin(), text_value("left.over")), words(kEn, "left.over", "x")}) == kDe + " left.over");
    // A ready-made story takes the texts of the stations, not those of the campaign and what nobody shows.
    const Meant story{.story = true};
    CHECK(lost({words(kEn, begin, "Else"), erase_value({kDe, begin})}, story).empty());
    CHECK(lost({words(kEn, b.key(kTitle), "Else")}, story) == kEn + " " + b.key(kTitle));
    CHECK(lost({erase_value({kDe, std::string{"left.over"}})}, story) == kDe + " left.over");
    // The reserve of the ships that come along is the id of a design, not the name of a text (#2525).
    const Path bring = b.in_map({std::string{"bring"}});
    b.by_hand({set_value(bring, json(R"({ "ships": { "reserve": "left.over" } })"))});
    const Document& with_ships = b.work->document();  // the campaign was opened again: `before` is no more
    Document after = with_ships;
    REQUIRE(after.change("t", {erase_value(bring), erase_value({kDe, std::string{"left.over"}})}).has_value());
    const auto found = lost_text(with_ships, after, {});
    REQUIRE(found);
    CHECK(found->first + " " + found->second == kDe + " left.over");
}

TEST_CASE("text rule: nothing writes into the campaign without asking it", "[editor][texts][rule]") {
    // One new call of the document in Work, and this test says so: it belongs into carry_out() or type_into().
    std::ifstream in(fs::path{OPENMOO2_SOURCE_DIR} / "src" / "editor" / "src" / "work.cpp", std::ios::binary);
    const std::string source{std::istreambuf_iterator<char>(in), {}};
    REQUIRE_FALSE(source.empty());
    const auto count = [&](std::string_view word) {
        std::size_t out = 0;
        for (std::size_t at = source.find(word); at != std::string::npos; at = source.find(word, at + 1)) {
            ++out;
        }
        return out;
    };
    CHECK(count("document_.change(") == 1);     // carry_out
    CHECK(count("document_.join(") == 1);       // carry_out
    CHECK(count("document_.type(") == 1);       // type_into
    CHECK(count("document_.take(") == 1);       // tell_story
    CHECK(count("rename_id(document_,") == 1);  // type_id
    CHECK(count("change_plan(") == 0);
    CHECK(count("kept(") >= 5);  // its own head, and before each of these
}

// ---- the ways in which a text was lost ------------------------------------------------------------------------------

TEST_CASE("text rule: only the text that was typed gets words of the program (#2739)", "[editor][texts][rule]") {
    using Text = Work::Text;
    Bench b;
    for (const bool first : {true, false}) {
        INFO("typed: " << (first ? "before the map" : "after it"));
        const std::string typed = b.key(first ? b.begin() : b.end()), other = b.key(first ? b.end() : b.begin());
        b.by_hand({set_value({kEn, other}, json(R"(["keep"])")), words(kEn, typed, "My own words")});
        for (const char* said : {"Mine", "", " "}) {
            INFO("said: " << said);
            REQUIRE(b.work->type(first ? Text::begin : Text::end, "t", said).empty());
            b.work->finish_typing();
            const JsonValue* slip = b.work->document().find({kEn, other});
            REQUIRE(slip != nullptr);
            CHECK(slip->is_array());
            const Plan& plan = b.work->plan();
            CHECK(b.at(kEn, typed) == (std::string{said} == "Mine" ? "Mine" : first ? own_begin(plan) : own_end(plan)));
            // All of it is one step: the words of the program belong to the typing.
            REQUIRE(b.work->undo());
            CHECK(b.at(kEn, typed) == "My own words");
            CHECK(b.work->undo_name().empty());
        }
        b.by_hand({words(kEn, other, "Again")});
    }
}

TEST_CASE("text rule: an emptied field that is still open is not saved (#2741)", "[editor][texts][rule][files]") {
    constexpr int kLong = 60'000;
    Bench b;
    b.by_hand({words(kEn, b.key(kTitle), "The long way"), words(kDe, b.key(kTitle), "Der lange Weg"),
               words(kEn, b.key(b.begin()), "My words")});
    const std::string title = b.key(kTitle), begin = b.key(b.begin());
    struct Field {
        std::string file{}, key{}, before{};
        std::function<Words(const std::string&)> type{};
        std::string after{};
    };
    Work& w = *b.work;
    const std::array fields{
        Field{kEn, title, "The long way", [&](const std::string& s) { return w.type_row("t", b.row(kTitle), s); },
              "The long way"},
        Field{kDe, title, "Der lange Weg",
              [&](const std::string& s) { return w.type_translation("t", title, "de", s); }, "-"},
        Field{kEn, begin, "My words", [&](const std::string& s) { return w.type(Work::Text::begin, "t", s); },
              own_begin(w.plan())}};
    for (const Field& f : fields) {
        INFO(f.file << ": " << f.key);
        CHECK(b.on_disk(f.file, f.key) == f.before);
        // What has words is saved, also while it is typed.
        REQUIRE(f.type("Half a").empty());
        w.tick(kLong);
        CHECK(w.lamp() == Work::Lamp::saved);
        CHECK(b.on_disk(f.file, f.key) == "Half a");
        for (const char* blank : {"", "  "}) {
            REQUIRE(f.type(blank).empty());
            w.tick(kLong);
            CHECK(w.lamp() == Work::Lamp::saving);
            CHECK(b.on_disk(f.file, f.key) == "Half a");
        }
        w.finish_typing();
        w.tick(kLong);
        CHECK(w.lamp() == Work::Lamp::saved);
        // One step takes all of it back; an emptied text of the box is the one that gets the program's words.
        const std::string left = f.key == begin ? f.after : f.file == kDe ? "-" : f.before;
        CHECK(b.on_disk(f.file, f.key) == left);
        REQUIRE(w.undo());
        CHECK(b.at(f.file, f.key) == f.before);
        w.tick(kLong);
        CHECK(b.on_disk(f.file, f.key) == f.before);
    }
    // Saved at once, as before the campaign is played: the field is finished first.
    REQUIRE(fields[0].type("").empty());
    REQUIRE(w.save_now());
    CHECK(b.on_disk(kEn, title) == "The long way");
}

TEST_CASE("text rule: a step of the plan takes no text that is just being typed", "[editor][texts][rule]") {
    Bench b;
    b.by_hand({words(kEn, b.key(b.begin()), "My words")});
    REQUIRE(b.work->type(Work::Text::begin, "t", "").empty());
    // The page has made this plan while the field was empty.
    Plan plan = b.work->plan();
    REQUIRE(plan.begin.empty());
    plan.size = 2;
    REQUIRE(b.work->change("size", plan).empty());
    CHECK(b.said(b.begin(), kEn) == own_begin(b.work->plan()));
    CHECK(b.work->plan().size == 2);
    REQUIRE(b.work->undo());
    REQUIRE(b.work->undo());
    CHECK(b.said(b.begin(), kEn) == "My words");
}

TEST_CASE("text rule: nothing is written for a text that has just gone, and no slip is written over (#2738)",
          "[editor][texts][rule]") {
    Bench b;
    const Path places = b.in_map({std::string{"places"}});
    Path end_title = b.end();
    end_title.resize(3);  // campaign.json, nodes, its number
    end_title.emplace_back(std::string{"title"});
    b.by_hand({set_value(places, json(R"([{ "id": "sun", "star": 3, "name": "sun" }])")), words(kEn, "sun", "Sol"),
               words(kDe, "sun", "Sonne"),
               // Two parts show a list that stands there by a slip.
               set_value({kEn, std::string{"slip"}}, json(R"(["a slip"])")), set_value(b.begin(), text_value("slip")),
               set_value(end_title, text_value("slip"))});
    // The name of the star goes when its field is left empty; its translation cannot be typed any more.
    REQUIRE(b.work->type_place("t", "map", "sun", "").empty());
    CHECK_FALSE(b.work->type_translation("t", "sun", "de", "Neu").empty());
    CHECK(b.at(kEn, "sun") == "-");
    CHECK(b.at(kDe, "sun") == "-");
    REQUIRE(b.work->undo());
    CHECK(b.at(kDe, "sun") == "Sonne");
    // Neither part gets words in the place of the list, and nothing gets a name of its own for it.
    const auto before = b.work->document().files().files;
    const Words title = b.work->type_title("t", b.work->chart().find("map")->ways.front().to, "Words");
    CHECK(title.en.find("something else than a text stands here") != std::string::npos);
    CHECK_FALSE(b.work->type(Work::Text::begin, "t", "Words").empty());
    CHECK(b.work->document().files().files == before);
}

TEST_CASE("text rule: a new ending is switched between victory and defeat, and its page follows (#2760)",
          "[editor][texts][rule]") {
    Bench b;
    const auto& ways = b.work->chart().find("map")->ways;
    const auto lost = std::ranges::find(ways, WayKind::lost, &ChartWay::kind);
    REQUIRE(lost != ways.end());
    const auto added =
        b.work->add_station("add", StationKind::ending, WayRef{"map", static_cast<std::size_t>(lost - ways.begin())});
    INFO(added.fault.en);
    REQUIRE(added.fault.empty());
    CHECK_FALSE(b.work->chart().find(added.station)->victory);
    const auto page = [&](const std::string& station) {
        return page_of(b.work->document(), *b.work->chart().find(station));
    };
    const auto turn = [&](const std::string& station) {
        const bool now = b.work->chart().find(station)->victory;
        const Work::Did did =
            b.work->change_chart("turn", [&](const ChartEdit& e) { return e.set_victory(station, !now); });
        INFO(did.fault.en);
        CHECK(did.fault.empty());
        CHECK(b.work->chart().find(station)->victory != now);
        return own_page(StationKind::ending, !now).en;
    };
    for (int n = 0; n < 3; ++n) {
        const std::string wanted = turn(added.station);
        CHECK(page(added.station).words == wanted);
    }
    // Words of the author stay, whichever way it is switched.
    REQUIRE(b.work->type_text("t", page(added.station).named, "Mine", {}).empty());
    (void)turn(added.station);
    CHECK(page(added.station).words == "Mine");
    // Another page that shares the program's words by hand keeps them.
    (void)turn(added.station);
    const std::string own = own_page(StationKind::ending, b.work->chart().find(added.station)->victory).en;
    const std::string shared = b.key(page(added.station).named);
    b.by_hand({words(kEn, shared, own), set_value(b.begin(), text_value(shared))});
    const std::string wanted = turn(added.station);
    CHECK(page(added.station).words == wanted);
    CHECK(b.said(b.begin(), kEn) == own);
}

TEST_CASE("text rule: a repair that was pressed while its text was typed writes over nothing (#2738)",
          "[editor][texts][rule]") {
    Bench b;
    Plan plan = b.work->plan();
    plan.tasks.push_back(*new_task(Card::settle, plan, b.work->galaxy(), false));
    plan.tasks.back().name = "Lantern";
    REQUIRE(b.work->change("s", plan).empty());
    const Path star = name_named(b.work->document(), b.work->plan().tasks.back().place, "map");
    // Emptied in the table, the name comes back when the field is left; the page complains of it until then.
    REQUIRE(b.work->type_row("t", b.row(star), "").empty());
    const auto point = std::ranges::find(b.work->points(), Point::Repair::plan, &Point::repair);
    INFO(b.points());
    REQUIRE(point != b.work->points().end());
    REQUIRE(b.work->repair("Name it", *point).fault.empty());
    CHECK(b.said(star, kEn) == "Lantern");
    CHECK_FALSE(b.stops());
}

TEST_CASE("text rule: another program at this computer keeps the folder for itself (#2740)",
          "[editor][texts][rule][files]") {
    Bench b;
    b.by_hand({words(kEn, b.key(kTitle), "Before")});
    REQUIRE(b.work->type_title("t", {}, "After").empty());
    std::atomic<bool> held{false}, done{false};
    std::thread other([&] {  // another program, perhaps of somebody else who is signed in, too
        const FolderLock lock{b.folder(), FolderLock::kWait, FolderLock::Reach::computer};
        held = true;
        while (!done) {
            std::this_thread::yield();
        }
    });
    while (!held) {
        std::this_thread::yield();
    }
    const bool saved = b.work->save_now();
    const Work::Lamp lamp = b.work->lamp();
    const Words why = b.work->why(), take = b.work->take_outside(), keep = b.work->keep_mine();
    const bool opened = Work::open(b.folder(), b.root, test::made_up_look()).has_value();
    done = true;
    other.join();
    CHECK_FALSE(saved);
    CHECK(lamp == Work::Lamp::not_saved);
    CHECK_FALSE(opened);
    for (const Words& w : {why, take, keep}) {
        CHECK(w.en.starts_with("Another program is writing there"));
        CHECK(w.de.starts_with("Dort schreibt gerade ein anderes Programm"));
    }
    CHECK(b.on_disk(kEn, b.key(kTitle)) == "Before");
    b.work->tick(60'000);  // it is tried again by itself
    CHECK(b.work->lamp() == Work::Lamp::saved);
    CHECK(b.on_disk(kEn, b.key(kTitle)) == "After");
}

TEST_CASE("text rule: the second text of a guide goes along when the first one gets its own (#2743)",
          "[editor][texts][rule]") {
    Bench b;
    const Path guide = b.in_map({std::string{"guide"}});
    b.by_hand({set_value(guide, json(R"({ "steps": [
                   { "id": "one", "pages": [{ "text": "lead" }], "way": [{ "on": "galaxy-map" }] },
                   { "id": "two", "pages": [{ "text": "lead" }], "way": [{ "on": "galaxy-map" }] }] })")),
               words(kEn, "lead", "Look"), words(kEn, "lead.light", "Look at the light"), words(kDe, "lead", "Schau"),
               words(kDe, "lead.light", "Schau zum Licht"),
               // The next names are taken, one of them by a second text alone.
               words(kDe, "lead.2.light", "Von früher"), words(kEn, "lead.3", "Of somebody else")});
    const auto page = [&](std::size_t step) {
        Path out = guide;
        for (const Step& s : {Step{std::string{"steps"}}, Step{step}, Step{std::string{"pages"}}, Step{std::size_t{0}},
                              Step{std::string{"text"}}}) {
            out.push_back(s);
        }
        return out;
    };
    REQUIRE(b.work->type_row("t", b.row(page(0)), "See").empty());
    b.work->finish_typing();
    const std::string own = b.key(page(0));
    CHECK(own == "lead.4");
    CHECK(b.key(page(1)) == "lead");
    CHECK(b.at(kEn, own) == "See");
    CHECK(b.at(kDe, own) == "Schau");
    CHECK(b.at(kEn, own + ".light") == "Look at the light");
    CHECK(b.at(kDe, own + ".light") == "Schau zum Licht");
    CHECK(b.at(kEn, "lead") == "Look");
    CHECK(b.at(kDe, "lead.light") == "Schau zum Licht");
    CHECK(b.at(kDe, "lead.2.light") == "Von früher");
    CHECK(b.at(kEn, "lead.3") == "Of somebody else");
    REQUIRE(b.work->undo());
    CHECK(b.key(page(0)) == "lead");
    CHECK(b.at(kEn, own + ".light") == "-");
}

TEST_CASE("text rule: another title of the campaign changes no page (#2744)", "[editor][texts][rule]") {
    const auto by_table = [](Bench& b) { return b.work->type_row("t", b.row(kTitle), "The other way"); };
    const auto on_the_chart = [](Bench& b) { return b.work->type_title("t", {}, "The other way"); };
    const auto in_the_guide = [](Bench& b) { return b.work->type(Work::Text::title, "t", "The other way"); };
    const auto by_the_plan = [](Bench& b) {
        Plan plan = b.work->plan();
        plan.title = "The other way";
        return b.work->change("t", plan);
    };
    const std::array<Words (*)(Bench&), 4> kWays{by_table, on_the_chart, in_the_guide, by_the_plan};
    for (std::size_t way = 0; way < kWays.size(); ++way) {
        INFO("way " << way);
        Bench b;
        const std::string title = b.key(kTitle);
        const Path of_map = b.in_map({std::string{"title"}});
        REQUIRE(b.key(of_map) == title);  // a map without a name of its own has that of the campaign
        b.by_hand({words(kEn, title, "The long way"), words(kDe, title, "Der lange Weg"),
                   set_value(b.begin(), text_value(title))});
        REQUIRE(kWays[way](b).empty());
        b.work->finish_typing();
        CHECK(b.said(kTitle, kEn) == "The other way");
        CHECK(b.said(of_map, kEn) == "The other way");  // it goes along, as before
        CHECK(b.said(kTitle, kDe) == "Der lange Weg");
        CHECK(b.said(of_map, kDe) == "Der lange Weg");
        CHECK(b.said(b.begin(), kEn) == "The long way");
        CHECK(b.said(b.begin(), kDe) == "Der lange Weg");
        // Without a page that shows it, too, it stays where it is.
        b.by_hand({set_value(b.begin(), text_value("map.briefing"))});
        const std::string now = b.key(kTitle);
        REQUIRE(b.work->type_title("t", {}, "A third way").empty());
        b.work->finish_typing();
        CHECK(b.key(kTitle) == now);
        CHECK(b.said(of_map, kEn) == "A third way");
    }
}

// ---- what else the reading found ------------------------------------------------------------------------------------

TEST_CASE("text rule review: a map whose opponents know something by hand is one made by hand (#2742)",
          "[editor][plan][rule]") {
    for (const char* member : {"knows", "lacks"}) {
        INFO(member);
        Bench b;
        REQUIRE(b.work->plan_of("map") != nullptr);
        Path at = b.in_map({std::string{"empires"}, std::size_t{1}, std::string{member}});
        b.by_hand({set_value(std::move(at), json("[40]"))});
        CHECK(b.work->plan_of("map") == nullptr);
        CHECK_FALSE(b.work->has_map());
        CHECK(b.work->chart().find("map")->by_hand);
        CHECK_FALSE(b.stops());  // it can be played as it is
    }
}

TEST_CASE("text rule review: the blank at the end of a star's name goes, whoever speaks of the star (#2745)",
          "[editor][chart][rule]") {
    Bench b;
    b.by_hand(
        {set_value(b.in_map({std::string{"places"}}), json(R"([{ "id": "sun", "star": 3, "name": "sun" }])")),
         words(kEn, "sun", "Sol "), words(kDe, "sun", "Sonne "),
         set_value(b.in_map({std::string{"at_start"}}),
                   json(R"([{ "do": "change_planet", "place": "sun", "orbit": 1, "climate": 8, "minerals": 2 }])"))});
    INFO(b.points());
    std::size_t repaired = 0;
    while (b.stops() && repaired < 5) {
        const auto point = std::ranges::find(b.work->points(), Point::Repair::blank, &Point::repair);
        REQUIRE(point != b.work->points().end());
        // SHOW ME leads to where its words can be typed: the place of the goal or effect, or the table.
        CHECK(b.work->target_of(*point).where == (point->file == kEn ? Where::rule : Where::texts));
        REQUIRE(b.work->repair("r", *point).fault.empty());
        ++repaired;
    }
    CHECK(repaired == 2);
    CHECK(b.at(kEn, "sun") == "Sol");
    CHECK(b.at(kDe, "sun") == "Sonne");
    CHECK_FALSE(b.stops());
}

TEST_CASE("text rule review: SHOW ME leads to the file where no page has the part (#2746)", "[editor][showme][rule]") {
    const auto target = [](Bench& b) {
        const auto point = std::ranges::find(b.work->points(), Advice::Kind::stop, &Point::kind);
        INFO(b.points());
        REQUIRE(point != b.work->points().end());
        return b.work->target_of(*point);
    };
    {
        Bench b;
        b.by_hand({set_value(b.in_map({std::string{"at_start"}}),
                             json(R"([{ "do": "forbid", "kind": "technology", "number": 9999 }])"))});
        const Target one = target(b);
        CHECK(one.where == Where::file);
        CHECK(one.file == kMainFile);
        CHECK(one.line > 1);
    }
    {
        Bench b;  // the switch for what comes along stands on a map that something comes before
        b.by_hand({set_value(b.in_map({std::string{"bring"}}), truth_value(true))});
        const Target one = target(b);
        CHECK(one.where == Where::file);
        CHECK(one.line > 1);
    }
    {
        Bench b;  // a list that is none
        b.by_hand({set_value(b.in_map({std::string{"triggers"}}), truth_value(true))});
        CHECK(target(b).where == Where::file);
    }
}

TEST_CASE("text rule review: SHOW ME knows which field of an effect is wrong (#2747)", "[editor][showme][rule]") {
    Bench b;
    b.by_hand(
        {set_value(b.in_map({std::string{"places"}}), json(R"([{ "id": "sun", "star": 3 }])")),
         set_value(b.in_map({std::string{"at_start"}}),
                   json(R"([{ "do": "change_planet", "place": "sun", "orbit": 1, "climate": 99, "minerals": 99 }])"))});
    std::vector<std::string> members;
    for (const Point& p : b.work->points()) {
        if (p.kind == Advice::Kind::stop) {
            const Target t = b.work->target_of(p);
            CHECK(t.where == Where::rule);
            members.push_back(t.member);
        }
    }
    INFO(b.points());
    CHECK(members == std::vector<std::string>{"climate", "minerals"});
}

TEST_CASE("text rule review: a table in any order, with the marks of any program (#2748)", "[editor][texts][rule]") {
    Bench b;
    const std::string id = b.work->text_table().campaign, key = b.key(kTitle);
    // As a program writes it that puts quotation marks only where its own separator stands.
    struct Case {
        const char* first;
        const char* line;
    };
    constexpr std::array kCases{
        Case{"where ({}, en);key;en;de", ";{};{};Neu"}, Case{"key;where ({}, en);en;de", "{0};;{1};Neu"},
        Case{"where ({}, en)\tkey\ten\tde", "\t{}\t{}\tNeu"}, Case{"\"where ({}, en)\",key,en,de", ",{},{},Neu"}};
    const std::string title = b.said(kTitle, kEn);
    for (const Case& c : kCases) {
        INFO(c.first);
        const std::string file = std::vformat(c.first, std::make_format_args(id)) + "\r\n" +
                                 std::vformat(c.line, std::make_format_args(key, title)) + "\r\n";
        const auto taken = read_table_file(b.work->document(), file);
        INFO((taken ? std::string{} : taken.error().en));
        REQUIRE(taken.has_value());
        CHECK(taken->texts == 1);
        CHECK(taken->older == 0);
    }
}

TEST_CASE("text rule review: a folder that cannot be made has words of its own in both languages (#2749)",
          "[editor][texts][rule][files]") {
    {
        Bench b;
        REQUIRE(b.work->save_now());
        std::ofstream(tables_folder(b.root), std::ios::binary) << "no folder";
        const auto none = b.work->write_table("de", true);
        REQUIRE_FALSE(none.has_value());
        CHECK(none.error().en.starts_with("The folder of the tables cannot be made"));
        CHECK(none.error().de.starts_with("Der Ordner der Tabellen lässt sich nicht anlegen"));
        CHECK(none.error().de.find("Gibt es dort eine Datei mit diesem Namen") != std::string::npos);
    }
    Bench b;
    std::ofstream(work_folder(b.root), std::ios::binary) << "no folder";
    CHECK_FALSE(b.work->save_now());
    CHECK(b.work->why().en.starts_with("The folder of the campaign cannot be made in "));
    CHECK(b.work->why().de.starts_with("Der Ordner der Kampagne lässt sich in "));
}
