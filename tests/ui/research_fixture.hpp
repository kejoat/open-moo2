// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A synthetic data folder with what the research box draws and reads (no game data). Colours and places encode what was
// drawn:
//   FONTS.LBX: palette 0; the test font (glyphs A and B) in fonts 3 and 4 (height 2, hspace 1)
//   TECHSEL.LBX 14 background: pixel (0, 5) colour 31, palette part colours 224, 225; 15 + k headers: 10x3 of colour
//     40 + k; 27 cancel: 10x4 of colour 60
//   TECHNAME.LBX entry 0 (English): research field f = "F<f>", application a = string 83 + a = "A<a>"
//   BILLTEXT.LBX entry 372 = "PLACEHOLDER"; ESTRINGS.LBX string 644 = "HYPER"
#include <filesystem>
#include <string>
#include <vector>

#include "../formats/text_builder.hpp"
#include "colony_fixture.hpp"

namespace openmoo2::test {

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

inline std::filesystem::path make_research_data(const std::string& name) {
    const std::filesystem::path dir = unique_root(name);
    std::filesystem::create_directories(dir);
    write_galaxy_file(dir / "FONTS.LBX", make_lbx({make_research_font_entry(), make_palette_entry()}));

    std::vector<Bytes> techsel(28, square_picture(1, 3));
    techsel[14] = make_picture(472, 480, {RleFrame(5).run(0, {31}).done()}, 0, 0, 0,
                               PartSpec{.start = 224, .colours = {{1, 2, 3}, {4, 5, 6}}});
    for (std::size_t k = 0; k < 8; ++k) {
        RleFrame f(0);
        for (int r = 0; r < 3; ++r) {
            f.run(0, Bytes(10, static_cast<std::uint8_t>(40 + k)));
            if (r < 2) {
                f.down(1);
            }
        }
        techsel[15 + k] = make_picture(10, 3, {f.done()});
    }
    techsel[27] = solid_picture(10, 4, 60);
    write_galaxy_file(dir / "TECHSEL.LBX", make_lbx(techsel));

    std::string names;
    for (std::size_t f = 0; f < 83; ++f) {
        names += "F" + std::to_string(f) + '\0';
    }
    for (std::size_t a = 0; a < 212; ++a) {
        names += "A" + std::to_string(a) + '\0';
    }
    write_galaxy_file(dir / "TECHNAME.LBX", make_lbx({bytes_of(names)}));

    std::vector<Bytes> bill(373, make_table(1, 8, ""));
    bill[372] = make_table(1, 16, "PLACEHOLDER");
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
