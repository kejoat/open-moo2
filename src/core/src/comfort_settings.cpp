// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/core/comfort_settings.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <utility>

#include "openmoo2/core/tutorial.hpp"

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
        ComfortSettings s = stored;
        if (s.access.no_fades) {
            s.fade_speed = 0;
        }
        return s;
    }
    ComfortSettings s = default_comfort_settings();
    s.music_volume = stored.music_volume;
    s.effects_volume = stored.effects_volume;
    s.voice_volume = stored.voice_volume;
    s.skip_intro = stored.skip_intro;
    s.language = stored.language;
    s.language_chosen = stored.language_chosen;
    s.last_rules_classic = stored.last_rules_classic;
    s.last_rules_remake = stored.last_rules_remake;
    s.build_lists = stored.build_lists;  // kept, not used: the switch is off
    s.widescreen = Widescreen::off;
    s.save_dir = stored.save_dir;
    s.monitor = stored.monitor;  // only the finished picture: Classic may have it (#307)
    s.game = stored.game;
    s.overlays = {};  // Classic shows the original's pictures only
    s.comforts = ComfortFeatures::none();
    return s;
}

ComfortParse parse_comfort_settings(std::string_view text) {
    ComfortParse result;
    ComfortSettings& s = result.settings;
    int line_no = 0;
    constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";  // written by some Windows editors
    if (text.starts_with(kByteOrderMark)) {
        text.remove_prefix(kByteOrderMark.size());
    }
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
        const auto rules = [&](std::optional<std::vector<std::string>>& field) {
            std::vector<std::string> ids;
            std::string_view rest = value;
            while (!rest.empty()) {
                const auto comma = rest.find(',');
                const std::string_view id = trim(rest.substr(0, comma));
                rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
                if (!id.empty()) {
                    ids.emplace_back(lower(id));
                }
            }
            std::sort(ids.begin(), ids.end());
            ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
            field = std::move(ids);
        };
        if (key == "language") {
            const std::string v = lower(value);
            if (v == "en" || v == "english") {
                s.language = Language::english;
                s.language_chosen = true;
            } else if (v == "de" || v == "german" || v == "deutsch") {
                s.language = Language::german;
                s.language_chosen = true;
            } else if (v == "auto") {
                s.language_chosen = false;
            } else {
                warn("auto, en or de");
            }
        } else if (key == "last_rules_classic") {
            rules(s.last_rules_classic);
        } else if (key == "last_rules_remake") {
            rules(s.last_rules_remake);
        } else if (key == "music_volume") {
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
        } else if (key == "monitor_look") {
            const auto name = std::ranges::find(kMonitorPresetNames, lower(value));
            if (name != kMonitorPresetNames.end()) {
                s.monitor.preset = static_cast<MonitorPreset>(name - kMonitorPresetNames.begin());
            } else {
                warn("off, light, strong or own");
            }
        } else if (const auto part = std::ranges::find(kMonitorParts, key, &MonitorPart::key);
                   part != kMonitorParts.end()) {
            number(s.monitor.own.*(part->member), 0, 100);
        } else if (key == "widescreen") {
            const std::string v = lower(value);
            if (v == "off") {
                s.widescreen = Widescreen::off;
            } else if (v == "crisp") {
                s.widescreen = Widescreen::crisp;
            } else if (v == "fill") {
                s.widescreen = Widescreen::fill;
            } else {
                warn("off, crisp or fill");
            }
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
        } else if (key == "tutorial_offered") {
            flag(s.tutorial_offered);
        } else if (key == "tutorial_step") {
            number(s.tutorial_step, 0, static_cast<int>(kTutorialSteps) - 1);
        } else if (key == "autosave_slots") {
            number(s.comforts.autosave_slots, kAutosaveSlotsMin, kAutosaveSlotsMax);
        } else if (key == "log_keep") {
            number(s.comforts.log_keep, kLogKeepMin, kLogKeepMax);
        } else if (key == "run_limit") {
            number(s.comforts.run_limit, kRunLimitMin, kRunLimitMax);
        } else if (const auto comfort = std::ranges::find(kComfortFlags, key, &ComfortFlag::key);
                   comfort != kComfortFlags.end()) {
            flag(s.comforts.*(comfort->member));
        } else if (const auto overlay = std::ranges::find(kMoreOverlayFlags, key, &OverlayFlag::key);
                   overlay != kMoreOverlayFlags.end()) {
            flag(s.overlays.*(overlay->member));
        } else if (key == "build_list") {
            auto list = parse_build_list(value);
            if (!list) {
                warn("none, every, rich or poor | building numbers, trade, housing | a name");
            } else if (s.build_lists.size() >= kMaxBuildLists) {
                warn(std::format("at most {} lists", kMaxBuildLists));
            } else {
                const BuildListStart start = list->start;
                list->start = BuildListStart::none;
                s.build_lists.push_back(std::move(*list));
                if (start != BuildListStart::none) {  // one list per kind of colony: the last line wins
                    assign_build_list(s.build_lists, s.build_lists.size() - 1, start);
                }
            }
        } else if (const auto access = std::ranges::find(kAccessFlags, key, &AccessFlag::key);
                   access != kAccessFlags.end()) {
            flag(s.access.*(access->member));
        } else if (std::string key_error; parse_key_line(key, value, s.keys, key_error)) {
            if (!key_error.empty()) {
                result.warnings.push_back(std::format("line {}: {}: {}", line_no, key, key_error));
            }
        } else if (key == "save_dir") {
            s.save_dir = std::string{value};
        } else if (key == "game_last_slot") {
            number(s.game.last_slot, 0, 10);
        } else if (const auto option = std::ranges::find(kGameOptionFields, key, &GameOptionField::key);
                   option != kGameOptionFields.end()) {
            flag(s.game.*(option->field));
        } else if (const auto battle = std::ranges::find(kBattleSwitchFields, key, &BattleSwitchField::key);
                   battle != kBattleSwitchFields.end()) {
            flag(s.game.battle.*(battle->field));
        } else {
            result.warnings.push_back(std::format("line {}: unknown setting '{}' ignored", line_no, key));
        }
    }
    return result;
}

std::string format_comfort_settings(const ComfortSettings& s) {
    const auto b = [](bool v) { return v ? "true" : "false"; };
    const auto join = [](const std::vector<std::string>& ids) {
        std::string out;
        for (const std::string& id : ids) {
            out += out.empty() ? "" : ", ";
            out += id;
        }
        return out;
    };
    std::string more;
    for (const OverlayFlag& f : kMoreOverlayFlags) {
        more += std::format("# {}\n{} = {}\n", f.help_english, f.key, b(s.overlays.*(f.member)));
    }
    more += "\n# Modern only: comforts (they never change a result).\n";
    for (const ComfortFlag& f : kComfortFlags) {
        more += std::format("# {}\n{} = {}\n", f.help_english, f.key, b(s.comforts.*(f.member)));
    }
    more += std::format(
        "# The tutorial: whether it was offered at the first start, and the step it stands at (0 to {}).\n"
        "tutorial_offered = {}\ntutorial_step = {}\n",
        kTutorialSteps - 1, b(s.tutorial_offered), s.tutorial_step);
    more += std::format("# How many files auto_save_every_turn keeps, {} to {}.\nautosave_slots = {}\n",
                        kAutosaveSlotsMin, kAutosaveSlotsMax, s.comforts.autosave_slots);
    more += std::format("# How many messages the log keeps, {} to {}.\nlog_keep = {}\n", kLogKeepMin, kLogKeepMax,
                        s.comforts.log_keep);
    more += std::format("# How many turns one run of turns may take at most, {} to {}.\nrun_limit = {}\n", kRunLimitMin,
                        kRunLimitMax, s.comforts.run_limit);
    if (!s.build_lists.empty()) {
        more +=
            "# Your build lists: the new colonies that get it by themselves (none, every, rich, poor) | building "
            "numbers in\n# order, trade, housing | the name. Easier to change in the game (Q on a colony).\n";
        for (const BuildList& list : s.build_lists) {
            more += std::format("build_list = {}\n", format_build_list(list));
        }
    }
    more += "\n# Modern only: accessibility (#297).\n";
    for (const AccessFlag& f : kAccessFlags) {
        more += std::format("# {}\n{} = {}\n", f.help_english, f.key, b(s.access.*(f.member)));
    }
    more += "\n# Modern only: own keys (#299), one line per changed action: key_<action> = <key>, <key> or none.\n" +
            format_key_lines(s.keys);
    more +=
        "\n# The look of an old monitor: off, light, strong or own. Only the finished picture changes. It needs a "
        "graphics\n# card. The five values below (0 to 100) are those of `own`.\n";
    more += std::format("monitor_look = {}\n", kMonitorPresetNames[static_cast<std::size_t>(s.monitor.preset)]);
    for (const MonitorPart& part : kMonitorParts) {
        more += std::format("{} = {}\n", part.key, s.monitor.own.*(part.member));
    }
    std::string remembered;
    if (s.last_rules_classic || s.last_rules_remake) {
        remembered =
            "\n# The rule options of your last new game, offered again in the next Rules window (comma separated ids; "
            "empty = none).\n# Written by the game when you accept the Rules window; deleting a line forgets the "
            "choice.\n";
        if (s.last_rules_classic) {
            remembered += std::format("last_rules_classic = {}\n", join(*s.last_rules_classic));
        }
        if (s.last_rules_remake) {
            remembered += std::format("last_rules_remake = {}\n", join(*s.last_rules_remake));
        }
    }
    // The comment lines end before the values: a folder name may hold any character.
    std::string game = std::format(
        "\n# The folder of the save games; empty = the saves folder beside the imported data. Never the "
        "original game's folder.\nsave_dir = {}\n",
        s.save_dir);
    game +=
        "\n# The switches of the settings page in the GAME menu, in its order, and the save slot used last (0 = "
        "none).\n";
    for (const GameOptionField& option : kGameOptionFields) {
        if (option.field == &GameOptions::ship_initiative) {
            game +=
                "# Tactical battles: the ships of both sides act in falling initiative. false = one side after the "
                "other.\n";
        }
        game += std::format("{} = {}\n", option.key, b(s.game.*(option.field)));
    }
    game += std::format("game_last_slot = {}\n", s.game.last_slot);
    game += "\n# The switches of the options panel in a tactical battle, as the last battle left them.\n";
    for (const BattleSwitchField& field : kBattleSwitchFields) {
        game += std::format("{} = {}\n", field.key, b(s.game.battle.*(field.field)));
    }
    return std::format(
        "# OpenMOO2 comfort settings (never part of a save, never a rule). Edit here or in the game (F10, Modern).\n"
        "# Unknown or invalid lines are reported in the log and ignored.\n"
        "\n"
        "# Language of the game's own windows (Rules window, settings): en, de, or auto = as the game data.\n"
        "language = {}\n"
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
        "# Modern only: use the width of the window (a wider galaxy map, stars around the other screens). crisp = "
        "only\n"
        "# whole pixel sizes where that nearly fills the window, fill = always fill the window, off = 640x480 with "
        "bars.\n"
        "widescreen = {}\n"
        "\n"
        "# Modern only: information layers on the original screens (they never change a result).\n"
        "# Galaxy map: scanner range of own colonies, colony counts, ship counts of own fleets, arrival turns.\n"
        "overlay_scan_range = {}\n"
        "overlay_colony_badges = {}\n"
        "overlay_fleet_ships = {}\n"
        "overlay_arrivals = {}\n"
        "# Colonies list: population / maximum and growth under every colony name.\n"
        "overlay_list_growth = {}\n"
        "{}{}{}",
        !s.language_chosen               ? "auto"
        : s.language == Language::german ? "de"
                                         : "en",
        s.music_volume, s.effects_volume, s.voice_volume, s.fade_speed, s.animation_speed, b(s.skip_intro),
        b(s.auto_save_every_turn), b(s.video_letterbox),
        s.widescreen == Widescreen::off     ? "off"
        : s.widescreen == Widescreen::crisp ? "crisp"
                                            : "fill",
        b(s.overlays.scan_range), b(s.overlays.colony_badges), b(s.overlays.fleet_ships), b(s.overlays.arrivals),
        b(s.overlays.list_growth), more, game, remembered);
}

}  // namespace openmoo2
