// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Joining a network game (#2877, docs/design/network-step-5.md): the mods in the comparison (#2878). Whole programs
// with a made-up line between them, made-up data and mods.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../../src/app/src/net_start.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "net_programs.hpp"
#include "openmoo2/app/game_list.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/app/own_files.hpp"

using namespace net_programs;
using What = app::ListDifference::What;

// ---- the mods (#2878) ----

namespace {

// The mods of one person: their folder, the options of their program and what its start gives the session.
struct Mods {
    explicit Mods(const std::string& name) : folder(test::unique_root(name)), start(options) {
        fs::remove_all(folder);
        fs::create_directories(folder);
        options.mods_dir = content::to_utf8(folder);
    }
    // As at the start of a program without any option of a network game.
    void begin(app::Session& session) {
        ui::ScreenStack none;
        REQUIRE(start.begin(session, none, {}).empty());
    }
    // Puts the mod `id` into the folder and gives what the window Mods remembers when it is switched on.
    std::string has(const app::Session& session, const std::string& id, const std::string& version = "1.0.0") {
        test::write_mod(folder / (id + ".ommod"), test::mod_files(id, R"("council.interval": 20)", {}, version));
        const app::ModShelf shelf = app::look_at_mods(options, session);
        const auto file = std::ranges::find(shelf.files, id, [](const app::ModFile& f) { return f.id(); });
        REQUIRE(file != shelf.files.end());
        return id + ":" + file->digits();
    }
    fs::path folder;
    app::Options options{};
    app::NetStart start;
};

std::vector<What> kinds(const std::vector<app::ListDifference>& differences) {
    std::vector<What> out;
    std::ranges::transform(differences, std::back_inserter(out), &app::ListDifference::what);
    return out;
}
app::JoinedGame& joined(Program& guest) {
    return dynamic_cast<app::JoinedGame&>(*guest.session->net_game);
}

}  // namespace

TEST_CASE("network mods: whoever has other mods switched on than the host is refused by name (#2878, S51)",
          "[app][net][mods]") {
    Opened o("openmoo2-net-mods", 3);
    Mods hosts("openmoo2-net-mods-host"), guests("openmoo2-net-mods-guest");
    hosts.begin(*o.session);
    o.session->mods = {hosts.has(*o.session, "test.yards")};
    o.open();
    std::vector<std::string> his;
    o.dress_guest = [&](app::Session& session) {
        guests.begin(session);
        session.mods = his;
    };
    Program& guest = o.joins();
    CHECK(Opened::line_of(guest).ended() == net::Ended::other_parts);
    CHECK(kinds(Opened::line_of(guest).differences()) == std::vector{What::mod_missing});
    CHECK(Opened::line_of(guest).differences()[0].id == "test.yards");
    CHECK(o.who(1) == Who::free);
    REQUIRE(o.game().waiting_room().refused.size() == 1);
    CHECK(kinds(o.game().waiting_room().refused[0].differences) == std::vector{What::mod_missing});
    // An older one is another one.
    guest.session->mods = {guests.has(*guest.session, "test.yards", "0.9.0")};
    joined(guest).try_again();
    o.rounds(60);
    CHECK(kinds(Opened::line_of(guest).differences()) == std::vector{What::mod_other});
    // With the same mod and a second one, then with the same alone: he gets in without a new start of his program.
    const std::string same = guests.has(*guest.session, "test.yards");
    guest.session->mods = {same, guests.has(*guest.session, "test.looks")};
    joined(guest).try_again();
    o.rounds(60);
    CHECK(kinds(Opened::line_of(guest).differences()) == std::vector{What::mod_extra});
    guest.session->mods = {same};
    joined(guest).try_again();
    o.rounds(60);
    CHECK(Opened::line_of(guest).here());
    CHECK(o.who(1) == Who::here);

    // The host switches it off while the room is open: whoever is there stays, the next one is compared with that.
    o.session->mods = {"-" + same};
    o.rounds(5);
    CHECK(Opened::line_of(guest).here());
    his = {same};
    Program& late = o.joins();
    CHECK(kinds(Opened::line_of(late).differences()) == std::vector{What::mod_extra});
    his = {};
    CHECK(Opened::line_of(o.joins()).here());
}

TEST_CASE("network mods: another game at the host is compared by its own switches (#2878, S51)", "[app][net]") {
    Opened o("openmoo2-net-other-rules", 3);
    o.open();
    REQUIRE(Opened::line_of(o.joins()).here());
    // As after a load: a game in which a switch is off that every network game needs.
    const std::string needed{app::needed_switches().front()};
    REQUIRE(std::erase(o.session->sidecar->options, needed) == 1);
    const auto elsewhere = o.session->seats_elsewhere;
    o.session->own_files = std::make_shared<app::OwnFiles>();
    o.game().game_changed();
    o.rounds(20);
    Program& late = o.joins();
    CHECK(Opened::line_of(late).ended() == net::Ended::other_parts);
    REQUIRE(Opened::line_of(late).differences().size() == 1);
    CHECK(Opened::line_of(late).differences()[0].what == What::needed_switch);
    CHECK(Opened::line_of(late).differences()[0].id == needed);
}
