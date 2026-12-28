// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The import screen and an older copy of the game (issue #584): it asks for the official 1.31 patch by itself, says
// what will happen, and offers the game imported earlier when only the patch is new. Made-up files only.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <utility>

#include "../content/older_copy_fixture.hpp"
#include "import_pictures.hpp"
#include "openmoo2/app/import_flow.hpp"
#include "openmoo2/app/import_screen.hpp"
#include "openmoo2/app/import_texts.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/render/plain_font.hpp"
#include "openmoo2/ui/settings_pages.hpp"

namespace fs = std::filesystem;
namespace app = openmoo2::app;
namespace c = openmoo2::content;
namespace o = openmoo2::test::older;
namespace ui = openmoo2::ui;
using openmoo2::Language;

namespace {

ui::InputEvent key(ui::Key k, char ch = 0) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    e.character = ch;
    return e;
}

app::FlowConfig config_for(const fs::path& root, const c::EditionTable& table, const std::vector<fs::path>& found,
                           Language language = Language::english) {
    app::FlowConfig cfg;
    cfg.data_dir = root / "data";
    cfg.scratch_dir = root / "scratch";
    cfg.table = &table;
    cfg.language = language;
    cfg.finder = [found] {
        std::vector<c::Candidate> out;
        for (const fs::path& p : found) {
            out.push_back({c::SourceKind::folder, p, "test"});
        }
        return out;
    };
    cfg.drives = [] { return std::vector<c::Candidate>{}; };
    return cfg;
}

// Waits for the flow's worker and lets the screen see the result.
void settle(app::ImportFlow& flow, app::ImportScreen& screen) {
    flow.wait_idle();
    (void)screen.tick();
}

bool shows(const app::ImportScreen& screen, app::ImportButton id, bool enabled = true) {
    return std::ranges::any_of(screen.buttons(), [&](const auto& b) { return b.id == id && b.enabled == enabled; });
}

// The words of the detail box in one line.
std::string words(const app::ImportScreen& screen) {
    std::string out;
    for (const std::string& line : screen.detail_lines()) {
        out += (out.empty() ? "" : " ") + line;
    }
    return out;
}

}  // namespace

TEST_CASE("import screen: a 1.1 copy without the patch is not called ready, and Back leads to the patch (#1799)",
          "[app][first-start][older]") {
    const c::EditionTable table = o::table();
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        const fs::path root = o::scratch(german ? "unplayable-de" : "unplayable-en");
        o::make_folder(root / "Old CD", o::cd_11());
        o::make_zip(root / "patch.zip", o::patch_en());
        app::ImportFlow flow(config_for(root, table, {root / "Old CD"}, language));
        app::ImportScreenHost host;
        app::ImportScreen screen(flow, language, std::move(host));
        flow.search();
        settle(flow, screen);
        flow.start_import();
        settle(flow, screen);
        REQUIRE(flow.snapshot().phase == app::FlowPhase::done);
        CHECK_FALSE(shows(screen, app::ImportButton::start));
        CHECK(shows(screen, app::ImportButton::back));
        CHECK(words(screen).find("--import-screen") != std::string::npos);
        CHECK(words(screen).find("F10") == std::string::npos);  // there is no main menu and no settings
        openmoo2::test::import_picture(screen, "unplayable-done", language);
        (void)screen.handle(key(ui::Key::enter));
        (void)screen.tick();
        REQUIRE(flow.snapshot().phase == app::FlowPhase::choose);
        flow.add_source(root / "patch.zip");
        settle(flow, screen);
        flow.start_import();
        settle(flow, screen);
        REQUIRE(flow.snapshot().phase == app::FlowPhase::done);
        CHECK(shows(screen, app::ImportButton::start));
        CHECK(flow.snapshot().result->detection.english_texts == "1.31");
    }
}

TEST_CASE("import screen: an older copy asks for the patch, and with it becomes 1.31", "[app][first-start][older]") {
    const c::EditionTable table = o::table();
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        const fs::path root = o::scratch(german ? "screen-de" : "screen-en");
        o::make_folder(root / "Old CD", o::cd_11());
        o::make_zip(root / "patch.zip", o::patch_en());
        app::ImportFlow flow(config_for(root, table, {root / "Old CD"}, language));
        std::optional<fs::path> answer;
        app::ImportScreenHost host;
        host.choose_image = [&] { answer = root / "patch.zip"; };
        host.poll_dialog = [&] { return std::exchange(answer, std::nullopt); };
        app::ImportScreen screen(flow, language, std::move(host));
        flow.search();
        settle(flow, screen);
        CHECK(shows(screen, app::ImportButton::patch));
        CHECK(shows(screen, app::ImportButton::import_now));  // it works without the patch too
        CHECK(words(screen).find(german ? "Version 1.1: Daraus lässt sich kein Spiel"
                                        : "version 1.1: no game can be") != std::string::npos);
        CHECK(words(screen).find("Patch 1.31...") != std::string::npos);
        // 1.1 has no language files: its texts are English, not "none".
        CHECK(words(screen).find(german ? "Sprachen der Texte: Englisch." : "texts: English.") != std::string::npos);
        openmoo2::test::import_picture(screen, "older-copy", language);
        // The key of the button opens the dialog; the chosen archive is checked and recognised.
        (void)screen.handle(key(ui::Key::character, 'p'));
        (void)screen.tick();
        settle(flow, screen);
        app::FlowSnapshot s = flow.snapshot();
        REQUIRE(s.entries.size() == 2);
        CHECK(s.selected == 0);
        CHECK(s.upgrade[0].given == std::vector<std::string>{"en"});
        CHECK(app::entry_status(s.entries[0], language, s.repair[0], s.upgrade[0]) ==
              (german ? "bereit, wird Version 1.31" : "ready, becomes version 1.31"));
        CHECK_FALSE(shows(screen, app::ImportButton::patch));
        openmoo2::test::import_picture(screen, "older-copy-and-patch", language);
        flow.select(1);
        (void)screen.tick();
        CHECK(shows(screen, app::ImportButton::import_now, false));  // the patch is no game
        openmoo2::test::import_picture(screen, "patch-chosen", language);
        flow.select(0);
        (void)screen.tick();
        (void)screen.handle(key(ui::Key::enter));
        settle(flow, screen);
        s = flow.snapshot();
        REQUIRE(s.phase == app::FlowPhase::done);
        CHECK(o::archives(root / "data") == o::expected(o::installed_en()));
        CHECK(words(screen).find(german ? "Dein Spiel ist jetzt Version 1.31" : "Your game is now version 1.31") !=
              std::string::npos);
        openmoo2::test::import_picture(screen, "patched-result", language);
    }
}

TEST_CASE("import screen: the game imported earlier takes the patch later", "[app][first-start][older]") {
    const c::EditionTable table = o::table();
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        const fs::path root = o::scratch(german ? "later-de" : "later-en");
        o::make_folder(root / "game", o::cd_130());
        o::make_zip(root / "de.zip", o::patch_de());
        o::make_zip(root / "en.zip", o::patch_en());
        {  // without the patch: as before, with the friendly sentence at the end
            app::ImportFlow flow(config_for(root, table, {root / "game"}, language));
            app::ImportScreen screen(flow, language, {});
            flow.search();
            settle(flow, screen);
            flow.start_import();
            settle(flow, screen);
            REQUIRE(flow.snapshot().phase == app::FlowPhase::done);
            CHECK(words(screen).find(german ? "Hast du den offiziellen 1.31-Patch" : "if you have the official 1.31") !=
                  std::string::npos);
            CHECK(words(screen).find("(F10)") != std::string::npos);
            // The page as the menu behind F10 names it (#1527).
            const std::string settings_page{
                openmoo2::ui::settings_page_info(openmoo2::ui::SettingsPage::interface_page).title.in(language)};
            CHECK(words(screen).find('"' + settings_page + '"') != std::string::npos);
            // It fits above the accessibility switches of the first start, also with the longest real names.
            app::FlowSnapshot s = flow.snapshot();
            s.result->data_dir = "C:\\Users\\Somebody\\AppData\\Roaming\\OpenMOO2\\data";
            const std::string name = "Retail CD content 1.30 (German box, all text sets)";
            s.result->detection.edition_label = name;
            for (c::Message& m : s.result->note_messages) {
                if (m.key == "note-pre131-eg") {
                    m.args = {name, "54", "0",
                              "ANTARMSG.LBX, BILLTEX2.LBX, BILLTEXT.LBX, COLSYSDI.LBX, COUNCMSG.LBX, DIPLOMSF.LBX, "
                              "DIPLOMSI.LBX, DIPLOMSS.LBX"};
                }
            }
            const std::string page = app::describe_result(s, language);
            INFO(page);
            CHECK(openmoo2::render::plain_wrap(page, app::import_layout::kDetail.w - 16, 1).size() <= 13);
            openmoo2::test::import_picture(screen, "older-result", language);
        }
        fs::remove_all(root / "game");
        app::ImportFlow flow(config_for(root, table, {}, language));
        app::ImportScreen screen(flow, language, {});
        flow.search();
        settle(flow, screen);
        app::FlowSnapshot s = flow.snapshot();
        REQUIRE(s.entries.size() == 1);
        CHECK(s.entries[0].source.kind == c::SourceKind::imported);
        CHECK_FALSE(flow.can_import());  // it is there already
        CHECK(shows(screen, app::ImportButton::import_now, false));
        CHECK(shows(screen, app::ImportButton::patch));
        openmoo2::test::import_picture(screen, "imported-earlier", language);
        flow.add_source(root / "de.zip");
        settle(flow, screen);
        CHECK(flow.can_import());
        CHECK(shows(screen, app::ImportButton::patch));  // the English texts have a patch of their own
        flow.add_source(root / "en.zip");
        settle(flow, screen);
        CHECK_FALSE(shows(screen, app::ImportButton::patch));
        flow.start_import();
        settle(flow, screen);
        s = flow.snapshot();
        REQUIRE(s.phase == app::FlowPhase::done);
        CHECK(s.result->detection.edition_id == "cd-1.30-patched-en-de");
        CHECK(o::archives(root / "data") ==
              o::expected(o::laid_over(o::laid_over(o::cd_130(), o::patch_en()), o::patch_de())));
        // It is 1.31 with both patches: nothing is offered any more.
        app::ImportFlow last(config_for(root, table, {}, language));
        last.search();
        last.wait_idle();
        const std::vector<c::SourceCheck> entries = last.snapshot().entries;
        CHECK(std::ranges::all_of(entries, [](const c::SourceCheck& e) { return e.wanted_patches.empty(); }));
        CHECK_FALSE(last.can_import());
    }
}

TEST_CASE("import flow: a patch selects the copy it is for", "[app][first-start][older]") {
    const c::EditionTable table = o::table();
    const fs::path root = o::scratch("select");
    o::make_folder(root / "new", o::installed_en());
    o::make_folder(root / "old", o::cd_11());
    o::make_zip(root / "en.zip", o::patch_en());
    app::ImportFlow flow(config_for(root, table, {root / "new", root / "old"}));
    flow.search();
    flow.wait_idle();
    CHECK(flow.snapshot().selected == 0);
    flow.add_source(root / "en.zip");
    flow.wait_idle();
    CHECK(flow.snapshot().selected == 1);  // the first copy has all of the patch already
}

TEST_CASE("import flow: a failed patch import leaves the earlier game and says so", "[app][first-start][older]") {
    const c::EditionTable table = o::table();
    const fs::path root = o::scratch("fails");
    o::make_folder(root / "game", o::cd_11());
    o::make_zip(root / "en.zip", o::patch_en());
    (void)c::import_data({.source = root / "game", .data_dir = root / "data"}, table);
    const auto before = o::archives(root / "data");
    app::FlowConfig cfg = config_for(root, table, {});
    cfg.simulated_free_bytes = 10;
    app::ImportFlow flow(cfg);
    flow.search();
    flow.add_source(root / "en.zip");
    flow.wait_idle();
    flow.start_import();
    flow.wait_idle();
    const app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.phase == app::FlowPhase::failed);
    CHECK(s.earlier_whole);
    CHECK(o::archives(root / "data") == before);
    CHECK(app::describe_failure(s, Language::english).find("still works") != std::string::npos);
    CHECK(app::describe_failure(s, Language::german).find("läuft weiter") != std::string::npos);
}

TEST_CASE("import screen: the words about older copies and patches fit their boxes", "[app][first-start][older]") {
    namespace layout = app::import_layout;
    const std::string path =
        "C:\\Users\\Somebody With A Long Name\\Games\\Some Store Library\\" + std::string(120, 'x');
    for (const Language language : {Language::english, Language::german}) {
        const app::ImportLabels& t = app::import_labels(language);
        CHECK(openmoo2::render::plain_text_width(t.add_patch, 2) <=
              layout::button_rect(app::ImportButton::patch).w - 2 * layout::kButtonPad);
        const auto fits = [&](const c::SourceCheck& check, const app::EntryUpgrade& up) {
            const std::string text = app::describe_entry(check, language, {}, up);
            INFO(text);
            CHECK(openmoo2::render::plain_wrap(text, layout::kDetail.w - 16, layout::kBodyScale).size() <=
                  static_cast<std::size_t>(layout::kDetailLines));
            CHECK(text.find("http") == std::string::npos);  // no address of a patch anywhere
            CHECK(text.find("www") == std::string::npos);
        };
        c::SourceCheck old;
        old.readable = true;
        old.label = path;
        old.detection.match = c::Match::close;
        old.detection.edition_id = "cd-1.30";
        old.detection.edition_label = "Retail CD content 1.30 (German box, all text sets)";
        old.detection.english_texts = "1.30";
        old.detection.pre_131 = true;
        old.detection.languages = {"en", "de", "fr", "it", "es"};
        old.detection.community_patch = "1.50";
        for (const c::SourceKind kind : {c::SourceKind::folder, c::SourceKind::imported}) {
            old.source = {kind, path, "test"};
            fits(old, {});
            fits(old, {.given = {}, .open = {"en", "de"}});
            fits(old, {.given = {"en"}, .open = {"de"}});
            fits(old, {.given = {"en", "de"}, .open = {}});
        }
        c::SourceCheck patch;
        patch.readable = true;
        patch.label = path;
        patch.source = {c::SourceKind::patch_archive, path, "test"};
        fits(patch, {});
        patch.patches = {{"patch-1.31-en", "Official 1.31 patch, English (LBX files)", "en", {}}};
        fits(patch, {});
        for (int i = 0; i < 13; ++i) {
            patch.patches[0].wrong.push_back("FILE" + std::to_string(i) + "XX.LBX");
        }
        fits(patch, {});
        CHECK(app::describe_entry(patch, language).find("FILE0XX.LBX") != std::string::npos);
    }
}
