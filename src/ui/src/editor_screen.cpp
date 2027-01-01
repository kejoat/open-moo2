// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pages of the campaign editor's guide: where everything is, and what a click or a key does. The drawing is in
// editor_draw.cpp.
#include "openmoo2/ui/editor_screen.hpp"

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <format>
#include <limits>
#include <utility>

#include "editor_parts.hpp"
#include "editor_places.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_chart.hpp"
#include "openmoo2/ui/editor_check.hpp"
#include "openmoo2/ui/editor_rules.hpp"
#include "openmoo2/ui/editor_texts.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tutorial_layer.hpp"
#include "openmoo2/ui/units.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {

using namespace editor_spot;
using namespace editor_places;
using editor::Card;
using editor::FieldKind;
using editor::Strength;
using Lamp = editor::Work::Lamp;

namespace {

constexpr int kNoteTicks = 4 * ScreenStack::kTicksPerSecond;
constexpr int kLookOutsideTicks = 2 * ScreenStack::kTicksPerSecond;
constexpr std::size_t kLongestText = 1500;  // bytes

// Letters of a text, whatever their bytes.
std::size_t letters(std::string_view text) {
    return static_cast<std::size_t>(
        std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
}

// Where a victory without a condition leads.
std::string won_target(const editor::ChartStation& map) {
    const auto way = std::ranges::find_if(
        map.ways, [](const editor::ChartWay& w) { return w.kind == editor::WayKind::won && w.only_if.en.empty(); });
    return way != map.ways.end() ? way->to : std::string{};
}

render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

}  // namespace

editor_places::Places editor_places::guide_places(EditorPage page) {
    Places out;
    if (page == EditorPage::tasks) {
        out.map = kTaskMap;
        out.sentences = kSentences;
        for (std::size_t c = 0; c < out.cards.size(); ++c) {
            out.cards[c] = card_rect(c);
        }
        out.less = kLessButton;
        out.more = kMoreButton;
        out.star_name = kStarNameField;
    } else if (page == EditorPage::words) {
        out.which = {which_rect(0), which_rect(1)};
        out.area = kWordsField;
    }
    return out;
}

EditorScreen::EditorScreen(std::shared_ptr<const EditorArt> art, std::shared_ptr<const EditorNames> names,
                           std::shared_ptr<EditorDesk> desk, Language language, Host host)
    : art_(std::move(art)),
      names_(std::move(names)),
      desk_(std::move(desk)),
      place_(&desk_->place),
      language_(language),
      host_(std::move(host)),
      console_(place_->page == EditorPage::console),
      backdrop_(std::make_unique<editor_parts::Backdrop>()) {
    map_ = plan().map;
    const auto aim = std::exchange(place_->aim, std::nullopt);  // these pages begin at their first part
    place_->after_victory = place_->after_victory && shows_end();
    if (place_->focus == 0 && console_) {
        show_view(place_->view);
    } else if (place_->focus == 0) {
        go(place_->page);
        if (aim && aim->where == editor::Target::Where::who && place_->page == EditorPage::who) {
            place_->seat = std::min(aim->number, plan().rivals.size());  // 0 = the player
            put_focus(kSeat + static_cast<int>(place_->seat));
        }
    }
    OPENMOO2_LOG_DEBUG("ui", "campaign editor: page {}", static_cast<int>(place_->page));
}

EditorScreen::~EditorScreen() = default;

std::unique_ptr<Screen> open_editor_page(std::shared_ptr<const EditorArt> art, std::shared_ptr<const EditorNames> names,
                                         std::shared_ptr<EditorDesk> desk, Language language, EditorHost host) {
    if (names != nullptr) {
        desk->work->call_by(editor_parts::data_names(names));
    }
    if (desk->place.page == EditorPage::chart) {
        return std::make_unique<ChartScreen>(std::move(art), std::move(names), std::move(desk), language,
                                             std::move(host));
    }
    if (desk->place.page == EditorPage::check) {
        return std::make_unique<CheckScreen>(std::move(art), std::move(names), std::move(desk), language,
                                             std::move(host));
    }
    if (desk->place.page == EditorPage::texts) {
        return std::make_unique<TextsScreen>(std::move(art), std::move(names), std::move(desk), language,
                                             std::move(host));
    }
    if (desk->place.page == EditorPage::rules) {
        return std::make_unique<MapRulesScreen>(std::move(art), std::move(names), std::move(desk), language,
                                                std::move(host));
    }
    return std::make_unique<EditorScreen>(std::move(art), std::move(names), std::move(desk), language, std::move(host));
}

EditorDesk::~EditorDesk() {
    try {
        if (work && !work->rescue()) {
            OPENMOO2_LOG_ERROR("ui", "campaign editor: the last changes are lost: {}", work->why().en);
        }
    } catch (const std::exception& e) {
        OPENMOO2_LOG_ERROR("ui", "campaign editor: the last changes are lost: {}", e.what());
    }
}

// The money of the player's data: the texts are written with BC.
std::string EditorScreen::say(Bilingual words) const {
    return in_money_of_data(std::string{words.in(language_)});
}

std::string EditorScreen::in_money_of_data(std::string text) const {
    return names_ != nullptr ? in_money(std::move(text), names_->money) : text;
}

// ---- where everything is ----------------------------------------------------------------------------------------

// The name the player sees over the texts: that of the map, which is the campaign's as long as it has none of its own.
std::string EditorScreen::heading() const {
    const editor::ChartStation* map = work().chart().find(plan().map);
    return map != nullptr && !map->title.empty() ? map->title : plan().title;
}

bool EditorScreen::shows_end() const {
    if (!place_->from_chart) {
        return plan().ends;
    }
    // On the chart every ending is a station of its own; here only one that belongs to this map alone.
    const editor::ChartStation* map = work().chart().find(plan().map);
    const editor::ChartStation* end = map != nullptr ? work().chart().find(won_target(*map)) : nullptr;
    return plan().ends && end != nullptr && end->kind == editor::StationKind::ending;
}

std::string EditorScreen::race_name(int race) const {
    if (names_ == nullptr || race < 0 || static_cast<std::size_t>(race) >= kEditorRaces) {
        return say({"random", "zufällig"});
    }
    const std::string& name = names_->races[static_cast<std::size_t>(race)];
    return name.empty() ? std::format("{}", race) : name;
}

std::vector<std::string> EditorScreen::rival_names() const {
    std::vector<std::string> out;
    for (const editor::Rival& r : plan().rivals) {
        out.push_back(race_name(r.race));
    }
    return out;
}

const editor::Task* EditorScreen::chosen_task() const {
    const auto found = std::ranges::find(plan().tasks, place_->task, &editor::Task::id);
    return found != plan().tasks.end() ? &*found : nullptr;
}

std::vector<EditorScreen::Spot> EditorScreen::spots() const {
    std::vector<Spot> out;
    switch (place_->page) {
        case EditorPage::name:
            name_spots(out);
            break;
        case EditorPage::who:
            who_spots(out);
            break;
        case EditorPage::galaxy:
            galaxy_spots(out);
            break;
        case EditorPage::tasks:
            task_spots(out);
            break;
        case EditorPage::words:
            words_spots(out);
            out.push_back({.id = kConsole, .rect = kConsoleOfWords, .label = say({"All at once", "Alles zugleich"})});
            break;
        case EditorPage::console:
            console_spots(out);
            return out;
        case EditorPage::chart:
        case EditorPage::rules:
        case EditorPage::check:
        case EditorPage::texts:
            return out;  // screens of their own
    }
    if (place_->page == EditorPage::name || place_->page == EditorPage::words) {
        out.push_back({.id = kStory,
                       .rect = place_->page == EditorPage::name ? kStoryOfName : kStoryOfWords,
                       .label = say({"The story", "Die Geschichte"})});
    }
    status_spots(out);
    const bool last = place_->page == EditorPage::words, first = place_->page == EditorPage::name;
    out.push_back(
        {.id = kBack,
         .rect = kFooter[0],
         .label = first && !place_->from_chart ? say({"To the list", "Zur Liste"}) : say({"Back", "Zurück"})});
    out.push_back({.id = kUndo,
                   .rect = kFooter[1],
                   .label = say({"Undo", "Rückgängig"}),
                   .enabled = !work().undo_name().empty()});
    out.push_back({.id = kPlay,
                   .rect = kFooter[2],
                   .label = say({"Play it", "Spielen"}),
                   .enabled = work().advice().kind != editor::Advice::Kind::stop});
    out.push_back({.id = kNext, .rect = kFooter[3], .label = last ? say({"Done", "Fertig"}) : say({"Next", "Weiter"})});
    return out;
}

void EditorScreen::name_spots(std::vector<Spot>& out) const {
    out.push_back({.id = kTitle, .kind = Spot::Kind::text, .rect = kTitleField});
}

void EditorScreen::who_spots(std::vector<Spot>& out) const {
    const std::vector<editor::Rival>& rivals = plan().rivals;
    const std::size_t seat = std::min(place_->seat, rivals.size());
    for (std::size_t i = 0; i <= std::min(rivals.size() + 1, editor::kMostRivals); ++i) {
        const bool there = i <= rivals.size();
        const int race = i == 0 ? plan().race : there ? rivals[i - 1].race : -1;
        out.push_back({.id = kSeat + static_cast<int>(i),
                       .kind = Spot::Kind::lamp,
                       .rect = seat_rect(i),
                       .label = there ? race_name(race) : say({"add another one", "noch einer dazu"}),
                       .on = there && i == seat});
    }
    const int own = seat == 0 ? plan().race : rivals[seat - 1].race;
    for (int r = 0; r < static_cast<int>(kEditorRaces); ++r) {
        const bool taken =
            r != own && (r == plan().race || std::ranges::find(rivals, r, &editor::Rival::race) != rivals.end());
        out.push_back({.id = kRace + r,
                       .kind = Spot::Kind::lamp,
                       .rect = race_rect(static_cast<std::size_t>(r)),
                       .label = race_name(r),
                       .on = r == own,
                       .enabled = !taken});
    }
    if (seat == 0) {
        return;
    }
    constexpr std::array<Bilingual, editor::kStrengths> kNames{
        {{"weak", "schwach"}, {"equal", "gleich stark"}, {"strong", "stark"}}};
    for (std::size_t s = 0; s < kNames.size(); ++s) {
        out.push_back({.id = kStrength + static_cast<int>(s),
                       .kind = Spot::Kind::lamp,
                       .rect = strength_rect(s),
                       .label = say(kNames[s]),
                       .on = static_cast<std::size_t>(rivals[seat - 1].strength) == s});
    }
    out.push_back({.id = kRemoveRival,
                   .rect = kRemoveRivalButton,
                   .label = say({"Remove", "Entfernen"}),
                   .enabled = rivals.size() > 1});
}

void EditorScreen::galaxy_spots(std::vector<Spot>& out) const {
    constexpr std::array<Bilingual, 4> kNames{
        {{"small", "klein"}, {"medium", "mittel"}, {"large", "groß"}, {"huge", "riesig"}}};
    for (std::size_t s = 0; s < kNames.size(); ++s) {
        out.push_back({.id = kSize + static_cast<int>(s),
                       .kind = Spot::Kind::lamp,
                       .rect = size_rect(s),
                       .label = say(kNames[s]),
                       .on = static_cast<std::size_t>(plan().size) == s});
    }
    out.push_back({.id = kNewGalaxy, .rect = kNewGalaxyButton, .label = say({"New galaxy", "Neue Galaxie"})});
    out.push_back({.id = kGalaxyBefore,
                   .rect = kGalaxyBeforeButton,
                   .label = say({"The one before", "Die davor"}),
                   .enabled = work().has_galaxy_before()});
}

Places EditorScreen::places() const {
    return console_ ? console_places() : guide_places(place_->page);
}

TextWidth EditorScreen::area_width(const Places& at) const {
    return at.font ? at.font->measure() : measure(art_ ? art_->metal.get() : nullptr, kWordsLook);
}

// The goals as sentences: plain words and fields one after the other, broken at the right edge.
EditorScreen::Sentences EditorScreen::sentences(const Places& at) const {
    Sentences out;
    const render::Rect& box = at.sentences;
    const TextWidth width =
        at.goal_font ? at.goal_font->measure() : editor_places::measure(art_ ? art_->metal.get() : nullptr);
    const std::vector<std::string> rivals = rival_names();
    constexpr std::int32_t kSpace = 4, kInField = 3;
    std::int32_t y = box.y;
    // More of them than have room only the page "goals and events" shows.
    for (std::size_t n = 0; n < std::min(plan().tasks.size(), editor::kMostTasks); ++n) {
        const editor::Task& t = plan().tasks[n];
        std::int32_t x = box.x;
        const std::int32_t top = y;
        const auto put = [&](std::int32_t w) {
            if (x > box.x && x + w > box.x + box.w) {
                x = box.x;
                y += at.sentence_pitch;
            }
            const render::Point corner{x, y};
            x += w + kSpace;
            return corner;
        };
        for (editor::Piece& piece : editor::sentence_of(t, plan(), rivals, german())) {
            piece.text = editor_parts::shown_piece(std::move(piece), names_.get());
            if (piece.field != FieldKind::none) {
                const std::int32_t w = width(piece.text) + 2 * kInField;
                const render::Point corner = put(w);
                out.fields.push_back(
                    {t.id, piece.field, {corner.x, corner.y - at.field_up, w, at.field_height}, piece.text});
                continue;
            }
            if (piece.text.size() == 1) {  // a comma or a full stop stands close to what is before it
                x -= kSpace - 1;
                out.words.push_back({{x, y}, piece.text});
                x += width(piece.text) + kSpace;
                continue;
            }
            for (std::size_t from = 0; from < piece.text.size();) {
                const std::size_t to = std::min(piece.text.find(' ', from), piece.text.size());
                const std::string word = piece.text.substr(from, to - from);
                const std::int32_t w = width(word);
                out.words.push_back({put(w), word});
                from = to + 1;
            }
        }
        if (t.card == Card::by_hand) {
            out.by_hand.push_back({n, {box.x - 30, top - 2, box.w + 30, y + at.sentence_pitch - top}});
        }
        out.tops.push_back(top);
        y += at.sentence_pitch + at.sentence_gap;
    }
    out.bottom = y;
    return out;
}

void EditorScreen::task_spots(std::vector<Spot>& out) const {
    const Places at = places();
    goal_spots(out, at);
    out.push_back({.id = kMap, .kind = Spot::Kind::map, .rect = at.map});
    card_spots(out, at);
    out.push_back({.id = kRulesPage, .rect = kRulesOfTasks, .label = say({"Events, more", "Ereignisse"})});
    out.push_back({.id = kConsole, .rect = kConsoleOfTasks, .label = say({"All at once", "Alles zugleich"})});
}

// The fields of all goals, and how the open one is answered.
void EditorScreen::goal_spots(std::vector<Spot>& out, const Places& places) const {
    const Sentences all = sentences(places);
    int task = -1, number = 0;
    std::string last;
    for (const Field& f : all.fields) {
        if (task < 0 || f.task != last) {
            last = f.task;
            const auto at = std::ranges::find(plan().tasks, f.task, &editor::Task::id);
            task = static_cast<int>(at - plan().tasks.begin());
            number = 0;
        }
        out.push_back({.id = kFieldOfTask + 10 * task + number++,
                       .kind = Spot::Kind::field,
                       .rect = f.rect,
                       .label = f.text,
                       .on = f.task == place_->task && f.kind == place_->field});
        if (out.back().on && f.kind == FieldKind::star) {  // Tab goes from the star to its name
            out.push_back({.id = kStarName, .kind = Spot::Kind::text, .rect = places.star_name});
        }
    }
    for (const HandGoal& goal : all.by_hand) {
        out.push_back({.id = kHandGoal + static_cast<int>(goal.task),
                       .kind = Spot::Kind::lamp,
                       .rect = goal.rect,
                       .label = say({"a goal written by hand", "ein Ziel von Hand"}),
                       .on = plan().tasks[goal.task].id == place_->task});
    }
    if (const editor::Task* t = chosen_task()) {
        if (place_->field != FieldKind::star && place_->field != FieldKind::none) {
            const auto n = editor::number_of(*t, place_->field);
            out.push_back({.id = kLess, .rect = places.less, .label = "-", .enabled = !n || n->value > n->least});
            out.push_back({.id = kMore, .rect = places.more, .label = "+", .enabled = !n || n->value < n->most});
        }
        if (!console_) {
            out.push_back(
                {.id = kRemoveTask, .rect = kRemoveTaskButton, .label = say({"Remove this goal", "Ziel entfernen"})});
        }
    }
}

void EditorScreen::card_spots(std::vector<Spot>& out, const Places& places) const {
    constexpr std::array<Bilingual, editor::kCards> kNames{{{"Hold", "Halten"},
                                                            {"Settle", "Siedeln"},
                                                            {"Destroy", "Vernichten"},
                                                            {"Treaty", "Vertrag"},
                                                            {"Survive", "Ausharren"},
                                                            {"Save", "Sparen"}}};
    for (std::size_t c = 0; c < kNames.size(); ++c) {
        out.push_back({.id = kCard + static_cast<int>(c),
                       .rect = places.cards[c],
                       .label = say(kNames[c]),
                       .enabled = plan().tasks.size() < editor::kMostTasks});
    }
}

void EditorScreen::words_spots(std::vector<Spot>& out) const {
    constexpr std::array<Bilingual, 2> kNames{{{"At the start", "Am Anfang"}, {"After the victory", "Nach dem Sieg"}}};
    const Places at = places();
    for (std::size_t i = 0; i < kNames.size(); ++i) {
        out.push_back({.id = kWhich + static_cast<int>(i),
                       .kind = Spot::Kind::lamp,
                       .rect = at.which[i],
                       .label = say(kNames[i]),
                       .on = place_->after_victory == (i == 1),
                       .enabled = i == 0 || shows_end()});
    }
    out.push_back({.id = kArea, .kind = Spot::Kind::area, .rect = at.area});
    if (!console_) {
        out.push_back({.id = kShow, .rect = kShowButton, .label = say({"Show it", "Zeigen"})});
    }
}

// The buttons of the line at the bottom.
void EditorScreen::status_spots(std::vector<Spot>& out) const {
    const Places at = places();
    if (work().lamp() == Lamp::outside) {
        out.push_back({.id = kChooseVersion, .rect = at.repair, .label = say(editor_parts::kChooseWord)});
    } else if (note_.empty() && work().advice().repaired) {
        const editor::Words& button = work().advice().button;
        out.push_back({.id = kRepair, .rect = at.repair, .label = german() ? button.de : button.en});
    }
    if (console_ && work().lamp() != Lamp::outside) {
        const bool repairs = note_.empty() && work().advice().repaired;
        out.push_back({.id = chart_spot::kListAll,
                       .rect = editor_parts::list_button(at.list_all, at.status, at.repair, repairs),
                       .label = say(editor_parts::kListWord)});
    }
}

std::string EditorScreen::status() const {
    const auto words = [&](const editor::Words& w) { return german() ? w.de : w.en; };
    if (!note_.empty()) {
        return note_;
    }
    if (work().lamp() == Lamp::outside) {
        return say(editor_parts::kTwoVersions);
    }
    return work().lamp() == Lamp::not_saved ? words(work().why()) : words(work().advice().text);
}

bool EditorScreen::takes_text() const noexcept {
    const int f = place_->focus;
    return f == kTitle || f == kArea || (f == kStarName && place_->field == FieldKind::star);
}

// ---- going round --------------------------------------------------------------------------------------------------

void EditorScreen::go(EditorPage page) {
    desk_->work->finish_typing();
    place_->page = page;
    first_line_ = 0;
    digits_ = 0;
    switch (page) {
        case EditorPage::name:
            put_focus(kTitle);
            break;
        case EditorPage::who:
            place_->seat = std::min<std::size_t>(1, plan().rivals.size());
            put_focus(kSeat + static_cast<int>(place_->seat));
            break;
        case EditorPage::galaxy:
            put_focus(kNewGalaxy);
            break;
        case EditorPage::tasks:
            if (chosen_task() == nullptr) {
                place_->task = plan().tasks.empty() ? std::string{} : plan().tasks.front().id;
                place_->field = FieldKind::none;
            }
            put_focus(plan().tasks.empty() ? kCard : spots().front().id);
            break;
        case EditorPage::words:
            put_focus(kArea);
            break;
        case EditorPage::console:
        case EditorPage::chart:
        case EditorPage::rules:
        case EditorPage::check:
        case EditorPage::texts:
            break;  // screens of their own (change_screen)
    }
    OPENMOO2_LOG_DEBUG("ui", "campaign editor: page {}", static_cast<int>(page));
}

// The keys are at another spot. A field of a sentence is the chosen one with it; a text begins with everything marked
// (a name) or with the cursor at its end.
void EditorScreen::put_focus(int id) {
    const int before = std::exchange(place_->focus, id);
    digits_ = 0;
    if (before != id) {
        desk_->work->finish_typing();
    }
    if (id >= kFieldOfTask) {
        const Sentences all = sentences(places());
        const std::vector<Spot> now = spots();
        const auto spot = std::ranges::find(now, id, &Spot::id);
        const auto field = std::ranges::find_if(all.fields, [&](const Field& f) {
            return spot != now.end() && f.rect.x == spot->rect.x && f.rect.y == spot->rect.y;
        });
        if (field != all.fields.end()) {
            place_->task = field->task;
            place_->field = field->kind;
        }
        return;
    }
    if (before == id && takes_text()) {
        return;
    }
    place_->edit = TextEdit{};
    if (const auto t = typed(); t && id != kArea) {
        place_->edit.put(t->text, 0, false);
        place_->edit.put(t->text, t->text.size(), true);
    }
    if (id == kArea) {
        show_cursor();
    }
    if (id == kMap) {
        const editor::Task* t = chosen_task();
        cursor_star_ = t != nullptr && t->card == Card::settle ? t->star : editor::home_of(work().galaxy(), 0);
    }
}

void EditorScreen::step_focus(int by) {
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
bool EditorScreen::move_focus(int right, int down) {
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

void EditorScreen::text_is_another() {
    place_->edit = TextEdit{};
    keep_in_sight();  // a goal may be gone, and with it the name that was typed
    if (places().area.w > 0) {
        show_cursor();
    }
}

void EditorScreen::tell(std::string text) {
    note_ = std::move(text);
    note_ticks_ = note_.empty() ? 0 : kNoteTicks;
    // A message stands in the place of the line's buttons, whatever has brought it: a key such as Ctrl+Z, too.
    if (!note_.empty() && place_->focus == kRepair) {
        keep_in_sight();
    }
}

void EditorScreen::change(Bilingual step, editor::Plan to, std::string of_places) {
    leave_anyway_ = play_anyway_ = false;  // new work: the warning that it is not saved counts anew
    tell({});
    const std::vector<editor::Task> before = plan().tasks;
    const std::vector<editor::Site> places_before = plan().places;
    if (const editor::Words fault = desk_->work->change(say(step), std::move(to)); !fault.empty()) {
        tell(said(fault));
        return;
    }
    // A place of an event that is at another star now is said on every page: its map may be out of sight.
    const bool moved = std::ranges::any_of(places_before, [&](const editor::Site& was) {
        const auto now = std::ranges::find(plan().places, was.id, &editor::Site::id);
        return now != plan().places.end() && now->star != was.star;
    });
    if (of_places.empty() && moved) {
        of_places = say({"A place of an event is at another star now.",
                         "Ein Ort eines Ereignisses liegt jetzt an einem anderen Stern."});
    }
    tell(of_places);
    // Another galaxy: a star the author chose may not be there any more.
    for (const editor::Task& t : before) {
        const auto now = std::ranges::find(plan().tasks, t.id, &editor::Task::id);
        if (t.card == Card::settle && now != plan().tasks.end() && now->card == Card::settle && now->star != t.star &&
            place_->page != EditorPage::tasks && !console_) {
            const std::string goal = std::format("{} \"{}\".",
                                                 say({"In this galaxy there is another star for",
                                                      "In dieser Galaxie gibt es "
                                                      "einen anderen Stern für"}),
                                                 t.name);
            tell(of_places.empty() ? goal : std::format("{} {}", goal, of_places));
            return;
        }
    }
}

// ---- texts --------------------------------------------------------------------------------------------------------

std::optional<EditorScreen::Typed> EditorScreen::typed() const {
    using Text = editor::Work::Text;
    if (place_->focus == kTitle) {
        return Typed{Text::title, plan().title, campaign::kTitleSigns};
    }
    if (place_->focus == kArea) {
        return place_->after_victory ? Typed{Text::end, plan().end, kLongestText}
                                     : Typed{Text::begin, plan().begin, kLongestText};
    }
    const editor::Task* t = chosen_task();
    if (place_->focus == kStarName && t != nullptr && t->card == Card::settle) {
        return Typed{Text::place, t->name, campaign::kStarNameLetters};
    }
    return std::nullopt;
}

TextRule EditorScreen::rule(const Typed& typed) const {
    if (typed.what == editor::Work::Text::title) {
        return title_rule(text_tools(), typed.most);
    }
    TextRule out = own_text_rule(text_tools(), typed.most,
                                 typed.what == editor::Work::Text::begin || typed.what == editor::Work::Text::end);
    if (typed.what == editor::Work::Text::place) {  // counted in letters, and only what a star's name can hold
        // The game's own box takes a letter while the text before it is at most this wide (app/campaign_game).
        constexpr std::int32_t kWidest = 112;
        out.room = [most = typed.most, width = measure(art_ ? art_->metal.get() : nullptr, TextLook{.font = 3})](
                       const std::string& text, std::size_t, std::string_view sign) {
            constexpr std::string_view kNot = "[]{}$#|";
            return letters(text) + letters(sign) <= most && kNot.find(sign) == std::string_view::npos &&
                   width(text) <= kWidest;
        };
    }
    return out;
}

void EditorScreen::store(const Typed& t) {
    leave_anyway_ = play_anyway_ = false;
    tell({});  // what is wrong now is more important than what was said before
    using Text = editor::Work::Text;
    const Bilingual step = t.what == Text::title   ? Bilingual{"the name", "der Name"}
                           : t.what == Text::place ? Bilingual{"the name of a star", "der Name eines Sterns"}
                                                   : Bilingual{"the words", "der Text"};
    const editor::Task* task = chosen_task();
    if (const editor::Words fault =
            desk_->work->type(t.what, say(step), t.text, task != nullptr ? task->place : std::string{});
        !fault.empty()) {
        tell(said(fault));
    }
}

const std::string& EditorScreen::area_text() const {
    return place_->after_victory ? plan().end : plan().begin;
}

editor_parts::TypedField EditorScreen::area_field(const Places& at) const {
    return {.rect = at.area, .width = area_width(at), .lines = true, .pitch = at.area_pitch, .rows = at.area_lines};
}

// The field the keys write into.
editor_parts::TypedField EditorScreen::typed_field() const {
    const Places at = places();
    if (place_->focus == kArea) {
        return area_field(at);
    }
    return {.rect = place_->focus == kTitle ? kTitleField : at.star_name,
            .width = at.font ? at.font->measure() : measure(art_ ? art_->metal.get() : nullptr)};
}

void EditorScreen::show_cursor() {
    area_field(places()).show_cursor(area_text(), place_->edit, first_line_);
}

// Keys inside a text; false = the key is not the text's.
bool EditorScreen::text_key(const InputEvent& e) {
    auto t = typed();
    if (!t) {
        return false;
    }
    const TextEdit::Did did = typed_field().key(t->text, place_->edit, e, rule(*t), text_tools());
    if (did == TextEdit::Did::changed) {
        store(*t);
    }
    if (place_->focus == kArea && did != TextEdit::Did::nothing) {
        show_cursor();
    }
    return did != TextEdit::Did::nothing;
}

// ---- goals --------------------------------------------------------------------------------------------------------

void EditorScreen::set_field(const editor::Task& value, FieldKind field) {
    leave_anyway_ = play_anyway_ = false;
    tell({});
    if (const editor::Words fault = desk_->work->set_field(say({"a goal", "ein Ziel"}), value, field); !fault.empty()) {
        tell(said(fault));
    }
}

void EditorScreen::typed_digit(int digit) {
    const editor::Task* t = chosen_task();
    const auto number = t != nullptr ? editor::number_of(*t, place_->field) : std::nullopt;
    if (!number) {
        return;
    }
    const std::int64_t value = std::int64_t{digits_} * 10 + digit;
    digits_ = static_cast<int>(std::min<std::int64_t>(value, number->most));
    set_field(editor::with_number(*t, place_->field, digits_), place_->field);
}

// Left and Right change the field, digits write its number, Delete takes the goal away.
bool EditorScreen::field_key(const InputEvent& e) {
    const editor::Task* t = chosen_task();
    if (place_->focus < kFieldOfTask || t == nullptr) {
        return false;
    }
    if (e.key == Key::character && (e.ctrl || e.alt)) {
        return false;  // no key of a goal: Ctrl + Minus is Zoom, and in the guide nothing
    }
    if (e.key == Key::character && e.character >= '0' && e.character <= '9') {
        typed_digit(e.character - '0');
        return true;
    }
    const bool minus = e.key == Key::character && e.character == '-',
               plus = e.key == Key::character && e.character == '+';
    if (e.key == Key::left || e.key == Key::right || minus || plus) {
        digits_ = 0;
        if (place_->field == FieldKind::star) {
            return false;
        }
        set_field(editor::stepped(*t, place_->field, e.key == Key::left || minus ? -1 : 1, e.shift, plan()),
                  place_->field);
        return true;
    }
    if (e.key == Key::del) {
        (void)press(kRemoveTask);
        return true;
    }
    return false;
}

bool EditorScreen::map_key(const InputEvent& e) {
    if (place_->focus != kMap) {
        return false;
    }
    const int right = e.key == Key::right ? 1 : e.key == Key::left ? -1 : 0;
    const int down = e.key == Key::down ? 1 : e.key == Key::up ? -1 : 0;
    if (right != 0 || down != 0) {
        cursor_star_ = editor::star_beside(work().galaxy(), cursor_star_, right, down);
        return true;
    }
    if (e.key == Key::enter || e.key == Key::space) {
        take_star(cursor_star_);
        return true;
    }
    return false;
}

// A star is chosen: the place of the goal that is open, else the goal that has this star.
void EditorScreen::take_star(int star) {
    const editor::GalaxyFacts& galaxy = work().galaxy();
    if (star < 0 || static_cast<std::size_t>(star) >= galaxy.stars.size()) {
        return;
    }
    const auto there = std::ranges::find_if(
        plan().tasks, [&](const editor::Task& t) { return t.card == Card::settle && t.star == star; });
    const editor::Task* t = chosen_task();
    if (there != plan().tasks.end()) {
        place_->task = there->id;
        place_->field = FieldKind::star;
        return;
    }
    if (t != nullptr && t->card == Card::settle &&
        std::ranges::find(plan().places, star, &editor::Site::star) != plan().places.end()) {
        tell(say({"An event speaks of this star already. Choose another one.",
                  "Von diesem Stern spricht schon ein Ereignis. Wähle einen anderen."}));
        return;
    }
    if (t == nullptr || t->card != Card::settle) {
        tell(say({"A star is chosen for the goal SETTLE. Take that card first.",
                  "Einen Stern braucht das Ziel SIEDELN. Nimm zuerst diese Karte."}));
        return;
    }
    const editor::StarFact& fact = galaxy.stars[static_cast<std::size_t>(star)];
    if (fact.home >= 0) {
        tell(say({"Somebody lives there already. Choose another star.",
                  "Dort wohnt schon jemand. Wähle einen anderen Stern."}));
        return;
    }
    if (!fact.can_be_settled()) {
        tell(say({"There is nothing to settle at this star. Choose another one.",
                  "An diesem Stern gibt es nichts zu besiedeln. Wähle einen anderen."}));
        return;
    }
    editor::Task moved = *t;
    moved.star = star;
    set_field(moved, FieldKind::star);
    place_->field = FieldKind::star;
}

// ---- what a spot does -----------------------------------------------------------------------------------------------

Transition EditorScreen::play() {
    desk_->work->finish_typing();
    if (work().advice().kind == editor::Advice::Kind::stop) {
        tell({});
        return Transition::stay();
    }
    // With two versions the own one is kept beside the other (#2888).
    if (!desk_->work->rescue() && !std::exchange(play_anyway_, true)) {
        tell(say({"Not saved yet. Once more starts the test all the same; the editor goes on trying to save.",
                  "Noch nicht gespeichert. Noch einmal startet den Test trotzdem; der Editor versucht weiter zu "
                  "speichern."}));
        return Transition::stay();
    }
    return host_.play ? host_.play() : Transition::stay();
}

// The page "console" is a screen of its own for the same desk: it fills the picture, the guide is a box.
Transition EditorScreen::change_screen(EditorPage page) {
    desk_->work->finish_typing();
    place_->from_check = false;
    place_->page = page;
    place_->focus = 0;
    return Transition::replace(open_editor_page(art_, names_, desk_, language_, host_));
}

Transition EditorScreen::back() {
    if (place_->from_check) {
        return change_screen(EditorPage::check);
    }
    if (console_) {
        return change_screen(place_->guide);
    }
    if (place_->from_chart) {
        return change_screen(EditorPage::chart);
    }
    if (place_->page != EditorPage::name) {
        leave_anyway_ = false;
        go(static_cast<EditorPage>(static_cast<int>(place_->page) - 1));
        return Transition::stay();
    }
    return leave();
}

// To the list, from the first page or by DONE on the last one; the page stays until everything is saved.
Transition EditorScreen::leave() {
    if (const auto first = editor_parts::before_leaving(*desk_, leave_anyway_)) {
        tell(said(*first));
        return editor_parts::long_words(host_, say(editor_parts::kBoxTitle), said(*first)).value_or(Transition::stay());
    }
    if (place_->page != EditorPage::name) {
        go(EditorPage::name);  // where the campaign is opened next time
    }
    return host_.leave ? host_.leave() : Transition::pop();
}

Transition EditorScreen::press(int id) {
    editor::Work& desk = *desk_->work;
    leave_anyway_ = leave_anyway_ && (id == kBack || (id == kNext && place_->page == EditorPage::words));
    play_anyway_ = play_anyway_ && id == kPlay;
    if (id != kBack && id != kNext) {
        tell({});
    }
    const auto after_step = [&](std::string_view what, const std::string& name) {
        if (!desk.has_map() || desk.plan().map != map_) {  // the map of this page is gone: the chart shows the rest
            return change_screen(EditorPage::chart);
        }
        tell(std::format("{} {}", what, name));
        text_is_another();
        return Transition::stay();
    };
    switch (id) {
        case kBack:
            return back();
        case kUndo:
            if (const std::string name = desk.undo_name(); desk.undo()) {
                return after_step(say({"Taken back:", "Zurückgenommen:"}), name);
            }
            return Transition::stay();
        case kRedo:
            if (const std::string name = desk.redo_name(); desk.redo()) {
                return after_step(say({"Done again:", "Wiederholt:"}), name);
            }
            return Transition::stay();
        case kPlay:
            return play();
        case kConsole:
            place_->guide = place_->page;
            place_->view = place_->page == EditorPage::words ? ConsoleView::words : ConsoleView::goals;
            return change_screen(EditorPage::console);
        case kRulesPage:
            place_->rules.from = place_->page;
            if (place_->rules.station != plan().map) {
                place_->rules = {.from = place_->page};
                place_->rules.station = plan().map;
            }
            return change_screen(EditorPage::rules);
        case kStory:
            if (!place_->from_chart) {
                place_->chart.from = place_->page;
            }
            return change_screen(EditorPage::chart);
        case chart_spot::kListAll:
            editor_parts::open_check(*desk_, EditorPage::console);
            return change_screen(EditorPage::check);
        case texts_spot::kTextsPage:
            place_->texts.from = EditorPage::console;
            return change_screen(EditorPage::texts);
        case kNext:
            if (place_->page == EditorPage::words) {
                desk.keep();  // DONE: also the program's own proposal, unchanged (#2296)
                return place_->from_chart ? change_screen(EditorPage::chart) : leave();
            }
            go(static_cast<EditorPage>(static_cast<int>(place_->page) + 1));
            return Transition::stay();
        case kTakeIt:
            if (const editor::Words fault = desk.take_outside(); !fault.empty()) {
                tell(said(fault));
                return Transition::stay();
            }
            return after_step(say({"Taken over:", "Übernommen:"}), plan().title);
        case kChooseVersion:
            return editor_parts::ask_version(*desk_, host_);
        case kKeepMine:
            tell(said(desk.keep_mine()));
            return Transition::stay();
        case kRepair:
            if (const auto repaired = desk.advice().repaired) {
                change({"a repair", "eine Reparatur"}, *repaired);
            }
            return Transition::stay();
        case kNewGalaxy:
            tell(said(desk.another_galaxy(say({"another galaxy", "eine andere Galaxie"}),
                                          host_.new_seed ? host_.new_seed() : plan().seed + 1)));
            return Transition::stay();
        case kGalaxyBefore:
            tell(said(desk.galaxy_before(say({"the galaxy before", "die Galaxie davor"}))));
            return Transition::stay();
        case kShow:
            desk.finish_typing();
            return host_.show_box
                       ? host_.show_box(place_->after_victory ? say({"The end", "Das Ende"}) : heading(), area_text())
                       : Transition::stay();
        case kWhich:
        case kWhich + 1:
            desk.finish_typing();
            place_->after_victory = id != kWhich;
            first_line_ = 0;
            return Transition::stay();
        case kLess:
        case kMore:
            if (const editor::Task* t = chosen_task()) {
                set_field(editor::stepped(*t, place_->field, id == kLess ? -1 : 1, false, plan()), place_->field);
            }
            return Transition::stay();
        case kRemoveTask: {
            editor::Plan to = plan();
            const auto at = std::ranges::find(to.tasks, place_->task, &editor::Task::id);
            if (at == to.tasks.end()) {
                return Transition::stay();
            }
            const auto next = to.tasks.erase(at);
            const std::string beside = to.tasks.empty()         ? std::string{}
                                       : next == to.tasks.end() ? to.tasks.back().id
                                                                : next->id;
            change({"a goal removed", "ein Ziel entfernt"}, to);
            place_->task = beside;
            place_->field = FieldKind::none;
            put_focus(places().cards[0].w > 0 ? kCard : kRemoveTask);
            return Transition::stay();
        }
        case kRemoveRival: {
            editor::Plan to = plan();
            if (to.rivals.size() > 1 && place_->seat >= 1 && place_->seat <= to.rivals.size()) {
                // A place at the home of the one that goes moves to a star where nobody starts: that is said.
                const auto seat = static_cast<int>(place_->seat);
                const std::vector<editor::StarFact>& stars = work().galaxy().stars;
                const auto lives = [&](int star) {
                    return star >= 0 && static_cast<std::size_t>(star) < stars.size() &&
                           stars[static_cast<std::size_t>(star)].home == seat;
                };
                bool at_home = std::ranges::any_of(to.places, [&](const editor::Site& s) { return lives(s.star); });
                for (const editor::Task& t : to.tasks) {
                    at_home = at_home || (t.card == Card::settle && lives(t.star));
                }
                to.rivals.erase(to.rivals.begin() + static_cast<std::ptrdiff_t>(place_->seat - 1));
                const std::size_t left = to.rivals.size();
                place_->seat = std::min(place_->seat, left);
                change({"one opponent less", "ein Gegner weniger"}, std::move(to),
                       at_home ? say({"A place at the home of this opponent is an ordinary star now.",
                                      "Ein Ort an der Heimat dieses Gegners ist jetzt ein gewöhnlicher Stern."})
                               : std::string{});
                put_focus(kSeat + static_cast<int>(place_->seat));
            }
            return Transition::stay();
        }
        default:
            break;
    }
    if (id >= kSeat && id <= kSeat + static_cast<int>(editor::kMostRivals)) {
        const auto seat = static_cast<std::size_t>(id - kSeat);
        if (seat == plan().rivals.size() + 1) {  // a new one, with a race that is still free
            editor::Plan to = plan();
            std::vector<std::string> ids;
            std::vector<int> races{to.race};
            for (const editor::Rival& r : to.rivals) {
                ids.push_back(r.id);
                races.push_back(r.race);
            }
            int race = 0;
            while (std::ranges::find(races, race) != races.end()) {
                ++race;
            }
            to.rivals.push_back({.id = editor::free_id("rival", ids), .race = race});
            change({"one opponent more", "ein Gegner mehr"}, std::move(to));
        }
        place_->seat = std::min(seat, plan().rivals.size());
    } else if (id >= kHandGoal && id < kHandGoal + static_cast<int>(plan().tasks.size())) {
        place_->task = plan().tasks[static_cast<std::size_t>(id - kHandGoal)].id;
        place_->field = FieldKind::none;
    } else if (id >= kRace && id < kRace + static_cast<int>(kEditorRaces)) {
        editor::Plan to = plan();
        (place_->seat == 0 ? to.race : to.rivals[std::min(place_->seat, to.rivals.size()) - 1].race) = id - kRace;
        change({"another race", "ein anderes Volk"}, std::move(to));
    } else if (id >= kStrength && id < kStrength + static_cast<int>(editor::kStrengths) && place_->seat > 0) {
        editor::Plan to = plan();
        to.rivals[std::min(place_->seat, to.rivals.size()) - 1].strength = static_cast<Strength>(id - kStrength);
        change({"the strength of an opponent", "die Stärke eines Gegners"}, std::move(to));
    } else if (id >= kSize && id < kSize + 4) {
        editor::Plan to = plan();
        to.size = id - kSize;
        change({"the size of the galaxy", "die Größe der Galaxie"}, std::move(to));
    } else if (id >= kCard && id < kCard + static_cast<int>(editor::kCards)) {
        const auto task = editor::new_task(static_cast<Card>(id - kCard), plan(), work().galaxy(), german());
        if (!task) {
            tell(id == kCard + static_cast<int>(Card::ally)
                     ? say({"None of these races signs any treaty with the other except peace.",
                            "Keines dieser Völker schließt mit dem anderen einen Vertrag, nur Frieden."})
                     : say({"There is no free star left for that.", "Dafür ist kein Stern mehr frei."}));
            return Transition::stay();
        }
        editor::Plan to = plan();
        to.tasks.push_back(*task);
        change({"a new goal", "ein neues Ziel"}, std::move(to));
        place_->task = task->id;
        place_->field = task->card == Card::settle ? FieldKind::star : FieldKind::none;
        if (place_->field == FieldKind::star) {
            to_the_map();
        }
    } else if (console_) {
        return press_console(id);
    }
    return Transition::stay();
}

// ---- input --------------------------------------------------------------------------------------------------------

Transition EditorScreen::key(const InputEvent& e) {
    keys_ = true;
    const bool letter = e.key == Key::character && e.ctrl && !e.alt;
    if (letter && (e.character == 'z' || e.character == 'y')) {
        return press(e.character == 'y' || e.shift ? kRedo : kUndo);
    }
    if (letter && console_ && (e.character == '+' || e.character == '-')) {
        return press(e.character == '+' ? kZoom : kZoom + 1);
    }
    switch (e.key) {
        case Key::escape:
            return back();
        case Key::tab:
            step_focus(e.shift ? -1 : 1);
            return Transition::stay();
        case Key::page_up:
        case Key::page_down: {
            const bool down = e.key == Key::page_down;
            if (console_) {
                next_view(down ? 1 : -1);
                return Transition::stay();
            }
            const EditorPage last = down ? EditorPage::words : place_->from_chart ? EditorPage::who : EditorPage::name;
            if (place_->page != last) {
                go(static_cast<EditorPage>(static_cast<int>(place_->page) + (down ? 1 : -1)));
            }
            return Transition::stay();
        }
        case Key::function: {
            constexpr int kTextsKey = 6, kListKey = 7;
            return !console_               ? Transition::stay()
                   : e.number == kListKey  ? press(chart_spot::kListAll)
                   : e.number == kTextsKey ? press(texts_spot::kTextsPage)
                                           : Transition::stay();
        }
        default:
            break;
    }
    if (takes_text()) {
        if (e.key == Key::enter && place_->focus == kTitle) {
            return press(kNext);
        }
        if (e.key == Key::enter && place_->focus == kStarName) {
            step_focus(1);
            return Transition::stay();
        }
        if (text_key(e) || (e.key != Key::up && e.key != Key::down)) {
            return Transition::stay();
        }
    }
    if (map_key(e) || field_key(e)) {
        return Transition::stay();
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
            if (at->kind == Spot::Kind::field) {  // to its text, its star or its number
                if (place_->field == FieldKind::star) {
                    to_the_map();
                    put_focus(kStarName);
                } else if (const editor::Task* t = chosen_task();
                           t != nullptr && editor::number_of(*t, place_->field)) {
                    put_focus(kMore);
                } else if (t != nullptr) {
                    set_field(editor::stepped(*t, place_->field, 1, false, plan()), place_->field);
                }
                return Transition::stay();
            }
            Transition next = press(at->id);
            // What a press has taken away cannot hold the keys.
            const std::vector<Spot> now = spots();
            const auto still = std::ranges::find(now, place_->focus, &Spot::id);
            if (still == now.end() || !still->enabled) {
                step_focus(1);
            }
            return next;
        }
        default:
            break;
    }
    return Transition::stay();
}

void EditorScreen::follow_look() {
    const bool large = access_look().large_boxes;
    if (std::exchange(large_letters_, large) != large) {
        canvas_changed();
    }
}

Transition EditorScreen::handle(const InputEvent& e) {
    follow_look();
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    if (e.type == InputEvent::Type::mouse_move) {
        keys_ = false;
        const render::Rect map = places().map;
        const auto star = map.w > 0 ? star_map_under(work().galaxy(), map, e.pos) : std::nullopt;
        seen_star_ = star.value_or(-1);
    }
    // A text that is being marked, then the button that is held.
    if (const auto t = typed()) {
        const editor_parts::TypedField field = typed_field();
        if (place_->edit.mouse(e, field.rect, t->text, [&](render::Point at) {
                return field.place_at(t->text, place_->edit, first_line_, at);
            })) {
            if (field.lines) {
                show_cursor();
            }
            return Transition::stay();
        }
    }
    const std::vector<Spot> all = spots();
    const auto under = std::ranges::find_if(all, [&](const Spot& s) { return s.rect.contains(e.pos); });
    if (held_) {
        if (e.type == InputEvent::Type::mouse_move) {
            inside_ = under != all.end() && under->id == *held_;
        } else if (e.type == InputEvent::Type::mouse_up && e.button == MouseButton::left) {
            const int id = *std::exchange(held_, std::nullopt);
            inside_ = false;
            if (under != all.end() && under->id == id && under->enabled) {
                return press(id);
            }
        }
        return Transition::stay();
    }
    if (const Places now = places(); e.type == InputEvent::Type::mouse_wheel && now.area.w > 0) {
        const std::size_t count = area_field(now).all_lines(area_text()).size();
        const std::int64_t lowest = count > now.area_lines ? static_cast<std::int64_t>(count - now.area_lines) : 0;
        first_line_ = static_cast<std::size_t>(
            std::clamp<std::int64_t>(static_cast<std::int64_t>(first_line_) - e.wheel, 0, lowest));
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::mouse_down) {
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
            return Transition::stay();
        case Spot::Kind::text:
        case Spot::Kind::area: {
            const std::size_t first = first_line_;
            put_focus(under->id);
            first_line_ = first;  // the line under the pointer stays there (#2571)
            if (const auto t = typed()) {
                (void)place_->edit.mouse(e, under->rect, t->text, [&](render::Point at) {
                    return typed_field().place_at(t->text, place_->edit, first_line_, at);
                });
            }
            return Transition::stay();
        }
        case Spot::Kind::map:
            put_focus(kMap);
            if (const auto star = star_map_under(work().galaxy(), places().map, e.pos)) {
                cursor_star_ = *star;
                take_star(*star);
            }
            return Transition::stay();
        case Spot::Kind::field: {
            const bool again = under->on;
            put_focus(under->id);
            // A second click on a field with a few values takes the next one; a number has its buttons.
            const editor::Task* t = chosen_task();
            const bool few = place_->field == FieldKind::must || place_->field == FieldKind::rival ||
                             place_->field == FieldKind::treaty;
            if (t != nullptr && few && again) {
                set_field(editor::stepped(*t, place_->field, 1, false, plan()), place_->field);
            }
            if (place_->field == FieldKind::star) {
                to_the_map();
            }
            return Transition::stay();
        }
        case Spot::Kind::lamp: {
            const int id = under->id;
            put_focus(id);
            return press(id);
        }
    }
    return Transition::stay();
}

MarkFields EditorScreen::mark_fields() const {
    MarkFields out;
    const std::vector<Spot> all = spots();
    const auto at = std::ranges::find(all, place_->focus, &Spot::id);
    if (at != all.end() && at->kind != Spot::Kind::text && at->kind != Spot::Kind::area &&
        at->kind != Spot::Kind::map) {
        out.chosen = at->rect;
        out.light = at->kind == Spot::Kind::button || at->kind == Spot::Kind::key
                        ? MarkLight::metal  // as the lettering
                    : at->kind == Spot::Kind::field ? MarkLight::green
                    : console_                      ? MarkLight::metal
                                                    : MarkLight::orange;
        out.own_light = console_ && at->kind == Spot::Kind::field;  // the large page lights its ground itself
    }
    return out;
}

std::optional<std::size_t> EditorScreen::stepped_line() const {
    const int at = place_->focus;
    const bool steps = at == kLess || at == kMore || at == kUndo || at == kRedo || at == kNewGalaxy || at == kZoom ||
                       at == kZoom + 1 || at >= kFieldOfTask;
    return steps ? std::optional{static_cast<std::size_t>(at)} : std::nullopt;
}

Transition EditorScreen::tick() {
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
    auto version = editor_parts::on_two_versions(*desk_, host_, [this](int id) { return press(id); });
    return version ? std::move(*version) : Transition::stay();
}

ClickSound EditorScreen::click_sound(render::Point at) const {
    const std::vector<Spot> all = spots();
    const auto under = std::ranges::find_if(all, [&](const Spot& s) { return s.rect.contains(at); });
    return under == all.end() || !under->enabled                                 ? ClickSound::none
           : under->kind == Spot::Kind::button || under->kind == Spot::Kind::key ? ClickSound::button
                                                                                 : ClickSound::field;
}

bool EditorScreen::drag_from(render::Point press) const {
    const std::vector<Spot> all = spots();
    return std::ranges::any_of(all, [&](const Spot& s) {
        return (s.kind == Spot::Kind::text || s.kind == Spot::Kind::area) && s.rect.contains(press);
    });
}

void EditorScreen::other_opens() {
    place_->edit.end_drag();
    held_.reset();
    inside_ = false;
}

// ---- explanations ---------------------------------------------------------------------------------------------------

std::optional<std::pair<std::string, std::string>> EditorScreen::help_of(int id) const {
    struct Help {
        int from, to;
        Bilingual title, text;
    };
    constexpr std::array kTexts{
        Help{kStrength,
             kStrength + 2,
             {"How strong?", "Wie stark?"},
             {"Weak: this opponent begins without ships and settles later. Equal: as in every new game. Strong: it "
              "has 300 BC and a colony ship more.",
              "Schwach: Dieser Gegner beginnt ohne Schiffe und siedelt später. Gleich stark: wie in jedem neuen "
              "Spiel. Stark: Er hat 300 BC und ein Kolonieschiff mehr."}},
        Help{kSeat,
             kSeat + 3,
             {"Who plays?", "Wer spielt?"},
             {"You choose the race of the player and one to three opponents. Each race can take part only once.",
              "Du wählst das Volk des Spielers und einen bis drei Gegner. Jedes Volk kann nur einmal dabei sein."}},
        Help{kNewGalaxy,
             kGalaxyBefore,
             {"Another galaxy", "Eine andere Galaxie"},
             {"Every galaxy is a new one. The player finds exactly the one you see here. Goals and numbers follow it, "
              "as long as you have not changed them.",
              "Jede Galaxie ist neu. Der Spieler findet genau die, die du hier siehst. Ziele und Zahlen folgen ihr, "
              "solange du sie nicht geändert hast."}},
        Help{kSize,
             kSize + 3,
             {"Size", "Größe"},
             {"A small galaxy is played in an evening, a huge one takes many.",
              "Eine kleine Galaxie ist an einem Abend gespielt, eine riesige braucht viele."}},
        Help{kCard,
             kCard,
             {"Hold", "Halten"},
             {"The player needs so many star systems, and has to keep them for some turns.",
              "Der Spieler braucht so viele Sternsysteme und muss sie einige Spielzüge lang behalten."}},
        Help{kCard + 1,
             kCard + 1,
             {"Settle", "Siedeln"},
             {"The player needs a colony or an outpost at a star that you choose on the map and give a name.",
              "Der Spieler braucht eine Kolonie oder einen Außenposten an einem Stern, den du auf der Karte aussuchst "
              "und benennst."}},
        Help{kCard + 2,
             kCard + 2,
             {"Destroy", "Vernichten"},
             {"An opponent must be gone from the galaxy.", "Ein Gegner muss aus der Galaxie verschwunden sein."}},
        Help{kCard + 3,
             kCard + 3,
             {"Treaty", "Vertrag"},
             {"The player needs a treaty with an opponent: an alliance, non-aggression, trade or research.",
              "Der Spieler braucht einen Vertrag mit einem Gegner: Bündnis, Nichtangriff, Handel oder Forschung."}},
        Help{kCard + 4,
             kCard + 4,
             {"Survive", "Ausharren"},
             {"The player's empire must still be there after so many turns.",
              "Das Reich des Spielers muss nach so vielen Spielzügen noch bestehen."}},
        Help{kCard + 5,
             kCard + 5,
             {"Save", "Sparen"},
             {"The player needs so much money in the treasury at the same time.",
              "Der Spieler braucht so viel Geld auf einmal in der Schatzkammer."}},
        Help{
            kFieldOfTask,
            kFieldOfTask + 99,
            {"A goal", "Ein Ziel"},
            {"The bright words can be changed: click one, then use - and +, or type a number. Without a limit the goal "
             "can be reached at any time.",
             "Die hellen Wörter lassen sich ändern: Klicke eines an, dann nimm - und + oder tippe eine Zahl. Ohne "
             "Grenze lässt sich das Ziel jederzeit erreichen."}},
        Help{kUndo,
             kUndo,
             {"Undo", "Rückgängig"},
             {"Takes back what you did last, step by step, up to a thousand times. Ctrl + Z does the same, Ctrl + Y "
              "does "
              "it again.",
              "Nimmt zurück, was du zuletzt getan hast, Schritt für Schritt, bis zu tausendmal. Strg + Z tut dasselbe, "
              "Strg + Y macht es wieder."}},
        Help{kRulesPage,
             kRulesPage,
             {"Goals and events", "Ziele und Ereignisse"},
             {"Everything that is to be done and that happens on this map: messages, ships, attacks, new goals. More "
              "kinds of goals are there, too.",
              "Alles, was auf dieser Karte zu tun ist und geschieht: Nachrichten, Schiffe, Angriffe, neue Ziele. Dort "
              "gibt es auch mehr Arten von Zielen."}},
        Help{kPlay,
             kPlay,
             {"Play it", "Spielen"},
             {"Starts your campaign as it is now. A bar over the map leads back here. Nothing of it is saved. "
              "Medals, points and the card at the end come as for a player.",
              "Startet deine Kampagne, wie sie jetzt ist. Eine Leiste über der Karte führt hierher zurück. Davon wird "
              "nichts gespeichert. Medaillen, Punkte und die Urkunde am Ende kommen wie beim Spieler."}},
        Help{kArea,
             kArea,
             {"The words", "Der Text"},
             {"As long as you change nothing, the program writes this text from your goals. An empty text gets it "
              "back.",
              "Solange du nichts änderst, schreibt das Programm diesen Text nach deinen Zielen. Ein leerer Text "
              "bekommt ihn wieder."}},
        Help{kStory,
             kStory,
             {"The story", "Die Geschichte"},
             {"Shows your campaign as a chart: more maps, scenes with text, choices and several endings. Ready-made "
              "stories to begin with are there, too. This map stays as it is.",
              "Zeigt deine Kampagne als Bild: mehr Karten, Szenen mit Text, Entscheidungen und mehrere Enden. Auch "
              "fertige Geschichten zum Anfangen gibt es dort. Diese Karte bleibt, wie sie ist."}},
        Help{kConsole,
             kConsole,
             {"All at once", "Alles zugleich"},
             {"The map, the goals and the words on one large page. It is as fine as your window allows.",
              "Karte, Ziele und Text auf einer großen Seite. Sie ist so fein, wie dein Fenster es erlaubt."}},
        Help{kZoom,
             kZoom + 1,
             {"Zoom", "Zoom"},
             {"Plus makes everything on this page larger, minus shows more of it. Ctrl + Plus and Ctrl + Minus do the "
              "same.",
              "Plus macht alles auf dieser Seite größer, Minus zeigt mehr davon. Strg + Plus und Strg + Minus tun "
              "dasselbe."}},
        Help{kRedo,
             kRedo,
             {"Redo", "Erneut"},
             {"Does again what you have taken back. Ctrl + Y does the same.",
              "Tut wieder, was du zurückgenommen hast. Strg + Y tut dasselbe."}},
        Help{kRemoveTask,
             kRemoveTask,
             {"Remove a goal", "Ein Ziel entfernen"},
             {"Takes away the goal that is lit. Undo brings it back.",
              "Nimmt das Ziel weg, das leuchtet. Rückgängig bringt es zurück."}},
        Help{kShow,
             kShow,
             {"Show it", "Zeigen"},
             {"Shows the words in the box of the game, as the player will read them.",
              "Zeigt den Text im Fenster des Spiels, so wie der Spieler ihn lesen wird."}},
    };
    const auto found = std::ranges::find_if(kTexts, [id](const Help& h) { return id >= h.from && id <= h.to; });
    if (found == kTexts.end()) {
        return std::nullopt;
    }
    return std::pair{say(found->title), say(found->text)};
}

}  // namespace openmoo2::ui
