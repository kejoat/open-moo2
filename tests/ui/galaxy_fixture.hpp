// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A synthetic data folder with the pictures the galaxy map draws (no game data): FONTS.LBX (palette 0), BUFFER0.LBX
// (frame 0 with a palette part, star sprites 148..183, black holes 184..187) and STARBG.LBX (three 640x480 starfield
// layers with one pixel each, nebula pictures 6..53). Colours encode what was drawn:
//   starfield layer k: one pixel of colour 10 + k at (30 + 10k, 30)
//   frame: a 640x20 bar of colour 1 at the top of the screen (palette part: colours 0..1)
//   nebula kind k, step s: 10x10 block of colour 50 + 4k + s
//   star class c, size+step i: (7 - (i % 3) * 2)-wide square of colour 100 + 6c + i
//   black hole step s: 9x9 square of colour 200 + s
//   HESTRNGS.LBX: 393 strings; 225 "%d turn", 226 "%d turns", 387 "pending", 392 "no target", the others "x"
//   what a turn reads (#541), without words: ESTRINGS, RSTRING0, KENTEXT1, JIMTEXT2, EVENTMSE, TECHNAME, SHIPNAME,
//   RACESTUF, CMBTSFX and SPHERSFX (explosions of width 7 and 1 frame)
//   fleet icon entry e (205..264): square of side 3 + e % 5, colour 20 + (e - 205)
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../formats/gfx_builder.hpp"
#include "../formats/text_builder.hpp"
#include "../test_tmp.hpp"

namespace openmoo2::test {

// Writes the bytes as a file.
inline void write_galaxy_file(const std::filesystem::path& path, const formats::Bytes& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
              static_cast<std::streamsize>(bytes.size()));
}

// The entry of a string table with the given strings.
inline formats::Bytes string_table(const std::vector<std::string>& strings) {
    formats::Bytes payload;
    for (const std::string& s : strings) {
        payload.insert(payload.end(), s.begin(), s.end());
        payload.push_back(0);
    }
    formats::Bytes entry{1, 0, static_cast<std::uint8_t>(payload.size() & 0xFF),
                         static_cast<std::uint8_t>(payload.size() >> 8)};
    entry.insert(entry.end(), payload.begin(), payload.end());
    return entry;
}

// A HESTRNGS.LBX with the given strings.
inline void write_h_strings(const std::filesystem::path& dir, const std::vector<std::string>& strings) {
    write_galaxy_file(dir / "HESTRNGS.LBX", make_lbx({string_table(strings)}));
}

// The archives a turn does not run without (src/app/src/game_inputs.cpp): tables of the right size, all texts empty.
inline const std::vector<std::string>& turn_files() {
    static const std::vector<std::string> kNames{"TECHNAME.LBX", "SHIPNAME.LBX", "KENTEXT1.LBX", "JIMTEXT2.LBX",
                                                 "ESTRINGS.LBX", "RSTRING0.LBX", "EVENTMSE.LBX", "RACESTUF.LBX",
                                                 "CMBTSFX.LBX",  "SPHERSFX.LBX"};
    return kNames;
}
inline void write_turn_files(const std::filesystem::path& dir) {
    const Bytes strings = string_table([] {
        std::vector<std::string> empty(700);
        empty.emplace_back("x");  // the last one shows how many there are
        return empty;
    }());
    write_galaxy_file(dir / "ESTRINGS.LBX", make_lbx({strings}));
    write_galaxy_file(dir / "RSTRING0.LBX", make_lbx({strings}));
    write_galaxy_file(dir / "TECHNAME.LBX", make_lbx({[] {
                          Bytes names(600, 0);
                          names.push_back('x');
                          names.push_back(0);
                          return names;
                      }()}));
    write_galaxy_file(dir / "SHIPNAME.LBX", make_lbx({make_table(672, 16, "")}));
    const Bytes message = make_table(1, 200, "");
    write_galaxy_file(dir / "KENTEXT1.LBX", make_lbx(std::vector<Bytes>(30, message)));
    write_galaxy_file(dir / "JIMTEXT2.LBX", make_lbx(std::vector<Bytes>(30, message)));
    write_galaxy_file(dir / "EVENTMSE.LBX", make_lbx({message}));
    write_galaxy_file(dir / "RACESTUF.LBX", make_lbx(std::vector<Bytes>(7, Bytes(64, 0))));
    const Bytes explosion = make_picture(7, 1, {RleFrame(0).done()});
    write_galaxy_file(dir / "CMBTSFX.LBX", make_lbx(std::vector<Bytes>(0x35, explosion)));
    write_galaxy_file(dir / "SPHERSFX.LBX", make_lbx({explosion, explosion}));
}

// The strings the map itself reads: the words of the right panel's values.
inline std::vector<std::string> galaxy_h_strings() {
    std::vector<std::string> strings(393, "x");
    strings[225] = "%d turn";
    strings[226] = "%d turns";
    strings[387] = "pending";
    strings[392] = "no target";
    return strings;
}

// The test font of the formats tests (glyphs A and B in font 0) copied to fonts 1..3, the ones the star names use.
// Glyph A: slot 0 at (0,0), slot 1 at (2,0), slot 0 at (2,1); width 3. Glyph B: slot 2 at (0,0), slot 0 at (3,1);
// width 2.
inline formats::Bytes make_galaxy_font_entry() {
    formats::Bytes e = make_font_entry();
    const std::size_t base = 64;
    for (std::size_t f = 1; f <= 3; ++f) {
        for (const std::size_t table : {std::size_t{1324}, std::size_t{1340}, std::size_t{1356}}) {
            e[base + table + 2 * f] = e[base + table];
        }
        e[base + 1372 + 256 * f + 'A'] = 3;
        e[base + 1372 + 256 * f + 'B'] = 2;
        e[base + 2908 + 1024 * f + 4 * 'B'] = 7;
    }
    return e;
}

// Pictures of the fixture: a square, and a screen with one pixel.
inline formats::Bytes square_picture(std::uint16_t side, std::uint8_t colour) {
    RleFrame f(0);
    for (std::uint16_t r = 0; r < side; ++r) {
        f.run(0, Bytes(side, colour));
        if (r + 1 < side) {
            f.down(1);
        }
    }
    return make_picture(side, side, {f.done()});
}

inline formats::Bytes single_pixel_screen(std::uint16_t x, std::uint16_t y, std::uint8_t colour) {
    return make_picture(640, 480, {RleFrame(y).run(x, {colour}).done()});
}

// A picture of the size of the map's button for the end of a turn: plain metal of colour 3, "letters" of colour 9.
inline formats::Bytes turn_button_picture() {
    RleFrame f(0);
    for (int r = 0; r < 26; ++r) {
        Bytes row(65, 3);
        for (std::size_t x = 10; r >= 9 && r < 17 && x < 54; x += 2) {
            row[x] = 9;
        }
        f.run(0, row);
        if (r < 25) {
            f.down(1);
        }
    }
    return make_picture(65, 26, {f.done()});
}

// Writes the data folder described above and returns it. `turn_button`: that button in its real size.
inline std::filesystem::path make_galaxy_data(const std::string& name, bool turn_button = false) {
    const std::filesystem::path dir = unique_root(name);
    std::filesystem::create_directories(dir);
    write_galaxy_file(dir / "FONTS.LBX", make_lbx({make_galaxy_font_entry(), make_palette_entry()}));
    write_h_strings(dir, galaxy_h_strings());

    std::vector<Bytes> buffer0(265, square_picture(1, 3));
    buffer0[0] = make_picture(640, 20, {[] {
                                  RleFrame f(0);
                                  for (int r = 0; r < 20; ++r) {
                                      f.run(0, Bytes(640, 1));
                                      if (r < 19) {
                                          f.down(1);
                                      }
                                  }
                                  return f.done();
                              }()},
                              0, 0, 0, PartSpec{.start = 0, .colours = {{0, 0, 0}, {63, 63, 63}}});
    if (turn_button) {
        buffer0[2] = turn_button_picture();
    }
    for (std::size_t c = 0; c < 6; ++c) {
        for (std::size_t i = 0; i < 6; ++i) {
            buffer0[148 + 6 * c + i] =
                square_picture(static_cast<std::uint16_t>(7 - (i % 3) * 2), static_cast<std::uint8_t>(100 + 6 * c + i));
        }
    }
    for (std::size_t s = 0; s < 4; ++s) {
        buffer0[184 + s] = square_picture(9, static_cast<std::uint8_t>(200 + s));
    }
    for (std::size_t e = 205; e < 265; ++e) {
        buffer0[e] = square_picture(static_cast<std::uint16_t>(3 + e % 5), static_cast<std::uint8_t>(20 + (e - 205)));
    }
    write_galaxy_file(dir / "BUFFER0.LBX", make_lbx(buffer0));

    std::vector<Bytes> starbg(54, square_picture(1, 3));
    for (std::uint8_t k = 0; k < 3; ++k) {
        starbg[k] = single_pixel_screen(static_cast<std::uint16_t>(30 + 10 * k), 30, static_cast<std::uint8_t>(10 + k));
    }
    for (std::size_t k = 0; k < 12; ++k) {
        for (std::size_t s = 0; s < 4; ++s) {
            starbg[6 + 4 * k + s] = square_picture(10, static_cast<std::uint8_t>(50 + 4 * k + s));
        }
    }
    write_galaxy_file(dir / "STARBG.LBX", make_lbx(starbg));
    write_turn_files(dir);
    return dir;
}

}  // namespace openmoo2::test
