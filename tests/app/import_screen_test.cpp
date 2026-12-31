// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the import screen (#292): its states, clicks and keys, that the German texts fit, and that scripted starts
// never open it. Pictures of every state are written when OPENMOO2_PICTURES_DIR names a folder (no game data in them:
// the synthetic copies are made-up files). The system file dialogs are never opened here.
#include "openmoo2/app/import_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <set>
#include <string_view>
#include <vector>

#include "first_start_fixture.hpp"
#include "openmoo2/app/errand.hpp"
#include "openmoo2/app/first_start.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/message_text.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/warnings.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/plain_font.hpp"
#include "openmoo2/render/scaling.hpp"

namespace fs = std::filesystem;
namespace app = openmoo2::app;
namespace c = openmoo2::content;
namespace fx = openmoo2::test::first_start;
namespace ui = openmoo2::ui;
namespace render = openmoo2::render;
using openmoo2::Language;

namespace {

constexpr Language kLanguages[] = {Language::english, Language::german};

// Input events: a key press and a left press.
ui::InputEvent key(ui::Key k, char ch = 0) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    e.character = ch;
    return e;
}

// Input events for the screen under test.
ui::InputEvent click(render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = at;
    return e;
}

// The middle of a rectangle.
render::Point centre(const render::Rect& r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

// Configuration of the start flow inside a scratch root with the made-up edition table.
app::FlowConfig config_for(const fs::path& root, const c::EditionTable& table, std::vector<c::Candidate> found = {},
                           Language language = Language::english) {
    app::FlowConfig cfg;
    cfg.data_dir = root / "data";
    cfg.scratch_dir = root / "scratch";
    cfg.table = &table;
    cfg.language = language;
    cfg.finder = [found] { return found; };
    cfg.drives = [] { return std::vector<c::Candidate>{}; };
    fs::create_directories(cfg.scratch_dir);
    return cfg;
}

// The flow has done what it was asked, and the screen has seen it.
void settle(app::ImportFlow& flow, app::ImportScreen& screen) {
    flow.wait_idle();
    (void)screen.tick();
}

// True when the screen shows that button in that state.
bool has_button(const app::ImportScreen& screen, app::ImportButton id, bool enabled = true) {
    for (const auto& b : screen.buttons()) {
        if (b.id == id) {
            return b.enabled == enabled;
        }
    }
    return false;
}

// Pictures for the owner and the reports: the screen as the program shows it, at two window sizes.
void picture(app::ImportScreen& screen, const std::string& name, Language language) {
    const std::string dir = c::environment_variable("OPENMOO2_PICTURES_DIR");
    if (dir.empty()) {
        return;
    }
    ui::Surface surface;
    screen.draw(surface);
    const openmoo2::formats::Palette pal = surface.rgb_palette();
    for (const render::Size window : {render::Size{640, 480}, render::Size{1280, 720}}) {
        const render::ScalingSettings scaling{.mode = render::AspectMode::fit, .fixed_size = render::kClassicSize};
        const render::Presentation p = render::compute_presentation(window, scaling);
        std::vector<std::uint8_t> rgb(static_cast<std::size_t>(window.w) * static_cast<std::size_t>(window.h) * 3, 0);
        for (std::int32_t y = 0; y < p.dest.h; ++y) {
            for (std::int32_t x = 0; x < p.dest.w; ++x) {
                const std::int32_t sx = x * p.logical.w / p.dest.w;
                const std::int32_t sy = y * p.logical.h / p.dest.h;
                const auto idx = surface.pixels().at({sx, sy});
                const std::size_t at = (static_cast<std::size_t>(p.dest.y + y) * static_cast<std::size_t>(window.w) +
                                        static_cast<std::size_t>(p.dest.x + x)) *
                                       3;
                rgb[at] = pal.colors[idx].r;
                rgb[at + 1] = pal.colors[idx].g;
                rgb[at + 2] = pal.colors[idx].b;
            }
        }
        const auto png = openmoo2::formats::encode_png_rgb(static_cast<std::uint32_t>(window.w),
                                                           static_cast<std::uint32_t>(window.h), rgb);
        const fs::path file = fs::path(dir) / (name + (language == Language::german ? "-de-" : "-en-") +
                                               std::to_string(window.w) + "x" + std::to_string(window.h) + ".png");
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary)
            .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    }
}

// A check made by hand, with long texts, for the fit tests and the pictures.
c::SourceCheck made_check(c::Match match, const std::string& label) {
    c::SourceCheck s;
    s.source = {c::SourceKind::folder, label, "test"};
    s.label = label;
    s.readable = true;
    s.detection.match = match;
    s.detection.edition_id = "fake-a";
    s.detection.edition_label = "Fake edition A with a rather long name (English, disc)";
    s.detection.languages = {"en", "de", "fr", "es"};
    s.detection.files.resize(47);
    s.detection.total_bytes = 330ULL * 1048576ULL;
    c::ProfileScore score;
    score.different = 3;
    score.extra = 2;
    s.detection.scores.push_back(score);
    return s;
}

TEST_CASE("import screen: every button keeps the margin and stands clear of the list", "[app][first-start]") {
    namespace layout = app::import_layout;
    using enum app::ImportButton;
    for (const app::ImportButton id : {folder, image, drive, remove, import_now, quit, start, back, cancel}) {
        const render::Rect r = layout::button_rect(id);
        CAPTURE(static_cast<int>(id));
        CHECK(r.x >= layout::kList.x);
        CHECK(r.x + r.w <= layout::kRight);
        CHECK((r.x >= layout::kList.x + layout::kList.w || r.y >= layout::kDetail.y + layout::kDetail.h));
    }
    CHECK(layout::kDetail.x + layout::kDetail.w == layout::kRight);
}

}  // namespace

TEST_CASE("import screen: a ready copy, selected, imports with Enter and ends on the start page",
          "[app][first-start]") {
    const fs::path root = fx::scratch("screen-import");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    for (const Language language : kLanguages) {
        fs::remove_all(root / "data");
        app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}, language));
        app::ImportScreen screen(flow, language, {});
        flow.search();
        settle(flow, screen);
        CHECK(screen.name() == "import");
        CHECK(has_button(screen, app::ImportButton::import_now));
        picture(screen, "1-ready", language);

        CHECK(screen.handle(key(ui::Key::enter)).kind == ui::Transition::Kind::stay);
        flow.wait_idle();
        (void)screen.tick();
        CHECK(has_button(screen, app::ImportButton::start));
        CHECK(has_button(screen, app::ImportButton::quit));
        CHECK(c::data_state(root / "data") == c::DataState::usable);
        const auto lines = screen.detail_lines();
        REQUIRE_FALSE(lines.empty());
        picture(screen, "4-done", language);

        CHECK_FALSE(screen.started());
        const ui::Transition t =
            screen.handle(click(centre(app::import_layout::button_rect(app::ImportButton::start))));
        CHECK(t.kind == ui::Transition::Kind::quit);  // no start function: the screen ends
        CHECK(screen.started());
    }
}

TEST_CASE("import screen: the start button hands over to the host's transition", "[app][first-start]") {
    const fs::path root = fx::scratch("screen-start");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}));
    int starts = 0;
    app::ImportScreenHost host;
    host.start_game = [&] {
        ++starts;
        return ui::Transition::pop();
    };
    app::ImportScreen screen(flow, Language::english, host);
    flow.search();
    settle(flow, screen);
    (void)screen.handle(click(centre(app::import_layout::button_rect(app::ImportButton::import_now))));
    settle(flow, screen);
    const ui::Transition t = screen.handle(key(ui::Key::enter));
    CHECK(t.kind == ui::Transition::Kind::pop);
    CHECK(starts == 1);
}

TEST_CASE("import screen: an empty list, then folders and images through the host, drives, remove",
          "[app][first-start]") {
    const fs::path root = fx::scratch("screen-add");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "folder");
    for (const Language language : kLanguages) {
        app::FlowConfig cfg = config_for(root, table, {}, language);
        app::ImportFlow flow(cfg);
        int folders = 0;
        int images = 0;
        std::optional<fs::path> answer;
        app::ImportScreenHost host;
        host.choose_folder = [&] { ++folders; };
        host.choose_image = [&] { ++images; };
        host.poll_dialog = [&] { return std::exchange(answer, std::nullopt); };
        app::ImportScreen screen(flow, language, host);
        flow.search();
        settle(flow, screen);
        CHECK(flow.snapshot().entries.empty());
        CHECK(has_button(screen, app::ImportButton::import_now, false));
        CHECK(has_button(screen, app::ImportButton::remove, false));
        picture(screen, "0-empty", language);

        // The buttons and the hot keys of each language ask for the dialogs.
        (void)screen.handle(click(centre(app::import_layout::button_rect(app::ImportButton::folder))));
        (void)screen.handle(click(centre(app::import_layout::button_rect(app::ImportButton::image))));
        const app::ImportLabels& t = app::import_labels(language);
        (void)screen.handle(key(ui::Key::character, t.folder_key));
        (void)screen.handle(key(ui::Key::character, t.image_key));
        CHECK(folders == 2);
        CHECK(images == 2);
        // Keys that are not hot keys do nothing; Ctrl+key neither.
        ui::InputEvent ctrl = key(ui::Key::character, t.folder_key);
        ctrl.ctrl = true;
        (void)screen.handle(ctrl);
        (void)screen.handle(key(ui::Key::character, 'q'));
        CHECK(folders == 2);

        // The dialog answers: the tick takes the path and the flow checks it.
        answer = root / "folder";
        (void)screen.tick();
        settle(flow, screen);
        REQUIRE(flow.snapshot().entries.size() == 1);
        CHECK(has_button(screen, app::ImportButton::import_now));
        CHECK(has_button(screen, app::ImportButton::remove));

        // The drive button with no disc: a notice, in words.
        (void)screen.handle(key(ui::Key::character, t.drive_key));
        settle(flow, screen);
        CHECK(flow.snapshot().notice == app::FlowNotice::no_drive);
        const auto lines = screen.detail_lines();
        std::string all;
        for (const std::string& l : lines) {
            all += l + " ";
        }
        CHECK(all.find(app::describe_notice(app::FlowNotice::no_drive, language).substr(0, 20)) != std::string::npos);

        // Delete removes the selected copy.
        (void)screen.handle(key(ui::Key::del));
        settle(flow, screen);
        CHECK(flow.snapshot().entries.empty());
        CHECK(screen.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::quit);
    }
}

TEST_CASE("import screen: rows are chosen with the mouse, the wheel and the arrow keys", "[app][first-start]") {
    const fs::path root = fx::scratch("screen-rows");
    const c::EditionTable table = fx::fake_table();
    std::vector<c::Candidate> found;
    for (int i = 0; i < 7; ++i) {
        fx::make_game(root / ("game" + std::to_string(i)));
        found.push_back({c::SourceKind::folder, root / ("game" + std::to_string(i)), "test"});
    }
    app::ImportFlow flow(config_for(root, table, found));
    app::ImportScreen screen(flow, Language::english, {});
    flow.search();
    settle(flow, screen);
    CHECK(flow.snapshot().selected == 0);
    (void)screen.handle(key(ui::Key::down));
    (void)screen.handle(key(ui::Key::down));
    CHECK(flow.snapshot().selected == 2);
    (void)screen.handle(key(ui::Key::up));
    CHECK(flow.snapshot().selected == 1);
    (void)screen.handle(key(ui::Key::end));
    CHECK(flow.snapshot().selected == 6);
    (void)screen.handle(key(ui::Key::home));
    CHECK(flow.snapshot().selected == 0);
    // A click on the third visible row.
    const render::Rect list = app::import_layout::kList;
    (void)screen.handle(click({list.x + 40, list.y + 2 + 2 * app::import_layout::kRowHeight + 5}));
    CHECK(flow.snapshot().selected == 2);
    // The wheel over the list moves the selection; over the detail box it does not.
    ui::InputEvent wheel;
    wheel.type = ui::InputEvent::Type::mouse_wheel;
    wheel.button = ui::MouseButton::middle;
    wheel.pos = {list.x + 10, list.y + 10};
    wheel.wheel = -1;
    (void)screen.handle(wheel);
    CHECK(flow.snapshot().selected == 3);
    wheel.pos = centre(app::import_layout::kDetail);
    (void)screen.handle(wheel);
    CHECK(flow.snapshot().selected == 3);
    // The selection stays on screen: after End the list shows the last rows.
    (void)screen.handle(key(ui::Key::end));
    (void)screen.tick();
    picture(screen, "2-several", Language::english);
    // A click on a disabled button does nothing, a click beside everything neither.
    (void)screen.handle(click({1, 1}));
    CHECK(flow.snapshot().selected == 6);
}

TEST_CASE("import screen: incomplete and unknown copies cannot be imported and say why", "[app][first-start]") {
    const fs::path root = fx::scratch("screen-bad");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "partial", "HGSTRNGS");
    fx::write_file(root / "junk" / "FONTS.LBX", "this is not the game");
    for (const Language language : kLanguages) {
        app::ImportFlow flow(config_for(
            root, table,
            {{c::SourceKind::folder, root / "partial", "test"}, {c::SourceKind::folder, root / "junk", "test"}},
            language));
        app::ImportScreen screen(flow, language, {});
        flow.search();
        settle(flow, screen);
        CHECK_FALSE(flow.can_import());
        CHECK(has_button(screen, app::ImportButton::import_now, false));
        std::string text;
        for (const std::string& l : screen.detail_lines()) {
            text += l + " ";
        }
        CHECK(text.find("HGSTRNGS.LBX") != std::string::npos);
        picture(screen, "3-incomplete", language);
        (void)screen.handle(key(ui::Key::down));
        (void)screen.tick();
        CHECK(screen.handle(key(ui::Key::enter)).kind == ui::Transition::Kind::stay);  // nothing to import
        picture(screen, "3-unknown", language);
        CHECK(flow.snapshot().phase == app::FlowPhase::choose);
    }
}

TEST_CASE("import screen: a failed import shows the error and goes back with Enter", "[app][first-start]") {
    const fs::path root = fx::scratch("screen-fail");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    fx::write_file(root / "data", "I am a file");
    for (const Language language : kLanguages) {
        app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}, language));
        app::ImportScreen screen(flow, language, {});
        flow.search();
        settle(flow, screen);
        (void)screen.handle(key(ui::Key::enter));
        settle(flow, screen);
        REQUIRE(flow.snapshot().phase == app::FlowPhase::failed);
        CHECK(has_button(screen, app::ImportButton::back));
        picture(screen, "5-failed", language);
        (void)screen.handle(key(ui::Key::enter));
        settle(flow, screen);
        CHECK(flow.snapshot().phase == app::FlowPhase::choose);
        CHECK(screen.handle(click(centre(app::import_layout::button_rect(app::ImportButton::quit)))).kind ==
              ui::Transition::Kind::quit);
    }
}

TEST_CASE("import screen: Escape ends the screen when nothing runs, the pointer lights a button",
          "[app][first-start]") {
    const fs::path root = fx::scratch("screen-esc");
    const c::EditionTable table = fx::fake_table();
    app::ImportFlow flow(config_for(root, table));
    app::ImportScreen screen(flow, Language::german, {});
    flow.search();
    settle(flow, screen);
    CHECK(screen.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::quit);
    CHECK_FALSE(screen.started());
    // The mouse over a button highlights it without changing anything.
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    move.pos = centre(app::import_layout::button_rect(app::ImportButton::folder));
    CHECK(screen.handle(move).kind == ui::Transition::Kind::stay);
    CHECK(screen.click_sound({0, 0}) == ui::ClickSound::none);
}

TEST_CASE("import screen: the importing page shows the stage, the count and a bar", "[app][first-start]") {
    const fs::path root = fx::scratch("screen-busy");
    const c::EditionTable table = fx::fake_table();
    for (const Language language : kLanguages) {
        app::ImportFlow flow(config_for(root, table, {}, language));
        app::ImportScreen screen(flow, language, {});
        app::FlowSnapshot busy;
        busy.phase = app::FlowPhase::importing;
        busy.busy = "C:\\Games\\Some Game";
        busy.stage = "copy";
        busy.done = 12;
        busy.total = 47;
        flow.set_state_for_test(busy);
        (void)screen.tick();
        // Only the Stop button is there; Escape stops.
        const auto shown = screen.buttons();
        REQUIRE(shown.size() == 1);
        CHECK(shown[0].id == app::ImportButton::cancel);
        std::string text;
        for (const std::string& l : screen.detail_lines()) {
            text += l + " ";
        }
        CHECK(text.find("12 / 47") != std::string::npos);
        picture(screen, "6-importing", language);
        // The bar is drawn in proportion: about a quarter of it is filled.
        ui::Surface surface;
        screen.draw(surface);
        const render::Rect bar{16, 84, 608, 26};
        std::int32_t filled = 0;
        for (std::int32_t x = bar.x + 2; x < bar.x + bar.w - 2; ++x) {
            filled += surface.pixels().at({x, bar.y + bar.h / 2}) == 13 ? 1 : 0;  // the bar colour
        }
        CHECK(filled == (bar.w - 4) * 12 / 47);
        // No count yet (hashing a disc image): a block moves instead.
        busy.total = 0;
        busy.stage = "extract";
        flow.set_state_for_test(busy);
        (void)screen.tick();
        ui::Surface later;
        screen.draw(later);
        for (int i = 0; i < 30; ++i) {
            (void)screen.tick();
        }
        ui::Surface moved;
        screen.draw(moved);
        CHECK_FALSE(std::ranges::equal(later.pixels().pixels(), moved.pixels().pixels()));
        CHECK(surface.palette()[0].r == 4);  // the screen sets its own palette: no game data needed
        // Escape does not end the screen here. That it stops the import: import_flow_test.cpp (#1189).
        CHECK(screen.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::stay);
    }
}

// The list tells a search that was stopped from one that has found nothing, whatever is done next (#2774).
TEST_CASE("import screen: after a stopped search the list says so until one has run to its end", "[app][first-start]") {
    const fs::path root = fx::scratch("screen-stopped");
    const c::EditionTable table = fx::fake_table();
    for (const Language language : kLanguages) {
        CAPTURE(static_cast<int>(language));
        app::FlowConfig config = config_for(root, table, {}, language);
        app::ImportFlow* running = nullptr;  // stopped in the middle of its search
        config.finder = [&running] {
            if (running != nullptr) {
                running->cancel();
            }
            return std::vector<c::Candidate>{};
        };
        app::ImportFlow flow(config);
        app::ImportScreen screen(flow, language, {});
        const auto list = [&] {
            flow.wait_idle();
            REQUIRE(openmoo2::app::wait_for_errands(std::chrono::seconds(30)));
            (void)screen.tick();
            ui::Surface surface;
            screen.draw(surface);
            std::vector<std::uint8_t> pixels;
            const auto r = app::import_layout::kList;
            for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
                for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                    pixels.push_back(surface.pixels().at({x, y}));
                }
            }
            return pixels;
        };
        flow.search();
        const auto none = list();
        running = &flow;
        flow.search();
        const auto stopped = list();
        CHECK(flow.snapshot().notice == app::FlowNotice::check_stopped);
        CHECK(stopped != none);
        // Another line under the list changes nothing in it.
        flow.start_import();
        CHECK(flow.snapshot().notice == app::FlowNotice::nothing_to_import);
        CHECK(list() == stopped);
        flow.add_drives();
        CHECK(list() == stopped);
        CHECK(flow.snapshot().notice == app::FlowNotice::no_drive);
        running = nullptr;
        flow.search();
        CHECK(list() == none);
        const std::string_view line = app::import_labels(language).empty_stopped;
        CHECK(line.starts_with(language == Language::german ? "Die Suche wurde gestoppt." : "The search was stopped."));
    }
    fs::remove_all(root);
}

TEST_CASE("import screen: every text fits its box in both languages", "[app][first-start]") {
    namespace layout = app::import_layout;
    for (const Language language : kLanguages) {
        const app::ImportLabels& t = app::import_labels(language);
        INFO("language " << (language == Language::german ? "de" : "en"));
        // Title, intro, hints and the empty list.
        CHECK(render::plain_text_width(t.title, layout::kHeadScale) <= 608);
        CHECK(render::plain_text_width(t.importing_title, layout::kHeadScale) <= 608);
        CHECK(render::plain_text_width(t.done_title, layout::kHeadScale) <= 608);
        CHECK(render::plain_text_width(t.failed_title, layout::kHeadScale) <= 608);
        CHECK(render::plain_wrap(t.intro, 608, layout::kBodyScale).size() <= 4);
        CHECK(render::plain_text_width(t.hint_keys, layout::kBodyScale) <= 608);
        CHECK(render::plain_wrap(t.empty_none, layout::kList.w - 20, layout::kBodyScale).size() <=
              static_cast<std::size_t>((layout::kList.h - 16) / layout::kBodyLine));
        CHECK(render::plain_wrap(t.empty_searching, layout::kList.w - 20, layout::kBodyScale).size() <= 3);
        CHECK(render::plain_wrap(t.empty_stopped, layout::kList.w - 20, layout::kBodyScale).size() <= 3);
        // Every button label of every page fits its button.
        for (const app::ImportButton id :
             {app::ImportButton::folder, app::ImportButton::image, app::ImportButton::drive, app::ImportButton::remove,
              app::ImportButton::import_now, app::ImportButton::quit, app::ImportButton::start, app::ImportButton::back,
              app::ImportButton::cancel}) {
            const std::string_view label = id == app::ImportButton::folder       ? t.add_folder
                                           : id == app::ImportButton::image      ? t.add_image
                                           : id == app::ImportButton::drive      ? t.add_drive
                                           : id == app::ImportButton::remove     ? t.remove
                                           : id == app::ImportButton::import_now ? t.import_now
                                           : id == app::ImportButton::quit       ? t.quit
                                           : id == app::ImportButton::start      ? t.start_game
                                           : id == app::ImportButton::back       ? t.back
                                                                                 : t.cancel;
            INFO(label);
            CHECK(render::plain_text_width(label, 2) <= layout::button_rect(id).w - 2 * layout::kButtonPad);
        }
        // The labels of the screen opened again from the settings, and of the Stop button, fit as well.
        for (const std::string_view label : {t.cancel_screen, t.restart_game, t.stop_check}) {
            INFO(label);
            CHECK(render::plain_text_width(label, 2) <=
                  layout::button_rect(app::ImportButton::start).w - 2 * layout::kButtonPad);
        }
        CHECK(render::plain_text_width(t.hint_keys_back, layout::kBodyScale) <= 608);
        CHECK(render::plain_wrap(std::string(t.restart_note) + " " + std::string(t.saved_note), layout::kDetail.w - 16,
                                 layout::kBodyScale)
                  .size() <= 4);
        // The hot keys are letters of their labels.
        for (const auto& [label, hot] : {std::pair{t.add_folder, t.folder_key}, std::pair{t.add_image, t.image_key},
                                         std::pair{t.add_drive, t.drive_key}}) {
            bool found = false;
            for (const char ch : label) {
                found = found || std::tolower(static_cast<unsigned char>(ch)) == hot;
            }
            CHECK(found);
        }
        // Plain sentences about a copy, also with long labels and many missing files.
        const std::string long_path =
            "C:\\Users\\Somebody With A Long Name\\Games\\Some Store Library\\" + std::string(120, 'x');
        std::vector<c::SourceCheck> checks;
        for (const c::Match m : {c::Match::exact, c::Match::close, c::Match::incomplete, c::Match::unknown}) {
            c::SourceCheck s = made_check(m, long_path);
            s.missing = {"AAAAAAAA.LBX", "BBBBBBBB.LBX", "CCCCCCCC.LBX",
                         "DDDDDDDD.LBX", "EEEEEEEE.LBX", "FFFFFFFF.LBX"};
            checks.push_back(s);
            s.detection.pre_131 = true;
            s.detection.community_patch = "1.50";
            checks.push_back(s);
        }
        c::SourceCheck bad = made_check(c::Match::unknown, long_path);
        bad.readable = false;
        bad.error_code = "io-error";
        bad.error = "cannot read '" + long_path + "\\FONTS.LBX': the file is locked by another program (os error 32)";
        checks.push_back(bad);
        for (const c::SourceCheck& s : checks) {
            const std::string words = app::describe_entry(s, language);
            const auto lines = render::plain_wrap(words, layout::kDetail.w - 16, layout::kBodyScale);
            INFO(words);
            CHECK(static_cast<std::int32_t>(lines.size()) <= layout::kDetailLines);
            // What the box draws (#1843): the number above had drifted from it.
            CHECK((layout::kDetail.h - 12) / layout::kBodyLine >= layout::kDetailLines);
            CHECK_FALSE(app::entry_status(s, language).empty());
            CHECK(render::plain_text_width(app::entry_status(s, language) + " - " +
                                               c::edition_name(s.detection.edition_label, c::UiLanguage::de),
                                           layout::kBodyScale) < 2000);  // the row cuts it in the middle
        }
        // The pages after the import: the result with notes and the old-texts warning, and a failure.
        app::FlowSnapshot done;
        done.phase = app::FlowPhase::done;
        c::ImportResult r;
        r.detection = made_check(c::Match::exact, "x").detection;
        r.files = 47;
        r.copied = 47;
        r.data_dir = "C:\\Users\\Somebody With A Long Name\\AppData\\Roaming\\OpenMOO2\\data";
        r.notes = {"A note of the importer about the English texts that is a full sentence long and then some more."};
        done.result = r;
        done.classic_warning =
            c::classic_texts_warning_text(language == Language::german ? c::UiLanguage::de : c::UiLanguage::en, "1.30");
        const auto result_lines =
            render::plain_wrap(app::describe_result(done, language), layout::kDetail.w - 16, layout::kBodyScale);
        CHECK(static_cast<std::int32_t>(result_lines.size()) <= (layout::kPageBox.h - 12) / layout::kBodyLine);
        app::FlowSnapshot failed;
        failed.phase = app::FlowPhase::failed;
        failed.error = "cannot write '" + long_path + "\\FONTS.LBX': there is not enough space on the disk";
        const auto failure_lines =
            render::plain_wrap(app::describe_failure(failed, language), layout::kDetail.w - 16, layout::kBodyScale);
        CHECK(static_cast<std::int32_t>(failure_lines.size()) <= (layout::kPageBox.h - 12) / layout::kBodyLine);
        for (const app::FlowNotice n :
             {app::FlowNotice::no_drive, app::FlowNotice::already_listed, app::FlowNotice::nothing_to_import,
              app::FlowNotice::cancelled, app::FlowNotice::dialog_failed}) {
            CHECK_FALSE(app::describe_notice(n, language).empty());
            CHECK(static_cast<std::int32_t>(
                      render::plain_wrap(app::describe_notice(n, language), layout::kDetail.w - 16, 1).size()) <= 4);
        }
        CHECK(app::describe_notice(app::FlowNotice::none, language).empty());
    }
}

TEST_CASE("first start: scripted, headless and direct starts never open the import screen", "[app][first-start]") {
    using app::first_start_wanted;
    app::Options plain;
    CHECK(first_start_wanted(plain, c::DataState::no_data, false));
    CHECK(first_start_wanted(plain, c::DataState::unfinished, false));
    CHECK_FALSE(first_start_wanted(plain, c::DataState::usable, false));
    CHECK_FALSE(first_start_wanted(plain, c::DataState::no_data, true));  // the folder is named by the environment
    app::Options configured;
    configured.data_dir = "somewhere";
    CHECK_FALSE(first_start_wanted(configured, c::DataState::no_data, false));  // --data
    configured.data_dir_from_config = true;  // the configuration file: the import fills that folder
    CHECK(first_start_wanted(configured, c::DataState::no_data, false));

    const auto with = [](auto set) {
        app::Options o;
        set(o);
        return first_start_wanted(o, c::DataState::no_data, false);
    };
    CHECK_FALSE(with([](app::Options& o) { o.headless = true; }));
    CHECK_FALSE(with([](app::Options& o) { o.frames = 5; }));
    CHECK_FALSE(with([](app::Options& o) { o.input_script = "script.txt"; }));
    CHECK_FALSE(with([](app::Options& o) { o.snap_at.emplace_back(1, "a.png"); }));
    CHECK_FALSE(with([](app::Options& o) { o.snap = "a.png"; }));
    CHECK_FALSE(with([](app::Options& o) { o.load = "SAVE1.GAM"; }));
    CHECK_FALSE(with([](app::Options& o) { o.tactical = "battle"; }));
    CHECK_FALSE(with([](app::Options& o) { o.data_dir = "somewhere"; }));
    CHECK_FALSE(with([](app::Options& o) { o.settings_screen = true; }));
    // Asked for by hand: also with data and also headless (pictures and tests).
    app::Options asked;
    asked.import_screen = true;
    asked.headless = true;
    CHECK(first_start_wanted(asked, c::DataState::usable, false));
}

TEST_CASE("first start: the options --import-screen and --import-source", "[app][first-start]") {
    const std::vector<std::string_view> args{"--import-screen", "--import-source", "a", "--import-source", "b"};
    const app::ParseResult r = app::parse_options(args);
    REQUIRE(r.error.empty());
    CHECK(r.options.import_screen);
    CHECK(r.options.import_sources == std::vector<std::string>{"a", "b"});
    CHECK(app::usage_text().find("--import-screen") != std::string_view::npos);
}

TEST_CASE("import screen: the first start offers the accessibility switches on its last page", "[app][first-start]") {
    const fs::path root = fx::scratch("screen-access");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    for (const Language language : kLanguages) {
        fs::remove_all(root / "data");
        app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}, language));
        openmoo2::AccessSettings kept;
        int changes = 0;
        app::ImportScreenHost host;
        host.keep_access = [&](const openmoo2::AccessSettings& a) {
            kept = a;
            ++changes;
        };
        app::ImportScreen screen(flow, language, std::move(host));
        flow.search();
        settle(flow, screen);
        CHECK_FALSE(screen.offers_access());
        (void)screen.handle(key(ui::Key::character, '1'));  // not yet: nothing happens
        (void)screen.handle(key(ui::Key::enter));
        settle(flow, screen);
        REQUIRE(screen.offers_access());
        CHECK(changes == 0);
        (void)screen.handle(key(ui::Key::character, '1'));
        (void)screen.handle(click(centre(app::import_layout::access_rect(6))));
        CHECK(changes == 2);
        CHECK(kept.sight == openmoo2::ColourSight::own);
        CHECK(kept.signs);
        CHECK(kept.no_fades);
        CHECK_FALSE(kept.calm);
        // The first line goes round the kinds of colour blindness (#463) and sets the two switches about colours.
        const auto next_kind = [&] { (void)screen.handle(click(centre(app::import_layout::access_rect(0)))); };
        next_kind();
        CHECK(kept.sight == openmoo2::ColourSight::normal);
        CHECK_FALSE(kept.signs);
        next_kind();
        CHECK(kept.sight == openmoo2::ColourSight::red_green);
        CHECK((kept.signs && kept.line_colours && kept.no_fades));
        next_kind();
        CHECK(kept.sight == openmoo2::ColourSight::blue_yellow);
        CHECK((kept.signs && !kept.line_colours));
        (void)screen.handle(key(ui::Key::character, '0'));
        CHECK(kept.sight == openmoo2::ColourSight::none);
        CHECK(kept.signs);
        for (const openmoo2::ColourSightChoice& s : openmoo2::kColourSights) {
            const std::string line =
                language == Language::german
                    ? "0  " + std::string{openmoo2::kColourSightGerman} + ": " + std::string{s.german}
                    : "0  " + std::string{openmoo2::kColourSightEnglish} + ": " + std::string{s.english};
            CHECK(render::plain_text_width(line, 1) <= app::import_layout::access_rect(0).w - 20);
        }
        CHECK(app::import_layout::access_rect(openmoo2::kAccessFlags.size()).y + app::import_layout::kAccessPitch <=
              app::import_layout::kAccessBox.y + app::import_layout::kAccessBox.h);
        // Every label fits its line, and the result's text stays above the switches.
        for (const openmoo2::AccessFlag& f : openmoo2::kAccessFlags) {
            const std::string label{language == Language::german ? f.german : f.english};
            CHECK(render::plain_text_width("9  " + label, 1) <= app::import_layout::access_rect(0).w - 20);
        }
        CHECK(static_cast<int>(screen.detail_lines().size()) <=
              (app::import_layout::kAccessBox.y - 8 - app::import_layout::kPageBox.y - 12) /
                  app::import_layout::kBodyLine);
        picture(screen, "6-access", language);
    }
}

TEST_CASE("import screen: a copy with several languages has a button for the texts of the game (#1565)",
          "[app][first-start][language]") {
    const fs::path root = fx::scratch("screen-texts");
    const c::EditionTable table = fx::fake_table();
    for (const Language language : kLanguages) {
        app::ImportFlow flow(config_for(root, table, {}, language));
        std::vector<openmoo2::DataLanguage> kept;
        app::ImportScreenHost host;
        host.keep_access = [](const openmoo2::AccessSettings&) {};
        host.keep_data_language = [&kept](openmoo2::DataLanguage chosen) { kept.push_back(chosen); };
        using openmoo2::DataLanguage;
        app::FlowSnapshot state;
        state.phase = app::FlowPhase::done;
        state.searching = false;
        state.result.emplace();
        state.result->detection.edition_label = "Retail CD content 1.31 (French box, all text sets)";
        state.result->detection.languages = {"en", "de", "fr", "it", "es"};
        state.result->files = 418;
        state.result->copied = 418;
        state.result->data_dir = root / "data";
        state.languages.there = {DataLanguage::english, DataLanguage::german, DataLanguage::french,
                                 DataLanguage::spanish, DataLanguage::italian};
        state.languages.starts_in = DataLanguage::french;
        const auto text = [](const app::ImportScreen& screen) {
            std::string all;
            for (const std::string& line : screen.detail_lines()) {
                all += line + " ";
            }
            return all;
        };
        flow.set_state_for_test(state);
        {
            app::ImportScreen screen(flow, language, host);
            REQUIRE(has_button(screen, app::ImportButton::texts));
            CHECK(screen.texts_language() == DataLanguage::french);
            CHECK(text(screen).find(language == Language::german ? "auf Französisch" : "in French") !=
                  std::string::npos);
            CHECK(screen.detail_lines().size() <= 14);  // over the accessibility switches
            app::FlowSnapshot english = state;  // the longest page: English is played, and its texts are older ones
            english.languages.starts_in = DataLanguage::english;
            english.classic_warning = c::classic_texts_warning_text(
                language == Language::german ? c::UiLanguage::de : c::UiLanguage::en, "1.30");
            flow.set_state_for_test(english);
            CHECK(app::ImportScreen(flow, language, host).detail_lines().size() <= 14);
            flow.set_state_for_test(state);
            picture(screen, "9-texts-known", language);
            // Every label fits the button.
            std::vector<DataLanguage> seen;
            for (std::size_t k = 0; k < 5; ++k) {
                for (const auto& b : screen.buttons()) {
                    if (b.id == app::ImportButton::texts) {
                        CHECK(render::plain_text_width(b.label, 2) <= b.rect.w - 2 * app::import_layout::kButtonPad);
                    }
                }
                (void)screen.handle(key(ui::Key::character, 't'));
                seen.push_back(screen.texts_language());
            }
            CHECK(seen == std::vector<DataLanguage>{DataLanguage::spanish, DataLanguage::italian, DataLanguage::english,
                                                    DataLanguage::german, DataLanguage::french});
            CHECK(kept.back() == DataLanguage::automatic);  // what the original does is no choice of its own
        }
        // Nobody knows what the copy starts in: the page asks, and any answer is kept as a choice.
        state.languages.known = false;
        flow.set_state_for_test(state);
        {
            app::ImportScreen screen(flow, language, host);
            CHECK(text(screen).find(language == Language::german ? "nicht zu erkennen" : "Nobody can tell") !=
                  std::string::npos);
            picture(screen, "9-texts-asked", language);
            for (int k = 0; k < 5; ++k) {
                (void)screen.handle(click(centre(app::import_layout::button_rect(app::ImportButton::texts))));
            }
            CHECK(kept.back() == DataLanguage::french);
        }
        // A Polish player is told, and gets the same button.
        state.languages.known = true;
        state.languages.polish = true;
        flow.set_state_for_test(state);
        {
            app::ImportScreen screen(flow, language, host);
            CHECK(text(screen).find(language == Language::german ? "Polnisch" : "Polish") != std::string::npos);
            CHECK(has_button(screen, app::ImportButton::texts));
            picture(screen, "9-texts-polish", language);
        }
        // One language only: nothing to choose.
        state.languages = {.there = {DataLanguage::english}};
        flow.set_state_for_test(state);
        const app::ImportScreen screen(flow, language, host);
        CHECK_FALSE(has_button(screen, app::ImportButton::texts));
    }
}

TEST_CASE("import screen: a chosen language that the copy has only in part is given up, and the page says so (#1588)",
          "[app][first-start][language]") {
    using openmoo2::DataLanguage;
    const fs::path root = fx::scratch("screen-in-part");
    // German whole, French without one file every game needs.
    c::EditionTable table;
    table.profiles = {{"fake-a", "Fake edition A", "en"}};
    for (const DataLanguage language : {DataLanguage::german, DataLanguage::french}) {
        const c::LanguageFiles& f = c::language_files(language);
        for (const std::string_view name :
             {f.e_strings, f.fonts, f.h_strings, f.audience, f.others[0], f.others[1], f.others[2]}) {
            if (name == "RSTRING2.LBX") {
                continue;
            }
            const std::string file{name};
            fx::write_file(root / "game" / file, fx::dummy(file));
            table.files.push_back({file, fx::dummy(file).size(), openmoo2::sha256_hex(fx::dummy(file)), 1U});
        }
    }
    for (const Language language : kLanguages) {
        app::FlowConfig config = config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}, language);
        config.data_language = DataLanguage::french;
        app::ImportFlow flow(std::move(config));
        std::vector<DataLanguage> kept;
        app::ImportScreenHost host;
        host.data_language = DataLanguage::french;
        host.keep_data_language = [&kept](DataLanguage chosen) { kept.push_back(chosen); };
        app::ImportScreen screen(flow, language, host);
        flow.search();
        settle(flow, screen);
        (void)screen.handle(key(ui::Key::enter));
        settle(flow, screen);
        REQUIRE(flow.snapshot().phase == app::FlowPhase::done);
        CHECK(kept == std::vector<DataLanguage>{DataLanguage::automatic});
        CHECK(screen.texts_language() == DataLanguage::german);
        CHECK_FALSE(has_button(screen, app::ImportButton::texts));  // nothing to choose
        std::string page;
        for (const std::string& line : screen.detail_lines()) {
            page += line + " ";
        }
        INFO(page);
        CHECK(page.find(language == Language::german ? "Französisch nur zum Teil"
                                                     : "only a part of the texts in French") != std::string::npos);
        (void)screen.tick();
        CHECK(kept.size() == 1);  // told once
    }
}

// Every known edition has a German name, in all the sentences that name it (#2610).
TEST_CASE("import texts: the editions have German names, short enough for the list", "[app][import]") {
    const c::EditionTable& table = c::builtin_edition_table();
    namespace layout = app::import_layout;
    REQUIRE(table.profiles.size() > 10);
    std::set<std::string> names;
    for (const c::EditionProfile& profile : table.profiles) {
        CAPTURE(profile.label);
        const std::string german = c::edition_name(profile.label, c::UiLanguage::de);
        CHECK(german != profile.label);
        CHECK(names.insert(german).second);
        CHECK(c::edition_name(profile.label, c::UiLanguage::en) == profile.label);
        for (const c::Match match : {c::Match::exact, c::Match::close, c::Match::incomplete}) {
            c::SourceCheck s = made_check(match, "C:\\Spiele\\Orion");
            s.detection.edition_label = profile.label;
            s.missing = {"AAAAAAAA.LBX", "BBBBBBBB.LBX", "CCCCCCCC.LBX", "DDDDDDDD.LBX", "EEEEEEEE.LBX"};
            const std::string words = app::describe_entry(s, Language::german);
            CHECK(words.find(german) != std::string::npos);
            CHECK(words.find(profile.label) == std::string::npos);
            CHECK(static_cast<int>(render::plain_wrap(words, layout::kDetail.w - 16, layout::kBodyScale).size()) <=
                  layout::kDetailLines);
            for (const auto l : {c::UiLanguage::en, c::UiLanguage::de}) {
                const Language language = l == c::UiLanguage::de ? Language::german : Language::english;
                const std::string line =
                    app::entry_status(s, language) + " - " + c::short_edition_name(profile.label, l);
                INFO(line);
                CHECK(render::plain_text_width(line, layout::kBodyScale) <= layout::kList.w - 40);  // the room of a row
            }
        }
        // The longer states: repaired or completed by another copy, to be patched, imported before.
        c::SourceCheck repaired = made_check(c::Match::close, "x");
        repaired.detection.edition_label = profile.label;
        c::SourceCheck completed = repaired;
        repaired.detection.damaged = {{"FONTS.LBX", "bad-magic"}};
        completed.detection.damaged = {{"FONTS.LBX", std::string{c::kFileMissing}}};
        c::SourceCheck patched = made_check(c::Match::exact, "x");
        patched.detection.edition_label = profile.label;
        patched.detection.pre_131 = true;
        c::SourceCheck before = patched;
        before.source.kind = c::SourceKind::imported;
        const app::EntryRepair whole{.complete = true, .from = {"C:\\Orion"}};
        const app::EntryUpgrade given{.given = {"en"}, .open = {}};
        for (const auto l : {c::UiLanguage::en, c::UiLanguage::de}) {
            const Language language = l == c::UiLanguage::de ? Language::german : Language::english;
            std::vector<std::string> states{app::entry_status(repaired, language, whole),
                                            app::entry_status(completed, language, whole)};
            if (profile.pre_131) {  // only an older game wants the patch
                states.push_back(app::entry_status(patched, language, {}, given));
                states.push_back(app::entry_status(patched, language));
                states.push_back(app::entry_status(before, language));
            }
            for (const std::string& state : states) {
                INFO(state);
                CHECK(render::plain_text_width(state + " - " + c::short_edition_name(profile.label, l),
                                               layout::kBodyScale) <= layout::kList.w - 40);
            }
            for (const c::SourceCheck& s : {repaired, completed}) {
                const std::string words = app::describe_entry(s, language, whole);
                INFO(words);
                CHECK(static_cast<int>(render::plain_wrap(words, layout::kDetail.w - 16, layout::kBodyScale).size()) <=
                      layout::kDetailLines);
            }
        }
    }
    // Inside a sentence of the importer, too.
    const c::Message note{"note-unplayable", {"Retail CD content 1.1"}, "English"};
    CHECK(c::localized_text(note, c::UiLanguage::de).find("CD aus dem Handel, 1.1") != std::string::npos);
    CHECK(c::short_edition_name("English 1.31 install (also with the community 1.50 patch)", c::UiLanguage::en) ==
          "English 1.31 install");
    CHECK(c::edition_name("a mod (mine)", c::UiLanguage::de) == "a mod (mine)");
}
