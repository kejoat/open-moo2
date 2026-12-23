// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the PNG writer and of `openmoo2-tool image|palette|font` on synthetic archives (no game data).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "../formats/gfx_builder.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/cli/png.hpp"
#include "openmoo2/cli/tool.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {
// Exit code and output of one call of the tool, run in this process.
struct Run {
    int code;
    std::string out;
    std::string err;
};
Run run(std::initializer_list<std::string_view> args) {
    const std::vector<std::string_view> v(args);
    std::ostringstream out;
    std::ostringstream err;
    const int code = cli::Tool{}.run(v, out, err);
    return {code, out.str(), err.str()};
}

// File helpers.
fs::path write_file(const fs::path& path, const formats::Bytes& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path;
}

formats::Bytes read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::uint32_t be32(const formats::Bytes& b, std::size_t at) {
    return (std::uint32_t{b[at]} << 24) | (std::uint32_t{b[at + 1]} << 16) | (std::uint32_t{b[at + 2]} << 8) |
           b[at + 3];
}

// Made-up archives of pictures and fonts for the gfx commands.
struct Files {
    std::string pictures;  // PIC.LBX: entry 0 = 4x3 picture with 2 frames, entry 1 = picture with a palette part
    std::string fonts;     // FONTS.LBX: entry 0 = font file, entries 1-2 = palettes
    fs::path dir;
};

Files make_files(const std::string& name) {
    Files f;
    f.dir = test::unique_root(name);
    using test::RleFrame;
    const formats::Bytes pic0 =
        test::make_picture(4, 3, {RleFrame(0).run(1, {5, 6}).done(), RleFrame(1).run(0, {7}).done()}, 0, 0, 0);
    const formats::Bytes pic1 =
        test::make_picture(1, 1, {RleFrame(0).run(0, {0}).done()}, 0, 0, 0, test::PartSpec{0, {{63, 0, 0}}});
    f.pictures = write_file(f.dir / "game" / "PIC.LBX", test::make_lbx({pic0, pic1}, 0, 64)).generic_string();
    f.fonts = write_file(f.dir / "game" / "FONTS.LBX",
                         test::make_lbx(
                             {test::make_font_entry(), test::make_palette_entry(), test::make_palette_entry()}, 0, 64))
                  .generic_string();
    return f;
}
}  // namespace

TEST_CASE("png: checksums and stored deflate blocks", "[cli][png]") {
    const std::string s = "123456789";
    const std::span<const std::uint8_t> bytes(reinterpret_cast<const std::uint8_t*>(s.data()), s.size());
    CHECK(cli::crc32(bytes) == 0xCBF43926U);
    const std::string w = "Wikipedia";
    CHECK(cli::adler32({reinterpret_cast<const std::uint8_t*>(w.data()), w.size()}) == 0x11E60398U);

    const formats::Bytes rgba{1, 2, 3, 4, 5, 6, 7, 8};
    const formats::Bytes png = cli::encode_png_rgba(2, 1, rgba);
    REQUIRE(png.size() > 8);
    CHECK(
        std::equal(png.begin(), png.begin() + 8, formats::Bytes{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'}.begin()));
    // IHDR
    CHECK(be32(png, 8) == 13);
    CHECK(be32(png, 16) == 2);
    CHECK(be32(png, 20) == 1);
    CHECK(png[24] == 8);
    CHECK(png[25] == 6);
    CHECK(be32(png, 29) == cli::crc32({png.data() + 12, 17}));
    // IDAT: zlib header, one final stored block with the filtered scanline, Adler-32
    const std::size_t idat = 33;
    const std::uint32_t len = be32(png, idat);
    CHECK(png[idat + 4] == 'I');
    CHECK(png[idat + 8] == 0x78);
    CHECK(png[idat + 10] == 1);  // final block, stored
    CHECK(png[idat + 11] == 9);  // LEN = 1 filter byte + 8 pixel bytes
    const formats::Bytes line{0, 1, 2, 3, 4, 5, 6, 7, 8};
    CHECK(std::equal(line.begin(), line.end(), png.begin() + static_cast<std::ptrdiff_t>(idat + 15)));
    CHECK(be32(png, idat + 4 + len) == cli::adler32(line));
    CHECK(be32(png, idat + 8 + len) == cli::crc32({png.data() + idat + 4, len + 4}));
    CHECK(cli::encode_png_rgba(2, 2, rgba).empty());  // size mismatch
    // A picture larger than one stored block (65535 bytes) is split.
    const formats::Bytes big(300 * 100 * 4, 7);
    CHECK(cli::encode_png_rgba(300, 100, big).size() > big.size());
}

TEST_CASE("tool image: help, info and JSON", "[cli][image]") {
    for (const auto* action : {"info", "export"}) {
        const Run r = run({"image", action, "--help"});
        CHECK(r.code == 0);
        CHECK(r.out.find("Examples:") != std::string::npos);
    }
    CHECK(run({"image", "export", "--help"}).out.find("game data") != std::string::npos);
    const Files f = make_files("gfx-tool-info");
    const Run info = run({"image", "info", f.pictures});
    CHECK(info.code == 0);
    CHECK(info.out.find("4x3  frames 2") != std::string::npos);
    CHECK(info.out.find("palette 0+1") != std::string::npos);
    const Run json = run({"--json", "image", "info", f.pictures, "1"});
    CHECK(json.code == 0);
    CHECK(json.out.find("\"palette_part\": {\"start\": 0, \"count\": 1}") != std::string::npos);
    CHECK(json.out.find("\"coding\": \"rle\"") != std::string::npos);
    CHECK(run({"--json", "image", "info", f.pictures, "9"}).out.find("\"code\": \"bad-index\"") != std::string::npos);
    CHECK(run({"image", "info"}).code == 2);
    CHECK(run({"image", "info", f.fonts, "0"}).code == 1);  // the font entry is no picture
}

TEST_CASE("tool image: export writes PNG files with the composed palette", "[cli][image]") {
    const Files f = make_files("gfx-tool-export");
    const std::string out = (f.dir / "out").generic_string();
    const std::string palette = f.fonts + ":1";

    const Run dry = run({"image", "export", f.pictures, "0", "--out", out, "--dry-run", "--frames"});
    CHECK(dry.code == 0);
    CHECK(dry.out.find("would write") != std::string::npos);
    CHECK_FALSE(fs::exists(f.dir / "out"));

    const Run r = run({"--json", "image", "export", f.pictures, "0", "--out", out, "--frames", "--palette", palette});
    CHECK(r.code == 0);
    CHECK(r.out.find("\"game_data\": true") != std::string::npos);
    const formats::Bytes png0 = read_file(f.dir / "out" / "PIC_0000_000.png");
    const formats::Bytes png1 = read_file(f.dir / "out" / "PIC_0000_001.png");
    REQUIRE(png0.size() > 40);
    REQUIRE(png1.size() > 40);
    CHECK(be32(png0, 16) == 4);
    CHECK(be32(png0, 20) == 3);
    // Pixel (1, 0) of frame 0 has colour index 5 = palette 1 colour 5: (5, 10, 15) in 6 bits -> (20, 40, 61) in 8 bits;
    // the stored block holds the scanlines after a 15-byte zlib/block header.
    const std::size_t scan = 33 + 8 + 2 + 5;
    CHECK(png0[scan + 1 + 4] == 20);
    CHECK(png0[scan + 1 + 5] == 40);
    CHECK(png0[scan + 1 + 6] == 61);
    CHECK(png0[scan + 1 + 7] == 255);
    CHECK(png0[scan + 1] == 0);      // pixel (0, 0): transparent
    CHECK(png0[scan + 1 + 3] == 0);  // alpha of pixel (0, 0)

    // Existing files are an error unless --force.
    const Run again = run({"--json", "image", "export", f.pictures, "0", "--out", out, "--frame", "1"});
    CHECK(again.code == 1);
    CHECK(again.out.find("\"code\": \"output-exists\"") != std::string::npos);
    CHECK(run({"image", "export", f.pictures, "0", "--out", out, "--frame", "1", "--force"}).code == 0);

    // The picture's own palette part wins over the base palette.
    CHECK(run({"image", "export", f.pictures, "1", "--out", out, "--palette", palette}).code == 0);
    const formats::Bytes part = read_file(f.dir / "out" / "PIC_0001_000.png");
    const std::size_t pscan = 33 + 8 + 2 + 5;
    CHECK(part[pscan + 1] == 255);
    CHECK(part[pscan + 2] == 0);
    CHECK(part[pscan + 4] == 255);
}

TEST_CASE("tool image: never writes into the source folder, usage errors", "[cli][image]") {
    const Files f = make_files("gfx-tool-source");
    const std::string game = (f.dir / "game").generic_string();
    const Run r = run({"--json", "image", "export", f.pictures, "0", "--out", game});
    CHECK(r.code == 1);
    CHECK(r.out.find("\"code\": \"output-in-source-folder\"") != std::string::npos);
    CHECK_FALSE(fs::exists(f.dir / "game" / "PIC_0000_000.png"));
    // The palette archive's folder counts too.
    const Run r2 = run({"image", "export", f.pictures, "0", "--out", game, "--palette", f.fonts + ":0"});
    CHECK(r2.code == 1);

    const std::string out = (f.dir / "o").generic_string();
    CHECK(run({"image", "export", f.pictures, "0"}).code == 2);                // --out missing
    CHECK(run({"image", "export", f.pictures, "--out", out}).code == 2);       // ENTRY missing
    CHECK(run({"image", "export", f.pictures, "x", "--out", out}).code == 2);  // ENTRY not a number
    CHECK(run({"image", "export", f.pictures, "0", "--out", out, "--frame", "0", "--frames"}).code == 2);
    CHECK(run({"image", "export", f.pictures, "0", "--out", out, "--bogus"}).code == 2);
    CHECK(run({"image", "export", f.pictures, "0", "--out", out, "--palette", "nocolon"}).code == 2);
    CHECK(run({"image", "export", f.pictures, "0", "--out", out, "--frame", "5"}).code == 1);  // bad frame
    CHECK(run({"image", "export", f.pictures, "7", "--out", out}).code == 1);                  // bad entry
    CHECK(run({"image", "export", (f.dir / "NOPE.LBX").generic_string(), "0", "--out", out}).code == 1);
    CHECK_FALSE(fs::exists(f.dir / "o"));
}

TEST_CASE("tool palette: export writes swatches and cursors", "[cli][palette]") {
    const Files f = make_files("gfx-tool-palette");
    const std::string out = (f.dir / "pal").generic_string();
    const Run r = run({"--json", "palette", "export", f.fonts, "--out", out});
    CHECK(r.code == 0);
    for (const auto* name :
         {"FONTS_palette00.png", "FONTS_cursors00.png", "FONTS_palette01.png", "FONTS_cursors01.png"}) {
        CHECK(fs::exists(f.dir / "pal" / name));
    }
    const formats::Bytes swatch = read_file(f.dir / "pal" / "FONTS_palette00.png");
    CHECK(be32(swatch, 16) == 128);
    CHECK(be32(swatch, 20) == 128);
    const formats::Bytes cursors = read_file(f.dir / "pal" / "FONTS_cursors00.png");
    CHECK(be32(cursors, 16) == 480);
    CHECK(be32(cursors, 20) == 24);
    CHECK(run({"palette", "export", f.fonts, "--out", out}).code == 1);  // exists
    CHECK(run({"palette", "export", f.fonts, "--out", out, "--palette", "1", "--force"}).code == 0);
    CHECK(run({"palette", "export", f.fonts, "--out", out, "--palette", "2"}).code == 1);  // only palettes 0 and 1
    CHECK(run({"palette", "export", f.fonts, "--out", (f.dir / "game").generic_string()}).code == 1);
    CHECK(run({"palette", "export", f.fonts}).code == 2);
    CHECK(run({"palette", "export", f.pictures, "--out", out + "2"}).code == 1);  // entry 1 is no palette
}

TEST_CASE("tool font: info and render", "[cli][font]") {
    const Files f = make_files("gfx-tool-font");
    const Run info = run({"--json", "font", "info", f.fonts});
    CHECK(info.code == 0);
    CHECK(info.out.find("\"index\": 0, \"height\": 2, \"horizontal_spacing\": 1, \"vertical_spacing\": 1, "
                        "\"glyphs\": 2, \"max_width\": 3") != std::string::npos);
    CHECK(info.out.find("\"palettes\": 2") != std::string::npos);
    CHECK(run({"font", "info", f.fonts}).out.find("height") != std::string::npos);

    const std::string out = (f.dir / "font").generic_string();
    const Run text = run({"--json", "font", "render", f.fonts, "--font", "0", "--text", "AB", "--out", out, "--style",
                          "1", "--outline", "9"});
    CHECK(text.code == 0);
    const formats::Bytes png = read_file(f.dir / "font" / "FONTS_font0_text.png");
    REQUIRE(png.size() > 40);
    CHECK(be32(png, 16) == 9);  // B draws a pixel at x 7 (past its advance); the outline pass moves it to x 8
    const Run sheet =
        run({"font", "render", f.fonts, "--font", "0", "--sheet", "--out", out, "--palette", f.fonts + ":0"});
    CHECK(sheet.code == 0);
    const formats::Bytes sheet_png = read_file(f.dir / "font" / "FONTS_font0.png");
    CHECK(be32(sheet_png, 16) == (3 + 2) * 16);
    CHECK(be32(sheet_png, 20) == (2 + 2) * 16);

    CHECK(run({"font", "render", f.fonts, "--font", "0", "--out", out}).code == 2);  // neither --text nor --sheet
    CHECK(run({"font", "render", f.fonts, "--font", "0", "--text", "A", "--sheet", "--out", out}).code == 2);
    CHECK(run({"font", "render", f.fonts, "--font", "6", "--text", "A", "--out", out}).code == 2);
    CHECK(run({"font", "render", f.fonts, "--font", "0", "--text", "A", "--out", out, "--style", "9"}).code == 2);
    CHECK(run({"font", "render", f.fonts, "--font", "0", "--text", "A", "--out", out, "--colours", "1,x"}).code == 2);
    CHECK(run({"font", "render", f.fonts, "--font", "0", "--text", "A", "--out", out + "2"}).code == 0);
    CHECK(run({"font", "render", f.fonts, "--font", "0", "--text", "A", "--out", out + "2"}).code == 1);  // exists
    CHECK(run({"font", "render", f.fonts, "--font", "0", "--text", "A", "--out", (f.dir / "game").generic_string()})
              .code == 1);
    CHECK(run({"font", "info", f.pictures}).code == 1);  // entry 0 is not a font entry
}
