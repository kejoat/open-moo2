// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The command line (options.hpp). Errors come back as text; this runs before the log is set up, so it logs nothing.
#include "openmoo2/app/options.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <utility>

#include "openmoo2/core/config_file.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/ui/settings_pages.hpp"

namespace openmoo2::app {
namespace {

// The whole text as a number; false otherwise.
bool parse_int(std::string_view text, std::int64_t& out) {
    const auto* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, out);
    return ec == std::errc{} && ptr == end;
}

bool parse_size(std::string_view text, render::Size& out) {
    int w = 0;
    int h = 0;
    if (!parse_window_size(text, w, h)) {
        return false;
    }
    out = {w, h};
    return true;
}

}  // namespace

// Reads the arguments; stops at the first error, then checks the combinations.
ParseResult parse_options(std::span<const std::string_view> args) {
    ParseResult result;
    Options& o = result.options;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        const auto value = [&]() -> std::string_view {
            if (i + 1 >= args.size()) {
                result.error = std::format("option {} needs a value", a);
                return {};
            }
            return args[++i];
        };
        if (a == "--classic") {
            o.presentation = Presentation::classic;
            o.mode_given = true;
        } else if (a == "--modern") {
            o.presentation = Presentation::modern;
            o.mode_given = true;
        } else if (a == "--pointer") {
            const std::string_view v = value();
            if (!result.error.empty()) {
                break;
            }
            const auto word = std::ranges::find(kPointerWords, v);
            if (word != kPointerWords.end() && word != kPointerWords.begin()) {  // the first one is `auto`
                o.pointer = style_of(static_cast<PointerChoice>(word - kPointerWords.begin()));
            } else {
                result.error = std::format(
                    "--pointer needs 'original', 'system', 'own_race', 'race_1' to 'race_13' or 'own_files', got '{}'",
                    v);
            }
        } else if (a == "--test-crash") {
            o.test_crash = true;
        } else if (a == "--test-error") {
            o.test_error = true;
        } else if (a == "--test-crash-in") {
            std::string_view v = value();
            constexpr std::string_view kOverflow = ":overflow";
            o.test_crash_overflow = v.ends_with(kOverflow);
            if (o.test_crash_overflow) {
                v.remove_suffix(kOverflow.size());
            }
            if (result.error.empty() && v != "errand" && v != "turn" && v != "edition" && v != "stack") {
                result.error = std::format(
                    "--test-crash-in needs 'errand', 'turn', 'edition' or 'stack', also with '{}', got '{}'", kOverflow,
                    v);
            }
            o.test_crash_in = std::string{v};
        } else if (a == "--test-slow-turn") {
            const std::string_view v = value();
            constexpr std::int64_t kLongest = 60'000;
            std::int64_t n = 0;
            if (result.error.empty() && (!parse_int(v, n) || n < 0 || n > kLongest)) {
                result.error = std::format("--test-slow-turn needs 0 to {} milliseconds, got '{}'", kLongest, v);
            } else if (result.error.empty()) {
                o.test_slow_turn = static_cast<std::int32_t>(n);
            }
        } else if (a == "--host") {
            const std::string_view v = value();
            std::int64_t n = 0;
            if (result.error.empty() && (!parse_int(v, n) || n < 1024 || n > 65535)) {
                result.error = std::format("--host needs a port from 1024 to 65535, got '{}'", v);
            } else if (result.error.empty()) {
                o.net_port = static_cast<std::uint16_t>(n);
            }
        } else if (a == "--network") {
            const std::string_view v = value();
            std::int64_t n = 0;
            if (result.error.empty() && (!parse_int(v, n) || n < 1024 || n > 65535)) {
                result.error = std::format("--network needs a port from 1024 to 65535, got '{}'", v);
            } else if (result.error.empty()) {
                o.network_port = static_cast<std::uint16_t>(n);
            }
        } else if (a == "--net-seats") {
            std::string_view v = value();
            while (result.error.empty() && !v.empty()) {
                const std::string_view one = v.substr(0, v.find(','));
                std::int64_t n = 0;
                if (!parse_int(one, n) || n < 0 || n >= sim::kMostEmpires) {
                    result.error = std::format("--net-seats needs numbers of empires with commas, got '{}'", one);
                    break;
                }
                o.net_seats.push_back(static_cast<std::uint16_t>(n));
                v.remove_prefix(std::min(v.size(), one.size() + 1));
            }
        } else if (a == "--join") {
            const std::string_view v = value();
            // Other computers come with the home network (network-step-5.md, piece 6).
            constexpr std::string_view kHere = "127.0.0.1:";
            std::int64_t n = 0;
            if (result.error.empty() &&
                (!v.starts_with(kHere) || !parse_int(v.substr(kHere.size()), n) || n < 1024 || n > 65535)) {
                result.error = std::format("--join needs 127.0.0.1:PORT, got '{}'", v);
            } else if (result.error.empty()) {
                o.net_place = std::string{v};
            }
        } else if (a == "--codes") {
            o.net_codes = std::string{value()};
        } else if (a == "--code") {
            o.net_code = std::string{value()};
            if (result.error.empty() && (!o.net_code.starts_with('@') || o.net_code.size() < 2)) {
                // The code itself would stand in the log, which holds the command line, and in the list of processes.
                result.error = "--code takes @FILE, never the code itself";
            }
        } else if (a == "--busy-shot") {
            o.busy_shot = std::string{value()};
        } else if (a == "--real-time") {
            o.real_time = true;
        } else if (a == "--refresh") {
            const std::string_view v = value();
            std::int64_t n = 0;
            if (result.error.empty() && (!parse_int(v, n) || n < 24 || n > 1000)) {
                result.error = std::format("--refresh needs 24 to 1000 pictures a second, got '{}'", v);
            }
            o.refresh = static_cast<double>(n);
        } else if (a == "--headless") {
            o.headless = true;
        } else if (a == "--fullscreen") {
            o.fullscreen = o.fullscreen_given = true;
        } else if (a == "--windowed") {
            o.fullscreen = false;
            o.fullscreen_given = true;
        } else if (a == "--vsync") {
            o.vsync = o.vsync_given = true;
        } else if (a == "--no-vsync") {
            o.vsync = false;
            o.vsync_given = true;
        } else if (a == "--mute") {
            o.mute = true;
        } else if (a == "--skip-intro") {
            o.skip_intro = true;
        } else if (a == "--video-letterbox") {
            o.video_letterbox = true;
        } else if (a == "--settings") {
            o.settings_file = std::string{value()};
            if (result.error.empty() && o.settings_file.empty()) {
                result.error = "--settings needs a file name";
            }
        } else if (a == "--language") {
            const std::string_view v = value();
            if (v == "en") {
                o.language = Language::english;
            } else if (v == "de") {
                o.language = Language::german;
            } else if (result.error.empty()) {
                result.error = std::format("--language needs 'en' or 'de', got '{}'", v);
            }
        } else if (a == "--data-language") {
            const std::string_view v = value();
            o.data_language = data_language_of(v);
            if (!o.data_language && result.error.empty()) {
                result.error = v == "pl"
                                   ? "--data-language: the original game has no Polish texts; take en, de, fr, es "
                                     "or it"
                                   : std::format(
                                         "--data-language needs 'auto', 'en', 'de', 'fr', 'es' or 'it', "
                                         "got '{}'",
                                         v);
            }
        } else if (a == "--monitor-look") {
            const std::string_view v = value();
            const auto name = std::ranges::find(kMonitorPresetNames, v);
            if (name != kMonitorPresetNames.end()) {
                o.monitor_look = static_cast<MonitorPreset>(name - kMonitorPresetNames.begin());
            } else if (result.error.empty()) {
                result.error = std::format("--monitor-look needs 'off', 'light', 'strong' or 'own', got '{}'", v);
            }
        } else if (a == "--window-shot") {
            const std::string_view tick = value();
            const std::string_view path = result.error.empty() ? value() : std::string_view{};
            std::int64_t n = 0;
            if (result.error.empty() && (!parse_int(tick, n) || n < 0)) {
                result.error = std::format("--window-shot needs a tick >= 0 and a file, got tick '{}'", tick);
            } else if (result.error.empty()) {
                o.window_shot.emplace_back(n, std::string{path});
            }
        } else if (a == "--tutorial-offer") {
            o.tutorial_offer = true;
        } else if (a == "--settings-screen") {
            o.settings_screen = true;
        } else if (a == "--settings-page") {
            o.settings_page = value();
            if (result.error.empty() && !ui::settings_page_named(o.settings_page)) {
                result.error = std::format(
                    "--settings-page needs graphics, sound, gameplay, controls, interface or accessibility, got '{}'",
                    o.settings_page);
            }
        } else if (a == "--import-screen") {
            o.import_screen = true;
        } else if (a == "--import-source") {
            o.import_sources.emplace_back(value());
            if (result.error.empty() && o.import_sources.back().empty()) {
                result.error = "--import-source needs a folder, disc image or patch archive";
            }
        } else if (a == "--help" || a == "-h") {
            o.show_help = true;
        } else if (a == "--version") {
            o.show_version = true;
        } else if (a == "--print-config") {
            o.print_config = true;
        } else if (a == "--frames") {
            const std::string_view v = value();
            if (result.error.empty() && (!parse_int(v, o.frames) || o.frames < 1)) {
                result.error = std::format("--frames needs a positive whole number, got '{}'", v);
            }
        } else if (a == "--window") {
            const std::string_view v = value();
            if (result.error.empty() && !parse_size(v, o.window_size)) {
                result.error = std::format("--window needs WIDTHxHEIGHT (1..16384), got '{}'", v);
            }
        } else if (a == "--log") {
            o.log_levels = std::string{value()};
        } else if (a == "--log-file") {
            o.log_file = std::string{value()};
        } else if (a == "--load") {
            o.load = std::string{value()};
        } else if (a == "--data") {
            o.data_dir = std::string{value()};
        } else if (a == "--rules") {
            o.rules_dir = std::string{value()};
        } else if (a == "--colony") {
            const std::string_view v = value();
            if (result.error.empty() &&
                (!parse_int(v, o.colony) || o.colony < 0 || o.colony >= sim::kMostColonySlots)) {
                result.error =
                    std::format("--colony needs a colony slot 0..{}, got '{}'", sim::kMostColonySlots - 1, v);
            }
        } else if (a == "--seed") {
            const std::string_view v = value();
            std::int64_t n = 0;
            if (result.error.empty() && (!parse_int(v, n) || n < 0 || n > 0xFFFFFFFFLL)) {
                result.error = std::format("--seed needs a number 0..4294967295 (decimal), got '{}'", v);
            } else if (result.error.empty()) {
                o.seed = static_cast<std::uint32_t>(n);
            }
        } else if (a == "--empires") {
            const std::string_view v = value();
            if (result.error.empty() && (!parse_int(v, o.empires) || o.empires <= sim::kMaxPlayersChoice ||
                                         o.empires > static_cast<int>(sim::kMostPlayers))) {
                result.error = std::format("--empires needs a whole number {}..{}, got '{}'",
                                           sim::kMaxPlayersChoice + 1, sim::kMostPlayers, v);
            }
        } else if (a == "--turns") {
            const std::string_view v = value();
            if (result.error.empty() && (!parse_int(v, o.turns) || o.turns < 1 || o.turns > 10000)) {
                result.error = std::format("--turns needs a whole number 1..10000, got '{}'", v);
            }
        } else if (a == "--order") {
            o.orders.emplace_back(value());
            if (result.error.empty() && o.orders.back().empty()) {
                result.error =
                    "--order needs a command, e.g. \"buy 0 2\" "
                    "(https://github.com/kejoat/open-moo2/blob/main/docs/design/commands.md)";
            }
        } else if (a == "--save-to") {
            o.save_to = std::string{value()};
            if (result.error.empty() && o.save_to.empty()) {
                result.error = "--save-to needs a file name";
            }
        } else if (a == "--auto-save-dir") {
            o.auto_save_dir = std::string{value()};
            if (result.error.empty() && o.auto_save_dir.empty()) {
                result.error = "--auto-save-dir needs a folder name";
            }
        } else if (a == "--save-dir") {
            o.save_dir = std::string{value()};
            if (result.error.empty() && o.save_dir.empty()) {
                result.error = "--save-dir needs a folder name";
            }
        } else if (a == "--campaign") {
            o.campaign = std::string{value()};
            if (result.error.empty() && o.campaign.empty()) {
                result.error = "--campaign needs the folder of a campaign";
            }
        } else if (a == "--campaign-level") {
            const std::string_view v = value();
            if (v == "easy" || v == "normal" || v == "hard") {
                o.campaign_level = std::string{v};
            } else if (result.error.empty()) {
                result.error = std::format("--campaign-level needs 'easy', 'normal' or 'hard', got '{}'", v);
            }
        } else if (a == "--campaign-choices") {
            o.campaign_choices = std::string{value()};
            if (result.error.empty() && o.campaign_choices.empty()) {
                result.error = "--campaign-choices needs a text like race=9,size=1";
            }
        } else if (a == "--campaign-dir") {
            o.campaign_dir = std::string{value()};
            if (result.error.empty() && o.campaign_dir.empty()) {
                result.error = "--campaign-dir needs a folder name";
            }
        } else if (a == "--mod") {
            o.mods.emplace_back(value());
            if (result.error.empty() && o.mods.back().empty()) {
                result.error = "--mod needs the file or the folder of a mod";
            }
        } else if (a == "--mods-dir") {
            o.mods_dir = std::string{value()};
            if (result.error.empty() && o.mods_dir.empty()) {
                result.error = "--mods-dir needs a folder name";
            }
        } else if (a == "--no-mods") {
            o.no_mods = true;
        } else if (a == "--campaigns") {
            o.campaigns = true;
        } else if (a == "--guide-play" || a == "--guide-choice") {
            const std::string v{value()};
            int number = -1;
            const auto [end, bad] = std::from_chars(v.data(), v.data() + v.size(), number);
            if (result.error.empty() && (bad != std::errc{} || end != v.data() + v.size() || number < 0)) {
                result.error = std::format("{} needs a whole number from 0, got '{}'", a, v);
            }
            (a == "--guide-play" ? o.guide_play : o.guide_choice) = number;
        } else if (a == "--colonies") {
            o.colonies = true;
        } else if (a == "--research") {
            o.research = true;
        } else if (a == "--planets") {
            o.planets = true;
        } else if (a == "--leaders") {
            o.leaders = true;
        } else if (a == "--info") {
            const std::string_view v = value();
            std::int64_t n = 0;
            if (result.error.empty() && (!parse_int(v, n) || n < 0 || n > 6)) {
                result.error = std::format("--info needs a page number 0..6, got '{}'", v);
            } else if (result.error.empty()) {
                o.info = static_cast<int>(n);
            }
        } else if (a == "--report") {
            const std::string_view v = value();
            std::int64_t n = 0;
            if (result.error.empty() && (!parse_int(v, n) || n < 0 || n >= sim::kMostPlayers)) {
                result.error = std::format("--report needs an empire number 0..{}, got '{}'", sim::kMostPlayers - 1, v);
            } else if (result.error.empty()) {
                o.report = static_cast<int>(n);
                o.diplomacy = true;
            }
        } else if (a == "--audience") {
            const std::string_view v = value();
            std::int64_t n = 0;
            if (result.error.empty() && (!parse_int(v, n) || n < 0 || n >= sim::kMostPlayers)) {
                result.error =
                    std::format("--audience needs an empire number 0..{}, got '{}'", sim::kMostPlayers - 1, v);
            } else if (result.error.empty()) {
                o.audience = static_cast<int>(n);
                o.diplomacy = true;
            }
        } else if (a == "--diplomacy" || a == "--races") {
            o.diplomacy = true;
        } else if (a == "--fleets") {
            o.fleets = true;
        } else if (a == "--tactical") {
            o.tactical = std::string(value());
            if (result.error.empty() && o.tactical.empty()) {
                result.error = "--tactical needs a battle set-up file";
            }
        } else if (a == "--tactical-dump") {
            o.tactical_dump = std::string(value());
            if (result.error.empty() && o.tactical_dump.empty()) {
                result.error = "--tactical-dump needs a file path";
            }
        } else if (a == "--ship-design") {
            o.ship_design = true;
        } else if (a == "--design-slot") {
            const std::string_view v = value();
            std::int64_t n = 0;
            if (result.error.empty() && (!parse_int(v, n) || n < 0 || n > 4)) {
                result.error = std::format("--design-slot needs a design slot 0..4, got '{}'", v);
            } else if (result.error.empty()) {
                o.design_slot = static_cast<int>(n);
            }
        } else if (a == "--snap") {
            o.snap = std::string{value()};
        } else if (a == "--canvas-width") {
            const std::string_view v = value();
            std::int64_t n = 0;
            if (v == "window") {
                o.canvas_from_window = true;
            } else if (result.error.empty() && (!parse_int(v, n) || n < render::kClassicSize.w ||
                                                n > render::kMaxFramebufferSide || n % 2 != 0)) {
                result.error = std::format("--canvas-width needs an even number {}..{} or 'window', got '{}'",
                                           render::kClassicSize.w, render::kMaxFramebufferSide, v);
            } else {
                o.canvas_width = static_cast<std::int32_t>(n);
            }
        } else if (a == "--canvas-height") {
            const std::string_view v = value();
            std::int64_t n = 0;
            if (result.error.empty() &&
                (!parse_int(v, n) || n < render::kClassicSize.h || n > render::kMaxFramebufferSide)) {
                result.error = std::format("--canvas-height needs a whole number {}..{}, got '{}'",
                                           render::kClassicSize.h, render::kMaxFramebufferSide, v);
            } else {
                o.canvas_height = static_cast<std::int32_t>(n);
            }
        } else if (a == "--snap-pointer") {
            o.snap_pointer = true;
        } else if (a == "--input-script") {
            o.input_script = std::string{value()};
        } else if (a == "--snap-at") {
            const std::string_view tick = value();
            const std::string_view path = result.error.empty() ? value() : std::string_view{};
            std::int64_t n = 0;
            if (result.error.empty() && (!parse_int(tick, n) || n < 0)) {
                result.error = std::format("--snap-at needs a tick >= 0 and a file, got tick '{}'", tick);
            } else if (result.error.empty()) {
                o.snap_at.emplace_back(n, std::string{path});
            }
        } else {
            result.error = std::format("unknown argument '{}' (see --help)", a);
        }
        if (!result.error.empty()) {
            break;
        }
    }
    if (result.error.empty()) {
        result.error = option_conflict(o);
    }
    return result;
}

// Combinations that do not work; empty = fine.
std::string option_conflict(const Options& o) {
    if (o.video_letterbox && o.presentation == Presentation::classic) {
        return "--video-letterbox is an option of the Remake; Classic shows videos unscaled, as the original";
    }
    if (!o.orders.empty() && o.load.empty()) {
        return "--order needs --load";
    }
    if ((o.settings_screen || !o.settings_page.empty()) && o.presentation == Presentation::classic) {
        return "--settings-screen and --settings-page belong to the Remake; Classic keeps the original's defaults";
    }
    if ((!o.campaign.empty() || o.campaigns) && o.presentation == Presentation::classic) {
        return "--campaign and --campaigns belong to the Remake; Classic is the original game, which has no campaigns";
    }
    if ((!o.mods.empty() || !o.mods_dir.empty()) && o.presentation == Presentation::classic) {
        return "--mod and --mods-dir belong to the Remake; Classic is the original game, which has no mods";
    }
    if (o.no_mods && !o.mods.empty()) {
        return "--no-mods does not go with --mod";
    }
    if (!o.campaign.empty() && (o.campaigns || !o.load.empty() || !o.tactical.empty())) {
        return "--campaign starts a game by itself: it does not go with --campaigns, --load or --tactical";
    }
    if (o.campaigns && !o.load.empty()) {
        return "--campaigns opens over the main menu: it does not go with --load";
    }
    if (o.turns > 0 && o.load.empty()) {
        return "--turns needs --load";
    }
    // The screens over the map: without a save there is no map, and the main menu would open without a word (#1341).
    if (o.load.empty()) {
        for (const auto& [given, name] :
             {std::pair{o.colony >= 0, "--colony"}, std::pair{o.colonies, "--colonies"},
              std::pair{o.research, "--research"}, std::pair{o.planets, "--planets"}, std::pair{o.leaders, "--leaders"},
              std::pair{o.fleets, "--fleets"}, std::pair{o.info >= 0, "--info"}, std::pair{o.report >= 0, "--report"},
              std::pair{o.audience >= 0, "--audience"}, std::pair{o.diplomacy, "--diplomacy"},
              std::pair{o.ship_design, "--ship-design"}}) {
            if (given) {
                return std::format("{} needs --load", name);
            }
        }
    }
    if (!o.tactical.empty() && !o.load.empty()) {
        return "--tactical shows a battle by itself: it does not go with --load";
    }
    if (!o.campaign_level.empty() && o.campaign.empty()) {
        return "--campaign-level needs --campaign";
    }
    if (!o.campaign_choices.empty() && o.campaign.empty()) {
        return "--campaign-choices needs --campaign";
    }
    if (o.presentation == Presentation::classic && (o.canvas_width > 0 || o.canvas_from_window)) {
        return "--canvas-width does not work with --classic (Classic always shows the original's 640x480)";
    }
    if (o.presentation == Presentation::classic && o.canvas_height > 0) {
        return "--canvas-height does not work with --classic (Classic always shows the original's 640x480)";
    }
    if (o.canvas_height > 0 && o.canvas_width == 0) {
        return "--canvas-height needs --canvas-width with a number of columns ('window' takes both from the window)";
    }
    if (o.snap_pointer && o.snap.empty() && o.snap_at.empty() && o.window_shot.empty()) {
        return "--snap-pointer needs --snap, --snap-at or --window-shot";
    }
    if ((!o.input_script.empty() || !o.snap_at.empty()) && !o.headless) {
        return "--input-script and --snap-at are test features and need --headless";
    }
    if (o.empires > 0 && !o.headless) {
        return "--empires is a test feature and needs --headless";
    }
    if (o.empires > 0 && o.presentation == Presentation::classic) {
        return "--empires does not work with --classic (Classic has at most 8 empires)";
    }
    if (o.tutorial_offer && !o.headless) {
        return "--tutorial-offer is a test feature and needs --headless";
    }
    if (!o.window_shot.empty() && !o.headless) {
        return "--window-shot is a test feature and needs --headless";
    }
    if ((o.test_slow_turn > 0 || !o.busy_shot.empty()) && !o.headless) {
        return "--test-slow-turn and --busy-shot are test features and need --headless";
    }
    if (o.refresh > 0 && !o.real_time) {
        return "--refresh is a test feature and needs --real-time";
    }
    if (o.real_time && (!o.headless || !o.snap_at.empty() || !o.window_shot.empty())) {
        return "--real-time is a test feature, needs --headless and takes no pictures at a tick";
    }
    if (o.network_port != 0) {
        if (!o.headless) {
            return "--network is a test feature and needs --headless";
        }
        if (o.presentation == Presentation::classic || o.net_port != 0 || !o.net_place.empty()) {
            return "--network does not work with --classic, --host or --join";
        }
    }
    if ((!o.net_codes.empty() && o.net_port == 0) || (!o.net_code.empty() && o.net_place.empty())) {
        return "--codes goes with --host, --code with --join";
    }
    if (o.net_port != 0 || !o.net_place.empty() || !o.net_seats.empty()) {
        if (!o.headless) {
            return "--host, --net-seats and --join are test features and need --headless";
        }
        if (o.presentation == Presentation::classic) {
            return "--host and --join do not work with --classic";
        }
        if (o.net_port != 0 && (!o.net_place.empty() || o.load.empty() || o.net_seats.empty())) {
            return "--host needs --load and --net-seats, and not --join";
        }
        if (o.net_port == 0 && (o.net_place.empty() || !o.net_seats.empty())) {
            return "--net-seats goes with --host";
        }
        if (!o.net_place.empty() && (!o.load.empty() || !o.campaign.empty())) {
            return "--join gets its game from the other program, without --load or --campaign";
        }
    }
    return {};
}

bool scripted_run(const Options& o) noexcept {
    return o.headless || o.frames > 0 || !o.input_script.empty() || !o.snap.empty() || !o.snap_at.empty() ||
           !o.window_shot.empty();
}

// SDL takes a list of drivers in any letter case; nobody who wants to see the game names an invisible one in it.
bool run_by_machine(const Options& o) {
    std::string driver = o.video_driver;
    std::ranges::transform(driver, driver.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
    return scripted_run(o) || driver.find("dummy") != std::string::npos ||
           driver.find("offscreen") != std::string::npos;
}

// --pointer, else the original's pictures in Classic and the system's pointer in Modern.
PointerStyle pointer_style(const Options& options) noexcept {
    const bool classic = options.presentation == Presentation::classic;
    if (options.pointer) {
        return classic && *options.pointer >= PointerStyle::own_race ? PointerStyle::original : *options.pointer;
    }
    return classic ? PointerStyle::original : PointerStyle::system;
}

// The --help text.
std::string_view usage_text() noexcept {
    return "usage: openmoo2 [options]\n"
           "  --load FILE      open this save and play on from it: a 1.31 save (SAVEn.GAM) or a Remake save (.omsave)\n"
           "  --data DIR       folder with the game's *.LBX files: an imported data folder (default: the folder of\n"
           "                   'openmoo2-tool import run') or an installed game folder; 1.31 data fits 1.31 saves,\n"
           "                   another edition or language only gives a warning\n"
           "  --rules DIR      folder with the rule tables (default: data/rules next to the program); it must hold\n"
           "                   the set classic-1.31\n"
           "  --colony N       open the colony screen of colony slot N over the map (needs --load; in the game:\n"
           "                   click a star, then your own planet). Your own colonies only. A save of several people\n"
           "                   opens no screen and takes no orders this way, as nobody has sat down yet. Tests with\n"
           "                   --headless may do both\n"
           "  --turns N        end N turns right after loading (needs --load; in the game: the TURN button)\n"
           "  --order TEXT     apply a player command after loading, before --turns (repeatable; needs --load;\n"
           "                   e.g. \"buy 0 2\" or \"build-queue 0 2 0 -7 -15 -1 -1 -1 -1 -1\", "
           "docs/design/commands.md)\n"
           "  --save-to FILE   write the game after every turn end (of a loaded game or of a new game started from\n"
           "                   the menu, which is also written once when it starts): a Classic game as original save\n"
           "                   + sidecar, a Remake game as Remake save (docs/design/remake-save.md)\n"
           "  --save-dir DIR   folder of the save games (default: save_dir of the settings file, else the saves "
           "folder\n"
           "                   beside the imported data); created when needed, never the original game's folder.\n"
           "                   Test runs (--headless, --frames, --snap or an invisible SDL_VIDEO_DRIVER) save\n"
           "                   nothing without it\n"
           "  --auto-save-dir DIR  another folder for the auto-save: SAVE10.GAM (+ sidecar; Remake: SAVE10.omsave) is\n"
           "                   written before every turn end whose stardate x 10 is a multiple of 4, as the original\n"
           "                   does (default: the save folder, while the auto-save switch of the GAME menu is on)\n"
           "  --campaign PATH  Remake: start this campaign: a folder (campaign.json and text/, "
           "docs/design/campaign.md)\n"
           "                   or one file (.omcampaign). The script of a folder may run at once; put a folder of\n"
           "                   somebody else into 'campaigns' instead, there the game asks first, as for every file\n"
           "  --campaign-level L  with --campaign: easy, normal (the default) or hard\n"
           "  --campaign-choices T  with --campaign: what the windows at its start would ask, as race=9,size=1\n"
           "  --campaigns      Remake: open the list of the campaigns over the main menu\n"
           "  --campaign-dir DIR  the folder the list looks into, a folder per campaign (default: 'campaigns' beside "
           "the\n"
           "                   folder of the save games)\n"
           "  --mod PATH       Remake: use this mod (.ommod file or folder, repeatable, in this order) for new games "
           "of\n"
           "                   this run instead of those switched on in the window Mods (docs/modding/README.md)\n"
           "  --mods-dir DIR   the folder the window Mods looks into (default: 'mods' beside the folder of the save "
           "games)\n"
           "  --no-mods        start without any mod; saved games keep the numbers they were begun with\n"
           "  --colonies       open the colonies list of the current player over the map (needs --load; in the game:\n"
           "                   the COLONIES button)\n"
           "  --research       open the research box over the map (needs --load; in the game: click the research\n"
           "                   readout of the right panel)\n"
           "  --seed N         galaxy seed of a new game (decimal; default: from the clock); the same seed and\n"
           "                   settings give the same galaxy\n"
           "  --empires N      a new game of the Remake has N empires (9..13), whatever its window says;\n"
           "                   for tests, also into a galaxy without room for them, needs --headless\n"
           "  --planets        open the planets list of the current player over the map (needs --load; in the game:\n"
           "                   the PLANETS button)\n"
           "  --leaders        open the leaders screen of the current player over the map (needs --load; in the game:\n"
           "                   the LEADERS button)\n"
           "  --info N         open the information screen over the map on page N: 0 history graph, 1 technologies,\n"
           "                   2 race statistics, 3 turn summary, 4 reference; Remake: 5 your empire over time, 6 this "
           "game\n"
           "                   and your wars; while the encyclopedia is on, 1 opens 5 and 4 opens 6 (needs --load; in\n"
           "                   the game: the INFO button)\n"
           "  --report N       open the race report of empire N (0..12) over the diplomacy screen (needs --load; in "
           "the\n"
           "                   game: the REPORT button, then the empire's portrait)\n"
           "  --audience N     open the audience scene with empire N (0..12) over the diplomacy screen (needs --load; "
           "in the\n"
           "                   game: the AUDIENCE button, then the empire's portrait)\n"
           "  --diplomacy      open the diplomacy screen (race relations) of the current player over the map (needs\n"
           "                   --load; in the game: the RACES button; also --races)\n"
           "  --fleets         open the fleets screen of the current player over the map (needs --load; in the game:\n"
           "                   the FLEETS button)\n"
           "  --tactical FILE  show the tactical combat screen of a battle set-up file (needs the data,\n"
           "                   docs/re/tactical-combat-screen.md; original/tools/tactical_setup.py writes one) or of\n"
           "                   a whole battle state (docs/tools/tactical-state.md): then the AUTO button plays it\n"
           "  --tactical-dump PATH  write the battle state when an AUTO battle of --tactical ends (tests)\n"
           "  --ship-design    open the ship design screen of the current player over the map (needs --load; in the\n"
           "                   game: the D key on the map; the keys 1..5 switch the design slot)\n"
           "  --design-slot N  the design slot 0..4 --ship-design opens on (default 0)\n"
           "  --snap PATH      write the 640x480 screen as PNG when the program ends\n"
           "  --input-script F headless tests: scripted keys and clicks at ticks (docs/tools/input-script.md)\n"
           "  --snap-at N PATH headless tests: write the screen as PNG after tick N (repeatable)\n"
           "  --tutorial-offer headless tests: ask about the tutorial as at a player's first start\n"
           "  --window-shot N PATH  headless tests: the window itself as PNG after tick N, with the look of an old\n"
           "                   monitor (needs a graphics card and a desktop; the window is never shown)\n"
           "  --real-time      headless tests: ticks and pictures come as in a real run, through the graphics card; "
           "the\n"
           "                   log (debug) tells how evenly the pictures came (the window is never shown)\n"
           "  --refresh N      with --real-time: as on a monitor with N pictures a second\n"
           "  --snap-pointer   --snap/--snap-at pictures also show the original's pointer (last mouse position; test "
           "aid)\n"
           "  --classic        Classic presentation: exactly 640x480, whole-number scaling, no extras\n"
           "  --modern         Remake presentation (the default, unless mode = classic stands in the configuration "
           "file)\n"
           "  --pointer STYLE  mouse pointer: original (the game's own pictures; the default in Classic) or system\n"
           "                   (the default in the Remake); Remake only: own_race, race_1 to race_13, own_files\n"
           "  --canvas-width N picture N columns wide (even, 640 or more) for widescreen tests; 'window' = as large "
           "as\n"
           "                   the window and the widescreen setting say. Without it, runs with --headless, --snap,\n"
           "                   --snap-at or --input-script use 640x480 (not with --classic)\n"
           "  --canvas-height N  with --canvas-width N: picture N rows high (480 or more); a screen that cannot use "
           "more\n"
           "                   than 480 rows stands in the middle\n"
           "  --window WxH     a window of this size in pixels (default: as you left it, the first time full screen)\n"
           "  --fullscreen     full screen; --windowed: a window, whatever the configuration file says or was last "
           "used\n"
           "  --no-vsync       do not wait for the display refresh; --vsync: wait\n"
           "  --skip-intro     do not play the start-up videos (as the original's /skipintro)\n"
           "  --video-letterbox  Remake: videos as large as the window allows (the default, unless the settings say "
           "no)\n"
           "  --settings FILE  configuration file (default: openmoo2.ini next to the program, or in the per-user\n"
           "                   folder when that cannot be written to, docs/configuration.md; test runs use none\n"
           "                   unless this or OPENMOO2_CONFIG_DIR is given). The command line wins over the file\n"
           "  --print-config   print a complete configuration file with all defaults and exit\n"
           "  --language L     language of the game's own windows (Rules window, settings): en or de\n"
           "                   (default: the language setting of the settings file; with auto that of the game\n"
           "                   data, on the import screen the system's language)\n"
           "  --data-language L  language of the game's own texts, where your copy has several: auto, en, de, fr, es "
           "or it\n"
           "                   (default: data_language of the settings file, else auto: as the original of your copy)\n"
           "  --monitor-look L  look of an old monitor: off, light, strong or own (over the settings file; only the\n"
           "                   finished picture changes; docs/design/monitor-look.md)\n"
           "  --settings-screen  open the settings at the start (Remake; F10 opens them in the game)\n"
           "  --settings-page NAME  open one page of them at the start: graphics, sound, gameplay, controls, "
           "interface\n"
           "                   or accessibility\n"
           "  --import-screen  open the import screen of the first start (it also opens by itself when the program\n"
           "                   finds no game data; never in test runs, which also need --data to import)\n"
           "  --import-source P  with --import-screen: list this folder, disc image or patch (repeatable) and do not\n"
           "                   search by itself\n"
           "  --mute           no sound\n"
           "  --headless       dummy video driver, no sound, software renderer (tests)\n"
           "  --frames N       exit after N frames (smoke tests)\n"
           "  --log SPEC       log levels, e.g. info,platform=debug (also env OPENMOO2_LOG); the console shows\n"
           "                   warnings and errors only unless this or OPENMOO2_LOG is given\n"
           "  --log-file PATH  write the detailed log to this file (docs/logging.md)\n"
           "  --version        print the version and exit\n"
           "  --help           print this text and exit\n"
           "\n"
           "The files docs/... and original/... named here lie at https://github.com/kejoat/open-moo2\n";
}

}  // namespace openmoo2::app
