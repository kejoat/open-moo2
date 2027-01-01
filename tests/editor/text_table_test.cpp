// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The texts of a campaign with two languages side by side (#2515), without its page: the order of the table, a language
// that is begun, translations at their place in the file, and the table as a file: out and in again changes no letter,
// and a stranger's file changes nothing it may not.
#include "openmoo2/editor/text_table.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "kept_copies.hpp"
#include "made_up_galaxy.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/editor/named_texts.hpp"
#include "openmoo2/editor/work.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
namespace fs = std::filesystem;

namespace {

// A value without anything in it.
JsonValue made(JsonValue::Type type) {
    JsonValue out;
    out.type = type;
    return out;
}

struct Bench {
    fs::path root = test::own_root("text-table");
    std::unique_ptr<Work> work{};
    Bench() {
        auto made = Work::begin("en", root, 100, test::made_up_look());
        REQUIRE(made.has_value());
        work = std::move(*made);
    }
    std::string add(StationKind kind, const std::string& station) {
        const auto did = work->add_station("add", kind, station);
        REQUIRE(did.fault.en.empty());
        return did.station;
    }
    void german() { REQUIRE(work->begin_language("l", "de").fault.en.empty()); }
    [[nodiscard]] TextTable table() const { return work->text_table(); }
    // A document like that of the desk, with these words in the two languages, for the texts in their order.
    [[nodiscard]] Document with(const std::vector<std::string>& en, const std::vector<std::string>& de) const {
        Document out = work->document();
        const TextTable all = table();
        std::vector<Command> commands;
        for (std::size_t i = 0; i < all.rows.size(); ++i) {
            if (i < en.size()) {
                commands.push_back(set_value({std::string{"text/en.json"}, all.rows[i].key}, text_value(en[i])));
            }
            if (i < de.size()) {
                commands.push_back(set_value({std::string{"text/de.json"}, all.rows[i].key}, text_value(de[i])));
            }
        }
        const auto done = out.change("texts", std::move(commands));
        INFO((done ? std::string{} : done.error().en));
        REQUIRE(done.has_value());
        return out;
    }
};

std::map<std::string, std::string> words_in(const Document& document, const std::string& language) {
    std::map<std::string, std::string> out;
    const JsonValue* file = document.find({std::format("text/{}.json", language)});
    REQUIRE(file != nullptr);
    for (const JsonMember& m : file->members) {
        out.emplace(m.key, m.value.string);
    }
    return out;
}
TextTable table_of(const Document& document) {
    return read_text_table(document, read_chart(document));
}
// The file with its German column taken into a document that has none of these words.
Document taken_into(const Document& document, const std::string& file) {
    Document out = document;
    REQUIRE(out.change("empty", {set_value({std::string{"text/de.json"}}, made(JsonValue::Type::object))}).has_value());
    const auto taken = read_table_file(out, file);
    INFO((taken ? std::string{} : taken.error().en));
    REQUIRE(taken.has_value());
    for (const auto& left : taken->left_out) {
        UNSCOPED_INFO("line " << left.line << ": " << left.why.en);
    }
    CHECK(taken->left == 0);
    REQUIRE(out.change("take", taken->commands).has_value());
    return out;
}
std::string bytes(const Document& document) {
    std::string out;
    for (const auto& [name, text] : document.files().files) {
        out += name + "\n" + text;
    }
    return out;
}
void write_file(const fs::path& file, std::string_view text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}
std::string read_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// What lies beside a file.
std::vector<std::string> beside(const fs::path& file) {
    std::vector<std::string> out;
    for (const auto& entry : fs::directory_iterator(file.parent_path())) {
        if (entry.path() != file) {
            out.push_back(read_file(entry.path()));
        }
    }
    return out;
}
// The work on this document, as somebody opens it who has written its files by hand.
std::unique_ptr<Work> opened(const Bench& b, const Document& document) {
    const fs::path folder = work_folder(b.root) / "hand";
    for (const auto& [name, text] : document.files().files) {
        write_file(folder / name, text);
    }
    auto work = Work::open(folder, b.root, test::made_up_look());
    REQUIRE(work.has_value());
    return std::move(*work);
}

// What a table has to bear: everything that is a sign of the file itself, of a formula, or gets lost easily.
const std::vector<std::string>& hard_words() {
    static const std::vector<std::string> kWords{"Er sagte: \"Halt; warte, bitte!\"",
                                                 "Zeile eins\nZeile zwei\n\nZeile vier",
                                                 "  zwei Blanks vorn und hinten  ",
                                                 "=1+1",
                                                 "+49 ist eine Vorwahl",
                                                 "- ein Strich",
                                                 "@alle",
                                                 "'=schon mit Strich",
                                                 "''=mit zweien",
                                                 "'Tis nothing",
                                                 "'",
                                                 "\"",
                                                 "\"\"",
                                                 ";,;"};  // no tab: the game takes none in a text
    return kWords;
}

}  // namespace

TEST_CASE("text table: the order of the way, the places and what is missing", "[editor][texts]") {
    Bench b;
    const std::string choice = b.add(StationKind::choice, "map");
    const std::string scene = b.add(StationKind::scene, "map");  // stands before the choice, and later in the file
    TextTable all = b.table();
    CHECK(all.main == "en");
    CHECK(all.other.empty());
    CHECK(all.missing() == 0);
    REQUIRE(all.rows.size() == named_texts(b.work->document()).size());
    CHECK(all.rows.front().station.empty());
    CHECK(all.rows.front().where.de == "Name");
    std::vector<std::string> stations;
    for (const TextRow& row : all.rows) {
        if (!row.station.empty() && (stations.empty() || stations.back() != row.station)) {
            stations.push_back(row.station);
        }
        CHECK_FALSE(row.words.empty());
        CHECK_FALSE((row.where.en.empty() || row.where.de.empty()));
    }
    CHECK(stations == std::vector<std::string>{"map", scene, choice, "end"});
    const auto answer = std::ranges::find_if(all.rows, [](const TextRow& r) { return r.where.en == "answer 2"; });
    REQUIRE(answer != all.rows.end());
    CHECK(answer->where.de == "Antwort 2");
    CHECK(answer->station == choice);

    CHECK(language_to_begin(b.work->document()) == "de");
    b.german();
    CHECK(language_to_begin(b.work->document()).empty());
    all = b.table();
    CHECK(all.other == "de");
    CHECK(all.missing() == all.rows.size());
    CHECK(std::ranges::none_of(b.work->points(), [](const Point& p) { return p.kind == Advice::Kind::stop; }));
}

TEST_CASE("text table: a translation stands where the main language has the text, and goes when it is empty",
          "[editor][texts]") {
    Bench b;
    b.add(StationKind::scene, "map");
    b.german();
    const std::string before = bytes(b.work->document());
    const TextTable all = b.table();
    // From the last to the first: the file has them in the order of the main language all the same.
    for (auto row = all.rows.rbegin(); row != all.rows.rend(); ++row) {
        CHECK(b.work->type_translation("t", row->key, "de", "x").empty());
        CHECK(b.work->type_translation("t", row->key, "de", "xy").empty());
        b.work->finish_typing();
    }
    const JsonValue* en = b.work->document().find({std::string{"text/en.json"}});
    const JsonValue* de = b.work->document().find({std::string{"text/de.json"}});
    REQUIRE(en->members.size() == de->members.size());
    for (std::size_t i = 0; i < en->members.size(); ++i) {
        CHECK(en->members[i].key == de->members[i].key);
        CHECK(de->members[i].value.string == "xy");
    }
    CHECK(b.table().missing() == 0);
    // Two letters are one step.
    for (std::size_t n = 0; n < all.rows.size(); ++n) {
        REQUIRE(b.work->undo());
    }
    CHECK(bytes(b.work->document()) == before);
    // Left empty it is no version, and typed and emptied again nothing is left.
    const std::string key = all.rows.front().key;
    CHECK(b.work->type_translation("t", key, "de", "").empty());
    CHECK(b.work->type_translation("t", key, "de", "Wort").empty());
    CHECK(b.work->type_translation("t", key, "de", "").empty());
    b.work->finish_typing();
    CHECK(bytes(b.work->document()) == before);
    // The main language is none to translate into, and no other one comes in by typing.
    CHECK_FALSE(b.work->type_translation("t", key, "en", "Word").empty());
    CHECK_FALSE(b.work->type_translation("t", key, "fr", "Mot").empty());
    CHECK(bytes(b.work->document()) == before);
}

// A pause updates the list without splitting the field's one undo step.
TEST_CASE("text table: the reader waits for a pause in typing (#2684)", "[editor][texts]") {
    Bench b;
    b.german();
    const std::string key = b.table().rows.front().key;
    const auto before = times_judged();
    REQUIRE(b.work->type_translation("t", key, "de", "A").empty());
    b.work->tick(250);
    REQUIRE(b.work->type_translation("t", key, "de", "Ab").empty());
    b.work->tick(299);
    CHECK(b.work->checking());
    CHECK(b.work->lamp() == Work::Lamp::saving);
    CHECK(b.work->advice().text.en == "Checking ...");
    CHECK(times_judged() == before);
    b.work->tick(1);
    CHECK_FALSE(b.work->checking());
    CHECK(times_judged() == before + 1);
    CHECK(b.work->typing());
    REQUIRE(b.work->type_translation("t", key, "de", "Abc").empty());
    CHECK(times_judged() == before + 1);
    b.work->finish_typing();
    CHECK(times_judged() == before + 2);
    REQUIRE(b.work->undo());
    CHECK_FALSE(words_in(b.work->document(), "de").contains(key));
    REQUIRE(b.work->redo());
    CHECK(words_in(b.work->document(), "de").at(key) == "Abc");
    REQUIRE(b.work->type_translation("t", key, "de", "Abcd").empty());
    REQUIRE(b.work->checking());
    REQUIRE(b.work->save_now());
    CHECK_FALSE(b.work->checking());
    CHECK(b.work->lamp() == Work::Lamp::saved);
}

TEST_CASE("text table: out and in again changes no letter", "[editor][texts]") {
    Bench b;
    for (int n = 0; n < 5; ++n) {
        b.add(StationKind::scene, "map");
    }
    b.german();
    std::vector<std::string> en = hard_words(), de = hard_words();
    std::ranges::reverse(en);
    de.emplace_back("Größe, Straße, Äpfel, Öl, Übermut");
    // Not in the places of names of stars; there are none on this desk.
    const Document document = b.with(en, de);
    for (const char separator : {',', ';', '\t'}) {
        for (const bool german : {false, true}) {
            const std::string file = table_file(table_of(document), separator, german);
            INFO("separator " << static_cast<int>(separator));
            // Nothing new in it: nothing is changed.
            const auto same = read_table_file(document, file);
            REQUIRE(same.has_value());
            CHECK(same->commands.empty());
            CHECK(same->texts == 0);
            CHECK(same->same == words_in(document, "de").size());
            CHECK(same->older == 0);
            CHECK(same->left == 0);
            // Into a campaign without a German word: letter for letter what it was.
            const Document again = taken_into(document, file);
            CHECK(words_in(again, "de") == words_in(document, "de"));
            CHECK(words_in(again, "en") == words_in(document, "en"));
            // Spreadsheet programs write other line ends, and no mark.
            std::string other = file.substr(3);
            for (std::size_t at = 0; (at = other.find("\r\n", at)) != std::string::npos;) {
                other.erase(at, 1);
            }
            CHECK(words_in(taken_into(document, other), "de") == words_in(document, "de"));
        }
    }
}

TEST_CASE("text table: made-up texts come back letter for letter", "[editor][texts]") {
    Bench b;
    for (int n = 0; n < 8; ++n) {
        b.add(StationKind::scene, "map");
    }
    b.german();
    std::minstd_rand random(2515);
    constexpr std::array<std::string_view, 18> kSigns{"\"", "'", ",", ";", "\t", "\n", " ", "=", "+",
                                                      "-",  "@", "a", "ß", "Ü",  "\\", "{", "€", "0"};
    const std::size_t count = b.table().rows.size();
    for (int round = 0; round < 60; ++round) {
        std::vector<std::string> de;
        for (std::size_t i = 0; i < count; ++i) {
            std::string words;
            for (std::size_t n = 1 + random() % 9; n > 0; --n) {
                const std::string_view sign = kSigns[random() % kSigns.size()];
                words += sign == "\t" ? std::string_view{"|"} : sign;  // a tab is no sign of a text
            }
            de.push_back(std::move(words));
        }
        const Document document = b.with({}, de);
        const char separator = round % 2 == 0 ? ',' : ';';
        CHECK(words_in(taken_into(document, table_file(table_of(document), separator, true)), "de") ==
              words_in(document, "de"));
    }
}

TEST_CASE("text table: nothing in the file runs in a spreadsheet program", "[editor][texts]") {
    Bench b;
    b.german();
    const std::string evil = "=HYPERLINK(\"http://example.org\")";
    TextTable all = table_of(b.with({evil, "+1", "-1", "@x"}, {evil, "'=2"}));
    all.rows.front().title = "=1+1";  // a station may have any name
    const std::string file = table_file(all, ';', false);
    for (std::size_t at = 0; (at = file.find_first_of(";\n", at)) != std::string::npos; ++at) {
        if (at + 2 < file.size() && file[at + 1] == '"') {
            CHECK(std::string_view{"=+-@\t"}.find(file[at + 2]) == std::string_view::npos);
        }
    }
    CHECK(file.find("\"'=HYPERLINK(\"\"http") != std::string::npos);
}

TEST_CASE("text table: a file that is none of ours is refused as a whole", "[editor][texts][hostile]") {
    Bench b;
    b.german();
    const Document& document = b.work->document();
    const std::string key = b.table().rows.front().key;
    const std::string head = "key;where;en;de\r\n";
    struct Case {
        std::string file, says;
    };
    const std::vector<Case> cases{
        {"", "must name its columns"},
        {"key\r\n", "must name its columns"},
        {"name;de\r\nx;y\r\n", "no column \"key\""},
        {"key;where\r\n", "no column with another language"},
        {"key;en\r\ntitle;x\r\n", "no column with another language"},
        {"key;de;de\r\n", "Two columns"},
        {"key;key;de\r\n", "Two columns"},
        {head + key + ";;x;\"never closed\r\n", "never closed"},
        {head + key + ";;x;\"closed\" and more\r\n", "behind a closing quotation mark"},
        {head + key +
             ";;x;Gr\xF6\xDF"
             "e\r\n",
         "UTF-8"},  // as "CSV" without UTF-8 is written
        {std::string{"\xFF\xFEk\0e\0y\0", 8}, "UTF-8"},
        {head + std::string{"a\0b", 3}, "UTF-8"},
        {head + std::string(100, ';') + "\r\n", "columns"},
        {std::string(kMostTableBytes + 1, ';'), "bytes"},
    };
    for (const Case& c : cases) {
        const auto taken = read_table_file(document, c.file);
        INFO(c.says);
        REQUIRE_FALSE(taken.has_value());
        CHECK(taken.error().en.find(c.says) != std::string::npos);
        CHECK_FALSE(taken.error().de.empty());
        CHECK(taken.error().en.size() < 250);
    }
    std::string lines = head;
    for (std::size_t n = 0; n <= campaign::kMaxTexts; ++n) {
        lines += std::format("k{};;;x\r\n", n);
    }
    REQUIRE_FALSE(read_table_file(document, lines).has_value());
}

TEST_CASE("text table: a line that may not be is left out and told, the others are taken", "[editor][texts][hostile]") {
    Bench b;
    b.add(StationKind::scene, "map");
    Plan plan = b.work->plan();
    plan.tasks.push_back(*new_task(Card::settle, plan, b.work->galaxy(), false));
    plan.tasks.back().name = "Lantern";
    REQUIRE(b.work->change("s", plan).empty());
    b.german();
    const TextTable all = b.table();
    const auto star = std::ranges::find_if(all.rows, [](const TextRow& r) { return limit_of(r).star; });
    REQUIRE(star != all.rows.end());
    std::vector<const TextRow*> others;  // three texts that are no names of stars
    for (const TextRow& r : all.rows) {
        if (!limit_of(r).star) {
            others.push_back(&r);
        }
    }
    REQUIRE(others.size() >= 3);
    const std::string first = others[0]->key, second = others[1]->key, third = others[2]->key;

    std::string file = "key,where,en,de,fr\r\n";                         // 1: fr is no language of ours
    file += first + ",x,\"" + others[0]->words + "\",Der Name,Nom\r\n";  // 2
    file += "no.such.text,,,Hallo,\r\n";                                 // 3
    file += second + ",,other words than ours,\"Zwei\r\nZeilen\",\r\n";  // 4 and 5, with another original
    file += first + ",,,Noch einmal,\r\n";                               // 6
    file += star->key + ",,,Ein viel zu langer Name,\r\n";               // 7
    file += third + ",,,\"" + std::string(campaign::kMaxTextLength + 1, 'a') + "\",\r\n";  // 8
    file += "\r\n";                                                                        // 9
    file += "text/en.json,,,x,\r\n";                                                       // 10
    file += "../../evil,,,x,\r\n";                                                         // 11
    const std::string before = bytes(b.work->document());
    const auto taken = read_table_file(b.work->document(), file);
    REQUIRE(taken.has_value());
    CHECK(taken->texts == 2);
    CHECK(taken->older == 1);
    std::vector<std::uint32_t> lines;
    for (const auto& left : taken->left_out) {
        INFO(left.line << ": " << left.why.en);
        lines.push_back(left.line);
        CHECK_FALSE((left.why.en.empty() || left.why.de.empty()));
    }
    CHECK(lines == std::vector<std::uint32_t>{1, 3, 6, 7, 8, 10, 11});
    CHECK(taken->left == lines.size());
    CHECK(bytes(b.work->document()) == before);  // reading alone changes nothing

    Document document = b.work->document();
    REQUIRE(document.change("take", taken->commands).has_value());
    CHECK(words_in(document, "de") ==
          std::map<std::string, std::string>{{first, "Der Name"}, {second, "Zwei\nZeilen"}});
    CHECK(words_in(document, "en") == words_in(b.work->document(), "en"));
    CHECK(campaign::open_package(document.files()).has_value());

    // A control character is no letter, an empty cell is no change.
    const std::string sign = "key,de\r\n" + first +
                             ",a\x01"
                             "b\r\n" +
                             second + ",\r\n";
    const auto none = read_table_file(document, sign);
    REQUIRE(none.has_value());
    CHECK(none->commands.empty());
    CHECK(none->left == 1);
    // Very many of them: the first ones are told, and all are counted.
    std::string many = "key,de\r\n";
    for (int n = 0; n < 500; ++n) {
        many += std::format("k{},x\r\n", n);
    }
    const auto counted = read_table_file(document, many);
    REQUIRE(counted.has_value());
    CHECK(counted->left_out.size() == kMostLeftOut);
    CHECK(counted->left == 500);
}

TEST_CASE("text table: written beside the campaigns, changed outside and taken as one step", "[editor][texts][files]") {
    Bench b;
    b.german();
    const TextTable all = b.table();
    REQUIRE_FALSE(b.work->take_table("t").has_value());  // there is none
    const auto file = b.work->write_table("de", true);
    INFO((file ? std::string{} : file.error().en));
    REQUIRE(file.has_value());
    CHECK(file->parent_path() == tables_folder(b.root));
    CHECK(file->extension() == ".csv");
    CHECK(fs::exists(b.work->folder() / "campaign.json"));  // it has the name of the campaign's folder
    // As it is nothing is taken.
    auto taken = b.work->take_table("t");
    REQUIRE(taken.has_value());
    CHECK(taken->texts == 0);
    const std::string undo = b.work->undo_name();
    // Somebody has translated two of them.
    std::string text = read_file(*file);
    const auto translate_in = [&](const std::string& key, const std::string& words) {
        const std::size_t line = text.find("\"" + key + "\"");
        REQUIRE(line != std::string::npos);
        const std::size_t end = text.find("\"\"\r\n", line);
        REQUIRE(end != std::string::npos);
        text.replace(end, 2, "\"" + words + "\"");
    };
    translate_in(all.rows[0].key, "Eins");
    translate_in(all.rows[1].key, "Zwei");
    write_file(*file, text);
    const std::string before = bytes(b.work->document());
    taken = b.work->take_table("the table");
    REQUIRE(taken.has_value());
    CHECK(taken->texts == 2);
    CHECK(b.work->undo_name() == "the table");
    CHECK(words_in(b.work->document(), "de") ==
          std::map<std::string, std::string>{{all.rows[0].key, "Eins"}, {all.rows[1].key, "Zwei"}});
    REQUIRE(b.work->undo());
    CHECK(bytes(b.work->document()) == before);
    CHECK(b.work->undo_name() == undo);

    // What somebody has put there and nobody has read yet is not lost by writing again.
    translate_in(all.rows[2].key, "Drei");
    write_file(*file, text);
    REQUIRE(b.work->write_table("de", true).has_value());
    std::vector<std::string> kept;
    for (const auto& entry : fs::directory_iterator(file->parent_path())) {
        if (entry.path() != *file) {
            kept.push_back(read_file(entry.path()));
        }
    }
    REQUIRE(kept.size() == 1);
    CHECK(kept.front() == text);
    // Our own is written over without a copy.
    REQUIRE(b.work->type_translation("t", all.rows[0].key, "de", "Neu").empty());
    REQUIRE(b.work->write_table("de", true).has_value());
    CHECK(std::distance(fs::directory_iterator(file->parent_path()), fs::directory_iterator()) == 2);
}

TEST_CASE("text table review: what was not taken, or is taken back, is kept when the table is written again",
          "[editor][texts][files][review]") {
    for (const bool undone : {false, true}) {
        INFO("undone " << undone);
        Bench b;
        fs::remove_all(tables_folder(b.root));  // what the round before has left there
        b.german();
        const TextTable all = b.table();
        const auto file = b.work->write_table("de", false);
        REQUIRE(file.has_value());
        const std::string text = std::format("key,de\r\n{},Eins\r\n{},\"{}\"\r\n", all.rows[0].key, all.rows[1].key,
                                             std::string(campaign::kMaxTextLength + 1, 'a'));
        write_file(*file, text);
        const auto taken = b.work->take_table("t");
        REQUIRE(taken.has_value());
        CHECK(taken->texts == 1);
        CHECK(taken->left == 1);
        if (undone) {
            REQUIRE(b.work->undo());
        }
        REQUIRE(b.work->write_table("de", false).has_value());
        CHECK(beside(*file) == std::vector<std::string>{text});
    }
}

TEST_CASE("text table review: a separator in a text without quotation marks cuts nothing off",
          "[editor][texts][hostile][review]") {
    Bench b;
    b.add(StationKind::scene, "map");
    b.german();
    const TextTable all = b.table();
    REQUIRE(all.rows.size() >= 4);
    std::string file = "key;where;en;de\r\n";
    file += all.rows[0].key + ";x;Hello;Halt; warte\r\n";      // 2: the translation
    file += all.rows[1].key + ";x;Stop; wait;\r\n";            // 3: the original, and nobody has translated it
    file += all.rows[2].key + ";x;Hello;\"Halt; warte\"\r\n";  // 4
    file += all.rows[3].key + ";x;Hello;Gut\r\n";              // 5
    const auto taken = read_table_file(b.work->document(), file);
    REQUIRE(taken.has_value());
    CHECK(taken->texts == 2);
    REQUIRE(taken->left_out.size() == 2);
    CHECK(taken->left_out[0].line == 2);
    CHECK(taken->left_out[1].line == 3);
    CHECK(taken->left_out[0].why.en.find("more columns") != std::string::npos);
    CHECK(taken->left_out[0].why.de.find("mehr Spalten") != std::string::npos);
    Document document = b.work->document();
    REQUIRE(document.change("take", taken->commands).has_value());
    CHECK(words_in(document, "de") ==
          std::map<std::string, std::string>{{all.rows[2].key, "Halt; warte"}, {all.rows[3].key, "Gut"}});
}

TEST_CASE("text table review: how many translations went for others is counted", "[editor][texts][review]") {
    Bench b;
    b.german();
    const TextTable all = b.table();
    REQUIRE(b.work->type_translation("t", all.rows[0].key, "de", "Neu").empty());
    REQUIRE(b.work->type_translation("t", all.rows[1].key, "de", "Gleich").empty());
    b.work->finish_typing();
    const auto taken = read_table_file(
        b.work->document(),
        std::format("key,de\r\n{},Alt\r\n{},Gleich\r\n{},Dazu\r\n", all.rows[0].key, all.rows[1].key, all.rows[2].key));
    REQUIRE(taken.has_value());
    CHECK(taken->texts == 1);  // the one that is new
    CHECK(taken->same == 1);
    CHECK(taken->asked == 1);
    const auto over = read_table_file(
        b.work->document(),
        std::format("key,de\r\n{},Alt\r\n{},Gleich\r\n{},Dazu\r\n", all.rows[0].key, all.rows[1].key, all.rows[2].key),
        true);
    REQUIRE(over.has_value());
    CHECK(over->texts == 2);
    CHECK(over->replaced == 1);
    CHECK(over->asked == 0);
}

TEST_CASE("text table review: a file that is no list of texts is not written over",
          "[editor][texts][hostile][review]") {
    Bench b;
    b.german();
    Document document = b.work->document();
    JsonValue list = made(JsonValue::Type::array);
    list.items.push_back(text_value("a translation that somebody has put into a list"));
    REQUIRE(document.change("a slip", {set_value({std::string{"text/de.json"}}, std::move(list))}).has_value());
    const auto taken = read_table_file(document, "key,de\r\n" + b.table().rows.front().key + ",Eins\r\n");
    REQUIRE_FALSE(taken.has_value());
    CHECK(taken.error().en.find("text/de.json is no list of texts") != std::string::npos);
    CHECK(taken.error().de.find("text/de.json ist keine Liste von Texten") != std::string::npos);
}

TEST_CASE("text table review: the table of another campaign writes over nothing by itself",
          "[editor][texts][hostile][review]") {
    Bench b;
    b.german();
    const TextTable all = b.table();
    const std::string first = all.rows[0].key, second = all.rows[1].key;
    CHECK_FALSE(all.campaign.empty());
    REQUIRE(b.work->type_translation("t", first, "de", "Mein Name").empty());
    b.work->finish_typing();
    const Document& ours = b.work->document();
    // One whose first language is another: its German column holds originals, no translations.
    const std::string german = std::format("key,\"where (own.other, de)\",de,en\r\n{},,Fremd,Strange\r\n", first);
    const auto refused = read_table_file(ours, german);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().en.find("whose first language is German. Here it is English.") != std::string::npos);
    CHECK(refused.error().de.find("deren erste Sprache Deutsch ist. Hier ist es Englisch.") != std::string::npos);
    // One with the same languages, and one that does not say: the gap is filled, the translation stays until asked.
    for (const std::string& head : {std::string{"\"where (own.other, en)\""}, std::string{"where"}}) {
        INFO(head);
        const std::string file = std::format("key,{},en,de\r\n{},,{},Fremd\r\n{},,\"{}\",Dazu\r\n", head, first,
                                             all.rows[0].words, second, all.rows[1].words);
        const auto kept = read_table_file(ours, file);
        REQUIRE(kept.has_value());
        CHECK(kept->texts == 1);
        CHECK(kept->asked == 1);
        CHECK(kept->replaced == 0);
        const auto over = read_table_file(ours, file, true);
        REQUIRE(over.has_value());
        CHECK(over->texts == 2);
        CHECK(over->replaced == 1);
    }
    // Our own: with the same original it is the translator's newer one, with another original it is asked for.
    const std::string head = std::format("key,\"where ({}, en)\",en,de\r\n", all.campaign);
    CHECK(table_file(all, ',', false).find(std::format("\"key\",\"where ({}, en)\",\"en\",\"de\"", all.campaign)) !=
          std::string::npos);
    const auto same = read_table_file(ours, head + first + ",," + all.rows[0].words + ",Neuer\r\n");
    REQUIRE(same.has_value());
    CHECK(same->replaced == 1);
    const auto older = read_table_file(ours, head + first + ",,Another original,Neuer\r\n");
    REQUIRE(older.has_value());
    CHECK(older->texts == 0);
    CHECK(older->asked == 1);
    // An empty version is none.
    Document blank = ours;
    REQUIRE(blank.change("blank", {set_value({std::string{"text/de.json"}, first}, text_value(" "))}).has_value());
    const auto filled = read_table_file(blank, "key,de\r\n" + first + ",Eins\r\n");
    REQUIRE(filled.has_value());
    CHECK(filled->asked == 0);
    CHECK(filled->replaced == 0);
    CHECK(filled->texts == 1);
}

TEST_CASE("text table review: an emptied title or name of a star comes back with its translation",
          "[editor][texts][review]") {
    Bench b;
    Plan plan = b.work->plan();
    plan.title = "The long way home";
    plan.tasks.push_back(*new_task(Card::settle, plan, b.work->galaxy(), false));
    plan.tasks.back().name = "Lantern";
    REQUIRE(b.work->change("s", plan).empty());
    const std::string scene = b.add(StationKind::scene, "map");
    REQUIRE(b.work->type_title("t", scene, "The old lamp").empty());
    b.work->finish_typing();
    b.german();
    std::size_t tried = 0;
    for (std::size_t n = 0; n < b.table().rows.size(); ++n) {
        const TextRow before = b.table().rows[n];
        INFO(before.key << ": " << before.words);
        REQUIRE(b.work->type_translation("t", before.key, "de", "Deutsch").empty());
        b.work->finish_typing();
        const std::string whole = bytes(b.work->document());
        std::string words = before.words;
        while (!words.empty()) {  // letter by letter
            words.pop_back();
            while (!words.empty() && (static_cast<unsigned char>(words.back()) & 0x80U) != 0) {
                words.pop_back();
            }
            const auto rows = b.table().rows;
            const auto row = std::ranges::find(rows, before.named, &TextRow::named);
            REQUIRE(row != rows.end());
            REQUIRE(b.work->type_row("t", *row, words).empty());
        }
        b.work->finish_typing();
        const auto rows = b.table().rows;
        const auto row = std::ranges::find(rows, before.named, &TextRow::named);
        REQUIRE(row != rows.end());
        CHECK(row->words == before.words);
        CHECK(row->other == "Deutsch");
        tried += limit_of(before, true).star || !limit_of(before, true).lines ? std::size_t{1} : std::size_t{0};
        if (before.words != plan.title) {  // the first map shares that one, and gets nothing of its own either
            CHECK(bytes(b.work->document()) == whole);
        }
    }
    CHECK(tried >= 4);  // the campaign, the scene, the end, the star
}

TEST_CASE("text table review: a text of its own never takes the name of somebody else's translation",
          "[editor][texts][review]") {
    for (const std::string& shared : {std::string{"story"}, std::string(campaign::kMaxKeyLength, 'a')}) {
        INFO(shared);
        Bench b;
        b.add(StationKind::scene, "map");
        b.add(StationKind::scene, "map");
        b.german();
        std::vector<Path> pages;
        for (const TextRow& r : b.table().rows) {
            if (r.where.en == "page 1" && r.station != "end") {
                pages.push_back(r.named);
            }
        }
        REQUIRE(pages.size() >= 2);
        // Two pages show one text; a German one lies there that English does not have.
        const std::string left = shared.substr(0, campaign::kMaxKeyLength - 2) + ".2";
        Document document = b.work->document();
        REQUIRE(
            document
                .change("by hand", {set_value(pages[0], text_value(shared)), set_value(pages[1], text_value(shared)),
                                    set_value({std::string{"text/en.json"}, shared}, text_value("The story")),
                                    set_value({std::string{"text/de.json"}, shared}, text_value("Die Geschichte")),
                                    set_value({std::string{"text/de.json"}, left}, text_value("Von jemand anderem"))})
                .has_value());
        const auto work = opened(b, document);
        const TextTable all = work->text_table();
        const auto row = std::ranges::find(all.rows, shared, &TextRow::key);
        REQUIRE(row != all.rows.end());
        REQUIRE(work->type_row("t", *row, "Another story").empty());
        work->finish_typing();
        const auto german = words_in(work->document(), "de");
        CHECK(german.at(left) == "Von jemand anderem");
        CHECK(german.at(shared) == "Die Geschichte");
        const TextTable now = work->text_table();
        const auto own = std::ranges::find(now.rows, row->named, &TextRow::named);
        REQUIRE(own != now.rows.end());
        CHECK(own->key != shared);
        CHECK(own->key != left);
        CHECK(own->key.size() <= campaign::kMaxKeyLength);
        CHECK(own->words == "Another story");
        CHECK(own->other == "Die Geschichte");  // what it said before
    }
    // A new station does not begin with the leftover of an older one.
    Bench b;
    b.german();
    Document document = b.work->document();
    REQUIRE(document
                .change("left", {set_value({std::string{"text/de.json"}, std::string{"scene.title"}},
                                           text_value("Von früher"))})
                .has_value());
    const auto work = opened(b, document);
    REQUIRE(work->add_station("add", StationKind::scene, "map").fault.empty());
    CHECK(std::ranges::none_of(work->text_table().rows, [](const TextRow& r) { return r.other == "Von früher"; }));
}

TEST_CASE("text table review: undo and redo leave no blank translation behind", "[editor][texts][review]") {
    Bench b;
    b.german();
    const std::string key = b.table().rows[1].key;
    REQUIRE(b.work->type_translation("t", key, "de", "Hallo").empty());
    b.work->finish_typing();
    REQUIRE(b.work->type_translation("t", key, "de", "").empty());
    REQUIRE(b.work->undo());
    CHECK(words_in(b.work->document(), "de").at(key) == "Hallo");
    REQUIRE(b.work->redo());
    b.work->finish_typing();
    CHECK_FALSE(words_in(b.work->document(), "de").contains(key));  // the player reads the first language
    CHECK_FALSE(b.table().rows[1].there);
    // The same for the first language: it says again what it said, and Redo does not make it blank.
    const TextRow row = b.table().rows[1];
    REQUIRE(b.work->type_row("t", row, "").empty());
    REQUIRE(b.work->undo());
    (void)b.work->redo();
    b.work->finish_typing();
    CHECK(b.table().rows[1].words == row.words);
}

TEST_CASE("text table review: a table another program is writing is not touched, and a full disk is called one",
          "[editor][texts][files][review]") {
    Bench b;
    b.german();
    const auto file = b.work->write_table("de", false);
    REQUIRE(file.has_value());
    const std::string before = read_file(*file);
    REQUIRE(b.work->type_translation("t", b.table().rows[0].key, "de", "Eins").empty());
    {
        std::atomic<bool> held{false}, done{false};
        std::thread other([&] {  // another program is a thread here
            const FolderLock lock{file->parent_path(), FolderLock::kWait, FolderLock::Reach::computer};
            held = true;
            while (!done) {
                std::this_thread::yield();
            }
        });
        while (!held) {
            std::this_thread::yield();
        }
        const auto busy = b.work->write_table("de", false);
        done = true;
        other.join();
        REQUIRE_FALSE(busy.has_value());
        CHECK(busy.error().en.starts_with("Another program is writing"));
        CHECK(busy.error().de.starts_with("Dort schreibt gerade ein anderes Programm"));
        CHECK(read_file(*file) == before);
    }
    {
        const DiskFullAfter full{0, file->filename()};
        const auto none = b.work->write_table("de", false);
        REQUIRE_FALSE(none.has_value());
        CHECK(none.error().en.find("Is the disk full") != std::string::npos);
        CHECK(none.error().de.find("Ist der Datenträger voll") != std::string::npos);
        CHECK(none.error().de.find("anderes Programm") == std::string::npos);
        CHECK(read_file(*file) == before);
    }
    CHECK(b.work->write_table("de", false).has_value());
}

TEST_CASE("text table review: no language gets more texts than the game reads", "[editor][texts][review]") {
    Bench b;
    b.german();
    const TextTable all = b.table();
    Document document = b.work->document();
    JsonValue german = made(JsonValue::Type::object);
    german.members.push_back({all.rows[0].key, text_value("Eins")});
    while (german.members.size() < campaign::kMaxTexts) {
        german.members.push_back({std::format("left.{}", german.members.size()), text_value("x")});
    }
    REQUIRE(document.change("many", {set_value({std::string{"text/de.json"}}, german)}).has_value());
    REQUIRE(campaign::open_package(document.files()).has_value());
    // One more: by a table and by hand.
    const auto more = read_table_file(document, "key,de\r\n" + all.rows[1].key + ",Zwei\r\n");
    REQUIRE(more.has_value());
    const auto refused = document.change("take", more->commands);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().en == "text/de.json would have 5001 texts, at most 5000 are possible.");
    CHECK(refused.error().de == "text/de.json hätte 5001 Texte, möglich sind höchstens 5000.");
    CHECK_FALSE(document.change("one", translate(document, all.rows[1].key, "de", "Zwei")).has_value());
    // Another word in the place of one is no text more, and one less is allowed also when there are too many.
    const auto other = read_table_file(document, "key,de\r\n" + all.rows[0].key + ",Anders\r\n", true);
    REQUIRE(other.has_value());
    CHECK(document.change("take", other->commands).has_value());
    CHECK(document.change("one less", {erase_value({std::string{"text/de.json"}, std::string{"left.7"}})}).has_value());
    CHECK(document.change("one", translate(document, all.rows[1].key, "de", "Zwei")).has_value());
}

TEST_CASE("text table review: a text that is the name of a star, too, has the room of one", "[editor][texts][review]") {
    Bench b;
    Plan plan = b.work->plan();
    plan.tasks.push_back(*new_task(Card::settle, plan, b.work->galaxy(), false));
    plan.tasks.back().name = "Lantern";
    REQUIRE(b.work->change("s", plan).empty());
    b.german();
    const TextTable all = b.table();
    const auto star = std::ranges::find_if(all.rows, [](const TextRow& r) { return r.star; });
    REQUIRE(star != all.rows.end());
    Document document = b.work->document();
    // The title of the campaign comes first in the file, and the star takes the same text.
    REQUIRE(document.change("by hand", {set_value(star->named, text_value("title"))}).has_value());
    const auto work = opened(b, document);
    const TextTable now = work->text_table();
    const auto title = std::ranges::find(now.rows, "title", &TextRow::key);
    REQUIRE(title != now.rows.end());
    CHECK(title->star);
    CHECK(names_a_star(work->document(), "title"));
    CHECK(limit_of(*title).letters == campaign::kStarNameLetters);
    CHECK(limit_of(*title, true).letters == campaign::kTitleSigns);
    const auto taken = read_table_file(work->document(), "key,de\r\ntitle,Ein viel zu langer Name\r\n");
    REQUIRE(taken.has_value());
    CHECK(taken->texts == 0);
    CHECK(taken->left == 1);
    // A sign that some languages lack is a hint of the game's reader, no reason to leave the line out.
    const auto sign = read_table_file(work->document(), "key,de\r\ntitle,A & B\r\n");
    REQUIRE(sign.has_value());
    CHECK(sign->texts == 1);
}

TEST_CASE("text table review: the second text of a guide and a ruler called ask stand there, too",
          "[editor][texts][review]") {
    Bench b;
    b.german();
    const TextTable all = b.table();
    const auto of_map = std::ranges::find_if(all.rows, [](const TextRow& r) { return r.where.en == "before the map"; });
    REQUIRE(of_map != all.rows.end());
    const Path map{of_map->named.begin(), of_map->named.begin() + 3};
    const auto in_map = [&](std::vector<Step> more) {
        Path out = map;
        out.insert(out.end(), more.begin(), more.end());
        return out;
    };
    const JsonParseResult guide =
        parse_json(R"({ "steps": [{ "id": "one", "pages": [{ "text": "lead" }], "way": [{ "on": "galaxy-map" }] }] })");
    REQUIRE(guide.value.has_value());
    Document document = b.work->document();
    const auto text = [](const char* file, const char* key, const char* words) {
        return set_value({std::string{file}, std::string{key}}, text_value(words));
    };
    REQUIRE(document
                .change("by hand", {set_value(in_map({std::string{"guide"}}), *guide.value),
                                    set_value(in_map({std::string{"empires"}, std::size_t{1}, std::string{"ruler"}}),
                                              text_value("ask")),
                                    text("text/en.json", "ask", "Somebody"), text("text/en.json", "lead", "Look."),
                                    text("text/en.json", "lead.light", "Look at the light.")})
                .has_value());
    const TextTable now = table_of(document);
    const auto lead = std::ranges::find(now.rows, "lead", &TextRow::key);
    REQUIRE(lead != now.rows.end());
    REQUIRE(lead + 1 != now.rows.end());
    CHECK((lead + 1)->key == "lead.light");
    CHECK((lead + 1)->where.en == "guide, with light");
    CHECK((lead + 1)->where.de == "Anleitung, mit Licht");
    CHECK((lead + 1)->optional);
    CHECK(now.missing() == now.rows.size() - 1);  // without it the player reads the other one
    CHECK(std::ranges::find(now.rows, "ask", &TextRow::key) != now.rows.end());
    CHECK(keys_of_table(document).contains("lead.light"));
    // It can be typed in both languages.
    const auto work = opened(b, document);
    const TextTable there = work->text_table();
    const auto light = std::ranges::find(there.rows, "lead.light", &TextRow::key);
    REQUIRE(light != there.rows.end());
    REQUIRE(work->type_row("t", *light, "Look there.").empty());
    REQUIRE(work->type_translation("t", "lead.light", "de", "Schau dorthin.").empty());
    work->finish_typing();
    CHECK(words_in(work->document(), "en").at("lead.light") == "Look there.");
    CHECK(words_in(work->document(), "en").at("lead") == "Look.");
    CHECK(words_in(work->document(), "de").at("lead.light") == "Schau dorthin.");
}

TEST_CASE("text table review: a title as long as a book does not stand in every line", "[editor][texts][review]") {
    Bench b;
    const std::string scene = b.add(StationKind::scene, "map");
    b.german();
    const TextTable all = b.table();
    const auto title =
        std::ranges::find_if(all.rows, [&](const TextRow& r) { return r.station == scene && r.where.en == "name"; });
    REQUIRE(title != all.rows.end());
    Document document = b.work->document();
    const std::string words(campaign::kMaxTextLength, 'a');
    REQUIRE(
        document.change("long", {set_value({std::string{"text/en.json"}, title->key}, text_value(words))}).has_value());
    const TextTable now = table_of(document);
    constexpr std::size_t kCut = 5;  // " ... " between the beginning and the end
    for (const TextRow& r : now.rows) {
        CHECK(r.title.size() <= campaign::kTitleSigns + kCut);
    }
    const auto same = std::ranges::find(now.rows, title->key, &TextRow::key);
    REQUIRE(same != now.rows.end());
    CHECK(same->words == words);
}

TEST_CASE("text table review: blanks at the ends of a star's name are none of it in another language either",
          "[editor][texts][review]") {
    Bench b;
    Plan plan = b.work->plan();
    plan.tasks.push_back(*new_task(Card::settle, plan, b.work->galaxy(), false));
    plan.tasks.back().name = "Lantern";
    REQUIRE(b.work->change("s", plan).empty());
    b.german();
    const TextTable all = b.table();
    const auto star = std::ranges::find_if(all.rows, [](const TextRow& r) { return limit_of(r).star; });
    const auto page = std::ranges::find_if(all.rows, [](const TextRow& r) { return limit_of(r).lines; });
    REQUIRE((star != all.rows.end() && page != all.rows.end()));
    CHECK(names_a_star(b.work->document(), star->key));
    CHECK_FALSE(names_a_star(b.work->document(), page->key));
    const auto stops = [&] {
        return std::ranges::any_of(b.work->points(), [](const Point& p) { return p.kind == Advice::Kind::stop; });
    };
    REQUIRE_FALSE(stops());
    // Typed: as long as it is typed a blank may still get a letter behind it.
    REQUIRE(b.work->type_translation("a name", star->key, "de", "Tor ").empty());
    REQUIRE(b.work->type_translation("a name", page->key, "de", "Mit Blank ").empty());
    REQUIRE(b.work->type_translation("a name", star->key, "de", "Tor ").empty());
    b.work->finish_typing();
    const auto words = words_in(b.work->document(), "de");
    CHECK(words.at(star->key) == "Tor");
    CHECK(words.at(page->key) == "Mit Blank ");
    CHECK_FALSE(stops());
    // Out of a table: the blanks go, the name is taken (over the one that is there, so it is said twice).
    const auto taken = read_table_file(b.work->document(), "key,de\r\n" + star->key + ", Laterne \r\n", true);
    REQUIRE(taken.has_value());
    CHECK(taken->left == 0);
    Document document = b.work->document();
    REQUIRE(document.change("take", taken->commands).has_value());
    CHECK(words_in(document, "de").at(star->key) == "Laterne");
}

TEST_CASE("text table review: what only a script may show stands there, too, and can be written",
          "[editor][texts][review]") {
    Bench b;
    b.german();
    const std::size_t count = b.table().rows.size();
    Document document = b.work->document();
    REQUIRE(document
                .change("texts", {set_value({std::string{"text/en.json"}, std::string{"z.one"}}, text_value("One")),
                                  set_value({std::string{"text/en.json"}, std::string{"a.two"}}, text_value("Two")),
                                  set_value({std::string{"text/de.json"}, std::string{"a.two"}}, text_value("Zwei"))})
                .has_value());
    CHECK(table_of(document).rows.size() == count);  // without a script nobody shows them
    REQUIRE(document.change("script", {set_value({std::string{campaign::kScriptFile}}, text_value("local none = 1\n"))})
                .has_value());
    const auto work = opened(b, document);
    TextTable all = work->text_table();
    REQUIRE(all.rows.size() == count + 2);
    CHECK(all.missing() == count + 1);
    CHECK(all.rows[count].key == "z.one");  // as they stand in the file
    CHECK(all.rows[count].where.en == "script");
    CHECK(all.rows[count].where.de == "Skript");
    CHECK_FALSE(all.rows[count].there);
    CHECK(all.rows[count + 1].other == "Zwei");
    CHECK(table_file(all, ',', false).find("\"z.one\",\"Campaign: script\",\"One\",\"\"") != std::string::npos);
    // Both languages can be typed; letter by letter to nothing, and what it said comes back.
    REQUIRE(work->type_translation("t", "z.one", "de", "Eins").empty());
    for (const char* words : {"On", "O", ""}) {
        all = work->text_table();
        REQUIRE(work->type_row("t", all.rows[count], words).empty());
        CHECK(work->text_table().rows[count].words == words);
    }
    work->finish_typing();
    CHECK(words_in(work->document(), "en").at("z.one") == "One");
    CHECK(words_in(work->document(), "de").at("z.one") == "Eins");
    REQUIRE(work->type_row("t", work->text_table().rows[count], "Another").empty());
    work->finish_typing();
    CHECK(words_in(work->document(), "en").at("z.one") == "Another");
}

TEST_CASE("text table review: a text without a translation asks the reader once, a mistake with a line twice",
          "[editor][texts][review]") {
    Bench b;
    b.german();
    Document document = b.work->document();
    std::size_t before = times_judged();
    std::vector<Finding> found = document.check();
    CHECK(times_judged() - before == 1);
    CHECK(found.size() == b.table().rows.size());
    for (const Finding& f : found) {
        CHECK(f.at == Path{std::string{"text/de.json"}});
    }
    const Path size{std::string{"campaign.json"}, std::string{"nodes"}, std::size_t{0}, std::string{"galaxy"},
                    std::string{"size"}};
    REQUIRE(document.find(size) != nullptr);
    REQUIRE(document.change("size", {set_value(size, number_value(900))}).has_value());
    before = times_judged();
    found = document.check();
    CHECK(times_judged() - before == 2);
    CHECK(std::ranges::any_of(found, [&](const Finding& f) { return f.at == size; }));
}

TEST_CASE("text table review: something else than a text is not written over, by a table or by typing",
          "[editor][texts][hostile][review]") {
    Bench b;
    b.german();
    const std::string title = b.table().rows.front().key;
    Document document = b.work->document();
    JsonValue german = made(JsonValue::Type::object), list = made(JsonValue::Type::array);
    list.items.push_back(text_value("Mein Titel"));
    german.members.push_back({title, list});
    REQUIRE(document.change("a slip", {set_value({std::string{"text/de.json"}}, german)}).has_value());
    const auto taken = read_table_file(document, "key,de\r\n" + title + ",Neu\r\n", true);
    REQUIRE_FALSE(taken.has_value());
    CHECK(taken.error().en.find("is no text. Repair that file first") != std::string::npos);
    CHECK(taken.error().de.find("ist kein Text. Bringe zuerst diese Datei in Ordnung") != std::string::npos);
    const auto work = opened(b, document);
    const std::string before = bytes(work->document());
    const Words fault = work->type_translation("t", title, "de", "N");
    CHECK(fault.en.find("something else than a text stands here") != std::string::npos);
    CHECK(fault.de.find("Hier steht etwas anderes als ein Text") != std::string::npos);
    work->finish_typing();
    CHECK(bytes(work->document()) == before);
}

TEST_CASE("text table review: the second reading counts for the very file that asked",
          "[editor][texts][files][review]") {
    Bench b;
    b.german();
    const TextTable all = b.table();
    const std::string first = all.rows[0].key;
    REQUIRE(b.work->type_translation("t", first, "de", "Mein").empty());
    const auto file = b.work->write_table("de", false);
    REQUIRE(file.has_value());
    const auto german = [&] { return words_in(b.work->document(), "de").at(first); };
    write_file(*file, "key,de\r\n" + first + ",Fremd\r\n");
    auto taken = b.work->take_table("t");
    REQUIRE(taken.has_value());
    CHECK(taken->asked == 1);
    // Another one lies there now: it asks anew, whatever was said about the first.
    write_file(*file, "key,de\r\n" + first + ",Noch fremder\r\n");
    taken = b.work->take_table("t", true);
    REQUIRE(taken.has_value());
    CHECK(taken->asked == 1);
    CHECK(german() == "Mein");
    taken = b.work->take_table("t", true);
    REQUIRE(taken.has_value());
    CHECK(taken->replaced == 1);
    CHECK(german() == "Noch fremder");
    // What was said once does not count for the next time.
    REQUIRE(b.work->undo());
    taken = b.work->take_table("t", true);
    REQUIRE(taken.has_value());
    CHECK(taken->asked == 1);
    CHECK(german() == "Mein");
}

TEST_CASE("text table review: taking the files of another program and Undo bring no blank translation",
          "[editor][texts][files][review]") {
    Bench b;
    b.german();
    const std::string key = b.table().rows[1].key;
    REQUIRE(b.work->type_translation("t", key, "de", "Hallo").empty());
    b.work->finish_typing();
    REQUIRE(b.work->save_now());
    REQUIRE(b.work->type_translation("t", key, "de", "").empty());
    // Another program changes the English title meanwhile.
    const fs::path english = b.work->folder() / "text" / "en.json";
    std::string text = read_file(english);
    const std::size_t at = text.find("My campaign");
    REQUIRE(at != std::string::npos);
    text.replace(at, 11, "Theirs");
    write_file(english, text);
    b.work->look_outside();
    REQUIRE(b.work->lamp() == Work::Lamp::outside);
    REQUIRE(test::answer(*b.work, true).empty());
    CHECK(words_in(b.work->document(), "de").at(key) == "Hallo");
    REQUIRE(b.work->undo());
    CHECK_FALSE(words_in(b.work->document(), "de").contains(key));  // it was emptied, so it is none
}

TEST_CASE("text table review: a new event does not speak with the leftover of an older one",
          "[editor][texts][review]") {
    Bench b;
    b.german();
    Document document = b.work->document();
    REQUIRE(document
                .change("left", {set_value({std::string{"text/de.json"}, std::string{"map.message"}},
                                           text_value("Von früher"))})
                .has_value());
    const auto work = opened(b, document);
    REQUIRE(work->change_rules("e", "map", [](const RuleEdit& e) { return e.add_event(EventCard::message); })
                .fault.empty());
    CHECK(std::ranges::none_of(work->text_table().rows, [](const TextRow& r) { return r.other == "Von früher"; }));
}

TEST_CASE("text table review: a long title leaves the name of the star alone that shared its text",
          "[editor][texts][review]") {
    for (const bool chart : {false, true}) {
        INFO("on the chart " << chart);
        Bench b;
        Plan plan = b.work->plan();
        plan.title = "Lantern";
        plan.tasks.push_back(*new_task(Card::settle, plan, b.work->galaxy(), false));
        plan.tasks.back().name = "Lantern";
        REQUIRE(b.work->change("s", plan).empty());
        const TextTable all = b.table();
        const auto star = std::ranges::find_if(all.rows, [](const TextRow& r) { return r.star; });
        REQUIRE(star != all.rows.end());
        Document document = b.work->document();
        REQUIRE(document.change("by hand", {set_value(star->named, text_value("title"))}).has_value());
        const auto work = opened(b, document);
        const Path named = star->named;
        for (const std::string_view words : {"Lantern of the lost", "Lantern of the lost ways"}) {
            if (chart) {
                REQUIRE(work->type_title("t", "", std::string{words}).empty());
            } else {
                const TextTable now = work->text_table();
                REQUIRE(work->type_row("t", now.rows.front(), std::string{words}).empty());
            }
        }
        work->finish_typing();
        CHECK(work->plan().title == "Lantern of the lost ways");
        const JsonValue* key = work->document().find(named);
        REQUIRE(key != nullptr);
        CHECK(words_in(work->document(), "en").at(key->string) == "Lantern");
        CHECK(campaign::open_package(work->document().files()).has_value());
    }
}

TEST_CASE("text table review: a shortened name never ends in two dots", "[editor][texts][review]") {
    Bench b;
    b.add(StationKind::scene, "map");
    b.add(StationKind::scene, "map");
    std::vector<Path> pages;
    for (const TextRow& r : b.table().rows) {
        if (r.where.en == "page 1" && r.station != "end") {
            pages.push_back(r.named);
        }
    }
    REQUIRE(pages.size() >= 2);
    const std::string shared = std::string(campaign::kMaxKeyLength - 3, 'a') + ".bc";
    Document document = b.work->document();
    REQUIRE(document
                .change("by hand", {set_value(pages[0], text_value(shared)), set_value(pages[1], text_value(shared)),
                                    set_value({std::string{"text/en.json"}, shared}, text_value("The story"))})
                .has_value());
    REQUIRE(campaign::open_package(document.files()).has_value());
    const auto work = opened(b, document);
    const TextTable all = work->text_table();
    const auto row = std::ranges::find(all.rows, shared, &TextRow::key);
    REQUIRE(row != all.rows.end());
    REQUIRE(work->type_row("t", *row, "Another story").empty());
    work->finish_typing();
    CHECK(campaign::open_package(work->document().files()).has_value());
}

TEST_CASE("text table review: two campaigns of one second are two", "[editor][texts][review]") {
    std::set<std::string> ids;
    for (int n = 0; n < 5; ++n) {
        ids.insert(Bench{}.table().campaign);
    }
    CHECK(ids.size() == 5);
    CHECK(ids.begin()->size() <= campaign::kMaxIdLength);
}

TEST_CASE("text table review: the head says where a table comes from, in any order of its columns",
          "[editor][texts][review]") {
    Bench b;
    b.german();
    const TextTable all = b.table();
    const std::string first = all.rows[0].key, where = std::format("\"where ({}, en)\"", all.campaign);
    REQUIRE(b.work->type_translation("t", first, "de", "Mein").empty());
    b.work->finish_typing();
    const Document& ours = b.work->document();
    // The comma inside of the head is no separator.
    const auto turned =
        read_table_file(ours, std::format("{};key;en;de\r\n;{};{};Neu\r\n", where, first, all.rows[0].words));
    REQUIRE(turned.has_value());
    CHECK(turned->replaced == 1);
    // Without the original nobody can say whether the translation still fits.
    const auto without = read_table_file(ours, std::format("key,{},de\r\n{},,Neu\r\n", where, first));
    REQUIRE(without.has_value());
    CHECK(without->asked == 1);
    CHECK(without->texts == 0);
}

TEST_CASE("text table review: the second text of a guide is there also when a briefing shows the first one",
          "[editor][texts][review]") {
    Bench b;
    b.german();
    const TextTable all = b.table();
    const auto of_map = std::ranges::find_if(all.rows, [](const TextRow& r) { return r.where.en == "before the map"; });
    REQUIRE(of_map != all.rows.end());
    Path guide{of_map->named.begin(), of_map->named.begin() + 3};
    guide.emplace_back(std::string{"guide"});
    const JsonParseResult steps = parse_json(std::format(
        R"({{ "steps": [{{ "id": "one", "pages": [{{ "text": "{}" }}], "way": [{{ "on": "galaxy-map" }}] }}] }})",
        of_map->key));
    REQUIRE(steps.value.has_value());
    Document document = b.work->document();
    REQUIRE(
        document
            .change("by hand", {set_value(guide, *steps.value),
                                set_value({std::string{"text/en.json"}, of_map->key + ".light"}, text_value("Light."))})
            .has_value());
    const TextTable now = table_of(document);
    const auto light = std::ranges::find(now.rows, of_map->key + ".light", &TextRow::key);
    REQUIRE(light != now.rows.end());
    CHECK(light->optional);
    CHECK(light->where.en == "guide, with light");
}

TEST_CASE("text table: a file that cannot be taken changes nothing and says why", "[editor][texts][files]") {
    Bench b;
    b.german();
    const auto file = b.work->write_table("de", false);
    REQUIRE(file.has_value());
    const std::string before = bytes(b.work->document());
    write_file(*file, "key,de\r\n\"never closed");
    auto taken = b.work->take_table("t");
    REQUIRE_FALSE(taken.has_value());
    CHECK(taken.error().de.find("nie geschlossen") != std::string::npos);
    fs::remove(*file);
    taken = b.work->take_table("t");
    REQUIRE_FALSE(taken.has_value());
    CHECK(taken.error().en.find("It belongs here") != std::string::npos);
    fs::create_directories(*file);  // a folder with its name
    REQUIRE_FALSE(b.work->take_table("t").has_value());
    REQUIRE_FALSE(b.work->write_table("de", false).has_value());
    CHECK(bytes(b.work->document()) == before);
}
