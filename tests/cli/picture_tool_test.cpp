// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// `openmoo2-tool picture windows` (#904) on a made-up painting: the file it writes is one the game reads.
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "../made_up_hall.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/cli/tool.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/picture_windows.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// Exit code and output of one call of the tool.
struct Run {
    int code;
    std::string out;
    std::string err;
};
Run run(const std::vector<std::string>& args) {
    const std::vector<std::string_view> v(args.begin(), args.end());
    std::ostringstream out;
    std::ostringstream err;
    const int code = cli::Tool{}.run(v, out, err);
    return {code, out.str(), err.str()};
}

void write_png(const fs::path& path, const formats::RgbImage& picture) {
    const auto bytes = formats::encode_png_rgb(picture.width, picture.height, picture.rgb);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST_CASE("tool: picture windows writes the file the game reads", "[cli][own]") {
    const fs::path dir = test::unique_root("picture-tool");
    fs::create_directories(dir);
    const render::Size size{1000, 560};
    write_png(dir / "hall.png", test::painted_hall(size, test::hall_windows(size)));
    const std::string picture = (dir / "hall.png").string();
    const std::string file = (dir / "hall.txt").string();

    const Run shown = run({"picture", "windows", picture});
    CHECK(shown.code == 0);
    CHECK(shown.out.find("picture 1000 560\n") != std::string::npos);
    CHECK_FALSE(fs::exists(file));  // nothing is written unless asked

    CHECK(run({"--json", "picture", "windows", picture, "--out", file}).out.find("\"windows\": \"12\"") !=
          std::string::npos);
    const auto windows = render::parse_hall_places(read(file), size);
    REQUIRE(windows);
    CHECK(windows->windows.size() == 12);
    CHECK(run({"picture", "windows", picture, "--out", file}).code == 1);  // it exists
    CHECK(run({"picture", "windows", picture, "--out", file, "--force"}).code == 0);

    // Another format gives the same windows (#1177): a BMP, whose rows go from below and whose colours are turned
    // round.
    const formats::RgbImage hall = test::painted_hall(size, test::hall_windows(size));
    std::string bmp = {'B', 'M'};
    const auto put = [&bmp](std::uint32_t value, int bytes) {
        for (int k = 0; k < bytes; ++k) {
            bmp.push_back(static_cast<char>(static_cast<std::uint8_t>(value >> (8 * k))));
        }
    };
    const auto length = static_cast<std::uint32_t>(hall.rgb.size());  // 1000 * 3 needs no filling
    for (const std::uint32_t value :
         {54 + length, 0U, 54U, 40U, hall.width, hall.height, 1U | (24U << 16), 0U, length, 2835U, 2835U, 0U, 0U}) {
        put(value, 4);
    }
    for (std::size_t row = hall.height; row-- > 0;) {
        for (std::size_t x = 0; x < hall.width; ++x) {
            const std::uint8_t* at = &hall.rgb[((row * hall.width) + x) * 3];
            put(at[2], 1);
            put(at[1], 1);
            put(at[0], 1);
        }
    }
    std::ofstream(dir / "hall.bmp", std::ios::binary) << bmp;
    const Run from_bmp = run({"picture", "windows", (dir / "hall.bmp").string()});
    REQUIRE(shown.out.find("# The round") != std::string::npos);
    REQUIRE(from_bmp.out.find("# The round") != std::string::npos);  // before it stands the name of the file
    CHECK(from_bmp.out.substr(from_bmp.out.find("# The round")) == shown.out.substr(shown.out.find("# The round")));

    // Fewer windows than a hall of the game needs: the file is made, and the tool says that it is not enough.
    CHECK(shown.out.find("warnings") == std::string::npos);
    write_png(dir / "few.png", test::painted_hall(size, test::hall_windows(size, 2)));
    const Run few = run({"picture", "windows", (dir / "few.png").string(), "--out", (dir / "few.txt").string()});
    CHECK(few.code == 0);
    CHECK(few.out.find("warnings: the game needs at least 6 windows") != std::string::npos);
    CHECK(fs::exists(dir / "few.txt"));

    // Errors.
    CHECK(run({"picture", "windows"}).code == 2);
    CHECK(run({"picture", "windows", picture, "--dark", "300"}).code == 2);
    CHECK(run({"picture", "windows", (dir / "none.png").string()}).err.find("none.png") != std::string::npos);
    CHECK(run({"picture", "windows", file}).code == 1);  // no picture
    write_png(dir / "wall.png", test::painted_hall({400, 200}, {}));
    CHECK(run({"picture", "windows", (dir / "wall.png").string()}).err.find("--light") != std::string::npos);
}
