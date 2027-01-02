// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The folder with the player's own pictures (#904): what is found, and that missing, broken and huge files, wrong
// numbers, the switched-off setting and Classic give no hall and no crash. The pictures are made up here.
#include "openmoo2/app/own_pictures.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <share.h>
#endif

#include "../made_up_hall.hpp"
#include "../picture_seeds.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/own_files_list.hpp"
#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/picture_windows.hpp"
#include "openmoo2/ui/own_hall.hpp"
#include "openmoo2/ui/own_scene.hpp"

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

// NAME with a grey wall of kSmall in another format, and NAME.txt.
void write_wall(const fs::path& folder, const std::string& name) {
    write(folder / name, test::picture_seed("jpeg-hall"));
    write((folder / name).replace_extension(".txt"),
          render::write_hall_places(kSmall, {.windows = test::hall_windows(kSmall)}));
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
        (void)app::take_refused_picture();  // of another test
    }
};

// The check sum of a chunk (its name and data).
std::uint32_t crc(std::span<const std::uint8_t> data) {
    std::uint32_t c = 0xFFFFFFFFU;
    for (const std::uint8_t b : data) {
        c ^= b;
        for (int k = 0; k < 8; ++k) {
            c = (c & 1U) != 0 ? 0xEDB88320U ^ (c >> 1) : c >> 1;
        }
    }
    return c ^ 0xFFFFFFFFU;
}

// A PNG of `size` with this compressed picture data.
std::vector<std::uint8_t> png_with(render::Size size, const std::vector<std::uint8_t>& compressed) {
    std::vector<std::uint8_t> out = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    const auto number = [&out](std::uint32_t v) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            out.push_back(static_cast<std::uint8_t>(v >> shift));
        }
    };
    const auto chunk = [&](std::string_view name, const std::vector<std::uint8_t>& data) {
        number(static_cast<std::uint32_t>(data.size()));
        const std::size_t start = out.size();
        out.insert(out.end(), name.begin(), name.end());
        out.insert(out.end(), data.begin(), data.end());
        number(crc(std::span(out).subspan(start)));
    };
    const auto w = static_cast<std::uint8_t>(size.w);
    const auto h = static_cast<std::uint8_t>(size.h);
    chunk("IHDR", {0, 0, 0, w, 0, 0, 0, h, 8, 2, 0, 0, 0});
    chunk("IDAT", compressed);
    chunk("IEND", {});
    return out;
}

}  // namespace

TEST_CASE("own pictures: the folder lies beside the saves", "[app][own]") {
    const Folders f;
    CHECK(app::own_pictures_folder(f.saves, app::OwnPicture::council) == f.council.lexically_normal());
    CHECK(app::own_pictures_folder(f.saves / "", app::OwnPicture::council) == f.council.lexically_normal());
    CHECK(app::own_pictures_folder({}, app::OwnPicture::council).empty());  // a run by a machine has none
}

#ifdef _WIN32
TEST_CASE("own pictures: a file that another program holds is asked again later", "[app][own]") {
    const Folders f;
    write_hall(f.council, "a");
    const auto halls = app::find_own_pictures(f.council, app::OwnPicture::council);
    REQUIRE(halls != nullptr);
    std::FILE* held = _wfsopen((f.council / "a.png").c_str(), L"rb", _SH_DENYRW);
    REQUIRE(held != nullptr);
    CHECK(halls->open(0) == nullptr);
    std::fclose(held);
    CHECK(halls->open(0) != nullptr);  // the same size and time as before
}

TEST_CASE("own pictures: a file whose name is no text is passed over, the picture beside it is used", "[app][own]") {
    const Folders f;
    write_hall(f.council, "a");
    for (const std::wstring name : {L"\xD800x.png", L"0\xDC00.png", L"b.\xD800png"}) {
        write(f.council / fs::path(name), std::string("made up"));
    }
    const auto halls = app::find_own_pictures(f.council, app::OwnPicture::council);
    REQUIRE(halls != nullptr);
    CHECK(halls->halls.size() == 1);
    CHECK(halls->open(0) != nullptr);
    // The folder itself has such a name.
    const fs::path odd = f.root / fs::path(std::wstring(L"\xD800"));
    fs::create_directories(odd);
    write(odd / "a.png", std::string("made up"));
    CHECK(app::find_own_pictures(odd, app::OwnPicture::council) == nullptr);
}
#endif

TEST_CASE("own pictures: a JPEG is a hall like a PNG (#1177)", "[app][own]") {
    const Folders f;
    write_wall(f.council, "a.jpg");
    write_wall(f.council, "b.JPEG");
    write_hall(f.council, "c");
    const auto halls = app::find_own_pictures(f.council, app::OwnPicture::council);
    REQUIRE(halls != nullptr);
    REQUIRE(halls->halls.size() == 3);
    CHECK(halls->halls[0].name == "a.jpg");
    CHECK(halls->halls[1].size == kSmall);
    for (std::size_t i = 0; i < 3; ++i) {
        const auto picture = halls->open(i);
        REQUIRE(picture != nullptr);
        CHECK(picture->width == 800);
    }
    CHECK_FALSE(app::take_refused_picture());
}

TEST_CASE("own pictures: every format is found by its ending and read by its content (#1177)", "[app][own]") {
    const Folders f;
    const fs::path news = f.root / "pictures" / "news";
    fs::create_directories(news);
    write(news / "a.jpg", test::picture_seed("jpeg"));
    write(news / "b.webp", test::picture_seed("webp"));
    write(news / "c.gif", test::picture_seed("gif"));
    write(news / "d.bmp", test::picture_seed("bmp"));
    write(news / "e.TGA", test::picture_seed("tga"));
    write(news / "f.png", test::picture_seed("jpeg"));  // the wrong ending does no harm
    write(news / "g.jpg", png(test::painted_hall({48, 32}, {})));
    write(news / "h.svg", std::string("<svg/>"));  // not looked at
    const auto found = app::find_own_pictures(news, app::OwnPicture::news);
    REQUIRE(found != nullptr);
    REQUIRE(found->halls.size() == 7);
    for (std::size_t i = 0; i < 7; ++i) {
        INFO(found->halls[i].name);
        CHECK(found->halls[i].size == render::Size{48, 32});
        CHECK(found->open(i) != nullptr);
    }
    CHECK_FALSE(app::take_refused_picture());
}

TEST_CASE("own pictures: of files with the same name the PNG counts, then the JPEG (#1177)", "[app][own]") {
    const Folders f;
    const fs::path news = f.root / "pictures" / "news";
    fs::create_directories(news);
    const auto first_name = [&news] {
        const auto found = app::find_own_pictures(news, app::OwnPicture::news);
        REQUIRE(found != nullptr);
        CHECK(found->halls.size() == 1);
        return found->halls[0].name;
    };
    write(news / "x.gif", test::picture_seed("gif"));
    write(news / "x.tga", test::picture_seed("tga"));
    CHECK(first_name() == "x.tga");
    write(news / "x.bmp", test::picture_seed("bmp"));
    CHECK(first_name() == "x.bmp");
    write(news / "x.webp", test::picture_seed("webp"));
    CHECK(first_name() == "x.webp");
    write(news / "x.jpeg", test::picture_seed("jpeg"));
    CHECK(first_name() == "x.jpeg");
    write(news / "X.jpg", test::picture_seed("jpeg"));
    CHECK(first_name() == "X.jpg");
    write(news / "x.png", png(test::painted_hall({48, 32}, {})));
    CHECK(first_name() == "x.png");
    // The PNG counts also when it is damaged: nothing else is shown in its place.
    write(news / "x.png", std::string("no picture"));
    CHECK(app::find_own_pictures(news, app::OwnPicture::news) == nullptr);
    // More pictures than are looked at: every PNG stays.
    fs::remove(news / "x.png");
    for (int n = 0; n < 16; ++n) {
        write(news / ("z" + std::to_string(n) + ".png"), png(test::painted_hall({48, 32}, {})));
    }
    const auto many = app::find_own_pictures(news, app::OwnPicture::news);
    REQUIRE(many != nullptr);
    CHECK(many->halls.size() == app::kMostOwnPictures);
    CHECK(std::ranges::all_of(many->halls, [](const auto& hall) { return hall.name.ends_with(".png"); }));
}

TEST_CASE("own pictures: a damaged JPEG gives the usual picture, and the player hears of the first one (#1177)",
          "[app][own]") {
    const Folders f;
    std::vector<std::uint8_t> half = test::picture_seed("jpeg-hall");
    half.resize(half.size() / 2);
    write_wall(f.council, "a.jpg");
    write(f.council / "a.jpg", half);
    const auto halls = app::find_own_pictures(f.council, app::OwnPicture::council);  // its header is whole
    REQUIRE(halls != nullptr);
    CHECK_FALSE(app::take_refused_picture());
    CHECK(halls->open(0) == nullptr);
    const auto refused = app::take_refused_picture();
    REQUIRE(refused);
    CHECK(refused->file.filename() == "a.jpg");
    CHECK(refused->fault == formats::PictureFault::cut_off);
    CHECK_FALSE(app::take_refused_picture());
    // Too large by its header: refused before anything is unpacked.
    write(f.council / "a.jpg", test::picture_seed("jpeg-huge"));
    CHECK(app::find_own_pictures(f.council, app::OwnPicture::council) == nullptr);
    const auto large = app::take_refused_picture();
    REQUIRE(large);
    CHECK(large->fault == formats::PictureFault::too_large);
}

TEST_CASE("own pictures: a damaged picture does not keep a good one of its shape from being shown (#1489)",
          "[app][own]") {
    const Folders f;
    app::Session session;
    session.comforts = ComfortFeatures{};
    session.game_mode = save::SidecarMode::modern;
    session.save_dir = f.saves;
    const fs::path audience = f.root / "pictures" / "audience";
    fs::create_directories(audience);
    std::vector<std::uint8_t> half = test::picture_seed("jpeg-hall");  // a broken download
    half.resize(half.size() / 2);
    write(audience / "a.jpg", half);
    write(audience / "b.png", png(test::painted_hall(kSmall, {})));
    const auto found = app::own_pictures(session, app::OwnPicture::audience);
    REQUIRE(found != nullptr);
    REQUIRE(found->halls.size() == 2);
    ui::OwnScene scene("audience");
    scene.set_pictures(found);
    // A window of 1280x720, the 640x480 picture in its middle.
    CHECK(scene.fit({.area = {1280, 720}, .left = 160, .top = 0, .scale = 1.5}, [] { return ui::ScenePainting{}; }));
    // The player still hears of the damaged one.
    const auto refused = app::take_refused_picture();
    REQUIRE(refused);
    CHECK(refused->file.filename() == "a.jpg");
}

TEST_CASE("own pictures: a JPEG whose size stands far behind its beginning (#1177)", "[app][own]") {
    const Folders f;
    const fs::path news = f.root / "pictures" / "news";
    fs::create_directories(news);
    // Notes of a camera before the picture: more than what is read for the size at first.
    const std::vector<std::uint8_t> plain = test::picture_seed("jpeg");
    std::vector<std::uint8_t> file(plain.begin(), plain.begin() + 2);
    while (file.size() < 2 * app::kPictureHeadBytes) {
        file.insert(file.end(), {0xFF, 0xE1, 0xFF, 0xFF});
        file.resize(file.size() + 0xFFFD);
    }
    file.insert(file.end(), plain.begin() + 2, plain.end());
    write(news / "camera.jpg", file);
    const auto found = app::find_own_pictures(news, app::OwnPicture::news);
    REQUIRE(found != nullptr);
    CHECK(found->halls[0].size == render::Size{48, 32});
    CHECK(found->open(0) != nullptr);
}

TEST_CASE("own pictures: every picture with its text file is a hall", "[app][own]") {
    const Folders f;
    CHECK(app::find_own_pictures(f.council, app::OwnPicture::council) == nullptr);  // empty
    CHECK(app::find_own_pictures(f.root / "nothing", app::OwnPicture::council) == nullptr);
    CHECK(app::find_own_pictures({}, app::OwnPicture::council) == nullptr);
    write_hall(f.council, "a");
    write_hall(f.council, "b", {900, 300});
    write(f.council / "notes.md", std::string{"no picture"});
    const auto halls = app::find_own_pictures(f.council, app::OwnPicture::council);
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
    CHECK(app::find_own_pictures(f.council, app::OwnPicture::council) == nullptr);
    // The good one beside it is still used.
    write_hall(f.council, "z");
    const auto halls = app::find_own_pictures(f.council, app::OwnPicture::council);
    REQUIRE(halls);
    CHECK(halls->halls.size() == 1);
}

TEST_CASE("own pictures: a picture cut off in its middle is refused when it is opened", "[app][own]") {
    const Folders f;
    write_hall(f.council, "a");
    std::vector<std::uint8_t> half = png(test::painted_hall(kSmall, test::hall_windows(kSmall)));
    half.resize(half.size() / 2);
    write(f.council / "a.png", half);
    const auto halls = app::find_own_pictures(f.council, app::OwnPicture::council);  // its header is whole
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
    CHECK(app::own_pictures(session, app::OwnPicture::council) != nullptr);  // on by default
    session.comforts.own_pictures = false;
    CHECK(app::own_pictures(session, app::OwnPicture::council) == nullptr);
    session.comforts.own_pictures = true;  // even if something switched it on
    session.game_mode = save::SidecarMode::classic;
    CHECK(app::own_pictures(session, app::OwnPicture::council) == nullptr);
    session.game_mode = save::SidecarMode::modern;
    session.program_mode = save::SidecarMode::classic;
    CHECK(app::own_pictures(session, app::OwnPicture::council) == nullptr);
    session.program_mode = save::SidecarMode::modern;
    CHECK(app::own_pictures(session, app::OwnPicture::council) != nullptr);
    CHECK_FALSE(ComfortFeatures::none().own_pictures);
    // The same for the other formats, and Classic does not even look at a damaged one (#1177).
    write_wall(f.council, "b.jpg");
    write(f.council / "c.jpg", std::string("damaged"));
    session.program_mode = save::SidecarMode::classic;
    CHECK(app::own_pictures(session, app::OwnPicture::council) == nullptr);
    CHECK_FALSE(app::take_refused_picture());
    session.program_mode = save::SidecarMode::modern;
    const auto both = app::own_pictures(session, app::OwnPicture::council);
    REQUIRE(both != nullptr);
    CHECK(both->halls.size() == 2);
    CHECK(app::take_refused_picture());
    session.save_dir.clear();  // a run without a folder of its own
    CHECK(app::own_pictures(session, app::OwnPicture::council) == nullptr);
}

TEST_CASE("own pictures: damaged picture data with right check sums never gets through as another size", "[app][own]") {
    const formats::RgbImage small = test::painted_hall({64, 40}, {});
    const std::vector<std::uint8_t> good = png(small);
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

TEST_CASE("own pictures: picture data in countless pieces is refused, as an encoder writes them it is read",
          "[app][own]") {
    constexpr render::Size kTiny{60, 200};
    constexpr std::size_t kRow = 1 + (std::size_t{60} * 3);
    // Every row a piece of its own with an empty one behind it, as some encoders do.
    std::vector<std::uint8_t> rows = {0x78, 0x01};
    for (int y = 0; y < kTiny.h; ++y) {
        rows.insert(rows.end(), {0, static_cast<std::uint8_t>(kRow), 0, static_cast<std::uint8_t>(~kRow), 0xFF});
        rows.insert(rows.end(), kRow, 0);
        rows.insert(rows.end(), {static_cast<std::uint8_t>(y + 1 == kTiny.h ? 1 : 0), 0, 0, 0xFF, 0xFF});
    }
    const auto good = formats::decode_png(png_with(kTiny, rows));
    REQUIRE(good);
    CHECK(good->rgb.size() == std::size_t{60} * 200 * 3);

    // The same bits again and again: `length` bits, the first one the lowest.
    const auto repeated = [](std::uint32_t bits, int length, std::size_t bytes) {
        std::vector<std::uint8_t> out = {0x78, 0x01};
        out.resize(bytes, 0);
        for (std::size_t i = 0; i < (bytes - 2) * 8; ++i) {
            const auto bit = (bits >> (i % static_cast<std::size_t>(length))) & 1U;
            out[2 + (i / 8)] = static_cast<std::uint8_t>(out[2 + (i / 8)] | (bit << (i % 8)));
        }
        return out;
    };
    // Empty pieces, and pieces of one byte.
    for (const auto& [bits, length] : {std::pair{0b010U, 10}, std::pair{0b0000000'00001100'010U, 18}}) {
        CAPTURE(length);
        const auto bad = formats::decode_png(png_with(kTiny, repeated(bits, length, 500'000)));
        REQUIRE_FALSE(bad);
        CHECK(bad.error().find("blocks") != std::string::npos);
    }
}

TEST_CASE("own pictures: a picture is read once as long as its file is the same", "[app][own]") {
    const Folders f;
    write_hall(f.council, "a");
    const auto first = app::find_own_pictures(f.council, app::OwnPicture::council);
    REQUIRE(first != nullptr);
    const auto picture = first->open(0);
    REQUIRE(picture != nullptr);
    const auto again = app::find_own_pictures(f.council, app::OwnPicture::council);  // the next meeting
    REQUIRE(again != nullptr);
    CHECK(again->open(0) == picture);
    // Another file of the same name.
    write_hall(f.council, "a", {900, 450});
    const auto changed = app::find_own_pictures(f.council, app::OwnPicture::council);
    REQUIRE(changed != nullptr);
    const auto other = changed->open(0);
    REQUIRE(other != nullptr);
    CHECK(other != picture);
    CHECK(other->width == 900);
    // A file that cannot be used gives nothing, each time, and one that is gone as well.
    std::vector<std::uint8_t> cut = png(test::painted_hall(kSmall, {}));
    cut.resize(cut.size() / 2);
    write(f.council / "a.png", cut);
    CHECK(changed->open(0) == nullptr);
    CHECK(changed->open(0) == nullptr);
    fs::remove(f.council / "a.png");
    CHECK(changed->open(0) == nullptr);
}

TEST_CASE("own pictures: every scene has its folder, and only the council needs a text file (#1021)", "[app][own]") {
    const Folders f;
    app::Session session;
    session.comforts = ComfortFeatures{};
    session.game_mode = save::SidecarMode::modern;
    session.save_dir = f.saves;
    for (const auto& [what, name] :
         {std::pair{app::OwnPicture::audience, "audience"}, std::pair{app::OwnPicture::news, "news"},
          std::pair{app::OwnPicture::invaders, "invaders"},
          std::pair{app::OwnPicture::invaders_cave, "invaders-cave"}}) {
        CAPTURE(name);
        const fs::path folder = f.root / "pictures" / name;
        CHECK(app::own_pictures_folder(f.saves, what) == folder.lexically_normal());
        CHECK(app::own_pictures(session, what) == nullptr);
        fs::create_directories(folder);
        write(folder / "16x9.png", png(test::painted_hall(kSmall, {})));
        write(folder / "broken.png", std::string("no picture"));
        const auto found = app::own_pictures(session, what);
        REQUIRE(found != nullptr);
        REQUIRE(found->halls.size() == 1);
        CHECK(found->halls[0].size == kSmall);
        CHECK(found->halls[0].windows.empty());
        const auto picture = found->open(0);
        REQUIRE(picture != nullptr);
        CHECK(picture->width == 800);
        session.comforts.own_pictures = false;
        CHECK(app::own_pictures(session, what) == nullptr);
        session.comforts.own_pictures = true;
        session.game_mode = save::SidecarMode::classic;
        CHECK(app::own_pictures(session, what) == nullptr);
        session.game_mode = save::SidecarMode::modern;
    }
}

// ---- the list in the game (#2980) ----

namespace {

// The folder of a scene with pictures of these shapes, by their names.
void write_scene(const fs::path& folder, std::initializer_list<std::pair<const char*, render::Size>> pictures) {
    fs::create_directories(folder);
    for (const auto& [name, size] : pictures) {
        const formats::RgbImage picture = test::painted_hall(size, {});
        write(folder / name, formats::encode_png_rgb(picture.width, picture.height, picture.rgb));
    }
}
const ui::OwnFileRow& line_of(const ui::OwnFileList& list, std::string_view group, std::string_view title) {
    const ui::OwnFileRow* found = nullptr;
    bool inside = false;
    for (const ui::OwnFileRow& row : list.rows) {
        if (row.kind == ui::OwnFileRow::Kind::heading) {
            inside = row.title == group;
        } else if (inside && row.title == title && found == nullptr) {
            found = &row;
        }
    }
    INFO(title << " in " << group);
    REQUIRE(found != nullptr);
    return *found;
}

}  // namespace

TEST_CASE("own pictures: the list names the one for the window's shape, as the scene takes it (#2980)",
          "[app][own][ownlist]") {
    const Folders f;
    const fs::path news = f.root / "pictures" / "news";
    write_scene(news, {{"wide.png", {240, 100}}, {"usual.png", {160, 90}}});
    write(news / "broken.png", std::string("made up"));
    write(news / "photo.heic", std::string("made up"));
    write(news / "notes.txt", std::string("made up"));
    app::Session session;
    session.save_dir = f.saves;
    session.comforts = ComfortFeatures{};
    session.game_mode = save::SidecarMode::modern;
    session.program_mode = save::SidecarMode::modern;
    app::SettingsHost host;
    render::Size window{1920, 1080};
    host.scene_window = [&window] { return window; };
    const auto list = [&](Language language = Language::english) {
        return app::own_picture_list(app::look_at_all_pictures(session, host), language);
    };
    using Kind = ui::OwnFileRow::Kind;
    for (const bool wide : {false, true}) {
        window = wide ? render::Size{5120, 2160} : render::Size{1920, 1080};
        const ui::OwnFileList now = list();
        const ui::OwnFileRow& used = line_of(now, "News", wide ? "wide.png" : "usual.png");
        const ui::OwnFileRow& other = line_of(now, "News", wide ? "usual.png" : "wide.png");
        CHECK(used.kind == Kind::used);
        CHECK(used.side == "in use");
        CHECK(other.kind == Kind::unused);
        CHECK(other.side == "for another window shape");
        // The scene says the same.
        const auto halls = app::own_pictures(session, app::OwnPicture::news);
        REQUIRE(halls);
        const auto chosen = ui::choose_hall(*halls, window);
        REQUIRE(chosen);
        CHECK(halls->halls[*chosen].name == used.title);
        CHECK(line_of(now, "News", "broken.png").side == "another kind of file");
        CHECK(line_of(now, "News", "photo.heic").side == "another kind of file");
        CHECK(now.sum.starts_with("With a picture of yours: 1 of 5 scenes, 0 of "));
        CHECK(now.sum.ends_with("Unusable: 2."));
        CHECK(std::ranges::none_of(now.rows, [](const ui::OwnFileRow& r) { return r.title == "notes.txt"; }));
    }
    CHECK(line_of(list(), "Audience", "The game's own picture").text.find("folder audience") != std::string::npos);
    CHECK(line_of(list(Language::german), "Nachrichten", "wide.png").side == "im Einsatz");
    // Without Widescreen no scene shows an own picture, and the list does not claim one.
    window = {};
    CHECK(line_of(list(), "News", "usual.png").side == "Widescreen is off");
    CHECK(std::ranges::none_of(list().rows, [](const ui::OwnFileRow& r) { return r.kind == Kind::used; }));
}

TEST_CASE("own pictures: the list knows a picture that proved damaged, and the council's text file (#2980)",
          "[app][own][ownlist]") {
    const Folders f;
    write_hall(f.council, "good");
    write_wall(f.council, "bare.jpg");
    fs::remove(f.council / "bare.txt");
    const fs::path news = f.root / "pictures" / "news";
    write_scene(news, {{"a.png", {160, 90}}});
    {  // whole at its head, cut behind it
        const formats::RgbImage picture = test::painted_hall({170, 90}, {});
        auto bytes = formats::encode_png_rgb(picture.width, picture.height, picture.rgb);
        bytes.resize(bytes.size() / 2);
        write(news / "b.png", bytes);
    }
    app::Session session;
    session.save_dir = f.saves;
    session.comforts = ComfortFeatures{};
    session.game_mode = save::SidecarMode::modern;
    session.program_mode = save::SidecarMode::modern;
    app::SettingsHost host;
    host.scene_window = [] { return render::Size{1700, 900}; };
    const auto list = [&] {
        return app::own_picture_list(app::look_at_all_pictures(session, host), Language::english);
    };
    CHECK(line_of(list(), "Council", "bare.jpg").side == "text file missing or wrong");
    CHECK(line_of(list(), "Council", "bare.jpg").text.starts_with("bare.txt "));
    CHECK(line_of(list(), "News", "b.png").side == "in use");  // nobody has read it to its end yet
    const auto halls = app::own_pictures(session, app::OwnPicture::news);
    REQUIRE(halls);
    REQUIRE(halls->halls.size() == 2);
    CHECK(halls->open(1) == nullptr);
    CHECK(line_of(list(), "News", "b.png").side == "damaged");
    CHECK(line_of(list(), "News", "a.png").side == "in use");
    (void)app::take_refused_picture();
}

TEST_CASE("own pictures: with the switch off or in Classic the list looks into no folder of a scene (#2980)",
          "[app][own][ownlist]") {
    const Folders f;
    write_scene(f.root / "pictures" / "news", {{"a.png", {160, 90}}});
    write_scene(f.root / "pictures" / "pointers", {{"normal.png", {32, 32}}, {"mouse.png", {32, 32}}});
    app::Session session;
    session.save_dir = f.saves;
    session.comforts = ComfortFeatures{};
    session.game_mode = save::SidecarMode::modern;
    session.program_mode = save::SidecarMode::modern;
    session.comforts.own_pictures = false;
    app::SettingsHost host;
    host.scene_window = [] { return render::Size{1920, 1080}; };
    bool own = true;
    host.pointer.get = [&own] {
        return static_cast<int>(own ? app::PointerStyle::own_files : app::PointerStyle::system);
    };
    for (const bool chosen : {true, false}) {  // the pointers have a choice of their own
        own = chosen;
        const app::OwnPicturesSeen seen = app::look_at_all_pictures(session, host);
        for (const app::OwnPictureFolder& folder : seen.scenes) {
            CHECK(folder.files.empty());
        }
        const ui::OwnFileList list = app::own_picture_list(seen, Language::english);
        CHECK(list.sum.find("is off") != std::string::npos);
        const ui::OwnFileRow& pointer = line_of(list, "Mouse pointers", "normal.png");
        CHECK(pointer.side == (chosen ? "in use" : "another pointer is chosen"));
        CHECK((pointer.kind == ui::OwnFileRow::Kind::used) == chosen);
        CHECK(line_of(list, "Mouse pointers", "mouse.png").side == "unknown name");
        CHECK(line_of(list, "Mouse pointers", "mouse.png").text.find("move-ne") != std::string::npos);
    }
    session.comforts.own_pictures = true;
    session.program_mode = save::SidecarMode::classic;
    const app::OwnPicturesSeen classic = app::look_at_all_pictures(session, host);
    CHECK_FALSE(classic.on);
    CHECK(classic.pointers.files.empty());
}
