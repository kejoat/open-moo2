// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The own names of the switched-on mods over the names of the data (#2490): which language, which mod, when they come
// and go, and that Classic and everything that is stored never get them. Made-up mods and names, no game data.
#include "openmoo2/app/own_names.hpp"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "../formats/lbx_builder.hpp"
#include "../held_file.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/assets.hpp"

using namespace openmoo2;
using test::mod_files;
namespace fs = std::filesystem;

namespace {

constexpr std::size_t kNames = 601, kBuilding7 = 295 + 7, kWeapon3 = 397 + 3, kWeapons3 = 496 + 3;

// A folder with mods, and data whose names are "<language>0" to "<language>600".
struct Player {
    fs::path root;
    app::Options options{};
    app::Session session{};

    explicit Player(const char* language_file = "ESTRINGS.LBX")
        : root(test::unique_root(std::string{"openmoo2-own-names-"} + language_file)) {
        fs::create_directories(root / "data");
        std::vector<formats::Bytes> lists;
        for (const char* language : {"en", "de", "fr", "es", "it"}) {
            std::string names;
            for (std::size_t n = 0; n < kNames; ++n) {
                names += language + std::to_string(n) + '\0';
            }
            lists.push_back(test::bytes_of(names));
        }
        const formats::Bytes archive = test::make_lbx(lists);
        std::ofstream(root / "data" / "TECHNAME.LBX", std::ios::binary)
            .write(reinterpret_cast<const char*>(archive.data()), static_cast<std::streamsize>(archive.size()));
        std::ofstream(root / "data" / language_file) << "x";
        options.mods_dir = (root / "mods").string();
        session.rules = std::make_shared<const content::GameRules>(test::shipped_rules());
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        session.files = std::make_unique<content::DataFiles>(root / "data");
        session.name_things = [this] { session.names_held = app::use_own_names(options, session); };
    }
    ~Player() {
        session.assets.reset();
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    // Adds a mod with these names and switches it on.
    void add(const std::string& name, const std::string& en, const std::string& de = {}) {
        test::ModFiles files = mod_files("test." + name, "");
        files.emplace_back("names/en.json", en);
        if (!de.empty()) {
            files.emplace_back("names/de.json", de);
        }
        test::write_mod(root / "mods" / (name + ".ommod"), files);
        for (const app::ModFile& f : app::look_at_mods(options, session).files) {
            if (f.id() == "test." + name) {
                session.mods.push_back("test." + name + ":" + f.digits());
            }
        }
    }
    [[nodiscard]] std::string shown(std::size_t place) {
        const auto names = session.assets->shown_tech_names();
        REQUIRE(names);
        return (**names)[place];
    }
};

}  // namespace

TEST_CASE("own names: a switched-on mod renames what the windows show, not what is stored (#2490)",
          "[app][mods][names]") {
    Player p;
    app::open_assets(p.session);
    // Without a mod the windows get the very list of the data.
    CHECK(p.session.assets->shown_tech_names()->get() == p.session.assets->tech_names()->get());
    p.add("one", R"({"building:7": "Yard of Ours"})", R"({"building:7": "Unsere Werft"})");
    CHECK_FALSE(app::use_own_names(p.options, p.session));
    CHECK(p.shown(kBuilding7) == "Yard of Ours");
    CHECK(p.shown(kBuilding7 + 1) == "en303");
    CHECK((**p.session.assets->tech_names())[kBuilding7] == "en302");
    // Switched off it is the list of the data again.
    p.session.mods = {"-" + p.session.mods.front()};
    CHECK_FALSE(app::use_own_names(p.options, p.session));
    CHECK(p.session.assets->shown_tech_names()->get() == p.session.assets->tech_names()->get());
}

TEST_CASE("own names: they come with the data, in the language of the data (#2490)", "[app][mods][names]") {
    Player german("ESTRGERM.LBX");
    german.add("one", R"({"building:7": "Yard", "building:8": "Shed"})", R"({"building:7": "Größe"})");
    app::open_assets(german.session);
    CHECK(german.shown(kBuilding7) == "Gr\xF6\xDF\x65");  // the codes of the fonts for the two letters
    CHECK(german.shown(kBuilding7 + 1) == "Shed");        // the default language of the mod
    CHECK(german.shown(kBuilding7 + 2) == "de304");
    // No German names in the mod, or other data: its default language.
    Player french("ESTRFREN.LBX");
    french.add("one", R"({"building:7": "Yard"})", R"({"building:7": "Werft"})");
    app::open_assets(french.session);
    CHECK(french.shown(kBuilding7) == "Yard");
    CHECK(french.shown(kBuilding7 + 1) == "fr303");
}

TEST_CASE("own names: the lower mod wins, and several have the name of one (#2490)", "[app][mods][names]") {
    Player p;
    app::open_assets(p.session);
    p.add("one", R"({"building:7": "One", "weapon:3": "Ray", "race:5": "Our Folk"})");
    p.add("two", R"({"building:7": "Two"})");
    app::use_own_names(p.options, p.session);
    CHECK(p.shown(kBuilding7) == "Two");
    CHECK(p.shown(kWeapon3) == "Ray");
    CHECK(p.shown(kWeapons3) == "Ray");
    CHECK(p.session.assets->own_names().races == std::map<std::size_t, std::string>{{5, "Our Folk"}});
    std::swap(p.session.mods[0], p.session.mods[1]);
    p.add("three", R"({"weapons:3": "Rays"})");
    app::use_own_names(p.options, p.session);
    CHECK(p.shown(kBuilding7) == "One");
    CHECK(p.shown(kWeapon3) == "Ray");
    CHECK(p.shown(kWeapons3) == "Rays");
}

TEST_CASE("own names: Classic, --no-mods and a mod that does not count change nothing (#2490)", "[app][mods][names]") {
    Player p;
    p.add("one", R"({"building:7": "One"})");
    const int looks = app::mod_folder_looks();
    p.options.no_mods = true;
    app::open_assets(p.session);
    CHECK(p.shown(kBuilding7) == "en302");
    p.options.no_mods = false;
    // Classic does not look into the folder although the settings say that one is on, and its data take no such name.
    p.session.program_mode = p.session.game_mode = save::SidecarMode::classic;
    app::open_assets(p.session);
    CHECK(p.shown(kBuilding7) == "en302");
    p.session.assets->set_own_names({.things = {{kBuilding7, "One"}}, .races = {}});
    CHECK(p.shown(kBuilding7) == "en302");
    CHECK(app::mod_folder_looks() == looks);
    // One that another one shuts out has no names either.
    p.session.program_mode = p.session.game_mode = save::SidecarMode::modern;
    test::ModFiles needy =
        mod_files("test.needy", "", {}, "1.0.0", R"("needs_mods": [{"id": "test.none", "version": "1.0.0"}])");
    needy.emplace_back("names/en.json", R"({"building:8": "Needy"})");
    test::write_mod(p.root / "mods" / "needy.ommod", needy);
    for (const app::ModFile& f : app::look_at_mods(p.options, p.session).files) {
        if (f.id() == "test.needy") {
            p.session.mods.push_back("test.needy:" + f.digits());
        }
    }
    app::open_assets(p.session);
    CHECK(p.shown(kBuilding7) == "One");
    CHECK(p.shown(kBuilding7 + 1) == "en303");
}

TEST_CASE("own names: a mod that another program holds is looked for again (#2490)", "[app][mods][names][files]") {
    Player p;
    app::open_assets(p.session);
    p.add("one", R"({"building:7": "One"})");
    {
        const test::HeldFile held(p.root / "mods" / "one.ommod");
        if (!held.holds()) {
            SKIP("this user may read every file");
        }
        CHECK(app::use_own_names(p.options, p.session, std::chrono::milliseconds{0}));
        CHECK(p.shown(kBuilding7) == "en302");
    }
    CHECK_FALSE(app::use_own_names(p.options, p.session, std::chrono::milliseconds{0}));
    CHECK(p.shown(kBuilding7) == "One");
}
