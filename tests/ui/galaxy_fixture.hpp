#pragma once
// A synthetic data folder with the pictures the galaxy map draws (no game data): FONTS.LBX (palette 0), BUFFER0.LBX
// (frame 0 with a palette part, star sprites 148..183, black holes 184..187) and STARBG.LBX (three 640x480 starfield
// layers with one pixel each, nebula pictures 6..53). Colours encode what was drawn:
//   starfield layer k: one pixel of colour 10 + k at (30 + 10k, 30)
//   frame: a 640x20 bar of colour 1 at the top of the screen (palette part: colours 0..1)
//   nebula kind k, step s: 10x10 block of colour 50 + 4k + s
//   star class c, size+step i: (7 - (i % 3) * 2)-wide square of colour 100 + 6c + i
//   black hole step s: 9x9 square of colour 200 + s
#include <filesystem>
#include <fstream>
#include <vector>

#include "../formats/gfx_builder.hpp"
#include "../test_tmp.hpp"

namespace openmoo2::test {

inline void write_galaxy_file(const std::filesystem::path& path, const formats::Bytes& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
              static_cast<std::streamsize>(bytes.size()));
}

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

inline std::filesystem::path make_galaxy_data(const std::string& name) {
    const std::filesystem::path dir = unique_root(name);
    std::filesystem::create_directories(dir);
    write_galaxy_file(dir / "FONTS.LBX", make_lbx({make_font_entry(), make_palette_entry()}));

    std::vector<Bytes> buffer0(188, square_picture(1, 3));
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
    for (std::size_t c = 0; c < 6; ++c) {
        for (std::size_t i = 0; i < 6; ++i) {
            buffer0[148 + 6 * c + i] =
                square_picture(static_cast<std::uint16_t>(7 - (i % 3) * 2), static_cast<std::uint8_t>(100 + 6 * c + i));
        }
    }
    for (std::size_t s = 0; s < 4; ++s) {
        buffer0[184 + s] = square_picture(9, static_cast<std::uint8_t>(200 + s));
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
    return dir;
}

}  // namespace openmoo2::test
