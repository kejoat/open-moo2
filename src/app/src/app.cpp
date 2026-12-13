#include "openmoo2/app/app.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <optional>
#include <thread>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/platform/platform.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/render/test_pattern.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::app {
namespace {

// Placeholder until the main menu exists: the skeleton's test picture; Escape quits.
class TestPatternScreen final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "test-pattern"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        return e.type == ui::InputEvent::Type::key_down && e.key == ui::Key::escape ? ui::Transition::quit()
                                                                                    : ui::Transition::stay();
    }
    void draw(ui::Surface& surface) override {
        render::draw_test_pattern(surface.pixels());
        const formats::Palette rgb = render::test_palette();
        formats::Vga6Palette vga{};
        for (std::size_t i = 0; i < vga.size(); ++i) {
            const auto c = rgb.colors[i];
            vga[i] = {static_cast<std::uint8_t>(c.r >> 2), static_cast<std::uint8_t>(c.g >> 2),
                      static_cast<std::uint8_t>(c.b >> 2)};
        }
        surface.set_palette(vga);
    }
};

std::optional<ui::MouseButton> mouse_button(std::uint8_t sdl_button) noexcept {
    switch (sdl_button) {
        case 1:
            return ui::MouseButton::left;
        case 2:
            return ui::MouseButton::middle;
        case 3:
            return ui::MouseButton::right;
        default:
            return std::nullopt;
    }
}

// Window pixel -> screen pixel: through the presentation to the canvas, then relative to the centred 640x480 screen.
render::Point screen_pixel(const render::Presentation& p, render::Point window_pixel) noexcept {
    const render::Point c = render::window_to_logical(p, window_pixel);
    const render::Point o = screen_origin(p.logical);
    return {c.x - o.x, c.y - o.y};
}

bool write_snapshot(const ui::Surface& surface, const std::string& path) {
    const formats::Palette pal = surface.rgb_palette();
    const render::Framebuffer8& fb = surface.pixels();
    std::vector<std::uint8_t> rgb;
    rgb.reserve(fb.pixels().size() * 3);
    for (const std::uint8_t i : fb.pixels()) {
        rgb.push_back(pal.colors[i].r);
        rgb.push_back(pal.colors[i].g);
        rgb.push_back(pal.colors[i].b);
    }
    const auto png =
        formats::encode_png_rgb(static_cast<std::uint32_t>(fb.width()), static_cast<std::uint32_t>(fb.height()), rgb);
    std::ofstream out(content::from_utf8(path), std::ios::binary);
    out.write(reinterpret_cast<const char*>(png.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
              static_cast<std::streamsize>(png.size()));
    if (!out) {
        OPENMOO2_LOG_ERROR("app", "cannot write the screenshot '{}'", path);
        return false;
    }
    OPENMOO2_LOG_INFO("app", "screenshot written: {} ({}x{})", path, fb.width(), fb.height());
    return true;
}

}  // namespace

Session::Session() = default;
Session::Session(Session&&) noexcept = default;
Session& Session::operator=(Session&&) noexcept = default;
Session::~Session() = default;

render::ScalingSettings scaling_for(Presentation presentation) noexcept {
    render::ScalingSettings s;
    s.mode = presentation == Presentation::classic ? render::AspectMode::fixed : render::AspectMode::native;
    s.fixed_size = render::kClassicSize;
    s.min_logical = render::kClassicSize;
    return s;
}

render::Point screen_origin(render::Size canvas) noexcept {
    return {(canvas.w - render::kClassicSize.w) / 2, (canvas.h - render::kClassicSize.h) / 2};
}

void place_screen(const render::Framebuffer8& screen, render::Framebuffer8& canvas, std::uint8_t bar_index) {
    if (canvas.size() == screen.size()) {
        canvas.blit(screen, {0, 0});
        return;
    }
    canvas.fill(bar_index);
    canvas.blit(screen, screen_origin(canvas.size()));
}

void draw_scene(render::Framebuffer8& canvas) {
    render::Framebuffer8 picture(render::kClassicSize);
    render::draw_test_pattern(picture);
    place_screen(picture, canvas, render::kPatternFiller);
}

ui::InputEvent key_event(std::uint32_t keycode, std::uint8_t modifiers) noexcept {
    namespace k = platform::keys;
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.shift = (modifiers & platform::kModShift) != 0;
    e.ctrl = (modifiers & platform::kModCtrl) != 0;
    e.alt = (modifiers & platform::kModAlt) != 0;
    if (keycode >= k::f1 && keycode <= k::f12) {
        e.key = ui::Key::function;
        e.number = static_cast<std::uint8_t>(keycode - k::f1 + 1);
    } else if ((keycode >= 'a' && keycode <= 'z') || (keycode >= '0' && keycode <= '9')) {
        e.key = ui::Key::character;
        e.character = static_cast<char>(keycode);
    } else {
        switch (keycode) {
            case k::escape:
                e.key = ui::Key::escape;
                break;
            case k::enter:
                e.key = ui::Key::enter;
                break;
            case k::backspace:
                e.key = ui::Key::backspace;
                break;
            case k::tab:
                e.key = ui::Key::tab;
                break;
            case k::space:
                e.key = ui::Key::space;
                break;
            case k::left:
                e.key = ui::Key::left;
                break;
            case k::right:
                e.key = ui::Key::right;
                break;
            case k::up:
                e.key = ui::Key::up;
                break;
            case k::down:
                e.key = ui::Key::down;
                break;
            case k::page_up:
                e.key = ui::Key::page_up;
                break;
            case k::page_down:
                e.key = ui::Key::page_down;
                break;
            case k::home:
                e.key = ui::Key::home;
                break;
            case k::end:
                e.key = ui::Key::end;
                break;
            default:
                e.key = ui::Key::other;
                break;
        }
    }
    return e;
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_galaxy_map(const Options& options, Session& session) {
    OPENMOO2_LOG_SCOPE("app::open_galaxy_map", "save={} data={}", options.load, options.data_dir);
    auto save = save::read_save_file(content::from_utf8(options.load));
    if (!save) {
        return Unexpected<std::string>{save.error().message};
    }
    auto state = save::to_game_state(*save, options.load);
    if (!state) {
        return Unexpected<std::string>{state.error().message};
    }
    auto block = save::read_galaxy_block(*save, options.load);
    if (!block) {
        return Unexpected<std::string>{block.error().message};
    }
    const std::uint16_t scale = block->whole_galaxy_scale;
    if ((scale != 10 && scale != 15 && scale != 20 && scale != 30) || block->zoom_cap < 0 || block->zoom_cap > 3) {
        return Unexpected<std::string>{
            std::format("{}: galaxy map scale {} / zoom cap {} are not values of the "
                        "original (10, 15, 20, 30 / 0..3): not a 1.31 save?",
                        options.load, scale, block->zoom_cap)};
    }
    std::filesystem::path dir;
    if (!options.data_dir.empty()) {
        dir = content::from_utf8(options.data_dir);
    } else {
        try {
            dir = content::default_data_dir();
        } catch (const content::ImportError& e) {
            return Unexpected<std::string>{std::format("no data folder: {} (give one with --data)", e.what())};
        }
    }
    session.files = std::make_unique<content::DataFiles>(dir);
    if (!session.files->error().empty()) {
        return Unexpected<std::string>{session.files->error()};
    }
    session.assets = std::make_unique<ui::Assets>(*session.files);
    sim::GalaxyView view = sim::galaxy_view(*state, state->current_player);
    auto art = ui::load_galaxy_map_art(*session.assets, view);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    OPENMOO2_LOG_INFO("app", "loaded {}: stardate {}.{}, {} stars, {} nebulae, galaxy {}x{}, map scale {}",
                      options.load, state->stardate_x10 / 10, state->stardate_x10 % 10, view.stars.size(),
                      view.nebulae.size(), view.width, view.height, scale);
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::GalaxyMapScreen>(
        std::move(view), ui::MapViewport::whole_galaxy(scale, block->zoom_cap), std::move(*art))};
}

int run(const Options& options) {
    OPENMOO2_LOG_SCOPE("app::run", "mode={} headless={} frames={} load={}",
                       options.presentation == Presentation::classic ? "classic" : "modern", options.headless,
                       options.frames, options.load);
    Session session;
    ui::ScreenStack stack;
    std::uint8_t bar_index = 0;
    if (options.load.empty()) {
        stack.push(std::make_unique<TestPatternScreen>());
        bar_index = render::kPatternFiller;
    } else {
        auto screen = open_galaxy_map(options, session);
        if (!screen) {
            OPENMOO2_LOG_ERROR("app", "{}", screen.error());
            std::cerr << "openmoo2: " << screen.error() << '\n';
            return 1;
        }
        stack.push(std::move(*screen));
    }

    platform::Platform platform({.app_name = "OpenMOO2", .headless = options.headless});
    platform::Window window({.title = "OpenMOO2",
                             .size = options.window_size,
                             .resizable = true,
                             .fullscreen = options.fullscreen,
                             .vsync = options.vsync && !options.headless});
    const render::ScalingSettings scaling = scaling_for(options.presentation);
    ui::Surface surface;
    render::Framebuffer8 canvas;
    render::Presentation p = window.layout(scaling);
    using Clock = std::chrono::steady_clock;
    const auto tick_length = std::chrono::nanoseconds{1'000'000'000 / ui::ScreenStack::kTicksPerSecond};
    auto next_tick = Clock::now();
    std::int64_t frame = 0;
    bool running = true;
    while (running && (options.frames == 0 || frame < options.frames)) {
        for (const platform::Event& e : window.poll_events()) {
            switch (e.type) {
                case platform::EventType::quit:
                    running = false;
                    break;
                case platform::EventType::key_down:
                    if (e.key == platform::keys::f11) {
                        window.toggle_fullscreen();  // the program's key, never a screen's
                    } else {
                        stack.handle(key_event(e.key, e.modifiers));
                    }
                    break;
                case platform::EventType::mouse_move:
                case platform::EventType::mouse_down:
                case platform::EventType::mouse_up: {
                    ui::InputEvent m;
                    m.type = e.type == platform::EventType::mouse_move   ? ui::InputEvent::Type::mouse_move
                             : e.type == platform::EventType::mouse_down ? ui::InputEvent::Type::mouse_down
                                                                         : ui::InputEvent::Type::mouse_up;
                    m.pos = screen_pixel(p, e.pos);
                    const auto b = mouse_button(e.button);
                    if (e.type != platform::EventType::mouse_move && !b) {
                        break;  // extra mouse buttons: no meaning yet
                    }
                    m.button = b.value_or(ui::MouseButton::left);
                    stack.handle(m);
                    break;
                }
                case platform::EventType::resized:
                    break;
            }
        }
        if (stack.finished()) {
            break;
        }
        // Screen clock: fixed ticks of real time; headless runs take one tick per frame (reproducible snapshots).
        if (options.headless) {
            stack.tick();
        } else {
            for (int n = 0; Clock::now() >= next_tick && n < 10; ++n) {
                stack.tick();
                next_tick += tick_length;
            }
            if (Clock::now() >= next_tick) {
                next_tick = Clock::now();  // far behind (debugger, sleep): drop the missed ticks
            }
        }
        p = window.layout(scaling);
        if (canvas.size() != p.logical) {
            canvas.resize(p.logical);
            OPENMOO2_LOG_INFO("app", "canvas {}x{}, scale {}, dest {},{} {}x{}", p.logical.w, p.logical.h, p.scale,
                              p.dest.x, p.dest.y, p.dest.w, p.dest.h);
        }
        stack.draw(surface);
        place_screen(surface.pixels(), canvas, bar_index);
        window.present(canvas, surface.rgb_palette(), p);
        ++frame;
        if (options.headless) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    OPENMOO2_LOG_INFO("app", "left the main loop after {} frames", frame);
    if (!options.snap.empty() && !write_snapshot(surface, options.snap)) {
        std::cerr << "openmoo2: cannot write the screenshot '" << options.snap << "'\n";
        return 1;
    }
    return 0;
}

int main_entry(std::span<const std::string_view> args) {
    const ParseResult parsed = parse_options(args);
    if (!parsed.error.empty()) {
        std::cerr << "openmoo2: " << parsed.error << '\n';
        return 2;
    }
    const Options& o = parsed.options;
    if (o.show_help) {
        std::cout << usage_text();
        return 0;
    }
    if (o.show_version) {
        std::cout << version_string() << '\n';
        return 0;
    }
    log::Config log_config;
    log_config.levels = o.log_levels;
    log_config.console = true;
    if (!o.log_file.empty()) {
        log_config.file = o.log_file;
    }
    std::string error;
    if (!log::init(log_config, &error)) {
        std::cerr << "openmoo2: logging: " << error << '\n';
    }
    crash::Options crash_options;
    // Headless runs (tests) never write into the working directory.
    crash_options.report_dir = !o.log_file.empty() ? std::filesystem::path{o.log_file}.parent_path() / "crash"
                               : o.headless        ? std::filesystem::temp_directory_path() / "openmoo2-crash"
                                                   : std::filesystem::path{"logs"} / "crash";
    crash_options.app_info = [&o] {
        return crash::AppInfo{{"presentation", o.presentation == Presentation::classic ? "classic" : "modern"},
                              {"headless", o.headless ? "yes" : "no"},
                              {"save", o.load.empty() ? "-" : o.load}};
    };
    if (!crash::install(crash_options, &error)) {
        OPENMOO2_LOG_WARN("app", "crash handler not installed: {}", error);
    }
    OPENMOO2_LOG_INFO("app", "{} starting", version_string());
    int code = 0;
    try {
        code = run(o);
    } catch (const std::exception& e) {
        OPENMOO2_LOG_FATAL("app", "unhandled error: {}", e.what());
        std::cerr << "openmoo2: " << e.what() << '\n';
        code = 1;
    }
    log::shutdown();
    return code;
}

}  // namespace openmoo2::app
