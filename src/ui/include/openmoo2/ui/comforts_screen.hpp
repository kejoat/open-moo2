// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The second page of the settings (#234, docs/design/comfort-features.md): the switches of the comforts and of the
// overlays that have no row on the first page. The rows come from the tables in core (kComfortFlags,
// kMoreOverlayFlags), so a new switch needs no change here.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// One row: a heading (no value), a switch or the number of auto-save files.
struct ComfortRow {
    enum class Kind : std::uint8_t { heading, comfort, overlay, autosave_slots };
    Kind kind = Kind::heading;
    std::size_t index = 0;  // into the table of the kind
};
[[nodiscard]] std::vector<ComfortRow> comfort_rows();
[[nodiscard]] std::string_view comfort_row_label(const ComfortRow& row, Language language) noexcept;
[[nodiscard]] std::string_view comfort_row_help(const ComfortRow& row, Language language) noexcept;
// Switches the row on (+1) or off (-1), or steps the number; false when nothing changed.
bool comfort_row_step(ComfortSettings& values, const ComfortRow& row, int direction) noexcept;
// What a click or Enter does: switches, or the next number (back to 1 after the last).
void comfort_row_toggle(ComfortSettings& values, const ComfortRow& row) noexcept;

class ComfortsScreen final : public Screen {
public:
    using Changed = std::function<void(const ComfortSettings& values)>;
    ComfortsScreen(std::shared_ptr<const render::FontSet> fonts, ComfortSettings values, Changed changed);

    [[nodiscard]] std::string_view name() const noexcept override { return "comforts"; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;

    [[nodiscard]] const ComfortSettings& values() const noexcept { return values_; }
    // The selected row, rows().size() = the Back button.
    [[nodiscard]] std::size_t selected() const noexcept { return selected_; }
    [[nodiscard]] const std::vector<ComfortRow>& rows() const noexcept { return rows_; }
    // The band of a row; the index rows().size() is the Back button.
    [[nodiscard]] render::Rect row_rect(std::size_t index) const noexcept;

private:
    void select_next(int direction) noexcept;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;

    std::shared_ptr<const render::FontSet> fonts_;
    ComfortSettings values_;
    Changed changed_;
    std::vector<ComfortRow> rows_;
    std::size_t selected_ = 0;
};

}  // namespace openmoo2::ui
