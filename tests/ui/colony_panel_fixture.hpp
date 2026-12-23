// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The synthetic colony data folder (colony_fixture.hpp) with what the texts and readouts of the colony screen need (no
// game data):
//   COLSYSDI.LBX n (66): 6x6 of colour 40 + n; entry 0x40 with 6 frames of colour 110 + frame
//   OFFICER.LBX 0xD2 + n (4): 8x8 of colour 90 + n; SHIPS.LBX n (400): 4x4 of colour 40 + n % 150
//   ESTRINGS.LBX / TECHNAME.LBX / HESTRNGS.LBX: string n = "e<n>" / "t<n>" / "h<n>", formats as in panel_e_strings()
#include <filesystem>
#include <string>
#include <vector>

#include "../formats/text_builder.hpp"
#include "colony_fixture.hpp"

namespace openmoo2::test {

// Own formats for the strings the screen fills in.
inline std::vector<std::string> panel_e_strings() {
    std::vector<std::string> s;
    for (std::size_t n = 0; n < 730; ++n) {
        s.push_back("e" + std::to_string(n));
    }
    s[0x0C] = "";
    s[0x61] = "[%s] at %s";
    s[0xB5] = "lost %s";
    s[0x1A8] = "P %d,%03d (%+d)";
    s[0x2C] = "%s/%s/%s/%s%s";
    s[0x29] = "%s:%s:%s:%s";
    s[0x08] = "<%d of %d>";
    s[0x46] = "{%s}";
    s[0x7C] = "x%d";
    s[0x11D] = "in %d";
    s[0x20] = "%d t";
    s[0x0E] = "%d of %s";
    s[0x4C] = "%s|%s|%s|%s";
    return s;
}

// All strings one after the other, each with its end mark.
inline std::string joined(const std::vector<std::string>& strings) {
    std::string all;
    for (const std::string& s : strings) {
        all += s;
        all += '\0';
    }
    return all;
}

// The made-up strings "<letter>0" .. "<letter>count-1".
inline std::vector<std::string> numbered(char letter, std::size_t count) {
    std::vector<std::string> s;
    for (std::size_t n = 0; n < count; ++n) {
        s.push_back(letter + std::to_string(n));
    }
    return s;
}

// colony_fixture.hpp's folder plus the files listed above.
inline std::filesystem::path make_colony_panel_data(const std::string& name) {
    const std::filesystem::path dir = make_colony_data(name);
    write_h_strings(dir, numbered('h', 400));
    write_galaxy_file(dir / "TECHNAME.LBX", make_lbx({bytes_of(joined(numbered('t', 470)))}));
    const std::string e = joined(panel_e_strings());
    write_galaxy_file(dir / "ESTRINGS.LBX", make_lbx({make_table(1, static_cast<std::uint16_t>(e.size() + 10), e)}));

    std::vector<Bytes> system;
    for (std::size_t n = 0; n < 66; ++n) {
        system.push_back(square_picture(6, static_cast<std::uint8_t>(40 + n)));
    }
    std::vector<Bytes> mark;
    for (std::size_t f = 0; f < 6; ++f) {
        mark.push_back(RleFrame(0).run(0, Bytes(6, static_cast<std::uint8_t>(110 + f))).done());
    }
    system[0x40] = make_picture(6, 1, mark, 4);
    write_galaxy_file(dir / "COLSYSDI.LBX", make_lbx(system));
    std::vector<Bytes> officers(0xD2 + 4, square_picture(1, 3));
    for (std::size_t n = 0; n < 4; ++n) {
        officers[0xD2 + n] = square_picture(8, static_cast<std::uint8_t>(90 + n));
    }
    write_galaxy_file(dir / "OFFICER.LBX", make_lbx(officers));
    std::vector<Bytes> ships;
    for (std::size_t n = 0; n < 400; ++n) {
        ships.push_back(square_picture(4, static_cast<std::uint8_t>(40 + n % 150)));
    }
    write_galaxy_file(dir / "SHIPS.LBX", make_lbx(ships));
    return dir;
}

}  // namespace openmoo2::test
