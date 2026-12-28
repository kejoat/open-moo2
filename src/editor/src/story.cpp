// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/story.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include "json_parts.hpp"
#include "openmoo2/editor/chart_edit.hpp"

namespace openmoo2::editor {

using namespace parts;

namespace {

struct Said {
    std::string_view en, de;
};

// Builds the story step by step on a copy of the document. The first fault ends it.
class Builder {
public:
    Builder(Document document, const NewMap& new_map) : document_(std::move(document)), new_map_(new_map) { look(); }

    // A new station inside a way; gives its id.
    std::string add(StationKind kind, const WayRef& way, Card card = Card::hold) {
        std::optional<Document> map;
        if (kind == StationKind::map && fault_.en.empty()) {
            auto made = new_map_(card);
            if (!made) {
                fault_ = {made.error(), made.error()};
            } else {
                map = std::move(*made);
            }
        }
        return carry_out(
            [&](const ChartEdit& edit) { return edit.add(kind, way, std::nullopt, map ? &*map : nullptr); });
    }
    void remove(const std::string& station) {
        (void)carry_out([&](const ChartEdit& edit) { return edit.remove(station); });
    }
    void lead(const WayRef& way, std::string_view to) {
        (void)carry_out([&](const ChartEdit& edit) { return edit.lead(way, to); });
    }
    void arrange() {
        (void)carry_out([](const ChartEdit& edit) { return edit.arrange(); });
    }
    void title(const std::string& station, Said words) {
        if (!fault_.en.empty()) {
            return;
        }
        ChartEdit::OwnTitle own = ChartEdit{document_, chart_}.own_title(station);
        own.commands.push_back(set_value(own.at, text_value(say(words))));
        write(std::move(own.commands));
    }
    // Only for a map that still has the campaign's title: a name its author has given stays.
    void first_title(const std::string& station, Said words) {
        if (fault_.en.empty() && !ChartEdit{document_, chart_}.own_title(station).commands.empty()) {
            title(station, words);
        }
    }
    void page(const std::string& station, Said words) {
        const ChartStation* s = chart_.find(station);
        put(s != nullptr ? page_of(document_, *s).at : Path{}, words);
    }
    void answer(const std::string& station, std::size_t number, Said words) {
        const ChartStation* s = chart_.find(station);
        put(s != nullptr ? answer_of(document_, *s, number).at : Path{}, words);
    }

    [[nodiscard]] const Chart& chart() const noexcept { return chart_; }
    [[nodiscard]] WayRef way(const std::string& station, WayKind kind) const {
        const ChartStation* s = chart_.find(station);
        const auto at = s != nullptr ? std::ranges::find(s->ways, kind, &ChartWay::kind) - s->ways.begin() : 0;
        return {station, static_cast<std::size_t>(at)};
    }
    [[nodiscard]] Expected<Document, Words> finish() && {
        if (!fault_.en.empty()) {
            return Unexpected<Words>{std::move(fault_)};
        }
        return std::move(document_);
    }

private:
    void look() {
        chart_ = read_chart(document_);
        const JsonValue* package = document_.find({std::string{kMain}, std::string{"package"}});
        german_ = package != nullptr && text_in(*package, "default_language") == "de";
    }
    [[nodiscard]] std::string_view say(Said words) const { return german_ ? words.de : words.en; }
    void write(std::vector<Command> commands) {
        if (const auto done = document_.change("story", std::move(commands)); !done) {
            fault_ = {done.error(), done.error()};
        }
        look();
    }
    void put(Path at, Said words) {
        if (fault_.en.empty() && !at.empty()) {
            write({set_value(std::move(at), text_value(say(words)))});
        }
    }
    template <class F>
    std::string carry_out(F&& make) {
        if (!fault_.en.empty()) {
            return {};
        }
        ChartResult change = make(ChartEdit{document_, chart_});
        if (!change) {
            fault_ = change.error();
            return {};
        }
        write(std::move(change->commands));
        return change->chosen;
    }

    Document document_;
    const NewMap& new_map_;
    Chart chart_{};
    Words fault_{};
    bool german_ = false;
};

constexpr Said kFirstTitle{"The first stars", "Die ersten Sterne"};

}  // namespace

Expected<Document, Words> make_story(Document from, Story story, std::string_view first, const NewMap& new_map) {
    Builder b(std::move(from), new_map);
    // Down to the map that stays and one ending behind it.
    std::string map{first};
    if (b.chart().find(map) == nullptr) {
        map = b.add(StationKind::map, {});
    }
    const auto good = std::ranges::find_if(
        b.chart().stations, [](const ChartStation& s) { return s.kind == StationKind::ending && s.victory; });
    std::string end = good != b.chart().stations.end() ? good->id : std::string{};
    std::vector<std::string> others;
    for (const ChartStation& s : b.chart().stations) {
        if (s.id != map && s.id != end) {
            others.push_back(s.id);
        }
    }
    for (const std::string& id : others) {
        b.remove(id);
    }
    b.lead({}, map);
    b.lead(b.way(map, WayKind::lost), {});
    if (end.empty()) {
        b.lead(b.way(map, WayKind::won), {});
        end = b.add(StationKind::ending, b.way(map, WayKind::won));
    } else {
        b.lead(b.way(map, WayKind::won), end);
    }
    const auto begin_with = [&](Said title, Said words) {
        const std::string scene = b.add(StationKind::scene, {});
        b.title(scene, title);
        b.page(scene, words);
        b.first_title(map, kFirstTitle);
    };
    const auto next_map = [&](const std::string& after, WayKind way, Card card, Said title) {
        const std::string made = b.add(StationKind::map, b.way(after, way), card);
        b.title(made, title);
        return made;
    };
    switch (story) {
        case Story::one_map:
            break;
        case Story::two_maps:
            b.first_title(map, kFirstTitle);
            (void)next_map(map, WayKind::won, Card::settle, {"Further out", "Weiter hinaus"});
            break;
        case Story::choice: {
            begin_with({"A signal", "Ein Signal"},
                       {"For weeks our listeners have heard the same signal. Today we fly to where it comes from.",
                        "Seit Wochen hören unsere Horchposten dasselbe Signal. Heute fliegen wir dorthin, wo es "
                        "herkommt."});
            const std::string choice = b.add(StationKind::choice, b.way(map, WayKind::won));
            b.title(choice, {"Stay or follow?", "Bleiben oder folgen?"});
            b.page(choice, {"These stars are safe now. But the signal has moved on. What do we do?",
                            "Diese Sterne sind jetzt sicher. Aber das Signal ist weitergezogen. Was tun wir?"});
            b.answer(choice, 0, {"We follow it.", "Wir folgen ihm."});
            b.answer(choice, 1, {"We stay with our people.", "Wir bleiben bei unserem Volk."});
            const std::string second = b.add(StationKind::map, {choice, 0}, Card::settle);
            b.title(second, {"Behind the signal", "Dem Signal nach"});
            const std::string home = b.add(StationKind::ending, {choice, 1});
            b.title(home, {"A quiet home", "Eine ruhige Heimat"});
            b.page(home, {"The signal fades. Our children will ask about it one day, and we shall tell them.",
                          "Das Signal verklingt. Eines Tages werden unsere Kinder danach fragen, und wir werden "
                          "ihnen davon erzählen."});
            break;
        }
        case Story::three_acts: {
            begin_with({"The departure", "Der Aufbruch"},
                       {"Our world has become too small. The first ships are ready.",
                        "Unsere Welt ist zu klein geworden. Die ersten Schiffe sind bereit."});
            const std::string second = next_map(map, WayKind::won, Card::settle, {"The far shore", "Das ferne Ufer"});
            const std::string third =
                next_map(second, WayKind::won, Card::survive, {"The long night", "Die lange Nacht"});
            const std::string before_second = b.add(StationKind::scene, b.way(map, WayKind::won));
            b.title(before_second, {"New stars", "Neue Sterne"});
            b.page(before_second, {"Years have passed. Behind the last beacon lie stars that nobody has named.",
                                   "Jahre sind vergangen. Hinter der letzten Boje liegen Sterne, denen niemand einen "
                                   "Namen gegeben hat."});
            const std::string before_third = b.add(StationKind::scene, b.way(second, WayKind::won));
            b.title(before_third, {"Lights in the dark", "Lichter im Dunkel"});
            b.page(before_third, {"One post after the other falls silent. Whatever comes, we have to hold out.",
                                  "Ein Posten nach dem anderen verstummt. Was immer kommt, wir müssen durchhalten."});
            break;
        }
        case Story::last_stand: {
            begin_with({"The last fleet", "Die letzte Flotte"},
                       {"Nobody is left who could help us. If these stars fall, everything falls.",
                        "Es gibt niemanden mehr, der uns helfen könnte. Fallen diese Sterne, dann fällt alles."});
            const std::string lost = b.add(StationKind::ending, b.way(map, WayKind::lost));
            b.title(lost, {"The last light", "Das letzte Licht"});
            b.page(lost, {"The last light goes out. But somewhere a ship is on its way that knows our name.",
                          "Das letzte Licht erlischt. Doch irgendwo ist ein Schiff unterwegs, das unseren Namen "
                          "kennt."});
            break;
        }
    }
    b.arrange();
    return std::move(b).finish();
}

}  // namespace openmoo2::editor
