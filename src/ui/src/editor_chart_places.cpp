// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The chart of the campaign editor: where everything stands, and the spots that can be clicked or reached with Tab.
#include "editor_chart_places.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_chart.hpp"

namespace openmoo2::ui {

using namespace chart_spot;
using namespace editor_chart;
using namespace editor_parts;
using namespace editor_spot;
using editor::ChartStation;
using editor::StationKind;
using editor::WayKind;

namespace {

// The columns of the panel: none, one, or two side by side.
std::int32_t panel_of(std::int32_t width) {
    if (width < kConsoleMiddle) {
        return 0;
    }
    const std::int32_t more = access_look().large_boxes ? std::min((width - kConsoleMiddle) / 4, 40) : 0;
    if (width < kConsoleWide) {
        return (244 + more + (width - kConsoleMiddle) / 5) / 2 * 2;
    }
    return 2 * std::clamp(width / 6 + 20 + more, 290 + more, 520) + kColumnGap;
}

// Puts one part below the other, from the top and from the bottom of a box.
struct Stack {
    std::int32_t x, w, top, bottom;
    render::Rect down(std::int32_t rows, std::int32_t gap = 0) {
        const render::Rect r{x, top, w, rows};
        top += rows + gap;
        return r;
    }
    render::Rect up(std::int32_t rows, std::int32_t gap = 0) {
        bottom -= rows + gap;
        return {x, bottom, w, rows};
    }
    [[nodiscard]] std::int32_t room() const { return bottom - top; }
};

constexpr std::int32_t kLampRows = 17;  // of a line with a lamp
constexpr Bilingual kMayStay{"May stay after the victory", "Bleiben nach dem Sieg"};
constexpr Bilingual kBring{"He keeps what he has", "Was er hat, kommt mit"};
constexpr Bilingual kBringPart{"He keeps a part", "Ein Teil kommt mit"};

struct Rows {
    std::int32_t pitch, field;  // of a line, of a field with one line
};

// The rows of the ways: a word at the left, the target beside it. Many of them move closer together, and what has no
// room comes into sight when the keys go on.
void put_ways(Places& out, Stack& box, const Rows& rows, std::size_t count, std::int32_t kept) {
    const auto n = static_cast<std::int32_t>(count);
    if (n == 0) {
        return;
    }
    const std::int32_t pitch = std::max(std::min(rows.field + 4, (box.room() - kept) / n), rows.field + 1);
    const std::int32_t fit = std::min(n, std::max((box.room() - kept) / pitch, 1));
    out.first_way = std::min(out.first_way, static_cast<std::size_t>(n - fit));
    const render::Rect all = box.up(fit * pitch, 4);
    const std::int32_t name = std::min(all.w * 36 / 100, 150);
    for (std::int32_t i = 0; i < fit; ++i) {
        const std::int32_t y = all.y + i * pitch;
        out.way_names.push_back({all.x, y, name - 6, rows.field});
        out.ways.push_back({all.x + name, y, all.w - name, rows.field});
    }
}

void put_area(Places& out, render::Rect box, const Rows& rows) {
    out.area_rows = static_cast<std::size_t>(std::max((box.h - 6) / rows.pitch, 1));
    // Lines that are too long are hard to follow.
    const std::int32_t longest = 90 * out.font->width("The neighbours claim the gate.") / 30;
    out.area = {box.x, box.y, std::min(box.w, longest + 8), static_cast<std::int32_t>(out.area_rows) * rows.pitch + 6};
}

// A picture where there is more room than the rest needs.
void put_picture(Places& out, Stack& box, std::int32_t kept) {
    constexpr std::int32_t kLeast = 64, kMost = 240;
    const std::int32_t rows = std::min({box.room() - kept, kMost, box.w * 6 / 10});
    if (rows >= kLeast) {
        out.picture = box.down(rows, 6);
    }
}

void put_pages(Places& out, Stack& box) {
    out.page_row = box.down(kButtonHeight, kSocket);
    constexpr std::int32_t kWide = 24, kGap = 10;
    for (std::size_t i = 0; i < kPageButtons; ++i) {
        const auto from_right = static_cast<std::int32_t>(kPageButtons - i);
        out.page_buttons[i] = {out.page_row.x + out.page_row.w - kSocket - from_right * kWide - (from_right - 1) * kGap,
                               out.page_row.y, kWide, kButtonHeight};
    }
}

void put_station(Places& out, Stack box, const Rows& rows, const ChartStation& s) {
    box.top += kLabelRows;
    out.title = box.down(rows.field, 6);
    if (s.by_hand) {
        out.by_hand = box.down(2 * rows.pitch, 4);
    }
    switch (s.kind) {
        case StationKind::map: {
            out.map_play_on = box.down(kLampRows, 4);
            if (s.behind_map || s.brings) {  // nothing can come into a first map
                out.map_bring = box.down(kLampRows, 4);
            }
            if (s.behind_map || s.brings_ships || s.brings_designs || s.ships_off) {
                out.map_fleet = box.down(kLampRows, 4);
            }
            out.map_leader = box.down(kButtonHeight, 6);
            // Silver and gold beside each other where their words have room.
            constexpr std::int32_t kBesideEachOther = 400, kApart = 16;
            out.awards = box.down(kButtonHeight, 4);
            if (out.awards.w >= kBesideEachOther) {
                const std::int32_t half = (out.awards.w - kApart) / 2;
                out.gold = {out.awards.x + out.awards.w - half, out.awards.y, half, out.awards.h};
                out.awards.w = half;
            } else {
                out.gold = box.down(kButtonHeight, 4);
            }
            out.own_line = box.down(kLampRows, 4);
            if (!s.by_hand) {
                constexpr std::int32_t kGap = 16;
                const std::int32_t half = (box.w - 2 * kSocket - kGap) / 2;
                const render::Rect both = box.up(2 * kButtonHeight + 8, kSocket);
                for (std::int32_t i = 0; i < static_cast<std::int32_t>(kMapPages); ++i) {
                    out.map_pages[static_cast<std::size_t>(i)] = {both.x + kSocket + i % 2 * (half + kGap),
                                                                  both.y + i / 2 * (kButtonHeight + 8), half,
                                                                  kButtonHeight};
                }
                box.bottom -= 2;
            } else {  // its goals and events can be changed all the same
                const render::Rect one = box.up(kButtonHeight, kSocket);
                out.map_pages[kGoalsPage] = {one.x + kSocket, one.y, std::min(one.w - 2 * kSocket, 160), kButtonHeight};
                box.bottom -= 2;
            }
            put_ways(out, box, rows, s.ways.size(), rows.pitch);
            const std::int32_t facts = s.by_hand ? 7 : 5;  // lines: what a map made by hand can do here has more words
            put_picture(out, box, facts * rows.pitch);
            out.facts = {box.x, box.top, box.w, std::max(box.room(), 0)};
            break;
        }
        case StationKind::scene:
        case StationKind::ending: {
            if (s.kind == StationKind::ending) {
                const render::Rect both = box.down(kLampRows, 6);
                out.results = {{{both.x, both.y, both.w / 2 - 4, both.h},
                                {both.x + both.w / 2, both.y, both.w - both.w / 2, both.h}}};
                out.awards = box.down(kButtonHeight, 4);
                out.own_line = box.down(kLampRows, 4);
                out.ranks = box.down(kLampRows, 6);
            }
            put_ways(out, box, rows, s.ways.size(), 5 * rows.pitch + kButtonHeight + 2 * kSocket);
            constexpr std::int32_t kPageLines = 9;
            put_picture(out, box, kPageLines * rows.pitch + kButtonHeight + 2 * kSocket);
            put_pages(out, box);
            put_area(out, {box.x, box.top, box.w, box.room()}, rows);
            break;
        }
        case StationKind::choice: {
            out.first_way = 0;  // all of them have room
            const auto count = static_cast<std::int32_t>(std::min(s.ways.size(), editor::kMostAnswers));
            const render::Rect buttons = box.up(kButtonHeight, kSocket);
            constexpr std::int32_t kGap = 16;
            const std::int32_t half = (box.w - 2 * kSocket - kGap) / 2;
            out.answer_more = {buttons.x + kSocket, buttons.y, half, kButtonHeight};
            out.answer_less = {out.answer_more.x + half + kGap, buttons.y, half, kButtonHeight};
            box.bottom -= kSocket;
            // An answer has two lines, its words and where it leads, or both beside each other.
            const auto needs = [&](std::int32_t lines, std::int32_t question) {
                return 2 * kLabelRows + question * rows.pitch + 12 + count * (lines * (rows.field + 1) + 4);
            };
            constexpr std::int32_t kBeside = 420;
            const std::int32_t lines = box.w < kBeside && needs(2, 2) <= box.room() ? 2 : 1;
            const std::int32_t question = std::clamp((box.room() - needs(lines, 0)) / rows.pitch, 1, 4);
            constexpr std::int32_t kFaces = 100;  // as high as the portraits of two peoples
            put_picture(out, box, std::max(needs(lines, 4), box.room() - kFaces));
            box.top += kLabelRows;
            put_area(out, box.down(question * rows.pitch + 6, 6), rows);
            out.answers_top = box.top;
            box.top += kLabelRows;
            const std::int32_t pitch = std::min(lines * (rows.field + 1) + 4, box.room() / std::max(count, 1));
            for (std::int32_t i = 0; i < count; ++i) {
                const std::int32_t y = box.top + i * pitch;
                const std::int32_t words = lines == 2 ? box.w : box.w * 56 / 100;
                const std::int32_t left = lines == 2 ? 28 : words + 20;
                out.answers.push_back({box.x, y, words, rows.field});
                out.ways.push_back({box.x + left, lines == 2 ? y + rows.field + 1 : y, box.w - left, rows.field});
            }
            break;
        }
        case StationKind::unknown:
            break;
    }
}

void put_campaign(Places& out, Stack box, const Rows& rows, std::size_t starts) {
    box.top += kLabelRows;
    out.campaign_title = box.down(rows.field, 6);
    box.top += kLabelRows;
    out.guide = box.up(kButtonHeight, kSocket);
    out.guide = {out.guide.x + kSocket, out.guide.y, std::min(out.guide.w - 2 * kSocket, 200), kButtonHeight};
    out.play_on = box.up(kLampRows, kSocket);  // the metal of the button below stays off its words
    // The stories move closer together where the beginnings need the room (#2579), and so do these. When even that is
    // not enough, fewer beginnings are shown: all of them can be chosen on the chart.
    const bool beside = box.w >= 400;
    const std::int32_t words = (beside ? 1 : 2) * rows.pitch;
    const std::int32_t least = std::max(words, kButtonHeight), most = std::max(words, kButtonHeight + 6);
    constexpr auto kRows = static_cast<std::int32_t>(editor::kStories);
    constexpr std::int32_t kBetween = 2, kMostStarts = 4, kLeastGap = 2, kMostGap = 4;
    constexpr std::int32_t kHeading = kLabelRows + kSocket - 1;  // with the metal of the first button below it
    const std::int32_t left = box.room() - 2 - kHeading - kRows * (least + kBetween);
    const std::int32_t shown = std::min({static_cast<std::int32_t>(std::min<std::size_t>(starts, kMostStarts)),
                                         kMostStarts, std::max(left / (rows.field + kLeastGap), 1)});
    const std::int32_t gap = std::clamp(left / std::max(shown, 1) - rows.field, kLeastGap, kMostGap);
    for (std::int32_t i = 0; i < shown; ++i) {
        out.starts.push_back(box.down(rows.field, gap));
    }
    box.top += 2;
    out.stories_top = box.top;
    const std::int32_t button = beside ? 150 : box.w * 44 / 100;
    const std::int32_t height = std::clamp((box.room() - kHeading) / kRows - kBetween, least, most);
    box.top += kLabelRows + std::max(kSocket - 1 - (height - kButtonHeight) / 2, 2);
    // A partial line cannot show the note. Take a pixel from each gap when that makes a full line (#2926).
    const std::int32_t note = box.room() - kRows * (height + kBetween) - 4 - kSocket;
    const std::int32_t between = note < rows.pitch && note + kRows >= rows.pitch ? kBetween - 1 : kBetween;
    for (std::size_t i = 0; i < editor::kStories; ++i) {
        const render::Rect row = box.down(height, between);
        out.stories[i] = {row.x + kSocket, row.y + (height - kButtonHeight) / 2, button - 2 * kSocket, kButtonHeight};
        out.story_words[i] = {row.x + button + 4, row.y, row.w - button - 4, height};
    }
    box.top += 4;
    out.campaign_note = {box.x, box.top, box.w, std::max(box.room() - kSocket, 0)};
}

}  // namespace

Places ChartScreen::places() const {
    Places out;
    const render::Size canvas{std::max(canvas_width(), kScreenSize.w), std::max(canvas_height(), kScreenSize.h)};
    out.frame = {canvas, panel_of(canvas.w)};
    const ReadingFont font(letters_of(canvas));
    out.font = font;
    const Rows rows{font.pitch(), font.pitch() + 4};
    const bool narrow = out.frame.panel == 0, wide = canvas.w >= kConsoleWide;
    const Tab tab = place_->chart.tab;

    render::Rect work = out.frame.work();
    const std::int32_t status = 2 * rows.pitch + 6;
    out.status = {work.x, work.y + work.h - status, work.w, status};
    const std::int32_t in_status = out.status.y + (status - kButtonHeight) / 2;
    constexpr std::int32_t kWide = 130, kNarrow = 96;
    out.repair = {work.x + work.w - kEdge - kWide, in_status, kWide, kButtonHeight};
    out.show_me = {out.repair.x - 14 - kNarrow, in_status, kNarrow, kButtonHeight};
    out.list_all = {out.show_me.x - 14 - kListWidth, in_status, kListWidth, kButtonHeight};
    work.h -= status;

    const render::Rect side = narrow ? work : out.frame.side();
    const std::int32_t tabs = narrow ? 3 : wide ? 0 : 2;
    const std::int32_t tab_width = narrow ? 112 : std::min((side.w - 2 * kEdge - 6 - kLampWords) / 2, 100);
    for (std::int32_t i = 0; i < tabs; ++i) {
        out.tabs.push_back({side.x + kEdge + i * (tab_width + 6), side.y + 5, tab_width, kButtonHeight});
    }
    if (narrow) {  // the line at the bottom needs its room for the sentence
        out.list_all = {out.tabs.back().x + tab_width + 14, side.y + 5, kListWidth, kButtonHeight};
    }
    out.saved = {side.x + (wide ? (side.w - kColumnGap) / 2 : side.w) - kEdge, side.y + 5};

    if (!narrow || tab == Tab::chart) {
        constexpr std::int32_t kRow = kButtonHeight + 8, kLabel = 74, kGap = 4;
        render::Rect box = work;
        if (narrow) {
            box.y += kHeadingRows + 6;
            box.h -= kHeadingRows + 6;
        }
        box.h -= kRow;
        out.chart = box;
        out.list = narrow;
        out.adds_row = {work.x + kEdge, box.y + box.h, work.w - 2 * kEdge, kRow};
        // In the list every station has a line: there is nothing to zoom or to tidy up.
        const std::int32_t count = narrow ? 4 : static_cast<std::int32_t>(kAdds);
        const std::int32_t width =
            std::min((out.adds_row.w - kLabel - kSocket - (count - 1) * (kGap + 6)) / count, 110);
        for (std::int32_t i = 0; i < count; ++i) {
            out.adds[static_cast<std::size_t>(i)] = {out.adds_row.x + kLabel + i * (width + kGap + 6),
                                                     out.adds_row.y + 4, width, kButtonHeight};
        }
    }
    const bool campaign = wide || tab == Tab::campaign,
               station = wide || (tab == Tab::station || (!narrow && !campaign));
    const auto stack = [&](render::Rect box) {
        return Stack{box.x + kEdge, box.w - 2 * kEdge, box.y + kHeadingRows + 8, box.y + box.h - 4};
    };
    if (station) {
        out.station = {side.x, side.y, wide ? (side.w - kColumnGap) / 2 : side.w, side.h};
        if (const ChartStation* s = chosen()) {
            out.first_way = place_->chart.first_way;
            put_station(out, stack(out.station), rows, *s);
            if (out.area.w > 0 && out.area_rows > 1) {
                const std::string words = editor::page_of(desk_->work->document(), *s, place_->chart.page).words;
                if (field_of(kPage, out).all_lines(words).size() > out.area_rows) {
                    --out.area_rows;  // the counter never lies on the text (#2827)
                }
            }
        }
    }
    if (campaign) {
        const std::int32_t left = wide ? side.x + (side.w + kColumnGap) / 2 : side.x;
        out.campaign = {left, side.y, side.x + side.w - left, side.h};
        put_campaign(out, stack(out.campaign), rows, chart().start.size());
    }
    return out;
}

// The drawing for this place; made anew when the campaign, the place or the kind of cards has changed.
const View& ChartScreen::view(const Places& at) const {
    View& v = *view_;
    if (v.version != work().version() || v.pick != place_->chart.pick) {
        v.pick = place_->chart.pick;
        v.closed = v.pick ? editor::before(chart(), v.pick->station) : std::set<std::string, std::less<>>{};
    }
    if (v.version == work().version() && v.area == at.chart && v.detail == place_->chart.detail) {
        return v;
    }
    v.version = work().version();
    v.area = at.chart;
    v.detail = place_->chart.detail;
    if (at.list) {
        v.order = editor::in_order(chart());
        const std::vector<editor::Cell> cells = editor::cells_in_one_line(chart());
        v.indent.clear();
        for (const std::size_t i : v.order) {
            constexpr int kDeepest = 6;
            v.indent.push_back(std::min(cells[i].row, kDeepest));
        }
        return v;
    }
    // The largest cards with which everything has room, else such whose names can be read.
    for (std::size_t d = v.detail >= 0 ? static_cast<std::size_t>(v.detail) : 0;; ++d) {
        v.shown = std::min(d, kChartDetails.size() - 1);
        v.drawing = draw_chart(chart(), kChartDetails[v.shown]);
        if (v.detail >= 0 || d >= kReadableDetail ||
            (v.drawing.size.w <= at.chart.w && v.drawing.size.h <= at.chart.h)) {
            break;
        }
    }
    return v;
}

// ---- the spots ------------------------------------------------------------------------------------------------------

std::vector<ChartScreen::Spot> ChartScreen::spots() const {
    std::vector<Spot> out;
    const Places at = places();
    if (at.chart.w > 0) {
        out.push_back({.id = kChart, .kind = Spot::Kind::map, .rect = at.chart});
        constexpr std::array<Bilingual, kAdds> kNames{{{"Map", "Karte"},
                                                       {"Scene", "Szene"},
                                                       {"Choice", "Entscheidung"},
                                                       {"Ending", "Ende"},
                                                       {"Overview", "Übersicht"},
                                                       {"Tidy up", "Ordnen"}}};
        for (std::size_t i = 0; i < kAdds && at.adds[i].w > 0; ++i) {
            out.push_back({.id = kAdd + static_cast<int>(i),
                           .rect = at.adds[i],
                           .label = say(kNames[i]),
                           .on = i == 4 && view(at).shown + 1 == kChartDetails.size()});
        }
    }
    constexpr std::array<Bilingual, 3> kTabs{{{"Story", "Bild"}, {"Station", "Station"}, {"Campaign", "Kampagne"}}};
    const std::size_t first = kTabs.size() - at.tabs.size();
    for (std::size_t i = 0; i < at.tabs.size(); ++i) {
        const auto tab = static_cast<Tab>(first + i);
        out.push_back({.id = kPart + static_cast<int>(first + i),
                       .rect = at.tabs[i],
                       .label = say(kTabs[first + i]),
                       .on = (tab == Tab::chart     ? at.chart.w
                              : tab == Tab::station ? at.station.w
                                                    : at.campaign.w) > 0});
    }
    if (at.station.w > 0) {
        station_spots(out, at);
    }
    if (at.campaign.w > 0) {
        campaign_spots(out, at);
    }
    status_spots(out, at);
    key_spots(out, at);
    return out;
}

void ChartScreen::station_spots(std::vector<Spot>& out, const Places& at) const {
    const ChartStation* s = chosen();
    if (s == nullptr) {
        return;
    }
    const auto way = [&](std::size_t row) {
        const std::size_t i = at.first_way + row;
        out.push_back({.id = kWay + static_cast<int>(i),
                       .kind = Spot::Kind::field,
                       .rect = at.ways[row],
                       .label = way_target(s->ways[i]),
                       .on = place_->chart.pick == editor::WayRef{s->id, i}});
    };
    out.push_back({.id = kStationTitle, .kind = Spot::Kind::text, .rect = at.title});
    if (s->kind == StationKind::map) {
        out.push_back({.id = kMapPlayOn,
                       .kind = Spot::Kind::lamp,
                       .rect = at.map_play_on,
                       .label = say(kMayStay),
                       .on = s->play_on});
        if (at.map_bring.w > 0) {
            out.push_back({.id = kMapBring,
                           .kind = Spot::Kind::lamp,
                           .rect = at.map_bring,
                           .label = say(s->brings_part ? kBringPart : kBring),
                           .on = s->brings});
        }
        if (const auto& f = at.map_fleet; f.w > 0) {
            const int half = f.w / 2;
            out.push_back({.id = kBringShips,
                           .kind = Spot::Kind::lamp,
                           .rect = {f.x, f.y, half - 2, f.h},
                           .label = say({"Ships", "Schiffe"}),
                           .on = s->brings_ships});
            out.push_back({.id = kBringDesigns,
                           .kind = Spot::Kind::lamp,
                           .rect = {f.x + half, f.y, half, f.h},
                           .label = say({"Designs", "Entwürfe"}),
                           .on = s->brings_designs});
        }
        const int id = place_->chart.leader;
        const auto i = static_cast<std::size_t>(id);
        const std::string name = names_ && i < names_->leaders.size() ? names_->leaders[i] : std::string{};
        const render::Rect row = at.map_leader;
        constexpr std::int32_t kWidth = 24, kSide = kWidth + 8;
        out.push_back({.id = kLeaderBefore, .rect = {row.x, row.y, kWidth, row.h}, .label = "<"});
        out.push_back({.id = kMapReserve,
                       .kind = Spot::Kind::lamp,
                       .rect = {row.x + kSide, row.y, row.w - 2 * kSide, row.h},
                       .label = std::format("{} {} {}", say({"Reserve", "Sperren"}), id, name),
                       .on = std::ranges::find(s->reserved_leaders, id) != s->reserved_leaders.end()});
        out.push_back({.id = kLeaderAfter, .rect = {row.x + row.w - kWidth, row.y, kWidth, row.h}, .label = ">"});
        award_spots(out, at.awards, kSilver, {"Silver", "Silber"}, s->silver_turns);
        award_spots(out, at.gold, kGold, {"Gold", "Gold"}, s->gold_turns);
    }
    if (s->kind == StationKind::ending && at.awards.w > 0) {
        award_spots(out, at.awards, kPoints, {"Points", "Punkte"}, s->points);
    }
    if (at.own_line.w > 0) {
        out.push_back({.id = kOwnLine,
                       .kind = Spot::Kind::lamp,
                       .rect = at.own_line,
                       .label = s->kind == StationKind::map ? say({"Own line on its page", "Eigene Zeile danach"})
                                                            : say({"Own line on the card", "Zeile auf der Urkunde"}),
                       .on = s->own_lines != editor::OwnLines::none});
    }
    if (at.ranks.w > 0) {  // the same on every ending: they belong to the campaign
        out.push_back({.id = kRanks,
                       .kind = Spot::Kind::lamp,
                       .rect = at.ranks,
                       .label = say({"Ranks of my own", "Eigene Ränge"}),
                       .on = chart().ranks});
    }
    if (s->kind == StationKind::ending) {
        constexpr std::array<Bilingual, 2> kNames{{{"victory", "Sieg"}, {"defeat", "Niederlage"}}};
        for (std::size_t i = 0; i < kNames.size(); ++i) {
            out.push_back({.id = kResult + static_cast<int>(i),
                           .kind = Spot::Kind::lamp,
                           .rect = at.results[i],
                           .label = say(kNames[i]),
                           .on = s->victory == (i == 0)});
        }
    }
    if (at.page_row.w > 0) {
        const std::size_t page = std::min(place_->chart.page, s->pages > 0 ? s->pages - 1 : 0);
        const std::array<std::pair<std::string_view, bool>, kPageButtons> buttons{
            {{"<", page > 0}, {">", page + 1 < s->pages}, {"+", true}, {"-", s->pages > 1}}};
        for (std::size_t i = 0; i < buttons.size(); ++i) {
            out.push_back({.id = kPageBefore + static_cast<int>(i),
                           .rect = at.page_buttons[i],
                           .label = std::string{buttons[i].first},
                           .enabled = buttons[i].second});
        }
    }
    if (at.area.w > 0) {
        out.push_back({.id = kPage, .kind = Spot::Kind::area, .rect = at.area});
    }
    for (std::size_t i = 0; i < at.answers.size(); ++i) {
        out.push_back({.id = kReply + static_cast<int>(i), .kind = Spot::Kind::text, .rect = at.answers[i]});
        way(i);
    }
    if (s->kind == StationKind::choice) {
        out.push_back({.id = kAnswerMore,
                       .rect = at.answer_more,
                       .label = say({"Add answer", "Neue Antwort"}),
                       .enabled = s->ways.size() < editor::kMostAnswers});
        out.push_back({.id = kAnswerLess,
                       .rect = at.answer_less,
                       .label = say({"Remove it", "Antwort weg"}),
                       .enabled = s->ways.size() > editor::kFewestAnswers});
        return;
    }
    for (std::size_t i = 0; i < at.ways.size(); ++i) {
        way(i);
    }
    if (at.map_pages[kGoalsPage].w > 0) {
        constexpr std::array<Bilingual, kMapPages> kNames{
            {{"Who plays", "Wer spielt"}, {"Galaxy", "Galaxie"}, {"Goals", "Ziele"}, {"Words", "Text"}}};
        for (std::size_t i = 0; i < kNames.size(); ++i) {
            if (at.map_pages[i].w > 0) {
                out.push_back({.id = kMapPage + static_cast<int>(i), .rect = at.map_pages[i], .label = say(kNames[i])});
            }
        }
    }
}

// A number that may be missing: its lamp with the word and the number, then less and more.
void ChartScreen::award_spots(std::vector<Spot>& out, render::Rect row, int id, Bilingual word, int value) const {
    constexpr std::int32_t kWidth = 20, kGap = 8, kSide = 2 * kWidth + 2 * kGap;
    const bool by_hand = value == editor::kAwardByHand;
    const std::string label = by_hand     ? say(word) + " *"
                              : value > 0 ? std::format("{} {}", say(word), value)
                                          : std::string{say(word)};
    out.push_back({.id = id,
                   .kind = Spot::Kind::lamp,
                   .rect = {row.x, row.y + (row.h - kLampRows) / 2, row.w - kSide, kLampRows},
                   .label = label,
                   .on = value != 0});
    out.push_back({.id = id + 1,
                   .rect = {row.x + row.w - 2 * kWidth - kGap, row.y, kWidth, row.h},
                   .label = "-",
                   .enabled = value > 0});
    out.push_back(
        {.id = id + 2, .rect = {row.x + row.w - kWidth, row.y, kWidth, row.h}, .label = "+", .enabled = value > 0});
}

void ChartScreen::campaign_spots(std::vector<Spot>& out, const Places& at) const {
    out.push_back({.id = kCampaignTitle, .kind = Spot::Kind::text, .rect = at.campaign_title});
    for (std::size_t i = 0; i < at.starts.size(); ++i) {
        out.push_back({.id = kStart + static_cast<int>(i),
                       .kind = Spot::Kind::field,
                       .rect = at.starts[i],
                       .label = way_target(chart().start[i]),
                       .on = place_->chart.pick == editor::WayRef{{}, i}});
    }
    constexpr std::array<Bilingual, editor::kStories> kNames{{{"One map", "Eine Karte"},
                                                              {"Two maps", "Zwei Karten"},
                                                              {"A choice", "Entscheidung"},
                                                              {"Three acts", "Drei Akte"},
                                                              {"Last stand", "Letzte Wacht"}}};
    // A ready-made story takes the place of all stations: what was made by hand must not go that way.
    const bool by_hand = chart().by_hand || std::ranges::any_of(chart().stations, &ChartStation::by_hand);
    for (std::size_t i = 0; i < kNames.size(); ++i) {
        out.push_back({.id = kReadyStory + static_cast<int>(i),
                       .rect = at.stories[i],
                       .label = say(kNames[i]),
                       .enabled = !by_hand});
    }
    out.push_back(
        {.id = kPlayOn, .kind = Spot::Kind::lamp, .rect = at.play_on, .label = say(kMayStay), .on = chart().play_on});
    out.push_back({.id = kGuide,
                   .rect = at.guide,
                   .label = say({"To the guide", "Zum Assistenten"}),
                   .enabled = work().guide_fits()});
}

std::size_t ChartScreen::text_rows() const {
    return places().area_rows;
}

void ChartScreen::status_spots(std::vector<Spot>& out, const Places& at) const {
    if (work().lamp() != editor::Work::Lamp::outside && !place_->chart.pick) {
        const editor::Point* p = note_.empty() ? point() : nullptr;
        const bool repairs = p != nullptr && p->repair != editor::Point::Repair::none;
        out.push_back({.id = kListAll,
                       .rect = editor_parts::list_button(at.list_all, at.status, at.repair, repairs),
                       .label = say(kListWord)});
    }
    if (work().lamp() == editor::Work::Lamp::outside) {
        out.push_back({.id = kChooseVersion, .rect = at.repair, .label = say(editor_parts::kChooseWord)});
        return;
    }
    if (const auto& pick = place_->chart.pick) {
        const editor::ChartWay* way = editor::find_way(chart(), *pick);
        out.push_back({.id = kShowMe, .rect = at.show_me, .label = say({"Cancel", "Abbrechen"})});
        if (way != nullptr && way->kind == WayKind::lost && (!way->to.empty() || way->broken())) {
            out.push_back({.id = kRepair, .rect = at.repair, .label = say({"Try again", "Noch einmal"})});
        }
        return;
    }
    if (const editor::Point* p = note_.empty() ? point() : nullptr) {
        if (!p->station.empty() || can_show(work(), work().target_of(*p))) {
            out.push_back({.id = kShowMe, .rect = at.show_me, .label = say({"Show me", "Zeigen"})});
        }
        if (p->repair != editor::Point::Repair::none) {
            out.push_back({.id = kRepair, .rect = at.repair, .label = said(p->button)});
        }
    }
}

void ChartScreen::key_spots(std::vector<Spot>& out, const Places& at) const {
    const ChartStation* s = chosen();
    struct LargeKey {
        int id;
        Bilingual word;
        bool enabled;
    };
    const bool words = s != nullptr && s->kind != StationKind::unknown;
    const std::array<LargeKey, kConsoleKeys> keys{
        {{kBack, {"Back", "Zurück"}, true},
         {kUndo, {"Undo", "Rückgängig"}, !work().undo_name().empty()},
         {kRedo, {"Redo", "Erneut"}, !work().redo_name().empty()},
         {kRemoveTask, {"Remove", "Entfernen"}, s != nullptr && !place_->chart.pick && chart().stations.size() > 1},
         {kShow, {"Show it", "Zeigen"}, words},
         {kHelp, {"Help", "Hilfe"}, true}}};
    for (std::size_t i = 0; i < keys.size(); ++i) {
        out.push_back({.id = keys[i].id,
                       .kind = Spot::Kind::key,
                       .rect = at.frame.key(i),
                       .label = say(keys[i].word),
                       .enabled = keys[i].enabled});
        if (i == 2) {
            for (std::size_t z = 0; z < size_room_.size(); ++z) {
                out.push_back({.id = kZoom + static_cast<int>(z),
                               .kind = Spot::Kind::key,
                               .rect = at.frame.zoom(z),
                               .label = z == 0 ? "+" : "-",
                               .enabled = size_room_[z]});
            }
        }
    }
    const std::vector<editor::Point>& points = work().points();
    out.push_back({.id = kPlay,
                   .kind = Spot::Kind::key,
                   .rect = at.frame.go(),
                   .label = say({"Play", "Spielen"}),
                   .enabled = points.empty() || points.front().kind != editor::Advice::Kind::stop});
}

}  // namespace openmoo2::ui
