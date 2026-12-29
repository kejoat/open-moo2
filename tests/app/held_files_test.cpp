// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The table "What happens to each file" of docs/design/held-files.md, row by row: a file of the player that is missing,
// held, damaged, too large, of a newer version, or in a folder that cannot be read. What the program does then, what
// is kept, and that the player hears of it. Made-up files, no game data.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/game_inputs.hpp"
#include "../campaign/campaign_support.hpp"
#include "../formats/wav_builder.hpp"
#include "../held_file.hpp"
#include "../held_folder.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/display_store.hpp"
#include "openmoo2/app/file_notices.hpp"
#include "openmoo2/app/hall_store.hpp"
#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/app/own_sounds.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "running_game.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using Kind = app::FileNotice::Kind;

namespace {

void put(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
}
std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
// A file of `bytes` zero bytes; most systems give it no room on the disk.
void put_large(const fs::path& file, std::uint64_t bytes) {
    put(file, "x");
    fs::resize_file(file, bytes);
}
// Whether this user can be refused a file and a folder at all.
bool can_be_refused(const fs::path& dir) {
    put(dir / "try.txt", "x");
    const test::HeldFile file(dir / "try.txt");
    const test::HeldFolder folder(dir);
    return file.holds() && folder.holds();
}
bool says(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}
std::set<Kind> notices(app::Session& session) {
    std::set<Kind> out;
    while (const auto next = session.file_notices.take()) {
        out.insert(next->kind);
    }
    return out;
}

// ---- the rows -------------------------------------------------------------------------------------------------------

void settings_row(const fs::path& dir) {
    const fs::path file = dir / "openmoo2.ini", old = dir / "openmoo2-old.ini";
    ComfortSettings changed;
    changed.music_volume = 3;
    CHECK_FALSE(app::load_config(file).found);
    {
        put(file, "music_volume = 7\n");
        app::SettingsFile run(file);
        {
            const test::HeldFile held(file);
            const app::LoadedConfig loaded = run.load();
            CHECK(loaded.unread == file);
            CHECK(loaded.refused.empty());
            CHECK_FALSE(run.save(changed).empty());
        }
        CHECK(read(file) == "music_volume = 7\n");
    }
    // Nothing in it can be used: a power failure left zero bytes or nothing at all, an editor UTF-16 without its mark.
    for (const std::string& bytes :
         {std::string(500, '\0'), std::string{}, std::string{"\r\n \r\n"}, std::string("m\0u\0s\0i\0", 8)}) {
        INFO(bytes.size());
        put(file, bytes);
        app::SettingsFile run(file);
        const app::LoadedConfig loaded = run.load();
        CHECK(loaded.refused == file);
        CHECK(loaded.unread.empty());
        CHECK(loaded.found);
        CHECK(loaded.warnings.size() == 1);
        CHECK(run.save(changed).empty());
        CHECK(app::load_config(file).refused.empty());
        CHECK(app::load_config(file).config.comfort.music_volume == 3);
        if (bytes.size() >= 8) {
            CHECK(read(old) == bytes);
        }
        fs::remove(old);
    }
    // Far too large: it makes room for a file that can be written, and is kept.
    put_large(file, app::kMostSettingsBytes + 1);
    app::SettingsFile run(file);
    CHECK(run.load().refused == file);
    {
        const DiskFullAfter full(0);
        CHECK_FALSE(run.save(changed).empty());
    }
    CHECK(fs::file_size(file) == app::kMostSettingsBytes + 1);  // as it was
    CHECK(run.save(changed).empty());
    CHECK(app::load_config(file).config.comfort.music_volume == 3);
    CHECK(fs::file_size(old) == app::kMostSettingsBytes + 1);
    // Of a newer version: what this one does not know stays.
    put(file, "something_of_later = 5\nmusic_volume = 7\n");
    app::SettingsFile later(file);
    CHECK(later.load().refused.empty());
    CHECK(later.save(changed).empty());
    CHECK(says(read(file), "something_of_later = 5"));
}

void older_settings_row(const fs::path& dir) {
    app::ConfigLocation at;
    at.file = dir / "new" / "openmoo2.ini";
    at.older = {dir / "older" / "settings.ini"};
    for (const std::string& bytes : {std::string(500, '\0'), std::string{}}) {
        put(at.older.front(), bytes);
        const app::ConfigCreation creation = app::create_config(at);
        CHECK(creation.refused == at.older.front());
        CHECK(creation.unread.empty());
        CHECK_FALSE(fs::exists(at.file));  // the next start looks at it again
        CHECK(read(at.older.front()) == bytes);
    }
    put(at.older.front(), "music_volume = 7\n");
    const test::HeldFile held(at.older.front());
    const InsteadOfWaiting at_once([] { return false; });
    const app::ConfigCreation creation = app::create_config(at);
    CHECK(creation.unread == at.older.front());
    CHECK(creation.refused.empty());
}

void hall_row(const fs::path& dir) {
    const app::HallScore score{.entry = {.leader = "One", .score = 100, .race_name = "Made up"}};
    const fs::path own = dir / app::kRemakeHallName, shared = dir / app::kClassicHallName;
    const auto finish = [&] {
        app::HallAtTheEnd end(own);
        (void)end.enter(score);
        return end.finish();
    };
    CHECK(app::load_hall(own).damaged.empty());  // missing: made empty
    REQUIRE(finish());
    CHECK(app::load_hall(own).damaged.empty());
    {
        const test::HeldFile held(own);
        const InsteadOfWaiting at_once([] { return false; });
        CHECK(app::load_hall(own).unread);
        CHECK(app::load_hall(own).damaged.empty());
    }
    const std::string whole = read(own);
    put(own, whole.substr(0, whole.size() / 2));
    CHECK(app::load_hall(own).damaged == own);
    REQUIRE(finish());
    CHECK(app::load_hall(own).damaged.empty());
    CHECK(read(dir / "HOF-REMAKE-old.M2") == whole.substr(0, whole.size() / 2));
    put_large(own, std::uint64_t{2} * kSmallFile);
    CHECK(app::load_hall(own).damaged == own);
    // The shared table is damaged when the Remake copies it.
    fs::remove(own);
    put(shared, "no table");
    CHECK(app::load_hall(own).damaged == shared);
    CHECK(read(shared) == "no table");
    CHECK(app::load_hall(own).damaged.empty());  // from now on the Remake has its own
}

void race_row(const fs::path& dir) {
    // The words of the two notices; the way to them needs the game's pictures (last_race_data_test.cpp).
    for (const Kind kind : {Kind::race_unread, Kind::race_damaged}) {
        for (const Language language : {Language::english, Language::german}) {
            CHECK(
                says(app::file_notice_text({.kind = kind, .file = dir / "last-race.txt"}, language), "last-race.txt"));
        }
    }
}

void window_row(const fs::path& dir) {
    app::Options options;
    options.keep_dir = content::to_utf8(dir);
    const fs::path file = app::start_display(options).file;
    CHECK_FALSE(app::start_display(options).unread);
    put(file, "no such thing");
    const app::DisplayStart damaged = app::start_display(options);
    CHECK_FALSE(damaged.memory);
    CHECK_FALSE(damaged.unread);
    const test::HeldFile held(file);
    const InsteadOfWaiting at_once([] { return false; });
    CHECK(app::start_display(options).unread);
}

void saves_row(const fs::path& dir) {
    auto g = test::saves::running_game("held-files-saves", save::SidecarMode::modern);
    const fs::path file = dir / "SAVE1.omsave";
    REQUIRE(app::write_game_save(g.session, *g.session.save, file).empty());
    const std::string whole = read(file);
    const auto slot = [&] { return app::read_save_slot(file, 1); };
    CHECK(slot().state == app::SlotState::ready);
    const auto told = [&] { return app::unreadable_save_text(g.session, slot()); };
    {
        const test::HeldFile held(file);
        CHECK(slot().trouble == app::SaveTrouble::held);
        CHECK(says(told(), "cannot be read now"));
    }
    put(file, whole.substr(0, whole.size() / 2));
    CHECK(slot().trouble == app::SaveTrouble::damaged);
    CHECK(says(told(), "damaged"));
    put(file, whole.substr(0, 16) + "\x7F" + whole.substr(17));  // a layout of a later program
    CHECK(slot().newer);
    put_large(file, std::uint64_t{save::kRemakeMaxFileSize} + 1);
    CHECK(slot().state == app::SlotState::damaged);
    // The folder: the lists would be empty without a word.
    CHECK(app::unread_save_folder_text(dir, Language::english).empty());
    CHECK(app::unread_save_folder_text(dir / "none", Language::english).empty());
    const test::HeldFolder held(dir);
    CHECK(says(app::unread_save_folder_text(dir, Language::english), "no saved games can be seen"));
    CHECK(says(app::unread_save_folder_text(dir, Language::german), "keine Spielstände zu sehen"));
}

void campaigns_row(const fs::path& dir) {
    const fs::path campaigns = dir / "campaigns", one = campaigns / "one";
    bool unread = true;
    CHECK(app::campaigns_in(campaigns, &unread).empty());
    CHECK_FALSE(unread);  // there is none
    for (const auto& [name, text] : test::small_files().files) {
        put(one / name, text);
    }
    REQUIRE(campaign::read_folder(one).has_value());
    const InsteadOfWaiting at_once([] { return false; });
    for (const char* name : {"campaign.json", "text/en.json"}) {
        const test::HeldFile held(one / name);
        const auto english = campaign::read_folder(one), german = campaign::read_folder(one, true);
        REQUIRE_FALSE(english.has_value());
        REQUIRE_FALSE(german.has_value());
        CHECK(english.error() == std::string{name} + ": the file cannot be read");
        CHECK(german.error() == std::string{name} + ": die Datei lässt sich gerade nicht lesen");
        CHECK(app::campaigns_in(campaigns).size() == 1);  // it stands in the list
    }
    {
        const test::HeldFolder held(one / "text");  // its words are not taken for missing
        const auto refused = campaign::read_folder(one);
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error() == "text/: the folder cannot be read now");
    }
    {
        const test::HeldFolder held(one);
        CHECK(app::campaigns_in(campaigns).size() == 1);
    }
    put_large(one / "campaign.json", std::uint64_t{campaign::kMaxTextFile} + 1);
    const auto large = campaign::read_folder(one, true);
    REQUIRE_FALSE(large.has_value());
    CHECK(says(large.error(), "gelesen werden höchstens"));
    const test::HeldFolder held(campaigns);
    CHECK(app::campaigns_in(campaigns, &unread).empty());
    CHECK(unread);
}

void pictures_row(const fs::path& dir) {
    const fs::path council = dir / "council";
    const auto find = [&] { return app::find_own_pictures(council, app::OwnPicture::council); };
    (void)app::take_refused_picture();  // of another row
    CHECK(find() == nullptr);
    CHECK_FALSE(app::take_refused_picture());
    put(council / "a.png", "no picture");
    CHECK(find() == nullptr);
    const auto damaged = app::take_refused_picture();
    REQUIRE(damaged);
    CHECK_FALSE(damaged->places);
    {
        const test::HeldFile held(council / "a.png");  // there again in a moment
        CHECK(find() == nullptr);
        CHECK_FALSE(app::take_refused_picture());
    }
    // A good picture of 1 x 1 without the text file that says where the windows are, or with a wrong one.
    constexpr std::array<unsigned char, 30> kBmp{0x42, 0x4D, 58, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,  40,
                                                 0,    0,    0,  1, 0, 0, 0, 1, 0, 0, 0,  1, 0, 24, 0};
    std::string bmp(kBmp.begin(), kBmp.end());
    bmp.resize(58, '\0');
    fs::remove(council / "a.png");
    put(council / "b.bmp", bmp);
    for (const char* places : {"", "nonsense"}) {
        INFO(places);
        if (*places != '\0') {
            put(council / "b.txt", places);
        }
        CHECK(find() == nullptr);
        const auto refused = app::take_refused_picture();
        REQUIRE(refused);
        CHECK(refused->places);
        CHECK(refused->file.filename() == "b.bmp");
    }
    const std::string text =
        app::file_notice_text({.kind = Kind::places_refused, .file = council / "b.bmp"}, Language::english);
    CHECK(says(text, "b.bmp"));
    CHECK(says(text, "b.txt"));
}

void rules_row(const fs::path& dir) {
    const fs::path root = dir / "rules";
    fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", root, fs::copy_options::recursive);
    REQUIRE(content::shipped_rule_set(root, content::kClassicRuleSet));
    const fs::path file = fs::directory_iterator(root / content::kClassicRuleSet)->path();
    {
        // A virus scanner has one of the tables for a moment: the program starts all the same.
        test::HeldFile held(file);
        const test::LetGoAtFirstWait soon(held);
        CHECK(content::load_game_rules(root).has_value());
        CHECK(soon.waits() > 0);
    }
    {
        test::HeldFile held(file);
        const test::LetGoAtFirstWait soon(held);
        CHECK(content::shipped_rule_set(root, content::kClassicRuleSet));  // else the games would count as changed
    }
    const test::HeldFile held(file);
    const InsteadOfWaiting at_once([] { return false; });
    const auto refused = content::load_game_rules(root);
    REQUIRE_FALSE(refused.has_value());
    CHECK(says(refused.error(), content::to_utf8(file.filename())));
}

void sounds_row(const fs::path& dir) {
    app::Session session;
    session.program_mode = session.game_mode = save::SidecarMode::modern;
    session.comforts = ComfortFeatures{};
    session.save_dir = dir / "sounds-game" / "saves";
    const app::Options options;
    const auto look = [&] { return app::find_own_sounds(options, session); };
    CHECK_FALSE(look().sounds);  // missing: the game's own
    CHECK_FALSE(look().held);
    const fs::path file = app::own_sounds_folder(session.save_dir, false) / "click.wav";
    const auto write = [&file](const std::vector<std::uint8_t>& bytes) {
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    };
    write(test::wav({}));
    static_cast<void>(app::take_refused_sound());
    {
        const test::HeldFile held(file);
        const InsteadOfWaiting at_once([] { return false; });
        CHECK_FALSE(look().sounds);
        CHECK(look().held);  // looked for again
        CHECK_FALSE(app::take_refused_sound());
    }
    CHECK(look().sounds);
    write(std::vector<std::uint8_t>(100, 0));
    CHECK(look().held);  // written a moment ago: perhaps it is not finished
    CHECK_FALSE(app::take_refused_sound());
    fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours{1});
    CHECK_FALSE(look().sounds);  // damaged: the game's own, and it is not looked for again
    CHECK_FALSE(look().held);
}

void data_row(const fs::path& dir) {
    // Before the start: why the game that was imported is not found.
    const fs::path data = dir / "data";
    CHECK(app::data_folder_import_text(data, false, Language::english).empty());  // the first start of all
    CHECK(says(app::data_folder_import_text(data, true, Language::english), "is not there"));
    CHECK(says(app::data_folder_import_text(data, true, Language::german), "ist nicht da"));
    fs::create_directories(data);
    CHECK(app::data_folder_import_text(data, true, Language::english).empty());
    {
        const test::HeldFolder held(data);
        CHECK(says(app::data_folder_import_text(data, false, Language::english), "cannot be read"));
        CHECK(says(app::data_folder_import_text(data, false, Language::german), "nicht lesen"));
    }
    // While the program runs: a click that needs a file of the data names it. Classic shows no box.
    for (const save::SidecarMode mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        auto g = test::saves::running_game("held-files-data", mode);
        const std::string error = "archive 'SCIENCE.LBX' is not in the data folder";
        CHECK(app::cannot_open(g.session, error).kind == ui::Transition::Kind::stay);
        CHECK(says(g.session.data_notice, "SCIENCE.LBX") == (mode == save::SidecarMode::modern));
        g.session.data_notice.clear();
        // The file is put back and the button clicked again: from then on the data have it, as "try again" says.
        CHECK_FALSE(g.session.files->file_path("SCIENCE.LBX"));
        fs::copy_file(g.data / "FONTS.LBX", g.data / "SCIENCE.LBX", fs::copy_options::overwrite_existing);
        CHECK(app::cannot_open(g.session, error).kind == ui::Transition::Kind::stay);
        CHECK(g.session.files->file_path("SCIENCE.LBX").has_value() == (mode == save::SidecarMode::modern));
        fs::remove(g.data / "SCIENCE.LBX");
        g.session.data_notice.clear();
        CHECK(app::cannot_open(g.session, "no field is left").kind == ui::Transition::Kind::stay);
        CHECK(g.session.data_notice.empty());
        // The map's buttons: the made-up data have none of the pictures those screens need.
        auto map = app::open_galaxy_map(g.options, g.session);
        REQUIRE(map.has_value());
        for (const render::Rect button : {ui::kColoniesButton, ui::kPlanetsButton, ui::kFleetsButton,
                                          ui::kLeadersButton, ui::kRacesButton, ui::kInfoButton}) {
            INFO("button at " << button.x << ", " << button.y);
            g.session.data_notice.clear();
            ui::InputEvent press;
            press.type = ui::InputEvent::Type::mouse_down;
            press.pos = {button.x + button.w / 2, button.y + button.h / 2};
            CHECK((*map)->handle(press).kind == ui::Transition::Kind::stay);
            CHECK(says(g.session.data_notice, ".LBX") == (mode == save::SidecarMode::modern));
        }
    }
}

struct Row {
    std::string name;  // the first cell of the row
    std::function<void(const fs::path&)> check;
    std::string elsewhere{};  // the test that has the rest of it, or all
};
std::vector<Row> rows() {
    return {
        {"settings (`openmoo2.ini`), with keys, build lists, chosen rules and mods", settings_row},
        {"settings of an older place", older_settings_row},
        {"hall of fame", hall_row},
        {"custom race used last (`last-race.txt`)", race_row, "last_race_data_test.cpp"},
        {"place of the window (`window.ini`)", window_row},
        {"saves and their companion files, with notes, recording and campaign progress", saves_row,
         "save_slots_test.cpp"},
        {"kept games", {}, "kept_games_test.cpp"},
        {"runs through campaigns (`RUN-....omrun`, #2103)", {}, "campaign_runs_data_test.cpp"},
        {"mods", {}, "mod_choice_test.cpp"},
        {"campaigns", campaigns_row},
        {"own pictures", pictures_row, "own_pictures_test.cpp"},
        {"own music and sounds", sounds_row, "own_sounds_test.cpp"},
        {"rule tables", rules_row, "unreadable_files_test.cpp"},
        {"imported game data", data_row, "safe_turn_test.cpp"},
        {"what the program remembers for itself", {}, "unreadable_files_test.cpp"},
    };
}

// The first cells of the table under the heading.
std::vector<std::string> documented() {
    std::ifstream in(fs::path(OPENMOO2_SOURCE_DIR) / "docs" / "design" / "held-files.md", std::ios::binary);
    std::vector<std::string> out;
    bool inside = false;
    for (std::string line; std::getline(in, line);) {
        if (line.starts_with("## ")) {
            inside = line.starts_with("## What happens to each file");
        }
        if (inside && line.starts_with("| **")) {
            const std::size_t end = line.find("** |");
            out.push_back(line.substr(4, end == std::string::npos ? end : end - 4));
        }
    }
    return out;
}

}  // namespace

TEST_CASE("held files: the table names every kind of file, and each row has its test (#1724)", "[app][files]") {
    std::vector<std::string> names;
    for (const Row& row : rows()) {
        names.push_back(row.name);
        CHECK((row.check || !row.elsewhere.empty()));
        if (!row.elsewhere.empty()) {
            CHECK(fs::exists(fs::path(OPENMOO2_SOURCE_DIR) / "tests" / "app" / row.elsewhere));
        }
    }
    CHECK(documented() == names);
}

TEST_CASE("held files: every row of the table does what it says (#1724)", "[app][files]") {
    // A section for each row: one that stops early does not hide the others.
    const fs::path root = test::unique_root("held-files");
    if (!can_be_refused(root / "try")) {
        SKIP("this user may read everything");
    }
    int number = 0;
    for (const Row& row : rows()) {
        ++number;
        if (!row.check) {
            continue;
        }
        DYNAMIC_SECTION(row.name) {
            const fs::path dir = root / std::to_string(number);
            fs::create_directories(dir);
            row.check(dir);
        }
    }
}

TEST_CASE("held files: the notices are whole sentences that name the file, and Classic shows none (#1727, #1729)",
          "[app][files][classic]") {
    const fs::path file = fs::path{"somewhere"} / "openmoo2.ini";
    for (const Kind kind : {Kind::settings_refused, Kind::hall_damaged, Kind::race_unread, Kind::race_damaged}) {
        for (const Language language : {Language::english, Language::german}) {
            const std::string text = app::file_notice_text({.kind = kind, .file = file}, language);
            INFO(text);
            CHECK(says(text, "openmoo2.ini"));
            CHECK_FALSE(says(text, "somewhere"));
            CHECK(text.ends_with('.'));
        }
    }
    // It comes at every start, so it says how that ends.
    CHECK(says(app::file_notice_text({.kind = Kind::settings_refused, .file = file}, Language::english),
               "Change any setting, and it writes a new one."));
    CHECK(says(app::file_notice_text({.kind = Kind::settings_refused, .file = file}, Language::german),
               "Ändere eine Einstellung, dann schreibt es eine neue."));
    app::Session session;
    session.file_notices.add(Kind::settings_refused, file);
    session.file_notices.add(Kind::hall_damaged, file);
    CHECK((notices(session) == std::set<Kind>{Kind::settings_refused, Kind::hall_damaged}));
    session.file_notices.add(Kind::hall_damaged, file);  // once a run
    CHECK(session.file_notices.empty());
    app::Session classic;
    classic.file_notices.add(Kind::hall_damaged, file);
    ui::ScreenStack stack;
    app::show_file_notice(classic, stack, false);
    CHECK(classic.file_notices.empty());
    CHECK(stack.empty());
}
