// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A synthetic data folder with what the research box draws and reads (no game data). Colours and places encode what was
// drawn:
//   FONTS.LBX: palette 0; the test font (glyphs A and B) in fonts 3 and 4 (height 2, hspace 1)
//   TECHSEL.LBX 14 background: pixel (0, 5) colour 31, palette part colours 224, 225; 15 + k headers: 10x3 of colour
//     40 + k, pressed 50 + k; 27 cancel: 10x4 of colour 60, pressed 61; 0..8 the same of the advisor dialog with the
//     background's pixel in colour 32 and its palette part at 240; 23 / 9 list box: pixel (0, 5) colour 33; 24..26 and
//     10..12 the list's RETURN, up, down: 9x18 of colour 70, 71, 72, pressed 80, 81, 82
//   SR_R0_SC.LBX: the scientist, pixel (0, 0) colour 34; SCIENCE.LBX: a palette part at 250
//   TECHNAME.LBX entry 0 (English): research field f = "F<f>", application a = string 83 + a = "A<a>"
//   BILLTEXT.LBX message 62 = "PLACEHOLDER", 63 = " LIST", 64 + branch = "B<branch>"; ESTRINGS.LBX string 644 = "HYPER"
#include <filesystem>
#include <string>
#include <vector>

#include "../formats/text_builder.hpp"
#include "colony_fixture.hpp"

namespace openmoo2::test {

// The test font of gfx_builder.hpp, copied to fonts 3 and 4.
inline Bytes make_research_font_entry() {
    Bytes e = make_font_entry();
    const std::size_t base = 64;
    for (std::size_t f = 3; f <= 4; ++f) {
        for (const std::size_t table : {std::size_t{1324}, std::size_t{1340}, std::size_t{1356}}) {
            e[base + table + 2 * f] = e[base + table];
            e[base + table + 2 * f + 1] = e[base + table + 1];
        }
        e[base + 1372 + 256 * f + 'A'] = 3;
        e[base + 1372 + 256 * f + 'B'] = 2;
        e[base + 2908 + 1024 * f + 4 * 'B'] = 7;
    }
    return e;
}

// Writes the data folder described above and returns it.
inline std::filesystem::path make_research_data(const std::string& name) {
    const std::filesystem::path dir = unique_root(name);
    std::filesystem::create_directories(dir);
    write_galaxy_file(dir / "FONTS.LBX", make_lbx({make_research_font_entry(), make_palette_entry()}));

    std::vector<Bytes> techsel(28, square_picture(1, 3));
    techsel[14] = make_picture(472, 480, {RleFrame(5).run(0, {31}).done()}, 0, 0, 0,
                               PartSpec{.start = 224, .colours = {{1, 2, 3}, {4, 5, 6}}});
    const auto block = [](int w, int h, std::size_t colour) {
        RleFrame f(0);
        for (int r = 0; r < h; ++r) {
            f.run(0, Bytes(static_cast<std::size_t>(w), static_cast<std::uint8_t>(colour)));
            if (r + 1 < h) {
                f.down(1);
            }
        }
        return f.done();
    };
    techsel[0] = make_picture(472, 480, {RleFrame(5).run(0, {32}).done()}, 0, 0, 0,
                              PartSpec{.start = 240, .colours = {{7, 8, 9}}});
    for (std::size_t k = 0; k < 8; ++k) {
        techsel[15 + k] = make_picture(10, 3, {block(10, 3, 40 + k), block(10, 3, 50 + k)});
        techsel[1 + k] = techsel[15 + k];
    }
    techsel[27] = make_picture(10, 4, {block(10, 4, 60), block(10, 4, 61)});
    techsel[23] = make_picture(275, 434, {RleFrame(5).run(0, {33}).done()});
    for (std::size_t k = 0; k < 3; ++k) {
        techsel[24 + k] = make_picture(9, 18, {block(9, 18, 70 + k), block(9, 18, 80 + k)});
        techsel[10 + k] = techsel[24 + k];
    }
    techsel[9] = techsel[23];
    write_galaxy_file(dir / "SR_R0_SC.LBX", make_lbx({make_picture(640, 480, {RleFrame(0).run(0, {34}).done()}, 0, 0, 0,
                                                                   PartSpec{.start = 10, .colours = {{11, 12, 13}}})}));
    write_galaxy_file(dir / "SCIENCE.LBX", make_lbx({make_picture(24, 24, {RleFrame(0).run(0, {1}).done()}, 0, 0, 0,
                                                                  PartSpec{.start = 250, .colours = {{14, 15, 16}}})}));
    write_galaxy_file(dir / "TECHSEL.LBX", make_lbx(techsel));

    std::string names;
    for (std::size_t f = 0; f < 83; ++f) {
        names += "F" + std::to_string(f) + '\0';
    }
    for (std::size_t a = 0; a < 212; ++a) {
        names += "A" + std::to_string(a) + '\0';
    }
    for (std::size_t n = 83 + 212; n < 600; ++n) {
        names += "N" + std::to_string(n) + '\0';  // the game's list is longer: buildings, hulls (#541)
    }
    write_galaxy_file(dir / "TECHNAME.LBX", make_lbx({bytes_of(names)}));

    std::vector<Bytes> bill(6 * 73, make_table(1, 8, ""));
    bill[6 * 62] = make_table(1, 16, "PLACEHOLDER");
    bill[6 * 63] = make_table(1, 8, " LIST");
    for (std::size_t branch = 1; branch <= 8; ++branch) {
        bill[6 * (64 + branch)] = make_table(1, 8, "B" + std::to_string(branch));
    }
    write_galaxy_file(dir / "BILLTEXT.LBX", make_lbx(bill));

    std::string estrings;
    for (std::size_t n = 0; n < 700; ++n) {
        estrings += (n == 644 ? "HYPER" : "x");
        estrings += '\0';
    }
    write_galaxy_file(dir / "ESTRINGS.LBX",
                      make_lbx({make_table(1, static_cast<std::uint16_t>(estrings.size() + 10), estrings)}));
    return dir;
}

}  // namespace openmoo2::test
