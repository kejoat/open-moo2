// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pictures of the switched-on mods over those of the data (#2945): which mod has one, when they come and go, what
// an open map shows, that the rules go on with the player's own data, and that Classic never gets them. Made-up data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "../held_file.hpp"
#include "../made_up_png.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/own_names.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/formats/lbx.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

using namespace openmoo2;
using test::mod_files;
namespace fs = std::filesystem;

namespace {

constexpr std::size_t kStar = 148,
                      kNebula = 9;  // the largest star of the first colour; the smallest picture of a nebula

// A PNG of `side` x `side` dots with the colour that number `n` has in the made-up palettes.
std::string png(std::uint32_t side, unsigned n) {
    const auto part = [](unsigned v) { return formats::expand_6bit(static_cast<std::uint8_t>(v % 64)); };
    test::MadePng out{.width = side, .height = side};
    for (std::size_t i = 0; i < std::size_t{side} * side; ++i) {
        out.pixels.insert(out.pixels.end(), {part(n), part(2 * n), part(3 * n), 255});
    }
    const auto bytes = test::png_file(out);
    return {bytes.begin(), bytes.end()};
}

// A folder with mods, and the made-up data of the map with all its palettes.
struct Player {
    fs::path root = test::unique_root("openmoo2-mod-pictures");
    fs::path data = test::make_galaxy_data("openmoo2-mod-pictures-data");
    app::Options options{};
    app::Session session{};

    Player() {
        std::vector<formats::Bytes> fonts{test::make_galaxy_font_entry()};
        fonts.resize(14, test::make_palette_entry());
        test::write_galaxy_file(data / "FONTS.LBX", test::make_lbx(fonts));
        options.mods_dir = (root / "mods").string();
        session.rules = std::make_shared<const content::GameRules>(test::shipped_rules());
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        session.files = std::make_unique<content::DataFiles>(data);
        session.name_things = [this] { session.names_held = app::use_own_names(options, session); };
        app::open_assets(session);
    }
    ~Player() {
        session.assets.reset();
        session.files.reset();
        std::error_code ec;
        fs::remove_all(root, ec);
        fs::remove_all(data, ec);
    }
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    // Adds a mod with these files and switches it on.
    void add(const std::string& name, const test::ModFiles& more) {
        test::ModFiles files = mod_files("test." + name, "");
        files.insert(files.end(), more.begin(), more.end());
        test::write_mod(root / "mods" / (name + ".ommod"), files);
        for (const app::ModFile& f : app::look_at_mods(options, session).files) {
            if (f.id() == "test." + name) {
                CHECK(f.read.mod);
                session.mods.push_back("test." + name + ":" + f.digits());
            }
        }
    }
    void look() { session.names_held = app::use_own_names(options, session); }
    // The first dot of a picture as it is shown.
    [[nodiscard]] int shown(const std::string& archive, std::size_t number) {
        const auto sprite = session.assets->sprite(archive, number);
        REQUIRE(sprite);
        return (*sprite)->bytes.front();
    }
};

}  // namespace

TEST_CASE("mod pictures: a switched-on mod changes what is shown, not the data (#2945)", "[app][mods][pictures]") {
    Player p;
    const auto before = p.session.files->entry("BUFFER0.LBX", kStar);
    REQUIRE(before);
    const std::vector<std::uint8_t> data(before->begin(), before->end());
    CHECK(p.shown("BUFFER0.LBX", kStar) == 100);
    const std::uint64_t first = p.session.assets->pictures_number();
    p.add("one", {{"pictures/buffer0/148.png", png(7, 33)}});
    p.look();
    CHECK(std::exchange(p.session.pictures_changed, false));
    const std::uint64_t painted = p.session.assets->pictures_number();  // the backdrop and the panels go by it
    CHECK(painted != first);
    CHECK(p.shown("buffer0.lbx", kStar) == 33);
    CHECK(p.shown("BUFFER0.LBX", kStar + 1) == 101);
    CHECK(std::ranges::equal(*p.session.files->entry("BUFFER0.LBX", kStar), data));
    // The same look again changes nothing, and nobody loads anything anew.
    p.look();
    CHECK_FALSE(p.session.pictures_changed);
    CHECK(p.session.assets->pictures_number() == painted);
    p.session.mods = {"-" + p.session.mods.front()};
    p.look();
    CHECK(p.session.pictures_changed);
    CHECK(p.session.assets->pictures_number() != painted);
    CHECK(p.shown("BUFFER0.LBX", kStar) == 100);
}

TEST_CASE("mod pictures: the lower mod has the picture, and the window says so (#2945)", "[app][mods][pictures]") {
    Player p;
    p.add("one", {{"pictures/buffer0/148.png", png(7, 33)}, {"pictures/buffer0/149.png", png(5, 34)}});
    p.add("two", {{"pictures/buffer0/148.png", png(7, 44)}});
    p.look();
    CHECK(p.shown("BUFFER0.LBX", kStar) == 44);
    CHECK(p.shown("BUFFER0.LBX", kStar + 1) == 34);
    auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].signs == "Pictures");
    CHECK(rows[0].text.find("Replaces 2 pictures. Pictures take effect as soon as this window is closed.") !=
          std::string::npos);
    CHECK(rows[0].text.find("Title of test.two stands lower and decides 1 of them.") != std::string::npos);
    CHECK(rows[0].details.find("Replaces 2 pictures.") != std::string::npos);  // DETAILS, too (#3029)
    CHECK(rows[1].text.find("Replaces 1 picture.") != std::string::npos);
    std::swap(p.session.mods[0], p.session.mods[1]);
    p.look();
    CHECK(p.shown("BUFFER0.LBX", kStar) == 33);
    p.session.language = Language::german;
    rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    CHECK(rows[0].text.find("Ersetzt 1 Bild. Bilder gelten, sobald dieses Fenster geschlossen ist.") !=
          std::string::npos);
}

TEST_CASE("mod pictures: a broken one refuses the whole mod (#2945)", "[app][mods][pictures]") {
    Player p;
    test::ModFiles files = mod_files("test.wrong", R"("council.interval": 20)");
    files.emplace_back("pictures/buffer0/148.png", png(7, 33));
    files.emplace_back("pictures/buffer0/149.png", png(5, 33).substr(0, 60));  // cut off
    test::write_mod(p.root / "mods" / "wrong.ommod", files);
    const auto shelf = app::look_at_mods(p.options, p.session);
    REQUIRE(shelf.files.size() == 1);
    CHECK_FALSE(shelf.files[0].read.mod);
    const auto rows = app::mod_rows(shelf, p.session);
    CHECK_FALSE(rows[0].usable);
    INFO(rows[0].text);
    CHECK(rows[0].text.find("pictures/buffer0/149.png: it must be a PNG") != std::string::npos);
    p.session.mods = {"test.wrong:" + shelf.files[0].digits()};
    p.look();
    CHECK(p.session.assets->own_pictures().empty());
}

// A colour that this copy does not have for the picture (#3035): the same, and the rest of the mod counts.
TEST_CASE("mod pictures: one in a colour this copy does not have is left out by itself (#3035)",
          "[app][mods][pictures]") {
    Player p;
    test::MadePng odd{.width = 5, .height = 5};
    for (int dot = 0; dot < 25; ++dot) {
        odd.pixels.insert(odd.pixels.end(), {1, 2, 3, 255});  // no palette of the game can hold it
    }
    const auto other = test::png_file(odd);
    p.add("one", {{"pictures/buffer0/148.png", png(7, 33)},
                  {"pictures/buffer0/149.png", std::string{other.begin(), other.end()}}});
    p.look();
    CHECK(p.shown("BUFFER0.LBX", kStar) == 33);
    CHECK(p.shown("BUFFER0.LBX", kStar + 1) == 101);
    const auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
    REQUIRE(rows.size() == 1);
    INFO(rows[0].text << "\n" << rows[0].details);
    CHECK(rows[0].usable);
    CHECK(rows[0].text.find("is left out: pictures/buffer0/149.png.") != std::string::npos);
    CHECK(rows[0].details.find("has the colour #010203") != std::string::npos);
}

// Two players with copies in which one picture has another size, as in two languages (#3035): the mod counts at both,
// each sees what fits, and a network game finds the same mods.
TEST_CASE("mod pictures: one that fits another copy of the game only keeps nobody out of a network game (#3035)",
          "[app][mods][pictures][net]") {
    std::vector<std::vector<app::ListedPart>> lists;
    for (const bool other : {false, true}) {
        CAPTURE(other);
        Player p;
        if (other) {  // number 149 as large as 148
            p.session.assets.reset();
            p.session.files.reset();
            const auto file = formats::read_lbx_file(p.data / "BUFFER0.LBX");
            REQUIRE(file);
            auto entries = file->archive.entries;
            entries.at(kStar + 1) = entries.at(kStar);
            test::write_galaxy_file(p.data / "BUFFER0.LBX", test::make_lbx(entries));
            p.session.files = std::make_unique<content::DataFiles>(p.data);
            app::open_assets(p.session);
        }
        test::ModFiles files = mod_files("test.words", R"("council.interval": 20)");
        files.emplace_back("pictures/buffer0/148.png", png(7, 33));
        files.emplace_back("pictures/buffer0/149.png", png(5, 34));
        test::write_mod(p.root / "mods" / "words.ommod", files);
        p.session.mods = {"test.words:" + app::look_at_mods(p.options, p.session).files.at(0).digits()};
        p.look();
        CHECK(p.shown("BUFFER0.LBX", kStar) == 33);
        CHECK(p.shown("BUFFER0.LBX", kStar + 1) == (other ? 100 : 34));
        CHECK(app::take_mods(p.options, p.session).empty());
        CHECK(p.session.new_game_mods.changes.lines().size() == 1);
        lists.push_back(app::switched_on_mods(p.options, p.session));
        REQUIRE(lists.back().size() == 1);
        for (const bool german : {false, true}) {
            p.session.language = german ? Language::german : Language::english;
            const auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
            REQUIRE(rows.size() == 1);
            INFO(rows[0].text << "\n" << rows[0].details);
            CHECK(rows[0].usable);
            CHECK(rows[0].on);
            const std::string told =
                german ? "Passt nicht zu deiner Kopie des Spiels und bleibt weg: pictures/buffer0/149.png."
                       : "Does not fit your copy of the game and is left out: pictures/buffer0/149.png.";
            CHECK((rows[0].text.find(told) != std::string::npos) == other);
            CHECK((rows[0].details.find("5 x 5") != std::string::npos) == other);  // DETAILS says why
        }
    }
    CHECK(lists[0].front().id == lists[1].front().id);
    CHECK(lists[0].front().version == lists[1].front().version);
    CHECK(lists[0].front().sha256 == lists[1].front().sha256);
}

TEST_CASE("mod pictures: Classic and --no-mods never look for them (#2945)", "[app][mods][pictures]") {
    Player p;
    p.add("one", {{"pictures/buffer0/148.png", png(7, 33)}});
    p.look();
    const ui::Assets::OwnPictures pictures = p.session.assets->own_pictures();
    REQUIRE(pictures.size() == 1);
    const int looks = app::mod_folder_looks(), reads = app::mods_read();
    p.options.no_mods = true;
    p.look();
    CHECK(p.shown("BUFFER0.LBX", kStar) == 100);
    p.options.no_mods = false;
    p.session.program_mode = p.session.game_mode = save::SidecarMode::classic;
    app::open_assets(p.session);
    CHECK(p.shown("BUFFER0.LBX", kStar) == 100);
    // Its data take none, whoever gives them.
    CHECK_FALSE(p.session.assets->set_own_pictures(pictures));
    CHECK(p.session.assets->own_pictures().empty());
    CHECK(p.shown("BUFFER0.LBX", kStar) == 100);
    CHECK(app::mod_folder_looks() == looks);
    CHECK(app::mods_read() == reads);
}

TEST_CASE("mod pictures: a nebula painted anew slows the same ships (#2945)", "[app][mods][pictures]") {
    Player p;
    save::NebulaRecord cloud{};
    cloud.kind = 0;
    const std::vector<save::NebulaRecord> clouds{cloud};
    const auto cells = [&] {
        const auto all = app::load_movement_nebulae(*p.session.files, clouds, true);
        REQUIRE(all);
        return all->front().cells;
    };
    const auto before = cells();
    p.add("one", {{"pictures/starbg/9.png", png(10, 33)}});
    p.look();
    CHECK(p.shown("STARBG.LBX", kNebula) == 33);
    CHECK(cells() == before);
}

TEST_CASE("mod pictures: an open map shows them at once (#2945)", "[app][mods][pictures]") {
    Player p;
    sim::GalaxyView view;
    view.width = view.height = 500;
    auto art = ui::load_galaxy_map_art(*p.session.assets, view);
    INFO((art ? std::string{} : art.error()));
    REQUIRE(art);
    ui::GalaxyMapScreen map(view, ui::MapViewport::whole_galaxy(10, 10), *art);
    map.set_art_source([&](const sim::GalaxyView& shown) {
        auto again = ui::load_galaxy_map_art(*p.session.assets, shown);
        return again ? *again : nullptr;
    });
    const auto old = map.art();
    p.add("one", {{"pictures/buffer0/0.png", [] {
                       test::MadePng frame{.width = 640, .height = 20};
                       frame.pixels.assign(std::size_t{4} * 640 * 20, 255);
                       const auto bytes = test::png_file(frame);
                       return std::string{bytes.begin(), bytes.end()};
                   }()}});
    p.look();
    map.pictures_changed();
    CHECK(map.art() != old);
    CHECK(map.art()->frame->bytes.front() == 1);
}

// Before the switch moves the mod is read to its end: nobody allows the script of one that cannot be used (#3029).
TEST_CASE("mod pictures: one with a wrong picture never asks about its script (#3029)", "[app][mods][pictures]") {
    Player p;
    const auto with_script = [](const std::string& id, const std::string& picture) {
        test::ModFiles files = mod_files(id, "");
        files.emplace_back("script/main.lua", "local a = 1");
        files.emplace_back("pictures/buffer0/149.png", picture);
        return files;
    };
    test::write_mod(p.root / "mods" / "bad.ommod", with_script("test.bad", png(5, 33).substr(0, 60)));  // cut off
    test::write_mod(p.root / "mods" / "good.ommod", with_script("test.good", png(5, 33)));
    const auto shelf = std::make_shared<app::ModShelf>(app::look_at_mods(p.options, p.session, app::ModLook::heads));
    REQUIRE(shelf->files.size() == 2);
    REQUIRE(shelf->files[0].heads);
    REQUIRE(shelf->files[0].id() == "test.bad");
    CHECK(app::mod_rows(*shelf, p.session)[0].usable);  // its head says nothing wrong
    const auto actions = app::mod_actions(p.session, shelf);
    CHECK_FALSE(actions.ask(0, [] {}));
    const auto rows = actions.toggle(0);
    CHECK_FALSE(rows[0].usable);
    CHECK_FALSE(rows[0].on);
    CHECK(rows[0].text.find("it must be a PNG") != std::string::npos);
    CHECK(actions.ask(1, [] {}));  // the other one is asked about
}

// Pictures that were read are kept between two looks, but not without end, and not for other data (#3029).
TEST_CASE("mod pictures: what is kept of them has a limit and goes with the data (#3029)", "[app][mods][pictures]") {
    Player p;
    app::forget_read_mods();
    for (const char* name : {"a", "b", "c"}) {
        test::ModFiles files = mod_files(std::string{"test."} + name, "");
        files.emplace_back("pictures/buffer0/148.png", png(7, 33));
        const fs::path file = p.root / "mods" / (std::string{name} + ".ommod");
        test::write_mod(file, files);
        fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours{1});
    }
    struct Most {
        std::uint64_t before = app::most_kept_picture_bytes();
        ~Most() { app::most_kept_picture_bytes() = before; }
    } most;
    CHECK(app::look_at_mods(p.options, p.session).files.size() == 3);
    const std::uint64_t all = app::kept_picture_bytes();
    CHECK(all > 0);
    int reads = app::mods_read();
    static_cast<void>(app::look_at_mods(p.options, p.session));
    CHECK(app::mods_read() == reads);
    app::forget_read_mods();
    CHECK(app::kept_picture_bytes() == 0);
    app::most_kept_picture_bytes() = all * 2 / 3;
    for (int n = 0; n < 3; ++n) {
        const auto shelf = app::look_at_mods(p.options, p.session);
        CHECK(app::kept_picture_bytes() <= all * 2 / 3);
        for (const app::ModFile& f : shelf.files) {  // whoever asks gets all of them
            REQUIRE(f.read.mod);
            CHECK(f.read.mod->pictures.front().entry);
        }
    }
    // Another picture in the same folder of data: the next start of the program measures anew.
    app::most_kept_picture_bytes() = most.before;
    static_cast<void>(app::look_at_mods(p.options, p.session));
    p.session.assets.reset();
    p.session.files.reset();
    std::vector<formats::Bytes> small(265, test::square_picture(1, 3));
    test::write_galaxy_file(p.data / "BUFFER0.LBX", test::make_lbx(small));
    app::begin_start();
    p.session.files = std::make_unique<content::DataFiles>(p.data);
    const auto now = app::look_at_mods(p.options, p.session).files[0].read.mod;
    REQUIRE(now);
    CHECK(now->pictures.empty());  // none fits there any more (#3035)
}

// The time of an empty folder is no time (#3029); only the builds with checks say so.
TEST_CASE("mod pictures: an empty folder is no mod and no fault (#3029)", "[app][mods][pictures]") {
    Player p;
    const fs::path empty = p.root / "empty";
    fs::create_directories(empty);
    p.options.mods = {empty.string()};
    for (int n = 0; n < 2; ++n) {
        const auto shelf = app::look_at_mods(p.options, p.session);
        REQUIRE(shelf.files.size() == 1);
        CHECK_FALSE(shelf.files[0].read.mod);
        CHECK(shelf.files[0].read.problems.front().sentence(Language::english).starts_with("mod.json: "));
    }
}

// An author's folder: decoding all its pictures at each look would make him wait, and a change must be seen.
TEST_CASE("mod pictures: a folder is read anew only when something in it has changed (#2945)",
          "[app][mods][pictures]") {
    Player p;
    const fs::path folder = p.root / "mods" / "mine";
    const auto write = [&](const std::string& name, const std::string& text) {
        fs::create_directories((folder / name).parent_path());
        std::ofstream(folder / name, std::ios::binary) << text;
    };
    // As if all was written a while ago: what is fresh is always read, for it may change within a tick of the clock.
    const auto age = [&](std::chrono::seconds by) {
        for (const auto& entry : fs::recursive_directory_iterator(folder)) {
            fs::last_write_time(entry.path(), fs::file_time_type::clock::now() - by);
        }
        fs::last_write_time(folder, fs::file_time_type::clock::now() - by);
    };
    for (const auto& [name, text] : mod_files("test.mine", "")) {
        write(name, text);
    }
    write("pictures/buffer0/148.png", png(7, 33));
    p.session.mods = {"test.mine:folder"};
    p.look();
    CHECK(p.shown("BUFFER0.LBX", kStar) == 33);
    int reads = app::mods_read();
    p.look();
    CHECK(app::mods_read() > reads);  // fresh
    age(std::chrono::seconds{60});
    p.look();
    reads = app::mods_read();
    p.look();
    p.look();
    CHECK(app::mods_read() == reads);
    CHECK(p.shown("BUFFER0.LBX", kStar) == 33);
    write("pictures/buffer0/148.png", png(7, 44));
    p.look();
    CHECK(app::mods_read() == reads + 1);
    CHECK(p.shown("BUFFER0.LBX", kStar) == 44);
    // Another name with the same size and time, and one that is gone.
    age(std::chrono::seconds{60});
    p.look();
    fs::rename(folder / "pictures" / "buffer0" / "148.png", folder / "pictures" / "buffer0" / "148-1.png");
    p.look();
    CHECK(p.shown("BUFFER0.LBX", kStar) == 100);
}

TEST_CASE("mod pictures: a mod that another program holds is looked for again (#2945)",
          "[app][mods][pictures][files]") {
    Player p;
    p.add("one", {{"pictures/buffer0/148.png", png(7, 33)}});
    {
        const test::HeldFile held(p.root / "mods" / "one.ommod");
        if (!held.holds()) {
            SKIP("this user may read every file");
        }
        CHECK(app::use_own_names(p.options, p.session, std::chrono::milliseconds{0}));
        CHECK(p.shown("BUFFER0.LBX", kStar) == 100);
    }
    CHECK_FALSE(app::use_own_names(p.options, p.session, std::chrono::milliseconds{0}));
    CHECK(p.shown("BUFFER0.LBX", kStar) == 33);
}

// The pieces of 0.174.0 in one mod: numbers of colonies (#2943) and of battles (#2948), a switch (#2942), a picture
// (#2945) and a script that looks at single stars (#2951). Each has its own tests; here they stand side by side.
TEST_CASE("mod pieces: one mod with all of them counts whole, and Classic has nothing of it",
          "[app][mods][pictures][classic]") {
    Player p;
    test::ModFiles files = mod_files("test.all", R"("economy.building_food.21": 5, "design.rack_shots.1": 11)");
    files.emplace_back("rules/switches.json", R"({"switches": {"opt.galaxy.no_wormholes": true}})");
    files.emplace_back("pictures/buffer0/148.png", png(7, 33));
    files.emplace_back("script/main.lua",
                       "on('turn_end', function() for s = 1, game.stars() do game.star(s, 'colonies') end end)");
    const fs::path file = p.root / "all.ommod";
    test::write_mod(file, files);
    p.options.mods = {file.string()};  // with --mod its author has said yes to its script
    CHECK(app::take_mods(p.options, p.session).empty());
    const app::NewGameMods& game = p.session.new_game_mods;
    CHECK(game.changes.lines().size() == 2);
    REQUIRE(game.switches.size() == 1);
    CHECK(game.switches.front().id == "opt.galaxy.no_wormholes");
    CHECK(game.mods.size() == 1);
    CHECK(game.scripted.size() == 1);
    p.look();
    CHECK(p.shown("BUFFER0.LBX", kStar) == 33);
    const auto rules = app::rules_of_file(p.session, {}, game.changes, true);
    REQUIRE(rules);
    CHECK(rules->economy.building_food[21] == 5);
    CHECK(rules->design.shots_for_rack(5) == 11);
    for (const bool german : {false, true}) {
        p.session.language = german ? Language::german : Language::english;
        const auto rows = app::mod_rows(app::look_at_mods(p.options, p.session), p.session);
        REQUIRE(rows.size() == 1);
        INFO(rows[0].text << "\n" << rows[0].details);
        CHECK(rows[0].signs == (german ? "Regeln, Bilder, Skript" : "Rules, Pictures, Script"));
        const std::string rule_words =
            german ? "Ändert 2 Zahlen der Regeln in 2 Tabellen und stellt 1 Schalter der Regeln."
                   : "Changes 2 numbers of the rules in 2 tables and sets 1 switch of the rules.";
        for (const std::string& words : {rule_words, std::string{german ? "Ersetzt 1 Bild." : "Replaces 1 picture."}}) {
            CHECK(rows[0].text.find(words) != std::string::npos);
            CHECK(rows[0].details.find(words) != std::string::npos);
        }
    }
    p.session.program_mode = p.session.game_mode = save::SidecarMode::classic;
    CHECK(app::take_mods(p.options, p.session).empty());
    CHECK(p.session.new_game_mods.changes.lines().empty());
    CHECK(p.session.new_game_mods.switches.empty());
    CHECK(p.session.new_game_mods.scripted.empty());
    p.look();
    CHECK(p.shown("BUFFER0.LBX", kStar) == 100);
}
