// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The pages of the encyclopedia (#305, docs/design/encyclopedia.md). A plain model: the app fills it at run time from
// the player's own data (names, texts, pictures) and the rule tables of the running game (numbers). Texts are in the
// codes of the game's fonts, `key` is UTF-8 for searching and sorting.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/book_hide.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"

namespace openmoo2::ui {

// The encyclopedia book: areas, pages with facts and links.
enum class BookArea : std::uint8_t { technologies, buildings, ship_parts, planets, races, abilities, how_to, rules };
inline constexpr std::size_t kBookAreaCount = 8;
[[nodiscard]] std::string_view book_area_word(BookArea area, Language language) noexcept;
// The areas whose pages stand in the order of their names; the others keep the order of the data.
[[nodiscard]] bool book_area_sorted(BookArea area) noexcept;

// How the empire of whoever reads stands to the technology of a page (#2418).
enum class BookState : std::uint8_t {
    general,    // no technology, or nobody whose empire counts
    have,       // the empire has it, from wherever
    reachable,  // it does not, but its field is open or was passed
    future,     // its field cannot be researched yet
};
[[nodiscard]] constexpr bool book_hidden(BookState state, BookHide hide) noexcept {
    return (hide == BookHide::unknown && (state == BookState::reachable || state == BookState::future)) ||
           (hide == BookHide::future && state == BookState::future);
}

struct BookFact {
    std::string label{};
    std::string value{};
};
// A part of a page's text that leads to another page (#2816): `size` bytes from `at` on. They stand in the order of the
// text and never lie over each other.
struct BookLink {
    std::size_t page = 0;
    std::size_t at = 0;
    std::size_t size = 0;
};
// What a page has in its room besides a picture of its own: the portrait of a race (#2814), or a globe for every
// climate or size of planets (#2812).
enum class BookShows : std::uint8_t { nothing, race, climates, sizes };
struct BookPage {
    BookArea area = BookArea::technologies;
    std::string name{};  // font codes
    std::string key{};   // UTF-8, searched
    std::string text{};  // font codes, the newlines of the data
    std::vector<BookFact> facts{};
    std::vector<BookLink> links{};
    std::shared_ptr<const render::Sprite> picture{};
    std::optional<formats::PalettePart> palette{};  // the picture's own colours
    int turns = 0;                                  // the technology whose turning picture it has, 0 = none (#2471)
    std::uint16_t record = 0;                       // the help record it shows, 0 = none
    std::string id{};                               // of a page of our own, for links to it (#2816); empty = none
    std::string also{};                             // UTF-8, another spelling of the name, searched too (#1051)
    std::vector<std::string> named{};               // other names texts of the data have for it, for links (#2816)
    BookState state = BookState::general;
    BookShows shows = BookShows::nothing;
    std::size_t race = 0;              // whose portrait
    std::vector<std::string> kinds{};  // the names below the globes, font codes
    int group = -1;                    // index into Book::groups, -1 = in none (#2469)
};

struct Book {
    std::vector<BookPage> pages{};
    std::vector<std::string> groups{};  // the headings of the lists in their order, font codes
    // The pages of an area in the order the list shows them: by group, then by name where the area is sorted.
    [[nodiscard]] std::vector<std::size_t> in_area(BookArea area, BookHide hide = BookHide::nothing) const;
    // The pages whose name holds `query` (UTF-8): those that begin with it first, then by name.
    [[nodiscard]] std::vector<std::size_t> matches(std::string_view query, BookHide hide = BookHide::nothing) const;
    // The page of a help record; the first one in the order of the areas.
    [[nodiscard]] std::optional<std::size_t> page_of_record(std::uint16_t record) const noexcept;
};

}  // namespace openmoo2::ui
