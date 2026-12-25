// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The row "Picture size" of the page Graphics (#454, docs/design/tall-screens.md "Step 10"): automatic, or one of the
// whole-number steps that make sense in the window as it is now. The value is ComfortSettings::picture_size.
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/settings_rows.hpp"

namespace openmoo2::app {

class PictureRow {
public:
    // `area`: what the picture is laid out for, in pixels: the window, or the resolution chosen for full screen.
    explicit PictureRow(std::function<render::Size()> area);
    PictureRow(const PictureRow&) = delete;
    PictureRow& operator=(const PictureRow&) = delete;
    PictureRow(PictureRow&&) = delete;
    PictureRow& operator=(PictureRow&&) = delete;
    ~PictureRow() = default;

    // Its choices point into this object and count until the next refresh().
    [[nodiscard]] const ui::SettingRow& row() const noexcept { return row_; }
    // The steps of the window as it is now: it may be dragged, or the resolution changed, while the page is open.
    void refresh(const ComfortSettings& values);
    // Puts them into a page's copy of the row.
    void refresh(std::vector<ui::SettingRow>& page, const ComfortSettings& values);
    // Said in place of the explanation when the window has no room for the chosen step; nothing for rows of others.
    [[nodiscard]] std::optional<ui::Bilingual> note(const ui::SettingRow& row) const;

private:
    struct Text {
        std::string en{};
        std::string de{};
        [[nodiscard]] ui::Bilingual both() const noexcept { return {en, de}; }
    };

    std::function<render::Size()> area_;
    ui::SettingRow row_{};
    std::vector<Text> texts_{};  // what the labels point to
    std::vector<ui::SettingChoice> choices_{};
    std::optional<Text> note_{};
};

// Why the row is dimmed: the steps belong to one way of using the window. Nothing for rows of others.
[[nodiscard]] std::optional<ui::Bilingual> picture_size_lock(const ComfortSettings& values, const ui::SettingRow& row);

}  // namespace openmoo2::app
