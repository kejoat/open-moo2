// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The settings of the window (#536, docs/design/display.md): full screen or window, the monitor, the resolution or
// window size. A block of its own with its rows, texts, notes and logic, so that any page of the settings can show it.
// The rows act at once on platform::DisplayControl; what they set is remembered with the window, and in the
// configuration file where that names a value (display_store.hpp, keep_display_choice).
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/app/display_store.hpp"
#include "openmoo2/platform/display_control.hpp"
#include "openmoo2/ui/settings_screen.hpp"

namespace openmoo2::app {

// The three rows of the window, and nothing else.
class DisplayRows {
public:
    using Chosen = std::function<void(DisplayChoice)>;
    // `start_is_set`: the command line decides over every start; the page then says so. `chosen` is told of every
    // choice after it has acted.
    explicit DisplayRows(platform::DisplayControl& display, bool start_is_set = false, Chosen chosen = {});
    DisplayRows(const DisplayRows&) = delete;
    DisplayRows& operator=(const DisplayRows&) = delete;
    DisplayRows(DisplayRows&&) = delete;
    DisplayRows& operator=(DisplayRows&&) = delete;
    ~DisplayRows() = default;

    // Shown as, Monitor, Resolution. Their choices point into this object and count until the next refresh().
    [[nodiscard]] const std::vector<ui::SettingRow>& rows() const noexcept { return rows_; }
    // Monitors and sizes as they are now: F11, a dragged window or a new monitor change them while the page is open.
    void refresh();
    // What to say about a row in place of its explanation; nothing for rows of others.
    [[nodiscard]] std::optional<ui::Bilingual> note(const ui::SettingRow& row) const;

private:
    [[nodiscard]] int size_index() const;
    void choose_size(int index);

    platform::DisplayControl& display_;
    bool start_is_set_;
    Chosen chosen_;
    std::vector<ui::SettingRow> rows_;
    std::vector<render::Size> sizes_;  // the choices after "automatic"
    std::vector<std::string> texts_;   // what the labels point to
    std::vector<ui::SettingChoice> monitors_;
    std::vector<ui::SettingChoice> size_choices_;
};

// A page of the settings: `others` with the block at the head of the group "Display".
class PageWithDisplay {
public:
    PageWithDisplay(platform::DisplayControl& display, bool start_is_set, std::span<const ui::SettingRow> others,
                    DisplayRows::Chosen chosen = {});
    [[nodiscard]] std::span<const ui::SettingRow> rows() const noexcept { return rows_; }
    [[nodiscard]] const DisplayRows& block() const noexcept { return block_; }
    void refresh();

private:
    DisplayRows block_;
    std::vector<ui::SettingRow> rows_;
    std::size_t first_ = 0;
};

// The name of a monitor for the page: its place in the list, then its name as far as the game's letters and the room
// go.
[[nodiscard]] std::string monitor_label(std::size_t index, const std::string& name);

}  // namespace openmoo2::app
