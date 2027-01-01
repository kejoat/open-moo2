// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the page after a map and the card of a campaign judge and say (#2929), as the chart of the editor changes it:
// the turns for silver and gold, the points of an ending, the author's ranks, a line of his own.
#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <string>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/campaign/card.hpp"
#include "openmoo2/editor/chart_edit.hpp"
#include "openmoo2/editor/rule_forms.hpp"
#include "own_text.hpp"

namespace openmoo2::editor {

using namespace parts;

namespace {

ChartResult refuse(std::string_view en, std::string_view de) {
    return Unexpected<Words>{Words{std::string{en}, std::string{de}}};
}
ChartResult not_there() {
    return refuse("There is no such station.", "Diese Station gibt es nicht.");
}
ChartResult by_level() {
    return refuse("The file has a number for each difficulty here. Change it there.",
                  "In der Datei steht hier eine Zahl für jeden Schwierigkeitsgrad. Ändere sie dort.");
}

Path station_path(const ChartStation& s, std::string_view member) {
    return {std::string{kMain}, std::string{kStations}, s.node, std::string{member}};
}

// Puts a number into the object `at`, takes it out with 0, and the object with its last member.
void put_number(const Document& document, Path at, std::string_view member, int value, ChartChange& out) {
    const JsonValue* const old = document.find(at);
    const JsonValue* const had = old != nullptr ? old->find(member) : nullptr;
    if (value > 0) {
        if (old == nullptr) {
            out.commands.push_back(insert_value(std::move(at), object_of({{member, number_value(value)}})));
            return;
        }
        at.emplace_back(std::string{member});
        out.commands.push_back(had != nullptr ? set_value(std::move(at), number_value(value))
                                              : insert_value(std::move(at), number_value(value)));
    } else if (had != nullptr) {
        if (old->members.size() > 1) {
            at.emplace_back(std::string{member});
        }
        out.commands.push_back(erase_value(std::move(at)));
    }
}

// Of a number for each difficulty the one for normal: the ranks are compared after its per cent, which is 100 there.
std::int64_t points_in(const JsonValue& part) {
    const JsonValue* number = part.find("points");
    if (number != nullptr && number->is_object()) {
        number = number->find("normal");
    }
    return number != nullptr && number->is_integer() ? std::clamp<std::int64_t>(number->integer, 0, kMostAward) : 0;
}

// The most points a way through the story can bring: of ways that part only one is walked, and who loses a map has not
// reached what he had to. A way round, which the page tells as a mistake, ends where it began.
class BestWay {
public:
    BestWay(const Document& document, const Chart& chart) : document_(document), chart_(chart) {}
    std::int64_t from(const std::string& station) {
        const ChartStation* const s = chart_.find(station);
        if (s == nullptr) {
            return 0;
        }
        const auto [known, fresh] = best_.try_emplace(station, 0);
        if (!fresh) {
            return known->second;
        }
        std::int64_t must = 0, may = 0, own = 0;
        if (const JsonValue* const node = document_.find({std::string{kMain}, std::string{kStations}, s->node})) {
            own = s->kind == StationKind::ending ? points_in(*node) : 0;
            for (const JsonValue& goal : list_in(*node, "goals")) {
                (text_in(goal, "need") == "optional" ? may : must) += points_in(goal);
            }
        }
        std::int64_t behind = own + must + may;
        for (const ChartWay& way : s->ways) {
            const bool lost = way.kind == WayKind::lost;
            if (!way.to.empty()) {
                behind = std::max(behind, own + may + (lost ? 0 : must) + from(way.to));
            }
        }
        for (const std::string& to : s->more_to) {
            behind = std::max(behind, own + must + may + from(to));
        }
        best_[station] = behind;
        return behind;
    }

private:
    const Document& document_;
    const Chart& chart_;
    std::map<std::string, std::int64_t> best_{};
};

std::int64_t best_way(const Document& document, const Chart& chart) {
    BestWay ways(document, chart);
    std::int64_t out = 0;
    for (const ChartWay& start : chart.start) {
        out = std::max(out, ways.from(start.to));
    }
    return out;
}

}  // namespace

int award_number(const JsonValue* number) noexcept {
    if (number == nullptr) {
        return 0;
    }
    return number->is_integer() && number->integer >= 0 && number->integer <= kMostAward
               ? static_cast<int>(number->integer)
               : kAwardByHand;
}

OwnLines own_lines_in(const JsonValue& station, StationKind kind) {
    const JsonValue* const lines = station.find(kind == StationKind::map ? "result_lines" : "card_lines");
    if (lines == nullptr || (lines->is_array() && lines->items.empty())) {
        return OwnLines::none;
    }
    return lines->is_array() && lines->items.size() == 1 && only(lines->items.front(), {"text"}) ? OwnLines::one
                                                                                                 : OwnLines::by_hand;
}

ChartResult ChartEdit::set_medal(std::string_view station, bool gold, int turns) const {
    const ChartStation* const s = chart_.find(station);
    if (s == nullptr || s->kind != StationKind::map) {
        return not_there();
    }
    if ((gold ? s->gold_turns : s->silver_turns) == kAwardByHand) {
        return by_level();
    }
    ChartChange out{.chosen = s->id};
    put_number(document_, station_path(*s, "medals"), gold ? "gold_turns" : "silver_turns",
               std::clamp(turns, 0, kMostAward), out);
    return out;
}

ChartResult ChartEdit::set_points(std::string_view station, int points) const {
    const ChartStation* const s = chart_.find(station);
    if (s == nullptr || s->kind != StationKind::ending) {
        return not_there();
    }
    if (s->points == kAwardByHand) {
        return by_level();
    }
    ChartChange out{.chosen = s->id};
    Path at = station_path(*s, "points");
    const bool had = document_.find(at) != nullptr;
    if (points <= 0) {
        if (had) {
            out.commands.push_back(erase_value(std::move(at)));
        }
        return out;
    }
    JsonValue value = number_value(std::min(points, kMostAward));
    out.commands.push_back(had ? set_value(std::move(at), std::move(value))
                               : insert_value(std::move(at), std::move(value)));
    return out;
}

ChartResult ChartEdit::toggle_ranks() const {
    ChartChange out;
    Path at{std::string{kMain}, std::string{"ranks"}};
    if (const JsonValue* const old = document_.find(at); old != nullptr) {
        erase_texts(out.commands, *old, at);
        out.commands.push_back(erase_value(std::move(at)));
        return out;
    }
    if (words_file().empty()) {
        return refuse("The texts of this campaign are missing.", "Die Texte dieser Kampagne fehlen.");
    }
    constexpr std::int64_t kWithoutPoints = 400;
    const std::int64_t best = best_way(document_, chart_);
    const std::int64_t whole = best > 0 ? best : kWithoutPoints;
    constexpr std::array<Said, campaign::kMostRanks> kNames{{{"Cadet", "Kadett"},
                                                             {"Lieutenant", "Leutnant"},
                                                             {"Captain", "Kapitän"},
                                                             {"Commodore", "Kommodore"},
                                                             {"Admiral", "Admiral"}}};
    std::vector<JsonValue> list;
    std::int64_t last = -1;
    for (std::size_t i = 0; i < kNames.size(); ++i) {
        const std::string name = free_text(std::format("rank.{}", i + 1));
        put_text(out.commands, name, german() ? kNames.at(i).de : kNames.at(i).en);
        last = std::max(last + 1, whole * campaign::kRankShares.at(i) / 100);
        list.push_back(object_of({{"points", number_value(last)}, {"name", text_value(name)}}));
    }
    constexpr std::size_t kBehindStart = 4;
    out.commands.push_back(insert_value(std::move(at), list_of(std::move(list)), kBehindStart));
    return out;
}

ChartResult ChartEdit::toggle_line(std::string_view station) const {
    const ChartStation* const s = chart_.find(station);
    if (s == nullptr || (s->kind != StationKind::map && s->kind != StationKind::ending)) {
        return not_there();
    }
    const bool map = s->kind == StationKind::map;
    Path at = station_path(*s, map ? "result_lines" : "card_lines");
    ChartChange out{.chosen = s->id};
    const JsonValue* const old = document_.find(at);
    switch (s->own_lines) {
        case OwnLines::by_hand:
            return refuse("There are several lines here, or one with a condition. Change them in the file.",
                          "Hier stehen mehrere Zeilen oder eine mit einer Bedingung. Ändere sie in der Datei.");
        case OwnLines::one:
            erase_texts(out.commands, *old, at);
            out.commands.push_back(erase_value(std::move(at)));
            return out;
        case OwnLines::none:
            break;
    }
    if (words_file().empty()) {
        return refuse("The texts of this campaign are missing.", "Die Texte dieser Kampagne fehlen.");
    }
    const std::string name = free_text(s->id + (map ? ".after" : ".card"));
    put_text(out.commands, name, german() ? "Gut gemacht, {ruler}." : "Well done, {ruler}.");
    JsonValue list = list_of({object_of({{"text", text_value(name)}})});
    out.commands.push_back(old != nullptr ? set_value(std::move(at), std::move(list))
                                          : insert_value(std::move(at), std::move(list)));
    return out;
}

}  // namespace openmoo2::editor
