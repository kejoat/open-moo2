// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A synthetic data folder with the pictures the colony screen draws (no game data). Colours and places encode what was
// drawn:
//   FONTS.LBX palette 1: colour 7 = (1, 2, 3)
//   COLONY2.LBX 49 stars: pixel (10, 10) colour 20, palette part colour 0 = black; 0..7 icons (4x4, colour 40 + n);
//     19..26 government icons (6x6, colour 60 + n - 19)
//     16 / 17 morale faces (4x4, colours 48 / 49), 0x34 mark of carried colonists (3x3, 50)
//   PLANETS.LBX n backdrops: pixel (5, 200) colour 150 + n, palette part colour 1 = (63, 0, 0)
//   COLPUPS.LBX 5 / 6 panel frames: 640x4 bar of colour 80 / 81; 1 CHANGE (6x6, 82), 4 RETURN (20x10, 83),
//     0x15 LEADERS (6x6, 84), 9 send button (6x6, 85), 0x16 officer frame (6x6, 86)
//   RACEICON.LBX n: 5x5 of colour 100 + n % 150
//   COLONY.LBX 9 + n satellites: 8x8 of colour 200 + n; 17 / 18 progress bar: 50 frames of 2x2, colour 100 / 160 +
//     frame
//   COLROADS.LBX n (156): pixel (n, 460) of colour 170 + n % 60
//   COLVEGGI.LBX n (104): 8 x 10 picture of colour 30 + n
//   BLDG<k>.LBX entry e: pixel (10 * (e % 36) + k, 200 + 3 * ((e / 36) % 10)) of colour 120 + id, id = 10 k + e / 36 +
//   1
#include <filesystem>
#include <vector>

#include "galaxy_fixture.hpp"

namespace openmoo2::test {

// A 640 pixel wide bar of one colour.
inline Bytes bar_picture(std::uint16_t h, std::uint8_t colour) {
    RleFrame f(0);
    for (std::uint16_t r = 0; r < h; ++r) {
        f.run(0, Bytes(640, colour));
        if (r + 1 < h) {
            f.down(1);
        }
    }
    return make_picture(640, h, {f.done()});
}

// A rectangle of one colour.
inline Bytes solid_picture(std::uint16_t w, std::uint16_t h, std::uint8_t colour) {
    RleFrame f(0);
    for (std::uint16_t r = 0; r < h; ++r) {
        f.run(0, Bytes(w, colour));
        if (r + 1 < h) {
            f.down(1);
        }
    }
    return make_picture(w, h, {f.done()});
}

// Writes the data folder described above and returns it.
inline std::filesystem::path make_colony_data(const std::string& name) {
    const std::filesystem::path dir = unique_root(name);
    std::filesystem::create_directories(dir);
    Bytes pal1 = make_palette_entry();
    pal1[4 * 7 + 1] = 1;
    pal1[4 * 7 + 2] = 2;
    pal1[4 * 7 + 3] = 3;
    write_galaxy_file(dir / "FONTS.LBX", make_lbx({make_font_entry(), make_palette_entry(), pal1}));

    std::vector<Bytes> colony2(60, square_picture(1, 3));
    for (std::size_t n = 0; n < 8; ++n) {
        colony2[n] = square_picture(4, static_cast<std::uint8_t>(40 + n));
    }
    for (std::size_t n = 19; n < 27; ++n) {
        colony2[n] = square_picture(6, static_cast<std::uint8_t>(60 + n - 19));
    }
    colony2[16] = square_picture(4, 48);
    colony2[17] = square_picture(4, 49);
    colony2[0x34] = square_picture(3, 50);
    colony2[49] = make_picture(640, 480, {RleFrame(10).run(10, {20}).done()}, 0, 0, 0, PartSpec{0, {{0, 0, 0}}});
    write_galaxy_file(dir / "COLONY2.LBX", make_lbx(colony2));

    std::vector<Bytes> planets;
    for (std::size_t n = 0; n < 30; ++n) {
        planets.push_back(make_picture(640, 480, {RleFrame(200).run(5, {static_cast<std::uint8_t>(150 + n)}).done()}, 0,
                                       0, 0, PartSpec{1, {{63, 0, 0}}}));
    }
    write_galaxy_file(dir / "PLANETS.LBX", make_lbx(planets));

    std::vector<Bytes> panels(0x17, square_picture(1, 3));
    panels[9] = square_picture(6, 85);
    panels[0x16] = square_picture(6, 86);
    panels[5] = bar_picture(4, 80);
    panels[6] = bar_picture(4, 81);
    panels[1] = square_picture(6, 82);
    panels[4] = solid_picture(20, 10, 83);
    panels[0x15] = square_picture(6, 84);
    write_galaxy_file(dir / "COLPUPS.LBX", make_lbx(panels));

    std::vector<Bytes> race;
    for (std::size_t n = 0; n < 13 * 13 + 2; ++n) {
        race.push_back(square_picture(5, static_cast<std::uint8_t>(100 + n % 150)));
    }
    write_galaxy_file(dir / "RACEICON.LBX", make_lbx(race));

    std::vector<Bytes> colony(19, square_picture(1, 3));
    for (std::size_t n = 17; n < 19; ++n) {
        std::vector<Bytes> frames;
        for (std::size_t f = 0; f < 50; ++f) {
            const auto colour = static_cast<std::uint8_t>((n == 17 ? 100 : 160) + f);
            frames.push_back(RleFrame(0).run(0, {colour, colour}).down(1).run(0, {colour, colour}).done());
        }
        colony[n] = make_picture(2, 2, frames, 4);
    }
    for (std::size_t n = 0; n < 8; ++n) {
        colony[9 + n] = square_picture(8, static_cast<std::uint8_t>(200 + n));
    }
    write_galaxy_file(dir / "COLONY.LBX", make_lbx(colony));

    std::vector<Bytes> roads;
    for (std::size_t n = 0; n < 156; ++n) {
        roads.push_back(
            single_pixel_screen(static_cast<std::uint16_t>(n), 460, static_cast<std::uint8_t>(170 + n % 60)));
    }
    write_galaxy_file(dir / "COLROADS.LBX", make_lbx(roads));
    std::vector<Bytes> plants;
    for (std::size_t n = 0; n < 104; ++n) {
        plants.push_back(solid_picture(8, 10, static_cast<std::uint8_t>(30 + n)));
    }
    write_galaxy_file(dir / "COLVEGGI.LBX", make_lbx(plants));

    for (std::size_t k = 0; k < 5; ++k) {
        std::vector<Bytes> bldg;
        for (std::size_t e = 0; e < 360; ++e) {
            bldg.push_back(single_pixel_screen(static_cast<std::uint16_t>(10 * (e % 36) + k),
                                               static_cast<std::uint16_t>(200 + 3 * ((e / 36) % 10)),
                                               static_cast<std::uint8_t>(120 + 10 * k + e / 36 + 1)));
        }
        write_galaxy_file(dir / ("BLDG" + std::to_string(k) + ".LBX"), make_lbx(bldg));
    }
    return dir;
}

}  // namespace openmoo2::test
