// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Made-up data and a game over them for the tests of the names a mod gives (#2503). Nothing here is from the game.
#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../formats/lbx_builder.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/assets.hpp"

// A namespace of its own: other tests have a Data, too, and two of one name are one for the linker.
namespace openmoo2::test::own_names {
namespace fs = std::filesystem;

inline constexpr std::size_t kTechnology40 = 83 + 40, kBuilding7 = 295 + 7, kBuilding8 = 295 + 8, kBuilding9 = 295 + 9,
                             kBuilding10 = 295 + 10, kBuilding12 = 295 + 12, kBuilding13 = 295 + 13,
                             kBuilding14 = 295 + 14, kRaceName = 645;
// R strings of the turn summary: a building is done, a ship is done, peace, a ship is given up on its way.
inline constexpr int kBuiltText = 82, kShipText = 83, kTreatyText = 71, kGoneText = 76;
inline constexpr std::size_t kRaceByte = 0x25, kHelpRecord = 1403, kHelpText = 103;

inline const std::string kNatural9 = "Psilonier";  // our form of race 9 (#1051)

// One page of the help archive: a title and a text.
inline std::string help_page(const std::string& title, const std::string& text) {
    std::string out(kHelpRecord, '\0');
    out.replace(0, title.size(), title);
    out.replace(kHelpText, text.size(), text);
    return out;
}

// Data in which building 7 is the "Mill", 8 the "Lamp", technology 40 the "Wheel" and race 5 the "Reds"; a building and
// a field of research have the names "Drum" and "Vat", one of each with a blank at its end. Every other name is
// "n<place>", every other text "e<number>" or "h<number>".
struct Data {
    fs::path root;
    app::Session session{};

    // `german`: the same as German data, in which race 9 has the name that the option for natural names changes.
    explicit Data(bool german = false)
        : root(test::unique_root(german ? "openmoo2-own-text-de" : "openmoo2-own-text")) {
        fs::create_directories(root);
        std::string names;
        for (std::size_t n = 0; n < 601; ++n) {
            names += (n == kBuilding7      ? std::string{"Mill"}
                      : n == kBuilding8    ? std::string{"Lamp"}
                      : n == kTechnology40 ? std::string{"Wheel"}
                      : n == kBuilding9    ? std::string{"Drum"}
                      : n == 20            ? std::string{"Drum "}
                      : n == kBuilding10   ? std::string{"Vat "}
                      : n == 21            ? std::string{"Vat"}
                      : n == kBuilding12   ? std::string{"Wind\bmill"}  // may be parted there
                      : n == kBuilding13   ? std::string{"Water\bwheel"}
                      : n == kBuilding14   ? std::string{"Water wheel"}
                                           : "n" + std::to_string(n)) +
                     '\0';
        }
        test::write_galaxy_file(root / "TECHNAME.LBX", test::make_lbx({test::bytes_of(names), test::bytes_of(names)}));
        std::vector<std::string> e, h;
        for (std::size_t n = 0; n < 790; ++n) {  // the ranks of leaders are the last ones that are asked for
            e.push_back(n >= kRaceName && n < kRaceName + 13 ? "Folk" + std::to_string(n - kRaceName)
                                                             : "e" + std::to_string(n));
            h.push_back("h" + std::to_string(n));
        }
        e[kRaceName + 5] = "Reds";
        if (german) {
            e[kRaceName + 9] = kNatural9.substr(0, 6) + "s";
        }
        e[1] = "%s now has a Mill";  // a leader reached a new level
        e[10] = "%s has no Mill for the Reds";
        h[11] = "a Lamp or a Mill";
        test::write_galaxy_file(root / (german ? "ESTRGERM.LBX" : "ESTRINGS.LBX"),
                                test::make_lbx({test::string_table(e)}));
        test::write_galaxy_file(root / (german ? "HGSTRNGS.LBX" : "HESTRNGS.LBX"),
                                test::make_lbx({test::string_table(h)}));
        std::vector<std::string> r(200, "r");
        r[kBuiltText] = "%s: a %s is built.";
        r[kTreatyText] = "%s and %s are at peace.";
        r[kShipText] = "%s: %s is ready beside a Lamp.";
        r[kGoneText] = "%s %s, %d BC, burns like a Lamp.";
        test::write_galaxy_file(root / (german ? "RSTRING1.LBX" : "RSTRING0.LBX"),
                                test::make_lbx({test::string_table(r)}));
        test::write_galaxy_file(root / "KENTEXT1.LBX",
                                test::make_lbx(std::vector<formats::Bytes>(6 * 25, test::make_table(1, 8, "and"))));
        std::string help(4, '\0');
        for (int n = 0; n < 643; ++n) {
            help += n == 40    ? help_page("Whele", "The Wheel drives a Mill.")  // the data spell it otherwise here
                    : n == 240 ? help_page("Mill", "A Mill needs a Lamp.")
                    : n == 637 ? help_page("Folk7en", "Folk7, Folk7s and Folk7en.")
                               : help_page("t" + std::to_string(n), "x");
        }
        test::write_galaxy_file(root / "HELP.LBX", test::make_lbx({test::bytes_of(help)}));
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        session.files = std::make_unique<content::DataFiles>(root);
        app::open_assets(session);
        auto game = std::make_shared<save::SaveFile>();
        game->players.resize(3);
        game->players[0].race = "Reds";
        game->players[0].raw[kRaceByte] = 5;
        game->players[1].race = "Reds";  // typed for a people of one's own
        game->players[1].raw[kRaceByte] = 6;
        game->players[2].race = "Folk7";
        game->players[2].raw[kRaceByte] = 7;
        session.save = std::move(game);
    }
    ~Data() {
        session.assets.reset();
        session.files.reset();
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    Data(const Data&) = delete;
    Data& operator=(const Data&) = delete;

    [[nodiscard]] std::string e(std::size_t number) { return std::string{*(*session.assets->e_strings())->at(number)}; }
    [[nodiscard]] std::string h(std::size_t number) { return std::string{*(*session.assets->h_strings())->at(number)}; }
};

}  // namespace openmoo2::test::own_names
