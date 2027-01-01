// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The page "goals and events" of the campaign editor: what a click or a key does, and what is said. Where everything
// stands is in editor_rules_places.cpp, the drawing in editor_rules_draw.cpp.
#include "openmoo2/ui/editor_rules.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <limits>
#include <utility>

#include "editor_places.hpp"
#include "editor_rules_places.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_chart.hpp"
#include "openmoo2/ui/editor_texts.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/units.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {

using namespace editor_parts;
using namespace editor_rules;
using namespace editor_spot;
using namespace rules_spot;
using chart_spot::kShowMe;
using editor::Advice;
using editor::Form;
using editor::IdKind;
using editor::LineKind;
using editor::Path;
using editor::Point;
using editor::Rule;
using editor::RuleEdit;
using editor::RuleKind;
using editor::RuleLine;
using editor::RuleRef;
using editor::Slot;
using editor::SlotKind;
using Lamp = editor::Work::Lamp;

namespace {

constexpr int kNoteTicks = 4 * ScreenStack::kTicksPerSecond;
constexpr int kLookOutsideTicks = 2 * ScreenStack::kTicksPerSecond;
constexpr std::uint32_t kLookAheadTicks = 3;
constexpr std::size_t kLongestText = 1500, kLongestNote = 400, kLongestName = 30;  // bytes
constexpr std::int32_t kFirstMove = 4;  // a shorter way of the held pointer is a click

render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}
std::size_t letters(std::string_view text) {
    return static_cast<std::size_t>(
        std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
}

}  // namespace

MapRulesScreen::MapRulesScreen(std::shared_ptr<const EditorArt> art, std::shared_ptr<const EditorNames> names,
                               std::shared_ptr<EditorDesk> desk, Language language, EditorHost host)
    : art_(std::move(art)),
      names_(std::move(names)),
      desk_(std::move(desk)),
      place_(&desk_->place),
      language_(language),
      host_(std::move(host)),
      backdrop_(std::make_unique<Backdrop>()),
      shown_(std::make_unique<Shown>()),
      large_letters_(access_look().large_boxes) {
    make_names();
    RulesPlace& p = place_->rules;
    if (chosen() == nullptr) {
        p.rule = rules().empty() ? std::nullopt : std::optional{rules().front().ref};
        p.line.clear();
        p.member.clear();
    }
    if (place_->focus == 0) {
        p.open = Open::none;
        p.typing = false;
        place_->focus = kList;
    }
    keep_in_sight();
    if (const auto aim = std::exchange(place_->aim, std::nullopt); aim && aim->station == p.station) {
        show_target(*aim);
    }
    OPENMOO2_LOG_DEBUG("ui", "campaign editor: goals and events, {} of them", rules().size());
}

MapRulesScreen::~MapRulesScreen() = default;

std::optional<OwnSize> MapRulesScreen::own_size() const {
    return OwnSize{kConsoleLeast, place_->finer};
}
void MapRulesScreen::own_size_room(bool larger, bool finer, std::int32_t steps) {
    size_room_ = {larger, finer};
    place_->finer = steps;
}

// ---- names ----------------------------------------------------------------------------------------------------------

std::string MapRulesScreen::race_name(int race) const {
    if (names_ == nullptr || race < 0 || static_cast<std::size_t>(race) >= kEditorRaces) {
        return race < 0 ? say({"a random race", "ein zufälliges Volk"}) : std::format("{}", race);
    }
    const std::string& name = names_->races[static_cast<std::size_t>(race)];
    return name.empty() ? std::format("{}", race) : name;
}

// An opponent is called as its people; two of one kind cannot be on a map, but several may be drawn by lot.
std::string MapRulesScreen::empire_name(std::string_view id) const {
    const JsonValue* list = in_map({std::string{"empires"}});
    if (list == nullptr) {
        return {};
    }
    for (const JsonValue& e : list->items) {
        const JsonValue* name = e.find("id");
        if (name != nullptr && name->is_string() && name->string == id) {
            const JsonValue* race = e.find("race");
            const bool known = race != nullptr && race->is_integer() && race->integer >= 0;
            return known ? race_name(static_cast<int>(std::min<std::int64_t>(race->integer, 999)))
                         : editor::shown_id(id);
        }
    }
    return {};
}

void MapRulesScreen::make_names() {
    said_names_.empire = [this](std::string_view id) { return empire_name(id); };
    if (names_ != nullptr) {
        const auto of = [](const std::vector<std::string>& list, int number) {
            return number >= 0 && static_cast<std::size_t>(number) < list.size()
                       ? list[static_cast<std::size_t>(number)]
                       : std::string{};
        };
        if (!names_->technologies.empty()) {
            said_names_.data = [this, of](SlotKind kind, int number) {
                return of(kind == SlotKind::technology ? names_->technologies
                          : kind == SlotKind::building ? names_->buildings
                                                       : names_->leaders,
                          number);
            };
        }
        said_names_.hull = [this, of](int hull) { return of(names_->hulls, hull); };
        said_names_.money = names_->money;
    }
    said_names_.star = [this](int star) {
        const editor::GalaxyFacts* g = galaxy();
        const bool there = g != nullptr && star >= 0 && static_cast<std::size_t>(star) < g->stars.size();
        const std::string name = there ? g->stars[static_cast<std::size_t>(star)].name : std::string{};
        return !name.empty() ? name : star < 0 ? std::string{} : std::format("{} {}", say({"star", "Stern"}), star);
    };
}

const Shown& MapRulesScreen::shown() const {
    Shown& s = *shown_;
    if (!s.read || s.version != work().version() || s.german != german()) {
        s.version = work().version();
        s.german = german();
        s.read = true;
        s.rows_of.clear();
        s.flow_of.clear();
        s.rules = editor::read_rules(work().document(), station(), said_names_, german());
    }
    return s;
}

const JsonValue* MapRulesScreen::in_map(const Path& part) const {
    const editor::ChartStation* s = work().chart().find(station());
    if (s == nullptr) {
        return nullptr;
    }
    Path at{std::string{"campaign.json"}, std::string{"nodes"}, s->node};
    at.insert(at.end(), part.begin(), part.end());
    return work().document().find(at);
}

const Rule* MapRulesScreen::chosen() const {
    const auto& ref = place_->rules.rule;
    const auto at = ref ? std::ranges::find(rules(), *ref, &Rule::ref) : rules().end();
    return at != rules().end() ? &*at : nullptr;
}

// The line that is taken out, moved or joined; the first one that has something of its own when none was chosen.
const RuleLine* MapRulesScreen::chosen_line() const {
    const Rule* rule = chosen();
    if (rule == nullptr) {
        return nullptr;
    }
    const auto at = std::ranges::find_if(
        rule->lines, [&](const RuleLine& l) { return l.kind != LineKind::head && l.outer == place_->rules.line; });
    if (at != rule->lines.end()) {
        return &*at;
    }
    const auto first = std::ranges::find_if(rule->lines, [](const RuleLine& l) { return l.kind != LineKind::head; });
    return first != rule->lines.end() ? &*first : nullptr;
}

Path MapRulesScreen::line_of_field(std::size_t number) const {
    const Flow& f = flow(places());
    const Rule* rule = chosen();
    return rule != nullptr && number < f.fields.size() ? rule->lines[f.fields[number].line].outer : Path{};
}

// ---- the open field -------------------------------------------------------------------------------------------------

MapRulesScreen::Field MapRulesScreen::open_field() const {
    const RulesPlace& p = place_->rules;
    const Rule* rule = chosen();
    const JsonValue* part = p.member.empty() || rule == nullptr ? nullptr : in_map(p.part);
    if (part == nullptr || !part->is_object()) {
        return {};
    }
    const auto name = [&](std::string_view member) {
        const JsonValue* v = part->find(member);
        return v != nullptr && v->is_string() ? std::string_view{v->string} : std::string_view{};
    };
    const bool joined = part->find("all") != nullptr || part->find("any") != nullptr || part->find("some") != nullptr;
    const Slot* slot = nullptr;
    if (joined) {
        for (const Slot* s : {&editor::join_slot(), &editor::group_slot(), &editor::some_slot()}) {
            slot = s->member == p.member ? s : slot;
        }
    } else {
        const Form* form = !name("is").empty()                  ? editor::condition_form(name("is"))
                           : !name("do").empty()                ? editor::effect_form(name("do"))
                           : rule->ref.kind == RuleKind::goal   ? &editor::goal_form()
                           : rule->ref.kind == RuleKind::defeat ? &editor::defeat_form()
                           : rule->ref.kind == RuleKind::event  ? &editor::event_form()
                                                                : nullptr;
        slot = form != nullptr ? form->slot(p.member) : nullptr;
    }
    part = slot != nullptr ? editor::part_of(work().document(), *part, *slot) : nullptr;
    return part == nullptr ? Field{} : Field{slot, part, part->find(editor::member_in(*part, *slot))};
}

std::optional<IdKind> MapRulesScreen::id_kind(const Field& f) const {
    if (f.slot == nullptr || f.value == nullptr || !f.value->is_string()) {
        return std::nullopt;
    }
    switch (f.slot->kind) {
        case SlotKind::flag:
        case SlotKind::counter:
            return editor::ids_of(work().document(), IdKind::variable).contains(f.value->string)
                       ? std::optional{IdKind::variable}
                       : std::nullopt;
        case SlotKind::group:
            return editor::ids_of(work().document(), IdKind::group, station()).contains(f.value->string)
                       ? std::optional{IdKind::group}
                       : std::nullopt;
        case SlotKind::result:
            return f.value->string != "won" && f.value->string != "lost" ? std::optional{IdKind::result} : std::nullopt;
        default:
            return std::nullopt;
    }
}

std::string MapRulesScreen::place_of_field() const {
    const Field f = open_field();
    if (f.slot == nullptr || f.slot->kind != SlotKind::place) {
        return {};
    }
    return f.value != nullptr && f.value->is_string() && !f.value->string.empty() ? f.value->string : std::string{"?"};
}

std::string MapRulesScreen::question() const {
    const Field f = open_field();
    if (f.slot != nullptr) {
        return said(f.slot->ask);
    }
    const Rule* rule = chosen();
    if (rule == nullptr) {
        return say({"There is nothing here yet. Add a goal or an event.",
                    "Hier ist noch nichts. Füge ein Ziel oder ein Ereignis hinzu."});
    }
    return rule->simple || place_->rules.extended
               ? say({"Click a bright word to change it.", "Klicke ein helles Wort an, um es zu ändern."})
               : say({"Some of this is changed in the extended view only.",
                      "Einiges davon lässt sich nur in der erweiterten Ansicht ändern."});
}

// ---- texts ----------------------------------------------------------------------------------------------------------

std::optional<MapRulesScreen::Typed> MapRulesScreen::typed_of(const Field& f) const {
    using What = Typed::What;
    if (f.slot == nullptr || f.part == nullptr) {
        return std::nullopt;
    }
    const std::string value = f.value != nullptr && f.value->is_string() ? f.value->string : std::string{};
    const auto word = [&](const std::string& name) {
        const JsonValue* package = work().document().find({std::string{"campaign.json"}, std::string{"package"}});
        const JsonValue* language = package != nullptr ? package->find("default_language") : nullptr;
        const JsonValue* v = language == nullptr || !language->is_string() || name.empty()
                                 ? nullptr
                                 : work().document().find({"text/" + language->string + ".json", name});
        return v != nullptr && v->is_string() ? std::optional{v->string} : std::nullopt;
    };
    switch (f.slot->kind) {
        case SlotKind::text: {
            const auto text = word(value);
            return text ? std::optional{Typed{What::text, *text, value, {}, kLongestText, true}} : std::nullopt;
        }
        case SlotKind::note:
            return Typed{What::note, value, {}, {}, kLongestNote, false};
        case SlotKind::place: {
            const JsonValue* places = in_map({std::string{"places"}});
            if (places == nullptr) {
                return std::nullopt;
            }
            for (const JsonValue& p : places->items) {
                const JsonValue* id = p.find("id");
                if (id != nullptr && id->is_string() && id->string == value) {
                    const JsonValue* name = p.find("name");
                    const std::string called = name != nullptr && name->is_string() ? name->string : std::string{};
                    return Typed{What::place, word(called).value_or(std::string{}), value,
                                 {},          campaign::kStarNameLetters,           false};
                }
            }
            return std::nullopt;
        }
        default:
            break;
    }
    if (const auto kind = id_kind(f)) {
        const RulesPlace& p = place_->rules;
        return Typed{What::id, p.typing ? p.raw : editor::shown_id(value), value, *kind, kLongestName, false};
    }
    return std::nullopt;
}

std::optional<MapRulesScreen::Typed> MapRulesScreen::typed() const {
    return place_->focus == kNameField || place_->focus == kTextField ? typed_of(open_field()) : std::nullopt;
}

bool MapRulesScreen::takes_text() const noexcept {
    return place_->focus == kNameField || place_->focus == kTextField;
}

TypedField MapRulesScreen::typed_field(const Places& at) const {
    if (place_->focus == kTextField) {
        return {.rect = at.text,
                .width = at.font->measure(),
                .lines = true,
                .pitch = at.font->pitch(),
                .rows = at.text_rows};
    }
    return {.rect = at.name, .width = at.font->measure()};
}

TextRule MapRulesScreen::rule_of(const Typed& t) const {
    TextRule out = own_text_rule(text_tools(), t.most, t.lines);
    if (t.what == Typed::What::place) {        // counted in letters, and only what a star's name can hold
        constexpr std::int32_t kWidest = 112;  // as in the guide: the game's own box takes no wider name
        out.room = [most = t.most,
                    width = editor_places::measure(art_ ? art_->metal.get() : nullptr, TextLook{.font = 3})](
                       const std::string& text, std::size_t, std::string_view sign) {
            constexpr std::string_view kNot = "[]{}$#|";
            return letters(text) + letters(sign) <= most && kNot.find(sign) == std::string_view::npos &&
                   width(text) <= kWidest;
        };
    }
    return out;
}

void MapRulesScreen::store(const Typed& t) {
    using What = Typed::What;
    leave_anyway_ = play_anyway_ = false;
    tell({});
    editor::Work& desk = *desk_->work;
    RulesPlace& p = place_->rules;
    editor::Words fault;
    switch (t.what) {
        case What::place:
            fault = desk.type_place(say({"the name of a star", "der Name eines Sterns"}), station(), t.id, t.text);
            break;
        case What::id: {
            const auto now = desk.type_id(say({"a name", "ein Name"}), t.kind, station(), t.id, t.text);
            if (!now) {
                fault = now.error();
            } else {
                p.raw = t.text;
                p.typing = true;
            }
            break;
        }
        case What::text: {
            const editor::ChartStation* s = work().chart().find(station());
            if (s == nullptr) {
                return;
            }
            Path named{std::string{"campaign.json"}, std::string{"nodes"}, s->node};
            named.insert(named.end(), p.part.begin(), p.part.end());
            const Field f = open_field();
            const bool count = f.slot != nullptr && f.slot->of_count && in_map(p.part) != nullptr;
            if (count) {  // the name of a count stands with it, for every map
                named = editor::count_path(work().document(), *in_map(p.part));
            }
            named.emplace_back(p.member);
            const bool message = in_map(p.part) != nullptr && in_map(p.part)->find("do") != nullptr;
            fault =
                desk.type_text(say({"the words", "der Text"}), named, t.text,
                               count     ? editor::Words{"Count", "Zahl"}
                               : message ? editor::Words{"A message has come in.", "Eine Nachricht ist eingetroffen."}
                                         : editor::Words{"This is to be done.", "Das ist zu tun."});
            break;
        }
        case What::note: {
            const Field f = open_field();
            const Path part = p.part;
            const auto did = desk.change_rules(
                say({"a note", "eine Notiz"}), station(),
                [&](const RuleEdit& e) {
                    return t.text.empty() ? e.remove_field(part, *f.slot)
                                          : e.choose(part, *f.slot, {.value = editor::text_value(t.text)});
                },
                "note" + editor::path_text(part));
            fault = did.fault;
            break;
        }
    }
    if (!fault.empty()) {
        tell(said(fault));
    }
}

void MapRulesScreen::show_cursor() {
    if (const auto t = typed(); t && place_->focus == kTextField) {
        if (const Places at = places(); at.answer.w > 0) {
            typed_field(at).show_cursor(t->text, place_->edit, place_->rules.first_line);
        }
    }
}

// ---- what is said ---------------------------------------------------------------------------------------------------

void MapRulesScreen::tell(std::string text) {
    note_ = std::move(text);
    note_ticks_ = note_.empty() ? 0 : kNoteTicks;
    // A message stands in the place of the line's buttons, whatever has brought it: a key such as Ctrl+Z, too.
    if (!note_.empty() && (place_->focus == kShowMe || place_->focus == kRepair)) {
        keep_in_sight();
    }
}

std::string MapRulesScreen::status() const {
    if (!note_.empty()) {
        return note_;
    }
    if (work().lamp() == Lamp::outside) {
        return say(editor_parts::kTwoVersions);
    }
    if (work().lamp() == Lamp::not_saved) {
        return said(work().why());
    }
    const int star = keys_ && place_->focus == kMap ? cursor_star_ : keys_ ? -1 : seen_star_;
    if (const editor::GalaxyFacts* g = galaxy(); g != nullptr && star >= 0) {
        return std::format("{}: {}", said_names_.star(star),
                           editor::star_words(*g, star, german(), work().changes_planets_at_start(station())));
    }
    if (galaxy() == nullptr && place_->focus == kMap) {
        return say(
            {"The stars of this map cannot be shown here.", "Die Sterne dieser Karte sind hier nicht zu sehen."});
    }
    if (work().checking()) {
        return said(work().advice().text);
    }
    const std::vector<Point> all = points();
    if (all.empty()) {
        return say({"No mistake found.", "Kein Fehler gefunden."});
    }
    const std::size_t at = std::min(point_, all.size() - 1);
    return all.size() > 1 ? std::format("{} ({} {} {})", said(all[at].text), at + 1, say({"of", "von"}), all.size())
                          : said(all[at].text);
}

// ---- going round ----------------------------------------------------------------------------------------------------

void MapRulesScreen::put_focus(int id) {
    const int before = std::exchange(place_->focus, id);
    RulesPlace& p = place_->rules;
    digits_ = 0;
    minus_ = false;
    if (before != id) {
        desk_->work->finish_typing();
        p.typing = false;
    }
    if (id >= kRuleField) {
        const Flow& f = flow(places());
        const auto number = static_cast<std::size_t>(id - kRuleField);
        if (const Rule* rule = chosen(); rule != nullptr && number < f.fields.size()) {
            const Flow::FieldAt at = f.fields[number];
            auto [part, member] = field_at(at.line, at.piece);
            open_part(part, rule->lines[at.line].outer, member);
        }
        show_field();
        return;
    }
    if (id >= kHandle) {
        if (const Rule* rule = chosen();
            rule != nullptr && static_cast<std::size_t>(id - kHandle) < rule->lines.size()) {
            p.line = rule->lines[static_cast<std::size_t>(id - kHandle)].outer;
        }
        show_field();
        return;
    }
    if (id == kMap && cursor_star_ < 0) {
        cursor_star_ = galaxy() != nullptr ? editor::home_of(*galaxy(), 0) : -1;
    }
    if (before == id && takes_text()) {
        return;
    }
    place_->edit = TextEdit{};
    if (const auto t = typed()) {
        if (t->lines) {
            p.first_line = 0;
            show_cursor();
        } else {  // a name begins with everything marked
            place_->edit.put(t->text, 0, false);
            place_->edit.put(t->text, t->text.size(), true);
        }
    }
}

// Another field is the open one.
void MapRulesScreen::open_part(const Path& part, const Path& line, std::string_view member) {
    RulesPlace& p = place_->rules;
    if (p.part != part || p.member != member) {
        desk_->work->finish_typing();
        p.part = part;
        p.member = member;
        p.first_line = 0;
        p.level = 1;
        p.typing = false;
        place_->edit = TextEdit{};
    }
    p.line = line;
}

// The field or line the keys are at comes into sight.
void MapRulesScreen::show_field() {
    const Places at = places();
    if (at.sentences.h <= 0 || place_->focus < kHandle) {
        return;
    }
    const Flow& f = flow(at);
    std::int32_t& scroll = place_->rules.scroll;
    std::int32_t top = -1, bottom = 0;
    if (place_->focus >= kRuleField) {
        const auto n = static_cast<std::size_t>(place_->focus - kRuleField);
        if (n < f.fields.size()) {
            top = f.fields[n].rect.y;
            bottom = top + f.fields[n].rect.h;
        }
    } else {
        for (const Flow::Handle& h : f.handles) {
            if (h.line == static_cast<std::size_t>(place_->focus - kHandle)) {
                top = h.rect.y;
                bottom = top + h.rect.h;
            }
        }
    }
    if (top >= 0) {
        // The words over the first line come into sight with it.
        const std::int32_t pitch = at.font->pitch() + 5;
        scroll = std::min(scroll, top <= pitch + 2 ? 0 : top);
        scroll = std::max(scroll, bottom + 2 - at.sentences.h);
    }
    scroll = std::clamp(scroll, 0, std::max(f.bottom - at.sentences.h, 0));
}

void MapRulesScreen::step_focus(int by) {
    const std::vector<Spot> all = make_spots(true);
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

bool MapRulesScreen::move_focus(int right, int down) {
    const std::vector<Spot> all = make_spots(true);
    const auto from = std::ranges::find(all, place_->focus, &Spot::id);
    if (from == all.end()) {
        step_focus(1);
        return true;
    }
    const render::Point a = middle(from->rect);
    std::int32_t least = std::numeric_limits<std::int32_t>::max();
    int best = 0;
    // Fields that are scrolled away are reached from the other ones of their rule only.
    const Places at = places();
    const auto seen = [&](const render::Rect& r) {
        return r.y >= at.sentences.y && r.y + r.h <= at.sentences.y + at.sentences.h;
    };
    for (const Spot& s : all) {
        if (s.id >= kHandle && from->id < kHandle && !seen(s.rect)) {
            continue;
        }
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

// Nothing is chosen that is not there any more, and the keys never stand on what is not shown now.
void MapRulesScreen::keep_in_sight() {
    RulesPlace& p = place_->rules;
    if (chosen() == nullptr) {
        // The one that has taken its place, else the last one before it.
        const Rule* next = nullptr;
        for (const Rule& r : rules()) {
            const bool before =
                p.rule && (r.ref.kind < p.rule->kind || (r.ref.kind == p.rule->kind && r.ref.number <= p.rule->number));
            next = next == nullptr || before ? &r : next;
        }
        p.rule = next != nullptr ? std::optional{next->ref} : std::nullopt;
        p.line.clear();
        p.member.clear();
        p.scroll = 0;
        if (p.open == Open::condition || p.open == Open::effect || p.open == Open::more || p.open == Open::value) {
            p.open = Open::none;
        }
    }
    if (open_field().slot == nullptr) {
        p.member.clear();
        p.typing = false;
        if (p.open == Open::value) {
            p.open = Open::none;
        }
    }
    if (p.tab == Tab::sentence && chosen() == nullptr) {
        p.tab = Tab::list;
    }
    const std::size_t count = rows().size();
    p.row = std::min(p.row, count > 0 ? count - 1 : 0);
    const Places at = places();
    if (at.list.w > 0) {
        const auto fit = static_cast<std::size_t>(std::max(at.list.h / at.row_pitch, 1));
        std::size_t& first = taking() ? p.first_row : p.first_rule;
        first = std::min(first, count > fit ? count - fit : 0);
    }
    if (at.sentences.w > 0) {
        p.scroll = std::clamp(p.scroll, 0, std::max(flow(at).bottom - at.sentences.h, 0));
    }
    // The number of a field changes with the sentences: the keys stay at the field that is open.
    if (place_->focus >= kRuleField && !p.member.empty()) {
        const std::vector<Spot> all = make_spots(true);
        const auto open = std::ranges::find_if(all, [](const Spot& s) { return s.id >= kRuleField && s.on; });
        if (open != all.end()) {
            place_->focus = open->id;
            show_field();
            return;
        }
    }
    const auto there = [&](int id) {
        const std::vector<Spot> all = make_spots(true);
        const auto spot = std::ranges::find(all, id, &Spot::id);
        return spot != all.end() && spot->enabled;
    };
    if (there(place_->focus)) {
        return;
    }
    const int f = place_->focus;
    if (!at.tabs.empty() && !taking()) {  // one thing at a time: the part the keys are at comes into sight
        const Tab wanted = f == kMap || f == kTimeLine                          ? Tab::map
                           : f == kList || (f >= kAddRule && f < kAddCondition) ? Tab::list
                           : f >= kAddCondition && chosen() != nullptr          ? Tab::sentence
                                                                                : p.tab;
        p.tab = wanted;
        if (there(f)) {
            return;
        }
    }
    for (const int id : {taking() ? kPick : kList, kAddRule, kBack}) {
        if (there(id)) {
            put_focus(id);
            return;
        }
    }
}

void MapRulesScreen::canvas_changed() {
    seen_star_ = -1;
    other_opens();
    keep_in_sight();
    show_field();
    show_cursor();
    // The chosen row stays in sight.
    const std::vector<Row>& all = rows();
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (taking() ? i == place_->rules.row : !all[i].heading && place_->rules.rule == rules()[all[i].number].ref) {
            show_row(i);
        }
    }
}

void MapRulesScreen::follow_look() {
    const bool large = access_look().large_boxes;
    if (std::exchange(large_letters_, large) != large) {
        canvas_changed();
    }
}

// ---- lists ----------------------------------------------------------------------------------------------------------

void MapRulesScreen::show_row(std::size_t row) {
    const Places at = places();
    if (at.list.w == 0) {
        return;
    }
    const auto fit = static_cast<std::size_t>(std::max(at.list.h / at.row_pitch, 1));
    std::size_t& first = first_row();
    // With the first one its heading comes into sight.
    const std::vector<Row>& all = rows();
    const std::size_t from = row > 0 && row - 1 < all.size() && all[row - 1].heading ? row - 1 : row;
    first = std::min(first, from);
    if (row >= first + fit) {
        first = row + 1 - fit;
    }
}

void MapRulesScreen::choose(const RuleRef& rule) {
    RulesPlace& p = place_->rules;
    if (p.rule != rule) {
        desk_->work->finish_typing();
        p.rule = rule;
        p.line.clear();
        p.member.clear();
        p.scroll = 0;
        p.typing = false;
    }
    if (p.open != Open::none) {
        close_rows();
    }
    const std::vector<Row>& all = rows();
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (!all[i].heading && rules()[all[i].number].ref == rule) {
            show_row(i);
        }
    }
}

void MapRulesScreen::open_rows(Open open) {
    desk_->work->finish_typing();
    RulesPlace& p = place_->rules;
    p.typing = false;
    p.open = open;
    p.find.clear();
    p.first_row = 0;
    const std::vector<Row>& all = rows();
    const auto on = std::ranges::find(all, true, &Row::on);
    const auto first = std::ranges::find_if(all, [](const Row& r) { return !r.heading; });
    p.row = static_cast<std::size_t>((on != all.end() ? on : first != all.end() ? first : all.begin()) - all.begin());
    put_focus(kPick);
    show_row(p.row);
}

// Back from the list to what it was opened for.
void MapRulesScreen::close_rows() {
    RulesPlace& p = place_->rules;
    const Open was = std::exchange(p.open, Open::none);
    p.find.clear();
    if (was == Open::value || was == Open::more || was == Open::condition || was == Open::effect) {
        if (places().tabs.size() == 3) {
            p.tab = Tab::sentence;
        }
        const std::vector<Spot> all = make_spots(true);
        const auto field = std::ranges::find_if(all, [](const Spot& s) { return s.id >= kRuleField && s.on; });
        put_focus(field != all.end() && !p.member.empty() ? field->id
                  : was == Open::value                    ? kOpenList
                                       : kAddMore + (was == Open::condition ? kAddCondition - kAddMore
                                                     : was == Open::effect  ? kAddEffect - kAddMore
                                                                            : 0));
    } else {
        put_focus(kList);
    }
    keep_in_sight();
}

// The keys go to the sentences of the chosen one, where the canvas shows one thing at a time with their page: to its
// first field, or to that of the chosen line.
void MapRulesScreen::to_sentences(bool line) {
    RulesPlace& p = place_->rules;
    if (chosen() == nullptr) {
        keep_in_sight();
        return;
    }
    if (places().tabs.size() == 3) {
        p.tab = Tab::sentence;
    }
    const std::vector<Spot> all = make_spots(true);
    const auto is_field = [](const Spot& s) { return s.id >= kRuleField; };
    auto spot = std::ranges::find_if(all, [&](const Spot& s) {
        return line && is_field(s) && line_of_field(static_cast<std::size_t>(s.id - kRuleField)) == p.line;
    });
    spot = spot != all.end() ? spot : std::ranges::find_if(all, is_field);
    spot = spot != all.end() ? spot : std::ranges::find_if(all, [](const Spot& s) { return s.id >= kHandle; });
    put_focus(spot != all.end() ? spot->id : kLineOut);
    keep_in_sight();
}

void MapRulesScreen::walk_rows(int by) {
    const std::vector<Row>& all = rows();
    if (all.empty()) {
        return;
    }
    RulesPlace& p = place_->rules;
    const auto now = [&]() -> std::int64_t {
        if (taking()) {
            return static_cast<std::int64_t>(p.row);
        }
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (!all[i].heading && p.rule == rules()[all[i].number].ref) {
                return static_cast<std::int64_t>(i);
            }
        }
        return -1;
    }();
    const std::int64_t last = std::ssize(all) - 1;
    std::int64_t to = std::clamp<std::int64_t>(now + by, 0, last);
    // Over a heading, and back when nothing lies behind it.
    const std::int64_t one = by < 0 ? -1 : 1;
    while (to >= 0 && to <= last && all[static_cast<std::size_t>(to)].heading) {
        to += one;
    }
    if (to < 0 || to > last) {  // nothing but headings that way: the first or the last one there is
        to = by < 0 ? 0 : last;
        while (to >= 0 && to <= last && all[static_cast<std::size_t>(to)].heading) {
            to -= one;
        }
        if (to < 0 || to > last) {
            return;
        }
    }
    const auto row = static_cast<std::size_t>(to);
    if (taking()) {
        p.row = row;
        show_row(row);
    } else if (!all[row].heading) {
        choose(rules()[all[row].number].ref);
    }
}

void MapRulesScreen::take_row(std::size_t number) {
    if (number >= rows().size() || rows()[number].heading) {
        return;
    }
    const Row row = rows()[number];
    RulesPlace& p = place_->rules;
    if (!taking()) {
        choose(rules()[row.number].ref);
        return;
    }
    const RuleEdit edit{work().document(), station(), galaxy()};
    const Open open = p.open;
    const bool event = open == Open::event || open == Open::effect || open == Open::start;
    const bool card = open == Open::event && row.number >= kEventCardRow;
    if (!row.enabled) {  // the reason is said, and the list stays
        const std::vector<Form>& forms = event ? editor::effect_forms() : editor::condition_forms();
        tell(row.number < forms.size() ? said(edit.why_not(forms[row.number])) : std::string{});
        return;
    }
    const auto new_one = [&](Bilingual step, const std::function<editor::RuleResult(const RuleEdit&)>& make) {
        p.open = Open::none;
        p.find.clear();
        p.member.clear();
        do_step(step, make);
        to_sentences(true);
    };
    const Path line = chosen_line() != nullptr        ? chosen_line()->outer
                      : p.rule && chosen() != nullptr ? chosen()->at
                                                      : Path{};
    switch (open) {
        case Open::goal:
            new_one({"a new goal", "ein neues Ziel"},
                    [&](const RuleEdit& e) { return e.add_goal(editor::condition_forms()[row.number]); });
            break;
        case Open::defeat:
            new_one({"a new way to lose", "eine neue Niederlage"},
                    [&](const RuleEdit& e) { return e.add_defeat(editor::condition_forms()[row.number]); });
            break;
        case Open::event:
            new_one({"a new event", "ein neues Ereignis"}, [&](const RuleEdit& e) {
                return card ? e.add_event(static_cast<editor::EventCard>(row.number - kEventCardRow))
                            : e.add_event(editor::effect_forms()[row.number]);
            });
            break;
        case Open::start:
            new_one({"something at the start", "etwas am Anfang"},
                    [&](const RuleEdit& e) { return e.add_at_start(editor::effect_forms()[row.number]); });
            break;
        case Open::condition: {
            // Behind the chosen condition, else beside the whole "when".
            Path beside = line;
            const bool asks = beside.size() > 2 && beside[2] == editor::Step{std::string{"when"}};
            if (!asks && chosen() != nullptr) {
                beside = chosen()->at;
                beside.emplace_back(std::string{"when"});
            }
            new_one({"one more condition", "noch eine Bedingung"},
                    [&](const RuleEdit& e) { return e.add_condition(beside, editor::condition_forms()[row.number]); });
            break;
        }
        case Open::effect:
            new_one({"something more happens", "noch etwas geschieht"},
                    [&](const RuleEdit& e) { return e.add_effect(line, editor::effect_forms()[row.number]); });
            break;
        case Open::more: {
            const std::vector<Extra> all = extras();
            if (row.number >= all.size()) {
                return;
            }
            const Extra extra = all[row.number];
            do_step({"something more to it", "eine Ergänzung"},
                    [&](const RuleEdit& e) { return e.add_field(extra.part, *extra.slot); });
            close_rows();
            break;
        }
        case Open::value: {
            const Field f = open_field();
            if (f.slot == nullptr || row.number >= shown_->choices.size()) {
                return;
            }
            const editor::RuleChoice choice = shown_->choices[row.number];
            const Path part = p.part;
            do_step({"another choice", "eine andere Wahl"},
                    [&](const RuleEdit& e) { return e.choose(part, *f.slot, choice); });
            close_rows();
            // Something new has a name of the program's: it can be typed at once.
            if (choice.fresh >= 0 && typed_of(open_field())) {
                put_focus(kNameField);
            }
            break;
        }
        case Open::none:
            break;
    }
}

// ---- steps ----------------------------------------------------------------------------------------------------------

void MapRulesScreen::do_step(Bilingual step, const std::function<editor::RuleResult(const RuleEdit&)>& make,
                             const std::string& same) {
    leave_anyway_ = play_anyway_ = false;
    tell({});
    after(desk_->work->change_rules(say(step), station(), make, same));
}

// What a step has made is chosen.
void MapRulesScreen::after(const editor::Work::RuleDid& did) {
    if (!did.fault.en.empty()) {
        tell(said(did.fault));
        keep_in_sight();
        return;
    }
    RulesPlace& p = place_->rules;
    RuleRef rule;
    std::size_t line = 0;
    if (!did.chosen.empty() && editor::rule_at(rules(), did.chosen, rule, line)) {
        if (p.rule != rule) {
            p.rule = rule;
            p.scroll = 0;
        }
        p.line =
            did.chosen.size() > 2 || did.chosen.front() == editor::Step{std::string{"at_start"}} ? did.chosen : Path{};
        if (!did.member.empty()) {
            p.part = did.chosen;
            p.member = did.member;
            for (const RuleLine& l : chosen()->lines) {  // the line of a "not" is known by what stands around it
                p.line = l.part == did.chosen && l.kind != LineKind::head ? l.outer : p.line;
            }
        }
    } else if (did.chosen.empty()) {
        p.member.clear();
    }
    place_->edit = takes_text() ? place_->edit : TextEdit{};
    keep_in_sight();
}

void MapRulesScreen::set_number(std::int64_t value, bool /*typing*/) {
    const Field f = open_field();
    const RulesPlace& p = place_->rules;
    if (f.slot == nullptr) {
        return;
    }
    const Path part = p.part;
    const std::size_t level = p.level;
    const Slot& slot = *f.slot;
    do_step(
        {"a number", "eine Zahl"}, [&](const RuleEdit& e) { return e.set_number(part, slot, level, value); },
        std::format("{} {} {}", editor::path_text(part), slot.member, level));
}

void MapRulesScreen::step_value(int by, bool large) {
    const Field f = open_field();
    if (f.slot == nullptr) {
        return;
    }
    digits_ = 0;
    minus_ = false;
    if (f.slot->kind == SlotKind::amount || f.slot->kind == SlotKind::whole) {
        const editor::RuleNumber n = editor::number_in(*f.part, *f.slot);
        const std::int64_t now = n.values[n.levels ? std::min<std::size_t>(place_->rules.level, 2) : 0];
        constexpr std::int64_t kLarge = 10;
        const std::int64_t step = (n.share ? 5 : f.slot->step) * (large ? kLarge : 1);
        set_number(now + by * step, false);
        return;
    }
    if (f.slot->kind == SlotKind::text || f.slot->kind == SlotKind::note || f.slot->kind == SlotKind::place) {
        return;
    }
    // The next of what there is already, after the last one the first again.
    std::vector<editor::RuleChoice> all =
        editor::choices_for(work().document(), station(), place_->rules.part, *f.slot, said_names_, german());
    std::erase_if(all, [](const editor::RuleChoice& c) { return c.fresh >= 0; });
    if (all.empty()) {
        return;
    }
    const auto on = std::ranges::find(all, true, &editor::RuleChoice::on) - all.begin();
    const auto count = std::ssize(all);
    const std::ptrdiff_t next = on == count ? 0 : (on + by + count) % count;
    const editor::RuleChoice choice = all[static_cast<std::size_t>(next)];
    const Path part = place_->rules.part;
    const Slot& slot = *f.slot;
    do_step(
        {"another choice", "eine andere Wahl"}, [&](const RuleEdit& e) { return e.choose(part, slot, choice); },
        std::format("{} {}", editor::path_text(part), slot.member));
}

void MapRulesScreen::typed_digit(int digit) {
    const Field f = open_field();
    if (f.slot == nullptr || (f.slot->kind != SlotKind::amount && f.slot->kind != SlotKind::whole)) {
        return;
    }
    constexpr std::int64_t kMost = 1'000'000'000;
    digits_ = static_cast<int>(std::min<std::int64_t>(std::int64_t{digits_} * 10 + digit, kMost));
    set_number(minus_ ? -std::int64_t{digits_} : digits_, true);
}

void MapRulesScreen::take_star(int star) {
    const editor::GalaxyFacts* g = galaxy();
    if (g == nullptr || star < 0 || static_cast<std::size_t>(star) >= g->stars.size()) {
        return;
    }
    const Field open = open_field();
    const bool closed = open.slot != nullptr && !place_->rules.extended && !field_is_simple(open);
    if (!closed && !place_of_field().empty()) {  // the open field asks for a place
        const Path part = place_->rules.part;
        const Slot& slot = *open_field().slot;
        do_step(
            {"another star", "ein anderer Stern"}, [&](const RuleEdit& e) { return e.set_star(part, slot, star); },
            std::format("{} {}", editor::path_text(part), slot.member));
        return;
    }
    // Else the next one that speaks of this star.
    const JsonValue* places = in_map({std::string{"places"}});
    std::string id;
    for (const JsonValue& p : places != nullptr ? places->items : std::vector<JsonValue>{}) {
        const JsonValue *at = p.find("star"), *name = p.find("id");
        id = at != nullptr && at->is_integer() && at->integer == star && name != nullptr ? name->string : id;
    }
    const std::vector<Rule>& all = rules();
    const auto now =
        std::ranges::find_if(all, [&](const Rule& r) { return place_->rules.rule == r.ref; }) - all.begin();
    for (std::ptrdiff_t n = 1; n <= std::ssize(all); ++n) {
        const Rule& r = all[static_cast<std::size_t>((now + n) % std::ssize(all))];
        if (!id.empty() && std::ranges::find(r.places, id) != r.places.end()) {
            choose(RuleRef{r.ref});
            return;
        }
    }
    if (closed && !place_of_field().empty()) {
        tell(say({"This is changed in the extended view.", "Das lässt sich in der erweiterten Ansicht ändern."}));
        return;
    }
    tell(say({"Nothing happens at this star. To choose it, click a star's name in a sentence first.",
              "An diesem Stern geschieht nichts. Um ihn zu wählen, klicke erst in einem Satz auf einen Sternnamen."}));
}

void MapRulesScreen::set_turn(const Rule& rule, int turn) {
    if (rule.turn_at.empty() || turn == rule.turn) {
        return;
    }
    const Path at = rule.turn_at;
    do_step(
        {"another turn", "ein anderer Spielzug"},
        [&](const RuleEdit& e) {
            return e.set_number(at, *editor::condition_form("turn_reached")->slot("turn"), std::nullopt, turn);
        },
        std::format("time {}", editor::path_text(at)));
}

void MapRulesScreen::remove_line() {
    const RuleLine* line = chosen_line();
    const Rule* rule = chosen();
    if (line == nullptr || rule == nullptr || line->outer.size() <= rule->at.size()) {
        return;
    }
    const Path outer = line->outer;
    place_->rules.member.clear();
    do_step({"a line taken out", "eine Zeile entfernt"}, [&](const RuleEdit& e) { return e.remove(outer); });
}

void MapRulesScreen::move_line(int by) {
    const RuleLine* line = chosen_line();
    if (line == nullptr || line->outer.empty() || !std::holds_alternative<std::size_t>(line->outer.back())) {
        return;
    }
    const Path outer = line->outer;
    place_->rules.member.clear();
    do_step({"another order", "eine andere Reihenfolge"}, [&](const RuleEdit& e) { return e.move(outer, by); });
    // The keys go with the line.
    if (place_->focus >= kHandle && place_->focus < kRuleField) {
        if (const Rule* rule = chosen()) {
            const auto at = std::ranges::find_if(rule->lines, [&](const RuleLine& l) {
                return l.kind != LineKind::head && l.outer == place_->rules.line;
            });
            if (at != rule->lines.end()) {
                put_focus(kHandle + static_cast<int>(at - rule->lines.begin()));
            }
        }
    }
}

// The place of the point that is told: a goal or an event of this map, else on the page that can change it.
Transition MapRulesScreen::show_point(bool here) {
    const std::vector<Point> all = points();
    if (all.empty()) {
        return Transition::stay();
    }
    const Point p = all[std::min(point_, all.size() - 1)];
    const editor::Target target = work().target_of(p);
    if (target.where == editor::Target::Where::rule && target.station == station()) {
        show_target(target);
    } else if (here) {
        return Transition::stay();
    } else if (can_show(work(), target)) {
        return change_screen(aim_at(*desk_, target));
    } else {
        tell(file_words(target, german()));
    }
    return Transition::stay();
}

void MapRulesScreen::show_target(const editor::Target& target) {
    RuleRef rule;
    std::size_t line = 0;
    if (target.at.empty() || !editor::rule_at(rules(), target.at, rule, line)) {
        if (places().tabs.size() == 3) {
            place_->rules.tab = Tab::list;
        }
        put_focus(rows().empty() ? kAddRule : kList);
        keep_in_sight();
        return;
    }
    choose(rule);
    if (line > 0) {
        place_->rules.line = chosen()->lines[line].outer;
    }
    to_sentences(line > 0);
    // A certain field of that line: the one that names something that is not there, or a star, below which its name is
    // typed. The place of a whole goal or event has no line of its own.
    const Flow& f = flow(places());
    for (std::size_t n = 0; n < f.fields.size(); ++n) {
        const Flow::FieldAt& field = f.fields[n];
        const bool meant = target.member.empty() ? chosen()->lines[field.line].pieces[field.piece].missing
                                                 : field_at(field.line, field.piece).second == target.member;
        if (meant && (field.line == line || line == 0)) {
            put_focus(kRuleField + static_cast<int>(n));
            keep_in_sight();
            const std::vector<Spot> all = spots();
            if (target.names && std::ranges::find(all, kNameField, &Spot::id) != all.end()) {
                put_focus(kNameField);
            }
            return;
        }
    }
}

Transition MapRulesScreen::change_screen(EditorPage page) {
    desk_->work->finish_typing();
    place_->from_check = false;
    place_->page = page;
    place_->focus = 0;
    return Transition::replace(open_editor_page(art_, names_, desk_, language_, host_));
}

Transition MapRulesScreen::back() {
    if (taking()) {
        close_rows();
        return Transition::stay();
    }
    if (place_->from_check) {
        return change_screen(EditorPage::check);
    }
    // One thing at a time: from a sentence back to the list.
    if (RulesPlace& p = place_->rules; places().tabs.size() == 3 && p.tab != Tab::list) {
        p.tab = p.tab == Tab::map && !place_of_field().empty() ? Tab::sentence : Tab::list;
        put_focus(p.tab == Tab::list ? kList : kOpenList);
        keep_in_sight();
        return Transition::stay();
    }
    // The page it was opened from may not know this map any more.
    const bool guide = work().plan_of(station()) != nullptr && place_->rules.from != EditorPage::chart;
    if (guide) {
        (void)desk_->work->show_map(station());
    }
    return change_screen(guide ? place_->rules.from : EditorPage::chart);
}

Transition MapRulesScreen::play() {
    editor::Work& desk = *desk_->work;
    desk.finish_typing();
    if (!desk.points().empty() && desk.points().front().kind == Advice::Kind::stop) {
        tell(points().empty() ? said(desk.points().front().text) : std::string{});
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

// ---- what a spot does -----------------------------------------------------------------------------------------------

Transition MapRulesScreen::press(int id) {
    editor::Work& desk = *desk_->work;
    RulesPlace& p = place_->rules;
    play_anyway_ = play_anyway_ && id == kPlay;
    tell({});
    const auto after_step = [&](std::string_view what, const std::string& step) {
        if (work().chart().find(station()) == nullptr) {  // the map is gone with it
            return change_screen(EditorPage::chart);
        }
        p.typing = false;
        place_->edit = TextEdit{};
        keep_in_sight();
        show_cursor();
        tell(std::format("{} {}", what, step));
        return Transition::stay();
    };
    const Field f = open_field();
    const Path part = p.part, line = chosen_line() != nullptr ? chosen_line()->outer : Path{};
    switch (id) {
        case kBack:
            return back();
        case kUndo: {
            const std::string step = desk.undo_name();
            return desk.undo() ? after_step(say({"Taken back:", "Zurückgenommen:"}), step) : Transition::stay();
        }
        case kRedo: {
            const std::string step = desk.redo_name();
            return desk.redo() ? after_step(say({"Done again:", "Wiederholt:"}), step) : Transition::stay();
        }
        case kPlay:
            return play();
        case kZoom:
        case kZoom + 1:
            if (size_room_[static_cast<std::size_t>(id - kZoom)]) {
                place_->finer += id == kZoom ? -1 : 1;
            }
            return Transition::stay();
        case kExtended:
            desk.finish_typing();
            p.extended = !p.extended;
            p.first_row = p.row = 0;
            if (p.open != Open::none && p.open != Open::value) {
                open_rows(p.open == Open::defeat || p.open == Open::start ? Open::goal : p.open);
                put_focus(kExtended);
            } else if (p.open == Open::value) {
                // A list that would change what the simple view cannot is closed with the extended view.
                if (const Field open = open_field(); !p.extended && open.slot != nullptr && !field_is_simple(open)) {
                    close_rows();
                    put_focus(kExtended);
                }
            }
            keep_in_sight();
            return Transition::stay();
        case kHelp:
            if (const auto help = help_of(kList); help && art_ && art_->metal && art_->metal->help) {
                return Transition::push(std::make_unique<HelpBoxScreen>(art_->metal->help, help->first, help->second));
            }
            return Transition::stay();
        case kTakeIt:
            if (const editor::Words fault = desk.take_outside(); !fault.empty()) {
                tell(said(fault));
                return Transition::stay();
            }
            return after_step(say({"Taken over:", "Übernommen:"}), work().plan().title);
        case kChooseVersion:
            return editor_parts::ask_version(*desk_, host_);
        case kKeepMine:
            tell(said(desk.keep_mine()));
            return Transition::stay();
        case kRepair:
            if (const std::vector<Point> all = points(); !all.empty()) {
                const auto did =
                    desk.repair(say({"a repair", "eine Reparatur"}), all[std::min(point_, all.size() - 1)]);
                tell(said(did.fault));
                keep_in_sight();
            }
            return Transition::stay();
        case kShowMe:
            return show_point(false);
        case chart_spot::kListAll:
            open_check(*desk_, EditorPage::rules);
            return change_screen(EditorPage::check);
        case texts_spot::kTextsPage:
            place_->texts.from = EditorPage::rules;
            return change_screen(EditorPage::texts);
        case kRemoveTask:
            if (const Rule* rule = chosen()) {
                const RuleRef ref = rule->ref;
                p.member.clear();
                if (ref.kind == RuleKind::start) {  // all of it, one step
                    do_step({"the start taken out", "der Anfang entfernt"},
                            [](const RuleEdit& e) { return e.clear_start(); });
                } else {
                    const Path at = rule->at;
                    do_step(ref.kind == RuleKind::goal     ? Bilingual{"a goal removed", "ein Ziel entfernt"}
                            : ref.kind == RuleKind::defeat ? Bilingual{"a defeat removed", "eine Niederlage entfernt"}
                                                           : Bilingual{"an event removed", "ein Ereignis entfernt"},
                            [&](const RuleEdit& e) { return e.remove(at); });
                }
            }
            return Transition::stay();
        case kClosePick:
            close_rows();
            return Transition::stay();
        case kAddCondition:
            open_rows(Open::condition);
            return Transition::stay();
        case kAddEffect:
            open_rows(Open::effect);
            return Transition::stay();
        case kAddMore:
            open_rows(Open::more);
            return Transition::stay();
        case kLineOut:
            remove_line();
            return Transition::stay();
        case kTurnRound:
            p.member.clear();
            do_step({"turned round", "umgekehrt"}, [&](const RuleEdit& e) { return e.turn_round(line); });
            return Transition::stay();
        case kGroup:
            p.member.clear();
            do_step({"a group", "eine Gruppe"}, [&](const RuleEdit& e) { return e.group(line); });
            return Transition::stay();
        case kUp:
        case kDown:
            move_line(id == kUp ? -1 : 1);
            return Transition::stay();
        case kLess:
        case kMore:
            step_value(id == kLess ? -1 : 1, false);
            return Transition::stay();
        case kByLevel:
            if (f.slot != nullptr) {
                const bool each = !editor::number_in(*f.part, *f.slot).levels;
                do_step({"a number for each level", "eine Zahl je Stufe"},
                        [&](const RuleEdit& e) { return e.set_levels(part, *f.slot, each); });
            }
            return Transition::stay();
        case kShare:
            if (f.slot != nullptr) {
                const bool share = !editor::number_in(*f.part, *f.slot).share;
                do_step({"counted another way", "anders gezählt"},
                        [&](const RuleEdit& e) { return e.set_share(part, *f.slot, share); });
            }
            return Transition::stay();
        case kDropField:
            if (f.slot != nullptr) {
                p.member.clear();
                do_step({"left out", "weggelassen"}, [&](const RuleEdit& e) { return e.remove_field(part, *f.slot); });
            }
            return Transition::stay();
        case kOpenList:
            open_rows(Open::value);
            return Transition::stay();
        default:
            break;
    }
    if (id >= kLevel && id < kLevel + 3) {
        p.level = static_cast<std::size_t>(id - kLevel);
        digits_ = 0;
    } else if (id >= kAddRule && id < kAddRule + static_cast<int>(kAddKinds)) {
        constexpr std::array<Open, kAddKinds> kOpens{Open::goal, Open::event, Open::defeat, Open::start};
        open_rows(kOpens[static_cast<std::size_t>(id - kAddRule)]);
    } else if (id >= kRulesTab && id < kRulesTab + 3) {
        if (p.open != Open::none) {
            p.open = Open::none;
            p.find.clear();
        }
        p.tab = static_cast<Tab>(id - kRulesTab);
        // The keys go along, or they would call their old page back.
        if (p.tab == Tab::sentence) {
            to_sentences(true);
        } else {
            put_focus(p.tab == Tab::map ? kMap : kList);
            keep_in_sight();
        }
    } else if (id >= kHandle && id < kRuleField) {
        put_focus(id);
    }
    return Transition::stay();
}

// Enter, or a click, on a field of a sentence.
Transition MapRulesScreen::press_field(int id) {
    put_focus(id);
    const Field f = open_field();
    if (f.slot == nullptr) {
        return Transition::stay();
    }
    // The simple view shows what it cannot change, and says where it can be.
    if (!place_->rules.extended && !field_is_simple(f)) {
        tell(say({"This is changed in the extended view.", "Das lässt sich in der erweiterten Ansicht ändern."}));
        return Transition::stay();
    }
    switch (f.slot->kind) {
        case SlotKind::amount:
        case SlotKind::whole:
            break;
        case SlotKind::text:
        case SlotKind::note:
            put_focus(kTextField);
            break;
        case SlotKind::place:
            if (galaxy() == nullptr) {
                open_rows(Open::value);
            } else if (places().tabs.size() == 3) {
                place_->rules.tab = Tab::map;
                put_focus(kMap);
            }
            break;
        default:
            open_rows(Open::value);
            break;
    }
    return Transition::stay();
}

bool MapRulesScreen::field_is_simple(const Field& f) const {
    if (f.slot->optional && !f.slot->simple) {
        return false;
    }
    if (f.slot->kind == SlotKind::amount) {
        const editor::RuleNumber n = editor::number_in(*f.part, *f.slot);
        return !n.levels && !n.share;
    }
    return true;
}

// ---- keys -----------------------------------------------------------------------------------------------------------

bool MapRulesScreen::list_key(const InputEvent& e) {
    if (place_->focus != kList && place_->focus != kPick) {
        return false;
    }
    RulesPlace& p = place_->rules;
    const Places at = places();
    const int page = std::max(at.list.h / at.row_pitch - 1, 1);
    constexpr int kFar = 100000;
    switch (e.key) {
        case Key::up:
        case Key::down:
            walk_rows(e.key == Key::up ? -1 : 1);
            return true;
        case Key::home:
        case Key::end:
            walk_rows(e.key == Key::home ? -kFar : kFar);
            return true;
        case Key::page_up:
        case Key::page_down:
            if (!taking() && !at.tabs.empty()) {
                return false;  // the next part of the page
            }
            walk_rows(e.key == Key::page_up ? -page : page);
            return true;
        case Key::enter:
            if (taking()) {
                take_row(p.row);
                return true;
            }
            to_sentences(false);
            return true;
        case Key::del:
            if (!taking()) {
                (void)press(kRemoveTask);
            }
            return true;
        case Key::backspace:
            if (taking() && !p.find.empty()) {
                drop_last_character(p.find);
                p.row = p.first_row = 0;
                walk_rows(0);
            }
            return taking();
        case Key::other:  // the German keys of the umlauts and the sharp s, with their Latin-1 code
        case Key::space:
        case Key::character: {
            if (!taking() || e.ctrl || e.alt) {
                return false;
            }
            constexpr std::size_t kLongest = 16;
            auto c = static_cast<std::uint32_t>(static_cast<unsigned char>(e.character));
            std::string letter;
            if (e.key == Key::space) {
                letter = p.find.empty() ? "" : " ";
            } else if (e.key == Key::other) {
                if (c != 0xDF && c != 0xE4 && c != 0xF6 && c != 0xFC) {
                    return false;
                }
                c -= e.shift && c != 0xDF ? 0x20U : 0U;
                letter = text_sign(c, TextSigns::own);
            } else if (c >= ' ' && c < 0x7F) {
                letter = std::string(1, static_cast<char>(c));
            }
            if (!letter.empty() && p.find.size() < kLongest) {
                p.find += letter;
                p.row = p.first_row = 0;
                walk_rows(0);
            }
            return true;
        }
        default:
            return false;
    }
}

bool MapRulesScreen::map_key(const InputEvent& e) {
    const editor::GalaxyFacts* g = galaxy();
    if (place_->focus != kMap || g == nullptr) {
        return false;
    }
    const int right = e.key == Key::right ? 1 : e.key == Key::left ? -1 : 0;
    const int down = e.key == Key::down ? 1 : e.key == Key::up ? -1 : 0;
    if (right != 0 || down != 0) {
        cursor_star_ = editor::star_beside(*g, cursor_star_, right, down);
        return true;
    }
    if (e.key == Key::enter || e.key == Key::space) {
        take_star(cursor_star_);
        return true;
    }
    return false;
}

// On the time line Left and Right go from mark to mark, with Shift (or + and -) the chosen event changes its turn.
bool MapRulesScreen::time_key(const InputEvent& e) {
    if (place_->focus != kTimeLine) {
        return false;
    }
    const bool minus = e.key == Key::character && e.character == '-',
               plus = e.key == Key::character && e.character == '+';
    const int by = e.key == Key::right || plus ? 1 : e.key == Key::left || minus ? -1 : 0;
    if (by == 0 || e.alt || (e.ctrl && (minus || plus))) {
        return false;
    }
    const Rule* rule = chosen();
    if (e.shift || minus || plus) {
        if (rule != nullptr && rule->ref.kind == RuleKind::event) {
            if (rule->turn_at.empty()) {
                tell(say({"This event does not wait for a turn that could be moved.",
                          "Dieses Ereignis wartet auf keinen Spielzug, der sich verschieben ließe."}));
            } else {
                constexpr int kLarge = 10;
                set_turn(Rule{*rule}, std::max(rule->turn + by * (e.ctrl ? kLarge : 1), 1));
            }
        }
        return true;
    }
    std::vector<Mark> all = marks(places());
    std::ranges::stable_sort(all, {}, [](const Mark& m) { return m.rect.x; });
    if (all.empty()) {
        return true;
    }
    const auto now =
        std::ranges::find_if(all, [&](const Mark& m) { return rules()[m.rule].ref == place_->rules.rule; });
    const std::ptrdiff_t at = now == all.end() ? (by > 0 ? -1 : 0) : now - all.begin();
    choose(RuleRef{rules()[all[static_cast<std::size_t>((at + by + std::ssize(all)) % std::ssize(all))].rule].ref});
    return true;
}

bool MapRulesScreen::field_key(const InputEvent& e) {
    const int f = place_->focus;
    if (f >= kHandle && f < kRuleField) {
        if (e.key == Key::del) {
            remove_line();
            return true;
        }
        if (e.alt && (e.key == Key::up || e.key == Key::down) && place_->rules.extended) {
            move_line(e.key == Key::up ? -1 : 1);
            return true;
        }
        return false;
    }
    const bool levels = f >= kLevel && f < kLevel + 3, number = f == kLess || f == kMore || levels;
    if ((f < kRuleField && !number) || e.ctrl || e.alt) {
        return false;
    }
    const Field field = open_field();
    if (field.slot == nullptr) {
        return false;
    }
    if (!place_->rules.extended && !field_is_simple(field)) {
        return false;
    }
    if (e.key == Key::character && e.character >= '0' && e.character <= '9') {
        typed_digit(e.character - '0');
        return true;
    }
    const bool minus = e.key == Key::character && e.character == '-',
               plus = e.key == Key::character && e.character == '+';
    const bool amount = field.slot->kind == SlotKind::amount || field.slot->kind == SlotKind::whole;
    if (minus && amount && field.slot->least < 0 && digits_ == 0 && !minus_) {
        minus_ = true;  // the sign of the number that is typed now
        return true;
    }
    if (minus || plus || (!number && (e.key == Key::left || e.key == Key::right))) {
        step_value(e.key == Key::left || minus ? -1 : 1, e.shift);
        return true;
    }
    if (e.key == Key::del && !number) {
        // A word of the head ("must", "may") belongs to no condition: nothing goes with it.
        const Flow& words = flow(places());
        const auto n = static_cast<std::size_t>(f - kRuleField);
        const Rule* rule = chosen();
        if (rule == nullptr || n >= words.fields.size() || rule->lines[words.fields[n].line].kind == LineKind::head) {
            return true;
        }
        if (field.slot->optional && !field.slot->add.en.empty() && field.value != nullptr) {
            return press(kDropField), true;
        }
        remove_line();
        return true;
    }
    return false;
}

Transition MapRulesScreen::key(const InputEvent& e) {
    if (dragging_ || held_) {  // the mouse holds something: Escape lets go, everything else waits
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
    if (list_key(e)) {
        return Transition::stay();
    }
    switch (e.key) {
        case Key::escape:
            return back();
        case Key::tab:
            step_focus(e.shift ? -1 : 1);
            return Transition::stay();
        case Key::page_up:
        case Key::page_down: {
            const int by = e.key == Key::page_down ? 1 : 2;
            RulesPlace& p = place_->rules;
            if (places().tabs.empty() || taking()) {
                return Transition::stay();
            }
            const int tabs = chosen() != nullptr ? 3 : 2;
            p.tab = static_cast<Tab>((static_cast<int>(p.tab) + (tabs == 3 ? by : 1)) % tabs);
            put_focus(p.tab == Tab::map ? kMap : p.tab == Tab::list ? kList : kAddMore);
            keep_in_sight();
            if (p.tab == Tab::sentence) {
                const std::vector<Spot> all = make_spots(true);
                const auto first = std::ranges::find_if(all, [](const Spot& s) { return s.id >= kHandle; });
                put_focus(first != all.end() ? first->id : place_->focus);
            }
            return Transition::stay();
        }
        case Key::function: {
            constexpr int kHelpKey = 1, kPlayKey = 5, kTextsKey = 6, kListKey = 7, kNextKey = 8;
            if (e.number == kListKey) {
                return press(chart_spot::kListAll);
            }
            if (e.number == kTextsKey) {
                return press(texts_spot::kTextsPage);
            }
            if (e.number == kNextKey) {
                desk_->work->finish_typing();  // while typing there is no list
                const std::size_t count = points().size();
                point_ = count > 0 ? (std::min(point_, count - 1) + 1) % count : 0;
                tell({});
                return show_point(true);
            }
            return e.number == kHelpKey ? press(kHelp) : e.number == kPlayKey ? press(kPlay) : Transition::stay();
        }
        default:
            break;
    }
    if (map_key(e) || time_key(e)) {
        return Transition::stay();
    }
    if (takes_text()) {
        auto t = typed();
        if (e.key == Key::enter && !(t && t->lines)) {
            step_focus(1);
            return Transition::stay();
        }
        if (t) {
            const TextEdit::Did did = typed_field(places()).key(t->text, place_->edit, e, rule_of(*t), text_tools());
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
    if (field_key(e)) {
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
            const std::vector<Spot> all = make_spots(true);
            const auto at = std::ranges::find(all, place_->focus, &Spot::id);
            if (at == all.end() || !at->enabled) {
                return Transition::stay();
            }
            Transition next = Transition::stay();
            if (at->kind == Spot::Kind::field) {
                next = press_field(at->id);
                const Field f = open_field();
                const bool number =
                    f.slot != nullptr && (f.slot->kind == SlotKind::amount || f.slot->kind == SlotKind::whole);
                if (number && place_->focus >= kRuleField && (place_->rules.extended || field_is_simple(f))) {
                    put_focus(kMore);
                } else if (f.slot != nullptr && f.slot->kind == SlotKind::place && place_->focus >= kRuleField &&
                           galaxy() != nullptr && (place_->rules.extended || field_is_simple(f))) {
                    put_focus(kMap);
                }
            } else if (at->id >= kHandle) {
                put_focus(at->id);
            } else {
                next = press(at->id);
            }
            if (next.kind == Transition::Kind::stay) {
                keep_in_sight();
            }
            return next;
        }
        default:
            break;
    }
    return Transition::stay();
}

// ---- mouse ----------------------------------------------------------------------------------------------------------

// A mark is chosen; one of an event can be drawn to another turn.
void MapRulesScreen::press_on_time(render::Point at) {
    const std::vector<Mark> all = marks(places());
    const Mark* best = nullptr;
    std::int32_t least = std::numeric_limits<std::int32_t>::max();
    for (const Mark& m : all) {
        constexpr std::int32_t kReach = 3;
        const render::Rect r{m.rect.x - kReach, m.rect.y - kReach, m.rect.w + 2 * kReach, m.rect.h + 2 * kReach};
        const render::Point c = middle(m.rect);
        const std::int32_t far = std::abs(c.x - at.x) + std::abs(c.y - at.y);
        if (r.contains(at) && far < least) {
            best = &m;
            least = far;
        }
    }
    if (best == nullptr) {
        return;
    }
    const Rule rule = rules()[best->rule];
    choose(rule.ref);
    if (rule.ref.kind == RuleKind::event && !rule.turn_at.empty()) {
        dragging_ = true;
        drag_turn_.reset();
        pressed_ = at;
    }
}

Transition MapRulesScreen::handle(const InputEvent& e) {
    follow_look();
    using Type = InputEvent::Type;
    if (e.type == Type::key_down) {
        return key(e);
    }
    const Places at = places();
    if (e.type == Type::mouse_move) {
        keys_ = false;
        const editor::GalaxyFacts* g = galaxy();
        seen_star_ = g != nullptr && at.map.w > 0 && at.map.contains(e.pos)
                         ? star_map_under(*g, at.map, e.pos).value_or(-1)
                         : -1;
    }
    if (dragging_) {
        if (e.type == Type::mouse_move && (drag_turn_ || std::abs(e.pos.x - pressed_.x) >= kFirstMove)) {
            drag_turn_ = turn_under(at, e.pos.x);
        } else if (e.type == Type::mouse_up && e.button == MouseButton::left) {
            const auto turn = std::exchange(drag_turn_, std::nullopt);
            dragging_ = false;
            if (const Rule* rule = chosen(); rule != nullptr && turn) {
                set_turn(Rule{*rule}, *turn);
                desk_->work->finish_typing();  // the next pull is a step of its own
            }
        }
        return Transition::stay();
    }
    if (const auto t = typed()) {
        const TypedField field = typed_field(at);
        if (at.answer.w > 0 && place_->edit.mouse(e, field.rect, t->text, [&](render::Point p) {
                return field.place_at(t->text, place_->edit, place_->rules.first_line, p);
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
        if (at.list.contains(e.pos)) {
            const auto fit = static_cast<std::int64_t>(at.list.h / at.row_pitch);
            const std::int64_t lowest = std::max<std::int64_t>(std::ssize(rows()) - fit, 0);
            std::size_t& first = first_row();
            first = static_cast<std::size_t>(
                std::clamp<std::int64_t>(static_cast<std::int64_t>(first) - 3 * std::int64_t{e.wheel}, 0, lowest));
        } else if (at.sentences.contains(e.pos)) {
            const std::int32_t pitch = at.font->pitch() + 5;
            place_->rules.scroll = std::clamp(place_->rules.scroll - 2 * e.wheel * pitch, 0,
                                              std::max(flow(at).bottom - at.sentences.h, 0));
        } else if (const auto t = typed(); t && t->lines && at.text.contains(e.pos)) {
            const std::size_t count = typed_field(at).all_lines(t->text).size();
            const std::int64_t lowest = count > at.text_rows ? static_cast<std::int64_t>(count - at.text_rows) : 0;
            place_->rules.first_line = static_cast<std::size_t>(
                std::clamp<std::int64_t>(static_cast<std::int64_t>(place_->rules.first_line) - e.wheel, 0, lowest));
        }
        return Transition::stay();
    }
    if (e.type != Type::mouse_down) {
        return Transition::stay();
    }
    keys_ = false;
    if (e.button == MouseButton::right) {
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
    if (e.button != MouseButton::left || under == all.end()) {
        return Transition::stay();
    }
    if (!under->enabled) {
        return Transition::stay();
    }
    const Spot spot = *under;
    switch (spot.kind) {
        case Spot::Kind::button:
        case Spot::Kind::key:
            held_ = spot.id;
            inside_ = true;
            break;
        case Spot::Kind::text:
        case Spot::Kind::area: {
            const std::size_t first = place_->rules.first_line;
            put_focus(spot.id);
            place_->rules.first_line = first;  // the line under the pointer stays there (#2571)
            if (const auto t = typed()) {
                const TypedField field = typed_field(at);
                (void)place_->edit.mouse(e, field.rect, t->text, [&](render::Point p) {
                    return field.place_at(t->text, place_->edit, place_->rules.first_line, p);
                });
            }
            break;
        }
        case Spot::Kind::map:
            if (spot.id == kMap) {
                const auto star = star_map_under(*galaxy(), at.map, e.pos);
                if (!place_of_field().empty() || !takes_text()) {
                    put_focus(kMap);
                }
                if (star) {
                    cursor_star_ = *star;
                    take_star(*star);
                }
            } else if (spot.id == kTimeLine) {
                put_focus(kTimeLine);
                press_on_time(e.pos);
            } else {
                put_focus(spot.id);
                const auto row = first_row() + static_cast<std::size_t>((e.pos.y - at.list.y) / at.row_pitch);
                if (row < rows().size() && !rows()[row].heading) {
                    place_->rules.row = taking() ? row : place_->rules.row;
                    take_row(row);
                }
            }
            break;
        case Spot::Kind::field: {
            (void)press_field(spot.id);
            break;
        }
        case Spot::Kind::lamp:
            put_focus(spot.id);
            return press(spot.id);
    }
    return Transition::stay();
}

MarkFields MapRulesScreen::mark_fields() const {
    MarkFields out;
    const std::vector<Spot> all = spots();
    const auto at = std::ranges::find(all, place_->focus, &Spot::id);
    if (at != all.end() && at->kind != Spot::Kind::text && at->kind != Spot::Kind::area &&
        at->kind != Spot::Kind::map) {
        out.chosen = at->rect;
        out.light = MarkLight::metal;
        out.own_light = at->kind == Spot::Kind::field || at->id >= kHandle;
    }
    return out;
}

std::int64_t MapRulesScreen::shown_page() const {
    constexpr std::int64_t kOfPage = 64;
    const RulesPlace& p = place_->rules;
    return (static_cast<std::int64_t>(EditorPage::rules) + 1) * kOfPage + static_cast<std::int64_t>(p.open) * 4 +
           static_cast<std::int64_t>(p.tab);
}

std::optional<std::size_t> MapRulesScreen::stepped_line() const {
    const int at = place_->focus;
    const bool steps = at == kUndo || at == kRedo || at == kZoom || at == kZoom + 1 || at == kLess || at == kMore ||
                       at == kUp || at == kDown || at == kList || at == kPick || at == kTimeLine || at >= kRuleField;
    return steps ? std::optional{static_cast<std::size_t>(at)} : std::nullopt;
}

Transition MapRulesScreen::tick() {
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
    if (ticks_ % kLookAheadTicks == 0 && !dragging_ && !held_) {
        (void)desk_->work->look_at_next_map();
    }
    auto version = editor_parts::on_two_versions(*desk_, host_, [this](int id) { return press(id); });
    return version ? std::move(*version) : Transition::stay();
}

ClickSound MapRulesScreen::click_sound(render::Point at) const {
    const std::vector<Spot> all = spots();
    const auto under = std::ranges::find_if(all, [&](const Spot& s) { return s.rect.contains(at); });
    if (under == all.end() || !under->enabled) {
        return ClickSound::none;
    }
    return under->kind == Spot::Kind::button || under->kind == Spot::Kind::key ? ClickSound::button : ClickSound::field;
}

bool MapRulesScreen::drag_from(render::Point press) const {
    const std::vector<Spot> all = spots();
    return std::ranges::any_of(all, [&](const Spot& s) {
        return (s.kind == Spot::Kind::text || s.kind == Spot::Kind::area || s.id == kTimeLine) &&
               s.rect.contains(press);
    });
}

void MapRulesScreen::other_opens() {
    place_->edit.end_drag();
    held_.reset();
    inside_ = false;
    dragging_ = false;
    drag_turn_.reset();
}

// ---- explanations ---------------------------------------------------------------------------------------------------

std::optional<std::pair<std::string, std::string>> MapRulesScreen::help_of(int id) const {
    struct Help {
        int from, to;
        Bilingual title, text;
    };
    constexpr std::array kTexts{
        Help{kList,
             kPick,
             {"Goals and events", "Ziele und Ereignisse"},
             {"The list has everything that is to be done on this map and everything that happens there. Choose one, "
              "and "
              "it stands below in sentences: click a bright word to change it. GOAL and EVENT add ready-made ones. "
              "Things "
              "that belong to a star are marked on the map, and the time line below it shows the turns.",
              "Die Liste enthält alles, was auf dieser Karte zu tun ist und was dort geschieht. Wähle eines, dann "
              "steht es "
              "darunter in Sätzen: Klicke ein helles Wort an, um es zu ändern. ZIEL und EREIGNIS bringen fertige dazu. "
              "Was zu einem Stern gehört, ist auf der Karte markiert, und die Zeitleiste darunter zeigt die "
              "Spielzüge."}},
        Help{
            kMap,
            kMap,
            {"The map", "Die Karte"},
            {"A star with marks has goals or events: click it to go through them. While a sentence asks for a place, a "
             "click takes the star.",
             "Ein Stern mit Zeichen hat Ziele oder Ereignisse: Ein Klick geht sie durch. Fragt ein Satz nach einem "
             "Ort, "
             "nimmt ein Klick den Stern."}},
        Help{
            kTimeLine,
            kTimeLine,
            {"The turns", "Die Spielzüge"},
            {"Every event that waits for a turn has a mark here; pull it to another turn. The small flags are the last "
             "turns of goals.",
             "Jedes Ereignis, das auf einen Spielzug wartet, hat hier ein Zeichen; zieh es zu einem anderen Spielzug. "
             "Die kleinen Fahnen sind die letzten Spielzüge von Zielen."}},
        Help{
            kExtended,
            kExtended,
            {"Simple and extended", "Einfach und erweitert"},
            {"The simple view has what most maps need. The extended view offers every condition and everything that "
             "can "
             "happen, groups, points, numbers for each level, ways to lose and what is there at the start. Both show "
             "the "
             "same map; changing the view changes nothing.",
             "Die einfache Ansicht hat, was die meisten Karten brauchen. Die erweiterte bietet jede Bedingung und "
             "alles, "
             "was geschehen kann, Gruppen, Punkte, Zahlen je Stufe, Niederlagen und was am Anfang da ist. Beide zeigen "
             "dieselbe Karte; die Ansicht zu wechseln ändert nichts."}},
        Help{
            kAddRule,
            kAddRule,
            {"A goal", "Ein Ziel"},
            {"Something the player must or may reach. When all goals that must be reached are, the map is won.",
             "Etwas, das der Spieler schaffen muss oder kann. Sind alle Muss-Ziele erreicht, ist die Karte gewonnen."}},
        Help{
            kAddRule + 1,
            kAddRule + 1,
            {"An event", "Ein Ereignis"},
            {"Something that happens once its condition is so, for example on turn 20. It happens once, unless you let "
             "it come again.",
             "Etwas, das geschieht, sobald seine Bedingung gilt, etwa in Spielzug 20. Es geschieht einmal, außer du "
             "lässt "
             "es wiederkommen."}},
        Help{kAddRule + 2,
             kAddRule + 2,
             {"A defeat", "Eine Niederlage"},
             {"What loses the map. The end of the player's empire always does.",
              "Was die Karte verliert. Das Ende des eigenen Reichs tut es immer."}},
        Help{kAddRule + 3,
             kAddRule + 3,
             {"At the start", "Am Anfang"},
             {"What is there or happens before the first turn: ships, colonies, treaties.",
              "Was vor dem ersten Spielzug da ist oder geschieht: Schiffe, Kolonien, Verträge."}},
        Help{kAddCondition,
             kAddCondition,
             {"One more condition", "Noch eine Bedingung"},
             {"It comes behind the chosen line. The word in front of it says whether both must be so (and) or one is "
              "enough (or).",
              "Sie kommt hinter die gewählte Zeile. Das Wort davor sagt, ob beides gelten muss (und) oder eines genügt "
              "(oder)."}},
        Help{kAddMore,
             kAddMore,
             {"More", "Mehr"},
             {"What can be added to the chosen line or to all of it, for example until which turn there is time.",
              "Was sich zur gewählten Zeile oder zum Ganzen ergänzen lässt, etwa bis zu welchem Spielzug Zeit ist."}},
        Help{kTurnRound,
             kTurnRound,
             {"Not", "Nicht"},
             {"Turns the chosen condition round: it must not be so.",
              "Kehrt die gewählte Bedingung um: Sie darf nicht gelten."}},
        Help{kGroup,
             kGroup,
             {"A group", "Eine Gruppe"},
             {"Puts the chosen condition into a group of its own, of which one, all or some must be so.",
              "Stellt die gewählte Bedingung in eine eigene Gruppe, von der eine, alle oder einige gelten müssen."}},
        Help{kByLevel,
             kByLevel,
             {"By level", "Je Stufe"},
             {"One number for each level the player can choose: easy, normal and hard.",
              "Eine Zahl für jede Stufe, die der Spieler wählen kann: leicht, normal und schwer."}},
        Help{kRuleField,
             kRuleField + 999,
             {"A bright word", "Ein helles Wort"},
             {"Click it to change it. With the keys: Left and Right take the next one, digits write a number, Enter "
              "opens "
              "all choices, Delete leaves it out where that is possible.",
              "Klicke es an, um es zu ändern. Mit den Tasten: Links und Rechts nehmen das nächste, Ziffern schreiben "
              "eine "
              "Zahl, Enter öffnet alles zur Wahl, Entf lässt es weg, wo das geht."}},
        Help{kUndo,
             kUndo,
             {"Undo", "Rückgängig"},
             {"Takes back what you did last, step by step. Ctrl + Z does the same, Ctrl + Y does it again.",
              "Nimmt zurück, was du zuletzt getan hast, Schritt für Schritt. Strg + Z tut dasselbe, Strg + Y macht es "
              "wieder."}},
        Help{
            kPlay,
            kPlay,
            {"Play it", "Spielen"},
            {"Starts your campaign as it is now. A bar over the map leads back here; GOAL REACHED and 10 TURNS help to "
             "see what happens.",
             "Startet deine Kampagne, wie sie jetzt ist. Eine Leiste über der Karte führt hierher zurück; ZIEL "
             "ERREICHT "
             "und 10 ZÜGE helfen, zu sehen, was geschieht."}},
    };
    const auto at = std::ranges::find_if(kTexts, [&](const Help& h) { return id >= h.from && id <= h.to; });
    return at != kTexts.end() ? std::optional{std::pair{say(at->title), say(at->text)}} : std::nullopt;
}

}  // namespace openmoo2::ui
