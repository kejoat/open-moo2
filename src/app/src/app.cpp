#include "openmoo2/app/app.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <thread>

#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/platform/platform.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/render/test_pattern.hpp"

namespace openmoo2::app {

render::ScalingSettings scaling_for(Presentation presentation) noexcept {
    render::ScalingSettings s;
    s.mode = presentation == Presentation::classic ? render::AspectMode::fixed : render::AspectMode::native;
    s.fixed_size = render::kClassicSize;
    s.min_logical = render::kClassicSize;
    return s;
}

void draw_scene(render::Framebuffer8& canvas) {
    const render::Size c = canvas.size();
    if (c == render::kClassicSize) {
        render::draw_test_pattern(canvas);
        return;
    }
    canvas.fill(render::kPatternFiller);
    render::Framebuffer8 picture(render::kClassicSize);
    render::draw_test_pattern(picture);
    canvas.blit(picture, {(c.w - picture.width()) / 2, (c.h - picture.height()) / 2});
}

int run(const Options& options) {
    OPENMOO2_LOG_SCOPE("app::run", "mode={} headless={} frames={}",
                       options.presentation == Presentation::classic ? "classic" : "modern", options.headless,
                       options.frames);
    platform::Platform platform({.app_name = "OpenMOO2", .headless = options.headless});
    platform::Window window({.title = "OpenMOO2",
                             .size = options.window_size,
                             .resizable = true,
                             .fullscreen = options.fullscreen,
                             .vsync = options.vsync && !options.headless});
    const render::ScalingSettings scaling = scaling_for(options.presentation);
    const formats::Palette palette = render::test_palette();
    render::Framebuffer8 canvas;
    std::int64_t frame = 0;
    bool running = true;
    while (running && (options.frames == 0 || frame < options.frames)) {
        for (const platform::Event& e : window.poll_events()) {
            if (e.type == platform::EventType::quit ||
                (e.type == platform::EventType::key_down && e.key == platform::keys::escape)) {
                running = false;
            } else if (e.type == platform::EventType::key_down && e.key == platform::keys::f11) {
                window.toggle_fullscreen();
            }
        }
        const render::Presentation p = window.layout(scaling);
        if (canvas.size() != p.logical) {
            canvas.resize(p.logical);
            OPENMOO2_LOG_INFO("app", "canvas {}x{}, scale {}, dest {},{} {}x{}", p.logical.w, p.logical.h, p.scale,
                              p.dest.x, p.dest.y, p.dest.w, p.dest.h);
        }
        draw_scene(canvas);
        window.present(canvas, palette, p);
        ++frame;
        if (options.headless) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    OPENMOO2_LOG_INFO("app", "left the main loop after {} frames", frame);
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
                              {"headless", o.headless ? "yes" : "no"}};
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
