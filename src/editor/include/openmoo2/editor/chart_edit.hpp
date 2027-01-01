// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What can be done on the chart of a campaign (#1948), as commands for the document: each function gives one step to
// undo and changes nothing itself. A new station can be played at once: it has words, and what stood behind it before
// stands behind it again. Parts written by hand stay as they are.
#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/editor/chart.hpp"
#include "openmoo2/editor/document.hpp"

namespace openmoo2::editor {

struct ChartChange {
    std::vector<Command> commands{};
    std::string chosen{};  // the station to look at afterwards
    // The texts (file and name) that get other words by it: those of the program that nobody has touched.
    std::set<std::pair<std::string, std::string>> words{};
};
using ChartResult = Expected<ChartChange, Words>;  // the error: why it is not possible

inline constexpr std::size_t kFewestAnswers = 2, kMostAnswers = 6;

// The document as it is, with its chart.
class ChartEdit {
public:
    ChartEdit(const Document& document, const Chart& chart) : document_(document), chart_(chart) {}

    // Whether the file with the texts of the main language is there: nothing new can be made without it.
    [[nodiscard]] bool has_words() const;

    // ---- ways ----
    // The way leads to this station from now on; "" = to none (a map that is lost is tried again).
    [[nodiscard]] ChartResult lead(const WayRef& way, std::string_view to) const;

    // ---- stations ----
    // Which way gets a new station when `station` is the chosen one: one that leads nowhere, an answer that leads where
    // another one leads, for an ending the defeat; else the main way. The error: a way must be chosen first.
    [[nodiscard]] Expected<WayRef, Words> way_for(StationKind kind, std::string_view station) const;
    // A new station inside the way: it leads on to where the way has led. `map` = a campaign whose first station is
    // the new map; before the end of a defeat it is the defeat of the map that leads there. An ending ends the way.
    [[nodiscard]] ChartResult add(StationKind kind, const WayRef& way, std::optional<Cell> cell = std::nullopt,
                                  const Document* map = nullptr) const;
    // The same before an ending: every way that leads to it leads to the new station first.
    [[nodiscard]] ChartResult add_before(StationKind kind, std::string_view station,
                                         const Document* map = nullptr) const;
    // Its ways are joined: what led to it leads to where its main way leads, for a map that comes after a defeat to
    // where its own defeat leads. Where that would join a victory and a defeat, the way stays open.
    [[nodiscard]] ChartResult remove(std::string_view station) const;
    // To another place; a station that stands there takes the old one.
    [[nodiscard]] ChartResult move(std::string_view station, Cell cell) const;
    [[nodiscard]] ChartResult arrange() const;

    // ---- inside a station ----
    [[nodiscard]] ChartResult add_answer(std::string_view station) const;
    [[nodiscard]] ChartResult remove_answer(std::string_view station, std::size_t number) const;
    [[nodiscard]] ChartResult add_page(std::string_view station) const;
    [[nodiscard]] ChartResult remove_page(std::string_view station, std::size_t number) const;
    [[nodiscard]] ChartResult set_victory(std::string_view station, bool victory) const;
    // Whether the player may stay on a map he has won (#2444): `station` = one map, "" = every map that says nothing
    // itself. What is as it would be anyway does not stand in the file.
    [[nodiscard]] ChartResult set_play_on(std::string_view station, bool allowed) const;
    // Whether money, technologies and leaders come along into the map (#2488): all of them, or nothing. Limits are
    // written by hand; they go when it is switched off.
    // `limits`: a "bring" whose money, technologies and leaders come back; null = without limits.
    [[nodiscard]] ChartResult set_bring(std::string_view station, bool all, const JsonValue* limits = nullptr) const;
    // `ships` = what "ships" says when it is switched on; none = all that fit.
    [[nodiscard]] ChartResult toggle_fleet(std::string_view station, bool designs,
                                           const JsonValue* ships = nullptr) const;
    // What the map says about ships now; none without them.
    [[nodiscard]] const JsonValue* ships_of(std::string_view station) const;
    [[nodiscard]] ChartResult toggle_leader(std::string_view station, int leader) const;
    // What the page after a map and the card judge and say (#2929, chart_awards.cpp). 0 turns or points = none.
    [[nodiscard]] ChartResult set_medal(std::string_view station, bool gold, int turns) const;
    [[nodiscard]] ChartResult set_points(std::string_view station, int points) const;
    [[nodiscard]] ChartResult toggle_ranks() const;
    [[nodiscard]] ChartResult toggle_line(std::string_view station) const;
    // A title of its own for a station that shares its text with the campaign or with another station; with it the
    // place of the text. No commands = it has one.
    struct OwnTitle {
        std::vector<Command> commands{};
        Path at{};
    };
    [[nodiscard]] OwnTitle own_title(std::string_view station) const;

private:
    [[nodiscard]] bool german() const;
    [[nodiscard]] std::string words_file() const;
    [[nodiscard]] std::string free_text(const std::string& name) const;
    void put_text(std::vector<Command>& out, const std::string& name, std::string_view words) const;
    void put_cells(std::vector<Command>& out, const std::vector<Cell>& cells) const;
    void turn(std::vector<Command>& out, const WayRef& way, std::string_view to) const;
    // A victory and a defeat never lead into each other, whatever is put between them or taken out (#1948). What lies
    // before a way, or behind a station, with scenes and choices between them at most: a map that was won or lost, a
    // good or a bad ending; `other` = the start, another result, a map that comes, a way that leads nowhere yet.
    struct Sides {
        bool good = false, bad = false, other = false;
        [[nodiscard]] bool only_good() const noexcept { return good && !bad && !other; }
        [[nodiscard]] bool only_bad() const noexcept { return bad && !good && !other; }
    };
    [[nodiscard]] Sides comes_from(const WayRef& way) const;
    [[nodiscard]] Sides goes_to(std::string_view station) const;
    // Whether a way behind these may lead to the station.
    [[nodiscard]] bool fits(const Sides& from, std::string_view to) const;
    // Where a way that leads to `gone` leads without it; "" = nowhere, and the chart says so.
    [[nodiscard]] std::string without(const WayRef& way, const ChartStation& gone) const;
    // Whether a way to `gone` that has no other target stays in the file without one: what is left beside it would lead
    // a victory to defeats alone, or a defeat to victories alone, and nothing would say so (#2074).
    [[nodiscard]] bool stays_open(const WayRef& way, const ChartStation& gone) const;
    void erase_texts(std::vector<Command>& out, const JsonValue& gone, const Path& at) const;
    // The place of a new station inside the way; `cells` = the places of all others after that.
    [[nodiscard]] Cell room_for(const WayRef& way, std::string_view target, std::vector<Cell>& cells) const;
    // Moves a station one column on, with those behind it on its line and whatever stands in the way.
    void push(std::string_view station, std::vector<Cell>& cells) const;
    [[nodiscard]] std::optional<Words> hidden_way_to(std::string_view station) const;
    [[nodiscard]] ChartResult add_at(StationKind kind, const std::vector<WayRef>& ways, const std::string& target,
                                     Cell cell, std::vector<Cell> cells, const Document* map) const;

    const Document& document_;
    const Chart& chart_;
};

// The words the program gives a text that nobody has written.
[[nodiscard]] Words own_station_title(const Chart& chart, StationKind kind);
[[nodiscard]] Words own_page(StationKind kind, bool victory);
[[nodiscard]] Words own_question();
[[nodiscard]] Words own_answer(std::size_t number);

}  // namespace openmoo2::editor
