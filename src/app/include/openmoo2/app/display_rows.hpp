// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The settings of the window (#536, docs/design/display.md): full screen or window, the monitor, the resolution or
// window size. A block of its own with its rows, texts, notes and logic; the page Graphics shows it.
// The rows act at once on platform::DisplayControl; what they set is remembered with the window, and in the
// configuration file where that names a value (display_store.hpp, display_change).
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/display_store.hpp"
#include "openmoo2/platform/display_control.hpp"
#include "openmoo2/ui/settings_rows.hpp"

namespace openmoo2::app {

// The three rows of the window, and nothing else.
class DisplayRows {
public:
    using Chosen = std::function<void(DisplayChoice)>;
    // `start_is_set`: the command line decides over every start; the page then says so. `chosen` is told of every
    // choice after it has acted.
    explicit DisplayRows(platform::DisplayControl& display, bool start_is_set = false, Chosen chosen = {},
                         Widescreen setting = Widescreen::fill);
    DisplayRows(const DisplayRows&) = delete;
    DisplayRows& operator=(const DisplayRows&) = delete;
    DisplayRows(DisplayRows&&) = delete;
    DisplayRows& operator=(DisplayRows&&) = delete;
    ~DisplayRows() = default;

    // Shown as, Monitor, Resolution. Their choices point into this object and count until the next refresh().
    [[nodiscard]] const std::vector<ui::SettingRow>& rows() const noexcept { return rows_; }
    // Monitors and sizes as they are now: F11, a dragged window or a new monitor change them while the page is open.
    void refresh();
    // Puts the choices of today into a page's copies of these rows.
    void refresh(std::vector<ui::SettingRow>& page);
    // The setting Widescreen: while it keeps a shape, Resolution offers only sizes of that one (#2934).
    void set_widescreen(Widescreen setting) noexcept { setting_ = setting; }
    // A click on it also gives the window or the resolution that shape.
    void choose_widescreen(Widescreen setting);
    // What to say about a row in place of its explanation; nothing for rows of others.
    [[nodiscard]] std::optional<ui::Bilingual> note(const ui::SettingRow& row) const;

private:
    [[nodiscard]] int size_index() const;
    void choose_size(int index);

    platform::DisplayControl& display_;
    bool start_is_set_;
    Chosen chosen_;
    Widescreen setting_;
    std::vector<ui::SettingRow> rows_;
    std::vector<render::Size> sizes_;  // the choices after "automatic"
    std::vector<std::string> texts_;   // what the labels point to
    std::vector<ui::SettingChoice> monitors_;
    std::vector<ui::SettingChoice> size_choices_;
};

// The name of a monitor for the page: its place in the list, then its name as far as the game's letters and the room
// go.
[[nodiscard]] std::string monitor_label(std::size_t index, const std::string& name);

}  // namespace openmoo2::app
