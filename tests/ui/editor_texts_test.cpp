// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The page with all texts of a campaign in two languages (#2515) without game data: a second language is begun and
// written with the keys alone and with the mouse alone, the table goes out and comes back, and everything has its place
// on a canvas of every width. The words and their room: editor_texts_data_test.cpp.
#include "openmoo2/ui/editor_texts.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "../editor/made_up_galaxy.hpp"
#include "../test_tmp.hpp"
#include "field_stack.hpp"
#include "lost_press.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/editor/named_texts.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_chart.hpp"
#include "openmoo2/ui/editor_check.hpp"
#include "openmoo2/ui/editor_keys.hpp"
#include "openmoo2/ui/editor_rules.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
using namespace openmoo2::ui;
using namespace openmoo2::ui::texts_spot;
using chart_spot::kListAll;
using editor::StationKind;
using editor_spot::kBack;
using Type = InputEvent::Type;
namespace fs = std::filesystem;

namespace {

// A desk with the table open, and the hands of an author.
struct Table {
    FieldStack fields{false};
    std::shared_ptr<EditorDesk> desk = std::make_shared<EditorDesk>();
    int played = 0, left = 0;
    fs::path root = own_root("editor-texts");

    explicit Table(render::Size canvas = {1280, 720}, Language language = Language::english, int scenes = 2,
                   EditorPage page = EditorPage::texts) {
        auto work = editor::Work::begin(language == Language::german ? "de" : "en", root, 100, made_up_look());
        REQUIRE(work.has_value());
        desk->work = std::move(*work);
        for (int n = 0; n < scenes; ++n) {
            REQUIRE(desk->work->add_station("add", StationKind::scene, "map").fault.en.empty());
        }
        desk->place.page = page;
        desk->place.rules.station = "map";
        fields.stack.set_canvas(canvas, {.now = true});
        fields.stack.push(std::make_unique<Above>());
        EditorHost host;
        host.play = [this] {
            ++played;
            return Transition::stay();
        };
        host.leave = [this] {
            ++left;
            return Transition::pop();
        };
        fields.stack.push(open_editor_page(nullptr, nullptr, desk, language, std::move(host)));
        fields.stack.tick();
    }
    [[nodiscard]] editor::Work& work() { return *desk->work; }
    [[nodiscard]] bool here() { return dynamic_cast<TextsScreen*>(fields.stack.top()) != nullptr; }
    [[nodiscard]] TextsScreen& page() {
        auto* screen = dynamic_cast<TextsScreen*>(fields.stack.top());
        REQUIRE(screen != nullptr);
        return *screen;
    }
    [[nodiscard]] EditorScreen::Spot spot(int id) {
        const auto all = page().spots();
        const auto at = std::ranges::find(all, id, &EditorScreen::Spot::id);
        INFO("spot " << id);
        REQUIRE(at != all.end());
        return *at;
    }
    [[nodiscard]] bool has(int id) {
        const auto all = page().spots();
        return std::ranges::find(all, id, &EditorScreen::Spot::id) != all.end();
    }
    void click(int id) {
        const render::Rect r = spot(id).rect;
        fields.click({r.x + r.w / 2, r.y + r.h / 2});
    }
    void function(std::uint8_t number) {
        InputEvent e;
        e.key = Key::function;
        e.number = number;
        fields.stack.handle(e);
    }
    void tab_to(int id) {
        for (int n = 0; n < 200 && page().focus() != id; ++n) {
            fields.key(Key::tab);
        }
        INFO("spot " << id);
        REQUIRE(page().focus() == id);
    }
    [[nodiscard]] std::string german(std::size_t row) {
        const auto& all = page().table();
        REQUIRE(row < all.rows.size());
        return all.rows[row].other;
    }
};

// The desk gets a campaign whose files somebody has written by hand, and the page is opened anew.
void by_hand(Table& t, std::vector<editor::Command> commands) {
    editor::Document document = t.work().document();
    const auto done = document.change("by hand", std::move(commands));
    INFO((done ? std::string{} : done.error().en));
    REQUIRE(done.has_value());
    const fs::path folder = editor::work_folder(t.root) / "hand";
    for (const auto& [name, text] : document.files().files) {
        fs::create_directories((folder / name).parent_path());
        std::ofstream(folder / name, std::ios::binary) << text;
    }
    auto opened = editor::Work::open(folder, t.root, made_up_look());
    REQUIRE(opened.has_value());
    t.desk->work = std::move(*opened);
    t.fields.stack.push(open_editor_page(nullptr, nullptr, t.desk, Language::english, {}));
    t.fields.stack.tick();
}

// A value without anything in it.
JsonValue made(JsonValue::Type type) {
    JsonValue out;
    out.type = type;
    return out;
}

std::string read_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

}  // namespace

// A long heading alone is a warning. Exceed the file reader's limit, then act before the next tick.
TEST_CASE("editor, all texts: play and the list check the last letter immediately (#2684)", "[ui][editor][texts]") {
    for (const bool play : {false, true}) {
        Table t;
        const std::string too_long(campaign::kMaxTextLength + 1, 'x');
        REQUIRE(t.work().type(editor::Work::Text::title, "title", too_long).empty());
        REQUIRE(t.work().checking());
        t.function(play ? 5 : 7);
        CHECK_FALSE(t.work().checking());
        REQUIRE_FALSE(t.work().points().empty());
        CHECK(t.work().points().front().kind == editor::Advice::Kind::stop);
        CHECK(t.played == 0);
        CHECK(t.here() == play);
    }
}

TEST_CASE("editor, all texts: a campaign is translated with the keys alone", "[ui][editor][texts]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 720}, render::Size{1920, 540}}) {
        INFO("canvas " << canvas.w);
        Table t(canvas);
        const std::size_t count = t.page().table().rows.size();
        REQUIRE(count > 5);
        CHECK(t.page().status().starts_with("The campaign has one language"));
        CHECK_FALSE(t.has(kOtherText));
        CHECK_FALSE(t.has(kWrite));
        t.tab_to(kBegin);
        t.fields.key(Key::enter);
        // The cursor stands in the first text that is missing.
        CHECK(t.page().focus() == kOtherText);
        CHECK(t.page().chosen() == 0);
        CHECK(t.page().status() == std::format("German: {0} of {0} texts are missing.", count));
        for (std::size_t n = 0; n < count; ++n) {
            CHECK(t.page().chosen() == n);
            t.fields.type(std::format("Text {}", n));
            if (n + 1 < count) {
                t.fields.key(Key::tab);
                CHECK(t.page().focus() == kOtherText);
            }
        }
        for (std::size_t n = 0; n < count; ++n) {
            CHECK(t.german(n) == std::format("Text {}", n));
        }
        CHECK(t.page().status() == "German: every text is there.");
        CHECK(t.work().points().empty());
        // On the last one Tab goes on to the buttons, and round: each part of the page is reached.
        t.fields.key(Key::tab);
        CHECK(t.page().focus() == kWrite);
        t.tab_to(kTexts);
        t.fields.key(Key::tab);
        CHECK(t.page().focus() == kMainText);
        // Out of a text, then out of the page.
        t.fields.key(Key::escape);
        CHECK(t.page().focus() == kTexts);
        t.fields.key(Key::escape);
        CHECK_FALSE(t.here());
        CHECK(t.left == 0);
        // Every text was one step, and the language one more.
        for (std::size_t n = 0; n <= count; ++n) {
            REQUIRE(t.work().undo());
        }
        CHECK(editor::languages_of(t.work().document()) == std::vector<std::string>{"en"});
    }
}

TEST_CASE("editor, all texts: the same with the mouse alone", "[ui][editor][texts]") {
    Table t;
    t.click(kBegin);
    REQUIRE(t.has(kOtherText));
    const std::size_t count = t.page().table().rows.size();
    for (std::size_t n = 0; n < count; ++n) {
        const auto row = t.page().row_rect(n);
        REQUIRE(row.has_value());
        t.fields.click({row->x + 20, row->y + row->h / 2});
        CHECK(t.page().chosen() == n);
        t.click(kOtherText);
        t.fields.type("W");  // a mouse writes nothing by itself
        CHECK(t.german(n) == "W");
    }
    // A double click on a line leads into its text.
    const auto first = t.page().row_rect(0);
    REQUIRE(first.has_value());
    const render::Point at{first->x + 20, first->y + first->h / 2};
    t.fields.click(at);
    t.fields.click(at, 2);
    CHECK(t.page().focus() == kOtherText);
    CHECK(t.page().chosen() == 0);
    t.click(kBack);
    CHECK_FALSE(t.here());
}

TEST_CASE("editor, all texts: a button held when the window loses the focus is forgotten (#1507)",
          "[ui][editor][texts][lost-press]") {
    Table t;
    REQUIRE(t.work().begin_language("s", "de").fault.empty());
    int acts = 0;
    const auto make = [&] {
        t.desk->place = {.page = EditorPage::texts};
        EditorHost host;
        host.play = host.leave = [&acts] {
            ++acts;
            return Transition::stay();
        };
        return std::make_unique<TextsScreen>(nullptr, nullptr, t.desk, Language::english, std::move(host));
    };
    lost_press::More more;
    more.grid = false;
    more.acts = [&] {
        return acts + static_cast<int>(t.work().document().steps()) + (fs::exists(t.work().table_path()) ? 1 : 0);
    };
    more.shows = [](const Screen& screen) {
        const auto& texts = dynamic_cast<const TextsScreen&>(screen);
        const auto row = texts.row_rect(0);
        return std::format("{} {} {} {}", texts.focus(), texts.chosen(), row ? row->y : -1, texts.status());
    };
    for (const EditorScreen::Spot& s : make()->spots()) {  // the buttons, both fields, and the middle of the list
        more.points.push_back({s.rect.x + s.rect.w / 2, s.rect.y + s.rect.h / 2});
    }
    lost_press::check<TextsScreen>(make, more);
}

TEST_CASE("editor, all texts: the main language can be changed here, too, and is never left empty",
          "[ui][editor][texts]") {
    Table t;
    t.click(kBegin);
    t.fields.key(Key::escape);
    t.fields.key(Key::home);
    const std::size_t count = t.page().table().rows.size();
    for (std::size_t n = 0; n < count; ++n) {
        const std::string before = t.page().table().rows[n].words;
        t.click(kMainText);
        t.fields.ctrl('a');
        t.fields.type("Other");
        CHECK(t.page().table().rows[n].words == "Other");
        t.fields.ctrl('a');
        t.fields.key(Key::del);
        t.fields.key(Key::escape);
        INFO(t.page().table().rows[n].where.en);
        CHECK_FALSE(t.page().table().rows[n].words.empty());
        CHECK(t.page().table().rows.size() == count);  // no text has come or gone
        t.fields.key(Key::down);
    }
    CHECK(std::ranges::none_of(t.work().points(),
                               [](const editor::Point& p) { return p.kind == editor::Advice::Kind::stop; }));
}

TEST_CASE("editor, all texts review: emptied letter by letter a text gets back all it said",
          "[ui][editor][texts][review]") {
    Table t;
    std::size_t tried = 0;
    for (std::size_t n = 0; n < t.page().table().rows.size(); ++n) {
        const editor::TextRow before = t.page().table().rows[n];
        INFO(before.where.en << ": " << before.words);
        const auto row = t.page().row_rect(n);
        REQUIRE(row.has_value());
        t.fields.click({row->x + 20, row->y + row->h / 2});
        t.click(kMainText);
        for (std::size_t k = 0; k < before.words.size(); ++k) {
            t.fields.key(Key::backspace);
            t.fields.key(Key::del);
        }
        CHECK(t.page().table().rows[n].words.empty());
        t.fields.key(Key::escape);
        CHECK(t.page().table().rows[n].words == before.words);
        ++tried;
    }
    CHECK(tried > 0);
}

TEST_CASE("editor, all texts review: typing in a text that two stations share stays in that text",
          "[ui][editor][texts][review]") {
    Table t({1280, 720}, Language::english, 2);
    // Two pages of the way; the station of the later one is made the earlier one in the file, and both have its text.
    std::vector<editor::TextRow> pages;
    std::ranges::copy_if(t.page().table().rows, std::back_inserter(pages),
                         [](const editor::TextRow& r) { return r.where.en == "page 1" && r.named.size() > 3; });
    REQUIRE(pages.size() >= 2);
    editor::Path early = pages[0].named, late = pages[1].named;
    const std::string shared = pages[1].key;
    JsonValue nodes = *t.work().document().find({std::string{"campaign.json"}, std::string{"nodes"}});
    const std::size_t a = std::get<std::size_t>(early[2]), b = std::get<std::size_t>(late[2]);
    if (a < b) {
        std::swap(nodes.items[a], nodes.items[b]);
        early[2] = b;
        late[2] = a;
    }
    by_hand(t, {editor::set_value({std::string{"campaign.json"}, std::string{"nodes"}}, std::move(nodes)),
                editor::set_value(early, editor::text_value(shared))});
    const auto line_of = [&](const editor::Path& named) {
        const auto& rows = t.page().table().rows;
        return static_cast<std::size_t>(std::ranges::find(rows, named, &editor::TextRow::named) - rows.begin());
    };
    const std::size_t count = t.page().table().rows.size(), line = line_of(late);
    REQUIRE(line < count);
    REQUIRE(line_of(early) == count);  // one text, told at its first place in the file
    const std::string before = t.page().table().rows[line].words;
    const auto row = t.page().row_rect(line);
    REQUIRE(row.has_value());
    t.fields.click({row->x + 20, row->y + row->h / 2});
    t.click(kMainText);
    t.fields.type("xyz");
    const auto& rows = t.page().table().rows;
    REQUIRE(rows.size() == count + 1);
    REQUIRE(line_of(early) < rows.size());
    CHECK(line_of(early) < line_of(late));
    CHECK(rows[line_of(early)].words == before);
    CHECK(rows[line_of(late)].words.find("xyz") != std::string::npos);
    CHECK(t.page().chosen() == line_of(late));
}

TEST_CASE("editor, all texts review: a table that brings an older translation says so", "[ui][editor][texts][review]") {
    for (const bool german : {false, true}) {
        INFO("german " << german);
        Table t({1280, 720}, german ? Language::german : Language::english);
        t.click(kBegin);
        t.fields.type("Alt");
        t.fields.key(Key::tab);
        t.fields.type("Alt");
        t.click(kWrite);
        const std::string other = t.page().table().other, first = t.page().table().rows[0].key,
                          second = t.page().table().rows[1].key;
        REQUIRE(t.work().type_translation("t", first, other, "Neu").empty());
        t.click(kTake);
        CHECK(t.german(0) == "Alt");
        CHECK(t.page().status() == (german ? "1 Text übernommen, anstelle einer anderen Übersetzung."
                                           : "1 text taken, in the place of another translation."));
        REQUIRE(t.work().type_translation("t", first, other, "Neu").empty());
        REQUIRE(t.work().type_translation("t", second, other, "Neu").empty());
        t.click(kTake);
        CHECK(t.page().status() == (german ? "2 Texte übernommen, 2 davon anstelle einer anderen Übersetzung."
                                           : "2 texts taken, 2 of them in the place of another translation."));
        t.fields.ctrl('z');
        CHECK(t.german(0) == "Neu");
        CHECK(t.german(1) == "Neu");
    }
}

TEST_CASE("editor, all texts review: a table of somebody else is read twice before it writes over anything",
          "[ui][editor][texts][review]") {
    for (const bool german : {false, true}) {
        INFO("german " << german);
        Table t({1280, 720}, german ? Language::german : Language::english);
        t.click(kBegin);
        t.fields.type("Mein");
        t.click(kWrite);  // the folder of the tables is there
        const std::string key = t.page().table().rows[0].key, other = t.page().table().other;
        std::ofstream(t.work().table_path(), std::ios::binary) << "key," << other << "\r\n" << key << ",Fremd\r\n";
        const auto read = [&](int clicks) {
            const render::Rect r = t.spot(kTake).rect;
            t.fields.click({r.x + r.w / 2, r.y + r.h / 2}, clicks);
        };
        read(1);
        read(2);  // the second half of a double click is no answer
        CHECK(t.german(0) == "Mein");
        CHECK(t.page().status() == (german
                                        ? "0 Texte übernommen. Unverändert: 1. Noch einmal einlesen ersetzt das."
                                        : "0 texts taken. Unchanged: 1. Reading the table once more replaces that."));
        // Something else in between: it is asked anew.
        t.click(check_spot::kNextPoint);
        read(1);
        CHECK(t.german(0) == "Mein");
        for (int n = 0; n < 2 * ScreenStack::kTicksPerSecond; ++n) {
            t.fields.stack.tick();
        }
        read(1);
        CHECK(t.german(0) == "Fremd");
        t.fields.ctrl('z');
        CHECK(t.german(0) == "Mein");
    }
}

TEST_CASE("editor, all texts review: F8 takes the question about the table back", "[ui][editor][texts][review]") {
    Table t;
    t.click(kBegin);
    const std::size_t count = t.page().table().rows.size();
    for (std::size_t n = 0; n < count; ++n) {  // no gap is left
        t.fields.type("Mein");
        if (n + 1 < count) {
            t.fields.key(Key::tab);
        }
    }
    t.click(kWrite);
    std::ofstream(t.work().table_path(), std::ios::binary) << "key,de\r\n"
                                                           << t.page().table().rows[0].key << ",Fremd\r\n";
    t.click(kTake);
    REQUIRE(t.page().binding_question().has_value());
    t.function(8);
    CHECK_FALSE(t.page().binding_question().has_value());
    t.click(kTake);
    CHECK(t.german(0) == "Mein");  // it asks again
}

TEST_CASE("editor, all texts: a click into a long text stays at its line (#2571)", "[ui][editor][texts]") {
    Table t;
    REQUIRE(t.work().begin_language("l", "de").fault.empty());
    std::size_t row = 0;
    while (!editor::limit_of(t.page().table().rows[row]).lines) {
        ++row;
    }
    std::string words = "Zeile 0";
    for (int n = 1; n < 40; ++n) {
        words += std::format("\nZeile {}", n);
    }
    REQUIRE(t.work().type_translation("t", t.page().table().rows[row].key, "de", words).empty());
    t.work().finish_typing();
    const auto line = t.page().row_rect(row);
    REQUIRE(line.has_value());
    t.fields.click({line->x + 20, line->y + line->h / 2});
    const render::Rect field = t.spot(kOtherText).rect;
    t.fields.click({field.x + 4, field.y + 6});
    t.fields.type("X");
    CHECK(t.german(row).starts_with("XZeile 0\n"));
    // By the keys it goes on at its end.
    t.fields.key(Key::escape);
    t.tab_to(kOtherText);
    t.fields.type("Y");
    CHECK(t.german(row).ends_with("Zeile 39Y"));
}

TEST_CASE("editor, all texts: F8 goes from gap to gap, and what is emptied is one again", "[ui][editor][texts]") {
    Table t;
    t.click(kBegin);
    const std::size_t count = t.page().table().rows.size();
    for (std::size_t n = 0; n < count; ++n) {
        if (n != 1 && n != 4) {
            t.fields.type("x");
        }
        if (n + 1 < count) {
            t.fields.key(Key::tab);
        }
    }
    t.function(8);
    CHECK(t.page().chosen() == 1);
    t.function(8);
    CHECK(t.page().chosen() == 4);
    t.function(8);  // round the end
    CHECK(t.page().chosen() == 1);
    CHECK(t.page().focus() == kOtherText);
    t.fields.type("Neu");
    t.function(8);
    CHECK(t.page().chosen() == 4);
    t.function(8);  // the only one
    CHECK(t.page().chosen() == 4);
    // Emptied: the text is missing again, and nothing empty stays in the file.
    t.fields.key(Key::escape);
    t.fields.key(Key::home);
    t.fields.key(Key::enter);
    t.fields.ctrl('a');
    t.fields.key(Key::del);
    t.fields.key(Key::escape);
    CHECK_FALSE(t.page().table().rows[0].there);
    CHECK(t.page().table().missing() == 2);
}

TEST_CASE("editor, all texts: the table goes out and comes back", "[ui][editor][texts][files]") {
    for (const bool german : {false, true}) {
        INFO("german " << german);
        Table t({1280, 720}, german ? Language::german : Language::english);
        t.click(kBegin);
        t.fields.type("Eins");
        t.click(kWrite);
        const fs::path file = t.work().table_path();
        REQUIRE(fs::exists(file));
        CHECK(t.page().status().find(".csv") != std::string::npos);
        std::string text = read_file(file);
        CHECK(text.find(german ? "\"key\";\"where (own." : "\"key\",\"where (own.") != std::string::npos);
        // The translator writes the second one and sends the file back, with one line too many.
        const std::string key = t.page().table().rows[1].key;
        const std::size_t line = text.find("\"" + key + "\"");
        REQUIRE(line != std::string::npos);
        const std::size_t end = text.find("\"\"\r\n", line);
        REQUIRE(end != std::string::npos);
        text.replace(end, 2, "\"Zwei\"");
        const char sign = german ? ';' : ',';
        text += std::format("\"nobody\"{0}\"\"{0}\"\"{0}\"x\"\r\n", sign);
        std::ofstream(file, std::ios::binary) << text;
        t.click(kTake);
        CHECK(t.german(0) == "Eins");
        CHECK(t.german(1) == "Zwei");
        CHECK(t.page().status() == (german ? "1 Text übernommen. 1 nicht übernommen." : "1 text taken. 1 not taken."));
        t.fields.ctrl('z');
        CHECK(t.german(1).empty());
        CHECK(t.german(0) == "Eins");
    }
}

TEST_CASE("editor, all texts: the way there and back", "[ui][editor][texts]") {
    for (const EditorPage from : {EditorPage::chart, EditorPage::console, EditorPage::rules, EditorPage::check}) {
        INFO("page " << static_cast<int>(from));
        Table t({1280, 720}, Language::english, 0, from);
        t.function(6);
        REQUIRE(t.here());
        t.fields.key(Key::escape);
        CHECK_FALSE(t.here());
        CHECK(t.desk->place.page == from);
        CHECK(t.left == 0);
    }
    // With the mouse: CHECK, then TEXTS.
    Table t({640, 480}, Language::english, 0, EditorPage::chart);
    const auto press = [&](const std::vector<EditorScreen::Spot>& all, int id) {
        const auto at = std::ranges::find(all, id, &EditorScreen::Spot::id);
        REQUIRE(at != all.end());
        t.fields.click({at->rect.x + at->rect.w / 2, at->rect.y + at->rect.h / 2});
    };
    press(dynamic_cast<ChartScreen&>(*t.fields.stack.top()).spots(), kListAll);
    press(dynamic_cast<CheckScreen&>(*t.fields.stack.top()).spots(), kTextsPage);
    REQUIRE(t.here());
    // The pages of the guide are about one map and have none of it.
    Table guide({1280, 720}, Language::english, 0, EditorPage::words);
    guide.function(6);
    CHECK_FALSE(guide.here());
    CHECK(editor_keys_of(t.page()).data() == editor_key_help(EditorKeys::texts).data());
}

TEST_CASE("editor, all texts: everything has its place on every canvas", "[ui][editor][texts]") {
    constexpr std::array<render::Size, 9> kCanvases{{{640, 480},
                                                     {640, 600},
                                                     {854, 480},
                                                     {960, 540},
                                                     {1280, 720},
                                                     {1600, 900},
                                                     {1920, 540},
                                                     {2560, 720},
                                                     {3840, 1080}}};
    for (const bool large : {false, true}) {
        AccessSettings access;
        access.large_boxes = large;
        set_access_look(access);
        for (const render::Size canvas : kCanvases) {
            INFO("canvas " << canvas.w << " x " << canvas.h << ", large " << large);
            Table t(canvas, Language::german, 30);
            for (const bool two : {false, true}) {
                if (two) {
                    t.click(kBegin);
                }
                const auto spots = t.page().spots();
                for (const auto& s : spots) {
                    CHECK(s.rect.x >= 0);
                    CHECK(s.rect.x + s.rect.w <= canvas.w);
                    CHECK(s.rect.y + s.rect.h <= canvas.h);
                    for (const auto& other : spots) {
                        const bool apart =
                            s.rect.x + s.rect.w <= other.rect.x || other.rect.x + other.rect.w <= s.rect.x ||
                            s.rect.y + s.rect.h <= other.rect.y || other.rect.y + other.rect.h <= s.rect.y;
                        INFO(s.id << " and " << other.id);
                        CHECK((s.id == other.id || apart));
                    }
                }
            }
            t.fields.key(Key::escape);
            const std::size_t count = t.page().table().rows.size();
            for (const Key key :
                 {Key::end, Key::page_up, Key::page_up, Key::up, Key::home, Key::page_down, Key::down}) {
                t.fields.key(key);
                const auto row = t.page().row_rect(t.page().chosen());
                REQUIRE(row.has_value());
                const render::Rect list = t.spot(kTexts).rect;
                CHECK(row->y >= list.y);
                CHECK(row->y + row->h <= list.y + list.h);
            }
            CHECK(count > 60);
        }
    }
    set_access_look({});
}

// What a letter, a line and a picture's table take in a campaign as large as one may be. Hidden: run it by its tag.
// A campaign of ordinary size, one of a very long story, and the largest that can be thought of.
TEST_CASE("editor, all texts: time with thousands of texts", "[.editor-speed]") {
    for (const auto& [stations, pages] : {std::pair{6, 4}, std::pair{20, 20}, std::pair{190, 20}}) {
        Table t({1280, 720}, Language::english, 0);
        // A station by hand with very many pages is quicker made than thousands of stations.
        JsonValue english;
        std::vector<editor::Command> commands;
        for (int s = 0; s < stations; ++s) {
            REQUIRE(t.work().add_station("add", StationKind::scene, "map").fault.en.empty());
        }
        editor::Document document = t.work().document();
        english = *document.find({std::string{"text/en.json"}});
        for (const editor::ChartStation& station : t.work().chart().stations) {
            if (station.kind != StationKind::scene) {
                continue;
            }
            JsonValue steps = made(JsonValue::Type::array);
            for (int p = 0; p < pages; ++p) {
                const std::string name = std::format("{}.page.{}", station.id, p);
                JsonValue step = made(JsonValue::Type::object);
                step.members.push_back({"show", editor::text_value("text")});
                step.members.push_back({"text", editor::text_value(name)});
                steps.items.push_back(std::move(step));
                english.members.push_back({name, editor::text_value("Some words that stand on a page of this story.")});
            }
            commands.push_back(editor::set_value(
                {std::string{"campaign.json"}, std::string{"nodes"}, station.node, std::string{"steps"}},
                std::move(steps)));
        }
        commands.push_back(editor::set_value({std::string{"text/en.json"}}, std::move(english)));
        const auto done = document.change("by hand", std::move(commands));
        INFO((done ? std::string{} : done.error().en));
        REQUIRE(done.has_value());
        REQUIRE(t.work().save_now());
        const fs::path folder = editor::work_folder(t.root) / "large";
        for (const auto& [name, text] : document.files().files) {
            fs::create_directories((folder / name).parent_path());
            std::ofstream(folder / name, std::ios::binary) << text;
        }
        auto opened = editor::Work::open(folder, t.root, made_up_look());
        REQUIRE(opened.has_value());
        t.desk->work = std::move(*opened);
        const auto timed = [](const char* what, int times, const auto& work) {
            const auto began = std::chrono::steady_clock::now();
            for (int n = 0; n < times; ++n) {
                work();
            }
            const std::chrono::duration<double, std::milli> all = std::chrono::steady_clock::now() - began;
            std::printf("%s: %.2f ms\n", what, all.count() / times);
        };
        t.click(kBegin);
        std::printf("%zu texts\n", t.page().table().rows.size());
        timed("a letter", 20, [&] { t.fields.type("x"); });
        timed("to the next text", 20, [&] { t.fields.key(Key::tab); });
        timed("the spots of a picture", 100, [&] { (void)t.page().spots(); });
        timed("the check", 5, [&] { (void)t.work().document().check(); });
        timed("the table written", 3, [&] { REQUIRE(t.work().write_table("de", false).has_value()); });
        timed("the table taken", 3, [&] { REQUIRE(t.work().take_table("t").has_value()); });
        // The name of something the story remembers, letter by letter: everything that names it follows (#2765).
        REQUIRE(
            t.work()
                .change_rules("flag", "map",
                              [](const editor::RuleEdit& e) { return e.add_event(*editor::effect_form("set_flag")); })
                .fault.empty());
        const editor::Ids known = editor::ids_of(t.work().document(), editor::IdKind::variable, "map");
        REQUIRE_FALSE(known.empty());
        std::string name = *known.begin(), typed = "Blue";
        const std::size_t looks = editor::times_judged();
        constexpr int kLetters = 10;  // the first one also asks for the name of before
        timed("a letter of a name", kLetters, [&] {
            typed += "x";
            const auto now = t.work().type_id("a name", editor::IdKind::variable, "map", name, typed);
            REQUIRE(now.has_value());
            name = *now;
        });
        std::printf("the reader looks %.1f times for it\n",
                    static_cast<double>(editor::times_judged() - looks) / kLetters);
        t.work().finish_typing();
        // A hint with a line lets the reader look twice, as it did after every letter before.
        REQUIRE(t.work()
                    .change_chart("hint", [](const editor::ChartEdit& e) { return e.set_bring("map", true); })
                    .fault.empty());
        t.function(8);
        // The last of them all is translated last: its place in the file is looked for among all others.
        JsonValue nearly = *t.work().document().find({std::string{"text/en.json"}});
        const std::string last = t.page().table().rows.back().key;
        std::erase_if(nearly.members, [&](const JsonMember& m) { return m.key == last; });
        std::string csv = "key,de\r\n";
        for (const JsonMember& m : nearly.members) {
            csv += "\"" + m.key + "\",Wort\r\n";
        }
        std::ofstream(t.work().table_path(), std::ios::binary) << csv;
        REQUIRE(t.work().take_table("t", true).has_value());
        timed("the first letter of the last text", 1,
              [&] { REQUIRE(t.work().type_translation("t", last, "de", "x").empty()); });
        timed("a letter, read twice", 20, [&] { t.fields.type("x"); });
        timed("the check, read twice", 5, [&] { (void)t.work().document().check(); });
    }
}
