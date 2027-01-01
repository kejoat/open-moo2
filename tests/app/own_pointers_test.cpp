// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The folder with the player's own mouse pointers (#2426): what is found, and that a wrong, broken, huge or foreign
// file is refused and leaves the others alone. The pictures are made up here.
#include "openmoo2/app/own_pointers.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

#include "../made_up_png.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/file_notices.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;
using ui::PointerShape;

namespace {

struct Folder {
    fs::path root = test::unique_root("own-pointers");
    fs::path saves = root / "saves";
    fs::path pointers = root / "pictures" / "pointers";
    Folder() {
        fs::create_directories(saves);
        fs::create_directories(pointers);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
    Folder(Folder&&) = delete;
    Folder& operator=(Folder&&) = delete;
    ~Folder() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    void put(const std::string& name, const Bytes& bytes) const {
        std::ofstream(pointers / name, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    [[nodiscard]] app::OwnPointers read() const { return app::read_own_pointers(app::own_pointers_folder(saves)); }
};

const render::PointerFilmPtr& idle(const app::OwnPointers& own, PointerShape shape, std::size_t more = 0) {
    REQUIRE(own.looks);
    return own.looks->shapes[static_cast<std::size_t>(shape) + more].idle;
}

}  // namespace

TEST_CASE("own pointers: files with the right names, in any letter case (#2426)", "[app][pointer]") {
    const Folder f;
    CHECK(app::own_pointers_folder(f.saves) == f.pointers);
    CHECK(app::own_pointers_folder({}).empty());
    CHECK_FALSE(f.read().looks);  // an empty folder is no fault
    CHECK(f.read().refused.empty());
    f.put("normal.png", test::square_png(32, {1, 2, 3, 255}));
    f.put("Attack.PNG", test::square_png(64, {4, 5, 6, 100}));
    f.put("move-ne.png", test::square_png(16, {7, 8, 9, 255}));
    f.put("waiting.png", test::square_png(256, {7, 8, 9, 0}));
    f.put("holiday.png", test::square_png(32, {1, 2, 3, 255}));
    f.put("scan.jpg", test::square_png(32, {1, 2, 3, 255}));
    fs::create_directories(f.pointers / "boarding.png");  // a folder
    const app::OwnPointers own = f.read();
    CHECK(own.refused.empty());
    // The corner clicks, and of every other picture the middle.
    REQUIRE(idle(own, PointerShape::normal));
    CHECK(idle(own, PointerShape::normal)->hot == render::Point{0, 0});
    REQUIRE(idle(own, PointerShape::attack));
    CHECK(idle(own, PointerShape::attack)->hot == render::Point{32, 32});
    CHECK(idle(own, PointerShape::attack)->dots == render::kPointerDots);  // a finer picture is as large as the others
    const Bytes& bytes = idle(own, PointerShape::attack)->pictures.at(0).bytes;
    REQUIRE(bytes.size() == 64 * 64 * 4);
    CHECK(Bytes(bytes.begin(), bytes.begin() + 4) == Bytes{4, 5, 6, 100});
    CHECK(idle(own, PointerShape::move_first, 1));
    CHECK_FALSE(idle(own, PointerShape::move_first));
    CHECK(idle(own, PointerShape::waiting));
    CHECK_FALSE(idle(own, PointerShape::scan));
    CHECK_FALSE(idle(own, PointerShape::boarding));
}

TEST_CASE("own pointers: a file that cannot be used is refused, the others count (#2426)", "[app][pointer]") {
    const Folder f;
    const Bytes good = test::square_png(32, {1, 2, 3, 255});
    f.put("normal.png", good);
    // Every one of them for the attack: too small, too large, not square, no PNG, cut off, a wrong check sum, a size
    // that is not the file's, more than the program reads, sixteen bits.
    Bytes broken = good;
    broken[60] ^= 0x55;
    Bytes lies = good;
    lies[19] = 33;
    test::MadePng deep{.width = 16, .height = 16, .depth = 16, .pixels = Bytes(16 * 16 * 8, 1)};
    const std::vector<Bytes> wrong{
        test::square_png(15, {1, 2, 3, 4}),
        test::square_png(257, {1, 2, 3, 4}),
        test::png_file({.width = 32, .height = 16, .pixels = Bytes(32 * 16 * 4, 1)}),
        test::png_file({.width = 70'000, .height = 70'000, .pixels = {}}),
        {},
        {'G', 'I', 'F', '8', '9', 'a', 0, 0},
        Bytes(good.begin(), good.begin() + 40),
        Bytes(good.begin(), good.end() - 20),
        broken,
        lies,
        Bytes(app::kMostPointerBytes + 1, 0),
        test::png_file(deep),
    };
    for (std::size_t i = 0; i < wrong.size(); ++i) {
        INFO(i);
        f.put("attack.png", wrong[i]);
        const app::OwnPointers own = f.read();
        CHECK(idle(own, PointerShape::normal));
        CHECK_FALSE(idle(own, PointerShape::attack));
        CHECK(own.refused == std::vector<fs::path>{f.pointers / "attack.png"});
    }
    fs::remove(f.pointers / "normal.png");
    CHECK_FALSE(f.read().looks);  // nothing is left: the original's pointers stand there
    // Repaired: it counts the next time the folder is looked at.
    f.put("attack.png", good);
    CHECK(idle(f.read(), PointerShape::attack));
    CHECK(f.read().refused.empty());
}

TEST_CASE("own pointers: a folder with very many files (#2426)", "[app][pointer]") {
    const Folder f;
    for (int i = 0; i < 300; ++i) {
        f.put(std::format("picture-{}.png", i), {1, 2, 3});
    }
    f.put("normal.png", test::square_png(32, {1, 2, 3, 255}));
    CHECK(idle(f.read(), PointerShape::normal));
    CHECK(f.read().refused.empty());  // files of other names are none of ours
    CHECK_FALSE(app::read_own_pointers(f.root / "nowhere").looks);
}

TEST_CASE("own pointers: the player is told which file, each time the folder is looked at (#2426)", "[app][pointer]") {
    app::FileNotices notices;
    for (int again = 0; again < 2; ++again) {
        notices.add(app::FileNotice::Kind::pointer_refused, "attack.png");
        const auto notice = notices.take();
        REQUIRE(notice);
        for (const Language language : {Language::english, Language::german}) {
            const std::string text = app::file_notice_text(*notice, language);
            CHECK(text.find("attack.png") != std::string::npos);
            CHECK(text.find("PNG") != std::string::npos);
            CHECK(text.find(std::to_string(app::kFewestPointerDots)) != std::string::npos);
            CHECK(text.find(std::to_string(app::kMostPointerDots)) != std::string::npos);
        }
    }
}
