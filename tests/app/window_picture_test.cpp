// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How large the kinds of pointers are in the running program (#2818), and F12, the picture of the window with the
// pointer (#2819): the whole program with an input script and made-up data.
#include "../../src/app/src/window_picture.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "../made_up_png.hpp"
#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr render::Point kMouse{300, 200};

Bytes read_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

formats::RgbImage read_picture(const fs::path& file) {
    INFO(file.string());
    auto picture = formats::decode_png(read_file(file));
    REQUIRE(picture);
    return std::move(*picture);
}

struct Run {
    app::PointerStyle pointer = app::PointerStyle::original;
    int percent = 100;
    bool classic = false;
    bool key = true;  // F12 at tick 40
};
struct Pictures {
    formats::RgbImage plain{};               // the screen without a pointer, tick 40
    formats::RgbImage pointed{};             // and with it
    formats::RgbImage later{};               // tick 50
    std::optional<formats::RgbImage> key{};  // the file of F12
    std::vector<fs::path> files{};
};

// One run with the mouse at kMouse. Every pointer is a full square: those of the made-up data and the player's own.
Pictures play(const Run& how) {
    const fs::path data = test::make_galaxy_data("openmoo2-window-picture", true);
    Bytes fonts = read_file(data / "FONTS.LBX");
    const std::size_t cursors = formats::kCursorCount * formats::kCursorSize * formats::kCursorSize;
    REQUIRE(fonts.size() > cursors);  // they are the end of the file
    std::fill(fonts.end() - static_cast<std::ptrdiff_t>(cursors), fonts.end(), std::uint8_t{1});
    std::ofstream(data / "FONTS.LBX", std::ios::binary)
        .write(reinterpret_cast<const char*>(fonts.data()), static_cast<std::streamsize>(fonts.size()));
    constexpr std::array<sim::HumanSetup, 1> kHuman{{{5, 0}}};
    sim::NewGameSettings settings;
    settings.players = 3;
    settings.galaxy_size = 0;
    settings.tech_level = 1;
    auto game = save::build_new_game_save(
        test::make_input(settings, 0x2818, test::plain_picks(), std::span<const sim::HumanSetup>{kHuman}), "p");
    REQUIRE(game.has_value());
    REQUIRE(save::write_original_save_file(data / "START.GAM", *game).has_value());
    fs::create_directories(data / "pictures" / "pointers");
    const Bytes own = test::square_png(32, {250, 0, 250, 255});
    std::ofstream(data / "pictures" / "pointers" / "normal.png", std::ios::binary)
        .write(reinterpret_cast<const char*>(own.data()), static_cast<std::streamsize>(own.size()));
    fs::remove_all(data / "screenshots");
    std::ofstream(data / "script.txt", std::ios::binary) << "at 20 move " << kMouse.x << " " << kMouse.y << "\n"
                                                         << (how.key ? "at 40 key f12\n" : "");
    std::ofstream(data / "set.ini", std::ios::binary) << "pointer_scale = " << how.percent << "\n";
    app::Options o;
    o.headless = true;
    o.mute = true;
    o.skip_intro = true;
    o.window_size = {640, 480};
    o.presentation = how.classic ? app::Presentation::classic : app::Presentation::modern;
    o.pointer = how.pointer;
    o.data_dir = content::to_utf8(data);
    o.load = content::to_utf8(data / "START.GAM");
    o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    o.settings_file = content::to_utf8(data / "set.ini");
    o.save_dir = content::to_utf8(data / "saves");
    o.input_script = content::to_utf8(data / "script.txt");
    o.snap_at.emplace_back(40, content::to_utf8(data / "pointed.png"));
    o.snap_at.emplace_back(50, content::to_utf8(data / "later.png"));
    o.snap_pointer = true;
    REQUIRE(app::run(o) == 0);
    Pictures out{.pointed = read_picture(data / "pointed.png"), .later = read_picture(data / "later.png")};
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(data / "screenshots", ec)) {
        out.files.push_back(entry.path());
    }
    if (out.files.size() == 1) {
        out.key = read_picture(out.files.front());
    }
    o.snap_pointer = false;
    o.snap_at = {{40, content::to_utf8(data / "plain.png")}};
    std::ofstream(data / "script.txt", std::ios::binary) << "at 20 move " << kMouse.x << " " << kMouse.y << "\n";
    REQUIRE(app::run(o) == 0);
    out.plain = read_picture(data / "plain.png");
    ui::set_access_look({});
    return out;
}

// A screen without a picture: a film or something else, by its name.
class Named : public ui::Screen {
public:
    explicit Named(std::string_view name, bool works = false) : name_(name), works_(works) {}
    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
    void draw(ui::Surface&) override {}
    [[nodiscard]] bool only_works() const override { return works_; }

private:
    std::string_view name_;
    bool works_;
};

// The smallest rectangle with everything that differs.
render::Rect differs(const formats::RgbImage& a, const formats::RgbImage& b) {
    REQUIRE(a.width == b.width);
    REQUIRE(a.height == b.height);
    std::int32_t left = static_cast<std::int32_t>(a.width), top = static_cast<std::int32_t>(a.height), right = -1,
                 bottom = -1;
    for (std::size_t i = 0; i < a.rgb.size(); ++i) {
        if (a.rgb[i] != b.rgb[i]) {
            const auto x = static_cast<std::int32_t>(i / 3 % a.width), y = static_cast<std::int32_t>(i / 3 / a.width);
            left = std::min(left, x);
            top = std::min(top, y);
            right = std::max(right, x);
            bottom = std::max(bottom, y);
        }
    }
    return right < 0 ? render::Rect{} : render::Rect{left, top, right - left + 1, bottom - top + 1};
}

}  // namespace

TEST_CASE("pointer size: in the Remake the original's pointer is as large as a drawn one at every size (#2818)",
          "[app][pointer][input-script]") {
    for (const auto& [percent, side] : {std::pair{50, 12}, {100, 24}, {150, 36}, {200, 48}}) {
        INFO(percent);
        const render::Rect wanted{kMouse.x, kMouse.y, side, side};
        const Pictures original = play({.percent = percent, .key = false});
        CHECK(differs(original.plain, original.pointed) == wanted);
        const Pictures drawn = play({.pointer = app::PointerStyle::own_files, .percent = percent, .key = false});
        CHECK(differs(drawn.plain, drawn.pointed) == wanted);
    }
}

TEST_CASE("pointer size: Classic has the original's 24 dots whatever the setting says (#2818)",
          "[app][pointer][input-script][classic]") {
    const Pictures usual = play({.classic = true, .key = false});
    CHECK(differs(usual.plain, usual.pointed) == render::Rect{kMouse.x, kMouse.y, 24, 24});
    for (const int percent : {50, 150, 200}) {
        INFO(percent);
        CHECK((play({.percent = percent, .classic = true, .key = false}).pointed.rgb == usual.pointed.rgb));
    }
}

TEST_CASE("F12 keeps a picture of the window with the pointer, whichever it is (#2819)",
          "[app][pointer][input-script]") {
    for (const app::PointerStyle style :
         {app::PointerStyle::original, app::PointerStyle::first_race, app::PointerStyle::own_files}) {
        INFO(static_cast<int>(style));
        const Pictures p = play({.pointer = style, .percent = 150});
        REQUIRE(p.key);
        CHECK(p.key->width == 640);
        CHECK(p.key->height == 480);
        CHECK((p.key->rgb == p.pointed.rgb));  // every pixel, so the colours are those of the screen
        CHECK((p.key->rgb != p.plain.rgb));
    }
    // The system's: our arrow, with its tip at the mouse. The pictures of test runs never have it.
    const Pictures arrow = play({.pointer = app::PointerStyle::system, .percent = 150});
    REQUIRE(arrow.key);
    const render::Rect at = differs(arrow.plain, *arrow.key);
    // Its black edge is not seen on the black of space.
    CHECK(at.x >= kMouse.x);
    CHECK(at.x < kMouse.x + 4);
    CHECK(at.y >= kMouse.y);
    CHECK(at.y < kMouse.y + 12);
    CHECK(at.h > 24);
    CHECK(at.h < 90);
}

TEST_CASE("F12 tells where the picture is, and Classic knows no such key (#2819)",
          "[app][pointer][input-script][classic]") {
    const Pictures with = play({});
    const Pictures without = play({.key = false});
    CHECK(with.files.size() == 1);
    CHECK(without.files.empty());
    CHECK((with.pointed.rgb == without.pointed.rgb));
    const render::Rect box = differs(with.later, without.later);  // the message at the upper edge
    CHECK(box.w > 40);
    CHECK(box.y < 40);
    const Pictures classic = play({.classic = true});
    CHECK(classic.files.empty());
    CHECK((classic.later.rgb == play({.classic = true, .key = false}).later.rgb));
}

TEST_CASE("F12 in a film: what it has to say comes when the film is over (#2856)", "[app][pointer]") {
    for (const char* film : {"video", "event-clip"}) {
        INFO(film);
        app::Session session;
        ui::ScreenStack stack;
        stack.push(std::make_unique<Named>("another"));
        const ComfortSettings settings;
        const app::Options options;
        app::Comforts comforts(options, session, stack, settings);
        const auto said = [&] { return comforts.layer().shown_message(); };
        comforts.tell_window_picture("folder/first.png", false);  // beside a film it is said at once
        CHECK(said().find("first.png") != std::string::npos);
        stack.push(std::make_unique<Named>(film));
        comforts.tell_window_picture("folder/second.png", false);
        for (int tick = 0; tick < 2000; ++tick) {  // longer than any message stands
            comforts.tick();
        }
        CHECK(said().empty());
        stack.request(ui::Transition::pop());
        comforts.tick();
        CHECK(said().find("second.png") != std::string::npos);
        // The folder that cannot be written is told, too, and a film right after the film is waited for.
        stack.push(std::make_unique<Named>(film));
        comforts.tell_window_picture({}, false);
        stack.request(ui::Transition::replace(std::make_unique<Named>(film)));
        for (int tick = 0; tick < 2000; ++tick) {
            comforts.tick();
        }
        CHECK(said().empty());
        stack.request(ui::Transition::pop());
        comforts.tick();
        CHECK(said() == "The picture could not be saved.");
        for (int tick = 0; tick < 2000; ++tick) {  // once
            comforts.tick();
        }
        CHECK(said().empty());
    }
}

TEST_CASE("F12 in the first of two films of a turn: the message comes after the second (#2856)", "[app][pointer]") {
    for (const bool on_map : {false, true}) {
        INFO(on_map);
        app::Session session;
        ui::ScreenStack stack;
        ui::GalaxyMapScreen* map = nullptr;
        if (on_map) {  // the turn is over, and the map opens its windows one after the other
            sim::GalaxyView view;
            view.width = 506;
            view.height = 400;
            auto made = std::make_unique<ui::GalaxyMapScreen>(view, ui::MapViewport::whole_galaxy(10, 0),
                                                              std::shared_ptr<const ui::GalaxyMapArt>{});
            map = made.get();
            map->set_start_prompt([](ui::GalaxyMapScreen&) { return ui::Transition::stay(); });
            stack.push(std::move(made));
        } else {  // the films of its battles
            stack.push(std::make_unique<Named>("another"));
            stack.push(std::make_unique<Named>("turn-battles", true));
        }
        const ComfortSettings settings;
        const app::Options options;
        app::Comforts comforts(options, session, stack, settings);
        const auto said = [&] { return comforts.layer().shown_message(); };
        stack.push(std::make_unique<Named>("video"));
        comforts.tell_window_picture("folder/first.png", false);
        stack.request(ui::Transition::pop());
        for (int tick = 0; tick < 3; ++tick) {
            comforts.tick();
            CHECK(said().empty());
        }
        stack.push(std::make_unique<Named>("video"));
        comforts.tick();
        CHECK(said().empty());
        stack.request(ui::Transition::pop());
        if (on_map) {
            map->set_start_prompt({});
        } else {
            stack.request(ui::Transition::pop());
        }
        comforts.tick();
        CHECK(said().find("first.png") != std::string::npos);
    }
}

TEST_CASE("the picture of the window: names, folders and what cannot be written (#2819)", "[app][pointer]") {
    const fs::path root = test::unique_root("openmoo2-window-picture-names");
    fs::create_directories(root);
    const std::time_t now = 1'798'757'225;
    const fs::path first = app::free_picture_name(root, now);
    CHECK(content::to_utf8(first.filename()).starts_with("OpenMOO2 20"));
    CHECK(first.extension() == ".png");
    CHECK(content::to_utf8(first.filename()).find(':') == std::string::npos);
    std::ofstream(first) << "x";
    const fs::path second = app::free_picture_name(root, now);
    CHECK(content::to_utf8(second.filename()).ends_with(" (2).png"));
    // A run of a machine or with a folder of its own never writes among the player's pictures.
    app::Options o;
    o.headless = true;
    const auto beside = app::window_picture_folders(o, root / "saves");
    REQUIRE(beside.size() == 1);
    CHECK(beside[0].path == root / "screenshots");
    CHECK_FALSE(beside[0].in_pictures);
    CHECK(app::window_picture_folders(o, {}).empty());
    o.headless = false;
    o.save_dir = "somewhere";
    CHECK(app::window_picture_folders(o, root / "saves").size() == 1);

    const render::Rgba32Image shown{{2, 1}, {1, 2, 3, 255, 4, 5, 6, 255}};
    const app::WindowPictures::Pointer pointer{{{1, 1}, {90, 91, 92, 255}}, {1, 0}};
    app::WindowPictures pictures;
    CHECK_FALSE(pictures.wanted());
    CHECK_FALSE(pictures.done(true));
    app::WindowPictures::Sink sink;
    const auto grab = [&sink](app::WindowPictures::Sink s) { sink = std::move(s); };
    // The first folder cannot be made, for a file has its name: the next one takes the picture.
    std::ofstream(root / "taken") << "x";
    pictures.ask();
    CHECK(pictures.wanted());
    pictures.take(grab, pointer, {{root / "taken", true}, {root / "free", false}});
    CHECK_FALSE(pictures.done(true));  // the window has not shown it yet
    pictures.ask();
    CHECK_FALSE(pictures.wanted());  // one after the other
    sink(shown);
    const auto kept = pictures.done(true);
    REQUIRE(kept);
    CHECK_FALSE(kept->in_pictures);
    CHECK(read_picture(kept->file).rgb == Bytes{1, 2, 3, 90, 91, 92});
    CHECK(pictures.wanted());
    // No folder at all, and a window that gives no picture: said, and the next one works.
    pictures.take(grab, {}, {});
    sink(shown);
    auto lost = pictures.done(true);
    REQUIRE(lost);
    CHECK(lost->file.empty());
    pictures.ask();
    pictures.take(grab, pointer, {{root / "free", true}});
    sink({});
    lost = pictures.done(true);
    REQUIRE(lost);
    CHECK(lost->file.empty());
    // The program ends before the file is written: it is written all the same.
    const auto count = [&root] {
        return std::distance(fs::directory_iterator(root / "free"), fs::directory_iterator{});
    };
    const auto before = count();
    {
        app::WindowPictures last;
        last.ask();
        last.take(grab, {}, {{root / "free", true}});
        sink(shown);
    }
    CHECK(count() == before + 1);
}
