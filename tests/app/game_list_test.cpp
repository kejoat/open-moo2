// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The list that is compared before a network game (#1971, S51): what refuses, what is only said, and the sentences.
#include "openmoo2/app/game_list.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/net_messages.hpp"
#include "openmoo2/core/version.hpp"
#include "two_tables.hpp"

using namespace two_tables;
using What = app::ListDifference::What;

namespace {

app::GameList list_of(std::vector<app::ListedPart> mods = {}, bool hosts = true) {
    app::GameList out{.version = "1.0.0",
                      .build = "0123456789",
                      .ruleset = "classic-1.31",
                      .rules_hash = std::string(64, '1'),
                      .mods = std::move(mods),
                      .data_number = std::string(64, '2')};
    if (hosts) {
        for (const std::string_view id : app::needed_switches()) {
            out.options.emplace_back(id);
        }
    }
    return out;
}
std::vector<What> whats(const app::GameList& host, const app::GameList& guest) {
    std::vector<What> out;
    for (const app::ListDifference& d : app::compare_lists(host, guest)) {
        out.push_back(d.what);
        for (const Language language : {Language::english, Language::german}) {
            const std::string text = app::difference_text(d, language);
            INFO(text);
            CHECK(text.size() > 20);
            CHECK(text.ends_with('.'));
            CHECK(text.find("{}") == std::string::npos);
            CHECK(text.find("  ") == std::string::npos);
        }
        CHECK(app::difference_text(d, Language::english) != app::difference_text(d, Language::german));
    }
    return out;
}
using Whats = std::vector<What>;

const std::string kFile(64, 'a'), kOther(64, 'b');

}  // namespace

TEST_CASE("game list: the same program, rules, mods and campaign play together (#1971)", "[app][net]") {
    const app::GameList guest = list_of({}, false);
    CHECK(whats(list_of(), guest).empty());
    app::GameList host = list_of();
    host.build = "9999999999";
    CHECK(whats(host, guest) == Whats{What::program});
    // Whatever the other program calls itself, the sentence stays short.
    host.version = std::string(32, 'v');
    host.build = std::string(32, 'b');
    const std::string shown = app::difference_text(app::compare_lists(host, guest).at(0), Language::english);
    CHECK(shown.find(std::string(16, 'v') + " build " + std::string(16, 'b') + ",") != std::string::npos);
    host = list_of();
    host.rules_hash = kOther;
    CHECK(whats(host, guest) == Whats{What::rules});
    host.rules_hash.clear();
    app::GameList none = guest;
    none.rules_hash.clear();
    CHECK(whats(host, none) == Whats{What::rules});  // nobody knows the rules: that is not the same
    host = list_of();
    host.options.emplace_back("opt.of.a.later.version");
    CHECK(whats(host, guest) == Whats{What::switches});
    host = list_of();
    host.options.pop_back();
    CHECK(whats(host, guest) == Whats{What::needed_switch});
    // Other data of the game can play together, and both hear it.
    host = list_of();
    host.data_number = kOther;
    const auto differs = app::compare_lists(host, guest);
    CHECK(whats(host, guest) == Whats{What::data});
    CHECK(app::can_play_together(differs));
    host.rules_hash = kOther;
    CHECK_FALSE(app::can_play_together(app::compare_lists(host, guest)));
}

TEST_CASE("game list: mods and campaigns are compared by their files (#1971)", "[app][net]") {
    const app::ListedPart yards{.id = "example.yards", .version = "1.2.0", .sha256 = kFile};
    app::ListedPart older = yards, changed = yards, folder = yards;
    older.version = "1.1.0";
    changed.sha256 = kOther;
    folder.sha256.clear();
    CHECK(whats(list_of({yards}), list_of({yards}, false)).empty());
    CHECK(whats(list_of({yards}), list_of({}, false)) == Whats{What::mod_missing});
    CHECK(whats(list_of(), list_of({yards}, false)) == Whats{What::mod_extra});
    CHECK(whats(list_of({yards}), list_of({older}, false)) == Whats{What::mod_other});
    CHECK(whats(list_of({yards}), list_of({changed}, false)) == Whats{What::mod_other});
    CHECK(whats(list_of({folder}), list_of({folder}, false)) == Whats{What::mod_folder});
    CHECK(whats(list_of({yards}), list_of({folder}, false)) == Whats{What::mod_folder});
    const auto text =
        app::difference_text(app::compare_lists(list_of({yards}), list_of({older}, false)).at(0), Language::english);
    CHECK(text == "Mod example.yards: the host has 1.2.0 (aaaaaaaa), the guest has 1.1.0 (aaaaaaaa).");

    app::GameList host = list_of(), guest = list_of({}, false);
    host.campaign = yards;
    CHECK(whats(host, guest) == Whats{What::campaign});
    guest.campaign = older;
    CHECK(whats(host, guest) == Whats{What::campaign});
    guest.campaign = yards;
    CHECK(whats(host, guest).empty());
    host.campaign.reset();
    CHECK(whats(host, guest) == Whats{What::campaign});
}

TEST_CASE("game list: a program makes its own list, without anything of the computer (#1971)", "[app][net]") {
    const fs::path data = test::make_galaxy_data("openmoo2-game-list-zqprivate");
    const auto host = program(data, game_of(2));
    host->save_name = "C:/Users/zqprivate/save.omsave";
    const auto guest = program(data, std::nullopt);
    const app::GameList hosts = app::make_game_list(*host, {}, true), guests = app::make_game_list(*guest, {}, false);
    CHECK(hosts.build == build_number());
    CHECK(hosts.rules_hash.size() == 64);
    CHECK(hosts.game_rules_hash == hosts.rules_hash);
    CHECK(hosts.options.size() > 50);
    CHECK(guests.options.empty());
    const auto differs = app::compare_lists(hosts, guests);
    for (const app::ListDifference& d : differs) {
        INFO(app::difference_text(d, Language::english));
        CHECK_FALSE(d.refuses());  // the recommended rules have every switch a network game needs
    }
    const auto bytes = app::write_list(hosts);
    INFO((bytes ? std::string{} : bytes.error()));
    REQUIRE(bytes.has_value());
    for (const std::string& secret : {std::string{"zqprivate"}, std::string{"LBX"}, std::string{"omsave"}}) {
        CHECK(std::ranges::search(*bytes, secret).empty());
    }
    // A switched-on mod is named by what it calls itself; one that is off is not named.
    app::ModShelf shelf;
    shelf.files.resize(3);
    for (std::size_t n = 0; n < 3; ++n) {
        shelf.files[n].read.head.id = "example.mod-" + std::to_string(n);
        shelf.files[n].path = "C:/Users/zqprivate/mods/x.ommod";
        shelf.files[n].name = "zqprivate file";
        shelf.files[n].sha256 = kFile;
    }
    shelf.files[2].folder = true;
    shelf.on = {true, false, true};
    const auto mods = app::listed_mods(shelf);
    REQUIRE(mods.size() == 2);
    CHECK(mods[0].id == "example.mod-0");
    CHECK(mods[0].sha256 == kFile);
    CHECK(mods[1].sha256.empty());
    // One that is switched on and does not count makes no difference between two players (#2157).
    shelf.left_out.resize(3);
    shelf.left_out[2] = {"the version 1.0.0 of this mod is switched on, too", "auch eingeschaltet"};
    CHECK(app::listed_mods(shelf).size() == 1);
    shelf.fault = {"these mods do not go together", "diese Mods passen nicht zusammen"};
    CHECK(app::listed_mods(shelf).empty());
}

TEST_CASE("game list: the number of the data follows the values that count (#1971)", "[app][net]") {
    // Twelve kinds of nebulae with a picture of 2 x 2 cells, and the pictures of the explosions.
    const auto data_with = [](const std::string& name, std::uint8_t cell, std::uint8_t width, std::uint8_t beside) {
        const fs::path dir = test::make_galaxy_data(name);
        std::vector<formats::Bytes> sky(9 + 4 * 12);
        for (std::size_t kind = 0; kind < 12; ++kind) {
            formats::Bytes picture(0x14 + 4 + 8, beside);
            picture[0] = picture[2] = 2;
            picture[1] = picture[3] = 0;
            for (std::size_t n = 0x10; n < 0x18; ++n) {
                picture[n] = 1;
            }
            picture[0x17] = cell;
            sky[9 + 4 * kind] = picture;
        }
        for (auto& entry : sky) {
            entry.resize(std::max<std::size_t>(entry.size(), 4), beside);
        }
        test::write_galaxy_file(dir / "STARBG.LBX", test::make_lbx(sky));
        const formats::Bytes burst{width, 0, 9, 0, 0, 0, 12, 0, beside};
        test::write_galaxy_file(dir / "CMBTSFX.LBX", test::make_lbx(std::vector<formats::Bytes>(0x35, burst)));
        test::write_galaxy_file(dir / "SPHERSFX.LBX", test::make_lbx(std::vector<formats::Bytes>(2, burst)));
        return app::counted_data_number(*program(dir, std::nullopt));
    };
    const std::string number = data_with("openmoo2-data-number-a", 5, 40, 0);
    CHECK(number.size() == 64);
    CHECK(data_with("openmoo2-data-number-b", 5, 40, 77) == number);  // other bytes that nothing reads
    CHECK(data_with("openmoo2-data-number-c", 6, 40, 0) != number);
    CHECK(data_with("openmoo2-data-number-d", 5, 41, 0) != number);
}
