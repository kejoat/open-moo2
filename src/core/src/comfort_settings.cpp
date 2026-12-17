// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/core/comfort_settings.hpp"

#include <charconv>
#include <format>

namespace openmoo2 {
namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
        s.remove_suffix(1);
    }
    return s;
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

bool parse_int(std::string_view text, int& out) {
    const auto* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, out);
    return ec == std::errc{} && ptr == end;
}

bool parse_bool(std::string_view text, bool& out) {
    const std::string v = lower(text);
    if (v == "true" || v == "yes" || v == "on" || v == "1") {
        out = true;
        return true;
    }
    if (v == "false" || v == "no" || v == "off" || v == "0") {
        out = false;
        return true;
    }
    return false;
}

}  // namespace

ComfortSettings effective_comfort_settings(const ComfortSettings& stored, bool classic) noexcept {
    if (!classic) {
        return stored;
    }
    ComfortSettings s = default_comfort_settings();
    s.music_volume = stored.music_volume;
    s.effects_volume = stored.effects_volume;
    s.voice_volume = stored.voice_volume;
    s.skip_intro = stored.skip_intro;
    s.overlays = {};  // Classic shows the original's pictures only
    return s;
}

ComfortParse parse_comfort_settings(std::string_view text) {
    ComfortParse result;
    ComfortSettings& s = result.settings;
    int line_no = 0;
    while (!text.empty()) {
        const auto nl = text.find('\n');
        const std::string_view raw = trim(text.substr(0, nl));
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        ++line_no;
        if (raw.empty() || raw.front() == '#' || raw.front() == ';') {
            continue;
        }
        const auto eq = raw.find('=');
        if (eq == std::string_view::npos) {
            result.warnings.push_back(std::format("line {}: '{}' is not 'key = value'", line_no, raw));
            continue;
        }
        const std::string key = lower(trim(raw.substr(0, eq)));
        const std::string_view value = trim(raw.substr(eq + 1));
        const auto warn = [&](std::string_view allowed) {
            result.warnings.push_back(
                std::format("line {}: {} = '{}' is not valid ({}); the default is kept", line_no, key, value, allowed));
        };
        const auto number = [&](int& field, int lo, int hi) {
            int n = 0;
            if (parse_int(value, n) && n >= lo && n <= hi) {
                field = n;
            } else {
                warn(std::format("a whole number {} to {}", lo, hi));
            }
        };
        const auto flag = [&](bool& field) {
            if (!parse_bool(value, field)) {
                warn("true or false");
            }
        };
        if (key == "music_volume") {
            number(s.music_volume, kVolumeMin, kVolumeMax);
        } else if (key == "effects_volume") {
            number(s.effects_volume, kVolumeMin, kVolumeMax);
        } else if (key == "voice_volume") {
            number(s.voice_volume, kVolumeMin, kVolumeMax);
        } else if (key == "fade_speed") {
            int n = 0;
            if (parse_int(value, n) && (n == 0 || (n >= kAnimationSpeedMin && n <= kFadeSpeedMax))) {
                s.fade_speed = n;
            } else {
                warn("0 for no fades, or a whole number 25 to 400");
            }
        } else if (key == "animation_speed") {
            number(s.animation_speed, kAnimationSpeedMin, kAnimationSpeedMax);
        } else if (key == "skip_intro") {
            flag(s.skip_intro);
        } else if (key == "auto_save_every_turn") {
            flag(s.auto_save_every_turn);
        } else if (key == "video_letterbox") {
            flag(s.video_letterbox);
        } else if (key == "overlay_scan_range") {
            flag(s.overlays.scan_range);
        } else if (key == "overlay_colony_badges") {
            flag(s.overlays.colony_badges);
        } else if (key == "overlay_fleet_ships") {
            flag(s.overlays.fleet_ships);
        } else if (key == "overlay_arrivals") {
            flag(s.overlays.arrivals);
        } else if (key == "overlay_list_growth") {
            flag(s.overlays.list_growth);
        } else {
            result.warnings.push_back(std::format("line {}: unknown setting '{}' ignored", line_no, key));
        }
    }
    return result;
}

std::string format_comfort_settings(const ComfortSettings& s) {
    const auto b = [](bool v) { return v ? "true" : "false"; };
    return std::format(
        "# OpenMOO2 comfort settings (never part of a save, never a rule). Edit here or in the game (F10, Modern).\n"
        "# Unknown or invalid lines are reported in the log and ignored.\n"
        "\n"
        "# Volumes in percent, 0 (silent) to 100. Videos play with the effects volume until music and voices play.\n"
        "music_volume = {}\n"
        "effects_volume = {}\n"
        "voice_volume = {}\n"
        "\n"
        "# Speeds in percent of the original's (100 = as the original). Modern only: Classic keeps 100.\n"
        "# fade_speed: 0 = no fades between screens, else 25 to 400. animation_speed: 25 to 400.\n"
        "fade_speed = {}\n"
        "animation_speed = {}\n"
        "\n"
        "# No start-up videos (as the original's /skipintro).\n"
        "skip_intro = {}\n"
        "# Modern only: write an auto-save slot before every turn end (the original's every-4th-turn slot stays).\n"
        "auto_save_every_turn = {}\n"
        "# Modern only: scale videos up to the largest size that fits the window.\n"
        "video_letterbox = {}\n"
        "\n"
        "# Modern only: information layers on the original screens (they never change a result).\n"
        "# Galaxy map: scanner range of own colonies, colony counts, ship counts of own fleets, arrival turns.\n"
        "overlay_scan_range = {}\n"
        "overlay_colony_badges = {}\n"
        "overlay_fleet_ships = {}\n"
        "overlay_arrivals = {}\n"
        "# Colonies list: population / maximum and growth under every colony name.\n"
        "overlay_list_growth = {}\n",
        s.music_volume, s.effects_volume, s.voice_volume, s.fade_speed, s.animation_speed, b(s.skip_intro),
        b(s.auto_save_every_turn), b(s.video_letterbox), b(s.overlays.scan_range), b(s.overlays.colony_badges),
        b(s.overlays.fleet_ships), b(s.overlays.arrivals), b(s.overlays.list_growth));
}

}  // namespace openmoo2
