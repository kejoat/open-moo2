// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A synthetic data folder for the viewer tests (no game data): FONTS.LBX (font + two palettes), PICS.LBX (a 3-frame
// picture with a palette part, a still picture, a palette entry) and DATA.LBX (plain bytes).
#include <filesystem>
#include <fstream>

#include "../formats/gfx_builder.hpp"
#include "../test_tmp.hpp"

namespace openmoo2::test {

// Writes the bytes as a file.
inline void write_file(const std::filesystem::path& path, const formats::Bytes& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// Writes the data folder described above and returns it.
inline std::filesystem::path make_viewer_data(const std::string& name) {
    const std::filesystem::path dir = unique_root(name);
    std::filesystem::create_directories(dir);
    write_file(dir / "FONTS.LBX", make_lbx({make_font_entry(), make_palette_entry(), make_palette_entry()}));
    // 3x2 picture, frames: row 0 = 1 2 3 / frame 1 draws pixel (1,1) = 9 / frame 2 draws pixel (0,1) = 8
    const Bytes f0 = RleFrame(0).run(0, {1, 2, 3}).done();
    const Bytes f1 = RleFrame(1).run(1, {9}).done();
    const Bytes f2 = RleFrame(1).run(0, {8}).done();
    const Bytes anim =
        make_picture(3, 2, {f0, f1, f2}, 0, 0, 0, PartSpec{.start = 100, .colours = {{63, 0, 0}, {0, 63, 0}}});
    const Bytes still = make_picture(2, 2, {RleFrame(0).run(0, {5, 6}).down(1).run(0, {7, 4}).done()});
    write_file(dir / "PICS.LBX", make_lbx({anim, still, make_palette_entry()}));
    write_file(dir / "DATA.LBX", make_lbx({bytes_of("plain text entry, long enough to be guessed as text....")}));
    write_file(dir / "notes.txt", bytes_of("not an archive"));
    return dir;
}

}  // namespace openmoo2::test
