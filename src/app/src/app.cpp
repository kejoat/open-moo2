// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The program (openmoo2 / openmoo2.exe): loading a game, the screens reached from the galaxy map and what their
// buttons do, and the run loop with its input. Order here: helpers, edition check, saves, the galaxy map, the other
// screens, Session setup, run(). Features with their own logic live in the other files of this folder.
#include "openmoo2/app/app.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "alone_question.hpp"
#include "battle_log.hpp"
#include "battle_questions.hpp"
#include "build_screen_parts.hpp"
#include "campaign_boxes.hpp"
#include "campaign_drop.hpp"
#include "campaign_script.hpp"
#include "door_seat.hpp"
#include "film_stage.hpp"
#include "fleet_handlers.hpp"
#include "game_inputs.hpp"
#include "game_sound.hpp"
#include "home_star.hpp"
#include "job_memory.hpp"
#include "leader_offers.hpp"
#include "map_boxes.hpp"
#include "mod_panels.hpp"
#include "mod_scripts.hpp"
#include "net_room_flow.hpp"
#include "net_start.hpp"
#include "net_windows.hpp"
#include "openmoo2/app/build_lists.hpp"
#include "openmoo2/app/campaign_editor.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/campaign_guide.hpp"
#include "openmoo2/app/click_sounds.hpp"
#include "openmoo2/app/colonist_orders.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/crash_info.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/display_rows.hpp"
#include "openmoo2/app/display_store.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/edge_scroll.hpp"
#include "openmoo2/app/empire_records.hpp"
#include "openmoo2/app/encyclopedia.hpp"
#include "openmoo2/app/errand.hpp"
#include "openmoo2/app/find_notes.hpp"
#include "openmoo2/app/first_start.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hall_store.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/import_texts.hpp"
#include "openmoo2/app/input_script.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/last_save.hpp"
#include "openmoo2/app/menus.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/moved_settings.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/one_button.hpp"
#include "openmoo2/app/own_names.hpp"
#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/app/own_pointers.hpp"
#include "openmoo2/app/own_sounds.hpp"
#include "openmoo2/app/reimport.hpp"
#include "openmoo2/app/replay_screen.hpp"
#include "openmoo2/app/round_windows.hpp"
#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/saved_rules.hpp"
#include "openmoo2/app/saved_seats.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/app/screen_music.hpp"
#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/app/settings_keeper.hpp"
#include "openmoo2/app/settings_notice.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/app/start_screens.hpp"
#include "openmoo2/app/texts_notice.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/app/tutorial_offer.hpp"
#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/audio/stream.hpp"
#include "openmoo2/audio/volume_sink.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/warnings.hpp"
#include "openmoo2/core/covered_thread.hpp"
#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/key_texts.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/platform/audio_device.hpp"
#include "openmoo2/platform/audio_stream.hpp"
#include "openmoo2/platform/platform.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/render/plain_font.hpp"
#include "openmoo2/render/test_pattern.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/render/true_colour.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/build_screen.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/colony_panel.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/fleet_panel.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/map_values.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/player_marks.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/ship_design_screen.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/colony_orders.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/endgame.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"
#include "openmoo2/sim/hall_of_fame.hpp"
#include "openmoo2/sim/log_words.hpp"
#include "openmoo2/sim/map_overlay.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_calculation.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/council_screen.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/landing_screen.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/minefield_help.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/plain_arrow.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/pointer_set.hpp"
#include "openmoo2/ui/races_screen.hpp"
#include "openmoo2/ui/report_screen.hpp"
#include "openmoo2/ui/research_screen.hpp"
#include "openmoo2/ui/score_screen.hpp"
#include "openmoo2/ui/screen_chain.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/settings_screen.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"
#include "openmoo2/ui/star_system_popup.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "openmoo2/ui/tick_pacer.hpp"
#include "openmoo2/ui/tooltips.hpp"
#include "openmoo2/ui/turn_line.hpp"
#include "openmoo2/ui/units.hpp"
#include "openmoo2/ui/wide_tactical.hpp"
#include "original_map_keys.hpp"
#include "planet_facts.hpp"
#include "planets_undo.hpp"
#include "pointer_look.hpp"
#include "pointer_size.hpp"
#include "program_rounds.hpp"
#include "scene_stage.hpp"
#include "send_here.hpp"
#include "settings_effects.hpp"
#include "shown_names.hpp"
#include "switch_asks.hpp"
#include "turn_box.hpp"
#include "turn_run.hpp"
#include "turn_windows.hpp"
#include "wide_stage.hpp"
#include "window_picture.hpp"

namespace openmoo2::app {
namespace {

// Canvas of runs without game data: a fixed test picture.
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

// The files nobody can play without that the folder lacks. The import screen says so for the player's own folder; one
// that was named on the command line never opens it (#1685). `with_game`: before a named save or campaign, where a
// folder that lacks most of them is a small one for tests, which says nothing.
std::vector<std::string> needed_files_gone(const Session& session, bool with_game) {
    if (!session.files || (with_game && content::data_state(session.files->dir(), false, session.files->language()) ==
                                            content::DataState::usable)) {
        return {};
    }
    return content::needed_files_missing(*session.files);
}

// Whether the data folder holds a whole game of version 1.1 or 1.2 without the official patch: nothing can be started
// or loaded from it (#1799).
bool outdated_data(const Options& options) {
    try {
        return content::older_than_playable(content::DataFiles(data_folder(options)));
    } catch (const content::ImportError& e) {
        OPENMOO2_LOG_DEBUG("app", "no data folder to look at: {}", e.what());
        return false;
    }
}

// Files of two imports lie in the folder until another program lets one go: nothing is played from them, however the
// start was asked for (#2694). The import page says it to whoever starts without naming anything.
bool mixed_data(const Options& options) {
    try {
        return content::earlier_files_wait(data_folder(options));
    } catch (const content::ImportError& e) {
        OPENMOO2_LOG_DEBUG("app", "no data folder to look at: {}", e.what());
        return false;
    }
}
std::string mixed_data_text(const Options& options, Language language) {
    const std::string dir = content::to_utf8(data_folder(options));
    return language == Language::german
               ? std::format(
                     "Die Spieldaten in {} sind gerade nicht vollständig: Ein Import wurde angehalten, und ein "
                     "anderes Programm hält noch eine seiner Dateien. Nichts ist verloren. Schließe Programme, "
                     "die den Ordner benutzen, und starte OpenMOO2 noch einmal.",
                     dir)
               : std::format(
                     "The game data in {} are not complete at the moment: an import was stopped, and another "
                     "program still holds one of its files. Nothing is lost. Close the programs that use the "
                     "folder and start OpenMOO2 again.",
                     dir);
}

// What the start says about such data: the way out depends on whether an import made the folder and on who names it.
std::string old_data_text(const Options& options, Language language) {
    const std::filesystem::path dir = data_folder(options);
    std::error_code ec;
    const bool imported = std::filesystem::exists(dir / content::kManifestName, ec);
    const OldData whose = imported                       ? OldData::imported
                          : options.data_dir_from_config ? OldData::settings_folder
                                                         : OldData::named_folder;
    return outdated_data_text(language, false, whose, content::to_utf8(dir));
}

// Instead of the main menu when the data cannot give one, or no game behind it (#1442, #1685): why, in the program's
// own letters, because the letters of the game may be what is missing. Any click, Enter and Escape end the program.
class NoMenuScreen final : public ui::Screen {
public:
    NoMenuScreen(std::string text, Language language) : text_(std::move(text)), language_(language) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "no-menu"; }
    [[nodiscard]] ui::ClickSound click_sound(render::Point /*at*/) const override { return ui::ClickSound::none; }
    ui::Transition handle(const ui::InputEvent& e) override {
        // A click of its own only, not the end of the one that skipped the film before.
        const bool click = e.type == ui::InputEvent::Type::mouse_up && pressed_;
        pressed_ = e.type == ui::InputEvent::Type::mouse_down || (pressed_ && !click);
        const bool ends = click || (e.type == ui::InputEvent::Type::key_down &&
                                    (e.key == ui::Key::escape || e.key == ui::Key::enter));
        return ends ? ui::Transition::quit() : ui::Transition::stay();
    }
    void press_lost() override { pressed_ = false; }
    void draw(ui::Surface& surface) override {
        constexpr std::uint8_t kText = 1, kHint = 2;
        constexpr std::int32_t kScale = 2, kLeft = 40, kTop = 120, kHintTop = 400;
        formats::Vga6Palette palette{};
        palette[kText] = {60, 60, 56};
        palette[kHint] = {32, 34, 40};
        surface.set_palette(palette);
        surface.clear_clip();
        surface.fill(0);
        std::int32_t y = kTop;
        for (const std::string& line : render::plain_wrap(text_, render::kClassicSize.w - 2 * kLeft, kScale)) {
            render::draw_plain_text(surface.pixels(), {kLeft, y}, line, kScale, kText);
            y += render::kPlainLineHeight * kScale;
        }
        render::draw_plain_text(surface.pixels(), {kLeft, kHintTop},
                                language_ == Language::german ? "Escape oder ein Klick beendet das Programm."
                                                              : "Escape or a click ends the program.",
                                kScale, kHint);
    }

private:
    std::string text_;
    Language language_;
    bool pressed_ = false;
};

// SDL button numbers 1-3; other buttons are ignored.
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

// The pointer to draw into a snapshot (--snap-pointer): cursor number and screen position. The pointer is an overlay in
// the original, so the default picture stays without it.
struct SnapPointer {
    int number = 0;
    render::Point at{};
    int percent = 100;     // its size (#2425)
    std::int32_t hot = 0;  // the point that clicks
    bool clock = false;    // its thin hands stay in a small picture (#2602)
};

// Writes an RGB picture as PNG (--snapshot); false when the file cannot be written.
bool write_png(const std::string& path, render::Size size, const std::vector<std::uint8_t>& rgb) {
    const auto png =
        formats::encode_png_rgb(static_cast<std::uint32_t>(size.w), static_cast<std::uint32_t>(size.h), rgb);
    std::ofstream out(content::from_utf8(path), std::ios::binary);
    out.write(reinterpret_cast<const char*>(png.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
              static_cast<std::streamsize>(png.size()));
    if (!out) {
        OPENMOO2_LOG_DEBUG("app", "screenshot not written: {}", path);
        return false;
    }
    OPENMOO2_LOG_INFO("app", "screenshot written: {} ({}x{})", path, size.w, size.h);
    return true;
}

// --canvas-width runs: the whole picture of the window, as WideStage composed it.
bool write_snapshot(const render::Rgba32Image& picture, const std::string& path) {
    std::vector<std::uint8_t> rgb;
    rgb.reserve(picture.bytes.size() / 4 * 3);
    for (std::size_t i = 0; i + 3 < picture.bytes.size(); i += 4) {
        rgb.insert(rgb.end(), {picture.bytes[i], picture.bytes[i + 1], picture.bytes[i + 2]});
    }
    return write_png(path, picture.size, rgb);
}

// Where the pointer's picture goes: Classic as the original at even columns, the Remake where the mouse is.
render::Point pointer_place(const Options& options, render::Point mouse) {
    return options.presentation == Presentation::classic ? ui::original_pointer_place(mouse) : mouse;
}

// The pointer of a snapshot, only with --snap-pointer and a known mouse position.
std::optional<SnapPointer> pointer_for_snapshot(const Options& options, const ui::ScreenStack& stack,
                                                const PointerClock& clock, const std::optional<render::Point>& mouse,
                                                int percent) {
    if (!options.snap_pointer || !mouse) {
        return std::nullopt;
    }
    const int number = clock.shown() ? clock.number() : stack.pointer_cursor(*mouse);
    return SnapPointer{number, pointer_place(options, *mouse), percent, stack.pointer_hot(number),
                       PointerClock::is_clock(number, stack.has("tactical"))};
}

// The player's own mouse pointers (#2426): the folder is looked at when they are first asked for after a choice.
struct OwnPointerFiles {
    bool looked = false;
    ui::PointerSetPtr looks{};

    const ui::PointerSetPtr& get(Session& session) {
        if (!std::exchange(looked, true)) {
            OwnPointers found = read_own_pointers(own_pointers_folder(session.save_dir));
            looks = std::move(found.looks);
            if (!found.refused.empty()) {  // the log names them all
                session.file_notices.add(FileNotice::Kind::pointer_refused, found.refused.front());
            }
        }
        return looks;
    }
};

// The set of pointers for a choice; null = it has none now, and the original's stand there. For the system's, too.
ui::PointerSetPtr pointers_of(PointerStyle style, Session& session, OwnPointerFiles& own) {
    if (style == PointerStyle::own_files) {
        return own.get(session);
    }
    if (style == PointerStyle::own_race) {
        const auto race = played_race(session);
        return race ? ui::built_in_pointers(*race) : nullptr;
    }
    return style >= PointerStyle::first_race && style <= PointerStyle::last_race
               ? ui::built_in_pointers(static_cast<std::size_t>(style) -
                                       static_cast<std::size_t>(PointerStyle::first_race))
               : nullptr;
}

// The normal pointer of a choice, for its row in the settings; null = no picture.
render::PointerFilmPtr pointer_sample(PointerStyle style, Session& session, OwnPointerFiles& own) {
    if (style == PointerStyle::system) {
        static const render::PointerFilmPtr arrow = [] {
            constexpr std::int32_t kDots = 32;
            render::Rgba32Image square{{kDots, kDots}, std::vector<std::uint8_t>(std::size_t{4} * kDots * kDots)};
            const render::Rgba32Image drawn = ui::plain_arrow(kDots);
            for (std::int32_t y = 0; y < std::min(drawn.size.h, kDots); ++y) {
                const auto row =
                    drawn.bytes.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * drawn.pitch());
                std::copy_n(
                    row, static_cast<std::size_t>(std::min(drawn.size.w, kDots)) * 4,
                    square.bytes.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * square.pitch()));
            }
            return std::make_shared<const render::PointerFilm>(
                render::PointerFilm{.pictures = {std::move(square)}, .dots = kDots});
        }();
        return arrow;
    }
    const ui::PointerSetPtr looks = pointers_of(style, session, own);
    if (looks && looks->shapes[static_cast<std::size_t>(ui::PointerShape::normal)].idle) {
        return looks->shapes[static_cast<std::size_t>(ui::PointerShape::normal)].idle;
    }
    if (!session.assets) {
        return nullptr;
    }
    static std::weak_ptr<const formats::PaletteEntry> made_of;
    static render::PointerFilmPtr made;
    const auto images = ui::pointer_of_palette(*session.assets, 0);
    if (images && (!made || made_of.lock() != images)) {
        formats::Palette colours;
        std::ranges::transform(images->colours, colours.colors.begin(), [](const formats::Vga6& c) {
            return formats::Rgb{formats::expand_6bit(c.r), formats::expand_6bit(c.g), formats::expand_6bit(c.b)};
        });
        made = ui::original_pointer_film(*images, colours, ui::kPointerNormal, 0);
        made_of = images;
    }
    return images ? made : nullptr;
}

// Snapshot of the 640x480 screen with its palette (faded to fade_level) and, if asked, the pointer on top.
bool write_snapshot(const ui::Surface& surface, const std::string& path, const std::optional<SnapPointer>& pointer,
                    std::int32_t fade_level) {
    const formats::Palette pal = surface.rgb_palette(fade_level);
    render::Framebuffer8 with_pointer;
    if (pointer && surface.pointer_images() != nullptr) {
        with_pointer = surface.pixels();
        ui::draw_pointer(with_pointer, *surface.pointer_images(), pointer->number, pointer->at, pointer->percent,
                         pointer->hot, pointer->clock);
    }
    const render::Framebuffer8& fb = with_pointer.width() > 0 ? with_pointer : surface.pixels();
    std::vector<std::uint8_t> rgb;
    rgb.reserve(fb.pixels().size() * 3);
    for (const std::uint8_t i : fb.pixels()) {
        rgb.push_back(pal.colors[i].r);
        rgb.push_back(pal.colors[i].g);
        rgb.push_back(pal.colors[i].b);
    }
    return write_png(path, fb.size(), rgb);
}

// True while the console log shows errors: then a failure is printed by the log line alone (once).
bool g_console_shows_errors = false;

// Whether a window has shown a picture, and the last error before that.
bool g_picture_shown = false;
std::int64_t g_pictures = 0;
std::int64_t g_busy_signs = 0;
std::int64_t g_clocks = 0;
int g_clock_picture = 0;
std::int32_t g_clock_hot = 0;
std::int64_t g_waits = 0;
std::int64_t g_waits_ended = 0;
std::string g_start_failure;
bool g_start_failed_by_options = false;

// An error the user must see exactly once: the log line (console and file) when the console shows errors, else
// stderr. `by_options`: the command line asked for it.
void report_error(const std::string& text, bool by_options = false) {
    note_start_failure(text, by_options);
    OPENMOO2_LOG_ERROR("app", "{}", text);
    if (!g_console_shows_errors) {
        std::cerr << "openmoo2: " << log::printable(text) << '\n';
    }
}

void report_option_error(const std::string& text) {
    report_error(text, true);
}

// A key's name for the log; of a character key the character itself.
std::string key_words(const ui::InputEvent& e) {
    switch (e.key) {
        case ui::Key::escape:
            return "Esc";
        case ui::Key::enter:
            return "Enter";
        case ui::Key::backspace:
            return "Backspace";
        case ui::Key::tab:
            return "Tab";
        case ui::Key::space:
            return "Space";
        case ui::Key::left:
            return "Left";
        case ui::Key::right:
            return "Right";
        case ui::Key::up:
            return "Up";
        case ui::Key::down:
            return "Down";
        case ui::Key::page_up:
            return "PageUp";
        case ui::Key::page_down:
            return "PageDown";
        case ui::Key::home:
            return "Home";
        case ui::Key::end:
            return "End";
        case ui::Key::del:
            return "Delete";
        case ui::Key::function:
            return std::format("F{}", e.number);
        case ui::Key::character:
            return std::format("'{}'", e.character);
        case ui::Key::other:
            break;
    }
    return "without a name";
}

// The step trail of a bug report: which key or button reached which screen, written before the screen acts on it. What
// is typed into a name or search field is not logged.
void log_input(const ui::InputEvent& e, ui::ScreenStack& stack) {
    const std::string_view screen = stack.top() != nullptr ? stack.top()->name() : std::string_view{"none"};
    if (e.type == ui::InputEvent::Type::key_down) {
        const bool types = stack.top() != nullptr && stack.top()->takes_text() &&
                           (e.key == ui::Key::character || e.key == ui::Key::space || e.key == ui::Key::other);
        OPENMOO2_LOG_DEBUG("app", "screen '{}': key {} shift={} ctrl={} alt={}", screen,
                           types ? std::string{"typed into a field"} : key_words(e), !types && e.shift, e.ctrl, e.alt);
    } else if (e.type == ui::InputEvent::Type::mouse_down) {
        const std::string_view button = e.button == ui::MouseButton::left    ? "left"
                                        : e.button == ui::MouseButton::right ? "right"
                                                                             : "middle";
        OPENMOO2_LOG_DEBUG("app", "screen '{}': {} mouse button pressed at {},{}", screen, button, e.pos.x, e.pos.y);
    } else if (e.type == ui::InputEvent::Type::mouse_wheel) {
        OPENMOO2_LOG_TRACE("app", "screen '{}': wheel {}", screen, e.wheel);
    }
}
}  // namespace

// What to warn about when the data folder is not the official 1.31 English one; empty when it is.
std::vector<std::string> edition_notes(const content::Detection& d) {
    std::vector<std::string> notes;
    const std::string closest = d.edition_id.empty() ? "none" : d.edition_id;
    if (d.match != content::Match::exact && d.match != content::Match::close) {
        notes.push_back(
            std::format("the data folder '{}' does not match a known edition ({}, closest: {}); 1.31 saves "
                        "expect the official 1.31 data, pictures may differ",
                        log::path_str(d.data_root), content::to_string(d.match), closest));
        return notes;
    }
    if (d.pre_131) {
        notes.push_back(
            std::format("the data is edition '{}', older than the official 1.31 that 1.31 saves expect", d.edition_id));
    } else if (d.edition_id == "digital-1.40b-en") {
        notes.push_back(
            "the data is the digital 1.40b-era English edition (1.31 data with later revisions), not the "
            "official 1.31 that 1.31 saves expect");
    }
    if (!d.language_hint.empty() && d.language_hint != "en") {
        notes.push_back(
            std::format("the data's default language is '{}', not English; texts and some pictures differ "
                        "from an English 1.31 game",
                        d.language_hint));
    }
    return notes;
}

// Thrown out of the progress callback to stop a running check.
namespace {
struct EditionCheckCancelled {};
}  // namespace

// Count and hash of name, size and time of the folder's LBX files: changes when a data file changes.
std::string edition_fingerprint(const std::filesystem::path& dir) {
    std::vector<std::string> parts;
    std::error_code list_error;
    for (std::filesystem::directory_iterator it(dir, list_error), end; !list_error && it != end;
         it.increment(list_error)) {
        const auto& entry = *it;
        std::error_code ec;
        std::string upper = content::to_utf8(entry.path().filename());
        std::ranges::transform(upper, upper.begin(),
                               [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        if (!upper.ends_with(".LBX") || !entry.is_regular_file(ec)) {
            continue;
        }
        const auto size = entry.file_size(ec);
        const auto time = entry.last_write_time(ec).time_since_epoch().count();
        parts.push_back(std::format("{}|{}|{}", upper, size, time));
    }
    std::ranges::sort(parts);
    std::uint64_t h = 1469598103934665603ULL;  // FNV-1a over the sorted listing, enough for a change check
    for (const std::string& p : parts) {
        for (const char c : p + ";") {
            h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
        }
    }
    return std::format("{}:{:016x}", parts.size(), h);
}

namespace {

// One line per folder: key (path and fingerprint), match, pre-1.31 flag, edition id, language hint (tab separated).
std::string cache_key(const std::filesystem::path& dir) {
    std::error_code ec;
    const std::filesystem::path abs = std::filesystem::weakly_canonical(dir, ec);
    return log::path_str(ec ? dir : abs) + "|" + edition_fingerprint(dir);
}

// The complete lines of the cache file. A last line without its newline may be half written by another program (#311)
// and is ignored.
std::vector<std::string> cache_lines(const std::filesystem::path& file) {
    const auto read = read_file_text(file, kSmallFile);
    const std::string_view text = read ? std::string_view{*read} : std::string_view{};
    std::vector<std::string> lines;
    std::size_t start = 0;
    for (std::size_t nl = text.find('\n'); nl != std::string::npos; nl = text.find('\n', start)) {
        // Versions before #311 wrote the file as text, on Windows with CR LF.
        const std::size_t end = nl > start && text[nl - 1] == '\r' ? nl - 1 : nl;
        lines.emplace_back(text.substr(start, end - start));
        start = nl + 1;
    }
    return lines;
}

// The cached detection for this key (5 tab separated fields); nullopt when there is none.
std::optional<content::Detection> cache_load(const std::filesystem::path& file, const std::string& key,
                                             const std::filesystem::path& dir) {
    for (const std::string& line : cache_lines(file)) {
        std::vector<std::string> f;
        for (std::size_t pos = 0;;) {
            const std::size_t t = line.find('\t', pos);
            f.push_back(line.substr(pos, t == std::string::npos ? t : t - pos));
            if (t == std::string::npos) {
                break;
            }
            pos = t + 1;
        }
        if (f.size() == 5 && f[0] == key && f[1].size() == 1 && f[1][0] >= '0' && f[1][0] <= '3') {
            content::Detection d;
            d.data_root = dir;
            d.match = static_cast<content::Match>(f[1][0] - '0');
            d.pre_131 = f[2] == "1";
            d.edition_id = f[3];
            d.language_hint = f[4];
            return d;
        }
    }
    return std::nullopt;
}

// Writes the whole file to a temporary one beside it and renames it over the cache, so a reader sees the old or the
// new file, never half of one (#311).
void cache_store(const std::filesystem::path& file, const std::string& key, const content::Detection& d) {
    OPENMOO2_LOG_TRACE("app", "cache_store: {} entry for edition '{}'", log::path_str(file), d.edition_id);
    std::vector<std::string> keep;
    for (const std::string& line : cache_lines(file)) {
        if (!line.starts_with(key + "\t") && keep.size() < 20) {
            keep.push_back(line);
        }
    }
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    static std::atomic<unsigned> counter{0};
    std::filesystem::path tmp = file;
    tmp += "." + std::to_string(counter++) + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        for (const std::string& line : keep) {
            out << line << '\n';
        }
        out << key << '\t' << static_cast<int>(d.match) << '\t' << (d.pre_131 ? 1 : 0) << '\t' << d.edition_id << '\t'
            << d.language_hint << '\n';
        out.flush();
        if (!out) {
            OPENMOO2_LOG_DEBUG("app", "edition check cache not written: {}", log::path_str(tmp));
            std::filesystem::remove(tmp, ec);
            return;
        }
    }
    std::filesystem::rename(tmp, file, ec);  // replaces an existing file
    if (ec) {
        OPENMOO2_LOG_WARN("app", "edition check cache not written: {}", ec.message());
        std::filesystem::remove(tmp, ec);
    }
}  // namespace

}  // namespace

// Finds out (or reads from the cache) which edition the data folder holds and warns when 1.31 saves expect another.
void check_data_edition(const std::filesystem::path& dir, const std::atomic<bool>* cancel,
                        const std::filesystem::path& cache_file) {
    try {
        std::filesystem::path cache = cache_file;
        if (cache.empty()) {
            cache = std::filesystem::temp_directory_path() / "openmoo2-edition-check.cache";
        }
        const std::string key = cache_key(dir);
        content::Detection d;
        if (auto cached = cache_load(cache, key, dir)) {
            d = std::move(*cached);
            OPENMOO2_LOG_DEBUG("app", "edition check of '{}' answered from the cache", log::path_str(dir));
        } else {
            const content::ProgressFn progress = [cancel](std::string_view, std::size_t, std::size_t) {
                if (cancel != nullptr && cancel->load()) {
                    throw EditionCheckCancelled{};
                }
            };
            d = content::detect(dir, content::builtin_edition_table(), progress);
            cache_store(cache, key, d);
        }
        OPENMOO2_LOG_INFO("start", "data folder '{}': edition {} ({})", log::path_str(dir),
                          d.edition_id.empty() ? "unknown" : d.edition_id, content::to_string(d.match));
        for (const std::string& note : edition_notes(d)) {
            OPENMOO2_LOG_WARN("app", "{}", note);
        }
    } catch (const EditionCheckCancelled&) {
        OPENMOO2_LOG_DEBUG("app", "edition check of '{}' cancelled", log::path_str(dir));
    } catch (const content::ImportError& e) {
        OPENMOO2_LOG_WARN("app", "cannot tell the edition of the data folder '{}': {}", log::path_str(dir), e.what());
    } catch (const std::exception& e) {
        // The check is the whole work of a thread: an error that left it would end the program (#2538).
        OPENMOO2_LOG_WARN("app", "cannot tell the edition of the data folder '{}': {}", log::path_str(dir),
                          log::untrusted(e.what()));
    }
}

// Hashing the data folder takes seconds, so the check runs beside the program and may be cancelled.
struct Session::EditionCheck {
    std::atomic<bool> cancel{false};
    CoveredThread worker;
    EditionCheck(std::filesystem::path dir, std::filesystem::path cache)
        : worker([this, d = std::move(dir), c = std::move(cache)] {
              crash::test_crash_here("edition");
              check_data_edition(d, &cancel, c);
          }) {}
    EditionCheck(const EditionCheck&) = delete;
    EditionCheck& operator=(const EditionCheck&) = delete;
    ~EditionCheck() {
        cancel = true;
        if (worker.joinable()) {
            worker.join();
        }
    }
};

void Session::start_edition_check(const std::filesystem::path& dir) {
    edition_check = std::make_unique<EditionCheck>(dir, edition_cache);
}

// wait: let a running check finish first; else it is cancelled.
void Session::finish_edition_check(bool wait) {
    if (edition_check && wait && edition_check->worker.joinable()) {
        edition_check->worker.join();
    }
    edition_check.reset();  // cancels and joins a check still running
}

Session::Session() = default;
Session::Session(Session&&) noexcept = default;
Session& Session::operator=(Session&&) noexcept = default;
Session::~Session() = default;

// Classic scales the fixed 640x480 picture; Modern takes the window's size, never below 640x480.
render::ScalingSettings scaling_for(Presentation presentation) noexcept {
    render::ScalingSettings s;
    s.mode = presentation == Presentation::classic ? render::AspectMode::fixed : render::AspectMode::native;
    s.fixed_size = render::kClassicSize;
    s.min_logical = render::kClassicSize;
    return s;
}

// Top left corner of the 640x480 picture centred on a larger canvas.
render::Point screen_origin(render::Size canvas) noexcept {
    return {(canvas.w - render::kClassicSize.w) / 2, (canvas.h - render::kClassicSize.h) / 2};
}

// Puts the screen into the middle of the canvas; the bars around it get bar_index.
void place_screen(const render::Framebuffer8& screen, render::Framebuffer8& canvas, std::uint8_t bar_index) {
    if (canvas.size() == screen.size()) {
        canvas.blit(screen, {0, 0});
        return;
    }
    canvas.fill(bar_index);
    canvas.blit(screen, screen_origin(canvas.size()));
}

// The test picture on a canvas of any size.
void draw_scene(render::Framebuffer8& canvas) {
    render::Framebuffer8 picture(render::kClassicSize);
    render::draw_test_pattern(picture);
    place_screen(picture, canvas, render::kPatternFiller);
}

// A key of the platform as the screens' input event; keys without a meaning become Key::other.
ui::InputEvent key_event(std::uint32_t keycode, std::uint8_t modifiers, std::uint32_t sign) noexcept {
    namespace k = platform::keys;
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.shift = (modifiers & platform::kModShift) != 0;
    e.ctrl = (modifiers & platform::kModCtrl) != 0;
    e.alt = (modifiers & platform::kModAlt) != 0;
    e.sign = static_cast<char>(sign);
    if (keycode >= k::f1 && keycode <= k::f12) {
        e.key = ui::Key::function;
        e.number = static_cast<std::uint8_t>(keycode - k::f1 + 1);
    } else if ((keycode >= 'a' && keycode <= 'z') || (keycode >= '0' && keycode <= '9') || keycode == '-' ||
               keycode == '.' || keycode == '/' || keycode == ',' || keycode == '+' || keycode == '*') {
        e.key = ui::Key::character;
        e.character = static_cast<char>(keycode);
    } else if (keycode == k::keypad_plus || (keycode == '=' && e.shift)) {  // + of a US keyboard
        e.key = ui::Key::character;
        e.character = '+';
    } else if (keycode == k::keypad_minus) {
        e.key = ui::Key::character;
        e.character = '-';
    } else if (keycode == 0xDF || keycode == 0xE4 || keycode == 0xF6 || keycode == 0xFC) {
        // The German keys of the sharp s and the umlauts, for the lines the Remake's windows let the player type; no
        // key of the original's screens (Key::other has no effect there).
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
            case k::del:
                e.key = ui::Key::del;
                break;
            default:
                e.key = ui::Key::other;
                break;
        }
    }
    return e;
}

std::optional<ui::InputEvent> typed_event(std::uint32_t character, FieldText field) noexcept {
    const std::string sign = ui::text_sign(character, field);
    if (sign.empty()) {
        return std::nullopt;
    }
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    if (sign.size() == 1) {
        e.key = sign == " " ? ui::Key::space : ui::Key::character;
        e.character = sign == " " ? '\0' : sign.front();
        return e;
    }
    // An umlaut as the German keys come (key_event): the small letter, with Shift.
    e.shift = character < 0xDF;
    e.character = static_cast<char>(character + (e.shift ? 0x20U : 0U));
    return e;
}

TypingKey key_while_typing(std::string_view screen, const ui::InputEvent& key, const ComfortSettings& comfort) {
    if (key.key != ui::Key::function) {
        return TypingKey::field;
    }
    const auto meant = ui::apply_key_bindings(screen, key, comfort.keys);
    const auto action = meant ? ui::comfort_action(screen, *meant, comfort.comforts) : std::nullopt;
    if (action == ui::ComfortAction::help || action == ui::ComfortAction::quick_save) {
        return TypingKey::program;
    }
    // F5 to F8 are the campaign editor's own keys, also while a text field is open there (#2446, #2491, #2515).
    const bool of_editor =
        screen == ui::kEditorName && meant && !meant->ctrl && !meant->alt && meant->number >= 5 && meant->number <= 8;
    return of_editor ? TypingKey::program : TypingKey::nobody;
}

ui::InputEvent as_key(ui::InputEvent typed) noexcept {
    if (typed.key == ui::Key::character && typed.character >= 'A' && typed.character <= 'Z') {
        typed.character = static_cast<char>(typed.character - 'A' + 'a');
        typed.shift = true;
    }
    return typed;
}

// The game was saved with fix.invaders.tables_in_save: the invaders' tables travel in the sidecar.
bool invader_tables_saved(const Session& session) {
    return session.sidecar &&
           std::ranges::find(session.sidecar->options, "fix.invaders.tables_in_save") != session.sidecar->options.end();
}

// The sidecar text of the invaders' tables (save::is_invader_prices): the costs, the maxima, the cut flag.
std::string format_invader_prices(const sim::InvaderPrices& p) {
    std::string out;
    for (const int v : p.cost) {
        out += std::format("{} ", v);
    }
    for (const int v : p.max_offense) {
        out += std::format("{} ", v);
    }
    out += p.cut ? '1' : '0';
    return out;
}

std::optional<sim::InvaderPrices> parse_invader_prices(const std::string& text) {
    if (!save::is_invader_prices(text)) {
        return std::nullopt;
    }
    sim::InvaderPrices p;
    std::size_t at = 0;
    const auto next = [&]() {
        int v = 0;
        const char* first = text.data() + at;
        const auto [end, ec] = std::from_chars(first, text.data() + text.size(), v);
        (void)ec;
        at = static_cast<std::size_t>(end - text.data()) + 1;
        return v;
    };
    for (int& v : p.cost) {
        v = next();
    }
    for (int& v : p.max_offense) {
        v = next();
    }
    p.cut = next() != 0;
    return p;
}

// The companion data of a save: mode, options, journal, message log, notes, waits, scouts, replay, rule tables.
// written is the save the replay is encoded against (nullptr: the session's).
save::Sidecar make_sidecar(const Session& session, const save::SaveFile* written, bool recording) {
    save::Sidecar sc;
    const Version v = version();
    OPENMOO2_LOG_TRACE("app", "make_sidecar: mode {}", static_cast<int>(session.game_mode));
    sc.remake_version = std::format("{}.{}.{}", v.major, v.minor, v.patch);
    sc.mode = session.game_mode;
    if (session.sidecar) {
        sc.overlays = session.sidecar->overlays;
        sc.options = session.sidecar->options;
        sc.newer_options = session.sidecar->newer_options;
        sc.rule_changes = session.sidecar->rule_changes;
        sc.mods = session.sidecar->mods;
        sc.kept = session.sidecar->kept;  // what a newer program left in the file goes back into it (#936)
        sc.unknown = session.sidecar->unknown;
        sc.format_version = session.sidecar->format_version;
    }
    sc.moved_settings = session.game_is_remake() ? kMovedSettings : 0;
    sc.turn_calculation = session.game_is_remake() ? session.recount_owed.value_or(sim::kTurnCalculation) : 0;
    sc.names_language = names_written(session);
    sc.names_unknown = session.names_unknown;           // only a save of the Remake holds it
    const OpenWindow* unread = unread_window(session);  // `written` is then the game before it
    sc.journal = session.journal;
    if (unread != nullptr && unread->journal < sc.journal.size()) {
        sc.journal.resize(unread->journal);
    }
    sc.windows = waiting_window_lines(session);
    sc.message_log = seat_log_lines(session);
    sc.map_notes = note_lines(session);
    sc.build_waits = build_wait_lines(session);
    sc.scouts = scout_lines(session);
    sc.statistics = empire_record_lines(session);
    sc.person_numbers = person_number_lines(session);
    sc.net_seats = saved_seat_lines(session);
    sc.turn = turn_record_lines(session);
    if (written == nullptr) {
        written = session.save.get();
    }
    write_campaign(session, written, sc);
    write_mod_scripts(session, sc);
    if (written != nullptr) {
        sc.before_orders = save::before_orders_lines(*written);
        if (recording) {
            sc.replay = session.replay.encode(session, *written, unread != nullptr ? &unread->replay : nullptr);
        }
    }
    if (invader_tables_saved(session) && session.invader_prices) {
        sc.invader_prices = format_invader_prices(*session.invader_prices);
    }
    if (session.rules) {
        const RulesIdentity& tables = rules_identity(session);
        sc.ruleset = tables.ruleset;
        sc.rules_hash = tables.rules_hash;
        sc.own_rules = tables.own;
    }
    return sc;
}

// After a save was written (`error` empty): the session knows its content (#580).
static std::string written(const Session& session, const save::SaveFile& save, const std::filesystem::path& path,
                           const save::SaveContent& content, std::string error) {
    if (error.empty()) {
        remember_own_file(session, path, content, game_of(session, save), running_progress(session, save));
    }
    return error;
}

void show_data_notice(Session& session, ui::ScreenStack& screens) {
    if (session.data_notice.empty() || screens.empty() || screens.fading() || ui::is_film(screens.top()->name()) ||
        screens.top()->waits_for_others()) {
        return;
    }
    if (auto box = note_box(session, std::exchange(session.data_notice, {})); box.next) {
        screens.push(std::move(box.next));
    }
}

std::string saved_elsewhere_text(const Session& session) {
    return session.language == Language::german
               ? "Dieses Spiel wird auf dem anderen Computer gespeichert, der es berechnet."
               : "This game is saved by the other computer, the one that runs it.";
}

std::string write_game_save(const Session& session, const save::SaveFile& save, const std::filesystem::path& path) {
    if (session.door) {
        OPENMOO2_LOG_DEBUG("app", "save refused, the game is at another computer: {}", log::path_str(path));
        return saved_elsewhere_text(session);
    }
    if (campaign_forbids_saving(session)) {
        OPENMOO2_LOG_DEBUG("app", "save refused, the campaign allows none: {}", log::path_str(path));
        return campaign_saving_text(session);
    }
    if (!session.rules) {
        OPENMOO2_LOG_DEBUG("app", "save refused, no rule tables loaded: {}", log::path_str(path));
        return std::format("{}: cannot write the save sidecar, no rule tables are loaded", content::to_utf8(path));
    }
    // Classic: an original save file with its sidecar. Remake: its own format.
    if (session.game_is_classic()) {
        save::SaveFile shown = save;
        if (*session.panel_width != ui::kPanelFirstWidth) {  // a panel was shown: the original keeps its width
            save::set_fleet_panel_width(shown, static_cast<std::uint16_t>(*session.panel_width));
        }
        save::SaveContent content;
        std::string error = save::write_save_with_sidecar(path, shown, make_sidecar(session, &shown), &content);
        return written(session, shown, path, content, std::move(error));
    }
    std::string ext = content::to_utf8(path.extension());
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext == ".gam") {
        OPENMOO2_LOG_WARN("app",
                          "{}: a Remake game is written in the Remake save format, which the original cannot load "
                          "(openmoo2-tool save convert exports it)",
                          log::path_str(path));
    }
    // The Remake format never replaces an original save file of the player (#203): the first save of an imported game
    // goes to its own file; a target that holds an original save is refused. Anything else that is no Remake save is a
    // damaged file (#574): it is kept as the backup and written over.
    {
        std::ifstream existing(path, std::ios::binary);
        if (existing) {
            std::array<std::uint8_t, save::kOriginalHeadSize> head{};
            existing.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
            const std::span<const std::uint8_t> begin{head.data(), static_cast<std::size_t>(existing.gcount())};
            existing.close();
            if (save::is_original_save(begin)) {
                OPENMOO2_LOG_DEBUG("app", "save refused, {} holds an original save", log::path_str(path));
                return original_save_text(session, content::to_utf8(path));
            }
            if (!begin.empty() && !save::is_remake_save(begin)) {
                OPENMOO2_LOG_INFO("app", "{} holds no save: it is written over", log::path_str(path));
                if (!keep_as_backup(path)) {
                    return std::format("{} cannot be kept and is not written over", content::to_utf8(path));
                }
            }
        }
    }
    OPENMOO2_LOG_DEBUG("app", "writing {} save to {}", session.game_is_classic() ? "Classic" : "Remake",
                       log::path_str(path));
    const std::string origin = session.origin.empty() ? std::string{save::kOriginNewGame} : session.origin;
    save::SaveContent content;
    std::string error =
        save::write_remake_game(path, save, make_sidecar(session, &save), origin, session.origin_sha256, &content);
    return written(session, save, path, content, std::move(error));
}

// dir/stem with the suffix of the game's mode: .GAM in Classic, the Remake suffix else.
std::filesystem::path game_save_path(const Session& session, const std::filesystem::path& dir, std::string_view stem) {
    std::string file{stem};
    file += session.game_is_classic() ? std::string_view{".GAM"} : save::kRemakeSuffix;
    return dir / file;
}

// Works out anew what the empires make whose colonies lost their surplus (`crowded`) or were put right otherwise
// (`mended`), and says so in the log. Only colonies of humans stay in `crowded`: nobody is told about the others.
// Returns what went wrong.
static std::string calculate_mended(const Session& session, save::LoadedSave& loaded,
                                    std::vector<save::CrowdedColony>& crowded, const std::vector<std::uint8_t>& mended,
                                    const std::string& name) {
    constexpr std::size_t kControl = 0x28;
    constexpr std::uint8_t kHuman = 100;
    for (const save::CrowdedColony& c : crowded) {
        OPENMOO2_LOG_WARN("app",
                          "{}: colony {} of empire {} had {} colonists and has places for 42; the others are gone",
                          log::path_str(content::from_utf8(name)), c.colony, c.owner, c.people);
    }
    if (session.rules) {
        auto state = save::to_turn_state(loaded.save, name);
        if (!state) {
            return state.error().message;
        }
        std::span<const std::string> options;
        if (loaded.sidecar) {
            options = loaded.sidecar->options;
        }
        const auto rules =
            rules_of_file(session, options, loaded.sidecar ? loaded.sidecar->rule_changes : RuleChangeLines{},
                          loaded.mode() == save::SidecarMode::modern);
        std::set<int> owners(mended.begin(), mended.end());
        for (const save::CrowdedColony& c : crowded) {
            owners.insert(c.owner);
        }
        for (const int owner : owners) {
            sim::recalculate_empire(*state, *rules, owner);
        }
        if (!mended.empty()) {
            sim::refresh_owner_marks(*state, *rules);
        }
        if (const auto error = save::apply_turn_state(loaded.save, *state, name)) {
            return error->message;
        }
    }
    std::erase_if(crowded, [&loaded](const save::CrowdedColony& c) {
        return c.owner >= loaded.save.players.size() || loaded.save.players[c.owner].raw[kControl] != kHuman;
    });
    return {};
}

// Loads the save of options.load into the session and returns the galaxy map (hot seat: the next player's screen);
// the message says what failed.
static Expected<std::unique_ptr<ui::Screen>, std::string> show_loaded_game(Session& session,
                                                                           const std::filesystem::path& load_path,
                                                                           const std::string& name);
static Expected<std::unique_ptr<ui::Screen>, std::string> open_saved_game(const Options& options, Session& session) {
    OPENMOO2_LOG_SCOPE("app::open_galaxy_map", "save={}", options.load);
    const std::filesystem::path load_path = content::from_utf8(options.load);
    // What was read is remembered (#580): the file may change later.
    std::optional<save::SaveContent> loaded_content;
    // The technical reason is for the log (#1057).
    const auto damaged = [&](const save::SaveError& error) {
        OPENMOO2_LOG_WARN("app", "{}", error.message);
        return Unexpected<std::string>{damaged_save_text(session, load_path)};
    };
    auto save_read = save::load_save_patiently(load_path, &loaded_content);
    if (!save_read) {
        if (save_read.error().code == save::SaveErrorCode::newer_program) {
            OPENMOO2_LOG_WARN("app", "{}", save_read.error().message);
            return Unexpected<std::string>{newer_save_text(session, content::from_utf8(options.load))};
        }
        if (std::string told = refused_load_text(session, load_path, save_read.error().code); !told.empty()) {
            OPENMOO2_LOG_WARN("app", "{}", save_read.error().message);
            return Unexpected<std::string>{std::move(told)};
        }
        return damaged(save_read.error());
    }
    // What faults of older versions left in a game is put right before anything looks at it: offered colonies first,
    // for the others name owners (#1184), then colonists above the 42 a colony has places for, and what they left
    // (#1183).
    std::vector<std::uint8_t> mended = save::take_up_offers(save_read->save);
    std::vector<save::CrowdedColony> crowded = save::take_surplus_away(save_read->save);
    const std::vector<std::uint8_t> kinds = save::mend_kinds(save_read->save);
    mended.insert(mended.end(), kinds.begin(), kinds.end());
    // Classic stays at the original's eight empires (docs/design/more-empires.md).
    if (session.program_is_classic() && save::is_wide(save_read->save)) {
        OPENMOO2_LOG_WARN("app", "{}: refused, Classic plays no game for more than 8 empires", options.load);
        return Unexpected<std::string>{
            session.language == Language::german
                ? "Dieses Spiel ist für mehr als 8 Reiche gemacht. Classic hat höchstens 8: Es lässt sich nur im "
                  "Remake laden."
                : "This game is made for more than 8 empires. Classic has 8 at most: it can only be loaded in the "
                  "Remake."};
    }
    // Nor a map that is not one of the original's four (more stars, wide or larger galaxies, #1816).
    // Rule tables of the player's own may make other maps; such a game is theirs to load.
    if (session.program_is_classic() && !(session.rules && session.rules.identity().own)) {
        if (const auto g = save::read_galaxy_block(save_read->save, options.load);
            g && !sim::is_original_map(g->galaxy_width, g->galaxy_height, g->whole_galaxy_scale)) {
            OPENMOO2_LOG_WARN("app", "{}: refused, Classic has no map of {} x {} at scale {}", options.load,
                              g->galaxy_width, g->galaxy_height, g->whole_galaxy_scale);
            return Unexpected<std::string>{
                session.language == Language::german
                    ? "Die Karte dieses Spiels hat eine Größe, die das Original nicht kennt. Classic hat nur dessen "
                      "vier Karten: Es lässt sich nur im Remake laden."
                    : "The map of this game has a size the original does not know. Classic has only its four maps: it "
                      "can only be loaded in the Remake."};
        }
    }
    // Neither does it have room for more ships and colonies than the original (opt.newgame.room_for_ships, #1382).
    if (session.program_is_classic() && save::SaveLayout::of(save_read->save).more_room()) {
        OPENMOO2_LOG_WARN("app", "{}: refused, Classic plays no game with room for more ships", options.load);
        return Unexpected<std::string>{
            session.language == Language::german
                ? "Dieses Spiel hat Platz für mehr als 500 Schiffe. Classic hat höchstens 500: Es lässt sich nur im "
                  "Remake laden."
                : "This game has room for more than 500 ships. Classic has 500 at most: it can only be loaded in the "
                  "Remake."};
    }
    // Nor with the numbers of mods, which only the Remake knows (#158): an exported game brings them along.
    if (session.program_is_classic() && save_read->sidecar && !save_read->sidecar->rule_changes.empty()) {
        OPENMOO2_LOG_WARN("app", "{}: refused, Classic plays no game with the numbers of mods", options.load);
        return Unexpected<std::string>{
            session.language == Language::german
                ? "Dieses Spiel hat geänderte Regeln aus Mods. Classic kennt keine Mods: Es lässt sich nur im Remake "
                  "laden."
                : "This game has rules changed by mods. Classic has no mods: it can only be loaded in the Remake."};
    }
    // The rules of the save (#936): what this program cannot give refuses it, before the running game is given up.
    const auto rules_of_save = [&](Language language) {
        return check_saved_rules(*save_read, session.rules, language, session.program_is_classic());
    };
    const SavedRules saved_rules = rules_of_save(session.language);
    if (!saved_rules.log.empty()) {
        const auto level = saved_rules.answer == RulesAnswer::log ? log::Level::info : log::Level::warn;
        OPENMOO2_LOG(level, "app", "{}: {}", log::path_str(load_path), saved_rules.log);
    }
    if (saved_rules.answer == RulesAnswer::refuse) {
        return Unexpected<std::string>{saved_rules.text};
    }
    std::array<std::string, 2> rules_notice{};
    bool switches_added = false;  // a Classic game taken over got switches it did not have (#1819)
    if (saved_rules.answer == RulesAnswer::tell) {
        rules_notice = {rules_of_save(Language::english).text, rules_of_save(Language::german).text};
    }
    // The rules chosen for a game stand beside a save of the original; without them it is another game (#992). The
    // Remake says so over the window that asks for them once more, Classic over the map (#1181): its game goes on
    // without the bug fixes.
    const bool remake_run = session.program_is_remake();
    const bool numbers_lost = save_read->mod_numbers_lost && remake_run;  // Classic plays with none anyway
    const bool choice_lost = (save_read->settings_lost && remake_run) || numbers_lost;
    if (save_read->settings_lost && !remake_run) {
        if (save_read->match == save::SidecarMatch::stale) {
            rules_notice = {
                "The bug fixes chosen for this game are off: their file beside the save does not belong to it any "
                "more, "
                "because the save was changed or replaced since. The game goes on by the rules of the original.",
                "Die Korrekturen, die für dieses Spiel gewählt waren, sind aus: Ihre Datei neben dem Spielstand gehört "
                "nicht mehr zu ihm, denn er wurde seitdem geändert oder ersetzt. Es geht nach den Regeln des Originals "
                "weiter."};
        } else {
            rules_notice = {
                "The file beside this save with the bug fixes chosen for the game is damaged. So they are off, and the "
                "game goes on by the rules of the original.",
                "Die Datei neben diesem Spielstand mit den Korrekturen, die für das Spiel gewählt waren, ist "
                "beschädigt. "
                "Deshalb sind sie aus, und es geht nach den Regeln des Originals weiter."};
        }
    } else if (choice_lost) {
        rules_notice = {
            "The rules you had chosen for this game are missing: their file beside the save is damaged, or another "
            "program has saved the game since. Please choose them once more.",
            "Die Regeln, die du für dieses Spiel gewählt hattest, fehlen: Ihre Datei neben dem Spielstand ist "
            "beschädigt, oder ein anderes Programm hat das Spiel seitdem gespeichert. Bitte wähle sie noch einmal."};
        if (numbers_lost) {  // that window has none of them, and mods count only for new games
            rules_notice[0] += " The numbers its mods had changed are gone, too; they cannot be chosen again.";
            rules_notice[1] +=
                " Auch die Zahlen, die seine Mods geändert hatten, sind weg; man kann sie nicht wieder wählen.";
        }
    }
    // Of the file, before any fix-up and before the session takes the campaign over.
    const save::Sidecar* const read_sidecar = save_read->sidecar ? &*save_read->sidecar : nullptr;
    GameIdentity loaded_game = game_identity(save_read->save, read_sidecar);
    const GameProgress loaded_progress = game_progress(save_read->save, read_sidecar);
    // A game of a campaign: Classic knows none, and damaged parts are told before the running game is given up (#620).
    std::shared_ptr<const CampaignGame> campaign;
    if (save_read->sidecar) {
        auto read = read_campaign_game(session, *save_read->sidecar, save_read->save);
        if (!read) {
            const bool newer = written_by_newer(*save_read->sidecar);
            OPENMOO2_LOG_WARN("app", "{}: {} (written by version {})", log::path_str(load_path), read.error(),
                              save_read->sidecar->remake_version);
            return Unexpected<std::string>{newer ? newer_save_text(session, load_path)
                                                 : damaged_save_text(session, load_path)};
        }
        campaign = std::move(*read);
        if (campaign && session.program_is_classic()) {
            OPENMOO2_LOG_WARN("app", "{}: refused, Classic plays no campaign", options.load);
            return Unexpected<std::string>{
                session.language == Language::german
                    ? "Dieses Spiel gehört zu einer Kampagne. Classic kennt keine: Es lässt sich nur im Remake laden."
                    : "This game belongs to a campaign. Classic has none: it can only be loaded in the Remake."};
        }
        // From here on the session holds it.
        save_read->sidecar->campaign_run.clear();
        save_read->sidecar->campaign_map.clear();
        save_read->sidecar->campaign_briefing.clear();
        save_read->sidecar->campaign_more.clear();
        save_read->sidecar->campaign_pick.clear();
        save_read->sidecar->campaign_files.clear();
    }
    // The scripts of its mods (#2801). Classic has none, as it has no numbers of mods.
    if (session.program_is_classic() && save_read->sidecar &&
        (!save_read->sidecar->mod_scripts.empty() || !save_read->sidecar->mod_files.empty())) {
        OPENMOO2_LOG_WARN("app", "{}: refused, Classic plays no game with the scripts of mods", options.load);
        return Unexpected<std::string>{
            session.language == Language::german
                ? "Dieses Spiel wurde mit Skripten von Mods begonnen. Classic kennt keine Mods: Es lässt sich nur im "
                  "Remake laden."
                : "This game was begun with scripts of mods. Classic has no mods: it can only be loaded in the "
                  "Remake."};
    }
    LoadedModScripts mod_scripts;
    if (save_read->sidecar) {
        mod_scripts = take_mod_scripts(session, *save_read->sidecar);
    }
    for (const std::string& warning : save_read->warnings) {
        OPENMOO2_LOG_WARN("app", "{}", warning);
    }
    if (!save_read->remake) {
        // Fix-ups the original applies when it loads one of its saves.
        save::apply_load_fixups(save_read->save);
    }
    // The mode the program runs in (set by the caller from the command line). An original save plays on in Classic;
    // Remake mode imports it into the Remake format (#203, open-decisions A6).
    const bool import_run = session.program_is_remake() && !save_read->remake;
    // The community 1.50 line changed the file layout from 1.50.25 on (a different size is the one sign the bytes give,
    // docs/re/community-patches.md); reading such a file as the 1.31 layout would misread the whole game. Neither
    // format could keep its game, so Classic refuses it too (#993).
    if (const std::uint64_t size = save_read->save.file_size();
        !save_read->remake && !save::give_standard_size(save_read->save)) {
        std::string text = other_size_text(session, load_path, size);
        OPENMOO2_LOG_WARN("app", "{}", text);
        return Unexpected<std::string>{std::move(text)};
    }
    bool offer_rules = false;
    // Whatever counts by the rules of the Remake: also one of its games that was exported and that Classic loads.
    if (!save_read->remake && (import_run || save_read->mode() == save::SidecarMode::modern)) {
        save::drop_false_wide_marks(save_read->save);
    }
    if (import_run) {
        // The sidecar of an original save (Classic options or an export of a Remake game) carries over; without one
        // the game keeps the 1.31 rules and the rule choice is offered once (A6).
        if (!save_read->sidecar) {
            save_read->sidecar = save::Sidecar{};
            offer_rules = true;
            OPENMOO2_LOG_INFO("app", "{}: original save imported into the Remake format with the 1.31 rules",
                              options.load);
        }
        // What the Remake always did goes on in it too; a game of the Remake has been read that way already (#1030).
        if (save_read->sidecar->mode != save::SidecarMode::modern) {
            std::vector<std::string> switches =
                sim::imported_options(sim::rule_option_registry(), save_read->sidecar->options);
            // A Classic game did not have these: the player sees them and may take them away (#1813).
            const bool added = std::ranges::any_of(switches, [&](const std::string& id) {
                return std::ranges::find(save_read->sidecar->options, id) == save_read->sidecar->options.end();
            });
            if (!offer_rules && added) {
                offer_rules = true;
                switches_added = true;
                if (rules_notice[0].empty()) {
                    rules_notice = {
                        "This game comes from Classic, and the bug fixes the Remake always had are now on in it: you "
                        "can switch them off here.",
                        "Dieses Spiel kommt aus Classic, und die Korrekturen, die das Remake schon immer hatte, sind "
                        "jetzt darin an: Hier kannst du sie ausschalten."};
                }
            }
            // It was played the original's way and goes on so.
            switches.emplace_back(sim::kOriginalWays);
            save_read->sidecar->options = std::move(switches);
        }
        save_read->sidecar->mode = save::SidecarMode::modern;
    }
    OPENMOO2_LOG_DEBUG("app", "{}: {} save read, imported={}, sidecar={}, mode={}",
                       log::path_str(content::from_utf8(options.load)), save_read->remake ? "Remake" : "original",
                       import_run, save_read->sidecar.has_value(), static_cast<int>(save_read->mode()));
    // Everything that can be wrong with the file is asked before the running game is given up (#578).
    // What may name nobody just as well is put right first (#1386). The recording ends with the game as the file has
    // it; what is put right then stands in it as a change.
    auto as_read = std::make_shared<const save::SaveFile>(save_read->save);
    const std::size_t links = save::mend_links(save_read->save, save_read->mode() == save::SidecarMode::classic);
    if (links != 0) {
        OPENMOO2_LOG_WARN("app", "{}: {} numbers of the save led nowhere and were put right", log::path_str(load_path),
                          links);
    }
    if (const int back = save::recount_invaders_home(*save_read); back != 0) {
        OPENMOO2_LOG_INFO("app", "{}: {} invader ships that had left the map are home again (#1766)",
                          log::path_str(load_path), back);
    }
    // The turn uses these numbers as places in its tables (#689, #714): none may lead out of them.
    if (const auto broken = save::broken_link(save_read->save)) {
        std::string text = broken_link_text(session, load_path, *broken);
        OPENMOO2_LOG_WARN("app", "{}", text);
        return Unexpected<std::string>{std::move(text)};
    }
    if (!crowded.empty() || !mended.empty()) {
        if (const std::string error = calculate_mended(session, *save_read, crowded, mended, options.load);
            !error.empty()) {
            OPENMOO2_LOG_WARN("app", "{}", error);
            return Unexpected<std::string>{damaged_save_text(session, load_path)};
        }
        as_read = std::make_shared<const save::SaveFile>(save_read->save);  // no recording ends like this
    }
    // The recording belongs to the file as it was read, before anything below touches the copy in memory.
    auto save = std::make_shared<save::SaveFile>(std::move(save_read->save));
    // The original's list does this to every game it opens; in the Remake only a network game needs it.
    if (const save::GameMode played = save::game_mode(*save);
        options.at_one_computer &&
        (session.program_is_classic() || played == save::GameMode::network || played == save::GameMode::modem)) {
        save::to_one_computer(*save);
        OPENMOO2_LOG_INFO("app", "{}: game of kind {} goes on with all its people at one computer",
                          log::path_str(load_path), static_cast<int>(played));
    }
    // Settlers find the planets above number 255 (#1789). A turn that waits runs again in the tables it began with; the
    // next load gives them.
    if (save_read->mode() == save::SidecarMode::modern && save_read->sidecar->turn.empty()) {
        (void)save::give_planets_room(*save);
    }
    // A game of the Remake that began with a zoomed save of the original may still have that view.
    save::show_whole_galaxy(*save);
    auto state = save::to_game_state(*save, options.load);
    if (!state) {
        return damaged(state.error());
    }
    auto block = save::read_galaxy_block(*save, options.load);
    if (!block) {
        return damaged(block.error());
    }
    // The data folder: --data, else the imported one.
    std::filesystem::path dir;
    if (!options.data_dir.empty()) {
        dir = content::from_utf8(options.data_dir);
    } else {
        try {
            dir = data_folder(options);
        } catch (const content::ImportError& e) {
            return Unexpected<std::string>{std::format("no data folder: {} (give one with --data)", e.what())};
        }
    }
    session.forget_game();
    if (save_read->settings_lost || numbers_lost || switches_added ||
        (saved_rules.answer == RulesAnswer::tell && session.rules_told.insert(saved_rules.once).second)) {
        session.rules_notice = std::move(rules_notice);
    }
    if (loaded_content) {
        remember_own_file(session, load_path, *loaded_content, std::move(loaded_game), loaded_progress);
        loaded_content.reset();  // many megabytes in a long game
        session.own_files->loaded_from = load_path;
    }
    if (std::error_code there; std::filesystem::exists(load_path, there)) {
        session.own_files->loaded_at = written_at(load_path);  // another way may stand in the slots (kept-games.md)
    }
    if (remake_run) {  // Classic has the lines in its log
        session.surplus_gone = std::move(crowded);
    }
    session.campaign = std::move(campaign);
    if (session.campaign && session.campaign->script.ended_now) {
        const auto left_out = script_left_out_text();
        for (std::size_t i = 0; i < session.rules_notice.size(); ++i) {
            session.rules_notice[i] += (session.rules_notice[i].empty() ? "" : "\n\n") + left_out[i];
        }
    }
    session.mod_scripts = std::move(mod_scripts.scripts);
    for (std::size_t i = 0; i < session.rules_notice.size() && !mod_scripts.told[i].empty(); ++i) {
        session.rules_notice[i] += (session.rules_notice[i].empty() ? "" : "\n\n") + mod_scripts.told[i];
    }
    session.rules_choice_pending = offer_rules;
    // No trusted sidecar = a Classic game, whatever the presentation mode (ADR 0007), except an import above.
    session.game_mode = save_read->mode();
    session.recount_owed = save::recount_owed(*save_read);
    // Only a save of the Remake says it, or its recording.
    session.names_in = save_read->remake && save_read->sidecar
                           ? names_in_save(*save_read->sidecar, save_read->remake->origin,
                                           session.campaign ? &session.campaign->run : nullptr)
                           : std::optional<DataLanguage>{};
    session.names_unknown = !session.names_in;
    session.sidecar = std::move(save_read->sidecar);
    session.journal = session.sidecar ? session.sidecar->journal : std::vector<std::string>{};
    // A game from an original save, or a Remake save of before the log, starts with an empty log (#293).
    session.log = session.sidecar ? MessageLog::from_lines(session.sidecar->message_log,
                                                           message_limit(session, session.sidecar->message_log.size()))
                                  : MessageLog{message_limit(session, 0)};
    restore_build_waits(session);
    restore_scouts(session);
    restore_empire_records(session);
    if (session.sidecar && !session.sidecar->windows.empty()) {
        session.loaded_windows = parse_waiting_windows(session.sidecar->windows);
    }
    restore_map_notes(session);
    // fix.invaders.tables_in_save: the game goes on with the tables it was saved with (none saved = the rule values).
    // Without the option the tables stay in the program's memory over a load, as in the original.
    if (invader_tables_saved(session)) {
        session.invader_prices = parse_invader_prices(session.sidecar->invader_prices);
    }
    if (save_read->remake) {
        session.origin = save_read->remake->origin;
        session.origin_sha256 = save_read->remake->origin_sha256;
    } else {
        session.origin = std::string{save::kOriginOriginal131};
        session.origin_sha256 = save_read->file_sha256;
    }
    // Loading from inside a game keeps the open data: the music and sounds play from the same files.
    if (!session.files || session.files->dir() != dir || !session.files->error().empty()) {
        session.assets.reset();
        session.files = open_data_files(session, dir);
        if (!session.files->error().empty()) {
            return Unexpected<std::string>{session.files->error()};
        }
        session.start_edition_check(dir);
    }
    if (!session.assets) {
        open_assets(session);
    }
    if (session.sidecar && save::game_mode(*save) == save::GameMode::hotseat) {
        save::read_before_orders(*save, session.sidecar->before_orders);
        if (!session.sidecar->before_orders.empty()) {  // a recording can begin with this game (#1993)
            auto noted = std::make_shared<save::SaveFile>(*as_read);
            save::read_before_orders(*noted, session.sidecar->before_orders, false);  // told above
            as_read = std::move(noted);
        }
    }
    const auto names_read = session.names_in;
    turn_loaded_game(session, *save);
    // As the original does it, in both modes: every place that shows a leader reads the title from the game.
    if (const auto pool = content::load_leader_pool(*session.files, session.assets->language()); !pool) {
        OPENMOO2_LOG_WARN("app", "{}: the leaders keep the titles of the save: {}", options.load, pool.error());
    } else if (const std::size_t n = save::set_leader_titles(*save, *pool); n != 0) {
        OPENMOO2_LOG_INFO("app", "{}: {} leader titles taken from the data's language {}", options.load, n,
                          session.assets->language());
    }
    // as_read is in place only while the replay loads its recording; then the adjusted copy stays.
    session.in_game = true;
    session.save = save;
    session.save_name = options.load;
    session.viewer = state->current_player;
    session.save = as_read;
    const auto names_now = std::exchange(session.names_in, names_read);
    session.replay.load(session, session.sidecar ? std::span<const std::uint8_t>{session.sidecar->replay}
                                                 : std::span<const std::uint8_t>{});
    if (session.sidecar) {
        session.sidecar->replay = {};  // the recorder has it now
    }
    session.save = save;
    const bool unheard = std::ranges::any_of(session.loaded_windows, &WaitingWindows::unheard);
    note_news(session, hotseat_game(session) || unheard);
    if (session.sidecar) {
        restore_saved_seats(session, session.sidecar->net_seats);
    }
    if (unheard) {
        call_him_first(session);
    }
    if (session.net_game) {
        session.net_game->game_changed();  // before anything asks who sits where
    }
    forget_lost_waits(session, nullptr);  // a save from before #2073 may hold plans of lost colonies
    forget_lost_scouts(session);
    session.names_in = names_now;
    if (const auto width = save::fleet_panel_width(*save)) {
        *session.panel_width = *width;  // the first panel stands by the last one before the save (#1758)
    }
    restore_seat_logs(session);  // a hot seat: the log of every human
    if (!session.sidecar || session.sidecar->turn.empty()) {
        forget_battle_lines(session);  // saved in a turn that is not in the save: its battles have not happened
    }
    tell_replay_too_large(session);  // going on with a recording can add a whole game to it
    restore_person_numbers(session);
    note_known_fleets(session);  // the first turn after a load must not take known fleets for new ones
    OPENMOO2_LOG_INFO("app", "{}: game of player {} loaded, hot seat={}",
                      log::path_str(content::from_utf8(options.load)), session.viewer, hotseat_game(session));
    if (session.sidecar && !session.sidecar->turn.empty()) {
        // Saved in the middle of a turn (#439): the turn runs again up to that place and goes on from there.
        auto turn = parse_turn_record(session.sidecar->turn);
        session.sidecar->turn.clear();
        session.turn = std::make_shared<TurnRecord>();
        if (turn) {
            *session.turn = std::move(*turn);
            session.council_winner = session.turn->council_winner;
            session.invader_prices = session.turn->invader_prices;
        } else {
            OPENMOO2_LOG_WARN("app", "{}: {}", log::path_str(content::from_utf8(options.load)), turn.error());
            session.turn->again = session.turn->broken = true;
        }
        OPENMOO2_LOG_INFO("app", "the game was saved in the middle of a turn: {} answers and battles are played again",
                          session.turn->steps.size());
    }
    take_over_settings(session);
    if (options.into_room) {
        remember_loaded_state(session, load_path);
        return open_net_room(session, options.load);
    }
    if (others_missing(session)) {  // S204: asked before anything of the game is seen, also its waiting turn
        remember_loaded_state(session, load_path);
        if (options.net_port != 0) {
            return hand_over_screen(session, -1);  // the game is opened for them at once (NetStart)
        }
        return alone_console(session, [&session, load_path, name = options.load] {
            auto shown = show_loaded_game(session, load_path, name);
            if (!shown) {
                return cannot_open(session, shown.error());
            }
            // The game was out of the session until now, so open_galaxy_map() has not asked about its scripts.
            return ui::Transition::restart(
                behind_mod_question(session, behind_script_question(session, std::move(*shown))));
        });
    }
    return show_loaded_game(session, load_path, options.load);
}

// The first screen of the game that has just been loaded into the session.
static Expected<std::unique_ptr<ui::Screen>, std::string> show_loaded_game(Session& session,
                                                                           const std::filesystem::path& load_path,
                                                                           const std::string& name) {
    if (session.turn) {
        remember_loaded_state(session, load_path);  // left before the turn has run again, nothing is written (#1118)
        return turn_screen(session, name);
    }
    // Somebody whose empire fell in Classic is still to be told, also when one person is left of several.
    const bool to_tell = session.program_is_remake() &&
                         std::ranges::any_of(session.loaded_windows, [](const auto& w) { return !w.fallen.empty(); });
    if (played_by_seats(session) || to_tell) {
        remember_loaded_state(session, load_path);  // who only looks and leaves writes nothing (#1451)
        return open_next_player(session, name);
    }
    restore_waiting_windows(session);
    tell_kept_news(session, static_cast<std::uint16_t>(session.viewer));
    auto map = build_galaxy_map(session, name);
    if (map) {
        arm_loaded_reports(session, **map);
        arm_campaign_end(session, **map);
        remember_loaded_state(session, load_path);
    }
    return map;
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_galaxy_map(const Options& options, Session& session) {
    auto first = open_saved_game(options, session);
    return first ? Expected<std::unique_ptr<ui::Screen>, std::string>{behind_mod_question(
                       session, behind_script_question(session, std::move(*first)))}
                 : std::move(first);
}

// The new map takes the place of the first screen of the load, which may have been a question: it comes back.
Expected<std::unique_ptr<ui::Screen>, std::string> map_behind_orders(const Options& options, Session& session) {
    auto map = build_galaxy_map(session, options.load);
    if (!map) {
        return map;
    }
    if (options.turns > 0) {
        arm_research_prompt(session, **map);
    } else {
        arm_loaded_reports(session, **map);
    }
    arm_campaign_end(session, **map);
    return behind_mod_question(session, behind_script_question(session, std::move(*map)));
}

// The viewer's view of the loaded save; nullopt without one.
std::optional<sim::GalaxyView> session_galaxy_view(const Session& session) {
    if (!session.save) {
        return std::nullopt;
    }
    ++session.views_built;
    std::optional<save::SaveFile> held;
    auto state = save::to_game_state(save::with_held_turns(*session.save, session.viewer, held), session.save_name);
    if (!state) {
        return std::nullopt;
    }
    return sim::galaxy_view(*state, session.viewer, session_view_options(session));
}

namespace {
void refresh_map(Session& session, ui::GalaxyMapScreen& map);
ui::GalaxyMapScreen::ValuesSource map_values_source(Session& session);
ui::Transition open_fleet_panel(Session& session, const std::string& name, ui::GalaxyMapScreen& map, std::size_t icon,
                                render::Point anchor);
ui::Transition star_popup(Session& session, std::size_t star, render::Point origin, ui::PopupOptions options);
ui::Transition press_war_button(Session& session, const std::string& name, ui::GalaxyMapScreen& map,
                                render::Point anchor, ui::FleetPanel& panel, ui::PanelButton button,
                                const std::shared_ptr<ShownFleet>& shown);
ui::Transition settle_from_panel(Session& session, const std::string& name, ui::GalaxyMapScreen& map,
                                 render::Point anchor, render::Point place, bool outpost,
                                 const std::vector<std::uint16_t>& fleet);
// The windows that wait after a turn, from the map's next tick on.
void arm_turn_windows(Session& session, ui::GalaxyMapScreen& map);
}  // namespace

// Where the 640x480 frame goes, and where the box and its growing frame start inside it.
// `side`: as if the box stood on this side of the star or fleet; none = where it opens.
static ui::MapBoxPlace map_popup_place(const ui::GalaxyMapScreen& map, render::Point at,
                                       std::optional<render::Point> icon = std::nullopt,
                                       std::optional<ui::MapBoxSide> side = std::nullopt) noexcept {
    const ui::BoxScale& boxes = map.box_scale();  // a box may have larger dots than the map (#454)
    at = boxes.to_box(at);
    const render::Point shift =
        side ? ui::map_frame_shift(boxes.picture, at, *side) : ui::map_frame_shift(boxes.picture, at);
    const auto inside = [&](render::Point p) {
        return render::Point{p.x - ui::frame_left(boxes.picture.w, shift.x),
                             p.y - ui::frame_top(boxes.picture.h, shift.y)};
    };
    const render::Point from = icon ? boxes.to_box(render::Point{icon->x + 3, icon->y + 3}) : at;
    return {shift, inside(at), inside(from)};
}

// CODEX: the first page of the encyclopedia over the screen it is pressed on.
static ui::Transition press_codex(Session& session) {
    auto book = open_encyclopedia(session, 0);
    return book ? ui::Transition::push(std::move(*book)) : cannot_open(session, book.error());
}
// A right click on such a button: its own help box.
static ui::Transition explain_button(Session& session, ui::BarButtonHelp help) {
    auto metal = ui::load_metal_art(*session.assets);
    if (!metal) {
        return cannot_open(session, metal.error());
    }
    return ui::Transition::push(
        std::make_unique<ui::HelpBoxScreen>((*metal)->help, std::move(help.title), std::move(help.text)));
}

// Remake (#1892): DESIGN and CODEX in the bar of the map, on windows from 16:9 on.
static void install_bar_buttons(Session& session, ui::GalaxyMapScreen& map) {
    map.set_bar_buttons(
        {.shown = [&session] { return session.comforts.map_buttons && session.comforts.encyclopedia; },
         .codex = [&session] { return press_codex(session); },
         .explain = [&session](ui::BarButton button) -> ui::Transition {
             const auto state = save::to_turn_state(*session.save, session.save_name);
             return explain_button(
                 session, ui::bar_button_help(
                              button, key_of_action(ui::bar_button_action(button), session.keys, session.language),
                              session.language, !state || state->options.tactical_combat_off == 0));
         }});
}

// The galaxy map of the loaded save with all its handlers: what each button of the map opens.
Expected<std::unique_ptr<ui::Screen>, std::string> build_galaxy_map(Session& session, const std::string& name) {
    if (!session.save || !session.assets) {
        return Unexpected<std::string>{"galaxy map: no save or data is loaded"};
    }
    const auto save = session.save;
    auto state = map_game_state(session, *save, name);
    if (!state) {
        return Unexpected<std::string>{state.error().message};
    }
    auto block = save::read_galaxy_block(*save, name);
    if (!block) {
        return Unexpected<std::string>{block.error().message};
    }
    const std::uint16_t scale = block->whole_galaxy_scale;
    sim::GalaxyView view = sim::galaxy_view(*state, state->current_player, map_view_options(session));
    auto art = ui::load_galaxy_map_art(*session.assets, view);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    OPENMOO2_LOG_DEBUG("app", "galaxy map built ({}): stardate {}.{}, {} stars, {} nebulae, galaxy {}x{}, map scale {}",
                       name, state->stardate_x10 / 10, state->stardate_x10 % 10, view.stars.size(), view.nebulae.size(),
                       view.width, view.height, scale);
    session.viewer = state->current_player;
    sim::MapOverlayView overlay_data = sim::map_overlay_view(*state, view);
    auto map = std::make_unique<ui::GalaxyMapScreen>(
        std::move(view), ui::MapViewport::whole_galaxy(scale, block->zoom_cap), std::move(*art));
    // Overlays, lines, zoom (Remake: camera; Classic: the original's zoom and keys).
    map->set_overlays(&session.overlays, std::move(overlay_data));
    map->set_relocation_lines(&session.options.relocation_lines);
    if (session.program_is_remake()) {
        map->set_seamless(&session.comforts.seamless_zoom);  // #600, off at first
        map->set_depth(&session.comforts.map_depth);         // #1005
        map->set_camera(&session.map_camera);                // zoom and scroll (docs/design/widescreen.md)
        map->set_light(&session.map_light, capital_star(session));
    } else {
        map->set_zoom(&session.map_zoom);
        map->set_original_keys(original_map_keys(session));
    }
    map->set_values_source(map_values_source(session));
    decorate_map(session, *map);
    // A click on a star opens its system popup; the popup opens the colony screen of an own colony (as the original:
    // star, star system popup, own planet). The session outlives every screen of the stack.
    map->set_star_handler([&session, galaxy = map.get()](std::size_t star, render::Point at) -> ui::Transition {
        if (auto colony = open_colony_at_once(session, star)) {
            return std::move(*colony);
        }
        const ui::MapBoxPlace place = map_popup_place(*galaxy, at);
        ui::Transition t = star_popup(session, star, ui::popup_origin(place.anchor), {});
        if (t.next) {
            t.next->set_frame_shift(place.shift.x, place.shift.y);
        }
        if (auto* box = dynamic_cast<ui::StarSystemPopup*>(t.next.get())) {
            if (session.program_is_classic()) {
                box->open_like_original(session.star_box_corner, galaxy->pointer());
                galaxy->leave_colours([box](formats::Vga6Palette& p) { ui::popup_planet_colours(box->art(), p); });
            } else {
                box->follow_map(*galaxy, [galaxy, star](auto side) -> std::optional<ui::MapBoxPlace> {
                    if (star >= galaxy->view().stars.size()) {
                        return std::nullopt;
                    }
                    const auto& s = galaxy->view().stars[star];
                    return map_popup_place(*galaxy, galaxy->viewport().to_screen(s.x, s.y), std::nullopt, side);
                });
            }
            box->set_map_hooks(
                {.pass =
                     [&session, galaxy, star](const ui::InputEvent& event) {
                         keep_turn_box(session, *galaxy, event, {.number = static_cast<std::uint16_t>(star)});
                         return galaxy->pass_for(event);
                     },
                 .open_fleet = [galaxy, star](std::uint8_t owner) -> ui::Transition {
                     const auto icon = sim::fleet_at_star(galaxy->view(), star, owner);
                     return icon ? galaxy->open_fleet(*icon) : ui::Transition::stay();
                 },
                 .reopen =
                     [&session, galaxy, star] {
                         refresh_map(session, *galaxy);
                         ui::Transition again = box_at_once(galaxy->open_star(star));
                         return again.next ? ui::Transition::replace(std::move(again.next)) : ui::Transition::pop();
                     },
                 .star = star,
                 .long_bar = [galaxy] { return galaxy->long_bar(); },
                 .movable = session.program_is_classic()});
        }
        const render::Point box = ui::popup_origin(place.anchor);
        return grow_open(session, place.from, {box.x, box.y, ui::kPopupSize.w, ui::kPopupSize.h}, std::move(t),
                         place.shift);
    });
    // A click on a fleet icon opens the fleet panel.
    map->set_fleet_handler([&session, name](ui::GalaxyMapScreen& galaxy, std::size_t icon, render::Point anchor) {
        const auto at = galaxy.icon_position(icon);  // before the panel: it can count the fleets anew (#1082)
        ui::Transition panel = open_fleet_panel(session, name, galaxy, icon, anchor);
        // The panel grows out of the icon.
        const auto* opened = dynamic_cast<const ui::FleetPanel*>(panel.next.get());
        if (!at || opened == nullptr) {
            return panel;
        }
        const render::Rect box = opened->layout().box;
        const ui::MapBoxPlace place = map_popup_place(galaxy, anchor, at);
        return grow_open(session, place.from, box, std::move(panel), place.shift);
    });
    if (session.game_menu) {
        map->set_game_handler([&session] { return session.game_menu(); }, session.program_is_remake());
    }
    map->set_colonies_handler([&session]() -> ui::Transition {
        auto list = open_colonies_list(session);
        if (!list) {
            return cannot_open(session, list.error());
        }
        return ui::Transition::push(std::move(*list));
    });
    // A click on the research readout of the right panel opens the research box.
    map->set_research_handler([&session]() -> ui::Transition {
        auto box = open_research_screen(session);
        if (!box) {
            return cannot_open(session, box.error());
        }
        return ui::Transition::push(std::move(*box));
    });
    // The other pictures of the right panel: tax rate, command summary, freighters, help (#243).
    install_map_boxes(session, *map, [&session] { return play_rules(session); });
    // The PLANETS button opens the planets list.
    map->set_planets_handler([&session]() -> ui::Transition {
        auto list = open_planets_list(session);
        if (!list) {
            return cannot_open(session, list.error());
        }
        return ui::Transition::push(std::move(*list));
    });
    // The LEADERS button opens the leaders screen, on the star of the open box when the viewer has a colony there.
    map->set_leaders_handler([&session, shown = map.get()]() -> ui::Transition {
        const std::optional<std::size_t> box = shown->box_star();
        auto screen = open_leaders_screen(session, box && has_own_colony(session, *box)
                                                       ? std::optional{static_cast<std::int16_t>(*box)}
                                                       : std::nullopt);
        if (!screen) {
            return cannot_open(session, screen.error());
        }
        return ui::Transition::push(std::move(*screen));
    });
    // The RACES button opens the diplomacy screen.
    map->set_diplomacy_handler([&session]() -> ui::Transition {
        auto screen = open_diplomacy_screen(session);
        if (!screen) {
            return cannot_open(session, screen.error());
        }
        return ui::Transition::push(std::move(*screen));
    });
    // The INFO button opens the information screen.
    map->set_info_handler([&session]() -> ui::Transition {
        auto screen = open_info_screen(session);
        if (!screen) {
            return cannot_open(session, screen.error());
        }
        return ui::Transition::push(std::move(*screen));
    });
    // Orders given on another screen show on the map as soon as it is back.
    map->set_refresh([&session, seen = session.revision](ui::GalaxyMapScreen& self) mutable {
        session.right_button = true;  // the map is in front; one behind a box of the turn does not come here
        if (std::exchange(seen, session.revision) != session.revision) {
            refresh_map(session, self);
            if (!self.has_start_prompt()) {
                close_answered_reports(session);
            }
        }
        if (!self.has_start_prompt()) {
            session.turn_box.reset();  // the player is back on the map without a turn end
        }
    });
    // The FLEETS button opens the fleets screen.
    map->set_fleets_handler([&session]() -> ui::Transition {
        auto screen = open_fleets_screen(session);
        if (!screen) {
            return cannot_open(session, screen.error());
        }
        return ui::Transition::push(std::move(*screen));
    });
    // Remake: the D key opens the ship design screen; the original has only the DESIGN button of the build screen
    // (docs/re/ship-design-screen.md "Opening").
    if (session.program_is_remake()) {
        map->set_design_handler([&session]() -> ui::Transition {
            auto screen = open_ship_design_screen(session);
            if (!screen) {
                return cannot_open(session, screen.error());
            }
            return ui::Transition::push(std::move(*screen));
        });
        install_bar_buttons(session, *map);
    }
    // The TURN button ends the turn and shows the map of the new state in place of this one. The turn pauses for the
    // human's battles (turn_run.hpp, #187) and for the galactic council (#481); a game end opens the end-of-game
    // screens (#207). Hot seat: the button ends this player's seat.
    const auto run_turn = [&session, name]() -> ui::Transition {
        // At another computer always the seat, also when he is the last person of the game: the turn does not run here.
        return session.door || played_by_seats(session) ? end_seat(session, name) : turn_button(session, name);
    };
    // The vote byte of a player is 0xFF unless they surrendered.
    const auto surrendered = [&session] {
        return session.save && session.viewer < session.save->player_count &&
               session.save->players[session.viewer].raw[save::kPlayerCouncilVoteOffset] != 0xFF;
    };
    map->set_turn_demand(surrendered);
    map->set_turn_handler([&session, name, run_turn, surrendered, self = map.get()]() -> ui::Transition {
        if (session.turn && session.turn->kept) {
            return turn_button(session, name);  // the turn of a save that waited for a file; everybody was done
        }
        if (self->has_start_prompt()) {
            // Keys and clicks made while a turn is worked out come all at once, before the new map has had its first
            // tick: the next window of that turn comes first, or nobody would ever see it.
            OPENMOO2_LOG_DEBUG("app", "TURN is not taken: a window of the last turn is about to open");
            return ui::Transition::stay();
        }
        if (session.game_end) {
            // The end of the game could not be shown (#1146): no further turn, it comes as soon as it can.
            session.data_notice.clear();
            look_for_missing_file(session);
            const bool fades = end_begins_with_fade(session);
            auto flow = open_end_of_game(session, session.main_menu);
            if (!flow) {
                OPENMOO2_LOG_ERROR("app", "{}", flow.error());  // the player is told (hold_end)
                return ui::Transition::stay();
            }
            return ui::Transition::replace(std::move(*flow)).fading(fades, false);
        }
        if (session.windows_held && session.door && session.door->lost()) {
            return sit_down_again(session, name);
        }
        if (session.windows_held) {
            // A window after the last turn could not be shown for want of a file (#541): it comes first.
            session.windows_held = false;
            session.data_notice.clear();
            session.idle_colony_shown.reset();  // an answer that was not carried out is asked for again
            look_for_missing_file(session);
            if (session.map_owed) {
                // This is still the map of the turn before, because the new one could not be shown. It may have taken
                // over the new game meanwhile, so its date tells nothing.
                auto fresh = build_galaxy_map(session, name);
                auto* galaxy = fresh ? dynamic_cast<ui::GalaxyMapScreen*>(fresh->get()) : nullptr;
                if (galaxy == nullptr) {
                    tell_no_map(session, fresh ? "no map" : fresh.error(), true, true);
                    session.windows_held = true;
                    return ui::Transition::stay();
                }
                session.map_owed = false;
                arm_turn_windows(session, *galaxy);
                hide_lines_behind_windows(session, *galaxy);
                arm_campaign_end(session, *galaxy);  // the map of a campaign has ended: its result comes first
                session.window_rests = session.turn_rests = true;  // as after the turn itself (#1504)
                return ui::Transition::replace(std::move(*fresh));
            }
            arm_turn_windows(session, *self);
            return ui::Transition::stay();
        }
        if (question_waits(session)) {
            // Somebody still waits for the player's answer (#2101): he speaks once more, and the turn does not end.
            OPENMOO2_LOG_DEBUG("app", "TURN waits: a question of the campaign has no answer yet");
            ask_again(session);
            arm_turn_windows(session, *self);
            return ui::Transition::stay();
        }
        if (answer_taken_back(session)) {
            // The player took back an answer he gave after the last turn: he is asked again, as he was then (#1229).
            OPENMOO2_LOG_DEBUG("app", "TURN waits: an answer after the last turn was taken back");
            session.idle_colony_shown.reset();  // his colony has been shown once already
            arm_turn_windows(session, *self);
            return ui::Transition::stay();
        }
        if (auto question = surrendered() ? std::nullopt : ask_before_turn(session, *self)) {
            return std::move(*question);
        }
        return run_turn();
    });
    return std::unique_ptr<ui::Screen>{std::move(map)};
}

// The cells of the nebula pictures of a game's nebulae, which the trip planner needs.
Expected<std::vector<sim::MovementNebula>, std::string> load_movement_nebulae(
    content::DataFiles& files, std::span<const save::NebulaRecord> nebulae, bool true_place) {
    const std::size_t start = true_place ? 0x14 : 0x10;
    std::vector<sim::MovementNebula> out;
    for (const save::NebulaRecord& n : nebulae) {
        if (n.kind >= sim::kNebulaKinds) {
            return Unexpected<std::string>{
                std::format("nebula {}: kind {} is not one of 0 to {}", out.size(), n.kind, sim::kNebulaKinds - 1)};
        }
        // The smallest picture of the kind (3 map units per cell): width and height at +0, then the cells.
        const std::size_t entry = 9 + 4 * static_cast<std::size_t>(n.kind);
        auto bytes = files.entry("STARBG.LBX", entry);
        if (!bytes) {
            return Unexpected<std::string>{std::format("nebula picture: {}", bytes.error())};
        }
        const std::span<const std::uint8_t> b = *bytes;
        if (b.size() < 0x10) {
            return Unexpected<std::string>{
                std::format("STARBG.LBX entry {} has {} bytes, a picture needs 16 for its header", entry, b.size())};
        }
        const int w = b[0] | (b[1] << 8);
        const int h = b[2] | (b[3] << 8);
        const std::size_t cells = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
        if (b.size() < start + cells) {
            return Unexpected<std::string>{
                std::format("STARBG.LBX entry {}: {}x{} cells need {} bytes, the entry has {}", entry, w, h,
                            start + cells, b.size())};
        }
        sim::MovementNebula m;
        m.x = n.x;
        m.y = n.y;
        m.w = w;
        m.h = h;
        const auto first = b.begin() + static_cast<std::ptrdiff_t>(start);
        m.cells.assign(first, first + static_cast<std::ptrdiff_t>(cells));
        out.push_back(std::move(m));
    }
    return out;
}

// Is the game over after this turn, why, which ending plays and whose score counts. The effects of the council's check
// are read and dropped; state.players is unchanged.
GameEnd check_game_end(sim::TurnState& state, const sim::TurnRules& rules) {
    sim::CouncilState& co = state.council;
    co.num_players = state.num_players;
    co.mode = state.game_mode;
    co.effects.clear();
    // The council port works on its own copy of the player table: lend it ours for the checks.
    std::swap(co.players, state.players);
    const bool no_human = sim::Council(co, rules.council).humans_alive() < 1;
    const bool over = sim::Council(co, rules.council).end_check();
    std::swap(co.players, state.players);
    GameEnd end;
    end.over = over;
    for (const sim::CouncilEffect& e : co.effects) {
        switch (e.kind) {
            case sim::CouncilEffectKind::loser_clip:
                end.reason = no_human ? "no human empire is left" : "another empire won";
                end.ending = no_human ? ui::EndingCase::no_human_left : ui::EndingCase::council_won_by_other;
                break;
            case sim::CouncilEffectKind::win_clip:
                end.reason = "at most one empire is left";
                end.ending = ui::EndingCase::last_player_standing;
                break;
            case sim::CouncilEffectKind::antares_clips:
                end.reason = "an empire took the last enemy's home star";
                end.ending = ui::EndingCase::antaran_homeworld;
                break;
            case sim::CouncilEffectKind::score: {
                const int who = e.v.empty() ? -1 : e.v.front();
                if (end.score_empire < 0) {
                    end.score_empire = who;
                }
                if (who >= 0) {
                    end.score_empires.push_back(who);
                }
                break;
            }
            default:
                break;
        }
    }
    if (over && end.reason.empty()) {
        end.reason = "the council ruling is accepted";
        // The accepted ruling: the winner's clips play at the answer, the other empires get the loser clip at the next
        // turn end (docs/re/videos.md "Endings").
        end.ending =
            co.winner == co.current ? ui::EndingCase::council_won_by_self : ui::EndingCase::council_won_by_other;
    }
    co.effects.clear();
    return end;
}

void apply_settings(Session& session, const ComfortSettings& effective) {
    session.options = effective.game;
    session.overlays = effective.overlays;
    session.comforts = effective.comforts;
    session.last_rules_classic = effective.last_rules_classic;
    session.last_rules_remake = effective.last_rules_remake;
    session.own_rules = effective.own_rules;
    session.moved_settings = effective.moved_settings;
    session.mods = effective.mods;
    session.build_lists = effective.build_lists;
    session.keys = effective.keys;
}

// Whether the player is told now that a save does not work: at first and then every ten turns. `told`: when he was told
// last, 0 = never; another game may have begun since.
static bool tell_again(std::int32_t& told, std::int64_t stardate_x10) {
    constexpr std::int64_t kTurns = 10;
    if (told != 0 && stardate_x10 >= told && stardate_x10 - told < kTurns) {
        return false;
    }
    told = static_cast<std::int32_t>(stardate_x10);
    return true;
}

// Whether the turn that starts now writes the automatic save of the original first (see end_turn).
bool saves_before_turn(const Session& session) {
    return session.save && !(session.turn && session.turn->again) && !campaign_forbids_saving(session) &&
           static_cast<int>(save::game_mode(*session.save)) <= 1 && session.save->header.stardate_x10 % 4 == 0 &&
           !auto_save_folder(session).empty();
}

// The original's auto-save routine: the game before the turn goes to slot 10. Without a folder only the cadence is
// logged. Returns the error text; the turn goes on without the auto-save.
static std::string auto_save(const Session& session, std::int64_t stardate_x10) {
    if (auto_save_folder(session).empty()) {
        OPENMOO2_LOG_INFO("app", "auto-save due at stardate {}.{}; it is off or has no folder, nothing written",
                          stardate_x10 / 10, stardate_x10 % 10);
        return {};
    }
    std::string err = write_auto_save(session);
    if (!err.empty()) {
        OPENMOO2_LOG_WARN("app", "auto-save at stardate {}.{}: {}", stardate_x10 / 10, stardate_x10 % 10, err);
    }
    return err;
}

// Gives one order of the player to the rules; on success the session's save, journal, undo and replay take it. The
// result says why an order was refused.
// The player wanted to change a treaty that the campaign keeps: he is told so, for the order itself says nothing.
static void tell_locked_treaty(Session& session, const sim::TurnState& state, const sim::Command& command) {
    int other = -1;
    if (const auto* war = std::get_if<sim::DeclareWar>(&command.order)) {
        other = war->other;
    } else if (const auto* end = std::get_if<sim::BreakTreaty>(&command.order)) {
        other = end->other;
    } else if (const auto* wish = std::get_if<sim::ProposeTreaty>(&command.order)) {
        other = wish->other;
    }
    if (session.campaign && sim::treaty_locked(state.players, command.player, other, state.stardate)) {
        session.data_notice = render::utf8_to_font_text(
            campaign_words(session, "In this story the treaty between you two cannot be changed yet.",
                           "In dieser Geschichte lässt sich das Verhältnis zwischen euch noch nicht ändern."));
    }
}

namespace {
// Whether a ship of the empire was completed in the last turn and is not counted yet.
bool has_new_ships(const sim::TurnState& state, sim::PlayerId empire) {
    constexpr int kOwner = 0x63, kNew = 0x80;
    for (int s = 0; s < std::min(state.num_ships, state.ships.count()); ++s) {
        if (state.ships.u8(s, kOwner) == empire && state.ships.u8(s, kNew) != 0) {
            return true;
        }
    }
    return false;
}

constexpr int kCommandUsed = 0x3C;  // command points an empire uses

// The new ships are counted by an order given while a window after the turn is open.
void hold_counted_ships(Session& session, int used_before, const sim::RecordTable& ships_before,
                        const sim::TurnState& after) {
    if (waiting_windows(session) || turn_windows_wait(session)) {
        session.new_ships_unread.command_used =
            static_cast<std::int16_t>(after.players.i16(session.viewer, kCommandUsed) - used_before);
        session.new_ships_unread.leaving = new_ships_leaving(session.viewer, ships_before, after.ships);
    }
}
}  // namespace

// See turn_windows.hpp.
void count_new_ships(Session& session, const save::SaveFile& before, const save::SaveFile& after) {
    const auto was = save::to_turn_state(before, session.save_name);
    if (!was || !has_new_ships(*was, session.viewer) || session.viewer >= was->num_players) {
        return;
    }
    if (const auto is = save::to_turn_state(after, session.save_name); is && !has_new_ships(*is, session.viewer)) {
        hold_counted_ships(session, was->players.i16(session.viewer, kCommandUsed), was->ships, *is);
    }
}

sim::CommandResult issue_command(Session& session, const sim::Command& command) {
    if (session.door) {  // the game is at another computer: this session has only a copy
        return session.door->order(session, command);
    }
    const std::string text = sim::to_text(command);             // for the journal
    const std::string logged = sim::command_log_text(command);  // the log gets no names (#517)
    OPENMOO2_LOG_SCOPE("app::issue_command", "command={}", logged);
    const auto failed = [&](std::string message) {
        OPENMOO2_LOG_WARN("app", "command '{}' not applied: {}", logged, message);
        return sim::CommandResult{.refusal = sim::CommandRefusal::unsupported, .message = std::move(message)};
    };
    if (!session.save || !session.rules) {
        return failed("no save or rule tables are loaded");
    }
    if (session.turn && session.turn->kept) {
        // The game was saved in the middle of its turn, which waits for a file: an order would make it another turn.
        session.data_notice = render::utf8_to_font_text(
            session.language == Language::german
                ? "Dieses Spiel steht mitten in einem Spielzug. Beende den Spielzug, um dort weiterzuspielen."
                : "This game stands in the middle of a turn. Press TURN to go on there.");
        return failed("the game stands in the middle of a turn that waits for a file of the game data");
    }
    look_for_missing_file(session);
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state) {
        return failed(state.error().message);
    }
    // Without a file of the data the order would write empty names or plan another trip: it is not carried out (#541).
    const auto no_data = [&](const std::string& error) {
        tell_data_stop(session, DataStop::order, error);
        return failed(error);
    };
    // Every order has the nebulae, which are not in a save: many plan or count trips, also some that do not look like
    // it (the last answer after a turn, a building sold). A list of them was twice not complete (#1432, #1433).
    if (const std::string error = fill_nebulae(session, *state); !error.empty()) {
        return no_data(error);
    }
    if (const std::string error = fill_ship_texts(session, *state); !error.empty()) {
        return no_data(error);
    }
    if (std::holds_alternative<sim::AnswerEmpire>(command.order) ||
        std::holds_alternative<sim::ReadReport>(command.order) ||
        std::holds_alternative<sim::LeaveGame>(command.order) || sim::is_diplomacy_order(command)) {
        // An empire that gains a technology designs ships (AI: draws), named from the player's own data.
        if (const std::string error = fill_ship_names(session, *state); !error.empty()) {
            return no_data(error);
        }
    }
    // Whether the order drew random numbers matters to the undo.
    const std::uint32_t generator = state->rng.seed();
    const auto rules = play_rules(session);
    const sim::JobMemory jobs_before = jobs_remembered(session, *state, *rules);
    const bool fresh_jobs = !own_jobs(session);
    state->economy_shell.job_memory = jobs_before;
    state->largest_design = largest_design_of(session);
    const bool new_ships = has_new_ships(*state, session.viewer);
    const int used_before = session.viewer < state->num_players ? state->players.i16(session.viewer, kCommandUsed) : 0;
    const sim::RecordTable ships_before = new_ships ? state->ships : sim::RecordTable{};
    sim::CommandResult result = sim::apply_command(*state, *rules, command);
    // The answer to a star name quotes it.
    const std::string_view answer =
        std::holds_alternative<sim::NameStar>(command.order) ? std::string_view{} : std::string_view{result.message};
    if (!result.ok()) {
        OPENMOO2_LOG_WARN("app", "command '{}' refused ({}): {}", logged, sim::to_string(result.refusal), answer);
        tell_locked_treaty(session, *state, command);
        return result;
    }
    auto next = std::make_shared<save::SaveFile>(*session.save);
    if (auto err = save::apply_turn_state(*next, *state, session.save_name)) {
        return failed(err->message);
    }
    // Remake: a build screen that would make the very design the slot holds gives no order, and a new design takes the
    // place of one that nothing has followed, in the journal and in the recording (#2137). The routine clears the whole
    // slot first, so the one before leaves nothing behind.
    const bool by_screen = given_by_screen(command) && session.game_is_remake();
    if (by_screen && *next == *session.save) {
        OPENMOO2_LOG_DEBUG("app", "command '{}' changes nothing: not given", logged);
        return result;
    }
    if (hotseat_game(session)) {
        save::note_before_orders(*next, *session.save, command);  // the others see nothing of it before the turn runs
        if (session.game_is_remake()) {  // it changes the stored game and its recording, so the game decides
            save::hold_back_orders(*next, *session.save, command, *state, *rules);
        }
    }
    session.replay.catch_up(session);
    if (by_screen) {
        session.replay.screen_order(command);
    }
    const bool look = only_looked(session) && given_by_opening(command);
    session.save = std::move(next);
    remember_jobs(session, session.save, state->economy_shell.job_memory);
    ++session.revision;
    // An answer in the windows after a turn can count the new ships; the map's panel shows it after the last window.
    if (new_ships && !has_new_ships(*state, session.viewer)) {
        hold_counted_ships(session, used_before, ships_before, *state);
    }
    if (by_screen && !session.journal.empty()) {
        std::string_view last = session.journal.back();
        const std::string date = std::format("{} ", state->stardate);
        const auto order = sim::parse_command(last.starts_with(date) ? last.substr(date.size()) : std::string_view{});
        if (order && given_by_screen(*order) && order->player == command.player) {
            session.journal.pop_back();
        }
    }
    std::ranges::move(save::journal_lines(state->stardate, text), std::back_inserter(session.journal));
    if (look) {
        note_look(session);
    }
    // The design a build screen makes by itself is no order to take back and ends no chain (make_largest_design).
    if (!given_by_screen(command)) {
        session.undo.ordered(command, state->rng.seed() != generator);
    }
    if (!rules->small.fix_job_memory) {
        session.replay.jobs(session, jobs_before, fresh_jobs, state->economy_shell.job_memory);
    }
    session.replay.ordered(session, command);
    if (const auto* move = std::get_if<sim::MoveShips>(&command.order)) {
        session.last_destination = move->star;
    }
    scouts_ordered(session, command);
    OPENMOO2_LOG_INFO("app", "command '{}' applied: {}", logged, answer);
    return result;
}

namespace {

// The values of the map's right panel (#240), computed again when the session has another save: every order, turn and
// load makes a new one. Holding the save keeps its address from being used again.
ui::GalaxyMapScreen::ValuesSource map_values_source(Session& session) {
    return [&session, of = std::shared_ptr<const save::SaveFile>{},
            values = std::optional<sim::MapValues>{}]() mutable -> std::optional<sim::MapValues> {
        if (!session.save || !session.rules) {
            return std::nullopt;
        }
        if (of != session.save) {
            of = session.save;
            values.reset();
            auto fresh = save::to_map_values(*of, session.viewer, play_rules(session)->research, session.save_name);
            if (fresh) {
                values = *fresh;
            } else {
                OPENMOO2_LOG_WARN("app", "map values: {}", fresh.error().message);
            }
        }
        const bool counted = session.command_count.of == of;  // by the box of the command points, with every ship
        if (values && counted) {
            values->command_points = session.command_count.total;
            values->command_used = session.command_count.used;
        }
        std::optional<sim::MapValues> shown = values;
        if (shown) {
            shown->show_tax_rate = session.comforts.tax_rate;  // #701, off in Classic
            // Under the windows of a turn the ships it completed do not count yet (0xFE793 runs after the last one).
            const Session::NewShipsCount& ships = session.new_ships_unread;
            if (!counted) {
                shown->command_points = static_cast<std::int16_t>(shown->command_points - ships.command_points);
                shown->command_used = static_cast<std::int16_t>(shown->command_used - ships.command_used);
            }
            shown->income = static_cast<std::int16_t>(shown->income - ships.income);
        }
        return shown;
    };
}

// The running game for the trip planner; the nebula pictures come from the data files as for the order itself.
std::optional<sim::TurnState> planner_state(const Session& session) {
    if (!session.save || !session.rules) {
        return std::nullopt;
    }
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state) {
        return std::nullopt;
    }
    if (const std::string error = fill_nebulae(session, *state); !error.empty()) {
        OPENMOO2_LOG_WARN("app", "trip planner: {}", error);
        return std::nullopt;
    }
    return std::move(*state);
}
}  // namespace

// The trip planner's answer for ships and a star (the fleet panel's hover readout).
std::optional<sim::MovePlan> plan_ships(const Session& session, const std::vector<std::uint16_t>& ships,
                                        std::size_t star) {
    auto state = planner_state(session);
    if (!state) {
        return std::nullopt;
    }
    return sim::plan_move(*state, *play_rules(session), session.viewer, ships, static_cast<std::uint8_t>(star));
}

// The ship whose fleet the panel shows after an order. The original takes the ship at a place of the fleet's old list,
// but counts that place in the order of the ship table, not in that of the grid: often the fleet that just left. The
// repair shows the ships that stay (docs/re/fleet-panel.md "After an order").
std::uint16_t shown_after_order(const Session& session, std::vector<std::uint16_t> fleet,
                                std::optional<std::size_t> unmarked, std::size_t place) {
    const auto options = active_rule_options(session);
    if (unmarked && std::ranges::find(options, "fix.ui.panel_after_order") != options.end()) {
        return fleet[*unmarked];
    }
    std::ranges::sort(fleet);
    return fleet[std::min(place, fleet.size() - 1)];
}

bool panel_place_fixed(const Session& session) {
    return rule_option_on(session, "fix.ui.panel_place");
}

bool traits_all_fixed(const Session& session) {
    return rule_option_on(session, "fix.ui.race_traits_all");
}

bool message_to_colony_fixed(const Session& session) {
    return rule_option_on(session, "fix.ui.message_to_colony");
}

bool planets_both_ships_fixed(const Session& session) {
    return rule_option_on(session, "fix.ui.planets_both_ships");
}

bool send_choice_fixed(const Session& session) {
    return rule_option_on(session, "fix.ui.planets_send_choice");
}

bool unexplored_names_hidden(const Session& session) {
    return rule_option_on(session, "fix.ui.unexplored_star_name");
}

bool heroes_join_first(const Session& session) {
    return rule_option_on(session, "fix.leaders.discovery_first");
}

bool boarding_list_fixed(const Session& session) {
    return rule_option_on(session, "fix.ui.refused_boarding_list");
}

std::size_t no_transport_string(const Session& session) {
    constexpr std::size_t kHMultiPlayer = 0x20, kHNoTransport = 0xE3;
    return rule_option_on(session, "fix.ui.no_transport_text") ? kHNoTransport : kHMultiPlayer;
}

bool settlers_asked_together(const Session& session) {
    return rule_option_on(session, "fix.fleets.settlers_together");
}

// opt.colony.repeat_settlement_base: the next item of the list is a settlement base, too, and waits (#2474).
bool list_waits_with_base(const Session& session, std::uint8_t star) {
    if (!rule_option_on(session, "opt.colony.repeat_settlement_base")) {
        return false;
    }
    const auto state = save::to_turn_state(*session.save, session.save_name);
    return state && sim::base_holds_list(*state, session.viewer, star);
}

bool list_leaves_hand_behind(const Session& session) {
    return !rule_option_on(session, "fix.ui.list_put_back");
}

bool build_screen_counts_again(const Session& session) {
    return !(rule_option_on(session, "fix.ui.list_put_back") && rule_option_on(session, "fix.economy.job_memory"));
}

namespace {

// The panel's view of the fleet that ship `slot` belongs to now.
std::optional<sim::FleetPanelView> panel_view_of_ship(Session& session, const std::string& name, std::uint16_t slot) {
    auto view = save::fleet_panel_of_ship(*session.save, session.viewer, slot, name, session_view_options(session));
    if (!view || !*view) {
        return std::nullopt;
    }
    fill_panel_facts(session, **view);
    show_names(session, **view);
    return std::move(**view);
}

// A click on a fleet icon of the galaxy map opens the fleet panel (docs/re/fleet-panel.md).
ui::Transition open_fleet_panel(Session& session, const std::string& name, ui::GalaxyMapScreen& map, std::size_t icon,
                                render::Point anchor) {
    if (!session.save || !session.assets) {
        return ui::Transition::stay();
    }
    // A click between two windows of a turn, while the map still shows new ships in orbit that have left (#1082) or
    // fewer fleets than there are (#1780): from here on it shows the game the panel gives orders in, and the clicked
    // fleet has another number there.
    if (!session.new_ships_unread.leaving.empty() || session.new_ships_unread.map) {
        const auto ship =
            icon < map.view().fleets.size() ? ship_of_shown_fleet(session, map.view().fleets[icon]) : std::nullopt;
        show_ships_leaving(session);
        refresh_map(session, map);
        const auto now = ship ? save::fleet_of_slot(*session.save, map.view(), *ship) : std::nullopt;
        if (!now) {
            return ui::Transition::stay();
        }
        icon = *now;
    }
    OPENMOO2_LOG_DEBUG("app", "open_fleet_panel: icon {} of player {}", icon, session.viewer);
    auto view = save::to_fleet_panel_view(*session.save, session.viewer, icon, name, session_view_options(session));
    if (!view) {
        OPENMOO2_LOG_WARN("app", "fleet panel: {}", view.error().message);
        return ui::Transition::stay();
    }
    fill_panel_facts(session, *view);
    show_names(session, *view);
    const std::uint8_t colour = session.viewer < session.save->players.size()
                                    ? session.save->players[session.viewer].raw[save::kPlayerColourOffset]
                                    : std::uint8_t{0};
    auto art = ui::load_fleet_panel_art(*session.assets, *view, colour);
    if (!art) {
        return cannot_open(session, art.error());
    }
    // What the panel asks the program to do: look up stars, plan trips, give orders, open windows.
    ui::FleetPanelHooks hooks;
    if (!panel_place_fixed(session)) {
        hooks.last_width = session.panel_width;  // the original's place on the right side
    }
    hooks.whole_status = session.program_is_remake();  // no text over the box's frame
    hooks.movable = session.program_is_classic();
    hooks.whole_bar = session.program_is_remake();
    for (const sim::StarSight& s : map.view().stars) {
        hooks.stars.push_back(ui::panel_star(s, session.program_is_remake()));
    }
    hooks.star_at = [&map](render::Point at) { return map.star_at(at); };
    hooks.navigate = [&map](const ui::InputEvent& event) { return map.navigate(event); };
    if (session.program_is_remake()) {  // the stars as places of the keyboard's light (#1801)
        hooks.stars_in_sight = [&map] {
            std::vector<std::pair<std::size_t, render::Point>> out;
            for (const auto& s : map.star_spots()) {
                if (s.seen) {
                    out.emplace_back(static_cast<std::size_t>(s.name), s.at);
                }
            }
            return out;
        };
        hooks.next_star = [&map](std::optional<std::size_t> from, ui::MarkStep step,
                                 const std::function<bool(render::Point)>& free) -> std::optional<std::size_t> {
            const auto to = map.walk(from ? static_cast<std::int64_t>(*from) : ui::GalaxyMapScreen::kNoSpot, step, true,
                                     [&free](const ui::GalaxyMapScreen::Spot& s) { return !s.seen || free(s.at); });
            return to ? std::optional{static_cast<std::size_t>(*to)} : std::nullopt;
        };
        hooks.light_star = [&map](std::optional<std::size_t> star) { map.light_star(star); };
    }
    hooks.map_dragged = [&map] { return map.drag_from({}); };
    const auto shown = std::make_shared<ShownFleet>(
        ShownFleet{.icon = icon, .ship = view->ships.empty() ? std::nullopt : std::optional{view->ships.front().slot}});
    hooks.pass = [&session, &map, shown](const ui::InputEvent& event) {
        keep_turn_box(session, map, event, shown->over_turn());
        return map.pass_for(event);
    };
    hooks.long_bar = [&map] { return map.long_bar(); };
    hooks.open_star = [&map](std::size_t star) { return map.open_star(star); };
    hooks.reopen = [&session, &map, shown] {
        refresh_map(session, map);
        map.set_selected_fleet(std::nullopt);
        map.light_star(std::nullopt);  // the panel that comes back begins at its ships, or there is none
        const auto now = shown->ship ? save::fleet_of_slot(*session.save, map.view(), *shown->ship) : std::nullopt;
        ui::Transition panel = now ? box_at_once(map.open_fleet(*now)) : ui::Transition::stay();
        if (auto* box = dynamic_cast<ui::FleetPanel*>(panel.next.get())) {
            box->clear_marks();  // as in the original
            return ui::Transition::replace(std::move(panel.next));
        }
        return ui::Transition::pop();
    };
    hooks.plan = [&session](const std::vector<std::uint16_t>& ships, std::size_t star) {
        return plan_ships(session, ships, star);
    };
    hooks.set_line = [&map, shown](ui::TripLineKind kind, std::size_t star) {
        map.set_trip_line(kind == ui::TripLineKind::none ? std::nullopt
                                                         : std::optional<ui::TripLine>{ui::TripLine{
                                                               shown->icon, star, kind == ui::TripLineKind::green}});
    };
    // While the panel is open its fleet is the map's selected one: the map draws its course.
    map.set_selected_fleet(icon);
    hooks.closed = [&map]() {
        map.set_selected_fleet(std::nullopt);
        map.light_star(std::nullopt);
    };
    hooks.settle = [&session, &map, name](const ui::FleetPanel& panel, bool outpost) {
        return settle_from_panel(session, name, map, panel.map_anchor(), panel.place(), outpost, panel.slots());
    };
    hooks.war = [&session, &map, name, shown](ui::FleetPanel& panel, ui::PanelButton button) {
        return press_war_button(session, name, map, panel.map_anchor(), panel, button, shown);
    };
    hooks.message = [&session](std::string text) { return warning_box(session, std::move(text)); };
    add_panel_extras(session, hooks);
    hooks.wheel_lists = &session.comforts.wheel_lists;
    hooks.ship_window = [&session, &map, name, shown](ui::FleetPanel& panel, std::uint16_t ship) {
        auto renamed = [&session, &map, &panel, name, shown, ship] {
            refresh_map(session, map);
            map.set_selected_fleet(shown->icon);
            if (auto now = panel_view_of_ship(session, name, ship)) {
                panel.show(std::move(*now));
            }
        };
        return open_ship_window(session, ship, {}, std::move(renamed));
    };
    hooks.order = [&session, &map, name, shown](
                      const std::vector<std::uint16_t>& ships, std::size_t star,
                      const std::vector<std::uint16_t>& fleet,
                      std::optional<std::size_t> unmarked) -> std::optional<sim::FleetPanelView> {
        // A click on a star with marked ships: the move order.
        const sim::CommandResult result = issue_command(
            session, sim::Command{.player = session.viewer,
                                  .order = sim::MoveShips{.ships = ships, .star = static_cast<std::uint8_t>(star)}});
        if (!result.ok() || !session.save) {
            return std::nullopt;
        }
        refresh_map(session, map);
        // Which fleet the panel shows now.
        const std::uint16_t next = shown_after_order(session, fleet, unmarked, unmarked.value_or(0));
        const auto now = save::fleet_of_slot(*session.save, map.view(), next);
        map.set_selected_fleet(now);
        shown->show(now, next);
        return panel_view_of_ship(session, name, next);
    };
    const ui::MapBoxPlace place = map_popup_place(map, anchor);
    if (session.program_is_classic() && (*art)->ship_palette) {
        map.leave_colours([&part = *(*art)->ship_palette](formats::Vga6Palette& palette) {
            for (std::size_t i = 0; i < part.colours.size() && part.start + i < palette.size(); ++i) {
                palette[part.start + i] = part.colours[i];
            }
        });
    }
    auto panel = std::make_unique<ui::FleetPanel>(std::move(*view), std::move(*art), place.anchor, std::move(hooks));
    panel->set_frame_shift(place.shift.x, place.shift.y);
    if (session.program_is_remake()) {
        panel->follow_map(map, [&map, shown](auto side) -> std::optional<ui::MapBoxPlace> {
            if (shown->icon >= map.view().fleets.size()) {
                return std::nullopt;
            }
            return map_popup_place(map, map.panel_anchor(shown->icon), map.icon_position(shown->icon), side);
        });
    }
    if (!session.options.auto_select_ships) {
        panel->clear_marks();
    }
    return ui::Transition::push(std::move(panel));
}

}  // namespace

// The art of the system box of a star as `viewer` sees it (also the arrival report's); *view gets its contents.
Expected<std::shared_ptr<const ui::StarSystemPopupArt>, std::string> system_box_art(
    Session& session, const save::SaveFile& game, std::uint16_t star, std::uint16_t viewer, ui::PopupOptions options,
    sim::StarSystemView* view) {
    auto system = save::to_star_system_view(game, star, viewer, session.save_name, session_view_options(session));
    if (!system) {
        return Unexpected<std::string>{system.error().message};
    }
    if (session.rules) {
        if (auto state = save::to_economy_state_for(game, viewer, session_view_options(session), session.save_name)) {
            save::fill_viewer_populations(*system, game, sim::Economy(*state, play_rules(session)->economy));
        }
    }
    // The fleet strip of the box needs the galaxy map's visibility rules: derive the view from the save again.
    if (auto now = map_game_state(session, game, session.save_name)) {
        sim::fill_system_fleets(*system, sim::galaxy_view(*now, viewer, session_view_options(session)));
    }
    save::add_known_guard(*system, game, viewer, session.save_name, session_view_options(session));
    // With the bug-fix option off (Classic "None", Remake all off) the tooltip prints the original's leftover number.
    const bool count_fix =
        session.sidecar &&
        std::ranges::find(session.sidecar->options, "fix.popup.colony_ship_count") != session.sidecar->options.end();
    options.colony_ship_stack_leftover = !count_fix;
    show_names(session, *system);
    if (view != nullptr) {
        *view = *system;
    }
    return ui::load_star_system_popup_art(*session.assets, *system, ui::PopupLayout::popup, options);
}

namespace {

// The star system popup of a star (a click on the map, or the arrival report with a title of its own and a centred
// box). A click on an own planet opens its colony screen (as the original: star, star system popup, own planet).
ui::Transition star_popup(Session& session, std::size_t star, render::Point origin, ui::PopupOptions options) {
    if (!session.save || !session.assets) {
        return ui::Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("app", "star_popup: star {} for player {}", star, session.viewer);
    auto popup_art =
        system_box_art(session, *session.save, static_cast<std::uint16_t>(star), session.viewer, std::move(options));
    if (!popup_art) {
        return cannot_open(session, popup_art.error());
    }
    session.shown_star = static_cast<std::int16_t>(star);
    auto popup = std::make_unique<ui::StarSystemPopup>(std::move(*popup_art), origin,
                                                       [&session](std::uint16_t colony) -> ui::Transition {
                                                           if (auto notice = outpost_notice(session, colony)) {
                                                               return std::move(*notice);
                                                           }
                                                           auto screen = open_colony_screen(session, colony);
                                                           if (!screen) {
                                                               return cannot_open(session, screen.error());
                                                           }
                                                           // RETURN on the colony screen comes back to this box
                                                           // (docs/re/star-system-popup.md).
                                                           return ui::Transition::push(std::move(*screen));
                                                       });
    popup->set_planet_facts([&session, star](std::uint8_t orbit) { return planet_facts_box(session, star, orbit); });
    add_note_footer(session, *popup, static_cast<std::uint16_t>(star));
    return ui::Transition::push(std::move(popup));
}

// The colonise or outpost question the original asks when a ship has arrived with a colonise order
// (docs/re/colonise-question.md): the R strings 175 and 176 with the star's name, YES / NO in the confirmation box.
// The answer is a ColoniseShip command; afterwards the next prompt of the turn (another question, the research box)
// opens over the same map.
ui::Transition colonise_question(Session& session, ui::GalaxyMapScreen& map, const sim::ColoniseQuestion& q);
ui::Transition landing_scene(Session& session, std::uint16_t planet, bool back_to_map = false);
bool landed_from_map(const Session& session, std::uint16_t planet);
bool outpost_names_star(const Session& session);
ui::Transition turn_prompt(Session& session, ui::GalaxyMapScreen& map);

// Numbers in the player's string files (E, H, R).
constexpr std::size_t kRStringColoniseQuestion = 175;  // "colonise the preselected planet of <star>?"
constexpr std::size_t kRStringOutpostQuestion = 176;   // "build an outpost on the preselected planet of <star>?"
constexpr std::size_t kRStringGiveUpBase = 174;        // the base could not land: take its price back?
constexpr std::size_t kHStringPrime = 0xA0;            // the word shown instead of the numeral "I"

// The planet's name as the original prints it: the star's name and the planet's place among the star's planets (roman
// numeral; "I" is a word of the H strings), as the build screen does. `first_as_word` = false keeps the numeral "I":
// the tactical battle names its planet so.
std::string planet_name_at(Session& session, const std::string& star, int place, bool first_as_word) {
    std::string numeral = save::roman_planet_number(static_cast<std::size_t>(place));
    if (first_as_word && numeral == "I" && session.assets) {
        if (auto h = session.assets->h_strings()) {
            if (auto word = (*h)->at(kHStringPrime)) {
                numeral = std::string{*word};
            }
        }
    }
    return std::format("{} {}", star, numeral);
}
std::string planet_display_name(Session& session, std::uint16_t star_number, std::uint16_t planet,
                                bool first_as_word = true) {
    if (!session.save || !session.assets || star_number >= session.save->stars.size()) {
        return {};
    }
    return planet_name_at(session, session.save->stars[star_number].name, place_of_planet(session, star_number, planet),
                          first_as_word);
}
}  // namespace

int place_of_planet(const Session& session, std::uint16_t star, std::uint16_t planet) {
    return session.save ? place_of_planet(*session.save, star, planet) : 0;
}

int place_of_planet(const save::SaveFile& game, std::uint16_t star, std::uint16_t planet) {
    int place = 0;
    if (star < game.stars.size()) {
        for (const std::uint16_t number : game.stars[star].orbit) {
            place += number != 0xFFFFU ? 1 : 0;
            if (number == planet) {
                break;
            }
        }
    }
    return place;
}

std::string planet_label(Session& session, const std::string& star, int place) {
    return star.empty() && place == 0 ? std::string{} : planet_name_at(session, star, place, true);
}

// planet_display_name for the files outside this one.
std::string printed_planet_name(Session& session, std::uint16_t star, std::uint16_t planet) {
    return planet_display_name(session, star, planet);
}

namespace {

// The texts the tactical screen of a battle inside a turn shows (#279): the name of every planet and the three kinds of
// orbital base (technology names 548..550), all from the player's own data.
void fill_battle_texts(Session& session, sim::TurnState& state) {
    state.planet_names.clear();
    state.base_names.clear();
    if (!session.save || !session.assets) {
        return;
    }
    const auto& planets = session.save->planets;
    for (std::size_t p = 0; p < planets.size(); ++p) {
        state.planet_names.push_back(
            planet_display_name(session, planets[p].star, static_cast<std::uint16_t>(p), false));
    }
    if (auto tech = session.assets->tech_names()) {
        for (const std::size_t k : {548U, 549U, 550U}) {
            state.base_names.push_back(k < (*tech)->size() ? (**tech)[k] : std::string{});
        }
    }
}

// Whether a file of the data was missing for a window or its answer: the windows wait then until TURN is pressed
// (#541).
bool windows_stop(Session& session) {
    if (!session.data_notice.empty()) {
        session.windows_held = true;
    }
    if (session.windows_held) {
        show_ships_leaving(session);  // the player has the map now: it shows the game he gives orders in
    }
    return session.windows_held;
}

// A refused order to settle: whether it was refused because the game holds no more colonies and the player is told so
// (#1382). Only the Remake has galaxies with more places than that, so Classic says nothing.
bool no_room_to_settle(const Session& session, const sim::CommandResult& r) {
    return r.refusal == sim::CommandRefusal::no_free_colony && session.program_is_remake();
}

// Who waits then; `base_with_list`: the build list of the base's colony stands still, too (#2474).
enum class NoRoomFor : std::uint8_t { ship, base, base_with_list };

// The sentence about it, in the letters of the game's fonts.
std::string no_room_text(const Session& session, NoRoomFor who) {
    const auto word = [who](std::string_view ship, std::string_view base, std::string_view with_list) {
        return who == NoRoomFor::ship ? ship : who == NoRoomFor::base ? base : with_list;
    };
    const std::size_t most = session.save->colonies.size();
    return render::utf8_to_font_text(
        session.language == Language::german
            ? std::format(
                  "Diese Galaxie fasst höchstens {} Kolonien und Außenposten, alle Reiche zusammen. Für dich ist "
                  "jetzt kein Platz frei. {}",
                  most,
                  word("Das Schiff wartet.", "Die Siedlungsbasis wartet.",
                       "Die Siedlungsbasis und ihre Bauliste warten."))
            : std::format("This galaxy holds at most {} colonies and outposts, all empires together. None is free for "
                          "you now. {}",
                          most,
                          word("The ship waits.", "The settlement base waits.",
                               "The settlement base and its build list wait.")));
}

// The answer YES found no place: the player reads why, the settlers wait, their star does not ask again in this turn,
// and the windows go on.
void tell_no_room(Session& session, std::uint8_t star, bool base) {
    // The mark of a window as every other one: no order of the player, so no step of its own (#1919).
    (void)mark_report_read(session, sim::ReadReport::Kind::no_room, star);
    const NoRoomFor who = !base                                 ? NoRoomFor::ship
                          : list_waits_with_base(session, star) ? NoRoomFor::base_with_list
                                                                : NoRoomFor::base;
    session.pending_reports.push_back(no_room_text(session, who));
}

void arm_turn_windows(Session& session, ui::GalaxyMapScreen& map) {
    map.set_start_prompt([&session](ui::GalaxyMapScreen& self) { return turn_prompt(session, self); });
}

// The rules refused what the player answered to the settlers at `star`, and not for want of a place in the Remake
// (tell_no_room). They wait, their star does not ask again after this turn, and the other windows follow. The Remake
// says so; Classic says nothing, as the original has no such moment: it looks for a place beyond the end of its table
// (docs/re/colonise-question.md).
void settlers_refused(Session& session, ui::GalaxyMapScreen& map, std::uint8_t star) {
    if (windows_stop(session)) {
        return;  // a file is missing: they ask again when it is there
    }
    session.settlers_wait.insert(star);
    if (session.program_is_remake()) {
        session.pending_reports.push_back(render::utf8_to_font_text(
            session.language == Language::german ? "Dort lässt sich jetzt nichts gründen. Die Siedler warten."
                                                 : "Nothing can be founded there now. The settlers wait."));
    }
    arm_turn_windows(session, map);
}

// The next window after a turn (or a colonise answer) over the map; when none is left, the turn box.
ui::Transition turn_prompt(Session& session, ui::GalaxyMapScreen& map) {
    session.open_window.reset();  // the one before is closed: read
    if (!session.save || windows_stop(session)) {
        return ui::Transition::stay();
    }
    OpenWindow before = before_window(session);
    map.set_turn_picture(false);
    // The next window follows when this one is closed.
    const auto again = [&session, &map] {
        map.set_start_prompt([&session](ui::GalaxyMapScreen& self) { return turn_prompt(session, self); });
    };
    const auto show = [&](ui::Transition window) {
        again();
        return window;
    };
    // The same for a window that only tells something: a save made while it is open lets it come again (#554).
    const auto tell = [&](ui::Transition window) {
        window_opened(session, std::move(before));
        return show(std::move(window));
    };
    // The landing scene of a colony just founded comes before the turn's windows.
    if (session.pending_landing) {
        const std::uint16_t planet = *session.pending_landing;
        session.pending_landing.reset();
        OPENMOO2_LOG_DEBUG("app", "turn_prompt: landing scene of planet {}", planet);
        return show(landing_scene(session, planet, landed_from_map(session, planet)));
    }
    // From here the original's order (docs/re/turn-reports.md section 1).
    if (session.pending_invaders) {
        OPENMOO2_LOG_DEBUG("app", "turn_prompt: invader notice");
        return tell(next_invader_notice(session));
    }
    if (!session.pending_reports.empty() || !session.pending_news.empty()) {
        OPENMOO2_LOG_DEBUG("app", "turn_prompt: report, {} reports and {} news left", session.pending_reports.size(),
                           session.pending_news.size());
        return tell(next_turn_report(session));  // the news of the turn, one box after the other
    }
    if (scene_waits(session)) {  // behind the messages of the campaign, which stand among the reports
        return show(show_waiting_scenes(session, [&session, &map] {
            refresh_map(session, map);  // an answer may have changed the game
            arm_campaign_end(session, map);
            return ui::Transition::stay();
        }));
    }
    if (auto window = research_window(session)) {
        return show(std::move(*window));
    }
    if (windows_stop(session)) {
        return ui::Transition::stay();
    }
    if (auto window = race_picks_window(session)) {
        return show(std::move(*window));
    }
    if (windows_stop(session)) {
        return ui::Transition::stay();
    }
    const auto offer_answered = [&session, &map, again] {
        refresh_map(session, map);
        again();
    };
    // fix.leaders.discovery_first: a hero found at a star joins before an offer can fill the last place. Every other
    // arrival waits for its turn: the choice of a planet may tell it (#1753).
    if (heroes_join_first(session)) {
        if (auto window = arrival_window(session, true)) {
            return tell(std::move(*window));
        }
        if (windows_stop(session)) {
            return ui::Transition::stay();
        }
    }
    if (auto offer = leader_offer_prompt(session, offer_answered)) {
        OPENMOO2_LOG_DEBUG("app", "turn_prompt: leader offer");
        return std::move(*offer);
    }
    if (windows_stop(session)) {
        return ui::Transition::stay();
    }
    if (auto state = save::to_turn_state(*session.save, session.save_name)) {
        constexpr int kStarController = 0x37;
        for (const int star : session.settlers_wait) {  // only in this copy: who controls nothing is not asked
            state->stars.w8(star, kStarController, 0xFF);
        }
        if (const auto question =
                sim::next_colonise_question(*state, session.viewer, settlers_asked_together(session))) {
            OPENMOO2_LOG_DEBUG("app", "turn_prompt: colonise question for star {}, planet {}, outpost {}",
                               question->star, question->planet, question->outpost);
            ui::Transition window = colonise_question(session, map, *question);
            if (session.save != before.before) {  // it has read the arrival: a save made meanwhile goes back behind it
                window_opened(session, std::move(before));
            }
            return window;
        }
    }
    if (auto window = arrival_window(session)) {
        return tell(std::move(*window));
    }
    if (windows_stop(session)) {
        return ui::Transition::stay();
    }
    if (auto window = leader_window(session)) {
        return tell(std::move(*window));
    }
    if (windows_stop(session)) {
        return ui::Transition::stay();
    }
    if (auto window = spy_window(session)) {
        map.set_turn_picture(true);  // the only window after a turn with it (three captures)
        return tell(std::move(*window));
    }
    if (windows_stop(session)) {
        return ui::Transition::stay();
    }
    if (auto window = message_window(session)) {
        return tell(std::move(*window));
    }
    if (windows_stop(session)) {
        return ui::Transition::stay();
    }
    if (session.pending_summary) {
        return tell(next_turn_summary(session));
    }
    if (auto window = idle_colony_window(session)) {
        return show(std::move(*window));
    }
    if (windows_stop(session)) {
        return ui::Transition::stay();
    }
    if (auto window = conquered_window(session)) {
        return show(std::move(*window));
    }
    if (windows_stop(session)) {
        return ui::Transition::stay();
    }
    if (waiting_windows(session)) {
        return show(ui::Transition::stay());  // a window that could not be shown has left a word about it
    }
    OPENMOO2_LOG_DEBUG("app", "turn_prompt: no window left, the turn box");
    map.show_movement();
    const bool changes = !session.new_ships_unread.leaving.empty() || session.new_ships_unread.map;
    finish_turn_windows(session);
    if (changes) {
        refresh_map(session, map);  // the turn box opens over it
    }
    if (windows_stop(session)) {
        return ui::Transition::stay();
    }
    map.set_turn_picture(true);
    return open_turn_box(session, map);
}

// The map below the boxes shows the game after a command.
void refresh_map(Session& session, ui::GalaxyMapScreen& map) {
    if (!session.save) {
        return;
    }
    if (auto now = map_game_state(session, *session.save, session.save_name)) {
        sim::GalaxyView view = sim::galaxy_view(*now, now->current_player, map_view_options(session));
        sim::MapOverlayView overlay_data = sim::map_overlay_view(*now, view);
        if (session.assets && map.lacks_icons(view)) {
            if (auto art = ui::load_galaxy_map_art(*session.assets, view)) {
                map.set_art(std::move(*art));
            } else {
                OPENMOO2_LOG_WARN("app", "galaxy map: {}", art.error());
            }
        }
        map.set_view(std::move(view));
        map.renew_overlays(std::move(overlay_data));
    }
}

// The question, notice and font pictures of the boxes over the map; none (with a log line) when one is missing.
struct MapBoxes {
    std::shared_ptr<const ui::ConfirmBoxArt> confirm;
    std::shared_ptr<const ui::NoticeBoxArt> notice;
    std::shared_ptr<const render::FontSet> fonts;
    std::shared_ptr<const formats::StringTable> e_strings;
    std::shared_ptr<const formats::StringTable> r_strings;
    [[nodiscard]] std::string e(std::size_t number) const {
        auto s = e_strings->at(number);
        return s ? std::string{*s} : std::string{};
    }
    [[nodiscard]] std::string r(std::size_t number) const {
        auto s = r_strings->at(number);
        return s ? std::string{*s} : std::string{};
    }
};
// The pictures and string files of those boxes, loaded from the player's data.
std::optional<MapBoxes> map_boxes(Session& session) {
    if (!session.assets || !session.save) {
        return std::nullopt;
    }
    auto confirm = ui::load_confirm_box_art(*session.assets);
    auto notice = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    auto e = session.assets->e_strings();
    auto r = session.assets->r_strings();
    if (!confirm || !notice || !fonts || !e || !r) {
        const std::string why = !confirm  ? confirm.error()
                                : !notice ? notice.error()
                                : !fonts  ? fonts.error()
                                : !e      ? e.error()
                                          : r.error();
        OPENMOO2_LOG_WARN("app", "colonise question: {}", why);
        (void)hold_question(session, why);
        return std::nullopt;
    }
    return MapBoxes{.confirm = *confirm, .notice = *notice, .fonts = *fonts, .e_strings = *e, .r_strings = *r};
}

// The question about a planet picked for a colony: what the colonists would make there, the penalties and the largest
// population, in two columns (code 26: 0 = left, 1 = right aligned).
std::string colony_figures_text(Session& session, const MapBoxes& boxes, std::uint16_t star, std::uint16_t planet) {
    const std::string name = planet_display_name(session, star, planet);
    std::string text = format_game_text(boxes.e(0xD1), std::array<FormatArg, 1>{std::string_view{name}});
    auto state = save::to_economy_state(*session.save, session.save_name);
    if (!state || !session.rules) {
        OPENMOO2_LOG_WARN("app", "colony figures: {}", state ? std::string{"no rule tables"} : state.error().message);
        return text;
    }
    const bool fixed = rule_option_on(session, "fix.ui.planet_numbers");
    const sim::ColonyOutlook o =
        sim::colony_outlook(*state, play_rules(session)->economy, planet, session.viewer, fixed);
    constexpr std::string_view left =
                                   "\x1A"
                                   "0",
                               right =
                                   "\x1A"
                                   "1";
    const auto line = [&](std::size_t number, std::int32_t value) {
        text += format_game_text(boxes.e(number), std::array<FormatArg, 3>{left, right, value});
    };
    if (o.food_half % 2 == 0) {
        line(0x65, o.food_half / 2);
    } else {
        // The original prints the remainder of the half units, so a half shows as ".1" (original-bugs.md Q18).
        const std::int32_t digit = fixed ? 5 : o.food_half % 2;
        text += format_game_text(boxes.e(0x64), std::array<FormatArg, 4>{left, right, o.food_half / 2, digit});
    }
    line(0x6B, o.industry);
    line(0x73, o.research);
    line(0x6C, o.maintenance_percent);
    line(0x78, o.worker_percent);
    line(0x6E, o.max_population);
    return text;
}

// The planet choice of a star (docs/re/colonise-question.md "The planet choice"): the system's box with a title of its
// own. `pick` gets a valid planet (for a colony after the YES to its figures) and returns what takes the box's place;
// `close` runs when the box is closed without a planet.
constexpr std::size_t kEChooseOutpost = 459, kEChooseBase = 461, kEChooseColonyShip = 462, kECannotBuild = 566;
// The same box for the transports of the fleet panel, which go to an own colony.
constexpr std::size_t kEChooseTroops = 463, kECannotDrop = 571;

// The system box as a planet choice; nullptr when its pictures or the star are missing.
std::unique_ptr<ui::Screen> planet_choice(Session& session, std::uint16_t star, bool outpost, std::size_t title,
                                          std::function<ui::Transition(std::uint16_t planet)> pick,
                                          std::function<ui::Transition()> close) {
    auto boxes = map_boxes(session);
    if (!boxes || star >= session.save->stars.size()) {
        return nullptr;
    }
    ui::PopupOptions options;
    options.title_override =
        format_game_text(boxes->e(title), std::array<FormatArg, 1>{std::string_view{session.save->stars[star].name}});
    auto art = system_box_art(session, *session.save, star, session.viewer, std::move(options));
    if (!art) {
        OPENMOO2_LOG_WARN("app", "planet choice: {}", art.error());
        (void)hold_question(session, art.error());
        return nullptr;
    }
    // Whether a planet can be chosen; what counts as valid depends on what is chosen.
    const auto fits = [&session, outpost, troops = title == kEChooseTroops](std::uint16_t planet) {
        const save::SaveFile& game = *session.save;
        const save::Planet& p = game.planets[planet];
        constexpr std::size_t kOutpostByte = 6;
        const bool on_outpost = p.colony < game.colonies.size() && game.colonies[p.colony].raw[kOutpostByte] != 0 &&
                                (game.colonies[p.colony].owner == session.viewer ||
                                 !rule_option_on(session, "fix.colony.foreign_outpost_safe"));
        return troops    ? p.colony < game.colonies.size() && game.colonies[p.colony].owner == session.viewer
               : outpost ? p.colony == 0xFFFFU
                         : p.kind == 3 && (p.colony == 0xFFFFU || on_outpost);
    };
    const auto planet_at = [&session, star](std::uint8_t orbit) {
        const save::SaveFile& game = *session.save;
        const std::uint16_t planet = orbit < 5 ? game.stars[star].orbit[orbit] : std::uint16_t{0xFFFF};
        return planet < game.planets.size() ? std::optional{planet} : std::nullopt;
    };
    auto on_pick = [&session, boxes = *boxes, star, outpost, troops = title == kEChooseTroops, fits, planet_at,
                    pick = std::move(pick)](ui::PlanetChoiceScreen& self, std::uint8_t orbit) -> ui::Transition {
        const auto chosen = planet_at(orbit);
        if (!chosen) {
            return ui::Transition::stay();
        }
        const std::uint16_t planet = *chosen;
        if (!fits(planet)) {
            OPENMOO2_LOG_DEBUG("app", "planet_choice: planet {} at star {} is not allowed", planet, star);
            return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(
                boxes.notice, boxes.fonts, boxes.e(troops ? kECannotDrop : kECannotBuild), ui::kNoticeTextBaseMap,
                ui::kNoticeMapShift));
        }
        OPENMOO2_LOG_DEBUG("app", "planet_choice: planet {} at star {} picked, outpost={}, troops={}", planet, star,
                           outpost, troops);
        if (outpost || troops) {
            return pick(planet);
        }
        auto question = std::make_unique<ui::ConfirmBoxScreen>(boxes.confirm, boxes.fonts,
                                                               colony_figures_text(session, boxes, star, planet),
                                                               nullptr, ui::kQuestionTextBase);
        question->set_help(ui::help::whole_screen(ui::help::kNewColony, ui::HelpLook::map));
        question->set_follow_up([&self, pick, planet](bool yes) {
            OPENMOO2_LOG_DEBUG("app", "planet_choice: colony on planet {} confirmed={}", planet, yes);
            if (yes) {
                self.finish(pick(planet));
            }
            return ui::Transition::stay();
        });
        return ui::Transition::push(std::move(question));
    };
    auto choice = std::make_unique<ui::PlanetChoiceScreen>(std::move(*art), ui::kArrivalReportOrigin,
                                                           std::move(on_pick), std::move(close));
    choice->set_original(session.program_is_classic());
    ArrivalFind found = read_arrival_at(session, star);  // no report of the arrival follows, as in the original
    choice->set_find(std::move(found.box), std::move(found.leader));
    for (std::uint8_t orbit = 0; orbit < 5; ++orbit) {
        if (const auto planet = planet_at(orbit); planet && fits(*planet)) {
            choice->set_likely(orbit);
            break;
        }
    }
    return choice;
}

// The words for bases that were paid back because the star is full (fix.colony.base_needs_place).
std::string bases_scrapped_text(const Session& session, std::uint8_t star, std::int32_t bc) {
    const std::string name = star < session.save->stars.size() ? session.save->stars[star].name : std::string{};
    // With a mod a base may cost nothing, and then it was one at least.
    const std::int32_t bases = bc / std::max(play_rules(session)->economy.base_refund(), 1);
    const bool german = session.language == Language::german;
    const std::string count = std::to_string(bases);
    const std::string_view unit = ui::money_unit(unit_language(session));
    const std::string words = german ? std::format("Bei {{}} ist kein Planet mehr frei. {} für {} {} verschrottet.",
                                                   bases == 1 ? "Die andere fertige Siedlungsbasis wird"
                                                              : count + " fertige Siedlungsbasen werden",
                                                   bc, unit)
                                     : std::format("No planet is left at {{}}. {} scrapped for {} {}.",
                                                   bases == 1 ? "The other finished settlement base is"
                                                              : count + " finished settlement bases are",
                                                   bc, unit);
    return render::font_text_with(words, {name});  // the star's name is in the font's own letters already
}

// A star asks for a planet: the choice box, and for a finished colony base that is closed without a planet the question
// whether to give it up for half its cost (NO: the box opens again).
std::unique_ptr<ui::Screen> star_choice(Session& session, ui::GalaxyMapScreen& map, const sim::ColoniseQuestion& q) {
    const bool base = q.ship == sim::kNoColoniseShip;
    // planet -1: none; building 11 gives back half its cost.
    auto settle = [&session, &map, q, base](std::int16_t planet) -> ui::Transition {
        const auto r = issue_command(session, sim::Command{.player = session.viewer,
                                                           .order = sim::SettleStar{.star = q.star, .planet = planet}});
        if (r.ok() && planet >= 0) {
            release_held_map(session);  // the original looks at stars and fleets anew when somebody has settled
        }
        refresh_map(session, map);
        if (r.ok()) {
            if (planet >= 0 && r.bc > 0 && rule_option_on(session, "fix.colony.base_needs_place")) {
                // The other finished bases found no planet any more: 1.31 pays them back without a word.
                session.pending_reports.push_back(bases_scrapped_text(session, q.star, r.bc));
            }
            if (planet >= 0 && (!q.outpost || outpost_names_star(session))) {
                session.pending_landing = static_cast<std::uint16_t>(planet);
            }
            if (planet >= 0 && !q.outpost) {
                start_new_colony(session, static_cast<std::uint16_t>(planet));
            }
            map.set_start_prompt([&session](ui::GalaxyMapScreen& self) { return turn_prompt(session, self); });
        } else if (no_room_to_settle(session, r)) {
            tell_no_room(session, q.star, base);
            arm_turn_windows(session, map);
        } else {
            settlers_refused(session, map, q.star);
        }
        return ui::Transition::pop();
    };
    auto close = [&session, &map, q, base, settle]() -> ui::Transition {
        auto boxes = base ? map_boxes(session) : std::nullopt;
        if (!boxes) {
            return settle(-1);
        }
        const std::string text = format_game_text(boxes->r(kRStringGiveUpBase),
                                                  std::array<FormatArg, 1>{play_rules(session)->economy.base_refund()});
        auto question =
            std::make_unique<ui::ConfirmBoxScreen>(boxes->confirm, boxes->fonts, text, nullptr, ui::kQuestionTextBase);
        question->set_follow_up([&session, &map, q, settle](bool yes) -> ui::Transition {
            OPENMOO2_LOG_DEBUG("app", "star_choice: give up building 11 at star {}: {}", q.star, yes);
            if (yes) {
                return settle(-1);
            }
            auto again = open_at_star(session, q.star, ui::kPopupSize, star_choice(session, map, q));
            return again ? ui::Transition::push(std::move(again)) : ui::Transition::stay();
        });
        return ui::Transition::replace(std::move(question));
    };
    return planet_choice(
        session, q.star, q.outpost,
        q.outpost ? kEChooseOutpost
        : base    ? kEChooseBase
                  : kEChooseColonyShip,
        [settle](std::uint16_t planet) { return settle(static_cast<std::int16_t>(planet)); }, close);
}

// The question of one ship that arrived with a colonise order; without a set planet the planet choice.
ui::Transition colonise_question(Session& session, ui::GalaxyMapScreen& map, const sim::ColoniseQuestion& q) {
    if (q.planet == sim::kNoColonisePlanet) {
        auto choice = open_at_star(session, q.star, ui::kPopupSize, star_choice(session, map, q));
        return choice ? ui::Transition::push(std::move(choice)) : ui::Transition::stay();
    }
    const auto boxes = map_boxes(session);
    if (!boxes) {
        return ui::Transition::stay();
    }
    const std::string planet_name = planet_display_name(session, q.star, q.planet);
    const std::string question =
        format_game_text(boxes->r(q.outpost ? kRStringOutpostQuestion : kRStringColoniseQuestion),
                         std::array<FormatArg, 1>{std::string_view{planet_name}});
    auto answer = [&session, &map, q](bool yes) {
        OPENMOO2_LOG_DEBUG("app", "colonise_question: ship {}, planet {}, outpost {}: yes={}", q.ship, q.planet,
                           q.outpost, yes);
        const auto r = issue_command(
            session, sim::Command{.player = session.viewer, .order = sim::ColoniseShip{.ship = q.ship, .accept = yes}});
        if (r.ok() && yes) {
            release_held_map(session);  // as in star_choice
        }
        refresh_map(session, map);
        if (no_room_to_settle(session, r)) {
            tell_no_room(session, q.star, false);
            arm_turn_windows(session, map);
            return;
        }
        if (!r.ok()) {
            settlers_refused(session, map, q.star);
            return;
        }
        // A colony YES shows the landing scene, the star name prompt and the colony screen first (a report of the
        // arrival follows when the colony screen is left, verified 2026-12-17).
        if (yes && (!q.outpost || outpost_names_star(session))) {
            session.pending_landing = q.planet;
        }
        if (yes && !q.outpost) {
            start_new_colony(session, q.planet);
        }
        // The question after this one (or the research box) follows on the next tick of the map.
        map.set_start_prompt([&session](ui::GalaxyMapScreen& self) { return turn_prompt(session, self); });
    };
    return ui::Transition::push(std::make_unique<ui::ConfirmBoxScreen>(boxes->confirm, boxes->fonts, question,
                                                                       std::move(answer), ui::kQuestionTextBase));
}

// The size of the picture and of the boxes over it, to see whether the window has changed.
using PictureNow = std::pair<render::Size, ui::BoxScale>;

// The panel of the ships of `fleet` that are still there comes back over the map, with no ship marked.
void reopen_panel(Session& session, const std::string& name, ui::GalaxyMapScreen& map, render::Point anchor,
                  render::Point place, const std::vector<std::uint16_t>& fleet, const PictureNow& seen) {
    constexpr std::uint8_t kLastMapMode = 2;  // orbit, in transit, ordered; a ship used up has a mode of its own
    const auto left =
        std::ranges::find_if(fleet, [&](std::uint16_t slot) { return session.save->ships[slot].mode <= kLastMapMode; });
    if (left == fleet.end()) {
        OPENMOO2_LOG_TRACE("app", "reopen_panel: none of {} ships left", fleet.size());
        return;
    }
    map.set_start_prompt(
        [&session, name, anchor, place, seen, slot = *left](ui::GalaxyMapScreen& self) -> ui::Transition {
            const auto icon = save::fleet_of_slot(*session.save, self.view(), slot);
            // Another window size since the panel went: it opens where its fleet stands now (#2599), on the side it
            // stood on (#2835).
            const bool moved =
                session.program_is_remake() && (seen.first != self.whole_picture() || seen.second != self.box_scale());
            ui::Transition panel =
                icon ? open_fleet_panel(session, name, self, *icon, moved ? self.panel_anchor(*icon) : anchor)
                     : ui::Transition::stay();
            if (auto* box = dynamic_cast<ui::FleetPanel*>(panel.next.get())) {
                box->clear_marks();
                if (box->stand_on(ui::side_of_map_box(place)) && !moved) {
                    box->set_place(place);
                }
            }
            return panel;
        });
}

// ENGAGE: the fleets of the empire at the star no longer hold their fire; the panel stays, the button goes.
ui::Transition engage_from_panel(Session& session, const std::string& name, ui::GalaxyMapScreen& map,
                                 ui::FleetPanel& panel) {
    const std::uint16_t slot = panel.slots().front();
    const auto icon = save::fleet_of_slot(*session.save, map.view(), slot);
    OPENMOO2_LOG_DEBUG("app", "engage_from_panel: ship {}", slot);
    if (!icon) {
        return ui::Transition::stay();
    }
    const auto r = issue_command(
        session, sim::Command{.player = session.viewer,
                              .order = sim::EngageStar{static_cast<std::uint8_t>(map.view().fleets[*icon].star)}});
    if (auto next = r.ok() ? panel_view_of_ship(session, name, slot) : std::nullopt) {
        panel.show(std::move(*next));
    }
    return ui::Transition::stay();
}

// The transport button: the marked transports unload at an own colony the player picks, as many as its barracks take.
ui::Transition unload_from_panel(Session& session, const std::string& name, ui::GalaxyMapScreen& map,
                                 render::Point anchor, const ui::FleetPanel& panel) {
    constexpr std::uint8_t kTransportKind = 2;
    // In the order of the panel's cells: so they land (docs/re/fleet-panel.md, #1652).
    std::vector<std::uint16_t> ships;
    for (const std::uint16_t slot : panel.marked_slots()) {
        if (std::ranges::any_of(panel.view().ships,
                                [&](const sim::FleetsShip& s) { return s.slot == slot && s.kind == kTransportKind; })) {
            ships.push_back(slot);
        }
    }
    if (ships.empty()) {
        // The original prints the neighbouring text about multi-player games here, its own text is never used.
        return note_box(session, h_text_of(session, no_transport_string(session)), ui::kNoticeMapShift);
    }
    OPENMOO2_LOG_DEBUG("app", "unload_from_panel: {} marked transports at star {}", ships.size(), panel.view().star);
    const std::uint16_t star = panel.view().star;
    const std::vector<std::uint16_t> fleet = panel.slots();
    auto reopen = [&session, name, &map, anchor, place = panel.place(), fleet,
                   seen = PictureNow{map.whole_picture(), map.box_scale()}] {
        reopen_panel(session, name, map, anchor, place, fleet, seen);
    };
    auto pick = [&session, &map, reopen, ships](std::uint16_t planet) -> ui::Transition {
        const std::uint16_t colony = session.save->planets[planet].colony;
        const sim::CommandResult r = issue_command(
            session,
            sim::Command{.player = session.viewer, .order = sim::UnloadTransports{.colony = colony, .ships = ships}});
        refresh_map(session, map);
        reopen();
        constexpr std::uint8_t kLastMapMode = 2;  // a transport that has landed has a mode of its own
        const auto stay = std::ranges::count_if(
            ships, [&](std::uint16_t slot) { return session.save->ships[slot].mode <= kLastMapMode; });
        // Remake: the original lands as many as the barracks take and says nothing about the others.
        if (r.ok() && stay > 0 && session.program_is_remake()) {
            if (const auto boxes = map_boxes(session)) {
                const std::string words =
                    session.language == Language::german
                        ? std::format("Die Kasernen dort sind voll. Transporter noch im Orbit: {}.", stay)
                        : std::format("The barracks there are full. Transports still in orbit: {}.", stay);
                return ui::Transition::replace(std::make_unique<ui::NoticeBoxScreen>(
                    boxes->notice, boxes->fonts, render::utf8_to_font_text(words), ui::kNoticeTextBaseMap));
            }
        }
        return ui::Transition::pop();
    };
    auto close = [reopen]() -> ui::Transition {
        reopen();
        return ui::Transition::pop();
    };
    auto choice = planet_choice(session, star, false, kEChooseTroops, std::move(pick), std::move(close));
    if (!choice) {
        return ui::Transition::stay();
    }
    map.set_selected_fleet(std::nullopt);
    show_star_of_window(session, star);
    return ui::Transition::replace(std::move(choice));
}

// The attack button: the marked ships leave through the portal after a YES.
ui::Transition attack_from_panel(Session& session, const std::string& name, ui::GalaxyMapScreen& map,
                                 ui::FleetPanel& panel, const std::shared_ptr<ShownFleet>& shown) {
    constexpr std::size_t kHSendOne = 0xE4, kHSendMany = 0xE5, kHNoShips = 0xE6;
    std::vector<std::uint16_t> ships = panel.marked_slots();
    if (ships.empty()) {
        return warning_box(session, h_text_of(session, kHNoShips));
    }
    const auto count = static_cast<std::int32_t>(ships.size());
    std::string question =
        format_game_text(h_text_of(session, count == 1 ? kHSendOne : kHSendMany), std::array<FormatArg, 1>{count});
    return question_box(session, std::move(question), [&session, name, &map, &panel, ships, shown](bool yes) {
        OPENMOO2_LOG_DEBUG("app", "attack_from_panel: {} ships through the portal: yes={}", ships.size(), yes);
        const auto fleet = panel.slots();
        const auto stays = std::ranges::find_if(
            fleet, [&](std::uint16_t slot) { return std::ranges::find(ships, slot) == ships.end(); });
        const auto unmarked =
            stays != fleet.end() ? std::optional{static_cast<std::size_t>(stays - fleet.begin())} : std::nullopt;
        const std::uint16_t next_ship = shown_after_order(session, fleet, unmarked, 0);
        if (yes &&
            issue_command(session, sim::Command{.player = session.viewer, .order = sim::PortalAttack{ships}}).ok()) {
            refresh_map(session, map);
            if (auto next = panel_view_of_ship(session, name, next_ship)) {
                const auto icon = save::fleet_of_slot(*session.save, map.view(), next_ship);
                map.set_selected_fleet(icon);
                shown->show(icon, next_ship);
                panel.show(std::move(*next));
            }
            panel.clear_marks();
        }
        return ui::Transition::stay();
    });
}

// ENGAGE, transport and attack buttons of the fleet panel.
ui::Transition press_war_button(Session& session, const std::string& name, ui::GalaxyMapScreen& map,
                                render::Point anchor, ui::FleetPanel& panel, ui::PanelButton button,
                                const std::shared_ptr<ShownFleet>& shown) {
    if (!session.save || panel.view().ships.empty()) {
        return ui::Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("app", "press_war_button: button {}", static_cast<int>(button));
    switch (button) {
        case ui::PanelButton::engage:
            return engage_from_panel(session, name, map, panel);
        case ui::PanelButton::transport:
            return unload_from_panel(session, name, map, anchor, panel);
        case ui::PanelButton::attack:
            return attack_from_panel(session, name, map, panel, shown);
        default:
            return ui::Transition::stay();
    }
}

// The colonise and outpost buttons of the fleet panel (docs/re/fleet-panel.md): the panel goes, the planet choice of
// the fleet's star opens, the first ship of the kind founds, marked or not; then the panel of the ships that stay
// comes back with no ship marked (verified 2026-12-19).
ui::Transition settle_from_panel(Session& session, const std::string& name, ui::GalaxyMapScreen& map,
                                 render::Point anchor, render::Point place, bool outpost,
                                 const std::vector<std::uint16_t>& fleet) {
    if (!session.save || fleet.empty() || fleet.front() >= session.save->ships.size()) {
        return ui::Transition::stay();
    }
    const std::uint16_t star = session.save->ships[fleet.front()].star_or_trip;
    constexpr std::size_t kShipKindByte = 0x11;
    std::optional<std::uint16_t> founder;
    for (const std::uint16_t slot : fleet) {
        if (!founder && session.save->ships[slot].raw[kShipKindByte] == (outpost ? 4 : 1)) {
            founder = slot;
        }
    }
    OPENMOO2_LOG_DEBUG("app", "settle_from_panel: star {}, outpost {}, ship {}", star, outpost,
                       founder ? static_cast<int>(*founder) : -1);
    auto reopen = [&session, name, &map, anchor, place, fleet,
                   seen = PictureNow{map.whole_picture(), map.box_scale()}] {
        reopen_panel(session, name, map, anchor, place, fleet, seen);
    };
    auto pick = [&session, &map, founder, outpost, reopen](std::uint16_t planet) -> ui::Transition {
        if (!founder) {
            reopen();
            return ui::Transition::pop();
        }
        const auto r = issue_command(
            session,
            sim::Command{.player = session.viewer,
                         .order = sim::FoundByShip{.ship = *founder, .planet = static_cast<std::int16_t>(planet)}});
        if (r.ok() && !outpost) {
            start_new_colony(session, planet);
        }
        refresh_map(session, map);
        reopen();
        if (no_room_to_settle(session, r)) {
            if (const auto boxes = map_boxes(session)) {
                return ui::Transition::replace(std::make_unique<ui::NoticeBoxScreen>(
                    boxes->notice, boxes->fonts, no_room_text(session, NoRoomFor::ship), ui::kNoticeTextBaseMap));
            }
        }
        if (r.ok() && (!outpost || outpost_names_star(session))) {
            ui::Transition landing = landing_scene(session, planet, true);
            if (landing.next) {
                return ui::Transition::replace(std::move(landing.next));
            }
        }
        return ui::Transition::pop();
    };
    auto close = [reopen]() -> ui::Transition {
        reopen();
        return ui::Transition::pop();
    };
    auto choice =
        planet_choice(session, star, outpost, outpost ? kEChooseOutpost : kEChooseColonyShip, std::move(pick), close);
    if (!choice) {
        return ui::Transition::stay();
    }
    map.set_selected_fleet(std::nullopt);
    show_star_of_window(session, star);
    return ui::Transition::replace(std::move(choice));
}

// The notice after the landing scene and the prompt's title (docs/re/colonise-question.md "The landing scene").
constexpr std::size_t kEJustColonised = 0x40;    // the new colony notice, with the planet name
constexpr std::size_t kHStarNamePrompt = 0x100;  // the star name prompt's title for a colony's star
constexpr std::size_t kColonyClimateOffset = 0xE2;

// The colony screen of a colony just founded, with the original's notice on entry over it (the colony's pending
// notice code -39, which the ColoniseShip command already cleared like the original's screen does).
ui::Transition new_colony_screen(Session& session, std::uint16_t colony, const std::string& planet_name) {
    OPENMOO2_LOG_DEBUG("app", "new_colony_screen: colony {}", colony);
    auto screen = open_colony_screen(session, colony);
    if (!screen) {
        tell_lost_window(session, "screen of a new colony", screen.error());
        return ui::Transition::pop();
    }
    if (auto* colony_screen = dynamic_cast<ui::ColonyScreen*>(screen->get())) {
        colony_screen->set_opening([&session, planet_name]() -> ui::Transition {
            auto art = ui::load_notice_box_art(*session.assets);
            auto fonts = session.assets->fonts();
            auto e = session.assets->e_strings();
            if (!art || !fonts || !e) {
                OPENMOO2_LOG_WARN("app", "new colony notice: {}",
                                  !art     ? art.error()
                                  : !fonts ? fonts.error()
                                           : e.error());
                return ui::Transition::stay();
            }
            auto format = (*e)->at(kEJustColonised);
            const std::string text = format_game_text(format ? std::string_view{*format} : std::string_view{},
                                                      std::array<FormatArg, 1>{std::string_view{planet_name}});
            return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(*art, *fonts, text, ui::kNoticeTextBase));
        });
    }
    return ui::Transition::replace(std::move(*screen));
}

// Whether the colony was founded by a button on the map: its notice is unread then, while the answer to the question
// after a turn clears it. It tells a landing that a loaded save goes on with where to end (#1145).
bool landed_from_map(const Session& session, std::uint16_t planet) {
    return session.save && planet < session.save->planets.size() &&
           save::colony_notice(*session.save, session.save->planets[planet].colony) == save::kNoticeFounded;
}

// Whether the star's name is asked for after an outpost was founded, too: in the original only with the animations off
// (docs/re/colonise-question.md, #1640). Classic does the same; the Remake asks after a colony alone.
bool outpost_names_star(const Session& session) {
    return session.program_is_classic() && !session.options.animations;
}

// The landing scene of the colony on `planet` (docs/re/colonise-question.md "The landing scene"): the scene, then,
// when this colony is the only colonised body of the star, the star name prompt (ACCEPT sends NameStar), then the
// colony screen with the notice of the new colony. With the "animations" switch of the GAME menu off there is no scene:
// the prompt comes at once. After the fleet panel's button (`back_to_map`) the galaxy map comes back instead of the
// colony screen; the notice waits for the next visit.
ui::Transition landing_scene(Session& session, std::uint16_t planet, bool back_to_map) {
    if (!session.save || !session.assets || planet >= session.save->planets.size()) {
        return ui::Transition::stay();
    }
    const save::Planet& p = session.save->planets[planet];
    if (p.colony >= session.save->colonies.size() || p.star >= session.save->stars.size()) {
        OPENMOO2_LOG_WARN("app", "landing: planet {} has no colony (colony word {:#06x})", planet, p.colony);
        return ui::Transition::stay();
    }
    const std::uint16_t colony = p.colony;
    const std::uint8_t star = p.star;
    const save::Colony& c = session.save->colonies[colony];
    if (c.raw[save::kColonyOutpostOffset] != 0) {  // an outpost has no scene and no screen: only the question
        if (!outpost_names_star(session)) {        // switched over since, by a save that was loaded
            return ui::Transition::stay();
        }
        back_to_map = true;
    }
    const std::uint8_t climate = c.raw[kColonyClimateOffset];
    const std::string planet_name = planet_display_name(session, star, planet);
    ui::LandingFacts facts{.planet_name = planet_name,
                           .race = shown_race(session, *session.save, c.owner),
                           .size = p.size,
                           .climate = climate,
                           .richness = p.richness,
                           .gravity = p.gravity,
                           .special = p.special,
                           .max_population = 0,
                           .comma = session.assets->language() == static_cast<unsigned>(DataLanguage::italian)};
    if (session.rules) {
        if (auto list = save::to_colonies_list_view(*session.save, c.owner, play_rules(session)->economy,
                                                    session.save_name, session_view_options(session))) {
            for (const auto& row : list->rows) {
                if (row.colony == colony) {
                    facts.max_population = row.max_population;
                }
            }
        }
    }
    // The original asks for a name only when the new colony is the star's only colonised body.
    int colonised = 0;
    for (const std::uint16_t number : session.save->stars[star].orbit) {
        colonised += number < session.save->planets.size() && session.save->planets[number].colony != 0xFFFFU ? 1 : 0;
    }
    // A save made from here on, until the scene and the prompt are over, has the landing still to come (#1145).
    OpenWindow here = before_window(session);
    here.waiting.landing = planet;
    window_opened(session, std::move(here));
    const auto to_colony = [&session, colony, star, planet, back_to_map]() {
        session.open_window.reset();
        // The name as it is now: the player may have given the star another one (#1444).
        return back_to_map ? ui::Transition::pop()
                           : new_colony_screen(session, colony, planet_display_name(session, star, planet));
    };
    auto done = [&session, star, colonised, to_colony]() -> ui::Transition {
        if (colonised != 1) {
            return to_colony();
        }
        auto prompt_art = ui::load_home_prompt_art(*session.assets, kHStarNamePrompt);
        if (!prompt_art || !session.save) {
            OPENMOO2_LOG_WARN("app", "star name prompt: {}", prompt_art ? "no save" : prompt_art.error());
            return to_colony();
        }
        auto accept = [&session, star, to_colony](const std::string& name) -> ui::Transition {
            // What was typed is not logged.
            OPENMOO2_LOG_DEBUG("app", "star name prompt: star {} named", star);
            (void)issue_command(
                session, sim::Command{.player = session.viewer, .order = sim::NameStar{.star = star, .name = name}});
            return to_colony();
        };
        auto box = std::make_unique<ui::HomeStarPromptScreen>(*prompt_art, session.save->stars[star].name,
                                                              std::move(accept), ui::kLandingPromptPlace);
        box->set_original_field(session.program_is_classic());
        if (session.program_is_remake()) {
            box->set_name_kept(to_colony);  // the same as the scene does when the prompt over it closes
        }
        return ui::Transition::push(std::move(box));
    };
    auto art = ui::load_landing_art(*session.assets, climate, p.scenery);
    auto e = session.assets->e_strings();
    if (session.options.animations && (!art || !e) && !back_to_map) {
        tell_lost_window(session, "landing scene", !art ? art.error() : e.error());
    }
    if (!session.options.animations || !art || !e) {
        // Over the map, which has nothing to replace and must not close.
        ui::Transition next = done();
        if (next.kind == ui::Transition::Kind::pop) {
            return ui::Transition::stay();
        }
        return next.kind == ui::Transition::Kind::replace ? ui::Transition::push(std::move(next.next))
                                                          : std::move(next);
    }
    ui::LandingTexts texts = ui::landing_texts(**e, facts);
    auto sound = [&session](const audio::EffectOrder& order) { session.pending_effects.push_back(order); };
    session.shown_colony = colony;
    OPENMOO2_LOG_INFO("app", "landing scene: colony {} on planet {} (climate {}, scenery {}), name prompt {}", colony,
                      planet, climate, p.scenery, colonised == 1 ? "yes" : "no");
    return ui::Transition::push(
        std::make_unique<ui::LandingScreen>(*art, std::move(texts), std::move(done), to_colony, std::move(sound)));
}

}  // namespace

void refresh_map_view(Session& session, ui::Screen& map) {
    if (auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(&map)) {
        refresh_map(session, *galaxy);
    }
}

// Sets the map's start prompt when something waits for the player (reports, windows, a colonise question).
void arm_research_prompt(Session& session, ui::Screen& map) {
    auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(&map);
    if (galaxy == nullptr || !session.save) {
        return;
    }
    bool pending = waiting_windows(session) || session.pending_landing;
    if (auto state = save::to_turn_state(*session.save, session.save_name)) {
        pending = pending ||
                  sim::next_colonise_question(*state, session.viewer, settlers_asked_together(session)).has_value();
    }
    if (pending || turn_windows_wait(session)) {
        galaxy->set_start_prompt([&session](ui::GalaxyMapScreen& self) { return turn_prompt(session, self); });
    }
}

namespace {

// The help the Remake tells in its own words, because the original's says something else than the game does. In the
// language of the data, like the box around it: German, or English for every other data, because the Remake speaks no
// third language. Classic keeps the original's text.
void set_own_help(Session& session) {
    if (session.program_is_classic() || !session.rules) {
        session.assets->set_own_help({});
        return;
    }
    constexpr std::size_t kHullNames = 542, kHulls = 6;  // the hull classes in the technology name table
    if (const auto names = session.assets->tech_names(); !names || (*names)->size() < kHullNames + kHulls) {
        OPENMOO2_LOG_WARN("app", "the help of the minefield stays the original's: no names of the hull classes");
        return;
    }
    constexpr unsigned kGermanData = 1;
    const Language language = session.assets->language() == kGermanData ? Language::german : Language::english;
    // The rules are asked for at every look: the data stay open when a game with other numbers follows (#2275).
    session.assets->set_own_help([&session, language](std::size_t record) -> std::optional<std::string> {
        if (record != sim::kBuildingHelpRecord[ui::kMinefieldBuilding] || !session.rules) {
            return std::nullopt;
        }
        const auto names = session.assets->shown_tech_names();  // the mods may change while the data stay open
        if (!names) {
            return std::nullopt;
        }
        std::array<std::string, kHulls> hulls;
        std::copy_n((*names)->begin() + kHullNames, hulls.size(), hulls.begin());
        return ui::minefield_help(play_rules(session)->combat, hulls, language);
    });
}

}  // namespace

std::unique_ptr<content::DataFiles> open_data_files(const Session& session, const std::filesystem::path& dir) {
    auto files = std::make_unique<content::DataFiles>(dir);
    files->choose_language(session.data_language);
    return files;
}

// The ui assets of the open data folder; the language follows the data unless --lang chose one.
void open_assets(Session& session) {
    constexpr unsigned kGermanData = 1;
    session.assets = std::make_unique<ui::Assets>(*session.files, session.program_is_classic());
    if (!session.language_chosen) {
        session.language = session.assets->language() == kGermanData ? Language::german : Language::english;
    }
    set_own_help(session);
    // What the colour signs add (banner names, class letters) speaks the same language, from the first picture on
    // (#522).
    ui::set_access_language(session.language);
    use_natural_names(session);
    if (session.name_things) {
        session.name_things();
    }
}

// After a load: the home star name prompt at turn 0, else the turn's reports when this player has not seen them.
void arm_loaded_reports(Session& session, ui::Screen& map) {
    constexpr std::size_t kReportsAt = save::kReportsDoneOffset - save::kTailOffset;
    if (!session.save || session.viewer >= session.save->players.size() || session.save->tail.size() <= kReportsAt) {
        return;
    }
    if (save::full_stardate(*session.save) == 35000) {
        // The original asks for the home star's name at turn 0, after a load as well as after a new game. A landing at
        // turn 0 was beside the home world, so it has no name to ask for and does not come again.
        session.pending_landing.reset();
        // Show the campaign briefing again before asking for the name.
        if (arm_loaded_briefing(session, map)) {
            return;
        }
        if (auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(&map)) {
            ask_behind_reports(session, *galaxy,
                               [&session](ui::GalaxyMapScreen& self) { ask_loaded_home_star_name(session, self); });
        }
        return;
    }
    // One bit per player in the save: reports read.
    const bool through = save::reports_done(*session.save, session.viewer);
    // The bit knows only what stands in the game: news, reports, the summary (#554) or a landing (#1145) may still
    // wait.
    if (!through || waiting_windows(session) || session.pending_landing) {
        arm_research_prompt(session, map);
    }
}

namespace {

// Classic: whether the hall of fame has no file yet, so that the original would fill its table (0x9F540). A run that
// keeps the table in memory only has none to miss.
bool needs_default_hall(const Session& session) {
    std::error_code ec;
    return session.program_is_classic() && !session.hall_file.empty() && !session.default_hall &&
           !std::filesystem::exists(session.hall_file, ec);
}

// That table with the races and rulers of the player's data.
std::optional<sim::HallOfFame> make_default_hall(Session& session, sim::Rng& rng) {
    if (!session.files || !session.assets) {
        return std::nullopt;
    }
    auto data = content::load_new_game_data(*session.files);
    auto e_strings = session.assets->data_e_strings();
    if (!data || !e_strings) {
        OPENMOO2_LOG_WARN("app", "hall of fame: no default table: {}", !data ? data.error() : e_strings.error());
        return std::nullopt;
    }
    constexpr std::size_t kRaceNameString = 645;
    std::vector<std::string> races;
    for (std::size_t r = 0; r < sim::kRaceCount; ++r) {
        auto name = (*e_strings)->at(kRaceNameString + r);
        races.push_back(name ? std::string{*name} : std::string{});
    }
    return sim::HallOfFame::defaults(rng, races, data->ruler_names);
}

// The numbers of the score screens for the empires that ended the game (docs/re/council.md section 9a); the race-pick
// cost record is the player's own data (RACESTUF entry 6; the turn does not start without it), zero costs without a
// data folder.
void prepare_end_of_game(Session& session, const sim::TurnState& state, const GameEnd& end) {
    session.game_end = end;
    session.end_scores.clear();
    // The original makes the default table before the icon rows are drawn by lot, from the same generator.
    std::unique_ptr<sim::TurnState> drawn;
    if (needs_default_hall(session)) {
        drawn = std::make_unique<sim::TurnState>(state);
        session.default_hall = make_default_hall(session, drawn->rng);
    }
    std::array<std::uint8_t, 64> costs{};
    if (session.files) {
        if (auto entry = session.files->entry("RACESTUF.LBX", 6)) {
            std::copy_n(entry->begin(), std::min<std::size_t>(entry->size(), costs.size()), costs.begin());
        } else {
            OPENMOO2_LOG_WARN("app", "score: race cost record not read ({}), the score uses zero costs", entry.error());
        }
    }
    // A game of the Remake counts the prices it is played with: a mod may have changed them (#1886, #2019).
    if (session.game_is_remake()) {
        costs = sim::race_cost_record(play_rules(session)->picks_again.race);
    }
    for (const int who : end.score_empires) {
        session.end_scores.push_back(sim::make_score_view(drawn ? *drawn : state, play_rules(session)->endgame, costs,
                                                          who, rule_option_on(session, "fix.ui.score_icons")));
    }
}

}  // namespace

// The scale the player left the map at, when the turn reads it (#1233): only in Classic, as the original, and not with
// the repair. 0 = the whole galaxy.
int zoom_of_turn(const Session& session) {
    if (session.game_is_remake() || session.map_zoom.scale == 0 ||
        rule_option_on(session, "fix.events.arrival_without_zoom")) {
        return 0;
    }
    const auto block = save::read_galaxy_block(*session.save, session.save_name);
    return block ? std::min(session.map_zoom.scale, block->whole_galaxy_scale) : 0;
}

namespace {

// The turn state of the loaded save with everything the turn needs from the player's data.
struct PreparedTurn {
    std::unique_ptr<sim::TurnState> state;
    std::shared_ptr<const PlayRules> rules;
};

Expected<PreparedTurn, std::string> prepare_turn(Session& session) {
    // The state and rules of the turn from the save, with everything that is not stored in it.
    if (!session.save || !session.rules) {
        return Unexpected<std::string>{"end turn: no save or rule tables are loaded"};
    }
    look_for_missing_file(session);
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state) {
        return Unexpected<std::string>{state.error().message};
    }
    PreparedTurn prepared{std::make_unique<sim::TurnState>(std::move(*state)), play_rules(session)};
    sim::TurnState& ts = *prepared.state;
    // Everything the turn takes from the player's data, before anything of the turn happens: without one of the files
    // it does not run, and the game stays as it is (#541). The nebula pictures are not in a save; the texts go into the
    // designs of the computer players and the names of new ships; the battles calculate with the explosions' sizes.
    for (auto* fill : {&fill_nebulae, &fill_ship_texts, &fill_ship_names, &fill_effect_pictures}) {
        if (const std::string error = fill(session, ts); !error.empty()) {
            return Unexpected<std::string>{std::format("end turn: {}", error)};
        }
    }
    if (const std::string error = check_report_data(session); !error.empty()) {
        return Unexpected<std::string>{std::format("end turn: {}", error)};
    }
    fill_battle_texts(session, ts);
    // Sales held back between the seats take effect (#2099). Found by the star's bit, not by the notes, which are only
    // for what is shown: a recording plays a turn without them. Nothing happens where nothing is held.
    const bool may_hold = hotseat_game(session) || !session.save->before_orders.colonies.empty();
    for (int c = 0; may_hold && session.game_is_remake() && c < ts.num_colonies; ++c) {
        sim::release_held_interdiction(ts, *prepared.rules, c);
    }
    ts.invaders.prices = session.invader_prices;
    if (const int zoom = zoom_of_turn(session); zoom != 0) {
        OPENMOO2_LOG_DEBUG("app", "end turn: the map is zoomed to scale {} (the whole galaxy: {})", zoom, ts.map_scale);
        ts.map_scale = zoom;
    }
    return prepared;
}

}  // namespace

namespace {

// The turn's hooks, with a note of every question to the player whose answer changes the game.
sim::TurnHooks watch_decisions(const sim::TurnHooks& hooks, bool& decided) {
    sim::TurnHooks out = hooks;
    const auto watch = [&decided](auto& hook) {
        if (hook) {
            hook = [&decided, inner = hook](auto&&... args) {
                decided = true;
                return inner(std::forward<decltype(args)>(args)...);
            };
        }
    };
    watch(out.tactical_play);
    watch(out.battle_target);
    watch(out.colony_choice);
    watch(out.colony_bombing);
    watch(out.monster_demand);
    watch(out.battle_speech);  // decides nothing, but the turn draws with it
    watch(out.tactical_battle);
    watch(out.council_vote);
    return out;
}

}  // namespace

// The whole turn end: auto-saves, the turn's rules on a copy of the game, the end-of-game checks, the reports and
// the writes. Returns "" or what failed; hooks ask the player during the turn.
std::string end_turn(Session& session, const sim::TurnHooks& hooks) {
    OPENMOO2_LOG_SCOPE("app::end_turn", "save={}", session.save_name);
    if (session.door) {
        return "end turn: the game runs at another computer, here is only a copy";
    }
    if (session.campaign && sim::question_waits(session.campaign->mission, session.campaign->state)) {
        return "end turn: a question of the campaign waits for its answer";
    }
    if (mod_question_waits(session)) {
        return mod_question_waits_text(session);
    }
    auto prepared = prepare_turn(session);
    const auto turn_started = std::chrono::steady_clock::now();
    if (!prepared) {
        return prepared.error();  // nothing has changed yet, the orders can still be taken back
    }
    session.open_window.reset();
    session.loaded_windows.clear();
    session.lost_told.clear();
    session.idle_left_out.clear();
    session.settlers_wait.clear();
    session.new_ships_unread = {};
    session.undo.end_chain(UndoEnd::turn);  // nothing of this turn comes back, not even a half done one
    auto state = std::move(prepared->state);
    const sim::TurnRules& rules = *prepared->rules;
    // For the replay (#300): what the turn is given, and whether the player decides something in it.
    session.replay.catch_up(session);
    const auto before = session.save;
    // A turn that goes on after loading (#439) runs with the switches it was started with.
    const GameOptions switches = session.turn ? session.turn->options : turn_switches(session);
    const bool again = session.turn && session.turn->again;
    ReplayEntry recorded{.kind = ReplayEntry::Kind::turn,
                         .options = static_cast<std::uint16_t>(pack_game_options(switches) | 1U << kPackedNewsDrawn),
                         .council_winner = session.council_winner};
    bool decided = false;
    sim::TurnHooks watched = watch_decisions(hooks, decided);
    if (session.program_is_remake() && (again || person_elsewhere(session) || hooks.force_strategic)) {
        // A turn in progress follows its saved choices up to the open question, even with different seats.
        watched.force_strategic = [&session, &decided, force = hooks.force_strategic,
                                   battle = 0](const sim::BattleFight& f) mutable {
            ++battle;
            const auto& turn = session.turn;
            if (turn && turn->replaying) {
                const bool saved = std::ranges::binary_search(turn->calculated, battle);
                decided = decided || saved;
                return saved;
            }
            const auto away = [&session](int side) {
                return side >= 0 && sits_elsewhere(session, static_cast<std::size_t>(side));
            };
            const bool calculate = away(f.attacker) || away(f.defender) || (force && force(f));
            if (turn && calculate) {
                turn->calculated.push_back(battle);
            }
            // A recording has no seats on the line. Keep this turn's result.
            decided = decided || calculate;
            return calculate;
        };
    }
    // The script of a campaign map hears of the battles (#159); null in every other game.
    const std::unique_ptr<ScriptedTurn> script = ScriptedTurn::of(session);
    if (script) {
        script->listen(watched);
    }
    session.ground_combat_last = false;
    const std::shared_ptr<sim::HeldMap> held = watch_held_map(session, watched);
    state->council.winner = session.council_winner;
    const std::int64_t stardate_before = state->stardate;
    // The auto-save comes first and writes the state before the turn (turn_advance of the original: game modes 0 and 1,
    // stardate x 10 a multiple of 4, slot 10).
    OPENMOO2_LOG_DEBUG("app", "end turn: stardate {}.{}, player {}, game mode {}", stardate_before / 10,
                       stardate_before % 10, session.viewer, state->game_mode);
    std::string auto_save_error;
    const bool no_saves = campaign_forbids_saving(session);
    const bool classic_game = session.program_is_classic();
    if (!again && !no_saves && state->game_mode <= 1 &&
        (stardate_before % 4 == 0 || (session.auto_save_told != 0 && !classic_game))) {
        const bool known = session.own_files->second_place;
        auto_save_error = auto_save(session, stardate_before);
        if (session.own_files->second_place && !known) {
            tell_second_place(session);
        }
        if (auto_save_error.empty()) {
            session.auto_save_told = 0;
        } else if (!classic_game && !tell_again(session.auto_save_told, stardate_before)) {
            auto_save_error.clear();  // the log has it, and the player knows
        }
    }
    // Comfort setting (#161): an own slot before every turn end. A failure is logged, the turn goes on.
    bool tell_turn_save = false;
    if (!again && !no_saves && !session.turn_save_dir.empty()) {
        save::SaveFile copy = *session.save;
        copy.header.description = session.language == Language::german ? "Automatisch gespeichert" : "Auto-save";
        if (const std::string err =
                write_turn_save(session, session.turn_save_dir, session.comforts.autosave_slots, copy);
            !err.empty()) {
            OPENMOO2_LOG_WARN("app", "auto-save of every turn: {}", err);
            tell_turn_save = tell_again(session.turn_save_told, stardate_before);
        } else {
            OPENMOO2_LOG_INFO("app", "auto-save of every turn written to {}", log::path_str(session.turn_save_dir));
            session.turn_save_told = 0;
        }
    }
    // The tactical battles of step 25 (#187): the rule options, and the switches the last battle left, which are the
    // player's and in no save. Ship initiative is the player's in Classic and the game's in the Remake (#940). The pace
    // between normal and fast is only of the pictures: always the player's of now, also in a loaded turn (#2427).
    const bool half_before = session.program_is_remake() && session.options.battle.half_fast;
    {
        const BattleSwitches& on = switches.battle;
        state->tactical_settings = {.speed = on.fast ? 1 : 0,
                                    .legal_boxes = on.moves ? 1 : 0,
                                    .impact_warning = on.missile_warning ? 1 : 0,
                                    .shields = on.shields ? 1 : 0,
                                    .grid = on.grid ? 1 : 0,
                                    .initiative = switches.ship_initiative ? 1 : 0,
                                    .half_pace = half_before ? 1 : 0};
        state->tactical_options = prepared->rules->battle;
    }
    state->people_equal = session.game_is_remake() && hotseat_game(session);
    state->colonies_list_seen =
        session.game_is_classic() && save::colonies_list_seen(session.journal, save::full_stardate(*session.save));
    // The turn itself; afterwards the battle switches the player left are remembered.
    // A turn that goes on after loading begins with the job values it was started with (#1028).
    const bool given_jobs = again && session.turn->jobs;
    const sim::JobMemory jobs_before =
        given_jobs ? jobs_of_game(session, *session.turn->jobs) : jobs_remembered(session, *state, rules);
    const bool fresh_jobs = !given_jobs && !own_jobs(session);
    state->job_memory = jobs_before;
    state->story_map = session.campaign != nullptr;
    state->counts_for_campaign = session.campaign && session.campaign->mission.counts;  // battles and losses (#1814)
    RecordedTurn record{session, *state};  // the numbers and wars of the people's empires (#2416)
    const sim::TurnReport report = sim::run_turn(*state, rules, watched);
    if (session.turn && session.turn->replaying) {
        session.turn->missed = true;  // before anything of this turn reaches the session or a file
        return "end turn: the turn is over without coming to the place it was saved at";
    }
    const sim::TacticalSettings& left = state->tactical_settings;
    // Only what was switched in a battle: a turn that goes on after loading began with the switches of the save, and a
    // load never changes the player's.
    const BattleSwitches now{.fast = left.speed != 0,
                             .moves = left.legal_boxes != 0,
                             .missile_warning = left.impact_warning != 0,
                             .shields = left.shields != 0,
                             .grid = left.grid != 0,
                             .half_fast = left.half_pace != 0};
    BattleSwitches began = switches.battle;
    began.half_fast = half_before;
    const BattleSwitches kept = switches_after(session.options.battle, began, now);
    if (kept != session.options.battle) {
        session.options.battle = kept;
        if (session.remember_options) {
            session.remember_options(session.options);
        }
    }
    std::size_t ran = 0;
    for (const sim::StepRun& run : report.runs) {
        if (run.ran) {
            ++ran;
        }
    }
    if (!report.ok) {
        return std::format("end turn: {}", report.error);
    }
    // The end-of-game checks run after the turn routine, before the next player's dialogs (turn_advance).
    GameEnd end = check_game_end(*state, rules);
    // In a campaign its goals decide instead (#620).
    std::optional<CampaignTurn> campaign = campaign_turn(session, *state, end, rules, script.get());
    if (const std::string fault = script ? script->refusal(session) : std::string{}; !fault.empty()) {
        return fault;  // before anything of this turn reaches the session: it did not happen
    }
    if (campaign && (campaign->step.game_changed || !before->campaign_marks.empty())) {
        decided = true;  // the replay takes this turn as it was: it knows neither the campaign nor what it holds
    }
    // Then the scripts of mods (#2801), when the game goes on.
    std::optional<ModScriptsTurn> mod_scripts =
        end.over ? std::optional<ModScriptsTurn>{} : mod_scripts_turn(session, *state, rules);
    if (mod_scripts && !mod_scripts->refusal.empty()) {
        return mod_scripts->refusal;  // as above
    }
    decided = decided || (mod_scripts && mod_scripts->step.game_changed);  // as above
    OPENMOO2_LOG_DEBUG("app", "end check: over={} winner={} current={} players={} mode={} suppress={}", end.over,
                       state->council.winner, state->council.current, state->council.num_players, state->council.mode,
                       state->council.suppress_end);
    if (end.over) {
        // Now: the icon rows are drawn by lot, and the news of the turn, which the original never gets to, draw too.
        prepare_end_of_game(session, *state, end);
    }
    const bool seats = played_by_seats(session);
    note_news(session, seats);
    if (!seats) {  // several humans at one computer: every one's when he sits down (hotseat.cpp)
        collect_turn_reports(session, *state, sim::empires_ended(*state), sim::colonies_gone(*state));
    }
    std::vector<std::string> notices;  // shown like the other reports of the turn, never lost silently
    if (!auto_save_error.empty()) {
        OPENMOO2_LOG_WARN("app", "a report box about the failed auto-save is queued: {}", auto_save_error);
        notices.push_back(render::utf8_to_font_text(auto_not_saved_text(session)));
    }
    if (tell_turn_save) {
        notices.push_back(render::utf8_to_font_text(turn_not_saved_text(session)));
    }
    auto next = std::make_shared<save::SaveFile>(*session.save);
    if (auto err = save::apply_turn_state(*next, *state, session.save_name)) {
        session.game_end.reset();
        session.end_scores.clear();
        session.pending_reports.clear();  // of a turn that has not happened
        session.pending_news.clear();
        session.pending_invaders.reset();
        return err->message;
    }
    session.far_news.clear();  // of the turn before
    next->before_orders = {};
    decided = store_turn_messages(session, *next, *state) || decided;
    if (seats) {
        // Hot seat: the next round of seats begins.
        begin_seats(*next);
        keep_for_news(session, *next, *state);
        session.pending_reports.clear();
        keep_notices(session, std::move(notices));
    } else {
        std::ranges::move(notices, std::back_inserter(session.pending_reports));
    }
    if (!end.over) {
        tell_mind_control(session, *state);
        tell_destroyed_planets(session, *state);
        tell_lost_leaders(session, *state);
        tell_left_spies(session, *state);
    }
    session.council_winner = state->council.winner;
    for (const std::string& note : state->notes) {
        OPENMOO2_LOG_INFO("app", "turn note: {}", note);
    }
    OPENMOO2_LOG_INFO(
        "app", "turn ended: stardate {}.{} -> {}.{}, {} of {} steps ran, {} draws, {} effects, {} ms",
        stardate_before / 10, stardate_before % 10, state->stardate / 10, state->stardate % 10, ran, report.runs.size(),
        state->draws.size(), state->effects.size(),
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - turn_started).count());
    session.save = std::move(next);
    record.done(session, *state);
    remember_jobs(session, session.save, state->job_memory);
    // Also with the comforts off: what was lost in this turn keeps nothing of its plans (#2073).
    forget_lost_waits(session, before.get());
    forget_lost_scouts(session);
    note_joined_colonies(session, state->joined_colonies);
    note_arrivals(session, *before);
    if (campaign) {
        store_campaign_turn(session, std::move(*campaign));
    }
    if (mod_scripts) {
        store_mod_scripts_turn(session, std::move(*mod_scripts));
    }
    session.invader_prices = state->invaders.prices;
    ++session.revision;
    if (OwnFiles& own = *session.own_files; !own.declined.empty()) {  // he plays on: his answers count (#1122)
        session.options.declined_states =
            with_declined(session.options.declined_states, std::exchange(own.declined, {}));
        if (session.remember_options) {
            session.remember_options(session.options);
        }
    }
    recorded.over = end.over;
    if (decided) {
        recorded.kind = ReplayEntry::Kind::taken;
        if (session.invader_prices) {
            recorded.invader_prices = format_invader_prices(*session.invader_prices);
        }
    }
    if (!decided && !rules.small.fix_job_memory) {
        session.replay.jobs(session, jobs_before, fresh_jobs, state->job_memory);
    }
    session.replay.turned(session, std::move(recorded), *before);
    tell_replay_too_large(session);
    // The original plays only the button's click here (recorded, docs/re/game-audio.md); the sound is the Remake's own.
    if (session.program_is_remake()) {
        session.pending_effects.push_back({.effect = audio::Effect::new_turn});
    }
    if (end.over) {
        OPENMOO2_LOG_WARN("app", "the game is over after this turn ({}; final score of empire {})", end.reason,
                          end.score_empire);
        if (session.game_over_hook) {
            session.game_over_hook(end);
        }
    }
    if (!seats && !end.over) {
        bring_in_waiting(session);  // before the reports, so no colony with something to come asks for orders
        tell_scouts(session, run_scouts(session));
        if (waiting_windows(session) || turn_windows_wait(session)) {
            hold_new_ships(session, {report.players_before_reports, report.ships_before_reports},
                           {state->players, state->ships});
            if (held && !session.ground_combat_last) {
                held->owners = report.marks_before_reports;
                session.new_ships_unread.map = held;
            }
        }
    }
    record_turn_events(session);  // the message log (#293): reads only, so it is in the save written below
    if (!session.save_to.empty() && !no_saves) {
        if (std::string err = write_game_save(session, *session.save, session.save_to); !err.empty()) {
            return err;
        }
        OPENMOO2_LOG_INFO("app", "game written to {}", log::path_str(session.save_to));
    }
    session.undo.end_chain(UndoEnd::turn);  // also what the program ordered at the start of the new turn
    return {};
}

// The leaders screen; star: the star whose leader assignment it shows first.
save::WaitingHeroes waiting_heroes(const Session& session) {
    return session.program_is_classic() ? save::WaitingHeroes::listed : save::WaitingHeroes::hidden;
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_leaders_screen(Session& session,
                                                                       std::optional<std::int16_t> star) {
    OPENMOO2_LOG_SCOPE("app::open_leaders_screen", "viewer={}", session.viewer);
    if (!session.save || !session.assets || !session.rules) {
        return Unexpected<std::string>{"leaders screen: no save, data or rule tables are loaded"};
    }
    const std::shared_ptr<const sim::TurnRules> rules = play_rules(session);
    if (star && (*star < 0 || static_cast<std::size_t>(*star) >= session.save->stars.size())) {
        star.reset();  // nothing shown yet
    }
    auto view = save::to_leaders_view_after(*session.save, session.viewer, *rules, {}, session.save_name,
                                            star.value_or(-1), waiting_heroes(session), session_view_options(session));
    if (!view) {
        return Unexpected<std::string>{view.error().message};
    }
    show_names(session, *view);
    auto art = ui::load_leaders_art(*session.assets, *view, shown_leader_rules(session));
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto screen = std::make_unique<ui::LeadersScreen>(std::move(*view), std::move(*art));
    session.planets_fields->clear();  // the fields of this screen use the places, too (#2039)
    screen->set_original(session.program_is_classic());
    screen->fix_scroll_bar(rule_option_on(session, "fix.ui.fleet_scroll_bar"));
    if (star) {
        screen->open_at_star(*star);
    }
    if (session.program_is_classic()) {
        screen->keep_page(session.leaders_page);
    }
    // One visit is one order (docs/design/commands.md "Leaders"): every step is shown on a copy of the game, RETURN
    // sends them all.
    ui::LeadersHost host;
    // What the screen asks the program to do: ship window, preview of the steps, commit.
    host.assets = session.assets.get();
    host.note_box = session.program_is_classic();
    host.skill_help = skill_help(session, ui::BoxPlace::screen);
    auto opened = std::make_shared<std::shared_ptr<const save::SaveFile>>(session.save);
    // The ship's window lies over this screen, so the screen outlives it.
    host.ship_window = [&session, opened, shown = screen.get()](std::uint16_t ship,
                                                                const std::vector<sim::LeaderStep>& steps) {
        return open_ship_window(session, ship, steps, [&session, opened, shown] {
            *opened = session.save;
            shown->refresh();  // its ship list shows the new name (#280)
        });
    };
    host.star_shown = [&session](std::int16_t now) { session.shown_star = now; };
    host.extras = [&session] {
        return ui::LeadersExtras{.names = session.comforts.leader_names,
                                 .card = session.comforts.leader_card,
                                 .keys = session.comforts.screen_keys && session.remember_comforts != nullptr,
                                 .gifts = session.comforts.leader_gifts,
                                 .language = session.language,
                                 .data_language = static_cast<DataLanguage>(session.assets->language())};
    };
    host.keep_extras = [&session](const ui::LeadersExtras& extras) {
        ComfortFeatures comforts = session.comforts;
        comforts.leader_names = extras.names;
        comforts.leader_card = extras.card;
        if (session.remember_comforts) {
            session.remember_comforts(comforts);
        }
    };
    host.preview = [&session, rules, opened, shown_star = star.value_or(-1)](
                       const std::vector<sim::LeaderStep>& steps) -> std::optional<sim::LeadersView> {
        const log::Mark mark{"[preview, nothing is changed] "};
        auto next = save::to_leaders_view_after(**opened, session.viewer, *rules, steps, session.save_name, shown_star,
                                                waiting_heroes(session), session_view_options(session));
        if (!next) {
            OPENMOO2_LOG_WARN("app", "leader order not possible: {}", next.error().message);
            return std::nullopt;
        }
        show_names(session, *next);
        return std::move(*next);
    };
    host.commit = [&session](const std::vector<sim::LeaderStep>& steps) {
        const sim::Command command{.player = session.viewer, .order = sim::LeaderOrders{.steps = steps}};
        (void)issue_command(session, command);
        if (steps.empty()) {
            // A visit without an order is nothing to take back (#302); it stays when an order before it goes back.
            session.undo.absorb(session, [command](Session& s) { (void)issue_command(s, command); });
        }
    };
    screen->set_host(std::move(host));
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

// The diplomacy screen (RACES) with its audience, report, war, ignore and spy buttons.
Expected<std::unique_ptr<ui::Screen>, std::string> open_diplomacy_screen(Session& session) {
    OPENMOO2_LOG_SCOPE("app::open_diplomacy_screen", "viewer={}", session.viewer);
    if (!session.save || !session.assets || !session.rules) {
        return Unexpected<std::string>{"diplomacy screen: no save, data or rule tables are loaded"};
    }
    const auto rules = play_rules(session);
    auto view = save::to_races_view(*session.save, session.viewer, rules->economy, rules->research, rules->diplomacy,
                                    play_rules(session)->espionage);
    if (!view) {
        return Unexpected<std::string>{view.error().message};
    }
    auto art = ui::load_races_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto screen = std::make_unique<ui::RacesScreen>(std::move(*view), std::move(*art));
    screen->set_audience_handler([&session](const sim::RaceRow& row) -> ui::Transition {
        if (sits_elsewhere(session, row.empire)) {  // only he himself can answer: until step 8 of network play
            return note_box(session, render::utf8_to_font_text(
                                         session.language == Language::german
                                             ? "Mit jemandem an einem anderen Computer kannst du noch nicht sprechen."
                                             : "You cannot talk to a person at another computer yet."));
        }
        if (row.ignored) {  // talking to an empire ends the ignoring (verified 2026-12-19)
            (void)issue_command(
                session, sim::Command{.player = session.viewer, .order = sim::ToggleIgnore{.other = row.empire}});
        }
        OPENMOO2_LOG_DEBUG("app", "races screen: audience with empire {}, ignored={}", row.empire, row.ignored);
        auto scene = open_audience_screen(session, row.empire);
        if (!scene) {
            return cannot_open(session, scene.error());
        }
        return ui::Transition::push(std::move(*scene)).fading(true, false);
    });
    screen->set_report_handler([&session](const sim::RaceRow& row) -> ui::Transition {
        OPENMOO2_LOG_DEBUG("app", "races screen: report on empire {}", row.empire);
        auto report = open_report_screen(session, row.empire);
        if (!report) {
            return cannot_open(session, report.error());
        }
        return ui::Transition::push(std::move(*report));
    });
    // DECLARE WAR asks first (BILLTEX2 message 0x1A, the leader's name for the code 0x80); the war starts at the next
    // turn change. IGNORE flips the mark at once. The spy mode buttons set the mode of the panel.
    screen->set_war_handler([&session](const sim::RaceRow& row) -> ui::Transition {
        // Treaty 4 or more: already at war, no question. The original says nothing either, the Remake does (#2383).
        if (row.treaty >= 4) {
            if (session.program_is_classic()) {
                return ui::Transition::stay();
            }
            const bool de = session.language == Language::german;
            return note_box(session, render::utf8_to_font_text(de ? "Mit diesem Reich bist du schon im Krieg."
                                                                  : "You are already at war with this empire."));
        }
        auto confirm_art = ui::load_confirm_box_art(*session.assets);
        auto fonts = session.assets->fonts();
        auto text = session.assets->language_message("BILLTEX2.LBX", 0x1A);
        if (!confirm_art || !fonts || !text) {
            return cannot_open(session, !confirm_art ? confirm_art.error() : !fonts ? fonts.error() : text.error());
        }
        std::string question;
        for (const char c : *text) {
            if (static_cast<unsigned char>(c) == 0x80) {
                question += row.leader;
            } else if (static_cast<unsigned char>(c) < 0x80) {
                question += c;
            }
        }
        const std::uint8_t empire = row.empire;
        OPENMOO2_LOG_DEBUG("app", "races screen: declare war on empire {}? (treaty {})", empire, row.treaty);
        auto answer = [&session, empire](bool yes) {
            OPENMOO2_LOG_DEBUG("app", "declare war on empire {}: yes={}", empire, yes);
            if (yes) {
                (void)issue_command(session, sim::Command{.player = session.viewer,
                                                          .order = sim::DeclareWar{.other = empire, .at_once = false}});
            }
        };
        auto box = std::make_unique<ui::ConfirmBoxScreen>(*confirm_art, *fonts, std::move(question), std::move(answer));
        box->set_weighs();  // Enter alone declares no war (#2335, docs/design/play-without-mouse.md)
        return ui::Transition::push(std::move(box));
    });
    screen->set_ignore_handler([&session](const sim::RaceRow& row) -> ui::Transition {
        OPENMOO2_LOG_DEBUG("app", "races screen: ignore toggled for empire {}", row.empire);
        (void)issue_command(session,
                            sim::Command{.player = session.viewer, .order = sim::ToggleIgnore{.other = row.empire}});
        return ui::Transition::stay();
    });
    screen->set_spy_mode_handler([&session](std::uint8_t empire, std::uint8_t mode) -> bool {
        OPENMOO2_LOG_DEBUG("app", "races screen: spies against empire {} set to mode {}", empire, mode);
        return issue_command(session, sim::Command{.player = session.viewer,
                                                   .order = sim::SetSpyMode{.other = empire, .mode = mode}})
            .ok();
    });
    screen->set_spy_points(rule_option_on(session, "fix.ui.spy_points"));
    // Spies carried from row to row: one order for each time they are put down.
    screen->set_spies_handler([&session](std::uint8_t from, std::uint8_t to, std::uint8_t count) {
        return issue_command(session, sim::Command{.player = session.viewer,
                                                   .order = sim::SendSpies{.from = from, .to = to, .count = count}})
            .ok();
    });
    screen->set_refresh([&session, seen = session.revision]() mutable -> std::optional<sim::RacesView> {
        if (seen == session.revision || !session.save || !session.rules) {
            return std::nullopt;
        }
        seen = session.revision;
        const auto r = play_rules(session);
        auto fresh = save::to_races_view(*session.save, session.viewer, r->economy, r->research, r->diplomacy,
                                         play_rules(session)->espionage);
        if (!fresh) {
            return std::nullopt;
        }
        return std::move(*fresh);
    });
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

// The race report on another empire.
Expected<std::unique_ptr<ui::Screen>, std::string> open_report_screen(Session& session, std::size_t empire) {
    OPENMOO2_LOG_SCOPE("app::open_report_screen", "empire={}", empire);
    if (!session.save || !session.assets) {
        return Unexpected<std::string>{"race report: no save or data is loaded"};
    }
    auto view = save::to_report_view(*session.save, empire);
    if (!view) {
        return Unexpected<std::string>{view.error().message};
    }
    view->active_spies = spies_before_orders(session, empire, view->active_spies);
    show_names(session, *view);
    auto art = ui::load_report_art(*session.assets, *view);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    return std::unique_ptr<ui::Screen>{
        std::make_unique<ui::ReportScreen>(std::move(*view), std::move(*art), session.report_tab)};
}

// The INFO screen; page >= 0 opens it at that page.
Expected<std::unique_ptr<ui::Screen>, std::string> open_info_screen(Session& session, int page) {
    OPENMOO2_LOG_SCOPE("app::open_info_screen", "viewer={} page={}", session.viewer, page);
    if (!session.save || !session.assets) {
        return Unexpected<std::string>{"information screen: no save or data is loaded"};
    }
    const auto turn = save::to_turn_state(*session.save, session.save_name);
    if (!turn) {
        return Unexpected<std::string>{turn.error().message};
    }
    const ui::InfoScreen::Keep keep = keep_info_screen(session);
    const std::vector<sim::MessageRecord> messages = save::queued_messages(*session.save, session.viewer);
    sim::InfoView view = sim::make_info_view(*turn, session.viewer, messages, session.assets->language() == 4);
    view.date_shift = date_shift(session);
    show_names(session, view);
    const std::vector<ui::SummaryRow> settlers = settler_rows(session, *turn);
    auto art = ui::load_info_art(*session.assets, view, settlers);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    if (page >= 0) {
        view.page = static_cast<std::size_t>(page);
        keep.page(ui::kept_page(static_cast<ui::InfoPage>(page)));
    }
    auto screen = std::make_unique<ui::InfoScreen>(std::move(view), std::move(*art));
    screen->set_all_traits(traits_all_fixed(session));
    if (session.program_is_remake()) {
        screen->set_income_in_column();  // Classic keeps the original's line
        screen->set_own_pages(own_info_pages(session, *turn));
        screen->set_book([&session] { return session.comforts.encyclopedia; });
        screen->set_codex({.open = [&session] { return press_codex(session); },
                           .explain =
                               [&session] {
                                   const std::string_view key = ui::bar_button_action(ui::BarButton::codex);
                                   return explain_button(
                                       session, ui::info_codex_help(key_of_action(key, session.keys, session.language),
                                                                    session.language));
                               }});
    }
    screen->set_keep(keep);
    // The original asks for the colony, but the end of the information screen writes "back to the map" over it (#1013).
    const bool to_colony = message_to_colony_fixed(session);
    screen->set_colony_handler([&session, to_colony](int colony) -> ui::Transition {
        if (!to_colony) {
            OPENMOO2_LOG_DEBUG("app", "information screen: a message about colony {} leads to the map", colony);
            return ui::Transition::pop();
        }
        auto opened = open_colony_screen(session, static_cast<std::uint16_t>(colony));
        if (!opened) {
            return cannot_open(session, opened.error());
        }
        return ui::Transition::push(std::move(*opened));
    });
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

namespace {

// The view of the talk with an empire: its menu weighs what that empire thinks, which only the game itself says.
Expected<sim::AudienceView, std::string> talk_view(Session& session, std::size_t empire) {
    const auto rules = play_rules(session);
    auto view = save::to_audience_view(*session.save, session.viewer, empire, *rules, session.save_name,
                                       session_view_options(session));
    if (!view) {
        return Unexpected<std::string>{view.error().message};
    }
    if (const auto error =
            save::add_system_offers(*view, *session.save, *rules, session.save_name, session_view_options(session))) {
        return Unexpected<std::string>{error->message};
    }
    if (session.door) {
        auto offer = session.door->talk(static_cast<std::uint8_t>(empire));
        if (!offer) {
            return Unexpected<std::string>{std::format("audience with empire {}: no answer", empire)};
        }
        view->talks = offer->talks;
        view->dislikes = offer->dislikes;
        view->refusal_message = offer->refusal_message;
        view->entry_count = offer->entry_count;
        view->messages = offer->messages;
        view->enabled = offer->enabled;
        view->treaty_enabled = offer->treaty_enabled;
        view->break_enabled = offer->break_enabled;
        view->offers = std::move(offer->offers);
    }
    limit_talk(session, empire, *view);
    show_names(session, *view);
    add_message_date(session, std::int64_t{save::full_stardate(*session.save)}, *view);
    add_articles(session, *view);
    return std::move(*view);
}

}  // namespace

// The audience with another empire; what is said goes to the game as commands.
Expected<std::unique_ptr<ui::Screen>, std::string> open_audience_screen(Session& session, std::size_t empire) {
    OPENMOO2_LOG_SCOPE("app::open_audience_screen", "viewer={} empire={}", session.viewer, empire);
    if (!session.save || !session.assets || !session.rules) {
        return Unexpected<std::string>{"audience scene: no save, data or rule tables are loaded"};
    }
    auto view = talk_view(session, empire);
    if (!view) {
        return Unexpected<std::string>{view.error()};
    }
    auto art = ui::load_audience_art(*session.assets, *view);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    art = talk_art(session, empire, std::move(*art));
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto screen = std::make_unique<ui::AudienceScreen>(std::move(*view), std::move(*art));
    screen->set_own_pictures(own_pictures(session, OwnPicture::audience));
    screen->set_escape_leaves(session.program_is_remake());
    screen->set_original_map(session.program_is_classic());
    if (!session.options.animations) {
        screen->stand_still();
    }
    // The menu's actions are commands: a proposal asks the game what the empire would answer first (on a copy), the
    // command itself changes the session's game; the scene then asks for its view again.
    ui::AudienceHandlers handlers;
    handlers.send = [&session](const sim::Command& command, bool preview) -> sim::CommandResult {
        OPENMOO2_LOG_DEBUG("app", "audience: order sent, preview={}", preview);
        if (!preview) {
            return issue_command(session, command);
        }
        if (session.door) {
            return session.door->preview(session, command);
        }
        auto result = save::preview_command(*session.save, *play_rules(session), command, session.save_name);
        if (!result) {
            return sim::CommandResult{.refusal = sim::CommandRefusal::unsupported, .message = result.error().message};
        }
        return *result;
    };
    handlers.refresh = [&session, empire]() -> std::optional<sim::AudienceView> {
        auto fresh = talk_view(session, empire);
        return fresh ? std::optional{std::move(*fresh)} : std::nullopt;
    };
    set_talk_handlers(session, empire, handlers);
    screen->set_handlers(std::move(handlers));
    begin_talk(session, empire);
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

// The FLEETS screen.
Expected<std::unique_ptr<ui::Screen>, std::string> open_fleets_screen(Session& session) {
    OPENMOO2_LOG_SCOPE("app::open_fleets_screen", "viewer={}", session.viewer);
    if (!session.save || !session.assets) {
        return Unexpected<std::string>{"fleets screen: no save or data is loaded"};
    }
    auto view = fleets_view_of(session);
    if (!view) {
        return Unexpected<std::string>{view.error()};
    }
    auto art = ui::load_fleets_art(*session.assets, *view);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto screen = std::make_unique<ui::FleetsScreen>(std::move(*view), std::move(*art), fleets_hooks(session));
    session.planets_fields->clear();  // the fields of this screen use the places, too (#2039)
    screen->set_filters(session.fleet_filters.support, session.fleet_filters.combat);
    screen->set_overlays(&session.overlays, session.language);
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

namespace {

// The number at `from` of a test case line; 0 when there is none.
int case_number(std::string_view line, std::size_t from) {
    int v = 0;
    const std::string_view s = line.substr(from);
    std::from_chars(s.data(), s.data() + s.size(), v);
    return v;
}

// A whole battle state for --tactical (docs/tools/tactical-state.md): the battle is played from there, by hand or with
// AUTO (#187). A test case of original/tools/tactical_cases.py (the start, the
// expected result and rounds, "=== end" and the original's end state) is accepted too: the AUTO button starts it, and
// at the end the state is compared with the original's and the result is logged (info when equal, a warning with the
// first difference).
Expected<std::unique_ptr<ui::Screen>, std::string> open_tactical_battle(const Options& options, Session& session,
                                                                        const std::string& text) {
    std::string start;
    std::string end;
    int want_result = 0;
    int want_rounds = 0;
    bool in_end = false;
    std::vector<std::string> switches;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line == "=== end") {
            in_end = true;
        } else if (line.rfind("expect result ", 0) == 0) {
            want_result = case_number(line, 14);
        } else if (line.rfind("expect rounds ", 0) == 0) {
            want_rounds = case_number(line, 14);
        } else if (line.rfind("option ", 0) == 0) {  // a switch of the rules window
            switches.push_back(line.substr(7));
        } else {
            (in_end ? end : start) += line + "\n";
        }
    }
    if (const auto known = sim::validate_rule_options(sim::rule_option_registry(), sim::RuleMode::remake, switches);
        !known) {
        return Unexpected<std::string>{std::format("{}: {}", options.tactical, known.error())};
    }
    // Start state and, for a test case, the original's end state.
    auto file = sim::parse_tactical_state(start);
    if (!file) {
        return Unexpected<std::string>{std::format("{}: {}", options.tactical, file.error())};
    }
    std::shared_ptr<sim::TacticalState> expected;
    if (!end.empty()) {
        auto want = sim::parse_tactical_state(end);
        if (!want) {
            return Unexpected<std::string>{std::format("{} (end state): {}", options.tactical, want.error())};
        }
        expected = std::make_shared<sim::TacticalState>(std::move(want->state));
    }
    auto run = std::make_unique<ui::TacticalRun>();
    run->state = std::move(file->state);
    run->pictures = file->pictures;
    const auto rules = rules_of_file(session, switches, {}, session.program_is_remake());  // kept by on_end below
    run->combat = &rules->combat;
    run->options = rules->battle;
    if (std::ranges::find(switches, sim::kShipInitiativeRule) != switches.end()) {
        run->state.initiative = 1;  // a battle file holds it itself; the switch adds it (#940)
    }
    run->rules = &rules->tactical;
    run->design = &rules->design;
    run->sound = [&session](const audio::EffectOrder& order) { session.pending_effects.push_back(order); };
    run->fade_after_animation = session.program_is_remake();
    run->scan = battle_scan(session);
    run->comforts = &session.comforts;
    run->shorten_names = session.program_is_remake();
    run->three_paces = session.program_is_remake();
    run->half_pace = run->three_paces && session.options.battle.half_fast;
    run->box_lights_weapons = !boarding_list_fixed(session);
    run->language = session.language;
    run->super_fast_rules = options.presentation == Presentation::classic;
    run->wait_for_auto = want_rounds > 0;  // a recorded AUTO battle starts with the AUTO button
    auto panel = ui::load_tactical_panel_art(*session.assets);
    if (!panel) {
        return Unexpected<std::string>{panel.error()};
    }
    run->panel = std::move(*panel);
    auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
    const std::string dump = options.tactical_dump;
    run->on_end = [dump, expected, rules, want_result, want_rounds](const ui::TacticalRun& r, int result, int rounds,
                                                                    std::string_view unsupported) {
        OPENMOO2_LOG_INFO("app", "tactical battle ended: result {} after {} rounds{}{}", result, rounds,
                          unsupported.empty() ? "" : ", stopped: ", unsupported);
        if (expected) {
            std::string diff = sim::compare_tactical_states(r.state, *expected);
            if (diff.empty() && (result != want_result || rounds != want_rounds)) {
                diff = std::format("result {} after {} rounds, the original {} after {}", result, rounds, want_result,
                                   want_rounds);
            }
            if (diff.empty()) {
                OPENMOO2_LOG_INFO("app", "tactical AUTO battle: end state equal to the original's");
            } else {
                OPENMOO2_LOG_WARN("app", "tactical AUTO battle differs from the original: {}", diff);
            }
        }
        if (!dump.empty()) {
            std::ofstream out(content::from_utf8(dump), std::ios::binary);
            out << sim::format_tactical_state(r.state, r.pictures) << "expect result " << result << "\nexpect rounds "
                << rounds << "\n";
            if (!out) {
                OPENMOO2_LOG_WARN("app", "tactical battle: cannot write '{}'", dump);
            }
        }
    };
    auto art = ui::load_tactical_art(*session.assets, setup);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    return std::unique_ptr<ui::Screen>{
        std::make_unique<ui::TacticalScreen>(std::move(setup), std::move(*art), std::move(run))};
}

}  // namespace

// The tactical screen of --tactical: a battle state file or a screen set-up.
Expected<std::unique_ptr<ui::Screen>, std::string> open_tactical_screen(const Options& options, Session& session) {
    OPENMOO2_LOG_SCOPE("app::open_tactical_screen", "setup={}", options.tactical);
    if (!session.files) {
        std::filesystem::path dir;
        try {
            dir = data_folder(options);
        } catch (const content::ImportError& e) {
            return Unexpected<std::string>{std::format("no data folder: {} (give one with --data)", e.what())};
        }
        session.files = open_data_files(session, dir);
        if (!session.files->error().empty()) {
            auto error = session.files->error();
            session.files.reset();
            return Unexpected<std::string>{std::move(error)};
        }
    }
    if (!session.assets) {
        open_assets(session);
    }
    constexpr std::uint64_t kMostBytes = 64ULL * 1024 * 1024;  // the state of a battle as text
    const auto file = read_file_text(content::from_utf8(options.tactical), kMostBytes);
    if (!file) {
        return Unexpected<std::string>{std::format("tactical screen: cannot read the set-up file '{}': {}",
                                                   options.tactical, file.error().text())};
    }
    const std::string& text = *file;
    if (text.rfind("openmoo2-tactical", 0) == 0) {
        return open_tactical_battle(options, session, text);
    }
    auto setup = ui::parse_tactical_setup(text);
    if (!setup) {
        return Unexpected<std::string>{std::format("{}: {}", options.tactical, setup.error())};
    }
    auto art = ui::load_tactical_art(*session.assets, *setup);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::TacticalScreen>(std::move(*setup), std::move(*art))};
}

// The ship design screen (docs/re/ship-design-screen.md, #246) is in ship_design_flow.cpp.

namespace {

// The planets list's SEND flow (docs/re/planets-list.md "Sending ships", issue #204): the original's questions before
// the order (a second ship for a planet, re-routing a ship that has a course) and the message after it. The order is
// the MoveShips command; the boxes use the H strings 0x134 .. 0x13f.
constexpr std::size_t kHSecondColony = 0x134, kHAlreadySet = 0x138, kHReroute = 0x139, kHRerouteNoStar = 0x13a,
                      kHGuardOutpost = 0x13b, kHGuardColony = 0x13c, kHCourse = 0x13d, kHCourseMany = 0x13e,
                      kHFlux = 0x13f, kHNoOrders = 0x75;

// Both the second-ship question and the same-planet message name the star, not the planet (observed).
std::string star_name_of(Session& session, std::uint16_t star) {
    return star < session.save->stars.size() ? session.save->stars[star].name : std::string{};
}

// A notice box over the planets list.
ui::Transition notice(Session& session, const std::string& text) {
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        OPENMOO2_LOG_WARN("app", "notice box: {}", !art ? art.error() : fonts.error());
        return ui::Transition::stay();
    }
    // Over the planets list: the screen group of the galaxy map, the text ramp from 0xA0 (#205).
    auto box = std::make_unique<ui::NoticeBoxScreen>(*art, *fonts, text, ui::kNoticeTextBaseMap);
    planets_box_opens(session, *box);
    return ui::Transition::push(std::move(box));
}

// Remake only (#313): the original keeps a ship that already stands at the star in orbit with "ETA 0 turns" and never
// settles (docs/re/planets-list.md "Sending ships", verified 2026-12-20). The Remake asks at once; YES founds through
// the command of the fleet panel's button, NO leaves the ship as it was (no order is given). When the ship may not
// settle there now (somebody else has the star's planets first, a foreign colony), the notice of the planet choice says
// so instead of a question whose YES would do nothing (#1260).
ui::Transition settle_here_question(Session& session, std::uint16_t ship, std::uint16_t planet) {
    const auto boxes = map_boxes(session);
    if (!boxes || !session.save || ship >= session.save->ships.size() || planet >= session.save->planets.size()) {
        return ui::Transition::stay();
    }
    const sim::Command order{.player = session.viewer,
                             .order = sim::FoundByShip{.ship = ship, .planet = static_cast<std::int16_t>(planet)}};
    if (const auto possible = save::preview_command(*session.save, *play_rules(session), order, session.save_name);
        !possible || !possible->ok()) {
        OPENMOO2_LOG_DEBUG("app", "settle at once: ship {} may not settle on planet {}: {}", ship, planet,
                           possible ? possible->message : possible.error().message);
        if (possible && no_room_to_settle(session, *possible)) {
            return notice(session, no_room_text(session, NoRoomFor::ship));
        }
        return notice(session, boxes->e(kECannotBuild));
    }
    const bool outpost = session.save->ships[ship].raw[0x11] == 4;
    const std::uint8_t star = session.save->planets[planet].star;
    const std::string planet_name = planet_display_name(session, star, planet);
    const std::string text = format_game_text(boxes->r(outpost ? kRStringOutpostQuestion : kRStringColoniseQuestion),
                                              std::array<FormatArg, 1>{std::string_view{planet_name}});
    auto box = std::make_unique<ui::ConfirmBoxScreen>(boxes->confirm, boxes->fonts, text, nullptr,
                                                      ui::box_text_base(ui::kQuestionKindBase, 0));
    box->set_follow_up([&session, ship, planet, outpost, order](bool yes) -> ui::Transition {
        if (!yes) {
            return ui::Transition::stay();
        }
        OPENMOO2_LOG_DEBUG("app", "settle at once: ship {} on planet {}: yes={}", ship, planet, yes);
        const sim::CommandResult r = issue_command(session, order);
        if (!r.ok()) {
            OPENMOO2_LOG_WARN("app", "settle at once: {}", r.message);
            return ui::Transition::stay();
        }
        if (outpost) {
            return ui::Transition::stay();
        }
        start_new_colony(session, planet);
        return landing_scene(session, planet, true);
    });
    return ui::Transition::push(std::move(box));
}

// The order of the SEND flow (ship to a planet of a star) and the message after it.
ui::Transition send_order(Session& session, std::uint16_t ship, std::uint16_t star, std::uint16_t planet) {
    if (send_settles_here(*session.save, ship, star, session.program_is_classic())) {
        return settle_here_question(session, ship, planet);
    }
    const std::string ship_name = session.save->ships[ship].name;
    const std::string star_name = star < session.save->stars.size() ? session.save->stars[star].name : std::string{};
    const sim::CommandResult r = issue_command(
        session, sim::Command{.player = session.viewer,
                              .order = sim::MoveShips{.ships = {ship},
                                                      .star = static_cast<std::uint8_t>(star),
                                                      .colonise_planet = static_cast<std::int16_t>(planet)}});
    if (!r.ok()) {
        // The only refusal the list can run into is the hyperspace flux (the list offers reachable planets only).
        OPENMOO2_LOG_DEBUG("app", "send_order: ship {} to star {} refused: {}", ship, star, r.message);
        return r.message.find("hyperspace flux") != std::string::npos ? notice(session, h_text_of(session, kHFlux))
                                                                      : ui::Transition::stay();
    }
    const std::int32_t eta = r.production;
    return notice(session, format_game_text(h_text_of(session, eta == 1 ? kHCourse : kHCourseMany),
                                            std::array<FormatArg, 3>{std::string_view{ship_name},
                                                                     std::string_view{star_name}, eta}));
}

// The questions before the order, then send_order.
ui::Transition send_flow(Session& session, std::uint16_t ship, std::uint16_t star, std::uint16_t planet) {
    if (!session.save || !session.assets || ship >= session.save->ships.size()) {
        return ui::Transition::stay();
    }
    const save::Ship& rec = session.save->ships[ship];
    const auto word_at = [](const save::Ship& s, std::size_t off) {
        return static_cast<std::uint16_t>(s.raw[off] | (s.raw[off + 1] << 8));
    };
    const bool outpost = rec.raw[0x11] == 4;
    const std::string ship_name = rec.name;
    // Questions in the original's order (static reading); the first YES goes on to the next, a NO leaves all as it was.
    OPENMOO2_LOG_DEBUG("app", "send_flow: ship {} to star {}, planet {}", ship, star, planet);
    // 1. a second ship of the kind for a planet that one already flies to;
    bool second = false;
    for (std::size_t i = 0; i < session.save->ships.size(); ++i) {
        const save::Ship& o = session.save->ships[i];
        second = second || (i != ship && o.used() && o.owner == rec.owner && o.raw[0x11] == rec.raw[0x11] &&
                            (o.mode == 1 || o.mode == 2) && word_at(o, 0x24) == 1 && word_at(o, 0x1C) == planet);
    }
    // 2. the ship has a course already: the same planet gets a message, another asks to re-route.
    const bool has_course = rec.mode == 1 || rec.mode == 2;
    if (has_course && word_at(rec, 0x24) == 1 && word_at(rec, 0x1C) == planet) {
        return notice(session,
                      format_game_text(h_text_of(session, kHAlreadySet),
                                       std::array<FormatArg, 2>{std::string_view{ship_name},
                                                                std::string_view{star_name_of(session, star)}}));
    }
    // Remake: a ship between two stars that takes no orders says so before any question, as on the fleets screen.
    if (send_out_of_reach(*session.save, ship, session.program_is_classic(),
                          [&] { return plan_ships(session, {ship}, star).has_value(); })) {
        return notice(session, format_game_text(h_text_of(session, kHNoOrders),
                                                std::array<FormatArg, 1>{std::string_view{ship_name}}));
    }
    std::vector<std::string> questions;
    if (second) {
        questions.push_back(format_game_text(h_text_of(session, kHSecondColony + (outpost ? 1 : 0)),
                                             std::array<FormatArg, 1>{std::string_view{star_name_of(session, star)}}));
    }
    if (has_course) {
        const std::string new_star = star < session.save->stars.size() ? session.save->stars[star].name : std::string{};
        // fix.ui.unexplored_star_name (#2023): the original names a goal the player may not know.
        if (rec.mode == 2 && rec.star_or_trip >= 1000 &&
            static_cast<std::size_t>(rec.star_or_trip - 1000) < session.save->stars.size() &&
            (!unexplored_names_hidden(session) ||
             save::star_name_known(*session.save, session.viewer, rec.star_or_trip - 1000U))) {
            questions.push_back(format_game_text(
                h_text_of(session, kHReroute),
                std::array<FormatArg, 3>{std::string_view{ship_name},
                                         std::string_view{session.save->stars[rec.star_or_trip - 1000].name},
                                         std::string_view{new_star}}));
        } else {
            questions.push_back(
                format_game_text(h_text_of(session, kHRerouteNoStar),
                                 std::array<FormatArg, 2>{std::string_view{ship_name}, std::string_view{new_star}}));
        }
    }
    // 3. a monster guards the star: the question names the star and the monster (observed: 0x13b outpost, 0x13c colony
    // ship).
    if (session.rules) {
        if (auto view = save::to_planets_list_view(*session.save, session.viewer, play_rules(session)->economy,
                                                   session.save_name, session_view_options(session),
                                                   save::ListTrips::left_out)) {
            ui::name_planet_guards(*view, *session.assets);
            const std::string_view guard = sim::planet_guard(*view, star, planet);
            if (!guard.empty()) {
                const std::string new_star =
                    star < session.save->stars.size() ? session.save->stars[star].name : std::string{};
                questions.push_back(format_game_text(h_text_of(session, outpost ? kHGuardOutpost : kHGuardColony),
                                                     std::array<FormatArg, 2>{std::string_view{new_star}, guard}));
            }
        }
    }
    if (questions.empty()) {
        return send_order(session, ship, star, planet);
    }
    auto confirm_art = ui::load_confirm_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!confirm_art || !fonts) {
        return cannot_open(session, !confirm_art ? confirm_art.error() : fonts.error());
    }
    // The questions are asked one after the other; the chain ends in the order.
    OPENMOO2_LOG_DEBUG("app", "send_flow: {} questions before the order", questions.size());
    auto ask = std::make_shared<std::function<ui::Transition(std::size_t)>>();
    *ask = [&session, confirm_art = *confirm_art, fonts = *fonts, questions, ask, ship, star,
            planet](std::size_t index) -> ui::Transition {
        // Over the planets list (screen group 0): the question ramp from 0xE0 (box_text_base; static, not seen yet).
        auto box = std::make_unique<ui::ConfirmBoxScreen>(confirm_art, fonts, questions[index], nullptr,
                                                          ui::box_text_base(ui::kQuestionKindBase, 0));
        planets_box_opens(session, *box);
        box->set_follow_up([&session, questions, ask, ship, star, planet, index](bool yes) -> ui::Transition {
            OPENMOO2_LOG_DEBUG("app", "send_flow: question {} of ship {}: yes={}", index + 1, ship, yes);
            if (!yes) {
                return ui::Transition::stay();
            }
            return index + 1 < questions.size() ? (*ask)(index + 1) : send_order(session, ship, star, planet);
        });
        return ui::Transition::push(std::move(box));
    };
    return (*ask)(0);
}

// The planets list's trip times come from the planner that also moves the ships: the message after an order names the
// same turns as the line under the map (nebulae, officers and rival zones count).
Expected<sim::PlanetsListView, save::SaveError> planets_view(Session& session) {
    auto view = save::to_planets_list_view(*session.save, session.viewer, play_rules(session)->economy,
                                           session.save_name, session_view_options(session), save::ListTrips::left_out);
    if (view) {
        ui::name_planet_guards(*view, *session.assets);
        if (session.program_is_remake()) {
            sim::offer_fast_ships(*view);
        }
        show_names(session, *view);
    }
    if (!view || view->ships.empty()) {
        return view;
    }
    auto state = planner_state(session);
    const auto rules = play_rules(session);
    for (sim::PlanetsListShip& ship : view->ships) {
        const auto plans = state ? sim::plan_moves(*state, *rules, session.viewer, {ship.slot})
                                 : std::vector<std::optional<sim::MovePlan>>{};
        for (std::size_t s = 0; s < ship.eta.size(); ++s) {
            if (s < plans.size() && plans[s] && !plans[s]->refused) {
                ship.eta[s] = plans[s]->ok ? static_cast<std::uint8_t>(std::min<int>(plans[s]->eta, 254)) : 255;
                ship.blocked[s] = plans[s]->blocked ? 1 : 0;
            } else {  // a ship that takes no orders now, or the flux: what the save alone says
                save::plan_list_trip(*session.save, *view, ship, s);
            }
        }
    }
    return view;
}

}  // namespace

// The PLANETS screen with its SEND and undo handlers.
Expected<std::unique_ptr<ui::Screen>, std::string> open_planets_list(Session& session) {
    OPENMOO2_LOG_SCOPE("app::open_planets_list", "viewer={}", session.viewer);
    if (!session.save || !session.assets || !session.rules) {
        return Unexpected<std::string>{"planets list: no save, data or rule tables are loaded"};
    }
    auto view = planets_view(session);
    if (!view) {
        return Unexpected<std::string>{view.error().message};
    }
    auto art = ui::load_planets_list_art(*session.assets, *view);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto screen = std::make_unique<ui::PlanetsListScreen>(std::move(*view), std::move(*art));
    if (session.program_is_classic()) {
        screen->keep_choices(session.planets_choices);
    }
    screen->set_overlays(&session.overlays, own_colony_distances(session));
    // SEND: a row click orders the nearest colony or outpost ship to the planet (move order + colonise order).
    screen->set_send_handler([&session](std::uint16_t ship, std::uint16_t star, std::uint16_t planet) {
        return send_flow(session, ship, star, planet);
    });
    const bool classic = session.program_is_classic();
    screen->set_undo_handler([&session, classic, list = screen.get()](const sim::PlanetsListShip& ship,
                                                                      const sim::PlanetsListPlanet& planet) {
        if (const auto back = undo_star(session, ship); classic && back && *back < ship.eta.size()) {
            list->show_turns(ship.eta[*back]);
        }
        return undo_send_flow(session, ship, planet);
    });
    screen->set_original_orders(classic);
    screen->set_both_kinds_faults(!planets_both_ships_fixed(session));
    if (classic) {
        // The table outlives a visit; what the reports of a turn leave in it is not known.
        const std::uint32_t now = save::full_stardate(*session.save);
        if (session.planets_fields->stardate != now) {
            session.planets_fields->clear();
            session.planets_fields->stardate = now;
        }
        screen->keep_fields(session.planets_fields);
    }
    screen->set_keep_send_choice(send_choice_fixed(session));
    if (unexplored_names_hidden(session)) {
        screen->set_unexplored_text(
            render::utf8_to_font_text("This star has not been explored yet. The list shows no planets of it."),
            render::utf8_to_font_text("Dieser Stern ist noch unerforscht. Die Liste zeigt keine Planeten von ihm."));
    }
    // The list's ship table (free ships, trip times, colonise orders) is rebuilt after a command.
    screen->set_refresh([&session, seen = session.revision]() mutable -> std::optional<ui::PlanetsListScreen::Update> {
        if (seen == session.revision || !session.save || !session.assets || !session.rules) {
            return std::nullopt;
        }
        seen = session.revision;
        auto fresh = planets_view(session);
        if (!fresh) {
            OPENMOO2_LOG_WARN("app", "planets list: {}", fresh.error().message);
            return std::nullopt;
        }
        auto fresh_art = ui::load_planets_list_art(*session.assets, *fresh);
        if (!fresh_art) {
            OPENMOO2_LOG_WARN("app", "planets list: {}", fresh_art.error());
            return std::nullopt;
        }
        return ui::PlanetsListScreen::Update{
            .view = std::move(*fresh), .art = std::move(*fresh_art), .parsecs = own_colony_distances(session)};
    });
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

// The COLONIES screen; its rows open the colony, buy and build screens.
Expected<std::unique_ptr<ui::Screen>, std::string> open_colonies_list(Session& session) {
    OPENMOO2_LOG_SCOPE("app::open_colonies_list", "viewer={}", session.viewer);
    // The original's list leaves something behind that the computer empires' next turn reads (#2049); once is enough.
    if (session.save && session.rules && session.game_is_classic() &&
        !save::colonies_list_seen(session.journal, save::full_stardate(*session.save))) {
        (void)issue_command(session, sim::Command{.player = session.viewer, .order = sim::SeeColoniesList{}});
    }
    if (!session.save || !session.assets || !session.rules) {
        return Unexpected<std::string>{"colonies list: no save, data or rule tables are loaded"};
    }
    auto view = save::to_colonies_list_view(*session.save, session.viewer, play_rules(session)->economy,
                                            session.save_name, session_view_options(session));
    if (!view) {
        return Unexpected<std::string>{view.error().message};
    }
    show_names(session, *view);
    auto art = ui::load_colonies_list_art(*session.assets, *view);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto open = [&session](std::uint16_t colony) -> ui::Transition {
        auto screen = open_colony_screen(session, colony);
        if (!screen) {
            return cannot_open(session, screen.error());
        }
        // RETURN on the colony screen goes back to the list (docs/re/colonies-list.md "Opening and leaving").
        return ui::Transition::push(std::move(*screen));
    };
    auto buy = [&session](std::uint16_t c) { return buy_flow(session, c); };
    auto open_build = [&session](std::uint16_t c) -> ui::Transition {
        auto screen = open_build_screen(session, c, true);
        if (!screen) {
            return cannot_open(session, screen.error());
        }
        return ui::Transition::push(std::move(*screen));
    };
    // The list is rebuilt from the game whenever a command or a turn changed it since the last look.
    auto refresh = [&session, seen = session.revision]() mutable -> std::optional<ui::ColoniesListScreen::Update> {
        if (seen == session.revision || !session.save || !session.assets || !session.rules) {
            return std::nullopt;
        }
        seen = session.revision;
        auto fresh = save::to_colonies_list_view(*session.save, session.viewer, play_rules(session)->economy,
                                                 session.save_name, session_view_options(session));
        if (!fresh) {
            OPENMOO2_LOG_WARN("app", "colonies list: {}", fresh.error().message);
            return std::nullopt;
        }
        show_names(session, *fresh);
        auto fresh_art = ui::load_colonies_list_art(*session.assets, *fresh);
        if (!fresh_art) {
            OPENMOO2_LOG_WARN("app", "colonies list: {}", fresh_art.error());
            return std::nullopt;
        }
        return ui::ColoniesListScreen::Update{.view = std::move(*fresh), .art = std::move(*fresh_art)};
    };
    auto screen = std::make_unique<ui::ColoniesListScreen>(std::move(*view), std::move(*art), std::move(open),
                                                           std::move(buy), std::move(refresh), std::move(open_build));
    const bool remake = session.program_is_remake();
    screen->set_original(!remake);
    screen->set_hidden_features(remake);
    screen->set_extra_sorts(remake);
    screen->share_scroll(session.colony_scroll);  // after these two: it opens the list at the row left last
    screen->set_overlays(&session.overlays);
    screen->set_colonist_handlers(colonist_handlers(session));
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

// The research box; a click on a line is the research order.
Expected<std::unique_ptr<ui::Screen>, std::string> open_research_screen(Session& session) {
    OPENMOO2_LOG_SCOPE("app::open_research_screen", "viewer={}", session.viewer);
    if (!session.save || !session.assets || !session.rules) {
        return Unexpected<std::string>{"research screen: no save, data or rule tables are loaded"};
    }
    auto state = save::to_research_state(*session.save);
    if (!state) {
        return Unexpected<std::string>{state.error().message};
    }
    const auto rules = play_rules(session);  // with the game's switches
    auto view = sim::research_box_view(*state, session.viewer, rules->research);
    if (!view) {
        return Unexpected<std::string>{view.error()};
    }
    auto art = ui::load_research_box_art(*session.assets, *view);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    const ui::ResearchTurns turns = sim::research_turns(*state, session.viewer, *view, rules->research.fix_turns_shown,
                                                        rules->research.whole_numbers);
    const ui::ResearchChances chances =
        sim::research_chances(*state, session.viewer, *view, rules->research.whole_numbers);
    auto box = std::make_unique<ui::ResearchBoxScreen>(std::move(*art), std::move(*view));
    box->set_overlays(&session.overlays, turns, session.language);
    box->set_chances(&session.comforts.research_chance, chances);
    // A click on a line sends the research choice; the box closes when the order was applied.
    box->set_pick_handler([&session](std::uint8_t field, std::uint16_t app) -> ui::Transition {
        const sim::CommandResult r = issue_command(
            session, sim::Command{.player = session.viewer, .order = sim::ChooseResearch{.field = field, .app = app}});
        return r.ok() ? ui::Transition::pop() : ui::Transition::stay();
    });
    return std::unique_ptr<ui::Screen>{std::move(box)};
}

sim::LeaderRules shown_leader_rules(const Session& session) {
    const sim::LeaderRules rules = play_rules(session)->leaders;  // with the repairs of this game (#811 to #814)
    return rule_option_on(session, "fix.ui.spy_points") ? sim::with_spy_points(rules) : rules;
}

namespace {

// The BUY button: the question with the price, or the notice why not. `first`: a queue that YES orders before it pays.
ui::Transition buy_with_question(Session& session, std::uint16_t colony,
                                 const std::optional<sim::SetBuildQueue>& first) {
    OPENMOO2_LOG_SCOPE("app::buy_flow", "colony={} queue ordered with YES={}", colony, first.has_value());
    if (!session.save || !session.assets || !session.rules) {
        OPENMOO2_LOG_WARN("app", "buy: no save, data or rule tables are loaded");
        return ui::Transition::stay();
    }
    const auto rules = play_rules(session);
    auto preview = first ? save::preview_buy_with(*session.save, *rules, session.viewer, *first, session.save_name)
                         : save::preview_buy(*session.save, *rules, session.viewer, colony, session.save_name);
    auto notice_art = ui::load_notice_box_art(*session.assets);
    auto confirm_art = ui::load_confirm_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    auto e_strings = session.assets->e_strings();
    if (!preview || !notice_art || !confirm_art || !fonts || !e_strings) {
        OPENMOO2_LOG_WARN("app", "buy: {}",
                          !preview       ? preview.error().message
                          : !notice_art  ? notice_art.error()
                          : !confirm_art ? confirm_art.error()
                          : !fonts       ? fonts.error()
                                         : e_strings.error());
        return ui::Transition::stay();
    }
    const auto text = [&](std::size_t number, std::int32_t value = 0) {
        auto s = (*e_strings)->at(number);
        return format_game_text(s ? std::string{*s} : std::string{}, std::array<FormatArg, 1>{value});
    };
    const sim::CommandResult& r = *preview;
    std::size_t number = 0;
    std::int32_t value = 0;
    switch (r.refusal) {
        case sim::CommandRefusal::none: {
            auto format = (*e_strings)->at(0x10D);
            const std::string question = format_game_text(format ? std::string{*format} : std::string{},
                                                          std::array<FormatArg, 2>{r.bc, r.production});
            auto answer = [&session, colony, first](bool yes) {
                if (yes && first &&
                    !issue_command(session, sim::Command{.player = session.viewer, .order = *first}).ok()) {
                    return;  // the preview allowed it, so this is a fault; the log has the reason
                }
                if (yes) {
                    (void)issue_command(
                        session, sim::Command{.player = session.viewer, .order = sim::BuyProduction{.colony = colony}});
                }
            };
            return ui::Transition::push(
                std::make_unique<ui::ConfirmBoxScreen>(*confirm_art, *fonts, question, std::move(answer)));
        }
        case sim::CommandRefusal::already_bought:
            number = 0x24A;
            break;
        case sim::CommandRefusal::blockaded:
            number = 0x239;
            break;
        case sim::CommandRefusal::not_buyable: {
            // The first queue item decides which notice the original shows.
            const int item = first ? int{first->items.front()}
                             : colony < session.save->colonies.size()
                                 ? static_cast<std::int16_t>(session.save->colonies[colony].raw[0x115] |
                                                             (session.save->colonies[colony].raw[0x116] << 8))
                                 : -1;
            number = item == sim::kQueueTradeGoods || item == sim::kQueueHousing ? 0x238 : (item == -1 ? 0x24B : 0x242);
            break;
        }
        case sim::CommandRefusal::cannot_afford:
            number = 0x234;
            value = r.bc;
            break;
        default:
            number = 0x1B0;
            break;
    }
    OPENMOO2_LOG_INFO("app", "buy of colony {} refused ({}): notice {:#x}", colony, sim::to_string(r.refusal), number);
    return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(*notice_art, *fonts, text(number, value)));
}

}  // namespace

ui::Transition buy_flow(Session& session, std::uint16_t colony) {
    return buy_with_question(session, colony, std::nullopt);
}

ui::Transition buy_flow(Session& session, const sim::SetBuildQueue& queue) {
    return buy_with_question(session, queue.colony, queue);
}

// The build screen's view of a colony.
Expected<sim::BuildScreenView, std::string> read_build_view(const Session& session, std::uint16_t colony) {
    auto view =
        save::to_build_screen_view(*session.save, *play_rules(session), session.viewer, colony, session.save_name);
    if (!view) {
        return Unexpected<std::string>{view.error().message};
    }
    view->whole_moves = rule_option_on(session, "fix.ui.queue_moves");
    // In the Remake a support ship never stays in the slot of the largest class (#1813), so no click finds it there.
    view->largest_from_slot = view->largest_from_slot && largest_design_of(session) == sim::LargestDesign::original;
    // A Classic game gives a new ship its number at the click, as 1.31 does; in the Remake the list decides (#2128).
    view->ships_at_click = session.game_is_classic();
    view->as_original = session.program_is_classic();  // look and handling, whatever the game is
    view->real_build_time = rule_option_on(session, "fix.ui.build_time");
    view->blackout = view->blackout && view->real_build_time;
    // Never in Classic, also not for a game of the Remake that has the switch on.
    if (session.program_is_remake() && rule_option_on(session, "opt.ui.refit_price_shown")) {
        view->refit_price_words = {"The refit costs {} production", "Umrüsten kostet {} Produktion"};
    }
    return std::move(*view);
}

namespace {

struct BuildScreenParts {
    sim::BuildScreenView view{};
    std::shared_ptr<const ui::BuildScreenArt> art{};
};

Expected<BuildScreenParts, std::string> load_build_screen(Session& session, std::uint16_t colony,
                                                          bool from_colonies_list = false) {
    if (!session.save || !session.assets || !session.rules) {
        return Unexpected<std::string>{"build screen: no save, data or rule tables are loaded"};
    }
    auto view = read_build_view(session, colony);
    if (!view) {
        return Unexpected<std::string>{view.error()};
    }
    auto colony_view =
        save::to_colony_view(*session.save, colony, session.viewer, session_view_options(session), session.save_name);
    if (!colony_view) {
        return Unexpected<std::string>{colony_view.error().message};
    }
    auto art = ui::load_build_screen_art(*session.assets, *colony_view, *view, from_colonies_list);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    session.ground_horizon = ui::ground_horizon((*art)->colony->layout);
    return BuildScreenParts{.view = std::move(*view), .art = std::move(*art)};
}

}  // namespace

// The E string that says why the build screen's queue was refused: the ship notice of the click, for anything else the
// original's general "cannot do that".
static std::size_t queue_refusal_text(sim::CommandRefusal why) {
    return why == sim::CommandRefusal::no_free_ship ? 0x21A : 0x1B0;
}

// Sends the queue as edited on the build screen, unless nothing changed; false when it was refused, and the screen says
// why (#1712).
bool store_build_edits(Session& session, ui::BuildScreen& screen) {
    const sim::SetBuildQueue order = screen.editor().command();
    const save::Colony& colony = session.save->colonies[order.colony];
    constexpr std::size_t kAutobuildByte = 0x129;
    if (order.refits.empty() && order.clicks.empty() && order.autobuild == (colony.raw[kAutobuildByte] != 0) &&
        std::ranges::equal(order.items, std::span{colony.queue}.first(order.items.size()))) {
        return true;
    }
    const sim::CommandResult r = issue_command(session, sim::Command{.player = session.viewer, .order = order});
    if (!r.ok()) {
        OPENMOO2_LOG_WARN("app", "the build screen's queue was not applied ({}): {}", sim::to_string(r.refusal),
                          r.message);
        screen.tell_refused(queue_refusal_text(r.refusal));
    }
    return r.ok();
}

// Shows the game's queue on the screen again.
void show_build_queue(Session& session, ui::BuildScreen& screen) {
    auto next = read_build_view(session, screen.editor().command().colony);
    if (!next) {
        OPENMOO2_LOG_WARN("app", "{}", next.error());
        return;
    }
    screen.queue_changed(std::move(*next));
}

namespace {

// Whether the build screen makes a design of its own when it opens now. Not while a saved turn waits for a missing
// file: the game takes no order then, and the player only looks.
bool screen_makes_design(const Session& session) {
    if (!session.save || !session.rules || session.save->header.raw.at(save::kTacticalOffOffset) == 0 ||
        (session.turn && session.turn->kept)) {
        return false;
    }
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state) {
        OPENMOO2_LOG_WARN("app", "{}", state.error().message);
        return false;
    }
    state->largest_design = largest_design_of(session);
    return sim::build_screen_makes_design(*state, *play_rules(session), session.viewer);
}

bool order_largest_design(Session& session, std::uint16_t shown_before) {
    return issue_command(session, sim::Command{.player = session.viewer,
                                               .order = sim::OpenBuildScreen{.seed_colony = shown_before}})
        .ok();
}

// With simple battles the original makes the design of the largest class when the build screen opens
// (sim::OpenBuildScreen, #1031); where the simple design holds, only a support ship in its slot gives way (#1813). It
// is the program's own step: it takes back no order and ends no chain of them, so an undo makes it again, from the
// same numbers: they begin with the colony shown before (#1972).
void make_largest_design(Session& session, std::uint16_t shown_before) {
    if (!screen_makes_design(session)) {
        return;
    }
    session.undo.observe(session);  // what stands since the last tick is a step of its own
    if (order_largest_design(session, shown_before)) {
        // The repeat after an undo only gives the order: looking for changes there would end the chain.
        // Of many screens opened one after the other only the last one counts (#2137).
        session.undo.absorb(session,
                            [shown_before](Session& s) {
                                if (screen_makes_design(s)) {
                                    (void)order_largest_design(s, shown_before);
                                }
                            },
                            {.own = UndoHistory::Own::largest_design});
    }
}

}  // namespace

// The build screen of a colony with its buy, previous/next, design and refit handlers.
Expected<std::unique_ptr<ui::Screen>, std::string> open_build_screen(Session& session, std::uint16_t colony,
                                                                     bool from_colonies_list) {
    OPENMOO2_LOG_SCOPE("app::open_build_screen", "colony={}", colony);
    if (session.save && session.rules && build_screen_counts_again(session)) {
        calculate_colony(session, colony);  // the original's screen does it with every pass
    }
    make_largest_design(session, session.shown_colony);
    session.shown_colony = colony;
    auto loaded = load_build_screen(session, colony, from_colonies_list);
    if (!loaded) {
        return Unexpected<std::string>{loaded.error()};
    }
    auto commit = [&session](const sim::SetBuildQueue& order) -> std::optional<std::size_t> {
        const sim::CommandResult r = issue_command(session, sim::Command{.player = session.viewer, .order = order});
        if (r.ok()) {
            return std::nullopt;
        }
        OPENMOO2_LOG_WARN("app", "the build screen's queue was not applied ({}): {}", sim::to_string(r.refusal),
                          r.message);
        return queue_refusal_text(r.refusal);
    };
    auto buy = [&session](std::uint16_t c) { return buy_flow(session, c); };
    auto other = [&session](std::uint16_t from, bool forward) -> ui::Transition {
        auto screen =
            open_build_screen(session, session.save ? save::next_colony_of_owner(*session.save, from, forward) : from);
        if (!screen) {
            (void)cannot_open(session, screen.error());
            return ui::Transition::pop();
        }
        return ui::Transition::replace(std::move(*screen));
    };
    // DESIGN: the design screen over the build screen, on the slot that was clicked. A stored design shows in the
    // build screen's lists at once; `self` is the build screen, which stays below the design screen.
    auto self = std::make_shared<ui::BuildScreen*>(nullptr);
    const std::function<void()> read_designs = [&session, self, colony] {
        auto next = load_build_screen(session, colony);
        if (next && *self != nullptr) {
            (*self)->designs_changed(std::move(next->view), std::move(next->art));
        }
    };
    auto design = [&session, read_designs](int slot) -> ui::Transition {
        auto screen = open_ship_design_screen(session, slot, read_designs);
        if (!screen) {
            return cannot_open(session, screen.error());
        }
        return ui::Transition::push(std::move(*screen));
    };
    auto screen = std::make_unique<ui::BuildScreen>(std::move(loaded->view), std::move(loaded->art), std::move(commit),
                                                    std::move(buy), std::move(other), std::move(design));
    *self = screen.get();
    screen->set_designs_reader(read_designs);
    screen->set_buy_with([&session](const sim::SetBuildQueue& queue) { return buy_flow(session, queue); });
    screen->set_drop_endless(session.options.drop_endless_items);
    screen->set_remake(session.program_is_remake());
    screen->set_refresh([&session, colony, from_colonies_list](ui::BuildScreen& shown) {
        auto next = load_build_screen(session, colony, from_colonies_list);
        if (!next) {
            OPENMOO2_LOG_WARN("app", "build screen after BUY: {}", next.error());
            return;
        }
        shown.bought(std::move(next->view), std::move(next->art));
    });
    screen->set_refit_design([&session](std::uint16_t ship, ui::BuildScreen::DesignChosen chosen) -> ui::Transition {
        auto next = open_refit_design_screen(session, ship, std::move(chosen));
        if (!next) {
            return cannot_open(session, next.error());
        }
        return ui::Transition::push(std::move(*next));
    });
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

// The council screen of the meeting the turn waits at; the count is computed on a copy of it.
Expected<std::unique_ptr<ui::Screen>, std::string> open_council_screen(Session& session,
                                                                       const sim::CouncilState& meeting,
                                                                       const sim::CouncilRules& rules,
                                                                       std::function<void(sim::CouncilPlan)> reply,
                                                                       bool at_once) {
    OPENMOO2_LOG_SCOPE("app::open_council_screen", "candidates={},{}", meeting.cand[0], meeting.cand[1]);
    if (!session.assets) {
        return Unexpected<std::string>{"council screen: no data folder is open"};
    }
    sim::CouncilView view = sim::council_view(meeting, rules);
    view.stardate_x10 += date_shift(session);  // it only shows it
    show_names(session, view);
    std::shared_ptr<const ui::OwnHalls> halls = own_pictures(session, OwnPicture::council);
    auto art = ui::load_council_art(*session.assets, view, halls != nullptr);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    const auto say = [reply = std::move(reply)](int vote, int answer) {
        OPENMOO2_LOG_INFO("app", "council: the human votes {} and answers {}", vote, answer);
        reply({.vote = vote, .answer = answer});
    };
    auto screen = std::make_unique<ui::CouncilScreen>(
        std::move(view), std::move(*art),
        [snapshot = std::make_shared<const sim::CouncilState>(meeting), rules](int vote) {
            return sim::council_outcome(*snapshot, rules, vote);
        },
        [say, at_once](int vote, int answer) -> ui::Transition {
            if (!at_once) {
                say(vote, answer);
            }
            return ui::Transition::pop();
        });
    if (at_once) {
        screen->set_settled(say);
    }
    screen->set_animations(session.options.animations);
    screen->set_remake(session.program_is_remake());
    screen->set_own_halls(std::move(halls));
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

// The hall of fame alone (main menu).
Expected<std::unique_ptr<ui::Screen>, std::string> open_hall_of_fame(Session& session) {
    OPENMOO2_LOG_SCOPE("app::open_hall_of_fame", "file={}", log::path_str(session.hall_file));
    if (!session.assets) {
        return Unexpected<std::string>{"hall of fame: no data folder is open"};
    }
    session.right_button = true;
    auto art = ui::load_hall_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    const bool classic = session.program_is_classic();
    // The original fills a missing or damaged table at the look and writes it at once, highest score first; it is shown
    // sorted, as after a load (#1313). It stays as it was made for a write that failed: the next look tries again.
    if (classic && !session.default_hall && wants_first_hall(session.hall_file)) {
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        sim::Rng rng{static_cast<std::uint32_t>(now)};
        session.default_hall = make_default_hall(session, rng);
    }
    std::optional<sim::HallOfFame> shown = session.default_hall;
    if (classic && shown) {
        write_first_hall(session.hall_file, *shown);
        shown->normalise();
    }
    LoadedHall loaded = load_hall(session.hall_file, shown);
    if (loaded.unread) {
        session.file_notices.add(FileNotice::Kind::hall_unread, loaded.held);
    } else if (!loaded.damaged.empty()) {
        session.file_notices.add(FileNotice::Kind::hall_damaged, loaded.damaged);
    }
    show_names(session, loaded.hall);
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::HallScreen>(
        std::move(loaded.hall), std::move(*art), [] { return ui::Transition::pop().fading(true, false); },
        classic ? ui::EndPageKeys::original : ui::EndPageKeys::any_key)};
}

// The end of a game: per empire of the score list the ending clips, the score and the hall of fame; then finish.
bool end_begins_with_fade(const Session& session) {
    if (!session.game_end || !session.game_end->ending || session.audio_sink == nullptr) {
        return false;
    }
    const auto steps = ui::ending_steps(*session.game_end->ending);
    return !steps.empty() && steps.front().fade != ui::VideoFade::none;
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_end_of_game(Session& session,
                                                                    std::function<ui::Transition()> finish) {
    OPENMOO2_LOG_SCOPE("app::open_end_of_game", "scores={}", session.end_scores.size());
    if (!session.game_end) {
        return Unexpected<std::string>{"end of the game: the game is not over"};
    }
    if (session.net_game) {
        session.net_game->game_ended();
    }
    if (!session.assets || !session.files) {
        session.game_end.reset();
        return Unexpected<std::string>{"end of the game: no data folder is open"};
    }
    auto score_art = ui::load_score_art(*session.assets);
    if (!score_art) {
        hold_end(session, score_art.error());
        return Unexpected<std::string>{score_art.error()};
    }
    auto hall_art = ui::load_hall_art(*session.assets);
    if (!hall_art) {
        hold_end(session, hall_art.error());
        return Unexpected<std::string>{hall_art.error()};
    }
    const GameEnd end = *session.game_end;
    const std::vector<sim::ScoreView> scores = std::move(session.end_scores);
    session.game_end.reset();
    session.end_scores.clear();
    std::vector<ui::ScreenChain::Stage> stages;
    const bool classic = session.program_is_classic();
    const ui::EndPageKeys keys = classic ? ui::EndPageKeys::original : ui::EndPageKeys::any_key;
    // One round per empire of the score list: the ending clips (docs/re/videos.md "Endings"), its score screen, the
    // table. Only the invaders' home star can have several, also computer empires (docs/re/hall-of-fame.md section 1).
    // Shared by the pages: a score goes into the file when its page is there, not while a film still runs (#2180).
    const auto hall = std::make_shared<HallAtTheEnd>(session.hall_file, session.default_hall);
    for (const sim::ScoreView& view : scores) {
        // The clips need a sound sink.
        if (end.ending && session.audio_sink != nullptr) {
            auto steps = ui::ending_steps(*end.ending);
            if (!steps.empty()) {
                content::DataFiles& files = *session.files;
                audio::AudioSink& sink = *session.audio_sink;
                const ui::VideoFit fit = session.video_fit;
                const ui::VideoPace pace = session.video_pace;
                stages.push_back([steps = std::move(steps), &files, &sink, fit, pace]() -> std::unique_ptr<ui::Screen> {
                    return std::make_unique<ui::VideoSequenceScreen>(steps, make_video_loader(files, sink), fit, pace);
                });
            }
        }
        const auto outcome = std::make_shared<sim::HallOfFame::Outcome>();
        const auto enter = [hall, outcome, view, classic, art = *score_art]() -> std::string {
            sim::HallEntry entry;
            entry.leader = view.leader;
            entry.score = static_cast<std::int16_t>(view.parts.score);
            entry.race = static_cast<std::int16_t>(view.race);
            entry.difficulty = static_cast<std::uint8_t>(std::clamp(view.difficulty, 0, 4));
            entry.race_name = view.race_name;
            const HallScore score{.entry = entry, .cheated = view.cheated};
            *outcome = classic ? hall->place(score) : hall->enter(score);
            OPENMOO2_LOG_INFO("app", "hall of fame: empire {} scored {}: {}", view.empire, entry.score,
                              outcome->inserted ? "entered" : "not entered");
            if (outcome->message == sim::HallMessage::cheated) {
                return art->cheat_message;
            }
            if (outcome->message == sim::HallMessage::none) {
                return {};
            }
            return format_game_text(outcome->message == sim::HallMessage::best ? art->best_message : art->good_message,
                                    std::array<FormatArg, 1>{std::string_view{view.leader}});
        };
        // The original gives the score its place at the first click and writes the file when the message is closed, so
        // whoever ends the program before has no line in the table (docs/re/hall-of-fame.md section 4). In the Remake
        // it stands there as soon as the page shows it.
        stages.push_back([view, art = *score_art, hall, outcome, enter, keys,
                          classic]() -> std::unique_ptr<ui::Screen> {
            hall->page_opens();
            if (!classic) {
                return std::make_unique<ui::ScoreScreen>(view, art, std::function<ui::Transition()>{}, enter(), keys);
            }
            const auto leave = [hall, outcome] {
                *outcome = hall->save();
                return ui::Transition::pop();
            };
            auto page = std::make_unique<ui::ScoreScreen>(view, art, leave, std::string{}, keys);
            page->set_entering(enter);
            return page;
        });
        stages.push_back([&session, hall, outcome, art = *hall_art, keys]() -> std::unique_ptr<ui::Screen> {
            sim::HallOfFame shown = hall->hall();  // the file keeps the names of the data
            show_names(session, shown);
            const ui::HallGlow glow = outcome->inserted ? ui::HallGlow(outcome->place, 0) : ui::HallGlow{};
            return std::make_unique<ui::HallScreen>(std::move(shown), art, std::function<ui::Transition()>{}, keys,
                                                    glow);
        });
    }
    // Told when the pages of the end are over: what could not be saved, and why nobody else stands in the table.
    finish = [&session, hall, finish = std::move(finish)] {
        if (!hall->finish()) {
            session.file_notices.add(FileNotice::Kind::hall_not_saved, hall->in_the_way());
        }
        if (!hall->damaged().empty()) {
            session.file_notices.add(FileNotice::Kind::hall_damaged, hall->damaged());
        }
        return finish ? finish() : ui::Transition::pop();
    };
    session.in_game = false;  // slot 10 keeps the game from before its end, as in the original (#1130)
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::ScreenChain>(std::move(stages), std::move(finish))};
}

// Opens <clip>.LBX of the data folder as a video player.
ui::VideoLoader make_video_loader(content::DataFiles& files, audio::AudioSink& sink) {
    return
        [&files, &sink](std::string_view clip, bool waits) -> Expected<std::unique_ptr<ui::VideoPlayer>, std::string> {
            const auto path = files.file_path(std::format("{}.LBX", clip));
            if (!path) {
                return Unexpected<std::string>{std::format("archive '{}.LBX' is not in the data folder '{}'", clip,
                                                           content::to_utf8(files.dir()))};
            }
            std::ifstream in(*path, std::ios::binary | std::ios::ate);
            if (!in) {
                return Unexpected<std::string>{std::format("cannot open '{}'", content::to_utf8(*path))};
            }
            std::vector<std::uint8_t> bytes(static_cast<std::size_t>(in.tellg()));
            in.seekg(0);
            in.read(reinterpret_cast<char*>(bytes.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
                    static_cast<std::streamsize>(bytes.size()));
            if (!in) {
                return Unexpected<std::string>{std::format("cannot read '{}'", content::to_utf8(*path))};
            }
            auto player = ui::VideoPlayer::open(std::move(bytes), std::string{clip}, sink, waits);
            if (!player) {
                return Unexpected<std::string>{std::format("{}.LBX: {}", clip, player.error())};
            }
            return std::move(*player);
        };
}

// The frames of a logo with its colours, read when it is its turn.
ui::LogoLoader make_logo_loader(content::DataFiles& files) {
    return [&files](std::string_view archive, std::size_t entry) -> Expected<ui::LogoPicture, std::string> {
        const std::string name = std::format("{}.LBX", archive);
        ui::Assets assets(files);
        const auto head = assets.picture(name, entry);
        if (!head) {
            return Unexpected<std::string>{head.error()};
        }
        ui::LogoPicture out;
        if (const auto& part = (*head)->palette) {
            for (std::size_t i = 0; i < part->colours.size() && part->start + i < out.palette.size(); ++i) {
                out.palette[part->start + i] = part->colours[i];
            }
        }
        for (std::size_t f = 0; f < (*head)->frame_count; ++f) {
            auto frame = assets.sprite(name, entry, f);
            if (!frame) {
                return Unexpected<std::string>{frame.error()};
            }
            out.frames.push_back(std::move(*frame));
        }
        return out;
    };
}

// The opening comes once a run, also without the videos as in the original; scripts that skip the videos start with
// the finished menu, so their ticks count from there.
bool plays_menu_opening(const Options& options) noexcept {
    const bool scripted =
        options.headless || !options.snap.empty() || !options.snap_at.empty() || !options.input_script.empty();
    return !scripted || !options.skip_intro;
}

// The clips at program start, nullptr when skipped or none is in the data.
std::unique_ptr<ui::Screen> open_startup_videos(const Options& options, content::DataFiles& files,
                                                audio::AudioSink& sink, ui::VideoFit fit, ui::VideoPace pace) {
    if (options.skip_intro) {
        OPENMOO2_LOG_INFO("app", "start-up videos skipped (--skip-intro)");
        return nullptr;
    }
    std::vector<ui::VideoStep> steps;
    const bool start_clip = files.file_path(std::format("{}.LBX", ui::kStartClip)).has_value();
    for (const ui::VideoStep& step : ui::startup_steps(start_clip)) {
        if (files.file_path(std::format("{}.LBX", step.clip))) {
            steps.push_back(step);
        } else if (!step.optional) {
            OPENMOO2_LOG_WARN("app", "start-up clip '{}' is not in the data folder", step.clip);
        }
    }
    if (steps.empty()) {
        return nullptr;
    }
    return std::make_unique<ui::VideoSequenceScreen>(std::move(steps), make_video_loader(files, sink), fit, pace,
                                                     make_logo_loader(files));
}

// Films fill the window in the Remake, unless the player has switched that off (#520).
ui::VideoFit video_fit(const Options& options, const ComfortSettings& settings) noexcept {
    return options.presentation == Presentation::modern && (options.video_letterbox || settings.video_letterbox)
               ? ui::VideoFit::letterbox
               : ui::VideoFit::native;
}

ui::VideoPace video_pace(const Session& session, const ComfortSettings& settings) noexcept {
    return {.fade_speed = settings.fade_speed, .quick = session.program_is_remake()};
}

// What the box of a failed start asks (start_box.hpp).
bool picture_shown() noexcept {
    return g_picture_shown;
}
std::string start_failure() {
    return g_start_failure;
}
bool start_failed_by_options() noexcept {
    return g_start_failed_by_options;
}
void begin_start() noexcept {
    g_picture_shown = false;
    g_pictures = 0;
    g_busy_signs = 0;
    g_clocks = 0;
    g_clock_picture = 0;
    g_clock_hot = 0;
    g_waits = 0;
    g_waits_ended = 0;
    g_start_failure.clear();
    g_start_failed_by_options = false;
}
void note_picture_shown(bool worked_out) noexcept {
    g_picture_shown = true;
    g_pictures += worked_out ? 1 : 0;
}
std::int64_t pictures_worked_out() noexcept {
    return g_pictures;
}
std::int64_t clocks_shown() noexcept {
    return g_clocks;
}
int clock_picture() noexcept {
    return g_clock_picture;
}
std::int32_t clock_hot() noexcept {
    return g_clock_hot;
}
std::int64_t busy_signs_shown() noexcept {
    return g_busy_signs;
}
std::int64_t wait_pointers_shown() noexcept {
    return g_waits;
}
std::int64_t wait_pointers_ended() noexcept {
    return g_waits_ended;
}
void note_start_failure(const std::string& text, bool by_options) {
    if (!g_picture_shown) {
        g_start_failure = text;
        g_start_failed_by_options = by_options;
    }
}

// Set by the start code when the console log prints errors itself.
void set_console_shows_errors(bool shown) noexcept {
    g_console_shows_errors = shown;
}

// One run of the program; `restart_after_import` is set when the player chose another copy of the game in the settings
// and imported it: run() then starts the program again with the new data (#292), with `restart_options`.
// `dropped` = what was dropped on the window, also in the round before.
static int run_once(const Options& cli_options, bool& restart_after_import, Options& restart_options,
                    DroppedFiles& dropped) {
    // The comfort settings (#161) of the configuration file, then the command line on top. main_entry() names the file;
    // none = the defaults, so tests never depend on or change the user's settings.
    SettingsFile settings(content::from_utf8(cli_options.settings_file), content::from_utf8(cli_options.settings_older),
                          cli_options.settings_older_counts);
    const std::filesystem::path& settings_file = settings.path();
    ComfortSettings stored = default_comfort_settings();
    std::vector<ConfigMistake> settings_mistakes;
    std::filesystem::path settings_unread;   // there, but another program holds it
    std::filesystem::path settings_refused;  // there, but nothing in it can be used
    if (!settings_file.empty()) {
        LoadedConfig loaded = settings.load();
        settings_mistakes = std::move(loaded.mistakes);
        const std::filesystem::path fault = content::from_utf8(cli_options.settings_fault);
        settings_unread = cli_options.settings_unread ? (fault.empty() ? settings_file : fault) : loaded.unread;
        settings_refused = cli_options.settings_refused && !loaded.found ? fault : loaded.refused;
        for (const std::string& w : loaded.warnings) {
            OPENMOO2_LOG_WARN("config", "{}", w);
        }
        stored = loaded.config.comfort;
        OPENMOO2_LOG_DEBUG("config", "settings {} '{}'", loaded.found ? "read from" : "not found, defaults;",
                           log::path_str(settings_file));
    }
    const bool classic_mode = cli_options.presentation == Presentation::classic;
    ComfortSettings comfort = effective_comfort_settings(stored, classic_mode);
    Options options = cli_options;
    options.settings_unread = !settings_unread.empty();
    options.settings_refused = !settings_refused.empty();
    options.settings_fault = content::to_utf8(options.settings_unread ? settings_unread : settings_refused);
    if (options.monitor_look) {
        comfort.monitor.preset = *options.monitor_look;  // over the file, never written back
    }
    // Behind everything else, the import screen included: what is still being read beside the picture gets a moment to
    // stop.
    struct LastErrands {
        LastErrands() = default;
        LastErrands(const LastErrands&) = delete;
        LastErrands& operator=(const LastErrands&) = delete;
        LastErrands(LastErrands&&) = delete;
        LastErrands& operator=(LastErrands&&) = delete;
        ~LastErrands() {
            if (!wait_for_errands(std::chrono::seconds(1))) {
                crash::let_report_end(std::chrono::minutes(5));  // it may stand still because it has crashed (#2537)
            }
        }
    };
    const LastErrands last_errands;
    // First start (#292): without game data the import screen comes first (never in headless or scripted runs).
    // Without data folder: the import screen; the access settings chosen there are saved at once.
    {
        const bool chosen = options.language.has_value() || comfort.language_chosen;
        const Language language =
            language_without_data(chosen ? std::optional{options.language.value_or(comfort.language)} : std::nullopt);
        const AccessSettings before = stored.access;
        // The command line decides for this run only; what the import screen is told goes into the file.
        options.data_language = options.data_language.value_or(comfort.data_language);
        DataLanguage texts = *options.data_language;
        const FirstStart started = run_first_start(options, language, classic_mode ? nullptr : &stored.access, &texts,
                                                   classic_mode ? nullptr : &dropped);
        const bool other_texts = texts != *options.data_language;
        if (other_texts) {
            options.data_language = stored.data_language = texts;
        }
        const bool page_told = started == FirstStart::imported && !stored.data_language_told;
        stored.data_language_told = stored.data_language_told || page_told;  // by the page after the import
        if (!(stored.access == before) || other_texts || page_told) {        // chosen on the first start (#297, #1565)
            comfort = effective_comfort_settings(stored, classic_mode);
            if (const std::string err = settings.save(stored); !err.empty()) {
                OPENMOO2_LOG_WARN("app", "{}", err);
            }
        }
        switch (started) {
            case FirstStart::quit:
                return 0;
            case FirstStart::failed:
                return 1;
            case FirstStart::not_needed:
            case FirstStart::imported:
                break;
        }
    }
    // Settings that also come from the file.
    options.skip_intro = options.skip_intro || comfort.skip_intro;
    const auto turn_dir = [&options](const ComfortSettings& c) {
        if (!c.auto_save_every_turn) {
            return std::filesystem::path{};
        }
        return options.auto_save_dir.empty() ? save_folder(options, c) : content::from_utf8(options.auto_save_dir);
    };
    OPENMOO2_LOG_SCOPE("app::run", "mode={} headless={} frames={} load={}",
                       options.presentation == Presentation::classic ? "classic" : "modern", options.headless,
                       options.frames, options.load);
    // --input: scripted keys and clicks for headless runs.
    InputScript script;
    std::int64_t frame_limit = options.frames;
    if (!options.input_script.empty()) {
        const std::int32_t any = render::kMaxFramebufferSide;
        auto loaded = load_input_script(options.input_script,
                                        options.canvas_from_window
                                            ? render::Size{any, any}
                                            : render::Size{std::max(options.canvas_width, render::kClassicSize.w),
                                                           std::max(options.canvas_height, render::kClassicSize.h)});
        if (!loaded) {
            report_error(loaded.error());
            return 1;
        }
        script = std::move(*loaded);
        if (script.resizes_window() && !options.headless && options.window_shot.empty()) {
            report_error(
                std::format("{}: 'window' and 'minimise' work in runs without a visible window only (--headless)",
                            options.input_script));
            return 1;
        }
        if (script.closes_window()) {
            if (const std::string problem = script_close_problem(options); !problem.empty()) {
                report_error(std::format("{}: {}", options.input_script, problem));
                return 1;
            }
        }
    }
    if (frame_limit == 0 && (!script.events.empty() || !options.snap_at.empty() || !options.window_shot.empty())) {
        // A scripted run without --frames ends one frame after its last event or screenshot; a key of the number pad
        // arrives one frame after its line.
        std::int64_t last =
            script.events.empty() ? 0 : script.events.back().tick + (script.events.back().unseen() ? 1 : 0);
        for (const auto& s : options.snap_at) {
            last = std::max(last, s.first);
        }
        for (const auto& s : options.window_shot) {
            last = std::max(last, s.first);
        }
        frame_limit = last + 1;
    }
    std::size_t next_event = 0;
    NetStart net_start(options);  // outlives every line of the session's network game
    // The session: paths, mode, settings and the callbacks the screens use to remember things.
    Session session;
    if (!settings_file.empty()) {
        // The hall of fame stays in the user's folder, also when the configuration file is next to the program.
        const std::filesystem::path keep =
            cli_options.keep_dir.empty() ? settings_file.parent_path() : content::from_utf8(cli_options.keep_dir);
        session.hall_file = hall_file_in(keep, options.presentation == Presentation::classic);
        session.last_race_file = keep / "last-race.txt";
        session.edition_cache = keep / "edition-check.cache";
        session.seats_file = keep / "network-seats.txt";
    }
    session.main_menu = [&options, &session]() -> ui::Transition {
        auto menu = open_main_menu(options, session);
        if (!menu) {
            OPENMOO2_LOG_WARN("app", "no main menu after the end of the game: {}", menu.error());
            return ui::Transition::quit();
        }
        return ui::Transition::restart(std::move(*menu));
    };
    session.leave_saved = [&options, &session](const std::function<ui::Transition()>& then) {
        return leave_saved(options, session, then);
    };
    session.game_mode =
        options.presentation == Presentation::classic ? save::SidecarMode::classic : save::SidecarMode::modern;
    session.program_mode = session.game_mode;
    session.save_dir = save_folder(options, comfort);
    session.auto_save_dir = content::from_utf8(options.auto_save_dir);
    apply_settings(session, comfort);
    try {
        session.original_save_dirs = original_save_folders(data_folder(options));
    } catch (const content::ImportError&) {
        OPENMOO2_LOG_DEBUG("app", "no data folder yet, no saves of the original game listed");
    }
    // Save folder and rule tables.
    if (std::string problem = save_folder_problem(session.save_dir); !problem.empty()) {
        OPENMOO2_LOG_WARN("app", "{}", problem);
    }
    std::vector<sim::KeptNumber> limited;
    auto rules = load_rules(options, &limited);
    if (!rules) {
        report_error(rules.error());
        return 1;
    }
    session.rules = std::move(*rules);
    session.turn_save_dir = turn_dir(comfort);
    session.language = options.language.value_or(comfort.language);
    session.tables_limited = std::move(limited);
    ui::set_access_look(comfort.access, session.language);
    session.language_chosen = options.language.has_value() || comfort.language_chosen;
    session.data_language = options.data_language.value_or(DataLanguage::automatic);
    if (!settings_unread.empty()) {
        session.file_notices.add(FileNotice::Kind::settings_unread, settings_unread);
    } else if (!settings_refused.empty()) {
        session.file_notices.add(FileNotice::Kind::settings_refused, settings_refused);
    }
    // Callbacks that write a value back into the configuration file.
    const auto settings_not_saved = [&](const std::string& error) {
        report_error(error);
        session.file_notices.add(FileNotice::Kind::settings_not_saved, settings_file);
    };
    session.remember_rules = [&](bool classic, const std::vector<std::string>& ids) {
        note_rules(session, stored, comfort, classic, ids);
        if (!settings_file.empty()) {
            if (const std::string err = settings.save(stored); !err.empty()) {
                settings_not_saved(err);
            } else {
                OPENMOO2_LOG_INFO("app", "rule choice remembered in '{}'", log::path_str(settings_file));
            }
        }
    };
    const auto store_settings = [&] {
        if (const std::string err = settings.save(stored); !err.empty()) {
            settings_not_saved(err);
        }
    };
    session.remember_own_rules = [&](const OwnRuleSets& sets) {
        note_own_rules(session, stored, comfort, sets);
        store_settings();
    };
    session.remember_build_lists = [&](const std::vector<BuildList>& lists) {
        stored.build_lists = lists;
        comfort.build_lists = lists;
        store_settings();
    };
    if (!classic_mode) {
        session.remember_mods = [&](const std::vector<std::string>& mods) {
            stored.mods = comfort.mods = mods;
            store_settings();
        };
        session.open_mods = [&options, &session]() -> ui::Transition {
            auto window = open_mods(options, session);
            if (!window) {
                return cannot_open(session, window.error());
            }
            return ui::Transition::push(std::move(*window));
        };
        session.name_things = [&options, &session] { session.names_held = use_own_names(options, session); };
        session.remember_comforts = [&](const ComfortFeatures& values) {
            stored.comforts.leader_names = comfort.comforts.leader_names = values.leader_names;
            stored.comforts.leader_card = comfort.comforts.leader_card = values.leader_card;
            stored.comforts.book_still = comfort.comforts.book_still = values.book_still;
            session.comforts = comfort.comforts;
            store_settings();
        };
    }
    session.remember_options = [&](const GameOptions& values) {
        note_options(stored, comfort, values);
        store_settings();
    };
    GameMenuHost menu_host;  // filled below, once the sound and the settings screen exist
    session.game_menu = [&options, &session, &menu_host]() -> ui::Transition {
        auto menu = open_game_menu(options, session, menu_host);
        if (!menu) {
            return cannot_open(session, menu.error());
        }
        return ui::Transition::push(std::move(*menu));
    };
    session.last_slot_question = [&options, &session](bool load) {
        return ask_about_last_slot(options, session, load);
    };
    install_campaigns(options, session);
    // The first screen: --tactical, a campaign, the main menu (no --load) or the galaxy map of the save.
    std::unique_ptr<ui::Screen> base;
    std::unique_ptr<ui::Screen> colony;    // --colony: the colony screen over the map
    std::unique_ptr<ui::Screen> research;  // --research: the research box over the map
    std::uint8_t bar_index = 0;
    const bool mixed = mixed_data(options);
    if (!mixed && !options.tactical.empty()) {
        // --tactical FILE: the tactical combat screen of a battle set-up (docs/re/tactical-combat-screen.md)
        auto tactical = open_tactical_screen(options, session);
        if (!tactical) {
            report_option_error(tactical.error());
            return 1;
        }
        base = std::move(*tactical);
    } else if (mixed || outdated_data(options)) {
        // Version 1.1 or 1.2, or two games in one folder: said at once, whatever the start asked for; a run that was to
        // play ends with the error.
        const Language words =
            language_without_data(session.language_chosen ? std::optional{session.language} : std::nullopt);
        const std::string text = mixed ? mixed_data_text(options, words) : old_data_text(options, words);
        if (options.turns > 0 || !options.orders.empty() || !options.tactical.empty()) {
            report_option_error(text);
            return 1;
        }
        OPENMOO2_LOG_WARN("app", "no game can be played from the data: they {}",
                          mixed ? "are of two imports" : "are older than version 1.3");
        base = std::make_unique<NoMenuScreen>(text, words);
    } else if (!options.campaign.empty()) {
        // --campaign PATH: its first station
        session.save_to = content::from_utf8(options.save_to);
        auto started = start_campaign_folder(options, session);
        if (!started) {
            report_option_error(started.error());
            return 1;
        }
        base = std::move(started->next);
        colony = std::move(started->above);  // the screens of a new game over the main menu
    } else if (options.load.empty()) {
        // Without a save the program opens the main menu of the player's data; without data, the test picture.
        session.menu_opening = plays_menu_opening(options);
        auto menu = open_main_menu(options, session);
        if (const auto gone = needed_files_gone(session, false); menu && !gone.empty()) {
            base = std::make_unique<NoMenuScreen>(needed_files_text(gone, session.language, false), session.language);
        } else if (menu) {
            base = std::move(*menu);
            if (options.campaigns) {
                auto list = open_campaign_list(options, session);
                if (!list) {
                    report_option_error(list.error());
                    return 1;
                }
                colony = std::move(*list);  // over the menu
            }
        } else {
            OPENMOO2_LOG_INFO("app", "no main menu: {}", menu.error());
            if (session.files) {  // there are game data, but they have no menu
                const std::vector<std::string> missing = content::needed_files_missing(*session.files);
                const bool german = session.language == Language::german;
                // What helps: an import can go over an earlier import; any other folder needs an empty one.
                std::error_code ec;
                const bool imported = std::filesystem::exists(session.files->dir() / content::kManifestName, ec);
                const std::string_view advice =
                    imported
                        ? (german ? "Importiere dein Spiel noch einmal aus einer vollständigen Kopie: Starte das "
                                    "Programm zusätzlich mit --import-screen."
                                  : "Import your game once more from a complete copy: start the program with "
                                    "--import-screen added.")
                        : (german ? "Importiere dein Spiel aus einer vollständigen Kopie in einen leeren Ordner: "
                                    "Starte das Programm mit --import-screen und --data mit diesem Ordner."
                                  : "Import your game from a complete copy into an empty folder: start the program "
                                    "with --import-screen and --data with that folder.");
                std::string text =
                    german ? std::format("Das Hauptmenü lässt sich nicht zeigen.\n\n{}\n\n{}", menu.error(), advice)
                           : std::format("The main menu cannot be shown.\n\n{}\n\n{}", menu.error(), advice);
                if (!missing.empty()) {
                    text = needed_files_text(missing, session.language, false);
                }
                base = std::make_unique<NoMenuScreen>(std::move(text), session.language);
            } else {
                // A person reads which folder has no data (#2160); a run by a machine keeps the test picture.
                const Language words =
                    language_without_data(session.language_chosen ? std::optional{session.language} : std::nullopt);
                if (auto text = no_data_screen_text(options, words)) {
                    base = std::make_unique<NoMenuScreen>(std::move(*text), words);
                } else {
                    base = std::make_unique<TestPatternScreen>();
                    bar_index = render::kPatternFiller;
                }
            }
        }
    } else {
        // --load: then --order, --turns and the screen switches.
        session.save_to = content::from_utf8(options.save_to);
        if (!options.save_to.empty() && options.turns == 0) {
            OPENMOO2_LOG_WARN("app",
                              "--save-to {} is written after every turn end; without --turns no turn runs, so nothing "
                              "is written until a turn is ended with the TURN button",
                              options.save_to);
        }
        auto screen = open_galaxy_map(options, session);
        if (!screen) {
            report_option_error(screen.error());
            return 1;
        }
        base = std::move(*screen);
        if (const std::string why = start_needs_player(options, session); !why.empty()) {
            report_option_error(why);
            return 1;
        }
        if (session.turn && (options.turns > 0 || !options.orders.empty())) {
            OPENMOO2_LOG_WARN("app", "--turns and --order start from before the turn {} was saved in", options.load);
            session.turn.reset();
            forget_battle_lines(session);  // its battles come again, perhaps with another end
        }
        session.undo.observe(session);
        for (const std::string& order : options.orders) {
            // --order TEXT: player commands before the first frame (headless tests), as if given on the screens.
            auto command = sim::parse_command(order);
            if (!command) {
                report_option_error(std::format("--order \"{}\": {}", order, command.error()));
                return 1;
            }
            if (const sim::CommandResult r = issue_command(session, *command); !r.ok()) {
                report_option_error(
                    std::format("--order \"{}\": {} ({})", order, r.message, sim::to_string(r.refusal)));
                return 1;
            }
            session.undo.observe(session);
        }
        if (options.turns > 0 || !options.orders.empty()) {
            // --turns N: the turn button pressed N times before the first frame (headless tests). Nobody answers: at a
            // council the player abstains and refuses a ruling, so the votes of the others still count.
            sim::TurnHooks nobody;
            nobody.council_vote = [](const auto&, const auto&) { return sim::kCouncilNobody; };
            for (std::int64_t t = 0; t < options.turns; ++t) {
                OPENMOO2_LOG_DEBUG("app", "--turns: turn {} of {}", t + 1, options.turns);
                answer_by_itself(session);
                if (campaign_map_ended(session)) {
                    break;  // an answer has ended it
                }
                if (const std::string err = end_turn(session, nobody); !err.empty()) {
                    report_option_error(err);
                    return 1;
                }
                if (campaign_map_ended(session)) {
                    break;  // the player reads the result first
                }
            }
            auto after = map_behind_orders(options, session);
            if (!after) {
                report_option_error(after.error());
                return 1;
            }
            base = std::move(*after);
        }
        // --colony, --research, ... open a screen over the map.
        if (const std::string why = start_not_shown(options, session); !why.empty()) {
            report_option_error(why);
            return 1;
        }
        if (options.colony >= 0) {
            auto colony_screen = open_colony_screen(session, static_cast<std::uint16_t>(options.colony));
            if (!colony_screen) {
                report_option_error(colony_screen.error());
                return 1;
            }
            colony = std::move(*colony_screen);
        }
        if (options.colonies) {
            auto list = open_colonies_list(session);
            if (!list) {
                report_option_error(list.error());
                return 1;
            }
            colony = std::move(*list);  // shown instead of --colony's screen when both are given
        }
        if (options.research) {
            auto research_screen = open_research_screen(session);
            if (!research_screen) {
                report_option_error(research_screen.error());
                return 1;
            }
            research = std::move(*research_screen);
        }
        if (options.planets) {
            auto list = open_planets_list(session);
            if (!list) {
                report_option_error(list.error());
                return 1;
            }
            colony = std::move(*list);  // shown instead of the colonies list when both are given
        }
        if (options.diplomacy) {
            auto diplomacy_screen = open_diplomacy_screen(session);
            if (!diplomacy_screen) {
                report_option_error(diplomacy_screen.error());
                return 1;
            }
            colony = std::move(*diplomacy_screen);
        }
        if (options.report >= 0) {
            auto report = open_report_screen(session, static_cast<std::size_t>(options.report));
            if (!report) {
                report_option_error(report.error());
                return 1;
            }
            colony = std::move(*report);  // shown instead of the diplomacy screen
        }
        if (options.info >= 0) {
            auto info = open_info_screen(session, options.info);
            if (!info) {
                report_option_error(info.error());
                return 1;
            }
            colony = std::move(*info);
        }
        if (options.audience >= 0) {
            auto scene = open_audience_screen(session, static_cast<std::size_t>(options.audience));
            if (!scene) {
                report_option_error(scene.error());
                return 1;
            }
            colony = std::move(*scene);  // shown instead of the diplomacy screen
        }
        if (options.leaders) {
            auto leaders_screen = open_leaders_screen(session);
            if (!leaders_screen) {
                report_option_error(leaders_screen.error());
                return 1;
            }
            colony = std::move(*leaders_screen);
        }
        if (options.ship_design) {
            auto design_screen = open_ship_design_screen(session, options.design_slot);
            if (!design_screen) {
                report_option_error(design_screen.error());
                return 1;
            }
            colony = std::move(*design_screen);
        }
        if (options.fleets) {
            auto fleets_screen = open_fleets_screen(session);
            if (!fleets_screen) {
                report_option_error(fleets_screen.error());
                return 1;
            }
            colony = std::move(*fleets_screen);  // shown instead of the other lists when several are given
        }
    }

    // Window, audio sink (silent with --mute or headless) and the screen stack.
    // --window-shot needs the real video driver (and its graphics card), with a window that is never shown.
    const bool shots = !options.window_shot.empty() || (options.real_time && !options.watch_window);
    platform::Platform platform({.app_name = "OpenMOO2", .headless = options.headless && !shots});
    const DisplayStart display_start = start_display(options);
    const auto waits_for_screen = [&options] { return options.vsync && (!options.headless || options.real_time); };
    platform::Window window({.title = "OpenMOO2",
                             .size = options.window_size,
                             .base_size = uses_wide_stage(options, comfort.widescreen) && options.canvas_width == 0
                                              ? render::Size{854, 480}
                                              : render::kClassicSize,
                             .resizable = true,
                             .fullscreen = display_start.fullscreen,
                             .memory = display_start.memory,
                             .on_monitor = display_start.monitor,
                             .resolution = display_start.resolution,
                             .vsync = waits_for_screen() && options.refresh <= 0,
                             .hidden = shots,
                             .unseen = options.headless || shots,
                             .refresh = options.refresh,
                             .monitor = comfort.monitor.values()});
    DisplayKeeper keeper(window, display_start);
    const bool silent = stays_silent(options, platform::mute_requested_by_environment());
    // Declared after the platform and before the stack: players close the sink when the stack goes away.
    const SoundSystem sound_system = sound_of_player(silent, classic_mode);
    const std::unique_ptr<audio::AudioSink> sink =
        std::make_unique<audio::VolumeSink>(sound_system.stream(), volumes_of(comfort).films);
    session.audio_sink = sink.get();
    session.video_fit = video_fit(cli_options, comfort);
    session.video_pace = video_pace(session, comfort);
    ui::ScreenStack stack;
    stack.set_fade_speed(comfort.fade_speed);
    stack.set_animation_speed(comfort.animation_speed);
    stack.set_help_opener([&session](std::size_t record, ui::HelpLook look) {
        // The Remake wraps the lines of a table text that use no column and leaves out the pictures of the new game
        // screen's own buttons (#2456); Classic keeps the original's single line and its pictures.
        const bool classic = session.program_is_classic();
        std::unique_ptr<ui::Screen> out;
        if (session.assets) {
            out = ui::open_help_window(*session.assets, record, look, !classic, !classic);
            add_book_button(session, out.get(), record);
        }
        return out;
    });
    stack.set_original_keys([&session] { return session.program_is_classic(); });
    // What the text fields of the Remake work with (#1459): the signs the data's fonts have, and the clipboard.
    ui::TextTools text_tools{.paste = [&window] { return window.copied_text(ui::kPasteMax); },
                             .copy = [&window](const std::string& text) { window.copy_text(text); }};
    stack.set_text_tools([&session, &text_tools] {
        const DataLanguage data = names_language(session);
        text_tools.names = ui::name_signs(data);
        text_tools.own = ui::own_signs(data);
        return &text_tools;
    });
    // Order on the stack: base, end of game, research, colony or list, rule choice, start videos.
    if (session.files && base->name() != "no-menu") {
        // A game that goes, but not everywhere: said once at every start, until a complete copy is imported (#1442).
        const auto late = content::late_files_missing(
            [&session](std::string_view name) { return session.files->file_path(name).has_value(); },
            session.files->language());
        if (const auto gone = needed_files_gone(session, true); !gone.empty()) {
            // A save or a campaign was named: it goes on as far as it can.
            session.data_notice = render::utf8_to_font_text(folder_files_text(gone, session.language));
        } else if (!late.empty() && (late.size() < content::kLateFileCount || !run_by_machine(options))) {
            session.data_notice = render::utf8_to_font_text(late_files_text(late, session.language));
        }
    }
    stack.push(std::move(base));
    if (session.game_end) {
        // A scripted run (--turns) that ended the game: the end screens come up at once.
        auto flow = open_end_of_game(session, session.main_menu);
        if (flow) {
            stack.push(std::move(*flow));
            research.reset();
            colony.reset();
        } else {
            report_error(flow.error());
        }
    }
    if (research) {
        stack.push(std::move(research));
    }
    if (colony) {
        stack.push(std::move(colony));
    }
    if (session.rules_choice_pending) {
        // An imported original save: the rule choice comes before the game continues (A6). Scripted runs that end
        // turns or give orders before the first frame keep the 1.31 rules.
        session.rules_choice_pending = false;
        if (options.turns == 0 && options.orders.empty()) {
            if (auto rules_window = open_import_rules_screen(session)) {
                stack.push(std::move(*rules_window));
            } else {
                OPENMOO2_LOG_WARN("app", "rule choice for the imported save not offered: {}", rules_window.error());
            }
        }
    }
    if (options.load.empty() && options.campaign.empty()) {
        // Start-up videos before the (not yet existing) main menu; they need the player's data, which a plain start
        // without a data folder simply does not have.
        std::filesystem::path dir;
        try {
            dir = data_folder(options);
        } catch (const content::ImportError& e) {
            OPENMOO2_LOG_INFO("app", "no start-up videos: {}", e.what());
        }
        if (!dir.empty() && !options.skip_intro) {
            if (!session.files) {
                session.files = open_data_files(session, dir);
            }
            if (session.files->error().empty()) {
                stack.push(open_startup_videos(options, *session.files, *sink, session.video_fit, session.video_pace));
            }
        }
    }
    // Music and sound effects of the game (#206): the screens' cues and the game's actions go to GameAudio, which tells
    // GameSound what to play. --mute, OPENMOO2_MUTE and headless runs use silent sinks (the decisions are still logged
    // at info level). Declared after the session: it reads the music and sounds from the session's data files.
    GameSound game_sound(session.files.get(), sound_system, volumes_of(comfort));
    game_sound.watch_film(sink.get());
    // The choice among the tracks comes from the clock, as in the original; a test run always hears the same.
    const auto clock = std::chrono::system_clock::now().time_since_epoch();
    const auto seed = static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(clock).count());
    audio::GameAudio game_audio(game_sound, run_by_machine(options) ? 1U : seed);
    // What a change of the settings does to the sound at once, also to that of a film.
    const auto set_sound = [&] { take_sound_settings(game_sound, game_audio, comfort); };
    set_sound();
    session.pending_effects.clear();
    // The files in place of the game's sounds (#1883): looked for at the start, when the window Mods has closed and
    // when their switch changes, never while a sound plays. The own names of mods (#2490) come with the data and again
    // when that window has closed.
    // A file that another program holds is looked for again some times, without waiting: the game runs.
    constexpr std::chrono::seconds kLookAgain{10};
    constexpr int kMostLooks = 30;
    int looks_left = kMostLooks;
    std::optional<std::chrono::steady_clock::time_point> look_again{};
    bool own_sounds_known = false, own_sounds_on = false, mods_were_open = false;
    const auto look_for_own_files = [&] {
        const bool open = stack.has("mods");
        const bool closed = std::exchange(mods_were_open, open) && !open;
        const bool same = own_sounds_known && !closed && own_sounds_on == comfort.comforts.own_sounds;
        const bool again = look_again && looks_left > 0 && std::chrono::steady_clock::now() >= *look_again;
        if (classic_mode || (same && !again)) {
            return;
        }
        looks_left = same ? looks_left - 1 : kMostLooks;
        own_sounds_known = true;
        own_sounds_on = comfort.comforts.own_sounds;
        const std::chrono::milliseconds patience = same ? std::chrono::milliseconds{0} : kPatience;
        if (closed || (again && session.names_held)) {
            session.names_held = use_own_names(options, session, patience);
        }
        const FoundSounds found = find_own_sounds(options, session, patience);
        look_again.reset();
        if (found.held || session.names_held) {
            look_again = std::chrono::steady_clock::now() + kLookAgain;
        }
        game_sound.set_own_sounds(found.sounds);
    };
    const auto sync_game_audio = [&]() {
        look_for_own_files();
        game_sound.set_away(comfort.background_mute && !window.in_front());
        music_of_screens(stack, game_audio);
        for (const audio::EffectOrder& order : session.pending_effects) {
            game_audio.order(order);
        }
        session.pending_effects.clear();
        game_audio.tick();
        if (game_sound.take_reconnected()) {
            game_audio.device_came();  // music that could not start meanwhile
            stack.sound_device_came();
        }
    };
    // Clicks of the left button sound as in the original: one sound for fields, another one for the buttons of the
    // screens that tell them apart (a video has none).
    const auto play_click = [&](ui::ClickSound sound) {
        switch (sound) {
            case ui::ClickSound::none:
                break;
            case ui::ClickSound::field:
                game_audio.effect(audio::Effect::click);
                break;
            case ui::ClickSound::button:
                game_audio.effect(audio::Effect::button);
                break;
        }
    };
    // The pages of the settings (F10, Modern): what a change does at once.
    const auto act_on_settings = [&] {
        session.video_fit = video_fit(cli_options, comfort);
        session.video_pace = video_pace(session, comfort);
        window.set_monitor_look(comfort.monitor.values());
        set_sound();
        stack.set_fade_speed(comfort.fade_speed);
        stack.set_animation_speed(comfort.animation_speed);
        session.turn_save_dir = turn_dir(comfort);
        apply_settings(session, comfort);
        use_natural_names(session);
        ui::set_access_look(comfort.access, session.language);
    };
    // The file waits until the player accepts, Cancel takes everything back (#902).
    SettingsKeeper kept_settings({.file = settings,
                                  .stored = stored,
                                  .comfort = comfort,
                                  .session = session,
                                  .options = options,
                                  .in_force =
                                      [&] {
                                          ComfortSettings now = effective_comfort_settings(stored, classic_mode);
                                          if (options.monitor_look) {  // gone once the player has changed the look
                                              now.monitor.preset = *options.monitor_look;
                                          }
                                          return now;
                                      },
                                  .act = act_on_settings,
                                  .act_on_program = [&] { window.set_vsync(waits_for_screen()); },
                                  .window = [&]() -> SettingsKeeper::Undo {
                                      return [&, told = keeper.told(), before = window.display().memory()] {
                                          keeper.forget_since(told);
                                          window.display().restore(before);
                                      };
                                  },
                                  .report = settings_not_saved});
    // The settings row "Other copy of the game" (#292): the question, the save, the import screen over the game.
    const ui::SettingsScreen::ActionHandler settings_action = [&](std::string_view action) -> ui::Transition {
        if (action == "replay") {
            return open_replay(session);
        }
        if (action == "next_track") {
            game_audio.next_track();
        }
        if (action != "import") {
            return ui::Transition::stay();
        }
        return ask_reimport(
            session, options, window, [&restart_after_import] { restart_after_import = true; },
            texts_of_next_start(cli_options, options, stored),
            [&](DataLanguage chosen) {
                options.data_language = chosen;
                stored.data_language = comfort.data_language = chosen;
                stored.data_language_told = comfort.data_language_told = true;
                store_settings();
            });
    };
    // Monitor, resolution and full screen chosen there count at the next start too, also where openmoo2.ini names them.
    const bool start_is_set = options.fullscreen_given && !options.fullscreen_from_config;
    const DisplayRows::Chosen display_chosen = [&](DisplayChoice choice) {
        keeper.chosen(choice);
        kept_settings.take_window(display_change(window.display(), choice));
    };
    // What the picture is laid out for: the window, or the resolution chosen for full screen.
    const auto picture_area = [&] {
        const render::Size chosen = picture_resolution(options, window);
        return chosen.w > 0 ? chosen : window.output_size();
    };
    PictureRow picture_row(picture_area);
    // The canvas a battle gets, whatever is open now: the pages say by it which tiles of its panel have room.
    const auto battle_canvas = [&] {
        const auto shows_more = [](render::Size /*canvas*/, render::Size than, bool /*than_automatic*/) {
            return ui::battle_shows_more(than);
        };
        const int step = picture_step(picture_area(), options, comfort.widescreen, comfort.picture_size, shows_more);
        return wide_canvas(
            options, comfort.widescreen,
            render::compute_presentation(picture_area(), run_scaling(options, comfort.widescreen, false, step)));
    };
    // The pages (#540) are asked for by name, from the menus and the keys; the host has to outlive them.
    OwnPointerFiles own_pointer_files;
    const SettingsHost settings_host{
        .display = &window.display(),
        .monitor_state = [&window] { return window.monitor_state(); },
        .look_given = [&options] { return options.monitor_look.has_value(); },
        .values = [&stored] { return stored; },
        .changed = [&kept_settings](const ComfortSettings& values,
                                    bool accepted) { kept_settings.take(values, accepted); },
        .remember = [&kept_settings] { return kept_settings.remember(); },
        .released = [&kept_settings](const std::vector<std::string>& keys) { kept_settings.release(keys); },
        .typed_defaults = [&settings] { return settings.typed_defaults(); },
        .start_is_set = start_is_set,
        .display_chosen = display_chosen,
        .picture = &picture_row,
        .vsync = {.get = [&options] { return options.vsync; },
                  .set =
                      [&](bool on) {
                          options.vsync = on;
                          kept_settings.take_program([on](ProgramSettings& p) { p.vsync = on; });
                      },
                  .named = options.vsync_given},
        // The system's pointer is what `auto` means in the Remake; so the file says nothing about Classic.
        .pointer =
            {.get = [&options] { return static_cast<int>(pointer_style(options)); },
             .set =
                 [&](int number) {
                     const auto style = static_cast<PointerStyle>(number);
                     options.pointer = style;
                     own_pointer_files.looked = false;  // picked anew: the folder may have changed
                     kept_settings.take_program([style](ProgramSettings& p) {
                         p.pointer = style == PointerStyle::system ? PointerChoice::automatic : choice_of(style);
                     });
                 },
             .named = options.pointer.has_value() && !options.pointer_from_config,
             .race_name = [&session](std::size_t race) { return shown_people(session, race); },
             .picture =
                 [&](int number) {
                     return pointer_sample(static_cast<PointerStyle>(number), session, own_pointer_files);
                 },
             .note = [&]() -> std::optional<ui::Bilingual> {
                 if (pointer_style(options) != PointerStyle::own_files || own_pointer_files.get(session)) {
                     return std::nullopt;
                 }
                 return ui::Bilingual{
                     "No picture found that can be used: you see the pointers of the original. Put PNG files into "
                     "the folder pictures/pointers beside your saves, then choose this again.",
                     "Kein Bild gefunden, das sich verwenden lässt: Du siehst die Zeiger des Originals. Lege "
                     "PNG-Dateien in den Ordner pictures/pointers neben den Spielständen und wähle dies neu."};
             }},
        .sound_devices = [] { return platform::sound_devices(); },
        .sound_channels = [&comfort] { return platform::sound_channels(comfort.sound_device); },
        .sound_rooms = sound_system.has_rooms,
        .other = settings_action,
        .canvas = battle_canvas,
        .over_map = [&stack] { return only_map_open(stack); },
        .setting_up = [&stack] { return stack.has("new-game-options"); }};
    install_settings_pages(session, settings_host, menu_host, classic_mode);
    // F10: the menu with the buttons of the pages, over whatever is open (menus.hpp); on such a menu the key closes it.
    const auto open_settings = [&]() {
        if (classic_mode || !settings_may_open(stack)) {
            return false;
        }
        const auto page = ui::settings_page_named(options.settings_page);
        ui::Transition next = page ? session.settings_page(*page) : open_menu_of_settings(session, *stack.top());
        if (next.kind != ui::Transition::Kind::push) {
            next = menu_host.remake_settings();  // pictures we do not know: a plain list of the pages
        }
        options.settings_page.clear();  // --settings-page: only at the start
        if (next.kind != ui::Transition::Kind::push) {
            return false;
        }
        stack.push(std::move(next.next));
        return true;
    };
    menu_host.volumes = [&] { return std::pair{comfort.music_volume, comfort.effects_volume}; };
    menu_host.set_volume = [&](bool effects, int percent, bool released) {
        (effects ? stored.effects_volume : stored.music_volume) = percent;
        const ComfortSettings now = effective_comfort_settings(stored, classic_mode);
        comfort.music_volume = now.music_volume;
        comfort.effects_volume = now.effects_volume;
        comfort.clicks_volume = now.clicks_volume;
        comfort.films_volume = now.films_volume;
        set_sound();
        if (released) {
            if (effects) {
                game_audio.effect(audio::Effect::volume_sample);
            }
            store_settings();
        }
    };
    menu_host.keep_volumes = [&] { store_settings(); };
    // A key that presses a marked place sounds as the click it stands for.
    stack.on_mark_press([&](render::Point at) { play_click(stack.click_sound(at)); });
    stack.on_kept_key([&](const ui::InputEvent& event) { play_click(stack.key_sound(event)); });
    Comforts comforts(options, session, stack, comfort);
    comforts.on_next_track([&game_audio] { game_audio.next_track(); });
    // A tip was told (#1053): it does not come again, nor in the next run.
    comforts.on_tip_told([&] {
        stored.tip_wait_all_told = comfort.tip_wait_all_told = true;
        store_settings();
    });
    bool script_shift = false;  // Shift is held down in an input script
    bool script_ctrl = false;   // and Ctrl
    OneButton one_button;
    EdgeScroll edge_scroll;  // the map at the window's edge (#437, Remake)
    // The question of the first start (#306, #1068); its answer goes to the settings file.
    TutorialOffer tutorial(session, stack,
                           tutorial_may_offer(options, classic_mode) && !settings_file.empty() &&
                               !stored.tutorial_offered && !tutorial_folder(options).empty(),
                           [&](bool yes) {
                               stored.tutorial_offered = true;
                               store_settings();
                               if (yes) {
                                   stack.request(open_tutorial(options, session));
                               }
                           });
    // The first question blocks the whole menu. Only the box itself clicks.
    tutorial.on_press([&] { play_click(ui::ClickSound::field); });
    ClickSounds click_sounds;
    const auto click_sound = [&](const ui::InputEvent& ev, bool on_guide = false) {
        const bool press = ev.type == ui::InputEvent::Type::mouse_down && ev.button == ui::MouseButton::left;
        if (tutorial.layer().shown()) {
            return;  // it clicks by itself, for the presses it takes
        }
        const ui::ClickSound sound = click_sounds.heard(ev, stack, session.program_is_classic());
        play_click(on_guide && press ? ui::ClickSound::field : sound);
    };
    // The guide of a campaign (#532): what it clicks goes the way of the player's clicks, past its own lock.
    CampaignGuide guide(
        session, stack, comfort,
        [&](const ui::InputEvent& ev) {
            click_sound(ev);
            stack.handle(ev);
            session.undo.observe(session);
        },
        options.headless ? options.guide_play : 0, options.guide_choice);
    EditorTestBar test_bar(session, stack);   // over the map while a campaign of the editor is tested (#1638)
    PanelsBeside mod_panels(session, stack);  // of mods, beside the map and three other screens (#2846)
    comforts.on_mod_panels([&mod_panels] { return mod_panels.next(); });
    // A panel takes an event before the comforts; the tooltips have to hear where the pointer goes all the same.
    const auto panel_takes = [&](const ui::InputEvent& ev, render::Point stage) {
        if (!mod_panels.mouse(ev, stage, ev.pos)) {
            return false;
        }
        (void)comforts.mouse(ev);
        if (ev.type == ui::InputEvent::Type::mouse_move) {
            stack.pointer_left();  // nothing below the panel stays lit
        }
        return true;
    };
    WindowPictures window_pictures;  // F12 (#2819)
    // Keys go through here: F12 saves a picture of the window, F10 opens the menu of the settings (also from an input
    // script), the comforts take their keys (Remake only), everything else goes to the stack.
    const auto deliver_key = [&](const ui::InputEvent& ev) {
        log_input(ev, stack);
        if (ev.type == ui::InputEvent::Type::key_down && ev.key == ui::Key::function && ev.number == 12 &&
            session.program_is_remake()) {
            if (!ev.repeat) {
                window_pictures.ask();
            }
            return;  // it changes nothing: no window closes, no film ends, no run of turns stops
        }
        if (ev.type == ui::InputEvent::Type::key_down && comforts.interrupt_run(ev)) {
            return;  // a key stops a run of turns and does nothing else
        }
        if (test_bar.key(ev)) {
            return;
        }
        if (guide.key(ev)) {
            return;
        }
        if (tutorial.key(ev)) {
            return;  // the offer of the tutorial waits for its answer
        }
        if (ev.type == ui::InputEvent::Type::key_down && ev.key == ui::Key::function && ev.number == 10 &&
            open_settings()) {
            return;
        }
        const bool typing = !stack.empty() && stack.top()->takes_text() && session.program_is_remake();
        if (const auto whose = typing ? key_while_typing(stack.top()->name(), ev, comfort) : TypingKey::program;
            whose != TypingKey::program) {
            if (whose == TypingKey::field) {
                stack.handle(ev);
                session.undo.observe(session);
            }
            return;
        }
        // The player's own keys (#299): from here on the press is the program's own key for that action.
        ui::InputEvent meant = ev;
        const bool letter = ev.key == ui::Key::character || ev.key == ui::Key::space;
        if (!stack.empty() && !(letter && stack.top()->takes_text())) {  // a letter of a name stays what it is
            const auto bound = ui::apply_key_bindings(stack.top()->name(), ev, comfort.keys);
            if (!bound) {
                return;  // the key was moved away from its action
            }
            const bool classic = session.program_is_classic();
            meant = ui::with_sign(stack.top()->name(), *bound, classic);
        }
        if (comforts.key(meant) || mod_panels.escape(meant)) {
            return;
        }
        play_click(stack.key_sound(meant));
        stack.handle(meant);
        session.undo.observe(session);
    };
    // A character for the text field on top; a field that has closed since then gets the key instead (#874).
    const auto deliver_text = [&](std::uint32_t character, bool repeat) {
        const bool classic = session.program_is_classic();
        const bool field = !stack.empty() && stack.top()->takes_text();
        const DataLanguage data = names_language(session);
        const FieldText takes = classic                        ? FieldText::original
                                : !field                       ? FieldText::game
                                : stack.top()->takes_umlauts() ? ui::own_signs(data)
                                                               : ui::name_signs(data);
        auto typed = typed_event(character, takes);
        if (!typed) {
            return;
        }
        typed->repeat = repeat;
        if (!field) {
            deliver_key(as_key(*typed));
            return;
        }
        log_input(*typed, stack);
        if (!tutorial.key(*typed)) {
            stack.handle(*typed);
            session.undo.observe(session);
        }
    };
    // --settings-screen (headless tests).
    if ((options.settings_screen || !options.settings_page.empty()) && !open_settings()) {
        report_error(
            "--settings-screen, --settings-page: the screen could not be opened (it needs the game's data folder)");
        return 1;
    }
    // What draws: the surface of the screens, the canvas around it, the wide stage with its backdrop.
    ui::Surface surface;
    render::Framebuffer8 canvas;
    WideStage wide_stage;
    FilmStage film_stage;
    SceneStage scene_stage;
    SceneArea scene_place;    // of the scene in true colours that is shown now
    ui::TrueScene scene;      // no picture = none
    bool scene_seen = false;  // the last picture of the window was one
    ui::Backdrop backdrop;
    const ui::Assets* backdrop_assets = nullptr;  // whose pictures the backdrop shows
    // What the screen that fills the picture gets. Two screens may stand at different scales: the size the player has
    // chosen counts for one that shows more by it (#454).
    struct WantedSize {
        bool fills_height = false;
        int step = 0;
        std::optional<OwnStep> own{};  // of a screen with a size of its own (#1726)
        std::size_t beside = 0;        // the panels of mods beside it (PanelsBeside::shape)
        bool operator==(const WantedSize&) const = default;
    };
    const auto wanted_size = [&] {
        const auto shows_more = [&](render::Size finer, render::Size than, bool than_automatic) {
            return stack.shows_more(finer, than, than_automatic);
        };
        if (const auto own = stack.own_size()) {
            const OwnStep found = own_step(picture_area(), options, comfort.widescreen, comfort.picture_size, *own);
            return WantedSize{.step = found.step, .own = found};
        }
        const bool fills_height = stack.fills_height();
        return WantedSize{
            fills_height,
            fills_height ? 0
                         : picture_step(picture_area(), options, comfort.widescreen, comfort.picture_size, shows_more),
            {},
            mod_panels.shape()};
    };
    WantedSize laid_for;
    std::int32_t panel_factor = 1;  // dots of the picture per dot of a panel
    // The setting and the window may change at any time (settings screen, resizing, F11).
    render::Size logged_stage{};
    const auto lay_out = [&]() {
        const auto at_scale = [&](bool fills_height, int step) {
            return window.layout(run_scaling(options, comfort.widescreen, fills_height, step),
                                 picture_resolution(options, window));
        };
        laid_for = wanted_size();
        const render::Presentation now = at_scale(laid_for.fills_height, laid_for.step);
        const bool wide = uses_wide_stage(options, comfort.widescreen);
        const bool own = laid_for.own && wide;
        // By the finest size of all: a scene can lead to another screen than the one it came from (a landing, the
        // council, the map).
        stack.set_scene_fades(scene_changes_scale(picture_area(), options, comfort.widescreen, comfort.picture_size));
        const std::int32_t factor =
            now.chosen ? box_factor(picture_area(), options, comfort.widescreen, laid_for.step) : 1;
        // The panels of mods take the first columns of the window, the screen gets the others.
        panel_factor = factor;
        mod_panels.look(now.logical, factor);
        const bool strip = mod_panels.panels().strip() > 0;
        const auto beside_panels = [strip](render::Size most, render::Size stage, std::int32_t dots) {
            const std::int32_t rest = stage.w - (strip ? ui::mod_panel_strip(stage, dots) : 0);
            return render::Size{std::min(most.w, rest), most.h};
        };
        const render::Presentation automatic = at_scale(false, 0);
        stack.set_canvas(
            own ? now.logical : beside_panels(wide_canvas(options, comfort.widescreen, now), now.logical, factor),
            {.now = now.chosen || own,
             .box_factor = factor,
             .other_canvases = (comfort.picture_size > 0 || own || laid_for.beside != 0) && wide,
             .automatic = beside_panels(wide_canvas(options, comfort.widescreen, automatic), automatic.logical, 1)});
        if (laid_for.own) {
            stack.own_size_room(laid_for.own->larger, laid_for.own->finer, laid_for.own->steps);
        }
        if (logged_stage != now.logical) {
            logged_stage = now.logical;
            OPENMOO2_LOG_INFO("app", "canvas {}x{}, scale {}, dest {},{} {}x{}", now.logical.w, now.logical.h,
                              now.scale, now.dest.x, now.dest.y, now.dest.w, now.dest.h);
        }
        return now;
    };
    render::Presentation p = lay_out();
    // The picture sits in the middle of the canvas; its size depends on the visible screen.
    const auto origin = [&]() { return picture_origin(p.logical, stack.picture_size(), mod_panels.panels().strip()); };
    const auto on_picture = [&](render::Point canvas_pixel) {
        const render::Point o = origin();
        return render::Point{canvas_pixel.x - o.x, canvas_pixel.y - o.y};
    };
    comforts.on_panel_tooltip([&](render::Point at) -> std::optional<std::string> {
        const render::Point o = origin();
        const render::Point stage{at.x + o.x, at.y + o.y};
        return mod_panels.covers(stage, at) ? std::optional{mod_panels.panels().tooltip(stage, at)} : std::nullopt;
    });
    // Snapshots and scripted positions are those of the whole canvas with --canvas-width, else of the screen picture.
    const bool whole_canvas = options.canvas_width > 0 || options.canvas_from_window;
    std::optional<render::Point> mouse;            // last mouse position in canvas pixels; none until the mouse moved
    std::optional<render::Point> mouse_in_window;  // the same in window pixels; none = it came from a script
    bool pointer_outside = false;  // it has left the window since then, or the window has lost the focus
    // Again, for another window, setting or screen: the pointer stays where the hand has it. A screen that stands at
    // another scale than the one before hears where that is, after a fade when it has ended: during it the stack passes
    // nothing on.
    render::Size laid_window = window.output_size();
    PointerNews pointer_news;
    const auto lay_out_again = [&] {
        const render::Presentation before = p;
        auto* const page = dynamic_cast<ui::SettingsScreen*>(stack.top());
        const std::optional<render::Point> on_page =
            page != nullptr && mouse ? std::optional{page->in_frame(on_picture(*mouse))} : std::nullopt;
        const std::int32_t strip_before = mod_panels.panels().strip();
        p = lay_out();
        const render::Size window_before = std::exchange(laid_window, window.output_size());
        if (mouse_in_window && !(p == before)) {
            mouse = render::window_to_logical(p, *mouse_in_window);
            if (page != nullptr) {  // one of its lines did it: that line stays under the pointer
                page->resized(window_before == laid_window ? on_page : std::nullopt, on_picture(*mouse));
            }
            if (pointer_has_moved(before, p, window_before != laid_window,
                                  uses_wide_stage(options, comfort.widescreen))) {
                pointer_news.size_changed(window_before != laid_window);
            }
        }
        if (window_before != laid_window) {
            edge_scroll.left();  // the map scrolls again once the pointer moves at the new edge
        }
        if (!(p == before)) {
            const bool rests = window_before != laid_window && mouse_in_window && !pointer_outside;
            comforts.picture_moved(rests ? std::optional{on_picture(*mouse)} : std::nullopt);
        }
        if (strip_before != mod_panels.panels().strip()) {  // the screen lies elsewhere under the resting pointer
            pointer_news.size_changed();
            comforts.picture_moved(std::nullopt);
        }
        if (mouse) {
            pointer_news.tell(stack, on_picture(*mouse), pointer_outside);
        }
    };
    // Before an input: with a chosen size the input before it may have opened a screen at another scale (#454).
    const auto follow_screen = [&] {
        const bool beside = laid_for.beside != 0 || mod_panels.shape() != 0;
        if ((comfort.picture_size > 0 || laid_for.own || stack.own_size() || beside) && !(wanted_size() == laid_for)) {
            lay_out_again();
        } else if (beside) {  // a box may have opened over the screen since the last event
            mod_panels.look(p.logical, panel_factor);
        }
    };
    const auto wide_run = [&]() { return uses_wide_stage(options, comfort.widescreen); };
    std::int64_t frame = 0;  // of a run in real time: the ticks so far
    // The game runs beside the window, which goes on showing the last picture at an even pace whatever a round takes
    // (#2408). Without a window every tick has its picture, one after the other.
    const bool beside = !options.headless || options.real_time;
    PointerSize pointer_size;  // of the system's
    PointerLook pointer_look;  // of a set (#2426), which the system moves, too
    // In the Remake the original's pictures are shown the same way, as a set that has no drawing of its own: so they
    // are as large as the drawn ones at every size, and as sharp as the window (#2818).
    const auto pointer_set = [&]() -> ui::PointerSetPtr {
        static const auto kOnlyOriginal = std::make_shared<const ui::PointerSet>();
        const PointerStyle style = pointer_style(options);
        if (ui::PointerSetPtr looks = pointers_of(style, session, own_pointer_files)) {
            return looks;
        }
        const bool original = !classic_mode && style != PointerStyle::system && surface.pointer_images() != nullptr;
        return original ? kOnlyOriginal : nullptr;
    };
    // Classic: the game draws one of the original's pointers itself; else the player sees the system's or that of a
    // set.
    const auto own_pointer = [&] {
        return pointer_style(options) != PointerStyle::system && surface.pointer_images() != nullptr && !pointer_set();
    };
    // A run without the clock gives each tick its time, so its pictures are the same every time.
    const auto pointer_time = [&] {
        return beside ? std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                      : std::chrono::milliseconds{frame * 1000 / ui::ScreenStack::kTicksPerSecond};
    };
    // The picture at the pointer: the clock of a turn that starts by itself, else what the screen wants. `laid_clock`:
    // the one of a wait that begins now.
    int laid_clock = 0;
    const auto pointer_number = [&] {
        return laid_clock != 0                                 ? laid_clock
               : session.clock.shown()                         ? session.clock.number()
               : mod_panels.covers(*mouse, on_picture(*mouse)) ? ui::kPointerNormal
                                                               : stack.pointer_cursor(on_picture(*mouse));
    };
    // Hands the picture of a set over to the window, when there is another one to show. `hot` = the dot of the
    // original's picture that clicks, `factor` = ScreenStack::pointer_factor.
    const auto show_set = [&](const ui::PointerSetPtr& looks, int number, bool battle, std::int32_t hot,
                              std::int32_t factor) {
        const auto news = pointer_look.follow({.looks = looks,
                                               .number = number,
                                               .battle = battle,
                                               .hot = hot,
                                               .moves = comfort.pointer_moves && !ui::access_look().calm,
                                               .rows = p.logical.h,
                                               .rows_shown = p.dest.h * factor,
                                               .percent = comfort.pointer_size,
                                               .surface = &surface},
                                              pointer_time());
        if (news) {
            window.set_system_pointer_visible(news->then.film != nullptr);
            if (news->then.film) {
                window.set_pointer_film(news->once.film, news->once.side, news->then.film, news->then.side,
                                        news->since);
            }
        }
    };
    const auto follow_pointer = [&](const ui::PointerSetPtr& looks, int number, bool battle) {
        show_set(looks, number, battle, battle ? stack.pointer_hot(number) : 0, stack.pointer_factor());
    };
    // What the screens said of the picture drawn last: it is put together once more for the clock when the question
    // over them has gone (`again`).
    struct Look {
        bool stars = false;
        bool framed = false;
        bool battle = false;  // the pointers of a battle: other pictures under the same numbers
        std::int32_t fade = ui::ScreenStack::kFadeSteps;
        std::int32_t pointer_factor = 1;
        std::int32_t clock_hot = 0;  // the dot of a battle's clock that clicks
    };
    Look look_drawn;
    const auto look_now = [&] {
        return Look{
            .stars = wide_run() && backdrop.loaded() && stack.top() != nullptr && !stack.top()->black_surround(),
            .framed = stack.framed(),
            .battle = stack.has("tactical"),
            .fade = stack.fade_level(),
            .pointer_factor = stack.pointer_factor(),
            .clock_hot = stack.has("tactical") ? ui::kBattlePointerHot : 0};
    };
    // The dot of the original's picture that clicks. That of a clock which is laid now belongs to the picture drawn
    // last: its battle, or the question over it, may be closed already.
    const auto pointer_dot = [&](int number) {
        if (laid_clock == 0) {
            return stack.pointer_hot(number);
        }
        g_clock_hot = look_drawn.clock_hot;
        return look_drawn.clock_hot;
    };
    const auto compose = [&](bool with_pointer, bool again = false) -> const render::Rgba32Image& {
        const Look look = again ? look_drawn : look_now();
        std::optional<WideStage::Pointer> pointer;
        if (with_pointer && mouse && surface.pointer_images() != nullptr) {
            const int number = pointer_number();
            pointer = {surface.pointer_images().get(), number,
                       pointer_place(options, *mouse), look.pointer_factor,
                       comfort.pointer_size,           pointer_dot(number)};
        }
        return wide_stage.compose(surface, p.logical, look.stars ? &backdrop : nullptr, look.fade, pointer, look.framed,
                                  &mod_panels.panels());
    };
    // The window's picture of a scene in true colours, as light as `level` says.
    const auto compose_scene = [&](bool with_pointer, std::int32_t level) {
        std::optional<WideStage::Pointer> pointer;
        if (with_pointer && mouse && surface.pointer_images() != nullptr) {
            const int number = pointer_number();
            pointer = {surface.pointer_images().get(), number, *mouse, 1, comfort.pointer_size,
                       stack.pointer_hot(number)};
        }
        return scene_stage.compose(scene, scene_place.frame, surface, level, pointer, origin());
    };
    // The pixel of the window under the middle of the mouse's dot.
    const auto mouse_on_window = [&] {
        return render::Point{p.dest.x + (2 * mouse->x + 1) * p.dest.w / (2 * p.logical.w),
                             p.dest.y + (2 * mouse->y + 1) * p.dest.h / (2 * p.logical.h)};
    };
    // The pointer that lies over the window now, for a picture of it: the system draws it, so it is not in what the
    // window shows.
    const auto pointer_over_window = [&]() -> WindowPictures::Pointer {
        if (!mouse || pointer_outside || own_pointer()) {
            return {};
        }
        const render::Point at = mouse_in_window ? *mouse_in_window : mouse_on_window();
        if (pointer_set()) {
            PointerLook::Seen seen = pointer_look.seen(p.dest.h, p.dest.h, pointer_time());
            return {std::move(seen.picture), {at.x - seen.hot.x, at.y - seen.hot.y}};
        }
        // Our arrow; its size counts in units of the pointer, which can be several pixels each.
        const std::int32_t side =
            pointer_size.side() * std::max(p.dest.h, 1) / std::max(window.pointer_units(p.dest.h), 1);
        return {side > 0 ? ui::plain_arrow(side) : render::Rgba32Image{}, at};
    };
    const auto snapshot = [&](const std::string& path) {
        // The pointer of a set is no part of the picture: laid over a copy, only for --snap-pointer.
        if (options.snap_pointer && mouse && pointer_set() && (scene.picture != nullptr || !scene_seen)) {
            render::Rgba32Image picture;
            render::Point at = *mouse;
            std::int32_t of = p.logical.h;
            if (scene.picture != nullptr) {
                picture = *compose_scene(false, stack.fade_level()).picture;
                at = mouse_on_window();
                at = {at.x - scene_place.place.x, at.y - scene_place.place.y};
                of = p.dest.h;
            } else if (whole_canvas) {
                picture = compose(false);
            } else {
                render::to_rgba32(surface.pixels(), surface.rgb_palette(stack.fade_level()), picture);
                at = on_picture(*mouse);
            }
            pointer_look.lay_over(picture, at, p.dest.h, of, pointer_time());
            return write_snapshot(picture, path);
        }
        if (scene.picture != nullptr) {
            return write_snapshot(*compose_scene(options.snap_pointer, stack.fade_level()).picture, path);
        }
        if (scene_seen) {  // the last round drew nothing: what it left is still seen
            return write_snapshot(scene_stage.last(), path);
        }
        if (whole_canvas) {
            return write_snapshot(compose(options.snap_pointer), path);
        }
        const std::optional<render::Point> at = mouse ? std::optional{on_picture(*mouse)} : std::nullopt;
        return write_snapshot(surface, path,
                              pointer_for_snapshot(options, stack, session.clock, at, comfort.pointer_size),
                              stack.fade_level());
    };
    // The main loop: events, scripted input, screen ticks, sound, drawing.
    using Clock = std::chrono::steady_clock;
    const auto tick_length = std::chrono::nanoseconds{1'000'000'000 / ui::ScreenStack::kTicksPerSecond};
    ui::TickPacer pacer{tick_length};
    bool running = true;
    const void* drawn_screen = nullptr;  // what the last picture was made of
    render::Presentation drawn_for{};
    // The window was closed, by the player, a script or the system: the game is saved as when the player leaves through
    // the menu. When that fails and the player can answer, the window stays open and asks (#603).
    std::weak_ptr<void> leave_question;  // the question stands
    const auto close_window = [&](bool may_save, bool may_ask) {
        OPENMOO2_LOG_DEBUG("app", "the window is closed: in game={}, may save={}, may ask={}", session.in_game,
                           may_save, may_ask);
        const auto standing = std::make_shared<int>(0);
        auto question = may_save ? close_program(options, session, may_ask, standing) : nullptr;
        if (!question) {
            running = false;
        } else if (leave_question.expired()) {
            leave_question = standing;
            stack.push(std::move(question));
        }
    };
    // A test run without a folder of its own saves nothing (#556).
    const bool saves_on_close =
        !options.headless && !(run_by_machine(options) && session.save_dir.empty() && session.auto_save_dir.empty());
    std::vector<platform::Event> kept_events;  // Classic: pressed while a turn was worked out, for the next round
    bool close_asked = false;                  // the X was clicked; waits for the end of a fade
    // What the program has to say of its start, each once.
    ProgramWords program_words;
    program_words.files = !classic_mode && !run_by_machine(options);
    // A folder of the saves that is not there and cannot be made: the Remake says so once at its start.
    std::string& lost_folder = program_words.lost_folder;
    lost_folder = classic_mode || run_by_machine(options) ? std::string{}
                                                          : lost_save_folder_text(session.save_dir, session.language);
    if (lost_folder.empty() && !classic_mode && !run_by_machine(options)) {
        lost_folder = unread_save_folder_text(session.save_dir, session.language);
    }
    // A path that is only too long says more than "not there": Windows calls such a folder so (#2150).
    if (!classic_mode && !run_by_machine(options)) {
        if (std::string long_path = long_save_folder_text(session.save_dir, session.language); !long_path.empty()) {
            lost_folder = std::move(long_path);
        }
    }
    // Lines of the settings file that are not understood: the Remake says so, once for each change of them (#1092).
    note_rules_in_part(settings_mistakes, classic_mode ? sim::RuleMode::classic : sim::RuleMode::remake,
                       classic_mode ? session.last_rules_classic : session.last_rules_remake);
    program_words.settings = settings_notice_at_start(options, classic_mode, std::move(settings_mistakes),
                                                      settings_file, session.hall_file.parent_path());
    // Classic in English on older English texts says so once, wherever the data was imported (#633). A run by a
    // machine neither shows it nor marks it as shown.
    if (!run_by_machine(options) && session.assets) {
        try {
            const std::filesystem::path dir = data_folder(options);
            if (game_start_texts_notice(dir, session.program_is_classic(), session.files->language(),
                                        session.language)) {
                program_words.texts_notice_dir = dir;
            }
        } catch (const content::ImportError& e) {
            OPENMOO2_LOG_DEBUG("app", "no notice about the texts: {}", e.what());
        }
    }
    // An update may have changed the language of the game's texts: told once (#1588).
    program_words.texts_told = [&] {
        stored.data_language_told = comfort.data_language_told = true;
        store_settings();
    };
    if (!run_by_machine(options) && session.assets && !stored.data_language_told) {
        program_words.texts_changed =
            changed_texts_notice(*session.files, session.data_language, classic_mode, session.language)
                .value_or(std::string{});
        if (program_words.texts_changed.empty()) {  // nothing to tell, also later
            program_words.texts_told();
        }
    }
    // An error leaves the loop: the last whole game is saved to a file of its own (#1179).
    // A test run does it only when it makes up the error and names a folder.
    const bool saves_on_error = saves_on_close || (options.test_error && !options.save_dir.empty());
    LastSave last_save(session, saves_on_error ? LastSave::Save{write_error_save} : LastSave::Save{});
    // Which picture was drawn last and for which screen: the clock is laid over it while that screen acts (#2477).
    // Films and scenes in true colours open no game and end no turn.
    enum class Drawn : std::uint8_t { other, plain, whole };
    Drawn drawn = Drawn::other;
    const auto paint_canvas = [&](bool with_pointer) {
        if (canvas.size() != p.logical) {
            canvas.resize(p.logical);
        }
        place_screen(surface.pixels(), canvas, bar_index);
        if (with_pointer && mouse) {
            const int number = pointer_number();
            ui::draw_pointer(
                canvas, *surface.pointer_images(), number, pointer_place(options, *mouse), comfort.pointer_size,
                pointer_dot(number),
                PointerClock::is_clock(number, laid_clock != 0 ? look_drawn.battle : stack.has("tactical")));
        }
    };
    const render::Rgba32Image* laid_whole = nullptr;
    // The same picture with the clock of a wait that begins now, not shown yet. False: there is no pointer of ours.
    // The screen or question that was drawn may have closed in this round: its picture is still the one that is seen.
    const auto lay_clock = [&] {
        if (drawn == Drawn::other || p != drawn_for || !mouse || !own_pointer() || window.unseen()) {
            return false;
        }
        laid_clock = session.clock.shown() ? session.clock.number() : session.clock.next();
        if (look_drawn.battle) {  // its pictures of the pointer stay under the menu and the list of saves
            laid_clock = PointerClock::in_battle(laid_clock);
        }
        if (!ui::has_pointer_picture(*surface.pointer_images(), laid_clock)) {  // the pointer would vanish
            laid_clock = 0;
            return false;
        }
        OPENMOO2_LOG_DEBUG("app", "the clock at the pointer: picture {}", laid_clock);
        g_clock_picture = laid_clock;
        if (drawn == Drawn::whole) {
            laid_whole = &compose(true, true);
        } else {
            paint_canvas(true);
        }
        laid_clock = 0;
        return true;
    };
    // The picture that is seen, for the sign that a turn is being worked out (#2121, Remake). It is laid over the
    // finished picture: no screen is asked meanwhile, for the turn may be writing what they read.
    struct Seen {
        enum class Kind : std::uint8_t { none, plain, whole, in_scene };  // none: no sign over it
        Kind kind = Kind::none;
        const render::Rgba32Image* picture = nullptr;  // null for `plain`: the canvas and the palette
        formats::Palette palette{};
        render::Presentation on{};
        render::Rect place{};                              // of a scene
        std::int32_t light = ui::ScreenStack::kFadeSteps;  // of a scene that the window dims
        std::int32_t factor = 1;                           // its dots per dot of a letter
        ui::TurnLinePlace line{};                          // of the sign
        bool has_sign = false;
        bool own_pointer = false;    // the game draws the pointer, else the system does
        bool system_waited = false;  // the sign came with the system's own waiting pointer
        ui::PointerSetPtr looks{};   // the set the system shows; null = its own arrow
        std::shared_ptr<const render::FontSet> fonts{};
        bool german = false;
    };
    Seen seen;
    // A test that looks at every picture (#2438).
    const auto tell_test = [&options, &stack](const render::Rgba32Image& picture) {
        if (options.test_picture) {
            options.test_picture(picture, stack.top() == nullptr ? std::string_view{} : stack.top()->name());
        }
    };
    const auto note_seen = [&](Seen::Kind kind, const render::Rgba32Image* picture) {
        seen = {};
        look_drawn = look_now();
        // The box of a run of turns and the note between two of them say it already.
        if (classic_mode || stack.empty() || stack.top()->stops_at_any_press()) {
            return;
        }
        const ui::BoxScale boxes = stack.box_scale();
        const render::Size stands = stack.picture_size();
        const std::int32_t larger =
            ui::access_look().large_boxes ? ui::larger_hint(boxes.factor > 1 ? boxes.picture : stands) : 1;
        const ui::MapLayout* const map = stack.shown_map();
        // A scene has the window's own pixels.
        const std::int32_t dots =
            kind == Seen::Kind::in_scene ? std::max(1, picture->size.h / std::max(1, stands.h)) : 1;
        const render::Size room =
            kind == Seen::Kind::in_scene ? render::Size{picture->size.w / dots, picture->size.h / dots} : stands;
        // On the map in the size of its names, elsewhere in that of the boxes.
        const std::int32_t factor = (map != nullptr ? 1 : std::max(1, boxes.factor)) * larger * dots;
        // A message at the upper edge would lie over the line.
        const ui::LineSide side = comforts.layer().shown_message().empty() ? ui::LineSide::top : ui::LineSide::bottom;
        ui::TurnLinePlace line = map != nullptr ? ui::turn_line_on_map(*map, side) : ui::turn_line_on(room, side);
        const render::Point corner = kind == Seen::Kind::in_scene ? render::Point{} : origin();
        line.at = {corner.x + line.at.x * dots, corner.y + line.at.y * dots};
        seen = {.kind = kind,
                .picture = picture,
                .palette = kind == Seen::Kind::plain ? surface.rgb_palette(stack.fade_level()) : formats::Palette{},
                .on = p,
                .place = scene_place.place,
                .light = kind == Seen::Kind::in_scene && beside ? stack.fade_level() : ui::ScreenStack::kFadeSteps,
                .factor = factor,
                .line = line,
                .own_pointer = own_pointer(),
                .looks = own_pointer() ? nullptr : pointer_set(),
                .fonts = comforts.fonts(),
                .german = session.language == Language::german};
    };
    bool clock_laid = false;    // the picture for the sign has the clock at the pointer
    bool system_waits = false;  // the system's own waiting pointer is shown
    // Whether a set can show this number, itself or with the picture of the original's that stands in.
    const auto set_can_show = [&](const ui::PointerSetPtr& looks, int number, bool battle) {
        const auto use = ui::pointer_use(number, battle);
        return (use && looks->shapes[use->shape].idle != nullptr) ||
               (surface.pointer_images() != nullptr && ui::has_pointer_picture(*surface.pointer_images(), number));
    };
    // The waiting picture of a set for a long turn. Where the set has none that of the original stands in, and without
    // that one, too, the pointer stays what it is.
    const auto let_set_wait = [&] {
        const int next = session.clock.shown() ? session.clock.number() : session.clock.next();
        const int number = look_drawn.battle ? PointerClock::in_battle(next) : next;
        if (!set_can_show(seen.looks, number, look_drawn.battle)) {
            return;
        }
        show_set(seen.looks, number, look_drawn.battle, look_drawn.clock_hot, look_drawn.pointer_factor);
        g_clock_picture = number;
        g_clock_hot = look_drawn.clock_hot;
        ++g_clocks;
        if (!session.clock.shown()) {
            session.clock.count();
        }
    };
    const auto show_busy_sign = [&] {
        if (seen.kind == Seen::Kind::none || !seen.fonts || window.unseen()) {
            return;
        }
        // It still stands after a pause that showed nothing, but the arrow has come back. The waiting picture of a set
        // has stayed with it: only a round that draws gives the window another one.
        if (seen.has_sign) {
            if (seen.system_waited && !system_waits) {
                window.show_wait_pointer(true);
                system_waits = true;
                ++g_waits;
            }
            return;
        }
        seen.has_sign = true;
        window.fail_uploads_unseen(options.test_busy_fails);
        render::Rgba32Image picture;
        if (seen.picture != nullptr) {
            picture = *seen.picture;
            render::dim(picture, seen.light);  // as it is seen; the sign itself stays light
        } else {
            render::to_rgba32(canvas, seen.palette, picture);
        }
        (void)ui::lay_turn_line(picture, *seen.fonts,
                                seen.german ? "Der Spielzug wird berechnet ..." : "Calculating the turn ...", seen.line,
                                seen.factor);
        if (seen.kind == Seen::Kind::in_scene) {
            window.present_scene(picture, seen.place, true, seen.on);
            scene_stage.forget();  // its picture has to be handed over anew
        } else {
            window.present(picture, seen.on);
        }
        tell_test(picture);
        ++g_busy_signs;
        if (clock_laid) {
            ++g_clocks;
            if (!session.clock.shown()) {
                session.clock.count();
            }
        }
        // Nothing can be clicked until the turn is over, so no place keeps the hand. The game's own pointer is in the
        // picture already. The window goes on playing the film of a set, so the system's must not lie over it.
        if (seen.looks) {
            let_set_wait();
        } else if (!seen.own_pointer) {
            window.show_wait_pointer(true);
            system_waits = true;
            ++g_waits;
        }
        seen.system_waited = system_waits;
        OPENMOO2_LOG_DEBUG("app", "the turn takes longer: the sign is shown");
        if (!options.busy_shot.empty() && !write_snapshot(picture, options.busy_shot)) {
            report_error(std::format("cannot write the screenshot '{}'", options.busy_shot));
        }
    };
    const std::function<TurnStands()>* turn_stands = nullptr;  // only while the system is answered during a turn
    session.test_turn_time = std::chrono::milliseconds{options.test_slow_turn};
    // The original draws its pointer anew only when the mouse moves, so a hand that rests stays a hand while a game is
    // read (seen in the running original, docs/re/mouse-pointer.md "The clock"). While it is read no event is taken.
    constexpr std::int64_t kStillMoving = 6;  // ticks, a tenth of a second at every rate of the monitor
    std::int64_t ticks_done = 0;
    std::int64_t moved_at = -kStillMoving - 1;
    session.before_load = [&] {
        session.clock.hide();
        try {
            if (ticks_done - moved_at <= kStillMoving && lay_clock()) {
                if (drawn == Drawn::whole) {
                    window.present(*laid_whole, p);
                } else {
                    window.present(canvas, surface.rgb_palette(stack.fade_level()), p);
                }
                ++g_clocks;
            } else if (const auto looks = pointer_set(); looks && mouse && ticks_done - moved_at <= kStillMoving) {
                const bool battle = stack.has("tactical");  // its pictures stay under the menu and the list of saves
                const int number = battle ? PointerClock::in_battle(session.clock.next()) : session.clock.next();
                if (set_can_show(looks, number, battle)) {
                    // A question over the battle may have closed already: its clock clicks with the middle all the
                    // same.
                    g_clock_hot = battle ? ui::kBattlePointerHot : 0;
                    show_set(looks, number, battle, g_clock_hot, stack.pointer_factor());
                    g_clock_picture = number;
                    ++g_clocks;
                }
            }
        } catch (const std::exception& e) {
            laid_clock = 0;
            OPENMOO2_LOG_WARN("app", "the clock at the pointer is not shown: {}", e.what());
        }
        session.clock.count();
    };
    if (!classic_mode) {
        // For the sign only: the original keeps its pointer in a turn that the player ends (#2506 wants the clock).
        session.before_turn_runs = [&] {
            try {
                clock_laid = seen.kind != Seen::Kind::none && lay_clock();
            } catch (const std::exception& e) {
                clock_laid = false;
                laid_clock = 0;
                OPENMOO2_LOG_WARN("app", "the clock at the pointer is not laid: {}", e.what());
            }
        };
        session.while_turn_runs = [&](const std::function<TurnStands()>& until_it_stands) {
            turn_stands = &until_it_stands;
            try {
                show_busy_sign();
            } catch (const std::exception& e) {  // the turn is writing the session: no error may leave from here
                OPENMOO2_LOG_WARN("app", "the sign of the turn is not shown: {}", e.what());
            }
            window.answer_system();
            turn_stands = nullptr;
        };
    }
    window.on_session_end([&] {
        try {
            if (turn_stands != nullptr) {  // in the middle of a turn: its thread has to stand first
                last_save.take_for_closing((*turn_stands)());
            }
            close_window(saves_on_close, false);
            kept_settings.finish();          // Windows may end the program before the loop does (#2165)
        } catch (const std::exception& e) {  // from here it could not go through the system to the main loop
            OPENMOO2_LOG_ERROR("app", "the end of the session: {}", e.what());
            last_save.save_now();
            running = false;
        }
    });
    // A turn or a loaded game that has just come, in the events or in the ticks of a round.
    const auto begin_rests = [&] {
        if (std::exchange(session.window_rests, false)) {
            stack.rest_window();
        }
        if (std::exchange(session.turn_rests, false)) {
            stack.rest_turn();
        }
    };
    if (options.test_session) {
        options.test_session(session);
    }
    if (const std::string problem = net_start.begin(session, stack, [&window] { window.answer_system(); });
        !problem.empty()) {
        report_option_error(problem);
        return 1;
    }
    // One round of it. A number = the program ends with this exit code.
    const auto round = [&]() -> std::optional<int> {
        begin_rests();
        scene = {};  // its picture belongs to a screen that may close now
        note_running_game(session, stack.empty() ? std::string_view{} : stack.top()->name());
        if (options.test_crash) {  // the hidden test option only (#451)
            OPENMOO2_LOG_INFO("app", "--test-crash: crashing now on purpose, a crash report follows");
            std::terminate();
        }
        // Likewise in a thread beside this one (#2537); an errand begins with the import screen.
        if (options.test_crash_in == "turn") {
            begin_turn_for_test(session);
        } else if (options.test_crash_in == "edition") {
            session.start_edition_check(content::from_utf8(options.data_dir));
            session.finish_edition_check(true);
        }
        if (options.test_error && picture_shown()) {  // likewise, a frame later: an error of a running game (#1337)
            throw std::runtime_error("--test-error: cannot open '" + options.settings_file + "'");
        }
        // Platform events become screen events. Which point of the pointer counts depends on the pointer that is seen.
        stack.set_system_pointer(!own_pointer());
        stack.set_pointer_size(classic_mode ? 100 : ui::original_pointer_percent(comfort.pointer_size));
        window.take_text(!stack.empty() && stack.top()->takes_text());
        std::vector<platform::Event> events = std::exchange(kept_events, {});
        std::ranges::move(window.poll_events(session.program_is_remake()), std::back_inserter(events));
        const bool input = !events.empty();
        const auto look = [&] { comforts.look(script_shift || window.shift_held(), guide.locks()); };
        look();
        // What was pressed while a turn was worked out or a game was loaded was meant for the picture before (Remake,
        // #1504). A run of turns and the note between two quiet turns wait for any press to stop: they get it.
        const bool stood_still = std::exchange(session.stood_still, false);
        const auto too_early = [&](const platform::Event& e) {
            const bool press = e.type == platform::EventType::key_down || e.type == platform::EventType::text ||
                               e.type == platform::EventType::mouse_down || e.type == platform::EventType::mouse_wheel;
            return press && (stood_still || session.stood_still) && !stack.original() && !session.run.active &&
                   !stack.empty() && !stack.top()->stops_at_any_press();
        };
        for (std::size_t at = 0; at < events.size(); ++at) {
            const platform::Event& e = events[at];
            // The original keeps such presses, and each does what it does in the picture that is there then: Classic
            // goes on with them after the first tick of the new map, which opens the window of the turn.
            if ((stood_still || session.stood_still) && stack.original()) {
                kept_events.assign(events.begin() + static_cast<std::ptrdiff_t>(at), events.end());
                break;
            }
            if (too_early(e)) {
                OPENMOO2_LOG_DEBUG("app", "pressed while the program stood still: dropped");
                continue;  // the stack drops a release without its press
            }
            switch (e.type) {
                case platform::EventType::drop_file:
                    dropped.add(e.file);
                    break;
                case platform::EventType::quit:
                    if (e.by_system) {
                        close_window(saves_on_close, false);
                    } else {
                        close_asked = true;
                    }
                    break;
                case platform::EventType::key_down:
                case platform::EventType::text:
                    // Without Num Lock the original does nothing with the number pad, not even in a text field, and
                    // never with its / (#810).
                    if (e.pad_extra && session.program_is_classic()) {
                        break;
                    }
                    if (e.type == platform::EventType::text) {
                        deliver_text(e.key, e.repeat);
                        break;
                    }
                    if (ui::InputEvent pressed = key_event(e.key, e.modifiers, e.sign);
                        !(pressed.key == ui::Key::character && (pressed.ctrl || pressed.alt) && !stack.empty() &&
                          stack.top()->takes_text() && session.program_is_classic())) {
                        pressed.repeat = e.repeat;
                        deliver_key(pressed);  // the original's fields take no letter pressed with Ctrl or Alt (#874)
                        stack.hold_key(pressed);
                    }
                    break;
                case platform::EventType::arrow_up:
                    stack.let_go();
                    break;
                case platform::EventType::mouse_move:
                case platform::EventType::mouse_down:
                case platform::EventType::mouse_up: {
                    follow_screen();
                    ui::InputEvent m;
                    m.type = e.type == platform::EventType::mouse_move   ? ui::InputEvent::Type::mouse_move
                             : e.type == platform::EventType::mouse_down ? ui::InputEvent::Type::mouse_down
                                                                         : ui::InputEvent::Type::mouse_up;
                    mouse_in_window = e.pos;
                    pointer_outside = false;
                    if (const auto place = render::window_to_logical(p, e.pos); mouse != place) {
                        mouse = place;
                        moved_at = ticks_done;
                    }
                    edge_scroll.pointer(e.pos, window.output_size(), kEdgeWindowMargin);
                    m.pos = on_picture(*mouse);
                    const auto b = mouse_button(one_button.button(
                        e.button, e.type == platform::EventType::mouse_down,
                        script_ctrl || (e.modifiers & platform::kModCtrl) != 0, session.program_is_classic()));
                    if (e.type != platform::EventType::mouse_move && !b) {
                        break;  // extra mouse buttons: no meaning yet
                    }
                    m.button = b.value_or(ui::MouseButton::left);
                    m.clicks = e.clicks;
                    if (m.type == ui::InputEvent::Type::mouse_down) {
                        pointer_look.press(m.button);
                    }
                    log_input(m, stack);
                    if (const auto panel = mod_panels.sound(m, *mouse, m.pos)) {
                        play_click(*panel);
                    } else {
                        click_sound(m, guide.covers(m.pos) || test_bar.covers(m.pos));
                    }
                    if (!guide.mouse(m) && !tutorial.mouse(m) && !test_bar.mouse(m) && !panel_takes(m, *mouse) &&
                        !comforts.mouse(m)) {
                        stack.handle(m);
                        session.undo.observe(session);
                    }
                    break;
                }
                case platform::EventType::mouse_wheel: {
                    follow_screen();
                    const bool parts = !stack.empty() && stack.top()->takes_wheel_parts();
                    if (e.wheel == 0 && !parts) {
                        break;  // a list moves by whole rows
                    }
                    ui::InputEvent m;
                    m.type = ui::InputEvent::Type::mouse_wheel;
                    mouse_in_window = e.pos;
                    pointer_outside = false;
                    mouse = render::window_to_logical(p, e.pos);
                    m.pos = on_picture(*mouse);
                    m.button = ui::MouseButton::middle;  // screens that only react to the left button ignore it
                    m.wheel = e.wheel;
                    m.wheel_part = parts ? e.wheel_part : 0;
                    log_input(m, stack);
                    if (!guide.mouse(m) && !tutorial.mouse(m) && !panel_takes(m, *mouse) && !comforts.mouse(m)) {
                        stack.handle(m);
                    }
                    break;
                }
                case platform::EventType::mouse_leave:
                    pointer_outside = true;
                    edge_scroll.left();
                    stack.pointer_left();
                    break;
                case platform::EventType::focus_lost:
                    stack.forget_press();
                    click_sounds.forget_press();
                    guide.press_lost();
                    tutorial.press_lost();
                    test_bar.press_lost();
                    mod_panels.panels().press_lost();
                    break;
                case platform::EventType::resized:
                    break;
                case platform::EventType::sound_device:
                    game_sound.device_came();
                    game_audio.device_came();
                    stack.sound_device_came();
                    break;
                case platform::EventType::sound_device_gone:
                    game_sound.device_gone();
                    break;
                case platform::EventType::sound_speakers:
                    game_sound.look_at_speakers();
                    break;
            }
        }
        if (close_asked && !stack.fading()) {
            close_asked = false;
            close_window(saves_on_close, true);
        }
        // Scripted input of this tick, through the same path as the translated platform events.
        while (next_event < script.events.size() && script.events[next_event].tick <= frame) {
            const ScriptedEvent& next = script.events[next_event++];
            if (next.close_window) {  // checked at the start: the folder is the run's own (#576)
                close_window(true, false);
                continue;
            }
            if (next.shift) {
                script_shift = *next.shift;
                look();
                continue;
            }
            if (next.ctrl) {
                script_ctrl = *next.ctrl;
                continue;
            }
            if (next.let_go) {
                stack.let_go();
                continue;
            }
            if (next.window.w > 0) {
                window.resize_unseen(next.window);
                lay_out_again();  // the next places of the script are those of the new picture
                continue;
            }
            if (next.minimise) {
                window.minimise_unseen(*next.minimise);
                continue;
            }
            if (next.unseen()) {  // as from the keyboard: SDL reports it in the next frame
                window.take_text(!stack.empty() && stack.top()->takes_text());
                if (next.in_window) {
                    window.click_unseen(*next.in_window);
                } else if (next.pad_key != 0) {
                    window.press_unseen(next.pad_key, next.pad_modifiers, next.num_lock);
                } else {
                    window.type_unseen(next.character);
                }
                continue;
            }
            follow_screen();
            ui::InputEvent scripted = next.event;
            if (scripted.type != ui::InputEvent::Type::key_down) {
                // Like a platform mouse event: the pointer appears at the scripted position.
                const render::Point o = origin();
                mouse_in_window.reset();
                if (const auto place =
                        whole_canvas ? scripted.pos : render::Point{scripted.pos.x + o.x, scripted.pos.y + o.y};
                    mouse != place) {
                    mouse = place;
                    moved_at = ticks_done;
                }
                scripted.pos = on_picture(*mouse);
                edge_scroll.pointer(*mouse, p.logical, kEdgeScriptMargin);
            }
            if (scripted.type == ui::InputEvent::Type::key_down) {
                deliver_key(scripted);
                if (next.held) {
                    stack.hold_key(scripted);
                }
            } else {
                if (scripted.type == ui::InputEvent::Type::mouse_down) {
                    pointer_look.press(scripted.button);
                }
                log_input(scripted, stack);
                if (const auto panel = mod_panels.sound(scripted, *mouse, scripted.pos)) {
                    play_click(*panel);
                } else {
                    click_sound(scripted, guide.covers(scripted.pos) || test_bar.covers(scripted.pos));
                }
                if (!guide.mouse(scripted) && !tutorial.mouse(scripted) && !test_bar.mouse(scripted) &&
                    !panel_takes(scripted, *mouse) && !comforts.mouse(scripted)) {
                    stack.handle(scripted);
                    session.undo.observe(session);
                }
            }
        }
        if (stack.finished()) {
            running = false;
            return std::nullopt;
        }
        begin_rests();
        // Screen clock: fixed ticks of real time; headless runs take one tick per frame (reproducible snapshots).
        int ticks = 1;
        if (!beside) {
            tick_screens(stack, game_audio);
            ++ticks_done;
            if (!guide.locks()) {
                edge_scroll.tick(stack, comfort.comforts);
            }
            comforts.tick();
            tutorial.tick();
            guide.tick();
            test_bar.tick();
            session.undo.observe(session);
        } else {
            ticks = pacer.due(Clock::now(), stack.top());
            for (int n = ticks; n > 0; --n) {
                tick_screens(stack, game_audio);
                ++ticks_done;
                if (!guide.locks()) {
                    edge_scroll.tick(stack, comfort.comforts);
                }
                comforts.tick();
                tutorial.tick();
                guide.tick();
                test_bar.tick();
                session.undo.observe(session);
            }
        }
        net_start.frame();
        dropped.take_up(options, session, stack);
        windows_of_the_round(session, stack, program_words);
        last_save.game_is_whole();
        if (std::exchange(system_waits, false)) {  // the turn stands or is over
            window.show_wait_pointer(false);
            ++g_waits_ended;
        }
        look();  // a screen may be new since the events
        if (const auto kept = window_pictures.done(!beside)) {
            comforts.tell_window_picture(kept->file, kept->in_pictures);
        }
        // Sound, layout, drawing and screenshots.
        sync_game_audio();
        keeper.look();
        lay_out_again();
        const auto draw_screens = [&] {
            mod_panels.fill();
            stack.draw(surface);
            mod_panels.panels().draw_over_picture(surface);
            tutorial.draw(surface);
            guide.draw(surface);
            test_bar.draw(surface);
            draw_net_sign(surface, session, stack.top(), stack.box_scale());  // while a guest has no connection (#2493)
            // Dots of the boxes over the window's height: a tooltip begins below our own arrow (#2425).
            const std::int32_t dots = p.logical.h / std::max(stack.box_scale().factor, 1);
            comforts.draw(surface, own_pointer()   ? 0
                                   : pointer_set() ? pointer_look.rows_below(dots, p.dest.h)
                                                   : pointer_size.rows(dots, window.pointer_units(p.dest.h)));
        };
        // A window nobody sees gets no picture at all (#1852): time, music, the sound of a film and the turns went on
        // above. Only a picture a test run asks for is still drawn.
        const bool wanted_as_file =
            std::ranges::any_of(options.snap_at, [&](const auto& s) { return s.first == frame; }) ||
            (!options.snap.empty() && frame + 1 == frame_limit);
        if (window.unseen() && !wanted_as_file) {
            stack.pass_unseen(surface);
            film_stage.forget();
            scene_stage.forget();
            window.rest();
            note_picture_shown(false);  // the program runs: what fails from now on did not fail at the start
            seen = {};
            frame += options.real_time ? ticks : 1;
            return std::nullopt;
        }
        if (session.clock.shown() && (stack.empty() || !PointerClock::stays_over(stack.top()->name()))) {
            session.clock.hide();
        }
        const auto write_snapshots = [&] {
            for (const auto& [tick, path] : options.snap_at) {
                if (tick == frame && !snapshot(path)) {
                    report_error(std::format("cannot write the screenshot '{}'", path));
                    return false;
                }
            }
            return true;
        };
        const bool window_as_file =
            window_pictures.wanted() ||
            std::ranges::any_of(options.window_shot, [&](const auto& s) { return s.first == frame; });
        // Nothing new to draw; the window goes on showing the last picture. So does the one with the box of a run of
        // turns, which closes for each turn (#2449).
        if (picture_stays({.beside = beside,
                           .new_tick = ticks > 0,
                           .new_input = input,
                           .same_screen = stack.top() == drawn_screen,
                           .same_place = p == drawn_for,
                           .shows_nothing = drawn_screen != nullptr && !window_as_file && !stack.empty() &&
                                            (stack.top()->shows_nothing() || between_run_turns(session, stack.top())),
                           .wanted_as_file = wanted_as_file})) {
            if (!write_snapshots()) {
                return 1;
            }
            if (beside) {
                window.await_picture();
            }
            frame += options.real_time ? ticks : 1;
            return std::nullopt;
        }
        scene_seen = false;
        drawn_screen = stack.top();
        drawn_for = p;
        window.set_screen_name(stack.top() == nullptr ? std::string_view{} : stack.top()->name());
        // A scene in true colours shows through where the screens leave it open (SceneStage::first_drawing).
        scene_place = wide_run() ? scene_area(p, window.output_size(), stack.picture_size()) : SceneArea{};
        scene = stack.true_scene(scene_place.frame);
        if (scene.picture != nullptr) {
            stack.set_scene_hole(scene.holes[0]);
            draw_screens();
            scene_stage.first_drawing(surface);
            stack.set_scene_hole(scene.holes[1]);
        } else {
            scene_stage.forget();
        }
        draw_screens();
        // The original's pointer is an overlay of the displayed frame: not part of the screen picture (--snap) and
        // drawn only once the mouse was seen. The system pointer is hidden while the game has its own pictures.
        const bool original_pointer = own_pointer();
        drawn = Drawn::other;
        if (const auto looks = original_pointer ? nullptr : pointer_set()) {
            const bool waits = session.clock.shown();
            const bool film = !stack.empty() && ui::is_film(stack.top()->name());  // the original shows none there
            follow_pointer(looks,
                           film    ? ui::kPointerNone
                           : mouse ? pointer_number()
                                   : ui::kPointerNormal,
                           !waits && stack.pointer_hot(ui::kPointerNo) != 0);
            g_clocks += mouse && waits ? 1 : 0;
        } else {
            if (pointer_look.leave()) {
                pointer_size.forget();
            }
            window.set_system_pointer_visible(!original_pointer);
            pointer_size.follow(window, comfort.pointer_size, classic_mode);
        }
        if (window_pictures.wanted()) {
            window_pictures.take([&window](WindowPictures::Sink to) { window.grab_next_frame(std::move(to)); },
                                 pointer_over_window(), window_picture_folders(options, session.save_dir));
        }
        for (const auto& [tick, path] : options.window_shot) {
            if (tick == frame) {
                window.grab_next_frame([&](const render::Rgba32Image& shown) {
                    render::Rgba32Image picture = shown;
                    if (options.snap_pointer && mouse && pointer_set()) {  // the system draws it, not the window
                        pointer_look.lay_over(picture, mouse_on_window(), p.dest.h, p.dest.h, pointer_time());
                    }
                    if (!write_snapshot(picture, path)) {
                        report_error(std::format("cannot write the screenshot '{}'", path));
                    }
                });
            }
        }
        if (const auto film = stack.film()) {
            const FilmStage::Shown shown = film_stage.compose(*film, window.output_size());
            window.present_film(shown.picture, shown.place, shown.fresh);
            if (options.test_picture) {
                const render::Size size = window.output_size();
                const render::Rgba32Image black{size, std::vector<std::uint8_t>(static_cast<std::size_t>(size.w) *
                                                                                static_cast<std::size_t>(size.h) * 4)};
                tell_test(shown.picture != nullptr ? *shown.picture : black);
            }
            seen = {};
            scene_stage.forget();
        } else if (scene.picture != nullptr) {
            film_stage.forget();
            // Beside the window a fade leaves the picture alone: the graphics card shows less of its light.
            const std::int32_t level = stack.fade_level();
            const SceneStage::Shown shown =
                compose_scene(original_pointer, beside ? ui::ScreenStack::kFadeSteps : level);
            window.present_scene(*shown.picture, scene_place.place, shown.fresh, p,
                                 beside ? level : ui::ScreenStack::kFadeSteps);
            tell_test(*shown.picture);
            note_seen(Seen::Kind::in_scene, shown.picture);
            scene_seen = true;
        } else if (film_stage.forget(); wide_run()) {
            if (session.assets && session.assets.get() != backdrop_assets) {
                backdrop_assets = session.assets.get();
                backdrop.load(*session.assets);
            }
            const render::Rgba32Image& whole = compose(original_pointer);
            window.present(whole, p);
            drawn = Drawn::whole;
            g_clocks += original_pointer && mouse && session.clock.shown() ? 1 : 0;
            tell_test(whole);
            note_seen(Seen::Kind::whole, &whole);
        } else {
            paint_canvas(original_pointer);
            window.present(canvas, surface.rgb_palette(stack.fade_level()), p);
            drawn = Drawn::plain;
            g_clocks += original_pointer && mouse && session.clock.shown() ? 1 : 0;
            if (options.test_picture) {
                render::Rgba32Image shown;
                render::to_rgba32(canvas, surface.rgb_palette(stack.fade_level()), shown);
                tell_test(shown);
            }
            note_seen(Seen::Kind::plain, nullptr);
        }
        if (window.has_shown()) {
            note_picture_shown();
        }
        if (!write_snapshots()) {
            return 1;
        }
        frame += options.real_time ? ticks : 1;
        return std::nullopt;
    };
    int exit_code = 0;
    const auto rounds = [&] {
        while (running && (frame_limit == 0 || frame < frame_limit)) {
            if (const std::optional<int> ended = round()) {
                exit_code = *ended;
                return;
            }
            if (!beside) {  // nothing makes it wait, and a whole core would only draw
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
    };
    if (options.watch_window) {
        window.watch_unseen(options.watch_window);
    }
    if (beside) {
        window.run_beside(rounds);
    } else {
        rounds();
    }
    if (exit_code != 0) {
        return exit_code;
    }
    window.on_session_end({});  // nothing is left to save
    session.while_turn_runs = {};
    session.before_turn_runs = {};
    session.before_load = {};
    session.net_game.reset();  // the others hear that this program goes
    last_save.loop_ended();
    OPENMOO2_LOG_INFO("app", "left the main loop after {} frames", frame);
    kept_settings.finish();
    if (restart_after_import) {
        restart_options = options_of_restart(cli_options, options, keeper.told(), session.language);
    }
    // Scripted runs wait for the edition note; an interactive run that ends early does not wait for the hashing.
    session.finish_edition_check(options.headless || options.frames > 0);
    if (!options.snap.empty() && !snapshot(options.snap)) {
        report_error(std::format("cannot write the screenshot '{}'", options.snap));
        return 1;
    }
    return 0;
}

int run(const Options& cli_options) {
    return run_rounds(cli_options, [](const Options& options, bool& restart, Options& next, DroppedFiles& dropped) {
        begin_start();
        return run_once(options, restart, next, dropped);
    });
}

}  // namespace openmoo2::app
