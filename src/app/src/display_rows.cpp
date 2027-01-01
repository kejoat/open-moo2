// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/display_rows.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <string_view>
#include <utility>

namespace openmoo2::app {
namespace {

constexpr std::array<ui::SettingChoice, 2> kShownAs{{{0, {"Full screen", "Vollbild"}}, {1, {"Window", "Fenster"}}}};
constexpr int kOwnSize = -1;  // a size that is none of the choices: a click goes on to "automatic"
constexpr std::string_view kShownAsTopic = "shown-as";
constexpr std::size_t kLabelRoom = 20;

}  // namespace

std::string monitor_label(std::size_t index, const std::string& name) {
    std::string plain;
    for (const char c : name) {
        if (c >= ' ' && c <= '~') {  // the game's fonts have little more than these
            plain += c;
        }
    }
    if (plain.size() > kLabelRoom) {
        plain.resize(kLabelRoom);
    }
    plain.erase(plain.find_last_not_of(' ') + 1);
    return plain.empty() ? std::format("{}", index + 1) : std::format("{}: {}", index + 1, plain);
}

std::optional<ui::Bilingual> DisplayRows::note(const ui::SettingRow& row) const {
    if (!start_is_set_ || row.topic != kShownAsTopic) {
        return std::nullopt;
    }
    return ui::Bilingual{"Applies only until you quit: at the next start the command line decides again.",
                         "Gilt nur, bis du das Spiel beendest: Beim Start entscheidet die Befehlszeile."};
}

DisplayRows::DisplayRows(platform::DisplayControl& display, bool start_is_set, Chosen chosen, Widescreen setting)
    : display_(display), start_is_set_(start_is_set), chosen_(std::move(chosen)), setting_(setting) {
    using ui::SettingKind;
    const auto tell = [this](DisplayChoice choice) {
        if (chosen_) {
            chosen_(choice);
        }
    };
    rows_.push_back(
        {"start_as",
         SettingKind::choice,
         {"Shown as", "Darstellung"},
         {"Full screen or a window. F11 and Alt + Enter switch at any time. The game starts the way you left it.",
          "Vollbild oder Fenster. F11 und Alt + Enter wechseln jederzeit. Das Spiel startet so, wie du es verlassen "
          "hast."},
         [this](const ComfortSettings&) { return display_.full_screen() ? 0 : 1; },
         [this, tell](ComfortSettings&, int window) {
             display_.set_full_screen(window == 0);
             tell(DisplayChoice::shown_as);
         },
         kShownAs,
         kShownAsTopic});
    rows_.push_back({"monitor",
                     SettingKind::choice,
                     {"Monitor", "Monitor"},
                     {"The monitor that shows the game. You can also drag the window to the other one and press F11.",
                      "Der Monitor, der das Spiel zeigt. Du kannst auch das Fenster hinüberziehen und F11 drücken."},
                     [this](const ComfortSettings&) {
                         const auto& all = display_.monitors();
                         const auto at = std::ranges::find_if(
                             all, [this](const platform::Monitor& m) { return &m == display_.monitor(); });
                         return static_cast<int>(at - all.begin());
                     },
                     [this, tell](ComfortSettings&, int index) {
                         const auto& all = display_.monitors();
                         if (index >= 0 && static_cast<std::size_t>(index) < all.size()) {
                             const auto right = [this] {
                                 return !display_.maximized() &&
                                        platform::has_shape(display_.window_size(), shape_of(setting_));
                             };
                             const bool before = right();
                             display_.choose_monitor(all[static_cast<std::size_t>(index)].id);
                             tell(DisplayChoice::monitor);
                             if (before && !right()) {  // the other monitor was too small for the window
                                 choose_widescreen(setting_);
                             }
                         }
                     }});
    rows_.push_back({"resolution",
                     SettingKind::choice,
                     {"Resolution", "Auflösung"},
                     {"Automatic = the resolution of the monitor, the sharpest. A smaller one is enlarged; your "
                      "desktop stays as it is. In a window: the size of the window.",
                      "Automatisch = die Auflösung des Monitors, am schärfsten. Eine kleinere wird vergrößert, der "
                      "Desktop bleibt, wie er ist. Im Fenster: die Größe des Fensters."},
                     [this](const ComfortSettings&) { return size_index(); },
                     [this, tell](ComfortSettings&, int index) {
                         choose_size(index);
                         tell(DisplayChoice::size);
                     }});
    for (ui::SettingRow& row : rows_) {
        row.reset = std::function<void(ComfortSettings&)>{};  // "Defaults" leaves the window as it is
        row.window = true;
    }
    rows_[2].falls = true;
    refresh();
}

void DisplayRows::refresh() {
    const auto& all = display_.monitors();
    const platform::Monitor* here = display_.monitor();
    const bool full = display_.full_screen();
    sizes_.clear();
    render::Size automatic{};
    if (here != nullptr) {
        const render::Size shape = shape_of(setting_);
        sizes_ = full ? platform::full_screen_sizes(*here, shape) : platform::window_sizes(*here, shape);
        automatic = full ? platform::largest_of_shape(here->pixels, shape) : display_.automatic_size();
        std::erase(sizes_, automatic);  // it is the first choice already
    }
    // The texts first: the labels point into them.
    texts_.clear();
    texts_.reserve(all.size() + sizes_.size() + 4);
    monitors_.clear();
    size_choices_.clear();
    for (std::size_t i = 0; i < all.size(); ++i) {
        const std::string& text = texts_.emplace_back(monitor_label(i, all[i].name));
        monitors_.push_back({static_cast<int>(i), {text, text}});
    }
    if (monitors_.empty()) {
        monitors_.push_back({0, {"-", "-"}});
    }
    const std::string& en = texts_.emplace_back(std::format("Automatic ({} x {})", automatic.w, automatic.h));
    const std::string& de = texts_.emplace_back(std::format("Automatisch ({} x {})", automatic.w, automatic.h));
    size_choices_.push_back({0, {en, de}});
    for (std::size_t i = 0; i < sizes_.size(); ++i) {
        const std::string& text = texts_.emplace_back(std::format("{} x {}", sizes_[i].w, sizes_[i].h));
        size_choices_.push_back({static_cast<int>(i) + 1, {text, text}});
    }
    rows_[1].choices = monitors_;
    ui::SettingRow& size = rows_[2];
    size.choices = size_choices_;
    const render::Size now = display_.window_size();
    const std::string& own = texts_.emplace_back(std::format("{} x {}", now.w, now.h));
    size.other = !full && display_.maximized() ? ui::Bilingual{"Maximized", "Maximiert"} : ui::Bilingual{own, own};
}

int DisplayRows::size_index() const {
    const bool full = display_.full_screen();
    const render::Size now = full ? display_.resolution() : display_.window_size();
    if (full ? now == render::Size{} : display_.automatic_window()) {
        return 0;
    }
    const auto at = std::ranges::find(sizes_, now);
    if (at == sizes_.end() || (!full && display_.maximized())) {
        return kOwnSize;
    }
    return static_cast<int>(at - sizes_.begin()) + 1;
}

void DisplayRows::choose_size(int index) {
    const render::Size size = index >= 1 && static_cast<std::size_t>(index) <= sizes_.size()
                                  ? sizes_[static_cast<std::size_t>(index) - 1]
                                  : render::Size{};
    if (display_.full_screen()) {
        display_.choose_resolution(size);
    } else {
        display_.choose_window_size(size);
    }
}

void DisplayRows::choose_widescreen(Widescreen setting) {
    setting_ = setting;
    display_.set_base_size(base_size_of(setting));
    if (display_.choose_shape(shape_of(setting)) && chosen_) {
        chosen_(DisplayChoice::size);
    }
}

void DisplayRows::refresh(std::vector<ui::SettingRow>& page) {
    refresh();
    for (ui::SettingRow& shown : page) {
        const auto own = std::ranges::find(rows_, shown.key, &ui::SettingRow::key);
        if (own != rows_.end()) {
            shown.choices = own->choices;
            shown.other = own->other;
        }
    }
}

}  // namespace openmoo2::app
