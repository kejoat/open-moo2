// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The page "goals and events" of the campaign editor with the player's own pictures and fonts (#2100): every word has
// room in both languages on a canvas of every width, also with larger letters, and very many events stay quick. Needs
// MOO2_LBX_DIR.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../editor/made_up_galaxy.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/editor/rule_edit.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/editor_rules.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;
using namespace openmoo2::ui::editor_spot;
using namespace openmoo2::ui::rules_spot;
using editor::EventCard;
using editor::RuleEdit;
using Open = RulesPlace::Open;

namespace {

std::shared_ptr<EditorDesk> new_desk(bool german) {
    auto desk = std::make_shared<EditorDesk>();
    auto work = editor::Work::begin(german ? "de" : "en", {}, 100, test::made_up_look());
    REQUIRE(work.has_value());
    desk->work = std::move(*work);
    desk->place.page = EditorPage::rules;
    desk->place.rules.station = "map";
    return desk;
}
void step(editor::Work& work, const std::function<editor::RuleResult(const RuleEdit&)>& make) {
    const auto did = work.change_rules("step", "map", make);
    INFO(did.fault.en);
    REQUIRE(did.fault.en.empty());
}
// Of the last effect at the start, which changes a count: the player sees it, with a bar.
void show_count(editor::Work& work, const editor::Form& form) {
    const auto all = editor::read_rules(work.document(), "map", {}, false);
    const editor::Path part = all.back().lines.back().part;
    for (const char* const member : {"show", "bar"}) {
        step(work, [&](const RuleEdit& e) { return e.add_field(part, *form.slot(member)); });
    }
}
// One of everything: all ready-made events, every condition as a goal or a defeat, every effect at the start.
void fill(editor::Work& work) {
    for (std::size_t c = 0; c < editor::kEventCards; ++c) {
        step(work, [&](const RuleEdit& e) { return e.add_event(static_cast<EventCard>(c)); });
    }
    const editor::Path ships{std::string{"triggers"}, std::size_t{1}, std::string{"then"}, std::size_t{0}};
    step(work,
         [&](const RuleEdit& e) { return e.add_field(ships, *editor::effect_form("create_ships")->slot("group")); });
    const editor::Path rule{std::string{"triggers"}, std::size_t{0}};
    for (const editor::Slot& slot : editor::event_form().slots) {
        step(work, [&](const RuleEdit& e) { return e.add_field(rule, slot); });
    }
    std::size_t goals = 0;
    for (const editor::Form& form : editor::condition_forms()) {
        if (!RuleEdit{work.document(), "map", &work.galaxy()}.why_not(form).en.empty()) {
            continue;
        }
        if (goals++ < 9) {
            step(work, [&](const RuleEdit& e) { return e.add_goal(form); });
        } else {
            step(work, [&](const RuleEdit& e) {
                return e.add_condition({std::string{"triggers"}, std::size_t{2 + goals % 5}, std::string{"when"}},
                                       form);
            });
        }
    }
    for (const editor::Form& form : editor::effect_forms()) {
        if (RuleEdit{work.document(), "map", &work.galaxy()}.why_not(form).en.empty()) {
            step(work, [&](const RuleEdit& e) { return e.add_at_start(form); });
        }
        if (form.name == "add") {  // the count is shown to the player, with a bar (#2927)
            show_count(work, form);
        }
    }
}

std::size_t screen_events(const editor::Work& work) {
    const auto all = editor::read_rules(work.document(), "map", {}, false);
    return static_cast<std::size_t>(
        std::ranges::count(all, editor::RuleKind::event, [](const editor::Rule& r) { return r.ref.kind; }));
}

}  // namespace

TEST_CASE("editor, goals and events: every word has room (needs MOO2_LBX_DIR)", "[ui][editor][rules][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    REQUIRE(files.error().empty());
    Assets assets(files);
    auto loaded = load_editor_art(assets);
    INFO((loaded ? std::string{} : loaded.error()));
    REQUIRE(loaded.has_value());
    std::vector<std::string> tight;
    std::string where;
    auto art = std::make_shared<EditorArt>(**loaded);
    auto metal = std::make_shared<MetalArt>(*art->metal);
    metal->button.drawn = [&](std::string_view label, render::Rect button, std::int32_t width) {
        if (width > button.w - 6) {
            tight.push_back(std::format("{}: button {}: {} of {}", where, label, width, button.w));
        }
    };
    art->metal = metal;
    auto names = std::make_shared<EditorNames>();
    names->races.fill("Wwwwwwwwwww");  // wider than any of the game
    constexpr std::array<render::Size, 8> kCanvases{
        {{640, 480}, {854, 480}, {960, 540}, {1280, 720}, {1366, 768}, {1600, 900}, {1920, 1080}, {2560, 720}}};
    for (const bool german : {false, true}) {
        const auto desk = new_desk(german);
        fill(*desk->work);
        for (const bool large : {false, true}) {
            AccessSettings access;
            access.large_boxes = large;
            set_access_look(access);
            for (const render::Size canvas : kCanvases) {
                where = std::format("{} x {}{}{}", canvas.w, canvas.h, german ? " de" : " en", large ? " large" : "");
                desk->place.focus = 0;
                MapRulesScreen screen(art, names, desk, german ? Language::german : Language::english, {});
                screen.set_canvas(canvas);
                screen.own_size_room(true, true, 0);
                screen.set_heard([&](std::string_view text, std::int32_t width, std::int32_t room) {
                    if (width > room) {
                        tight.push_back(std::format("{}: {}: {} of {}", where, text, width, room));
                    }
                });
                Surface surface;
                surface.set_size(canvas);
                RulesPlace& place = desk->place.rules;
                const auto press = [&](Key key) { (void)screen.handle({.key = key}); };
                for (const bool extended : {false, true}) {
                    place.extended = extended;
                    for (const auto tab : {RulesPlace::Tab::map, RulesPlace::Tab::list, RulesPlace::Tab::sentence}) {
                        place.tab = tab;
                        screen.draw(surface);
                    }
                    // Everything the lists offer, from the first row to the last.
                    for (const Open open : {Open::goal, Open::event, Open::defeat, Open::start, Open::condition,
                                            Open::effect, Open::more}) {
                        place.open = open;
                        place.first_row = 0;
                        const std::size_t count = screen.rows().size();
                        for (std::size_t first = 0; first < std::max<std::size_t>(count, 1); first += 5) {
                            place.first_row = first;
                            screen.draw(surface);
                        }
                    }
                    place.open = Open::none;
                    place.first_row = 0;
                }
                // Every field opened once, with its question and how it is answered.
                for (const editor::Rule& rule : std::vector(screen.rules())) {
                    place.rule = rule.ref;
                    place.scroll = 0;
                    place.tab = RulesPlace::Tab::sentence;
                    for (const editor::RuleLine& line : rule.lines) {
                        for (const editor::RulePiece& piece : line.pieces) {
                            if (piece.slot == nullptr) {
                                continue;
                            }
                            place.line = line.outer;
                            place.part = line.part;
                            place.member = std::string{piece.slot->member};
                            place.tab = RulesPlace::Tab::sentence;
                            screen.draw(surface);
                            place.tab = RulesPlace::Tab::map;
                            screen.draw(surface);
                        }
                    }
                }
                place.member.clear();
                desk->place.focus = kList;
                for (int n = 0; n < 12; ++n) {
                    press(Key::down);
                    screen.draw(surface);
                }
                // Every mistake and warning in the line at the bottom.
                REQUIRE(desk->work->points().size() > 1);
                for (std::size_t n = 0; n < desk->work->points().size(); ++n) {
                    InputEvent next;
                    next.key = Key::function;
                    next.number = 8;
                    (void)screen.handle(next);
                    screen.draw(surface);
                }
            }
        }
    }
    set_access_look({});
    std::ranges::sort(tight);
    tight.erase(std::ranges::unique(tight).begin(), tight.end());
    for (std::size_t i = 0; i < std::min<std::size_t>(tight.size(), 60); ++i) {
        UNSCOPED_INFO(tight[i]);
    }
    CHECK(tight.empty());
}

TEST_CASE("editor, goals and events: a dimmed arrow is seen on its button (#2338, needs MOO2_LBX_DIR)",
          "[ui][editor][rules][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    Assets assets(files);
    auto art = load_editor_art(assets);
    REQUIRE(art.has_value());
    const auto desk = new_desk(false);
    step(*desk->work, [](const RuleEdit& e) { return e.add_event(EventCard::message); });
    const editor::Path when{std::string{"triggers"}, std::size_t{0}, std::string{"when"}};
    step(*desk->work, [&](const RuleEdit& e) { return e.add_condition(when, *editor::condition_form("war")); });
    RulesPlace& place = desk->place.rules;
    place.extended = true;
    place.rule = editor::RuleRef{editor::RuleKind::event, 0};
    constexpr render::Size kCanvas{1280, 720};
    MapRulesScreen screen(*art, std::make_shared<EditorNames>(), desk, Language::english, {});
    screen.set_canvas(kCanvas);
    Surface surface;
    surface.set_size(kCanvas);
    int dimmed = 0, bright = 0;
    // The line the turn stands in, which can only go down, and the second one, which can only go up.
    for (const std::size_t number : {std::size_t{0}, std::size_t{1}}) {
        place.line = when;
        place.line.insert(place.line.end(), {std::string{"all"}, number});
        screen.draw(surface);
        for (const MapRulesScreen::Spot& spot : screen.spots()) {
            if (spot.id != kUp && spot.id != kDown) {
                continue;
            }
            (spot.enabled ? bright : dimmed) += 1;
            const auto light = [&](std::int32_t x, std::int32_t y) {
                const formats::Vga6 c = surface.palette()[surface.pixels().at({x, y})];
                return static_cast<int>(c.r) + c.g + c.b;
            };
            for (std::int32_t row = 0; row < 5; ++row) {
                const std::int32_t half = spot.id == kUp ? row : 4 - row;
                const std::int32_t x = spot.rect.x + spot.rect.w / 2, y = spot.rect.y + 7 + row;
                INFO("line " << number << ", button " << spot.id << (spot.enabled ? "" : " (dimmed)") << ", row " << row
                             << ": arrow " << light(x, y) << ", face " << light(x - half - 2, y));
                constexpr int kSeen = 24;  // of 189
                CHECK(light(x - half - 2, y) - light(x, y) >= kSeen);
            }
        }
    }
    CHECK(dimmed == 2);
    CHECK(bright == 2);
}

// How long a picture, a step and a typed letter take with very many events in a huge galaxy. Hidden: run it by its tag.
TEST_CASE("editor, goals and events: time with many events (needs MOO2_LBX_DIR)", "[.editor-speed][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    Assets assets(files);
    auto art = load_editor_art(assets);
    REQUIRE(art.has_value());
    using Clock = std::chrono::steady_clock;
    const auto time = [](int times, auto&& what) {
        const auto begin = Clock::now();
        for (int n = 0; n < times; ++n) {
            what();
        }
        return std::chrono::duration<double, std::milli>(Clock::now() - begin).count() / times;
    };
    for (const std::size_t events : {std::size_t{20}, editor::kMostRuleEvents}) {
        const auto desk = new_desk(false);
        while (screen_events(*desk->work) < events) {
            const auto card = screen_events(*desk->work) % 2 == 0 ? EventCard::message : EventCard::help;
            step(*desk->work, [&](const RuleEdit& e) { return e.add_event(card); });
        }
        MapRulesScreen screen(*art, std::make_shared<EditorNames>(), desk, Language::english, {});
        for (const render::Size canvas : {render::Size{960, 540}, render::Size{2560, 720}}) {
            screen.set_canvas(canvas);
            Surface surface;
            surface.set_size(canvas);
            screen.draw(surface);
            WARN(events << " events, " << canvas.w << " x " << canvas.h << ": "
                        << time(40, [&] { screen.draw(surface); }) << " ms for a picture");
        }
        const editor::Path at{std::string{"triggers"}, events - 1, std::string{"when"}};
        const editor::Slot& turn = *editor::condition_form("turn_reached")->slot("turn");
        std::int64_t n = 5;
        Surface surface;
        surface.set_size({2560, 720});
        WARN(events << " events: " << time(20, [&] {
                 step(*desk->work, [&](const RuleEdit& e) { return e.set_number(at, turn, {}, ++n); });
                 screen.draw(surface);
             }) << " ms for a step with its picture");
        const editor::Path first{std::string{"triggers"}, std::size_t{1}, std::string{"then"}, std::size_t{0}};
        step(*desk->work, [&](const RuleEdit& e) {
            return e.add_field(first, *editor::effect_form("create_ships")->slot("group"));
        });
        std::string id = "ships", typed;
        WARN(events << " events: " << time(10, [&] {
                 typed += 'a';
                 const auto now = desk->work->type_id("name", editor::IdKind::group, "map", id, typed);
                 REQUIRE(now.has_value());
                 id = *now;
             }) << " ms for a letter in the name of ships");
    }
}

// What an author sees of a count that is shown to the player (#2927). OPENMOO2_SCREEN_DUMP: a folder for the pictures.
TEST_CASE("editor, goals and events: the picture of a count that is shown (needs MOO2_LBX_DIR)",
          "[ui][editor][rules][goals][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    REQUIRE(files.error().empty());
    Assets assets(files);
    auto art = load_editor_art(assets);
    REQUIRE(art.has_value());
    const std::string folder = content::environment_variable("OPENMOO2_SCREEN_DUMP");
    for (const bool german : {false, true}) {
        const auto desk = new_desk(german);
        editor::Work& work = *desk->work;
        const editor::Form& form = *editor::effect_form("add");
        step(work, [&](const RuleEdit& e) { return e.add_event(form); });
        const auto all = editor::read_rules(work.document(), "map", {}, german);
        const editor::RuleLine line = all.back().lines.back();
        for (const char* const member : {"show", "bar"}) {
            step(work, [&](const RuleEdit& e) { return e.add_field(line.part, *form.slot(member)); });
        }
        RulesPlace& place = desk->place.rules;
        place.extended = true;
        place.rule = all.back().ref;
        place.tab = RulesPlace::Tab::sentence;
        place.line = line.outer;
        place.part = line.part;
        place.member = "show";
        for (const render::Size canvas : {render::Size{640, 480}, {1280, 540}, {1280, 720}}) {
            MapRulesScreen screen(*art, std::make_shared<EditorNames>(), desk,
                                  german ? Language::german : Language::english, {});
            screen.set_canvas(canvas);
            place.tab = RulesPlace::Tab::sentence;  // a narrow window opens with the list
            Surface surface;
            surface.set_size(canvas);
            screen.draw(surface);
            const auto spots = screen.spots();
            CHECK(std::ranges::any_of(spots, [](const auto& s) { return s.id == kTextField; }));
            CHECK(std::ranges::any_of(spots, [&](const auto& s) {
                return s.id >= kRuleField && s.label == (german ? "mit einem Balken" : "with a bar");
            }));
            if (folder.empty()) {
                continue;
            }
            const formats::Palette palette = surface.rgb_palette();
            std::vector<std::uint8_t> rgb;
            for (const std::uint8_t i : surface.pixels().pixels()) {
                rgb.insert(rgb.end(), {palette.colors[i].r, palette.colors[i].g, palette.colors[i].b});
            }
            const auto png = formats::encode_png_rgb(static_cast<std::uint32_t>(canvas.w),
                                                     static_cast<std::uint32_t>(canvas.h), rgb);
            std::ofstream(std::filesystem::path{folder} /
                              std::format("goals-editor-{}x{}-{}.png", canvas.w, canvas.h, german ? "de" : "en"),
                          std::ios::binary)
                .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
        }
    }
}
