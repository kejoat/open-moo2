// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a leader on offer brings along (#704): the words, their places in the panels with the player's own names, and
// that nothing of it exists in Classic or with the setting off.
#include "openmoo2/ui/leader_gifts.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/leaders_screen.hpp"

using namespace openmoo2;

namespace {

// Names of our own: the technology list starts with 83 research fields.
ui::LeadersTexts own_texts() {
    ui::LeadersTexts texts;
    std::vector<std::string> names(83 + 10, "field");
    names[83 + 6] = "Alpha";
    names[83 + 7] = "Beta";
    names[83 + 8] = "";
    texts.tech_names = std::make_shared<const std::vector<std::string>>(std::move(names));
    return texts;
}

}  // namespace

TEST_CASE("leader gifts: known technologies are marked, what has no name is left out", "[ui][leaders]") {
    const ui::LeadersTexts texts = own_texts();
    const sim::LeaderGifts gifts{.techs = {{.tech = 6}, {.tech = 7, .known = true}, {.tech = 8}, {.tech = 200}}};
    const ui::GiftWords english = ui::gift_words(texts, gifts, Language::english);
    CHECK(english.label == "Brings");
    CHECK(english.words == std::vector<ui::GiftWord>{{.text = "Alpha"}, {.text = "Beta (known)", .known = true}});
    const ui::GiftWords german = ui::gift_words(texts, gifts, Language::german);
    CHECK(german.label == "Bringt");
    CHECK(german.words[1].text == "Beta (bekannt)");
    // The new ones stand first, whatever the order of the leader's record.
    const ui::GiftWords mixed =
        ui::gift_words(texts, {.techs = {{.tech = 7, .known = true}, {.tech = 6}}}, Language::english);
    CHECK(mixed.words == english.words);
    CHECK(ui::gift_tooltip(mixed, DataLanguage::english) == "Brings Alpha, Beta (known)");
    CHECK(ui::gift_tooltip({}, DataLanguage::english).empty());
    for (const ui::GiftWords& nothing :
         {ui::gift_words(texts, {}, Language::english), ui::gift_words({}, gifts, Language::english),
          ui::gift_words(texts, {.government = std::uint8_t{3}}, Language::english)}) {
        CHECK(nothing.words.empty());
        CHECK(nothing.label.empty());
    }
}

TEST_CASE("leader gifts: the sign counts what is new to the empire only", "[ui][leaders]") {
    const ui::LeadersTexts texts = own_texts();
    const auto sign = [&](std::vector<sim::LeaderGift> techs) {
        return ui::gift_sign(ui::gift_words(texts, {.techs = std::move(techs)}, Language::german));
    };
    CHECK(sign({}).empty());
    CHECK(sign({{.tech = 6, .known = true}}).empty());  // nothing to gain, no sign
    CHECK(sign({{.tech = 8}}).empty());                 // without a name
    CHECK(sign({{.tech = 6}}) == "+ Tech");
    CHECK(sign({{.tech = 6}, {.tech = 7, .known = true}}) == "+ Tech");
    CHECK(sign({{.tech = 6}, {.tech = 7}}) == "+ 2 Tech");
}

// In the modes DISMISS and POOL a click on the portrait does something else.
TEST_CASE("leader gifts: the tooltip of the portrait names the click that hires (#2403)", "[ui][leaders][comforts]") {
    content::DataFiles files{std::filesystem::path{"no-such-folder"}};  // only that there are some
    ui::Assets assets(files);
    auto art = std::make_shared<ui::LeadersArt>();
    art->texts = own_texts();
    sim::LeadersView view;
    sim::LeaderRow row;
    row.record = 5;
    row.status = 4;  // on offer
    row.gifts.techs = {{.tech = 6}};
    view.rows[1].push_back(row);
    const render::Rect portrait = ui::LeadersLayout{}.portrait_field(0);
    const render::Point at{portrait.x + portrait.w / 2, portrait.y + portrait.h / 2};
    for (const Language language : {Language::english, Language::german}) {
        const bool de = language == Language::german;
        const std::string brings = de ? "Bringt Alpha" : "Brings Alpha";
        ui::LeadersHost host;
        host.extras = [language] { return ui::LeadersExtras{.gifts = true, .language = language}; };
        ui::LeadersScreen shown(view, art);
        shown.set_host(host);
        CHECK(shown.tooltip(at) == brings);  // without orders a click does nothing
        host.assets = &assets;
        host.preview = [&view](const std::vector<sim::LeaderStep>&) { return std::optional{view}; };
        ui::LeadersScreen screen(view, art);
        screen.set_host(host);
        CHECK(screen.tooltip(at) == brings + (de ? "\nKlick: anheuern" : "\nClick: hire"));
        for (const auto& [button, mode] : {std::pair{ui::kLeaderDismissAt, ui::LeadersMode::dismiss},
                                           std::pair{ui::kLeaderPoolAt, ui::LeadersMode::pool}}) {
            CAPTURE(static_cast<int>(mode));
            ui::InputEvent press;
            press.type = ui::InputEvent::Type::mouse_down;
            press.button = ui::MouseButton::left;
            press.pos = {button.x + 5, button.y + 5};
            (void)screen.handle(press);
            REQUIRE(screen.state().mode == mode);
            CHECK(screen.tooltip(at) == brings);
            (void)screen.handle(press);
            REQUIRE(screen.state().mode == ui::LeadersMode::none);
        }
        for (const bool full : {false, true}) {  // the click only refuses: too little money, no place
            CAPTURE(full);
            sim::LeadersView refused = view;
            refused.rows[1][0].cost = full ? 0 : 100;  // the treasury holds 0
            refused.rows[1][0].no_place = full;
            ui::LeadersScreen poor(refused, art);
            poor.set_host(host);
            CHECK(poor.tooltip(at) == brings);
        }
    }
}

TEST_CASE("leader gifts: the setting is on in the Remake and off in Classic", "[ui][leaders][classic]") {
    ComfortSettings stored;
    CHECK(stored.comforts.leader_gifts);
    CHECK(effective_comfort_settings(stored, false).comforts.leader_gifts);
    CHECK_FALSE(effective_comfort_settings(stored, true).comforts.leader_gifts);
    CHECK_FALSE(ComfortFeatures::none().leader_gifts);
    CHECK_FALSE(ui::LeadersExtras{}.gifts);
}

TEST_CASE("leader gifts: every name fits into the hire box (needs MOO2_LBX_DIR)", "[ui][leaders][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto fonts = assets.fonts();
    const auto names = assets.tech_names();
    const auto strings = assets.e_strings();
    REQUIRE(fonts);
    REQUIRE(names);
    REQUIRE(strings);
    ui::LeadersTexts texts;
    texts.tech_names = *names;
    texts.e = *strings;
    const ui::LeadersLayout narrow;
    const std::int32_t width = narrow.leader_field(0).w - 7;
    const std::int32_t room = narrow.leader_field(0).h - 22;
    const auto fits = [&](const sim::LeaderGifts& gifts, std::int32_t skills) {
        for (const Language language : {Language::english, Language::german}) {
            const ui::GiftWords words = ui::gift_words(texts, gifts, language);
            const ui::GiftPlaces places = ui::place_gifts(**fonts, words, width, room, skills);
            CAPTURE(skills, places.font, places.lines(), places.skill_pitch);
            REQUIRE(places.pieces.size() == words.words.size() + 1);
            CHECK(places.skill_pitch * skills + places.lines() * places.line_pitch <= room);
            render::TextStyle style;
            style.font = places.font;
            style.hspace = 1;
            for (const ui::GiftPiece& piece : places.pieces) {
                CHECK(piece.x + render::text_width(**fonts, style, piece.text) <= width);
            }
        }
    };
    // One of every technology below the most skills a leader has, three below three skills, as the leaders have them.
    for (std::uint8_t tech = 1; tech < 204; ++tech) {
        CAPTURE(tech);
        for (const bool known : {false, true}) {
            if (ui::gift_words(texts, {.techs = {{tech, known}}}, Language::english).words.empty()) {
                continue;  // a technology without a name
            }
            fits({.techs = {{tech, known}}}, 5);
            fits({.techs = {{tech, known}, {tech, known}}}, 4);
            fits({.techs = {{tech, known}, {tech, known}, {tech, known}}}, 3);
        }
    }
    for (std::uint8_t government = 1; government < 8; government += 2) {
        fits({.government = government}, 4);
    }
    // Without a gift the skill lines stand where the original has them.
    CHECK(ui::place_gifts(**fonts, {}, width, room, 5).skill_pitch == ui::kLeaderSkillPitch);
}

TEST_CASE("leader gifts: off is the screen as before, on changes the portrait of the offer only (needs MOO2_LBX_DIR)",
          "[ui][leaders][data][classic]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    auto art = std::make_shared<ui::LeadersArt>();
    const auto fonts = assets.fonts();
    const auto names = assets.tech_names();
    REQUIRE(fonts);
    REQUIRE(names);
    art->fonts = *fonts;
    art->texts.tech_names = *names;
    sim::LeadersView view;
    for (std::uint8_t record = 0; record < 3; ++record) {
        sim::LeaderRow row;
        row.record = record;
        row.status = record == 1 ? 4 : 0;
        row.skills.resize(2);
        view.rows[1].push_back(row);
    }
    const auto drawn = [&](bool gifts) {
        ui::Surface s;
        ui::draw_leaders(s, *art, view, {}, {}, nullptr, Language::english, {}, gifts);
        return std::vector<std::uint8_t>(s.pixels().pixels().begin(), s.pixels().pixels().end());
    };
    const std::vector<std::uint8_t> before = drawn(false);
    CHECK(drawn(true) == before);  // nobody brings anything
    view.rows[1][1].gifts.techs = {{.tech = 7, .known = true}};
    CHECK(drawn(true) == before);  // nothing new
    view.rows[1][1].gifts.techs = {{.tech = 6}, {.tech = 7, .known = true}};
    CHECK(drawn(false) == before);
    const std::vector<std::uint8_t> after = drawn(true);
    CHECK(after != before);
    const render::Rect panel = ui::LeadersLayout{}.portrait_field(1);
    bool outside = false;
    for (std::int32_t i = 0; i < 640 * 480; ++i) {
        const auto k = static_cast<std::size_t>(i);
        outside = outside || (after[k] != before[k] && !panel.contains({i % 640, i / 640}));
    }
    CHECK_FALSE(outside);
    // The longest sign stays on the picture, also with larger letters.
    for (const std::size_t font : {2U, 3U}) {
        render::TextStyle style;
        style.font = font;
        style.hspace = 1;
        CHECK(ui::kGiftSignAt.x + render::text_width(**fonts, style, "+ 3 Tech") < 80);
    }
}
