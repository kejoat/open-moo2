// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The page after a map and the card of a campaign (#2929): keys and mouse without the player's data; with it
// (MOO2_LBX_DIR, owner's PC only) every word inside the box in both languages and at three sizes of the picture.
// OPENMOO2_PICTURES_DIR: a folder for these pictures, for looking at them.
#include "openmoo2/ui/campaign_pages.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../app/keep_picture.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/box_zoom.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

ui::InputEvent pressed(ui::Key key, char character = 0) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = key;
    e.character = character;
    return e;
}
ui::InputEvent click(render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = at;
    return e;
}

// What the two buttons have done, as a letter each.
struct Pressed {
    std::string did{};
    ui::CampaignPage::Hooks hooks() {
        return {.go =
                    [this] {
                        did += 'g';
                        return ui::Transition::stay();
                    },
                .other =
                    [this] {
                        did += 'o';
                        return ui::Transition::stay();
                    }};
    }
};

std::string words(Language l, std::string_view en, std::string_view de) {
    return std::string{l == Language::german ? de : en};
}

// A page as full as an author and a long game can make it.
ui::CampaignResultPage full_result(Language l, std::size_t goals, bool lost) {
    const auto say = [l](std::string_view en, std::string_view de) { return words(l, en, de); };
    using State = ui::CampaignResultPage::Goal::State;
    ui::CampaignResultPage page{.title = lost ? say("Defeat", "Niederlage") : say("Victory", "Sieg"),
                                .map = say("The long road to the outer harbour", "Der lange Weg zum äußeren Hafen"),
                                .go = lost ? say("Try again", "Noch einmal") : say("Continue", "Weiter"),
                                .leave = lost ? say("Leave", "Aufhören") : std::string{}};
    if (lost) {
        page.why.push_back(say("You hold fewer than 3 star systems", "Du hältst weniger als 3 Sternsysteme"));
    }
    for (std::size_t i = 0; i < goals; ++i) {
        page.goals.push_back({.state = i % 3 == 0   ? State::reached
                                       : i % 3 == 1 ? State::open
                                                    : State::missed,
                              .text = i % 2 == 0
                                          ? say("Hold at least 3 star systems for 5 turns, until turn 80",
                                                "Halte 5 Spielzüge lang mindestens 3 Sternsysteme, bis Spielzug 80")
                                          : say("Save 500 BC", "Spare 500 BC"),
                              .word = i % 3 == 0   ? say("reached", "erreicht")
                                      : i % 3 == 1 ? say("not reached", "nicht erreicht")
                                                   : say("missed", "verfehlt")});
    }
    page.facts = {{.label = say("Turns", "Spielzüge"), .value = "47"},
                  {.label = say("Medal", "Medaille"), .value = say("gold", "Gold"), .medal = ui::MedalSign::gold},
                  {.label = say("Points", "Punkte"), .value = "226"},
                  {.label = say("Battles won, lost, open", "Siege, Niederlagen, offen"), .value = "112, 31, 4"},
                  {.label = say("Ships lost, destroyed", "Schiffe verloren, zerstört"), .value = "104, 316"},
                  {.label = say("Colonies", "Kolonien"), .value = "9"},
                  {.label = say("Population", "Bevölkerung"), .value = "84"},
                  {.label = say("Technologies", "Technologien"), .value = "44"},
                  {.label = say("Playing time", "Spielzeit"), .value = "3 h 12 min"}};
    if (!lost) {
        page.along = say("Can come along: 340 BC, your technologies, 3 leaders, 12 ships.",
                         "Kann mitkommen: 340 BC, deine Technologien, 3 Anführer, 12 Schiffe.");
        page.lines = {say("The lamps along the quay are lit again. Nobody asks tonight who paid for the oil.",
                          "Die Lampen am Kai brennen wieder. Heute fragt niemand, wer das Öl bezahlt hat.")};
    }
    return page;
}

ui::CampaignCardPage full_card(Language l, std::size_t maps) {
    const auto say = [l](std::string_view en, std::string_view de) { return words(l, en, de); };
    ui::CampaignCardPage page{
        .title = say("Campaign won", "Kampagne gewonnen"),
        .campaign = say("The Quiet Frontier", "Die stille Grenze"),
        .ending = say("A shared sky", "Ein gemeinsamer Himmel"),
        .rank = say("Commodore", "Kommodore"),
        .points = "1042",
        .points_about = say("points, hard: 130 %", "Punkte, schwer: 130 %"),
        .way_title = say("Your way", "Dein Weg"),
        .unseen = say("Not seen yet: 2 maps and 1 ending", "Noch nicht gesehen: 2 Karten und 1 Ende"),
        .map_head = say("Map", "Karte"),
        .with_title = say("With you on every map", "Auf jeder Karte dabei"),
        .with = {"Ilse Marr", "Tobin Vey"},
        .lines = {say("The gate stands open, and for the first time nobody guards it.",
                      "Das Tor steht offen, und zum ersten Mal bewacht es niemand.")},
        .done = say("Done", "Fertig"),
        .again = say("Another way", "Anderer Weg")};
    page.columns = {{.head = say("Medal", "Medaille"), .rank = 1, .medals = true},
                    {.head = say("Turns", "Spielzüge"), .rank = 0},
                    {.head = say("Attempts", "Versuche"), .rank = 4},
                    {.head = say("Goals", "Ziele"), .rank = 3},
                    {.head = say("Battles won", "Siege"), .rank = 7},
                    {.head = say("Ships lost", "Verluste"), .rank = 5},
                    {.head = say("Destroyed", "Zerstört"), .rank = 6},
                    {.head = say("Points", "Punkte"), .rank = 2}};
    const std::array<std::string, 3> names{
        say("First light", "Erstes Licht"), say("The ring", "Der Ring"),
        say("The long road to the outer harbour", "Der lange Weg zum äußeren Hafen")};
    const std::array<std::pair<std::string, ui::MedalSign>, 3> medals{
        {{say("gold", "Gold"), ui::MedalSign::gold},
         {say("silver", "Silber"), ui::MedalSign::silver},
         {say("bronze", "Bronze"), ui::MedalSign::bronze}}};
    for (std::size_t i = 0; i < maps; ++i) {
        const auto& [medal, sign] = medals.at(i % 3);
        page.rows.push_back({.map = std::format("{}  {}", i + 1, names.at(i % 3)),
                             .cells = {medal, "121", "2", "3 / 4", "12", "6", "23", "226"},
                             .medal = sign});
        page.way.push_back({.sign = std::to_string(i + 1), .other = i % 2 == 1});
    }
    page.way.push_back({.sign = say("End", "Ende"), .other = true, .end = true});
    page.rows.push_back({.map = say("Ending", "Ende"), .cells = {"", "", "", "", "", "", "", "150"}});
    page.sums = {.map = say("In all", "Zusammen"), .cells = {"", "363", "6", "9 / 12", "36", "18", "69", "802"}};
    page.facts = {{.label = say("Turns with failed attempts", "Spielzüge mit Fehlversuchen"), .value = "412"},
                  {.label = say("Battles won, lost", "Kämpfe gewonnen, verloren"), .value = "36, 11"},
                  {.label = say("Ships lost, destroyed", "Schiffe verloren, zerstört"), .value = "18, 69"},
                  {.label = say("Colonies at the end", "Kolonien am Ende"), .value = "9"},
                  {.label = say("Population at the end", "Bevölkerung am Ende"), .value = "84"},
                  {.label = say("Technologies at the end", "Technologien am Ende"), .value = "44"},
                  {.label = say("Playing time", "Spielzeit"), .value = "7 h 05 min"}};
    return page;
}

// Nothing leaves the field of the box, comes near its edge or runs into another word of its line.
void check_places(const ui::CampaignPage& page, bool maps_cut = false) {
    const render::Rect field = page.panel().list();
    const auto& drawn = page.drawn();
    CHECK(drawn.size() > 5);
    for (std::size_t i = 0; i < drawn.size(); ++i) {
        const render::Rect& a = drawn[i].at;
        INFO(drawn[i].text);
        CHECK((maps_cut || !drawn[i].text.ends_with("...")));
        CHECK(a.x >= field.x + 8);
        CHECK(a.x + a.w <= field.x + field.w - 8);
        CHECK(a.y >= field.y + 4);
        CHECK(a.y + 10 <= field.y + field.h - 4);
        for (std::size_t k = i + 1; k < drawn.size(); ++k) {
            const render::Rect& b = drawn[k].at;
            INFO("beside " << drawn[k].text);
            CHECK_FALSE((a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + 10 && b.y < a.y + 10));
        }
    }
}

}  // namespace

TEST_CASE("campaign pages: one button reads on, two ask", "[ui][campaign][card]") {
    Pressed one;
    ui::CampaignResultScreen won{nullptr, full_result(Language::english, 2, false), one.hooks()};
    (void)won.handle(click({5, 5}));  // the second half of a double click on the window before
    CHECK(one.did.empty());
    for (int n = 0; n < ui::kMarkRestTicks; ++n) {
        (void)won.tick();
    }
    (void)won.handle(click({5, 5}));
    (void)won.handle(pressed(ui::Key::enter));
    (void)won.handle(pressed(ui::Key::escape));
    (void)won.handle(pressed(ui::Key::space));
    (void)won.handle(pressed(ui::Key::tab));  // there is only one
    (void)won.handle(pressed(ui::Key::down));
    CHECK(one.did == "gggg");

    CHECK(won.reads_on());  // Enter waits no longer than in the boxes of the story

    Pressed two;
    ui::CampaignResultScreen lost{nullptr, full_result(Language::english, 2, true), two.hooks()};
    for (int n = 0; n < ui::kMarkRestTicks; ++n) {
        (void)lost.tick();
    }
    CHECK_FALSE(lost.reads_on());
    (void)lost.handle(click({5, 5}));  // a click beside the buttons decides nothing
    CHECK(two.did.empty());
    (void)lost.handle(pressed(ui::Key::enter));
    (void)lost.handle(pressed(ui::Key::escape));
    CHECK(two.did == "go");

    Pressed card;
    ui::CampaignCardScreen end{nullptr, full_card(Language::english, 3), card.hooks()};
    for (int n = 0; n < ui::kMarkRestTicks; ++n) {
        (void)end.tick();
    }
    (void)end.handle(click({5, 5}));
    (void)end.handle(pressed(ui::Key::escape));  // leaves the card, and never into another way
    CHECK(card.did == "g");
    // Without a mouse: Tab goes to and fro, the arrows to their side; Escape stays what it is.
    for (const ui::Key key :
         {ui::Key::tab, ui::Key::enter, ui::Key::tab, ui::Key::space, ui::Key::right, ui::Key::right, ui::Key::space,
          ui::Key::left, ui::Key::enter, ui::Key::right, ui::Key::escape}) {
        (void)end.handle(pressed(key));
    }
    CHECK(card.did == "gogogg");
}

TEST_CASE("lost press: the card of a campaign and the page after a map (#1507, #2929)", "[ui][lost-press]") {
    int acts = 0;
    const auto act = [&acts] {
        ++acts;
        return ui::Transition::pop();
    };
    lost_press::check<ui::CampaignPage>(
        [&]() -> std::unique_ptr<ui::CampaignPage> {
            auto card = std::make_unique<ui::CampaignCardScreen>(nullptr, full_card(Language::english, 3),
                                                                 ui::CampaignPage::Hooks{.go = act, .other = act});
            for (int n = 0; n < ui::kMarkRestTicks; ++n) {  // somebody has seen it
                (void)card->tick();
            }
            return card;
        },
        {.acts = [&acts] { return acts; }});
}

TEST_CASE("campaign pages: every word has its place in both languages at every size (needs MOO2_LBX_DIR)",
          "[ui][native][campaign][card][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto metal = ui::load_metal_art(assets);
    REQUIRE(metal);
    const auto art = ui::load_campaign_card_art(assets);
    INFO((art ? std::string{} : art.error()));
    REQUIRE(art);
    const std::string folder = content::environment_variable("OPENMOO2_PICTURES_DIR");
    const auto keep = [&](const ui::Surface& surface, const std::string& name) {
        if (!folder.empty()) {
            test::keep_picture(fs::path{folder} / (name + ".ppm"), surface.pixels(), surface.palette());
        }
    };
    for (const Language l : {Language::english, Language::german}) {
        const std::string tongue = l == Language::german ? "de" : "en";
        for (const std::size_t goals : {std::size_t{1}, std::size_t{3}, std::size_t{12}}) {
            for (const bool lost : {false, true}) {
                CAPTURE(tongue, goals, lost);
                ui::CampaignResultScreen page{*metal, full_result(l, goals, lost), {}};
                ui::Surface surface;
                surface.set_palette((*metal)->palette);
                page.draw(surface);
                check_places(page);
                CHECK(page.scroller().scrolls() == (goals == 12 && !lost));
                keep(surface, std::format("result-{}-{}{}", tongue, goals, lost ? "-lost" : ""));
                if (goals == 12) {  // the last line comes into sight, too
                    for (int n = 0; n < 50; ++n) {
                        (void)page.handle(pressed(ui::Key::down));
                    }
                    page.draw(surface);
                    check_places(page);
                    const std::string_view last = lost ? "3 h 12 min" : l == Language::german ? "hat." : "oil.";
                    CHECK(std::ranges::any_of(page.drawn(), [&](const ui::CampaignPage::Drawn& d) {
                        return d.text.find(last) != std::string::npos;
                    }));
                }
            }
        }
        // Larger boxes (#2929): twice the size where the picture has room for it, else larger letters in the same box.
        {
            struct Back {
                ~Back() { ui::set_access_look({}); }
            } back;
            ui::set_access_look({.large_boxes = true}, l);
            for (const render::Size size : {render::Size{640, 480}, render::Size{1280, 540}, render::Size{1280, 960}}) {
                for (const std::size_t goals : {std::size_t{1}, std::size_t{3}, std::size_t{12}}) {
                    for (const bool lost : {false, true}) {
                        CAPTURE(tongue, size.w, size.h, goals, lost);
                        ui::CampaignResultScreen page{*metal, full_result(l, goals, lost), {}};
                        page.set_canvas(size);
                        ui::Surface surface;
                        surface.set_palette((*metal)->palette);
                        page.draw(surface);
                        const std::int32_t height = page.drawn().back().at.h;
                        const bool twice = ui::zoom_for(page.panel().rect(), size).has_value();
                        CHECK(height == (twice ? 15 : 18));
                        CHECK((size.w != 640 || !twice));
                        CHECK((size.h != 960 || twice));
                        for (int n = 0; n < 60; ++n) {  // each line, also those the bar brings into sight
                            check_places(page);
                            (void)page.handle(pressed(ui::Key::down));
                            page.draw(surface);
                        }
                        keep(surface, std::format("result-large-{}-{}x{}-{}{}", tongue, size.w, size.h, goals,
                                                  lost ? "-lost" : ""));
                    }
                }
            }
            // The setting changed over the open page: it follows.
            ui::CampaignResultScreen page{*metal, full_result(l, 1, false), {}};
            ui::Surface surface;
            surface.set_palette((*metal)->palette);
            page.draw(surface);
            CHECK(page.drawn().back().at.h == 18);
            ui::set_access_look({}, l);
            page.draw(surface);
            CHECK(page.drawn().back().at.h == 15);
        }
        for (const render::Size size : {render::Size{640, 480}, render::Size{960, 720}, render::Size{1280, 540}}) {
            std::size_t before = 0;
            for (const std::size_t maps : {std::size_t{1}, std::size_t{3}, std::size_t{25}}) {
                CAPTURE(tongue, size.w, size.h, maps);
                ui::CampaignCardScreen page{*art, full_card(l, maps), {}};
                page.set_canvas(size);
                ui::Surface surface;
                surface.set_size(size);
                page.draw(surface);
                check_places(page, size.w == 640);
                // The light shows where the keys stand.
                REQUIRE(page.mark_fields().chosen.has_value());
                CHECK(*page.mark_fields().chosen == page.buttons().rect(0));
                (void)page.handle(pressed(ui::Key::tab));
                CHECK(*page.mark_fields().chosen == page.buttons().rect(1));
                const render::Rect box = page.panel().rect();
                CHECK(box.x >= 16);
                CHECK(box.x + box.w <= size.w - 16);
                CHECK(box.y >= 16);
                CHECK(box.y + box.h <= size.h - 16);
                CHECK(page.columns_shown() >= 5);                        // medal, turns, attempts, goals, points
                CHECK(page.columns_shown() == (size.w == 640 ? 7 : 8));  // alike in both languages
                CHECK(page.panel().rect().h >= static_cast<std::int32_t>(before));
                before = static_cast<std::size_t>(page.panel().rect().h);
                keep(surface, std::format("card-{}-{}x{}-{}", tongue, size.w, size.h, maps));
            }
        }
        // Without medals, points and anything counted: nothing is left empty.
        ui::CampaignCardPage bare = full_card(l, 2);
        bare.columns = {bare.columns[1]};
        for (auto& row : bare.rows) {
            row.cells = {"12"};
            row.medal = ui::MedalSign::none;
        }
        bare.rows.pop_back();
        bare.sums.cells = {"24"};
        bare.points.clear();
        bare.rank.clear();
        bare.facts.clear();
        bare.with.clear();
        bare.lines.clear();
        ui::CampaignCardScreen page{*art, bare, {}};
        page.set_canvas({1280, 540});
        ui::Surface surface;
        surface.set_size({1280, 540});
        page.draw(surface);
        check_places(page);
        constexpr std::int32_t kStillOneLine = 700;  // a name and its number, for the eye
        CHECK(page.panel().rect().w <= kStillOneLine);
        keep(surface, "card-bare-" + tongue);
    }
}
