// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of damaged copies, the importer's sentences in German, stopping a check and the single extraction of a disc
// image
// (#292). Synthetic copies and a made-up edition table; nothing needs the player's game data.
#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "first_start_fixture.hpp"
#include "import_pictures.hpp"
#include "openmoo2/app/errand.hpp"
#include "openmoo2/app/first_start.hpp"
#include "openmoo2/app/import_flow.hpp"
#include "openmoo2/app/import_screen.hpp"
#include "openmoo2/app/import_texts.hpp"
#include "openmoo2/app/reimport.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/message_text.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/render/plain_font.hpp"

namespace fs = std::filesystem;
namespace app = openmoo2::app;
namespace c = openmoo2::content;
namespace fx = openmoo2::test::first_start;
namespace ui = openmoo2::ui;
using openmoo2::Language;

namespace {

const std::string kHeader("\0\0\xAD\xFE\0\0\0\0\x0C\0\0\0", 12);  // a valid LBX without entries

// File `i` of a made-up copy with 20 files, and its content.
std::string big_name(int i) {
    return std::format("A{:02}.LBX", i);
}
std::string big_content(int i, const std::string& variant = "good") {
    return kHeader + "dummy " + big_name(i) + " " + variant + std::string(200, 'x');
}

// 20 files: one missing, one cut off or different still leaves a "close" match.
c::EditionTable big_table() {
    c::EditionTable t;
    t.profiles = {{"fake-big", "Fake big edition", "en"}};
    for (int i = 1; i <= 20; ++i) {
        t.files.push_back({big_name(i), big_content(i).size(), openmoo2::sha256_hex(big_content(i)), 1U});
    }
    return t;
}

// Writes the whole copy.
void make_big(const fs::path& dir) {
    for (int i = 1; i <= 20; ++i) {
        fx::write_file(dir / big_name(i), big_content(i));
    }
}

// An archive whose table says it is 5000 bytes long, in a file of 40 bytes: a cut-off download.
void write_cut(const fs::path& file) {
    std::string cut("\x03\0\xAD\xFE\0\0\0\0\x18\0\0\0\x1C\0\0\0\x20\0\0\0\x88\x13\0\0", 24);
    cut += std::string(16, 'c');
    fx::write_file(file, cut);
}

// The whole file.
std::string read_all(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// Configuration of the start flow inside a scratch root.
app::FlowConfig config_for(const fs::path& root, const c::EditionTable& table, Language language = Language::english) {
    app::FlowConfig cfg;
    cfg.data_dir = root / "data";
    cfg.scratch_dir = root / "scratch";
    cfg.table = &table;
    cfg.language = language;
    cfg.finder = [] { return std::vector<c::Candidate>{}; };
    cfg.drives = [] { return std::vector<c::Candidate>{}; };
    fs::create_directories(cfg.scratch_dir);
    return cfg;
}

// A key press.
ui::InputEvent key_down(ui::Key k) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    return e;
}

// Runs the import and returns the error it threw.
c::ImportError import_error(const c::ImportOptions& io, const c::EditionTable& table) {
    try {
        (void)c::import_data(io, table);
    } catch (const c::ImportError& e) {
        return e;
    }
    throw std::runtime_error("the import did not fail");
}

}  // namespace

TEST_CASE("damage: a cut-off archive is broken, an unknown one is only a different version", "[content][damage]") {
    const fs::path root = fx::scratch("damage-detect");
    const c::EditionTable table = big_table();
    make_big(root / "cut");
    write_cut(root / "cut" / "A05.LBX");
    const c::Detection d = c::detect(root / "cut", table);
    CHECK(d.match == c::Match::close);
    CHECK(d.importable());  // the edition is recognised ...
    REQUIRE(d.damaged.size() == 1);
    CHECK_FALSE(d.intact());  // ... but one file is broken
    CHECK(d.damaged[0].name == "A05.LBX");
    CHECK(d.damaged[0].code == "offset-beyond-file");
    CHECK(d.damaged[0].message.find("5000") != std::string::npos);

    make_big(root / "other");
    fx::write_file(root / "other" / "A05.LBX", big_content(5, "patched"));  // sound archive, unknown hash
    const c::Detection other = c::detect(root / "other", table);
    CHECK(other.damaged.empty());
    CHECK(other.intact());
    CHECK(other.match == c::Match::close);

    const c::SourceCheck bad = c::check_source({c::SourceKind::folder, root / "cut", "test"}, table);
    CHECK(bad.readable);
    CHECK_FALSE(bad.importable());
    CHECK(bad.damaged());
    const c::SourceCheck diff = c::check_source({c::SourceKind::folder, root / "other", "test"}, table);
    CHECK(diff.importable());
    CHECK_FALSE(diff.damaged());

    // Damage in a file the edition does not use is not "damage of the copy".
    make_big(root / "extra");
    fx::write_file(root / "extra" / "MODDED.LBX", "not an archive at all");
    const c::Detection extra = c::detect(root / "extra", table);
    CHECK(extra.damaged.empty());
    CHECK(extra.importable());
}

TEST_CASE("damage: the import from the broken copy alone is refused, a second source repairs it", "[content][damage]") {
    const fs::path root = fx::scratch("damage-import");
    const c::EditionTable table = big_table();
    make_big(root / "cut");
    write_cut(root / "cut" / "A05.LBX");
    make_big(root / "good");

    c::ImportOptions alone;
    alone.source = root / "cut";
    alone.data_dir = root / "data";
    const c::ImportError refused = import_error(alone, table);
    CHECK(refused.code() == "damaged-files");
    CHECK(std::string(refused.what()).find("A05.LBX") != std::string::npos);
    CHECK(std::string(refused.what()).find("--source") != std::string::npos);  // says what helps
    CHECK_FALSE(fs::exists(root / "data" / "import-manifest.json"));
    // The same sentence in German, with the same values.
    const std::string german = c::localized_text(refused.message(), c::UiLanguage::de);
    CHECK(german.find("A05.LBX") != std::string::npos);
    CHECK(german.find("beschädigt") != std::string::npos);
    CHECK(german != refused.what());

    // A second source whose file is damaged too, or is a sound archive nobody knows, does not help.
    make_big(root / "also-cut");
    write_cut(root / "also-cut" / "A05.LBX");
    make_big(root / "unknown");
    fx::write_file(root / "unknown" / "A05.LBX", big_content(5, "mystery"));
    for (const char* donor : {"also-cut", "unknown"}) {
        c::ImportOptions options = alone;
        options.text_sources = {root / donor};
        INFO(donor);
        CHECK(import_error(options, table).code() == "damaged-files");
    }

    c::ImportOptions repaired = alone;
    repaired.text_sources = {root / "good"};
    const c::ImportResult r = c::import_data(repaired, table);
    REQUIRE(r.damaged_replaced.size() == 1);
    CHECK(r.damaged_replaced[0] == "A05.LBX");
    CHECK(r.files == 20);
    CHECK(read_all(root / "data" / "A05.LBX") == big_content(5));  // the good file, not the cut one
    CHECK(read_all(root / "data" / "A06.LBX") == big_content(6));
    bool noted = false;
    for (const c::Message& m : r.note_messages) {
        noted = noted || m.key == "note-damaged-taken";
    }
    CHECK(noted);
    CHECK(r.notes.size() == r.note_messages.size());
    for (const c::Message& m : r.note_messages) {
        CHECK(c::localized_text(m, c::UiLanguage::de).find("{") == std::string::npos);
    }
    // The copy itself was only read.
    CHECK(fs::file_size(root / "cut" / "A05.LBX") == 40);

    // Whoever allows it gets the broken file as it is, with a note.
    fs::remove_all(root / "data");
    c::ImportOptions force = alone;
    force.allow_unknown = true;
    const c::ImportResult f = c::import_data(force, table);
    CHECK(f.files == 20);
    CHECK(fs::file_size(root / "data" / "A05.LBX") == 40);
}

TEST_CASE("damage: a broken file the edition does not use is left out", "[content][damage]") {
    const fs::path root = fx::scratch("damage-extra");
    const c::EditionTable table = big_table();
    make_big(root / "game");
    fx::write_file(root / "game" / "MODDED.LBX", "not an archive at all");
    c::ImportOptions io;
    io.source = root / "game";
    io.data_dir = root / "data";
    const c::ImportResult r = c::import_data(io, table);
    CHECK(r.files == 20);
    CHECK_FALSE(fs::exists(root / "data" / "MODDED.LBX"));
    bool noted = false;
    for (const c::Message& m : r.note_messages) {
        noted = noted || m.key == "note-damaged-skipped";
    }
    CHECK(noted);
}

TEST_CASE("damage: the flow shows the copy as broken, takes the good file from the second copy", "[app][damage]") {
    const fs::path root = fx::scratch("damage-flow");
    const c::EditionTable table = big_table();
    make_big(root / "cut");
    write_cut(root / "cut" / "A05.LBX");
    make_big(root / "good");
    app::ImportFlow flow(config_for(root, table));
    flow.add_source(root / "cut");
    flow.wait_idle();
    app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.entries.size() == 1);
    CHECK(s.entries[0].damaged());
    CHECK_FALSE(s.ready(0));
    CHECK_FALSE(flow.can_import());
    CHECK(app::entry_status(s.entries[0], Language::english, s.repair[0]) == "damaged");
    CHECK(app::entry_status(s.entries[0], Language::german, s.repair[0]) == "beschädigt");
    CHECK(app::entry_tone(s.entries[0], s.repair[0]) == app::Tone::bad);
    const std::string words = app::describe_entry(s.entries[0], Language::english, s.repair[0]);
    CHECK(words.find("A05.LBX") != std::string::npos);
    CHECK(words.find("cannot be imported on its own") != std::string::npos);
    CHECK(app::describe_entry(s.entries[0], Language::german, s.repair[0]).find("zweite Quelle") != std::string::npos);
    flow.start_import();
    CHECK(flow.snapshot().notice == app::FlowNotice::nothing_to_import);

    flow.add_source(root / "good");
    flow.wait_idle();
    s = flow.snapshot();
    REQUIRE(s.entries.size() == 2);
    CHECK(s.repair[0].complete);
    REQUIRE(s.repair[0].from.size() == 1);
    CHECK(s.repair[0].from[0] == c::to_utf8(root / "good"));
    CHECK(s.ready(0));
    CHECK(app::entry_tone(s.entries[0], s.repair[0]) == app::Tone::caution);
    CHECK(app::describe_entry(s.entries[0], Language::english, s.repair[0]).find("takes it from there") !=
          std::string::npos);
    flow.select(0);
    REQUIRE(flow.can_import());
    flow.start_import();
    flow.wait_idle();
    s = flow.snapshot();
    REQUIRE(s.phase == app::FlowPhase::done);
    CHECK(read_all(root / "data" / "A05.LBX") == big_content(5));
    CHECK(app::describe_result(s, Language::german).find("A05.LBX") != std::string::npos);
}

TEST_CASE("damage: a stop while the second source is read is a stop, no damage (#1309)", "[content][damage]") {
    const fs::path root = fx::scratch("damage-stop");
    const c::EditionTable table = big_table();
    make_big(root / "cut");
    write_cut(root / "cut" / "A05.LBX");
    std::vector<openmoo2::test::DiscFile> on_disc;
    for (int i = 1; i <= 20; ++i) {
        on_disc.push_back({big_name(i), openmoo2::test::bytes_of(big_content(i))});
    }
    openmoo2::test::write_bytes(root / "good.iso", openmoo2::test::build_iso(on_disc));
    c::ImportOptions io;
    io.source = root / "cut";
    io.text_sources = {root / "good.iso"};
    io.data_dir = root / "data";
    io.scratch_dir = root / "scratch";
    c::ImportOptions stopped = io;
    stopped.progress = [](std::string_view stage, std::size_t, std::size_t) {
        if (stage == "extract") {
            throw c::ImportError("cancelled", "stopped", "cancelled");
        }
    };
    CHECK(import_error(stopped, table).code() == "cancelled");
    CHECK(c::import_data(io, table).damaged_replaced == std::vector<std::string>{"A05.LBX"});
}

TEST_CASE("missing: a copy without a few files is ready, and the screen and the result say what is missing (#1305)",
          "[content][app][damage]") {
    const fs::path root = fx::scratch("missing-few");
    const c::EditionTable table = big_table();
    make_big(root / "game");
    fs::remove(root / "game" / "A05.LBX");
    const c::SourceCheck check = c::check_source({c::SourceKind::folder, root / "game", "test"}, table);
    REQUIRE(check.importable());
    REQUIRE(check.detection.match == c::Match::close);
    CHECK(app::describe_entry(check, Language::english).find("Missing files: 1 (A05.LBX)") != std::string::npos);
    CHECK(app::describe_entry(check, Language::german).find("Fehlende Dateien: 1 (A05.LBX)") != std::string::npos);
    const auto noted = [](const c::ImportResult& r) {
        return std::ranges::count(r.note_messages, std::string{"note-files-missing-one"}, &c::Message::key);
    };
    c::ImportOptions io;
    io.source = root / "game";
    io.data_dir = root / "data";
    CHECK(noted(c::import_data(io, table)) == 1);
    make_big(root / "whole");
    io.source = root / "whole";
    CHECK(noted(c::import_data(io, table)) == 0);
}

TEST_CASE("missing: a copy without a file nobody can play without is refused, a second copy gives it (#1442)",
          "[content][app][damage]") {
    const fs::path root = fx::scratch("missing-needed");
    c::EditionTable table = big_table();
    const std::string needed{c::needed_files().front()};
    table.files.push_back({needed, big_content(30).size(), openmoo2::sha256_hex(big_content(30)), 1U});
    make_big(root / "game");  // without the needed file
    const c::SourceCheck check = c::check_source({c::SourceKind::folder, root / "game", "test"}, table);
    REQUIRE(check.detection.match == c::Match::close);
    CHECK_FALSE(check.importable());
    REQUIRE(check.damaged());
    CHECK(app::entry_status(check, Language::english) == "needed files are missing");
    CHECK(app::entry_status(check, Language::german) == "nötige Dateien fehlen");
    CHECK(app::entry_tone(check) == app::Tone::bad);
    CHECK(app::describe_entry(check, Language::english).find("the game does not run: " + needed) != std::string::npos);
    CHECK(app::describe_entry(check, Language::german).find("das Spiel nicht läuft: " + needed) != std::string::npos);
    CHECK(app::describe_entry(check, Language::english).find("damaged") == std::string::npos);
    c::ImportOptions io;
    io.source = root / "game";
    io.data_dir = root / "data";
    const c::ImportError refused = import_error(io, table);
    CHECK(refused.code() == "damaged-files");
    CHECK(refused.message().key == "needed-files-missing-one");
    CHECK_FALSE(fs::exists(root / "data" / "A01.LBX"));
    // With a second copy that has it both the screen and the import go on.
    fx::write_file(root / "other" / needed, big_content(30));
    io.text_sources = {root / "other"};
    const c::ImportResult done = c::import_data(io, table);
    CHECK(done.damaged_replaced == std::vector<std::string>{needed});
    CHECK(std::ranges::count(done.note_messages, std::string{"note-missing-taken"}, &c::Message::key) == 1);
    CHECK(read_all(root / "data" / needed) == big_content(30));
    // An imported game that has lost it opens the import screen again, and that says why.
    for (const std::string_view name : c::needed_files()) {
        fx::write_file(root / "data" / std::string{name}, kHeader);
    }
    CHECK(c::data_state(root / "data") == c::DataState::usable);
    fs::remove(root / "data" / needed);
    CHECK(c::data_state(root / "data") == c::DataState::incomplete);
    CHECK(c::needed_files_missing(c::DataFiles(root / "data")) == std::vector<std::string>{needed});
    app::Options plain;
    CHECK(app::first_start_wanted(plain, c::DataState::incomplete, false));
    CHECK(app::needed_files_text({needed}, Language::english, true).find(needed) != std::string::npos);
    CHECK(app::needed_files_text({needed}, Language::german, true).find(needed) != std::string::npos);
}

TEST_CASE("missing: a game imported before starts without a file that is read late or by one race only (#1442)",
          "[content][app][damage]") {
    const fs::path data = fx::scratch("missing-late") / "data";
    std::vector<std::string> all{c::needed_files().begin(), c::needed_files().end()};
    for (const char* late : {"SR_R5_SC.LBX", "COUNCIL.LBX", "DIPLOMSE.LBX", "COMBAT.LBX", "DESIGN.LBX"}) {
        all.emplace_back(late);
    }
    for (const std::string& name : all) {
        fx::write_file(data / name, kHeader);
    }
    REQUIRE(c::data_state(data, false) == c::DataState::usable);
    for (const char* late : {"SR_R5_SC.LBX", "COUNCIL.LBX", "DIPLOMSE.LBX", "COMBAT.LBX", "DESIGN.LBX"}) {
        INFO(late);
        fs::remove(data / late);
        CHECK(c::data_state(data, false) == c::DataState::usable);
        fx::write_file(data / late, kHeader);
    }
    fs::remove(data / "MAINMENU.LBX");
    CHECK(c::data_state(data, false) == c::DataState::incomplete);
    // What the player reads instead.
    const auto told = [](const std::set<std::string_view>& gone, Language language) {
        return app::late_files_text(c::late_files_missing([&gone](std::string_view n) { return !gone.contains(n); },
                                                          openmoo2::DataLanguage::german),
                                    language);
    };
    CHECK(told({}, Language::english).empty());
    CHECK(told({"MAINMENU.LBX"}, Language::english).empty());
    // The files of other languages are "there" in this set, so it is German data.
    CHECK(told({"COUNCIL.LBX"}, Language::english) ==
          "The game works, but files are missing: COUNCIL.LBX. This will not work: the council (the turn in which it "
          "meets does not go on).");
    CHECK(told({"SR_R5_SC.LBX", "DIPLOMSG.LBX"}, Language::german) ==
          "Das Spiel geht, aber es fehlen Dateien: SR_R5_SC.LBX, DIPLOMSG.LBX. Das wird nicht gehen: bei manchen "
          "Völkern die Bilder zur Forschung (in Classic öffnet sich dann auch die Wahl eines Forschungsgebiets nicht "
          "von selbst); Gespräche mit anderen Reichen.");
}

TEST_CASE("missing: data of version 1.1 or 1.2 without the patch cannot be played and say so (#1799)",
          "[content][app][damage]") {
    const fs::path data = fx::scratch("older") / "data";
    // All needed files but those that came with version 1.3.
    const std::set<std::string_view> later{"ESTRINGS.LBX", "HESTRNGS.LBX", "KENTEXT1.LBX", "JIMTEXT2.LBX",
                                           "RSTRING0.LBX", "BILLTEX2.LBX", "PATCH13.LBX"};
    for (const std::string_view name : c::needed_files()) {
        if (!later.contains(name)) {
            fx::write_file(data / std::string{name}, kHeader);
        }
    }
    CHECK(c::older_than_playable(c::DataFiles(data)));
    // A folder that no import made gets no import screen: nothing could be imported into it.
    CHECK(c::data_state(data, false) == c::DataState::usable);
    fx::write_file(data / "import-manifest.json", kHeader);
    CHECK(c::data_state(data, false) == c::DataState::outdated);
    CHECK(app::first_start_wanted(app::Options{}, c::DataState::outdated, false));
    // One of the later files, and it is another case: a copy that lacks files.
    fx::write_file(data / "ESTRINGS.LBX", kHeader);
    CHECK_FALSE(c::older_than_playable(c::DataFiles(data)));
    CHECK(c::data_state(data, false) == c::DataState::incomplete);
    // A small folder of files is no game, so it is not called an old one.
    const fs::path small = fx::scratch("older-small") / "data";
    fx::write_file(small / "FONTS.LBX", kHeader);
    CHECK_FALSE(c::older_than_playable(c::DataFiles(small)));
    for (const Language language : {Language::english, Language::german}) {
        for (const bool here : {true, false}) {
            const std::string text = app::outdated_data_text(language, here);
            CHECK(text.find("1.31") != std::string::npos);
            CHECK(text.find("1.1") != std::string::npos);
            CHECK(text.find(language == Language::german ? "englische" : "English") != std::string::npos);
        }
        // An installed game that the settings or --data name: no word of an earlier import, the way is an empty folder.
        const char* empty = language == Language::german ? "leeren" : "empty folder";
        for (const bool here : {true, false}) {
            const std::string text = app::outdated_data_text(language, here, app::OldData::named_folder, "D:/old");
            CHECK(text.find(empty) != std::string::npos);
            CHECK(text.find(language == Language::german ? "importiertes Spiel" : "imported game") ==
                  std::string::npos);
        }
        CHECK(app::outdated_data_text(language, false, app::OldData::settings_folder, "D:/old").find("data_dir") !=
              std::string::npos);
        CHECK(app::outdated_data_text(language, false, app::OldData::named_folder, "D:/old").find("--data") !=
              std::string::npos);
    }
}

TEST_CASE("missing: which files are needed depends on the version and the language of the copy (#1442)",
          "[content][damage]") {
    std::set<std::string, std::less<>> have;
    const auto missing = [&have] {
        const auto there = [&have](std::string_view name) { return have.contains(name); };
        const auto language = c::language_of_data(there, openmoo2::DataLanguage::automatic, {}, "").language;
        return c::needed_files_missing(there, language);
    };
    for (const std::string_view name : c::needed_files()) {
        have.emplace(name);
    }
    CHECK(missing().empty());  // English
    using Names = std::vector<std::string>;
    have.erase("EVENTMSE.LBX");
    CHECK(missing() == Names{"EVENTMSE.LBX"});
    // German: its own files instead.
    for (const char* name : {"ESTRGERM.LBX", "HGSTRNGS.LBX", "RSTRING1.LBX", "HERODATG.LBX"}) {
        have.emplace(name);
    }
    CHECK(missing() == Names{"EVENTMSG.LBX"});
    have.emplace("EVENTMSG.LBX");
    have.emplace("EVENTMSE.LBX");
    CHECK(missing().empty());
    have.emplace("FONTSG.LBX");
    have.erase("ESTRGERM.LBX");
    CHECK(missing() == Names{"ESTRGERM.LBX"});  // else the German game would go on in English
    // A version before 1.3 has none of the later files; one of them alone shows a newer game with a gap.
    for (const char* name : {"FONTSG.LBX", "HGSTRNGS.LBX", "ESTRINGS.LBX", "HESTRNGS.LBX", "KENTEXT1.LBX",
                             "JIMTEXT2.LBX", "RSTRING0.LBX", "PATCH13.LBX"}) {
        have.erase(name);
    }
    CHECK(missing().empty());
    have.emplace("PATCH13.LBX");
    CHECK(missing().size() == 5);
}

TEST_CASE("german: every sentence the importer writes has a German form with its values", "[content][german]") {
    // key, values -> the German text holds every value and no unfilled "{n}".
    struct Case {
        const char* key;
        std::vector<std::string> args;
    };
    const std::vector<Case> cases = {
        {"open-read", {"P1"}},
        {"read-error", {"P1", "77"}},
        {"folder-unreadable", {"P1", "why"}},
        {"size-unknown", {"P1", "why"}},
        {"case-clash", {"P1", "P2"}},
        {"no-lbx-in", {"P1"}},
        {"cannot-write", {"P1"}},
        {"cannot-remove", {"P1", "why"}},
        {"cannot-rename", {"P1", "P2", "why"}},
        {"cannot-create", {"P1"}},
        {"write-error", {"P1", "77"}},
        {"write-error-short", {"P1"}},
        {"no-manifest", {"P1", "P2"}},
        {"data-folder-busy", {"P1"}},
        {"bad-manifest-entry", {"P1", "line"}},
        {"bad-manifest", {"P1"}},
        {"unknown-edition", {"P1", "ed", "1", "2", "3", "4", "close"}},
        {"patch-only-source", {"P1", "label"}},
        {"target-inside-source", {"P1", "P2"}},
        {"target-not-ours", {"P1", "A.EXE"}},
        {"cannot-create-data", {"P1", "why"}},
        {"copy-differs", {"P1", "P2", "h1", "h2"}},
        {"not-enough-space", {"A.LBX", "40", "3", "P1"}},
        {"source-is-file", {"P1"}},
        {"folder-missing", {"P1"}},
        {"no-lbx-found", {"P1"}},
        {"disc-error", {"detail", "bad_sector"}},
        {"archive-error", {"detail", "bad_sector"}},
        {"archive-bad-name", {"P1", "entry"}},
        {"archive-nothing-needed", {"P1"}},
        {"archive-no-lbx", {"P1", "9"}},
        {"cannot-create-scratch", {"P1", "why"}},
        {"image-nothing-needed", {"P1"}},
        {"image-no-lbx", {"P1", "VOL", "9"}},
        {"image-bad-name", {"P1", "name"}},
        {"cancelled", {}},
        {"damaged-files", {"P1", "2", "A.LBX, B.LBX"}},
        {"needed-files-missing", {"P1", "2", "A.LBX, B.LBX"}},
        {"note-missing-taken", {"A.LBX", "P1", "P2"}},
        {"note-source-no-texts", {"P1", "A.LBX"}},
        {"note-german-old", {"A.LBX"}},
        {"note-pre131", {"cd-1.30", "54", "0", ""}},
        {"note-pre131-eg", {"cd-1.30", "54", "0", "A.LBX, B.LBX"}},
        {"note-damaged-taken", {"A.LBX", "P1", "P2"}},
        {"note-damaged-skipped", {"A.LBX"}},
        {"note-leftover-stays", {"P1"}},
        {"note-files-missing", {"5", "A.LBX, B.LBX"}},
        {"note-damaged-kept", {"A.LBX"}},
        // One file has sentences of its own; they need no number.
        {"damaged-files-one", {"P1", "", "A.LBX"}},
        {"needed-files-missing-one", {"P1", "", "A.LBX"}},
        {"note-files-missing-one", {"", "A.LBX"}},
        {"en-texts-ok-from-one", {"", "P1"}},
        {"note-patched", {"old edition", "the patch", "27"}},
        {"note-patched-other-texts", {}},
        {"note-patched-english-old", {}},
        {"note-patch-changed", {"P1", "the patch", "A.LBX, B.LBX"}},
        {"note-patch-unknown", {"P1"}},
        {"note-patch-unfit", {"the patch", "old edition"}},
        {"en-texts-ok", {}},
        {"en-texts-ok-from", {"3", "P1"}},
        {"en-texts-missing-patch", {"1.30", "A.LBX"}},
        {"en-texts-missing", {"1.30", "A.LBX"}},
    };
    for (const Case& k : cases) {
        INFO(k.key);
        c::Message m{k.key, k.args, "English text of the sentence"};
        const std::string german = c::localized_text(m, c::UiLanguage::de);
        CHECK(german != m.text);
        CHECK(german.find('{') == std::string::npos);
        CHECK(german.find("(en)") == std::string::npos);
        for (const std::string& a : k.args) {
            CHECK(german.find(a) != std::string::npos);
        }
        CHECK(c::localized_text(m, c::UiLanguage::en) == m.text);
    }
    // The switch of the command line is no word of a page (#2605).
    const auto english = [](const std::string& text) { return c::localized_text({"", {}, text}, c::UiLanguage::en); };
    CHECK(english("add the patch as another --source to get them") == "add the patch as another source to get them");
    CHECK(english("add an install with another --source to get them") ==
          "add an install as another source to get them");
    CHECK(english("add a second source that has it with --source") == "add a second source that has it");
    // A nested sentence ("could not use X: <reason>") comes in the same language.
    c::Message inner{"folder-missing", {"P9"}, "source folder 'P9' does not exist"};
    c::Message outer{"note-source-unusable", {"P1"}, "could not use 'P1' for the English texts: ...", {inner}};
    const std::string both = c::localized_text(outer, c::UiLanguage::de);
    CHECK(both.find("P1") != std::string::npos);
    CHECK(both.find("existiert nicht") != std::string::npos);
    // A key nobody knows gives the English text rather than nothing.
    CHECK(c::localized_text({"no-such-key", {}, "plain English"}, c::UiLanguage::de) == "plain English");
    CHECK(c::localized_text({"", {}, "plain English"}, c::UiLanguage::de) == "plain English");
}

TEST_CASE("german: the errors the screen shows come from the importer in German", "[app][german]") {
    const fs::path root = fx::scratch("german-errors");
    const c::EditionTable table = fx::fake_table();
    fx::write_file(root / "empty" / "readme.txt", "x");
    fx::write_file(root / "a.iso", "this is no disc image at all");
    app::ImportFlow flow(config_for(root, table, Language::german));
    flow.add_source(root / "empty");
    flow.add_source(root / "missing");
    flow.add_source(root / "a.iso");
    flow.wait_idle();
    const app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.entries.size() == 3);
    for (const c::SourceCheck& e : s.entries) {
        REQUIRE_FALSE(e.readable);
        INFO(e.error);
        CHECK_FALSE(e.error_message.key.empty());
        const std::string words = app::describe_entry(e, Language::german);
        CHECK(words.find(e.error) == std::string::npos);  // not the English sentence
        CHECK(words.find("Das konnte nicht gelesen werden") != std::string::npos);
    }
    CHECK(app::describe_entry(s.entries[0], Language::german).find("keine *.LBX") != std::string::npos);
    CHECK(app::describe_entry(s.entries[1], Language::german).find("existiert nicht") != std::string::npos);
    CHECK(app::describe_entry(s.entries[0], Language::english).find("no *.LBX") != std::string::npos);

    // The failure page: a data folder that cannot be created (a file is in the way).
    fx::make_game(root / "game");
    fx::write_file(root / "blocked", "I am a file");
    app::FlowConfig cfg = config_for(root, table, Language::german);
    cfg.data_dir = root / "blocked" / "data";
    app::ImportFlow failing(cfg);
    failing.add_source(root / "game");
    failing.wait_idle();
    failing.start_import();
    failing.wait_idle();
    const app::FlowSnapshot f = failing.snapshot();
    REQUIRE(f.phase == app::FlowPhase::failed);
    const std::string page = app::describe_failure(f, Language::german);
    CHECK(page.find("Der Import konnte nicht abgeschlossen werden") != std::string::npos);
    CHECK(page.find(f.error) == std::string::npos);
    CHECK(app::describe_failure(f, Language::english).find(f.error) != std::string::npos);
}

TEST_CASE("stop: the check of a copy can be stopped, and what is queued behind it is dropped", "[app][first-start]") {
    const fs::path root = fx::scratch("stop-check");
    const c::EditionTable table = big_table();
    make_big(root / "one");
    make_big(root / "two");
    std::atomic<bool> entered{false};
    std::atomic<bool> release{false};
    app::FlowConfig cfg = config_for(root, table);
    cfg.on_file_hook = [&](std::string_view) {
        entered = true;
        for (int i = 0; i < 30000 && !release; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };
    app::ImportFlow flow(cfg);
    app::ImportScreen screen(flow, Language::english, {});
    flow.add_source(root / "one");
    flow.add_source(root / "two");
    for (int i = 0; i < 30000 && !entered; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(entered);
    (void)screen.tick();
    // While the worker checks, the screen offers Stop instead of Import, and Esc stops (it does not quit).
    CHECK(screen.checking());
    bool stop_shown = false;
    for (const auto& b : screen.buttons()) {
        stop_shown = stop_shown || (b.id == app::ImportButton::stop_check && b.enabled);
        CHECK(b.id != app::ImportButton::import_now);
    }
    CHECK(stop_shown);
    ui::InputEvent esc;
    esc.type = ui::InputEvent::Type::key_down;
    esc.key = ui::Key::escape;
    CHECK(screen.handle(esc).kind == ui::Transition::Kind::stay);
    release = true;
    flow.wait_idle();
    (void)screen.tick();
    const app::FlowSnapshot s = flow.snapshot();
    CHECK(s.entries.empty());  // the stopped check left no entry, the queued one never ran
    CHECK(s.notice == app::FlowNotice::check_stopped);
    CHECK(s.busy.empty());
    CHECK_FALSE(screen.checking());
    // Now Esc leaves.
    CHECK(screen.handle(esc).kind == ui::Transition::Kind::quit);
    CHECK(app::wait_for_errands(std::chrono::seconds(60)));  // the hook looks at the variables of this test
}

TEST_CASE("stop: the second check of a listed copy leaves the list as it was, and the sentence is true (#1306)",
          "[app][first-start]") {
    const fs::path root = fx::scratch("stop-second");
    const c::EditionTable table = big_table();
    make_big(root / "one");
    std::atomic<bool> hold{false};
    std::atomic<bool> entered{false};
    app::FlowConfig cfg = config_for(root, table);
    cfg.on_file_hook = [&](std::string_view) {
        entered = true;
        for (int i = 0; i < 30000 && hold; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };
    app::ImportFlow flow(cfg);
    flow.add_source(root / "one");
    flow.wait_idle();
    REQUIRE(flow.snapshot().entries.size() == 1);
    entered = false;
    hold = true;
    flow.add_source(root / "one");
    for (int i = 0; i < 30000 && !entered; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(entered);
    flow.cancel();
    hold = false;
    flow.wait_idle();
    const app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.entries.size() == 1);
    CHECK(s.entries[0].importable());
    REQUIRE(s.notice == app::FlowNotice::check_stopped);
    CHECK(app::describe_notice(s.notice, Language::english).find("the list stays as it was") != std::string::npos);
    CHECK(app::describe_notice(s.notice, Language::german).find("die Liste bleibt") != std::string::npos);
    CHECK(app::wait_for_errands(std::chrono::seconds(60)));  // the hook looks at the variables of this test
}

TEST_CASE("stop: the page of the settings closes while a drive does not answer (#2536)", "[app][first-start]") {
    const fs::path root = fx::scratch("stop-page");
    const c::EditionTable table = big_table();
    std::atomic<bool> gate{false};
    std::atomic<bool> asked{false};
    app::FlowConfig cfg = config_for(root, table);
    cfg.finder = [&] {
        asked = true;
        for (int ms = 0; ms < 60000 && !gate; ++ms) {  // an end, should the page wait after all
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return std::vector<c::Candidate>{};
    };
    auto page = app::make_reimport_screen(std::move(cfg), nullptr, [] {}, false, {});
    for (int ms = 0; ms < 30000 && !asked; ++ms) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(asked);
    (void)page->tick();
    CHECK(page->handle(key_down(ui::Key::escape)).kind == ui::Transition::Kind::stay);  // stops the check
    (void)page->tick();
    CHECK(page->handle(key_down(ui::Key::escape)).kind == ui::Transition::Kind::pop);  // leaves
    const auto from = std::chrono::steady_clock::now();
    page.reset();
    CHECK(std::chrono::steady_clock::now() - from < std::chrono::seconds(10));
    CHECK_FALSE(app::wait_for_errands(std::chrono::milliseconds(0)));  // the drive still stands there
    gate = true;
    REQUIRE(app::wait_for_errands(std::chrono::seconds(60)));
}

TEST_CASE("disc image: extracted and hashed once for the check, not again by the import", "[content][first-start]") {
    const fs::path root = fx::scratch("once");
    const c::EditionTable table = fx::fake_table();
    fx::make_disc_image(root / "game.iso");
    std::size_t extract = 0;
    std::size_t hash = 0;
    std::size_t copy = 0;
    c::PrepareOptions po;
    po.scratch_dir = root / "scratch";
    fs::create_directories(po.scratch_dir);
    po.progress = [&](std::string_view stage, std::size_t, std::size_t) {
        if (stage == "extract") {
            ++extract;
        } else if (stage == "hash") {
            ++hash;
        }
    };
    const c::SourceCheck check = c::check_source({c::SourceKind::disc_image, root / "game.iso", "test"}, table, po);
    REQUIRE(check.importable());
    CHECK(extract == 4);
    CHECK(hash == 4);
    REQUIRE(check.prepared != nullptr);
    CHECK_FALSE(fs::is_empty(root / "scratch"));  // kept for the import

    extract = hash = 0;
    c::ImportOptions io;
    io.source = root / "game.iso";
    io.data_dir = root / "data";
    io.scratch_dir = root / "scratch";
    io.prepared = check.prepared.get();
    io.detection = &check.detection;
    io.progress = [&](std::string_view stage, std::size_t, std::size_t) {
        if (stage == "extract") {
            ++extract;
        } else if (stage == "hash") {
            ++hash;
        } else if (stage == "copy") {
            ++copy;
        }
    };
    const c::ImportResult r = c::import_data(io, table);
    CHECK(r.copied == 4);
    CHECK(extract == 0);
    CHECK(hash == 0);
    CHECK(copy == 4);
    CHECK(c::verify_data(root / "data").passed());
}

// Pictures of the states of round two (written only when OPENMOO2_PICTURES_DIR is set): a damaged copy alone and with a
// second source that repairs it, the check at work with its bar and file name, the failure of a full disk, the screen
// opened again from the settings (cancel and restart), and an unreadable folder in both languages.
TEST_CASE("pictures: the states of the second round", "[app][first-start][pictures]") {
    namespace t = openmoo2::test;
    const fs::path root = fx::scratch("damage-pictures");
    const c::EditionTable table = big_table();
    make_big(root / "cut");
    write_cut(root / "cut" / "A05.LBX");
    make_big(root / "good");
    fx::write_file(root / "empty" / "readme.txt", "nothing");
    for (const Language language : {Language::english, Language::german}) {
        {  // damaged, alone: no way on, and what helps
            app::ImportFlow flow(config_for(root, table, language));
            app::ImportScreen screen(flow, language, {});
            flow.add_source(root / "cut");
            flow.add_source(root / "empty");
            flow.add_source(root / "missing");
            flow.wait_idle();
            (void)screen.tick();
            flow.select(0);
            (void)screen.tick();
            t::import_picture(screen, "7-damaged-alone", language);
            flow.select(2);  // the unreadable one: its sentence in the screen's language
            (void)screen.tick();
            t::import_picture(screen, "7-unreadable", language);
            flow.add_source(root / "good");
            flow.wait_idle();
            flow.select(0);
            (void)screen.tick();
            t::import_picture(screen, "8-damaged-repairable", language);
        }
        {  // the check at work: a bar, the file and the Stop button
            std::atomic<int> files{0};
            std::atomic<bool> release{false};
            app::FlowConfig cfg = config_for(root, table, language);
            cfg.on_file_hook = [&](std::string_view) {
                if (++files == 11) {
                    for (int i = 0; i < 30000 && !release; ++i) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    }
                }
            };
            app::ImportFlow flow(cfg);
            app::ImportScreen screen(flow, language, {});
            flow.add_source(root / "good");
            for (int i = 0; i < 30000 && files < 11; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            REQUIRE(files >= 11);  // else the picture would be drawn although the check never came that far
            (void)screen.tick();
            t::import_picture(screen, "9-checking", language);
            release = true;
            flow.wait_idle();
        }
        {  // a full disk
            app::FlowConfig cfg = config_for(root, table, language);
            cfg.simulated_free_bytes = 3 * big_content(1).size() + 5;
            fs::remove_all(root / "data");
            app::ImportFlow flow(cfg);
            app::ImportScreen screen(flow, language, {});
            flow.add_source(root / "good");
            flow.wait_idle();
            (void)screen.tick();
            flow.start_import();
            flow.wait_idle();
            (void)screen.tick();
            t::import_picture(screen, "10-full-disk", language);
            fs::remove_all(root / "data");
        }
        {  // opened again from the settings: Cancel, and the page after the import
            bool restarted = false;
            app::FlowConfig cfg = config_for(root, table, language);
            cfg.finder = [root] { return std::vector<c::Candidate>{{c::SourceKind::folder, root / "good", "test"}}; };
            app::ImportFlow flow(cfg);
            app::ImportScreenHost host;
            host.leave = [] { return ui::Transition::pop(); };
            host.start_game = [&restarted] {
                restarted = true;
                return ui::Transition::quit();
            };
            app::ImportScreen screen(flow, language, std::move(host));
            flow.search();
            flow.wait_idle();
            (void)screen.tick();
            CHECK(screen.reopened());
            t::import_picture(screen, "11-reopened", language);
            flow.start_import();
            flow.wait_idle();
            (void)screen.tick();
            t::import_picture(screen, "12-reopened-done", language);
            CHECK(screen.handle(key_down(ui::Key::enter)).kind == ui::Transition::Kind::quit);
            CHECK(restarted);
            fs::remove_all(root / "data");
        }
    }
}

TEST_CASE("import texts: an official patch is recognised but never ready on its own", "[app][import]") {
    c::SourceCheck patch;  // as check_source() fills it for a patch whose files the table knows
    patch.source = {c::SourceKind::patch_archive, "patch.zip", "test"};
    patch.readable = true;
    patch.detection.match = c::Match::exact;
    patch.detection.edition_id = "patch-1.31-en";
    patch.patches = {{"patch-1.31-en", "Official 1.31 patch, English", "en", {}}};
    CHECK_FALSE(patch.importable());
    CHECK_FALSE(patch.damaged());
    for (const Language language : {Language::english, Language::german}) {
        CHECK(app::entry_status(patch, language) == (language == Language::german ? "Patch" : "patch"));
        CHECK(app::describe_entry(patch, language)
                  .find(language == Language::german ? "Er ist kein Spiel" : "It is not a game") != std::string::npos);
    }
}

TEST_CASE("import texts: one file has its own sentences, never a number with brackets", "[app][import]") {
    // A copy with 1 or 2 files that are damaged, missing but needed, only different, or too many to go without.
    enum class Fault { damaged, needed, differs, incomplete };
    for (const Fault fault : {Fault::damaged, Fault::needed, Fault::differs, Fault::incomplete}) {
        for (const std::size_t n : {std::size_t{1}, std::size_t{2}}) {
            c::SourceCheck check;
            check.readable = true;
            check.detection.match = fault == Fault::incomplete ? c::Match::incomplete : c::Match::close;
            check.detection.edition_label = "the edition";
            for (std::size_t i = 0; i < n; ++i) {
                const std::string name = i == 0 ? "A01.LBX" : "A02.LBX";
                if (fault == Fault::damaged || fault == Fault::needed) {
                    c::DamagedFile file;
                    file.name = name;
                    file.code = fault == Fault::needed ? std::string{c::kFileMissing} : "too-short";
                    check.detection.damaged.push_back(file);
                } else if (fault == Fault::incomplete) {
                    check.missing.push_back(name);
                }
            }
            if (fault == Fault::differs) {
                c::ProfileScore score;
                score.different = n;
                check.detection.scores = {score};
            }
            const std::string english = app::describe_entry(check, Language::english);
            const std::string german = app::describe_entry(check, Language::german);
            INFO(english);
            INFO(german);
            CHECK(english.find("(s)") == std::string::npos);
            CHECK(german.find("(en)") == std::string::npos);
            const bool one = n == 1;
            const auto says = [](const std::string& text, std::string_view words) {
                return text.find(words) != std::string::npos;
            };
            switch (fault) {
                case Fault::damaged:
                    CHECK(says(english, one ? "but one file is damaged" : "but 2 files are damaged"));
                    CHECK(says(german, one ? "aber eine Datei ist beschädigt" : "aber 2 Dateien sind beschädigt"));
                    CHECK(says(english, one ? "has this file in good order" : "has these files in good order"));
                    break;
                case Fault::needed:
                    CHECK(says(english, one ? "but one file is missing" : "but 2 files are missing"));
                    CHECK(says(german, one ? "aber eine Datei fehlt" : "aber 2 Dateien fehlen"));
                    break;
                case Fault::differs:
                    CHECK(says(english, one ? "one file differs or is extra" : "2 files differ or are extra"));
                    CHECK(says(german, one ? "Eine Datei weicht ab" : "2 Dateien weichen ab"));
                    break;
                case Fault::incomplete:
                    CHECK(says(english, one ? "but one file is missing" : "but 2 files are missing"));
                    CHECK(says(german, one ? "aber eine Datei fehlt" : "aber 2 Dateien fehlen"));
                    break;
            }
        }
    }
}

TEST_CASE("import texts: every language of a copy is named, none by its code", "[app][import]") {
    const std::vector<std::string> codes{"en", "de", "fr", "it", "es"};
    CHECK(app::language_names(codes, Language::english) == "English, German, French, Italian, Spanish");
    CHECK(app::language_names(codes, Language::german) == "Englisch, Deutsch, Französisch, Italienisch, Spanisch");
}
