// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The window "find by name" (#298, docs/design/find-and-notes.md), in the look of the original's dialogs: an input line
// and the list of what matches. It knows neither the game nor the player: the app hands in only what the player knows.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/message_log.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

inline constexpr MetalPanel kFindPanel{{62, 22}, {236, 58}};
inline constexpr std::size_t kFindRowsVisible = 15;  // below the input line and the space under it
inline constexpr std::size_t kFindNameMax = 40;

// Remake: find a star, colony, fleet or leader by name (#298).
enum class FindKind : std::uint8_t { star, colony, fleet, leader };
inline constexpr std::size_t kFindKindCount = 4;
[[nodiscard]] std::string_view find_kind_word(FindKind kind, Language language) noexcept;

struct FindEntry {
    FindKind kind = FindKind::star;
    std::string name{};                   // UTF-8, what is searched
    std::string detail{};                 // where it is; searched too
    EventPlace place = EventPlace::none;  // where a click goes; none for a leader without a post
    std::int32_t number = 0;
    std::string also{};  // another spelling of the name that is searched, not shown (#1051)
    friend bool operator==(const FindEntry&, const FindEntry&) = default;
};

// The numbers of the entries that match `query`: names that begin with it first, then by kind and name. An empty query
// gives all.
[[nodiscard]] std::vector<std::size_t> find_matches(const std::vector<FindEntry>& entries, std::string_view query);

[[nodiscard]] render::Rect find_row_rect(std::size_t visible_row) noexcept;
[[nodiscard]] render::Rect find_scroll_rect() noexcept;
[[nodiscard]] render::Rect find_close_rect() noexcept;

// The find window.
class FindScreen final : public Screen {
public:
    // What a click or Enter on an entry does; a screen it pushes takes the window's place, else the window closes.
    using Pick = std::function<Transition(const FindEntry&)>;
    FindScreen(std::shared_ptr<const MetalArt> art, std::vector<FindEntry> entries, Language language,
               std::string title, Pick pick);

    [[nodiscard]] std::string_view name() const noexcept override { return "find"; }
    [[nodiscard]] bool takes_text() const noexcept override { return true; }
    [[nodiscard]] bool takes_umlauts() const noexcept override { return true; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    // A row or line counts where the button is let go (docs/re/input-fields.md): the whole screen is one field.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    void draw(Surface& surface) override;

    [[nodiscard]] const std::string& query() const noexcept { return query_; }
    [[nodiscard]] const std::vector<std::size_t>& shown() const noexcept { return shown_; }
    [[nodiscard]] const std::vector<FindEntry>& entries() const noexcept { return entries_; }
    [[nodiscard]] std::size_t focus() const noexcept { return focus_; }

private:
    void refilter();
    Transition choose(std::size_t row);
    Transition key(const InputEvent& event);
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;

    std::shared_ptr<const MetalArt> art_;
    std::vector<FindEntry> entries_;
    LiveLanguage language_;
    std::string title_;
    Pick pick_;
    std::string query_{};
    std::vector<std::size_t> shown_{};
    std::size_t focus_ = 0;
    ListScroller scroller_;
    ButtonRow buttons_;
};

}  // namespace openmoo2::ui
