// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a review of the campaign editor's pages found (#1638): a warning that was hidden, goals written by hand, the
// box of the words after undo. No game data needed.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>

#include "editor_desk.hpp"
#include "openmoo2/core/safe_file.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
using namespace openmoo2::ui;
using namespace openmoo2::ui::editor_spot;

TEST_CASE("editor: with files changed outside the first Escape says what the second does", "[ui][editor][review]") {
    Desk d;
    d.fields.type("Mine");
    REQUIRE(d.desk->work->save_now());
    std::ofstream(d.desk->work->folder() / "text" / "en.json", std::ios::binary | std::ios::app) << "\n";
    d.fields.type("!");
    d.desk->work->look_outside();
    REQUIRE(d.desk->work->lamp() == editor::Work::Lamp::outside);
    const std::string outside = d.screen->status();
    d.fields.key(Key::escape);
    CHECK(d.left == 0);
    CHECK(d.screen->status() != outside);
    CHECK(d.screen->status().find("Both versions are kept, and you are asked again. Once more leaves.") !=
          std::string::npos);
}

TEST_CASE("editor: a file that is held for a moment while leaving makes no second version", "[ui][editor][review]") {
    Desk d;
    d.fields.type("Mine");
    REQUIRE(d.desk->work->save_now());
    d.fields.type("!");
    {
        bool first = true;  // the disk refuses once
        const InsteadOfFlush once{[&first](const std::filesystem::path&) { return !std::exchange(first, false); }};
        d.fields.key(Key::escape);
    }
    CHECK(d.left == 0);
    CHECK(d.screen->status().starts_with("Not saved: "));
    for (int n = 0; n < 3 && d.left == 0; ++n) {
        d.fields.key(Key::escape);
    }
    CHECK(d.left == 1);
    CHECK(d.desk->work->lamp() == editor::Work::Lamp::saved);
    CHECK(d.desk->work->beside().empty());
}

TEST_CASE("editor: a goal written by hand can be reached, chosen and removed", "[ui][editor][review]") {
    Desk d;
    campaign::PackageFiles files = d.desk->work->document().files();
    const std::filesystem::path root = unique_root("editor-hand");
    const std::filesystem::path folder = editor::work_folder(root) / "hand";
    for (auto& [name, text] : files.files) {
        // Behind the goal of the program, so it is not the one that is chosen at first.
        if (const auto until = text.find("\"until_turn\""); until != std::string::npos) {
            text.insert(text.find('}', until) + 1, R"(, { "id": "wise", "need": "optional", "when": )"
                                                   R"({ "is": "technology", "who": "player", "number": 40 } })");
        }
        std::filesystem::create_directories((folder / name).parent_path());
        std::ofstream(folder / name, std::ios::binary) << text;
    }
    auto work = editor::Work::open(folder, root, made_up_look());
    REQUIRE(work.has_value());
    d.desk->work = std::move(*work);
    REQUIRE(d.plan().tasks.size() == 2);
    REQUIRE(d.plan().tasks.back().card == editor::Card::by_hand);
    for (int n = 0; n < 3; ++n) {
        d.fields.key(Key::page_down);
    }
    // Enter on every line of a list that Tab comes to: one of them is this goal.
    for (int n = 0; n < 60 && d.desk->place.task != "wise"; ++n) {
        d.fields.key(Key::tab);
        const auto all = d.screen->spots();
        const auto at = std::ranges::find(all, d.screen->focus(), &EditorScreen::Spot::id);
        if (at != all.end() && at->kind == EditorScreen::Spot::Kind::lamp) {
            d.fields.key(Key::enter);
        }
    }
    REQUIRE(d.desk->place.task == "wise");
    d.press(kRemoveTask);
    REQUIRE(d.plan().tasks.size() == 1);
    CHECK(d.plan().tasks.front().card == editor::Card::hold);
}

TEST_CASE("editor: after undo the box of the words shows the text", "[ui][editor][review]") {
    Desk d;
    for (int n = 0; n < 4; ++n) {
        d.fields.key(Key::page_down);
    }
    d.fields.ctrl('a');
    d.fields.type("A");
    d.fields.key(Key::enter);
    d.fields.type("C");
    d.press(kShow);  // the field is left: the long text is a step of its own
    d.tab_to(kArea);
    for (int n = 0; n < 25; ++n) {
        d.fields.key(Key::enter);
    }
    d.fields.type("B");
    d.fields.ctrl('z');
    REQUIRE(d.plan().begin == "A\nC");
    // The first line stands in the first row: a click there, and a letter goes in.
    const render::Rect box = d.spot(kArea).rect;
    d.fields.click({box.x + 4, box.y + 3});
    d.fields.type("x");
    CHECK(d.plan().begin == "xA\nC");
}

TEST_CASE("editor: DONE on the last page stays there while nothing can be saved, and once more leaves",
          "[ui][editor][review]") {
    for (const bool by_mouse : {true, false}) {
        INFO("with the mouse: " << by_mouse);
        Desk d;  // with a folder that cannot be made
        d.desk->work = [] {
            auto work =
                editor::Work::begin("en", std::filesystem::path{std::string(4000, 'x')}, 1, test::made_up_look());
            REQUIRE(work.has_value());
            return std::move(*work);
        }();
        d.fields.type("Mine");
        for (int n = 0; n < 4; ++n) {
            d.fields.key(Key::page_down);
        }
        REQUIRE(d.screen->page() == EditorPage::words);
        const auto done = [&] { by_mouse ? d.click(kNext) : d.press(kNext); };
        done();
        CHECK(d.left == 0);
        CHECK(d.screen->page() == EditorPage::words);
        CHECK(d.screen->status().starts_with("Not saved"));
        done();
        CHECK(d.left == 1);
    }
    // When it can be saved, the campaign is opened on its first page the next time.
    Desk d;
    for (int n = 0; n < 4; ++n) {
        d.fields.key(Key::page_down);
    }
    d.click(kNext);
    CHECK(d.left == 1);
    CHECK(d.desk->place.page == EditorPage::name);
    CHECK(d.desk->place.focus == kTitle);
}

TEST_CASE("editor: DONE keeps a campaign that nobody has changed, leaving on the first page writes none (#2296)",
          "[ui][editor][review]") {
    for (const bool by_mouse : {true, false}) {
        INFO("with the mouse: " << by_mouse);
        Desk d;
        for (int n = 0; n < 4; ++n) {
            d.fields.key(Key::page_down);
        }
        REQUIRE(d.screen->page() == EditorPage::words);
        REQUIRE(d.desk->work->lamp() == editor::Work::Lamp::untouched);
        by_mouse ? d.click(kNext) : d.press(kNext);
        CHECK(d.left == 1);
        CHECK(d.desk->work->lamp() == editor::Work::Lamp::saved);
        CHECK(std::filesystem::exists(d.desk->work->folder() / "campaign.json"));
    }
    Desk d;
    d.fields.key(Key::escape);
    CHECK(d.left == 1);
    CHECK(d.desk->work->lamp() == editor::Work::Lamp::untouched);
    CHECK(d.desk->work->folder().empty());
}
