// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Remake (#1872): a right click on a skill line of a leader opens a box about it, on the offer, the notice and the
// leaders screen; by keys with Shift + Enter. Classic sets no box. No game data.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "field_stack.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/ui/arrival_report_screen.hpp"
#include "openmoo2/ui/leader_notice_screen.hpp"
#include "openmoo2/ui/leader_offer_screen.hpp"
#include "openmoo2/ui/leader_words.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/star_system_popup.hpp"

using namespace openmoo2;

namespace {

// A hire box of the original's size, without pictures of its own.
std::shared_ptr<const ui::LeaderOfferArt> offer_art() {
    auto box = std::make_shared<render::Sprite>();
    box->size = {309, 270};
    auto art = std::make_shared<ui::LeaderOfferArt>();
    art->box = box;
    art->fonts = std::make_shared<render::FontSet>();
    return art;
}

// A leader with two skills, on offer.
sim::LeaderRow leader() {
    sim::LeaderRow row;
    row.status = 4;
    row.skills = {{.skill = 2, .value = 10}, {.skill = 4, .value = 20}};
    return row;
}

// The boxes asked for, as their texts; the box itself is a window that any key closes.
struct Boxes {
    std::vector<std::string> texts{};
    ui::SkillHelp help() {
        return {.open = [this](const std::string&, const std::string& text) -> std::unique_ptr<ui::Screen> {
            texts.push_back(text);
            return std::make_unique<test::Above>();
        }};
    }
};

ui::InputEvent right_click(render::Rect r) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::right;
    e.pos = {r.x + r.w / 2, r.y + r.h / 2};
    return e;
}

// What the box says about the second skill of `leader()`.
std::string second_skill(std::size_t kind) {
    return ui::skill_words({}, 4, {.kind = kind, .level = 0, .at_post = false, .star = {}, .unit = "BC"},
                           Language::english);
}

// The two windows at a star that hold the notice about a found leader: the report of an arrival, the choice of a
// planet.
std::unique_ptr<ui::Screen> around_notice(bool choice, bool classic, Boxes& boxes, std::vector<render::Rect>& lines) {
    auto notice = std::make_unique<ui::LeaderNoticeScreen>(offer_art(), leader(), "title", "text");
    if (!classic) {
        notice->set_skill_help(boxes.help(), 1);
    }
    lines = notice->skill_rects();
    auto popup = std::make_shared<ui::StarSystemPopupArt>();
    if (!choice) {
        auto report = std::make_unique<ui::ArrivalReportScreen>(popup, nullptr, nullptr);
        report->set_original(classic);
        report->set_first(std::move(notice));
        return report;
    }
    auto planets = std::make_unique<ui::PlanetChoiceScreen>(
        popup, render::Point{0, 0}, [](ui::PlanetChoiceScreen&, std::uint8_t) { return ui::Transition::stay(); },
        [] { return ui::Transition::pop(); });
    planets->set_original(classic);
    planets->set_find(nullptr, std::move(notice));
    return planets;
}

}  // namespace

TEST_CASE("leader notice at a star: a right click or a key on a skill line explains it there too (#2249)",
          "[ui][leaders][help]") {
    for (const bool choice : {false, true}) {
        for (const bool classic : {false, true}) {
            CAPTURE(choice, classic);
            Boxes boxes;
            std::vector<render::Rect> lines;
            const auto window = around_notice(choice, classic, boxes, lines);
            REQUIRE(lines.size() == 2);
            if (!classic) {
                CHECK(window->mark_fields().places.size() == 2);
            }
            // The help of the planet choice covers the screen: it must not take the right click from the notice.
            if (choice) {
                CHECK(window->help().areas.empty() == !classic);
            }
            CHECK((window->handle(right_click(lines[1])).kind == ui::Transition::Kind::push) == !classic);
            CHECK(boxes.texts.size() == (classic ? 0U : 1U));
        }
        Boxes boxes;
        std::vector<render::Rect> lines;
        test::FieldStack f(false);
        f.stack.push(around_notice(choice, false, boxes, lines));
        f.key(ui::Key::tab);  // shows the light
        f.key(ui::Key::enter, true);
        CHECK(boxes.texts.size() == 1);
        CHECK(f.stack.size() == 2);
    }
}

TEST_CASE("leader offer and notice: a right click on a skill line explains it, without help nothing (#1872)",
          "[ui][leaders][help]") {
    for (const bool remake : {true, false}) {
        CAPTURE(remake);
        Boxes boxes;
        for (const auto mode : {ui::LeaderOfferMode::after_turn, ui::LeaderOfferMode::leaders_screen}) {
            ui::LeaderOfferScreen offer(offer_art(), leader(), 0, mode, 1000, "", [](bool) {});
            if (remake) {
                offer.set_skill_help(boxes.help());
            }
            const std::vector<render::Rect> lines = offer.skill_rects();
            REQUIRE(lines.size() == 2);
            CHECK(offer.mark_fields().places.size() == (remake ? 4U : 2U));
            CHECK((offer.handle(right_click(lines[1])).kind == ui::Transition::Kind::push) == remake);
            CHECK(offer.handle(right_click({0, 0, 2, 2})).kind == ui::Transition::Kind::stay);
        }
        ui::LeaderNoticeScreen notice(offer_art(), leader(), "title", "text");
        if (remake) {
            notice.set_skill_help(boxes.help(), 1);
        }
        const std::vector<render::Rect> lines = notice.skill_rects();
        REQUIRE(lines.size() == 2);
        CHECK((notice.handle(right_click(lines[1])).kind == ui::Transition::Kind::push) == remake);
        CHECK(boxes.texts ==
              (remake ? std::vector{second_skill(0), second_skill(0), second_skill(1)} : std::vector<std::string>{}));
    }
}

TEST_CASE("leader notice: Shift + Enter explains a skill, Enter alone goes on at once (#1872)", "[ui][leaders][help]") {
    Boxes boxes;
    test::FieldStack f(false);
    auto& notice = f.open<ui::LeaderNoticeScreen>(offer_art(), leader(), "title", "text");
    notice.set_skill_help(boxes.help(), 1);
    f.key(ui::Key::tab);  // shows the light
    f.key(ui::Key::enter, true);
    CHECK(boxes.texts.size() == 1);
    REQUIRE(f.stack.size() == 2);

    test::FieldStack plain(false);
    plain.open<ui::LeaderNoticeScreen>(offer_art(), leader(), "title", "text").set_skill_help(boxes.help(), 1);
    plain.stack.tick();  // the rest begins with the first tick
    plain.key(ui::Key::enter);
    CHECK(plain.stack.finished());
}

TEST_CASE("leader notice: a quick Enter or Space does not close what has just come up (#2267)", "[ui][leaders][help]") {
    for (const bool at_star : {false, true}) {
        for (const ui::Key quick : {ui::Key::enter, ui::Key::space}) {
            CAPTURE(at_star, static_cast<int>(quick));
            Boxes boxes;
            test::FieldStack f(false);
            if (at_star) {
                std::vector<render::Rect> lines;
                f.stack.push(around_notice(false, false, boxes, lines));
            } else {
                f.open<ui::LeaderNoticeScreen>(offer_art(), leader(), "title", "text").set_skill_help(boxes.help(), 1);
            }
            const ui::Screen* const below = f.stack.top();
            // A window over it that a click closes, as news after a turn.
            f.open<ui::LeaderNoticeScreen>(offer_art(), leader(), "title", "text");
            for (int n = 0; n < 2 * ui::kMarkRestTicks; ++n) {
                f.stack.tick();
            }
            f.click({5, 5});
            REQUIRE(f.stack.size() == 1);
            const auto press = [&] {
                ui::InputEvent e;
                e.type = ui::InputEvent::Type::key_down;
                e.key = quick;
                f.stack.handle(e);
            };
            press();
            REQUIRE(f.stack.size() == 1);
            CHECK(f.stack.top() == below);
            const std::vector<render::Rect> lines_of_notice = below->mark_fields().places;
            CHECK_FALSE(lines_of_notice.empty());  // the notice is still there
            for (int n = 0; n < 2 * ui::kMarkRestTicks; ++n) {
                f.stack.tick();
            }
            press();
            // At the star the report below it has places of its own (#2562).
            CHECK(
                (at_star ? !f.stack.finished() && below->mark_fields().places != lines_of_notice : f.stack.finished()));
        }
    }
}

TEST_CASE("leaders screen: a right click on a skill line of a panel explains it (#1872)", "[ui][leaders][help]") {
    content::DataFiles files{content::from_utf8("no-such-folder")};
    ui::Assets assets(files);
    for (const bool remake : {true, false}) {
        CAPTURE(remake);
        Boxes boxes;
        sim::LeadersView view;
        view.rows[1] = {leader(), leader()};
        ui::LeadersScreen screen(std::move(view), std::make_shared<ui::LeadersArt>());
        ui::LeadersHost host;
        host.assets = &assets;
        if (remake) {
            host.skill_help = boxes.help();
        }
        screen.set_host(std::move(host));
        const std::vector<render::Rect> lines = screen.skill_rects(1);
        REQUIRE(lines.size() == 2);
        CHECK(lines[0].y > screen.layout().leader_field(1).y);
        CHECK((screen.handle(right_click(lines[1])).kind == ui::Transition::Kind::push) == remake);
        CHECK(boxes.texts.size() == (remake ? 1U : 0U));
        // By keys each line is a place that lights up by itself.
        CHECK(screen.mark_fields().parts.size() == (remake ? 4U : 0U));
        // Shift + Enter at a marked line explains that line; elsewhere in the panel it still asks at the portrait.
        const render::Point spot{lines[1].x + lines[1].w / 2, lines[1].y + lines[1].h / 2};
        CHECK((screen.explained_at(spot) == spot) == remake);
        const render::Point name{spot.x, screen.layout().leader_field(1).y + 2};
        CHECK(screen.layout().portrait_field(1).contains(screen.explained_at(name)));
    }
}

TEST_CASE(
    "leaders screen: the hire box explains skills, the panel counts a mod's offer lifetime (#2117, "
    "needs MOO2_LBX_DIR)",
    "[ui][leaders][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::LeaderRules::from_rule_file(*file);
    REQUIRE(rules.has_value());

    // The panel of an offer with `timer` turns of age, drawn with this lifetime.
    const auto picture = [&](int lifetime, int timer) {
        sim::LeadersView view;
        view.treasury = 1000;
        view.rows[1] = {leader()};
        view.rows[1][0].timer = static_cast<std::int8_t>(timer);
        sim::LeaderRules changed = *rules;
        changed.offer_lifetime = lifetime;
        auto art = ui::load_leaders_art(assets, view, changed);
        REQUIRE(art);
        ui::LeadersScreen screen(std::move(view), *art);
        ui::Surface surface;
        screen.draw(surface);
        const auto shown = surface.pixels().pixels();
        return std::vector<std::uint8_t>(shown.begin(), shown.end());
    };
    CHECK(picture(2, 0) == picture(29, 27));  // three turns left, both
    CHECK(picture(2, 0) != picture(29, 0));   // thirty

    Boxes boxes;
    sim::LeadersView view;
    view.treasury = 1000;
    view.rows[1] = {leader()};
    auto art = ui::load_leaders_art(assets, view, *rules);
    REQUIRE(art);
    ui::LeadersScreen screen(std::move(view), *art);
    ui::LeadersHost host;
    host.assets = &assets;
    host.skill_help = boxes.help();
    // A screen without a way to carry out steps takes no click.
    host.preview = [](const std::vector<sim::LeaderStep>&) { return std::optional<sim::LeadersView>{}; };
    screen.set_host(std::move(host));
    const render::Rect portrait = screen.layout().portrait_field(0);
    ui::InputEvent click = right_click(portrait);
    click.button = ui::MouseButton::left;
    ui::Transition opened = screen.handle(click);
    REQUIRE(opened.kind == ui::Transition::Kind::push);
    auto* box = dynamic_cast<ui::LeaderOfferScreen*>(opened.next.get());
    REQUIRE(box != nullptr);
    CHECK(box->mark_fields().places.size() == 4);  // REJECT, HIRE and the two skills
}
