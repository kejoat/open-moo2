// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The look of an old monitor (#307, docs/design/monitor-look.md): presets and single values. Only the finished picture
// on the screen changes, so it is a comfort setting like the others; it works in Classic too and is off by default.
#include <array>
#include <cstdint>
#include <string_view>

namespace openmoo2 {

// Strengths in percent; 0 = that part is off.
struct MonitorValues {
    int scanlines = 0;  // dark gaps between the rows of the picture
    int stripes = 0;    // colour stripes of the screen
    int glow = 0;       // bright parts bleed into their surroundings
    int corners = 0;    // darker corners and edges
    int curve = 0;      // the picture bulges like a tube (the mouse follows)
    int tone = 0;       // cooler, more neutral colours (#3008)
    // Whether a part is on that the graphics card's shaders draw; the tone needs none.
    [[nodiscard]] bool enabled() const noexcept { return scanlines + stripes + glow + corners + curve > 0; }
    friend bool operator==(const MonitorValues&, const MonitorValues&) = default;
};

// The part of each colour's light a tone leaves: at 100 as measured on a picture of an old monitor (#2993), in between
// in even steps. The measured values are divided by that of blue: the rest was the darkening by scanlines, which are a
// value of their own.
struct ToneParts {
    float red = 1, green = 1, blue = 1;
};
[[nodiscard]] constexpr ToneParts tone_parts(int tone) noexcept {
    const auto left = [tone](float less) { return 1 - less * static_cast<float>(tone) / 100; };
    return {left(0.15F), left(0.12F), 1};
}

enum class MonitorPreset : std::uint8_t { off, light, strong, own };

inline constexpr MonitorValues kMonitorLight{30, 0, 20, 20, 0, 0};
inline constexpr MonitorValues kMonitorStrong{60, 50, 50, 40, 40, 0};

struct MonitorSettings {
    MonitorPreset preset = MonitorPreset::off;
    MonitorValues own = kMonitorLight;  // what `own` shows
    // The values that are drawn.
    [[nodiscard]] MonitorValues values() const noexcept {
        switch (preset) {
            case MonitorPreset::off:
                return {};
            case MonitorPreset::light:
                return kMonitorLight;
            case MonitorPreset::strong:
                return kMonitorStrong;
            case MonitorPreset::own:
                return own;
        }
        return {};
    }
    // One single value changed by the player: the preset becomes `own`, starting from what was shown.
    void set(int MonitorValues::* part, int percent) noexcept {
        const MonitorValues shown = values();
        if (shown.*part == percent) {
            return;
        }
        own = shown;
        own.*part = percent;
        preset = MonitorPreset::own;
    }
    friend bool operator==(const MonitorSettings&, const MonitorSettings&) = default;
};

// Names in the settings file and on the command line, in the order of MonitorPreset.
inline constexpr std::array<std::string_view, 4> kMonitorPresetNames{"off", "light", "strong", "own"};

struct MonitorPart {
    std::string_view key;  // settings file
    int MonitorValues::* member;
};
inline constexpr std::array<MonitorPart, 6> kMonitorParts{{{"monitor_scanlines", &MonitorValues::scanlines},
                                                           {"monitor_stripes", &MonitorValues::stripes},
                                                           {"monitor_glow", &MonitorValues::glow},
                                                           {"monitor_corners", &MonitorValues::corners},
                                                           {"monitor_curve", &MonitorValues::curve},
                                                           {"monitor_tone", &MonitorValues::tone}}};

}  // namespace openmoo2
