// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A synthetic data folder with the pictures and strings the star system popup draws (no game data). Colours and places
// encode what was drawn:
//   BUFFER0.LBX 73 frame: 347x3 of colour 5; 35 + c colony markers: 8x7 of colour 40 + c; 43 + c outpost markers: 8x7
//     of colour 50 + c; 77 + o rings: 288x154 with one row 80 + 3 o of colour 70 + o; 83 + c suns: 6x4 of colour 80 +
//     c; 91 asteroids: 5 frames, pixel (100, 100) of colour 90 + frame; 92..142 planets: 31x31, 3 frames, a 6x6 block
//     of palette value 1 at (10 + 2 f, 10) in frame f, palette part with colour 1 unique per entry and all others
//     shared; 143..147 masks: 31 frames, the pixel (10, 10) = shading 5
//   HESTRNGS.LBX: string 15 + c = "AA AA" (c = 0..6), 362 = "AB %s", 363 = "AB", 364 = "WH %s", 365 = "WH"
#include <filesystem>
#include <string>
#include <vector>

#include "galaxy_fixture.hpp"

namespace openmoo2::test {

inline Bytes popup_planet_picture(std::size_t entry) {
    std::vector<Bytes> frames;
    for (std::uint16_t f = 0; f < 3; ++f) {
        RleFrame fr(10);
        for (int r = 0; r < 6; ++r) {
            fr.run(static_cast<std::uint16_t>(10 + 2 * f), Bytes(6, 1));
            if (r < 5) {
                fr.down(1);
            }
        }
        frames.push_back(fr.done());
    }
    PartSpec part{.start = 0, .colours = {}};
    for (std::uint8_t k = 0; k < 22; ++k) {
        part.colours.push_back(k == 1 ? std::array<std::uint8_t, 3>{static_cast<std::uint8_t>(entry % 64), 3, 3}
                                      : std::array<std::uint8_t, 3>{k, 5, 9});
    }
    return make_picture(31, 31, frames, 0, 0, 0, part);
}

inline Bytes popup_ring_picture(std::uint16_t row, std::uint8_t colour) {
    return make_picture(288, 154, {RleFrame(row).run(0, Bytes(288, colour)).done()});
}

inline std::filesystem::path make_popup_data(const std::string& name) {
    const std::filesystem::path dir = unique_root(name);
    std::filesystem::create_directories(dir);
    write_galaxy_file(dir / "FONTS.LBX", make_lbx({make_galaxy_font_entry(), make_palette_entry()}));

    std::vector<Bytes> b(148, square_picture(1, 3));
    {
        RleFrame f(0);
        for (int r = 0; r < 3; ++r) {
            f.run(0, Bytes(347, 5));
            if (r < 2) {
                f.down(1);
            }
        }
        b[73] = make_picture(347, 3, {f.done()});
    }
    for (std::uint8_t c = 0; c < 8; ++c) {
        RleFrame f1(0);
        RleFrame f2(0);
        for (int r = 0; r < 7; ++r) {
            f1.run(0, Bytes(8, static_cast<std::uint8_t>(40 + c)));
            f2.run(0, Bytes(8, static_cast<std::uint8_t>(50 + c)));
            if (r < 6) {
                f1.down(1);
                f2.down(1);
            }
        }
        b[35 + c] = make_picture(8, 7, {f1.done()});
        b[43 + c] = make_picture(8, 7, {f2.done()});
    }
    for (std::uint8_t o = 0; o < 5; ++o) {
        b[77 + o] = popup_ring_picture(static_cast<std::uint16_t>(80 + 3 * o), static_cast<std::uint8_t>(70 + o));
    }
    for (std::uint8_t c = 0; c < 7; ++c) {
        RleFrame f(0);
        for (int r = 0; r < 4; ++r) {
            f.run(0, Bytes(6, static_cast<std::uint8_t>(80 + c)));
            if (r < 3) {
                f.down(1);
            }
        }
        b[83 + c] = make_picture(6, 4, {f.done()});
    }
    {
        std::vector<Bytes> frames;
        for (std::uint8_t f = 0; f < 5; ++f) {
            frames.push_back(RleFrame(100).run(100, {static_cast<std::uint8_t>(90 + f)}).done());
        }
        b[91] = make_picture(288, 154, frames);
    }
    for (std::size_t e = 92; e <= 142; ++e) {
        b[e] = popup_planet_picture(e);
    }
    for (std::size_t e = 143; e <= 147; ++e) {
        b[e] = make_picture(31, 31, std::vector<Bytes>(31, RleFrame(10).run(10, {5}).done()));
    }
    write_galaxy_file(dir / "BUFFER0.LBX", make_lbx(b));

    std::vector<std::string> strings(366, "x");
    for (std::size_t c = 0; c < 7; ++c) {
        strings[15 + c] = "AA AA";
    }
    strings[362] = "AB %s";
    strings[363] = "AB";
    strings[364] = "WH %s";
    strings[365] = "WH";
    Bytes payload;
    for (const std::string& s : strings) {
        payload.insert(payload.end(), s.begin(), s.end());
        payload.push_back(0);
    }
    Bytes entry{1, 0, static_cast<std::uint8_t>(payload.size() & 0xFF), static_cast<std::uint8_t>(payload.size() >> 8)};
    entry.insert(entry.end(), payload.begin(), payload.end());
    write_galaxy_file(dir / "HESTRNGS.LBX", make_lbx({entry}));
    return dir;
}

}  // namespace openmoo2::test
