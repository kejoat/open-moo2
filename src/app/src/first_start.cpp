// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The import screen before the program starts without usable data (first_start.hpp): its own window and loop.
#include "openmoo2/app/first_start.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>

#include "campaign_drop.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/display_store.hpp"
#include "openmoo2/app/file_notices.hpp"
#include "openmoo2/app/import_flow.hpp"
#include "openmoo2/app/import_screen.hpp"
#include "openmoo2/app/import_texts.hpp"
#include "openmoo2/app/input_script.hpp"
#include "openmoo2/app/one_button.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/platform/dialogs.hpp"
#include "openmoo2/platform/platform.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tick_pacer.hpp"

namespace openmoo2::app {
namespace {

// A key of the window as an input event of the screens.
ui::InputEvent translate_key(std::uint32_t keycode, std::uint8_t modifiers) noexcept {
    namespace k = platform::keys;
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.shift = (modifiers & platform::kModShift) != 0;
    e.ctrl = (modifiers & platform::kModCtrl) != 0;
    e.alt = (modifiers & platform::kModAlt) != 0;
    if ((keycode >= 'a' && keycode <= 'z') || (keycode >= '0' && keycode <= '9')) {
        e.key = ui::Key::character;
        e.character = static_cast<char>(keycode);
        return e;
    }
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
        case k::del:
            e.key = ui::Key::del;
            break;
        default:
            e.key = ui::Key::other;
            break;
    }
    return e;
}

// The screen as PNG (--snap, --snap-at).
bool write_picture(const ui::Surface& surface, const std::string& path) {
    const formats::Palette pal = surface.rgb_palette();
    std::vector<std::uint8_t> rgb;
    rgb.reserve(surface.pixels().pixels().size() * 3);
    for (const std::uint8_t i : surface.pixels().pixels()) {
        rgb.push_back(pal.colors[i].r);
        rgb.push_back(pal.colors[i].g);
        rgb.push_back(pal.colors[i].b);
    }
    const auto png = formats::encode_png_rgb(static_cast<std::uint32_t>(surface.pixels().width()),
                                             static_cast<std::uint32_t>(surface.pixels().height()), rgb);
    std::ofstream out(content::from_utf8(path), std::ios::binary);
    out.write(reinterpret_cast<const char*>(png.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
              static_cast<std::streamsize>(png.size()));
    if (!out) {
        OPENMOO2_LOG_ERROR("app", "cannot write the screenshot '{}'", path);
        return false;
    }
    OPENMOO2_LOG_INFO("app", "screenshot written: {}", path);
    return true;
}

}  // namespace

// Whether this start shows the import screen.
bool first_start_wanted(const Options& o, content::DataState state, bool data_dir_from_env) {
    if (o.import_screen) {
        return true;
    }
    // A plain start by a person only: scripted, headless and direct entry runs go their own way.
    if (run_by_machine(o) || !o.load.empty() || !o.tactical.empty() || o.settings_screen || !o.settings_page.empty() ||
        o.show_help || o.show_version) {
        return false;
    }
    if ((!o.data_dir.empty() && !o.data_dir_from_config) || data_dir_from_env) {
        return false;  // the player named the folder for this run
    }
    return state != content::DataState::usable;
}

std::filesystem::path first_start_data_dir(const Options& o) {
    return data_folder(o);
}

std::string first_start_warning(const Options& options, const std::filesystem::path& data_dir, content::DataState state,
                                Language language, DataLanguage texts) {
    // Without its settings the program does not know the right folder, so what is wrong with the usual one says little.
    if (options.settings_unread) {
        return settings_unread_import_text(
            content::from_utf8(options.settings_fault.empty() ? options.settings_file : options.settings_fault),
            language);
    }
    if (options.settings_refused) {
        return settings_refused_import_text(content::from_utf8(options.settings_fault), language);
    }
    std::string warning = state == content::DataState::no_data
                              ? data_folder_import_text(data_dir, options.data_dir_from_config, language,
                                                        options.presentation != Presentation::classic)
                              : std::string{};
    const auto add = [&warning](const std::string& text) { warning += (warning.empty() ? "" : "\n") + text; };
    std::error_code ec;
    if (state == content::DataState::outdated) {
        add(outdated_data_text(language, true));
    } else if (!std::filesystem::exists(data_dir / content::kManifestName, ec) &&
               content::older_than_playable(content::DataFiles(data_dir))) {
        // Asked for with --import-screen over an installed game of version 1.1 or 1.2: nothing goes into it.
        add(outdated_data_text(language, true, OldData::named_folder));
    }
    if (state == content::DataState::incomplete) {
        content::DataFiles files(data_dir);
        files.choose_language(texts);
        add(needed_files_text(content::needed_files_missing(files), language, true));
    }
    return warning;
}

// Runs the import screen until the player imports or leaves.
FirstStart run_first_start(const Options& options, Language language, AccessSettings* access, DataLanguage* texts,
                           DroppedFiles* dropped) {
    const DataLanguage chosen_texts = texts != nullptr ? *texts : DataLanguage::automatic;
    std::filesystem::path data_dir;
    try {
        data_dir = first_start_data_dir(options);
    } catch (const content::ImportError& e) {
        if (options.import_screen) {  // asked for, so it cannot be passed over
            note_start_failure(std::format("no import screen: {}", e.what()));
            OPENMOO2_LOG_ERROR("app", "no import screen: {}", e.what());
            return FirstStart::failed;
        }
        OPENMOO2_LOG_INFO("app", "no import screen: {}", e.what());
        return FirstStart::not_needed;
    }
    try {
        (void)content::finish_staged_import(data_dir);  // an exchange of the data that was broken off (#584)
    } catch (const std::exception& e) {
        OPENMOO2_LOG_WARN("app", "the broken off import stays undone: {}", log::untrusted(e.what()));
    }
    const content::DataState state = content::data_state(data_dir, options.data_dir.empty(), chosen_texts);
    if (!first_start_wanted(options, state, !content::environment_variable("OPENMOO2_DATA_DIR").empty())) {
        return FirstStart::not_needed;
    }
    OPENMOO2_LOG_INFO("app", "import screen: data folder '{}' is {}", log::path_str(data_dir),
                      state == content::DataState::usable       ? "usable (asked for)"
                      : state == content::DataState::unfinished ? "unfinished"
                      : state == content::DataState::incomplete ? "without files the game needs"
                      : state == content::DataState::outdated   ? "of a version that cannot be played"
                                                                : "empty");

    platform::Platform platform({.app_name = "OpenMOO2", .headless = options.headless});
    const DisplayStart display_start = start_display(options);
    platform::Window window({.title = "OpenMOO2",
                             .size = options.window_size,
                             .base_size = render::kClassicSize,
                             .resizable = true,
                             .fullscreen = display_start.fullscreen,
                             .memory = display_start.memory,
                             .on_monitor = display_start.monitor,
                             .resolution = display_start.resolution,
                             .vsync = options.vsync && !options.headless,
                             .unseen = options.headless});
    DisplayKeeper keeper(window, display_start);
    platform::FileDialog dialog;
    FlowConfig config;
    config.data_dir = data_dir;
    config.language = language;
    config.data_language = chosen_texts;
    if (!options.import_sources.empty()) {
        // Named on the command line: no search of its own, and no drives.
        std::vector<content::Candidate> given;
        for (const std::string& s : options.import_sources) {
            const std::filesystem::path p = content::from_utf8(s);
            given.push_back({content::is_disc_image_path(p)      ? content::SourceKind::disc_image
                             : content::is_patch_archive_path(p) ? content::SourceKind::patch_archive
                                                                 : content::SourceKind::folder,
                             p, "given on the command line"});
        }
        config.finder = [given] { return given; };
    }
    ImportFlow flow(std::move(config));
    flow.search();

    ImportScreenHost host;
    if (!options.headless) {  // a dialog on a test machine would wait for nobody
        host.choose_folder = [&] { dialog.open_folder(window, {}); };
        host.choose_image = [&] {
            dialog.open_file(window,
                             language == Language::german ? "Disc-Abbilder und Patches" : "Disc images and patches",
                             "iso;cue;bin;img;ccd;mds;mdf;zip", {});
        };
        host.poll_dialog = [&]() -> std::optional<std::filesystem::path> {
            if (auto answer = dialog.take()) {
                if (!answer->error.empty()) {
                    OPENMOO2_LOG_WARN("app", "file dialog: {}", answer->error);
                    flow.tell(FlowNotice::dialog_failed);
                }
                return answer->path;
            }
            return std::nullopt;
        };
    }
    host.warning = first_start_warning(options, data_dir, state, language, chosen_texts);
    if (access != nullptr) {
        host.access = *access;
        host.keep_access = [access](const AccessSettings& chosen) { *access = chosen; };
    }
    if (texts != nullptr) {
        host.data_language = chosen_texts;
        host.keep_data_language = [texts](DataLanguage chosen) { *texts = chosen; };
    }
    ImportScreen screen(flow, language, std::move(host));

    InputScript script;
    if (!options.input_script.empty()) {
        auto loaded = load_input_script(options.input_script);
        if (!loaded) {
            note_start_failure(loaded.error());
            OPENMOO2_LOG_ERROR("app", "{}", loaded.error());
            std::cerr << "openmoo2: " << loaded.error() << '\n';
            return FirstStart::failed;
        }
        script = std::move(*loaded);
    }
    std::int64_t frame_limit = options.frames;
    if (frame_limit == 0 && (!script.events.empty() || !options.snap_at.empty())) {
        std::int64_t last = script.events.empty() ? 0 : script.events.back().tick;
        for (const auto& s : options.snap_at) {
            last = std::max(last, s.first);
        }
        frame_limit = last + 1;
    }

    ui::Surface surface;
    render::Framebuffer8 canvas;
    const render::ScalingSettings scaling{.mode = render::AspectMode::fit, .fixed_size = render::kClassicSize};
    render::Presentation p = window.layout(scaling, picture_resolution(options, window));
    using Clock = std::chrono::steady_clock;
    ui::TickPacer pacer{std::chrono::nanoseconds{1'000'000'000 / 60}};
    std::size_t next_event = 0;
    std::int64_t frame = 0;
    bool running = true;
    OneButton one_button;
    const auto deliver = [&](const ui::InputEvent& e) {
        if (e.type == ui::InputEvent::Type::key_down || e.type == ui::InputEvent::Type::mouse_down) {
            OPENMOO2_LOG_DEBUG("app", "import screen: input type {} key {} at {},{}", static_cast<int>(e.type),
                               static_cast<int>(e.key), e.pos.x, e.pos.y);
        }
        const ui::Transition t = screen.handle(e);
        if (t.kind == ui::Transition::Kind::quit) {
            running = false;
        }
    };
    // Input, ticks at 60 a second, picture; a scripted run drives it by frame numbers.
    while (running && (frame_limit == 0 || frame < frame_limit)) {
        for (const platform::Event& e : window.poll_events(dropped != nullptr)) {
            switch (e.type) {
                case platform::EventType::quit:
                    running = false;
                    break;
                case platform::EventType::key_down:
                    deliver(translate_key(e.key, e.modifiers));
                    break;
                case platform::EventType::drop_file:  // only when somebody takes them
                    dropped->add_early(e.file);
                    break;
                case platform::EventType::mouse_move:
                case platform::EventType::mouse_down:
                case platform::EventType::mouse_up:
                case platform::EventType::mouse_wheel: {
                    const bool wheel = e.type == platform::EventType::mouse_wheel;
                    const bool click =
                        e.type == platform::EventType::mouse_down || e.type == platform::EventType::mouse_up;
                    const auto used =
                        click ? program_button(one_button, e.button, e.type == platform::EventType::mouse_down,
                                               (e.modifiers & platform::kModCtrl) != 0,
                                               options.presentation == Presentation::classic)
                              : std::nullopt;
                    if ((wheel && e.wheel == 0) || (click && !used)) {
                        break;  // no whole row yet; a button at the side of the mouse
                    }
                    ui::InputEvent m;
                    m.type = e.type == platform::EventType::mouse_move   ? ui::InputEvent::Type::mouse_move
                             : e.type == platform::EventType::mouse_down ? ui::InputEvent::Type::mouse_down
                             : e.type == platform::EventType::mouse_up   ? ui::InputEvent::Type::mouse_up
                                                                         : ui::InputEvent::Type::mouse_wheel;
                    m.pos = render::window_to_logical(p, e.pos);
                    m.wheel = e.wheel;
                    m.button = used.value_or(wheel ? ui::MouseButton::middle : ui::MouseButton::left);
                    deliver(m);
                    break;
                }
                case platform::EventType::focus_lost:  // its buttons act at the press
                case platform::EventType::mouse_leave:
                case platform::EventType::arrow_up:
                case platform::EventType::text:  // never asked for here
                case platform::EventType::resized:
                case platform::EventType::sound_device:
                case platform::EventType::sound_device_gone:
                case platform::EventType::sound_speakers:
                    break;
            }
        }
        while (next_event < script.events.size() && script.events[next_event].tick <= frame) {
            const ScriptedEvent& next = script.events[next_event++];
            if (next.window.w > 0 && options.headless) {
                window.resize_unseen(next.window);
            } else if (next.minimise && options.headless) {
                window.minimise_unseen(*next.minimise);
            } else {
                deliver(next.event);
            }
        }
        if (!running) {
            break;
        }
        int ticks = options.headless ? 1 : pacer.due(Clock::now(), &screen);
        for (; ticks > 0 && running; --ticks) {
            if (screen.tick().kind == ui::Transition::Kind::quit) {
                running = false;
            }
        }
        keeper.look();
        p = window.layout(scaling, picture_resolution(options, window));
        screen.draw(surface);
        window.set_system_pointer_visible(true);
        if (canvas.size() != p.logical) {
            canvas.resize(p.logical);
        }
        canvas.blit(surface.pixels(), {0, 0});
        window.present(canvas, surface.rgb_palette(), p);
        for (const auto& [tick, path] : options.snap_at) {
            if (tick == frame) {
                (void)write_picture(surface, path);
            }
        }
        ++frame;
        if (loop_rests(options.headless, options.vsync, frame_limit)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    if (!options.snap.empty()) {
        (void)write_picture(surface, options.snap);
    }
    if (screen.started()) {
        OPENMOO2_LOG_INFO("app", "import screen: the game was imported, starting it");
        return FirstStart::imported;
    }
    OPENMOO2_LOG_INFO("app", "import screen closed without a game");
    return FirstStart::quit;
}

}  // namespace openmoo2::app
