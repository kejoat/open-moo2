// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/picture_row.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <string_view>
#include <utility>

#include "openmoo2/render/scaling.hpp"

namespace openmoo2::app {
namespace {

constexpr std::string_view kKey = "picture_size";

// The rows of a page step through rising numbers. So the largest step comes first: every click makes the picture a
// little smaller, and after the smallest comes automatic (0) again.
int number_of(int step) {
    return step == 0 ? 0 : kPictureSizeMax + 1 - step;
}
int step_of(int number) {
    return number == 0 ? 0 : kPictureSizeMax + 1 - number;
}

// The automatic size of this window (step 0) or the one of a step.
render::Presentation picture_in(render::Size area, int step, bool fill) {
    return render::compute_presentation(area, {.mode = render::AspectMode::wide, .zoom = step, .fill = fill});
}

// 40 = "4x", 15 = "1.5x" or "1,5x".
std::string times(std::int32_t tenths, char point) {
    return tenths % 10 == 0 ? std::format("{}x", tenths / 10) : std::format("{}{}{}x", tenths / 10, point, tenths % 10);
}

}  // namespace

PictureRow::PictureRow(std::function<render::Size()> area) : area_(std::move(area)) {
    row_ = {
        kKey,
        ui::SettingKind::choice,
        {"Picture size", "Bildgröße"},
        {"For the galaxy map, battles and long lists: smaller = you see more of them, with smaller letters. All other "
         "screens always fill the window.",
         "Für Sternenkarte, Kämpfe und lange Listen: Kleiner = du siehst mehr davon, mit kleinerer Schrift. Alle "
         "anderen Bildschirme füllen immer das Fenster."},
        [](const ComfortSettings& v) { return number_of(v.picture_size); },
        [](ComfortSettings& v, int number) { v.picture_size = std::clamp(step_of(number), 0, kPictureSizeMax); }};
    row_.falls = true;
    refresh({});
}

void PictureRow::refresh(const ComfortSettings& values) {
    const render::Size area = area_ ? area_() : render::kClassicSize;
    const bool fill = values.widescreen == Widescreen::fill;
    const render::Presentation automatic = picture_in(area, 0, fill);
    const render::PictureSteps steps = render::picture_steps(area);
    texts_.clear();
    choices_.clear();
    texts_.reserve(static_cast<std::size_t>(steps.largest - steps.smallest) + 3);  // the labels point into them
    const std::int32_t tenths = render::scale_in_tenths(automatic);
    texts_.push_back({"Automatic (" + times(tenths, '.') + ")", "Automatisch (" + times(tenths, ',') + ")"});
    choices_.push_back({0, texts_.back().both()});
    for (std::int32_t step = std::min(steps.largest, kPictureSizeMax); step >= std::max(steps.smallest, 1); --step) {
        if (step != automatic.scale) {  // that one is there already
            const std::string label = times(step * 10, '.');
            texts_.push_back({label, label});
            choices_.push_back({number_of(step), texts_.back().both()});
        }
    }
    row_.choices = choices_;
    row_.other.reset();
    note_.reset();
    const int chosen = values.picture_size;
    if (std::ranges::find(choices_, number_of(chosen), &ui::SettingChoice::value) != choices_.end()) {
        if (choices_.size() == 1) {                              // a click does nothing: say why
            const std::int32_t smaller = (tenths + 9) / 10 - 1;  // the next whole step below the automatic size
            const std::string label = times(smaller * 10, '.');
            note_ =
                smaller < 1
                    ? Text{"This window is too small for another size.",
                           "Dieses Fenster ist zu klein für eine andere Größe."}
                    : Text{std::format("No smaller size in this window: {} would be too small to read.", label),
                           std::format("Keine kleinere Größe in diesem Fenster: {} wäre zu klein zum Lesen.", label)};
        }
        return;
    }
    // Chosen in another window, or by hand in the file.
    const std::string label = times(chosen * 10, '.');
    texts_.push_back({label, label});
    row_.other = texts_.back().both();
    const render::Presentation shown = picture_in(area, chosen, fill);
    if (shown.scale == chosen) {
        return;  // the automatic size of this window
    }
    const bool fits = area.w >= render::kClassicSize.w * chosen && area.h >= render::kClassicSize.h * chosen;
    const std::string instead = shown.chosen ? times(shown.scale * 10, '.') : std::string{};
    if (!fits) {
        note_ = Text{std::format("{} does not fit into this window: it shows the automatic size.", label),
                     std::format("{} passt nicht in dieses Fenster: Es zeigt die automatische Größe.", label)};
    } else {
        note_ = Text{std::format("{} would be too small to read in this window: it shows {}.", label,
                                 instead.empty() ? "the automatic size" : instead),
                     std::format("{} wäre in diesem Fenster zu klein zum Lesen: Es zeigt {}.", label,
                                 instead.empty() ? "die automatische Größe" : instead)};
    }
}

void PictureRow::refresh(std::vector<ui::SettingRow>& page, const ComfortSettings& values) {
    refresh(values);
    const auto shown = std::ranges::find(page, kKey, &ui::SettingRow::key);
    if (shown != page.end()) {
        shown->choices = row_.choices;
        shown->other = row_.other;
    }
}

std::optional<ui::Bilingual> PictureRow::note(const ui::SettingRow& row) const {
    return note_ && row.key == kKey ? std::optional{note_->both()} : std::nullopt;
}

std::optional<ui::Bilingual> picture_size_lock(const ComfortSettings& values, const ui::SettingRow& row) {
    if (row.key != kKey || values.widescreen != Widescreen::off) {
        return std::nullopt;
    }
    return ui::Bilingual{"Not when Widescreen is off: the picture then always has the size of the original's.",
                         "Nicht, wenn Breitbild aus ist: Das Bild hat dann immer die Größe des Originals."};
}

}  // namespace openmoo2::app
