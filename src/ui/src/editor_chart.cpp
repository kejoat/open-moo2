// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The chart of the campaign editor: what a click or a key does, and what is said. Where everything stands is in
// editor_chart_places.cpp, the drawing in editor_chart_draw.cpp.
#include "openmoo2/ui/editor_chart.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <limits>
#include <ranges>
#include <utility>

#include "editor_chart_places.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/editor/rule_forms.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_texts.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {

using namespace chart_spot;
using namespace editor_chart;
using namespace editor_parts;
using namespace editor_spot;
using editor::Advice;
using editor::ChartEdit;
using editor::ChartStation;
using editor::ChartWay;
using editor::Point;
using editor::StationKind;
using editor::WayKind;
using editor::WayRef;
using Lamp = editor::Work::Lamp;

namespace {

constexpr int kNoteTicks = 4 * ScreenStack::kTicksPerSecond;
constexpr int kLookOutsideTicks = 2 * ScreenStack::kTicksPerSecond;
constexpr std::uint32_t kLookAheadTicks = 3;  // between two galaxies that are looked at while nobody does anything
constexpr std::size_t kLongestPage = 1500, kLongestQuestion = 300, kLongestAnswer = 90;  // bytes
constexpr std::int32_t kReach = 7;      // pixels round the place where a line begins
constexpr std::int32_t kFirstMove = 4;  // a shorter way of the held pointer is a click

render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}
render::Point corner_of(const Places& at, const ChartPlace& place) {
    return {at.chart.x - place.scroll.x, at.chart.y - place.scroll.y};
}
// Pixels of a word on a plate; without the game's fonts (tests) five for each letter.
TextWidth plate_width(const EditorArt* art) {
    if (art != nullptr && art->metal && art->metal->fonts) {
        return look_width(art->metal->fonts.get(), TextLook{.font = 1, .hspace = 1});
    }
    return [](std::string_view text) { return static_cast<std::int32_t>(text.size()) * 5; };
}
// The part of the chart that shows something: a list has whole lines only.
render::Rect seen_part(const Places& at) {
    render::Rect r = at.chart;
    if (at.list) {
        const std::int32_t pitch = at.font->pitch() + kListGap;
        r.h = r.h / pitch * pitch;
    }
    return r;
}
render::Rect moved_by(render::Rect r, render::Point by) {
    return {r.x + by.x, r.y + by.y, r.w, r.h};
}

}  // namespace

ChartScreen::ChartScreen(std::shared_ptr<const EditorArt> art, std::shared_ptr<const EditorNames> names,
                         std::shared_ptr<EditorDesk> desk, Language language, EditorHost host)
    : art_(std::move(art)),
      names_(std::move(names)),
      desk_(std::move(desk)),
      place_(&desk_->place),
      language_(language),
      host_(std::move(host)),
      backdrop_(std::make_unique<Backdrop>()),
      view_(std::make_unique<View>()),
      large_letters_(access_look().large_boxes) {
    if (chosen() == nullptr) {
        const std::vector<ChartWay>& start = chart().start;
        place_->chart.station = !start.empty() && !start.back().to.empty() ? start.back().to
                                : chart().stations.empty()                 ? std::string{}
                                                                           : chart().stations.front().id;
    }
    place_->chart.pick.reset();
    if (place_->focus == 0) {
        place_->focus = kChart;
    }
    show_station();
    if (const auto aim = std::exchange(place_->aim, std::nullopt)) {
        show_target(*aim);
    }
    OPENMOO2_LOG_DEBUG("ui", "campaign editor: the chart, {} stations", chart().stations.size());
}

ChartScreen::~ChartScreen() = default;

std::optional<OwnSize> ChartScreen::own_size() const {
    return OwnSize{kConsoleLeast, place_->finer};
}
void ChartScreen::own_size_room(bool larger, bool finer, std::int32_t steps) {
    size_room_ = {larger, finer};
    place_->finer = steps;
}

// ---- words ----------------------------------------------------------------------------------------------------------

std::string ChartScreen::title_of(std::string_view station) const {
    const ChartStation* s = chart().find(station);
    return s == nullptr ? std::string{} : s->title.empty() ? s->id : s->title;
}

std::string ChartScreen::race_name(int race) const {
    if (names_ == nullptr || race < 0 || static_cast<std::size_t>(race) >= kEditorRaces) {
        return say({"random", "zufällig"});
    }
    const std::string& name = names_->races[static_cast<std::size_t>(race)];
    return name.empty() ? std::format("{}", race) : name;
}

// What a way waits for: one word for the picture, some more for the panel.
std::string ChartScreen::way_name(const ChartWay& way, bool brief) const {
    if (!way.only_if.en.empty()) {
        return std::format("{} {}", say({"if", "wenn"}), said(way.only_if));
    }
    if (way.spare) {
        return say({"else", "sonst"});
    }
    switch (way.kind) {
        case WayKind::start:
            return brief ? say({"start", "Start"}) : say({"Begins with", "Beginnt mit"});
        case WayKind::won:
            return brief ? say({"won", "Sieg"}) : say({"When won", "Nach dem Sieg"});
        case WayKind::lost:
            return brief ? say({"lost", "verloren"}) : say({"When lost", "Verloren"});
        case WayKind::next:
            return brief ? std::string{} : say({"Then", "Danach"});
        case WayKind::result:
        case WayKind::answer:
            break;
    }
    return way.name;
}

std::string ChartScreen::plate_word(const WayRef& ref, std::int32_t room) const {
    const ChartWay* way = editor::find_way(chart(), ref);
    if (way == nullptr) {
        return {};
    }
    const TextWidth width = plate_width(art_.get());
    std::string word = way_name(*way, true);
    if (width(word) <= room) {
        return word;
    }
    // Without room an answer has its number, a condition a question mark; the panel and the line below have the words.
    word = !way->only_if.en.empty() ? "?" : way->kind == WayKind::answer ? std::to_string(ref.way + 1) : std::string{};
    return width(word) <= room ? word : std::string{};
}

std::string ChartScreen::way_target(const ChartWay& way) const {
    if (!way.to.empty()) {
        return title_of(way.to);
    }
    return way.kind == WayKind::lost ? say({"try again", "noch einmal"})
           : way.spare               ? say({"nothing", "nichts"})
                                     : say({"nowhere yet", "noch nirgends"});
}

std::string ChartScreen::way_sentence(const WayRef& ref) const {
    const ChartWay* way = editor::find_way(chart(), ref);
    if (way == nullptr) {
        return {};
    }
    const std::string from = ref.station.empty() ? say({"The story", "Die Geschichte"}) : title_of(ref.station);
    std::string out = std::format("{}: {} > {}.", from, way_name(*way, false), way_target(*way));
    if (!way->only_if.en.empty()) {
        out += " " + say({"This condition was made by hand and stays as it is.",
                          "Diese Bedingung wurde von Hand gemacht und bleibt, wie sie ist."});
    }
    return out;
}

std::string ChartScreen::line_of(const ChartStation& s) const {
    std::string out;
    switch (s.kind) {
        case StationKind::map: {
            out = say({"Map", "Karte"});
            int last = 0;
            if (const editor::Plan* plan = work().plan_of(s.id)) {
                for (const editor::Task& t : plan->tasks) {
                    last = std::max(last, !t.must ? 0 : t.card == editor::Card::survive ? t.count : t.until);
                }
            }
            out += last > 0 ? std::format(", {} {}", last,
                                          last == 1 ? say({"turn", "Spielzug"}) : say({"turns", "Spielzüge"}))
                            : std::string{};
            break;
        }
        case StationKind::scene:
            out = say({"Scene", "Szene"});
            out += s.pages > 1 ? std::format(", {} {}", s.pages, say({"pages", "Seiten"})) : std::string{};
            break;
        case StationKind::choice:
            out = std::format("{} {}", s.ways.size(),
                              s.ways.size() == 1 ? say({"answer", "Antwort"}) : say({"answers", "Antworten"}));
            break;
        case StationKind::ending:
            out = s.victory ? say({"A good end", "Gutes Ende"}) : say({"A defeat", "Niederlage"});
            break;
        case StationKind::unknown:
            out = say({"Newer part", "Neuerer Teil"});
            break;
    }
    return s.by_hand ? out + say({", by hand", ", von Hand"}) : out;
}

std::string ChartScreen::facts_of(const ChartStation& s) const {
    const editor::Plan* plan = work().plan_of(s.id);
    if (plan == nullptr) {
        return say(
            {"This map was made by hand. It can be played, moved and joined here, and its goals and events "
             "can be changed; the rest is changed in its files.",
             "Diese Karte wurde von Hand gemacht. Hier lässt sie sich spielen, verschieben und verbinden, und "
             "ihre Ziele und Ereignisse lassen sich ändern; der Rest wird in ihren Dateien geändert."});
    }
    constexpr std::array<Bilingual, 4> kSizes{{{"A small galaxy", "Eine kleine Galaxie"},
                                               {"A medium galaxy", "Eine mittlere Galaxie"},
                                               {"A large galaxy", "Eine große Galaxie"},
                                               {"A huge galaxy", "Eine riesige Galaxie"}}};
    std::string out = std::format("{}, {}", say(kSizes[static_cast<std::size_t>(std::clamp(plan->size, 0, 3))]),
                                  say({"against", "gegen"}));
    std::vector<std::string> rivals;
    for (const editor::Rival& r : plan->rivals) {
        out += (rivals.empty() ? " " : ", ") +
               (r.race < 0 ? say({"a random race", "ein zufälliges Volk"}) : race_name(r.race));
        rivals.push_back(race_name(r.race));
    }
    out += ".";
    for (const editor::Task& t : plan->tasks) {
        out += "\n- ";
        std::string sentence;
        for (const editor::Piece& piece : editor::sentence_of(t, *plan, rivals, german())) {
            const bool close = piece.field == editor::FieldKind::none && piece.text.size() == 1;
            sentence += (sentence.empty() || close ? "" : " ") + shown_piece(piece, names_.get());
        }
        out += sentence;
    }
    return out;
}

Advice::Kind ChartScreen::lamp_of(std::string_view station) const {
    if (work().checking()) {
        return Advice::Kind::look;
    }
    Advice::Kind worst = Advice::Kind::fine;
    for (const Point& p : work().points()) {
        worst = p.station == station ? std::max(worst, p.kind) : worst;
    }
    return worst;
}

const Point* ChartScreen::point() const {
    const std::vector<Point>& all = work().points();
    return all.empty() ? nullptr : &all[std::min(point_, all.size() - 1)];
}

std::optional<render::Point> ChartScreen::carried() const {
    const bool one = held_ && *held_ >= kAdd && *held_ < kOverview && places().chart.contains(pointer_);
    return one ? std::optional{pointer_} : std::nullopt;
}

std::string ChartScreen::status() const {
    if (!note_.empty()) {
        return note_;
    }
    if (work().lamp() == Lamp::outside) {
        return say(editor_parts::kTwoVersions);
    }
    if (work().lamp() == Lamp::not_saved) {
        return said(work().why());
    }
    if (const auto& pick = place_->chart.pick) {
        const ChartWay* way = editor::find_way(chart(), *pick);
        const std::string from = pick->station.empty() ? say({"The story", "Die Geschichte"}) : title_of(pick->station);
        std::string name = way != nullptr ? way_name(*way, false) : std::string{};
        constexpr std::size_t kMost = 24;  // bytes; the question is more important than the answer
        for (bool cut = name.size() > kMost; cut && name.size() > kMost - 3;) {
            drop_last_character(name);
        }
        return std::format("{}: {} ... {}", from, name,
                           say({"Choose a station, or add a new one.", "Wähle eine Station oder nimm eine neue."}));
    }
    // A way with a condition says all of it when the pointer or the keys are at it.
    std::optional<WayRef> at = keys_ ? std::nullopt : seen_way_;
    if (keys_ && place_->focus >= kWay && place_->focus < kWay + 20) {
        at = WayRef{place_->chart.station, static_cast<std::size_t>(place_->focus - kWay)};
    }
    if (const ChartWay* way = at ? editor::find_way(chart(), *at) : nullptr;
        way != nullptr && (!way->only_if.en.empty() || way->kind == WayKind::answer)) {
        return way_sentence(*at);
    }
    if (work().checking()) {
        return said(work().advice().text);
    }
    if (const Point* p = point()) {
        const std::size_t count = work().points().size();
        return count > 1 ? std::format("{} ({} {} {})", said(p->text), std::min(point_, count - 1) + 1,
                                       say({"of", "von"}), count)
                         : said(p->text);
    }
    return say({"No mistake found.", "Kein Fehler gefunden."});
}

// ---- texts ----------------------------------------------------------------------------------------------------------

std::optional<ChartScreen::Typed> ChartScreen::typed() const {
    const int f = place_->focus;
    if (f == kCampaignTitle) {
        return Typed{.title = true, .text = work().plan().title, .most = campaign::kTitleSigns};
    }
    const ChartStation* s = chosen();
    if (s == nullptr) {
        return std::nullopt;
    }
    if (f == kStationTitle) {
        return Typed{.title = true, .station = s->id, .text = s->title, .most = campaign::kTitleSigns};
    }
    if (f == kPage && s->kind != StationKind::map && s->kind != StationKind::unknown) {
        const bool choice = s->kind == StationKind::choice;
        const std::size_t page = choice || s->pages == 0 ? 0 : std::min(place_->chart.page, s->pages - 1);
        editor::ChartText text = editor::page_of(work().document(), *s, page);
        if (text.at.empty()) {
            return std::nullopt;
        }
        return Typed{.named = std::move(text.named),
                     .text = std::move(text.words),
                     .own = choice ? editor::own_question() : editor::own_page(s->kind, s->victory),
                     .most = choice ? kLongestQuestion : kLongestPage,
                     .lines = true};
    }
    if (f >= kReply && f < kReply + static_cast<int>(s->ways.size())) {
        const auto number = static_cast<std::size_t>(f - kReply);
        editor::ChartText text = editor::answer_of(work().document(), *s, number);
        if (!text.at.empty()) {
            return Typed{.named = std::move(text.named),
                         .text = std::move(text.words),
                         .own = editor::own_answer(number),
                         .most = kLongestAnswer};
        }
    }
    return std::nullopt;
}

bool ChartScreen::takes_text() const noexcept {
    const int f = place_->focus;
    return f == kStationTitle || f == kPage || f == kCampaignTitle || (f >= kReply && f < kWay);
}

TypedField ChartScreen::field_of(int id, const Places& at) const {
    TypedField out{.width = at.font->measure(), .pitch = at.font->pitch()};
    if (id == kPage) {
        out.rect = at.area;
        out.lines = true;
        out.rows = at.area_rows;
    } else if (id == kStationTitle) {
        out.rect = at.title;
    } else if (id == kCampaignTitle) {
        out.rect = at.campaign_title;
    } else if (id >= kReply && id < kReply + static_cast<int>(at.answers.size())) {
        out.rect = at.answers[static_cast<std::size_t>(id - kReply)];
    }
    return out;
}

void ChartScreen::store(const Typed& t) {
    leave_anyway_ = play_anyway_ = false;  // new work: the warning that it is not saved counts anew
    tell({});
    editor::Words fault;
    if (t.title) {
        fault = desk_->work->type_title(say({"a name", "ein Name"}), t.station, t.text);
    } else {
        fault = desk_->work->type_text(say({"the words", "der Text"}), t.named, t.text, t.own);
    }
    if (!fault.empty()) {
        tell(said(fault));
    }
}

void ChartScreen::show_cursor() {
    if (const auto t = typed(); t && t->lines) {
        field_of(place_->focus, places()).show_cursor(t->text, place_->edit, place_->chart.first_line);
    }
}

// ---- going round ----------------------------------------------------------------------------------------------------

void ChartScreen::tell(std::string text) {
    note_ = std::move(text);
    note_ticks_ = note_.empty() ? 0 : kNoteTicks;
    // A message stands in the place of the line's buttons, whatever has brought it: a key such as Ctrl+Z, too.
    if (!note_.empty() && (place_->focus == kShowMe || place_->focus == kRepair)) {
        keep_in_sight();
    }
}

void ChartScreen::put_focus(int id) {
    const int before = std::exchange(place_->focus, id);
    if (before != id) {
        desk_->work->finish_typing();
    }
    if (id >= kReply && id < kReply + 20) {
        place_->chart.answer = static_cast<std::size_t>((id - kReply) % (kWay - kReply));
    }
    if (before == id && takes_text()) {
        return;
    }
    place_->edit = TextEdit{};
    if (const auto t = typed()) {
        if (t->lines) {
            place_->chart.first_line = 0;
            show_cursor();
        } else {  // a name begins with everything marked
            place_->edit.put(t->text, 0, false);
            place_->edit.put(t->text, t->text.size(), true);
        }
    }
}

void ChartScreen::show_way(std::size_t number) {
    const std::size_t rows = places().ways.size();
    if (rows == 0) {
        return;  // the panel shows something else now
    }
    std::size_t& first = place_->chart.first_way;
    first = std::min(first, number);
    if (number >= first + rows) {
        first = number + 1 - rows;
    }
}

void ChartScreen::step_focus(int by) {
    // The next way may be one that has no room in the panel now.
    if (const ChartStation* s = chosen(); s != nullptr && place_->focus >= kWay && place_->focus < kWay + 20) {
        const int next = place_->focus - kWay + by;
        if (s->kind != StationKind::choice && next >= 0 && next < static_cast<int>(s->ways.size())) {
            show_way(static_cast<std::size_t>(next));
            put_focus(kWay + next);
            return;
        }
    }
    const std::vector<Spot> all = spots();
    const auto count = static_cast<int>(all.size());
    int at = static_cast<int>(std::ranges::find(all, place_->focus, &Spot::id) - all.begin());
    if (at == count) {
        at = by > 0 ? -1 : 0;
    }
    for (int n = 0; n < count; ++n) {
        at = (at + by + count) % count;
        if (all[static_cast<std::size_t>(at)].enabled) {
            put_focus(all[static_cast<std::size_t>(at)].id);
            return;
        }
    }
}

// The nearest spot in the direction of an arrow; what lies beside the way counts three times.
bool ChartScreen::move_focus(int right, int down) {
    const std::vector<Spot> all = spots();
    const auto from = std::ranges::find(all, place_->focus, &Spot::id);
    if (from == all.end()) {
        step_focus(1);
        return true;
    }
    const render::Point a = middle(from->rect);
    std::int32_t least = std::numeric_limits<std::int32_t>::max();
    int best = 0;
    for (const Spot& s : all) {
        const render::Point b = middle(s.rect);
        const std::int32_t along = (b.x - a.x) * right + (b.y - a.y) * down;
        const std::int32_t beside = std::abs((b.x - a.x) * down) + std::abs((b.y - a.y) * right);
        if (s.id != from->id && s.enabled && along > 2 && along + 3 * beside < least) {
            least = along + 3 * beside;
            best = s.id;
        }
    }
    if (best != 0) {
        put_focus(best);
    }
    return best != 0;
}

// The keys never stand on what is not shown now.
void ChartScreen::keep_in_sight() {
    if (chosen() == nullptr && !chart().stations.empty()) {
        const std::string& first = chart().start.empty() ? std::string{} : chart().start.back().to;
        place_->chart.station = first.empty() ? chart().stations.front().id : first;
    }
    const auto seen = [&] {
        const std::vector<Spot> all = spots();
        const auto at = std::ranges::find(all, place_->focus, &Spot::id);
        return at != all.end() && at->enabled;
    };
    if (seen()) {
        return;
    }
    // Where one thing is shown at a time, the part the keys are at comes into sight.
    const int f = place_->focus;
    const Places at = places();
    if (f >= kStationTitle && f < kCampaignTitle && at.station.w == 0) {
        place_->chart.tab = Tab::station;
    } else if (f >= kCampaignTitle && at.campaign.w == 0) {
        place_->chart.tab = Tab::campaign;
    } else if (f >= kChart && f < kPart && at.chart.w == 0) {
        place_->chart.tab = Tab::chart;
    }
    if (!seen()) {
        const Places now = places();
        put_focus(now.chart.w > 0 ? kChart : now.station.w > 0 ? kStationTitle : kCampaignTitle);
    }
}

void ChartScreen::canvas_changed() {
    seen_way_.reset();
    other_opens();
    keep_in_sight();
    show_station();
    show_cursor();
}

void ChartScreen::choose(std::string_view station) {
    if (chart().find(station) == nullptr || place_->chart.station == station) {
        return;
    }
    desk_->work->finish_typing();
    place_->chart.station = station;
    place_->chart.page = place_->chart.answer = place_->chart.first_line = place_->chart.first_way = 0;
    place_->edit = TextEdit{};
    show_station();
}

void ChartScreen::show_station() {
    const Places at = places();
    if (at.chart.w == 0) {
        return;
    }
    ChartPlace& place = place_->chart;
    const std::string& seen = place.pick ? place.aim : place.station;
    const View& v = view(at);
    if (at.list) {
        const std::int32_t pitch = at.font->pitch() + kListGap;
        const auto line = std::ranges::find_if(v.order, [&](std::size_t i) { return chart().stations[i].id == seen; });
        const std::int32_t top = static_cast<std::int32_t>(line - v.order.begin()) * pitch;
        const std::int32_t rows = at.chart.h / pitch * pitch;
        const std::int32_t whole = static_cast<std::int32_t>(v.order.size()) * pitch;
        place.scroll.y = std::min(std::clamp(place.scroll.y, std::max(top + pitch - rows, 0), top),
                                  std::max(whole - rows, 0));  // no empty lines below hidden ones (#2575)
        return;
    }
    const auto station = std::ranges::find(chart().stations, seen, &ChartStation::id);
    if (station == chart().stations.end()) {
        return;
    }
    const render::Rect card = v.drawing.cards[static_cast<std::size_t>(station - chart().stations.begin())];
    // Some room round the card, so that its ways are seen, too.
    const auto along = [](std::int32_t scroll, std::int32_t from, std::int32_t size, std::int32_t room,
                          std::int32_t whole) {
        constexpr std::int32_t kRound = 40;
        const std::int32_t round = std::min(kRound, std::max((room - size) / 2, 0));
        if (whole <= room) {
            return std::int32_t{0};
        }
        return std::clamp(std::clamp(scroll, from + size + round - room, from - round), 0, whole - room);
    };
    place.scroll = {along(place.scroll.x, card.x, card.w, at.chart.w, v.drawing.size.w),
                    along(place.scroll.y, card.y, card.h, at.chart.h, v.drawing.size.h)};
}

// The arrows: the nearest card in this direction, in the list the next line.
void ChartScreen::walk(int right, int down) {
    ChartPlace& place = place_->chart;
    std::string& at = place.pick ? place.aim : place.station;
    const Places now = places();
    std::string to;
    if (now.list) {
        const View& v = view(now);
        const auto line = std::ranges::find_if(v.order, [&](std::size_t i) { return chart().stations[i].id == at; });
        const std::ptrdiff_t next = (line == v.order.end() ? 0 : line - v.order.begin()) + down;
        if (next >= 0 && next < std::ssize(v.order)) {
            to = chart().stations[v.order[static_cast<std::size_t>(next)]].id;
        }
    } else if (const ChartStation* from = chart().find(at)) {
        int least = std::numeric_limits<int>::max();
        for (const ChartStation& s : chart().stations) {
            const int x = s.cell.column - from->cell.column, y = s.cell.row - from->cell.row;
            const int along = x * right + y * down, beside = std::abs(x * down) + std::abs(y * right);
            if (along > 0 && along + 3 * beside < least) {
                least = along + 3 * beside;
                to = s.id;
            }
        }
    }
    if (to.empty()) {
        return;
    }
    if (place.pick) {
        place.aim = to;
        show_station();
    } else {
        choose(to);
    }
}

void ChartScreen::show_tab(Tab tab) {
    end_pick();
    place_->chart.tab = tab;
    const Places at = places();
    put_focus(tab == Tab::chart && at.chart.w > 0 ? kChart : tab == Tab::campaign ? kCampaignTitle : kStationTitle);
    show_station();
}

void ChartScreen::next_tab(int by) {
    const Places at = places();
    if (at.tabs.empty()) {  // everything is in sight: from part to part
        const int f = place_->focus;
        const int now = f >= kCampaignTitle ? 2 : f >= kStationTitle ? 1 : 0;
        put_focus(std::array{kChart, kStationTitle, kCampaignTitle}[static_cast<std::size_t>((now + by + 3) % 3)]);
        return;
    }
    const int first = 3 - static_cast<int>(at.tabs.size());
    const int now = std::max(static_cast<int>(place_->chart.tab), first) - first;
    const int count = 3 - first;
    show_tab(static_cast<Tab>(first + (now + by + count) % count));
}

// ---- what is done ---------------------------------------------------------------------------------------------------

// After a step: the station it is about, or why nothing was done.
void ChartScreen::after(const editor::Work::Did& did, bool look) {
    leave_anyway_ = play_anyway_ = false;
    if (!did.fault.en.empty()) {
        tell(said(did.fault));
        return;
    }
    tell({});
    point_ = 0;
    if (look && chart().find(did.station) != nullptr) {
        place_->chart.station = did.station;
        place_->chart.page = place_->chart.answer = place_->chart.first_line = place_->chart.first_way = 0;
    }
    keep_in_sight();
    show_station();
    if (takes_text()) {
        place_->edit = TextEdit{};
        show_cursor();
    }
}

void ChartScreen::begin_pick(const WayRef& way) {
    desk_->work->finish_typing();  // the chart may be read anew by it
    const ChartWay* w = editor::find_way(chart(), way);
    if (w == nullptr) {
        return;
    }
    tell({});
    if (!way.station.empty()) {
        choose(way.station);
    }
    ChartPlace& place = place_->chart;
    place.pick = way;
    place.aim = !w->to.empty() ? w->to : !way.station.empty() ? way.station : place.station;
    if (places().chart.w == 0) {
        place.tab = Tab::chart;
    }
    put_focus(kChart);
    show_station();
}

void ChartScreen::end_pick() {
    const std::optional<WayRef> pick = std::exchange(place_->chart.pick, std::nullopt);
    if (!pick) {
        return;
    }
    // Back to where the way is listed.
    const bool start = pick->station.empty();
    const Places at = places();
    if (!start || at.campaign.w > 0 || at.frame.panel == 0) {
        if (at.frame.panel == 0) {
            place_->chart.tab = start ? Tab::campaign : Tab::station;
        }
        const int row = (start ? kStart : kWay) + static_cast<int>(pick->way);
        if (!start) {
            show_way(pick->way);
        }
        const std::vector<Spot> all = spots();
        put_focus(std::ranges::find(all, row, &Spot::id) != all.end() ? row : kChart);
        keep_in_sight();
    }
}

void ChartScreen::lead_to(const WayRef& way, std::string_view station) {
    const std::string to{station};
    const auto did =
        desk_->work->change_chart(say({"a way", "ein Weg"}), [&](const ChartEdit& edit) { return edit.lead(way, to); });
    after(did, false);
    if (did.fault.en.empty()) {
        end_pick();
    }
}

void ChartScreen::add(StationKind kind, std::optional<render::Point> at) {
    constexpr std::array<Bilingual, 4> kSteps{{{"a new map", "eine neue Karte"},
                                               {"a new scene", "eine neue Szene"},
                                               {"a new choice", "eine neue Entscheidung"},
                                               {"a new ending", "ein neues Ende"}}};
    const std::string step = say(kSteps[std::min(static_cast<std::size_t>(kind), kSteps.size() - 1)]);
    editor::Work& desk = *desk_->work;
    std::optional<WayRef> way = place_->chart.pick;
    std::string behind = place_->chart.station;
    std::optional<editor::Cell> cell;
    if (at) {  // let go over the chart: inside a line, behind a card, or at a free place
        way = way_under(*at);
        if (const auto card = station_under(*at)) {
            behind = *card;
        } else if (const Places now = places(); !way && !now.list) {
            const View& v = view(now);
            const render::Point corner = corner_of(now, place_->chart);
            cell = v.drawing.cell_at({at->x - corner.x, at->y - corner.y}, kChartDetails[v.shown]);
            if (const auto free = ChartEdit{desk.document(), chart()}.way_for(kind, behind)) {
                way = *free;
            }
        }
    }
    const auto did = way ? desk.add_station(step, kind, *way, cell) : desk.add_station(step, kind, behind);
    if (did.fault.en.empty()) {
        place_->chart.pick.reset();
    }
    after(did);
}

void ChartScreen::zoom_cards(int by, std::optional<render::Point> about) {
    const Places at = places();
    if (at.list || at.chart.w == 0) {
        return;
    }
    const std::size_t before = view(at).shown;
    const int now = std::clamp(static_cast<int>(before) + by, 0, static_cast<int>(kChartDetails.size()) - 1);
    ChartPlace& place = place_->chart;
    if (now == static_cast<int>(before)) {
        return;
    }
    const render::Point point = about.value_or(middle(at.chart));
    const ChartDetail &old = kChartDetails[before], &next = kChartDetails[static_cast<std::size_t>(now)];
    place.detail = now;
    // What is under the pointer stays there, as far as the chart goes.
    const auto same = [](std::int32_t scroll, std::int32_t place_in, std::int32_t margin, std::int32_t was,
                         std::int32_t is, std::int32_t room, std::int32_t whole) {
        const std::int32_t in_chart = scroll + place_in - margin;
        return std::clamp(in_chart * is / was + margin - place_in, 0, std::max(whole - room, 0));
    };
    const render::Size whole = view(at).drawing.size;
    place.scroll = {same(place.scroll.x, point.x - at.chart.x, kChartMargin.w, old.card.w + old.gap.w,
                         next.card.w + next.gap.w, at.chart.w, whole.w),
                    same(place.scroll.y, point.y - at.chart.y, kChartMargin.h, old.card.h + old.gap.h,
                         next.card.h + next.gap.h, at.chart.h, whole.h)};
    if (!about) {
        show_station();
    }
}

void ChartScreen::next_point() {
    desk_->work->finish_typing();  // while typing there is no list
    const std::vector<Point>& all = work().points();
    if (all.empty()) {
        return;
    }
    point_ = (point_ + 1) % all.size();
    tell({});
    place_->chart.pick.reset();
    show_point_station(all[point_].station);
}

// The station of a point, on the page that shows it.
void ChartScreen::show_point_station(std::string station) {
    if (chart().find(station) != nullptr) {
        choose(station);
        if (places().chart.w == 0) {
            show_tab(Tab::station);
        }
    }
    show_station();
    keep_in_sight();
}

// What a point is about: a way asks for its target, a text gets the cursor.
void ChartScreen::show_target(const editor::Target& target) {
    using Where = editor::Target::Where;
    if (target.where == Where::way) {
        begin_pick({target.station, target.number});
        if (place_->chart.pick) {
            return;
        }
    }
    if (target.where == Where::campaign) {
        place_->chart.tab = Tab::campaign;
        put_focus(kCampaignTitle);
        keep_in_sight();
        return;
    }
    show_point_station(target.station);
    const ChartStation* s = chosen();
    const bool text = target.where == Where::title || target.where == Where::page || target.where == Where::answer;
    if (s == nullptr || s->id != target.station || !text) {
        return;
    }
    desk_->work->finish_typing();
    ChartPlace& place = place_->chart;
    place.tab = Tab::station;
    if (target.where == Where::page && s->kind != StationKind::choice) {
        place.page = std::min(target.number, std::max(s->pages, std::size_t{1}) - 1);
    }
    put_focus(kChart);  // the text of another page begins with a cursor of its own
    put_focus(target.where == Where::title  ? kStationTitle
              : target.where == Where::page ? kPage
                                            : kReply + static_cast<int>(target.number));
    keep_in_sight();
}

Transition ChartScreen::show(const editor::Target& target) {
    if (!can_show(work(), target)) {  // its station at least, and the file in which it is changed
        show_point_station(target.station);
        tell(file_words(target, german()));
        return Transition::stay();
    }
    const EditorPage page = aim_at(*desk_, target);
    if (page != EditorPage::chart) {
        return change_screen(page);
    }
    place_->focus = kChart;
    show_target(*std::exchange(place_->aim, std::nullopt));
    return Transition::stay();
}

Transition ChartScreen::change_screen(EditorPage page) {
    desk_->work->finish_typing();
    place_->from_check = false;
    place_->page = page;
    place_->focus = 0;
    place_->chart.pick.reset();
    return Transition::replace(open_editor_page(art_, names_, desk_, language_, host_));
}

// The pages of the chosen map; they lead back here. Goals and events can be changed on every map, the rest not on one
// that was made by hand.
Transition ChartScreen::open_map(EditorPage page) {
    if (page == EditorPage::tasks) {
        if (place_->rules.station != place_->chart.station) {
            place_->rules = {};
            place_->rules.station = place_->chart.station;
        }
        place_->rules.from = EditorPage::chart;
        (void)desk_->work->show_map(place_->chart.station);
        return change_screen(EditorPage::rules);
    }
    if (!desk_->work->show_map(place_->chart.station)) {
        tell(say({"This map was made by hand: it is changed in its files.",
                  "Diese Karte wurde von Hand gemacht: Geändert wird sie in ihren Dateien."}));
        return Transition::stay();
    }
    place_->from_chart = true;
    place_->guide = EditorPage::chart;
    place_->after_victory = false;
    if (page == EditorPage::words) {
        place_->view = ConsoleView::words;
        page = EditorPage::console;
    }
    return change_screen(page);
}

Transition ChartScreen::open_station() {
    const ChartStation* s = chosen();
    if (s == nullptr) {
        return Transition::stay();
    }
    if (const Places at = places(); at.frame.panel == 0) {
        show_tab(Tab::station);
        return Transition::stay();
    }
    if (s->kind == StationKind::map) {
        return open_map(EditorPage::tasks);
    }
    place_->chart.tab = Tab::station;
    put_focus(s->kind == StationKind::unknown ? kStationTitle : kPage);
    keep_in_sight();
    return Transition::stay();
}

Transition ChartScreen::play() {
    editor::Work& desk = *desk_->work;
    desk.finish_typing();
    if (!desk.points().empty() && desk.points().front().kind == Advice::Kind::stop) {
        tell({});
        return Transition::stay();
    }
    // With two versions the own one is kept beside the other (#2888).
    if (!desk.rescue() && !std::exchange(play_anyway_, true)) {
        tell(say({"Not saved yet. Once more starts the test all the same; the editor goes on trying to save.",
                  "Noch nicht gespeichert. Noch einmal startet den Test trotzdem; der Editor versucht weiter zu "
                  "speichern."}));
        return Transition::stay();
    }
    return host_.play ? host_.play() : Transition::stay();
}

// Out of what was begun, to the picture, to the guide, and at last to the list.
Transition ChartScreen::back() {
    if (place_->chart.pick) {
        end_pick();
        return Transition::stay();
    }
    if (place_->from_check) {
        return change_screen(EditorPage::check);
    }
    if (places().chart.w == 0) {
        show_tab(Tab::chart);
        return Transition::stay();
    }
    if (place_->chart.from != EditorPage::chart && work().guide_fits()) {
        place_->from_chart = false;
        return change_screen(place_->chart.from);
    }
    if (const auto first = editor_parts::before_leaving(*desk_, leave_anyway_)) {
        tell(said(*first));
        return editor_parts::long_words(host_, say(editor_parts::kBoxTitle), said(*first)).value_or(Transition::stay());
    }
    return host_.leave ? host_.leave() : Transition::pop();
}

Transition ChartScreen::press(int id) {
    editor::Work& desk = *desk_->work;
    leave_anyway_ = leave_anyway_ && id == kBack;
    play_anyway_ = play_anyway_ && id == kPlay;
    if (id != kBack) {
        tell({});
    }
    const std::string station = place_->chart.station;
    const ChartStation* s = chosen();
    const auto step_back = [&](bool done, std::string_view what, const std::string& step) {
        if (done) {
            place_->chart.pick.reset();
            after({.station = station});
            tell(std::format("{} {}", what, step));
        }
        return Transition::stay();
    };
    switch (id) {
        case kBack:
            return back();
        case kUndo: {
            const std::string step = desk.undo_name();
            return step_back(desk.undo(), say({"Taken back:", "Zurückgenommen:"}), step);
        }
        case kRedo: {
            const std::string step = desk.redo_name();
            return step_back(desk.redo(), say({"Done again:", "Wiederholt:"}), step);
        }
        case kPlay:
            return play();
        case kZoom:
        case kZoom + 1:
            if (size_room_[static_cast<std::size_t>(id - kZoom)]) {
                place_->finer += id == kZoom ? -1 : 1;
            }
            return Transition::stay();
        case kRemoveTask: {
            place_->chart.pick.reset();  // its station or its number may be gone
            const bool by_hand = s != nullptr && s->by_hand;
            const std::string title = title_of(station);
            const auto did = desk.change_chart(say({"a station removed", "eine Station entfernt"}),
                                               [&](const ChartEdit& edit) { return edit.remove(station); });
            after(did);
            if (did.fault.en.empty() && by_hand) {
                tell(std::format("\"{}\" {}", title,
                                 say({"is gone, with what was made by hand in it. Undo brings it back.",
                                      "ist weg, samt dem, was darin von Hand gemacht war. Rückgängig holt es "
                                      "zurück."})));
            }
            return Transition::stay();
        }
        case kShow:
            desk.finish_typing();  // the chart may be read anew by it
            s = chosen();
            if (s != nullptr && host_.show_box) {
                const editor::Plan* plan = desk.plan_of(station);
                std::string text =
                    plan != nullptr ? plan->begin : editor::page_of(desk.document(), *s, place_->chart.page).words;
                if (s->kind == StationKind::choice) {
                    for (std::size_t i = 0; i < s->ways.size(); ++i) {
                        text += std::format("\n{}{}. {}", i == 0 ? "\n" : "", i + 1, s->ways[i].name);
                    }
                }
                return host_.show_box(title_of(station), text);
            }
            return Transition::stay();
        case kHelp:
            if (const auto help = help_of(kChart); help && art_ && art_->metal && art_->metal->help) {
                return Transition::push(std::make_unique<HelpBoxScreen>(art_->metal->help, help->first, help->second));
            }
            return Transition::stay();
        case kTakeIt:
            place_->chart.pick.reset();
            if (const editor::Words fault = desk.take_outside(); !fault.empty()) {
                tell(said(fault));
            } else {
                after({.station = station});
            }
            return Transition::stay();
        case kChooseVersion:
            return editor_parts::ask_version(*desk_, host_);
        case kKeepMine:
            tell(said(desk.keep_mine()));
            return Transition::stay();
        case kRepair:
            if (const auto pick = place_->chart.pick) {  // the defeat leads nowhere: the map is tried again
                lead_to(*pick, {});
            } else if (const Point* p = point()) {
                after(desk.repair(say({"a repair", "eine Reparatur"}), *p));
            }
            return Transition::stay();
        case kShowMe:
            if (place_->chart.pick) {
                end_pick();
            } else if (const Point* p = point()) {
                return show(desk.target_of(*p));
            }
            return Transition::stay();
        case kListAll:
            open_check(*desk_, EditorPage::chart);
            return change_screen(EditorPage::check);
        case texts_spot::kTextsPage:
            place_->texts.from = EditorPage::chart;
            return change_screen(EditorPage::texts);
        case kOverview:
            // Everything at once, and back to the cards that can be read.
            if (view(places()).shown + 1 == kChartDetails.size()) {
                place_->chart.detail = -1;
                show_station();
            } else {
                zoom_cards(static_cast<int>(kChartDetails.size()));
            }
            return Transition::stay();
        case kArrange:
            after(
                desk.change_chart(say({"tidied up", "geordnet"}), [](const ChartEdit& edit) { return edit.arrange(); }),
                false);
            return Transition::stay();
        case kGuide:
            place_->from_chart = false;
            return change_screen(EditorPage::name);
        case kPageBefore:
        case kPageAfter:
            desk.finish_typing();  // cursor and marking belong to the page before
            place_->edit = TextEdit{};
            place_->chart.page += id == kPageAfter ? std::size_t{1} : static_cast<std::size_t>(-1);
            place_->chart.first_line = 0;
            return Transition::stay();
        case kPageMore:
            after(desk.change_chart(say({"a new page", "eine neue Seite"}),
                                    [&](const ChartEdit& edit) { return edit.add_page(station); }),
                  false);
            if (const ChartStation* now = chosen(); now != nullptr && now->pages > 0) {
                place_->chart.page = now->pages - 1;
                place_->chart.first_line = 0;
            }
            return Transition::stay();
        case kPageLess:
            after(
                desk.change_chart(say({"a page removed", "eine Seite entfernt"}),
                                  [&](const ChartEdit& edit) { return edit.remove_page(station, place_->chart.page); }),
                false);
            if (const ChartStation* now = chosen(); now != nullptr && now->pages > 0) {
                place_->chart.page = std::min(place_->chart.page, now->pages - 1);
                place_->chart.first_line = 0;
            }
            return Transition::stay();
        case kAnswerMore:
            after(desk.change_chart(say({"a new answer", "eine neue Antwort"}),
                                    [&](const ChartEdit& edit) { return edit.add_answer(station); }),
                  false);
            if (const ChartStation* now = chosen(); now != nullptr && !now->ways.empty()) {
                place_->chart.answer = now->ways.size() - 1;
            }
            return Transition::stay();
        case kAnswerLess:
            place_->chart.pick.reset();
            after(desk.change_chart(
                      say({"an answer removed", "eine Antwort entfernt"}),
                      [&](const ChartEdit& edit) { return edit.remove_answer(station, place_->chart.answer); }),
                  false);
            if (const ChartStation* now = chosen(); now != nullptr && !now->ways.empty()) {
                place_->chart.answer = std::min(place_->chart.answer, now->ways.size() - 1);
            }
            return Transition::stay();
        default:
            break;
    }
    if (id >= kAdd && id < kOverview) {
        add(static_cast<StationKind>(id - kAdd));
    } else if (id >= kPart && id < kPart + 3) {
        show_tab(static_cast<Tab>(id - kPart));
    } else if (id == kResult || id == kResult + 1) {
        after(desk.change_chart(say({"how it ends", "wie es endet"}),
                                [&](const ChartEdit& edit) { return edit.set_victory(station, id == kResult); }),
              false);
    } else if (id == kPlayOn || id == kMapPlayOn) {
        const ChartStation* const map = id == kMapPlayOn ? chosen() : nullptr;
        const bool now = map != nullptr ? map->play_on : chart().play_on;
        after(desk.change_chart(
                  say({"staying after the victory", "Bleiben nach dem Sieg"}),
                  [&](const ChartEdit& edit) { return edit.set_play_on(map != nullptr ? station : "", !now); }),
              false);
    } else if (id == kLeaderBefore || id == kLeaderAfter) {
        constexpr int kCount = editor::kMostLeader + 1;
        int& leader = place_->chart.leader;
        leader = (leader + (id == kLeaderAfter ? 1 : kCount - 1)) % kCount;
    } else if (id == kMapReserve) {
        after(
            desk.change_chart(say({"a leader for the story", "ein Anführer für die Geschichte"}),
                              [&](const ChartEdit& edit) { return edit.toggle_leader(station, place_->chart.leader); }),
            false);
    } else if ((id >= kSilver && id < kGold + 3) || (id >= kPoints && id < kPoints + 3)) {
        press_award(station, id);
    } else if (id == kOwnLine) {
        after(desk.change_chart(say({"a line of your own", "eine eigene Zeile"}),
                                [&](const ChartEdit& edit) { return edit.toggle_line(station); }),
              false);
        if (const ChartStation* const now = chosen(); now != nullptr && now->own_lines == editor::OwnLines::one) {
            tell(say({"The line is there. Change its words in the table of texts.",
                      "Die Zeile ist da. Ihre Worte änderst du in der Tabelle der Texte."}));
        }
    } else if (id == kRanks) {
        after(desk.change_chart(say({"the ranks", "die Ränge"}),
                                [](const ChartEdit& edit) { return edit.toggle_ranks(); }),
              false);
        if (chart().ranks) {
            tell(
                say({"Five ranks are there. Change their names in the table of texts, their points in the file.",
                     "Fünf Ränge sind da. Ihre Namen änderst du in der Tabelle der Texte, ihre Punkte in der Datei."}));
        }
    } else if (id == kBringShips || id == kBringDesigns) {
        after(desk.toggle_fleet(say({"ships and designs", "Schiffe und Entwürfe"}), station, id == kBringDesigns),
              false);
    } else if (id == kMapBring) {
        after(desk.toggle_bring(say({"what comes along", "was mitkommt"}), station), false);
    } else if (id >= kMapPage && id < kMapPage + static_cast<int>(kMapPages)) {
        return open_map(static_cast<EditorPage>(static_cast<int>(EditorPage::who) + id - kMapPage));
    } else if (id >= kWay && id < kWay + 20) {
        begin_pick({station, static_cast<std::size_t>(id - kWay)});
    } else if (id >= kStart && id < kReadyStory) {
        begin_pick({{}, static_cast<std::size_t>(id - kStart)});
    } else if (id >= kReadyStory && id < kReadyStory + static_cast<int>(editor::kStories)) {
        place_->chart.pick.reset();
        place_->chart.detail = -1;
        place_->chart.scroll = {};
        const auto did = desk.tell_story(say({"a ready-made story", "eine fertige Geschichte"}),
                                         static_cast<editor::Story>(id - kReadyStory));
        after(did);
        if (did.fault.en.empty()) {
            tell(say({"There it is, and it can be played at once. Undo brings the story before back.",
                      "Da ist sie, und sie lässt sich gleich spielen. Rückgängig holt die Geschichte davor zurück."}));
        }
    }
    return Transition::stay();
}

// Silver, gold or the points of an ending: switched on and off, or a step less or more.
void ChartScreen::press_award(const std::string& station, int id) {
    const ChartStation* const s = chosen();
    if (s == nullptr) {
        return;
    }
    const bool points = id >= kPoints, gold = !points && id >= kGold;
    const int part = id - (points ? kPoints : gold ? kGold : kSilver);  // 0 the lamp, 1 less, 2 more
    const int now = points ? s->points : gold ? s->gold_turns : s->silver_turns;
    const int step = points ? 10 : 5;
    // A new one: silver as much as an hour of play, gold two thirds of it; an ending as much as a goal.
    constexpr int kUsualSilver = 60, kUsualPoints = 50;
    const int usual = points ? kUsualPoints
                      : gold ? (s->silver_turns > 0 ? std::max(s->silver_turns * 2 / 3, 1) : kUsualSilver * 2 / 3)
                             : kUsualSilver;
    const int value = part == 0 ? (now == 0 ? usual : 0) : std::max(now + (part == 1 ? -step : step), 1);
    after(desk_->work->change_chart(
              points ? say({"the points of the ending", "die Punkte für das Ende"}) : say({"a medal", "eine Medaille"}),
              [&](const ChartEdit& edit) {
                  // One for each difficulty is not taken away by a slip.
                  return points ? edit.set_points(station, now < 0 ? 1 : value)
                                : edit.set_medal(station, gold, now < 0 ? 1 : value);
              }),
          false);
}

// ---- keys -----------------------------------------------------------------------------------------------------------

Transition ChartScreen::chart_key(const InputEvent& e) {
    const int right = e.key == Key::right ? 1 : e.key == Key::left ? -1 : 0;
    const int down = e.key == Key::down ? 1 : e.key == Key::up ? -1 : 0;
    if (right != 0 || down != 0) {
        walk(right, down);
        return Transition::stay();
    }
    if (e.key == Key::enter || e.key == Key::space) {
        if (const auto pick = place_->chart.pick) {
            lead_to(*pick, std::string{place_->chart.aim});
            return Transition::stay();
        }
        return open_station();
    }
    if (e.key == Key::del) {  // while a way asks for its target, another station is lit than the chosen one
        return place_->chart.pick ? Transition::stay() : press(kRemoveTask);
    }
    if (e.key == Key::character && !e.ctrl && !e.alt) {
        constexpr std::string_view kLetters = "msce";
        if (const std::size_t kind = kLetters.find(e.character); kind != std::string_view::npos) {
            add(static_cast<StationKind>(kind));
        } else if (e.character == '+' || e.character == '-') {
            zoom_cards(e.character == '+' ? -1 : 1);
        }
    }
    return Transition::stay();
}

Transition ChartScreen::key(const InputEvent& e) {
    if (drag_ != Drag::none || held_) {  // the mouse holds something: Escape lets go, everything else waits
        if (e.key == Key::escape) {
            other_opens();
        }
        return Transition::stay();
    }
    keys_ = true;
    const bool letter = e.key == Key::character && e.ctrl && !e.alt;
    if (letter && (e.character == 'z' || e.character == 'y')) {
        return press(e.character == 'y' || e.shift ? kRedo : kUndo);
    }
    if (letter && (e.character == '+' || e.character == '-')) {
        return press(e.character == '+' ? kZoom : kZoom + 1);
    }
    switch (e.key) {
        case Key::escape:
            return back();
        case Key::tab:
            step_focus(e.shift ? -1 : 1);
            return Transition::stay();
        case Key::page_up:
        case Key::page_down:
            next_tab(e.key == Key::page_down ? 1 : -1);
            return Transition::stay();
        case Key::function: {
            constexpr int kHelpKey = 1, kPlayKey = 5, kTextsKey = 6, kListKey = 7, kNextKey = 8;
            if (e.number == kNextKey) {
                next_point();
            } else if (e.number == kListKey) {
                return press(kListAll);
            } else if (e.number == kTextsKey) {
                return press(texts_spot::kTextsPage);
            }
            return e.number == kHelpKey ? press(kHelp) : e.number == kPlayKey ? press(kPlay) : Transition::stay();
        }
        default:
            break;
    }
    if (place_->focus == kChart) {
        return chart_key(e);
    }
    if (takes_text()) {
        auto t = typed();
        if (e.key == Key::enter && !(t && t->lines)) {
            step_focus(1);
            return Transition::stay();
        }
        if (t) {
            const TextEdit::Did did =
                field_of(place_->focus, places())
                    .key(t->text, place_->edit, e,
                         t->title ? title_rule(text_tools(), t->most) : own_text_rule(text_tools(), t->most, t->lines),
                         text_tools());
            if (did == TextEdit::Did::changed) {
                store(*t);
            }
            if (did != TextEdit::Did::nothing) {
                show_cursor();
                return Transition::stay();
            }
        }
        if (e.key != Key::up && e.key != Key::down) {
            return Transition::stay();
        }
    }
    switch (e.key) {
        case Key::left:
        case Key::right:
            (void)move_focus(e.key == Key::right ? 1 : -1, 0);
            break;
        case Key::up:
        case Key::down:
            (void)move_focus(0, e.key == Key::down ? 1 : -1);
            break;
        case Key::enter:
        case Key::space: {
            const std::vector<Spot> all = spots();
            const auto at = std::ranges::find(all, place_->focus, &Spot::id);
            if (at == all.end() || !at->enabled) {
                return Transition::stay();
            }
            Transition next = press(at->id);
            // What a press has taken away cannot hold the keys.
            const std::vector<Spot> now = spots();
            const auto still = std::ranges::find(now, place_->focus, &Spot::id);
            if (next.kind == Transition::Kind::stay && (still == now.end() || !still->enabled)) {
                step_focus(1);
            }
            return next;
        }
        default:
            break;
    }
    return Transition::stay();
}

// ---- the mouse on the chart -----------------------------------------------------------------------------------------

render::Rect ChartScreen::card_at(const Places& at, std::size_t station) const {
    const View& v = view(at);
    if (at.list) {
        const std::int32_t pitch = at.font->pitch() + kListGap;
        const std::ptrdiff_t line = std::ranges::find(v.order, station) - v.order.begin();
        // The list is drawn by whole lines.
        return {at.chart.x, at.chart.y + (static_cast<std::int32_t>(line) - place_->chart.scroll.y / pitch) * pitch,
                at.chart.w, pitch};
    }
    return moved_by(v.drawing.cards[station], corner_of(at, place_->chart));
}

std::optional<render::Rect> ChartScreen::card(std::string_view station) const {
    const Places at = places();
    const auto s = std::ranges::find(chart().stations, station, &ChartStation::id);
    if (at.chart.w == 0 || s == chart().stations.end()) {
        return std::nullopt;
    }
    const render::Rect r = card_at(at, static_cast<std::size_t>(s - chart().stations.begin()));
    return seen_part(at).contains(middle(r)) ? std::optional{r} : std::nullopt;
}

// On the first piece of the line, close to where it begins.
render::Rect ChartScreen::plate_at(const Places& at, const ChartLine& line) const {
    const render::Point corner = corner_of(at, place_->chart);
    const render::Point a = line.corners[0], b = line.corners[1];
    const ChartDetail& d = kChartDetails[view(at).shown];
    if (d.words == 0) {
        return {corner.x + (a.x + b.x) / 2 - 5, corner.y + (a.y + b.y) / 2 - 5, 10, 10};
    }
    constexpr std::int32_t kHigh = 13, kEdges = 10, kArrow = 14;
    const bool start = line.way.station.empty(), across = a.y == b.y;
    const std::int32_t most = start ? kChartMargin.w - kArrow - 2 : across ? d.gap.w - kArrow : d.card.w;
    const std::string word = plate_word(line.way, most - kEdges);
    const std::int32_t w = word.empty() ? 12 : plate_width(art_.get())(word) + kEdges;
    if (start) {
        return {corner.x + std::max(b.x - kArrow - w, 2), corner.y + b.y - kHigh / 2 - 1, w, kHigh};
    }
    return across ? render::Rect{corner.x + a.x + 1, corner.y + a.y - kHigh / 2, w, kHigh}
                  : render::Rect{corner.x + a.x - w / 2, corner.y + a.y + 2, w, kHigh};
}

std::optional<render::Rect> ChartScreen::plate(const WayRef& way) const {
    const Places at = places();
    if (at.chart.w == 0 || at.list) {
        return std::nullopt;
    }
    const std::vector<ChartLine>& all = view(at).drawing.lines;
    const auto line = std::ranges::find(all, way, &ChartLine::way);
    return line != all.end() ? std::optional{plate_at(at, *line)} : std::nullopt;
}

std::optional<render::Point> ChartScreen::socket(const WayRef& way) const {
    const Places at = places();
    if (at.chart.w == 0 || at.list) {
        return std::nullopt;
    }
    const std::vector<ChartSocket>& all = view(at).drawing.sockets;
    const auto found = std::ranges::find(all, way, &ChartSocket::way);
    if (found == all.end()) {
        return std::nullopt;
    }
    const render::Point corner = corner_of(at, place_->chart);
    return render::Point{corner.x + found->at.x, corner.y + found->at.y};
}

std::optional<std::string> ChartScreen::station_under(render::Point at) const {
    const Places now = places();
    if (!seen_part(now).contains(at)) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < chart().stations.size(); ++i) {
        if (card_at(now, i).contains(at)) {
            return chart().stations[i].id;
        }
    }
    return std::nullopt;
}

// The smallest cards have no room for the ways of a choice with several answers: they lie on each other, so none of
// them can be taken there.
bool ChartScreen::crowded(const Places& at, std::string_view station) const {
    const ChartStation* s = kChartDetails[view(at).shown].words == 0 ? chart().find(station) : nullptr;
    return s != nullptr && s->kind == StationKind::choice && s->ways.size() > 1;
}

// The plate of a way at a point; the last one lies on top.
std::optional<WayRef> ChartScreen::plate_under(render::Point at) const {
    const Places now = places();
    if (now.list || !now.chart.contains(at)) {
        return std::nullopt;
    }
    for (const ChartLine& line : view(now).drawing.lines | std::views::reverse) {
        if (!crowded(now, line.way.station) && plate_at(now, line).contains(at)) {
            return line.way;
        }
    }
    return std::nullopt;
}

// The plate of a way, else one of its lines.
std::optional<WayRef> ChartScreen::way_under(render::Point at) const {
    const Places now = places();
    if (now.list || !now.chart.contains(at)) {
        return std::nullopt;
    }
    const View& v = view(now);
    const render::Point corner = corner_of(now, place_->chart);
    if (const auto word = plate_under(at)) {
        return word;
    }
    for (const ChartLine& line : v.drawing.lines) {
        for (std::size_t i = 0; i + 1 < line.corners.size(); ++i) {
            const render::Point a = line.corners[i], b = line.corners[i + 1];
            constexpr std::int32_t kNear = 4;
            const render::Rect r{corner.x + std::min(a.x, b.x) - kNear, corner.y + std::min(a.y, b.y) - kNear,
                                 std::abs(a.x - b.x) + 2 * kNear, std::abs(a.y - b.y) + 2 * kNear};
            if (r.contains(at)) {
                return line.way;
            }
        }
    }
    return std::nullopt;
}

void ChartScreen::press_on_chart(render::Point at, int /*clicks*/) {
    pressed_ = pointer_ = at;
    moved_ = false;
    dragged_.clear();
    pulled_.reset();
    drag_ = Drag::view;
    if (place_->chart.pick || places().list) {
        return;  // a click chooses, a drag moves the picture
    }
    const Places now = places();
    const render::Point corner = corner_of(now, place_->chart);
    // The word that lies there, else the nearest edge: with many answers they are close together.
    std::optional<WayRef> way = plate_under(at);
    const bool word = way.has_value();
    std::int32_t least = std::numeric_limits<std::int32_t>::max();
    for (const ChartSocket& s : view(now).drawing.sockets) {
        const std::int32_t x = std::abs(corner.x + s.at.x - at.x), y = std::abs(corner.y + s.at.y - at.y);
        if (!word && x <= kReach && y <= kReach && x + y < least) {
            least = x + y;
            way = s.way;
        }
    }
    // What is under the pointer stays there: the picture must not scroll while the button is held.
    const render::Point scroll = place_->chart.scroll;
    if (way) {
        pulled_ = way;
        drag_ = Drag::way;
        choose(way->station);
        if (crowded(now, way->station)) {
            pulled_.reset();  // the card is chosen, and nothing is held
        }
    } else if (const auto station = station_under(at)) {
        choose(*station);
        dragged_ = *station;
        drag_ = Drag::card;
    }
    place_->chart.scroll = scroll;
}

void ChartScreen::drag_on_chart(render::Point at) {
    moved_ = moved_ || std::abs(at.x - pressed_.x) > kFirstMove || std::abs(at.y - pressed_.y) > kFirstMove;
    if (drag_ == Drag::view && moved_) {
        const Places now = places();
        const View& v = view(now);
        ChartPlace& place = place_->chart;
        const std::int32_t rows =
            now.list ? static_cast<std::int32_t>(v.order.size()) * (now.font->pitch() + kListGap) : v.drawing.size.h;
        const std::int32_t columns = now.list ? 0 : v.drawing.size.w;
        place.scroll = {std::clamp(place.scroll.x + pointer_.x - at.x, 0, std::max(columns - now.chart.w, 0)),
                        std::clamp(place.scroll.y + pointer_.y - at.y, 0, std::max(rows - seen_part(now).h, 0))};
    }
    pointer_ = at;
}

Transition ChartScreen::drop_on_chart(render::Point at) {
    const Drag drag = std::exchange(drag_, Drag::none);
    if (drag == Drag::way && !pulled_) {
        return Transition::stay();  // the answers of a choice too small to be told apart
    }
    const auto under = station_under(at);
    if (!moved_) {
        if (const auto pick = place_->chart.pick) {
            if (under) {
                lead_to(*pick, *under);
            }
        } else if (drag == Drag::way && pulled_) {
            begin_pick(*pulled_);
        } else if (under) {
            choose(*under);
        } else if (const auto way = way_under(at)) {
            begin_pick(*way);
        }
        return Transition::stay();
    }
    if (drag == Drag::way && pulled_) {
        if (under) {
            lead_to(*pulled_, *under);
        } else {
            tell(say({"Let go over the station the way shall lead to.",
                      "Lass über der Station los, zu der der Weg führen soll."}));
        }
    } else if (drag == Drag::card && places().chart.contains(at)) {
        const Places now = places();
        const View& v = view(now);
        const render::Point corner = corner_of(now, place_->chart);
        const editor::Cell cell = v.drawing.cell_at({at.x - corner.x, at.y - corner.y}, kChartDetails[v.shown]);
        after(desk_->work->change_chart(say({"a station moved", "eine Station verschoben"}),
                                        [&](const ChartEdit& edit) { return edit.move(dragged_, cell); }));
    }
    return Transition::stay();
}

// ---- input ----------------------------------------------------------------------------------------------------------

// The switch for larger boxes changes the letters and lines without another canvas.
void ChartScreen::follow_look() {
    const bool large = access_look().large_boxes;
    if (std::exchange(large_letters_, large) != large) {
        canvas_changed();
    }
}

Transition ChartScreen::handle(const InputEvent& e) {
    follow_look();
    using Type = InputEvent::Type;
    if (e.type == Type::key_down) {
        return key(e);
    }
    if (e.type == Type::mouse_move) {
        keys_ = false;
        seen_way_ = way_under(e.pos);
        if (seen_way_ && station_under(e.pos)) {
            seen_way_.reset();
        }
        if (drag_ != Drag::none) {
            drag_on_chart(e.pos);
            return Transition::stay();
        }
    }
    if (drag_ != Drag::none) {
        return e.type == Type::mouse_up && e.button == MouseButton::left ? drop_on_chart(e.pos) : Transition::stay();
    }
    // A text that is being marked, then the button that is held.
    if (const auto t = typed()) {
        const TypedField field = field_of(place_->focus, places());
        if (place_->edit.mouse(e, field.rect, t->text, [&](render::Point at) {
                return field.place_at(t->text, place_->edit, place_->chart.first_line, at);
            })) {
            show_cursor();
            return Transition::stay();
        }
    }
    const std::vector<Spot> all = spots();
    const auto under = std::ranges::find_if(all, [&](const Spot& s) { return s.rect.contains(e.pos); });
    if (held_) {
        if (e.type == Type::mouse_move) {
            inside_ = under != all.end() && under->id == *held_;
            pointer_ = e.pos;
        } else if (e.type == Type::mouse_up && e.button == MouseButton::left) {
            const int id = *std::exchange(held_, std::nullopt);
            inside_ = false;
            if (under != all.end() && under->id == id && under->enabled) {
                return press(id);
            }
            if (id >= kAdd && id < kOverview && under != all.end() && under->id == kChart) {
                add(static_cast<StationKind>(id - kAdd), e.pos);  // carried onto the chart
            }
        }
        return Transition::stay();
    }
    if (e.type == Type::mouse_wheel) {
        const Places at = places();
        if (at.chart.contains(e.pos) && at.list) {
            const std::int32_t pitch = at.font->pitch() + kListGap;
            const std::int32_t rows = static_cast<std::int32_t>(chart().stations.size()) * pitch;
            place_->chart.scroll.y = std::clamp(place_->chart.scroll.y - 3 * e.wheel * pitch, 0,
                                                std::max(rows - at.chart.h / pitch * pitch, 0));
        } else if (at.chart.contains(e.pos)) {
            zoom_cards(e.wheel > 0 ? -1 : e.wheel < 0 ? 1 : 0, e.pos);
        } else if (const auto t = typed(); t && t->lines && at.area.contains(e.pos)) {
            const std::size_t count = field_of(kPage, at).all_lines(t->text).size();
            const std::int64_t lowest = count > at.area_rows ? static_cast<std::int64_t>(count - at.area_rows) : 0;
            place_->chart.first_line = static_cast<std::size_t>(
                std::clamp<std::int64_t>(static_cast<std::int64_t>(place_->chart.first_line) - e.wheel, 0, lowest));
        }
        return Transition::stay();
    }
    if (e.type != Type::mouse_down) {
        return Transition::stay();
    }
    keys_ = false;
    if (e.button == MouseButton::right) {  // an explanation, and beside everything one page back
        if (const auto help = under != all.end() ? help_of(under->id) : std::nullopt;
            help && art_ && art_->metal && art_->metal->help) {
            return Transition::push(std::make_unique<HelpBoxScreen>(art_->metal->help, help->first, help->second));
        }
        if (under == all.end() && places().status.contains(e.pos)) {  // the whole sentence at the bottom
            if (auto box = editor_parts::sentence_box(art_.get(), german(), status())) {
                return Transition::push(std::move(box));
            }
        }
        return under == all.end() ? back() : Transition::stay();
    }
    if (e.button != MouseButton::left || under == all.end() || !under->enabled) {
        return Transition::stay();
    }
    switch (under->kind) {
        case Spot::Kind::button:
        case Spot::Kind::key:
            held_ = under->id;
            inside_ = true;
            pointer_ = e.pos;  // else a carried card would begin where the chart was clicked last (#2582)
            break;
        case Spot::Kind::text:
        case Spot::Kind::area: {
            const std::size_t first = place_->chart.first_line;
            put_focus(under->id);
            place_->chart.first_line = first;  // the line under the pointer stays there (#2571)
            if (const auto t = typed()) {
                const TypedField field = field_of(place_->focus, places());
                (void)place_->edit.mouse(e, field.rect, t->text, [&](render::Point at) {
                    return field.place_at(t->text, place_->edit, place_->chart.first_line, at);
                });
            }
            break;
        }
        case Spot::Kind::map: {
            put_focus(kChart);
            constexpr int kDouble = 2;
            if (e.clicks == kDouble && !place_->chart.pick && station_under(e.pos) == place_->chart.station) {
                return open_station();
            }
            press_on_chart(e.pos, e.clicks);
            break;
        }
        case Spot::Kind::field:
        case Spot::Kind::lamp: {
            const int id = under->id;
            put_focus(id);
            return press(id);
        }
    }
    return Transition::stay();
}

MarkFields ChartScreen::mark_fields() const {
    MarkFields out;
    const std::vector<Spot> all = spots();
    const auto at = std::ranges::find(all, place_->focus, &Spot::id);
    if (at != all.end() && at->kind != Spot::Kind::text && at->kind != Spot::Kind::area &&
        at->kind != Spot::Kind::map) {
        out.chosen = at->rect;
        out.light = MarkLight::metal;
        out.own_light = at->kind == Spot::Kind::field;
    }
    return out;
}

std::int64_t ChartScreen::shown_page() const {
    constexpr std::int64_t kOfPage = 8;
    return static_cast<std::int64_t>(EditorPage::chart) * kOfPage + static_cast<std::int64_t>(place_->chart.tab) +
           (place_->chart.pick ? 4 : 0);
}

std::optional<std::size_t> ChartScreen::stepped_line() const {
    const int at = place_->focus;
    const bool steps = at == kUndo || at == kRedo || at == kZoom || at == kZoom + 1 ||
                       (at >= kPageBefore && at <= kPageLess) || (at >= kAdd && at <= kArrange);
    return steps ? std::optional{static_cast<std::size_t>(at)} : std::nullopt;
}

Transition ChartScreen::tick() {
    ++ticks_;
    if (note_ticks_ > 0 && --note_ticks_ == 0) {
        note_.clear();
    }
    desk_->work->tick(1000 / ScreenStack::kTicksPerSecond);
    if (const editor::Words note = desk_->work->take_note(); !note.empty()) {
        tell(said(note));
        // Nobody is taken out of a text he is writing.
        if (auto box = desk_->work->typing()
                           ? std::nullopt
                           : editor_parts::long_words(host_, say(editor_parts::kBoxTitle), said(note))) {
            return std::move(*box);
        }
    }
    if (ticks_ % static_cast<std::uint32_t>(kLookOutsideTicks) == 0) {
        desk_->work->look_outside();
    }
    if (ticks_ % kLookAheadTicks == 0 && drag_ == Drag::none && !held_) {
        (void)desk_->work->look_at_next_map();
    }
    auto version = editor_parts::on_two_versions(*desk_, host_, [this](int id) { return press(id); });
    return version ? std::move(*version) : Transition::stay();
}

ClickSound ChartScreen::click_sound(render::Point at) const {
    const std::vector<Spot> all = spots();
    const auto under = std::ranges::find_if(all, [&](const Spot& s) { return s.rect.contains(at); });
    if (under == all.end() || !under->enabled) {
        return ClickSound::none;
    }
    if (under->kind == Spot::Kind::map) {
        return station_under(at) || way_under(at) ? ClickSound::field : ClickSound::none;
    }
    return under->kind == Spot::Kind::button || under->kind == Spot::Kind::key ? ClickSound::button : ClickSound::field;
}

bool ChartScreen::drag_from(render::Point press) const {
    const std::vector<Spot> all = spots();
    return std::ranges::any_of(all, [&](const Spot& s) {
        return (s.kind == Spot::Kind::text || s.kind == Spot::Kind::area || s.kind == Spot::Kind::map ||
                (s.id >= kAdd && s.id < kOverview)) &&
               s.rect.contains(press);
    });
}

void ChartScreen::other_opens() {
    place_->edit.end_drag();
    held_.reset();
    inside_ = false;
    drag_ = Drag::none;
    pulled_.reset();
}

// ---- explanations ---------------------------------------------------------------------------------------------------

std::optional<std::pair<std::string, std::string>> ChartScreen::help_of(int id) const {
    struct Help {
        int from, to;
        Bilingual title, text;
    };
    constexpr std::array kTexts{
        Help{kChart,
             kChart,
             {"The story", "Die Geschichte"},
             {"Every card is a station of your campaign, the lines are the ways between them. Click a card to change "
              "it at the right, drag it to another place. Drag a line from the edge of a card to the station it shall "
              "lead to, or click its word. The lamp of a card is yellow or red when something is missing; the line at "
              "the bottom says what. With the keys: arrows, Enter, M for a map, S for a scene, C for a choice, E for "
              "an ending, Delete.",
              "Jedes Feld im Bild ist eine Station deiner Kampagne, die Linien sind die Wege dazwischen. Klicke eine "
              "Station an, um sie rechts zu ändern, oder ziehe sie an eine andere Stelle. Ziehe eine Linie vom Rand "
              "einer Station dorthin, wohin sie führen soll, oder klicke ihr Wort an. Die Lampe einer Station wird "
              "gelb oder rot, wenn etwas fehlt; die Zeile unten sagt, was. Mit Tasten: Pfeile, Enter, M für eine "
              "Karte, S für eine Szene, C für eine Entscheidung, E für ein Ende, Entf."}},
        Help{kAdd,
             kAdd,
             {"A map", "Eine Karte"},
             {"Puts a new map behind the chosen station. What came after it comes after the new map. You can also drag "
              "the button onto a line. It has a galaxy, an opponent and a goal at once.",
              "Setzt eine neue Karte hinter die gewählte Station. Was danach kam, kommt nach der neuen Karte. Du "
              "kannst den Knopf auch auf eine Linie ziehen. Galaxie, Gegner und Ziel hat sie sofort."}},
        Help{kAdd + 1,
             kAdd + 1,
             {"A scene", "Eine Szene"},
             {"Tells something between two maps, on one page or several. The story can begin with one, too.",
              "Erzählt etwas zwischen zwei Karten, auf einer Seite oder mehreren. Auch der Anfang der Geschichte kann "
              "eine Szene sein."}},
        Help{kAdd + 2,
             kAdd + 2,
             {"A choice", "Eine Entscheidung"},
             {"The player decides how the story goes on. It begins with two answers that lead to the same station; "
              "choose for each where it leads.",
              "Der Spieler entscheidet, wie es weitergeht. Am Anfang führen beide Antworten zur selben Station; wähle "
              "für jede, wohin sie führt."}},
        Help{kAdd + 3,
             kAdd + 3,
             {"An ending", "Ein Ende"},
             {"Ends the way it stands on. Behind a map it becomes the ending for a defeat, behind a choice that of "
              "the last answer. A story can have several.",
              "Beendet den Weg, an dem es steht. Hinter einer Karte wird es das Ende für eine Niederlage, hinter "
              "einer Entscheidung das der letzten Antwort. Eine Geschichte kann mehrere haben."}},
        Help{kOverview,
             kOverview,
             {"Overview", "Übersicht"},
             {"Shows as many stations as possible, and once more the cards again. The wheel of the mouse does it step "
              "by step, plus and minus too.",
              "Zeigt so viele Stationen wie möglich, und noch einmal gedrückt wieder die Bilder. Das Mausrad tut es "
              "Schritt für Schritt, Plus und Minus auch."}},
        Help{kArrange,
             kArrange,
             {"Tidy up", "Ordnen"},
             {"Puts all stations in order, from the beginning at the left to the endings at the right.",
              "Stellt alle Stationen der Reihe nach auf, vom Anfang links bis zu den Enden rechts."}},
        Help{kWay,
             kWay + 19,
             {"A way", "Ein Weg"},
             {"Where the story goes on from here. Press it, then choose a station in the picture, or add a new one "
              "there. A map that is lost without a way of its own is tried again.",
              "Wohin die Geschichte von hier weitergeht. Drücke darauf und wähle dann eine Station im Bild, oder nimm "
              "dort eine neue. Eine verlorene Karte ohne eigenen Weg wird noch einmal versucht."}},
        Help{kStart,
             kStart + 19,
             {"The beginning", "Der Anfang"},
             {"The station the story begins with. Press it and add a scene, and that stands before everything else.",
              "Die Station, mit der die Geschichte beginnt. Drücke darauf und nimm eine Szene, dann steht sie vor "
              "allem anderen."}},
        Help{kReadyStory,
             kReadyStory + static_cast<int>(editor::kStories) - 1,
             {"Ready-made stories", "Fertige Geschichten"},
             {"Each is a whole campaign that can be played at once. Your first map stays in it, all other stations "
              "make room. Undo brings them back.",
              "Jede ist eine ganze Kampagne, die sich gleich spielen lässt. Deine erste Karte bleibt darin, alle "
              "anderen Stationen machen Platz. Rückgängig holt sie zurück."}},
        Help{
            kGuide,
            kGuide,
            {"The guide", "Der Assistent"},
            {"Leads through a campaign of one map, page by page. With several maps this picture is the place for them.",
             "Führt Seite für Seite durch eine Kampagne mit einer Karte. Für mehrere Karten ist dieses Bild da."}},
        Help{kMapPage,
             kMapPage + 3,
             {"This map", "Diese Karte"},
             {"Opens a page of this map: who plays, the galaxy, the goals or the words. BACK leads to this picture "
              "again.",
              "Öffnet eine Seite dieser Karte: wer spielt, die Galaxie, die Ziele oder den Text. ZURÜCK führt wieder "
              "zu diesem Bild."}},
        Help{kPageBefore,
             kPageLess,
             {"Pages", "Seiten"},
             {"The arrows turn the pages, plus adds one, minus takes away the one you see.",
              "Die Pfeile blättern, Plus fügt eine Seite an, Minus nimmt die weg, die du siehst."}},
        Help{kResult,
             kResult + 1,
             {"How does it end?", "Wie geht es aus?"},
             {"A good end counts as a victory of the campaign, the other one as a defeat.",
              "Ein gutes Ende zählt als Sieg der Kampagne, das andere als Niederlage."}},
        Help{kPlayOn,
             kPlayOn,
             {"After the victory", "Nach dem Sieg"},
             {"When a map is won and a goal is still open that need not be reached, the player may stay and play on. "
              "Switch it off, and the story goes on at once. A single map can say otherwise.",
              "Ist eine Karte gewonnen und noch ein Ziel offen, das nicht sein muss, darf der Spieler bleiben und "
              "weiterspielen. Schalte es aus, dann geht die Geschichte gleich weiter. Eine einzelne Karte kann es "
              "anders halten."}},
        Help{kMapPlayOn,
             kMapPlayOn,
             {"After the victory", "Nach dem Sieg"},
             {"Whether the player may stay on this map after the victory while a goal is open that need not be "
              "reached. The map follows the campaign until you press here.",
              "Ob der Spieler nach dem Sieg auf dieser Karte bleiben darf, solange ein Ziel offen ist, das nicht sein "
              "muss. Die Karte hält es wie die Kampagne, bis du hier drückst."}},
        Help{
            kMapBring,
            kMapBring,
            {"What comes along", "Was mitkommt"},
            {"The money, the technologies and the leaders the player has at the end of a map come along into this one. "
             "For a limit, write \"leaders\": { \"choose\": 2 } in bring in the file. The player can pick up to two "
             "leaders. The others wait for a later map.",
             "Das Geld, die Technologien und die Anführer, die der Spieler am Ende einer Karte hat, kommen in diese "
             "mit. Schreibe in der Datei unter bring etwa \"leaders\": { \"choose\": 2 }. Dann darf der Spieler bis "
             "zu zwei Anführer wählen. Die übrigen warten auf eine spätere Karte."}},
        Help{kBringShips,
             kBringDesigns,
             {"Ships and designs", "Schiffe und Entwürfe"},
             {"Ships keep their crew and officers. Allow leaders too for ships with officers. Designs brings the "
              "player's plans. In bring.ships set choose, max_hull, group and at_least with a reserve design.",
              "Schiffe behalten Besatzung und Offiziere. Erlaube für Schiffe mit Offizier auch Anführer. Entwürfe "
              "nimmt die Baupläne mit. In bring.ships setzt du choose, max_hull, group und at_least mit einem "
              "reserve-Entwurf."}},
        Help{kSilver,
             kGold + 2,
             {"Medals", "Medaillen"},
             {"Who wins the map within so many turns gets silver, or gold with every goal he was shown. Each turn he "
              "saves before the silver mark gives two points. Without both there is only bronze, and none at all when "
              "no map of the campaign has a mark. A star means that the file has a number for each difficulty.",
              "Wer die Karte in so vielen Spielzügen gewinnt, bekommt Silber, oder Gold mit allen Zielen, die er "
              "gesehen hat. Jeder Spielzug vor der Marke für Silber gibt zwei Punkte. Ohne beide gibt es nur Bronze, "
              "und gar keine Medaille, wenn keine Karte der Kampagne eine Marke hat. Ein Stern bedeutet, dass in der "
              "Datei eine Zahl für jeden Schwierigkeitsgrad steht."}},
        Help{kPoints,
             kPoints + 2,
             {"Points", "Punkte"},
             {"So many points the player gets for coming to this ending. They count for his rank on the card.",
              "So viele Punkte bekommt der Spieler, wenn er zu diesem Ende kommt. Sie zählen für seinen Rang auf der "
              "Urkunde."}},
        Help{kOwnLine,
             kOwnLine,
             {"A line of your own", "Eine eigene Zeile"},
             {"Adds a sentence of yours to the page after this map, or to the card of this ending. You write it in "
              "the table of texts. Several lines, and lines with a condition, are written in the file.",
              "Setzt einen Satz von dir auf die Seite nach dieser Karte oder auf die Urkunde dieses Endes. Du "
              "schreibst ihn in der Tabelle der Texte. Mehrere Zeilen und solche mit einer Bedingung schreibst du in "
              "die Datei."}},
        Help{kRanks,
             kRanks,
             {"Ranks", "Ränge"},
             {"The card at the end names a rank, by the points of the whole campaign, whatever ending it is. Here you "
              "give the ranks names of your own. Without that the game has five: Cadet, Lieutenant, Captain, "
              "Commodore, Admiral.",
              "Die Urkunde am Ende nennt einen Rang, nach den Punkten der ganzen Kampagne, bei jedem Ende. Hier gibst "
              "du "
              "den Rängen eigene Namen. Sonst hat das Spiel fünf: Kadett, Leutnant, Kapitän, Kommodore, Admiral."}},
        Help{kLeaderBefore,
             kLeaderAfter,
             {"Reserve a leader", "Einen Anführer sperren"},
             {"Use the arrows to find a leader. Light the lamp to keep this leader out of all offers, finds and "
              "rewards on this map. A leader the player has from earlier maps waits too. An event can release the "
              "leader or give them to an "
              "empire.",
              "Wähle mit den Pfeilen einen Anführer. Leuchtet die Lampe, bekommt ihn auf dieser Karte kein Reich "
              "durch ein Angebot, einen Fund oder eine Belohnung. Auch wer ihn von früher hat, muss warten. Ein "
              "Ereignis kann ihn "
              "freigeben oder einem Reich geben."}},
        Help{kRemoveTask,
             kRemoveTask,
             {"Remove a station", "Eine Station entfernen"},
             {"Takes away the chosen station and joins the ways before and behind it. Undo brings it back.",
              "Nimmt die gewählte Station weg und verbindet die Wege davor und dahinter. Rückgängig bringt sie "
              "zurück."}},
        Help{kPlay,
             kPlay,
             {"Play it", "Spielen"},
             {"Starts your campaign from its beginning. A bar over the map leads back here. Nothing of it is saved. "
              "Medals, points and the card at the end come as for a player.",
              "Startet deine Kampagne von vorn. Eine Leiste über der Karte führt hierher zurück. Davon wird nichts "
              "gespeichert. Medaillen, Punkte und die Urkunde am Ende kommen wie beim Spieler."}},
        Help{kShowMe,
             kShowMe,
             {"Show me", "Zeigen"},
             {"Goes to the place the line at the bottom is about: the way, the text or the goal. "
              "F8 goes to the next one.",
              "Geht zu der Stelle, um die es in der Zeile unten geht: zum Weg, zum Text oder zum Ziel. "
              "F8 geht zur nächsten."}},
        Help{kListAll,
             kListAll,
             {"Check", "Prüfen"},
             {"Shows everything that is wrong or missing at once. "
              "F7 does the same.",
              "Zeigt alles auf einmal, was falsch ist oder fehlt. "
              "F7 tut dasselbe."}},
        Help{kUndo,
             kUndo,
             {"Undo", "Rückgängig"},
             {"Takes back what you did last, step by step, up to a thousand times. Ctrl + Z does the same.",
              "Nimmt zurück, was du zuletzt getan hast, Schritt für Schritt, bis zu tausendmal. Strg + Z tut "
              "dasselbe."}},
        Help{kRedo,
             kRedo,
             {"Redo", "Erneut"},
             {"Does again what you have taken back. Ctrl + Y does the same.",
              "Tut wieder, was du zurückgenommen hast. Strg + Y tut dasselbe."}},
        Help{kZoom,
             kZoom + 1,
             {"Zoom", "Zoom"},
             {"Plus makes everything on this page larger, minus shows more of it. Ctrl + Plus and Ctrl + Minus do the "
              "same.",
              "Plus macht alles auf dieser Seite größer, Minus zeigt mehr davon. Strg + Plus und Strg + Minus tun "
              "dasselbe."}},
    };
    const auto found = std::ranges::find_if(kTexts, [id](const Help& h) { return id >= h.from && id <= h.to; });
    if (found == kTexts.end()) {
        return std::nullopt;
    }
    return std::pair{say(found->title), say(found->text)};
}

}  // namespace openmoo2::ui
