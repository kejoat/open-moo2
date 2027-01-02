// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the Remake's page LOAD finds (#1800, docs/design/load-page.md): the places of saves, folders of the computer,
// and that nothing there is changed. Synthetic data only; every folder is a temporary one.
#include "openmoo2/app/load_page.hpp"

#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../campaign/campaign_support.hpp"
#include "../held_file.hpp"
#include "../held_folder.hpp"
#include "../long_folder.hpp"
#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/deleted_saves.hpp"
#include "openmoo2/app/errand.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/playthrough_names.hpp"
#include "openmoo2/app/save_page.hpp"
#include "openmoo2/app/save_shelf.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/content/computer_places.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/long_path.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/ui/delete_box.hpp"
#include "openmoo2/ui/load_screen.hpp"
#include "openmoo2/ui/save_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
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

// A click in the middle of a field of the page.
ui::Transition click_on(ui::LoadScreen& screen, render::Rect at) {
    ui::InputEvent e;
    e.button = ui::MouseButton::left;
    e.clicks = 1;
    e.pos = {at.x + at.w / 2, at.y + at.h / 2};
    e.type = ui::InputEvent::Type::mouse_down;
    ui::Transition down = screen.handle(e);
    e.type = ui::InputEvent::Type::mouse_up;
    ui::Transition up = screen.handle(e);
    return down.kind != ui::Transition::Kind::stay ? std::move(down) : std::move(up);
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

TEST_CASE("load page: the save written last stands first, whatever kind of file it is", "[app][load-page]") {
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
    CHECK(tags_of(lines) == std::vector<std::string>{"Slot 3", "Automatic 2", "Quick", "Slot 3, older", "my copy.gam",
                                                     "Slot 1", "Slot 5"});
    CHECK(lines.lines[0].row.name == "newer");
    CHECK(lines.lines[6].row.state == ui::SaveRow::State::damaged);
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
    CHECK(tags_of(host->saves()) == std::vector<std::string>{"Schnell", "Platz 1"});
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
    CHECK(tags_of(host->saves()) == std::vector<std::string>{"Slot 10", "Slot 2"});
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
    CHECK(lines.path == content::to_utf8(stick / "games"));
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
    put(g.root / "SAVE2.GAM", 7, 35002, 1);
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
        bool reached = false;  // the work stands at the gate
    };
    const auto gate = std::make_shared<Gate>();
    const auto touched = std::make_shared<std::atomic<bool>>(false);
    {
        const app::Errand<int> errand([gate, touched](app::Errand<int>::Room& room) {
            room.change([](int& n) { n = 1; });
            std::unique_lock lock(gate->mutex);
            gate->reached = true;
            gate->opened.notify_all();
            gate->opened.wait(lock, [&] { return gate->open; });
            if (!room.dropped()) {
                *touched = true;
            }
        });
        {
            // On a busy PC the thread may begin late: what it has done is looked at when it stands at the gate (#1938).
            std::unique_lock lock(gate->mutex);
            REQUIRE(gate->opened.wait_for(lock, 60s, [&] { return gate->reached; }));
        }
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
    CHECK(app::wait_for_errands(60s));
    CHECK_FALSE(*touched);
    const app::Errand<int> fails([](app::Errand<int>::Room& /*room*/) { throw std::runtime_error("broken"); });
    fails.wait();
    CHECK(app::wait_for_errands(60s));
}

TEST_CASE("playthroughs: saves are grouped by their game, the one played last first (#1802)", "[app][load-page]") {
    Game g = quiet_game("openmoo2-games");
    // Two games, one of them in both formats; a damaged file.
    put(g.root / "SAVE1.GAM", 7, 35002, 9, "one");
    put(g.root / "SAVE2.GAM", 7, 35050, 4, "one later");
    put(g.root / "SAVE3.GAM", 8, 35200, 2, "two");
    put(g.root / "SAVE7.GAM", 7, 35030, 1, "one again");
    std::ofstream(g.root / "SAVE5.GAM") << "damaged";
    const auto before = state_of_folder(g.root);
    const auto host = app::make_load_host(g.options, g.session, false, true);
    REQUIRE(host->first_page() == ui::LoadPage::games);
    const ui::LoadGames games = host->games();
    REQUIRE(games.games.size() == 3);
    CHECK(games.note == "2 playthroughs found");
    CHECK(games.games[0].saves == 3);
    CHECK(games.games[1].saves == 1);
    CHECK(games.games[2].title == "Other files");
    CHECK(games.games[2].stars.empty());
    CHECK_FALSE(games.games[0].stars.empty());
    // The list of a game has its slots with their numbers.
    host->take_game(0);
    CHECK(tags_of(host->saves()) == std::vector<std::string>{"Slot 7", "Slot 2", "Slot 1"});
    CHECK(bright_tag(host->saves()) == "Slot 7");
    g.session.options.last_slot = 3;  // of the other game
    CHECK(bright_tag(host->saves()) == "Slot 7");
    host->take_game(1);
    CHECK(tags_of(host->saves()) == std::vector<std::string>{"Slot 3"});
    host->take_game(2);
    CHECK(tags_of(host->saves()) == std::vector<std::string>{"Slot 5"});
    CHECK(state_of_folder(g.root) == before);
    host->take_game(1);
    REQUIRE(host->load(0).kind == ui::Transition::Kind::restart);
    CHECK(g.session.save->header.stardate_x10 == 35200);
}

TEST_CASE("playthroughs: only one, and the page is passed over; nothing stays out of reach (#1802)",
          "[app][load-page]") {
    Game g = quiet_game("openmoo2-games-one");
    put(g.root / "SAVE1.GAM", 7, 35002, 9);
    put(g.root / "SAVE2.GAM", 7, 35050, 4);
    std::ofstream(g.root / "SAVE5.GAM") << "damaged";
    const auto host = app::make_load_host(g.options, g.session, false, true);
    CHECK(host->first_page() == ui::LoadPage::saves);
    CHECK(tags_of(host->saves()) == std::vector<std::string>{"Slot 5", "Slot 2", "Slot 1"});
    // Another place begins anew, with its own games.
    put(g.root / "KEPT1.GAM", 21, 35010, 3);
    put(g.root / "KEPT2.GAM", 22, 35010, 2);
    CHECK(host->take_place(place_named(*host, "Backups")) == ui::LoadPage::games);
    CHECK(host->games().games.size() == 2);
    CHECK(host->take_place(place_named(*host, "Current Saves")) == ui::LoadPage::saves);
}

TEST_CASE("playthroughs: a campaign is one over all its maps and has its name (#1802)", "[app][load-page][campaign]") {
    Game g = quiet_game("openmoo2-games-campaign");
    const auto package = campaign::open_package(test::small_files());
    REQUIRE(package.has_value());
    campaign::Run run = campaign::start_run(**package, campaign::Level::normal, 5);
    save::Sidecar settings;
    settings.mode = kRemake;
    settings.campaign_files = campaign::pack_files((*package)->files);
    for (int map = 1; map <= 2; ++map) {
        settings.campaign_run = campaign::run_lines(run);
        const fs::path file = g.root / ("SAVE" + std::to_string(map) + ".omsave");
        REQUIRE(save::write_remake_game(file, synthetic_game(static_cast<std::uint32_t>(30 + map), 35040), settings,
                                        save::kOriginNewGame, {})
                    .empty());
        run.results.push_back({.station = "before", .result = "won", .turns = 9});
    }
    put(g.root / "SAVE3.GAM", 7, 35002, 9);
    const auto host = app::make_load_host(g.options, g.session, false, true);
    REQUIRE(host->games().games.size() == 2);
    const ui::LoadGame game = host->games().games[0];
    CHECK(game.saves == 2);
    CHECK_FALSE(game.title.empty());
    CHECK(game.lines.at(0).starts_with("Campaign, map "));
}

// Everybody at this computer reads the page (#572, #705).
TEST_CASE("playthroughs: a game of several people tells nothing about one of them (#1802)",
          "[app][load-page][hotseat]") {
    Game g = quiet_game("openmoo2-games-several");
    const auto write = [&g](const char* name, std::uint32_t seed, bool several, bool colony) {
        auto game = synthetic_game(seed, 35002);
        game.players[0].leader = "Rulername";
        save::set_game_mode(game, several ? save::GameMode::hotseat : save::GameMode::single);
        for (std::size_t i = 0; i < 2; ++i) {
            game.players[i].raw[save::kSeatEliminatedOffset] = 0;
            game.players[i].raw[save::kSeatControlOffset] = i == 0 || several ? save::kHumanControl : 0;
        }
        if (colony) {
            game.colonies[0].owner = 0;
            game.colonies[0].raw[0] = 0;
            game.colonies[0].raw[6] = 0;
            game.colonies[0].planet = 0;
        }
        REQUIRE(save::write_original_save_file(g.root / name, game).has_value());
        fs::last_write_time(g.root / name, fs::file_time_type::clock::now() - 5h);
    };
    write("SAVE1.GAM", 7, true, true);
    write("SAVE2.GAM", 7, true, false);
    write("SAVE3.GAM", 8, false, true);
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        const auto host = app::make_load_host(g.options, g.session, false, true);
        const auto games = host->games().games;
        REQUIRE(games.size() == 2);
        const auto several = std::ranges::find(games, std::size_t{2}, &ui::LoadGame::saves);
        const auto alone = std::ranges::find(games, std::size_t{1}, &ui::LoadGame::saves);
        REQUIRE(several != games.end());
        REQUIRE(alone != games.end());
        CHECK(several->title.starts_with("2 "));
        CHECK(std::ranges::none_of(several->stars, &ui::LoadGame::Star::own));
        for (const std::string& line : several->lines) {
            INFO(line);
            CHECK(line.find("Rulername") == std::string::npos);
            CHECK(line.find("olon") == std::string::npos);  // colonies, Kolonien
            CHECK(line.find("ystem") == std::string::npos);
            CHECK(line.find("met") == std::string::npos);
        }
        CHECK(alone->title.starts_with("Rulername"));
        CHECK(alone->lines.back().starts_with("1 "));
    }
}

// The page opens while a slow drive is still read: what the list shows then stands at the same places later (review).
TEST_CASE("load page: a list has the same order whether it was opened before or after all was read",
          "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-slow");
    g.options.headless = false;  // as in a window: nobody waits for the drive
    put(g.root / "SAVE1.GAM", 7, 35001, 9);
    put(g.root / "SAVE2.GAM", 7, 35002, 3);
    put(g.root / "SAVE8.GAM", 7, 35003, 1);
    std::ofstream(g.root / "SAVE5.GAM") << "damaged";
    fs::last_write_time(g.root / "SAVE5.GAM", fs::file_time_type::clock::now() - 20h);
    struct Gate {
        std::mutex mutex{};
        std::condition_variable moved{};
        int files = 2;  // so many may be read
    };
    const auto gate = std::make_shared<Gate>();
    g.session.save_heads = std::make_shared<app::SaveHeads>();
    g.session.save_heads->set_delay([gate] {
        std::unique_lock lock(gate->mutex);
        gate->moved.wait_for(lock, 60s, [&] { return gate->files > 0; });
        --gate->files;
    });
    const auto host = app::make_load_host(g.options, g.session, false, true);
    REQUIRE(host->first_page() == ui::LoadPage::games);  // it may have more than one
    for (int n = 0; n < 3000 && (host->games().games.empty() || host->games().games[0].saves < 2); ++n) {
        std::this_thread::sleep_for(10ms);  // the two files that may be read
    }
    REQUIRE(host->games().games.size() == 1);
    host->take_game(0);
    const auto early = tags_of(host->saves());
    CHECK(early == std::vector<std::string>{"Slot 8", "Slot 2"});
    {
        const std::scoped_lock lock(gate->mutex);
        gate->files = 1000;
    }
    gate->moved.notify_all();
    REQUIRE(app::wait_for_errands(60s));
    CHECK(host->changed());
    const auto later = tags_of(host->saves());
    CHECK(later == std::vector<std::string>{"Slot 8", "Slot 2", "Slot 1"});
    // The damaged file is an entry of its own there, for the playthroughs were shown.
    REQUIRE(host->games().games.size() == 2);
    CHECK(host->games().games.back().title == "Other files");
    // The next opening, with everything known.
    g.options.headless = true;
    const auto again = app::make_load_host(g.options, g.session, false, true);
    again->take_game(0);
    CHECK(tags_of(again->saves()) == later);
}

// #572: also the lines of the saves, wherever they come from.
TEST_CASE("load page: no line names one of several people", "[app][load-page][hotseat]") {
    Game g = quiet_game("openmoo2-shelf-nameless");
    const fs::path elsewhere = g.root.parent_path() / "elsewhere";
    fs::create_directories(elsewhere);
    const auto write = [](const fs::path& file, const std::string& name) {
        auto game = synthetic_game(7, 35002);
        game.players[0].leader = "Rulername";
        game.players[0].race = "Secretrace";
        game.players[1].leader = "Othername";
        game.players[1].race = "Otherrace";
        game.header.description = name;
        save::set_game_mode(game, save::GameMode::hotseat);
        for (std::size_t i = 0; i < 2; ++i) {
            game.players[i].raw[save::kSeatEliminatedOffset] = 0;
            game.players[i].raw[save::kSeatControlOffset] = save::kHumanControl;
        }
        REQUIRE(save::write_original_save_file(file, game).has_value());
    };
    for (const fs::path& dir : {g.root, elsewhere}) {
        write(dir / "KEPT1.GAM", "(Auto Save)");
        write(dir / "SAVE2.GAM.backup", "Rulername, Secretrace, 3 colonies");
        write(dir / "SAVE1.GAM", "Othername, Otherrace, 1 colony");  // the name the original gives
        write(dir / "SAVE3.GAM", "our evening");
    }
    g.session.options.load_folder = content::to_utf8(elsewhere);
    for (const char* place : {"Current Saves", "Backups", "Last Folder"}) {
        const auto host = app::make_load_host(g.options, g.session, false, true);
        (void)host->take_place(place_named(*host, place));
        const ui::LoadLines lines = host->saves();
        INFO(place);
        CHECK(lines.lines.size() == (std::string{place} == "Last Folder" ? 4U : 2U));
        CHECK(lines.note.find("ername") == std::string::npos);  // of a ruler
        for (const ui::LoadLine& line : lines.lines) {
            INFO(line.tag << ": " << line.row.name);
            CHECK(line.row.name.find("Ruler") == std::string::npos);
            CHECK(line.row.name.find("Other") == std::string::npos);
            CHECK((line.tag.find('3') == std::string::npos || line.row.name == "our evening"));  // his own words stay
        }
    }
}

TEST_CASE("load page: a folder past 300 letters is read, its saves load, and saving goes there (#2094)",
          "[app][load-page][long-path]") {
    if (!long_paths_usable()) {
        REQUIRE_FALSE(test::windows_has_long_paths());  // else the manifest is lost
        SKIP("long paths are switched off in this Windows");
    }
    Game g = quiet_game("openmoo2-shelf-long");
    const fs::path deep = test::long_folder(g.root.parent_path() / "far");
    put(deep / u8"Жук.GAM", 9, 35007, 1);
    g.session.options.load_folder = content::to_utf8(deep.parent_path());
    const auto host = app::make_load_host(g.options, g.session, false, true);
    (void)host->take_place(host->places().size() - 1);
    host->enter_folder(line_named(host->folder(), content::to_utf8(deep.filename())));
    const ui::FolderLines folder = host->folder();
    CHECK(folder.can_take);
    CHECK(folder.lines.size() == 1);
    host->take_folder();
    REQUIRE(host->saves().lines.size() == 1);
    CHECK(host->load(0).kind == ui::Transition::Kind::restart);
    // The player's own folder that deep: a slot, the settings and a campaign.
    g.session.save_dir = deep;
    CHECK(app::save_to_slot(g.session, 3, "far away").empty());
    CHECK(app::read_save_slot(deep / "SAVE3.omsave", 3).state == app::SlotState::ready);
    app::SettingsFile settings{deep / "openmoo2.ini"};
    CHECK(settings.save(ComfortSettings{}).empty());
    CHECK(fs::exists(deep / "openmoo2.ini"));
    fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "docs" / "design" / "campaign-format" / "one-map", deep / "campaign",
             fs::copy_options::recursive);
    CHECK(campaign::read_folder(deep / "campaign").has_value());
}

TEST_CASE("load page: where Windows refuses long paths the folder says so, not that it is gone (#2094)",
          "[app][load-page][long-path]") {
    Game g = quiet_game("openmoo2-shelf-too-long");
    const fs::path deep = test::long_folder(g.root.parent_path() / "far");  // never made: the system cannot open it
    g.session.options.load_folder = content::to_utf8(deep);
    const LongPathsAssumedOff off;
    const auto host = app::make_load_host(g.options, g.session, false, true);
    (void)host->take_place(place_named(*host, "Last Folder"));
    CHECK(host->saves().note.find("too long") != std::string::npos);
}

TEST_CASE("load page: the only save of a playthrough goes while the list is open: back to the playthroughs (#2095)",
          "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-gone");
    g.session.in_game = false;  // else the running game is saved first, one more save of the first playthrough
    put(g.root / "SAVE1.GAM", 7, 35001, 1);
    put(g.root / "SAVE2.GAM", 8, 35002, 2);
    ui::LoadScreen screen(nullptr, app::make_load_host(g.options, g.session, false, true), Language::english);
    REQUIRE(screen.page() == ui::LoadPage::games);
    click_on(screen, ui::load_button_rect(screen.page(), ui::LoadButton::load));
    REQUIRE(screen.page() == ui::LoadPage::saves);
    REQUIRE(screen.saves().lines.size() == 1);
    SECTION("the file is gone") {
        fs::remove(g.root / "SAVE1.GAM");
    }
    SECTION("the file is damaged") {
        std::ofstream(g.root / "SAVE1.GAM", std::ios::binary | std::ios::trunc) << "cut";
    }
    // A box says what is wrong; these synthetic data have no pictures for one.
    CHECK(click_on(screen, ui::load_row_rect(ui::LoadPage::saves, 0)).kind != ui::Transition::Kind::restart);
    CHECK(screen.page() == ui::LoadPage::games);
    CHECK_FALSE(screen.games().games.empty());
}

TEST_CASE("load page: a save that another program holds keeps its line in its playthrough (#2095)",
          "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-held-line");
    g.session.in_game = false;  // else the running game is saved first, one more save of the first playthrough
    put(g.root / "SAVE1.GAM", 7, 35001, 1);
    put(g.root / "SAVE2.GAM", 8, 35002, 2);
    ui::LoadScreen screen(nullptr, app::make_load_host(g.options, g.session, false, true), Language::english);
    click_on(screen, ui::load_button_rect(screen.page(), ui::LoadButton::load));
    REQUIRE(screen.saves().lines.size() == 1);
    // Written again since it was read, so it has to be read once more, and cannot be.
    fs::last_write_time(g.root / "SAVE1.GAM", fs::file_time_type::clock::now() - 30min);
    {
        const test::HeldFile held(g.root / "SAVE1.GAM");
        if (!held.holds()) {
            SKIP("this system cannot hold a file");
        }
        CHECK(click_on(screen, ui::load_row_rect(ui::LoadPage::saves, 0)).kind != ui::Transition::Kind::restart);
        CHECK(screen.page() == ui::LoadPage::saves);
        CHECK(screen.saves().lines.size() == 1);
    }
    CHECK(click_on(screen, ui::load_row_rect(ui::LoadPage::saves, 0)).kind == ui::Transition::Kind::restart);
}

// A name that makes the path of `dir / name.GAM` exactly this long.
namespace {
fs::path padded(const fs::path& dir, std::size_t letters) {
    const std::size_t rest = (dir / ".GAM").native().size();
    REQUIRE(letters > rest);
    return dir / (std::string(letters - rest, 'x') + ".GAM");
}
}  // namespace

TEST_CASE("load page: one save with too long a path is counted, the others stay (#2094)",
          "[app][load-page][long-path]") {
    if (!long_paths_usable()) {
        REQUIRE_FALSE(test::windows_has_long_paths());  // else the manifest is lost
        SKIP("long paths are switched off in this Windows: the file cannot be made");
    }
    Game g = quiet_game("openmoo2-shelf-one-long");
    const fs::path dir = g.root.parent_path() / "picked";
    put(dir / "SAVE1.GAM", 7, 35001, 1);
    put(padded(dir, 270), 8, 35002, 2);
    fs::copy_file(dir / "SAVE1.GAM", fs::path(padded(dir, 270)) += ".backup");
    const LongPathsAssumedOff off;
    g.session.save_dir = dir;
    g.session.options.load_folder = content::to_utf8(dir);
    // A chosen folder shows its backups too, so both count there; Current Saves leaves a backup to Backups.
    const std::pair<const char*, const char*> places[] = {
        {"Last Folder", "2 saves are not shown: their path is too long."},
        {"Current Saves", "1 save is not shown: its path is too long."}};
    for (const auto& [place, note] : places) {
        INFO(place);
        const auto host = app::make_load_host(g.options, g.session, false, true);
        (void)host->take_place(place_named(*host, place));
        const ui::LoadLines lines = host->saves();
        CHECK(lines.lines.size() == 1);
        CHECK(lines.note == note);
    }
    const auto host = app::make_load_host(g.options, g.session, false, true);
    (void)host->take_place(place_named(*host, "Backups"));
    CHECK(host->saves().note == "1 save is not shown: its path is too long.");
}

TEST_CASE("load page: Backups of a folder that cannot be listed for its length says so (#2094)",
          "[app][load-page][long-path]") {
    if (!long_paths_usable()) {
        REQUIRE_FALSE(test::windows_has_long_paths());  // else the manifest is lost
        SKIP("long paths are switched off in this Windows: the folder cannot be made");
    }
    Game g = quiet_game("openmoo2-shelf-long-backups");
    const fs::path deep = test::long_folder(g.root.parent_path() / "far");
    put(deep / "SAVE1.GAM.backup", 7, 35001, 1);
    g.session.save_dir = deep;
    const LongPathsAssumedOff off;
    const auto host = app::make_load_host(g.options, g.session, false, true);
    (void)host->take_place(place_named(*host, "Backups"));
    CHECK(host->saves().lines.empty());
    CHECK(host->saves().note == "1 save is not shown: its path is too long.");
}

TEST_CASE("load page: an original save whose companion's path is too long is not loaded without it (#2094)",
          "[app][load-page][long-path]") {
    if (!long_paths_usable()) {
        REQUIRE_FALSE(test::windows_has_long_paths());  // else the manifest is lost
        SKIP("long paths are switched off in this Windows: the file cannot be made");
    }
    const fs::path dir = test::unique_root("openmoo2-long-companion");
    const fs::path file = padded(dir, 255);  // its companion has 264 letters
    put(file, 7, 35001, 1);
    const fs::path companion = save::sidecar_path(file);
    const LongPathsAssumedOff off;
    CHECK(app::read_save_slot(file, 1).state == app::SlotState::ready);  // it never had one
    std::ofstream(companion) << "anything";
    const app::SaveSlot slot = app::read_save_slot(file, 1);
    CHECK(slot.state == app::SlotState::damaged);
    CHECK(slot.trouble == app::SaveTrouble::too_long);
}

TEST_CASE("load page: no place calls a folder empty that does not say what is in it (#2238)", "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-closed");
    const fs::path original = g.root.parent_path() / "original", automatic = g.root.parent_path() / "automatic";
    for (const fs::path& dir : {original, automatic}) {
        put(dir / "SAVE1.GAM", 7, 35001, 1);
    }
    put(g.root / "SAVE2.GAM", 7, 35002, 2);
    put(g.root / "KEPT1.GAM", 7, 35003, 3);
    g.session.original_save_dirs = {original};
    const auto note = [&g](const std::string& english, const std::string& german, bool german_words) {
        g.session.language = german_words ? Language::german : Language::english;
        const auto host = app::make_load_host(g.options, g.session, false, true);
        (void)host->take_place(place_named(*host, german_words ? german : english));
        return std::pair{host->saves().note, host->saves().lines.size()};
    };
    const std::pair<std::string, std::string> places[] = {{"Current Saves", "Aktuelle Spielst\xC3\xA4nde"},
                                                          {"Backups", "Sicherungen"},
                                                          {"Original Game", "Originalspiel"}};
    using Told = std::pair<std::string, std::size_t>;
    {
        const test::HeldFolder own(g.root), other(original);
        if (!own.holds()) {
            SKIP("this user may read everything");
        }
        for (const auto& [english, german] : places) {
            INFO(english);
            CHECK(note(english, german, false) == Told{"This folder cannot be opened.", 0});
            CHECK(note(english, german, true) == Told{"Dieser Ordner l\xC3\xA4sst sich nicht \xC3\xB6"
                                                      "ffnen.",
                                                      0});
        }
    }
    // One of two folders: what was found stays, and the line says that it is not all.
    g.session.auto_save_dir = automatic;
    {
        const test::HeldFolder held(automatic);
        for (std::size_t i = 0; i < 2; ++i) {
            INFO(places[i].first);
            CHECK(note(places[i].first, places[i].second, false) ==
                  Told{"Not all saves are shown: a folder cannot be opened.", 1});
            CHECK(note(places[i].first, places[i].second, true).first.starts_with("Nicht alle Spielst"));
        }
    }
    CHECK(note("Current Saves", "", false) == Told{"", 2});
    // The folder of the original game went with its stick.
    fs::remove_all(original);
    CHECK(note("Original Game", "", false).first.starts_with("This folder is not there."));
}

TEST_CASE(
    "load page: an own folder that waits for the first save is empty, one on a drive that is gone is not there "
    "(#2238)",
    "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-no-drive");
    g.session.save_dir = g.root / "new" / "saves";
    for (const char* place : {"Current Saves", "Backups"}) {
        const auto host = app::make_load_host(g.options, g.session, false, true);
        (void)host->take_place(place_named(*host, place));
        CHECK(host->saves().note.starts_with("There are no saved games here."));
    }
    CHECK_FALSE(fs::exists(g.root / "new"));
    fs::path gone{"/no-such-stick/saves"};
#if defined(_WIN32)
    gone.clear();
    for (char letter = 'Z'; letter > 'C' && gone.empty(); --letter) {
        std::error_code ec;
        if (const fs::path drive = std::string{letter} + ":\\"; !fs::exists(drive, ec)) {
            gone = drive / "saves";
        }
    }
#endif
    if (gone.empty() || app::lost_save_folder_text(gone, Language::english).empty()) {
        SKIP("every drive is there, or this user may write everywhere");
    }
    g.session.save_dir = gone;
    for (const char* place : {"Current Saves", "Backups"}) {
        const auto host = app::make_load_host(g.options, g.session, false, true);
        (void)host->take_place(place_named(*host, place));
        CHECK(host->saves().note.starts_with("This folder is not there."));
    }
}

TEST_CASE("load page: a save that is there in two letter cases has two lines (#2237)",
          "[app][load-page][letter-case]") {
    Game g = quiet_game("openmoo2-shelf-twins");
    const fs::path original = g.root.parent_path() / "original";
    for (const fs::path& dir : {g.root, original}) {
        put(dir / "save1.gam", 7, 35001, 1);
        put(dir / "SAVE1.GAM", 7, 35002, 9);
    }
    if (std::distance(fs::directory_iterator(g.root), fs::directory_iterator{}) == 1) {
        SKIP("this disk takes both names for one");
    }
    g.session.original_save_dirs = {original};
    for (const char* place : {"Current Saves", "Original Game"}) {
        INFO(place);
        const auto host = app::make_load_host(g.options, g.session, false, true);
        (void)host->take_place(place_named(*host, place));
        CHECK(tags_of(host->saves()) == std::vector<std::string>{"Slot 1", "SAVE1.GAM"});
        CHECK(host->saves().lines.at(0).row.stardate.find("3500.1") != std::string::npos);
    }
}

TEST_CASE("load page: the open page follows a language chosen over it (#2240)", "[app][load-page][language]") {
    Game g = quiet_game("openmoo2-shelf-language");
    put(g.root / "SAVE3.GAM", 7, 35001, 1);
    put(g.root / "QUICKSAVE.GAM", 8, 35002, 2);
    std::ofstream(g.root / "SAVE5.GAM") << "damaged";
    const auto host = app::make_load_host(g.options, g.session, false, true);
    const auto english = [&] {
        CHECK(tags_of(host->saves()) == std::vector<std::string>{"Slot 5", "Slot 3", "Quick"});
        CHECK(host->saves().title == "Current Saves");
        CHECK(host->games().note == "2 playthroughs found");
    };
    CHECK_FALSE(host->changed());
    english();
    g.session.language = Language::german;
    CHECK(host->changed());
    CHECK_FALSE(host->changed());
    CHECK(tags_of(host->saves()) == std::vector<std::string>{"Platz 5", "Platz 3", "Schnell"});
    CHECK(host->saves().title == "Aktuelle Spielst\xC3\xA4nde");
    CHECK(host->games().note == "2 Partien gefunden");
    CHECK(host->games().games.back().title == "Andere Dateien");
    g.session.language = Language::english;
    CHECK(host->changed());
    english();
}

TEST_CASE("load page: a save without a name that stands in no slot has words without a number (#2241)",
          "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-unnamed");
    const fs::path stick = g.root.parent_path() / "stick";
    put(stick / "SAVE10.GAM", 7, 35000, 1);
    put(g.root / "SAVE10.GAM", 7, 35000, 1);
    g.session.options.load_folder = content::to_utf8(stick);
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        const std::string words = language == Language::german ? "Spielstand ohne Namen" : "Saved game without a name";
        const auto host = app::make_load_host(g.options, g.session, false, true);
        REQUIRE(host->saves().lines.size() == 1);
        CHECK(host->saves().lines[0].tag.ends_with(" 10"));
        CHECK(host->saves().lines[0].row.name != words);  // in a slot the original's, with its number
        (void)host->take_place(place_named(*host, language == Language::german ? "Letzter Ordner" : "Last Folder"));
        REQUIRE(host->saves().lines.size() == 1);
        CHECK(host->saves().lines[0].row.name == words);
    }
}

TEST_CASE("playthroughs: none, one and several have their own words (#2242)", "[app][load-page]") {
    Game g = quiet_game("openmoo2-games-count");
    std::ofstream(g.root / "SAVE5.GAM") << "damaged";
    const auto notes = [&g] {
        std::vector<std::string> out;
        for (const Language language : {Language::english, Language::german}) {
            g.session.language = language;
            out.push_back(app::make_load_host(g.options, g.session, false, true)->games().note);
        }
        return out;
    };
    CHECK(notes() == std::vector<std::string>{"No playthrough found", "Keine Partie gefunden"});
    put(g.root / "SAVE1.GAM", 7, 35001, 1);
    CHECK(notes() == std::vector<std::string>{"1 playthrough found", "1 Partie gefunden"});
    put(g.root / "SAVE2.GAM", 8, 35001, 1);
    CHECK(notes() == std::vector<std::string>{"2 playthroughs found", "2 Partien gefunden"});
}

TEST_CASE("load page: UP leads one folder up however the save folder is written (#2243)", "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-up");
    fs::create_directories(g.root / "inner");
    const std::string above = content::to_utf8(g.root.parent_path());
    for (const fs::path& written :
         {g.root, g.root / "", g.root / ".", g.root / "." / "", g.root.parent_path() / "." / "saves",
          g.root / "inner" / "..", g.root / "inner" / ".." / ""}) {
        INFO(content::to_utf8(written));
        g.session.save_dir = written;
        const auto host = app::make_load_host(g.options, g.session, false, true);
        REQUIRE(host->take_place(host->places().size() - 1) == ui::LoadPage::folders);
        CHECK(fs::equivalent(content::from_utf8(host->folder().path), g.root));
        CHECK(host->folder().path.ends_with("saves"));
        host->leave_folder();
        CHECK(fs::equivalent(content::from_utf8(host->folder().path), content::from_utf8(above)));
        CHECK(line_named(host->folder(), "saves") < host->folder().lines.size());
    }
    // From a drive the places of the computer follow, as before.
    g.session.save_dir = g.root.root_path();
    const auto host = app::make_load_host(g.options, g.session, false, true);
    (void)host->take_place(host->places().size() - 1);
    CHECK(host->folder().path == content::to_utf8(g.root.root_path()));
    host->leave_folder();
    CHECK(host->folder().path.empty());
}

TEST_CASE("load page: a drive that goes while its saves are read is not empty (#2238)", "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-pulled");
    const fs::path stick = g.root.parent_path() / "stick";
    g.session.save_dir = stick;
    struct Case {
        int left;  // so many files are read before the folder goes
        const char* note;
    };
    for (const auto& [left, note] :
         {Case{0, "This folder is not there."}, Case{2, "Not all saves are shown: a folder cannot be opened."}}) {
        INFO("read before: " << left);
        for (int n = 1; n <= 4; ++n) {
            put(stick / ("SAVE" + std::to_string(n) + ".GAM"), 7, 35001, n);
        }
        const auto count = std::make_shared<std::atomic<int>>(left);
        g.session.save_heads = std::make_shared<app::SaveHeads>();
        g.session.save_heads->set_delay([count, stick] {
            if ((*count)-- == 0) {
                fs::remove_all(stick);
            }
        });
        const auto host = app::make_load_host(g.options, g.session, false, true);
        CHECK(host->saves().lines.size() == static_cast<std::size_t>(left));
        CHECK(host->saves().note.starts_with(note));
    }
    // One file alone that goes: nothing to tell.
    for (int n = 1; n <= 2; ++n) {
        put(stick / ("SAVE" + std::to_string(n) + ".GAM"), 7, 35001, n);
    }
    g.session.save_heads = std::make_shared<app::SaveHeads>();
    g.session.save_heads->set_delay([stick] { fs::remove(stick / "SAVE1.GAM"); });
    const auto host = app::make_load_host(g.options, g.session, false, true);
    CHECK(host->saves().lines.size() == 1);
    CHECK(host->saves().note.empty());
}

#if !defined(_WIN32)
TEST_CASE("load page: a folder that lists its files and opens none is not empty (#2238)", "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-no-way-in");
    put(g.root / "SAVE1.GAM", 7, 35001, 1);
    fs::permissions(g.root, fs::perms::owner_read);
    if (std::ifstream(g.root / "SAVE1.GAM").is_open()) {
        fs::permissions(g.root, fs::perms::owner_all);
        SKIP("this user may read everything");
    }
    const auto host = app::make_load_host(g.options, g.session, false, true);
    CHECK(host->saves().note == "This folder cannot be opened.");
    fs::permissions(g.root, fs::perms::owner_all);
}
#endif

TEST_CASE("load page: a save folder that is a link to nowhere or a file is not there (#2238)", "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-dead-link");
    const fs::path link = g.root / "link", file = g.root / "file";
    std::ofstream(file) << "x";
    std::vector<fs::path> cases{file, file / "saves"};
    std::error_code ec;
    fs::create_directory_symlink(g.root / "stick", link, ec);
    if (!ec) {  // Windows allows it only to some users
        cases.insert(cases.end(), {link, link / "", link / "saves"});
    }
    for (const fs::path& dir : cases) {
        INFO(content::to_utf8(dir));
        CHECK_FALSE(app::lost_save_folder_text(dir, Language::english).empty());
        g.session.save_dir = dir;
        for (const char* place : {"Current Saves", "Backups"}) {
            const auto host = app::make_load_host(g.options, g.session, false, true);
            (void)host->take_place(place_named(*host, place));
            const std::string note = host->saves().note;
            INFO(note);  // of a file each system says it in its own way
            CHECK((note.starts_with("This folder is not there.") ||
                   (dir == file && note == "This folder cannot be opened.")));
        }
    }
    if (!ec) {  // the drive is back
        fs::create_directories(g.root / "stick");
        CHECK(app::lost_save_folder_text(link, Language::english).empty());
        CHECK(app::lost_save_folder_text(link / "saves", Language::english).empty());
    }
}

TEST_CASE("load page: a list that breaks off says so, and what was found can be opened (#2238)", "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-breaks-off");
    for (int n = 1; n <= 4; ++n) {
        put(g.root / ("SAVE" + std::to_string(n) + ".GAM"), 7, 35001, n);
    }
    g.session.options.load_folder = content::to_utf8(g.root);
    const app::ListBreaksOff after(2);
    const auto host = app::make_load_host(g.options, g.session, false, true);
    CHECK(host->saves().note == "Not all saves are shown: a folder cannot be opened.");
    (void)host->take_place(place_named(*host, "Last Folder"));
    CHECK(host->saves().lines.size() == 2);
    CHECK(host->saves().note == "Not all saves are shown: a folder cannot be opened.");
    (void)host->take_place(host->places().size() - 1);
    const ui::FolderLines folder = host->folder();
    CHECK(folder.lines.size() == 2);
    CHECK(folder.note == "Not everything is listed: the folder broke off.");
    CHECK(folder.can_take);
    host->take_folder();
    CHECK(host->saves().lines.size() == 2);
}

TEST_CASE("load page: UP leads up also before the folder is read (#2243)", "[app][load-page]") {
    Game g = quiet_game("openmoo2-shelf-up-early");
    fs::create_directories(g.root / "inner");
    g.session.options.load_folder = content::to_utf8(g.root / "inner" / "..");
    const auto host = app::make_load_host(g.options, g.session, false, true);
    (void)host->take_place(host->places().size() - 1);
    host->leave_folder();  // the page has not asked for the folder yet
    CHECK(fs::equivalent(content::from_utf8(host->folder().path), g.root.parent_path()));
}

TEST_CASE("load page: the program's word is for its own spelling, another one shows its name (#2237)",
          "[app][load-page][letter-case]") {
    Game g = quiet_game("openmoo2-shelf-spelling");
    put(g.root / "closed.gam", 7, 35001, 1);
    put(g.root / "CLOSED.GAM", 7, 35002, 9);
    if (std::distance(fs::directory_iterator(g.root), fs::directory_iterator{}) == 1) {
        SKIP("this disk takes both names for one");
    }
    const auto host = app::make_load_host(g.options, g.session, false, true);
    CHECK(tags_of(host->saves()) == std::vector<std::string>{"closed.gam", "Closed"});
}

// ---- deleting (#2973, #2976) ----

namespace {

// A game whose data have the box of a notice, without a picture of the game.
Game asking_game(const std::string& name) {
    Game g = quiet_game(name);
    const auto part = test::square_picture(1, 3);
    const auto spot = test::RleFrame(0).run(0, {3}).done();
    const auto button = test::make_picture(1, 1, {spot, spot});
    test::write_galaxy_file(g.data / "TEXTBOX.LBX", test::make_lbx({part, part, part, button}));
    REQUIRE(app::open_galaxy_map(g.options, g.session).has_value());
    return g;
}

std::string words_of(const ui::DeleteBoxScreen& box) {
    std::string out = box.asked().question + " " + box.asked().name;
    for (const std::string& line : box.asked().lines) {
        out += " " + line;
    }
    return out + " " + box.asked().note;
}

// The page in a stack, so that its boxes can be answered.
struct OpenPage {
    ui::ScreenStack stack{};
    ui::LoadScreen* page = nullptr;
    explicit OpenPage(Game& g, Language language = Language::english) {
        auto made =
            std::make_unique<ui::LoadScreen>(nullptr, app::make_load_host(g.options, g.session, false, true), language);
        page = made.get();
        stack.push(std::move(made));
    }
    void click(render::Rect at) {
        ui::InputEvent e;
        e.button = ui::MouseButton::left;
        e.clicks = 1;
        e.pos = {at.x + at.w / 2, at.y + at.h / 2};
        e.type = ui::InputEvent::Type::mouse_down;
        stack.handle(e);
        e.type = ui::InputEvent::Type::mouse_up;
        stack.handle(e);
    }
    void button(ui::LoadButton b) { click(ui::load_button_rect(page->page(), b)); }
    void row(std::size_t visible) { click(ui::load_row_rect(page->page(), visible)); }
    void key(char c) {
        ui::InputEvent e;
        e.key = ui::Key::character;
        e.character = c;
        stack.handle(e);
        stack.tick();
    }
    [[nodiscard]] const ui::DeleteBoxScreen* box() { return dynamic_cast<const ui::DeleteBoxScreen*>(stack.top()); }
    // All words of the question that is open; empty = none is.
    [[nodiscard]] std::string question() { return box() == nullptr ? std::string{} : words_of(*box()); }
    void answer(bool yes) {
        REQUIRE(box() != nullptr);
        click(box()->button(yes));
        stack.tick();
    }
};

// The names of the files that stand in the folder itself.
std::vector<std::string> names_in(const fs::path& dir) {
    std::vector<std::string> out;
    for (const auto& e : fs::directory_iterator(dir)) {
        if (e.is_regular_file()) {
            out.push_back(content::to_utf8(e.path().filename()));
        }
    }
    std::ranges::sort(out);
    return out;
}

}  // namespace

TEST_CASE("load page: a save is deleted after a question that names it, NO changes nothing (#2976)",
          "[app][load-page][delete-saves]") {
    Game g = asking_game("openmoo2-delete-save");
    put(g.root / "SAVE1.GAM", 7, 35001, 1, "keep me");
    put(g.root / "SAVE2.GAM", 7, 35002, 2, "forget me");
    put(g.root / "SAVE2.GAM.backup", 8, 35003, 3, "another game");
    const auto before = state_of_folder(g.root);
    OpenPage open(g);
    REQUIRE(open.page->page() == ui::LoadPage::saves);
    open.button(ui::LoadButton::remove);
    open.row(1);
    const std::string asked = open.question();
    CHECK(asked.find("forget me") != std::string::npos);
    CHECK(asked.find("slot 2") != std::string::npos);
    CHECK(asked.find("3500.2") != std::string::npos);
    CHECK(asked.find("keep me") == std::string::npos);
    SECTION("NO") {
        open.answer(false);
        CHECK(open.question().empty());
        CHECK(state_of_folder(g.root) == before);
        CHECK(open.page->saves().lines.size() == 2);
    }
    SECTION("Enter alone is no YES") {
        ui::InputEvent e;
        e.key = ui::Key::enter;
        open.stack.next_key_counts();
        open.stack.handle(e);
        CHECK(state_of_folder(g.root) == before);
    }
    SECTION("YES") {
        open.answer(true);
        CHECK(names_in(g.root) == std::vector<std::string>{"SAVE1.GAM", "SAVE2.GAM.backup"});
        REQUIRE(open.page->saves().lines.size() == 1);
        CHECK(open.page->saves().lines[0].row.name == "keep me");
        // It is whole where it is now, and loads from there.
        const fs::path there = fs::directory_iterator(g.root / app::kDeletedFolder)->path();
        g.session.options.load_folder = content::to_utf8(there);
        const auto host = app::make_load_host(g.options, g.session, false, true);
        (void)host->take_place(place_named(*host, "Last Folder"));
        REQUIRE(host->saves().lines.size() == 1);
        CHECK(host->saves().lines[0].row.name == "forget me");
        CHECK_FALSE(host->saves().lines[0].can_go);  // only the own folder changes
    }
    SECTION("another program has written there meanwhile") {
        put(g.root / "SAVE2.GAM", 7, 35009, 0, "a later one");
        open.answer(true);
        CHECK(names_in(g.root) == std::vector<std::string>{"SAVE1.GAM", "SAVE2.GAM", "SAVE2.GAM.backup"});
        CHECK(open.stack.top() != open.page);  // a box says so
    }
}

TEST_CASE("load page: a slot with both formats loses the file of its line alone, and the question says so (#2976)",
          "[app][load-page][delete-saves]") {
    Game g = asking_game("openmoo2-delete-both");
    put(g.root / "SAVE3.GAM", 7, 35001, 5, "older");
    REQUIRE(app::save_to_slot(g.session, 3, "newer").empty());
    OpenPage open(g);
    open.button(ui::LoadButton::remove);
    open.row(0);
    CHECK(open.question().find("other file of this slot stays") != std::string::npos);
    open.answer(true);
    REQUIRE(open.page->saves().lines.size() == 1);
    CHECK(open.page->saves().lines[0].row.name == "older");
    CHECK(open.page->saves().lines[0].tag == "Slot 3");
}

TEST_CASE("load page: nothing can be deleted in the other places (#2976)", "[app][load-page][delete-saves]") {
    Game g = asking_game("openmoo2-delete-places");
    const fs::path original = g.root.parent_path() / "original";
    put(original / "SAVE2.GAM", 7, 35002, 9);
    put(g.root / "SAVE1.GAM", 7, 35001, 1);
    put(g.root / "KEPT1.GAM", 7, 35002, 2);
    g.session.original_save_dirs = {original};
    g.session.options.load_folder = content::to_utf8(original);
    const auto host = app::make_load_host(g.options, g.session, false, true);
    CHECK(host->saves().lines.at(0).can_go);
    for (const char* place : {"Backups", "Original Game", "Last Folder"}) {
        INFO(place);
        (void)host->take_place(place_named(*host, place));
        REQUIRE(host->saves().lines.size() == 1);
        CHECK_FALSE(host->saves().lines[0].can_go);
        CHECK(host->delete_save(0).kind == ui::Transition::Kind::stay);
    }
}

TEST_CASE("load page: a deletion the program did not end is put back before the list is read (#2973)",
          "[app][load-page][delete-saves]") {
    Game g = quiet_game("openmoo2-delete-stopped");
    put(g.root / "SAVE1.GAM", 7, 35001, 1);
    put(g.root / "SAVE2.GAM", 7, 35002, 2);
    {
        const app::AfterEachMove ends([](const fs::path& /*from*/) { return false; });
        (void)app::delete_saves(
            g.root, std::vector<app::SaveToDelete>{{g.root / "SAVE1.GAM", app::stamp_of_save(g.root / "SAVE1.GAM")},
                                                   {g.root / "SAVE2.GAM", app::stamp_of_save(g.root / "SAVE2.GAM")}});
    }
    REQUIRE(names_in(g.root).size() == 1);
    const auto host = app::make_load_host(g.options, g.session, false, true);
    CHECK(host->saves().lines.size() == 2);
}

TEST_CASE("playthroughs: one is deleted with all its saves and backups, and no file of another game (#2973)",
          "[app][load-page][delete-saves]") {
    Game g = asking_game("openmoo2-delete-game");
    put(g.root / "SAVE1.GAM", 21, 35001, 4, "mine");
    put(g.root / "SAVE10.GAM", 21, 35009, 1, "mine, newest");
    put(g.root / "QUICKSAVE.GAM", 21, 35005, 3);
    put(g.root / "KEPT1.GAM", 21, 35004, 5);
    put(g.root / "SAVE2.GAM.backup", 21, 35002, 6);
    put(g.root / "SAVE2.GAM", 22, 35020, 2, "theirs");
    put(g.root / "KEPT2.GAM", 22, 35010, 7);
    put(g.root / "SAVE1.GAM.backup", 22, 35003, 8);
    std::ofstream(g.root / "SAVE5.GAM") << "damaged";
    const std::vector<std::string> others{"KEPT2.GAM", "SAVE1.GAM.backup", "SAVE2.GAM", "SAVE5.GAM"};
    auto before = state_of_folder(g.root);
    OpenPage open(g);
    REQUIRE(open.page->page() == ui::LoadPage::games);
    REQUIRE(open.page->games().games.size() == 3);
    open.button(ui::LoadButton::remove);
    INFO(open.question());
    CHECK(open.question().find("3 saved games and 2 backups") != std::string::npos);
    SECTION("NO") {
        open.answer(false);
        CHECK(state_of_folder(g.root) == before);
        CHECK(open.page->games().games.size() == 3);
    }
    SECTION("YES") {
        open.answer(true);
        CHECK(names_in(g.root) == others);
        for (const std::string& name : others) {
            CHECK(state_of_folder(g.root)[name] == before[name]);
        }
        CHECK(names_in(fs::directory_iterator(g.root / app::kDeletedFolder)->path()) ==
              std::vector<std::string>{"KEPT1.GAM", "QUICKSAVE.GAM", "SAVE1.GAM", "SAVE10.GAM", "SAVE2.GAM.backup"});
        REQUIRE(open.page->games().games.size() == 2);
        CHECK(open.page->games().games[0].saves == 1);
    }
    SECTION("one of its saves is written while the question stands there: all stay") {
        put(g.root / "SAVE1.GAM", 21, 35011, 0, "played on");
        before = state_of_folder(g.root);
        open.answer(true);
        CHECK(names_in(g.root).size() == 9);
        CHECK(open.stack.top() != open.page);
        CHECK(state_of_folder(g.root) == before);
    }
    SECTION("one of them is open in another program: all stay") {
        {
            const test::HeldFile held(g.root / "KEPT1.GAM");
            if (!held.holds()) {
                SKIP("this login reads every file");
            }
            const InsteadOfWaiting never([] { return false; });
            open.answer(true);
        }
        CHECK(names_in(g.root).size() == 9);
        CHECK(open.stack.top() != open.page);
    }
}

TEST_CASE("playthroughs: other files are no playthrough and cannot be deleted as one (#2973)",
          "[app][load-page][delete-saves]") {
    Game g = quiet_game("openmoo2-delete-others");
    put(g.root / "SAVE1.GAM", 21, 35001, 4);
    put(g.root / "SAVE2.GAM", 22, 35001, 5);
    std::ofstream(g.root / "SAVE5.GAM") << "damaged";
    const auto host = app::make_load_host(g.options, g.session, false, true);
    const auto games = host->games().games;
    REQUIRE(games.size() == 3);
    CHECK(games[0].can_go);
    CHECK_FALSE(games[2].can_go);
    CHECK(host->delete_game(2).kind == ui::Transition::Kind::stay);
    (void)host->take_place(place_named(*host, "Backups"));
    CHECK(host->delete_game(0).kind == ui::Transition::Kind::stay);
}

TEST_CASE("playthroughs: the running game goes on when its saves are deleted, and the question says so (#2973)",
          "[app][load-page][delete-saves]") {
    Game g = asking_game("openmoo2-delete-running");
    g.session.in_game = true;
    REQUIRE(app::save_to_slot(g.session, 1, "running").empty());
    put(g.root / "SAVE2.GAM", 22, 35001, 5);
    if (!GENERATE(true, false)) {  // only looked at since it was loaded from elsewhere: leaving writes nothing
        OpenPage looked(g);
        looked.button(ui::LoadButton::remove);
        CHECK(looked.question().find("leaving it") == std::string::npos);
        return;
    }
    g.session.own_files->loaded_game.reset();  // as after an order
    OpenPage open(g);
    open.button(ui::LoadButton::remove);
    CHECK(open.question().find("leaving it saves it again") != std::string::npos);
    open.answer(true);
    CHECK(names_in(g.root) == std::vector<std::string>{"SAVE2.GAM"});
    CHECK_FALSE(app::nothing_played(g.session));
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK(fs::exists(g.root / "SAVE10.omsave"));
}

// ---- names (#2974) ----

TEST_CASE("playthroughs: a name stays after a restart, for later saves of the game and for its backups (#2974)",
          "[app][load-page][names]") {
    Game g = quiet_game("openmoo2-name-game");
    put(g.root / "SAVE1.GAM", 21, 35001, 4);
    put(g.root / "SAVE2.GAM", 22, 35001, 5);
    put(g.root / "KEPT1.GAM", 21, 35001, 6);
    const auto before = state_of_folder(g.root);
    {
        const auto host = app::make_load_host(g.options, g.session, false, true);
        REQUIRE(host->games().games.size() == 2);
        CHECK(host->rename_game(0, "Die große Partie").kind == ui::Transition::Kind::stay);
        CHECK(host->games().games[0].name == "Die große Partie");
    }
    // No save was touched: the file with the names is all that is new.
    auto after = state_of_folder(g.root);
    CHECK(after.erase(std::string{app::kNamesFile}) == 1);
    CHECK(after == before);
    // Another program later, and the game has gone on.
    put(g.root / "SAVE3.GAM", 21, 35090, 1);
    Game later = quiet_game("openmoo2-name-later");
    later.session.save_dir = g.root;
    const auto host = app::make_load_host(later.options, later.session, false, true);
    const auto games = host->games().games;
    REQUIRE(games.size() == 2);
    CHECK(games[0].name == "Die große Partie");
    CHECK(games[0].saves == 2);
    CHECK(games[1].name != "Die große Partie");
    host->take_game(0);
    CHECK(host->saves().note == "Die große Partie");
    (void)host->take_place(place_named(*host, "Backups"));
    CHECK(host->games().games.at(0).name == "Die große Partie");
    CHECK_FALSE(host->games().games[0].can_go);
    CHECK(host->rename_game(0, "no").kind == ui::Transition::Kind::stay);
    CHECK(host->games().games[0].name == "Die große Partie");
}

TEST_CASE("playthroughs: the ruler is the first line, the race stands before the empires met (#2974)",
          "[app][load-page][names]") {
    Game g = quiet_game("openmoo2-name-lines");
    auto game = synthetic_game(21, 35001);
    game.players[0].leader = "Rulername";
    game.players[0].race = "Racename";
    for (std::size_t i = 0; i < 2; ++i) {
        game.players[i].raw[save::kSeatEliminatedOffset] = 0;
        game.players[i].raw[save::kSeatControlOffset] = i == 0 ? save::kHumanControl : 0;
    }
    REQUIRE(save::write_original_save_file(g.root / "SAVE1.GAM", game).has_value());
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        const auto host = app::make_load_host(g.options, g.session, false, true);
        REQUIRE(host->games().games.size() == 1);
        ui::LoadGame entry = host->games().games[0];
        CHECK(entry.title == "Rulername");
        CHECK(entry.lines.at(1).starts_with("Racename, "));
        // The name given by the player takes the ruler's place alone; without one it is the ruler's again.
        (void)host->rename_game(0, "My first one");
        CHECK(host->games().games[0].title == "My first one");
        CHECK(host->games().games[0].lines == entry.lines);
        (void)host->rename_game(0, "  ");
        CHECK(host->games().games[0].title == "Rulername");
    }
}

TEST_CASE("playthrough names: two programs, a held file and a strange one lose nothing (#2974)", "[app][names]") {
    const fs::path dir = test::unique_root("openmoo2-names");
    fs::remove_all(dir);  // of the section before
    fs::create_directories(dir);
    const auto game = [](std::uint16_t n) { return app::GameIdentity{.stars = {{n, n}}}; };
    const auto name_of = [&](std::uint16_t n) {
        const auto names = app::read_playthrough_names(dir);
        const auto at = names.find(app::game_mark(game(n)));
        return at == names.end() ? std::string{} : at->second;
    };
    CHECK(name_of(1).empty());
    REQUIRE_FALSE(app::name_playthrough(dir, game(1), "one\nline\tonly"));
    REQUIRE_FALSE(app::name_playthrough(dir, game(2), "two"));
    REQUIRE_FALSE(app::name_playthrough(dir, game(1), std::string(50, 'x')));
    CHECK(name_of(1) == std::string(app::kNameLetters, 'x'));
    CHECK(name_of(2) == "two");
    SECTION("held") {
        const std::string before = bytes_of(dir / app::kNamesFile);
        {
            const test::HeldFile held(dir / app::kNamesFile);
            if (!held.holds()) {
                SKIP("this login reads every file");
            }
            const InsteadOfWaiting never([] { return false; });
            CHECK(app::name_playthrough(dir, game(2), "other") == FileProblem::held);
        }
        CHECK(bytes_of(dir / app::kNamesFile) == before);
    }
    SECTION("a full disk") {
        const std::string before = bytes_of(dir / app::kNamesFile);
        {
            const DiskFullAfter disk(10);
            CHECK(app::name_playthrough(dir, game(2), "other"));
        }
        CHECK(bytes_of(dir / app::kNamesFile) == before);
    }
    SECTION("what somebody else has written into it is kept beside it") {
        std::ofstream(dir / app::kNamesFile, std::ios::app) << "a shopping list\n";
        REQUIRE_FALSE(app::name_playthrough(dir, game(3), "three"));
        CHECK(name_of(2) == "two");
        CHECK(name_of(3) == "three");
        CHECK(bytes_of(dir / "playthroughs-old.txt").find("a shopping list") != std::string::npos);
    }
}

// ---- more than ten slots (#2975) ----

TEST_CASE("slots: ten while one of them is free, then ten more behind those in use (#2975)", "[app][save-page]") {
    Game g = quiet_game("openmoo2-slots-count");
    CHECK(app::slots_for_saving(g.session).size() == 10);
    for (int n = 1; n <= 9; ++n) {
        put(g.root / std::format("SAVE{}.GAM", n), 7, 35001, n);
    }
    CHECK(app::slots_for_saving(g.session).size() == 10);
    put(g.root / "SAVE10.GAM", 7, 35001, 10);
    auto slots = app::slots_for_saving(g.session);
    REQUIRE(slots.size() == 20);
    CHECK(slots[10].state == app::SlotState::empty);
    CHECK(slots[19].number == 20);
    put(g.root / "save14.gam", 7, 35014, 1);
    fs::remove(g.root / "SAVE2.GAM");  // what stands behind the ten stays in reach
    slots = app::slots_for_saving(g.session);
    REQUIRE(slots.size() == 24);
    CHECK(slots[1].state == app::SlotState::empty);
    CHECK(slots[13].stardate_x10 == 35014);
    put(g.root / "SAVE95.GAM", 7, 35001, 1);
    CHECK(app::slots_for_saving(g.session).size() == static_cast<std::size_t>(app::kMostSaveSlots));
    // Classic knows the original's ten, whatever lies in the folder.
    g.session.program_mode = save::SidecarMode::classic;
    CHECK(app::slots_for_saving(g.session).size() == 10);
    CHECK_FALSE(app::save_to_slot(g.session, 11, "no").empty());
    CHECK_FALSE(fs::exists(g.root / "SAVE11.GAM"));
}

TEST_CASE("slots: which file names are slots (#2975)", "[app][save-page]") {
    for (const auto& [name, number] : std::vector<std::pair<const char*, int>>{{"SAVE1.GAM", 1},
                                                                               {"save12.omsave", 12},
                                                                               {"SAVE99.GAM", 99},
                                                                               {"SAVE100.GAM", 0},
                                                                               {"SAVE0.GAM", 0},
                                                                               {"SAVE01.GAM", 0},
                                                                               {"SAVE.GAM", 0},
                                                                               {"SAVE-1.GAM", 0},
                                                                               {"SAVE1a.GAM", 0},
                                                                               {"AUTOSAVE2.GAM", 0}}) {
        INFO(name);
        CHECK(app::slot_number(name) == number);
        CHECK(app::is_slot_file(name) == (number >= 1 && number <= 10));
    }
}

TEST_CASE("slots: a game saved behind the tenth slot has its number on the page LOAD and loads (#2975)",
          "[app][save-page][load-page]") {
    Game g = quiet_game("openmoo2-slots-load");
    for (int n = 1; n <= 10; ++n) {
        REQUIRE(app::save_to_slot(g.session, n, "old").empty());
    }
    REQUIRE(app::save_to_slot(g.session, 13, "far behind").empty());
    CHECK(g.session.options.last_slot == 13);
    put(g.root / "SAVE13.GAM", 7, 35001, 50);
    const auto host = app::make_load_host(g.options, g.session, false, true);
    const auto lines = host->saves();
    CHECK(bright_tag(lines) == "Slot 13");
    CHECK(std::ranges::count(tags_of(lines), std::string{"Slot 13"}) == 1);
    CHECK(std::ranges::count(tags_of(lines), std::string{"Slot 13, older"}) == 1);
    const auto line = std::ranges::find(lines.lines, std::string{"Slot 13"}, &ui::LoadLine::tag);
    REQUIRE(host->load(static_cast<std::size_t>(line - lines.lines.begin())).kind == ui::Transition::Kind::restart);
}

TEST_CASE("save window: saving, a slot that is emptied, and the slot the other format still has (#2975, #2976)",
          "[app][save-page][delete-saves]") {
    Game g = asking_game("openmoo2-save-window");
    put(g.root / "SAVE2.GAM", 7, 35001, 5, "older");
    REQUIRE(app::save_to_slot(g.session, 2, "newer").empty());
    int closed = 0;
    ui::ScreenStack stack;
    auto made = std::make_unique<ui::SaveScreen>(nullptr, app::make_save_host(g.session, [&closed] { ++closed; }),
                                                 Language::english);
    const ui::SaveScreen* window = made.get();
    stack.push(std::move(made));
    const auto key = [&stack](ui::Key k, char c = 0) {
        ui::InputEvent e;
        e.key = k;
        e.character = c;
        stack.next_key_counts();
        stack.handle(e);
    };
    REQUIRE(window->slots().size() == 10);
    CHECK(window->chosen() == 1);
    CHECK(window->slots()[1].row.name == "newer");
    key(ui::Key::del);
    const auto question = [&stack] { return dynamic_cast<const ui::DeleteBoxScreen*>(stack.top()); };
    const auto answer = [&](bool yes) {
        const render::Rect at = question()->button(yes);
        ui::InputEvent e;
        e.button = ui::MouseButton::left;
        e.clicks = 1;
        e.pos = {at.x + 5, at.y + 5};
        e.type = ui::InputEvent::Type::mouse_down;
        stack.handle(e);
        e.type = ui::InputEvent::Type::mouse_up;
        stack.handle(e);
        stack.tick();
    };
    REQUIRE(question() != nullptr);
    CHECK(words_of(*question()).find("newer") != std::string::npos);
    CHECK(words_of(*question()).find("other file of this slot stays") != std::string::npos);
    SECTION("NO") {
        answer(false);
        CHECK(fs::exists(g.root / "SAVE2.omsave"));
    }
    SECTION("YES, and once more for the older file") {
        answer(true);
        CHECK_FALSE(fs::exists(g.root / "SAVE2.omsave"));
        CHECK(window->slots()[1].row.name == "older");
        key(ui::Key::del);
        REQUIRE(question() != nullptr);
        CHECK(words_of(*question()).find("stays") == std::string::npos);
        answer(true);
        CHECK(window->slots()[1].row.state == ui::SaveRow::State::empty);
        CHECK(names_in(g.root).empty());
    }
    CHECK(closed == 0);
    CHECK(stack.top() == window);
    // The slot is free for a new save, and the window closes after it.
    key(ui::Key::character, 's');
    CHECK(closed == 1);
    CHECK(stack.finished());
    CHECK(fs::exists(g.root / "SAVE2.omsave"));
}

// ---- what a reader of the whole branch found (#3015) ----

namespace {

// Ends the program after the first `files` files of a deletion of everything in the folder.
void stop_deletion_after(const fs::path& dir, int files) {
    std::vector<app::SaveToDelete> all;
    for (const std::string& name : names_in(dir)) {
        all.push_back({dir / name, app::stamp_of_save(dir / name)});
    }
    int moved = 0;
    const app::AfterEachMove ends([&](const fs::path& /*from*/) { return ++moved < files; });
    (void)app::delete_saves(dir, all);
    REQUIRE(moved == files);
}

void press_key(ui::ScreenStack& stack, ui::Key k, std::uint8_t number = 0) {
    ui::InputEvent e;
    e.key = k;
    e.number = number;
    stack.next_key_counts();
    stack.handle(e);
}

}  // namespace

TEST_CASE("delete: after a stop Continue has slot 10 back, without LOAD or SAVE before (#2973)",
          "[app][delete-saves][saves]") {
    Game g = quiet_game("openmoo2-stop-continue");
    put(g.root / "SAVE10.GAM", 7, 35050, 1, "last");
    put(g.root / "SAVE2.GAM", 7, 35001, 9, "first");
    stop_deletion_after(g.root, 1);
    REQUIRE_FALSE(fs::exists(g.root / "SAVE10.GAM"));
    SECTION("the main menu") {
        CHECK(app::main_menu_saves(g.session).can_continue);
    }
    SECTION("Continue itself") {
        CHECK(app::first_step(g.session).opens.stardate_x10 == 35050);
    }
    CHECK(names_in(g.root) == std::vector<std::string>{"SAVE10.GAM", "SAVE2.GAM"});
}

TEST_CASE("delete: after a stop no save takes the place of one that is to come back (#2973)",
          "[app][delete-saves][saves]") {
    Game g = quiet_game("openmoo2-stop-write");
    put(g.root / "SAVE10.GAM", 21, 35050, 1, "another game");
    put(g.root / "SAVE2.GAM", 21, 35001, 9);
    stop_deletion_after(g.root, 1);
    REQUIRE_FALSE(fs::exists(g.root / "SAVE10.GAM"));
    SECTION("a slot") {
        REQUIRE(app::save_to_slot(g.session, 3, "mine").empty());
    }
    SECTION("the automatic save") {
        REQUIRE(app::write_auto_save(g.session).empty());
    }
    SECTION("the save of every turn") {
        REQUIRE(app::write_turn_save(g.session, g.root, 3, *g.session.save).empty());
    }
    SECTION("the quick save") {
        REQUIRE(app::write_quick_save(g.session, g.root / "QUICKSAVE.omsave").empty());
    }
    CHECK(fs::exists(g.root / "SAVE10.GAM"));
    CHECK_FALSE(fs::exists(g.root / app::kDeletedFolder / app::kHalfDeletion));
}

TEST_CASE("playthroughs: automatic saves in a folder of their own stay, and the question says so (#2973)",
          "[app][load-page][delete-saves]") {
    Game g = quiet_game("openmoo2-two-folders");
    const fs::path automatic = g.root.parent_path() / "automatic";
    put(g.root / "SAVE1.GAM", 21, 35001, 4);
    put(automatic / "AUTOSAVE.GAM", 21, 35002, 3);
    put(automatic / "QUICKSAVE.GAM", 22, 35002, 5);
    g.session.auto_save_dir = automatic;
    OpenPage open(g);
    REQUIRE(open.page->games().games.size() == 2);
    CHECK(open.page->games().games[0].can_go);
    CHECK_FALSE(open.page->games().games[1].can_go);  // nothing of it in the own folder
    open.button(ui::LoadButton::remove);
    CHECK(open.question().find("other folder for automatic saves stays") != std::string::npos);
    open.answer(true);
    CHECK(names_in(g.root).empty());
    CHECK(names_in(automatic) == std::vector<std::string>{"AUTOSAVE.GAM", "QUICKSAVE.GAM"});
}

TEST_CASE("playthroughs: with the arrow keys the question names the one that is lit, also the second and third (#2973)",
          "[app][load-page][delete-saves][marks]") {
    for (int down = 0; down < 3; ++down) {
        INFO("playthrough " << down + 1);
        Game g = quiet_game("openmoo2-keys-game");
        fs::remove_all(g.root);
        for (int n = 0; n < 3; ++n) {
            auto game = synthetic_game(static_cast<std::uint32_t>(21 + n), 35001);
            game.players[0].leader = std::format("Ruler{}", n + 1);
            for (std::size_t i = 0; i < 2; ++i) {
                game.players[i].raw[save::kSeatEliminatedOffset] = 0;
                game.players[i].raw[save::kSeatControlOffset] = i == 0 ? save::kHumanControl : 0;
            }
            const fs::path file = g.root / std::format("SAVE{}.GAM", n + 1);
            fs::create_directories(g.root);
            REQUIRE(save::write_original_save_file(file, game).has_value());
            fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(n + 1));
        }
        OpenPage open(g);
        press_key(open.stack, ui::Key::down);  // lights the first one
        for (int n = 0; n < down; ++n) {
            press_key(open.stack, ui::Key::down);
        }
        press_key(open.stack, ui::Key::del);  // no tick between
        REQUIRE(open.box() != nullptr);
        CHECK(open.box()->asked().name == std::format("Ruler{}", down + 1));
        // To DELETE of the box and Enter: this one goes, the others stay.
        press_key(open.stack, ui::Key::right);  // CANCEL has the light already
        for (int n = 0; n < 60; ++n) {
            open.stack.tick();
        }
        press_key(open.stack, ui::Key::enter);
        CHECK_FALSE(fs::exists(g.root / std::format("SAVE{}.GAM", down + 1)));
        CHECK(names_in(g.root).size() == 2);
    }
}

TEST_CASE("playthroughs: a name that could not be kept costs no other name on the page (#2974)",
          "[app][load-page][names]") {
    Game g = quiet_game("openmoo2-name-held");
    put(g.root / "SAVE1.GAM", 21, 35001, 4);
    put(g.root / "SAVE2.GAM", 22, 35001, 5);
    const auto host = app::make_load_host(g.options, g.session, false, true);
    (void)host->rename_game(0, "Alpha");
    (void)host->rename_game(1, "Beta");
    {
        const test::HeldFile held(g.root / app::kNamesFile);
        if (!held.holds()) {
            SKIP("this login reads every file");
        }
        const InsteadOfWaiting never([] { return false; });
        (void)host->rename_game(0, "a third one");
        CHECK(host->games().games[0].name == "Alpha");
        CHECK(host->games().games[1].name == "Beta");
    }
}

TEST_CASE("playthroughs: blanks in the file of the names are no name (#2974)", "[app][load-page][names]") {
    Game g = quiet_game("openmoo2-name-blank");
    put(g.root / "SAVE1.GAM", 21, 35001, 4);
    const auto of = [&] { return app::make_load_host(g.options, g.session, false, true)->games().games.at(0).title; };
    const std::string ruler = of();
    (void)app::make_load_host(g.options, g.session, false, true)->rename_game(0, "x");
    REQUIRE(of() == "x");
    std::string text = bytes_of(g.root / app::kNamesFile);
    text.replace(text.rfind(" x"), 2, "    ");
    std::ofstream(g.root / app::kNamesFile, std::ios::binary | std::ios::trunc) << text;
    CHECK(of() == ruler);
}

TEST_CASE("load page: whichever file of a slot goes, the question says that the other one stays (#2976)",
          "[app][load-page][delete-saves]") {
    Game g = quiet_game("openmoo2-delete-older");
    put(g.root / "SAVE3.GAM", 7, 35001, 5, "older");
    REQUIRE(app::save_to_slot(g.session, 3, "newer").empty());
    for (const char* tag : {"Slot 3", "Slot 3, older"}) {
        INFO(tag);
        OpenPage open(g);
        const auto& lines = open.page->saves().lines;
        const auto line = std::ranges::find(lines, std::string{tag}, &ui::LoadLine::tag);
        REQUIRE(line != lines.end());
        const auto at = static_cast<std::size_t>(line - lines.begin());  // the list is made anew by the next click
        open.button(ui::LoadButton::remove);
        open.row(at);
        CHECK(open.question().find("other file of this slot stays") != std::string::npos);
    }
}

TEST_CASE("load page: a question that waits for the backups does not come on another page (#2973)",
          "[app][load-page][delete-saves]") {
    Game g = quiet_game("openmoo2-delete-slow");
    g.options.headless = false;  // as in a window: nobody waits for the drive
    put(g.root / "SAVE1.GAM", 21, 35001, 4);
    put(g.root / "SAVE2.GAM", 22, 35001, 5);
    put(g.root / "KEPT1.GAM", 21, 35001, 6);
    const auto slow = std::make_shared<app::SaveHeads>();
    g.session.save_heads = slow;
    OpenPage open(g);
    for (int n = 0; n < 500 && !open.page->games().games.at(0).can_go; ++n) {
        std::this_thread::sleep_for(10ms);
        open.stack.tick();
    }
    std::atomic<bool> go_on{false};
    slow->set_delay([&go_on] {
        while (!go_on) {
            std::this_thread::sleep_for(2ms);
        }
    });
    open.button(ui::LoadButton::remove);
    REQUIRE(open.box() == nullptr);  // it waits
    const bool rename = GENERATE(false, true);
    open.button(rename ? ui::LoadButton::rename : ui::LoadButton::folder);
    go_on = true;
    REQUIRE(app::wait_for_errands(60s));
    for (int n = 0; n < 5; ++n) {
        open.stack.tick();
    }
    CHECK(open.stack.top() == open.page);
    CHECK(open.page->naming().has_value() == rename);
}

TEST_CASE("save window: no slot names one of several people, and its new save is not called after him (#572)",
          "[app][save-page][hotseat]") {
    Game g = quiet_game("openmoo2-slots-people");
    auto game = synthetic_game(21, 35002);
    game.players[0].leader = "Rulername";
    game.players[0].race = "Racename";
    game.header.description = "Rulername, Racename, 5 colonies";
    save::set_game_mode(game, save::GameMode::hotseat);
    for (std::size_t i = 0; i < 2; ++i) {
        game.players[i].raw[save::kSeatEliminatedOffset] = 0;
        game.players[i].raw[save::kSeatControlOffset] = save::kHumanControl;
    }
    REQUIRE(save::write_original_save_file(g.root / "SAVE1.GAM", game).has_value());
    put(g.root / "SAVE2.GAM", 22, 35001, 5, "a name somebody typed");
    const auto host = app::make_save_host(g.session, [] {});
    const auto slots = host->slots();
    CHECK(slots.at(0).row.name == "2 people");
    CHECK_FALSE(slots[0].name);  // its field begins empty
    CHECK(slots[1].row.name == "a name somebody typed");
    CHECK(slots[1].name == "a name somebody typed");
    CHECK_FALSE(slots[2].name);
}
