// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The folder with the player's own pictures (#904): what is found, and that missing, broken and huge files, wrong
// numbers, the switched-off setting and Classic give no hall and no crash. The pictures are made up here.
#include "openmoo2/app/own_pictures.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "../made_up_hall.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/picture_windows.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr render::Size kSmall{800, 450};

void write(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
void write(const fs::path& path, const std::string& text) {
    write(path, std::vector<std::uint8_t>(text.begin(), text.end()));
}

std::vector<std::uint8_t> png(const formats::RgbImage& picture) {
    return formats::encode_png_rgb(picture.width, picture.height, picture.rgb);
}

// NAME.png and NAME.txt.
void write_hall(const fs::path& folder, const std::string& name, render::Size size = kSmall) {
    const auto windows = test::hall_windows(size);
    write(folder / (name + ".png"), png(test::painted_hall(size, windows)));
    write(folder / (name + ".txt"), render::write_hall_places(size, {.windows = windows}));
}

// A folder of saves with the folder of the pictures beside it.
struct Folders {
    fs::path root = test::unique_root("own-pictures");
    fs::path saves = root / "saves";
    fs::path council = root / "pictures" / "council";
    Folders() {
        fs::remove_all(root);
        fs::create_directories(saves);
        fs::create_directories(council);
    }
};

}  // namespace

TEST_CASE("own pictures: the folder lies beside the saves", "[app][own]") {
    const Folders f;
    CHECK(app::council_pictures_folder(f.saves) == f.council.lexically_normal());
    CHECK(app::council_pictures_folder(f.saves / "") == f.council.lexically_normal());
    CHECK(app::council_pictures_folder({}).empty());  // a run by a machine has none
}

TEST_CASE("own pictures: every picture with its text file is a hall", "[app][own]") {
    const Folders f;
    CHECK(app::find_own_halls(f.council) == nullptr);  // empty
    CHECK(app::find_own_halls(f.root / "nothing") == nullptr);
    CHECK(app::find_own_halls({}) == nullptr);
    write_hall(f.council, "a");
    write_hall(f.council, "b", {900, 300});
    write(f.council / "notes.md", std::string{"no picture"});
    const auto halls = app::find_own_halls(f.council);
    REQUIRE(halls);
    REQUIRE(halls->halls.size() == 2);
    CHECK(halls->halls[0].size == kSmall);
    CHECK(halls->halls[1].size == render::Size{900, 300});
    CHECK(halls->halls[0].windows == test::hall_windows(kSmall));
    const auto picture = halls->open(1);
    REQUIRE(picture);
    CHECK(picture->width == 900);
    CHECK(halls->open(2) == nullptr);
    // A file that is gone or broken when it is needed.
    fs::remove(f.council / "b.png");
    CHECK(halls->open(1) == nullptr);
    write(f.council / "a.png", std::string{"no longer a picture"});
    CHECK(halls->open(0) == nullptr);
}

TEST_CASE("own pictures: files that cannot be used are left out", "[app][own]") {
    const Folders f;
    const auto windows = test::hall_windows(kSmall);
    const std::string text = render::write_hall_places(kSmall, {.windows = windows});
    const std::vector<std::uint8_t> good = png(test::painted_hall(kSmall, windows));

    SECTION("a picture without its text file") {
        write(f.council / "a.png", good);
    }
    SECTION("a text file without its picture") {
        write(f.council / "a.txt", text);
    }
    SECTION("not a picture") {
        write(f.council / "a.png", std::string{"GIF89a and so on"});
        write(f.council / "a.txt", text);
    }
    SECTION("an empty file") {
        write(f.council / "a.png", std::string{});
        write(f.council / "a.txt", text);
    }
    SECTION("a header that asks for too much") {
        std::vector<std::uint8_t> huge = good;
        huge[16] = huge[20] = 0x7F;  // width and height above 2 000 000 000
        write(f.council / "a.png", huge);
        write(f.council / "a.txt", text);
    }
    SECTION("more pixels than are shown") {
        std::vector<std::uint8_t> large = good;
        large[18] = large[22] = 0x1F;  // about 8000 x 8000
        write(f.council / "a.png", large);
        write(f.council / "a.txt", text);
    }
    SECTION("the text of another picture") {
        write(f.council / "a.png", good);
        write(f.council / "a.txt", render::write_hall_places({801, 450}, {.windows = windows}));
    }
    SECTION("nonsense in the text file") {
        write(f.council / "a.png", good);
        write(f.council / "a.txt", text + "window 1 2 3\n");
    }
    SECTION("a huge text file") {
        write(f.council / "a.png", good);
        write(f.council / "a.txt", text + std::string(render::kLargestWindowFile, '#'));
    }
    SECTION("too few windows") {
        write(f.council / "a.png", good);
        write(f.council / "a.txt",
              render::write_hall_places(kSmall, {.windows = {windows.begin(), windows.begin() + 5}}));
    }
    SECTION("a folder with the name of a picture") {
        fs::create_directories(f.council / "a.png");
        write(f.council / "a.txt", text);
    }
    CHECK(app::find_own_halls(f.council) == nullptr);
    // The good one beside it is still used.
    write_hall(f.council, "z");
    const auto halls = app::find_own_halls(f.council);
    REQUIRE(halls);
    CHECK(halls->halls.size() == 1);
}

TEST_CASE("own pictures: a picture cut off in its middle is refused when it is opened", "[app][own]") {
    const Folders f;
    write_hall(f.council, "a");
    std::vector<std::uint8_t> half = png(test::painted_hall(kSmall, test::hall_windows(kSmall)));
    half.resize(half.size() / 2);
    write(f.council / "a.png", half);
    const auto halls = app::find_own_halls(f.council);  // its header is whole
    REQUIRE(halls);
    CHECK(halls->open(0) == nullptr);
}

TEST_CASE("own pictures: never in Classic, never with the setting off", "[app][own][classic]") {
    const Folders f;
    write_hall(f.council, "a");
    app::Session session;
    session.save_dir = f.saves;
    session.comforts = ComfortFeatures{};
    session.game_mode = save::SidecarMode::modern;
    CHECK(app::own_halls(session) != nullptr);  // on by default
    session.comforts.own_pictures = false;
    CHECK(app::own_halls(session) == nullptr);
    session.comforts.own_pictures = true;  // even if something switched it on
    session.game_mode = save::SidecarMode::classic;
    CHECK(app::own_halls(session) == nullptr);
    session.game_mode = save::SidecarMode::modern;
    session.program_mode = save::SidecarMode::classic;
    CHECK(app::own_halls(session) == nullptr);
    session.program_mode = save::SidecarMode::modern;
    CHECK(app::own_halls(session) != nullptr);
    CHECK_FALSE(ComfortFeatures::none().own_pictures);
    session.save_dir.clear();  // a run without a folder of its own
    CHECK(app::own_halls(session) == nullptr);
}

TEST_CASE("own pictures: damaged picture data with right check sums never gets through as another size", "[app][own]") {
    const formats::RgbImage small = test::painted_hall({64, 40}, {});
    const std::vector<std::uint8_t> good = png(small);
    const auto crc = [](std::span<const std::uint8_t> data) {
        std::uint32_t c = 0xFFFFFFFFU;
        for (const std::uint8_t b : data) {
            c ^= b;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1U) != 0 ? 0xEDB88320U ^ (c >> 1) : c >> 1;
            }
        }
        return c ^ 0xFFFFFFFFU;
    };
    // The picture data are one chunk behind the header: 8 bytes signature, 25 header, 8 length and name.
    const std::size_t start = 8 + 25 + 8;
    const std::size_t length =
        (std::size_t{good[33]} << 24) | (std::size_t{good[34]} << 16) | (std::size_t{good[35]} << 8) | good[36];
    REQUIRE(start + length + 4 < good.size());
    std::uint32_t seed = 1904;
    const auto next = [&seed](std::size_t below) {
        seed = (seed * 1664525U) + 1013904223U;
        return static_cast<std::size_t>(seed >> 8) % below;
    };
    for (int n = 0; n < 3000; ++n) {
        std::vector<std::uint8_t> bad = good;
        for (std::size_t k = next(4); k < 4; ++k) {
            bad[start + (n % 2 == 0 ? next(12) : next(length))] = static_cast<std::uint8_t>(next(256));
        }
        const std::uint32_t sum = crc(std::span(bad).subspan(start - 4, length + 4));
        for (std::size_t k = 0; k < 4; ++k) {
            bad[start + length + k] = static_cast<std::uint8_t>(sum >> (24 - (8 * k)));
        }
        const auto read = formats::decode_png(bad);
        if (read && (read->width != 64 || read->height != 40 || read->rgb.size() != std::size_t{64} * 40 * 3)) {
            FAIL("changed picture " << n << " has another size");
        }
    }
    // A second header cannot ask for more than the first one said.
    std::vector<std::uint8_t> twice(good.begin(), good.begin() + 33);
    twice.insert(twice.end(), good.begin() + 8, good.end());
    const auto two = formats::decode_png(twice);
    REQUIRE_FALSE(two);
    CHECK(two.error().find("two IHDR") != std::string::npos);
}
