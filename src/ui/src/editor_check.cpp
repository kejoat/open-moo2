// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The list of everything that is wrong or missing in a campaign: where it stands, what a click or a key does, and what
// is said (editor_check.hpp). The drawing is in editor_check_draw.cpp.
#include "openmoo2/ui/editor_check.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <limits>
#include <utility>

#include "editor_check_places.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_chart.hpp"
#include "openmoo2/ui/editor_texts.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::ui {

using namespace check_spot;
using namespace editor_check;
using namespace editor_parts;
using namespace editor_spot;
using chart_spot::kShowMe;
using editor::Advice;
using editor::Point;
using Lamp = editor::Work::Lamp;

namespace {

constexpr int kNoteTicks = 4 * ScreenStack::kTicksPerSecond;
constexpr int kLookOutsideTicks = 2 * ScreenStack::kTicksPerSecond;
constexpr std::uint32_t kLookAheadTicks = 3;  // between two galaxies that are looked at while nobody does anything

render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

}  // namespace

CheckScreen::CheckScreen(std::shared_ptr<const EditorArt> art, std::shared_ptr<const EditorNames> names,
                         std::shared_ptr<EditorDesk> desk, Language language, EditorHost host)
    : art_(std::move(art)),
      names_(std::move(names)),
      desk_(std::move(desk)),
      place_(&desk_->place),
      language_(language),
      host_(std::move(host)),
      backdrop_(std::make_unique<Backdrop>()),
      large_letters_(access_look().large_boxes) {
    place_->aim.reset();
    if (place_->focus == 0) {
        place_->focus = kPoints;
    }
    keep_in_sight();
    show_row();
    OPENMOO2_LOG_DEBUG("ui", "campaign editor: the list of {} mistakes and gaps", work().points().size());
}

CheckScreen::~CheckScreen() = default;

std::optional<OwnSize> CheckScreen::own_size() const {
    return OwnSize{kConsoleLeast, place_->finer};
}
void CheckScreen::own_size_room(bool larger, bool finer, std::int32_t steps) {
    size_room_ = {larger, finer};
    place_->finer = steps;
}

// ---- places ---------------------------------------------------------------------------------------------------------

Places CheckScreen::places() const {
    Places out;
    const render::Size canvas{std::max(canvas_width(), kScreenSize.w), std::max(canvas_height(), kScreenSize.h)};
    out.frame = {canvas, 0};
    const ReadingFont font(letters_of(canvas));
    out.font = font;

    render::Rect work = out.frame.work();
    const std::int32_t status = 2 * font.pitch() + 6;
    out.status = {work.x, work.y + work.h - status, work.w, status};
    const std::int32_t in_status = out.status.y + (status - kButtonHeight) / 2;
    constexpr std::int32_t kWide = 130, kNarrow = 96;  // as on the chart, so the hand finds them
    out.repair = {work.x + work.w - kEdge - kWide, in_status, kWide, kButtonHeight};
    out.show_me = {out.repair.x - 14 - kNarrow, in_status, kNarrow, kButtonHeight};
    work.h -= status;

    out.heading = {work.x + kEdge, work.y + 8};
    out.saved = {work.x + work.w - kEdge, work.y + 5};
    out.texts = {out.saved.x - 230, work.y + 4, 90, kButtonHeight};
    out.list = {work.x + kEdge, work.y + kHeadingRows + 4, work.w - 2 * kEdge, work.h - kHeadingRows - 4 - kEdge};
    // The titles get a column of their own where the sentences keep enough room. No line is longer than about 90
    // letters: longer ones are hard to follow.
    constexpr std::int32_t kBar = 8;
    const std::int32_t longest = 3 * font.width("The neighbours claim the gate.");  // of 30 letters
    const std::int32_t room = out.list.w - kLampRoom - kBar;
    out.station = canvas.w >= kConsoleMiddle ? std::clamp(room / 4, 150, 280) : 0;
    out.words = std::min(room - out.station, longest);
    return out;
}

std::vector<CheckScreen::Row> CheckScreen::rows_in(const Places& at) const {
    std::vector<Row> out;
    const ReadingFont& font = *at.font;
    for (const Point& p : work().points()) {
        const editor::Target target = work().target_of(p);
        // A point of the whole campaign says so, though its place lies in a station.
        const editor::ChartStation* station =
            work().chart().find(target.where == editor::Target::Where::way ? target.station : p.station);
        Row row{.kind = p.kind,
                .station = station == nullptr        ? say({"Campaign", "Kampagne"})
                           : !station->title.empty() ? station->title
                                                     : station->id};
        const std::string text = said(p.text);
        for (const TextLine& line : text_lines(text, at.words, font.measure())) {
            row.words.push_back(text.substr(line.from, line.to - line.from));
        }
        if (target.where == editor::Target::Where::file) {
            row.file = file_words(target, german());
        } else if (!target.text_key.empty()) {  // the sentence is the same as for the main language
            row.file = std::format("{} {}", say({"In the language", "In der Sprache"}),
                                   said(editor::language_name(target.member)));
        }
        const std::size_t lines = row.words.size() + (at.station == 0 ? std::size_t{1} : std::size_t{0}) +
                                  (row.file.empty() ? std::size_t{0} : std::size_t{1});
        row.height = static_cast<std::int32_t>(lines) * font.pitch() + 2 * kRowEdge;
        out.push_back(std::move(row));
    }
    return out;
}
std::vector<CheckScreen::Row> CheckScreen::rows() const {
    return rows_in(places());
}

std::vector<render::Rect> CheckScreen::rects_of(const Places& at, const std::vector<Row>& rows) const {
    std::vector<render::Rect> out(rows.size());
    std::int32_t y = at.list.y;
    const std::int32_t end = at.list.y + at.list.h;
    for (std::size_t i = std::min(place_->check.first, rows.size()); i < rows.size(); ++i) {
        // Whole rows only; one that is higher than the list is cut.
        if (y + rows[i].height > end && y > at.list.y) {
            break;
        }
        out[i] = {at.list.x, y, at.list.w, std::min(rows[i].height, end - y)};
        y += rows[i].height;
    }
    return out;
}

std::optional<render::Rect> CheckScreen::row_rect(std::size_t row) const {
    const Places at = places();
    const std::vector<render::Rect> all = rects_of(at, rows_in(at));
    return row < all.size() && all[row].h > 0 ? std::optional{all[row]} : std::nullopt;
}

std::size_t CheckScreen::chosen() const {
    const std::size_t count = work().points().size();
    return count == 0 ? 0 : std::min(place_->check.row, count - 1);
}

// ---- spots ----------------------------------------------------------------------------------------------------------

std::vector<CheckScreen::Spot> CheckScreen::spots() const {
    const Places at = places();
    std::vector<Spot> out{
        {.id = kPoints, .kind = Spot::Kind::map, .rect = at.list, .enabled = !work().points().empty()},
        {.id = texts_spot::kTextsPage, .rect = at.texts, .label = say({"Texts", "Texte"})}};
    status_spots(out, at);
    key_spots(out, at);
    return out;
}

void CheckScreen::status_spots(std::vector<Spot>& out, const Places& at) const {
    if (work().lamp() == Lamp::outside) {
        out.push_back({.id = kChooseVersion, .rect = at.repair, .label = say(editor_parts::kChooseWord)});
        return;
    }
    if (!note_.empty() || work().points().empty()) {
        return;
    }
    const Point& p = work().points()[chosen()];
    if (can_show(work(), work().target_of(p))) {
        out.push_back({.id = kShowMe, .rect = at.show_me, .label = say({"Show me", "Zeigen"})});
    }
    if (p.repair != Point::Repair::none) {
        out.push_back({.id = kRepair, .rect = at.repair, .label = said(p.button)});
    }
}

void CheckScreen::key_spots(std::vector<Spot>& out, const Places& at) const {
    struct LargeKey {
        int id;
        Bilingual word;
        bool enabled;
    };
    const std::vector<Point>& points = work().points();
    const std::array<LargeKey, kConsoleKeys> keys{{{kBack, {"Back", "Zurück"}, true},
                                                   {kUndo, {"Undo", "Rückgängig"}, !work().undo_name().empty()},
                                                   {kRedo, {"Redo", "Erneut"}, !work().redo_name().empty()},
                                                   {kBefore, {"Up", "Hinauf"}, chosen() > 0},
                                                   {kNextPoint, {"Down", "Hinab"}, chosen() + 1 < points.size()},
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
    out.push_back({.id = kPlay,
                   .kind = Spot::Kind::key,
                   .rect = at.frame.go(),
                   .label = say({"Play", "Spielen"}),
                   .enabled = points.empty() || points.front().kind != Advice::Kind::stop});
}

// ---- what is said ---------------------------------------------------------------------------------------------------

void CheckScreen::tell(std::string text) {
    note_ = std::move(text);
    note_ticks_ = note_.empty() ? 0 : kNoteTicks;
    // A message stands in the place of the buttons.
    if (!note_.empty() && (place_->focus == kShowMe || place_->focus == kRepair)) {
        keep_in_sight();
    }
}

std::string CheckScreen::status() const {
    if (!note_.empty()) {
        return note_;
    }
    if (work().lamp() == Lamp::outside) {
        return say(editor_parts::kTwoVersions);
    }
    if (work().lamp() == Lamp::not_saved) {
        return said(work().why());
    }
    const std::vector<Point>& all = work().points();
    if (all.empty()) {
        return say({"No mistake found.", "Kein Fehler gefunden."});
    }
    const auto stops = static_cast<std::size_t>(std::ranges::count(all, Advice::Kind::stop, &Point::kind));
    const std::size_t hints = all.size() - stops;
    std::string out =
        stops == 0 ? say({"The campaign can be played.", "Die Kampagne lässt sich spielen."})
        : stops == 1
            ? say({"1 mistake stops the campaign.", "1 Fehler hält die Kampagne auf."})
            : std::format("{} {}", stops, say({"mistakes stop the campaign.", "Fehler halten die Kampagne auf."}));
    if (hints > 0) {
        out +=
            hints == 1 ? say({" 1 hint.", " 1 Hinweis."}) : std::format(" {} {}", hints, say({"hints.", "Hinweise."}));
    }
    if (const std::size_t more = work().untold(); more > 0) {
        out += std::format(" {} {}", more,
                           say({"more come up when these are gone.", "weitere kommen dran, wenn diese weg sind."}));
    } else if (work().more_behind()) {
        out += say({" More may come up after that.", " Danach kann noch mehr auftauchen."});
    }
    return out;
}

// ---- going round ----------------------------------------------------------------------------------------------------

void CheckScreen::choose(std::size_t row) {
    tell({});  // what was said was about another line, and its buttons stand there
    place_->check.row = row;
    show_row();
}

void CheckScreen::walk(std::int64_t by) {
    const auto count = static_cast<std::int64_t>(work().points().size());
    if (count > 0) {
        choose(
            static_cast<std::size_t>(std::clamp<std::int64_t>(static_cast<std::int64_t>(chosen()) + by, 0, count - 1)));
    }
}

// Scrolls so far that the chosen row is in sight.
void CheckScreen::show_row() {
    const Places at = places();
    const std::vector<Row> all = rows_in(at);
    std::size_t& first = place_->check.first;
    const std::size_t row = chosen();
    if (all.empty()) {
        first = 0;
        return;
    }
    first = std::min(first, row);
    std::int32_t height = 0;
    for (std::size_t i = first; i <= row; ++i) {
        height += all[i].height;
    }
    for (; first < row && height > at.list.h; ++first) {
        height -= all[first].height;
    }
    // No empty rows below the last one while there is something above.
    std::int32_t below = 0;
    for (std::size_t i = first; i < all.size(); ++i) {
        below += all[i].height;
    }
    for (; first > 0 && below + all[first - 1].height <= at.list.h; --first) {
        below += all[first - 1].height;
    }
}

void CheckScreen::step_focus(int by) {
    const std::vector<Spot> all = spots();
    const auto count = static_cast<int>(all.size());
    int at = static_cast<int>(std::ranges::find(all, place_->focus, &Spot::id) - all.begin());
    if (at == count) {
        at = by > 0 ? -1 : 0;
    }
    for (int n = 0; n < count; ++n) {
        at = (at + by + count) % count;
        if (all[static_cast<std::size_t>(at)].enabled) {
            place_->focus = all[static_cast<std::size_t>(at)].id;
            return;
        }
    }
}

// The nearest spot in the direction of an arrow; what lies beside the way counts three times.
bool CheckScreen::move_focus(int right, int down) {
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
    place_->focus = best != 0 ? best : place_->focus;
    return best != 0;
}

// The keys never stand on what is not shown now.
void CheckScreen::keep_in_sight() {
    const std::vector<Spot> all = spots();
    const auto at = std::ranges::find(all, place_->focus, &Spot::id);
    if (at == all.end() || !at->enabled) {
        place_->focus = work().points().empty() ? kBack : kPoints;
    }
}

void CheckScreen::canvas_changed() {
    other_opens();
    keep_in_sight();
    show_row();
}
void CheckScreen::follow_look() {
    const bool large = access_look().large_boxes;
    if (std::exchange(large_letters_, large) != large) {
        canvas_changed();
    }
}

// ---- what is done ---------------------------------------------------------------------------------------------------

Transition CheckScreen::change_screen(EditorPage page) {
    desk_->work->finish_typing();
    place_->page = page;
    place_->focus = 0;
    return Transition::replace(open_editor_page(art_, names_, desk_, language_, host_));
}

// The page where the chosen point is changed; its BACK leads here again.
Transition CheckScreen::show_me() {
    if (work().points().empty()) {
        return Transition::stay();
    }
    const editor::Target target = work().target_of(work().points()[chosen()]);
    if (!can_show(work(), target)) {
        tell(file_words(target, german()));
        return Transition::stay();
    }
    place_->check.row = chosen();
    const EditorPage page = aim_at(*desk_, target);
    Transition out = change_screen(page);
    place_->from_check = true;
    return out;
}

void CheckScreen::repair() {
    if (work().points().empty()) {
        return;
    }
    const Point p = work().points()[chosen()];
    if (p.repair == Point::Repair::none) {
        return;
    }
    const auto did = desk_->work->repair(say({"a repair", "eine Reparatur"}), p);
    tell(said(did.fault));
    keep_in_sight();
    show_row();
}

Transition CheckScreen::play() {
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

Transition CheckScreen::press(int id) {
    editor::Work& desk = *desk_->work;
    play_anyway_ = play_anyway_ && id == kPlay;
    tell({});
    const auto step_back = [&](bool done, std::string_view what, const std::string& step) {
        if (done) {
            keep_in_sight();
            show_row();
            tell(std::format("{} {}", what, step));
        }
        return Transition::stay();
    };
    switch (id) {
        case kBack: {
            // The page it was opened from may not know this campaign any more.
            const EditorPage from = place_->check.from;
            leave_check(*desk_);
            const bool map = from == EditorPage::rules && work().chart().find(place_->rules.station) != nullptr;
            const bool console = from == EditorPage::console && work().has_map();
            return change_screen(map || console ? from : EditorPage::chart);
        }
        case kUndo: {
            const std::string step = desk.undo_name();
            return step_back(desk.undo(), say({"Taken back:", "Zurückgenommen:"}), step);
        }
        case kRedo: {
            const std::string step = desk.redo_name();
            return step_back(desk.redo(), say({"Done again:", "Wiederholt:"}), step);
        }
        case kZoom:
        case kZoom + 1:
            if (size_room_[static_cast<std::size_t>(id - kZoom)]) {
                place_->finer += id == kZoom ? -1 : 1;
            }
            return Transition::stay();
        case kBefore:
            walk(-1);
            keep_in_sight();
            return Transition::stay();
        case kNextPoint:
            walk(1);
            keep_in_sight();
            return Transition::stay();
        case kHelp:
            if (const auto help = help_of(kPoints); help && art_ && art_->metal && art_->metal->help) {
                return Transition::push(std::make_unique<HelpBoxScreen>(art_->metal->help, help->first, help->second));
            }
            return Transition::stay();
        case kTakeIt:
            if (const editor::Words fault = desk.take_outside(); !fault.empty()) {
                tell(said(fault));
            }
            keep_in_sight();
            show_row();
            return Transition::stay();
        case kChooseVersion:
            return editor_parts::ask_version(*desk_, host_);
        case kKeepMine:
            tell(said(desk.keep_mine()));
            return Transition::stay();
        case kRepair:
            repair();
            return Transition::stay();
        case texts_spot::kTextsPage:
            place_->texts.from = EditorPage::check;
            return change_screen(EditorPage::texts);
        case kShowMe:
            return show_me();
        case kPlay:
            return play();
        default:
            return Transition::stay();
    }
}

// ---- keys and mouse -------------------------------------------------------------------------------------------------

Transition CheckScreen::key(const InputEvent& e) {
    if (held_) {  // the mouse holds a button: Escape lets go, everything else waits
        if (e.key == Key::escape) {
            other_opens();
        }
        return Transition::stay();
    }
    keys_ = true;
    if (e.key == Key::character && e.ctrl && !e.alt) {
        switch (e.character) {
            case 'z':
            case 'y':
                return press(e.character == 'y' || e.shift ? kRedo : kUndo);
            case '+':
            case '-':
                return press(e.character == '+' ? kZoom : kZoom + 1);
            default:
                return Transition::stay();
        }
    }
    const bool list = place_->focus == kPoints;
    constexpr std::int64_t kPage = 8, kAll = 1'000'000;
    switch (e.key) {
        case Key::escape:
            return press(kBack);
        case Key::tab:
            step_focus(e.shift ? -1 : 1);
            return Transition::stay();
        case Key::page_up:
        case Key::page_down:
            walk(e.key == Key::page_down ? kPage : -kPage);
            return Transition::stay();
        case Key::home:
        case Key::end:
            walk(e.key == Key::end ? kAll : -kAll);
            return Transition::stay();
        case Key::function: {
            constexpr int kHelpKey = 1, kPlayKey = 5, kTextsKey = 6, kNextKey = 8;
            if (e.number == kTextsKey) {
                return press(texts_spot::kTextsPage);
            }
            if (e.number == kNextKey) {  // round the end, as on the other pages
                const std::size_t count = work().points().size();
                choose(count > 0 ? (chosen() + 1) % count : 0);
            }
            return e.number == kHelpKey ? press(kHelp) : e.number == kPlayKey ? press(kPlay) : Transition::stay();
        }
        case Key::up:
        case Key::down: {
            const int by = e.key == Key::down ? 1 : -1;
            if (list && (by > 0 ? chosen() + 1 < work().points().size() : chosen() > 0)) {
                walk(by);
            } else {
                (void)move_focus(0, by);
            }
            return Transition::stay();
        }
        case Key::left:
        case Key::right:
            (void)move_focus(e.key == Key::right ? 1 : -1, 0);
            return Transition::stay();
        case Key::enter:
        case Key::space: {
            if (list) {
                return show_me();
            }
            const std::vector<Spot> all = spots();
            const auto at = std::ranges::find(all, place_->focus, &Spot::id);
            return at != all.end() && at->enabled ? press(at->id) : Transition::stay();
        }
        default:
            return Transition::stay();
    }
}

Transition CheckScreen::handle(const InputEvent& e) {
    follow_look();
    using Type = InputEvent::Type;
    if (e.type == Type::key_down) {
        return key(e);
    }
    if (e.type == Type::mouse_move) {
        keys_ = false;
    }
    const std::vector<Spot> all = spots();
    const auto under = std::ranges::find_if(all, [&](const Spot& s) { return s.rect.contains(e.pos); });
    if (held_) {
        if (e.type == Type::mouse_move) {
            inside_ = under != all.end() && under->id == *held_;
        } else if (e.type == Type::mouse_up && e.button == MouseButton::left) {
            const int id = *std::exchange(held_, std::nullopt);
            inside_ = false;
            if (under != all.end() && under->id == id && under->enabled) {
                return press(id);
            }
        }
        return Transition::stay();
    }
    if (e.type == Type::mouse_wheel) {
        const std::size_t count = work().points().size();
        if (under != all.end() && under->id == kPoints && count > 0) {
            const Places at = places();
            const std::vector<Row> rows = rows_in(at);
            std::size_t& first = place_->check.first;
            for (int n = 0; n < std::abs(e.wheel) * 2; ++n) {
                std::int32_t below = 0;
                for (std::size_t i = first; i < rows.size(); ++i) {
                    below += rows[i].height;
                }
                if (e.wheel < 0 && first + 1 < rows.size() && below > at.list.h) {
                    ++first;
                } else if (e.wheel > 0 && first > 0) {
                    --first;
                }
            }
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
        return under == all.end() ? press(kBack) : Transition::stay();
    }
    if (e.button != MouseButton::left || under == all.end() || !under->enabled) {
        return Transition::stay();
    }
    if (under->id != kPoints) {
        held_ = under->id;
        inside_ = true;
        return Transition::stay();
    }
    place_->focus = kPoints;
    const Places at = places();
    const std::vector<render::Rect> rects = rects_of(at, rows_in(at));
    const auto row = std::ranges::find_if(rects, [&](const render::Rect& r) { return r.h > 0 && r.contains(e.pos); });
    if (row == rects.end()) {
        return Transition::stay();
    }
    const auto number = static_cast<std::size_t>(row - rects.begin());
    constexpr int kDouble = 2;
    if (e.clicks == kDouble && number == chosen()) {
        return show_me();
    }
    tell({});
    place_->check.row = number;  // it is in sight: nothing moves under the pointer
    return Transition::stay();
}

Transition CheckScreen::tick() {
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
    // What the guide knows about a map needs its galaxy: the list fills up while nobody does anything.
    if (ticks_ % kLookAheadTicks == 0 && !held_) {
        look_ahead();
    }
    auto version = editor_parts::on_two_versions(*desk_, host_, [this](int id) { return press(id); });
    return version ? std::move(*version) : Transition::stay();
}

// What is new stands in front of what the reader says: the chosen line stays the same mistake, at the same height.
void CheckScreen::look_ahead() {
    const std::vector<Point>& before = work().points();
    const std::size_t row = chosen();
    const bool any = !before.empty();
    const std::string station = any ? before[row].station : std::string{}, text = any ? before[row].text.en : station;
    const editor::Path where = any ? before[row].where : editor::Path{};
    const std::optional<editor::WayRef> way = any ? before[row].way : std::nullopt;
    if (!desk_->work->look_at_next_map()) {
        return;
    }
    const std::vector<Point>& now = work().points();
    const auto same = std::ranges::find_if(now, [&](const Point& p) {
        return p.station == station && p.text.en == text && p.where == where && p.way == way;
    });
    if (any && same != now.end()) {
        const auto to = static_cast<std::size_t>(same - now.begin());
        std::size_t& first = place_->check.first;
        first = to >= row ? first + (to - row) : first - std::min(first, row - to);
        place_->check.row = to;
    }
    keep_in_sight();
}

ClickSound CheckScreen::click_sound(render::Point at) const {
    const std::vector<Spot> all = spots();
    const auto under = std::ranges::find_if(all, [&](const Spot& s) { return s.rect.contains(at); });
    if (under == all.end() || !under->enabled) {
        return ClickSound::none;
    }
    if (under->id != kPoints) {
        return ClickSound::button;
    }
    const Places places_now = places();
    const std::vector<render::Rect> rects = rects_of(places_now, rows_in(places_now));
    return std::ranges::any_of(rects, [&](const render::Rect& r) { return r.h > 0 && r.contains(at); })
               ? ClickSound::field
               : ClickSound::none;
}

void CheckScreen::other_opens() {
    held_.reset();
    inside_ = false;
}

MarkFields CheckScreen::mark_fields() const {
    MarkFields out;
    const std::vector<Spot> all = spots();
    const auto at = std::ranges::find(all, place_->focus, &Spot::id);
    if (at != all.end() && at->id != kPoints) {  // the chosen row is lit itself
        out.chosen = at->rect;
        out.light = MarkLight::metal;
    }
    return out;
}

std::int64_t CheckScreen::shown_page() const {
    // Far from the numbers of the other pages (MapRulesScreen::shown_page).
    constexpr std::int64_t kOfPage = 64;
    return (static_cast<std::int64_t>(EditorPage::check) + 1) * kOfPage;
}

std::optional<std::size_t> CheckScreen::stepped_line() const {
    const int at = place_->focus;
    const bool steps = at == kUndo || at == kRedo || at == kZoom || at == kZoom + 1 || at == kBefore ||
                       at == kNextPoint || at == kRepair;
    return steps ? std::optional{static_cast<std::size_t>(at)} : std::nullopt;
}

// ---- explanations ---------------------------------------------------------------------------------------------------

std::optional<std::pair<std::string, std::string>> CheckScreen::help_of(int id) const {
    struct Help {
        int from, to;
        Bilingual title, text;
    };
    constexpr std::array kTexts{
        Help{kPoints,
             kPoints,
             {"What is missing", "Was fehlt"},
             {"Everything that is wrong or missing in your campaign. A red lamp stops it, a yellow one is a hint: the "
              "campaign can be played all the same. Choose a line and press SHOW ME, or click it twice. BACK leads "
              "from there to this list again.",
              "Alles, was in deiner Kampagne falsch ist oder fehlt. Eine rote Lampe hält sie auf, eine gelbe ist ein "
              "Hinweis: Die Kampagne lässt sich trotzdem spielen. Wähle eine Zeile und drücke ZEIGEN, oder klicke sie "
              "zweimal an. ZURÜCK führt von dort wieder zu dieser Liste."}},
        Help{kShowMe,
             kShowMe,
             {"Show me", "Zeigen"},
             {"Opens the page where this can be changed, at the right place.",
              "Öffnet die Seite, auf der sich das ändern lässt, an der richtigen Stelle."}},
        Help{texts_spot::kTextsPage,
             texts_spot::kTextsPage,
             {"All texts", "Alle Texte"},
             {"Shows every text of the campaign with two languages side by side. "
              "F6 does the same.",
              "Zeigt jeden Text der Kampagne mit zwei Sprachen nebeneinander. "
              "F6 tut dasselbe."}},
        Help{kRepair,
             kRepair,
             {"Repair", "Reparieren"},
             {"Puts this right at once. Undo takes it back.",
              "Bringt das sofort in Ordnung. Rückgängig nimmt es zurück."}},
        Help{kBefore,
             kNextPoint,
             {"Up and down", "Hinauf und hinab"},
             {"To the line above or below. The arrow keys do the same. "
              "F8 goes to the next one.",
              "Zur Zeile darüber oder darunter. Die Pfeiltasten tun dasselbe. "
              "F8 geht zur nächsten."}},
        Help{kPlay,
             kPlay,
             {"Play it", "Spielen"},
             {"Starts your campaign from its beginning. A bar over the map leads back here. Nothing of it is saved. "
              "Medals, points and the card at the end come as for a player.",
              "Startet deine Kampagne von vorn. Eine Leiste über der Karte führt hierher zurück. Davon wird nichts "
              "gespeichert. Medaillen, Punkte und die Urkunde am Ende kommen wie beim Spieler."}},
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
