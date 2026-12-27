// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the Remake's page LOAD finds (#1800, docs/design/load-page.md): the places of saves, folders of the computer,
// and that nothing there is changed. Synthetic data only; every folder is a temporary one.
#include "openmoo2/app/load_page.hpp"

#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../held_file.hpp"
#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/errand.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/save_shelf.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/computer_places.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/seats.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace openmoo2::test::saves;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

constexpr auto kRemake = save::SidecarMode::modern;

// Names, contents and times of everything in a folder.
std::map<std::string, std::pair<std::string, fs::file_time_type>> state_of_folder(const fs::path& dir) {
    std::map<std::string, std::pair<std::string, fs::file_time_type>> out;
    for (const auto& e : fs::recursive_directory_iterator(dir)) {
        // The time from the file itself: a listing of Windows may still have an older one.
        out[content::to_utf8(fs::relative(e.path(), dir))] = {fs::is_regular_file(e.path()) ? bytes_of(e.path()) : "",
                                                              fs::last_write_time(e.path())};
    }
    return out;
}

// An original save written so many hours ago.
void put(const fs::path& file, std::uint32_t seed, std::uint16_t stardate, int hours, const std::string& name = {}) {
    fs::create_directories(file.parent_path());
    auto game = synthetic_game(seed, stardate);
    game.header.description = name;
    REQUIRE(save::write_original_save_file(file, game).has_value());
    fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(hours));
}

std::vector<std::string> names_on(const app::Errand<app::Shelf>& shelf) {
    std::vector<std::string> out;
    shelf.wait();
    shelf.look([&out](const app::Shelf& s, bool /*done*/) {
        for (const app::ReadSave& save : s.saves) {
            out.push_back(content::to_utf8(save.slot.file.filename()));
        }
    });
    return out;
}

std::vector<std::string> tags_of(const ui::LoadLines& lines) {
    std::vector<std::string> out;
    for (const ui::LoadLine& l : lines.lines) {
        out.push_back(l.tag);
    }
    return out;
}

std::string bright_tag(const ui::LoadLines& lines) {
    const auto found = std::ranges::find(lines.lines, true, &ui::LoadLine::bright);
    return found == lines.lines.end() ? std::string{} : found->tag;
}

// A game whose tests wait for every folder.
Game quiet_game(const std::string& name) {
    Game g = running_game(name, kRemake);
    g.options.headless = true;
    fs::create_directories(g.root);
    return g;
}

// The place with this title on the page of the places.
std::size_t place_named(ui::LoadHost& host, const std::string& title) {
    const auto places = host.places();
    const auto found = std::ranges::find(places, title, &ui::LoadPlace::title);
    REQUIRE(found != places.end());
    return static_cast<std::size_t>(found - places.begin());
}

std::size_t line_named(const ui::FolderLines& folder, const std::string& name) {
    const auto found = std::ranges::find(folder.lines, name, &ui::FolderLine::name);
    REQUIRE(found != folder.lines.end());
    return static_cast<std::size_t>(found - folder.lines.begin());
}

}  // namespace

TEST_CASE("load page: the slots come first, then older formats, then everything else, the newest first",
          "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-order");
    put(g.root / "SAVE3.GAM", 7, 35001, 5);
    put(g.root / "SAVE1.GAM", 7, 35002, 9);
    REQUIRE(app::save_to_slot(g.session, 3, "newer").empty());  // the same slot in the Remake's format
    put(g.root / "QUICKSAVE.GAM", 7, 35003, 3);
    put(g.root / "AUTOSAVE2.GAM", 7, 35004, 2);
    put(g.root / "my copy.gam", 7, 35005, 8);
    put(g.root / "KEPT1.GAM", 8, 35006, 1);
    std::ofstream(g.root / "SAVE5.GAM") << "damaged";
    std::ofstream(g.root / "readme.txt") << "no save";
    fs::last_write_time(g.root / "SAVE5.GAM", fs::file_time_type::clock::now() - 40h);
    const auto before = state_of_folder(g.root);

    const auto host = app::make_load_host(g.options, g.session, false, true);
    const ui::LoadLines lines = host->saves();
    CHECK(lines.title == "Current Saves");
    CHECK(tags_of(lines) == std::vector<std::string>{"Slot 1", "Slot 3", "Slot 5", "Slot 3, older", "Automatic 2",
                                                     "Quick", "my copy.gam"});
    CHECK(lines.lines[1].row.name == "newer");
    CHECK(lines.lines[2].row.state == ui::SaveRow::State::damaged);
    CHECK(bright_tag(lines) == "Slot 3");  // used last
    g.session.options.last_slot = 0;
    CHECK(bright_tag(host->saves()) == "Slot 3");  // and written last
    // The backups are a place of their own, so is the original's folder.
    CHECK(host->take_place(place_named(*host, "Backups")) == ui::LoadPage::saves);
    CHECK(tags_of(host->saves()) == std::vector<std::string>{"KEPT1"});
    CHECK(state_of_folder(g.root) == before);
}

TEST_CASE("load page: German words", "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-german");
    g.session.language = Language::german;
    put(g.root / "SAVE1.GAM", 7, 35002, 9);
    put(g.root / "QUICKSAVE.GAM", 7, 35003, 3);
    const auto host = app::make_load_host(g.options, g.session, false, true);
    CHECK(host->saves().title == "Aktuelle Spielstände");
    CHECK(tags_of(host->saves()) == std::vector<std::string>{"Platz 1", "Schnell"});
    CHECK(place_named(*host, "Sicherungen") == 1);
}

TEST_CASE("load page: the original's saves stand on a page of their own, not when it is the own folder",
          "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-original");
    const fs::path original = g.root.parent_path() / "original";
    put(original / "SAVE2.GAM", 7, 35002, 9);
    put(original / "SAVE10.GAM", 7, 35003, 2);
    put(original / "QUICKSAVE.GAM", 7, 35003, 3);  // none of the original's
    g.session.original_save_dirs = {original, g.root};
    put(g.root / "SAVE4.GAM", 7, 35002, 9);
    const auto host = app::make_load_host(g.options, g.session, false, true);
    CHECK(host->take_place(place_named(*host, "Original Game")) == ui::LoadPage::saves);
    CHECK(tags_of(host->saves()) == std::vector<std::string>{"Slot 2", "Slot 10"});
    CHECK(bright_tag(host->saves()) == "Slot 10");  // the slot used last is one of the own folder
}

TEST_CASE("load page: a folder is chosen, read, remembered and not changed", "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-folder");
    const fs::path stick = g.root.parent_path() / "stick";
    put(stick / "games" / "SAVE1.GAM", 7, 35002, 9, "far away");
    put(stick / "games" / "SAVE1.GAM.backup", 7, 35002, 10);
    put(stick / "games" / "KEPT4.GAM", 7, 35002, 11);
    fs::create_directories(stick / "games" / "b folder");
    fs::create_directories(stick / "games" / "A folder");
    std::ofstream(stick / "games" / "letter.txt") << "private";
    int told = 0;
    g.session.remember_options = [&told](const GameOptions&) { ++told; };
    g.session.options.load_folder = content::to_utf8(stick / "games");
    const auto before = state_of_folder(stick);

    const auto host = app::make_load_host(g.options, g.session, false, true);
    REQUIRE(host->take_place(host->places().size() - 1) == ui::LoadPage::folders);
    ui::FolderLines folder = host->folder();
    CHECK(folder.path == content::to_utf8(stick / "games"));
    CHECK(folder.can_take);
    std::vector<std::string> names;
    for (const ui::FolderLine& l : folder.lines) {
        names.push_back(l.name);
    }
    CHECK(names == std::vector<std::string>{"A folder", "b folder", "KEPT4.GAM", "SAVE1.GAM", "SAVE1.GAM.backup"});
    // Up, and down again.
    host->leave_folder();
    folder = host->folder();
    CHECK(folder.path == content::to_utf8(stick));
    REQUIRE(folder.lines.size() == 1);
    host->enter_folder(line_named(folder, "games"));
    CHECK(host->folder().path == content::to_utf8(stick / "games"));
    host->take_folder();
    CHECK(told == 0);  // the same as before
    const ui::LoadLines lines = host->saves();
    CHECK(tags_of(lines) == std::vector<std::string>{"SAVE1.GAM", "SAVE1.GAM.backup", "KEPT4.GAM"});
    CHECK(lines.lines[0].row.name == "far away");
    CHECK(lines.note == content::to_utf8(stick / "games"));
    CHECK(state_of_folder(stick) == before);

    // Another one is remembered, and the page of the places offers it.
    (void)host->take_place(host->places().size() - 1);
    host->leave_folder();
    host->take_folder();
    CHECK(told == 1);
    CHECK(g.session.options.load_folder == content::to_utf8(stick));
    CHECK(host->saves().lines.empty());
    CHECK(host->saves().note.find("FOLDER") != std::string::npos);
    CHECK(host->places().at(place_named(*host, "Last Folder")).about == content::to_utf8(stick));
}

TEST_CASE("load page: a game from elsewhere goes on in the own folder, and the file there stays", "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-elsewhere");
    REQUIRE(app::save_to_slot(g.session, 10, "mine").empty());
    const std::string mine = bytes_of(g.root / "SAVE10.omsave");
    const fs::path stick = g.root.parent_path() / "stick";
    put(stick / "SAVE10.GAM", 99, 35200, 9);  // another game, of the same name
    const auto before = state_of_folder(stick);
    g.session.options.load_folder = content::to_utf8(stick);
    g.session.in_game = false;  // from the main menu
    const auto host = app::make_load_host(g.options, g.session, false, true);
    CHECK(host->take_place(place_named(*host, "Last Folder")) == ui::LoadPage::saves);
    REQUIRE(host->saves().lines.size() == 1);
    REQUIRE(host->load(0).kind == ui::Transition::Kind::restart);
    CHECK(g.session.save->header.stardate_x10 == 35200);
    CHECK(g.session.save_dir == g.root);
    CHECK(g.session.options.last_slot == 10);  // of the own folder, as before

    // Played on and left: it takes slot 10 of the own folder, and the game that stood there is kept.
    g.session.rules_choice_pending = false;
    g.session.journal.emplace_back("35200 order");
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK(bytes_of(g.root / "KEPT1.omsave") == mine);
    CHECK(app::read_save_slot(g.root / "SAVE10.omsave", 10).stardate_x10 == 35200);
    CHECK(state_of_folder(stick) == before);
}

TEST_CASE("load page: the running game is saved before another one is loaded", "[app][load-page][saves]") {
    Game g = quiet_game("openmoo2-shelf-running");
    put(g.root / "SAVE2.GAM", 99, 35200, 9);
    g.session.in_game = true;
    const auto host = app::make_load_host(g.options, g.session, false, false);
    CHECK(host->load(0).kind == ui::Transition::Kind::restart);
    CHECK(fs::exists(g.root / "SAVE10.omsave"));
    CHECK(g.session.options.last_slot == 2);
}

TEST_CASE("load page: folders that are gone, closed or odd", "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-odd");
    const fs::path base = g.root.parent_path() / "odd";
    fs::create_directories(base / "inner");
    g.session.options.load_folder = content::to_utf8(base / "gone" / "deeper");
    const auto host = app::make_load_host(g.options, g.session, false, true);
    SECTION("the walk begins at the nearest folder that is there") {
        (void)host->take_place(host->places().size() - 1);
        CHECK(host->folder().path == content::to_utf8(base));
    }
    SECTION("the place itself says that it is gone") {
        (void)host->take_place(place_named(*host, "Last Folder"));
        CHECK(host->saves().lines.empty());
        CHECK(host->saves().note.starts_with("This folder is not there."));
    }
    SECTION("a folder that goes while it is looked at") {
        g.session.options.load_folder = content::to_utf8(base);
        (void)host->take_place(host->places().size() - 1);
        const ui::FolderLines folder = host->folder();
        fs::remove(base / "inner");
        host->enter_folder(line_named(folder, "inner"));
        CHECK_FALSE(host->folder().can_take);
        CHECK(host->folder().has_parent);
        CHECK(host->folder().note.starts_with("This folder is not there."));
    }
    SECTION("a link that leads nowhere is passed over") {
        std::error_code ec;
        fs::create_directory_symlink(base / "nowhere", base / "link", ec);
        if (ec) {
            SKIP("this user may not make links");
        }
        g.session.options.load_folder = content::to_utf8(base);
        (void)host->take_place(host->places().size() - 1);
        CHECK(host->folder().lines.size() == 1);
    }
    SECTION("above the root are the places of the computer") {
        g.session.options.load_folder = content::to_utf8(base.root_path());
        (void)host->take_place(host->places().size() - 1);
        CHECK(host->folder().path == content::to_utf8(base.root_path()));
        host->leave_folder();
        const ui::FolderLines computer = host->folder();
        CHECK(computer.path.empty());
        CHECK_FALSE(computer.can_take);
        CHECK(computer.lines.size() == content::computer_places().size());
        CHECK_FALSE(computer.lines.empty());
    }
}

TEST_CASE("load page: hundreds of saves are read once, and again only when they have changed", "[app][load-page]") {
    const fs::path dir = test::unique_root("openmoo2-shelf-many");
    put(dir / "0.GAM", 7, 35001, 1000);
    for (int n = 1; n < 300; ++n) {
        const fs::path file = dir / (std::to_string(n) + ".GAM");
        fs::copy_file(dir / "0.GAM", file);
        fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(1000 - n));
    }
    const auto heads = std::make_shared<app::SaveHeads>();
    const auto read = [&] { return names_on(app::read_shelf(app::SavePlace::folder, {.chosen = dir}, heads)); };
    const auto names = read();
    REQUIRE(names.size() == 300);
    CHECK(names.front() == "299.GAM");
    CHECK(names.back() == "0.GAM");
    CHECK(heads->files_read() == 300);
    CHECK(read() == names);
    CHECK(heads->files_read() == 300);
    put(dir / "17.GAM", 8, 35090, 2000);
    CHECK(read().back() == "17.GAM");
    CHECK(heads->files_read() == 301);
    // A file of this moment may change again without another time: it is read every time.
    put(dir / "18.GAM", 8, 35090, 0);
    (void)read();
    (void)read();
    CHECK(heads->files_read() == 303);
}

TEST_CASE("load page: a save another program holds is told so and opens once it is free", "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-held");
    put(g.root / "SAVE1.GAM", 7, 35002, 9);
    g.session.in_game = false;
    std::unique_ptr<ui::LoadHost> host;
    {
        test::HeldFile lock(g.root / "SAVE1.GAM");
        if (!lock.holds()) {
            SKIP("this user may read everything");
        }
        host = app::make_load_host(g.options, g.session, false, true);
        REQUIRE(host->saves().lines.size() == 1);
        CHECK(host->saves().lines[0].row.state == ui::SaveRow::State::damaged);
        CHECK(bright_tag(host->saves()).empty());
    }
    CHECK(host->load(0).kind == ui::Transition::Kind::restart);
}

TEST_CASE("load page: from the set-up for several people a network game goes on, one of one player does not",
          "[app][load-page][hotseat]") {
    Game g = quiet_game("openmoo2-shelf-several");
    auto game = synthetic_game(7, 35002);
    save::set_game_mode(game, save::GameMode::network);
    REQUIRE(save::write_original_save_file(g.root / "SAVE1.GAM", game).has_value());
    put(g.root / "SAVE2.GAM", 7, 35002, 0);
    const auto alone = app::make_load_host(g.options, g.session, false, true);
    CHECK(alone->saves().lines[0].row.state == ui::SaveRow::State::network);
    CHECK(bright_tag(alone->saves()) == "Slot 2");
    const auto several = app::make_load_host(g.options, g.session, true, true);
    CHECK(several->saves().lines[0].row.state == ui::SaveRow::State::ready);
    CHECK(bright_tag(several->saves()) == "Slot 1");
}

// A folder of a network drive that does not answer: nobody waits for it.
TEST_CASE("errand: work that stands still holds up nobody and changes nothing any more", "[app][load-page]") {
    struct Gate {
        std::mutex mutex{};
        std::condition_variable opened{};
        bool open = false;
    };
    const auto gate = std::make_shared<Gate>();
    const auto touched = std::make_shared<std::atomic<bool>>(false);
    {
        const app::Errand<int> errand([gate, touched](app::Errand<int>::Room& room) {
            room.change([](int& n) { n = 1; });
            std::unique_lock lock(gate->mutex);
            gate->opened.wait(lock, [&] { return gate->open; });
            if (!room.dropped()) {
                *touched = true;
            }
        });
        CHECK_FALSE(errand.wait_for(50ms));
        errand.look([](int n, bool done) {
            CHECK(n == 1);
            CHECK_FALSE(done);
        });
    }  // given up here, without waiting
    CHECK_FALSE(app::wait_for_errands(20ms));
    {
        const std::scoped_lock lock(gate->mutex);
        gate->open = true;
    }
    gate->opened.notify_all();
    CHECK(app::wait_for_errands(10s));
    CHECK_FALSE(*touched);
    const app::Errand<int> fails([](app::Errand<int>::Room& /*room*/) { throw std::runtime_error("broken"); });
    fails.wait();
    CHECK(app::wait_for_errands(10s));
}
