// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The viewer program: command line, the window loop, compositions and PNG output.
#include "openmoo2/viewer/run.hpp"

#include <charconv>
#include <chrono>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <thread>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/platform/audio_device.hpp"
#include "openmoo2/platform/platform.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/viewer/animation.hpp"
#include "openmoo2/viewer/catalog.hpp"
#include "openmoo2/viewer/compose.hpp"
#include "openmoo2/viewer/model.hpp"
#include "openmoo2/viewer/png.hpp"

namespace openmoo2::viewer {
namespace {

namespace fs = std::filesystem;

// A whole number, and "WIDTHxHEIGHT".
bool parse_int(std::string_view text, std::int64_t& out) {
    const auto* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, out);
    return ec == std::errc{} && ptr == end;
}

bool parse_size(std::string_view text, render::Size& out) {
    const auto x = text.find('x');
    std::int64_t w = 0;
    std::int64_t h = 0;
    if (x == std::string_view::npos || !parse_int(text.substr(0, x), w) || !parse_int(text.substr(x + 1), h) || w < 1 ||
        h < 1 || w > 16384 || h > 16384) {
        return false;
    }
    out = {static_cast<std::int32_t>(w), static_cast<std::int32_t>(h)};
    return true;
}

// The canvas or ready RGB bytes as a PNG file; false with `error` when it cannot be written.
bool write_png(const fs::path& path, const render::Framebuffer8& canvas, const formats::Palette& pal,
               std::string& error) {
    const auto rgb = canvas_to_rgb(canvas, pal);
    const auto png =
        encode_png_rgb(static_cast<std::uint32_t>(canvas.width()), static_cast<std::uint32_t>(canvas.height()), rgb);
    std::ofstream out(path, std::ios::binary);
    if (!out || !out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()))) {
        error = std::format("cannot write '{}'", path.string());
        return false;
    }
    return true;
}

bool write_rgb_png(const fs::path& path, std::uint32_t w, std::uint32_t h, const std::vector<std::uint8_t>& rgb,
                   std::string& error) {
    const auto png = encode_png_rgb(w, h, rgb);
    std::ofstream out(path, std::ios::binary);
    if (!out || !out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()))) {
        error = std::format("cannot write '{}'", path.string());
        return false;
    }
    return true;
}

// Output files may hold game pictures: never into the data folder, always an explicit path.
bool check_output(const fs::path& path, const fs::path& data_dir, std::string& error) {
    if (is_inside(path, data_dir)) {
        OPENMOO2_LOG_DEBUG("viewer", "output '{}' refused: inside the data folder", log::path_str(path));
        error = std::format("refusing to write '{}': it is inside the data folder '{}' (the viewer never changes it)",
                            path.string(), data_dir.string());
        return false;
    }
    return true;
}

fs::path data_dir_of(const ViewerOptions& o) {
    return o.data_dir.empty() ? content::default_data_dir() : o.data_dir;
}

}  // namespace

// Component by component, after resolving links and "..".
bool is_inside(const fs::path& path, const fs::path& folder) {
    std::error_code ec;
    const fs::path p = fs::weakly_canonical(fs::absolute(path, ec), ec);
    const fs::path f = fs::weakly_canonical(fs::absolute(folder, ec), ec);
    auto pi = p.begin();
    for (auto fi = f.begin(); fi != f.end(); ++fi, ++pi) {
        if (fi->empty()) {
            continue;
        }
        if (pi == p.end() || *pi != *fi) {
            return false;
        }
    }
    return true;
}

// Every option, then the combinations that make no sense; the first problem stops it.
ViewerParse parse_viewer_options(std::span<const std::string_view> args) {
    ViewerParse r;
    ViewerOptions& o = r.options;
    for (std::size_t i = 0; i < args.size() && r.error.empty(); ++i) {
        const std::string_view a = args[i];
        const auto value = [&]() -> std::string_view {
            if (i + 1 >= args.size()) {
                r.error = std::format("option {} needs a value", a);
                return {};
            }
            return args[++i];
        };
        if (a == "--data") {
            o.data_dir = fs::path(std::string{value()});
        } else if (a == "--open") {
            const std::string_view v = value();
            const auto colon = v.find(':');
            o.open_archive = std::string{v.substr(0, colon)};
            if (colon != std::string_view::npos) {
                std::int64_t n = 0;
                if (!parse_int(v.substr(colon + 1), n) || n < 0) {
                    r.error = std::format("--open needs ARCHIVE or ARCHIVE:ENTRY, got '{}'", v);
                } else {
                    o.open_entry = static_cast<std::size_t>(n);
                }
            }
            if (r.error.empty() && o.open_archive.empty()) {
                r.error = "--open needs an archive name";
            }
        } else if (a == "--headless") {
            o.headless = true;
        } else if (a == "--mute") {
            o.mute = true;
        } else if (a == "--frames") {
            const std::string_view v = value();
            if (r.error.empty() && (!parse_int(v, o.frames) || o.frames < 1)) {
                r.error = std::format("--frames needs a positive whole number, got '{}'", v);
            }
        } else if (a == "--keys") {
            std::string_view v = value();
            while (r.error.empty() && !v.empty()) {
                const auto comma = v.find(',');
                const std::string_view name = v.substr(0, comma);
                const auto key = parse_key_name(name);
                if (!key) {
                    r.error = std::format(
                        "--keys: unknown key '{}' (up down left right pgup pgdn home end enter "
                        "backspace esc space tab f1 f11, a letter or digit, plus, minus)",
                        name);
                    break;
                }
                o.keys.push_back(*key);
                if (comma == std::string_view::npos) {
                    break;
                }
                v.remove_prefix(comma + 1);
            }
        } else if (a == "--snap") {
            o.snap = fs::path(std::string{value()});
        } else if (a == "--window") {
            const std::string_view v = value();
            if (r.error.empty() && !parse_size(v, o.window_size)) {
                r.error = std::format("--window needs WIDTHxHEIGHT (1..16384), got '{}'", v);
            }
        } else if (a == "--fullscreen") {
            o.fullscreen = true;
        } else if (a == "--no-vsync") {
            o.vsync = false;
        } else if (a == "--compose") {
            o.compose = fs::path(std::string{value()});
        } else if (a == "--compare") {
            o.compare = fs::path(std::string{value()});
        } else if (a == "--out") {
            o.out = fs::path(std::string{value()});
        } else if (a == "--diff") {
            o.diff = fs::path(std::string{value()});
        } else if (a == "--log") {
            o.log_levels = std::string{value()};
        } else if (a == "--help" || a == "-h") {
            o.show_help = true;
        } else if (a == "--version") {
            o.show_version = true;
        } else {
            r.error = std::format("unknown argument '{}' (see --help)", a);
        }
    }
    if (r.error.empty() && o.compose.empty() && (!o.compare.empty() || !o.out.empty() || !o.diff.empty())) {
        r.error = "--compare, --out and --diff belong to --compose SPEC";
    }
    if (r.error.empty() && !o.compose.empty() && o.out.empty() && o.compare.empty()) {
        r.error = "--compose needs --out PNG and/or --compare CAPTURE.png";
    }
    if (r.error.empty() && !o.diff.empty() && o.compare.empty()) {
        r.error = "--diff needs --compare";
    }
    return r;
}

std::string_view viewer_usage() noexcept {
    return "usage: openmoo2-viewer [options]                     browse the imported data in a window\n"
           "       openmoo2-viewer --compose SPEC --out PNG      draw a screen composition (no window)\n"
           "       openmoo2-viewer --compose SPEC --compare CAPTURE.png [--diff PNG] [--out PNG]\n"
           "\n"
           "  --data DIR       imported data folder (default: the importer's folder, or $OPENMOO2_DATA_DIR)\n"
           "  --open A[:N]     start in archive A (e.g. MAINMENU.LBX), optionally on entry N\n"
           "  --window WxH     window size in pixels (default: largest multiple of 640x480 that fits)\n"
           "  --fullscreen     borderless fullscreen (F11 or Alt+Enter toggles)\n"
           "  --no-vsync       do not wait for the display refresh\n"
           "  --mute           never play sound (clips are only simulated; implied by --headless)\n"
           "  --headless       dummy video driver, no sound, software renderer (tests; no window appears)\n"
           "  --keys LIST      scripted key presses, e.g. enter,enter,right,p (names: up down left right pgup pgdn\n"
           "                   home end enter backspace esc space tab f1 f11, letters, digits, plus, minus)\n"
           "  --frames N       exit after N frames (default with --headless: 3; there each frame plays 100 ms of "
           "animation)\n"
           "  --snap PNG       write the final canvas as PNG (game data! never commit it); never into the data folder\n"
           "  --log SPEC       log levels, e.g. info,viewer=debug\n"
           "  --version, --help\n"
           "\n"
           "Compare mode exit codes: 0 all compared pixels equal, 1 pixels differ or a file/layer error, 2 usage.\n"
           "Keys in the window: F1 shows them. Examples: "
           "https://github.com/kejoat/open-moo2/blob/main/docs/tools/viewer.md\n";
}

// The window: scripted keys, then the event loop until quit or the frame count; optionally a last picture.
int run_window(const ViewerOptions& o) {
    const fs::path data_dir = data_dir_of(o);
    if (!o.snap.empty()) {
        std::string error;
        if (!check_output(o.snap, data_dir, error)) {
            std::cerr << "openmoo2-viewer: " << error << '\n';
            return 2;
        }
    }
    Catalog catalog(data_dir);
    if (!catalog.error().empty()) {
        std::cerr << "openmoo2-viewer: " << catalog.error() << '\n';
        if (catalog.archives().empty()) {
            return 1;
        }
    }
    ViewerModel model(catalog);
    if (!o.open_archive.empty() && !model.open(o.open_archive, o.open_entry)) {
        std::cerr << "openmoo2-viewer: " << model.message() << '\n';
        return 1;
    }
    platform::Platform platform({.app_name = "OpenMOO2 viewer", .headless = o.headless});
    // Sound only for a normal window run: --mute, --headless and OPENMOO2_MUTE keep the silent device of the model.
    std::unique_ptr<audio::AudioDevice> audio_device;
    if (!o.mute && !o.headless && !platform::mute_requested_by_environment()) {
        audio_device = platform::open_audio_device({});
    }
    // The device goes before the model: a sound that still plays at the end is stopped first.
    const DeviceLoan loan(model, audio_device.get());
    platform::Window window({.title = "OpenMOO2 asset viewer",
                             .size = o.window_size,
                             .resizable = true,
                             .fullscreen = o.fullscreen,
                             .vsync = o.vsync && !o.headless,
                             .key_repeat = true});
    render::ScalingSettings scaling;
    scaling.mode = render::AspectMode::fixed;
    scaling.fixed_size = kCanvasSize;
    scaling.min_logical = kCanvasSize;

    render::Framebuffer8 canvas(kCanvasSize);
    formats::Palette palette;
    // Each scripted key is applied to what is on screen; drawing first keeps the last visible canvas for --snap when
    // a key (Esc, Q) ends the program.
    for (const KeyPress& k : o.keys) {
        model.draw(canvas, palette);
        if (!model.on_key(k)) {
            break;
        }
    }
    const std::int64_t frames = o.frames > 0 ? o.frames : (o.headless ? 3 : 0);
    auto last = std::chrono::steady_clock::now();
    std::int64_t frame = 0;
    while (!model.quit_requested() && (frames == 0 || frame < frames)) {
        for (const platform::Event& e : window.poll_events()) {
            if (e.type == platform::EventType::quit) {
                return 0;
            }
            if (e.type != platform::EventType::key_down) {
                continue;
            }
            const KeyPress k = key_from_sdl(e.key);
            if (!model.on_key(k)) {
                break;
            }
        }
        const auto now = std::chrono::steady_clock::now();
        // Headless runs are not time-driven: every rendered frame is one animation step (kFrameMs), so scripted
        // `space` plays reproducibly whatever the machine speed.
        model.tick(o.headless ? kFrameMs
                              : static_cast<std::uint32_t>(
                                    std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count()));
        last = now;
        model.draw(canvas, palette);
        window.present(canvas, palette, window.layout(scaling));
        ++frame;
        if (o.headless || (!o.vsync && frames == 0)) {  // as in the game: a whole core would only draw
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    if (!o.snap.empty()) {
        std::string error;
        if (!write_png(o.snap, canvas, palette, error)) {
            std::cerr << "openmoo2-viewer: " << error << '\n';
            return 1;
        }
        OPENMOO2_LOG_INFO("viewer", "wrote {}", log::path_str(o.snap));
    }
    return 0;
}

// Without a window: draw a composition, write it and/or count the pixels that differ from a capture.
int run_compose(const ViewerOptions& o) {
    const fs::path data_dir = data_dir_of(o);
    std::string error;
    for (const fs::path* p : {&o.out, &o.diff}) {
        if (!p->empty() && !check_output(*p, data_dir, error)) {
            std::cerr << "openmoo2-viewer: " << error << '\n';
            return 2;
        }
    }
    constexpr std::uint64_t kMostText = 16ULL * 1024 * 1024;
    const auto text = read_file_text(o.compose, kMostText);
    if (!text) {
        std::cerr << "openmoo2-viewer: cannot read the composition '" << o.compose.string()
                  << "': " << text.error().text() << '\n';
        return 1;
    }
    auto spec = parse_composition(*text);
    if (!spec) {
        std::cerr << "openmoo2-viewer: " << o.compose.string() << ": " << spec.error() << '\n';
        return 1;
    }
    Catalog catalog(data_dir);
    if (!catalog.error().empty()) {
        std::cerr << "openmoo2-viewer: " << catalog.error() << '\n';
        return 1;
    }
    auto composed = compose(*spec, catalog);
    if (!composed) {
        std::cerr << "openmoo2-viewer: " << composed.error() << '\n';
        return 1;
    }
    if (!o.out.empty()) {
        if (!write_png(o.out, composed->canvas, composed->palette, error)) {
            std::cerr << "openmoo2-viewer: " << error << '\n';
            return 1;
        }
        std::cout << "composition written to " << o.out.string() << '\n';
    }
    OPENMOO2_LOG_DEBUG("viewer", "composition '{}': {} steps drawn", log::path_str(o.compose), spec->steps.size());
    if (o.compare.empty()) {
        return 0;
    }
    constexpr std::uint64_t kMostPicture = 256ULL * 1024 * 1024;
    const auto bytes = read_file_bytes(o.compare, kMostPicture);
    if (!bytes) {
        std::cerr << "openmoo2-viewer: cannot read the capture '" << o.compare.string() << "': " << bytes.error().text()
                  << '\n';
        return 1;
    }
    auto png = decode_png(*bytes);
    if (!png) {
        std::cerr << "openmoo2-viewer: " << o.compare.string() << ": " << png.error() << '\n';
        return 1;
    }
    auto result = compare_with_capture(*spec, *composed, *png);
    if (!result) {
        std::cerr << "openmoo2-viewer: " << result.error() << '\n';
        return 1;
    }
    OPENMOO2_LOG_DEBUG("viewer", "compared with '{}': {} equal, {} differ, {} ignored, {} uncovered",
                       log::path_str(o.compare), result->equal, result->differ, result->ignored, result->uncovered);
    std::cout << std::format("{}: {} of {} pixels equal, {} differ, {} ignored, {} not covered by any layer\n",
                             o.compare.filename().string(), result->equal, result->total, result->differ,
                             result->ignored, result->uncovered);
    if (!o.diff.empty() && !write_rgb_png(o.diff, png->width, png->height, result->diff_rgb, error)) {
        std::cerr << "openmoo2-viewer: " << error << '\n';
        return 1;
    }
    return result->differ == 0 && result->equal > 0 ? 0 : 1;
}

// Parses, sets up logging and the crash handler, and runs one of the two modes.
int viewer_main(std::span<const std::string_view> args) {
    const ViewerParse parsed = parse_viewer_options(args);
    if (!parsed.error.empty()) {
        std::cerr << "openmoo2-viewer: " << parsed.error << '\n';
        return 2;
    }
    const ViewerOptions& o = parsed.options;
    if (o.show_help) {
        std::cout << viewer_usage();
        return 0;
    }
    if (o.show_version) {
        std::cout << version_string() << '\n';
        return 0;
    }
    log::Config log_config;
    log_config.levels = o.log_levels.empty() ? "warn" : o.log_levels;
    log_config.console = true;
    std::string error;
    if (!log::init(log_config, &error)) {
        std::cerr << "openmoo2-viewer: logging: " << error << '\n';
    }
    crash::Options crash_options;
    crash_options.report_dir = fs::temp_directory_path() / "openmoo2-crash";
    if (!crash::install(crash_options, &error)) {
        OPENMOO2_LOG_WARN("viewer", "crash handler not installed: {}", error);
    }
    int code = 0;
    try {
        code = o.compose.empty() ? run_window(o) : run_compose(o);
    } catch (const std::exception& e) {
        OPENMOO2_LOG_FATAL("viewer", "unhandled error: {}", e.what());
        std::cerr << "openmoo2-viewer: " << log::printable(e.what()) << '\n';
        code = 1;
    }
    log::shutdown();
    return code;
}

}  // namespace openmoo2::viewer
