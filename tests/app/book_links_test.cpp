// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Links in the texts of the encyclopedia (#2816): names that become links by themselves, marks, sentences.
#include "../../src/app/src/book_links.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <utility>
#include <vector>

using namespace openmoo2;
using Area = ui::BookArea;

namespace {

ui::BookPage page_of(Area area, std::string name, std::string text = {}, std::uint16_t record = 0) {
    ui::BookPage page;
    page.area = area;
    page.name = std::move(name);
    page.text = std::move(text);
    page.record = record;
    return page;
}

// Every link of a page as "words>page".
using Links = std::vector<std::string>;
Links links_of(const ui::BookPage& page) {
    Links out;
    for (const ui::BookLink& link : page.links) {
        out.push_back(page.text.substr(link.at, link.size) + ">" + std::to_string(link.page));
    }
    return out;
}

bool nothing_hidden(std::size_t /*page*/) {
    return false;
}

}  // namespace

TEST_CASE("encyclopedia links: names of pages in a text lead there by themselves (#2816)", "[app][book]") {
    ui::Book book;
    book.pages = {
        page_of(Area::technologies, "Beam", "A Beam beats a Beam Shield. No Beams, no beam; Beam-like. The Hall."),
        page_of(Area::technologies, "Beam Shield", "Better than the Beam, says the Beam."),
        page_of(Area::buildings, "Hall", "See Beam\nShield and Hall."),
        page_of(Area::ship_parts, "Beam", "The Beam Shield stops it. Size matters."),
        page_of(Area::planets, "Size", "Beam"),
        page_of(Area::races, "Zeta", "They have a Be\bam and a \x1b\x32Hall\x1b\x30.")};
    app::BookLinker linker(book, DataLanguage::english, nothing_hidden, " and ");
    for (std::size_t i = 0; i < book.pages.size(); ++i) {
        linker.page(i, {});
    }
    // The longest name counts, whole words with the same letters, never the page itself, each page once.
    CHECK(links_of(book.pages[0]) == Links{"Beam Shield>1", "Hall>2"});
    CHECK(links_of(book.pages[1]) == Links{"Beam>0"});
    CHECK(links_of(book.pages[2]) == Links{"Beam\nShield>1"});      // over the end of a line of the data
    CHECK(links_of(book.pages[3]) == Links{"Beam Shield>1"});       // a page about planets is linked by a mark only
    CHECK(links_of(book.pages[4]) == Links{"Beam>0"});              // the technology before the part of a ship
    CHECK(links_of(book.pages[5]) == Links{"Be\bam>0", "Hall>2"});  // through the codes of the data
}

TEST_CASE("encyclopedia links: letters of other languages belong to a word (#2816)", "[app][book]") {
    // German fonts keep an umlaut on the code of a bracket (docs/re/formats/lbx-text.md): "Hall]" is another word.
    for (const auto& [language, links] :
         {std::pair{DataLanguage::english, std::size_t{1}}, {DataLanguage::german, std::size_t{0}}}) {
        ui::Book book;
        book.pages = {page_of(Area::buildings, "Hall"), page_of(Area::races, "Zeta", "[a] Hall] b")};
        app::BookLinker(book, language, nothing_hidden, " und ").page(1, {});
        CHECK(book.pages[1].links.size() == links);
    }
}

TEST_CASE("encyclopedia links: marks lead to records and to our own rules (#2816)", "[app][book]") {
    ui::Book book;
    book.pages = {
        page_of(Area::rules, "Food", "<r339> and <r339|its climates>, <rule:pay>, <rule:pay|the pay>; 3 < 4 > 2 <b>."),
        page_of(Area::planets, "Climate", {}, 339), page_of(Area::rules, "Pay of leaders"),
        page_of(Area::rules, "Bad", "<r500|words> <rule:none|other> <r501> <rule:food|here>")};
    book.pages[2].id = "pay";
    book.pages[0].id = "food";
    app::BookLinker linker(book, DataLanguage::english, nothing_hidden, " and ");
    linker.page(0, {});
    linker.page(3, {});
    CHECK(book.pages[0].text == "Climate and its climates, Pay of leaders, the pay; 3 < 4 > 2 <b>.");
    CHECK(links_of(book.pages[0]) == Links{"Climate>1", "its climates>1", "Pay of leaders>2", "the pay>2"});
    CHECK(book.pages[3].text == "words other  here");  // no page: only the words are left
    CHECK(links_of(book.pages[3]) == Links{"here>0"});
}

TEST_CASE("encyclopedia links: words lead to a rule page while it is there, and stay words without it (#2816)",
          "[app][book]") {
    ui::Book book;
    book.pages = {
        page_of(Area::ship_parts, "Dart", "Changes: many heads, guid ance, quick, hard and jammed. Jammed again."),
        page_of(Area::ship_parts, "Quick"), page_of(Area::rules, "Changes of darts")};
    const std::vector<app::LinkWords> words{{"darts", {"Many Heads", "Guidance", "Jammed", "hardly", "quick", ""}}};
    const std::vector<app::LinkSentence> own{{"", ".", {1}}};
    const std::string text = book.pages[0].text;
    app::BookLinker linker(book, DataLanguage::english, nothing_hidden, " and ");
    linker.page(0, own, words);  // the page does not exist yet
    CHECK(links_of(book.pages[0]) == Links{"quick>1"});
    book.pages[0].links.clear();
    book.pages[2].id = "darts";
    linker.page(0, own, words);  // each word at its first place; one with a page of its own keeps that
    CHECK(links_of(book.pages[0]) == Links{"many heads>2", "guid ance>2", "quick>1", "jammed>2"});
    CHECK(book.pages[0].text == text);
}

// Some names of the German data are cut short with a full stop: the sentence ends with that one (#2919).
TEST_CASE("encyclopedia links: a name with a full stop at its end gets no second one (#2919)", "[app][book]") {
    for (const bool last : {true, false}) {
        ui::Book book;
        book.pages = {page_of(Area::technologies, "Gate", "Opens."), page_of(Area::technologies, "Long Comm."),
                      page_of(Area::technologies, "Short")};
        const std::vector<app::LinkSentence> sentences{
            {.before = "See ",
             .after = ".",
             .pages = last ? std::vector<std::size_t>{2, 1} : std::vector<std::size_t>{1, 2}}};
        app::BookLinker(book, DataLanguage::german, nothing_hidden, " und ").page(0, sentences);
        CHECK(book.pages[0].text ==
              (last ? "Opens.\n\nSee Short und Long Comm." : "Opens.\n\nSee Long Comm. und Short."));
    }
}

// More and less of a trait are one page: the amount stands behind each name, outside of the link (#2917).
TEST_CASE("encyclopedia links: a sentence can say how much each page has (#2917)", "[app][book]") {
    ui::Book book;
    book.pages = {page_of(Area::abilities, "Growth", "More children."), page_of(Area::races, "Uno"),
                  page_of(Area::races, "Due"), page_of(Area::races, "Tre"), page_of(Area::races, "Quattro")};
    const std::vector<app::LinkSentence> sentences{
        {.before = "Races: ", .after = ".", .pages = {1, 2, 3, 4}, .notes = {"+50", "+100", "-50", ""}}};
    app::BookLinker(
        book, DataLanguage::english, [](std::size_t page) { return page == 2; }, " and ")
        .page(0, sentences);
    CHECK(book.pages[0].text == "More children.\n\nRaces: Uno (+50), Tre (-50) and Quattro.");
    CHECK(links_of(book.pages[0]) == Links{"Uno>1", "Tre>3", "Quattro>4"});
}

// The German data have one name for two technologies (#2915): a page that names its goal gets that one.
TEST_CASE("encyclopedia links: a word can lead to another page than the one with its name (#2915)", "[app][book]") {
    for (const bool hidden : {false, true}) {
        ui::Book book;
        book.pages = {page_of(Area::technologies, "Mover"), page_of(Area::technologies, "Troop Mover"),
                      page_of(Area::how_to, "Capture", "With MOVERS. When the Mover is there, a Mover works."),
                      page_of(Area::how_to, "Invade", "The Mover lands.")};
        const std::vector<app::LinkSentence> sentences{{.pages = {1}, .words = {"Mover"}}};
        app::BookLinker linker(
            book, DataLanguage::german, [hidden](std::size_t page) { return hidden && page == 1; }, " und ");
        linker.page(2, sentences);
        linker.page(3, {});
        CHECK(links_of(book.pages[2]) == (hidden ? Links{} : Links{"Mover>1"}));  // hidden: a word, no wrong way
        CHECK(links_of(book.pages[3]) == Links{"Mover>0"});
        CHECK(book.pages[2].text == "With MOVERS. When the Mover is there, a Mover works.");
    }
}

TEST_CASE("encyclopedia links: what a text does not name stands in a sentence below it (#2816)", "[app][book]") {
    ui::Book book;
    book.pages = {page_of(Area::races, "Zeta", "A CLEVER race, never cleverly poor."),
                  page_of(Area::abilities, "Clever"),
                  page_of(Area::abilities, "Rich"),
                  page_of(Area::abilities, "Large World"),
                  page_of(Area::technologies, "Beam", "It shoots."),
                  page_of(Area::ship_parts, "Beam"),
                  page_of(Area::races, "Eta")};
    const auto hidden = [](std::size_t page) { return page == 3; };
    app::BookLinker linker(book, DataLanguage::english, hidden, " and ");
    using Sentences = std::vector<app::LinkSentence>;
    // All are named by the text, in whatever letters: no sentence.
    linker.page(0, Sentences{{"Traits: ", ".", {1}}});
    CHECK(book.pages[0].text == "A CLEVER race, never cleverly poor.");
    CHECK(links_of(book.pages[0]) == Links{"CLEVER>1"});
    // One is missing: the sentence names all of them, but never a page that is hidden.
    book.pages[0].links.clear();
    linker.page(0, Sentences{{"Traits: ", ".", {1, 2, 3, 6}}, {"More: ", ".", {3}}});
    CHECK(book.pages[0].text == "A CLEVER race, never cleverly poor.\n\nTraits: Clever, Rich and Eta.");
    CHECK(links_of(book.pages[0]) == Links{"CLEVER>1", "Clever>1", "Rich>2", "Eta>6"});
    // A page with the same name as this one is no word of its text.
    linker.page(4, Sentences{{"It gives a ship part: ", ".", {5}}});
    CHECK(book.pages[4].text == "It shoots.\n\nIt gives a ship part: Beam.");
    CHECK(links_of(book.pages[4]) == Links{"Beam>5"});
    // Without words of its own nothing is said: only what the text names is linked.
    book.pages[5].text = "Goes with a clever one.";
    linker.page(5, Sentences{{"", ".", {1, 2}}});
    CHECK(book.pages[5].text == "Goes with a clever one.");
    CHECK(links_of(book.pages[5]) == Links{"clever>1"});
    // Another name of the page, and one that is written with or without a blank, but never a part of a word.
    book.pages[3].named = {"No Small World"};
    book.pages[3].links.clear();
    book.pages[5].links.clear();
    book.pages[5].text = "With be am, beams, nosmall world, rich er.";
    app::BookLinker again(book, DataLanguage::english, nothing_hidden, " and ");
    book.pages[5].name = "Part";
    again.page(5, Sentences{{"", ".", {2, 3, 4}}});
    CHECK(links_of(book.pages[5]) == Links{"be am>4", "nosmall world>3", "rich>2"});
    // Without a text the sentence is the text.
    linker.page(6, Sentences{{"Traits: ", ".", {2}}});
    CHECK(book.pages[6].text == "Traits: Rich.");
    CHECK(links_of(book.pages[6]) == Links{"Rich>2"});
}
