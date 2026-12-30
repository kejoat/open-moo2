// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The information screen of the galaxy map's INFO button (issue #237), read-only, Classic presentation
// (docs/re/info-screen.md): the income chart at the left and one of five pages at the right: the history graph, the
// technology lists, the race statistics, the turn's messages and the reference texts. Every text and picture comes
// from the player's own data.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/info_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/info_own_pages.hpp"
#include "openmoo2/ui/report_screen.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/wide_info.hpp"

namespace openmoo2::ui {

// The pages of the information screen: the five of the original, whose numbers a save keeps, and two of the Remake.
enum class InfoPage : std::uint8_t { history, technology, races, summary, reference, over_time, game_wars };
inline constexpr std::size_t kAllInfoPages = 7;
[[nodiscard]] constexpr bool is_own_page(InfoPage page) noexcept {
    return page == InfoPage::over_time || page == InfoPage::game_wars;
}

// The menu: five places, each with one page or two; a click on the lit place turns to its other page.
struct InfoMenuPlace {
    InfoPage first = InfoPage::history;
    std::optional<InfoPage> second{};
    [[nodiscard]] constexpr bool has(InfoPage page) const noexcept { return page == first || page == second; }
};
using InfoMenu = std::array<InfoMenuPlace, sim::kInfoPages>;
// `own`: with the pages of the Remake (#2416). `book`: the encyclopedia holds the technologies and the reference, so
// they are not here a second time (#2415); a player who has switched it off keeps them. This is the only list of what
// the menu has.
[[nodiscard]] constexpr InfoMenu info_menu(bool own, bool book = true) noexcept {
    InfoMenu menu{{{InfoPage::history, {}},
                   {InfoPage::technology, {}},
                   {InfoPage::races, {}},
                   {InfoPage::summary, {}},
                   {InfoPage::reference, {}}}};
    if (own && book) {
        menu[1] = {InfoPage::over_time, {}};
        menu[4] = {InfoPage::game_wars, {}};
    } else if (own) {
        menu[1] = {InfoPage::technology, InfoPage::over_time};
        menu[4] = {InfoPage::reference, InfoPage::game_wars};
    }
    return menu;
}
// The place of a page in the menu, whether or not the menu has it, 0..4.
[[nodiscard]] constexpr std::size_t info_place(InfoPage page) noexcept {
    return static_cast<std::size_t>(page == InfoPage::over_time   ? InfoPage::technology
                                    : page == InfoPage::game_wars ? InfoPage::reference
                                                                  : page);
}
// What a save keeps for a page: the original's page of the same place, so that every program knows it.
[[nodiscard]] constexpr InfoPage kept_page(InfoPage page) noexcept {
    return static_cast<InfoPage>(info_place(page));
}
// The page to open for a kept or wanted one: itself, or the first page of its place when the menu does not have it.
[[nodiscard]] constexpr InfoPage page_in_menu(const InfoMenu& menu, InfoPage page) noexcept {
    const InfoMenuPlace& place = menu.at(info_place(page));
    return place.has(page) ? page : place.first;
}

using InfoSprite = std::shared_ptr<const render::Sprite>;

// One entry of a paged list and where it stands.
struct InfoListEntry {
    std::string text{};
    std::size_t page = 0;
    std::int32_t y = 0;
    std::int32_t height = 0;  // of the area the pointer chooses it in
    std::size_t record = 0;   // reference: index into InfoReference::records
    int colony = -1;          // turn summary: the colony a click opens, -1 = none
};

// A row of the program's own below the messages of the turn summary, and the colony a click opens (-1 = none).
struct SummaryRow {
    std::string text{};
    int colony = -1;
};

struct InfoSummary {
    std::string heading{};  // with the stardate filled in
    std::string none{};
    std::vector<InfoListEntry> messages{};
};

struct InfoReference {
    struct Record {
        std::string title{};
        std::string text{};
    };
    struct Category {
        std::string label{};
        std::vector<InfoListEntry> entries{};  // sorted by their names
    };
    std::string categories_heading{};
    std::string topics_heading{};
    std::string category_prefix{};
    std::string topic_prefix{};
    std::vector<Category> categories{};
    std::vector<InfoListEntry> topics{};
    std::vector<Record> records{};
};
// The format of a part whose text is the program's own (SummaryPart::r_string below 0), in the letters of the game's
// fonts and the language of the game's data.
[[nodiscard]] std::string own_summary_format(const sim::SummaryPart& part, bool german);
// The texts of messages of the turn summary in the player's language. `stored`: for the message log of the save, which
// has the names of the data; without it with the own names of the player's mods, for a window.
[[nodiscard]] Expected<std::vector<std::string>, std::string> summary_texts(
    Assets& assets, std::span<const sim::SummaryMessage> messages, bool stored = false);
inline constexpr int kInfoTopicHover = 100;  // InfoState::hovered of the first topic

// Everything the information screen draws, loaded once.
struct InfoArt {
    std::optional<formats::PalettePart> palette{};                  // the screen's 256 colours
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the screen's own pointer picture
    InfoSprite background{};
    std::array<std::array<InfoSprite, 2>, kAllInfoPages> page_buttons{};  // normal, chosen
    std::array<std::array<InfoSprite, 2>, sim::kHistoryGraphs> graph_buttons{};
    std::array<InfoSprite, 2> more_button{};
    InfoSprite return_pressed{};  // INFO.LBX 2, second frame
    std::array<InfoSprite, 2> back_button{};
    std::array<InfoSprite, 2> arrows{};                    // up, down: nothing more in that direction
    std::array<InfoSprite, 2> arrow_buttons{};             // the same: there is more
    std::array<InfoSprite, sim::kInfoChartValues> bars{};  // null = not shown
    std::array<InfoSprite, sim::kInfoChartValues> legends{};
    std::shared_ptr<const render::FontSet> fonts{};
    bool german = false;        // the language of our own words
    char date_separator = '.';  // between the year and its tenth
    std::array<std::string, kAllInfoPages> titles{};
    std::string income_label{};
    std::string maintenance_label{};
    std::array<std::string, sim::kInfoChartValues> value_names{};
    std::string net_income{};  // with the number filled in
    std::string eliminated{};
    std::string no_contact{};
    std::vector<std::vector<std::string>> traits{};  // per statistics empire: its lines
    ReportArt technology{};                          // the lists of the technology page
    InfoSummary summary{};
    InfoReference reference{};
    std::size_t body_font = 4;  // of the long texts: smaller in German and French
};

[[nodiscard]] Expected<std::shared_ptr<const InfoArt>, std::string> load_info_art(
    Assets& assets, const sim::InfoView& view, std::span<const SummaryRow> own_rows = {});

// How the traits of a race stand on its card, which is `higher` than the original's by so much. The original writes
// them one below the other, and what is below the card's edge is lost. `all` (fix.ui.race_traits_all): when they do not
// fit, the lines stand closer, and when that is not enough, in the small letters. A race has 14 lines at most: its
// government and what 10 picks, 10 more from bad traits and the 4 of a mutation can buy (data/rules, race.rules).
struct RaceTraitPlaces {
    std::size_t font = 2;
    std::int32_t pitch = 1;  // from one line to the next
};
[[nodiscard]] RaceTraitPlaces race_trait_places(const render::FontSet& fonts, std::size_t count, std::int32_t higher,
                                                bool all);

// Where the bars of the maintenance stand (left edge; nothing where no bar is drawn, and for the income). The original
// centres them by the bars that are not 0, less the income; `remake`: by the bars that are drawn, so that none is lost
// when the income is 0 (#2297).
[[nodiscard]] std::array<std::optional<std::int32_t>, sim::kInfoChartValues> maintenance_bar_places(
    const sim::InfoChart& chart, bool remake);

// Dots between the white shape of an empire's sign on the history page and its name or the end of its curve (#2514);
// the one beside the shape is its black rim.
inline constexpr std::int32_t kSignRoom = 3;
// Where the sign of empire `k` stands at the end of its curve when no other is in its way: four empires share the
// columns behind the end, fewer where the page ends. `end`: the place of the first column, `right`: the last column a
// sign's middle may have.
[[nodiscard]] render::Point history_sign_place(render::Point end, std::size_t k, std::int32_t right) noexcept;
// Curves that end together: a spot of its own for each empire's sign. `ends`: `end` of each empire; `top` and `bottom`
// are the rows of the graph.
[[nodiscard]] std::vector<render::Point> history_sign_places(std::span<const render::Point> ends, std::int32_t top,
                                                             std::int32_t bottom, std::int32_t right);

// The Remake's income line of the chart's legend (#1890), places from the line's left edge: the amount in the column
// of the percentages, the word centred like the names below, further right only when the amount needs the room.
struct IncomeLine {
    std::string amount{};  // with the unit of `suffix`, the number right behind the padding a percentage has
    std::string word{};
    std::int32_t hspace = 0;  // pixels between the letters; 0 = the font's own
    std::int32_t word_middle = 0;
};
inline constexpr std::int32_t kIncomeAmountAt = 27;  // where the percentages start
inline constexpr std::int32_t kIncomeLineEnd = 155;  // the last column of a legend line's inside
// `suffix` is what the language writes behind the number (the unit and the word). Nothing is cut: a line that is too
// long stands closer, then shortens the number to thousands, then leaves the unit away.
[[nodiscard]] IncomeLine income_line(const render::FontSet& fonts, std::int32_t income, std::string_view suffix,
                                     char separator);

// What changes while the screen is open: page, graphs, list positions.
struct InfoState {
    InfoPage page = InfoPage::reference;
    std::array<bool, sim::kHistoryGraphs> graphs{true, true, true, true};
    std::size_t race_page = 0;      // of the race statistics
    bool all_traits = false;        // fix.ui.race_traits_all: closer lines, then smaller letters, when a card is full
    bool income_in_column = false;  // Remake (#1890, #2297): the income line in the column, the bars by those drawn
    int lit = -1;                   // history: the graph empire whose curve is lit, -1 = all alike (more than 8 only)
    int pointed = -1;               // the one whose name is under the pointer, where a click lights it
    ReportState technology{};
    std::size_t summary_page = 0;
    // The chosen message of each shown page, -1 = none; the list opens with its first message chosen.
    std::vector<int> chosen_messages{0};
    // Reference: the main page when both are -1, else the open category or topic.
    int category = -1;
    int topic = -1;
    int hovered = -1;  // main page: the category under the pointer, or kInfoTopicHover + the topic
    std::size_t category_page = 0;
    std::size_t chosen_entry = 0;  // of the open category
    // The Remake's own pages (#2416); null = they are not in the menu (Classic).
    std::shared_ptr<const OwnPages> own{};
    std::optional<std::size_t> looked_turn{};  // the turn whose values the curves show, a place in OwnPages::turns
    // A canvas larger than 640x480: where the parts stand, and the frame in that size. The places of the technology
    // lists are in `technology`.
    InfoPlaces places{};
    std::shared_ptr<const render::Sprite> wide_background{};
};
// What the screen opens with: the page and the graphs of the save. The history page never opens without a graph: with
// none switched on all four go on (verified 2026-12-19, also when the player turns to the page).
[[nodiscard]] InfoState initial_info_state(const sim::InfoView& view);

void draw_info(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state);

// The information screen; the app keeps page and graph choice.
class InfoScreen final : public Screen {
public:
    InfoScreen(sim::InfoView view, std::shared_ptr<const InfoArt> art);

    // The player record keeps the graphs (told after every click on a graph button) and the page (told when the screen
    // closes), as in the original.
    struct Keep {
        // `clicked`: by the player; else the screen has switched them on, because the page never opens without one.
        std::function<void(const std::array<bool, sim::kHistoryGraphs>& graphs, bool clicked)> graphs{};
        std::function<void(InfoPage page)> page{};
    };
    void set_keep(Keep keep);

    // A click on a message about one of the viewer's colonies (the app pushes the colony screen).
    using ColonyHandler = std::function<Transition(int colony)>;
    void set_all_traits(bool on) noexcept { state_.all_traits = on; }
    // Remake: the income line stands like the lines below it (#1890) and no bar is lost with an income of 0 (#2297);
    // Classic keeps the original's chart.
    void set_income_in_column() noexcept { state_.income_in_column = true; }
    // Remake: the two own pages come into the menu, and the page the screen opens on is looked up in it again.
    void set_own_pages(std::shared_ptr<const OwnPages> own);
    // Whether the encyclopedia is on now: the settings can open over this screen, so it is asked at every look (#2487).
    void set_book(std::function<bool()> on) { book_ = std::move(on); }
    // Remake (#2480): CODEX beside RETURN, while the encyclopedia is on. `explain`: a right click on it.
    struct Codex {
        std::function<Transition()> open{};
        std::function<Transition()> explain{};
    };
    void set_codex(Codex codex);
    [[nodiscard]] bool codex_at(render::Point at) const noexcept;
    void set_colony_handler(ColonyHandler handler) { colony_handler_ = std::move(handler); }

    [[nodiscard]] std::string_view name() const noexcept override { return "info"; }
    [[nodiscard]] ScreenHelp help() const override;
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kInfoLargest; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override { return original_letters(key, ""); }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] bool has_field_at(render::Point at) const override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    Transition tick() override;
    // Three areas: the five pages, what the page lists (if anything), the buttons below with RETURN.
    [[nodiscard]] MarkFields mark_fields() const override;
    bool walk_mark(MarkStep step) override;
    void draw(Surface& surface) override;

    [[nodiscard]] const InfoState& state() const noexcept { return state_; }
    [[nodiscard]] const InfoArt& art() const noexcept { return *art_; }

protected:
    void canvas_changed() override;

private:
    // Input: clicks, hover, wheel, leaving and turning pages.
    Transition click(render::Point at);
    void hover(render::Point at);
    void scroll(bool up);
    Transition leave();
    void turn_to(InfoPage page);
    void look_at_book();
    void press_plates(const render::Sprite& frame);
    void make_frame();                      // the picture in the canvas's size, with CODEX or without
    void look_at_turn(std::int32_t steps);  // from the turn that is shown, or from now
    void turn_race_page(int step);
    void light(int empire);
    void add_list(MarkFields& out) const;  // the places of what the page lists

    sim::InfoView view_;
    std::shared_ptr<const InfoArt> art_;
    InfoState state_{};
    ColonyHandler colony_handler_{};
    Keep keep_{};
    std::function<bool()> book_{};
    Codex codex_{};
    // RETURN and CODEX held down (null: RETURN as in the data, CODEX without a picture).
    InfoSprite return_look_{};
    render::Point return_look_at_{};
    InfoSprite codex_look_{};
    int pulse_ = 0;
    PassClock pulse_clock_{
        PassClock::kHalfTimerPasses};  // the colour of the chosen entry: a step every two timer ticks
};

}  // namespace openmoo2::ui
