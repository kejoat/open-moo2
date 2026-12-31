// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the logic behind the import screen (#292): finding copies, checking what the player adds, importing, errors.
// Synthetic folders and disc images, a made-up edition table; nothing needs the player's game data.
#include "openmoo2/app/import_flow.hpp"

#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

#include "first_start_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/errand.hpp"
#include "openmoo2/app/import_screen.hpp"
#include "openmoo2/app/import_texts.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"

namespace fs = std::filesystem;
namespace app = openmoo2::app;
namespace c = openmoo2::content;
namespace fx = openmoo2::test::first_start;
namespace ui = openmoo2::ui;

namespace {

// Configuration of the start flow inside a scratch root.
app::FlowConfig config_for(const fs::path& root, const c::EditionTable& table, std::vector<c::Candidate> found = {}) {
    app::FlowConfig cfg;
    cfg.data_dir = root / "data";
    cfg.scratch_dir = root / "scratch";
    cfg.table = &table;
    cfg.finder = [found] { return found; };
    cfg.drives = [] { return std::vector<c::Candidate>{}; };
    fs::create_directories(cfg.scratch_dir);
    return cfg;
}

}  // namespace

TEST_CASE("import flow: finds an installed copy by itself and selects it", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-find");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "partial", "HGSTRNGS");
    fx::make_game(root / "good");
    app::ImportFlow flow(config_for(
        root, table, {{c::SourceKind::folder, root / "partial", "test"}, {c::SourceKind::gog, root / "good", "test"}}));
    flow.search();
    flow.wait_idle();
    const app::FlowSnapshot s = flow.snapshot();
    CHECK_FALSE(s.searching);
    REQUIRE(s.entries.size() == 2);
    CHECK(s.phase == app::FlowPhase::choose);
    CHECK(s.selected == 1);  // the first one that can be imported
    CHECK(flow.can_import());
}

TEST_CASE("import flow: nothing found leaves an empty list and no import", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-none");
    const c::EditionTable table = fx::fake_table();
    app::ImportFlow flow(config_for(root, table));
    flow.search();
    flow.wait_idle();
    CHECK(flow.snapshot().entries.empty());
    CHECK_FALSE(flow.can_import());
    flow.start_import();
    CHECK(flow.snapshot().notice == app::FlowNotice::nothing_to_import);
    CHECK(flow.snapshot().phase == app::FlowPhase::choose);
}

TEST_CASE("import flow: adds a folder, a disc image, refuses doubles, removes", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-add");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "folder");
    fx::make_disc_image(root / "game.iso");
    fx::write_file(root / "other" / "readme.txt", "nothing");
    app::ImportFlow flow(config_for(root, table));
    flow.add_source(root / "folder");
    flow.add_source(root / "game.iso");
    flow.add_source(root / "folder");
    flow.add_source(root / "other");
    flow.add_source(root / "missing");
    flow.wait_idle();
    app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.entries.size() == 4);
    CHECK(s.entries[0].importable());
    CHECK(s.entries[1].importable());
    CHECK(s.entries[1].source.kind == c::SourceKind::disc_image);
    CHECK_FALSE(s.entries[2].readable);  // a folder without game files
    CHECK_FALSE(s.entries[3].readable);
    CHECK(s.notice == app::FlowNotice::already_listed);
    CHECK_FALSE(fs::is_empty(root / "scratch"));  // the image's extracted files wait for the import (once is enough)

    flow.select(1);
    CHECK(flow.snapshot().selected == 1);
    flow.remove(0);
    s = flow.snapshot();
    REQUIRE(s.entries.size() == 3);
    CHECK(s.entries[0].source.kind == c::SourceKind::disc_image);
    CHECK(s.selected == 0);
    flow.select(99);  // out of range: ignored
    CHECK(flow.snapshot().selected == 0);
    flow.remove(0);  // the disc image: its scratch copy goes with it
    s = flow.snapshot();
    CHECK(s.entries.size() == 2);
    CHECK(fs::is_empty(root / "scratch"));
}

TEST_CASE("import flow: a copy that was repaired and added again gets its new verdict (#1306)", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-again");
    const c::EditionTable table = fx::fake_table();
    fx::write_file(root / "game" / "readme.txt", "nothing");
    fx::write_file(root / "other" / "readme.txt", "nothing");
    app::ImportFlow flow(config_for(root, table));
    flow.add_source(root / "game");
    flow.add_source(root / "other");
    flow.wait_idle();
    REQUIRE(flow.snapshot().entries.size() == 2);
    CHECK_FALSE(flow.snapshot().entries[0].readable);
    flow.select(1);
    fx::make_game(root / "game");
    flow.add_source(root / "game");
    flow.wait_idle();
    app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.entries.size() == 2);
    CHECK(s.entries[0].importable());
    CHECK(s.selected == 0);  // the only one that is ready
    CHECK(s.notice == app::FlowNotice::none);
    CHECK(flow.can_import());
    // Nothing new: the entry stays, and the screen says so.
    flow.add_source(root / "game");
    flow.wait_idle();
    s = flow.snapshot();
    CHECK(s.entries.size() == 2);
    CHECK(s.notice == app::FlowNotice::already_listed);
    flow.tell(app::FlowNotice::dialog_failed);
    CHECK(flow.snapshot().notice == app::FlowNotice::dialog_failed);
}

TEST_CASE("import flow: the drive button says so when there is no disc, and lists one that is there",
          "[app][first-start]") {
    const fs::path root = fx::scratch("flow-drive");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "disc");
    {
        app::ImportFlow flow(config_for(root, table));
        flow.add_drives();
        flow.wait_idle();
        CHECK(flow.snapshot().notice == app::FlowNotice::no_drive);
        CHECK(flow.snapshot().entries.empty());
    }
    app::FlowConfig cfg = config_for(root, table);
    cfg.drives = [root] { return std::vector<c::Candidate>{{c::SourceKind::folder, root / "disc", "drive"}}; };
    app::ImportFlow flow(cfg);
    flow.add_drives();
    flow.wait_idle();
    CHECK(flow.snapshot().entries.size() == 1);
    CHECK(flow.can_import());
}

// A drive needs seconds until its disc turns: the screen says meanwhile that it is at work (#1647).
TEST_CASE("import flow: while a drive starts the check can be stopped and nothing imported", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-slow-drive");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    fx::make_game(root / "disc");
    std::atomic<bool> asked{false}, turns{false};
    std::vector<c::Candidate> in_drive;
    app::FlowConfig cfg = config_for(root, table);
    cfg.drives = [&] {
        asked = true;
        while (!turns) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return in_drive;
    };
    app::ImportFlow flow(cfg);
    app::ImportScreen screen(flow, openmoo2::Language::english, {});
    const auto shows = [&screen](app::ImportButton id) {
        (void)screen.tick();
        return std::ranges::any_of(screen.buttons(), [id](const auto& b) { return b.id == id; });
    };
    flow.add_source(root / "game");
    flow.wait_idle();
    REQUIRE(flow.can_import());
    REQUIRE(shows(app::ImportButton::import_now));
    const auto look = [&] {
        asked = turns = false;
        flow.add_drives();
        CHECK(flow.snapshot().searching);  // at once
        while (!asked) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(flow.snapshot().searching);
        CHECK(shows(app::ImportButton::stop_check));
        CHECK_FALSE(shows(app::ImportButton::import_now));
    };
    // No disc, then one.
    look();
    turns = true;
    flow.wait_idle();
    CHECK_FALSE(flow.snapshot().searching);
    CHECK(flow.snapshot().notice == app::FlowNotice::no_drive);
    CHECK(shows(app::ImportButton::import_now));
    in_drive = {{c::SourceKind::folder, root / "disc", "drive"}};
    // Stopped, and an import ordered before the drive has answered: its disc stays out.
    look();
    flow.cancel();
    CHECK(shows(app::ImportButton::import_now));
    flow.start_import();
    turns = true;
    flow.wait_idle();
    CHECK(flow.snapshot().phase == app::FlowPhase::done);
    CHECK(flow.snapshot().entries.size() == 1);
    CHECK(app::wait_for_errands(std::chrono::seconds(60)));  // it still looks at the variables of this test
}

// A drive, or a folder on a network drive that is gone, answers when it likes: neither the end of the screen nor the
// next copy waits for it (#2536).
TEST_CASE("import flow: leaving and stopping do not wait for a drive that does not answer", "[app][first-start]") {
    using namespace std::chrono_literals;
    const fs::path root = fx::scratch("flow-gate");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    fx::make_game(root / "far");
    fx::make_disc_image(root / "disc.iso");
    std::atomic<bool> gate{false};
    std::atomic<int> asked{0};
    const auto stand = [&] {
        ++asked;
        for (int ms = 0; ms < 60000 && !gate; ++ms) {  // an end, should the flow wait after all
            std::this_thread::sleep_for(1ms);
        }
    };
    const auto until_asked = [&] {
        for (int ms = 0; ms < 30000 && asked == 0; ++ms) {
            std::this_thread::sleep_for(1ms);
        }
        return asked.load() > 0;
    };
    enum class Where : std::uint8_t { search, drives, folder };
    for (const Where where : {Where::search, Where::drives, Where::folder}) {
        CAPTURE(static_cast<int>(where));
        app::FlowConfig cfg = config_for(root, table);
        const auto slow = [&stand] {
            stand();
            return std::vector<c::Candidate>{};
        };
        if (where == Where::search) {
            cfg.finder = slow;
        } else if (where == Where::drives) {
            cfg.drives = slow;
        } else {  // the first look at the chosen folder
            cfg.on_file_hook = [&stand](std::string_view name) {
                if (name.ends_with("far")) {
                    stand();
                }
            };
        }
        const auto begin = [&](app::ImportFlow& flow) {
            gate = false;
            asked = 0;
            if (where == Where::search) {
                flow.search();
            } else if (where == Where::drives) {
                flow.add_drives();
            } else {
                flow.add_source(root / "far");
            }
        };
        {  // left in the middle of it
            auto flow = std::make_unique<app::ImportFlow>(cfg);
            begin(*flow);
            REQUIRE(until_asked());
            const auto from = std::chrono::steady_clock::now();
            flow.reset();
            CHECK(std::chrono::steady_clock::now() - from < 10s);
            CHECK_FALSE(app::wait_for_errands(0ms));  // it still stands there
            gate = true;
            REQUIRE(app::wait_for_errands(60s));
        }
        {  // left with a disc image in the list: what was unpacked of it goes at once, whoever still stands there
            auto flow = std::make_unique<app::ImportFlow>(cfg);
            begin(*flow);
            REQUIRE(until_asked());
            flow->cancel();
            flow->add_source(root / "disc.iso");
            flow->wait_idle();
            REQUIRE(flow->snapshot().entries.size() == 1);
            CHECK_FALSE(fs::is_empty(root / "scratch"));
            flow.reset();
            CHECK_FALSE(app::wait_for_errands(0ms));
            CHECK(fs::is_empty(root / "scratch"));
            gate = true;
            REQUIRE(app::wait_for_errands(60s));
        }
        {  // stopped: said at once, and the next copy is checked and imported meanwhile
            app::ImportFlow flow(cfg);
            begin(flow);
            REQUIRE(until_asked());
            flow.cancel();
            CHECK(flow.snapshot().notice == app::FlowNotice::check_stopped);
            CHECK_FALSE(flow.snapshot().searching);
            CHECK(flow.snapshot().busy.empty());
            // The first search stays open until one has run to its end (#2774); the drives and a folder are none.
            CHECK(flow.snapshot().search_open == (where == Where::search));
            flow.add_source(root / "game");
            flow.wait_idle();
            CHECK(flow.snapshot().search_open == (where == Where::search));
            CHECK_FALSE(app::wait_for_errands(0ms));
            REQUIRE(flow.can_import());
            flow.start_import();
            flow.wait_idle();
            CHECK(flow.snapshot().phase == app::FlowPhase::done);
            gate = true;
            REQUIRE(app::wait_for_errands(60s));
            CHECK(flow.snapshot().entries.size() == 1);  // what was given up has changed nothing
            CHECK(flow.snapshot().phase == app::FlowPhase::done);
        }
    }
}

// What a thread's work holds is gone when the thread counts as over: the program may end then.
TEST_CASE("errand: it is over when what it held is gone, too", "[app]") {
    std::atomic<bool> gone{false};
    {
        const std::shared_ptr<int> held(new int(1), [&gone](const int* p) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            delete p;  // NOLINT(cppcoreguidelines-owning-memory)
            gone = true;
        });
        std::atomic<bool> begun{false};
        const app::Errand<int> errand([held, &begun](app::Errand<int>::Room&) {
            begun = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));  // the others let go of it meanwhile
        });
        while (!begun) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    REQUIRE(app::wait_for_errands(std::chrono::seconds(60)));
    CHECK(gone);
}

// The page after a failed import tells what is with the earlier game (#2544).
TEST_CASE("import flow: an earlier import that is a mixture is not called unchanged", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-mixed");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    for (const bool mixed : {false, true}) {
        CAPTURE(mixed);
        fs::remove_all(root / "data");
        app::FlowConfig cfg = config_for(root, table);
        {
            app::ImportFlow first(cfg);
            first.add_source(root / "game");
            first.wait_idle();
            first.start_import();
            first.wait_idle();
            REQUIRE(first.snapshot().phase == app::FlowPhase::done);
        }
        if (mixed) {  // the exchange goes back, and another program still holds the new file
            fs::create_directories(root / "data" / c::kReplacedFolder);
            fs::rename(root / "data" / "FONTS.LBX", root / "data" / c::kReplacedFolder / "FONTS.LBX");
            fx::write_file(root / "data" / "FONTS.LBX", "of another copy");
            fx::write_file(root / "data" / c::kStagedFolder / c::kWayBackName, "");
        } else {
            fs::remove(root / "data" / "FONTS.LBX");  // something is left to copy
        }
        const c::ExchangeSteps steps(
            [](const fs::path& from, const fs::path&) { return from.filename() != "FONTS.LBX"; });
        cfg.simulated_free_bytes = 0;
        app::ImportFlow flow(cfg);
        flow.add_source(root / "game");
        flow.wait_idle();
        flow.start_import();
        flow.wait_idle();
        const app::FlowSnapshot s = flow.snapshot();
        REQUIRE(s.phase == app::FlowPhase::failed);
        CHECK(s.earlier_whole == !mixed);
        CHECK(s.earlier_mixed == mixed);
        for (const auto l : {openmoo2::Language::english, openmoo2::Language::german}) {
            const bool en = l == openmoo2::Language::english;
            const std::string page = app::describe_failure(s, l);
            CHECK((page.find(en ? "is unchanged and still works" : "ist unverändert und läuft weiter") !=
                   std::string::npos) == !mixed);
            CHECK((page.find(en ? "not complete at the moment" : "gerade nicht vollständig") != std::string::npos) ==
                  mixed);
        }
    }
}

TEST_CASE("import flow: one held German archive keeps the exchange unfinished", "[app][first-start]") {
    using openmoo2::DataLanguage;
    const auto root = fx::scratch("flow-held-language");
    const auto data = root / "data";
    c::EditionTable table;
    table.profiles = {{"fake-en", "English", "en"}, {"fake-both", "Both", "de"}};
    const auto add = [&](const std::string& name, unsigned mask) {
        const auto bytes = fx::dummy(name);
        table.files.push_back({name, bytes.size(), openmoo2::sha256_hex(bytes), mask});
        if (mask == 3U) {
            fx::write_file(root / "en" / name, bytes);
        }
        fx::write_file(root / "both" / name, bytes);
    };
    for (const auto name : c::needed_files()) {
        add(std::string(name), 3U);
    }
    for (const auto name : {"ESTRGERM.LBX", "HGSTRNGS.LBX", "RSTRING1.LBX", "HERODATG.LBX", "EVENTMSG.LBX"}) {
        add(name, 2U);
    }
    auto cfg = config_for(root, table);
    cfg.data_language = DataLanguage::german;
    const auto import_from = [&](const char* source) {
        app::ImportFlow flow(cfg);
        flow.add_source(root / source);
        flow.wait_idle();
        flow.start_import();
        flow.wait_idle();
        return flow.snapshot();
    };
    REQUIRE(import_from("en").phase == app::FlowPhase::done);
    const std::vector english{DataLanguage::english};
    REQUIRE(c::DataFiles(data).languages() == english);
    REQUIRE(c::data_state(data, true, cfg.data_language) == c::DataState::usable);
    {
        const c::ExchangeSteps held([&](const fs::path& from, const fs::path& to) {
            return to != data / c::kManifestName && from != data / "ESTRGERM.LBX";
        });
        const auto failed = import_from("both");
        REQUIRE(failed.phase == app::FlowPhase::failed);
        REQUIRE(fs::exists(data / "ESTRGERM.LBX"));
        CHECK(failed.earlier_mixed);
        CHECK_FALSE(failed.earlier_whole);
        CHECK(app::describe_failure(failed, openmoo2::Language::english).find("not complete at the moment") !=
              std::string::npos);
        CHECK(app::describe_failure(failed, openmoo2::Language::german).find("gerade nicht vollständig") !=
              std::string::npos);
        CHECK_FALSE(c::finish_staged_import(data));
        CHECK(c::earlier_files_wait(data));
        CHECK(c::data_state(data, true, cfg.data_language) == c::DataState::unfinished);
        CHECK(c::DataFiles(data).languages() == english);
        // A start past the import page, with the folder or a save named, plays nothing either.
        for (const auto language : {openmoo2::Language::english, openmoo2::Language::german}) {
            app::Options o;
            o.headless = o.mute = o.skip_intro = true;
            o.data_dir = c::to_utf8(data);
            o.load = c::to_utf8(root / "nothing.GAM");
            o.turns = 1;
            o.language = language;
            o.settings_file = c::to_utf8(root / "settings.ini");
            o.save_dir = c::to_utf8(root / "saves");
            openmoo2::log::Config config;
            config.read_env = false;
            config.recent_capacity = 1024;
            REQUIRE(openmoo2::log::init(config));
            CHECK(app::run(o) == 1);
            // A battle from a file is no way round it.
            o.load.clear();
            o.turns = 0;
            o.tactical = c::to_utf8(root / "nothing.txt");
            REQUIRE(openmoo2::log::init(config));
            CHECK(app::run(o) == 1);
            const std::string_view words =
                language == openmoo2::Language::german ? "gerade nicht vollständig" : "not complete at the moment";
            CHECK(std::ranges::any_of(openmoo2::log::recent_lines(),
                                      [&](const std::string& l) { return l.find(words) != std::string::npos; }));
        }
    }
    CHECK_FALSE(c::finish_staged_import(data));
    CHECK_FALSE(c::earlier_files_wait(data));
    CHECK_FALSE(fs::exists(data / "ESTRGERM.LBX"));
    CHECK(c::data_state(data, true, cfg.data_language) == c::DataState::usable);
    CHECK(c::DataFiles(data).languages() == english);
    CHECK(c::verify_data(data).passed());
    // The same failure with all archives free now leaves the earlier game usable.
    const c::ExchangeSteps refused([&](const fs::path&, const fs::path& to) { return to != data / c::kManifestName; });
    const auto restored = import_from("both");
    REQUIRE(restored.phase == app::FlowPhase::failed);
    CHECK_FALSE(restored.earlier_mixed);
    CHECK(restored.earlier_whole);
    CHECK(app::describe_failure(restored, openmoo2::Language::english).find("is unchanged and still works") !=
          std::string::npos);
    CHECK(app::describe_failure(restored, openmoo2::Language::german).find("ist unverändert und läuft weiter") !=
          std::string::npos);
}

// Whether a copy is in the list already is asked of its drive, too: the screen reads the state meanwhile (#2536).
TEST_CASE("import flow: the screen does not wait while listed copies are compared", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-compare");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    std::atomic<bool> gate{false}, asked{false};
    app::FlowConfig cfg = config_for(root, table);
    cfg.before_compare = [&] {
        asked = true;
        for (int ms = 0; ms < 5000 && !gate; ++ms) {  // an end, should the screen wait after all
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };
    app::ImportFlow flow(cfg);
    flow.add_source(root / "game");
    for (int ms = 0; ms < 30000 && !asked; ++ms) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(asked);
    CHECK(flow.snapshot().entries.empty());  // answers although the drive does not
    CHECK_FALSE(gate);
    flow.cancel();
    gate = true;
    REQUIRE(app::wait_for_errands(std::chrono::seconds(60)));
    CHECK(flow.snapshot().entries.empty());
}

// An import writes files: whoever closes the window waits until it has stopped (#2536).
TEST_CASE("import flow: closing waits for an import that is writing", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-writes");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    std::atomic<bool> hold{false}, held{false}, through{false};
    app::FlowConfig cfg = config_for(root, table);
    cfg.on_file_hook = [&](std::string_view) {
        if (hold) {
            held = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            through = true;
        }
    };
    {
        app::ImportFlow flow(cfg);
        flow.add_source(root / "game");
        flow.wait_idle();
        REQUIRE(flow.can_import());
        hold = true;
        flow.start_import();
        for (int ms = 0; ms < 30000 && !held; ++ms) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        REQUIRE(held);
    }
    CHECK(through);
    CHECK(app::wait_for_errands(std::chrono::seconds(60)));
    CHECK_FALSE(fs::exists(root / "data" / c::kManifestName));
}

// A backup disk has tens of thousands of folders: the search among them ends when it is stopped (#2527).
TEST_CASE("import flow: the search in a large folder or drive can be stopped, and closing does not wait for its end",
          "[app][first-start]") {
    const fs::path root = fx::scratch("flow-large");
    const c::EditionTable table = fx::fake_table();
    constexpr int kFolders = 200;
    constexpr int kStop = 3;  // not at the first one: every folder has to ask
    for (int i = 0; i < kFolders; ++i) {
        fs::create_directories(root / "disk" / ("folder" + std::to_string(i)));
    }
    std::atomic<int> folders{0};
    std::atomic<bool> hold{true};
    app::FlowConfig cfg = config_for(root, table);
    cfg.drives = {};
    cfg.mounts = {root / "disk"};
    cfg.on_file_hook = [&](std::string_view) {
        if (++folders < kStop) {
            return;
        }
        for (int ms = 0; ms < 20000 && hold; ++ms) {  // an end, should somebody wait after all
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };
    const auto until_it_stands = [&] {
        for (int ms = 0; ms < 30000 && folders < kStop; ++ms) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };
    for (const bool drive : {false, true}) {
        CAPTURE(drive);
        const auto look = [&](app::ImportFlow& flow) {
            folders = 0;
            hold = true;
            if (drive) {
                flow.add_drives();
            } else {
                flow.add_source(root / "disk");
            }
            until_it_stands();
        };
        app::ImportFlow flow(cfg);
        look(flow);
        REQUIRE(folders == kStop);
        flow.cancel();
        hold = false;
        flow.wait_idle();
        const app::FlowSnapshot s = flow.snapshot();
        REQUIRE(app::wait_for_errands(std::chrono::seconds(60)));
        CHECK(folders == kStop);  // it went into no other folder
        CHECK(s.entries.empty());
        CHECK(s.busy.empty());
        CHECK_FALSE(s.searching);
        CHECK(s.notice == app::FlowNotice::check_stopped);
        // The window is closed in the middle of a search.
        auto closed = std::make_unique<app::ImportFlow>(cfg);
        look(*closed);
        REQUIRE(folders == kStop);
        const auto from = std::chrono::steady_clock::now();
        closed.reset();
        CHECK(std::chrono::steady_clock::now() - from < std::chrono::seconds(10));
        CHECK_FALSE(app::wait_for_errands(std::chrono::milliseconds(0)));  // the search still stands in its folder
        hold = false;
        REQUIRE(app::wait_for_errands(std::chrono::seconds(60)));
        CHECK(folders == kStop);
    }
}

TEST_CASE("import flow: a drive that fails ends the search", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-drive-fails");
    const c::EditionTable table = fx::fake_table();
    app::FlowConfig cfg = config_for(root, table);
    cfg.drives = []() -> std::vector<c::Candidate> { throw std::runtime_error("the drive is gone"); };
    app::ImportFlow flow(cfg);
    flow.add_drives();
    flow.wait_idle();
    CHECK_FALSE(flow.snapshot().searching);
}

TEST_CASE("import flow: imports the selected copy and only reads the original", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-import");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}));
    flow.search();
    flow.wait_idle();
    REQUIRE(flow.can_import());
    flow.start_import();
    flow.wait_idle();
    const app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.phase == app::FlowPhase::done);
    REQUIRE(s.result.has_value());
    CHECK(s.result->copied == 4);
    CHECK(s.result->detection.edition_id == "fake-a");
    CHECK(c::data_state(root / "data") == c::DataState::usable);
    for (const char* n : fx::kNames) {
        CHECK(fs::exists(root / "data" / n));
        CHECK(c::hash_file(root / "game" / n) == openmoo2::sha256_hex(fx::dummy(n)));  // the original is unchanged
    }
    // A second import into the same folder copies nothing new.
    app::ImportFlow again(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}));
    again.search();
    again.wait_idle();
    again.start_import();
    again.wait_idle();
    REQUIRE(again.snapshot().result.has_value());
    CHECK(again.snapshot().result->copied == 0);
    CHECK(again.snapshot().result->skipped == 4);
}

TEST_CASE("import flow: imports from a disc image", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-iso");
    const c::EditionTable table = fx::fake_table();
    fx::make_disc_image(root / "game.iso");
    app::ImportFlow flow(config_for(root, table));
    flow.add_source(root / "game.iso");
    flow.wait_idle();
    REQUIRE(flow.can_import());
    flow.start_import();
    flow.wait_idle();
    CHECK(flow.snapshot().phase == app::FlowPhase::done);
    CHECK(fs::exists(root / "data" / "FONTS.LBX"));
    CHECK(fs::is_empty(root / "scratch"));
}

TEST_CASE("import flow: an error names the file and the reason, and the list comes back", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-fail");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    // The data folder is a file: the import cannot create it.
    fx::write_file(root / "data", "I am a file");
    app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}));
    flow.search();
    flow.wait_idle();
    flow.start_import();
    flow.wait_idle();
    app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.phase == app::FlowPhase::failed);
    CHECK_FALSE(s.error_code.empty());
    CHECK(s.error.find("data") != std::string::npos);
    const std::string words = app::describe_failure(s, openmoo2::Language::english);
    CHECK(words.find(s.error) != std::string::npos);
    CHECK(words.find("not changed") != std::string::npos);
    flow.back_to_list();
    s = flow.snapshot();
    CHECK(s.phase == app::FlowPhase::choose);
    CHECK(s.entries.size() == 1);
    CHECK(fs::exists(root / "game" / "FONTS.LBX"));
}

// The import is held at its first file until the stop was asked for: an import that ran to its end is no stopped one
// (#1189). Stopped by the program, and by Escape on the page of the running import.
TEST_CASE("import flow: a stopped import returns to the list, leaves no game and can be started again",
          "[app][first-start]") {
    for (const bool by_key : {false, true}) {
        CAPTURE(by_key);
        const fs::path root = fx::scratch("flow-stop");
        const c::EditionTable table = fx::fake_table();
        fx::make_game(root / "game");
        std::atomic<bool> hold{false};
        std::atomic<bool> held{false};
        app::FlowConfig cfg = config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}});
        cfg.on_file_hook = [&](std::string_view) {
            while (hold) {
                held = true;
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        app::ImportFlow flow(cfg);
        app::ImportScreen screen(flow, openmoo2::Language::english, {});
        flow.search();
        flow.wait_idle();
        hold = true;
        flow.start_import();
        for (int ms = 0; ms < 30000 && !held; ++ms) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        (void)screen.tick();
        if (by_key) {
            ui::InputEvent escape;
            escape.type = ui::InputEvent::Type::key_down;
            escape.key = ui::Key::escape;
            CHECK(screen.handle(escape).kind == ui::Transition::Kind::stay);
        } else {
            flow.cancel();
        }
        hold = false;
        flow.wait_idle();
        REQUIRE(held);  // else the import never came to a file
        const app::FlowSnapshot s = flow.snapshot();
        CHECK(s.phase == app::FlowPhase::choose);
        CHECK(s.notice == app::FlowNotice::cancelled);
        CHECK_FALSE(s.result.has_value());
        CHECK(s.entries.size() == 1);  // the copy is still in the list
        CHECK_FALSE(fs::exists(root / "data" / "import-manifest.json"));
        CHECK(fs::exists(root / "game" / "FONTS.LBX"));  // the player's copy is only read

        flow.start_import();
        flow.wait_idle();
        CHECK(flow.snapshot().phase == app::FlowPhase::done);
        CHECK(fs::exists(root / "data" / "import-manifest.json"));
    }
}
